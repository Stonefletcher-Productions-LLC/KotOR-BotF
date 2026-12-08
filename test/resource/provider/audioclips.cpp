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

/**
 * Where a streamed asset is resolved from.
 *
 * The streaming directories are not part of the Odyssey raw lookup order, so
 * this precedence belongs to the streaming subsystem rather than to a bucket.
 */

#include <atomic>
#include <chrono>
#include <future>
#include <thread>

#include <gtest/gtest.h>

#include "reone/audio/clip.h"
#include "reone/resource/container.h"
#include "reone/resource/format/erfwriter.h"
#include "reone/resource/provider/audioclips.h"
#include "reone/resource/replacementresources.h"
#include "reone/resource/replacements.h"
#include "reone/resource/resources.h"
#include "reone/system/stream/memoryoutput.h"
#include "reone/system/stringbuilder.h"

#include "../../fixtures/archive.h"

using namespace reone;
using namespace reone::resource;
using namespace reone::test;

namespace {

/// A one-sample mono WAV whose sample rate identifies the source it came from.
ByteBuffer wavBytes(uint32_t sampleRate) {
    std::string rate;
    for (int i = 0; i < 4; ++i) {
        rate.push_back(static_cast<char>((sampleRate >> (8 * i)) & 0xff));
    }
    auto data = StringBuilder()
                    .append("RIFF")
                    .append("\x00\x00\x00\x00", 4)
                    .append("WAVE")
                    .append("fmt ")
                    .append("\x10\x00\x00\x00", 4)
                    .append("\x01\x00", 2)
                    .append("\x01\x00", 2)
                    .append(rate.data(), 4)
                    .append("\x00\x00\x00\x00", 4)
                    .append("\x00\x00", 2)
                    .append("\x08\x00", 2)
                    .append("data")
                    .append("\x02\x00\x00\x00", 4)
                    .append("\xff\x7f", 2)
                    .string();
    return ByteBuffer(data.begin(), data.end());
}

ByteBuffer erfWith(const std::string &resRef, ResType type, ByteBuffer data) {
    ErfWriter writer;
    writer.add(ErfWriter::Resource {resRef, type, std::move(data)});
    ByteBuffer buffer;
    MemoryOutputStream stream(buffer);
    writer.save(ErfWriter::FileType::ERF, stream);
    return buffer;
}

constexpr uint32_t kStreamRate = 22050;
constexpr uint32_t kOrdinaryRate = 44100;

} // namespace

TEST(AudioClips, resolves_a_streamed_asset_from_the_streaming_location_first) {
    // A retail K2 installation ships hundreds of voice lines in both the
    // streaming directories and the key tables. The streamed copy is the one
    // that must play, so an ordinary source may not take its place.
    Resources ordinary;
    Resources streams;
    ordinary.addMemERF(erfWith("vo", ResType::Wav, wavBytes(kOrdinaryRate)), ResourceOwner::Global);
    streams.addMemERF(erfWith("vo", ResType::Wav, wavBytes(kStreamRate)), ResourceOwner::Global);

    AudioClips clips(ordinary, streams);
    auto clip = clips.get("vo");

    ASSERT_TRUE(static_cast<bool>(clip));
    ASSERT_EQ(1, clip->getFrameCount());
    EXPECT_EQ(kStreamRate, clip->getFrame(0).sampleRate);
}

TEST(AudioClips, falls_back_to_ordinary_resources_for_anything_not_streamed) {
    Resources ordinary;
    Resources streams;
    ordinary.addMemERF(erfWith("sfx", ResType::Wav, wavBytes(kOrdinaryRate)), ResourceOwner::Global);

    AudioClips clips(ordinary, streams);
    auto clip = clips.get("sfx");

    ASSERT_TRUE(static_cast<bool>(clip));
    EXPECT_EQ(kOrdinaryRate, clip->getFrame(0).sampleRate);
}

TEST(AudioClips, reports_a_clip_that_neither_location_holds) {
    Resources ordinary;
    Resources streams;

    AudioClips clips(ordinary, streams);

    EXPECT_FALSE(static_cast<bool>(clips.get("missing")));
}

namespace {

/// Writes an archive of one resource into the directory and gives its path.
std::filesystem::path writeStreamArchive(const TmpDir &dir, const std::string &resRef, ResType type, const ByteBuffer &data) {
    auto path = dir.path / "stream.erf";
    writeErf(path, ErfWriter::FileType::ERF, {{resRef, type, std::string(data.begin(), data.end())}});
    return path;
}

/// Cuts the end off an archive: its last resource can no longer be read.
void cutShort(const std::filesystem::path &path) {
    std::filesystem::resize_file(path, std::filesystem::file_size(path) - 4);
}

} // namespace

TEST(AudioClips, does_not_play_the_ordinary_copy_of_a_streamed_clip_that_cannot_be_read) {
    // The streaming location is the authority for what it holds. A streamed
    // copy that is there and cannot be read is a clip that cannot be played,
    // not one to be looked for among the ordinary sources.
    TmpDir dir("reone_test_audio_clips_unreadable_wav");
    auto archive = writeStreamArchive(dir, "vo", ResType::Wav, wavBytes(kStreamRate));
    Resources ordinary;
    Resources streams;
    ordinary.addMemERF(erfWith("vo", ResType::Wav, wavBytes(kOrdinaryRate)), ResourceOwner::Global);
    streams.addERF(archive, ResourceOwner::Global);
    cutShort(archive);

    AudioClips clips(ordinary, streams);

    EXPECT_FALSE(static_cast<bool>(clips.get("vo")));
}

TEST(AudioClips, does_not_play_an_ordinary_copy_in_the_other_format_either) {
    TmpDir dir("reone_test_audio_clips_unreadable_mp3");
    auto archive = writeStreamArchive(dir, "vo", ResType::Mp3, wavBytes(kStreamRate));
    Resources ordinary;
    Resources streams;
    ordinary.addMemERF(erfWith("vo", ResType::Wav, wavBytes(kOrdinaryRate)), ResourceOwner::Global);
    streams.addERF(archive, ResourceOwner::Global);
    cutShort(archive);

    AudioClips clips(ordinary, streams);

    EXPECT_FALSE(static_cast<bool>(clips.get("vo")));
}

TEST(AudioClips, plays_the_streamed_copy_in_the_other_format_when_one_cannot_be_read) {
    // MP3 and WAV are two formats of one clip: the WAV is still tried when
    // the MP3 gives no clip, within the streaming location.
    TmpDir dir("reone_test_audio_clips_unreadable_mp3_streamed_wav");
    auto archive = writeStreamArchive(dir, "vo", ResType::Mp3, wavBytes(kOrdinaryRate));
    Resources ordinary;
    Resources streams;
    streams.addERF(archive, ResourceOwner::Global);
    streams.addMemERF(erfWith("vo", ResType::Wav, wavBytes(kStreamRate)), ResourceOwner::Global);
    cutShort(archive);

    AudioClips clips(ordinary, streams);
    auto clip = clips.get("vo");

    ASSERT_TRUE(static_cast<bool>(clip));
    EXPECT_EQ(kStreamRate, clip->getFrame(0).sampleRate);
}

TEST(AudioClips, still_falls_back_to_ordinary_resources_when_the_ordinary_copy_is_what_cannot_be_read) {
    // Nothing streamed: the ordinary MP3 cannot be read, and the ordinary
    // WAV is the clip's other format.
    TmpDir dir("reone_test_audio_clips_unreadable_ordinary_mp3");
    auto archive = writeStreamArchive(dir, "sfx", ResType::Mp3, wavBytes(kStreamRate));
    Resources ordinary;
    Resources streams;
    ordinary.addERF(archive, ResourceOwner::Global);
    ordinary.addMemERF(erfWith("sfx", ResType::Wav, wavBytes(kOrdinaryRate)), ResourceOwner::Global);
    cutShort(archive);

    AudioClips clips(ordinary, streams);
    auto clip = clips.get("sfx");

    ASSERT_TRUE(static_cast<bool>(clip));
    EXPECT_EQ(kOrdinaryRate, clip->getFrame(0).sampleRate);
}

namespace {

class BlockingAudioContainer : public IResourceContainer {
public:
    BlockingAudioContainer(ResourceId id, ByteBuffer data) :
        _id(std::move(id)),
        _data(std::move(data)),
        _allowFinishFuture(_allowFinish.get_future().share()) {
        _ids.insert(_id);
    }

    std::optional<ByteBuffer> findResourceData(const ResourceId &id) const override {
        if (id != _id) {
            return std::nullopt;
        }
        if (!_reported.exchange(true)) {
            _readerThread.set_value(std::this_thread::get_id());
        }
        _allowFinishFuture.wait();
        return _data;
    }

    const std::unordered_set<ResourceId> &resourceIds() const override {
        return _ids;
    }

    std::future<std::thread::id> readerThreadFuture() {
        return _readerThread.get_future();
    }

    void allowFinish() {
        if (!_released.exchange(true)) {
            _allowFinish.set_value();
        }
    }

private:
    ResourceId _id;
    ByteBuffer _data;
    std::unordered_set<ResourceId> _ids;
    mutable std::atomic_bool _reported {false};
    std::atomic_bool _released {false};
    mutable std::promise<std::thread::id> _readerThread;
    std::promise<void> _allowFinish;
    std::shared_future<void> _allowFinishFuture;
};

struct UnblockGuard {
    BlockingAudioContainer *container;
    ~UnblockGuard() {
        if (container) {
            container->allowFinish();
        }
    }
};

std::shared_ptr<audio::AudioClip> pollUntilReady(AudioClips &clips, const std::string &key, bool &everPending) {
    everPending = false;
    bool pending = true;
    std::shared_ptr<audio::AudioClip> clip;
    auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(5);
    while (std::chrono::steady_clock::now() < deadline) {
        clip = clips.getInBackground(key, pending);
        if (pending) {
            everPending = true;
        } else {
            return clip;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    ADD_FAILURE() << "Timed out waiting for background clip: " << key;
    return nullptr;
}

void expectSameClip(const audio::AudioClip &expected, const audio::AudioClip &actual) {
    ASSERT_EQ(expected.getFrameCount(), actual.getFrameCount());
    EXPECT_FLOAT_EQ(expected.duration(), actual.duration());
    for (int i = 0; i < expected.getFrameCount(); ++i) {
        EXPECT_EQ(expected.getFrame(i).format, actual.getFrame(i).format);
        EXPECT_EQ(expected.getFrame(i).sampleRate, actual.getFrame(i).sampleRate);
        EXPECT_EQ(expected.getFrame(i).samples, actual.getFrame(i).samples);
    }
}

} // namespace

TEST(AudioClips, background_lookup_reads_off_main_thread_and_matches_synchronous_get) {
    const auto id = ResourceId("mus_async", ResType::Wav);
    auto blocking = std::make_unique<BlockingAudioContainer>(id, wavBytes(kOrdinaryRate));
    auto *blockingPtr = blocking.get();
    auto readerThreadFuture = blockingPtr->readerThreadFuture();

    Resources ordinary;
    Resources streams;
    ordinary.addContainer(std::move(blocking), ResourceSourceForm::Memory, {}, ResourceOwner::Global, std::nullopt);

    Resources syncOrdinary;
    Resources syncStreams;
    syncOrdinary.addMemERF(erfWith("mus_async", ResType::Wav, wavBytes(kOrdinaryRate)), ResourceOwner::Global);
    AudioClips syncClips(syncOrdinary, syncStreams);
    auto syncClip = syncClips.get("mus_async");
    ASSERT_TRUE(static_cast<bool>(syncClip));

    AudioClips clips(ordinary, streams);
    UnblockGuard unblock {blockingPtr};
    bool pending = false;
    auto initial = clips.getInBackground("mus_async", pending);
    EXPECT_FALSE(static_cast<bool>(initial));
    EXPECT_TRUE(pending) << "raw resource read must not block the main thread";

    ASSERT_EQ(std::future_status::ready, readerThreadFuture.wait_for(std::chrono::seconds(5)));
    EXPECT_NE(std::this_thread::get_id(), readerThreadFuture.get());

    blockingPtr->allowFinish();

    bool ignoredPending = false;
    auto asyncClip = pollUntilReady(clips, "mus_async", ignoredPending);
    ASSERT_TRUE(static_cast<bool>(asyncClip));
    expectSameClip(*syncClip, *asyncClip);
    EXPECT_EQ(asyncClip, clips.get("mus_async"));
}

TEST(AudioClips, background_lookup_matches_synchronous_precedence_and_fallback) {
    // Streamed copy wins over ordinary copy.
    {
        Resources ordinary;
        Resources streams;
        ordinary.addMemERF(erfWith("vo", ResType::Wav, wavBytes(kOrdinaryRate)), ResourceOwner::Global);
        streams.addMemERF(erfWith("vo", ResType::Wav, wavBytes(kStreamRate)), ResourceOwner::Global);

        AudioClips syncClips(ordinary, streams);
        AudioClips asyncClips(ordinary, streams);
        auto syncClip = syncClips.get("vo");
        bool everPending = false;
        auto asyncClip = pollUntilReady(asyncClips, "vo", everPending);
        ASSERT_TRUE(static_cast<bool>(syncClip));
        ASSERT_TRUE(static_cast<bool>(asyncClip));
        expectSameClip(*syncClip, *asyncClip);
        EXPECT_EQ(kStreamRate, asyncClip->getFrame(0).sampleRate);
    }

    // Unreadable streamed MP3 blocks ordinary WAV fallback, matching get().
    {
        TmpDir dir("reone_test_audio_clips_bg_unreadable_mp3");
        auto archive = writeStreamArchive(dir, "vo", ResType::Mp3, wavBytes(kStreamRate));
        Resources ordinary;
        Resources streams;
        ordinary.addMemERF(erfWith("vo", ResType::Wav, wavBytes(kOrdinaryRate)), ResourceOwner::Global);
        streams.addERF(archive, ResourceOwner::Global);
        cutShort(archive);

        AudioClips clips(ordinary, streams);
        bool everPending = false;
        EXPECT_FALSE(static_cast<bool>(pollUntilReady(clips, "vo", everPending)));
    }

    // Unreadable ordinary MP3 falls back to ordinary WAV, matching get().
    {
        TmpDir dir("reone_test_audio_clips_bg_ordinary_fallback");
        auto archive = writeStreamArchive(dir, "sfx", ResType::Mp3, wavBytes(kStreamRate));
        Resources ordinary;
        Resources streams;
        ordinary.addERF(archive, ResourceOwner::Global);
        ordinary.addMemERF(erfWith("sfx", ResType::Wav, wavBytes(kOrdinaryRate)), ResourceOwner::Global);
        cutShort(archive);

        AudioClips syncClips(ordinary, streams);
        AudioClips asyncClips(ordinary, streams);
        auto syncClip = syncClips.get("sfx");
        bool everPending = false;
        auto asyncClip = pollUntilReady(asyncClips, "sfx", everPending);
        ASSERT_TRUE(static_cast<bool>(syncClip));
        ASSERT_TRUE(static_cast<bool>(asyncClip));
        expectSameClip(*syncClip, *asyncClip);
    }

    // Missing clip returns immediately without spawning a worker.
    {
        Resources ordinary;
        Resources streams;
        AudioClips clips(ordinary, streams);
        bool pending = true;
        EXPECT_FALSE(static_cast<bool>(clips.getInBackground("missing", pending)));
        EXPECT_FALSE(pending);
    }
}

TEST(AudioClips, background_decode_discards_stale_result_when_source_changes_in_flight) {
    const auto id = ResourceId("vo_swap", ResType::Wav);
    auto blocking = std::make_unique<BlockingAudioContainer>(id, wavBytes(kOrdinaryRate));
    auto *blockingPtr = blocking.get();
    auto readerThreadFuture = blockingPtr->readerThreadFuture();

    auto backend = std::make_unique<Resources>();
    backend->addContainer(std::move(blocking), ResourceSourceForm::Memory, {}, ResourceOwner::Global, std::nullopt);
    ResourceReplacements replacements;
    ReplacementResources ordinary(std::move(backend), replacements);
    Resources streams;

    AudioClips clips(ordinary, streams);
    UnblockGuard unblock {blockingPtr};
    bool pending = false;
    EXPECT_FALSE(static_cast<bool>(clips.getInBackground("vo_swap", pending)));
    ASSERT_TRUE(pending);
    ASSERT_EQ(std::future_status::ready, readerThreadFuture.wait_for(std::chrono::seconds(5)));

    // Replace the resource while the worker is still reading the old copy.
    replacements.replaceResource(id, wavBytes(kStreamRate));
    blockingPtr->allowFinish();

    bool everPending = false;
    auto clip = pollUntilReady(clips, "vo_swap", everPending);
    ASSERT_TRUE(static_cast<bool>(clip));
    EXPECT_EQ(kStreamRate, clip->getFrame(0).sampleRate);
}
