/* Copyright (c) 2026 The reone project contributors */

#include "reone/net/fingerprint.h"

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <fstream>
#include <system_error>
#include <vector>

#include "reone/net/bytes.h"

namespace reone {

namespace net {

namespace {

std::string lower(std::string text) {
    std::transform(text.begin(), text.end(), text.begin(), [](unsigned char c) {
        return static_cast<char>(std::tolower(c));
    });
    return text;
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

Fingerprint fingerprintInstall(const std::filesystem::path &gamePath, const FingerprintProgress &progress) {
    Fingerprint result;
    // The wire field keeps its historical name, but covers installed resource
    // bytes, not just module names/sizes. Equal-sized script edits and Override
    // mods must not silently pass the handshake. Saves/configs are not assets.
    std::vector<std::pair<std::string, uint64_t>> resources;
    try {
        if (progress && !progress(0)) {
            return {};
        }
        result.key = hashFile(findChild(gamePath, "chitin.key", progress), progress);
        result.tlk = hashFile(findChild(gamePath, "dialog.tlk", progress), progress);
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
                auto digest = hashFile(entry.path(), progress);
                if (!digest) {
                    return {}; // unreadable content cannot certify parity
                }
                auto relative = lower(entry.path().lexically_relative(dir).generic_string());
                resources.emplace_back(std::string(name) + "/" + relative, digest);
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
                auto digest = hashFile(archive, progress);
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
