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

// A companion leading the party hands a conversation to the PC (playtest 2,
// item 28; eval/spec/c11_data.md).

#include <gmock/gmock.h>
#include <gtest/gtest.h>

#include "../fixtures/engine.h"

#include "reone/game/action/movetopoint.h"
#include "reone/game/action/startconversation.h"
#include "reone/game/game.h"
#include "reone/game/object/area.h"
#include "reone/game/object/creature.h"
#include "reone/game/object/module.h"
#include "reone/game/party.h"
#include "reone/resource/2da.h"
#include "reone/resource/gff.h"

using namespace reone;
using namespace reone::game;
using namespace reone::resource;
using namespace testing;

namespace {

class ConversationLeaderTest : public Test {
protected:
    void SetUp() override {
        _engine.init();
        ON_CALL(_engine.sceneModule().graphs(), get(_)).WillByDefault(ReturnRef(_sceneGraph));
        TwoDA::Builder appearance;
        appearance.columns({"modeltype", "walkdist", "rundist", "footsteptype", "envmap", "race", "racetex"});
        appearance.row({"S", "1", "1", "-1", "", "", ""});
        std::shared_ptr<TwoDA> table(appearance.build());
        ON_CALL(_engine.resourceModule().twoDas(), get("appearance")).WillByDefault(Return(table));
        _game = std::make_unique<Game>(GameID::KotOR, "", _engine.options(), _engine.services(), _console);
        _game->initLocalServices(); // upstream runs the leader-changed script on a switch
        _area = _game->newArea();
        TestGameModule::setActiveModuleArea(*_game, _area);

        _pc = addCreature("player", glm::vec3(1.0f, 0.0f, 0.0f));
        _pc->setPC(true); // the only player character: the lead goes back to it
        _game->party().addMember(kNpcPlayer, _pc);
        _game->party().setPlayer(_pc);
        _game->party().setActualPlayer(_pc);

        _carth = addCreature("carth", glm::vec3(5.0f, 5.0f, 0.0f));
        _game->party().addAvailableMember(2, _carth);
        _game->party().addMember(2, _carth);
        _game->party().setPartyLeader(2);
        ASSERT_EQ(_game->party().getLeader(), _carth);
    }

    std::shared_ptr<Creature> addCreature(const std::string &tag, glm::vec3 position, bool partyInteract = false) {
        auto gff = Gff::Builder()
                       .field(Gff::Field::newCExoString("Tag", tag))
                       .field(Gff::Field::newDword("Appearance_Type", 0))
                       .field(Gff::Field::newWord("SoundSetFile", 0xffff))
                       .field(Gff::Field::newByte("BodyBag", 0xff))
                       .field(Gff::Field::newByte("PerceptionRange", 0xff))
                       .field(Gff::Field::newByte("PartyInteract", partyInteract ? 1 : 0))
                       .build();
        auto creature = _game->newCreature();
        creature->deserialize(*gff, SerializedIdentityContext::templateResource());
        // Upstream creatures start as player characters, whose maximum is their level history: these fixtures
        // give NPC records (IsPC 0), so the base hit points count.
        creature->setPC(false);
        creature->setMaxHitPoints(10); // MERGE-NOTE(buildfix): upstream derives the maximum from the base
        creature->setCurrentHitPoints(10);
        creature->setPosition(position);
        _area->add(creature);
        return creature;
    }

    TestEngine _engine;
    StubConsole _console;
    NiceMock<scene::MockSceneGraph> _sceneGraph;
    std::unique_ptr<Game> _game;
    std::shared_ptr<Area> _area;
    std::shared_ptr<Creature> _pc;
    std::shared_ptr<Creature> _carth;
};

} // namespace

// Upstream hands a companion's conversation to the PC in
// StartConversationAction (handOffToPlayer / takeOverFromCompanion) and hands
// control back in Game::finishPostDialogCharacterSwitch; our
// handConversationToPlayer is no longer called. Retired with it (upstream's
// rule, which needs the fade and action pipeline): the hand-off itself, a
// party-interact object, the PC leading, a party member as the other side.
// What stays: control goes back to the companion after the conversation, and
// CancelPostDialogCharacterSwitch leaves the PC in control.

TEST_F(ConversationLeaderTest, control_goes_back_to_the_companion_when_the_conversation_ends) {
    _game->party().setPartyLeader(kNpcPlayer); // as the hand-off leaves it
    ASSERT_EQ(_game->party().getLeader(), _pc);
    _game->setPostDialogCharacterSwitch(_carth);

    _game->finishPostDialogCharacterSwitch();

    EXPECT_EQ(_game->party().getLeader(), _carth);
}

TEST_F(ConversationLeaderTest, cancelled_switch_back_leaves_the_pc_in_control) {
    _game->party().setPartyLeader(kNpcPlayer);
    _game->setPostDialogCharacterSwitch(_carth);

    _game->cancelPostDialogCharacterSwitch(); // CancelPostDialogCharacterSwitch
    _game->finishPostDialogCharacterSwitch();

    EXPECT_EQ(_game->party().getLeader(), _pc);
}

// --- The hand-off's fade ---------------------------------------------------------

namespace {

// Carth, leading, reaches someone with a conversation of their own: the
// screen fades out with the player's input shut off, and the PC takes the
// conversation over once the fade is done.
std::shared_ptr<Creature> handOff(Game &game, Creature &carth, const std::shared_ptr<Creature> &partner) {
    carth.addAction(game.newAction<StartConversationAction>(partner, "", false, ConversationType::Cinematic,
                                                            /*ignoreStartRange=*/true));
    carth.update(0.1f);
    return partner;
}

} // namespace

// The hand-off shut the player's input off, and only the PC taking the
// conversation over gave it back. Cleared during the fade (a script's
// ClearAllActions on the PC), the input stayed shut off for good.
TEST_F(ConversationLeaderTest, a_hand_off_cleared_during_its_fade_gives_the_player_s_input_back) {
    auto partner = addCreature("partner", glm::vec3(6.0f, 5.0f, 0.0f));
    partner->setConversation("partner_dlg");
    _game->setDialogUnderWay(true);
    handOff(*_game, *_carth, partner);
    ASSERT_TRUE(_game->isPlayerInputBlocked()) << "the hand-off's fade";
    ASSERT_EQ(1u, _pc->actions().size());
    ASSERT_EQ(ActionType::StartConversation, _pc->actions().front()->type());

    _pc->clearAllActions(true);

    EXPECT_FALSE(_game->isPlayerInputBlocked());
    EXPECT_FALSE(_game->isDialogUnderWay());
    EXPECT_FALSE(_game->globalFade().dialogPending());
}

// Nor does a hand-off whose admission a conversation that started meanwhile
// replaced keep the input: it completes, and leaves that conversation under
// way, which owns it.
TEST_F(ConversationLeaderTest, a_hand_off_whose_admission_was_replaced_gives_the_input_back_and_leaves_the_conversation) {
    auto partner = addCreature("partner", glm::vec3(6.0f, 5.0f, 0.0f));
    partner->setConversation("partner_dlg");
    _game->setDialogUnderWay(true);
    handOff(*_game, *_carth, partner);
    ASSERT_TRUE(_game->isPlayerInputBlocked());
    // A conversation starts meanwhile (Game::startDialog sets it under way,
    // Conversation::start replaces the admission).
    _game->setDialogUnderWay(true);
    auto started = _game->globalFade().admitDialog(/*replace=*/true);
    auto action = _pc->actions().front();

    _pc->update(0.1f);

    EXPECT_FALSE(action->isCancelled()) << "it completes, not cancelled";
    EXPECT_TRUE(_pc->actions().empty());
    EXPECT_FALSE(_game->isPlayerInputBlocked());
    EXPECT_TRUE(_game->isDialogUnderWay()) << "the conversation that replaced it owns it";
    EXPECT_TRUE(_game->globalFade().isCurrentDialog(started));
}

// --- Leader switch and action queues ------------------------------------------

// The owner's Taris back room (playtest 2, item 33): Carth leads and is sent to
// pick the lab door; the player switches back to the PC before he gets there.
// His order must survive the switch, or the door never opens and the scene
// behind it is lost.
TEST_F(ConversationLeaderTest, a_players_order_survives_a_leader_switch_out_of_combat) {
    auto order = _game->newAction<MoveToPointAction>(glm::vec3(20.0f, 0.0f, 0.0f));
    order->setUserAction(true);
    _carth->addAction(order);

    _game->party().setPartyLeader(kNpcPlayer);

    ASSERT_EQ(_game->party().getLeader(), _pc);
    EXPECT_EQ(_carth->getCurrentAction(), order);
}

// Retired: automatic_actions_are_reset_by_a_leader_switch. Upstream lets every member carry on
// across a leader switch (Party::onLeaderChanged MERGE-NOTE); only the combat hand-over is kept.

// Retired by the next/tests pass (eval/local_data/next/report_tests.md): a_leading_companion_hands_an_npc_conversation_to_the_pc,
// a_party_interact_object_talks_to_the_companion, the_pc_leading_keeps_its_conversation and
// a_companion_talking_to_a_party_member_is_not_handed_over tested handConversationToPlayer, which has
// no callers since upstream's StartConversationAction (handOffToPlayer / takeOverFromCompanion) owns the hand-off.
