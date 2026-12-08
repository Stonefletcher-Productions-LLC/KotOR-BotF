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

#include <cstdint>
#include <string>

#include <gtest/gtest.h>

#include "reone/system/memoryutil.h"

using namespace reone;

TEST(MemoryUtil, format_module_memory_summary_includes_all_fields) {
    ModuleMemorySummary summary;
    summary.process.privateBytes = 512ULL * 1024ULL * 1024ULL;
    summary.process.workingSetBytes = 1024ULL * 1024ULL * 1024ULL + 512ULL * 1024ULL;
    summary.sceneNodes = 142;
    summary.textures = 312;
    summary.surfaceTextures = 48;
    summary.iconTextures = 19;
    summary.audioClips = 24;
    summary.soundSets = 6;
    summary.models = 41;
    summary.objects = 18;

    EXPECT_EQ(
        "Memory on module 'tar_m02aa': privateMB=512.0 workingSetMB=1024.5 sceneNodes=142 "
        "textures=312(surface=48,icon=19) audioClips=24 soundSets=6 models=41 objects=18",
        formatModuleMemorySummary("tar_m02aa", summary));
}

TEST(MemoryUtil, format_module_memory_summary_uses_na_when_os_memory_unavailable) {
    ModuleMemorySummary summary;
    summary.sceneNodes = 3;
    summary.textures = 10;
    summary.surfaceTextures = 2;
    summary.iconTextures = 1;
    summary.audioClips = 4;
    summary.soundSets = 5;
    summary.models = 6;
    summary.objects = 7;

    EXPECT_EQ(
        "Memory on module 'end_m01aa': privateMB=n/a workingSetMB=n/a sceneNodes=3 "
        "textures=10(surface=2,icon=1) audioClips=4 soundSets=5 models=6 objects=7",
        formatModuleMemorySummary("end_m01aa", summary));
}

TEST(MemoryUtil, parse_linux_proc_status_extracts_rss_and_private_anon) {
    const std::string status =
        "Name:\treone\n"
        "VmPeak:\t  204800 kB\n"
        "VmSize:\t  190000 kB\n"
        "VmRSS:\t  102400 kB\n"
        "RssAnon:\t   81920 kB\n"
        "RssFile:\t   20480 kB\n";

    const ProcessMemoryUsage usage = parseLinuxProcStatusMemory(status);
    ASSERT_TRUE(usage.workingSetBytes.has_value());
    ASSERT_TRUE(usage.privateBytes.has_value());
    EXPECT_EQ(102400ULL * 1024ULL, *usage.workingSetBytes);
    EXPECT_EQ(81920ULL * 1024ULL, *usage.privateBytes);
}

TEST(MemoryUtil, parse_linux_proc_status_handles_missing_and_malformed_lines) {
    const ProcessMemoryUsage empty = parseLinuxProcStatusMemory("");
    EXPECT_FALSE(empty.workingSetBytes.has_value());
    EXPECT_FALSE(empty.privateBytes.has_value());

    const ProcessMemoryUsage malformed = parseLinuxProcStatusMemory(
        "VmRSS:\tnot-a-number kB\n"
        "RssAnon:\t4096 kB\n");
    EXPECT_FALSE(malformed.workingSetBytes.has_value());
    ASSERT_TRUE(malformed.privateBytes.has_value());
    EXPECT_EQ(4096ULL * 1024ULL, *malformed.privateBytes);
}

TEST(MemoryUtil, current_process_memory_reports_working_set_on_supported_platforms) {
    const ProcessMemoryUsage usage = currentProcessMemory();
#if defined(_WIN32) || defined(__linux__) || defined(__APPLE__)
    ASSERT_TRUE(usage.workingSetBytes.has_value());
    EXPECT_GT(*usage.workingSetBytes, 0ULL);
#endif
#if defined(_WIN32)
    ASSERT_TRUE(usage.privateBytes.has_value());
    EXPECT_GT(*usage.privateBytes, 0ULL);
#endif
}
