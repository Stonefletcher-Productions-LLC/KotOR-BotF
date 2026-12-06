/* Copyright (c) 2026 The reone project contributors */

#include "reone/net/fingerprint.h"

#include <algorithm>
#include <atomic>
#include <cctype>
#include <chrono>
#include <condition_variable>
#include <cstdio>
#include <fstream>
#include <mutex>
#include <sstream>
#include <string_view>
#include <system_error>
#include <thread>
#include <unordered_map>
#include <vector>
#include <array>
#include <optional>

#ifdef _WIN32
#include <windows.h>
#else
#include <sys/stat.h>
#if defined(__linux__)
#include <sys/vfs.h>
#elif defined(__APPLE__)
#include <sys/mount.h>
#endif
#endif

#include "reone/net/bytes.h"

namespace reone {

namespace net {

namespace {

constexpr char kCacheHeader[] = "reone-fp-cache-v2";
constexpr auto kRacyWriteWindow = std::chrono::seconds(2);
constexpr unsigned kMaxScanThreads = 8;

// Lets at most a fixed number of threads read file contents at once.
class ContentReadGate {
public:
    explicit ContentReadGate(int slots) : _free(slots) {}

    class Pass {
    public:
        explicit Pass(ContentReadGate &gate) : _gate(gate) {
            std::unique_lock<std::mutex> lock(_gate._mutex);
            _gate._changed.wait(lock, [&] { return _gate._free > 0; });
            --_gate._free;
        }
        ~Pass() {
            {
                std::lock_guard<std::mutex> lock(_gate._mutex);
                ++_gate._free;
            }
            _gate._changed.notify_one();
        }
        Pass(const Pass &) = delete;
        Pass &operator=(const Pass &) = delete;

    private:
        ContentReadGate &_gate;
    };

private:
    std::mutex _mutex;
    std::condition_variable _changed;
    int _free;
};

// Size, write seconds/nanoseconds, change seconds/nanoseconds, volume/device,
// file ID low/high. Change time is independent of a restored last-write time.
struct FileStamp {
    std::array<uint64_t, 8> fields {};
    bool cacheable {false};
    bool operator==(const FileStamp &other) const { return fields == other.fields; }
};

struct CachedFileDigest {
    FileStamp stamp;
    uint64_t digest {0};
};

#ifdef _WIN32
// Hold this across metadata lookup, cache reuse and reads. NTFS change times
// alone cannot establish that an open writer has finished updating a file.
class StableReadHandle {
public:
    explicit StableReadHandle(const std::filesystem::path &path) :
        _handle(CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ,
                            nullptr, OPEN_EXISTING, FILE_FLAG_SEQUENTIAL_SCAN, nullptr)) {}
    ~StableReadHandle() { if (_handle != INVALID_HANDLE_VALUE) CloseHandle(_handle); }
    StableReadHandle(const StableReadHandle &) = delete;
    StableReadHandle &operator=(const StableReadHandle &) = delete;
    HANDLE get() const { return _handle; }
    explicit operator bool() const { return _handle != INVALID_HANDLE_VALUE; }
private:
    HANDLE _handle;
};

uint64_t hashReadHandle(HANDLE file, const FingerprintProgress &progress) {
    Fnv1a64 hash;
    std::array<char, 1 << 16> buffer;
    for (;;) {
        if (progress && !progress(0)) return 0;
        DWORD count = 0;
        if (!ReadFile(file, buffer.data(), static_cast<DWORD>(buffer.size()), &count, nullptr)) return 0;
        if (count == 0) return hash.value();
        hash.update(buffer.data(), count);
        if (progress && !progress(count)) return 0;
    }
}
#endif

std::optional<FileStamp> fileStamp(const std::filesystem::path &path) {
    FileStamp stamp;
#ifdef _WIN32
    HANDLE file = CreateFileW(path.c_str(), FILE_READ_ATTRIBUTES,
                             FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                             nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE) return std::nullopt;
    BY_HANDLE_FILE_INFORMATION info {};
    FILE_BASIC_INFO basic {};
    wchar_t filesystem[32] {};
    const bool valid = GetFileInformationByHandle(file, &info) &&
                       GetFileInformationByHandleEx(file, FileBasicInfo, &basic, sizeof(basic));
    const bool ntfs = GetVolumeInformationByHandleW(file, nullptr, 0, nullptr, nullptr, nullptr,
                                                   filesystem, 32) && _wcsicmp(filesystem, L"NTFS") == 0;
    CloseHandle(file);
    if (!valid || (info.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)) return std::nullopt;
    constexpr uint64_t epoch = 116444736000000000ULL;
    if (basic.LastWriteTime.QuadPart < epoch || basic.ChangeTime.QuadPart < epoch) return std::nullopt;
    const auto write = static_cast<uint64_t>(basic.LastWriteTime.QuadPart) - epoch;
    const auto change = static_cast<uint64_t>(basic.ChangeTime.QuadPart) - epoch;
    stamp.fields = {(uint64_t(info.nFileSizeHigh) << 32) | info.nFileSizeLow,
                    write / 10000000, (write % 10000000) * 100,
                    change / 10000000, (change % 10000000) * 100,
                    info.dwVolumeSerialNumber,
                    (uint64_t(info.nFileIndexHigh) << 32) | info.nFileIndexLow, 0};
    stamp.cacheable = ntfs && stamp.fields[6] != 0;
#else
    struct stat info {};
    if (::stat(path.c_str(), &info) != 0 || !S_ISREG(info.st_mode)) return std::nullopt;
#if defined(__APPLE__)
    const auto write = info.st_mtimespec;
    const auto change = info.st_ctimespec;
#elif defined(__linux__) || defined(__FreeBSD__) || defined(__NetBSD__) || defined(__OpenBSD__)
    const auto write = info.st_mtim;
    const auto change = info.st_ctim;
#else
    // No supported high-resolution change identity: hash, never memoize.
    return std::nullopt;
#endif
#if defined(__APPLE__) || defined(__linux__) || defined(__FreeBSD__) || defined(__NetBSD__) || defined(__OpenBSD__)
    if (write.tv_sec < 0 || change.tv_sec < 0) return std::nullopt;
    stamp.fields = {static_cast<uint64_t>(info.st_size),
                    static_cast<uint64_t>(write.tv_sec), static_cast<uint64_t>(write.tv_nsec),
                    static_cast<uint64_t>(change.tv_sec), static_cast<uint64_t>(change.tv_nsec),
                    static_cast<uint64_t>(info.st_dev), static_cast<uint64_t>(info.st_ino), 0};
    // Only local filesystems with independent, high-resolution change metadata
    // are eligible. FAT, network and unknown filesystems still get full hashes.
#if defined(__linux__)
    struct statfs filesystem {};
    if (::statfs(path.c_str(), &filesystem) == 0) {
        const auto type = static_cast<uint64_t>(filesystem.f_type);
        stamp.cacheable = info.st_ino != 0 &&
                          (type == 0xef53 || type == 0x58465342 ||
                           type == 0x9123683e || type == 0x01021994);
    }
#elif defined(__APPLE__)
    struct statfs filesystem {};
    if (::statfs(path.c_str(), &filesystem) == 0) {
        stamp.cacheable = info.st_ino != 0 && std::string(filesystem.f_fstypename) == "apfs";
    }
#endif
#endif
#endif
    return stamp;
}

bool outsideWriteWindow(const FileStamp &stamp, std::chrono::system_clock::time_point scanStart) {
    const auto latest = (std::max)(stamp.fields[1], stamp.fields[3]);
    const auto now = std::chrono::duration_cast<std::chrono::seconds>(scanStart.time_since_epoch()).count();
    return now > 0 && latest < static_cast<uint64_t>(now) &&
           static_cast<uint64_t>(now) - latest > kRacyWriteWindow.count();
}

std::string lower(std::string text) {
    std::transform(text.begin(), text.end(), text.begin(), [](unsigned char c) {
        return static_cast<char>(std::tolower(c));
    });
    return text;
}

std::string normalizeRootKey(const std::filesystem::path &gamePath) {
    std::error_code ec;
    auto canonical = std::filesystem::weakly_canonical(gamePath, ec);
    std::string text = (ec ? gamePath : canonical).generic_string();
#ifdef _WIN32
    text = lower(std::move(text));
#endif
    return text;
}

bool validCacheKey(const std::string &key) {
    return !key.empty() && key.find('\t') == std::string::npos &&
           key.find('\n') == std::string::npos && key.find('\r') == std::string::npos;
}

std::unordered_map<std::string, CachedFileDigest> loadDigestCache(
    const std::filesystem::path &cachePath, const std::string &expectedRoot) {
    std::unordered_map<std::string, CachedFileDigest> entries;
    if (cachePath.empty()) {
        return entries;
    }
    std::ifstream in(cachePath, std::ios::binary);
    if (!in) {
        return entries;
    }
    std::string header;
    std::string root;
    if (!std::getline(in, header) || !std::getline(in, root)) {
        return entries;
    }
    if (!header.empty() && header.back() == '\r') header.pop_back();
    if (!root.empty() && root.back() == '\r') root.pop_back();
    if (header != kCacheHeader || root != expectedRoot) {
        return entries;
    }
    std::string line;
    while (std::getline(in, line)) {
        if (!line.empty() && line.back() == '\r') {
            line.pop_back();
        }
        const auto separator = line.rfind('\t');
        if (separator == std::string::npos) continue;
        const std::string key = line.substr(separator + 1);
        if (!validCacheKey(key)) continue;
        std::istringstream fields(line.substr(0, separator));
        CachedFileDigest item;
        bool valid = true;
        for (auto &value : item.stamp.fields) {
            if (!(fields >> value)) { valid = false; break; }
        }
        if (!valid || !(fields >> std::hex >> item.digest) || item.digest == 0) continue;
        fields >> std::ws;
        if (!fields.eof()) continue;
        item.stamp.cacheable = true;
        entries.emplace(key, item);
    }
    return entries;
}

void saveDigestCache(const std::filesystem::path &cachePath,
                     const std::string &rootKey,
                     const std::unordered_map<std::string, CachedFileDigest> &entries) {
    if (cachePath.empty() || !validCacheKey(rootKey)) {
        return;
    }
    std::error_code ec;
    if (cachePath.has_parent_path()) {
        std::filesystem::create_directories(cachePath.parent_path(), ec);
    }
    auto tmpPath = cachePath;
    tmpPath += ".tmp";
    {
        std::ofstream out(tmpPath, std::ios::binary | std::ios::trunc);
        if (!out) {
            return;
        }
        out << kCacheHeader << '\n' << rootKey << '\n';
        for (const auto &[key, item] : entries) {
            if (!validCacheKey(key) || item.digest == 0) {
                continue;
            }
            char digestHex[17];
            std::snprintf(digestHex, sizeof(digestHex), "%016llx",
                          static_cast<unsigned long long>(item.digest));
            for (const auto value : item.stamp.fields) out << value << '\t';
            out << digestHex << '\t' << key << '\n';
        }
        out.flush();
        if (!out.good()) {
            out.close();
            std::filesystem::remove(tmpPath, ec);
            return;
        }
    }
    std::filesystem::rename(tmpPath, cachePath, ec);
    if (ec) {
        std::error_code removeEc;
        std::filesystem::remove(cachePath, removeEc);
        ec.clear();
        std::filesystem::rename(tmpPath, cachePath, ec);
        if (ec) {
            std::filesystem::remove(tmpPath, removeEc);
        }
    }
}

/** Case-insensitive lookup; reject ambiguous siblings on case-sensitive hosts. */
std::filesystem::path findChild(const std::filesystem::path &dir, const std::string &name, const FingerprintProgress &progress) {
    std::filesystem::path found;
    // Do not use an exact-name shortcut: both Override and override may exist.
    // Enumeration failures must propagate rather than look like an absent optional root.
    for (const auto &entry : std::filesystem::directory_iterator(dir)) {
        if (progress && !progress(0)) {
            return {};
        }
        if (lower(entry.path().filename().string()) != lower(name)) {
            continue;
        }
        if (!found.empty()) {
            throw std::filesystem::filesystem_error(
                "Ambiguous resource name", found, entry.path(),
                std::make_error_code(std::errc::invalid_argument));
        }
        found = entry.path();
    }
    return found;
}

std::string hex(uint64_t value) {
    char buffer[17];
    std::snprintf(buffer, sizeof(buffer), "%016llx", static_cast<unsigned long long>(value));
    return buffer;
}

} // namespace

uint64_t hashFile(const std::filesystem::path &path, const FingerprintProgress &progress) {
    if (path.empty() || (progress && !progress(0))) {
        return 0;
    }
#ifdef _WIN32
    StableReadHandle file(path);
    return file ? hashReadHandle(file.get(), progress) : 0;
#else
    std::ifstream in(path, std::ios::binary);
    if (!in) {
        return 0;
    }
    Fnv1a64 hash;
    std::vector<char> buffer(1 << 16);
    while (in) {
        if (progress && !progress(0)) {
            return 0;
        }
        in.read(buffer.data(), static_cast<std::streamsize>(buffer.size()));
        auto count = in.gcount();
        if (count > 0) {
            hash.update(buffer.data(), static_cast<size_t>(count));
            if (progress && !progress(static_cast<uint64_t>(count))) {
                return 0;
            }
        }
    }
    return in.bad() ? 0 : hash.value();
#endif
}

Fingerprint fingerprintInstall(const std::filesystem::path &gamePath,
                               const FingerprintProgress &progress,
                               const std::filesystem::path &cachePath,
                               const FingerprintFileVerified &fileVerified) {
    return fingerprintInstallAt(std::chrono::system_clock::now(), gamePath, progress, cachePath, fileVerified);
}

Fingerprint fingerprintInstallAt(std::chrono::system_clock::time_point scanStart,
                                 const std::filesystem::path &gamePath,
                                 const FingerprintProgress &progress,
                                 const std::filesystem::path &cachePath,
                                 const FingerprintFileVerified &fileVerified) {
    Fingerprint result;
    // The wire field keeps its historical name, but covers installed resource
    // bytes, not just module names/sizes. Equal-sized script edits and Override
    // mods must not silently pass the handshake. Saves/configs are not assets.
    std::vector<std::pair<std::string, uint64_t>> resources;
    const std::string rootKey = cachePath.empty() ? std::string() : normalizeRootKey(gamePath);
    const auto priorCache = loadDigestCache(cachePath, rootKey);
    std::unordered_map<std::string, CachedFileDigest> nextCache;
    if (!cachePath.empty()) {
        nextCache.reserve(priorCache.size() + 64);
    }
    bool cacheDirty = false;

    // Files are checked on several threads (see digestAll below). The callers'
    // callbacks are never entered concurrently, and once one returns false
    // (cancelled) every thread stops.
    std::mutex callbackMutex;
    std::mutex cacheMutex;
    std::atomic<bool> stopped {false};
    // A file that could not be read: the scan's result is absent, so the
    // other threads stop instead of finishing large files.
    std::atomic<bool> failed {false};
    FingerprintProgress guardedProgress;
    if (progress) {
        guardedProgress = [&](uint64_t bytes) {
            if (stopped.load() || failed.load()) return false;
            std::lock_guard<std::mutex> lock(callbackMutex);
            if (!progress(bytes)) {
                stopped.store(true);
                return false;
            }
            return true;
        };
    }
    auto verified = [&](bool fromCache) {
        if (fileVerified) {
            std::lock_guard<std::mutex> lock(callbackMutex);
            fileVerified(fromCache);
        }
    };
    // Reading whole files is limited to two at a time, so a hard disk is not
    // made to seek between many large files on a first scan.
    ContentReadGate readGate(2);

    auto hashMaybeCached = [&](const std::string &cacheKey, const std::filesystem::path &path) -> uint64_t {
        if (path.empty()) {
            return 0;
        }
        if (guardedProgress && !guardedProgress(0)) return 0;
        auto cacheable = [&](const std::optional<FileStamp> &stamp) {
            return stamp && stamp->cacheable && !cachePath.empty() &&
                   validCacheKey(cacheKey) && outsideWriteWindow(*stamp, scanStart);
        };
        // A stored digest is reused on the file's metadata alone, read without
        // opening the file's contents. Opening them is what antivirus scans:
        // after a Defender signature update each first open took about 10 ms,
        // over a minute for a modded install's 21,000 files, on every first
        // launch of the day. A metadata query took 0.15 ms and was not scanned.
        // A file that another program holds open for writing is therefore not
        // refused here any more; its edit is found by the next scan after it
        // is closed, as on the other platforms.
        if (const auto listed = fileStamp(path); cacheable(listed)) {
            if (auto it = priorCache.find(cacheKey);
                it != priorCache.end() && it->second.stamp == *listed && it->second.digest != 0) {
                {
                    std::lock_guard<std::mutex> lock(cacheMutex);
                    nextCache.emplace(cacheKey, it->second);
                }
                verified(true);
                return it->second.digest;
            }
        }
#ifdef _WIN32
        StableReadHandle file(path);
        if (!file) return 0; // An active writer/deleter cannot yield a stable fingerprint.
#endif
        const auto before = fileStamp(path);
        const bool safeToCache = cacheable(before);
        uint64_t digest = 0;
        {
            ContentReadGate::Pass pass(readGate);
#ifdef _WIN32
            digest = hashReadHandle(file.get(), guardedProgress);
#else
            digest = hashFile(path, guardedProgress);
#endif
        }
        const auto after = fileStamp(path);
        // Reject a changing/replaced file rather than publish a partial digest.
        // Unsupported metadata falls back to hashing and is never persisted.
        if (before && (!after || !(*before == *after))) return 0;
        if (digest != 0 && safeToCache && after && after->cacheable) {
            std::lock_guard<std::mutex> lock(cacheMutex);
            nextCache.emplace(cacheKey, CachedFileDigest {*after, digest});
            cacheDirty = true;
        }
        if (digest) {
            verified(false);
        }
        return digest;
    };

    // Opening a file for reading can be slow on Windows while antivirus has
    // not yet cleared it, for example after a signature update: Defender took
    // 3.5 to 10 ms a file. Files whose digest is not in the cache are opened
    // and read, so the files are checked several at a time. Measured on 3,000
    // game files: 10 to 18 s one at a time, under 2 s eight at a time.
    auto digestAll = [&](const std::vector<std::pair<std::string, std::filesystem::path>> &files,
                         std::vector<uint64_t> &digests) -> bool {
        digests.assign(files.size(), 0);
        std::atomic<size_t> next {0};
        auto work = [&] {
            for (;;) {
                if (failed.load() || stopped.load()) return;
                const size_t index = next.fetch_add(1);
                if (index >= files.size()) return;
                uint64_t digest = 0;
                try {
                    digest = hashMaybeCached(files[index].first, files[index].second);
                } catch (...) {
                    digest = 0;
                }
                if (!digest) {
                    failed.store(true); // unreadable content cannot certify parity
                    return;
                }
                digests[index] = digest;
            }
        };
        const size_t wanted = (std::min)(files.size(), static_cast<size_t>(
            std::clamp(std::thread::hardware_concurrency(), 1u, kMaxScanThreads)));
        std::vector<std::thread> helpers;
        helpers.reserve(wanted);
        for (size_t i = 1; i < wanted; ++i) {
            try {
                helpers.emplace_back(work);
            } catch (...) {
                break; // fewer threads only means a slower scan
            }
        }
        work();
        for (auto &helper : helpers) {
            helper.join();
        }
        return !failed.load() && !stopped.load();
    };

    try {
        if (progress && !progress(0)) {
            return {};
        }
        result.key = hashMaybeCached("chitin.key", findChild(gamePath, "chitin.key", progress));
        result.tlk = hashMaybeCached("dialog.tlk", findChild(gamePath, "dialog.tlk", progress));
        if (!result.key || !result.tlk) {
            return {};
        }
        // Every covered file, listed first and then checked on several threads.
        std::vector<std::pair<std::string, std::filesystem::path>> files;
        for (const char *name : {"data", "modules", "nwm", "override", "lips", "rims",
                                 "texturepacks", "textures", "streammusic", "streamsounds",
                                 "streamwaves", "streamvoice", "movies"}) {
            if (progress && !progress(0)) {
                return {};
            }
            auto dir = findChild(gamePath, name, progress);
            if (dir.empty()) {
                continue;
            }
            for (const auto &entry : std::filesystem::recursive_directory_iterator(dir)) {
                if (progress && !progress(0)) {
                    return {};
                }
                if (!entry.is_regular_file()) {
                    continue;
                }
                if (std::string_view(name) == "override") {
                    const auto filename = lower(entry.path().filename().string());
                    const auto extension = lower(entry.path().extension().string());
                    // These artifacts are neither loose resources nor the separately mounted textures archive.
                    if (extension == ".bak" || filename == "thumbs.db" || filename == ".ds_store") {
                        continue;
                    }
                }
                auto relative = lower(entry.path().lexically_relative(dir).generic_string());
                files.emplace_back(std::string(name) + "/" + relative, entry.path());
            }
        }
        // K1 also mounts a fixed-name players archive at the install root.
        // Include every supported probe extension, including shadowed files,
        // so differing archive availability cannot pass the parity check.
        for (const char *name : {"patch.erf", "players.nwm", "players.mod",
                                 "players.sav", "players.erf", "players.hak"}) {
            if (progress && !progress(0)) {
                return {};
            }
            auto archive = findChild(gamePath, name, progress);
            if (!archive.empty()) {
                files.emplace_back(name, archive);
            }
        }
        std::vector<uint64_t> digests;
        if (!digestAll(files, digests)) {
            return {};
        }
        resources.reserve(files.size());
        for (size_t i = 0; i < files.size(); ++i) {
            resources.emplace_back(std::move(files[i].first), digests[i]);
        }
    } catch (const std::filesystem::filesystem_error &) {
        return {};
    }
    std::sort(resources.begin(), resources.end());
    Fnv1a64 list;
    list.update("resource-content-v1");
    list.updateU64(resources.size());
    std::string previous;
    for (auto &[name, digest] : resources) {
        if (progress && !progress(0)) {
            return {};
        }
        if (name == previous) {
            return {}; // case collisions resolve differently across platforms
        }
        previous = name;
        list.updateU64(name.size());
        list.update(name);
        list.updateU64(digest);
    }
    result.modules = list.value();
    if (progress && !progress(0)) {
        return {};
    }
    result.present = true;
    if (!cachePath.empty() && (cacheDirty || nextCache.size() != priorCache.size())) {
        saveDigestCache(cachePath, rootKey, nextCache);
    }
    return result;
}

std::string describeFingerprint(const Fingerprint &f) {
    if (!f.present) {
        return "absent";
    }
    return "key=" + hex(f.key) + " modules=" + hex(f.modules) + " tlk=" + hex(f.tlk);
}

bool installsCompatible(const Fingerprint &a, const Fingerprint &b) {
    return a.present && b.present && a.key == b.key && a.modules == b.modules;
}

bool tlkDiffers(const Fingerprint &a, const Fingerprint &b) {
    return a.present && b.present && a.tlk != b.tlk;
}

std::string fingerprintDifference(const Fingerprint &a, const Fingerprint &b) {
    if (!a.present || !b.present) {
        return "missing, unreadable or ambiguous resources";
    }
    if (a.key != b.key) {
        return "key";
    }
    if (a.modules != b.modules) {
        return "modules";
    }
    if (a.tlk != b.tlk) {
        return "tlk";
    }
    return "";
}

} // namespace net

} // namespace reone
