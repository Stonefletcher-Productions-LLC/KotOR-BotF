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

// Adapted from modawan/reone, glsl/f_oit_projbeam.glsl (upstream #356):
// https://github.com/modawan/reone/blob/a8e0fa927f0802ac320f2895e829da72807ee1ee/glsl/f_oit_projbeam.glsl

#include "u_globals.glsl"
#include "u_locals.glsl"

#include "i_oit.glsl"

// A projected beam (upstream #356): the silhouette shadow volume of a mesh,
// in a flat translucent colour.

layout(location = 0) out vec4 fragColor1;
layout(location = 1) out vec4 fragColor2;

void main() {
    float alpha = uColor.a;
    if (alpha == 0.0) {
        discard;
    }
    float w = OIT_weight(gl_FragCoord.z, alpha);
    fragColor1 = vec4(uColor.rgb * w, alpha);
    fragColor2 = vec4(w, 0.0, 0.0, 0.0);
}
