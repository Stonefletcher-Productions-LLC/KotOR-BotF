/*
 * Copyright (c) 2026 The reone project contributors
 *
 * This program is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program.  If not, see <https://www.gnu.org/licenses/>.
 */

#include "reone/system/memoryutil.h"

#include <cctype>
#include <cstring>
#include <fstream>
#include <iomanip>
#include <limits>
#include <locale>
#include <sstream>
#include <string>

#if defined(_WIN32)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <psapi.h>
#elif defined(__APPLE__)
#include <mach/mach.h>
#endif

namespace reone {

namespace {

std::optional<uint64_t> parseProcStatusKiB(const std::string &line, const char *key) {
    const size_t keyLen = std::strlen(key);
    if (line.size() < keyLen || line.compare(0, keyLen, key) != 0) {
        return std::nullopt;
    }
    size_t pos = keyLen;
    while (pos < line.size() && std::isspace(static_cast<unsigned char>(line[pos]))) {
        ++pos;
    }
    if (pos >= line.size() || !std::isdigit(static_cast<unsigned char>(line[pos]))) {
        return std::nullopt;
    }
    uint64_t value = 0;
    while (pos < line.size() && std::isdigit(static_cast<unsigned char>(line[pos]))) {
        const uint64_t digit = static_cast<uint64_t>(line[pos] - '0');
        if (value > (std::numeric_limits<uint64_t>::max() - digit) / 10) {
            return std::nullopt;
        }
        value = value * 10 + digit;
        ++pos;
    }
    if (value > std::numeric_limits<uint64_t>::max() / 1024ULL) {
        return std::nullopt;
    }
    return value * 1024ULL;
}

std::string formatMegabytes(const std::optional<uint64_t> &bytes) {
    if (!bytes) {
        return "n/a";
    }
    std::ostringstream out;
    out.imbue(std::locale::classic());
    out << std::fixed << std::setprecision(1)
        << (static_cast<double>(*bytes) / (1024.0 * 1024.0));
    return out.str();
}

} // namespace

ProcessMemoryUsage parseLinuxProcStatusMemory(const std::string &statusText) {
    ProcessMemoryUsage usage;
    std::istringstream stream(statusText);
    std::string line;
    while (std::getline(stream, line)) {
        if (!usage.workingSetBytes) {
            if (auto rss = parseProcStatusKiB(line, "VmRSS:")) {
                usage.workingSetBytes = rss;
            }
        }
        if (!usage.privateBytes) {
            if (auto anon = parseProcStatusKiB(line, "RssAnon:")) {
                usage.privateBytes = anon;
            }
        }
        if (usage.workingSetBytes && usage.privateBytes) {
            break;
        }
    }
    return usage;
}

ProcessMemoryUsage currentProcessMemory() {
    ProcessMemoryUsage usage;
#if defined(_WIN32)
    PROCESS_MEMORY_COUNTERS_EX counters {};
    counters.cb = sizeof(counters);
    if (GetProcessMemoryInfo(GetCurrentProcess(),
                             reinterpret_cast<PROCESS_MEMORY_COUNTERS *>(&counters),
                             sizeof(counters))) {
        usage.workingSetBytes = static_cast<uint64_t>(counters.WorkingSetSize);
        usage.privateBytes = static_cast<uint64_t>(counters.PrivateUsage);
    }
#elif defined(__linux__)
    std::ifstream file("/proc/self/status");
    if (file) {
        std::ostringstream buffer;
        buffer << file.rdbuf();
        usage = parseLinuxProcStatusMemory(buffer.str());
    }
#elif defined(__APPLE__)
    mach_task_basic_info info {};
    mach_msg_type_number_t count = MACH_TASK_BASIC_INFO_COUNT;
    if (task_info(mach_task_self(),
                  MACH_TASK_BASIC_INFO,
                  reinterpret_cast<task_info_t>(&info),
                  &count) == KERN_SUCCESS) {
        usage.workingSetBytes = static_cast<uint64_t>(info.resident_size);
    }
#endif
    return usage;
}

std::string formatModuleMemorySummary(const std::string &moduleName, const ModuleMemorySummary &summary) {
    std::ostringstream out;
    out.imbue(std::locale::classic());
    out << "Memory on module '" << moduleName << "': "
        << "privateMB=" << formatMegabytes(summary.process.privateBytes)
        << " workingSetMB=" << formatMegabytes(summary.process.workingSetBytes)
        << " sceneNodes=" << summary.sceneNodes
        << " textures=" << summary.textures
        << "(surface=" << summary.surfaceTextures
        << ",icon=" << summary.iconTextures << ")"
        << " audioClips=" << summary.audioClips
        << " soundSets=" << summary.soundSets
        << " models=" << summary.models
        << " objects=" << summary.objects;
    return out.str();
}

} // namespace reone
