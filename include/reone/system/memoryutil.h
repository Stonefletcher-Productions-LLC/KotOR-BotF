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

#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>

namespace reone {

struct ProcessMemoryUsage {
    std::optional<uint64_t> privateBytes;
    std::optional<uint64_t> workingSetBytes;
};

struct ModuleMemorySummary {
    ProcessMemoryUsage process;
    size_t sceneNodes {0};
    size_t textures {0};
    size_t surfaceTextures {0};
    size_t iconTextures {0};
    size_t audioClips {0};
    size_t soundSets {0};
    size_t models {0};
    size_t objects {0};
};

ProcessMemoryUsage currentProcessMemory();
ProcessMemoryUsage parseLinuxProcStatusMemory(const std::string &statusText);
std::string formatModuleMemorySummary(const std::string &moduleName, const ModuleMemorySummary &summary);

} // namespace reone
