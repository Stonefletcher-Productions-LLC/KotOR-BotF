/*
 * Copyright (c) 2020-2023 The reone project contributors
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

#include "reone/resource/provider/audioclips.h"

#include <chrono>
#include <utility>

#include "reone/audio/clip.h"
#include "reone/audio/format/mp3reader.h"
#include "reone/audio/format/wavreader.h"
#include "reone/resource/resources.h"
#include "reone/system/frameperf.h"
#include "reone/system/stream/memoryinput.h"

using namespace reone::audio;

namespace reone {

namespace resource {

std::optional<Resource> AudioClips::findClipData(
    IResources &resources,
    IResources &streamResources,
    const std::string &resRef,
    ResType type,
    ResourceReads &reads,
    bool &streamedUnreadable) {
    auto id = ResourceId(resRef, type);
    // The streaming directories answer for a streamed asset before the ordinary
    // sources do. The traced engine reaches them by path rather than through
    // raw lookup, so the streaming location is authoritative for what it holds,
    // and retail relies on it: a K2 installation ships hundreds of voice lines
    // in both StreamVoice and the key tables, and the streamed copy is the one
    // that must play.
    //
    // This is the streaming subsystem's own rule, not a bucket. It does mean an
    // ordinary source cannot shadow a streamed asset of the same name, which
    // should be revisited if audio moves onto a path provider.
    //
    // A streamed copy that is there and cannot be read is therefore not
    // answered by an ordinary copy: that would play the copy the streaming
    // location exists to keep from playing. Once the streaming location has
    // failed to give a clip, the ordinary sources are not asked for it in
    // any format.
    auto streamed = reads.readFrom(streamResources, _streamResources, id);
    streamedUnreadable = streamedUnreadable || streamed.unreadable;
    if (streamed.resource || streamedUnreadable) {
        return std::move(streamed.resource);
    }
    return reads.findFrom(resources, _resources, id);
}

namespace {

std::shared_ptr<AudioClip> decodeMp3(ByteBuffer &data) {
    auto stream = MemoryInputStream(data);
    auto reader = Mp3Reader();
    reader.load(stream);
    return reader.stream();
}

std::shared_ptr<AudioClip> decodeWav(ByteBuffer &data) {
    auto stream = MemoryInputStream(data);
    auto mp3ReaderFactory = Mp3ReaderFactory();
    auto reader = WavReader(stream, mp3ReaderFactory);
    reader.load();
    return reader.stream();
}

} // namespace

bool AudioClips::isDecodeCurrent(const DecodedClip &decoded,
                                 std::uint64_t resourcesGeneration,
                                 std::uint64_t streamGeneration) const {
    if (_resources.generation() == resourcesGeneration &&
        _streamResources.generation() == streamGeneration) {
        return true;
    }
    return decoded.reads.current();
}

const DecodedCache<std::string, AudioClip>::Entry &AudioClips::entry(const std::string &key) {
    return _objects.get(key, [this, &key](ResourceReads &reads) {
        auto decoding = _decoding.find(key);
        if (decoding != _decoding.end()) {
            // Asked for synchronously while a background decode runs: wait for it.
            auto pendingDecode = std::move(decoding->second);
            _decoding.erase(decoding);
            auto decoded = pendingDecode.future.get();
            if (isDecodeCurrent(decoded, pendingDecode.resourcesGeneration, pendingDecode.streamGeneration)) {
                reads.add(decoded.reads);
                return std::move(decoded.clip);
            }
        }
        return doGet(key, reads);
    });
}

std::shared_ptr<AudioClip> AudioClips::getInBackground(const std::string &key, bool &pending) {
    pending = false;
    if (auto cached = _objects.find(key)) {
        return cached->value;
    }
    auto decoding = _decoding.find(key);
    if (decoding != _decoding.end()) {
        if (decoding->second.future.wait_for(std::chrono::seconds(0)) != std::future_status::ready) {
            pending = true;
            return nullptr;
        }
        // Take the completed decode. If its sources are still current, cache
        // and return it; otherwise discard it and start a fresh decode below.
        auto pendingDecode = std::move(decoding->second);
        _decoding.erase(decoding);
        auto decoded = pendingDecode.future.get();
        if (isDecodeCurrent(decoded, pendingDecode.resourcesGeneration, pendingDecode.streamGeneration)) {
            return _objects.get(key, [&decoded](ResourceReads &reads) {
                reads.add(decoded.reads);
                return std::move(decoded.clip);
            }).value;
        }
    }

    const auto resourcesGeneration = _resources.generation();
    const auto streamGeneration = _streamResources.generation();
    auto detachedResources = _resources.detached({});
    auto detachedStream = _streamResources.detached({});

    PendingDecode started;
    started.resourcesGeneration = resourcesGeneration;
    started.streamGeneration = streamGeneration;

    if (detachedResources && detachedStream) {
        // Check the in-memory indices before spawning a worker: if neither
        // location holds an MP3 or WAV under this name, record the miss here
        // without touching disk or launching a thread.
        const ResourceId mp3Id(key, ResType::Mp3);
        const ResourceId wavId(key, ResType::Wav);
        if (!_streamResources.locate(mp3Id) && !_resources.locate(mp3Id) &&
            !_streamResources.locate(wavId) && !_resources.locate(wavId)) {
            return entry(key).value;
        }
        // Move both raw byte reads (FileReader::readAt / Storage::readAt are
        // offset-based and thread-safe; detached snapshots own their source
        // lists and keep container shared_ptrs alive across module unloads)
        // and MP3/WAV decoding off the main thread.
        started.future = std::async(
            std::launch::async,
            [this,
             resources = std::move(detachedResources),
             streamResources = std::move(detachedStream),
             key]() {
                DecodedClip decoded;
                decoded.clip = doGetFrom(*resources, *streamResources, key, decoded.reads);
                return decoded;
            });
    } else {
        // Fallback for test doubles that do not implement detached(): read raw
        // bytes here and decode off the main thread.
        ResourceReads reads;
        bool streamedUnreadable = false;
        if (auto mp3 = findClipData(_resources, _streamResources, key, ResType::Mp3, reads, streamedUnreadable)) {
            started.future = std::async(
                std::launch::async,
                [data = std::move(mp3->data), reads = std::move(reads)]() mutable {
                    return DecodedClip {decodeMp3(data), std::move(reads)};
                });
        } else if (auto wav = findClipData(_resources, _streamResources, key, ResType::Wav, reads, streamedUnreadable)) {
            started.future = std::async(
                std::launch::async,
                [data = std::move(wav->data), reads = std::move(reads)]() mutable {
                    return DecodedClip {decodeWav(data), std::move(reads)};
                });
        } else {
            return entry(key).value;
        }
    }

    if (started.future.wait_for(std::chrono::seconds(0)) != std::future_status::ready) {
        _decoding.emplace(key, std::move(started));
        pending = true;
        return nullptr;
    }
    auto decoded = started.future.get();
    if (isDecodeCurrent(decoded, started.resourcesGeneration, started.streamGeneration)) {
        return _objects.get(key, [&decoded](ResourceReads &reads) {
            reads.add(decoded.reads);
            return std::move(decoded.clip);
        }).value;
    }
    return entry(key).value;
}

std::shared_ptr<AudioClip> AudioClips::doGetFrom(
    IResources &resources,
    IResources &streamResources,
    const std::string &resRef,
    ResourceReads &reads) {
    frameperf::Scope perfScope(frameperf::Phase::Resource, resRef);
    std::shared_ptr<AudioClip> clip;
    bool streamedUnreadable = false;
    auto m3pRes = findClipData(resources, streamResources, resRef, ResType::Mp3, reads, streamedUnreadable);
    if (m3pRes) {
        clip = decodeMp3(m3pRes->data);
    }
    // A clip is looked for as an MP3 and then as a WAV: two formats of one
    // clip, not two sources of one resource. The WAV is tried whenever the
    // MP3 gave no clip, whether it is missing, unreadable or does not decode.
    // What the original games do with a damaged audio file has not been
    // observed, so this claims nothing of them.
    if (!clip) {
        auto wavRes = findClipData(resources, streamResources, resRef, ResType::Wav, reads, streamedUnreadable);
        if (wavRes) {
            clip = decodeWav(wavRes->data);
        }
    }
    return clip;
}

std::shared_ptr<AudioClip> AudioClips::doGet(const std::string &resRef, ResourceReads &reads) {
    return doGetFrom(_resources, _streamResources, resRef, reads);
}

} // namespace resource

} // namespace reone
