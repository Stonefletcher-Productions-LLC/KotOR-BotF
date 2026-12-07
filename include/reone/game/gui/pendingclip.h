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

#include <memory>
#include <string>

#include "reone/resource/provider/audioclips.h"

namespace reone {

namespace game {

/**
 * One audio clip asked for off the main thread (IAudioClips::getInBackground)
 * and waited for a frame at a time.
 *
 * For a sound nothing in the simulation waits on. A co-op guest's copy of the
 * host's conversation is one: the host times the line, the guest only plays
 * it. Decoded where it was asked for, each new line cost the guest's frame
 * the whole decode of its voice: 10 to 100 ms a line (playtest 2026-12-06).
 *
 * At most one clip waits: asking for another, or cancel(), forgets the one
 * before, which then never plays.
 */
class PendingClip {
public:
    /**
     * Asks for \p resRef. Returns the clip when it is there already (cached,
     * or the provider has no background path); otherwise returns nullptr and,
     * if it is being decoded, waits for it: poll() gives it once.
     */
    std::shared_ptr<audio::AudioClip> request(resource::IAudioClips &clips, const std::string &resRef) {
        _resRef.clear();
        if (resRef.empty()) {
            return nullptr;
        }
        bool pending = false;
        auto clip = clips.getInBackground(resRef, pending);
        if (pending) {
            _resRef = resRef;
            return nullptr;
        }
        return clip;
    }

    /**
     * The clip waited for, once, when its decode has finished; nullptr while
     * it has not, when nothing is waited for, and when the decode gave no clip.
     */
    std::shared_ptr<audio::AudioClip> poll(resource::IAudioClips &clips) {
        if (_resRef.empty()) {
            return nullptr;
        }
        bool pending = false;
        auto clip = clips.getInBackground(_resRef, pending);
        if (pending) {
            return nullptr;
        }
        _resRef.clear();
        return clip;
    }

    /** Forgets the clip waited for: it will not be given. */
    void cancel() {
        _resRef.clear();
    }

    bool waiting() const {
        return !_resRef.empty();
    }

    const std::string &resRef() const {
        return _resRef;
    }

private:
    std::string _resRef;
};

} // namespace game

} // namespace reone
