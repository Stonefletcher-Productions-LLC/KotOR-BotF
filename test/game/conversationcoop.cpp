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

#include "reone/game/console.h"
#include "reone/game/game.h"
#include "reone/game/gui/conversation.h"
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

protected:
    void setReplyLines(std::vector<std::string> lines) override {}
    void setMessage(std::string message) override {}
    void onEntryEnded() override { ++_entryEndCount; }

private:
    int _entryEndCount {0};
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
