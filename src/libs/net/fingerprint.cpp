/* Copyright (c) 2026 The reone project contributors */

#include "reone/net/fingerprint.h"

#include <algorithm>
#include <cctype>
#include <chrono>
#include <cstdio>
#include <fstream>
#include <sstream>
#include <system_error>
#include <unordered_map>
#include <vector>

#include "reone/net/bytes.h"

namespace reone {

namespace net {

namespace {

constexpr char kCacheHeader[] = "reone-fp-cache-v1";
constexpr auto kRacyWriteWindow = std::chrono::seconds(2);

struct CachedFileDigest {
    uint64_t size {0};
    int64_t mtimeTicks {0};
    uint64_t digest {0};
};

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
        auto t1 = line.find('\t');
        if (t1 == std::string::npos) continue;
        auto t2 = line.find('\t', t1 + 1);
        if (t2 == std::string::npos) continue;
        auto t3 = line.find('\t', t2 + 1);
        if (t3 == std::string::npos) continue;
        try {
            CachedFileDigest item;
            item.size = std::stoull(line.substr(0, t1));
            item.mtimeTicks = std::stoll(line.substr(t1 + 1, t2 - t1 - 1));
            item.digest = std::stoull(line.substr(t2 + 1, t3 - t2 - 1), nullptr, 16);
            std::string key = line.substr(t3 + 1);
            if (item.digest != 0 && validCacheKey(key)) {
                entries.emplace(std::move(key), item);
            }
        } catch (const std::exception &) {
            // Ignore malformed lines; missing entries simply re-hash from disk.
        }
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
            out << item.size << '\t' << item.mtimeTicks << '\t' << digestHex << '\t' << key << '\n';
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
}

Fingerprint fingerprintInstall(const std::filesystem::path &gamePath,
                               const FingerprintProgress &progress,
                               const std::filesystem::path &cachePath) {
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
    const auto scanStart = std::filesystem::file_time_type::clock::now();
    bool cacheDirty = false;

    auto hashMaybeCached = [&](const std::string &cacheKey, const std::filesystem::path &path) -> uint64_t {
        if (path.empty()) {
            return 0;
        }
        if (cachePath.empty() || !validCacheKey(cacheKey)) {
            return hashFile(path, progress);
        }
        if (progress && !progress(0)) {
            return 0;
        }
        std::error_code sizeEc;
        std::error_code timeEc;
        const uint64_t size = std::filesystem::file_size(path, sizeEc);
        const auto mtime = std::filesystem::last_write_time(path, timeEc);
        const bool safeToCache = !sizeEc && !timeEc && (mtime + kRacyWriteWindow < scanStart);
        const int64_t mtimeTicks = timeEc ? 0 : static_cast<int64_t>(mtime.time_since_epoch().count());
        if (safeToCache) {
            if (auto it = priorCache.find(cacheKey);
                it != priorCache.end() && it->second.size == size && it->second.mtimeTicks == mtimeTicks && it->second.digest != 0) {
                nextCache.emplace(cacheKey, it->second);
                return it->second.digest;
            }
        }
        const uint64_t digest = hashFile(path, progress);
        if (digest != 0 && safeToCache) {
            nextCache.emplace(cacheKey, CachedFileDigest {size, mtimeTicks, digest});
            cacheDirty = true;
        }
        return digest;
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
                auto relative = lower(entry.path().lexically_relative(dir).generic_string());
                auto resourceKey = std::string(name) + "/" + relative;
                auto digest = hashMaybeCached(resourceKey, entry.path());
                if (!digest) {
                    return {}; // unreadable content cannot certify parity
                }
                resources.emplace_back(std::move(resourceKey), digest);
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
                auto digest = hashMaybeCached(name, archive);
                if (!digest) {
                    return {};
                }
                resources.emplace_back(name, digest);
            }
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
