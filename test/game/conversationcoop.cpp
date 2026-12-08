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

// Co-op fork: the conversation's co-op hooks (gui/conversationcoop.cpp):
// fixed-step timing, the client's replica and the harness API. Upstream's
// conversation rules are tested in conversation.cpp.

#include <gmock/gmock.h>
#include <gtest/gtest.h>

#include "../fixtures/engine.h"
#include "../fixtures/game.h"

#include "reone/audio/clip.h"
#include "reone/audio/mixer.h"
#include "reone/audio/source.h"
#include "reone/game/console.h"
#include "reone/game/game.h"
#include "reone/game/gui/conversation.h"
#include "reone/game/gui/dialog.h"
#include "reone/resource/dialog.h"

using namespace reone;
using namespace reone::game;
using namespace reone::resource;
using namespace testing;

namespace {

class StubConsole : public IConsole, boost::noncopyable {
public:
    void registerCommand(std::string name, std::string description, CommandHandler handler) override {}
    void printLine(const std::string &text) override {}
};

class CoopTestConversation : public Conversation {
public:
    CoopTestConversation(Game &game, ServicesView &services) :
        Conversation(game, services) {
    }

    int entryEndCount() const { return _entryEndCount; }
    int withdrawnCount() const { return _withdrawnCount; }
    int finishCount() const { return _finishCount; }

protected:
    void setReplyLines(std::vector<std::string> lines) override {}
    void setMessage(std::string message) override {}
    void onEntryEnded() override { ++_entryEndCount; }
    void onReplicaRepliesWithdrawn() override { ++_withdrawnCount; }
    void onFinish() override { ++_finishCount; }

private:
    int _entryEndCount {0};
    int _withdrawnCount {0};
    int _finishCount {0};
};

// The real dialog screen, its layout's controls left unbound.
class LayoutTestDialogGUI : public DialogGUI {
public:
    using DialogGUI::DialogGUI;

private:
    void onGUILoaded() override {}
};

// Entry 0 (one second) lists reply 0 ("Continue"), which leads to entry 1.
std::shared_ptr<Dialog> makeDialog() {
    auto dialog = std::make_shared<Dialog>();
    dialog->resRef = "coop_test";
    Dialog::EntryReplyLink startLink;
    startLink.index = 0;
    dialog->startEntries.push_back(startLink);
    dialog->entries.resize(2);
    dialog->replies.resize(1);
    dialog->entries[0].text = "first";
    dialog->entries[0].delay = 1;
    Dialog::EntryReplyLink replyLink;
    replyLink.index = 0;
    dialog->entries[0].replies.push_back(replyLink);
    dialog->replies[0].text = "Continue";
    Dialog::EntryReplyLink secondLink;
    secondLink.index = 1;
    dialog->replies[0].entries.push_back(secondLink);
    dialog->entries[1].text = "second";
    dialog->entries[1].delay = 100;
    return dialog;
}

class ConversationCoopTest : public Test {
protected:
    void SetUp() override {
        _engine.init();
        _game = std::make_unique<Game>(GameID::KotOR, std::filesystem::path {}, _engine.options(), _engine.services(), _console);
        TestGameModule::letConversationsSpeak(*_game);
        _game->initLocalServices();
        _conversation = std::make_unique<CoopTestConversation>(*_game, _engine.services());
    }

    TestEngine _engine;
    StubConsole _console;
    std::unique_ptr<Game> _game;
    std::unique_ptr<CoopTestConversation> _conversation;
};

} // namespace

TEST_F(ConversationCoopTest, with_fixed_step_timing_only_the_simulation_step_ends_an_entry) {
    _conversation->setFixedStepTiming(true);
    _conversation->start(makeDialog(), nullptr);

    _conversation->update(5.0f); // a frame: GUI animation only
    EXPECT_EQ(0, _conversation->entryEndCount());
    EXPECT_FALSE(_conversation->isReplyListShown());

    _conversation->updateSimulation(1.0f);
    EXPECT_EQ(1, _conversation->entryEndCount());
    EXPECT_TRUE(_conversation->isReplyListShown());
}

TEST_F(ConversationCoopTest, pick_reply_at_row_takes_a_listed_reply_and_refuses_others) {
    _conversation->start(makeDialog(), nullptr);
    EXPECT_FALSE(_conversation->pickReplyAtRow(0)); // the entry still shows
    _conversation->updateSimulation(1.0f);
    EXPECT_FALSE(_conversation->pickReplyAtRow(1));
    EXPECT_TRUE(_conversation->pickReplyAtRow(0));
    EXPECT_EQ(1, _conversation->currentEntryIndex());
}

TEST_F(ConversationCoopTest, a_normal_end_is_recorded) {
    _conversation->start(makeDialog(), nullptr);
    _conversation->updateSimulation(1.0f);
    ASSERT_TRUE(_conversation->pickReplyAtRow(0));
    _conversation->updateSimulation(100.0f); // entry 1 lists no reply: the end
    ASSERT_FALSE(_conversation->isRunning());
    ASSERT_EQ(1u, _conversation->endHistory().size());
    EXPECT_EQ("coop_test", _conversation->endHistory().back().dialog);
    EXPECT_EQ(1, _conversation->endHistory().back().entry);
    EXPECT_TRUE(_conversation->endHistory().back().normal);
    EXPECT_EQ(_game->tickCount(), _conversation->endHistory().back().tick);
}

TEST_F(ConversationCoopTest, a_replica_runs_no_timing_and_a_left_press_does_not_skip) {
    _conversation->startReplica(makeDialog(), nullptr);
    _conversation->showReplicaEntry(0, {}, false);
    EXPECT_TRUE(_conversation->handle(input::Event::newMouseButtonDown(input::MouseButtonEvent(input::MouseButton::Left, true, 1, 0, 0))));
    _conversation->update(10.0f);
    _conversation->updateSimulation(10.0f);
    EXPECT_EQ(0, _conversation->currentEntryIndex());
    EXPECT_EQ(0, _conversation->entryEndCount());

    // The host's entry ends: its replies are shown, not picked.
    _conversation->showReplicaEntry(0, {0}, true);
    EXPECT_EQ(1, _conversation->entryEndCount());
    EXPECT_TRUE(_conversation->isReplyListShown());
    EXPECT_EQ(0, _conversation->currentEntryIndex());

    _conversation->endReplica();
    EXPECT_FALSE(_conversation->isReplica());
}

TEST_F(ConversationCoopTest, a_replica_mirrors_the_host_s_placeable_camera_cut) {
    auto dialog = makeDialog();
    dialog->entries[0].cameraAngle = 6;
    dialog->entries[0].cameraId = 20;
    _conversation->startReplica(dialog, nullptr);
    _conversation->showReplicaEntry(0, {0}, false);
    int cameraId = 0;
    ASSERT_EQ(CameraType::Static, _conversation->getCamera(cameraId));
    EXPECT_EQ(20, cameraId);

    // k_pend_ud_cut10 on the host: the cut hides the player's jump.
    _conversation->showReplicaEntry(0, {0}, false, 22);
    ASSERT_EQ(CameraType::Static, _conversation->getCamera(cameraId));
    EXPECT_EQ(22, cameraId);

    // The next entry's own camera, as on the host.
    _conversation->showReplicaEntry(1, {}, false);
    EXPECT_EQ(CameraType::Dialog, _conversation->getCamera(cameraId));
}

TEST_F(ConversationCoopTest, a_placeable_camera_cut_lasts_until_the_next_entry) {
    _conversation->start(makeDialog(), nullptr);
    _conversation->setPlaceableCamera(5);
    int cameraId = 0;
    ASSERT_EQ(CameraType::Static, _conversation->getCamera(cameraId));
    EXPECT_EQ(5, cameraId);
    _conversation->updateSimulation(1.0f);
    ASSERT_TRUE(_conversation->pickReplyAtRow(0));
    EXPECT_FALSE(_conversation->placeableCamera().has_value());
}

// Co-op playtest (K1 end_m01aa, a guest): Trask's medpac hint lists "How do
// I use a medpac?" and "Okay.", and the host's "Okay." ends the conversation.
// The host's pick takes its top panel down (onReplyPicked); the replica never
// picks, so it hears of the host's move on instead, and of the end.
TEST_F(ConversationCoopTest, a_replica_withdraws_the_listed_replies_when_the_host_moves_on) {
    _conversation->startReplica(makeDialog(), nullptr);
    _conversation->showReplicaEntry(0, {0}, false);
    _conversation->showReplicaEntry(0, {0}, true); // the replies are listed
    _conversation->showReplicaEntry(0, {0}, true); // the same state again
    EXPECT_EQ(0, _conversation->withdrawnCount());

    _conversation->showReplicaEntry(1, {}, false); // the host took "Continue"
    EXPECT_EQ(1, _conversation->withdrawnCount());
    EXPECT_EQ(1, _conversation->currentEntryIndex());

    // The host ends the conversation: the replica finishes, as the host's does.
    _conversation->showReplicaEntry(1, {}, true);
    _conversation->endReplica();
    EXPECT_EQ(1, _conversation->finishCount());
    EXPECT_EQ(1, _conversation->withdrawnCount());
}

TEST_F(ConversationCoopTest, a_replica_entry_that_never_listed_replies_withdraws_none) {
    _conversation->startReplica(makeDialog(), nullptr);
    _conversation->showReplicaEntry(0, {0}, false);
    _conversation->showReplicaEntry(1, {}, false); // joined late: no list seen
    EXPECT_EQ(0, _conversation->withdrawnCount());

    // A conversation of the host's in place of the one before starts afresh.
    _conversation->showReplicaEntry(1, {}, true);
    _conversation->startReplica(makeDialog(), nullptr);
    _conversation->showReplicaEntry(0, {0}, false);
    EXPECT_EQ(0, _conversation->withdrawnCount());
    EXPECT_EQ(1, _conversation->finishCount());
}

// Co-op playtest v0.2.17 (a guest): the host skipped cutscene lines and the
// guest heard each skipped line on. A skip on the host stops the voice, ends
// the entry and takes its sole empty reply in one step, so the replica never
// sees the entry end: the next entry is its first word of the skip. An entry
// without a voice of its own left the skipped one playing.
TEST_F(ConversationCoopTest, a_replica_stops_the_voice_of_an_entry_the_host_skipped) {
    auto dialog = makeDialog();
    dialog->entries[0].sound = "voice_first"; // entry 1 has no voice
    auto clip = std::make_shared<audio::AudioClip>();
    auto voice = std::make_shared<audio::AudioSource>(clip);
    voice->startPaused(); // counts as playing: no audio device here
    EXPECT_CALL(_engine.resourceModule().audioClips(), get("voice_first")).WillOnce(Return(clip));
    EXPECT_CALL(static_cast<audio::MockAudioMixer &>(_engine.services().audio.mixer),
                play(_, audio::AudioType::Voice, _, _, _, _, _, _))
        .WillOnce(Return(voice));

    _conversation->startReplica(dialog, nullptr);
    _conversation->showReplicaEntry(0, {0}, false);
    ASSERT_TRUE(voice->isPlaying());

    _conversation->showReplicaEntry(1, {}, false); // the host skipped entry 0
    EXPECT_FALSE(voice->isPlaying());
    _conversation->endReplica();
}

// The dialog screen adds its letterbox and top panel to its layout. A screen
// made again (a guest joining again) shared the cached layout with the one
// before, whose top panel stayed on it, up, over every later conversation.
TEST_F(ConversationCoopTest, every_dialog_screen_loads_a_layout_of_its_own) {
    auto &guis = _engine.guiModule().guis();
    EXPECT_CALL(guis, get(_, _)).Times(0);
    std::vector<std::shared_ptr<gui::IGUI>> layouts;
    EXPECT_CALL(guis, load(_, _)).Times(2).WillRepeatedly(Invoke([&layouts](const std::string &, std::function<void(gui::IGUI &)>) {
        auto layout = std::make_shared<NiceMock<gui::MockGUI>>();
        layouts.push_back(layout);
        return std::shared_ptr<gui::IGUI>(layout);
    }));

    LayoutTestDialogGUI first(*_game, _engine.services());
    first.init();
    LayoutTestDialogGUI second(*_game, _engine.services());
    second.init();

    ASSERT_EQ(2u, layouts.size());
    EXPECT_NE(layouts[0], layouts[1]);
}
