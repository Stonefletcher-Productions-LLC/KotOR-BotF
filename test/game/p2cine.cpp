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

// P2-Cine (playtest 1b items 1, 2, 11, 19): movie audio, dialog camera shots,
// the camera a node uses, and who a speaker faces. Behaviour notes:
// eval/spec/p2_cine.md.

#include <gmock/gmock.h>
#include <gtest/gtest.h>

#include "../fixtures/audio.h"
#include "../fixtures/engine.h"
#include "../fixtures/game.h"
#include "../fixtures/movie.h"
#include "../fixtures/scene.h"

#include "reone/audio/clip.h"
#include "reone/audio/source.h"
#include "reone/game/game.h"
#include "reone/game/gui/dialog.h"
#include "reone/game/object/area.h"
#include "reone/game/object/camera/dialog.h"
#include "reone/game/object/creature.h"
#include "reone/game/object/module.h"
#include "reone/game/party.h"
#include "reone/movie/movie.h"
#include "reone/resource/dialog.h"


using namespace reone;
using namespace reone::audio;
using namespace reone::game;
using namespace reone::resource;
using namespace testing;

namespace {

std::shared_ptr<AudioClip> makeClip() {
    auto clip = std::make_shared<AudioClip>();
    AudioClip::Frame frame;
    frame.sampleRate = 100;
    frame.samples.resize(100);
    clip->add(std::move(frame));
    return clip;
}

// --- Item 1: movie audio -----------------------------------------------------

TEST(P2CineMovie, finishing_a_movie_releases_its_audio) {
    TestEngine engine;
    engine.init();
    auto &mixer = static_cast<MockAudioMixer &>(engine.services().audio.mixer);
    std::weak_ptr<AudioSource> played;
    EXPECT_CALL(mixer, play(_, AudioType::Movie, _, _, _, _, _, _))
        .WillOnce(Invoke([&played](std::shared_ptr<AudioClip> clip, AudioType, std::optional<int>, float, bool, std::optional<glm::vec3>, std::optional<SoundDistances>, std::optional<float>) {
            auto source = std::make_shared<AudioSource>(std::move(clip));
            played = source;
            return source;
        }));
    movie::Movie movie(engine.services().graphics, mixer);
    movie.setAudioClip(makeClip());
    movie.init();
    // The sound starts with the picture, on the first update.
    movie.update(0.0f);
    ASSERT_FALSE(played.expired());

    movie.finish();

    // The movie no longer holds (or plays) the source it started.
    EXPECT_TRUE(movie.isFinished());
    EXPECT_TRUE(played.expired());
}

TEST(P2CineMovie, destroying_a_movie_releases_its_audio) {
    TestEngine engine;
    engine.init();
    auto &mixer = static_cast<MockAudioMixer &>(engine.services().audio.mixer);
    std::weak_ptr<AudioSource> played;
    EXPECT_CALL(mixer, play(_, AudioType::Movie, _, _, _, _, _, _))
        .WillOnce(Invoke([&played](std::shared_ptr<AudioClip> clip, AudioType, std::optional<int>, float, bool, std::optional<glm::vec3>, std::optional<SoundDistances>, std::optional<float>) {
            auto source = std::make_shared<AudioSource>(std::move(clip));
            played = source;
            return source;
        }));
    {
        movie::Movie movie(engine.services().graphics, mixer);
        movie.setAudioClip(makeClip());
        movie.init();
        movie.update(0.0f);
        ASSERT_FALSE(played.expired());
    }
    EXPECT_TRUE(played.expired());
}

TEST(P2CineMovie, a_click_during_a_movie_finishes_it) {
    TestEngine engine;
    engine.init();
    StubConsole console;
    Game game(GameID::KotOR, "", engine.options(), engine.services(), console);
    auto movie = std::make_shared<NiceMock<movie::MockMovie>>();
    EXPECT_CALL(engine.resourceModule().movies(), get("skip_me")).WillOnce(Return(movie));
    game.playVideo("skip_me");
    ASSERT_TRUE(game.movie());

    EXPECT_CALL(*movie, finish()).Times(1);
    game.handle(input::Event::newMouseButtonDown({input::MouseButton::Left, true, 1, 10, 10}));
}

// Issue #164: the host's opening crawl flashed. A movie started during a
// frame, after that frame's movie update (in a tick, or as the one before it
// ends), was drawn before it had a picture. It now gets its first picture,
// with no time passed, before the frame is drawn.
TEST(P2CineMovie, a_movie_started_during_a_frame_has_its_first_picture_before_it_is_drawn) {
    TestEngine engine;
    engine.init();
    StubConsole console;
    Game game(GameID::KotOR, "", engine.options(), engine.services(), console);
    auto first = std::make_shared<NiceMock<movie::MockMovie>>();
    auto second = std::make_shared<NiceMock<movie::MockMovie>>();
    ON_CALL(*first, isFinished()).WillByDefault(Return(true));
    EXPECT_CALL(engine.resourceModule().movies(), get("first")).WillOnce(Return(first));
    EXPECT_CALL(engine.resourceModule().movies(), get("second")).WillOnce(Return(second));
    game.queueMovie("first", true);
    game.queueMovie("second", true);
    ASSERT_TRUE(game.playMovieQueue());

    {
        ::testing::InSequence order;
        EXPECT_CALL(*first, update(0.1f)).Times(1);
        EXPECT_CALL(*second, update(0.0f)).Times(1);
        EXPECT_CALL(*second, render()).Times(1);
    }
    game.update(0.1f); // the first ends; the second starts in this frame
    ASSERT_EQ(second, game.movie());
    game.render();

    EXPECT_CALL(*second, update(0.1f)).Times(1);
    game.update(0.1f);
}

} // namespace

// Retired (testaudit): the dialog camera and DialogGUI shot tests tested our DialogCamera shot API
// (Angle, Shot, frame, chooseSide, lineEntersBox) and DialogGUI internals; upstream's DialogCamera
// replaces them. The 18 tests are in 041fcd3dc:test/game/p2cine.cpp:
//   P2CineCamera.close_up_frames_the_speaker_from_half_a_metre_towards_the_listener
//   P2CineCamera.close_up_range_moves_the_camera_out_and_up
//   P2CineCamera.wide_shot_stands_off_the_line_at_one_and_a_half_times_the_separation
//   P2CineCamera.over_the_shoulder_sits_behind_the_listener
//   P2CineCamera.hold_keeps_the_camera_and_looks_at_the_speaker
//   P2CineCamera.a_blocked_shot_falls_back_to_the_close_up
//   P2CineCamera.coincident_anchors_still_frame_a_close_up
//   P2CineDialogTest.a_talk_node_in_a_camera_model_conversation_uses_the_dialog_camera
//   P2CineDialogTest.a_camera_animation_needs_a_camera_model
//   P2CineDialogTest.automatic_angles_walk_the_table_and_wrap
//   P2CineDialogTest.an_empty_listener_is_the_player_then_whoever_spoke_last
//   P2CineDialogTest.a_speaker_stops_talking_when_another_speaks_after_a_reply_and_when_it_ends
//   P2CineDialogTest.npcs_talking_to_each_other_do_not_turn_the_player
//   P2CineDialogTest.orientation_and_head_follow_locks
//   P2CineObstruction.a_door_leaf_between_speaker_and_eye_blocks_the_shot
//   P2CineObstruction.a_box_beyond_the_eye_or_beside_the_line_does_not_block
//   P2CineObstruction.a_box_around_the_speaker_does_not_block
//   P2CineObstruction.a_low_box_under_a_head_height_line_does_not_block
