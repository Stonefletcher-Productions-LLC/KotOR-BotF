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

#include <string>

namespace reone {

namespace game {

/**
 * An object's or item's name as it is shown (ours). Strings::getText keeps a
 * talk-table string's "{...}" notes, as upstream wants; dialogue drops them
 * as it parses its tokens (Game::parseTokens), but names reach the screen
 * from LocStrings as they are, and TSL's object and item names carry such
 * notes ("Kreia{Temp}"). A shown name drops each note, an unclosed one to the
 * end, and the blanks it leaves at the name's ends; "{{", the escape for a
 * brace, is kept as written. A name with no note is returned as it is.
 */
inline std::string displayName(const std::string &name) {
    if (name.find('{') == std::string::npos) {
        return name;
    }
    std::string result;
    result.reserve(name.size());
    bool dropped = false;
    size_t i = 0;
    while (i < name.size()) {
        const char c = name[i];
        if (c != '{') {
            result += c;
            ++i;
            continue;
        }
        if (i + 1 < name.size() && name[i + 1] == '{') {
            result.append("{{");
            i += 2;
            continue;
        }
        dropped = true;
        const size_t close = name.find('}', i + 1);
        i = close == std::string::npos ? name.size() : close + 1;
    }
    if (!dropped) {
        return result;
    }
    const size_t first = result.find_first_not_of(' ');
    if (first == std::string::npos) {
        return std::string();
    }
    const size_t last = result.find_last_not_of(' ');
    return result.substr(first, last - first + 1);
}

} // namespace game

} // namespace reone
