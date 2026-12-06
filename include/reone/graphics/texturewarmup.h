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

namespace reone {

namespace graphics {

/**
 * First-use texture warm-up.
 *
 * glTexImage only hands the pixels to the driver: the driver moves a texture
 * into video memory the first time a draw uses it. A module load uploads
 * hundreds of textures, so the first frame drawn after it paid for all of
 * them at once, waiting in the buffer swap: up to seconds with large texture
 * packs. Each texture given pixels is listed here; warm() draws one pixel
 * with each listed texture into a 1x1 target of its own and waits for the
 * GPU, so that the work is done while the loading screen is still up.
 * Nothing it draws reaches the screen, and the GL state it touches is put
 * back as it was.
 *
 * Main thread only, like every GL call.
 */
namespace texturewarmup {

/**
 * On by default. Off for an engine that never draws (a dedicated host):
 * nothing is listed and warm() does nothing.
 */
void setEnabled(bool enabled);
bool enabled();

/** A texture was given pixels (glTexImage) under this target and name. */
void noteUploaded(uint32_t target, uint32_t name);

/** The texture of this name was deleted. */
void noteDeleted(uint32_t name);

/** Textures given pixels since the last warm(). */
size_t pendingCount();

/**
 * Draws with every pending texture, then waits for the GPU (glFinish).
 * Returns how many textures were drawn with; none pending does nothing.
 */
size_t warm();

/** Forgets the pending textures and frees the warm-up's own GL objects. */
void reset();

} // namespace texturewarmup

} // namespace graphics

} // namespace reone
