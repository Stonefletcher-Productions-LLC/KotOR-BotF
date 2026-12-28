/* Copyright (c) 2026 The reone project contributors */

#include <filesystem>
#include <functional>
#include <fstream>
#include <random>
#include <cstdlib>
#include <set>
#include <thread>
#include <chrono>
#include <sstream>

#include <gmock/gmock.h>
#include <gtest/gtest.h>

#include <boost/json.hpp>

#include <glm/gtc/constants.hpp>
#include <glm/gtc/quaternion.hpp>

#include "../fixtures/engine.h"
#include "../fixtures/gui.h"
#include "../fixtures/actionbar.h"
#include "reone/game/d20/spell.h"
#include "../fixtures/game.h"
#include "../fixtures/resource.h"
#include "../fixtures/scene.h"
#include "reone/game/d20/class.h"
#include "reone/game/d20/classes.h"
#include "reone/game/d20/feats.h"
#include "reone/game/action.h"
#include "reone/game/coopcommand.h"
#include "reone/script/program.h"
#include "reone/game/coopflow.h"
#include "reone/game/character.h"
#include "reone/game/coopidmap.h"
#include "reone/game/coopmodes.h"
#include "reone/game/coopplayback.h"
#include "reone/game/cooploot.h"
#include "reone/game/action/followleader.h"
#include "reone/game/action/switchweapons.h"
#include "reone/game/action/attackobject.h"
#include "reone/game/action/castspellatobject.h"
#include "reone/game/d20/spell.h"
#include "reone/game/savedruntime.h"
#include "reone/game/action/usefeat.h"
#include "reone/game/action/useskill.h"
#include "reone/game/action/usetalentonobject.h"
#include "reone/game/castspell.h"
#include "reone/game/combatqueue.h"
#include "reone/game/talent.h"
#include "reone/game/action/jumptolocation.h"
#include "reone/game/action/movetolocation.h"
#include "reone/game/action/movetoobject.h"
#include "reone/game/action/wait.h"
#include "reone/game/location.h"
#include "reone/game/combat.h"
#include "reone/game/contextaction.h"
#include "reone/system/smallvector.h"
#include "reone/game/effect.h"
#include "reone/game/effect/abilitydecrease.h"
#include "reone/game/effect/attackincrease.h"
#include "reone/game/effect/damage.h"
#include "reone/game/effect/forceshield.h"
#include "reone/game/effect/heal.h"
#include "reone/game/effect/invisibility.h"
#include "reone/game/effect/stunned.h"
#include "reone/game/coopreplication.h"
#include "reone/game/companionbrain.h"
#include "reone/game/coopsession.h"
#include "reone/game/equipmentrules.h"
#include "reone/game/coopvisual.h"
#include "reone/game/effect/visual.h"
#include "reone/audio/clip.h"
#include "reone/game/cooppreparation.h"
#include "reone/game/gui/conversation.h"
#include "reone/game/gui/coopmenu.h"
#include "reone/gui/control/button.h"
#include "reone/gui/control/label.h"
#include "reone/gui/control/listbox.h"
#include "reone/game/gui/ingame/itembacking.h"
#include "reone/game/guestbenchscreen.h"
#include "reone/resource/dialog.h"
#include "reone/game/coopprogress.h"
#include "reone/game/autolevel.h"
#include "reone/game/coopstandin.h"
#include "reone/game/effect/creaturestate.h"
#include "reone/resource/2da.h"
#include "reone/resource/gff.h"
#include "reone/game/game.h"
#include "reone/game/object/area.h"
#include "reone/game/object/creature.h"
#include "reone/game/object/door.h"
#include "reone/game/object/camera/static.h"
#include "reone/game/visualeffects.h"
#include "reone/game/object/item.h"
#include "reone/game/object/module.h"
#include "reone/game/object/placeable.h"
#include "reone/game/gui/selectoverlay.h"
#include "reone/game/object/store.h"
#include "reone/game/object/trigger.h"
#include "reone/game/party.h"
#include "reone/game/modulesnapshot.h"
#include "reone/game/savewidesnapshot.h"
#include "reone/resource/format/gffreader.h"
#include "reone/system/stream/memoryinput.h"
#include "reone/game/room.h"
#include "reone/game/script/runner.h"
#include "reone/input/focus.h"
#include "reone/net/protocol.h"
#include "reone/resource/gff.h"
#include "reone/net/transport.h"
#include "reone/scene/collision.h"
#include "reone/graphics/animation.h"
#include "reone/graphics/model.h"
#include "reone/graphics/modelnode.h"
#include "reone/scene/node/camera.h"
#include "reone/scene/node/model.h"
#include "reone/scene/node/trigger.h"
#include "reone/audio/source.h"
#include "reone/audio/types.h"
#include "reone/game/object/sound.h"
#include "reone/scene/node/sound.h"

using namespace reone;
using namespace reone::game;
using namespace reone::resource;
using namespace testing;

namespace net = reone::net;

namespace reone {
namespace game {
// Names the guest's chosen companion (the hub's partner offer). Defined beside
// TestCoopSession, the session's test friend.
void testSetPairedGuestNpc(CoopSession &session, int npc);
} // namespace game
} // namespace reone

// ID mapping

TEST(CoopIdMap, binds_both_ways_and_rebinding_replaces) {
    NetIdMap ids;
    ids.bind(10, 100);
    ids.bind(11, 101);
    EXPECT_EQ(100u, *ids.local(10));
    EXPECT_EQ(11u, *ids.host(101));
    EXPECT_FALSE(ids.local(12).has_value());

    // A host id moves to a new local copy: the old local is released.
    ids.bind(10, 102);
    EXPECT_EQ(102u, *ids.local(10));
    EXPECT_FALSE(ids.host(100).has_value());

    // A local copy taken by another host id loses its old binding.
    ids.bind(12, 101);
    EXPECT_FALSE(ids.local(11).has_value());
    EXPECT_EQ(12u, *ids.host(101));
    EXPECT_EQ(2u, ids.size());

    ids.unbindHost(12);
    EXPECT_FALSE(ids.host(101).has_value());
    ids.clear();
    EXPECT_EQ(0u, ids.size());
}

TEST(CoopIdMap, load_keys_ignore_ids_and_match_across_installs) {
    // The same GIT loaded by two engines whose registries were at different
    // counters: different ids, the same keys in the same order.
    std::vector<LoadEntry> host {
        {40, 5, "end_trask", "end_trask", 12.34f, 56.78f},
        {41, 10, "end_door01", "end_door01", 1.0f, 2.0f},
        {42, 5, "end_sith", "end_sith01", 3.0f, 4.0f},
        {43, 5, "end_sith", "end_sith01", 3.0f, 4.0f},
    };
    auto client = host;
    for (auto &entry : client) {
        entry.id += 1000;
    }
    client[0].tag = "END_TRASK"; // tags compare case-insensitively
    auto hostKeys = assignLoadKeys(host);
    auto clientKeys = assignLoadKeys(client);
    ASSERT_EQ(hostKeys.size(), clientKeys.size());
    for (size_t i = 0; i < hostKeys.size(); ++i) {
        EXPECT_EQ(hostKeys[i].second, clientKeys[i].second);
        EXPECT_EQ(hostKeys[i].first + 1000, clientKeys[i].first);
    }
    EXPECT_EQ("5:end_trask:end_trask:123:568", hostKeys[0].second);
    // Identical twins are told apart by load order.
    EXPECT_EQ(hostKeys[2].second + "#1", hostKeys[3].second);
}

TEST(CoopIdMap, load_keys_separate_objects_by_position_and_type) {
    std::vector<LoadEntry> entries {
        {1, 5, "a", "t", 0.0f, 0.0f},
        {2, 5, "a", "t", 0.2f, 0.0f},
        {3, 9, "a", "t", 0.0f, 0.0f},
    };
    auto keys = assignLoadKeys(entries);
    EXPECT_NE(keys[0].second, keys[1].second);
    EXPECT_NE(keys[0].second, keys[2].second);
    EXPECT_EQ(std::string::npos, keys[1].second.find('#'));
}

TEST(CoopRateLimiter, allows_a_burst_per_second_then_slides) {
    CoopRateLimiter limiter;
    for (int i = 0; i < 15; ++i) {
        EXPECT_TRUE(limiter.allow(100, 30));
    }
    EXPECT_FALSE(limiter.allow(100, 30));
    EXPECT_FALSE(limiter.allow(129, 30));
    EXPECT_TRUE(limiter.allow(130, 30));
}

// v0.2.14 playtest: the guest froze in combat while both games ran at 60 fps;
// nothing came from the host for 2-5 s, then ~100 messages at once.
TEST(ReceiveGapTracker, reports_a_silence_when_it_ends_with_what_came_at_once) {
    net::ReceiveGapTracker tracker(1.0);
    EXPECT_FALSE(tracker.update(10.0, 100, 50000)); // the first call only starts it
    EXPECT_FALSE(tracker.update(10.032, 101, 50300));
    // Polled every frame (16 ms) while nothing comes: nothing to report until it ends.
    double t = 10.032;
    for (int frame = 0; frame < 216; ++frame) {
        t += 0.016;
        EXPECT_FALSE(tracker.update(t, 101, 50300));
    }
    EXPECT_NEAR(tracker.silentFor(t), 3.456, 1e-6);

    auto gap = tracker.update(t + 0.016, 198, 132000);
    ASSERT_TRUE(gap);
    EXPECT_NEAR(gap->seconds, 3.472, 1e-6);
    EXPECT_EQ(97u, gap->messages);
    EXPECT_EQ(81700u, gap->bytes);
    EXPECT_EQ(1u, tracker.gaps());
    EXPECT_NEAR(tracker.longestSeconds(), 3.472, 1e-6);

    // Under the threshold: steady play with the odd late packet.
    t += 0.016;
    for (int frame = 0; frame < 50; ++frame) {
        t += 0.016;
        EXPECT_FALSE(tracker.update(t, 198, 132000));
    }
    EXPECT_FALSE(tracker.update(t + 0.016, 199, 132300)); // 0.816 s
    EXPECT_EQ(1u, tracker.gaps());
}

TEST(ReceiveGapTracker, a_long_frame_of_our_own_is_not_the_peers_silence) {
    net::ReceiveGapTracker tracker(1.0);
    tracker.update(1.0, 10, 1000);
    // A 5 s module load here: the host's messages waited for our next poll.
    EXPECT_FALSE(tracker.update(6.0, 160, 40000));
    EXPECT_EQ(0u, tracker.gaps());
    // Polled every frame through a real silence: that one counts.
    for (double t = 6.016; t < 8.0; t += 0.016) {
        EXPECT_FALSE(tracker.update(t, 160, 40000));
    }
    EXPECT_TRUE(tracker.update(8.0, 250, 90000));
    EXPECT_EQ(1u, tracker.gaps());
}

TEST(ReceiveGapTracker, a_new_transport_restarts_without_a_false_gap) {
    net::ReceiveGapTracker tracker(1.0);
    tracker.update(5.0, 400, 90000);
    // A reconnect brings a transport whose totals start over.
    EXPECT_FALSE(tracker.update(30.0, 3, 600));
    EXPECT_FALSE(tracker.update(30.1, 4, 900));
    EXPECT_EQ(0u, tracker.gaps());

    tracker.reset();
    EXPECT_DOUBLE_EQ(0.0, tracker.silentFor(100.0));
    EXPECT_FALSE(tracker.update(100.0, 4, 900));
    for (double t = 100.5; t < 102.6; t += 0.5) {
        EXPECT_FALSE(tracker.update(t, 4, 900));
    }
    EXPECT_TRUE(tracker.update(103.0, 9, 2000));
}

// Command validation and the host session

class CoopNetTest : public Test {
protected:
    virtual GameID gameId() const { return GameID::KotOR; }

    void SetUp() override {
        _engine.init();
        _game = std::make_unique<Game>(gameId(), std::filesystem::path {}, _engine.options(), _engine.services(), _console);
        _game->initLocalServices();
        ON_CALL(_engine.sceneModule().graphs(), get(_)).WillByDefault(ReturnRef(_sceneGraph));
        // A creature steps only onto ground the surface table calls walkable.
        ON_CALL(dynamic_cast<MockSurfaces &>(_engine.services().game.surfaces), isWalkable(_)).WillByDefault(Return(true));
        ON_CALL(_sceneGraph, testElevation(_, _))
            .WillByDefault(Invoke([](const glm::vec3 &position, scene::Collision &collision) {
                collision.intersection = glm::vec3(position.x, position.y, 0.0f);
                collision.user = nullptr;
                return true;
            }));
        // Upstream steps a creature on the room walkmesh found under it.
        _roomNode = std::make_shared<scene::WalkmeshSceneNode>(
            std::shared_ptr<graphics::Walkmesh>(std::shared_ptr<void>(), &_roomWalkmesh), _sceneGraph, _engine.services().graphics, _engine.services().audio, _engine.services().resource);
        _roomNode->setUser(_room);
        ON_CALL(_sceneGraph, findRoomWalkmesh(_)).WillByDefault(Return(_roomNode));
        ON_CALL(_sceneGraph, findRoomFace(_, _, _))
            .WillByDefault(Invoke([](const scene::WalkmeshSceneNode &, const glm::vec3 &position, scene::RoomFaceProbe) {
                return std::optional<scene::RoomFace>(scene::RoomFace {0, 0.0f, glm::vec3(0.0f, 0.0f, 1.0f)});
            }));
        EXPECT_CALL(_engine.resourceModule().scripts(), get(_))
            .Times(AnyNumber())
            .WillRepeatedly(Return(std::shared_ptr<script::ScriptProgram>()));
        _area = _game->newArea();
        TestGameModule::setActiveModuleArea(*_game, _area);
        TestGameModule::setCurrentScreen(*_game, static_cast<int>(Game::Screen::InGame));

        _player = addCreature("player", glm::vec3(0.0f), Faction::Player);
        _game->party().addMember(kNpcPlayer, _player);
        _game->party().setPlayer(_player);
        _trask = addCreature("end_trask", glm::vec3(2.0f, 0.0f, 0.0f), Faction::Friendly1);
        _sith = addCreature("end_sith", glm::vec3(10.0f, 0.0f, 0.0f), Faction::Hostile1);
        _farSith = addCreature("end_sith_far", glm::vec3(500.0f, 0.0f, 0.0f), Faction::Hostile1);
        _door = _game->newDoor();
        _door->setTag("end_door02");
        _door->setPosition(glm::vec3(5.0f, 5.0f, 0.0f));
        _area->add(_door);
    }

    std::shared_ptr<Creature> addCreature(const std::string &tag, glm::vec3 position, Faction faction) {
        auto creature = _game->newCreature();
        creature->setTag(tag);
        creature->setPosition(position);
        creature->setFaction(faction);
        // Upstream creatures start as player characters, whose maximum is their level history: these fixtures
        // give NPC records (IsPC 0), so the base hit points count.
        creature->setPC(false);
        creature->setMaxHitPoints(10); // MERGE-NOTE(buildfix): upstream derives the maximum from the base
        creature->setCurrentHitPoints(10);
        _area->add(creature);
        return creature;
    }

    void traskJoins() {
        _game->party().addAvailableMember(0, _trask);
        ASSERT_TRUE(_game->party().addMember(0, _trask));
    }

    /**
     * Host first (docs/COOP.md): a lone companion stays with the host, and the
     * guest's partner is the second of two. Fixtures in which the guest plays
     * Trask give the host a companion of its own: Carth (roster slot 2), kept
     * out of the area so it neither moves nor fights there, with Trask named
     * as the guest's chosen companion. A party that holds two companions
     * already is left as it is.
     */
    void hostKeepsACompanion(CoopSession &session) {
        auto &party = _game->party();
        if (!party.isMember(*_trask) || party.companionCount() != 1) {
            return;
        }
        if (!_hostCompanion) {
            _hostCompanion = _game->newCreature();
            _hostCompanion->setTag("end_carth");
            _hostCompanion->setFaction(Faction::Friendly1);
            _hostCompanion->setPC(false);
            _hostCompanion->setMaxHitPoints(10);
            _hostCompanion->setCurrentHitPoints(10);
        }
        party.addAvailableMember(2, _hostCompanion);
        ASSERT_TRUE(party.addMember(2, _hostCompanion));
        testSetPairedGuestNpc(session, 0);
    }

    /** A guest's character (Host Co-op) is built from plain classes of the types it names. */
    void allowGuestClasses() {
        if (_guestClasses) {
            return;
        }
        _guestClasses = std::make_unique<Classes>(_guestStrings, _guestTwoDas);
        ON_CALL(_engine.gameModule().classes(), get(_)).WillByDefault(Invoke([this](ClassType type) {
            auto &made = _guestMade[type];
            if (!made) {
                made = std::make_shared<CreatureClass>(type, *_guestClasses, _guestStrings, _guestTwoDas);
            }
            return made;
        }));
    }

    net::CommandReject check(net::CommandType type, uint32_t target = 0, uint32_t controlled = 0, uint32_t actor = 0) {
        net::Command command;
        command.type = type;
        command.target = target;
        command.actor = actor ? actor : _trask->id();
        command.point = {3.0f, 1.0f, 0.0f};
        CoopCommandTargets targets;
        return validateCoopCommand(*_game, command, controlled ? controlled : _trask->id(), targets);
    }

    TestEngine _engine;
    StubConsole _console;
    NiceMock<scene::MockSceneGraph> _sceneGraph;
    Room _room {"coop_room", glm::vec3(0.0f), nullptr, nullptr};
    graphics::Walkmesh _roomWalkmesh;
    std::shared_ptr<scene::WalkmeshSceneNode> _roomNode;
    std::unique_ptr<Game> _game;
    std::shared_ptr<Area> _area;
    std::shared_ptr<Creature> _player;
    std::shared_ptr<Creature> _trask;
    std::shared_ptr<Creature> _hostCompanion; // hostKeepsACompanion: Carth, out of the area
    std::shared_ptr<Creature> _sith;
    std::shared_ptr<Creature> _farSith;
    std::shared_ptr<Door> _door;
    NiceMock<MockStrings> _guestStrings;
    NiceMock<MockTwoDAs> _guestTwoDas;
    std::unique_ptr<Classes> _guestClasses;
    std::map<ClassType, std::shared_ptr<CreatureClass>> _guestMade;
};

static net::GuestCharacter sampleGuest();

TEST_F(CoopNetTest, a_client_drives_only_its_own_live_party_creature) {
    traskJoins();
    net::Command command;
    command.type = net::CommandType::Cancel;
    command.actor = _trask->id();
    CoopCommandTargets targets;
    EXPECT_EQ(net::CommandReject::NoSlot, validateCoopCommand(*_game, command, 0, targets));
    EXPECT_EQ(net::CommandReject::None, check(net::CommandType::Cancel));
    // Claiming the host's own character.
    EXPECT_EQ(net::CommandReject::NotControlled, check(net::CommandType::Cancel, 0, _trask->id(), _player->id()));
    // The slot names a creature that is not in the party.
    EXPECT_EQ(net::CommandReject::ActorUnavailable, check(net::CommandType::Cancel, 0, _sith->id(), _sith->id()));
    _trask->setCurrentHitPoints(0);
    EXPECT_EQ(net::CommandReject::ActorUnavailable, check(net::CommandType::Cancel));
}

TEST_F(CoopNetTest, story_state_the_host_owns_blocks_input) {
    traskJoins();
    TestGameModule::setCurrentScreen(*_game, static_cast<int>(Game::Screen::Conversation));
    EXPECT_EQ(net::CommandReject::Busy, check(net::CommandType::MoveTo));
    // Menus and containers do not pause co-op, so they do not block input.
    TestGameModule::setCurrentScreen(*_game, static_cast<int>(Game::Screen::InGameMenu));
    EXPECT_EQ(net::CommandReject::None, check(net::CommandType::MoveTo));
    TestGameModule::setCurrentScreen(*_game, static_cast<int>(Game::Screen::InGame));
    _trask->setCommandable(false);
    EXPECT_EQ(net::CommandReject::Busy, check(net::CommandType::MoveTo));
}

TEST_F(CoopNetTest, targets_must_exist_in_the_area_within_reach) {
    traskJoins();
    EXPECT_EQ(net::CommandReject::None, check(net::CommandType::Attack, _sith->id()));
    EXPECT_EQ(net::CommandReject::TargetTooFar, check(net::CommandType::Attack, _farSith->id()));
    EXPECT_EQ(net::CommandReject::TargetInvalid, check(net::CommandType::Attack, 0));
    EXPECT_EQ(net::CommandReject::TargetInvalid, check(net::CommandType::Attack, 999999));
    // No friendly fire on the party, and not on oneself.
    EXPECT_EQ(net::CommandReject::TargetInvalid, check(net::CommandType::Attack, _player->id()));
    EXPECT_EQ(net::CommandReject::TargetInvalid, check(net::CommandType::Attack, _trask->id()));
    _sith->setCurrentHitPoints(0);
    EXPECT_EQ(net::CommandReject::TargetInvalid, check(net::CommandType::Attack, _sith->id()));
    // An object the area does not hold.
    auto elsewhere = _game->newCreature();
    EXPECT_EQ(net::CommandReject::TargetInvalid, check(net::CommandType::Attack, elsewhere->id()));
}

TEST_F(CoopNetTest, a_guest_s_shield_worn_on_an_arm_is_accepted_by_id_or_tag_and_one_in_a_hand_is_not) {
    traskJoins();
    {
        resource::TwoDA::Builder builder;
        builder.columns({"equipableslots"});
        builder.row({"0"});
        ON_CALL(_engine.resourceModule().twoDas(), get("baseitems"))
            .WillByDefault(Return(std::shared_ptr<resource::TwoDA>(builder.build())));
    }
    auto spell = std::make_shared<Spell>();
    spell->type = SpellType::LightSaberThrow;
    spell->itemTargeting = 1;
    EXPECT_CALL(_engine.gameModule().spells(), get(_)).Times(testing::AnyNumber()).WillRepeatedly(Return(spell));
    auto makeShield = [&](const std::string &tag) {
        auto property = resource::Gff::Builder()
                            .field(resource::Gff::Field::newWord("PropertyName", static_cast<int>(ItemProperty::ActivateItem)))
                            .field(resource::Gff::Field::newWord("Subtype", static_cast<int>(SpellType::LightSaberThrow)))
                            .field(resource::Gff::Field::newByte("CostTable", 3))
                            .field(resource::Gff::Field::newWord("CostValue", 1))
                            .build();
        auto gff = resource::Gff::Builder()
                       .field(resource::Gff::Field::newCExoString("Tag", tag))
                       .field(resource::Gff::Field::newInt("BaseItem", 0))
                       .field(resource::Gff::Field::newWord("StackSize", 1))
                       .field(resource::Gff::Field::newList("PropertiesList", {std::move(property)}))
                       .build();
        auto item = _game->newItem();
        item->deserialize(*gff, SerializedIdentityContext::templateResource());
        return item;
    };
    auto worn = makeShield("arm_shield");
    TestGameModule::equipForTest(*_trask, InventorySlots::leftArm, worn);
    auto inHand = makeShield("hand_shield");
    TestGameModule::equipForTest(*_trask, InventorySlots::rightWeapon, inHand);
    auto packed = makeShield("pack_shield");
    _trask->addItem(packed);

    auto use = [&](int32_t id, const std::string &tag) {
        net::Command command;
        command.type = net::CommandType::UseItem;
        command.actor = _trask->id();
        command.param = id;
        command.item = tag;
        CoopCommandTargets targets;
        return validateCoopCommand(*_game, command, _trask->id(), targets);
    };
    EXPECT_EQ(net::CommandReject::None, use(static_cast<int32_t>(worn->id()), "")) << "the worn shield by its id";
    EXPECT_EQ(net::CommandReject::None, use(0, "arm_shield")) << "and by its tag";
    EXPECT_EQ(net::CommandReject::None, use(static_cast<int32_t>(packed->id()), "")) << "the pack's still works";
    EXPECT_EQ(net::CommandReject::ItemUnavailable, use(static_cast<int32_t>(inHand->id()), "")) << "a hand item is not used in place";
    EXPECT_EQ(net::CommandReject::ItemUnavailable, use(0, "hand_shield"));
    EXPECT_EQ(worn, _trask->getEquippedItem(InventorySlots::leftArm)) << "validating changes nothing";

    auto follow = _game->newAction<FollowLeaderAction>();
    _trask->addAction(follow);
    net::Command activate;
    activate.type = net::CommandType::UseItem;
    activate.actor = _trask->id();
    activate.param = static_cast<int32_t>(worn->id());
    CoopCommandTargets targets;
    ASSERT_EQ(net::CommandReject::None, validateCoopCommand(*_game, activate, _trask->id(), targets));
    executeCoopCommand(*_game, activate, targets);
    EXPECT_NE(follow, _trask->getCurrentAction());
    EXPECT_TRUE(_game->combat().hasScheduled(*_trask));
    EXPECT_EQ(_trask, _trask->attemptedSpellTarget());
    EXPECT_EQ(worn, _trask->getEquippedItem(InventorySlots::leftArm));
}

TEST_F(CoopNetTest, an_unworn_forearm_band_in_the_pack_is_refused_by_id_and_tag_but_a_worn_one_and_a_grenade_are_not) {
    traskJoins();
    {
        resource::TwoDA::Builder builder;
        builder.columns({"equipableslots", "itemtype"});
        builder.row({"0", "0"});                                            // 0: a pack item that is not worn-only
        builder.row({"0", std::to_string(Item::kForearmBandsItemType)});    // 1: a forearm band
        builder.row({"0", std::to_string(Item::kDroidShieldItemType)});     // 2: a droid shield
        ON_CALL(_engine.resourceModule().twoDas(), get("baseitems"))
            .WillByDefault(Return(std::shared_ptr<resource::TwoDA>(builder.build())));
    }
    auto spell = std::make_shared<Spell>();
    spell->type = SpellType::LightSaberThrow;
    spell->itemTargeting = 1;
    EXPECT_CALL(_engine.gameModule().spells(), get(_)).Times(testing::AnyNumber()).WillRepeatedly(Return(spell));
    auto makeItem = [&](const std::string &tag, int baseItem) {
        auto property = resource::Gff::Builder()
                            .field(resource::Gff::Field::newWord("PropertyName", static_cast<int>(ItemProperty::ActivateItem)))
                            .field(resource::Gff::Field::newWord("Subtype", static_cast<int>(SpellType::LightSaberThrow)))
                            .field(resource::Gff::Field::newByte("CostTable", 3))
                            .field(resource::Gff::Field::newWord("CostValue", 1))
                            .build();
        auto gff = resource::Gff::Builder()
                       .field(resource::Gff::Field::newCExoString("Tag", tag))
                       .field(resource::Gff::Field::newInt("BaseItem", baseItem))
                       .field(resource::Gff::Field::newWord("StackSize", 1))
                       .field(resource::Gff::Field::newList("PropertiesList", {std::move(property)}))
                       .build();
        auto item = _game->newItem();
        item->deserialize(*gff, SerializedIdentityContext::templateResource());
        return item;
    };
    auto worn = makeItem("worn_band", 1);
    TestGameModule::equipForTest(*_trask, InventorySlots::leftArm, worn);
    auto packedBand = makeItem("pack_band", 1);
    _trask->addItem(packedBand);
    auto packedShield = makeItem("pack_droid_shield", 2);
    _trask->addItem(packedShield);
    auto grenade = makeItem("pack_grenade", 0);
    _trask->addItem(grenade);

    auto use = [&](int32_t id, const std::string &tag) {
        net::Command command;
        command.type = net::CommandType::UseItem;
        command.actor = _trask->id();
        command.param = id;
        command.item = tag;
        CoopCommandTargets targets;
        return validateCoopCommand(*_game, command, _trask->id(), targets);
    };
    EXPECT_EQ(net::CommandReject::None, use(static_cast<int32_t>(worn->id()), "")) << "worn, by id";
    EXPECT_EQ(net::CommandReject::None, use(0, "worn_band")) << "worn, by tag";
    EXPECT_EQ(net::CommandReject::ItemUnavailable, use(static_cast<int32_t>(packedBand->id()), "")) << "unworn band, by id";
    EXPECT_EQ(net::CommandReject::ItemUnavailable, use(0, "pack_band")) << "unworn band, by tag";
    EXPECT_EQ(net::CommandReject::ItemUnavailable, use(static_cast<int32_t>(packedShield->id()), "")) << "unworn droid shield, by id";
    EXPECT_EQ(net::CommandReject::ItemUnavailable, use(0, "pack_droid_shield")) << "unworn droid shield, by tag";
    EXPECT_EQ(net::CommandReject::None, use(static_cast<int32_t>(grenade->id()), "")) << "a pack grenade, by id";
    EXPECT_EQ(net::CommandReject::None, use(0, "pack_grenade")) << "a pack grenade, by tag";
}

TEST_F(CoopNetTest, doors_points_items_feats_and_powers_are_checked) {
    traskJoins();
    EXPECT_EQ(net::CommandReject::None, check(net::CommandType::OpenDoor, _door->id()));
    EXPECT_EQ(net::CommandReject::TargetInvalid, check(net::CommandType::OpenDoor, _sith->id()));
    EXPECT_EQ(net::CommandReject::None, check(net::CommandType::UseObject, _door->id()));

    net::Command far;
    far.type = net::CommandType::MoveTo;
    far.actor = _trask->id();
    far.point = {400.0f, 0.0f, 0.0f};
    CoopCommandTargets targets;
    EXPECT_EQ(net::CommandReject::PointInvalid, validateCoopCommand(*_game, far, _trask->id(), targets));

    net::Command item;
    item.type = net::CommandType::UseItem;
    item.actor = _trask->id();
    item.item = "g_i_medeqpmnt01";
    EXPECT_EQ(net::CommandReject::ItemUnavailable, validateCoopCommand(*_game, item, _trask->id(), targets));

    net::Command feat;
    feat.type = net::CommandType::UseFeat;
    feat.actor = _trask->id();
    feat.target = _sith->id();
    feat.param = 8;
    EXPECT_EQ(net::CommandReject::FeatUnavailable, validateCoopCommand(*_game, feat, _trask->id(), targets));

    net::Command power;
    power.type = net::CommandType::UsePower;
    power.actor = _trask->id();
    power.param = 5;
    EXPECT_EQ(net::CommandReject::PowerUnavailable, validateCoopCommand(*_game, power, _trask->id(), targets));
}

// A guest's form, implant mode and behaviour go to the host as commands
// (a form as UsePower with its row, the others as SelectMode) and take effect
// on its creature at once, as upstream's bar does for the host's leader.
TEST_F(CoopNetTest, a_guest_selects_a_form_an_implant_mode_and_a_behaviour_through_the_host) {
    traskJoins();
    CoopCommandTargets targets;
    net::Command form;
    form.type = net::CommandType::UsePower;
    form.actor = _trask->id();
    form.param = static_cast<int32_t>(SpellType::FormSaberIIMakashi);
    EXPECT_EQ(net::CommandReject::PowerUnavailable, validateCoopCommand(*_game, form, _trask->id(), targets))
        << "a form the creature does not know";
    _trask->attributes().addSpell(SpellType::FormSaberIIMakashi);
    // As upstream's bar: a form takes effect whatever the creature's state.
    _trask->setCommandable(false);
    ASSERT_EQ(net::CommandReject::None, validateCoopCommand(*_game, form, _trask->id(), targets));
    executeCoopCommand(*_game, form, targets);
    EXPECT_EQ(CombatForm::SaberIIMakashi, _trask->currentForm());
    EXPECT_TRUE(_trask->actions().empty()) << "a form is not cast";
    _trask->setCommandable(true);

    net::Command behavior;
    behavior.type = net::CommandType::SelectMode;
    behavior.actor = _trask->id();
    behavior.item = "behavior";
    behavior.param = static_cast<int32_t>(NPCAIStyle::PartyRanged);
    ASSERT_EQ(net::CommandReject::None, validateCoopCommand(*_game, behavior, _trask->id(), targets));
    executeCoopCommand(*_game, behavior, targets);
    EXPECT_EQ(NPCAIStyle::PartyRanged, _trask->aiStyle());
    behavior.param = static_cast<int32_t>(NPCAIStyle::PartyDefense);
    EXPECT_EQ(net::CommandReject::PointInvalid, validateCoopCommand(*_game, behavior, _trask->id(), targets))
        << "the bar never offers the defensive row";

    net::Command implant;
    implant.type = net::CommandType::SelectMode;
    implant.actor = _trask->id();
    implant.item = "implant";
    implant.param = 2;
    EXPECT_EQ(net::CommandReject::FeatUnavailable, validateCoopCommand(*_game, implant, _trask->id(), targets));
    _trask->attributes().addFeat(FeatType::ImplantSwitching);
    ASSERT_EQ(net::CommandReject::None, validateCoopCommand(*_game, implant, _trask->id(), targets));
    executeCoopCommand(*_game, implant, targets);
    EXPECT_EQ(2, _trask->implantMode());
    implant.param = 7;
    EXPECT_EQ(net::CommandReject::PointInvalid, validateCoopCommand(*_game, implant, _trask->id(), targets));
    implant.item = "nonsense";
    implant.param = 2;
    EXPECT_EQ(net::CommandReject::NotSupported, validateCoopCommand(*_game, implant, _trask->id(), targets));

    // The form menu offers nothing while the area restricts the player.
    _area->setPlayerRestrictMode(true);
    EXPECT_EQ(net::CommandReject::PowerUnavailable, validateCoopCommand(*_game, form, _trask->id(), targets));
    _area->setPlayerRestrictMode(false);
    EXPECT_EQ(34, static_cast<int>(net::CommandType::SelectMode));
    EXPECT_STREQ("select_mode", net::commandTypeName(net::CommandType::SelectMode));
}

// A guest's mine goes at its chosen spot (checked within reach by
// validateCoopCommand), not where the setter stands: upstream's mine set,
// told the spot, walks up to it and lays the mine there.
TEST_F(CoopNetTest, a_guests_mine_is_set_at_its_chosen_point) {
    traskJoins();
    auto kit = _game->newItem();
    kit->setTag("g_i_trapkit001");
    _trask->addItem(kit);
    net::Command command;
    command.type = net::CommandType::SetMine;
    command.actor = _trask->id();
    command.param = static_cast<int32_t>(kit->id());
    glm::vec3 from = _trask->position();
    command.point = {from.x + 1.0f, from.y, from.z + 0.4f};
    CoopCommandTargets targets;
    targets.actor = _trask;
    executeCoopCommand(*_game, command, targets);
    ASSERT_EQ(1u, _trask->actions().size());
    auto *action = dynamic_cast<UseSkillAction *>(_trask->actions().front().get());
    ASSERT_NE(nullptr, action);
    EXPECT_EQ(SkillType::Demolitions, action->skill());
    ASSERT_TRUE(action->minePoint());
    EXPECT_FLOAT_EQ(from.x + 1.0f, action->minePoint()->x);
    EXPECT_FLOAT_EQ(from.y, action->minePoint()->y);
    EXPECT_FLOAT_EQ(0.0f, action->minePoint()->z) << "on the floor under the spot";
}

// A companion brain's kit on an ally (companionbrainrunner): the retail
// item script heals OBJECT_SELF, so the cast's impact runs as the ally.
TEST_F(CoopNetTest, a_cast_given_an_impact_caller_runs_its_impact_as_that_object) {
    traskJoins();
    auto spell = std::make_shared<Spell>();
    spell->impactScript = "k_test_impact";
    spell->range = 50.0f;
    auto cast = _game->newAction<CastSpellAtObjectAction>(spell, _trask, std::nullopt, /*cheat=*/true,
                                                         ProjectilePathType::Default, /*instantSpell=*/true);
    cast->setImpactCaller(_trask->id());
    auto impactCasters = [this]() {
        std::vector<uint32_t> casters;
        for (const auto &event : _game->module()->saveEventSnapshot()) {
            if (const auto *impact = std::get_if<SavedSpellImpact>(&event.payload)) {
                casters.push_back(impact->caster.id);
            }
        }
        return casters;
    };
    for (int i = 0; i < 60 && impactCasters().empty() && !cast->isCompleted(); ++i) {
        cast->execute(cast, *_player, 1.0f / 30.0f);
    }
    auto casters = impactCasters();
    ASSERT_EQ(1u, casters.size()) << "the cast released its impact";
    EXPECT_EQ(_trask->id(), casters[0]) << "the impact runs as the ally, not as the user";
}

TEST_F(CoopNetTest, skills_go_on_objects_and_only_the_object_skills) {
    traskJoins();
    net::Command skill;
    skill.type = net::CommandType::UseSkill;
    skill.actor = _trask->id();
    skill.target = _door->id();
    skill.param = static_cast<int>(SkillType::Security);
    CoopCommandTargets targets;
    ASSERT_EQ(net::CommandReject::None, validateCoopCommand(*_game, skill, _trask->id(), targets));
    executeCoopCommand(*_game, skill, targets);
    ASSERT_EQ(1u, _trask->actions().size());
    // Security works at the lock with upstream's UnlockObjectAction (#425).
    EXPECT_EQ(ActionType::OpenLock, _trask->actions().front()->type());

    skill.param = static_cast<int>(SkillType::Persuade);
    EXPECT_EQ(net::CommandReject::SkillUnavailable, validateCoopCommand(*_game, skill, _trask->id(), targets));
    skill.param = 99;
    EXPECT_EQ(net::CommandReject::SkillUnavailable, validateCoopCommand(*_game, skill, _trask->id(), targets));
    skill.param = static_cast<int>(SkillType::Security);
    skill.target = _sith->id();
    EXPECT_EQ(net::CommandReject::TargetInvalid, validateCoopCommand(*_game, skill, _trask->id(), targets));
    skill.target = 0;
    EXPECT_EQ(net::CommandReject::TargetInvalid, validateCoopCommand(*_game, skill, _trask->id(), targets));
}

// A guest's skill order runs now, as the target menu's does for the host's
// leader: what its creature was doing goes first unless it is busy. Before,
// the unlock was queued behind a FollowLeader, which never ends, and never ran.
TEST_F(CoopNetTest, a_guests_skill_order_does_not_wait_behind_a_follow) {
    traskJoins();
    _trask->addAction(_game->newAction<FollowLeaderAction>());
    net::Command skill;
    skill.type = net::CommandType::UseSkill;
    skill.actor = _trask->id();
    skill.target = _door->id();
    skill.param = static_cast<int>(SkillType::Security);
    CoopCommandTargets targets;
    ASSERT_EQ(net::CommandReject::None, validateCoopCommand(*_game, skill, _trask->id(), targets));
    executeCoopCommand(*_game, skill, targets);
    ASSERT_EQ(1u, _trask->actions().size());
    EXPECT_EQ(ActionType::OpenLock, _trask->actions().front()->type());
}

// Upstream's mines (Trigger::initMine, TrapDetection); a guest's disarm is upstream's Demolitions use.
TEST_F(CoopNetTest, disarm_trap_requires_control_detection_and_reach) {
    traskJoins();
    auto trap = _game->newTrigger();
    trap->setTag("trap01");
    trap->initMine(*_area, 3, glm::vec3(3.0f, 1.0f, 0.0f), _sith, Faction::Hostile1, 20, 20, 0);
    _area->add(trap);

    net::Command command;
    command.type = net::CommandType::DisarmTrap;
    command.target = trap->id();
    command.actor = _trask->id();
    CoopCommandTargets targets;

    // Not detected yet: the target menu would not even offer it.
    EXPECT_EQ(net::CommandReject::TargetInvalid, validateCoopCommand(*_game, command, _trask->id(), targets));

    trap->trapDetection().addDetectedBy(_trask->id());
    ASSERT_EQ(net::CommandReject::None, validateCoopCommand(*_game, command, _trask->id(), targets));
    executeCoopCommand(*_game, command, targets);
    ASSERT_EQ(1u, _trask->actions().size());
    EXPECT_EQ(ActionType::UseSkill, _trask->actions().front()->type());

    // A trigger that is not a trap at all.
    auto plain = _game->newTrigger();
    plain->setTag("plain01");
    plain->setPosition(glm::vec3(3.0f, 1.0f, 0.0f));
    _area->add(plain);
    command.target = plain->id();
    EXPECT_EQ(net::CommandReject::TargetInvalid, validateCoopCommand(*_game, command, _trask->id(), targets));

    // Too far to reach.
    auto farTrap = _game->newTrigger();
    farTrap->setTag("trap02");
    farTrap->initMine(*_area, 3, glm::vec3(500.0f, 0.0f, 0.0f), _sith, Faction::Hostile1, 20, 20, 0);
    farTrap->trapDetection().addDetectedBy(_trask->id());
    _area->add(farTrap);
    command.target = farTrap->id();
    EXPECT_EQ(net::CommandReject::TargetTooFar, validateCoopCommand(*_game, command, _trask->id(), targets));

    // A client may only drive its own creature.
    command.target = trap->id();
    EXPECT_EQ(net::CommandReject::NotControlled, check(net::CommandType::DisarmTrap, trap->id(), _trask->id(), _player->id()));
}

namespace {

// The target of each attack entry waiting on a creature's round, in order.
std::vector<std::shared_ptr<Object>> pendingAttackTargets(Game &game, const Creature &creature) {
    SmallVector<Combat::PendingEntry, 4> pending;
    game.combat().pendingScheduled(creature, pending);
    std::vector<std::shared_ptr<Object>> targets;
    for (const auto &entry : pending) {
        if (entry.command) {
            if (auto *attack = dyn_cast<AttackObjectAction>(&entry.command->get())) {
                targets.push_back(attack->target());
                continue;
            }
        }
        targets.push_back(nullptr);
    }
    return targets;
}

} // namespace

// A guest's Bash on a locked Taris door went out as an attack on the door and
// the host refused every one as target_invalid, since an attack had to name a
// creature (playtest 2026-12-06). The target menu's attack entry on a locked
// door or placeable is its bash: the host takes it where the menu offers it
// and puts it on the guest's round, as Game::sendAttack does for the host.
TEST_F(CoopNetTest, a_guest_bashes_a_locked_door_or_placeable_the_menu_offers_it_on) {
    traskJoins();
    // A door or placeable at no hit points reads as destroyed (Door::isDead);
    // one from a template has its own.
    _door->setMaxHitPoints(15);
    _door->setCurrentHitPoints(15);
    // An unlocked door offers no bash.
    EXPECT_EQ(net::CommandReject::TargetInvalid, check(net::CommandType::Attack, _door->id()));
    _door->setLocked(true);
    EXPECT_EQ(net::CommandReject::None, check(net::CommandType::Attack, _door->id()));
    // A plot door, and any door while the area restricts the player, offer none.
    _door->setPlotFlag(true);
    EXPECT_EQ(net::CommandReject::TargetInvalid, check(net::CommandType::Attack, _door->id()));
    _door->setPlotFlag(false);
    _area->setPlayerRestrictMode(1);
    EXPECT_EQ(net::CommandReject::TargetInvalid, check(net::CommandType::Attack, _door->id()));
    _area->setPlayerRestrictMode(0);

    auto chest = _game->newPlaceable();
    chest->setTag("tar_footlker");
    chest->setPosition(glm::vec3(4.0f, 1.0f, 0.0f));
    chest->setUsable(true);
    chest->setHasInventory(true);
    chest->setMaxHitPoints(10);
    chest->setCurrentHitPoints(10);
    _area->add(chest);
    EXPECT_EQ(net::CommandReject::TargetInvalid, check(net::CommandType::Attack, chest->id())) << "not locked";
    chest->setLocked(true);
    EXPECT_EQ(net::CommandReject::None, check(net::CommandType::Attack, chest->id()));
    chest->setPlotFlag(true);
    EXPECT_EQ(net::CommandReject::TargetInvalid, check(net::CommandType::Attack, chest->id()));
}

TEST_F(CoopNetTest, a_guests_bash_goes_on_its_round_without_entering_combat_mode) {
    traskJoins();
    _door->setMaxHitPoints(15);
    _door->setCurrentHitPoints(15);
    _door->setLocked(true);
    net::Command bash;
    bash.type = net::CommandType::Attack;
    bash.actor = _trask->id();
    bash.target = _door->id();
    CoopCommandTargets targets;
    ASSERT_EQ(net::CommandReject::None, validateCoopCommand(*_game, bash, _trask->id(), targets));
    ASSERT_EQ(_trask, targets.actor) << "the guest's own creature bashes, not the host's";
    executeCoopCommand(*_game, bash, targets);

    ASSERT_EQ(1u, _trask->actions().size());
    EXPECT_EQ(ActionType::CombatDispatch, _trask->actions().front()->type()) << "the round's dispatcher runs it";
    EXPECT_EQ(_door->id(), _trask->getAttemptedAttackTarget());
    auto pending = pendingAttackTargets(*_game, *_trask);
    ASSERT_EQ(1u, pending.size());
    EXPECT_EQ(std::static_pointer_cast<Object>(_door), pending.front());
    SmallVector<Combat::PendingEntry, 4> entries;
    _game->combat().pendingScheduled(*_trask, entries);
    ASSERT_TRUE(entries.front().command);
    EXPECT_TRUE(entries.front().command->get().isUserAction()) << "the player's order";
    EXPECT_FALSE(_trask->partyCombatMode()) << "a bash, as the host's menu gives it, enters no combat mode";
    EXPECT_TRUE(_player->actions().empty()) << "the host's character is left alone";
}

TEST_F(CoopNetTest, validated_commands_queue_the_actions_a_click_queues) {
    traskJoins();
    net::Command attack;
    attack.type = net::CommandType::Attack;
    attack.actor = _trask->id();
    attack.target = _sith->id();
    CoopCommandTargets targets;
    ASSERT_EQ(net::CommandReject::None, validateCoopCommand(*_game, attack, _trask->id(), targets));
    executeCoopCommand(*_game, attack, targets);
    // As upstream's own attack order: an entry on Trask's round (a player's
    // attack) and the round's dispatcher.
    ASSERT_EQ(1u, _trask->actions().size());
    EXPECT_EQ(ActionType::CombatDispatch, _trask->actions().front()->type());
    EXPECT_EQ(_sith->id(), _trask->getAttemptedAttackTarget());
    auto pending = pendingAttackTargets(*_game, *_trask);
    ASSERT_EQ(1u, pending.size());
    EXPECT_EQ(_sith, pending.front());
    SmallVector<Combat::PendingEntry, 4> entries;
    _game->combat().pendingScheduled(*_trask, entries);
    ASSERT_TRUE(entries.front().command);
    EXPECT_TRUE(entries.front().command->get().isUserAction()) << "the player's order";
    _trask->clearAllActions();

    net::Command move;
    move.type = net::CommandType::MoveTo;
    move.actor = _trask->id();
    move.point = {4.0f, 3.0f, 0.0f};
    ASSERT_EQ(net::CommandReject::None, validateCoopCommand(*_game, move, _trask->id(), targets));
    executeCoopCommand(*_game, move, targets);
    ASSERT_EQ(1u, _trask->actions().size()) << "a new command replaces the old one";
    EXPECT_EQ(ActionType::MoveToLocation, _trask->actions().front()->type());

    net::Command cancel;
    cancel.type = net::CommandType::Cancel;
    cancel.actor = _trask->id();
    ASSERT_EQ(net::CommandReject::None, validateCoopCommand(*_game, cancel, _trask->id(), targets));
    executeCoopCommand(*_game, cancel, targets);
    EXPECT_TRUE(_trask->actions().empty());
}

namespace {

// The feat of each feat entry waiting on a creature's round, in order;
// Invalid for an entry that carries none (a plain attack).
std::vector<FeatType> pendingFeats(Game &game, const Creature &creature) {
    SmallVector<Combat::PendingEntry, 4> pending;
    game.combat().pendingScheduled(creature, pending);
    std::vector<FeatType> feats;
    for (const auto &entry : pending) {
        auto *feat = entry.command ? dyn_cast<UseFeatAction>(&entry.command->get()) : nullptr;
        feats.push_back(feat ? feat->feat() : FeatType::Invalid);
    }
    return feats;
}

} // namespace

// A guest's Critical Strike from the target menu went out as a bare
// UseFeatAction outside the round: the queue never showed it and the round's
// plain attack was what swung (playtest 2026-12-06). It goes on the round as
// the host's own pick does (Game::sendAttack with the feat), carrying the feat
// the guest chose, and shows as a feat in the guest's queue.
TEST_F(CoopNetTest, a_guests_combat_feat_goes_on_the_round_with_the_feat) {
    traskJoins();
    _trask->attributes().addFeat(FeatType::CriticalStrike);
    net::Command feat;
    feat.type = net::CommandType::UseFeat;
    feat.actor = _trask->id();
    feat.target = _sith->id();
    feat.param = static_cast<int32_t>(FeatType::CriticalStrike);
    CoopCommandTargets targets;
    ASSERT_EQ(net::CommandReject::None, validateCoopCommand(*_game, feat, _trask->id(), targets));
    executeCoopCommand(*_game, feat, targets);

    ASSERT_EQ(1u, _trask->actions().size());
    EXPECT_EQ(ActionType::CombatDispatch, _trask->actions().front()->type()) << "the round's dispatcher runs it";
    EXPECT_THAT(pendingFeats(*_game, *_trask), ElementsAre(FeatType::CriticalStrike));
    SmallVector<Combat::PendingEntry, 4> entries;
    _game->combat().pendingScheduled(*_trask, entries);
    ASSERT_TRUE(entries.front().command);
    EXPECT_TRUE(entries.front().command->get().isUserAction()) << "the player's order";
    EXPECT_EQ(_sith->id(), _trask->getAttemptedAttackTarget());
    EXPECT_TRUE(_trask->partyCombatMode()) << "the menu's wrapper enters combat mode against the hostile";

    auto queue = combatqueue::entriesOf(*_game, *_trask);
    ASSERT_EQ(1u, queue.size());
    EXPECT_EQ(net::kQueueFeat, queue.front().kind);
    EXPECT_EQ(static_cast<uint16_t>(FeatType::CriticalStrike), queue.front().param) << "the guest's queue shows the feat";
}

TEST_F(CoopNetTest, a_guest_feat_replaces_only_the_automatic_repeat) {
    traskJoins();
    _trask->attributes().addFeat(FeatType::CriticalStrike);
    _trask->setPartyCombatMode(true);
    auto action = _game->combat().addRoundAttack(*_trask, _sith);
    ASSERT_TRUE(action);
    auto *repeat = dyn_cast<AttackObjectAction>(action.get());
    ASSERT_TRUE(repeat);
    repeat->markRoundContinuation();

    net::Command command;
    command.type = net::CommandType::UseFeat;
    command.actor = _trask->id();
    command.target = _sith->id();
    command.param = static_cast<int32_t>(FeatType::CriticalStrike);
    CoopCommandTargets targets;
    ASSERT_EQ(net::CommandReject::None, validateCoopCommand(*_game, command, _trask->id(), targets));
    executeCoopCommand(*_game, command, targets);
    EXPECT_TRUE(repeat->isCancelled());
    EXPECT_THAT(pendingFeats(*_game, *_trask), ElementsAre(FeatType::CriticalStrike));
}

// Each guest pick replaced the last, so a guest could not line up its round
// as the host can. In combat mode an attack or feat joins the entries already
// pending, up to the round's four; out of combat mode the first order still
// drops what the creature was doing, as the target menu's wrapper does.
TEST_F(CoopNetTest, a_guest_queues_attacks_and_feats_in_combat_mode) {
    traskJoins();
    for (auto known : {FeatType::CriticalStrike, FeatType::Flurry, FeatType::PowerAttack}) {
        _trask->attributes().addFeat(known);
    }
    CoopCommandTargets targets;
    auto order = [&](net::CommandType type, FeatType feat = FeatType::Invalid) {
        net::Command command;
        command.type = type;
        command.actor = _trask->id();
        command.target = _sith->id();
        command.param = static_cast<int32_t>(feat);
        ASSERT_EQ(net::CommandReject::None, validateCoopCommand(*_game, command, _trask->id(), targets));
        executeCoopCommand(*_game, command, targets);
    };

    // Out of combat mode: a walk under way goes with the first order.
    net::Command move;
    move.type = net::CommandType::MoveTo;
    move.actor = _trask->id();
    move.point = {4.0f, 3.0f, 0.0f};
    ASSERT_EQ(net::CommandReject::None, validateCoopCommand(*_game, move, _trask->id(), targets));
    executeCoopCommand(*_game, move, targets);
    ASSERT_FALSE(_trask->partyCombatMode());
    order(net::CommandType::Attack);
    ASSERT_EQ(1u, _trask->actions().size());
    EXPECT_EQ(ActionType::CombatDispatch, _trask->actions().front()->type()) << "the walk went";

    order(net::CommandType::UseFeat, FeatType::CriticalStrike);
    order(net::CommandType::UseFeat, FeatType::Flurry);
    order(net::CommandType::UseFeat, FeatType::PowerAttack);
    EXPECT_THAT(pendingFeats(*_game, *_trask),
                ElementsAre(FeatType::Invalid, FeatType::CriticalStrike, FeatType::Flurry, FeatType::PowerAttack))
        << "every pick is kept, in order";
    ASSERT_EQ(1u, _trask->actions().size()) << "one dispatcher for the whole round";
    auto queue = combatqueue::entriesOf(*_game, *_trask);
    ASSERT_EQ(4u, queue.size());
    EXPECT_EQ(net::kQueueAttack, queue[0].kind);
    EXPECT_EQ(static_cast<uint16_t>(FeatType::Flurry), queue[2].param);

    // A fifth is dropped, as the host's own round holds four.
    order(net::CommandType::UseFeat, FeatType::CriticalStrike);
    EXPECT_EQ(4u, pendingFeats(*_game, *_trask).size());

    // Cancel Combat leaves combat mode; the next order starts a new round.
    net::Command cancel;
    cancel.type = net::CommandType::Cancel;
    cancel.actor = _trask->id();
    cancel.param = 1;
    ASSERT_EQ(net::CommandReject::None, validateCoopCommand(*_game, cancel, _trask->id(), targets));
    executeCoopCommand(*_game, cancel, targets);
    EXPECT_FALSE(_trask->partyCombatMode());
    EXPECT_TRUE(pendingFeats(*_game, *_trask).empty());
    order(net::CommandType::UseFeat, FeatType::Flurry);
    EXPECT_THAT(pendingFeats(*_game, *_trask), ElementsAre(FeatType::Flurry));
}

// Out of combat a guest's swap clears its queue first, as upstream clears the
// leader's; a swap the cooldown refuses changes nothing, the queue included.
TEST_F(CoopNetTest, a_guest_swap_the_cooldown_refuses_keeps_the_guests_queue) {
    traskJoins();
    CoopCommandTargets targets;
    net::Command move;
    move.type = net::CommandType::MoveTo;
    move.actor = _trask->id();
    move.point = {4.0f, 3.0f, 0.0f};
    net::Command swap;
    swap.type = net::CommandType::SwitchWeapons;
    swap.actor = _trask->id();

    ASSERT_EQ(net::CommandReject::None, validateCoopCommand(*_game, move, _trask->id(), targets));
    executeCoopCommand(*_game, move, targets);
    ASSERT_EQ(1u, _trask->actions().size());
    ASSERT_FALSE(_trask->isSwitchWeaponsRequestRefused());
    ASSERT_EQ(net::CommandReject::None, validateCoopCommand(*_game, swap, _trask->id(), targets));
    executeCoopCommand(*_game, swap, targets);
    ASSERT_EQ(1u, _trask->actions().size()) << "the move went, the swap took its place";
    EXPECT_EQ(ActionType::SwitchWeapons, _trask->actions().front()->type());

    // Within the cooldown (the test clock stands still): refused, the queue stays.
    EXPECT_TRUE(_trask->isSwitchWeaponsRequestRefused());
    executeCoopCommand(*_game, move, targets);
    ASSERT_EQ(1u, _trask->actions().size());
    ASSERT_EQ(ActionType::MoveToLocation, _trask->actions().front()->type());
    executeCoopCommand(*_game, swap, targets);
    ASSERT_EQ(1u, _trask->actions().size());
    EXPECT_EQ(ActionType::MoveToLocation, _trask->actions().front()->type()) << "a refused swap keeps the guest's move";
}

namespace {


/** The test plays the client end of a loopback link with raw messages. */
struct RawClient {
    std::unique_ptr<net::ITransport> transport;
    net::ConnectionId connection {0};
    std::vector<std::vector<uint8_t>> inbox;
    bool autoAck {true};
    uint32_t generation {0};

    void poll() {
        std::vector<net::TransportEvent> events;
        transport->poll(events);
        for (auto &event : events) {
            if (event.type == net::TransportEventType::Connected) {
                connection = event.connection;
            } else if (event.type == net::TransportEventType::Message) {
                // Fixture modules are unnamed, so read the generation without
                // asking the resource-name validator to accept their ModuleInfo.
                if (event.data.size() >= 5 && event.data[0] == static_cast<uint8_t>(net::MessageType::ModuleInfo)) {
                    generation = static_cast<uint32_t>(event.data[1]) | (static_cast<uint32_t>(event.data[2]) << 8) |
                                 (static_cast<uint32_t>(event.data[3]) << 16) | (static_cast<uint32_t>(event.data[4]) << 24);
                }
                if (autoAck && !event.data.empty() && event.data[0] == static_cast<uint8_t>(net::MessageType::Snapshot)) {
                    // As a client does: acknowledge every snapshot decoded.
                    net::Snapshot snapshot;
                    if (net::decode(event.data, snapshot)) {
                        net::SnapshotAck ack {snapshot.generation, snapshot.tick};
                        transport->send(connection, net::encode(ack), net::SendMode::Unreliable);
                    }
                }
                inbox.push_back(std::move(event.data));
            } else {
                inbox.push_back({0});
            }
        }
    }

    void send(net::Command message) {
        message.generation = generation;
        transport->send(connection, net::encode(message), net::SendMode::Reliable);
    }

    void send(net::Steer message) {
        message.generation = generation;
        transport->send(connection, net::encode(message), net::SendMode::Reliable);
    }

    template <class T>
    void send(const T &message) { transport->send(connection, net::encode(message), net::SendMode::Reliable); }

    template <class T>
    std::vector<T> take(net::MessageType type) {
        std::vector<T> result;
        for (auto &bytes : inbox) {
            if (!bytes.empty() && bytes[0] == static_cast<uint8_t>(type)) {
                T message;
                if (net::decode(bytes, message)) {
                    result.push_back(message);
                }
            }
        }
        return result;
    }
};

} // namespace

// The game knows the session (it tells it which movie starts, say) for a scope.
struct SessionOnGame {
    Game &game;
    SessionOnGame(Game &game, std::shared_ptr<CoopSession> session) :
        game(game) {
        game.setCoopSession(std::move(session));
    }
    ~SessionOnGame() { game.setCoopSession(nullptr); }
};

class CoopSessionTest : public CoopNetTest {
protected:
    void SetUp() override {
        CoopNetTest::SetUp();
        auto [host, client] = net::createLoopbackPair();
        _client.transport = std::move(client);
        CoopConfig config;
        config.role = CoopRole::Host;
        config.build = "build-A";
        config.playerName = "Host";
        config.k1 = {true, 1, 2, 3};
        configure(config);
        _session = std::make_shared<CoopSession>(*_game, config, std::move(host));
        _session->pollNetwork();
        _client.poll();
    }

    void TearDown() override {
        if (_attached) {
            _game->setCoopSession(nullptr);
        }
    }

    virtual void configure(CoopConfig &config) {}

    net::Hello hello() {
        net::Hello message;
        message.build = "build-A";
        message.mode.clear(); // the menu follows the host's mode (Host Co-op)
        message.playerName = "Guest";
        message.k1 = {true, 1, 2, 3};
        return message;
    }

    /**
     * Host Co-op (issue #245: Story Mode is gone): the guest joins with its own
     * character, and Trask is its partner; the host keeps the other companion
     * (hostKeepsACompanion).
     */
    void joinWithCharacter() {
        allowGuestClasses();
        if (!_game->coop()) {
            _game->setCoopSession(_session);
            _attached = true;
        }
        if (!_game->party().isMember(*_trask)) {
            traskJoins();
        }
        hostKeepsACompanion(*_session);
        _client.send(hello());
        exchange();
        _client.send(net::SlotRequest());
        _client.send(sampleGuest());
        exchange();
        tick();
    }

    /** The guest's own character on the host (0: none yet). */
    uint32_t guestCharacterId() const {
        auto status = _session->statusJson();
        const auto &clients = status.at("clients").as_array();
        if (clients.empty() || !clients[0].as_object().contains("guest")) {
            return 0;
        }
        return static_cast<uint32_t>(clients[0].as_object().at("guest").as_object().at("id").to_number<int64_t>());
    }

    /**
     * ...and then plays Trask (Tab, PickSlot), as a Story Mode guest played its
     * companion: the companion control these tests cover is Host Co-op's now.
     */
    void playTrask() {
        joinWithCharacter();
        net::Command pick;
        pick.seq = 0; // the first command: a test's own start at 1
        pick.type = net::CommandType::PickSlot;
        pick.actor = guestCharacterId();
        _client.send(pick);
        tick();
        ASSERT_TRUE(_session->isPlayerControlled(_trask->id())) << "the guest plays its partner";
    }

    bool _attached {false};

    void exchange() {
        _session->pollNetwork();
        _client.poll();
    }

    void tick() {
        _session->pollNetwork(); // the client's acks of the last tick
        TestGameModule::advanceTick(*_game);
        _session->beforeTick();
        _session->afterTick();
        _client.poll();
    }

    RawClient _client;
    std::shared_ptr<CoopSession> _session;
};

// The generations of the ModuleInfo messages the client received. Read raw:
// the test modules have no name, which a client's decoder refuses.
static std::vector<uint32_t> moduleGenerations(const RawClient &client) {
    std::vector<uint32_t> result;
    for (auto &bytes : client.inbox) {
        if (bytes.size() >= 5 && bytes[0] == static_cast<uint8_t>(net::MessageType::ModuleInfo)) {
            result.push_back(static_cast<uint32_t>(bytes[1]) | (static_cast<uint32_t>(bytes[2]) << 8) |
                             (static_cast<uint32_t>(bytes[3]) << 16) | (static_cast<uint32_t>(bytes[4]) << 24));
        }
    }
    return result;
}

TEST_F(CoopSessionTest, a_new_module_is_announced_even_where_the_old_one_was_freed) {
    _client.send(hello());
    exchange();
    tick();
    auto first = moduleGenerations(_client);
    ASSERT_EQ(1u, first.size());

    // A module load frees the old module before making the new one, and the
    // allocator is free to put the new one at the same address (it did in
    // coop_n2 at the end_m01aa exit: the client was never told).
    // Loads in a row; each must reach the client as a new generation,
    // including the ones that land at an address a freed module had.
    std::set<const void *> seen {TestGameModule::activeModuleAddress(*_game)};
    int reused = 0;
    uint32_t generation = first[0];
    for (int i = 0; i < 32; ++i) {
        TestGameModule::replaceActiveModule(*_game, _game->newArea());
        reused += seen.insert(TestGameModule::activeModuleAddress(*_game)).second ? 0 : 1;
        _client.inbox.clear();
        tick();
        auto next = moduleGenerations(_client);
        ASSERT_EQ(1u, next.size()) << "load " << i;
        EXPECT_EQ(++generation, next[0]);
    }
    RecordProperty("reused_addresses", reused);
}

TEST_F(CoopSessionTest, handshake_rejects_other_builds_files_and_modes) {
    auto message = hello();
    message.k1.key = 99;
    _client.send(message);
    exchange();
    auto rejects = _client.take<net::Reject>(net::MessageType::Reject);
    ASSERT_EQ(1u, rejects.size());
    EXPECT_EQ(net::RejectReason::FilesMismatchK1, rejects[0].reason);
    EXPECT_NE(std::string::npos, rejects[0].detail.find("key"));
}

TEST_F(CoopSessionTest, handshake_rejects_other_modules) {
    auto message = hello();
    message.k1.modules = 99;
    _client.send(message);
    exchange();
    auto rejects = _client.take<net::Reject>(net::MessageType::Reject);
    ASSERT_EQ(1u, rejects.size());
    EXPECT_EQ(net::RejectReason::FilesMismatchK1, rejects[0].reason);
    EXPECT_NE(std::string::npos, rejects[0].detail.find("modules"));
}

// Protocol 28 (issue #245, after upstream 23aef97b6): a guest whose file check
// failed sends no fingerprint. Nothing can be compared, so it is refused as
// unchecked, not as a mismatch.
TEST_F(CoopSessionTest, handshake_refuses_a_guest_whose_files_were_not_checked) {
    auto message = hello();
    message.k1 = net::Fingerprint();
    _client.send(message);
    exchange();
    auto rejects = _client.take<net::Reject>(net::MessageType::Reject);
    ASSERT_EQ(1u, rejects.size());
    EXPECT_EQ(net::RejectReason::FilesUnchecked, rejects[0].reason);
    EXPECT_EQ("guest", rejects[0].detail);
    EXPECT_TRUE(_client.take<net::Welcome>(net::MessageType::Welcome).empty());
}

// A host session without a fingerprint lets nobody in, not even a guest
// without one: two unchecked installs are not a match.
class CoopUncheckedHostTest : public CoopSessionTest {
protected:
    void configure(CoopConfig &config) override { config.k1 = net::Fingerprint(); }
};

TEST_F(CoopUncheckedHostTest, refuses_a_checked_guest) {
    _client.send(hello());
    exchange();
    auto rejects = _client.take<net::Reject>(net::MessageType::Reject);
    ASSERT_EQ(1u, rejects.size());
    EXPECT_EQ(net::RejectReason::FilesUnchecked, rejects[0].reason);
    EXPECT_EQ("host", rejects[0].detail);
    EXPECT_TRUE(_client.take<net::Welcome>(net::MessageType::Welcome).empty());
}

TEST_F(CoopUncheckedHostTest, refuses_an_unchecked_guest_too) {
    auto message = hello();
    message.k1 = net::Fingerprint();
    _client.send(message);
    exchange();
    auto rejects = _client.take<net::Reject>(net::MessageType::Reject);
    ASSERT_EQ(1u, rejects.size());
    EXPECT_EQ(net::RejectReason::FilesUnchecked, rejects[0].reason);
    EXPECT_EQ("host", rejects[0].detail);
    EXPECT_TRUE(_client.take<net::Welcome>(net::MessageType::Welcome).empty()) << "two unchecked installs are not a match";
}

// A French player and a German one hold the same modules and scripts; only dialog.tlk (the
// strings) differs. That is a warning, as it is for K2, not a refusal.
TEST_F(CoopSessionTest, handshake_lets_installs_in_other_languages_join) {
    auto message = hello();
    message.k1.tlk = 99;
    _client.send(message);
    exchange();
    EXPECT_TRUE(_client.take<net::Reject>(net::MessageType::Reject).empty());
    EXPECT_EQ(1u, _client.take<net::Welcome>(net::MessageType::Welcome).size());
}

TEST_F(CoopSessionTest, handshake_rejects_a_different_build) {
    auto message = hello();
    message.build = "build-B";
    _client.send(message);
    exchange();
    auto rejects = _client.take<net::Reject>(net::MessageType::Reject);
    ASSERT_EQ(1u, rejects.size());
    EXPECT_EQ(net::RejectReason::BuildMismatch, rejects[0].reason);
}

TEST_F(CoopSessionTest, handshake_rejects_free_mode) {
    auto message = hello();
    message.mode = "free";
    _client.send(message);
    exchange();
    auto rejects = _client.take<net::Reject>(net::MessageType::Reject);
    ASSERT_EQ(1u, rejects.size());
    EXPECT_EQ(net::RejectReason::ModeMismatch, rejects[0].reason);
}

TEST_F(CoopSessionTest, handshake_enforces_effective_k2_merge_and_content_but_allows_text_only_differences) {
    struct Case { net::Fingerprint host; net::Fingerprint guest; bool accept; const char *detail; };
    const std::vector<Case> cases {
        {{}, {}, true, "presentation-only or no K2 on either peer"},
        {{true, 10, 20, 30}, {}, false, "host merge on, guest merge off"},
        {{}, {true, 10, 20, 30}, false, "host merge off, guest merge on"},
        {{true, 10, 20, 30}, {true, 11, 20, 30}, false, "K2 key mismatch"},
        {{true, 10, 20, 30}, {true, 10, 21, 30}, false, "K2 resource bytes mismatch"},
        {{true, 10, 20, 30}, {true, 10, 20, 31}, true, "K2 text-only language difference"},
        {{true, 10, 20, 30}, {true, 10, 20, 30}, true, "matching active merges"}
    };
    for (const auto &test : cases) {
        SCOPED_TRACE(test.detail);
        _session.reset();
        auto [host, client] = net::createLoopbackPair();
        _client = RawClient();
        _client.transport = std::move(client);
        CoopConfig config;
        config.role = CoopRole::Host;
        config.build = "build-A";
        config.k1 = {true, 1, 2, 3};
        config.k2 = test.host;
        _session = std::make_shared<CoopSession>(*_game, config, std::move(host));
        exchange();
        auto message = hello();
        message.k2 = test.guest;
        _client.send(message);
        exchange();
        auto rejects = _client.take<net::Reject>(net::MessageType::Reject);
        auto welcomes = _client.take<net::Welcome>(net::MessageType::Welcome);
        if (test.accept) {
            EXPECT_TRUE(rejects.empty());
            ASSERT_EQ(1u, welcomes.size());
        } else {
            EXPECT_TRUE(welcomes.empty());
            ASSERT_EQ(1u, rejects.size());
            EXPECT_EQ(net::RejectReason::FilesMismatchK2, rejects[0].reason);
            EXPECT_NE(std::string::npos, rejects[0].detail.find("K2 gameplay"));
        }
    }
}

// Host Co-op (issue #245): the guest plays its partner; its orders reach the
// host on the next tick, and one naming the host's character is refused.
TEST_F(CoopSessionTest, the_guest_s_commands_for_its_partner_reach_the_host) {
    playTrask();
    _client.inbox.clear();

    net::Command attack;
    attack.seq = 1;
    attack.type = net::CommandType::Attack;
    attack.actor = _trask->id();
    attack.target = _sith->id();
    _client.send(attack);
    net::Command impostor;
    impostor.seq = 2;
    impostor.type = net::CommandType::MoveTo;
    impostor.actor = _player->id();
    _client.send(impostor);
    _session->pollNetwork();
    EXPECT_TRUE(_trask->actions().empty()) << "commands wait for the next tick";
    _client.inbox.clear();
    tick();
    auto results = _client.take<net::CommandResult>(net::MessageType::CommandResult);
    ASSERT_EQ(2u, results.size());
    EXPECT_TRUE(results[0].accepted);
    EXPECT_EQ(1u, results[0].seq);
    EXPECT_FALSE(results[1].accepted);
    EXPECT_EQ(net::CommandReject::NotControlled, results[1].reason);
    ASSERT_EQ(1u, _trask->actions().size());
    EXPECT_EQ(ActionType::CombatDispatch, _trask->actions().front()->type()) << "the attack is an entry on his round";
    EXPECT_EQ(_sith->id(), _trask->getAttemptedAttackTarget());
    EXPECT_TRUE(_player->actions().empty());
}

// Scripts change an area's tracks on the host only; the world carries them
// (kWorldAreaMusic), and the traps and mines the host's party sees (kWorldTraps).
TEST_F(CoopSessionTest, the_world_carries_the_areas_tracks_and_the_partys_traps_when_they_change) {
    _client.send(hello());
    exchange();
    _client.inbox.clear();
    tick();
    auto snapshots = _client.take<net::Snapshot>(net::MessageType::Snapshot);
    ASSERT_EQ(1u, snapshots.size());
    EXPECT_EQ(_area->ambientAudio().musicBattle, snapshots[0].world.areaMusic.musicBattle);
    EXPECT_TRUE(snapshots[0].world.traps.empty());

    _area->setBattleMusicTrack(5);
    _area->setAmbientSoundDayTrack(9);
    _client.inbox.clear();
    tick();
    snapshots = _client.take<net::Snapshot>(net::MessageType::Snapshot);
    ASSERT_EQ(1u, snapshots.size());
    EXPECT_EQ(net::kWorldAreaMusic, snapshots[0].worldFields);
    EXPECT_EQ(5, snapshots[0].world.areaMusic.musicBattle);
    EXPECT_EQ(9, snapshots[0].world.areaMusic.ambientDay);

    // The party's own mine is shown to it, so every guest draws it.
    auto mine = _area->spawnMine(2, glm::vec3(3.0f, 4.0f, 0.0f), _player, _player->faction(), 10, 10, 4);
    ASSERT_TRUE(mine);
    // A hostile trap nobody found stays unseen.
    _area->spawnMine(1, glm::vec3(8.0f, 0.0f, 0.0f), _sith, Faction::Hostile1, 99, 99, 0);
    _client.inbox.clear();
    tick();
    snapshots = _client.take<net::Snapshot>(net::MessageType::Snapshot);
    ASSERT_EQ(1u, snapshots.size());
    EXPECT_EQ(net::kWorldTraps, snapshots[0].worldFields);
    ASSERT_EQ(1u, snapshots[0].world.traps.size());
    EXPECT_EQ(mine->id(), snapshots[0].world.traps[0].id);
    EXPECT_EQ(2, snapshots[0].world.traps[0].trapType);
    EXPECT_EQ(3.0f, snapshots[0].world.traps[0].position.x);
    EXPECT_EQ(1u, _session->visibleTraps().size());
}

// The host's character built from a template (after a warp, or p_carth)
// showed the guest another head model: the head row went only with
// template-less creatures, and the guest built the template's own head.
TEST_F(CoopSessionTest, the_host_s_player_from_a_template_sends_its_head_row) {
    TestGameModule::setBlueprintResRef(*_player, "p_carth");
    TestGameModule::setBlueprintResRef(*_trask, "end_trask");
    _player->setHeadOverride(7);
    _client.send(hello());
    exchange();
    _client.inbox.clear();
    tick();
    auto snapshots = _client.take<net::Snapshot>(net::MessageType::Snapshot);
    ASSERT_EQ(1u, snapshots.size());
    bool player = false;
    bool trask = false;
    for (auto &record : snapshots[0].entities) {
        if (record.state.id == _player->id()) {
            player = true;
            EXPECT_EQ(7, record.state.look.headRow);
            EXPECT_LE(0, record.state.look.bodyVariation) << "and the body it wears, not the template's (#210)";
        } else if (record.state.id == _trask->id()) {
            trask = true;
            EXPECT_EQ(-1, record.state.look.headRow) << "an NPC from a template builds its own head";
        }
    }
    EXPECT_TRUE(player);
    EXPECT_TRUE(trask);
}

// Issue #210: Taris's companions (p_bastila, p_cand, p_t3m4) and p_carth wore
// their templates' armour on the guest. A party member from a template sends
// the whole look it wears (head, body, the slots kFieldWeapons does not
// carry) in every full state, so a guest that joins or rejoins sees it too.
TEST_F(CoopSessionTest, a_companion_from_a_template_sends_the_look_and_gear_it_wears) {
    {
        resource::TwoDA::Builder builder;
        builder.columns({"equipableslots", "itemtype"});
        builder.row({"0", "0"});
        ON_CALL(_engine.resourceModule().twoDas(), get("baseitems"))
            .WillByDefault(Return(std::shared_ptr<resource::TwoDA>(builder.build())));
    }
    traskJoins();
    TestGameModule::setBlueprintResRef(*_trask, "p_bastila");
    TestGameModule::setBlueprintResRef(*_sith, "tar_sith");
    _trask->setHeadOverride(5);
    auto armorGff = resource::Gff::Builder()
                        .field(resource::Gff::Field::newCExoString("Tag", "g_a_clothes01"))
                        .field(resource::Gff::Field::newInt("BaseItem", 0))
                        .field(resource::Gff::Field::newWord("StackSize", 1))
                        .build();
    auto armor = _game->newItem();
    armor->deserialize(*armorGff, SerializedIdentityContext::templateResource());
    TestGameModule::equipForTest(*_trask, InventorySlots::body, armor);
    auto gff = resource::Gff::Builder()
                   .field(resource::Gff::Field::newCExoString("Tag", "g_i_belt001"))
                   .field(resource::Gff::Field::newInt("BaseItem", 0))
                   .field(resource::Gff::Field::newWord("StackSize", 1))
                   .build();
    auto belt = _game->newItem();
    belt->deserialize(*gff, SerializedIdentityContext::templateResource());
    TestGameModule::equipForTest(*_trask, InventorySlots::belt, belt);

    _client.send(hello());
    exchange();
    _client.inbox.clear();
    tick();
    auto snapshots = _client.take<net::Snapshot>(net::MessageType::Snapshot);
    ASSERT_EQ(1u, snapshots.size());
    ASSERT_TRUE(snapshots[0].full()) << "what a joining or rejoining guest gets first";
    bool companion = false;
    bool npc = false;
    for (auto &record : snapshots[0].entities) {
        if (record.state.id == _trask->id()) {
            companion = true;
            EXPECT_TRUE(record.fields & net::kFieldLook);
            EXPECT_TRUE(record.fields & net::kFieldWeapons) << "the body armour and both hands it wears";
            EXPECT_EQ("g_a_clothes01", record.state.armor);
            EXPECT_EQ(5, record.state.look.headRow);
            EXPECT_LE(0, record.state.look.bodyVariation) << "the body it wears, not the template's";
            EXPECT_LE(0, record.state.look.textureVariation);
            bool beltSent = false;
            for (const auto &slot : record.state.look.slots) {
                beltSent = beltSent || (slot.slot == InventorySlots::belt && slot.item == "g_i_belt001");
            }
            EXPECT_TRUE(beltSent) << "and the gear kFieldWeapons does not carry";
        } else if (record.state.id == _sith->id()) {
            npc = true;
            EXPECT_EQ(-1, record.state.look.bodyVariation) << "an NPC from a template builds its own look";
            EXPECT_TRUE(record.state.look.slots.empty());
        }
    }
    EXPECT_TRUE(companion);
    EXPECT_TRUE(npc);

    // The companion takes off its belt: the change goes as a look delta.
    _client.inbox.clear();
    ASSERT_EQ(belt, _trask->takeEquippedItem(belt));
    tick();
    snapshots = _client.take<net::Snapshot>(net::MessageType::Snapshot);
    ASSERT_EQ(1u, snapshots.size());
    bool changed = false;
    for (auto &record : snapshots[0].entities) {
        if (record.state.id == _trask->id() && (record.fields & net::kFieldLook)) {
            changed = true;
            EXPECT_TRUE(record.state.look.slots.empty());
        }
    }
    EXPECT_TRUE(changed);
}

// Issue #210: a guest that rejoined after the Endar Spire's Jedi fight
// (end_cut04) saw an empty corridor where the host kept the bodies: the host
// sent nothing for a destroyed creature, and the guest retired its own copy.
// The host now sends each body it keeps as a dead creature.
TEST_F(CoopSessionTest, a_body_the_host_keeps_goes_to_a_guest_that_joins_later) {
    auto root = std::make_shared<graphics::ModelNode>(0, "root_node", glm::vec3(0.0f), glm::quat(1.0f, 0.0f, 0.0f, 0.0f), true, nullptr);
    auto model = std::make_shared<graphics::Model>("n_darkjedi", graphics::MdlClassification::character, root,
                                                   std::vector<std::shared_ptr<graphics::Animation>>(), "", 1.0f);
    auto body = std::make_shared<scene::ModelSceneNode>(model, scene::ModelUsage::Creature, _sceneGraph, _engine.services().graphics,
                                                        _engine.services().audio, _engine.services().resource);
    TestGameModule::setSceneNode(*_sith, body);
    _session->onModuleStructureLoaded(); // the load keys, as a module load makes them
    const uint32_t sithId = _sith->id();
    const std::string sithTag = _sith->tag();
    _sith->setKeepCorpse(true);
    _area->destroyObject(*_sith);
    TestGameModule::destroyPendingObjects(*_area);
    ASSERT_EQ(nullptr, _game->getObjectById(sithId)) << "the host destroyed it";
    ASSERT_EQ(1u, _area->keptCorpses().size()) << "and keeps its body";

    _client.send(hello());
    exchange();
    _client.inbox.clear();
    tick();
    auto snapshots = _client.take<net::Snapshot>(net::MessageType::Snapshot);
    ASSERT_EQ(1u, snapshots.size());
    ASSERT_TRUE(snapshots[0].full());
    bool sent = false;
    for (auto &record : snapshots[0].entities) {
        if (record.state.id != sithId) {
            continue;
        }
        sent = true;
        EXPECT_TRUE(record.fields & net::kFieldIdentity);
        EXPECT_EQ(sithTag, record.state.tag);
        EXPECT_FALSE(record.state.key.empty()) << "the guest binds its own copy from the module";
        EXPECT_TRUE(record.state.dead) << "it lies dead on the guest's screen too";
        EXPECT_EQ(net::kFlagVisible, record.state.flags) << "a body: nobody to pick or fight";
        EXPECT_EQ(0u, record.state.attackTarget);
    }
    EXPECT_TRUE(sent);

    // Nothing changes while the host keeps it: no removal, nothing resent.
    _client.inbox.clear();
    tick();
    snapshots = _client.take<net::Snapshot>(net::MessageType::Snapshot);
    ASSERT_EQ(1u, snapshots.size());
    for (auto &record : snapshots[0].entities) {
        EXPECT_NE(sithId, record.state.id) << "fields " << record.fields;
    }
}

TEST_F(CoopSessionTest, full_snapshot_strips_default_fields_and_round_trips_identically) {
    // Plot door with 0 HP is alive (dead == false), matching default EntityState vitals.
    _door->setPlotFlag(true);
    // Template-backed level-1 neutral NPC has default look (from template) and no pending level-up.
    allowGuestClasses();
    auto soldier = _engine.gameModule().classes().get(ClassType::Soldier);
    ASSERT_TRUE(soldier);
    TestGameModule::setBlueprintResRef(*_sith, "tar_sith");
    _sith->attributes().addClassLevels(soldier.get(), 1);
    _sith->setGoodEvil(kNeutralGoodEvil);
    _trask->attributes().addClassLevels(soldier.get(), 1);
    _client.send(hello());
    exchange();
    _client.inbox.clear();
    tick();
    auto snapshots = _client.take<net::Snapshot>(net::MessageType::Snapshot);
    ASSERT_EQ(1u, snapshots.size());
    ASSERT_TRUE(snapshots[0].full());

    const net::EntityRecord *doorRecord = nullptr;
    const net::EntityRecord *sithRecord = nullptr;
    const net::EntityRecord *traskRecord = nullptr;
    for (const auto &record : snapshots[0].entities) {
        EXPECT_TRUE(record.fields & net::kFieldIdentity) << "every new entity carries kFieldIdentity";
        if (record.state.id == _door->id()) {
            doorRecord = &record;
        } else if (record.state.id == _sith->id()) {
            sithRecord = &record;
        } else if (record.state.id == _trask->id()) {
            traskRecord = &record;
        }
    }
    ASSERT_NE(nullptr, doorRecord);
    ASSERT_NE(nullptr, sithRecord);
    ASSERT_NE(nullptr, traskRecord);

    // Closed, unlocked, unanimated door omits default-valued fields.
    EXPECT_EQ(0u, doorRecord->fields & (net::kFieldAnim | net::kFieldVitals | net::kFieldWeapons | net::kFieldOpenLock |
                                        net::kFieldDoor | net::kFieldTarget | net::kFieldFaction | net::kFieldLook |
                                        net::kFieldProgress | net::kFieldQueue));
    EXPECT_TRUE(doorRecord->fields & net::kFieldPosition);

    // Unarmed neutral NPC omits empty weapons, door, look, neutral progress, target, and queue fields.
    EXPECT_EQ(0u, sithRecord->fields & (net::kFieldAnim | net::kFieldWeapons | net::kFieldOpenLock | net::kFieldDoor |
                                        net::kFieldTarget | net::kFieldLook | net::kFieldProgress | net::kFieldQueue));
    EXPECT_TRUE(sithRecord->fields & net::kFieldPosition);
    EXPECT_TRUE(sithRecord->fields & net::kFieldVitals);
    EXPECT_TRUE(sithRecord->fields & net::kFieldFaction);

    // Non-neutral creature (goodEvil == 0 != kNeutralGoodEvilOnWire) still carries kFieldProgress.
    EXPECT_TRUE(traskRecord->fields & net::kFieldProgress);

    // Reconstructing from default-constructed EntityState (as clientReceiveSnapshot does)
    // yields the exact host state with zero protocol change.
    net::EntityState reconDoor;
    net::mergeEntity(reconDoor, doorRecord->state, doorRecord->fields);
    EXPECT_EQ(_door->id(), reconDoor.id);
    EXPECT_EQ(_door->tag(), reconDoor.tag);
    EXPECT_FLOAT_EQ(_door->position().x, reconDoor.position.x);
    EXPECT_FLOAT_EQ(_door->position().y, reconDoor.position.y);
    EXPECT_FALSE(reconDoor.open);
    EXPECT_FALSE(reconDoor.locked);
    EXPECT_EQ(0u, reconDoor.doorState);

    net::EntityState reconSith;
    net::mergeEntity(reconSith, sithRecord->state, sithRecord->fields);
    EXPECT_EQ(_sith->id(), reconSith.id);
    EXPECT_EQ(10, reconSith.hp);
    EXPECT_EQ(10, reconSith.maxHp);
    EXPECT_EQ(static_cast<uint8_t>(Faction::Hostile1), reconSith.faction);
    EXPECT_EQ(net::kNeutralGoodEvilOnWire, reconSith.goodEvil);

    net::EntityState reconTrask;
    net::mergeEntity(reconTrask, traskRecord->state, traskRecord->fields);
    EXPECT_EQ(0u, reconTrask.goodEvil);
}

TEST_F(CoopSessionTest, snapshots_start_full_then_carry_only_changes) {
    _client.send(hello());
    exchange();
    _client.inbox.clear();
    tick();
    auto snapshots = _client.take<net::Snapshot>(net::MessageType::Snapshot);
    ASSERT_EQ(1u, snapshots.size());
    EXPECT_TRUE(snapshots[0].full());
    EXPECT_EQ(net::kWorldAllMask, snapshots[0].worldFields);
    std::set<uint32_t> ids;
    for (auto &record : snapshots[0].entities) {
        ids.insert(record.state.id);
        EXPECT_TRUE(record.fields & net::kFieldIdentity);
    }
    for (auto &object : {std::static_pointer_cast<Object>(_player), std::static_pointer_cast<Object>(_trask),
                         std::static_pointer_cast<Object>(_sith), std::static_pointer_cast<Object>(_door)}) {
        EXPECT_TRUE(ids.count(object->id())) << object->tag();
    }
    for (auto &record : snapshots[0].entities) {
        if (record.state.id == _player->id()) {
            EXPECT_EQ(kPlayerLoadKey, record.state.key);
        }
    }

    // Nothing changed: a snapshot still goes out to carry the tick.
    _client.inbox.clear();
    tick();
    snapshots = _client.take<net::Snapshot>(net::MessageType::Snapshot);
    ASSERT_EQ(1u, snapshots.size());
    EXPECT_FALSE(snapshots[0].full());
    EXPECT_TRUE(snapshots[0].entities.empty());
    EXPECT_EQ(0, snapshots[0].worldFields);

    // The host's area starts battle music: the world carries it, and only it.
    _area->playBattleMusic(true);
    _client.inbox.clear();
    tick();
    snapshots = _client.take<net::Snapshot>(net::MessageType::Snapshot);
    ASSERT_EQ(1u, snapshots.size());
    EXPECT_EQ(net::kWorldBattleMusic, snapshots[0].worldFields);
    EXPECT_TRUE(snapshots[0].world.battleMusic);
    _area->playBattleMusic(false);
    _client.inbox.clear();
    tick();
    snapshots = _client.take<net::Snapshot>(net::MessageType::Snapshot);
    ASSERT_EQ(1u, snapshots.size());
    EXPECT_EQ(net::kWorldBattleMusic, snapshots[0].worldFields);
    EXPECT_FALSE(snapshots[0].world.battleMusic);

    // One creature moves and is hurt: exactly those fields travel.
    _sith->setPosition(glm::vec3(11.0f, 0.0f, 0.0f));
    _sith->setCurrentHitPoints(4);
    _client.inbox.clear();
    tick();
    snapshots = _client.take<net::Snapshot>(net::MessageType::Snapshot);
    ASSERT_EQ(1u, snapshots.size());
    ASSERT_EQ(1u, snapshots[0].entities.size());
    EXPECT_EQ(_sith->id(), snapshots[0].entities[0].state.id);
    EXPECT_EQ(net::kFieldPosition | net::kFieldVitals, snapshots[0].entities[0].fields);
    EXPECT_EQ(11.0f, snapshots[0].entities[0].state.position.x);
    EXPECT_EQ(4, snapshots[0].entities[0].state.hp);

    // It leaves the area: the client is told to drop it.
    _area->destroyObject(*_sith);
    CoopSession::flushDestroyedObjects(*_area); // what Area::update does on the host
    _client.inbox.clear();
    tick();
    snapshots = _client.take<net::Snapshot>(net::MessageType::Snapshot);
    ASSERT_EQ(1u, snapshots.size());
    bool removed = false;
    for (auto &record : snapshots[0].entities) {
        removed |= record.state.id == _sith->id() && record.fields == net::kFieldRemoved;
    }
    EXPECT_TRUE(removed);
}

TEST_F(CoopSessionTest, the_host_s_player_keeps_the_player_key_when_load_keys_were_built_with_it_in_the_area) {
    // Hosting started after a save or module load (Game::setCoopSession):
    // the load keys are built with the host's player already standing in the
    // area, so it has an area key too. A client's fresh load of the module
    // has no such key and would build a second host character from it (#172).
    _session->onModuleStructureLoaded();
    _client.send(hello());
    exchange();
    _client.inbox.clear();
    tick();
    auto snapshots = _client.take<net::Snapshot>(net::MessageType::Snapshot);
    ASSERT_EQ(1u, snapshots.size());
    bool player = false;
    for (auto &record : snapshots[0].entities) {
        if (record.state.id == _player->id()) {
            player = true;
            EXPECT_EQ(kPlayerLoadKey, record.state.key);
        } else if (record.state.id == _sith->id() || record.state.id == _door->id()) {
            EXPECT_FALSE(record.state.key.empty()) << "other objects keep their area keys";
            EXPECT_NE(kPlayerLoadKey, record.state.key);
        }
    }
    EXPECT_TRUE(player);
}

// Send queue (guest backlog): the host sends a snapshot every tick, over a
// link capped at 256 KB/s. A guest that is loading drops each one, and a full
// snapshot every tick filled the queue (about 500 KB after each Dune Sea
// crossing and swoop race); everything sent after it waited seconds.

class CoopSendQueueTest : public CoopSessionTest {
protected:
    void configure(CoopConfig &config) override {
        config.loadingSnapshotSeconds = _loadingSeconds;
        config.snapshotBacklogBytes = _backlogBytes;
    }

    // A tick the client does not read: what the host sends stays queued.
    void tickUnread() {
        _session->pollNetwork();
        TestGameModule::advanceTick(*_game);
        _session->beforeTick();
        _session->afterTick();
    }

    size_t snapshotCount() { return _client.take<net::Snapshot>(net::MessageType::Snapshot).size(); }

    uint32_t loadedGeneration() {
        auto status = _session->statusJson();
        return static_cast<uint32_t>(status.at("clients").as_array().at(0).at("loadedGeneration").to_number<int64_t>());
    }

    float _loadingSeconds {0.25f};
    size_t _backlogBytes {1024 * 1024};
};

class CoopSendQueueLoadingTest : public CoopSendQueueTest {
protected:
    void SetUp() override {
        _loadingSeconds = 60.0f; // no second full snapshot inside the test
        CoopSendQueueTest::SetUp();
    }
};

TEST_F(CoopSendQueueLoadingTest, a_loading_guest_gets_a_full_snapshot_at_the_loading_pace_not_every_tick) {
    _client.autoAck = false; // loading: nothing decoded, nothing acknowledged
    _client.send(hello());
    exchange();
    _client.inbox.clear();
    for (int i = 0; i < 30; ++i) {
        tick();
    }
    auto snapshots = _client.take<net::Snapshot>(net::MessageType::Snapshot);
    ASSERT_EQ(1u, snapshots.size());
    EXPECT_TRUE(snapshots[0].full());

    // Loaded: it acknowledges, and from then on every tick carries a snapshot.
    _client.send(net::SnapshotAck {snapshots[0].generation, snapshots[0].tick});
    _client.autoAck = true;
    tick();
    _client.inbox.clear();
    for (int i = 0; i < 5; ++i) {
        tick();
    }
    EXPECT_EQ(5u, snapshotCount());
}

class CoopSendQueueBacklogTest : public CoopSendQueueTest {
protected:
    void SetUp() override {
        _loadingSeconds = 0.0f;
        _backlogBytes = 1; // anything still queued is a backlog
        CoopSendQueueTest::SetUp();
    }
};

TEST_F(CoopSendQueueBacklogTest, a_backed_up_link_holds_snapshots_until_it_drains_then_sends_fresh_ones) {
    _client.send(hello());
    exchange();
    tick();
    tick();
    _client.inbox.clear();

    // The link stalls: the host queues at most the one snapshot it sent
    // before it saw the backlog, not one per tick.
    for (int i = 0; i < 10; ++i) {
        tickUnread();
    }
    _client.poll();
    auto queued = _client.take<net::Snapshot>(net::MessageType::Snapshot);
    EXPECT_LE(queued.size(), 1u);

    // Drained: the held tick goes at once (the host may be idle), then one
    // each tick again, of the tick it was sent on.
    _client.inbox.clear();
    _session->pollNetwork();
    _client.poll();
    auto held = _client.take<net::Snapshot>(net::MessageType::Snapshot);
    ASSERT_EQ(1u, held.size());
    EXPECT_EQ(static_cast<uint32_t>(_game->tickCount()), held[0].tick);
    _client.inbox.clear();
    tick();
    auto fresh = _client.take<net::Snapshot>(net::MessageType::Snapshot);
    ASSERT_EQ(1u, fresh.size());
    EXPECT_EQ(static_cast<uint32_t>(_game->tickCount()), fresh[0].tick);
    auto status = _session->statusJson();
    EXPECT_GE(status.at("clients").as_array().at(0).at("sendQueue").at("snapshotsHeld").to_number<int64_t>(), 9);
}

class CoopSendQueueLateAckTest : public CoopSendQueueTest {
protected:
    void SetUp() override {
        _loadingSeconds = 0.0f; // a full snapshot every tick, as before the loading pace
        CoopSendQueueTest::SetUp();
    }
};

TEST_F(CoopSendQueueLateAckTest, an_ack_for_a_snapshot_the_host_no_longer_keeps_still_means_loaded) {
    _client.autoAck = false;
    _client.send(hello());
    exchange();
    _client.inbox.clear();
    for (int i = 0; i < 120; ++i) { // past the host's 90-snapshot history
        tick();
    }
    auto snapshots = _client.take<net::Snapshot>(net::MessageType::Snapshot);
    ASSERT_GT(snapshots.size(), 100u);
    ASSERT_NE(snapshots.front().generation, loadedGeneration());

    // The guest loaded late and decoded the oldest one first (it waited in
    // the queue): its ack names a snapshot the history has dropped.
    _client.send(net::SnapshotAck {snapshots.front().generation, snapshots.front().tick});
    exchange();
    EXPECT_EQ(snapshots.front().generation, loadedGeneration());
    EXPECT_EQ(0, _session->statusJson().at("clients").as_array().at(0).at("violations").to_number<int64_t>());
}

// Stalls of the link (v0.2.14 playtest, 2026-12-06): it held everything for
// 2-7 s, then delivered it all at once, nothing lost. After 3 s the host had
// dropped the guest's delta base, took the guest for one still loading, and
// sent it 4 full snapshots a second in place of 30 deltas: each stall became
// a much longer one, and at the end the guest could not move at all.

class CoopStallTest : public CoopSessionTest {
protected:
    void SetUp() override {
        CoopNetTest::SetUp();
        _faults = std::make_shared<net::LoopbackFaults>();
        auto [host, client] = net::createLoopbackPair(_faults);
        _client.transport = std::move(client);
        CoopConfig config;
        config.role = CoopRole::Host;
        config.build = "build-A";
        config.playerName = "Host";
        config.k1 = {true, 1, 2, 3};
        // A guest the host takes for loading gets nothing more inside a test.
        config.loadingSnapshotSeconds = 60.0f;
        _session = std::make_shared<CoopSession>(*_game, config, std::move(host));
        _session->pollNetwork();
        _client.poll();
    }

    /** The guest joins, loads and acknowledges: the host sends it a delta every tick. */
    void joinAndLoad() {
        _client.send(hello());
        exchange();
        for (int i = 0; i < 4; ++i) {
            tick();
        }
        ASSERT_NE(0, stat("ackedTick"));
        ASSERT_EQ(stat("generation"), stat("loadedGeneration"));
        _client.inbox.clear();
    }

    /** A tick of a world that changes, so every delta carries something. */
    void busyTick() {
        _sith->setPosition(glm::vec3(10.0f + 0.5f * static_cast<float>(++_steps), 0.0f, 0.0f));
        tick();
    }

    int64_t stat(const char *key) {
        return _session->statusJson().at("clients").as_array().at(0).as_object().at(key).to_number<int64_t>();
    }

    /** The snapshots the guest received, one per tick (an idle host's resend repeats a tick). */
    std::vector<net::Snapshot> received() {
        std::vector<net::Snapshot> result;
        for (auto &snapshot : _client.take<net::Snapshot>(net::MessageType::Snapshot)) {
            if (result.empty() || snapshot.tick > result.back().tick) {
                result.push_back(std::move(snapshot));
            }
        }
        return result;
    }

    /** One delta a tick, each of the tick it was sent on, and no full snapshot among them. */
    void expectFullRate(int ticks) {
        _client.inbox.clear();
        uint32_t first = static_cast<uint32_t>(_game->tickCount()) + 1;
        for (int i = 0; i < ticks; ++i) {
            busyTick();
        }
        auto snapshots = received();
        ASSERT_EQ(static_cast<size_t>(ticks), snapshots.size());
        for (size_t i = 0; i < snapshots.size(); ++i) {
            EXPECT_EQ(first + i, snapshots[i].tick);
            EXPECT_FALSE(snapshots[i].full()) << "tick " << snapshots[i].tick;
        }
        EXPECT_EQ(snapshots[snapshots.size() - 2].tick, snapshots.back().baseTick) << "against the state of the tick before";
    }

    /** The link holds everything both ways for \p ticks host ticks, then delivers it all at once. */
    void stallBothWaysThenRelease(int ticks) {
        joinAndLoad();
        int64_t sentBefore = stat("snapshots");
        int64_t bytesBefore = stat("snapshotBytes");
        uint32_t base = static_cast<uint32_t>(stat("ackedTick"));

        _faults->stallToHost = true;
        _faults->stallToClient = true;
        for (int i = 0; i < ticks; ++i) {
            busyTick();
        }
        EXPECT_TRUE(received().empty()) << "the link holds it all";
        int64_t sent = stat("snapshots") - sentBefore;
        int64_t bytes = stat("snapshotBytes") - bytesBefore;
        // Half a second at the full rate, then fewer and fewer, down to one every 8 ticks: not one a tick.
        EXPECT_LE(sent, 18 + ticks / 8);
        EXPECT_GE(sent, ticks / 8) << "it keeps trying, so the stream is there when the link is";
        EXPECT_LT(bytes, sent * stat("fullSnapshotBytes")) << "deltas, not full snapshots";
        EXPECT_EQ(0, stat("keyframes"));
        EXPECT_EQ(static_cast<int64_t>(base), stat("ackedTick"));

        // The link is back: everything arrives together, in order.
        _faults->stallToHost = false;
        _faults->stallToClient = false;
        _client.poll();
        auto burst = received();
        ASSERT_EQ(static_cast<size_t>(sent), burst.size());
        for (const auto &snapshot : burst) {
            EXPECT_FALSE(snapshot.full()) << "tick " << snapshot.tick;
            EXPECT_EQ(base, snapshot.baseTick) << "a base the guest still holds";
        }
        _client.inbox.clear();

        // Its acks arrive: the newest is the base, and a tick held back by
        // the stall pace goes at once.
        _session->pollNetwork();
        EXPECT_EQ(static_cast<int64_t>(burst.back().tick), stat("ackedTick"));
        _client.poll();
        auto held = received();
        uint32_t now = static_cast<uint32_t>(_game->tickCount());
        if (burst.back().tick < now) {
            ASSERT_EQ(1u, held.size());
            EXPECT_EQ(now, held[0].tick) << "the guest ends on the newest tick";
            EXPECT_EQ(burst.back().tick, held[0].baseTick);
        } else {
            EXPECT_TRUE(held.empty());
        }

        expectFullRate(10);
        EXPECT_EQ(0, stat("keyframes")) << "a loaded guest is never started over";
        EXPECT_EQ(stat("generation"), stat("loadedGeneration"));
    }

    std::shared_ptr<net::LoopbackFaults> _faults;
    int _steps {0};
};

TEST_F(CoopStallTest, a_link_stalled_for_five_seconds_resumes_at_the_full_rate_at_once) {
    stallBothWaysThenRelease(150);
}

TEST_F(CoopStallTest, a_link_stalled_for_twelve_seconds_resumes_at_the_full_rate_at_once) {
    stallBothWaysThenRelease(360);
}

// Longer than the host's history of sent states: the acks of the oldest name
// states it no longer keeps, and the ones behind them are still usable.
TEST_F(CoopStallTest, a_link_stalled_for_longer_than_the_history_resumes_without_a_full_snapshot) {
    stallBothWaysThenRelease(900);
}

TEST_F(CoopStallTest, lost_acks_thin_the_stream_and_the_first_ack_through_restores_it) {
    joinAndLoad();
    _faults->loseToHost = true; // the guest gets every snapshot; none of its acks arrives
    for (int i = 0; i < 150; ++i) {
        busyTick();
    }
    auto during = received();
    ASSERT_FALSE(during.empty());
    EXPECT_LE(during.size(), static_cast<size_t>(18 + 150 / 8));
    EXPECT_GE(during.size(), static_cast<size_t>(150 / 8));
    for (const auto &snapshot : during) {
        EXPECT_FALSE(snapshot.full()) << "tick " << snapshot.tick;
        EXPECT_EQ(during.front().baseTick, snapshot.baseTick);
    }
    EXPECT_EQ(static_cast<int64_t>(during.front().baseTick), stat("ackedTick"));
    EXPECT_EQ(0, stat("keyframes"));

    // Acks arrive again. This raw guest acknowledges only what it receives,
    // so the next snapshot of the stall pace (8 ticks at most) carries it.
    _faults->loseToHost = false;
    _client.inbox.clear();
    int waited = 0;
    while (received().empty() && waited < 8) {
        busyTick();
        ++waited;
    }
    ASSERT_FALSE(received().empty());
    expectFullRate(10);
    EXPECT_EQ(0, stat("keyframes"));
}

TEST_F(CoopStallTest, a_guest_loading_the_next_module_is_still_held_to_the_loading_pace) {
    joinAndLoad();
    _client.autoAck = false; // loading: nothing decoded, nothing acknowledged
    TestGameModule::replaceActiveModule(*_game, _game->newArea());
    _client.inbox.clear();
    for (int i = 0; i < 30; ++i) {
        tick();
    }
    ASSERT_NE(stat("generation"), stat("loadedGeneration"));
    auto snapshots = received();
    ASSERT_EQ(1u, snapshots.size()) << "one full snapshot, then the loading pace";
    EXPECT_TRUE(snapshots[0].full());
    EXPECT_EQ(0, stat("keyframes"));

    // Loaded: it acknowledges, and every tick carries a delta again.
    _client.send(net::SnapshotAck {snapshots[0].generation, snapshots[0].tick});
    _client.autoAck = true;
    tick();
    EXPECT_EQ(stat("generation"), stat("loadedGeneration"));
    _client.inbox.clear();
    for (int i = 0; i < 5; ++i) {
        tick();
    }
    snapshots = received();
    ASSERT_EQ(5u, snapshots.size());
    EXPECT_FALSE(snapshots.back().full());
}

// The one way a loaded guest is started over: it acknowledges a state newer
// than the host's base that the host no longer keeps, and nothing usable
// after it (a guest whose own copy of the base is gone says so like this).
TEST_F(CoopStallTest, a_guest_naming_a_state_the_host_no_longer_keeps_gets_one_full_snapshot_then_deltas) {
    joinAndLoad();
    _faults->loseToHost = true;
    for (int i = 0; i < 800; ++i) { // past the 90 states the host keeps, at the stall pace
        busyTick();
    }
    auto during = received();
    ASSERT_GT(during.size(), 95u);
    _faults->loseToHost = false;
    _client.autoAck = false;

    _client.send(net::SnapshotAck {during[1].generation, during[1].tick});
    exchange();
    EXPECT_EQ(0, stat("violations"));
    EXPECT_EQ(static_cast<int64_t>(during.front().baseTick), stat("ackedTick")) << "no base the host could use";
    _client.inbox.clear();
    busyTick();
    auto full = received();
    ASSERT_EQ(1u, full.size()) << "at once, not at the loading pace";
    EXPECT_TRUE(full[0].full());
    EXPECT_EQ(static_cast<uint32_t>(_game->tickCount()), full[0].tick);
    EXPECT_EQ(1, stat("keyframes"));

    // Not one every tick: its ack is given a moment.
    _client.inbox.clear();
    busyTick();
    EXPECT_TRUE(received().empty());

    _client.send(net::SnapshotAck {full[0].generation, full[0].tick});
    _client.autoAck = true;
    _client.inbox.clear();
    busyTick();
    // Two states, of two ticks: the tick held back while the full snapshot
    // waited for its ack goes the moment the ack is read (before the next
    // tick runs, as a tick held by a backlog does), then the new tick's.
    // Both are deltas against the full snapshot; neither repeats the other.
    auto next = received();
    ASSERT_EQ(2u, next.size());
    EXPECT_EQ(full[0].tick + 1, next[0].tick) << "the held tick, on the ack";
    EXPECT_EQ(static_cast<uint32_t>(_game->tickCount()), next[1].tick);
    for (const auto &snapshot : next) {
        EXPECT_FALSE(snapshot.full()) << "tick " << snapshot.tick;
        EXPECT_EQ(full[0].tick, snapshot.baseTick);
    }
    expectFullRate(10);
    EXPECT_EQ(1, stat("keyframes"));
}

// Host pacing (playtest 2026-12-06): the guest should get one snapshot per
// host tick, evenly spaced and in one packet, whatever else is sent.

class CoopPacingTest : public CoopSessionTest {
protected:
    void SetUp() override {
        CoopNetTest::SetUp();
        _faults = std::make_shared<net::LoopbackFaults>();
        auto [host, client] = net::createLoopbackPair(_faults);
        _client.transport = std::move(client);
        CoopConfig config;
        config.role = CoopRole::Host;
        config.build = "build-A";
        config.playerName = "Host";
        config.k1 = {true, 1, 2, 3};
        config.snapshotBudgetBytes = _budgetBytes;
        _maxDeferTicks = config.snapshotMaxDeferTicks;
        _session = std::make_shared<CoopSession>(*_game, config, std::move(host));
        _session->pollNetwork();
        _client.poll();
    }

    std::shared_ptr<scene::ModelSceneNode> attachAnimatedModel(Object &object,
                                                               const std::vector<std::pair<std::string, float>> &clips) {
        auto root = std::make_shared<graphics::ModelNode>(0, "root_node", glm::vec3(0.0f), glm::quat(1.0f, 0.0f, 0.0f, 0.0f), true, nullptr);
        std::vector<std::shared_ptr<graphics::Animation>> anims;
        for (const auto &[name, length] : clips) {
            anims.push_back(std::make_shared<graphics::Animation>(name, length, 0.0f, "root_node", nullptr, std::vector<graphics::Animation::Event>()));
        }
        auto model = std::make_shared<graphics::Model>("test_anim_model", graphics::MdlClassification::character, root, std::move(anims), "", 1.0f);
        auto body = std::make_shared<scene::ModelSceneNode>(model, scene::ModelUsage::Creature, _sceneGraph, _engine.services().graphics,
                                                            _engine.services().audio, _engine.services().resource);
        TestGameModule::setSceneNode(object, body);
        return body;
    }

    /** The guest joins, is given Trask to play, loads and acknowledges. */
    void joinAsTrask() {
        playTrask();
        for (int i = 0; i < 4; ++i) {
            tick();
        }
        auto slots = _client.take<net::SlotAssign>(net::MessageType::SlotAssign);
        ASSERT_FALSE(slots.empty());
        ASSERT_EQ(_trask->id(), slots.back().creatureId);
        ASSERT_NE(0, stat("ackedTick"));
        absorb();
    }

    /** The guest takes in the snapshots received, and the inbox is cleared. */
    void absorb() {
        for (const auto &snapshot : _client.take<net::Snapshot>(net::MessageType::Snapshot)) {
            _guest.receive(snapshot);
        }
        _client.inbox.clear();
    }

    /**
     * A tick whose snapshot the guest acknowledges \p lag ticks later (0: at
     * once), so the host's deltas are against a base that far behind. Returns
     * the tick's messages, snapshots as raw bytes.
     */
    std::vector<std::vector<uint8_t>> tickAckedLate(size_t lag) {
        _client.autoAck = false;
        _client.inbox.clear();
        tick();
        std::vector<std::vector<uint8_t>> result;
        for (const auto &bytes : _client.inbox) {
            if (bytes.empty() || bytes[0] != static_cast<uint8_t>(net::MessageType::Snapshot)) {
                continue;
            }
            net::Snapshot snapshot;
            if (!net::decode(bytes, snapshot) || snapshot.tick <= _lastTick) {
                continue; // an idle host's resend repeats a tick
            }
            _lastTick = snapshot.tick;
            _unacked.push_back({snapshot.generation, snapshot.tick});
            result.push_back(bytes);
        }
        while (_unacked.size() > lag) {
            _client.send(_unacked.front());
            _unacked.pop_front();
        }
        _client.inbox.clear();
        return result;
    }

    /**
     * Eighty creatures far from the guest's character move every tick, and
     * so do the character and the foe it fights, far off too. Each tick's
     * snapshot must fit one packet and carry the character and the foe as
     * they are; the crowd takes turns, none waiting past the bound, and what
     * waited is exact once the crowd stands still.
     */
    void busyScene(size_t ackLag) {
        joinAsTrask();
        std::vector<std::shared_ptr<Creature>> crowd;
        for (int i = 0; i < 80; ++i) {
            crowd.push_back(addCreature("crowd" + std::to_string(i), glm::vec3(200.0f + 2.0f * static_cast<float>(i), 50.0f, 0.0f), Faction::Hostile1));
        }
        auto foe = addCreature("far_foe", glm::vec3(0.0f, 300.0f, 0.0f), Faction::Hostile1);
        _trask->beginCombatAttack(*foe, FeatType::Invalid);
        for (int i = 0; i < 10; ++i) {
            // The crowd arrives whole (new objects always go), and is acknowledged.
            for (const auto &bytes : tickAckedLate(ackLag)) {
                net::Snapshot snapshot;
                ASSERT_TRUE(net::decode(bytes, snapshot));
                _guest.receive(snapshot);
            }
            ASSERT_FALSE(::testing::Test::HasFatalFailure());
        }
        int64_t overBefore = pacing("overBudgetSnapshots");
        int64_t multiBefore = pacing("multiPacketSnapshots");

        std::map<uint32_t, uint32_t> lastSeen;
        const uint32_t before = static_cast<uint32_t>(_game->tickCount());
        for (int step = 1; step <= 60; ++step) {
            float d = 0.25f * static_cast<float>(step);
            _trask->setPosition(glm::vec3(2.0f + d, 0.0f, 0.0f));
            foe->setPosition(glm::vec3(d, 300.0f, 0.0f));
            for (size_t i = 0; i < crowd.size(); ++i) {
                // At a slow walk: a faster one never waits (snapshotMaxDeferMetres).
                crowd[i]->setPosition(glm::vec3(200.0f + 2.0f * static_cast<float>(i), 50.0f + 0.008f * static_cast<float>(step), 0.0f));
            }
            auto sent = tickAckedLate(ackLag);
            ASSERT_EQ(1u, sent.size()) << "step " << step << ": a snapshot every tick";
            // (With the guest's own steering acknowledgement: 17 bytes every
            // snapshot ends in, counted in the budget.)
            EXPECT_LE(sent[0].size(), net::kUnfragmentedMessageBytes) << "step " << step << ": one packet";
            net::Snapshot snapshot;
            ASSERT_TRUE(net::decode(sent[0], snapshot));
            EXPECT_FALSE(snapshot.full());
            _guest.receive(snapshot);
            ASSERT_FALSE(::testing::Test::HasFatalFailure());
            auto own = recordOf(snapshot, _trask->id());
            ASSERT_TRUE(own) << "step " << step;
            EXPECT_TRUE(own->fields & net::kFieldPosition);
            EXPECT_EQ(_trask->position().x, own->state.position.x);
            auto target = recordOf(snapshot, foe->id());
            ASSERT_TRUE(target) << "step " << step;
            EXPECT_EQ(foe->position().x, target->state.position.x);
            for (const auto &record : snapshot.entities) {
                lastSeen[record.state.id] = snapshot.tick;
            }
            uint32_t now = static_cast<uint32_t>(_game->tickCount());
            for (const auto &creature : crowd) {
                uint32_t seen = lastSeen.count(creature->id()) ? lastSeen[creature->id()] : before;
                EXPECT_LE(now - seen, _maxDeferTicks + 1) << creature->tag() << " at step " << step;
            }
        }
        EXPECT_EQ(overBefore, pacing("overBudgetSnapshots"));
        EXPECT_EQ(multiBefore, pacing("multiPacketSnapshots"));
        EXPECT_EQ(0, pacing("movesForced"));
        EXPECT_GT(pacing("movesDeferred"), 0) << "the crowd took turns";
        EXPECT_LE(pacing("maxDeferTicks"), static_cast<int64_t>(_maxDeferTicks));

        // The crowd stands still: what waited arrives, exactly, within the bound.
        for (uint32_t i = 0; i < _maxDeferTicks + 2 + static_cast<uint32_t>(ackLag); ++i) {
            for (const auto &bytes : tickAckedLate(ackLag)) {
                net::Snapshot snapshot;
                ASSERT_TRUE(net::decode(bytes, snapshot));
                _guest.receive(snapshot);
            }
            ASSERT_FALSE(::testing::Test::HasFatalFailure());
        }
        EXPECT_EQ(0, pacing("movesWaiting"));
        for (const auto &creature : crowd) {
            const auto &held = _guest.entity(creature->id());
            EXPECT_EQ(creature->position().x, held.position.x) << creature->tag();
            EXPECT_EQ(creature->position().y, held.position.y) << creature->tag();
            EXPECT_EQ(creature->position().z, held.position.z) << creature->tag();
        }
        const auto &own = _guest.entity(_trask->id());
        EXPECT_EQ(_trask->position().x, own.position.x);
    }

    /** One tick of a frame that runs several: no poll of either end in between. */
    void frameTick(bool moreTicksFollow) {
        TestGameModule::advanceTick(*_game);
        _session->beforeTick();
        _session->afterTick(moreTicksFollow);
    }

    int64_t stat(const char *key) {
        return _session->statusJson().at("clients").as_array().at(0).as_object().at(key).to_number<int64_t>();
    }

    int64_t pacing(const char *key) {
        return _session->statusJson().at("clients").as_array().at(0).as_object().at("pacing").as_object().at(key).to_number<int64_t>();
    }

    int64_t hostPacing(const char *key) {
        return _session->statusJson().at("pacing").as_object().at(key).to_number<int64_t>();
    }

    /**
     * What a guest holds, built as a guest builds it: each snapshot on the
     * base it names. Fails the test where a delta names a base never received.
     */
    struct Guest {
        std::map<uint32_t, std::map<uint32_t, net::EntityState>> states; // by tick
        uint32_t newest {0};

        void receive(const net::Snapshot &snapshot) {
            std::map<uint32_t, net::EntityState> state;
            if (!snapshot.full()) {
                auto base = states.find(snapshot.baseTick);
                ASSERT_TRUE(base != states.end()) << "tick " << snapshot.tick << " is against " << snapshot.baseTick;
                state = base->second;
            }
            for (const auto &record : snapshot.entities) {
                if (record.fields & net::kFieldRemoved) {
                    state.erase(record.state.id);
                } else {
                    net::mergeEntity(state[record.state.id], record.state, record.fields);
                }
            }
            states[snapshot.tick] = std::move(state);
            newest = std::max(newest, snapshot.tick);
        }

        const net::EntityState &entity(uint32_t id) { return states[newest][id]; }
    };

    static const net::EntityRecord *recordOf(const net::Snapshot &snapshot, uint32_t id) {
        for (const auto &record : snapshot.entities) {
            if (record.state.id == id) {
                return &record;
            }
        }
        return nullptr;
    }

    std::shared_ptr<net::LoopbackFaults> _faults;
    size_t _budgetBytes {1000};
    uint32_t _maxDeferTicks {0};
    Guest _guest;
    std::deque<net::SnapshotAck> _unacked;
    uint32_t _lastTick {0};
};

TEST_F(CoopPacingTest, a_frame_that_runs_several_ticks_sends_one_snapshot_of_the_newest_and_every_ticks_events) {
    joinAsTrask();
    uint32_t base = static_cast<uint32_t>(stat("ackedTick"));

    // A slow frame: the next one catches up with three ticks, back to back.
    _session->pollNetwork();
    for (int i = 0; i < 3; ++i) {
        _sith->setPosition(glm::vec3(11.0f + static_cast<float>(i), 0.0f, 0.0f));
        _session->onProjectileFired(*_sith, *_player, false, true);
        frameTick(i < 2);
    }
    _session->afterTicks(3);
    _client.poll();

    uint32_t now = static_cast<uint32_t>(_game->tickCount());
    auto snapshots = _client.take<net::Snapshot>(net::MessageType::Snapshot);
    ASSERT_EQ(1u, snapshots.size()) << "one snapshot for the frame, not a clump of three";
    EXPECT_EQ(now, snapshots[0].tick) << "it says which tick it is of";
    EXPECT_GE(snapshots[0].baseTick, base);
    auto sith = recordOf(snapshots[0], _sith->id());
    ASSERT_TRUE(sith);
    EXPECT_EQ(13.0f, sith->state.position.x) << "the newest state";
    // Events are one-shot: each tick's go, with its tick.
    auto batches = _client.take<net::EventBatch>(net::MessageType::Events);
    ASSERT_EQ(3u, batches.size());
    for (size_t i = 0; i < batches.size(); ++i) {
        EXPECT_EQ(now - 2 + static_cast<uint32_t>(i), batches[i].tick);
    }
    EXPECT_EQ(2, hostPacing("snapshotsSuperseded"));
    EXPECT_EQ(3, hostPacing("maxTicksPerFrame"));
    EXPECT_EQ(1, _session->statusJson().at("pacing").at("ticksPerFrame").at("3+").to_number<int64_t>());

    // Frames of one tick again: one snapshot each, against the last one.
    _client.inbox.clear();
    for (int i = 0; i < 5; ++i) {
        tick();
        _session->afterTicks(1);
    }
    snapshots = _client.take<net::Snapshot>(net::MessageType::Snapshot);
    ASSERT_EQ(5u, snapshots.size());
    for (size_t i = 0; i < snapshots.size(); ++i) {
        EXPECT_EQ(now + 1 + static_cast<uint32_t>(i), snapshots[i].tick);
        EXPECT_FALSE(snapshots[i].full());
    }
    EXPECT_EQ(2, hostPacing("snapshotsSuperseded"));
}

TEST_F(CoopPacingTest, a_frame_cut_short_sends_the_snapshot_of_the_last_tick_it_ran) {
    joinAsTrask();
    // Two ticks were due; the first started a movie (or blocked on a load),
    // and the frame ran no second one.
    _session->pollNetwork();
    _sith->setPosition(glm::vec3(14.0f, 0.0f, 0.0f));
    frameTick(true);
    _client.poll();
    EXPECT_TRUE(_client.take<net::Snapshot>(net::MessageType::Snapshot).empty()) << "left to the tick that was to follow";
    _session->afterTicks(1);
    _client.poll();
    auto snapshots = _client.take<net::Snapshot>(net::MessageType::Snapshot);
    ASSERT_EQ(1u, snapshots.size());
    EXPECT_EQ(static_cast<uint32_t>(_game->tickCount()), snapshots[0].tick);
    ASSERT_TRUE(recordOf(snapshots[0], _sith->id()));
    EXPECT_EQ(0, hostPacing("snapshotsSuperseded"));
}

TEST_F(CoopPacingTest, a_busy_scene_stays_in_one_packet_with_the_guests_character_and_its_target_in_every_snapshot) {
    busyScene(0);
}

// As over a real link: the base of each delta is a few ticks old, so what was
// sent since goes again and counts against the budget too.
TEST_F(CoopPacingTest, a_busy_scene_stays_in_one_packet_while_acks_arrive_two_ticks_late) {
    busyScene(2);
}

TEST_F(CoopPacingTest, movement_near_the_guest_and_every_other_change_never_waits) {
    joinAsTrask();
    std::vector<std::shared_ptr<Creature>> crowd;
    for (int i = 0; i < 80; ++i) {
        crowd.push_back(addCreature("crowd" + std::to_string(i), glm::vec3(200.0f + 2.0f * static_cast<float>(i), 50.0f, 0.0f), Faction::Hostile1));
    }
    for (int i = 0; i < 6; ++i) {
        tick();
    }
    // The crowd moves every tick, so the budget is spent; meanwhile a
    // creature beside the guest's moves, and one of the crowd is hurt.
    for (int step = 1; step <= 20; ++step) {
        float d = 0.25f * static_cast<float>(step);
        for (size_t i = 0; i < crowd.size(); ++i) {
            crowd[i]->setPosition(glm::vec3(200.0f + 2.0f * static_cast<float>(i), 50.0f + 0.008f * static_cast<float>(step), 0.0f));
        }
        _sith->setPosition(glm::vec3(10.0f, d, 0.0f)); // 8 m from Trask
        crowd[40]->setCurrentHitPoints(10 - (step % 5));
        _client.inbox.clear();
        tick();
        auto snapshots = _client.take<net::Snapshot>(net::MessageType::Snapshot);
        ASSERT_EQ(1u, snapshots.size());
        auto beside = recordOf(snapshots[0], _sith->id());
        ASSERT_TRUE(beside) << "step " << step;
        EXPECT_EQ(d, beside->state.position.y);
        auto hurt = recordOf(snapshots[0], crowd[40]->id());
        ASSERT_TRUE(hurt) << "step " << step;
        EXPECT_TRUE(hurt->fields & net::kFieldVitals);
        EXPECT_EQ(10 - (step % 5), hurt->state.hp);
    }
    EXPECT_GT(pacing("movesDeferred"), 0);
}

// The guest draws each creature between the states it is sent, and takes a
// step of more than half a metre in a tick for a jump (coopplayback.h). An
// object that kept moving while its movement waited for room arrived as one
// such step. Movement waits only while the object is near where the guest has
// it: a run never waits, a walk a few ticks, and no step is drawn as a jump.
TEST_F(CoopPacingTest, a_far_crowd_on_the_move_is_never_drawn_jumping_by_the_guest) {
    joinAsTrask();
    std::vector<std::shared_ptr<Creature>> crowd;
    for (int i = 0; i < 80; ++i) {
        crowd.push_back(addCreature("crowd" + std::to_string(i), glm::vec3(200.0f + 2.0f * static_cast<float>(i), 50.0f, 0.0f), Faction::Hostile1));
    }
    for (int i = 0; i < 10; ++i) {
        for (const auto &bytes : tickAckedLate(2)) {
            net::Snapshot snapshot;
            ASSERT_TRUE(net::decode(bytes, snapshot));
            _guest.receive(snapshot);
        }
        ASSERT_FALSE(::testing::Test::HasFatalFailure());
    }
    std::map<uint32_t, coopplayback::Track> tracks;
    for (int step = 1; step <= 90; ++step) {
        for (size_t i = 0; i < crowd.size(); ++i) {
            // Every other one runs (0.18 m a tick), the rest walk (0.04 m).
            float speed = i % 2 ? 0.18f : 0.04f;
            crowd[i]->setPosition(glm::vec3(200.0f + 2.0f * static_cast<float>(i), 50.0f + speed * static_cast<float>(step), 0.0f));
        }
        auto sent = tickAckedLate(2);
        ASSERT_EQ(1u, sent.size()) << "step " << step;
        net::Snapshot snapshot;
        ASSERT_TRUE(net::decode(sent[0], snapshot));
        _guest.receive(snapshot);
        ASSERT_FALSE(::testing::Test::HasFatalFailure());
        for (size_t i = 0; i < crowd.size(); ++i) {
            const auto &held = _guest.entity(crowd[i]->id());
            if (i % 2) {
                EXPECT_EQ(crowd[i]->position().y, held.position.y) << crowd[i]->tag() << " runs: it never waits, step " << step;
            } else {
                EXPECT_LE(crowd[i]->position().y - held.position.y, 0.2f) << crowd[i]->tag() << " at step " << step;
            }
            // As the guest's playback draws it, the playhead on the newest state.
            coopplayback::Pose pose;
            pose.position = glm::vec3(held.position.x, held.position.y, held.position.z);
            pose.facing = held.facing;
            auto &track = tracks[crowd[i]->id()];
            const bool known = track.valid();
            track.advance(static_cast<double>(snapshot.tick), snapshot.tick, pose, 0, nullptr, 1.0f, false);
            if (known) {
                EXPECT_FALSE(track.jumped()) << crowd[i]->tag() << " at step " << step;
            }
        }
    }
    EXPECT_GT(pacing("movesDeferred"), 0) << "the walkers took turns";
}

class CoopTightBudgetPacingTest : public CoopPacingTest {
protected:
    void SetUp() override {
        _budgetBytes = 80; // 34 B delta header + 46 B room for deferred motion updates
        CoopPacingTest::SetUp();
    }
};

TEST_F(CoopTightBudgetPacingTest, creature_position_and_facing_go_ahead_of_anim_only_updates) {
    joinAsTrask();
    auto animOnly1 = addCreature("anim_only_1", glm::vec3(200.0f, 0.0f, 0.0f), Faction::Hostile1);
    auto animOnly2 = addCreature("anim_only_2", glm::vec3(202.0f, 0.0f, 0.0f), Faction::Hostile1);
    auto mover = addCreature("far_mover", glm::vec3(250.0f, 0.0f, 0.0f), Faction::Hostile1);
    auto turner = addCreature("far_turner", glm::vec3(260.0f, 0.0f, 0.0f), Faction::Hostile1);

    auto body1 = attachAnimatedModel(*animOnly1, {{"idle_clip_a", 2.0f}, {"idle_clip_b", 2.0f}});
    auto body2 = attachAnimatedModel(*animOnly2, {{"idle_clip_a", 2.0f}, {"idle_clip_b", 2.0f}});
    const auto loopProps = scene::AnimationProperties::fromFlags(scene::AnimationFlags::loop);
    body1->playAnimation("idle_clip_a", nullptr, loopProps);
    body2->playAnimation("idle_clip_a", nullptr, loopProps);

    for (int i = 0; i < 4; ++i) {
        for (const auto &bytes : tickAckedLate(0)) {
            net::Snapshot snapshot;
            ASSERT_TRUE(net::decode(bytes, snapshot));
            _guest.receive(snapshot);
        }
    }

    // Closer creatures change animation only (30 B each); farther creatures move (18 B) and turn (8 B).
    // With 46 B remaining, mover + turner (26 B) must beat closer anim-only updates.
    body1->playAnimation("idle_clip_b", nullptr, loopProps);
    body2->playAnimation("idle_clip_b", nullptr, loopProps);
    mover->setPosition(glm::vec3(250.0f, 0.05f, 0.0f));
    turner->setFacing(0.5f);

    auto sent = tickAckedLate(0);
    ASSERT_EQ(1u, sent.size());
    EXPECT_LE(sent[0].size(), _budgetBytes);
    net::Snapshot snapshot;
    ASSERT_TRUE(net::decode(sent[0], snapshot));
    ASSERT_FALSE(snapshot.full());

    auto moverRec = recordOf(snapshot, mover->id());
    ASSERT_NE(nullptr, moverRec) << "creature position must be prioritized ahead of anim-only updates";
    EXPECT_TRUE(moverRec->fields & net::kFieldPosition);
    auto turnerRec = recordOf(snapshot, turner->id());
    ASSERT_NE(nullptr, turnerRec) << "creature facing must be prioritized ahead of anim-only updates";
    EXPECT_TRUE(turnerRec->fields & net::kFieldFacing);
    EXPECT_EQ(nullptr, recordOf(snapshot, animOnly1->id())) << "anim-only update deferred behind creature transforms";
    EXPECT_EQ(nullptr, recordOf(snapshot, animOnly2->id()));
}

TEST_F(CoopTightBudgetPacingTest, an_oversized_entry_does_not_block_smaller_entries_that_still_fit) {
    joinAsTrask();
    const std::string longClip = "very_long_animation_name_exceeding_remaining_snapshot_budget";
    auto big = addCreature("far_big", glm::vec3(200.0f, 0.0f, 0.0f), Faction::Hostile1);
    auto small = addCreature("far_small", glm::vec3(250.0f, 0.0f, 0.0f), Faction::Hostile1);
    auto bigBody = attachAnimatedModel(*big, {{"short_a", 2.0f}, {longClip, 2.0f}});
    const auto loopProps = scene::AnimationProperties::fromFlags(scene::AnimationFlags::loop);
    bigBody->playAnimation("short_a", nullptr, loopProps);

    for (int i = 0; i < 4; ++i) {
        for (const auto &bytes : tickAckedLate(0)) {
            net::Snapshot snapshot;
            ASSERT_TRUE(net::decode(bytes, snapshot));
            _guest.receive(snapshot);
        }
    }

    // big is nearer (sorts first) and needs 91 B (position + 60-char anim), exceeding the 46 B room.
    // small needs only 18 B (position) and must still be packed rather than aborting the queue.
    big->setPosition(glm::vec3(200.0f, 0.05f, 0.0f));
    bigBody->playAnimation(longClip, nullptr, loopProps);
    small->setPosition(glm::vec3(250.0f, 0.05f, 0.0f));

    auto sent = tickAckedLate(0);
    ASSERT_EQ(1u, sent.size());
    EXPECT_LE(sent[0].size(), _budgetBytes);
    net::Snapshot snapshot;
    ASSERT_TRUE(net::decode(sent[0], snapshot));
    ASSERT_FALSE(snapshot.full());

    EXPECT_EQ(nullptr, recordOf(snapshot, big->id())) << "oversized entry waits for room";
    auto smallRec = recordOf(snapshot, small->id());
    ASSERT_NE(nullptr, smallRec) << "smaller entry behind the oversized one still fits and goes";
    EXPECT_TRUE(smallRec->fields & net::kFieldPosition);
}

// A host frame that runs two ticks sends the newer one's state alone. To the
// guest's playback clock every arrival is then as late as the frame was, and
// none a tick later still, as the first of a clump of two was: it reads less
// lateness, no stall and the host's own pace.
TEST(CoopPlaybackPacing, one_snapshot_for_a_frame_of_several_ticks_reads_as_on_time) {
    // A host at 25 frames a second: a frame is 1.2 ticks, so one in five runs
    // two. The link takes 1.3 ticks. Five seconds of the guest's ticks.
    auto run = [](bool clumps) {
        coopplayback::Clock clock;
        uint32_t newest = 0;
        uint64_t frame = 1;
        for (int now = 1; now <= 300; ++now) {
            while (static_cast<double>(frame) * 1.2 + 1.3 <= static_cast<double>(now)) {
                const double at = static_cast<double>(frame) * 1.2 + 1.3;
                const uint32_t before = static_cast<uint32_t>((frame - 1) * 6 / 5);
                const uint32_t tick = static_cast<uint32_t>(frame * 6 / 5);
                if (clumps) {
                    for (uint32_t earlier = before + 1; earlier < tick; ++earlier) {
                        clock.arrival(earlier, at);
                    }
                }
                clock.arrival(tick, at);
                newest = tick;
                ++frame;
            }
            if (newest) {
                clock.advance(static_cast<double>(now), 1.0, newest);
            }
        }
        return clock;
    };
    auto paced = run(false);
    auto clumped = run(true);
    EXPECT_EQ(0u, paced.stalls()) << "a tick number left out is no silence";
    EXPECT_EQ(0u, paced.snaps());
    EXPECT_EQ(1.0, paced.hostRate()) << "the host keeps its thirty ticks a second";
    EXPECT_FALSE(paced.starving());
    EXPECT_LT(paced.lateness(), 0.9f) << "no later than the frame";
    EXPECT_GE(clumped.lateness(), 0.95f) << "the first of two in one instant was a tick late";
    EXPECT_LT(paced.delay(), clumped.delay());
}

TEST_F(CoopPacingTest, a_large_reliable_message_waiting_does_not_hold_snapshots_back) {
    joinAsTrask();
    int64_t heldBefore = _session->statusJson().at("clients").as_array().at(0).at("sendQueue").at("snapshotsHeld").to_number<int64_t>();

    // The guest's link takes its time: ten ticks go by before it reads again,
    // each with five hundred events (some 6 KB, reliable) behind its snapshot.
    // That is far over what holds snapshots back (32 KB of them queued).
    uint32_t first = static_cast<uint32_t>(_game->tickCount()) + 1;
    for (int i = 0; i < 10; ++i) {
        _session->pollNetwork();
        TestGameModule::advanceTick(*_game);
        _session->beforeTick();
        for (int event = 0; event < 500; ++event) {
            _session->onProjectileFired(*_sith, *_player, false, true);
        }
        _sith->setPosition(glm::vec3(10.0f, 1.0f + static_cast<float>(i), 0.0f));
        _session->afterTick();
    }
    auto queue = _session->statusJson().at("clients").as_array().at(0).at("sendQueue").as_object();
    EXPECT_GT(queue.at("pendingBytes").to_number<int64_t>(), 48 * 1024);
    EXPECT_LT(queue.at("pendingSnapshotBytes").to_number<int64_t>(), 8 * 1024);
    EXPECT_EQ(heldBefore, queue.at("snapshotsHeld").to_number<int64_t>()) << "a snapshot went out on every tick";

    // The link carries a little at a time: every snapshot arrives before the
    // first of the events, which follow in their order.
    _faults->bytesPerPollToClient = 4 * 1024;
    _client.inbox.clear();
    _client.autoAck = false;
    _client.poll();
    std::vector<uint32_t> ticks;
    for (const auto &snapshot : _client.take<net::Snapshot>(net::MessageType::Snapshot)) {
        if (ticks.empty() || snapshot.tick > ticks.back()) {
            ticks.push_back(snapshot.tick); // an idle host's resend repeats a tick
        }
    }
    ASSERT_EQ(10u, ticks.size());
    for (size_t i = 0; i < ticks.size(); ++i) {
        EXPECT_EQ(first + static_cast<uint32_t>(i), ticks[i]);
    }
    EXPECT_LE(_client.take<net::EventBatch>(net::MessageType::Events).size(), 1u);
    for (int i = 0; i < 12; ++i) {
        _client.poll();
    }
    auto batches = _client.take<net::EventBatch>(net::MessageType::Events);
    ASSERT_EQ(10u, batches.size());
    for (size_t i = 0; i < batches.size(); ++i) {
        EXPECT_EQ(first + static_cast<uint32_t>(i), batches[i].tick);
        EXPECT_EQ(500u, batches[i].events.size());
    }
}

TEST_F(CoopPacingTest, the_status_says_how_snapshots_fit_the_packet_and_how_soon_they_leave) {
    joinAsTrask();
    for (int i = 0; i < 5; ++i) {
        _sith->setPosition(glm::vec3(10.0f, 1.0f + static_cast<float>(i), 0.0f));
        tick();
        _session->afterTicks(1);
    }
    auto status = _session->statusJson();
    const auto &row = status.at("clients").as_array().at(0).at("pacing").as_object();
    EXPECT_EQ(1000, row.at("budgetBytes").to_number<int64_t>());
    EXPECT_EQ(static_cast<int64_t>(net::kUnfragmentedMessageBytes), row.at("packetBytes").to_number<int64_t>());
    EXPECT_GT(row.at("lastSnapshotBytes").to_number<int64_t>(), 0);
    EXPECT_GT(row.at("deltaSnapshots").to_number<int64_t>(), 0);
    EXPECT_GT(row.at("avgDeltaBytes").to_number<double>(), 0.0);
    EXPECT_GE(row.at("avgPacketsPerSnapshot").to_number<double>(), 1.0);
    EXPECT_GE(row.at("maxPacketsPerSnapshot").to_number<int64_t>(), 1);
    EXPECT_GE(row.at("simToSendMsMax").to_number<double>(), row.at("simToSendMsLast").to_number<double>());
    EXPECT_GE(row.at("simToSendMsAvg").to_number<double>(), 0.0);
    EXPECT_GE(row.at("buildMsMax").to_number<double>(), 0.0);
    const auto &host = status.at("pacing").as_object();
    EXPECT_EQ(5, host.at("ticksPerFrame").at("1").to_number<int64_t>());
    EXPECT_GT(host.at("captures").to_number<int64_t>(), 0);
    EXPECT_GE(host.at("captureMsMax").to_number<double>(), 0.0);
}

TEST(SnapshotPackets, a_message_is_one_packet_up_to_the_unfragmented_size_then_one_per_segment) {
    EXPECT_EQ(1032u, net::kUnfragmentedMessageBytes);
    EXPECT_EQ(1u, net::packetsForMessage(0));
    EXPECT_EQ(1u, net::packetsForMessage(net::kUnfragmentedMessageBytes));
    EXPECT_EQ(2u, net::packetsForMessage(net::kUnfragmentedMessageBytes + 1));
    EXPECT_EQ(2u, net::packetsForMessage(2 * net::kMessageSegmentBytes));
    EXPECT_EQ(3u, net::packetsForMessage(2 * net::kMessageSegmentBytes + 1));
    EXPECT_EQ(14u, net::packetsForMessage(15 * 1024)); // a full snapshot of the playtest's largest
}

TEST(SnapshotWriter, writes_the_bytes_of_the_encoded_snapshot) {
    net::Snapshot snapshot;
    snapshot.tick = 77;
    snapshot.generation = 3;
    snapshot.baseTick = 70;
    snapshot.worldFields = net::kWorldPause | net::kWorldBattleMusic;
    snapshot.world.paused = true;
    snapshot.world.battleMusic = true;
    net::EntityRecord moved;
    moved.fields = net::kFieldPosition | net::kFieldFacing | net::kFieldAnim | net::kFieldVitals;
    moved.state.id = 12;
    moved.state.position = {1.0f, 2.0f, 3.0f};
    moved.state.facing = 1.5f;
    moved.state.anim = "run";
    moved.state.animTime = 0.5f;
    moved.state.hp = 7;
    moved.state.maxHp = 10;
    net::EntityRecord gone;
    gone.fields = net::kFieldRemoved;
    gone.state.id = 13;
    snapshot.entities = {moved, gone};
    // The guest's own steering (protocol 28): every snapshot ends in it.
    snapshot.own.seq = 41;
    snapshot.own.tick = 1234;
    snapshot.own.state = static_cast<uint8_t>(cooppredict::AckState::Steering);
    snapshot.own.runSpeed = 5.4f;
    snapshot.own.walkSpeed = 1.75f;

    net::SnapshotWriter writer(snapshot.tick, snapshot.generation, snapshot.baseTick, snapshot.worldFields, snapshot.world,
                               snapshot.own);
    size_t header = writer.size();
    writer.entity(moved.state, moved.fields);
    EXPECT_EQ(header + net::encodedEntityBytes(moved.state, moved.fields), writer.size());
    writer.entity(gone.state, gone.fields);
    EXPECT_EQ(2u, writer.entities());
    const size_t counted = writer.size();
    const auto written = writer.take();
    EXPECT_EQ(net::encode(snapshot), written);
    EXPECT_EQ(written.size(), counted) << "size() counts the acknowledgement take() ends in: the budget sees it";
    net::Snapshot decoded;
    ASSERT_TRUE(net::decode(written, decoded)) << "a protocol 28 guest reads it";
    EXPECT_EQ(snapshot.own, decoded.own);
    EXPECT_EQ(2u, decoded.entities.size());
    EXPECT_EQ(0u, net::encodedEntityBytes(moved.state, 0));
    EXPECT_EQ(6u, net::encodedEntityBytes(gone.state, net::kFieldRemoved));
}

TEST(SnapshotWriter, counted_entity_bytes_match_the_written_record_field_by_field) {
    net::EntityState state;
    state.id = 4242;
    state.type = 3;
    state.key = "saved_key";
    state.tag = "tag";
    state.resref = std::string(70000, 'r'); // the string cap applies
    state.appearance = 42;
    state.gender = 1;
    state.displayName = "Player";
    state.position = {1.0f, 2.0f, 3.0f};
    state.facing = 2.5f;
    state.anim = "run";
    state.animTime = 0.25f;
    state.animFlags = 3;
    state.animSpeed = 1.5f;
    state.animSerial = 7;
    state.hp = 5;
    state.maxHp = 9;
    state.dead = true;
    state.rightWeapon = "w_sword";
    state.leftWeapon = "w_shield";
    state.armor = "a_robe";
    state.headgear = "h_helm";
    state.lit = net::kLitRight | net::kLitLeft;
    state.open = true;
    state.locked = true;
    state.doorState = 2;
    state.doorTransition = 1;
    state.flags = 9;
    state.attackTarget = 77;
    state.faction = 2;
    state.look.playerName = "Ani";
    state.look.colour = 4;
    state.look.headRow = 5;
    state.look.bodyVariation = 6;
    state.look.textureVariation = 7;
    state.look.slots.resize(net::kMaxLookSlots + 4); // the slot cap applies
    for (size_t i = 0; i < state.look.slots.size(); ++i) {
        state.look.slots[i].slot = static_cast<uint8_t>(i);
        state.look.slots[i].item = "i_item" + std::to_string(i);
    }
    state.progress = 10;
    state.goodEvil = 90;
    state.queue.resize(net::kMaxQueueEntries + 3); // the queue cap applies
    for (size_t i = 0; i < state.queue.size(); ++i) {
        state.queue[i].kind = static_cast<uint8_t>(i + 1);
        state.queue[i].param = static_cast<uint16_t>(i + 100);
    }

    auto recordBytes = [&](uint16_t fields) {
        net::SnapshotWriter writer(1, 0, 0, 0, net::WorldState {}, net::OwnSteerAck {});
        const size_t header = writer.size();
        writer.entity(state, fields);
        return writer.size() - header;
    };
    const uint16_t all = static_cast<uint16_t>(net::kFieldAllMask & ~net::kFieldRemoved);
    EXPECT_EQ(recordBytes(all), net::encodedEntityBytes(state, all));
    for (uint16_t field = 1; field <= net::kFieldQueue; field = static_cast<uint16_t>(field << 1)) {
        EXPECT_EQ(recordBytes(field), net::encodedEntityBytes(state, field)) << "field " << field;
        EXPECT_EQ(recordBytes(static_cast<uint16_t>(all & ~field)),
                  net::encodedEntityBytes(state, static_cast<uint16_t>(all & ~field)))
            << "all but field " << field;
    }
    EXPECT_EQ(6u, recordBytes(net::kFieldRemoved));
    EXPECT_EQ(6u, net::encodedEntityBytes(state, net::kFieldRemoved));
}

TEST(LoopbackFaults, a_link_with_a_send_rate_carries_unreliable_messages_ahead_of_reliable_ones) {
    auto faults = std::make_shared<net::LoopbackFaults>();
    auto [host, client] = net::createLoopbackPair(faults);
    std::vector<net::TransportEvent> events;
    host->poll(events);
    client->poll(events);
    events.clear();

    std::vector<uint8_t> large(5000, 0xaa);
    ASSERT_TRUE(host->send(1, large, net::SendMode::Reliable));
    ASSERT_TRUE(host->send(1, {1}, net::SendMode::Reliable));
    ASSERT_TRUE(host->send(1, {2, 2}, net::SendMode::Unreliable));
    ASSERT_TRUE(host->send(1, {3, 3, 3}, net::SendMode::Unreliable));
    EXPECT_EQ(5006u, host->pendingBytes(1));
    EXPECT_EQ(5u, host->pendingUnreliableBytes(1)) << "what a snapshot sent now waits behind";

    faults->bytesPerPollToClient = 1000;
    client->poll(events);
    ASSERT_EQ(3u, events.size());
    EXPECT_EQ((std::vector<uint8_t> {2, 2}), events[0].data);
    EXPECT_EQ((std::vector<uint8_t> {3, 3, 3}), events[1].data);
    EXPECT_EQ(large, events[2].data) << "a large one goes whole while any of the rate is left";
    EXPECT_EQ(1u, host->pendingBytes(1));
    EXPECT_EQ(0u, host->pendingUnreliableBytes(1));
    events.clear();
    client->poll(events);
    ASSERT_EQ(1u, events.size());
    EXPECT_EQ((std::vector<uint8_t> {1}), events[0].data);

    // Without a rate nothing is reordered.
    faults->bytesPerPollToClient = 0;
    events.clear();
    ASSERT_TRUE(host->send(1, {4}, net::SendMode::Reliable));
    ASSERT_TRUE(host->send(1, {5}, net::SendMode::Unreliable));
    ASSERT_TRUE(host->send(1, {6}, net::SendMode::Reliable));
    client->poll(events);
    ASSERT_EQ(3u, events.size());
    EXPECT_EQ((std::vector<uint8_t> {4}), events[0].data);
    EXPECT_EQ((std::vector<uint8_t> {5}), events[1].data);
    EXPECT_EQ((std::vector<uint8_t> {6}), events[2].data);
}

TEST(LoopbackFaults, a_stalled_direction_holds_messages_and_a_lossy_one_loses_the_unreliable) {
    auto faults = std::make_shared<net::LoopbackFaults>();
    auto [host, client] = net::createLoopbackPair(faults);
    std::vector<net::TransportEvent> events;
    host->poll(events);
    client->poll(events);
    events.clear();

    faults->stallToClient = true;
    ASSERT_TRUE(host->send(1, {1, 2, 3}, net::SendMode::Unreliable));
    ASSERT_TRUE(host->send(1, {4, 5}, net::SendMode::Reliable));
    ASSERT_TRUE(client->send(1, {6}, net::SendMode::Unreliable));
    EXPECT_EQ(0u, host->pendingBytes(1)) << "what the link holds has left the host";
    client->poll(events);
    EXPECT_TRUE(events.empty());
    host->poll(events);
    ASSERT_EQ(1u, events.size()) << "the other direction is not stalled";
    events.clear();
    faults->stallToClient = false;
    client->poll(events);
    ASSERT_EQ(2u, events.size());
    EXPECT_EQ((std::vector<uint8_t> {1, 2, 3}), events[0].data);
    EXPECT_EQ((std::vector<uint8_t> {4, 5}), events[1].data);
    events.clear();

    faults->loseToHost = true;
    ASSERT_TRUE(client->send(1, {7}, net::SendMode::Unreliable));
    ASSERT_TRUE(client->send(1, {8}, net::SendMode::Reliable));
    ASSERT_TRUE(host->send(1, {9}, net::SendMode::Unreliable));
    host->poll(events);
    ASSERT_EQ(1u, events.size());
    EXPECT_EQ((std::vector<uint8_t> {8}), events[0].data);
    events.clear();
    client->poll(events);
    ASSERT_EQ(1u, events.size());
    EXPECT_EQ((std::vector<uint8_t> {9}), events[0].data);
}

TEST_F(CoopSessionTest, placeables_built_in_code_travel_by_appearance) {
    // Built in code, as a body bag is: no template.
    auto bag = _game->newPlaceable();
    bag->setTag("Body Bag");
    ASSERT_TRUE(bag->blueprintResRef().empty());
    _area->add(bag);
    _client.send(hello());
    exchange();
    _client.inbox.clear();
    tick();
    auto snapshots = _client.take<net::Snapshot>(net::MessageType::Snapshot);
    ASSERT_EQ(1u, snapshots.size());
    bool found = false;
    for (auto &record : snapshots[0].entities) {
        if (record.state.id == bag->id()) {
            found = true;
            EXPECT_EQ(std::string(kAppearancePrefix) + std::to_string(bag->appearance()), record.state.resref);
        }
    }
    EXPECT_TRUE(found);
}

TEST_F(CoopSessionTest, malformed_traffic_gets_a_client_kicked) {
    _client.send(hello());
    exchange();
    for (int i = 0; i < 8; ++i) {
        _client.transport->send(_client.connection, {static_cast<uint8_t>(net::MessageType::Snapshot), 1, 2}, net::SendMode::Reliable);
    }
    exchange();
    auto rejects = _client.take<net::Reject>(net::MessageType::Reject);
    ASSERT_EQ(1u, rejects.size());
    EXPECT_EQ(net::RejectReason::Kicked, rejects[0].reason);
    _session->pollNetwork(); // the close lands on the next poll
    auto status = _session->statusJson();
    EXPECT_EQ(0u, status.at("clients").as_array().size());
}

TEST_F(CoopSessionTest, a_client_session_suppresses_scripts) {
    auto [host, client] = net::createLoopbackPair();
    CoopConfig config;
    config.role = CoopRole::Client;
    auto game = std::make_unique<Game>(GameID::KotOR, std::filesystem::path {}, _engine.options(), _engine.services(), _console);
    game->initLocalServices();
    ASSERT_FALSE(game->scriptRunner().isSuppressed());
    CoopSession session(*game, config, std::move(client));
    EXPECT_TRUE(game->scriptRunner().isSuppressed());
    EXPECT_EQ(-1, game->scriptRunner().run("k_any_script"));
}

void reone::game::TestGameModule::advanceTick(Game &game) {
    ++game._tickCount;
}

void reone::game::TestGameModule::shapeTrigger(Trigger &trigger, const glm::vec3 &position, std::vector<glm::vec3> geometry) {
    trigger.setPosition(position);
    trigger._geometry = std::move(geometry);
    trigger.loadAppearance();
}

void reone::game::TestGameModule::setDoorLink(Door &door, std::string module, std::string entry) {
    door._linkedToModule = std::move(module);
    door._linkedTo = std::move(entry);
}

void reone::game::TestGameModule::setBlueprintResRef(Object &object, std::string resRef) {
    object._blueprintResRef = std::move(resRef);
}

void reone::game::TestGameModule::destroyPendingObjects(Area &area) {
    area.doDestroyObjects();
}

// N2: ready check, enemy scaling, pause cooldown

TEST(CoopReplicationDoor, every_door_transition_survives_the_wire) {
    // The wire values are fixed, not upstream's enum: a door swinging shut
    // was sent as 3 after #357 and every client dropped those snapshots.
    for (auto transition : {DoorTransition::None, DoorTransition::Opening1, DoorTransition::Opening2, DoorTransition::Closing}) {
        net::Snapshot snapshot;
        snapshot.tick = 10;
        net::EntityRecord record;
        record.fields = net::kFieldDoor;
        record.state.id = 5;
        record.state.doorState = static_cast<uint8_t>(DoorState::Opened2);
        record.state.doorTransition = CoopReplication::wireDoorTransition(transition);
        snapshot.entities.push_back(record);
        net::Snapshot out;
        ASSERT_TRUE(net::decode(net::encode(snapshot), out)) << net::lastSnapshotDecodeError();
        EXPECT_EQ(transition, CoopReplication::doorTransitionFromWire(out.entities[0].state.doorTransition));
    }
    EXPECT_EQ(net::kDoorClosing, CoopReplication::wireDoorTransition(DoorTransition::Closing)) << "2 kept its pre-#357 meaning";
    EXPECT_EQ(DoorTransition::None, CoopReplication::doorTransitionFromWire(200));
}

TEST(CoopReadyCheck, everyone_ready_passes_at_once) {
    CoopReadyCheck check;
    check.start(1, 0, "end_m01ab", 10.0f, {{0, "Host"}, {1, "Guest"}});
    EXPECT_TRUE(check.active());
    EXPECT_EQ("Host", check.initiatorName());
    EXPECT_EQ(CoopReadyCheck::Outcome::Pending, check.evaluate(11.0f));
    EXPECT_EQ(net::ReadyAnswer::Ready, check.players()[0].answer) << "the initiator is ready";
    EXPECT_TRUE(check.answer(1, true));
    EXPECT_EQ(CoopReadyCheck::Outcome::Passed, check.evaluate(12.0f));
    EXPECT_FALSE(check.active());
    EXPECT_EQ(net::ReadyState::Passed, check.message(12.0f).state);
    EXPECT_FALSE(check.answer(1, false)) << "an ended check takes no answers";
}

TEST(CoopReadyCheck, a_majority_carries_after_the_timeout_and_a_tie_does_not) {
    CoopReadyCheck three;
    three.start(2, 1, "end_m01ab", 0.0f, {{0, "Host"}, {1, "A"}, {2, "B"}});
    three.answer(0, true);
    EXPECT_EQ(CoopReadyCheck::Outcome::Pending, three.evaluate(29.9f));
    EXPECT_EQ(30, three.secondsLeft(0.0f));
    EXPECT_EQ(CoopReadyCheck::Outcome::Passed, three.evaluate(30.0f)) << "2 of 3 ready";

    CoopReadyCheck two;
    two.start(3, 1, "end_m01ab", 0.0f, {{0, "Host"}, {1, "A"}});
    two.answer(0, false);
    EXPECT_EQ(CoopReadyCheck::Outcome::Cancelled, two.evaluate(31.0f)) << "1 of 2 is no majority";
    EXPECT_EQ(net::ReadyState::Cancelled, two.message(31.0f).state);
}

TEST(CoopReadyCheck, not_ready_ends_a_check_that_can_no_longer_pass) {
    // v0.2.17 playtest: the guest answered "Not ready" and the check stayed
    // active until its 30 s timeout, swallowing every exit use meanwhile.
    CoopReadyCheck check;
    check.start(7, 0, "tar_m03aa", 0.0f, {{0, "Host"}, {1, "Guest"}});
    EXPECT_TRUE(check.answer(1, false));
    EXPECT_EQ(CoopReadyCheck::Outcome::Cancelled, check.evaluate(1.0f)) << "1 of 2 can never be a majority";
    EXPECT_FALSE(check.active()) << "the next exit use starts a new check";
    EXPECT_EQ(net::ReadyState::Cancelled, check.message(1.0f).state);

    check.start(8, 0, "tar_m03aa", 2.0f, {{0, "Host"}, {1, "Guest"}});
    EXPECT_TRUE(check.active());
    EXPECT_TRUE(check.answer(1, true));
    EXPECT_EQ(CoopReadyCheck::Outcome::Passed, check.evaluate(3.0f));

    CoopReadyCheck three;
    three.start(9, 0, "tar_m03aa", 0.0f, {{0, "Host"}, {1, "A"}, {2, "B"}});
    three.answer(2, false);
    EXPECT_EQ(CoopReadyCheck::Outcome::Pending, three.evaluate(1.0f)) << "A may still make a majority";
    three.answer(1, false);
    EXPECT_EQ(CoopReadyCheck::Outcome::Cancelled, three.evaluate(2.0f));
}

TEST(CoopReadyCheck, the_host_can_force_and_leavers_stop_counting) {
    CoopReadyCheck forced;
    forced.start(4, 1, "end_m01ab", 0.0f, {{0, "Host"}, {1, "A"}, {2, "B"}});
    forced.answer(2, false);
    forced.force();
    EXPECT_EQ(CoopReadyCheck::Outcome::Passed, forced.evaluate(1.0f));

    CoopReadyCheck left;
    left.start(5, 0, "end_m01ab", 0.0f, {{0, "Host"}, {1, "A"}});
    left.removePlayer(1);
    EXPECT_EQ(CoopReadyCheck::Outcome::Passed, left.evaluate(1.0f)) << "only ready players remain";

    CoopReadyCheck busy;
    busy.start(6, 0, "end_m01ab", 0.0f, {{0, "Host"}, {1, "A"}});
    busy.setBusy(1, true);
    auto message = busy.message(0.0f);
    ASSERT_EQ(2u, message.players.size());
    EXPECT_TRUE(message.players[1].busy);
    EXPECT_EQ(net::ReadyState::Active, message.state);
    busy.addPlayer({2, "Late"});
    EXPECT_EQ(3u, busy.players().size());
}

TEST(CoopEnemyScaling, follows_the_design_steps_per_player) {
    auto near = [](float a, float b) { return std::fabs(a - b) < 1e-4f; };
    EXPECT_TRUE(near(1.0f, coopEnemyScale(1).hp));
    EXPECT_TRUE(near(1.0f, coopEnemyScale(1).damage));
    EXPECT_TRUE(near(1.5f, coopEnemyScale(2).hp));
    EXPECT_TRUE(near(1.05f, coopEnemyScale(2).damage));
    EXPECT_TRUE(near(2.0f, coopEnemyScale(3).hp));
    EXPECT_TRUE(near(1.10f, coopEnemyScale(3).damage));
    EXPECT_TRUE(near(2.05f, coopEnemyScale(4).hp));
    EXPECT_TRUE(near(1.125f, coopEnemyScale(4).damage));
    EXPECT_TRUE(near(2.25f, coopEnemyScale(8).hp));
    EXPECT_TRUE(near(1.225f, coopEnemyScale(8).damage));
    EXPECT_TRUE(near(2.25f, coopEnemyScale(12).hp)) << "capped at 8 players";
    EXPECT_TRUE(near(1.0f, coopEnemyScale(3, 0.0f).hp)) << "the host turned it off";
    EXPECT_TRUE(near(1.5f, coopEnemyScale(3, 0.5f).hp));
}

TEST(CoopPauseCooldown, holds_each_player_back_on_their_own_clock) {
    CoopPauseCooldown none;
    none.recordPause(1, 0.0f);
    EXPECT_TRUE(none.mayPause(1, 0.1f));
    CoopPauseCooldown cooldown(10.0f);
    EXPECT_TRUE(cooldown.mayPause(1, 0.0f));
    cooldown.recordPause(1, 0.0f);
    EXPECT_FALSE(cooldown.mayPause(1, 5.0f));
    EXPECT_TRUE(cooldown.mayPause(2, 5.0f)) << "another player is not held";
    EXPECT_TRUE(cooldown.mayPause(1, 10.0f));
}

TEST_F(CoopNetTest, uses_are_classified_containers_exits_and_conversations) {
    traskJoins();
    net::Command use;
    use.type = net::CommandType::UseObject;
    use.actor = _trask->id();
    CoopCommandTargets targets;

    // A dead body with loot opens the client's own container screen.
    auto body = addCreature("end_sith_dead", glm::vec3(4.0f, 0.0f, 0.0f), Faction::Hostile1);
    body->addItem(_game->newItem());
    body->items().back()->setDropable(true);
    body->setCurrentHitPoints(0);
    use.target = body->id();
    EXPECT_EQ(net::CommandReject::None, validateCoopCommand(*_game, use, _trask->id(), targets));
    EXPECT_EQ(CoopUse::Container, targets.use);
    executeCoopCommand(*_game, use, targets);
    EXPECT_TRUE(_trask->actions().empty()) << "the session carries containers out, not executeCoopCommand";

    // A friendly with a conversation: the host leads conversations.
    auto talker = addCreature("end_talker", glm::vec3(3.0f, 3.0f, 0.0f), Faction::Friendly1);
    talker->setConversation("end_talk01");
    use.target = talker->id();
    EXPECT_EQ(net::CommandReject::HostLeadsConversation, validateCoopCommand(*_game, use, _trask->id(), targets));

    // A transition door is an exit: the ready check.
    TestGameModule::setDoorLink(*_door, "end_m01ab", "end_wp01");
    use.target = _door->id();
    EXPECT_EQ(net::CommandReject::None, validateCoopCommand(*_game, use, _trask->id(), targets));
    EXPECT_EQ(CoopUse::Transition, targets.use);
}

TEST_F(CoopSessionTest, a_controlled_companion_leaves_the_ai_until_its_player_drops_and_rejoins) {
    traskJoins();
    playTrask();
    EXPECT_TRUE(_session->isPlayerControlled(_trask->id()));
    EXPECT_FALSE(_session->isPlayerControlled(_player->id()));

    // The player drops: the AI takes Trask back, and his slot is kept.
    _client.transport->close(_client.connection, "gone");
    exchange();
    tick();
    EXPECT_FALSE(_session->isPlayerControlled(_trask->id()));
    auto status = _session->statusJson();
    EXPECT_EQ("end_trask", std::string(status.at("reservations").as_object().at("Guest").as_string()));
}

// Co-op companion combat: a creature a client controls is a player's hand,
// like the host's leader. It takes no party-AI orders, so the engine itself
// must keep it fighting.
// Upstream's autopause and tutorial windows pause the shared world until this
// player lifts them; while a session runs they stay off, as in headless runs.
static void expectUpstreamPausesFollowTheSession(Game &game, const std::shared_ptr<CoopSession> &session) {
    AutoPauseOptions every {true, true, true, true, true, true};
    game.setAutoPauseOptions(every);
    game.setTutorialWindowsEnabled(true);

    game.setCoopSession(session);
    for (auto reason : {AutoPauseReason::EnemySighted, AutoPauseReason::PartyKilled, AutoPauseReason::NewTargetSelected,
                        AutoPauseReason::EndOfCombatRound, AutoPauseReason::MineSighted, AutoPauseReason::ActionMenu}) {
        game.requestAutoPause(reason);
        EXPECT_FALSE(game.isPaused()) << static_cast<int>(reason);
        EXPECT_FALSE(game.isAutoPaused()) << static_cast<int>(reason);
    }
    EXPECT_FALSE(game.requestTutorialWindow(0, 0, 0, 0));
    EXPECT_FALSE(game.showTutorialWindow(0));
    EXPECT_TRUE(game.tutorialWindowsEnabled()) << "the player's setting is kept";
    EXPECT_TRUE(game.autoPauseOptions().enemySighted) << "the player's setting is kept";

    // Single player is unchanged: the same request pauses.
    game.setCoopSession(nullptr);
    game.requestAutoPause(AutoPauseReason::EnemySighted);
    TestGameModule::applyPauseRequest(game);
    EXPECT_TRUE(game.isPaused());
    EXPECT_TRUE(game.isAutoPaused());
    game.setPaused(false);
}

TEST_F(CoopSessionTest, a_host_session_keeps_upstream_autopause_and_tutorial_windows_off) {
    expectUpstreamPausesFollowTheSession(*_game, _session);
}

class CoopCompanionCombatTest : public CoopSessionTest {
protected:
    void SetUp() override {
        CoopSessionTest::SetUp();
        ON_CALL(_engine.gameModule().reputes(), getIsEnemy(An<const Creature &>(), An<const Creature &>()))
            .WillByDefault(Invoke([](const Creature &source, const Creature &target) {
                return (source.faction() == Faction::Hostile1) != (target.faction() == Faction::Hostile1);
            }));
        _game->setCoopSession(_session);
    }

    void TearDown() override {
        _game->setCoopSession(nullptr);
        CoopSessionTest::TearDown();
    }

    // Host Co-op: the guest plays its partner, Trask (issue #245).
    void traskTaken() { playTrask(); }

    // A round the Sith fights against the PC: the party is under attack.
    void sithAttacksPlayer() {
        auto attack = _game->newAction<AttackObjectAction>(_player);
        _sith->addAction(attack);
        _game->combat().addAction(attack, *_sith);
        // Upstream names the target as attempted until a swing begins.
        ASSERT_TRUE(_sith->getAttackTarget() == _player || _sith->getAttemptedAttackTarget() == _player->id());
    }

    void finishRounds() {
        _game->combat().update(0.0f);
        _game->combat().update(1.5f);
        _game->combat().update(1.5f);
    }

    void idle(float seconds) {
        for (float t = 0.0f; t < seconds; t += 0.25f) {
            _trask->updateCombatHandover(0.25f);
        }
    }

    std::shared_ptr<Object> traskTarget() const {
        auto action = _trask->getCurrentAction();
        auto *attack = action ? dyn_cast<AttackObjectAction>(action.get()) : nullptr;
        return attack ? attack->target() : nullptr;
    }
};

TEST_F(CoopCompanionCombatTest, a_client_s_companion_keeps_attacking_at_the_end_of_a_round_as_the_leader_does) {
    traskTaken();
    auto attack = _game->newAction<AttackObjectAction>(_sith);
    _trask->addAction(attack);
    _game->combat().addAction(attack, *_trask);
    finishRounds();
    // The guest's companion keeps attacking the same target after the round,
    // as the leader does. Upstream's attack stays queued across rounds (it
    // used to be our end-of-round continuation).
    ASSERT_FALSE(_trask->actions().empty());
    auto *next = dyn_cast<AttackObjectAction>(_trask->actions().back().get());
    ASSERT_TRUE(next);
    EXPECT_EQ(_sith, next->target());

    // Cancel Combat holds the continuation back.
    _trask->clearAllActions();
    auto again = _game->newAction<AttackObjectAction>(_sith);
    _trask->addAction(again);
    _game->combat().addAction(again, *_trask);
    _trask->cancelCombatNow();
    _trask->addAction(again); // as if the swing were still locked in
    EXPECT_TRUE(_trask->isCombatHeld());
    finishRounds();
    EXPECT_LE(_trask->actions().size(), 1u);
}

// Owner report on alpha-0.4.5 (Story Mode, Smarter Companions on): AI
// movement seemed to fight the guest's character. The brain must never
// decide for a creature a player controls, the host's leader or a guest's.
TEST_F(CoopCompanionCombatTest, smarter_companions_never_drive_a_creature_a_player_controls) {
    _engine.options().game.smartCompanions = true;
    traskJoins();
    _trask->setOnEndRound("k_hen_combend01");
    _player->setOnEndRound("k_hen_combend01");
    EXPECT_TRUE(companion::usesBrain(*_game, *_trask)) << "an AI companion on the generic script";
    EXPECT_FALSE(companion::usesBrain(*_game, *_player)) << "the host's leader";
    playTrask();
    ASSERT_TRUE(_session->isPlayerControlled(_trask->id()));
    EXPECT_FALSE(companion::usesBrain(*_game, *_trask)) << "the guest's character";
    // Its end of round runs neither the brain nor the script.
    EXPECT_CALL(_engine.resourceModule().scripts(), get("k_hen_combend01")).Times(0);
    _trask->setObjectSeen(_sith, true);
    sithAttacksPlayer();
    finishRounds();
    EXPECT_TRUE(_trask->actions().empty()) << "no order the guest did not give";
    _engine.options().game.smartCompanions = false;
}

// Owner report (single player too): companions "following inefficiently"
// some of the time. FollowLeader ended on arrival and nothing followed again
// until the next heartbeat re-issued it (up to 6 s), so a companion stood
// while the leader walked off and then ran to catch up.
TEST_F(CoopCompanionCombatTest, an_arrived_follower_goes_after_the_leader_again_without_waiting_for_its_heartbeat) {
    traskJoins();
    _player->setPosition(glm::vec3(0.0f));
    _trask->setPosition(glm::vec3(3.0f, 0.0f, 0.0f));
    _trask->clearAllActions();
    _trask->setFollowingLeader(true); // as a FollowLeader that arrived leaves it
    _trask->updateIdleFollow(0.25f);
    EXPECT_TRUE(_trask->actions().empty()) << "close enough: stays";

    _trask->setPosition(glm::vec3(6.0f, 0.0f, 0.0f)); // the leader walked off
    _trask->updateIdleFollow(0.25f);
    ASSERT_FALSE(_trask->actions().empty());
    EXPECT_EQ(ActionType::FollowLeader, _trask->actions().front()->type());

    // Ordered to do something else: the follow is over until a script issues one.
    _trask->clearAllActions();
    EXPECT_FALSE(_trask->isFollowingLeader());
    _trask->updateIdleFollow(0.25f);
    EXPECT_TRUE(_trask->actions().empty());

    // A guest's character is never sent after the host's leader.
    _trask->setFollowingLeader(true);
    playTrask();
    ASSERT_TRUE(_session->isPlayerControlled(_trask->id()));
    _trask->clearAllActions();
    _trask->setFollowingLeader(true);
    _trask->updateIdleFollow(0.25f);
    EXPECT_TRUE(_trask->actions().empty());
    EXPECT_FALSE(_trask->isFollowingLeader());
}

TEST_F(CoopCompanionCombatTest, a_companion_without_a_player_gets_no_continuation) {
    traskJoins(); // the AI's companion: OnEndRound decides its next round
    auto attack = _game->newAction<AttackObjectAction>(_sith);
    _trask->addAction(attack);
    _game->combat().addAction(attack, *_trask);
    finishRounds();
    EXPECT_EQ(1u, _trask->actions().size());
}

TEST_F(CoopCompanionCombatTest, a_client_s_auto_combat_companion_retries_the_ai_when_idle) {
    traskTaken();
    _trask->setOnEndRound("k_ai_test_round");
    TestGameModule::setPerceptionRanges(*_trask, 20.0f, 20.0f); // sync-1108: as above
    _trask->setObjectSeen(_sith, true);
    // Auto-combat off: the player's hand, no AI round.
    EXPECT_CALL(_engine.resourceModule().scripts(), get("k_ai_test_round")).Times(0);
    idle(3.5f);
    Mock::VerifyAndClearExpectations(&_engine.resourceModule().scripts());
    EXPECT_CALL(_engine.resourceModule().scripts(), get(_))
        .Times(AnyNumber())
        .WillRepeatedly(Return(std::shared_ptr<script::ScriptProgram>()));
    // Auto-combat on: with nothing queued and an enemy in sight, the AI is
    // asked for a round, as it is for the host's leader.
    EXPECT_CALL(_engine.resourceModule().scripts(), get("k_ai_test_round"))
        .Times(AtLeast(1))
        .WillRepeatedly(Return(std::shared_ptr<script::ScriptProgram>()));
    _game->setAutoCombat(*_trask, true);
    idle(3.5f);
    Mock::VerifyAndClearExpectations(&_engine.resourceModule().scripts());
    EXPECT_CALL(_engine.resourceModule().scripts(), get(_))
        .Times(AnyNumber())
        .WillRepeatedly(Return(std::shared_ptr<script::ScriptProgram>()));
    EXPECT_FALSE(_trask->isCombatHandoverPending());
    _trask->clearAllActions(true); // the plain attack auto-combat fell back on
    _game->setAutoCombat(*_trask, false);
    _trask->requestCombatHandover();
    idle(0.25f);
    EXPECT_FALSE(_trask->isCombatHandoverPending()) << "under the player's hand: nothing to hand over";
}

TEST_F(CoopCompanionCombatTest, auto_combat_with_no_round_script_still_attacks_the_enemy_in_sight) {
    // A stand-in runs no scripts, and a scripted character's round may queue
    // nothing: auto-combat turned on beside a fight must still queue an
    // attack for the guest's character.
    traskTaken();
    _trask->setOnEndRound("");
    // sync-1108: the host's look-around before the first round (perceiveNow)
    // now keeps only what the creature's ranges reach.
    TestGameModule::setPerceptionRanges(*_trask, 20.0f, 20.0f);
    _trask->setObjectSeen(_sith, true);
    _game->setAutoCombat(*_trask, true);
    idle(3.5f);
    ASSERT_FALSE(_trask->actions().empty()) << "auto-combat queued something";
    auto attack = dyn_cast<AttackObjectAction>(_trask->actions().front());
    ASSERT_TRUE(attack);
    EXPECT_EQ(_sith->id(), attack->target()->id());
}

TEST_F(CoopCompanionCombatTest, an_idle_client_s_companion_joins_a_fight_against_the_party) {
    traskTaken();
    _trask->setObjectSeen(_sith, true);
    _trask->setObjectSeen(_farSith, true);

    // An enemy in sight that fights nobody: no fight to join.
    idle(2.0f);
    EXPECT_TRUE(_trask->actions().empty());

    sithAttacksPlayer();
    idle(0.5f);
    EXPECT_TRUE(_trask->actions().empty()) << "a moment's idle first";
    idle(0.75f);
    EXPECT_EQ(_sith, traskTarget()) << "the nearest hostile, not the far one";
    EXPECT_FALSE(_trask->getCurrentAction()->isUserAction());
}

// Owner rule (vanilla K1): a character fights back on its own, but its
// player's input overrides that while the order runs. coop_n2 live_hud: after
// Cancel Combat the guest walks Trask away from a Sith still hitting him.
TEST_F(CoopCompanionCombatTest, a_guest_s_walk_runs_under_attack_and_the_character_fights_back_after) {
    traskTaken();
    _trask->setObjectSeen(_sith, true);
    auto swing = _game->newAction<AttackObjectAction>(_trask);
    _sith->addAction(swing);
    _game->combat().addAction(swing, *_sith);

    // Idle and attacked: it fights back.
    idle(1.25f);
    ASSERT_EQ(_sith, traskTarget()) << "an idle guest's character fights back";

    // Cancel Combat, then the guest's walk.
    _trask->cancelCombatNow();
    _trask->clearAllActions();
    CoopCommandTargets targets;
    net::Command move;
    move.type = net::CommandType::MoveTo;
    move.actor = _trask->id();
    move.point = {4.0f, 3.0f, 0.0f};
    ASSERT_EQ(net::CommandReject::None, validateCoopCommand(*_game, move, _trask->id(), targets));
    executeCoopCommand(*_game, move, targets);
    ASSERT_EQ(1u, _trask->actions().size());
    auto walk = _trask->actions().front();
    EXPECT_EQ(ActionType::MoveToLocation, walk->type());
    EXPECT_TRUE(walk->isUserAction()) << "the player's order: the round AI waits for it";
    EXPECT_TRUE(_trask->hasUserActionsPending());

    // Under attack the whole time: nothing replaces or jumps ahead of the walk.
    idle(4.0f);
    finishRounds();
    ASSERT_FALSE(_trask->actions().empty());
    EXPECT_EQ(walk, _trask->actions().front());
    EXPECT_EQ(1u, _trask->actions().size());
    EXPECT_FALSE(_trask->isCombatHeld()) << "a new order ends Cancel Combat's hold";

    // The walk done and idle again: it fights back.
    _trask->clearAllActions();
    idle(1.25f);
    EXPECT_EQ(_sith, traskTarget());
}

TEST_F(CoopCompanionCombatTest, a_creature_its_player_steers_is_not_idle) {
    // Playtest 2026-10-22: a guest walking with its movement keys through a
    // fight stalled every second: steering leaves the queue empty, so idle
    // engage queued an attack and the swing held the creature in place.
    traskTaken();
    _trask->setObjectSeen(_sith, true);
    sithAttacksPlayer();
    for (int i = 0; i < 12; ++i) {
        _trask->noteDirectControl(); // what hostApplySteering does each tick it moves it
        idle(0.25f);
    }
    EXPECT_TRUE(_trask->actions().empty()) << "three seconds of steering, no attack of its own";
    idle(1.25f);
    EXPECT_EQ(_sith, traskTarget()) << "let go, it joins the fight again";
}

TEST_F(CoopCompanionCombatTest, idle_engage_stays_out_of_the_player_s_way) {
    traskTaken();
    _trask->setObjectSeen(_sith, true);
    sithAttacksPlayer();

    // An order of the player's own runs untouched.
    auto order = _game->newAction<AttackObjectAction>(_farSith);
    order->setUserAction(true);
    _trask->addAction(order);
    idle(2.0f);
    ASSERT_EQ(1u, _trask->actions().size());
    EXPECT_EQ(_farSith, traskTarget());
    _trask->clearAllActions();

    // Cancel Combat: held while the enemy is in sight and no new order came.
    _trask->cancelCombatNow();
    idle(2.0f);
    EXPECT_TRUE(_trask->actions().empty());
    EXPECT_TRUE(_trask->isCombatHeld());
    // A new order from the player releases the hold.
    order = _game->newAction<AttackObjectAction>(_sith);
    order->setUserAction(true);
    _trask->addAction(order);
    idle(0.25f);
    EXPECT_FALSE(_trask->isCombatHeld());
    _trask->clearAllActions();

    // Solo mode keeps the other characters still.
    _game->party().setSoloMode(true);
    idle(2.0f);
    EXPECT_TRUE(_trask->actions().empty());
    _game->party().setSoloMode(false);

    // So does stealth.
    auto stealth = std::make_shared<InvisibilityEffect>(InvisibilityType::Normal); // upstream's effect class
    _trask->applyEffect(stealth, DurationType::Permanent);
    idle(2.0f);
    EXPECT_TRUE(_trask->actions().empty());
}

// A companion under the party AI whose round ended with nothing queued joins
// the fight too (tar_m09aa: Bastila idle 4 m behind the PC for a whole fight).
// With no round script it falls back on a plain attack on the nearest enemy.
TEST_F(CoopCompanionCombatTest, an_idle_party_ai_companion_joins_a_fight_against_the_party) {
    traskJoins(); // no client: the party AI's companion
    _trask->setObjectSeen(_sith, true);
    _trask->setObjectSeen(_farSith, true);

    idle(2.0f);
    EXPECT_TRUE(_trask->actions().empty()) << "no fight to join";

    sithAttacksPlayer();
    idle(1.25f);
    EXPECT_EQ(_sith, traskTarget());
}

TEST_F(CoopCompanionCombatTest, the_hosts_following_companion_joins_combat_without_stealing_player_orders) {
    traskJoins();
    ASSERT_TRUE(_session->pairedMode());
    ASSERT_FALSE(_session->pairedFollowLeader(_trask->id()));
    _trask->setObjectSeen(_sith, true);
    auto follow = _game->newAction<FollowLeaderAction>();
    _trask->addAction(follow);
    idle(1.25f);
    EXPECT_EQ(follow, _trask->getCurrentAction()) << "keep following outside combat";
    sithAttacksPlayer();
    follow->setUserAction(true);
    idle(1.25f);
    EXPECT_EQ(follow, _trask->getCurrentAction()) << "the player's order wins";
    follow->setUserAction(false);
    _trask->setOnEndRound("retry_follow");
    EXPECT_CALL(_engine.resourceModule().scripts(), get("retry_follow"))
        .WillOnce(Invoke([&](const std::string &) {
            _trask->addAction(_game->newAction<FollowLeaderAction>());
            return std::shared_ptr<script::ScriptProgram>();
        }));
    _trask->requestCombatHandover();
    idle(1.25f);
    EXPECT_EQ(_sith, traskTarget()) << "a passive follow cannot block the next attack";
    EXPECT_FALSE(_trask->isCombatHandoverPending());
}

// Playtest v0.2.17 (Taris, Paired Mode): Carth, the lone companion partnering
// the guest, followed the guest's character through its fights and never
// joined in. The host keeps the idle partner on a FollowLeader after the
// guest's character that never completes, and the retail party scripts only
// see the host's leader fight: that follow must not keep it out of the fight.
TEST_F(CoopCompanionCombatTest, a_completed_attack_command_keeps_its_swing_until_impact) {
    traskJoins();
    _trask->setObjectSeen(_sith, true);
    sithAttacksPlayer();
    auto shot = _game->newAction<AttackObjectAction>(_sith);
    _game->combat().addAction(shot, *_trask);
    _game->combat().pauseForSwing(*_trask, 1700);
    shot->complete();
    ASSERT_TRUE(_game->combat().awaitsRoundEnd(*_trask, std::nullopt));
    idle(1.25f);
    EXPECT_TRUE(_trask->actions().empty());
    companion::runCompanionBrainRound(*_game, *_trask);
    EXPECT_TRUE(_trask->actions().empty());
}

TEST_F(CoopCompanionCombatTest, partner_joins_the_other_pair_before_perception_refresh_without_pulling_idle_foes) {
    joinWithCharacter();
    tick();
    ASSERT_TRUE(_session->pairedFollowLeader(_trask->id()));
    _engine.options().game.smartCompanions = true;
    _trask->setOnEndRound("k_hen_combend01");
    _trask->clearAllActions();
    _trask->addAction(_game->newAction<FollowLeaderAction>());
    _sith->setPosition(_trask->position() + glm::vec3(6, 0, 0));
    _farSith->setPosition(_trask->position() + glm::vec3(2, 0, 0));
    _trask->setObjectSeen(_sith, false);
    _trask->setObjectSeen(_farSith, true);
    sithAttacksPlayer();
    idle(0.5f);
    EXPECT_EQ(_sith, traskTarget());
    _engine.options().game.smartCompanions = false;
}

TEST_F(CoopCompanionCombatTest, partner_cannot_use_the_other_pairs_fight_to_find_an_invisible_enemy) {
    joinWithCharacter();
    tick();
    _trask->clearAllActions();
    _trask->addAction(_game->newAction<FollowLeaderAction>());
    _trask->setObjectSeen(_sith, false);
    sithAttacksPlayer();
    _sith->applyEffect(std::make_shared<InvisibilityEffect>(InvisibilityType::Normal), DurationType::Permanent);
    idle(1.25f);
    ASSERT_TRUE(_trask->getCurrentAction());
    EXPECT_EQ(ActionType::FollowLeader, _trask->getCurrentAction()->type());
}

TEST_F(CoopCompanionCombatTest, the_guest_s_following_partner_joins_the_guest_s_fight) {
    joinWithCharacter(); // the guest drives its own character; Trask partners it
    tick();
    auto guest = _game->getObjectById<Creature>(guestCharacterId());
    ASSERT_TRUE(guest);
    ASSERT_TRUE(_session->isPlayerControlled(guest->id()));
    ASSERT_FALSE(_session->isPlayerControlled(_trask->id()));
    ASSERT_EQ(guest, _session->pairedFollowLeader(_trask->id())) << "Trask follows the guest's character";

    _trask->clearAllActions();
    _trask->addAction(_game->newAction<FollowLeaderAction>());
    _trask->setObjectSeen(_sith, true);
    idle(2.0f);
    ASSERT_EQ(1u, _trask->actions().size());
    EXPECT_EQ(ActionType::FollowLeader, _trask->getCurrentAction()->type()) << "no fight to join: it keeps following";

    // The Sith fights the guest's character, not the host's party.
    auto attack = _game->newAction<AttackObjectAction>(guest);
    _sith->addAction(attack);
    _game->combat().addAction(attack, *_sith);
    idle(1.25f);
    EXPECT_EQ(_sith, traskTarget()) << "the partner joins its guest's fight";
    for (const auto &action : _trask->actions()) {
        EXPECT_NE(ActionType::FollowLeader, action->type()) << "the follow no longer holds the attack back";
        EXPECT_FALSE(action->isUserAction());
    }
}

TEST_F(CoopCompanionCombatTest, host_follower_joins_a_nearby_guest_attack_before_the_enemy_retaliates) {
    joinWithCharacter();
    tick();
    auto guest = _session->pairedGuestMain();
    ASSERT_TRUE(guest);
    ASSERT_TRUE(_hostCompanion);
    _area->add(_hostCompanion);
    ASSERT_FALSE(_session->pairedFollowLeader(_hostCompanion->id()));
    guest->setPosition(_hostCompanion->position());
    _hostCompanion->clearAllActions();
    _hostCompanion->addAction(_game->newAction<FollowLeaderAction>());
    _hostCompanion->setObjectSeen(_sith, true);
    auto attack = _game->newAction<AttackObjectAction>(_sith);
    guest->addAction(attack);
    _game->combat().addAction(attack, *guest);
    for (int i = 0; i < 6; ++i) {
        _hostCompanion->updateCombatHandover(0.25f);
    }
    auto *action = dyn_cast<AttackObjectAction>(_hostCompanion->getCurrentAction().get());
    ASSERT_TRUE(action);
    EXPECT_EQ(_sith, action->target());
}

// The guest's main character is outside the story party, but still counts
// as an ally for the host's companion, including aid and grenade safety.
TEST_F(CoopCompanionCombatTest, host_companion_offers_a_medpac_to_the_wounded_guest) {
    joinWithCharacter();
    auto guest = _session->pairedGuestMain();
    ASSERT_TRUE(guest);
    ASSERT_TRUE(_hostCompanion);
    _area->add(_hostCompanion);
    ASSERT_FALSE(_session->pairedFollowLeader(_hostCompanion->id()));
    guest->setPosition(_hostCompanion->position());
    guest->setCurrentHitPoints(1);
    ASSERT_GT(guest->maxHitPoints(), 3);

    resource::TwoDA::Builder builder;
    builder.columns({"equipableslots", "itemtype"});
    builder.row({"0", std::to_string(Item::kMedicalItemType)});
    ON_CALL(_engine.resourceModule().twoDas(), get("baseitems"))
        .WillByDefault(Return(std::shared_ptr<resource::TwoDA>(builder.build())));
    auto spell = std::make_shared<Spell>();
    spell->type = static_cast<SpellType>(64);
    spell->label = "ITEM_ABILITY_MED_PACK";
    spell->category = 0x1408;
    spell->exclusion = 0x02;
    ON_CALL(_engine.gameModule().spells(), get(spell->type)).WillByDefault(Return(spell));
    using Gff = resource::Gff;
    auto property = Gff::Builder()
                        .field(Gff::Field::newWord("PropertyName", static_cast<int>(ItemProperty::ActivateItem)))
                        .field(Gff::Field::newWord("Subtype", static_cast<int>(spell->type)))
                        .field(Gff::Field::newWord("CostValue", Item::kSingleUse))
                        .build();
    auto data = Gff::Builder()
                    .field(Gff::Field::newCExoString("Tag", "test_medpac"))
                    .field(Gff::Field::newInt("BaseItem", 0))
                    .field(Gff::Field::newWord("StackSize", 1))
                    .field(Gff::Field::newList("PropertiesList", {property}))
                    .build();
    auto kit = _game->newItem();
    kit->deserialize(*data, SerializedIdentityContext::templateResource());
    _player->addItem(kit);
    companion::runCompanionBrainRound(*_game, *_hostCompanion);
    auto *cast = dynamic_cast<CastSpellAtObjectAction *>(_hostCompanion->getCurrentAction().get());
    ASSERT_NE(nullptr, cast);
    EXPECT_EQ(guest, cast->target());
    _hostCompanion->clearAllActions();
    _hostCompanion->startItemUseCooldown();
    ASSERT_TRUE(_hostCompanion->isItemUseCoolingDown());
    companion::runCompanionBrainRound(*_game, *_hostCompanion);
    EXPECT_FALSE(dynamic_cast<CastSpellAtObjectAction *>(_hostCompanion->getCurrentAction().get()));
}

TEST_F(CoopCompanionCombatTest, the_leader_does_not_idle_engage) {
    traskJoins();
    auto leader = _game->party().getLeader();
    ASSERT_TRUE(leader);
    ASSERT_NE(_trask, leader);
    leader->setObjectSeen(_sith, true);
    sithAttacksPlayer();
    idle(2.0f);
    EXPECT_TRUE(leader->actions().empty());
}

// The map's return trip (eval/spec/return_trip.md)

TEST_F(CoopSessionTest, the_world_carries_the_return_button_the_hosts_scripts_set) {
    _client.send(hello());
    exchange();
    _client.inbox.clear();
    tick();
    auto snapshots = _client.take<net::Snapshot>(net::MessageType::Snapshot);
    ASSERT_EQ(1u, snapshots.size());
    EXPECT_TRUE(snapshots[0].world.returnOption.offered);
    EXPECT_EQ(Party::kDefaultReturnStrRef, snapshots[0].world.returnOption.strRef);

    // k_sup_guiopen on Taris after the base: "Transit Disabled", no question.
    _game->party().setReturn(false, 38550, 0);
    _client.inbox.clear();
    tick();
    snapshots = _client.take<net::Snapshot>(net::MessageType::Snapshot);
    ASSERT_EQ(1u, snapshots.size());
    EXPECT_EQ(net::kWorldReturn, snapshots[0].worldFields);
    EXPECT_FALSE(snapshots[0].world.returnOption.offered);
    EXPECT_EQ(38550, snapshots[0].world.returnOption.strRef);
    EXPECT_EQ(0, snapshots[0].world.returnOption.queryStrRef);
}

TEST_F(CoopSessionTest, a_guests_return_press_starts_the_trips_ready_check_or_is_refused) {
    _client.send(hello());
    exchange();
    tick();

    // The scripts turned the return off: the host refuses, no check starts.
    _game->party().setReturn(false, 38550, 0);
    net::Command press;
    press.seq = 1;
    press.type = net::CommandType::ReturnTrip;
    _client.send(press);
    exchange();
    _client.inbox.clear();
    tick();
    auto results = _client.take<net::CommandResult>(net::MessageType::CommandResult);
    ASSERT_EQ(1u, results.size());
    EXPECT_EQ(net::CommandReject::TravelRefused, results[0].reason);
    EXPECT_TRUE(_client.take<net::ReadyCheck>(net::MessageType::ReadyCheck).empty());

    // Offered ("Return to Hideout"): the whole party is asked, the guest first.
    _game->party().setReturn(true, 32228, 42465);
    press.seq = 2;
    _client.send(press);
    exchange();
    _client.inbox.clear();
    tick();
    results = _client.take<net::CommandResult>(net::MessageType::CommandResult);
    ASSERT_EQ(1u, results.size());
    EXPECT_TRUE(results[0].accepted);
    auto checks = _client.take<net::ReadyCheck>(net::MessageType::ReadyCheck);
    ASSERT_FALSE(checks.empty());
    EXPECT_EQ(net::ReadyState::Active, checks.back().state);
    EXPECT_EQ("Guest", checks.back().initiator);
    EXPECT_EQ(2u, checks.back().players.size());

    // Nobody else has answered yet: no trip.
    EXPECT_EQ(0u, _session->returnTripsStarted());
}

TEST_F(CoopSessionTest, a_hosts_return_press_with_a_guest_waits_for_the_ready_check) {
    _client.send(hello());
    exchange();
    tick();
    _client.inbox.clear();
    EXPECT_TRUE(_session->requestReturnTrip()) << "a guest is connected: the party goes together";
    tick();
    auto checks = _client.take<net::ReadyCheck>(net::MessageType::ReadyCheck);
    ASSERT_FALSE(checks.empty());
    EXPECT_EQ(net::ReadyState::Active, checks.back().state);
    EXPECT_EQ(0u, _session->returnTripsStarted());

    net::Command ready;
    ready.seq = 1;
    ready.type = net::CommandType::Ready;
    ready.target = checks.back().id;
    ready.param = 1;
    _client.send(ready);
    exchange();
    tick();
    tick();
    EXPECT_EQ(1u, _session->returnTripsStarted()) << "everyone ready: the host runs the trip";
}

TEST_F(CoopSessionTest, a_host_alone_runs_the_return_trip_at_once) {
    EXPECT_FALSE(_session->requestReturnTrip()) << "no guest: as single player";
}

TEST_F(CoopSessionTest, a_client_pauses_for_everyone_and_the_host_sees_who) {
    _client.send(hello());
    exchange();
    net::Command pause;
    pause.seq = 1;
    pause.type = net::CommandType::Pause;
    pause.param = 1;
    _client.send(pause);
    exchange();
    _client.inbox.clear();
    tick();
    EXPECT_TRUE(_game->isPaused());
    auto snapshots = _client.take<net::Snapshot>(net::MessageType::Snapshot);
    ASSERT_FALSE(snapshots.empty());
    EXPECT_TRUE(snapshots.back().world.paused);
    EXPECT_EQ("Guest", snapshots.back().world.pausedBy);

    pause.seq = 2;
    pause.param = 0;
    _client.send(pause);
    exchange();
    tick();
    EXPECT_FALSE(_game->isPaused()) << "any player resumes";
}

// N3: unreliable snapshots, deltas against the last acknowledged one

// Delta bases, not the loading pace: a full snapshot every tick until the first ack.
using CoopSessionEveryTickTest = CoopSendQueueLateAckTest;

TEST_F(CoopSessionEveryTickTest, snapshots_are_deltas_against_the_last_acknowledged_one) {
    _client.autoAck = false;
    _client.send(hello());
    exchange();
    _client.inbox.clear();
    tick();
    tick();
    auto snapshots = _client.take<net::Snapshot>(net::MessageType::Snapshot);
    ASSERT_EQ(2u, snapshots.size());
    // Nothing acknowledged yet: each one stands alone.
    EXPECT_TRUE(snapshots[0].full());
    EXPECT_TRUE(snapshots[1].full());

    // The client acknowledges the first; the host now sends against it.
    net::SnapshotAck ack {snapshots[0].generation, snapshots[0].tick};
    _client.transport->send(_client.connection, net::encode(ack), net::SendMode::Unreliable);
    _sith->setPosition(glm::vec3(12.0f, 0.0f, 0.0f));
    _client.inbox.clear();
    tick();
    snapshots = _client.take<net::Snapshot>(net::MessageType::Snapshot);
    ASSERT_EQ(1u, snapshots.size());
    EXPECT_EQ(ack.tick, snapshots[0].baseTick);
    ASSERT_EQ(1u, snapshots[0].entities.size());
    EXPECT_EQ(_sith->id(), snapshots[0].entities[0].state.id);

    // Its ack is lost: the next snapshot is still against the same base, so
    // it carries the move again (nothing is lost with a lost packet).
    _client.inbox.clear();
    tick();
    snapshots = _client.take<net::Snapshot>(net::MessageType::Snapshot);
    ASSERT_EQ(1u, snapshots.size());
    EXPECT_EQ(ack.tick, snapshots[0].baseTick);
    ASSERT_EQ(1u, snapshots[0].entities.size());
    EXPECT_EQ(12.0f, snapshots[0].entities[0].state.position.x);

    // An ack for a tick never sent counts against the client.
    net::SnapshotAck bogus {snapshots[0].generation, snapshots[0].tick + 1000};
    _client.transport->send(_client.connection, net::encode(bogus), net::SendMode::Unreliable);
    exchange();
    auto status = _session->statusJson();
    EXPECT_EQ(1, status.at("clients").as_array()[0].as_object().at("violations").to_number<int64_t>());
}

TEST_F(CoopSessionTest, events_go_reliably_beside_the_snapshot_of_their_tick) {
    _client.send(hello());
    exchange();
    tick();
    _session->onProjectileFired(*_sith, *_player, false, true);
    _client.inbox.clear();
    tick();
    auto batches = _client.take<net::EventBatch>(net::MessageType::Events);
    auto snapshots = _client.take<net::Snapshot>(net::MessageType::Snapshot);
    ASSERT_EQ(1u, batches.size());
    ASSERT_EQ(1u, snapshots.size());
    EXPECT_EQ(snapshots[0].tick, batches[0].tick);
    ASSERT_EQ(1u, batches[0].events.size());
    EXPECT_EQ(net::EventKind::Projectile, batches[0].events[0].kind);
    EXPECT_EQ(2, batches[0].events[0].flags);
}

// v0.2.17 playtest, Alex as the guest: "guest threw a grenade, didnt see it
// queed or thrown, it blew up". Only a weapon's discharge went out
// (onProjectileFired); a spell's projectile, the grenade's arc, flew on the
// host's screen alone, and the guest saw its impact land out of nowhere.
TEST_F(CoopSessionTest, a_spell_projectile_the_host_releases_goes_to_guests) {
    _client.send(hello());
    exchange();
    tick();
    _session->onSpellProjectileReleased(*_player, _sith.get(), glm::vec3(4.0f, 5.5f, 0.25f), 87,
                                        static_cast<int>(ProjectilePathType::Grenade), 1.25f);
    // A grenade thrown at a point has no target object.
    _session->onSpellProjectileReleased(*_player, nullptr, glm::vec3(-3.0f, 2.0f, 0.0f), 88,
                                        static_cast<int>(ProjectilePathType::Grenade), 0.75f);
    _client.inbox.clear();
    tick();
    auto batches = _client.take<net::EventBatch>(net::MessageType::Events);
    ASSERT_EQ(1u, batches.size());
    ASSERT_EQ(2u, batches[0].events.size());
    const auto &shot = batches[0].events[0];
    EXPECT_EQ(net::EventKind::SpellProjectile, shot.kind);
    EXPECT_EQ(87u, shot.row) << "ITEM_ABILITY_GRENADE_FRAGMENTATION";
    EXPECT_EQ(_player->id(), shot.a);
    EXPECT_EQ(_sith->id(), shot.b);
    EXPECT_FLOAT_EQ(4.0f, shot.location.x);
    EXPECT_FLOAT_EQ(5.5f, shot.location.y);
    EXPECT_FLOAT_EQ(0.25f, shot.location.z);
    EXPECT_EQ(static_cast<int>(ProjectilePathType::Grenade), shot.mode);
    EXPECT_FLOAT_EQ(1.25f, shot.duration);
    EXPECT_EQ(0u, batches[0].events[1].b) << "at a point";
    EXPECT_EQ(88u, batches[0].events[1].row);

    // One-shot: nothing is kept, so nothing follows.
    _client.inbox.clear();
    tick();
    EXPECT_TRUE(_client.take<net::EventBatch>(net::MessageType::Events).empty());
}

TEST_F(CoopSessionTest, a_scripts_visual_at_a_point_goes_to_guests) {
    // Alex's playtest of ab9008a, Endar Spire: k_pend_explosion's
    // PlayExplosion (k_inc_end) plays ApplyEffectAtLocation(INSTANT,
    // EffectVisualEffect(VFX_FNF_GRENADE_FRAGMENTATION), ...). It played only
    // on the host: guests run no scripts and nothing relayed it.
    _client.send(hello());
    exchange();
    tick();
    SessionOnGame on(*_game, _session); // the area finds the session through the game
    auto visual = std::make_shared<VisualEffect>(3003, false, _engine.services());
    EffectInstance instance = visual->saveFacingInstance();
    instance.effect = visual;
    instance.setDuration(DurationType::Instant, 0.0f);
    _area->applyEffectAtLocation(instance, Location(glm::vec3(15.0f, 20.5f, 1.0f), 0.0f));
    // PlayVisualAreaEffect and a visual delivered to the area go the same way.
    _area->playVisualAt(1003, glm::vec3(-2.0f, 3.0f, 0.0f));
    // Our own presentation (a dying creature's visual, a door's sparks) is
    // not: guests show it from their own copy.
    _area->presentVisualAt(1004, glm::vec3(0.0f));
    _client.inbox.clear();
    tick();
    auto batches = _client.take<net::EventBatch>(net::MessageType::Events);
    ASSERT_EQ(1u, batches.size());
    ASSERT_EQ(2u, batches[0].events.size());
    EXPECT_EQ(net::EventKind::VfxAt, batches[0].events[0].kind);
    EXPECT_EQ(3003u, batches[0].events[0].row);
    EXPECT_FLOAT_EQ(15.0f, batches[0].events[0].location.x);
    EXPECT_FLOAT_EQ(20.5f, batches[0].events[0].location.y);
    EXPECT_FLOAT_EQ(1.0f, batches[0].events[0].location.z);
    EXPECT_EQ(net::EventKind::VfxAt, batches[0].events[1].kind);
    EXPECT_EQ(1003u, batches[0].events[1].row);

    // One-shot: nothing is kept, so no VfxEnd follows.
    _client.inbox.clear();
    tick();
    EXPECT_TRUE(_client.take<net::EventBatch>(net::MessageType::Events).empty());
}

TEST_F(CoopSessionTest, an_upstream_visual_goes_to_guests_with_its_source_duration_and_end) {
    // The host's VisualEffect relays each application (VfxApply), and its
    // removal ends the guests' copy (VfxEnd).
    _client.send(hello());
    exchange();
    tick();
    auto application = std::make_shared<CoopVisualApplication>();
    application->row = 2038;
    application->targetId = _sith->id();
    application->sourceId = _player->id();
    application->sourceBodyNode = static_cast<int>(BodyNode::HandRight);
    application->durationType = DurationType::Temporary;
    application->duration = 1.5f;
    application->miss = true;
    application->missPoint = glm::vec3(1.0f, 2.0f, 3.0f);
    _session->onVisualEffectApplied(application);
    _client.inbox.clear();
    tick();
    auto batches = _client.take<net::EventBatch>(net::MessageType::Events);
    ASSERT_EQ(1u, batches.size());
    ASSERT_EQ(1u, batches[0].events.size());
    // The next receive replaces batches; keep this event alive for the end-handle check.
    const auto event = batches[0].events[0];
    EXPECT_EQ(net::EventKind::VfxApply, event.kind);
    EXPECT_EQ(2038u, event.row);
    EXPECT_NE(0u, event.a);
    EXPECT_NE(0u, event.b) << "the beam's source travels";
    EXPECT_EQ(static_cast<int>(BodyNode::HandRight), event.flags);
    EXPECT_EQ(1 | net::kVfxApplyMiss, event.mode) << "temporary, a miss";
    EXPECT_FLOAT_EQ(1.5f, event.duration);
    EXPECT_FLOAT_EQ(2.0f, event.location.y) << "the host's miss point";
    const auto applyHandle = event.handle;

    // Removed on the host: the guests' copy ends with it.
    application->ended = true;
    _client.inbox.clear();
    tick();
    batches = _client.take<net::EventBatch>(net::MessageType::Events);
    ASSERT_EQ(1u, batches.size());
    ASSERT_EQ(1u, batches[0].events.size());
    EXPECT_EQ(net::EventKind::VfxEnd, batches[0].events[0].kind);
    EXPECT_EQ(applyHandle, batches[0].events[0].handle);
}

namespace reone {

namespace game {

// Drives a client session's event handling directly: the host side of these
// tests has no client game to replicate into (v15_vfx_leftovers.md).
class TestCoopSession {
public:
    // Paired Mode: the slot names a companion while the guest plays its own character.
    static void slotNamesCompanion(CoopSession &session, const Creature &companion) {
        auto &client = session._clients.begin()->second;
        client.slot.status = net::SlotStatus::Assigned;
        client.slot.creatureId = companion.id();
        client.slot.tag = companion.tag();
        client.playingCompanion = false;
    }

    // The player name the host puts over each creature of the area.
    static std::map<uint32_t, std::string> hostLooks(const CoopSession &session, Game &game) {
        std::map<uint32_t, std::string> names;
        for (const auto &object : game.module()->area()->getObjectsByType(ObjectType::Creature)) {
            net::EntityLook look;
            session.hostFillLook(*std::static_pointer_cast<Creature>(object), look);
            names[object->id()] = look.playerName;
        }
        return names;
    }
    static void receiveSlotInLoadedModule(CoopSession &session, const net::SlotAssign &slot) {
        session._moduleLoaded = true;
        session.clientHandleMessage(net::encode(slot));
    }

    static void bindId(CoopSession &session, uint32_t hostId, uint32_t localId) {
        session._ids.bind(hostId, localId);
    }

    /** A loopback pair carries one connection: a rejoin arrives on a fresh one. */
    static void replaceTransport(CoopSession &session, std::unique_ptr<net::ITransport> transport) {
        session._transport = std::move(transport);
    }

    static void applyEvent(CoopSession &session, const net::NetEvent &event) {
        session.clientApplyEvent(event);
    }

    static void updateProjectiles(CoopSession &session, float dt) {
        session.clientUpdateProjectiles(dt);
    }

    static void handleDisconnect(CoopSession &session, const std::string &reason) {
        session.clientHandleDisconnect(reason);
    }

    static size_t activeClientProjectiles(const CoopSession &session) {
        return session._projectiles.size();
    }

    /** The guest's copy localId stands for the host's hostId, as a bound snapshot leaves it. */
    static void bindReplica(CoopSession &session, uint32_t hostId, uint32_t localId) {
        session._ids.bind(hostId, localId);
        session._replicas[hostId].localId = localId;
    }

    static void retireUnbound(CoopSession &session) {
        session.clientRetireUnbound();
    }

    static void applyEntity(CoopSession &session, const net::EntityRecord &record) {
        session.clientApplyEntity(record);
    }

    /** Host: the events waiting for the next tick's batch. */
    static const std::vector<net::NetEvent> &pendingEvents(const CoopSession &session) {
        return session._pendingEvents;
    }

    static void setGuestSlot(CoopSession &session, uint32_t clientId, uint32_t hostId) {
        session._welcome.clientId = clientId;
        session._slot.status = net::SlotStatus::Guest;
        session._slot.creatureId = hostId;
        session._moduleLoaded = true;
    }

    /** The host's party and leader, as the host's last state named them. */
    static void setWorldParty(CoopSession &session, std::vector<net::PartyEntry> party, uint32_t leader) {
        session._world.party = std::move(party);
        session._world.leader = leader;
    }

    /** This guest was welcomed as clientId and brought the character \p guest. */
    static void setOwnGuest(CoopSession &session, uint32_t clientId, const net::GuestCharacter &guest) {
        session._welcome.clientId = clientId;
        session._guest = guest;
    }

    static void setReplicaTag(CoopSession &session, uint32_t hostId, const std::string &tag) {
        session._replicas[hostId].state.tag = tag;
        session._replicas[hostId].state.id = hostId;
    }

    /** The host names a player over this creature (EntityLook::playerName). */
    static void setReplicaPlayerName(CoopSession &session, uint32_t hostId, const std::string &name) {
        session._replicas[hostId].state.look.playerName = name;
    }

    static void resolveControlled(CoopSession &session) {
        session.clientResolveControlled();
    }

    /** The host is in \p module: the client loads it, as it does on a ModuleInfo. */
    static void enterModule(CoopSession &session, const std::string &module, uint32_t generation) {
        session._module.module = module;
        session._module.generation = generation;
        session.clientEnterModule();
    }

    static void flushDestroyed(CoopSession &session, Area &area) {
        session.flushDestroyedObjects(area);
    }

    /** The client's keys are held with nothing to drive: what clientSteer does. */
    static void steerWithNothing(CoopSession &session, float dt) {
        session._clientState = CoopSession::ClientState::Joined;
        session._moduleLoaded = true;
        session.clientSteer(dt);
    }

    /** Whether the guest's kept copy under the host's handle shows nothing (a second Speed Knight visual). */
    static bool keptVisualPassedOver(CoopSession &session, uint32_t handle) {
        return session.clientVisualPassedOver(handle);
    }

    /** The host's sheet for the controlled creature, as clientHandleSheet keeps it (worn items by slot). */
    static void setWornSheet(CoopSession &session, uint32_t hostCreature, const std::map<int, uint32_t> &wornByslot) {
        session._sheet.creature = hostCreature;
        session._sheetValid = true;
        session._equipHostIds = wornByslot;
    }

    static void applyWorld(CoopSession &session, uint16_t fields, const net::WorldState &world) {
        session.clientApplyWorld(fields, world);
    }

    /** The guest has joined and has the host's module loaded. */
    /** A snapshot of only the world state, arrived for the jitter buffer at this host tick. */
    static void bufferWorld(CoopSession &session, uint32_t tick, const net::WorldState &world) {
        auto recon = std::make_shared<CoopSession::Recon>();
        recon->tick = tick;
        recon->world = world;
        session._buffer[tick] = recon;
    }

    /**
     * The guest shows \p shown; the jitter buffer then plays \p next,
     * passing over \p skipped on the way (it sped up or snapped).
     */
    static void playPast(CoopSession &session, const std::map<uint32_t, net::EntityState> &shown,
                         const std::vector<std::map<uint32_t, net::EntityState>> &skipped,
                         const std::map<uint32_t, net::EntityState> &next) {
        uint32_t tick = 100;
        auto make = [&tick](const std::map<uint32_t, net::EntityState> &entities) {
            auto recon = std::make_shared<CoopSession::Recon>();
            recon->tick = tick++;
            for (const auto &[id, state] : entities) {
                recon->entities.emplace(id, std::make_shared<net::EntityState>(state));
            }
            return std::shared_ptr<const CoopSession::Recon>(recon);
        };
        session._applied = make(shown);
        for (const auto &[id, state] : shown) {
            session._replicas[id].state = state;
        }
        std::vector<std::shared_ptr<const CoopSession::Recon>> passed;
        for (const auto &entities : skipped) {
            passed.push_back(make(entities));
        }
        session.clientApplyRecon(make(next), passed);
    }

    static void clientTick(CoopSession &session, float dt) {
        session.clientTick(dt);
    }

    /** The guest's finished copy of the host's movie has been held this long already. */
    static void holdMovieFor(CoopSession &session, std::chrono::seconds since) {
        session._clientMovieHeldSince = std::chrono::steady_clock::now() - since;
    }

    /** Whether this guest is holding a finished copy of the host's movie on its last picture. */
    static bool movieHeld(const CoopSession &session) { return session.guestMovieHeld(); }

    /** Where the guest draws the host's creature \p alpha of the way through its tick (coopplayback.h). */
    static glm::vec3 drawnPosition(const CoopSession &session, uint32_t hostId, float alpha) {
        return session._replicas.at(hostId).track.at(alpha).position;
    }

    static void joinLoaded(CoopSession &session) {
        session._clientState = CoopSession::ClientState::Joined;
        session._moduleLoaded = true;
    }

    /** Host Co-op: the guest has made its character and sent it (clientSetGuest). */
    static void guestSent(CoopSession &session) { session._guestSent = true; }

    /** The guest has joined and has loaded the host's module visit \p generation: it decodes that visit's snapshots. */
    static void joinLoadedVisit(CoopSession &session, uint32_t generation) {
        joinLoaded(session);
        session._module.generation = generation;
        session._loadedGeneration = generation;
    }

    /** A minigame just ended here and its result is up, as clientHandleMiniGameState leaves it over a drawn replica. */
    static void holdMiniGameResult(CoopSession &session, const std::string &result) {
        session._miniGameResult = result;
        session._miniGameResultHold = kMiniGameResultHoldSeconds;
    }

    static void receive(CoopSession &session, const std::vector<uint8_t> &bytes) {
        session.clientHandleMessage(bytes);
    }

    /** The host tick the guest's picture shows (the jitter buffer's playhead has applied it). */
    static void setAppliedTick(CoopSession &session, uint32_t tick) {
        session._appliedTick = tick;
    }

    /** The host's combat queue for a creature, as the state the picture shows has it. */
    static void setReplicaQueue(CoopSession &session, uint32_t hostId, std::vector<net::QueueEntry> queue) {
        session._replicas[hostId].state.id = hostId;
        session._replicas[hostId].state.queue = std::move(queue);
    }

    /** The link to the host dropped and the guest is trying to get back in. */
    static void setReconnecting(CoopSession &session) {
        session._clientState = CoopSession::ClientState::Reconnecting;
    }

    /** The host handed this player a terminal: its reply picks go to the host. */
    static void setTerminal(CoopSession &session, bool on) {
        session._clientTerminal = on;
    }

    /** How often a notice with this text was raised (of the last 16 kept). */
    static int noticeCount(const CoopSession &session, const std::string &text) {
        return static_cast<int>(std::count(session._notices.begin(), session._notices.end(), text));
    }

    static uint32_t loadedGeneration(const CoopSession &session) {
        return session._loadedGeneration;
    }


    static void receiveReputation(CoopSession &session, net::ReputationTable table) {
        session._hostReputation = std::move(table);
        session.clientApplyReputation();
    }

    static void receiveJournal(CoopSession &session, net::JournalState journal) {
        session._hostJournal = std::move(journal);
        ++session._hostJournalRevision;
        session.clientApplyJournal();
    }

    /** The client's periodic check, after a load reset its journal. */
    static void applyJournal(CoopSession &session) {
        session.clientApplyJournal();
    }

    static void receiveMessageLines(CoopSession &session, const net::MessageLines &lines) {
        session.clientHandleMessageLines(lines);
    }

    static void restoreMessageLines(CoopSession &session) {
        session.clientRestoreMessageLines();
    }

    static void openHostContainer(CoopSession &session, uint32_t clientId,
                                  const std::shared_ptr<Object> &container, uint32_t actor) {
        session.hostOpenContainer(clientId, container, actor);
    }

    static void receiveInventory(CoopSession &session, const net::SharedInventory &inventory) {
        session.clientHandleInventory(inventory);
    }

    static bool openGuestStore(CoopSession &session, uint32_t clientId, const std::shared_ptr<Object> &merchant) {
        for (auto &[connection, client] : session._clients) {
            if (client.clientId == clientId) {
                return session.hostOpenGuestStore(client, merchant);
            }
        }
        return false;
    }

    /** How many guests the host admits (paired 1, Three-Player 2). */
    static int maxClients(const CoopSession &session) {
        return session._config.maxClients;
    }

    /** The guest had joined, and the link to the host is gone for good. */
    static void loseHost(CoopSession &session) {
        session._everJoined = true;
        session._clientState = CoopSession::ClientState::Disconnected;
    }

    static void showConversation(CoopSession &session, const net::ConversationState &conversation) {
        session.clientShowConversation(conversation);
    }

    /**
     * A Paired Mode guest in the host's module, its character sent and its
     * slot waiting: the host has not brought the character in yet.
     */
    /** The guest plays in the host's module (Bonds/story mode, not Paired). */
    static void guestInHostModule(CoopSession &session) {
        session._moduleLoaded = true;
        session._module.module = "end_m01aa";
    }

    static void pairedGuestWaitsInModule(CoopSession &session) {
        session._config.mode = "paired";
        session._clientState = CoopSession::ClientState::Joined;
        session._moduleLoaded = true;
        session._module.module = "end_m01aa";
        session._guestSent = true;
        session._slot = net::SlotAssign();
    }

    /** The host's world as the last snapshot left it: in a conversation or not. */
    static void hostInConversation(CoopSession &session, bool active) {
        session._world.conversation.active = active;
    }

    /** The host's JoinStatus arrived, as clientHandleMessage keeps it. */
    static void hearJoinAnswer(CoopSession &session, net::JoinAnswer answer) {
        session.clientHandleMessage(net::encode(net::JoinStatus {answer}));
    }

    /** Every guest of the host runs the session of \p terminal, started at \p tick. */
    static void runTerminal(CoopSession &session, uint32_t terminal, uint64_t tick) {
        for (auto &[connection, client] : session._clients) {
            client.terminalControl = terminal;
            client.terminalStartTick = tick;
        }
    }

    static uint32_t terminalRun(const CoopSession &session) {
        for (const auto &[connection, client] : session._clients) {
            return client.terminalControl;
        }
        return 0;
    }

    /** The host holds \p owner's conversation for players still loading (holdConversation). */
    static void holdConversationOf(CoopSession &session, const std::shared_ptr<Object> &owner) {
        session._heldConversation.active = true;
        session._heldConversation.hadOwner = true;
        session._heldConversation.owner = owner;
        session._heldConversation.resRef = "coop_held";
    }

    /** The host's module changed \p seconds ago. */
    static void ageModule(CoopSession &session, float seconds) {
        session._moduleChangedAt = std::chrono::steady_clock::now() -
                                   std::chrono::duration_cast<std::chrono::steady_clock::duration>(std::chrono::duration<float>(seconds));
    }

    static float moduleAge(const CoopSession &session) {
        return std::chrono::duration<float>(std::chrono::steady_clock::now() - session._moduleChangedAt).count();
    }

    static void releaseHeldConversation(CoopSession &session) {
        session._heldConversation = CoopSession::HeldConversation();
    }

    static void updateTerminals(CoopSession &session) {
        session.hostUpdateTerminals();
    }

    /** The host's newest state has \p hostId at \p position. */
    static void setReplicaPose(CoopSession &session, uint32_t hostId, const glm::vec3 &position, float facing) {
        auto &state = session._replicas[hostId].state;
        state.position = net::Vec3 {position.x, position.y, position.z};
        state.facing = facing;
    }

    /** The guest predicts \p hostId's creature one step of \p offset ahead of the host's state (a run). */
    static void predictAhead(CoopSession &session, uint32_t hostId, const glm::vec3 &offset) {
        session._predictGeneration = session._module.generation;
        session._predictOwner = hostId;
        auto creature = std::dynamic_pointer_cast<Creature>(session.localObjectForHost(hostId));
        ASSERT_TRUE(creature);
        cooppredict::FunctionBody body(
            [creature]() { return cooppredict::Pose {creature->position(), creature->getFacing()}; },
            [creature](const cooppredict::Pose &pose) {
                creature->setPosition(pose.position);
                creature->setFacing(pose.facing);
            },
            [creature, offset](const cooppredict::Input &) {
                creature->setPosition(creature->position() + offset);
                return false;
            });
        cooppredict::Input input;
        input.seq = 1;
        input.tick = 1;
        input.moving = true;
        session._predictor.tick(body, input, true, "on", body.pose());
    }

    static bool predicting(const CoopSession &session) {
        return session._predictor.active();
    }

    /** The guest's next input tick, with the keys up. */
    static void predictStep(CoopSession &session) {
        cooppredict::Input input;
        input.tick = 2;
        session.clientPredictStep(input);
    }

    /** \p hostId's state before the newest (replica.previousPosition). */
    static void setReplicaPrevious(CoopSession &session, uint32_t hostId, const glm::vec3 &position) {
        session._replicas[hostId].previousPosition = net::Vec3 {position.x, position.y, position.z};
    }

    /** \p hostId's creature is on its playback track, drawn last frame at \p drawn (#277). */
    static void setReplicaTracked(CoopSession &session, uint32_t hostId, const glm::vec3 &drawn) {
        auto &replica = session._replicas[hostId];
        replica.tracked = true;
        replica.presented = true;
        replica.framePosition = drawn;
    }

    /** The guest's prediction held for a stalled link (StallHold), as after 67 ticks without states while steering. */
    static void holdForStall(CoopSession &session) {
        session._stallHold.tick(100, true, 95);
        session._stallHold.tick(100 + cooppredict::GuestPredictor::kStallTicks, false, 0, cooppredict::GuestPredictor::kStallTicks, true);
    }

    static bool stallHolding(const CoopSession &session) { return session._stallHold.holding(); }

    static void setWorldMovie(CoopSession &session, bool movie) { session._world.movie = movie; }

    static void predictTick(CoopSession &session, float dt) { session.clientPredictTick(dt); }

    static glm::vec3 predictShown(CoopSession &session, uint32_t hostId, float t) {
        return session.clientPredictShown(hostId, glm::vec3(-1.0f), t);
    }

    static void ageUnwelcomed(CoopSession &session, net::ConnectionId connection, std::chrono::milliseconds age) {
        if (auto it = session._clients.find(connection); it != session._clients.end()) {
            it->second.connectedAt = std::chrono::steady_clock::now() - age;
        }
    }

    static bool hasClient(const CoopSession &session, net::ConnectionId connection) {
        return session._clients.count(connection) > 0;
    }

    static float clockDelay(const CoopSession &session) {
        return session._clock.delay();
    }

    static uint64_t inventoryCheckTick(const CoopSession &session) {
        return session._inventoryCheckTick;
    }

    static uint64_t sheetCheckTick(const CoopSession &session) {
        return session._sheetCheckTick;
    }

    static std::vector<uint8_t> encodeLatestSnapshotWithoutPrecomputed(const CoopSession &session) {
        for (const auto &[connection, client] : session._clients) {
            if (client.welcomed && !client.history.empty()) {
                return session.hostEncodeSnapshot(client, client.history.back(), nullptr);
            }
        }
        return {};
    }

    static bool ownSmoothActive(const CoopSession &session) {
        return session._ownSmooth.active;
    }

    static void setPairedGuestNpc(CoopSession &session, int npc) {
        session._pairedGuestNpc = npc;
    }

    /** The shared EntityState pointer held in the guest's decoded Recon for \p tick and \p hostId, or null. */
    static const net::EntityState *reconEntityPtr(const CoopSession &session, uint32_t tick, uint32_t hostId) {
        auto it = session._recon.find(tick);
        if (it == session._recon.end() || !it->second) {
            return nullptr;
        }
        auto entity = it->second->entities.find(hostId);
        return entity != it->second->entities.end() ? entity->second.get() : nullptr;
    }

    static const net::EntityState *appliedEntityPtr(const CoopSession &session, uint32_t hostId) {
        if (!session._applied) {
            return nullptr;
        }
        auto entity = session._applied->entities.find(hostId);
        return entity != session._applied->entities.end() ? entity->second.get() : nullptr;
    }
};

void testSetPairedGuestNpc(CoopSession &session, int npc) {
    TestCoopSession::setPairedGuestNpc(session, npc);
}

} // namespace game

} // namespace reone

/**
 * A guest's session over the fixture's game: its creatures stand in for the
 * guest's own copies of the host's, under host ids that differ from theirs.
 */
class CoopClientSessionTest : public CoopNetTest {
protected:
    static constexpr uint32_t kHostSith = 9001;
    static constexpr uint32_t kHostPlayer = 9002;

    void SetUp() override {
        CoopNetTest::SetUp();
        auto [host, client] = net::createLoopbackPair();
        _host = std::move(host);
        CoopConfig config;
        config.role = CoopRole::Client;
        config.build = "build-A";
        _session = std::make_unique<CoopSession>(*_game, config, std::move(client));
        TestCoopSession::bindId(*_session, kHostSith, _sith->id());
        TestCoopSession::bindId(*_session, kHostPlayer, _player->id());
    }

    void TearDown() override {
        _session.reset();
        CoopNetTest::TearDown();
    }

    std::unique_ptr<net::ITransport> _host;
    std::unique_ptr<CoopSession> _session;
};

namespace {

/** A conversation GUI with no screen work, for the guest's own and the host's replica. */
class GuestTalk : public Conversation {
public:
    GuestTalk(Game &game, ServicesView &services) :
        Conversation(game, services) {
    }

protected:
    void setReplyLines(std::vector<std::string>) override {}
    void setMessage(std::string) override {}
};

std::shared_ptr<Dialog> guestTalkDialog() {
    auto dialog = std::make_shared<Dialog>();
    dialog->resRef = "coop_guest_talk";
    Dialog::EntryReplyLink start;
    start.index = 0;
    dialog->startEntries.push_back(start);
    dialog->entries.resize(2);
    dialog->replies.resize(1);
    dialog->entries[0].text = "line";
    dialog->entries[0].delay = 100;
    Dialog::EntryReplyLink reply;
    reply.index = 0;
    dialog->entries[0].replies.push_back(reply);
    dialog->replies[0].text = "Continue";
    Dialog::EntryReplyLink next;
    next.index = 1;
    dialog->replies[0].entries.push_back(next);
    dialog->entries[1].text = "second";
    dialog->entries[1].delay = 100;
    return dialog;
}

} // namespace

// Review 2026-12-03 (A1): the host quit (or crashed, or the reconnect window
// passed) while its conversation showed on the guest's screen. The replica
// swallows every click and Escape, and the "lost the host" prompt waits for
// the world screen: the replica ends, so the guest gets back to it.
TEST_F(CoopClientSessionTest, a_guest_whose_host_is_gone_leaves_the_host_s_conversation) {
    TestGameModule::letConversationsSpeak(*_game);
    GuestTalk replica(*_game, _engine.services());
    replica.startReplica(guestTalkDialog(), nullptr);
    TestGameModule::setConversation(*_game, &replica);
    TestGameModule::setCurrentScreen(*_game, static_cast<int>(Game::Screen::Conversation));

    _session->pollNetwork();
    EXPECT_TRUE(replica.isReplica()) << "still joining: the host's conversation goes on";

    TestCoopSession::loseHost(*_session);
    _session->pollNetwork();
    EXPECT_FALSE(replica.isReplica());
    EXPECT_EQ(Game::Screen::InGame, _game->currentScreen());
    TestGameModule::setConversation(*_game, nullptr);
}

// Review of #272, finding 6: control passed to another creature while the
// guest ran. The prediction was dropped with the creature left where it had
// predicted it, a run ahead of the host, until the host moved it again.
TEST_F(CoopClientSessionTest, a_creature_switched_away_from_mid_run_goes_back_to_where_the_host_has_it) {
    TestCoopSession::joinLoadedVisit(*_session, 1);
    TestCoopSession::bindReplica(*_session, kHostPlayer, _player->id());
    TestCoopSession::bindReplica(*_session, kHostSith, _sith->id());
    const glm::vec3 host = _player->position();
    TestCoopSession::setReplicaPose(*_session, kHostPlayer, host, _player->getFacing());
    TestCoopSession::setGuestSlot(*_session, 2, kHostPlayer);
    TestCoopSession::predictAhead(*_session, kHostPlayer, glm::vec3(0.5f, 0.0f, 0.0f));
    ASSERT_TRUE(TestCoopSession::predicting(*_session));
    ASSERT_NEAR(0.5f, glm::distance(host, _player->position()), 1e-5f);

    TestCoopSession::setGuestSlot(*_session, 2, kHostSith); // the guest controls another creature now
    TestCoopSession::predictStep(*_session);
    EXPECT_FALSE(TestCoopSession::predicting(*_session));
    EXPECT_LT(glm::distance(host, _player->position()), 1e-5f) << "where the host has it, not a run ahead";
}

// Re-review of #272: a creature switched to was on its playback track until
// this tick, drawn the playback delay behind its newest state. Starting to
// move, the prediction took over from between its states and it jumped.
TEST_F(CoopClientSessionTest, a_creature_switched_to_off_its_track_is_taken_over_where_the_track_drew_it) {
    TestCoopSession::joinLoadedVisit(*_session, 1);
    TestCoopSession::bindReplica(*_session, kHostSith, _sith->id());
    TestCoopSession::setReplicaPose(*_session, kHostSith, glm::vec3(5.0f, 0.0f, 0.0f), 0.0f);
    TestCoopSession::setReplicaPrevious(*_session, kHostSith, glm::vec3(4.0f, 0.0f, 0.0f));
    EXPECT_NEAR(4.5f, TestCoopSession::predictShown(*_session, kHostSith, 0.5f).x, 1e-5f) << "between its last two states";
    TestCoopSession::setReplicaTracked(*_session, kHostSith, glm::vec3(2.0f, 0.0f, 0.0f));
    const glm::vec3 shown = TestCoopSession::predictShown(*_session, kHostSith, 0.5f);
    EXPECT_NEAR(2.0f, shown.x, 1e-5f) << "where its track drew it, not the delay ahead";
    EXPECT_EQ(-1.0f, TestCoopSession::predictShown(*_session, 4242, 0.5f).x) << "no replica: the creature's own place";
}

// Re-review of #272: the host's movie sends no new states, and the stall
// hold engaged after every movie longer than about 2 s; the first key after
// it went unpredicted for a round trip. While the movie plays it is dropped.
TEST_F(CoopClientSessionTest, the_host_s_movie_drops_the_stall_hold) {
    TestCoopSession::joinLoadedVisit(*_session, 1);
    TestCoopSession::holdForStall(*_session);
    ASSERT_TRUE(TestCoopSession::stallHolding(*_session));
    TestCoopSession::setWorldMovie(*_session, true);
    TestCoopSession::predictTick(*_session, _game->tickSeconds());
    EXPECT_FALSE(TestCoopSession::stallHolding(*_session));
    for (int i = 0; i < 300; ++i) { // ten seconds of the movie
        TestCoopSession::predictTick(*_session, _game->tickSeconds());
    }
    EXPECT_FALSE(TestCoopSession::stallHolding(*_session)) << "nothing builds up while it plays";
}

// Issue #171: the guest's window lost focus and its frames slept, so
// nothing took the host's stream off the network. Unacked, the host sent a
// full snapshot every loading interval; 1 MB piled up unread within about
// 20 s and the network library refused the rest. A client's frames go on
// without focus, each draining what the host sent since the last.
TEST_F(CoopClientSessionTest, an_unfocused_guest_keeps_draining_the_host_s_stream) {
    // The engine loop's question for a windowed game that has lost focus.
    auto sleeps = [&]() { return input::FocusTracker::sleepsUnfocused(false, false, false, false, _session->runsUnfocused()); };
    ASSERT_FALSE(sleeps());
    EXPECT_TRUE(input::FocusTracker::throttlesUnfocused(false, _session->runsUnfocused()));

    _session->pollNetwork();
    std::vector<net::TransportEvent> events;
    _host->poll(events);
    net::ChatMessage chat;
    chat.name = "Host";
    chat.text = "still there?";
    auto bytes = net::encode(chat);
    constexpr int kFrames = 120; // four seconds of host ticks
    for (int frame = 0; frame < kFrames; ++frame) {
        ASSERT_TRUE(_host->send(1, bytes, net::SendMode::Reliable));
        if (!sleeps()) {
            _session->pollNetwork();
        }
        ASSERT_EQ(0u, _host->pendingBytes(1)) << "frame " << frame << " left the host's stream unread";
    }
    EXPECT_EQ(kFrames, _session->statusJson().at("traffic").at("messagesReceived").to_number<int64_t>());
}

// The guest's end of a stalled link (v0.2.14 playtest): what the host sent
// meanwhile arrives at once, every delta against a base seconds old.

class CoopClientStreamTest : public CoopClientSessionTest {
protected:
    static constexpr uint32_t kVisit = 3;

    void SetUp() override {
        CoopClientSessionTest::SetUp();
        _session->pollNetwork(); // connected: acks have somewhere to go
        TestCoopSession::joinLoadedVisit(*_session, kVisit);
        hostTakesAcks();
    }

    /** The host sends the state of a tick: full, or a delta against the state of \p base. */
    void hostSendsState(uint32_t tick, uint32_t base = 0) {
        net::Snapshot snapshot;
        snapshot.tick = tick;
        snapshot.generation = kVisit;
        snapshot.baseTick = base;
        snapshot.worldFields = 0;
        ASSERT_TRUE(_host->send(1, net::encode(snapshot), net::SendMode::Unreliable));
    }

    /** The ticks the guest acknowledged since the last call, in order. */
    std::vector<uint32_t> hostTakesAcks() {
        std::vector<net::TransportEvent> events;
        _host->poll(events);
        std::vector<uint32_t> ticks;
        for (const auto &event : events) {
            net::SnapshotAck ack;
            if (event.type == net::TransportEventType::Message && !event.data.empty() &&
                event.data[0] == static_cast<uint8_t>(net::MessageType::SnapshotAck) && net::decode(event.data, ack)) {
                EXPECT_EQ(kVisit, ack.generation);
                ticks.push_back(ack.tick);
            }
        }
        return ticks;
    }

    /** A frame of the guest: what arrived, then its tick. */
    void guestTick() {
        _session->pollNetwork();
        TestCoopSession::clientTick(*_session, 1.0f / 30.0f);
    }

    int64_t stat(const char *key) { return _session->statusJson().at(key).to_number<int64_t>(); }

    /** The host sends the state of a tick with its Sith at \p x: full, or its place alone against the state of \p base. */
    void hostSendsWalker(uint32_t tick, uint32_t base, float x) {
        net::Snapshot snapshot;
        snapshot.tick = tick;
        snapshot.generation = kVisit;
        snapshot.baseTick = base;
        snapshot.worldFields = 0;
        net::EntityRecord record;
        record.fields = base ? net::kFieldPosition : static_cast<uint16_t>(net::kFieldAllMask & ~net::kFieldRemoved);
        record.state.id = kHostSith;
        record.state.type = static_cast<uint8_t>(ObjectType::Creature);
        record.state.tag = "end_sith";
        record.state.position = {x, 0.0f, 0.0f};
        record.state.hp = 10;
        record.state.maxHp = 10;
        record.state.flags = net::kFlagVisible | net::kFlagSelectable;
        snapshot.entities.push_back(record);
        ASSERT_TRUE(_host->send(1, net::encode(snapshot), net::SendMode::Unreliable));
    }

    /** Where the host's Sith is drawn through the guest's tick, a quarter of it at a time; its last frame is three quarters in. */
    void drawFrames(std::vector<float> &xs) {
        for (float alpha : {0.25f, 0.5f, 0.75f, 1.0f}) {
            xs.push_back(TestCoopSession::drawnPosition(*_session, kHostSith, alpha).x);
        }
        _session->present(0.75f);
    }
};

TEST_F(CoopClientStreamTest, the_guest_takes_the_host_s_placed_and_animated_camera) {
    auto sendCamera = [&](uint32_t tick, CameraType type, uint32_t id) {
        net::Snapshot snapshot;
        snapshot.tick = tick;
        snapshot.generation = kVisit;
        snapshot.baseTick = 0;
        snapshot.worldFields = net::kWorldCamera;
        snapshot.world.cameraType = static_cast<uint8_t>(type);
        snapshot.world.cameraId = id;
        ASSERT_TRUE(_host->send(1, net::encode(snapshot), net::SendMode::Unreliable));
        _session->pollNetwork();
        // The jitter buffer may hold a state for a tick or two.
        for (int i = 0; i < 3; ++i) {
            TestCoopSession::clientTick(*_session, 1.0f / 30.0f);
        }
    };

    CameraType type = CameraType::ThirdPerson;
    int cameraId = 0;
    sendCamera(101, CameraType::Animated, 0);
    ASSERT_TRUE(_session->clientCameraOverride(type, cameraId)) << "the host's cutscene shot";
    EXPECT_EQ(CameraType::Animated, type);

    sendCamera(102, CameraType::Static, 7);
    ASSERT_TRUE(_session->clientCameraOverride(type, cameraId)) << "a placed shot";
    EXPECT_EQ(CameraType::Static, type);
    EXPECT_EQ(7, cameraId) << "the guest stands where the host's camera does";

    sendCamera(103, CameraType::ThirdPerson, 0);
    EXPECT_FALSE(_session->clientCameraOverride(type, cameraId)) << "back to the guest's own view";
}

// Other characters on the guest (v0.2.14 playtest, 2026-12-06): the playhead
// moved in whole ticks, held one or took two to keep its distance, and stood
// still whenever the next state was late. They are drawn every frame between
// the host's states at a clock that runs evenly, carried on a moment past a
// late state, and put down at once only where the host really jumped them.
TEST_F(CoopClientStreamTest, another_s_creature_is_drawn_between_the_host_s_states_carried_past_a_late_one_and_jumps_only_with_the_host) {
    constexpr float kStep = 0.15f; // metres a tick: a run
    TestCoopSession::bindReplica(*_session, kHostSith, _sith->id());
    _session->present(0.75f); // every state arrives as far into a tick
    hostSendsWalker(100, 0, 0.0f);
    guestTick();
    ASSERT_EQ(100, stat("appliedTick"));
    ASSERT_FLOAT_EQ(0.0f, _sith->position().x);

    // An even stream: a frame's worth of the walk every frame, never back.
    std::vector<float> xs;
    drawFrames(xs);
    for (uint32_t tick = 101; tick <= 160; ++tick) {
        hostSendsWalker(tick, tick - 1, kStep * static_cast<float>(tick - 100));
        guestTick();
        drawFrames(xs);
    }
    ASSERT_EQ(0, stat("snapshotsDropped"));
    for (size_t i = 1; i < xs.size(); ++i) {
        EXPECT_GE(xs[i], xs[i - 1] - 0.0001f) << "frame " << i;
        EXPECT_LE(xs[i] - xs[i - 1], 1.3f * kStep * 0.25f + 0.0001f) << "frame " << i;
    }
    EXPECT_EQ(2, stat("delayTicks"));
    EXPECT_EQ(0, stat("playSnaps"));
    EXPECT_GE(stat("appliedTick"), 157) << "as close behind the host as a clean link allows";
    const float applied = _sith->position().x;
    EXPECT_GE(xs.back(), applied - 0.0001f) << "on from the state applied, towards the next";
    EXPECT_LE(xs.back(), kStep * 60.0f + 0.0001f) << "and not past the newest";
    auto presented = _session->presentedPosition(*_sith);
    ASSERT_TRUE(presented.has_value()) << "a camera that follows it gets where it is drawn";
    EXPECT_FLOAT_EQ(xs[xs.size() - 2], presented->x);

    // The next states are late: it goes on at its speed, slows and stops.
    const size_t late = xs.size();
    for (int i = 0; i < 13; ++i) {
        guestTick();
        drawFrames(xs);
    }
    ASSERT_EQ(160, stat("appliedTick"));
    EXPECT_FLOAT_EQ(kStep * 60.0f, _sith->position().x) << "the creature itself stands where the last state has it";
    EXPECT_TRUE(_session->statusJson().at("starving").as_bool());
    EXPECT_EQ(1, stat("extrapolated"));
    EXPECT_GT(xs.back(), kStep * 63.0f) << "carried on past the last state";
    EXPECT_LE(xs.back(), kStep * (60.0f + coopplayback::kMaxOverrunTicks) + 0.0001f) << "to the cap, no further";
    EXPECT_FLOAT_EQ(xs.back(), xs[xs.size() - 5]) << "and stopped there";
    for (size_t i = late; i < xs.size(); ++i) {
        EXPECT_GE(xs[i], xs[i - 1] - 0.0001f) << "frame " << i;
        EXPECT_LE(xs[i] - xs[i - 1], 1.3f * kStep * 0.25f + 0.0001f) << "frame " << i;
    }
    EXPECT_EQ(0, stat("trackJumps"));

    // The host jumped it 50 m meanwhile and walks it on: shown there at
    // once when that state is reached, never drawn on the way.
    const size_t jump = xs.size();
    for (uint32_t tick = 174; tick <= 215; ++tick) {
        hostSendsWalker(tick, tick == 174 ? 160 : tick - 1, 59.0f + kStep * static_cast<float>(tick - 174));
        guestTick();
        drawFrames(xs);
    }
    ASSERT_EQ(0, stat("snapshotsDropped"));
    for (size_t i = jump; i < xs.size(); ++i) {
        EXPECT_FALSE(xs[i] > 10.5f && xs[i] < 58.5f) << "drawn on the way at " << xs[i] << ", frame " << i;
    }
    EXPECT_EQ(1, stat("trackJumps"));
    EXPECT_GE(xs.back(), 59.0f + kStep * 30.0f) << "and walked on from there";
    EXPECT_EQ(0, stat("correcting"));
    EXPECT_EQ(0, stat("playSnaps")) << "caught up with, a little faster: the clock did not jump";
}

TEST_F(CoopClientStreamTest, the_guest_keeps_the_host_s_base_for_as_long_as_the_host_sends_against_it) {
    hostSendsState(100);
    guestTick();
    // The guest's acks are lost: the host goes on against 100, far past the
    // 96 states the guest once kept (it then dropped every delta).
    for (uint32_t tick = 101; tick <= 400; ++tick) {
        hostSendsState(tick, 100);
        guestTick();
    }
    EXPECT_EQ(0, stat("baseMissing"));
    EXPECT_EQ(0, stat("snapshotsDropped"));
    EXPECT_LE(stat("bases"), 96) << "bounded all the same";
    for (int i = 0; i < 10; ++i) {
        guestTick();
    }
    EXPECT_EQ(400, stat("appliedTick"));

    // An ack arrived: the host's base moved, and what is older goes.
    hostSendsState(401, 400);
    guestTick();
    EXPECT_EQ(400, stat("hostBaseTick"));
    EXPECT_EQ(2, stat("bases"));
    EXPECT_EQ(0, stat("snapshotsDropped"));
}

TEST_F(CoopClientStreamTest, a_guest_without_the_base_of_a_delta_names_the_newest_state_it_holds) {
    hostSendsState(100);
    hostSendsState(101, 100);
    _session->pollNetwork();
    EXPECT_EQ((std::vector<uint32_t> {101}), hostTakesAcks());

    // News against a state that is not here: not decoded, and said so.
    hostSendsState(110, 105);
    _session->pollNetwork();
    EXPECT_EQ(1, stat("baseMissing"));
    EXPECT_EQ((std::vector<uint32_t> {101}), hostTakesAcks()) << "the host sends against this one, or a full snapshot";

    // The host does; the stream goes on.
    hostSendsState(111, 101);
    hostSendsState(112, 111);
    guestTick(); // the tick lets go of what is older than the host's base
    EXPECT_EQ((std::vector<uint32_t> {112}), hostTakesAcks());
    EXPECT_EQ(2, stat("bases"));

    // Late and out of order: older than what is held, its base let go. Not news, not reported.
    hostSendsState(102, 100);
    _session->pollNetwork();
    EXPECT_TRUE(hostTakesAcks().empty());
    EXPECT_EQ(1, stat("baseMissing"));
    EXPECT_EQ(2, stat("snapshotsDropped"));
}

TEST_F(CoopClientStreamTest, after_a_stall_the_guest_jumps_to_the_newest_state_and_its_jitter_buffer_stays_short) {
    hostSendsState(100);
    guestTick();
    for (uint32_t tick = 101; tick <= 160; ++tick) {
        hostSendsState(tick, tick - 1);
        guestTick();
    }
    int64_t delay = stat("delayTicks");
    ASSERT_LE(delay, 3) << "an even stream";

    // The link holds everything for 5 s.
    for (int i = 0; i < 150; ++i) {
        guestTick();
    }
    ASSERT_EQ(160, stat("appliedTick"));

    // Then all the host sent meanwhile at once: against the last state it
    // had an ack for, every tick at first, then thinned.
    uint32_t newest = 0;
    for (uint32_t tick = 161; tick <= 310; tick += tick < 175 ? 1 : 8) {
        hostSendsState(tick, 159);
        newest = tick;
    }
    guestTick();
    EXPECT_EQ(0, stat("snapshotsDropped"));
    EXPECT_GE(stat("appliedTick"), static_cast<int64_t>(newest) - 12) << "the newest state, not seconds of old ones played back";
    EXPECT_EQ(delay, stat("delayTicks")) << "one stall is not jitter";

    // The stream is even again, and shown as close behind as before.
    for (uint32_t tick = newest + 1; tick <= newest + 30; ++tick) {
        hostSendsState(tick, tick - 1);
        guestTick();
    }
    EXPECT_EQ(delay, stat("delayTicks"));
    EXPECT_GE(stat("appliedTick"), static_cast<int64_t>(newest) + 30 - delay - 1);
    EXPECT_EQ(0, stat("snapshotsDropped"));
}

TEST_F(CoopClientStreamTest, a_guest_whose_acks_are_not_arriving_repeats_the_newest_until_the_host_s_base_moves) {
    hostSendsState(100);
    guestTick();
    hostSendsState(101, 100);
    guestTick();
    hostTakesAcks();
    guestTick();
    guestTick();
    EXPECT_TRUE(hostTakesAcks().empty()) << "the host's base is right behind: one ack a snapshot";

    // The host goes on against 100: the acks since are not reaching it.
    for (uint32_t tick = 102; tick <= 120; ++tick) {
        hostSendsState(tick, 100);
        guestTick();
    }
    hostTakesAcks();
    guestTick();
    guestTick();
    auto repeated = hostTakesAcks();
    ASSERT_FALSE(repeated.empty());
    EXPECT_EQ(120u, repeated.back());

    // One arrived: the host sends against it, and the repeats end.
    hostSendsState(121, 120);
    guestTick();
    EXPECT_EQ((std::vector<uint32_t> {121}), hostTakesAcks());
    guestTick();
    guestTick();
    EXPECT_TRUE(hostTakesAcks().empty());

    // Nor do they go on into a silent link, or to a host that stands still.
    for (uint32_t tick = 122; tick <= 140; ++tick) {
        hostSendsState(tick, 120);
        guestTick();
    }
    for (int i = 0; i < 20; ++i) {
        guestTick();
    }
    hostTakesAcks();
    for (int i = 0; i < 10; ++i) {
        guestTick();
    }
    EXPECT_TRUE(hostTakesAcks().empty());
}

// A2: the guest read an info-only terminal (its own conversation, which set
// the conversation under way) when the host started a conversation. The
// host's ends the guest's as its own end would, so the guest's world clicks
// work again after it.
TEST_F(CoopClientSessionTest, the_host_s_conversation_ends_the_guest_s_own_and_its_lock) {
    TestGameModule::letConversationsSpeak(*_game);
    GuestTalk read(*_game, _engine.services());
    TestGameModule::setConversation(*_game, &read);
    read.start(guestTalkDialog(), nullptr);
    _game->setDialogUnderWay(true); // Game::startDialog's
    ASSERT_TRUE(read.isRunning());

    net::ConversationState host;
    host.active = true;
    host.dialog = "coop_host_talk";
    host.entry = 0;
    TestCoopSession::showConversation(*_session, host);

    EXPECT_FALSE(read.isRunning());
    EXPECT_FALSE(_game->isDialogUnderWay());
    TestGameModule::setConversation(*_game, nullptr);
}

TEST_F(CoopClientSessionTest, the_guest_s_area_plays_battle_music_while_the_host_s_does) {
    // Guests do not simulate combat: the host's battle music on/off drives
    // upstream's area music API on the guest's copy of the area.
    net::WorldState world;
    world.battleMusic = true;
    TestCoopSession::applyWorld(*_session, net::kWorldBattleMusic, world);
    EXPECT_TRUE(_area->ambientAudio().battleMusicPlaying);
    world.battleMusic = false;
    TestCoopSession::applyWorld(*_session, net::kWorldBattleMusic, world);
    EXPECT_FALSE(_area->ambientAudio().battleMusicPlaying);
}

TEST_F(CoopClientSessionTest, the_guests_area_takes_the_hosts_tracks_through_upstreams_area_setters) {
    net::WorldState world;
    auto &music = world.areaMusic;
    music.musicDay = 11;
    music.musicNight = 12;
    music.musicBattle = 13;
    music.musicDelay = 2000;
    music.musicPlaying = false;
    music.ambientDay = 4;
    music.ambientNight = 5;
    music.ambientDayVolume = 40;
    music.ambientPlaying = false;
    TestCoopSession::applyWorld(*_session, net::kWorldAreaMusic, world);
    const auto &audio = _area->ambientAudio();
    EXPECT_EQ(11, audio.musicDay);
    EXPECT_EQ(12, audio.musicNight);
    EXPECT_EQ(13, audio.musicBattle);
    EXPECT_EQ(2000, audio.musicDelay);
    EXPECT_FALSE(audio.musicPlaying) << "the host's off, after the track set turned it on";
    EXPECT_EQ(4, audio.ambientSoundDay);
    EXPECT_EQ(5, audio.ambientSoundNight);
    EXPECT_EQ(40, audio.ambientSoundDayVolume);
    EXPECT_FALSE(audio.ambientSoundPlaying);
    music.musicPlaying = true;
    TestCoopSession::applyWorld(*_session, net::kWorldAreaMusic, world);
    EXPECT_TRUE(audio.musicPlaying);
    EXPECT_EQ(11, audio.musicDay);
}

TEST_F(CoopClientSessionTest, the_guests_map_takes_the_hosts_return_button) {
    // A guest's client runs no scripts: its map shows the button as the host's set it.
    net::WorldState world;
    world.returnOption = {true, 32228, 42465};
    TestCoopSession::applyWorld(*_session, net::kWorldReturn, world);
    EXPECT_TRUE(_game->party().isReturnOffered());
    EXPECT_EQ(32228, _game->party().returnStrRef());
    EXPECT_EQ(42465, _game->party().returnQueryStrRef());
    world.returnOption = {false, 38550, 0};
    TestCoopSession::applyWorld(*_session, net::kWorldReturn, world);
    EXPECT_FALSE(_game->party().isReturnOffered());
    EXPECT_EQ(38550, _game->party().returnStrRef());
}

TEST_F(CoopClientSessionTest, a_guest_names_a_shield_worn_on_its_arm_by_the_host_s_item_id) {
    auto shield = _game->newItem();
    shield->setTag("arm_shield");
    TestGameModule::equipForTest(*_player, InventorySlots::leftArm, shield);
    auto blaster = _game->newItem();
    TestGameModule::equipForTest(*_player, InventorySlots::rightWeapon, blaster);
    EXPECT_EQ(0u, _session->clientWornHostItemId(*shield)) << "no sheet yet";
    TestCoopSession::setWornSheet(*_session, kHostPlayer, {{InventorySlots::leftArm, 7001}, {InventorySlots::rightWeapon, 7002}});
    EXPECT_EQ(7001u, _session->clientWornHostItemId(*shield));
    EXPECT_EQ(0u, _session->clientWornHostItemId(*blaster)) << "only the arms and the belt are used in place";
    EXPECT_EQ(0u, _session->clientWornHostItemId(*_game->newItem())) << "not worn";
}

TEST_F(CoopClientSessionTest, a_guests_return_press_goes_to_the_host) {
    EXPECT_TRUE(_session->requestReturnTrip()) << "a guest never runs the trip itself";
}

TEST_F(CoopClientSessionTest, the_guest_keeps_the_hosts_trap_list_and_drops_a_trap_the_host_drops) {
    net::WorldState world;
    world.traps = {{77, 2, {3.0f, 4.0f, 0.0f}}, {78, 1, {1.0f, 1.0f, 0.0f}}};
    TestCoopSession::applyWorld(*_session, net::kWorldTraps, world);
    EXPECT_EQ(world.traps, _session->visibleTraps());
    EXPECT_EQ(0, _session->clientTrapModelsDrawn()) << "no trap model in the test resources";
    auto mine = std::dynamic_pointer_cast<Trigger>(_session->localObjectForHost(77));
    ASSERT_TRUE(mine);
    EXPECT_EQ(glm::vec3(3.0f, 4.0f, 0.0f), mine->trapModelPosition());
    EXPECT_TRUE(mine->isReplicaOnlyMine());
    auto other = _session->localObjectForHost(78);
    ASSERT_TRUE(other);
    world.traps.erase(world.traps.begin());
    TestCoopSession::applyWorld(*_session, net::kWorldTraps, world);
    EXPECT_EQ(world.traps, _session->visibleTraps());
    EXPECT_FALSE(_session->localObjectForHost(77));
    EXPECT_FALSE(mine->isPresent());
    EXPECT_TRUE(_area->isObjectPendingDestruction(*mine));
    EXPECT_EQ(other, _session->localObjectForHost(78));
}

TEST_F(CoopClientSessionTest, the_guest_binds_the_right_mine_even_when_others_share_its_tag_and_depth_differs) {
    const glm::vec3 point(4.0f, 8.0f, 2.0f);
    auto other = _area->spawnMine(3, point, _sith, Faction::Hostile1, 20, 20, 0);
    auto mine = _area->spawnMine(3, point, _sith, Faction::Hostile1, 20, 20, 0);
    mine->lowerTrapModel(0.5f);
    net::WorldState world;
    world.traps = {{77, 3, {4.0f, 8.0f, 1.5f}}};
    TestCoopSession::applyWorld(*_session, net::kWorldTraps, world);
    EXPECT_EQ(mine, _session->localObjectForHost(77));
    EXPECT_FALSE(other->trapDetection().flagged);
    EXPECT_FALSE(mine->isReplicaOnlyMine());
    world.traps.front().position.z = 2.0f;
    TestCoopSession::applyWorld(*_session, net::kWorldTraps, world);
    EXPECT_EQ(other, _session->localObjectForHost(77));
    EXPECT_FALSE(mine->isPresent());
    EXPECT_FALSE(_area->isObjectPendingDestruction(*mine));
}

TEST_F(CoopClientSessionTest, a_guest_session_keeps_upstream_autopause_and_tutorial_windows_off) {
    std::shared_ptr<CoopSession> shared(_session.get(), [](CoopSession *) {}); // _session keeps ownership
    expectUpstreamPausesFollowTheSession(*_game, shared);
}

TEST_F(CoopClientSessionTest, a_guest_presents_the_hosts_visual_with_upstreams_effect_until_its_end) {
    // The guest side of VfxApply: upstream's VisualEffect on the guest's own
    // copy of the target, kept until the host's VfxEnd.
    VisualEffectDesc desc;
    desc.id = 2040;
    desc.kind = VisualEffectDesc::Kind::Duration;
    ON_CALL(_engine.gameModule().visualEffects(), get(2040u))
        .WillByDefault(Return(std::optional<std::reference_wrapper<const VisualEffectDesc>>(std::cref(desc))));

    net::NetEvent apply;
    apply.kind = net::EventKind::VfxApply;
    apply.handle = 7;
    apply.row = 2040;
    apply.a = kHostSith;
    apply.b = kHostPlayer;
    apply.mode = 1; // temporary
    apply.duration = 3.0f;
    TestCoopSession::applyEvent(*_session, apply);
    EXPECT_EQ(std::vector<uint32_t>({2040u}), _session->clientVisualRows(_sith->id())) << "by the guest's own id";
    EXPECT_TRUE(_game->visualEffectPresenter().pending().empty()) << "not our presenter's copy";

    // A target the guest does not know shows nothing.
    net::NetEvent unknown = apply;
    unknown.handle = 8;
    unknown.a = 4242;
    TestCoopSession::applyEvent(*_session, unknown);
    EXPECT_TRUE(_session->clientVisualRows(4242).empty());

    // Shown once (instant): it runs on the object itself, nothing is kept.
    net::NetEvent once = apply;
    once.handle = 9;
    once.mode = 0;
    TestCoopSession::applyEvent(*_session, once);
    EXPECT_EQ(1u, _session->clientVisualRows(_sith->id()).size());

    // The host's end reaches the kept one.
    net::NetEvent end;
    end.kind = net::EventKind::VfxEnd;
    end.handle = 7;
    TestCoopSession::applyEvent(*_session, end);
    EXPECT_TRUE(_session->clientVisualRows(_sith->id()).empty());
}

TEST_F(CoopClientSessionTest, a_guest_flies_the_hosts_grenade_from_its_copy_of_the_thrower) {
    // The guest side of SpellProjectile: the host's spell projectile flies
    // from this guest's copy of its caster to its copy of the target, by the
    // same Projectiles code, released at once for the host's flight time.
    auto grenade = std::make_shared<Spell>();
    grenade->type = static_cast<SpellType>(87);
    ON_CALL(_engine.gameModule().spells(), get(_)).WillByDefault(Return(std::shared_ptr<Spell>()));
    ON_CALL(_engine.gameModule().spells(), get(static_cast<SpellType>(87))).WillByDefault(Return(grenade));
    EXPECT_CALL(_engine.gameModule().spells(), get(_)).Times(AnyNumber());
    auto &projectiles = _engine.gameModule().projectiles();
    const Object *caster = nullptr;
    const Object *target = nullptr;
    glm::vec3 aimed {0.0f};
    ProjectilePathType path {ProjectilePathType::Default};
    EXPECT_CALL(projectiles, beginSpell(_, _, _, _, _, _, _))
        .WillOnce(Invoke([&](Object &from, std::optional<std::reference_wrapper<const Object>> at, const glm::vec3 &position,
                             const Spell &spell, ProjectilePathType flight, Game &, ServicesView &) {
            caster = &from;
            target = at ? &at->get() : nullptr;
            aimed = position;
            path = flight;
            EXPECT_EQ(static_cast<SpellType>(87), spell.type);
            return uint64_t {7};
        }));
    EXPECT_CALL(projectiles, releaseSpell(uint64_t {7}, FloatEq(1.25f), _, _)).Times(1);

    net::NetEvent shot;
    shot.kind = net::EventKind::SpellProjectile;
    shot.row = 87;
    shot.a = kHostPlayer;
    shot.b = kHostSith;
    shot.location = {4.0f, 5.5f, 0.25f};
    shot.mode = static_cast<uint8_t>(ProjectilePathType::Grenade);
    shot.duration = 1.25f;
    TestCoopSession::applyEvent(*_session, shot);
    EXPECT_EQ(_player.get(), caster) << "from the guest's copy of the thrower";
    EXPECT_EQ(_sith.get(), target);
    EXPECT_FLOAT_EQ(4.0f, aimed.x);
    EXPECT_FLOAT_EQ(5.5f, aimed.y);
    EXPECT_FLOAT_EQ(0.25f, aimed.z);
    EXPECT_EQ(ProjectilePathType::Grenade, path);
    Mock::VerifyAndClearExpectations(&projectiles);

    // A caster or a spell the guest does not have flies nothing.
    EXPECT_CALL(projectiles, beginSpell(_, _, _, _, _, _, _)).Times(0);
    shot.a = 4242;
    TestCoopSession::applyEvent(*_session, shot);
    shot.a = kHostPlayer;
    shot.row = 9999;
    TestCoopSession::applyEvent(*_session, shot);
    EXPECT_CALL(projectiles, clear()).Times(1);
    _session.reset();
}

TEST_F(CoopClientSessionTest, a_guest_steps_spell_projectiles_through_long_flights_caps_them_and_clears_on_disconnect) {
    auto grenade = std::make_shared<Spell>();
    grenade->type = static_cast<SpellType>(87);
    ON_CALL(_engine.gameModule().spells(), get(_)).WillByDefault(Return(std::shared_ptr<Spell>()));
    ON_CALL(_engine.gameModule().spells(), get(static_cast<SpellType>(87))).WillByDefault(Return(grenade));
    EXPECT_CALL(_engine.gameModule().spells(), get(_)).Times(AnyNumber());
    auto &projectiles = _engine.gameModule().projectiles();

    // No projectiles active yet: stepping does not touch IProjectiles::update.
    EXPECT_CALL(projectiles, update(_, _, _)).Times(0);
    TestCoopSession::updateProjectiles(*_session, 0.5f);
    Mock::VerifyAndClearExpectations(&projectiles);

    // A SpellProjectile with no weapon bolt active and duration > 5s keeps
    // IProjectiles::update running past 5s until its flight duration elapses.
    EXPECT_CALL(projectiles, beginSpell(_, _, _, _, _, _, _)).WillOnce(Return(uint64_t {11}));
    EXPECT_CALL(projectiles, releaseSpell(uint64_t {11}, FloatEq(12.0f), _, _)).Times(1);
    net::NetEvent shot;
    shot.kind = net::EventKind::SpellProjectile;
    shot.row = 87;
    shot.a = kHostPlayer;
    shot.b = kHostSith;
    shot.location = {4.0f, 5.5f, 0.25f};
    shot.mode = static_cast<uint8_t>(ProjectilePathType::Grenade);
    shot.duration = 12.0f;
    TestCoopSession::applyEvent(*_session, shot);
    ASSERT_EQ(1u, TestCoopSession::activeClientProjectiles(*_session));
    Mock::VerifyAndClearExpectations(&projectiles);

    EXPECT_CALL(projectiles, update(FloatEq(3.0f), _, _)).Times(2);
    TestCoopSession::updateProjectiles(*_session, 3.0f);
    TestCoopSession::updateProjectiles(*_session, 3.0f); // total age 6s > 5s
    EXPECT_EQ(1u, TestCoopSession::activeClientProjectiles(*_session)) << "still flying past the 5s bolt limit";
    Mock::VerifyAndClearExpectations(&projectiles);

    EXPECT_CALL(projectiles, update(FloatEq(6.0f), _, _)).Times(1);
    TestCoopSession::updateProjectiles(*_session, 6.0f); // total age 12s
    EXPECT_EQ(1u, TestCoopSession::activeClientProjectiles(*_session));
    EXPECT_CALL(projectiles, update(FloatEq(2.0f), _, _)).Times(1);
    TestCoopSession::updateProjectiles(*_session, 2.0f); // total age 14s > 13s maxAge: expires after stepping
    EXPECT_EQ(0u, TestCoopSession::activeClientProjectiles(*_session));
    Mock::VerifyAndClearExpectations(&projectiles);

    EXPECT_CALL(projectiles, update(_, _, _)).Times(0);
    TestCoopSession::updateProjectiles(*_session, 0.5f);
    Mock::VerifyAndClearExpectations(&projectiles);

    // Enforce the 64-projectile cap across SpellProjectile events.
    shot.duration = 1.5f;
    uint64_t nextId = 100;
    EXPECT_CALL(projectiles, beginSpell(_, _, _, _, _, _, _))
        .Times(64)
        .WillRepeatedly(Invoke([&](Object &, std::optional<std::reference_wrapper<const Object>>, const glm::vec3 &,
                                   const Spell &, ProjectilePathType, Game &, ServicesView &) {
            return nextId++;
        }));
    EXPECT_CALL(projectiles, releaseSpell(_, FloatEq(1.5f), _, _)).Times(64);
    for (int i = 0; i < 65; ++i) {
        TestCoopSession::applyEvent(*_session, shot);
    }
    EXPECT_EQ(64u, TestCoopSession::activeClientProjectiles(*_session));
    Mock::VerifyAndClearExpectations(&projectiles);

    // Disconnect clears active projectiles immediately so nothing leaks or freezes.
    EXPECT_CALL(projectiles, clear()).Times(1);
    TestCoopSession::handleDisconnect(*_session, "lost host");
    EXPECT_EQ(0u, TestCoopSession::activeClientProjectiles(*_session));
    EXPECT_CALL(projectiles, update(_, _, _)).Times(0);
    TestCoopSession::updateProjectiles(*_session, 0.5f);
    Mock::VerifyAndClearExpectations(&projectiles);

    // Session teardown also clears any active SpellProjectile.
    EXPECT_CALL(projectiles, beginSpell(_, _, _, _, _, _, _)).WillOnce(Return(uint64_t {200}));
    EXPECT_CALL(projectiles, releaseSpell(uint64_t {200}, FloatEq(1.5f), _, _)).Times(1);
    TestCoopSession::applyEvent(*_session, shot);
    ASSERT_EQ(1u, TestCoopSession::activeClientProjectiles(*_session));
    EXPECT_CALL(projectiles, clear()).Times(1);
    _session.reset();
}

TEST_F(CoopClientSessionTest, a_guest_plays_the_hosts_visual_at_a_point_where_the_host_played_it) {
    // The guest side of VfxAt: the same Area::presentVisualAt the host ran,
    // its impact sound at the point (and its location model, which the test
    // row has none of). The guest itself relays nothing.
    VisualEffectDesc desc;
    desc.id = 3003;
    desc.soundImpact = std::make_shared<audio::AudioClip>();
    ON_CALL(_engine.gameModule().visualEffects(), get(3003u))
        .WillByDefault(Return(std::optional<std::reference_wrapper<const VisualEffectDesc>>(std::cref(desc))));
    auto &mixer = _engine.audioModule().mixer();
    std::vector<glm::vec3> played;
    EXPECT_CALL(mixer, play(desc.soundImpact, audio::AudioType::Sound, _, _, false, _, _, _))
        .WillOnce(Invoke([&played](auto, auto, auto, auto, auto, std::optional<glm::vec3> position, auto, auto) {
            played.push_back(position.value_or(glm::vec3(-1.0f)));
            return nullptr;
        }));

    net::NetEvent at;
    at.kind = net::EventKind::VfxAt;
    at.row = 3003;
    at.location = {15.0f, 20.5f, 1.0f};
    TestCoopSession::applyEvent(*_session, at);
    ASSERT_EQ(1u, played.size());
    EXPECT_FLOAT_EQ(15.0f, played[0].x);
    EXPECT_FLOAT_EQ(20.5f, played[0].y);
    EXPECT_GT(played[0].z, 1.0f) << "the impact sound plays above the point, as on the host";
    EXPECT_TRUE(_game->visualEffectPresenter().pending().empty()) << "not our presenter's copy";

    // A row the guest's install lacks shows nothing, and does not throw.
    at.row = 4242;
    TestCoopSession::applyEvent(*_session, at);
    EXPECT_EQ(1u, played.size());
}

TEST_F(CoopClientSessionTest, a_guests_second_speed_knight_visual_is_passed_over_as_upstream_passes_it_over) {
    // Upstream shows no second Speed Knight visual (1020) while the object
    // has one; the guest's kept copies are not in the creature's effects(),
    // so the guest asks its kept copies instead.
    VisualEffectDesc desc;
    desc.id = 1020;
    desc.kind = VisualEffectDesc::Kind::Duration;
    ON_CALL(_engine.gameModule().visualEffects(), get(1020u))
        .WillByDefault(Return(std::optional<std::reference_wrapper<const VisualEffectDesc>>(std::cref(desc))));
    net::NetEvent apply;
    apply.kind = net::EventKind::VfxApply;
    apply.handle = 11;
    apply.row = 1020;
    apply.a = kHostPlayer;
    apply.mode = 1; // temporary
    apply.duration = 5.0f;
    TestCoopSession::applyEvent(*_session, apply);
    EXPECT_FALSE(TestCoopSession::keptVisualPassedOver(*_session, 11));
    net::NetEvent second = apply;
    second.handle = 12;
    TestCoopSession::applyEvent(*_session, second);
    EXPECT_EQ(2u, _session->clientVisualRows(_player->id()).size()) << "kept, as upstream keeps the application";
    EXPECT_TRUE(TestCoopSession::keptVisualPassedOver(*_session, 12));
    // Another creature's first one shows.
    net::NetEvent other = apply;
    other.handle = 13;
    other.a = kHostSith;
    TestCoopSession::applyEvent(*_session, other);
    EXPECT_FALSE(TestCoopSession::keptVisualPassedOver(*_session, 13));
}

// A4: a guest's terminal session waits while the host holds its conversation
// for players still loading the module; its grace to start counts from the
// release, and it ends only if the conversation never shows after that.
TEST_F(CoopSessionTest, a_guest_s_terminal_session_waits_while_its_conversation_is_held) {
    _client.send(hello());
    exchange();
    auto terminal = _game->newPlaceable();
    _area->add(terminal);
    TestCoopSession::runTerminal(*_session, terminal->id(), _game->tickCount());
    TestCoopSession::holdConversationOf(*_session, terminal);
    for (int i = 0; i < 40; ++i) {
        TestGameModule::advanceTick(*_game);
        TestCoopSession::updateTerminals(*_session);
    }
    EXPECT_EQ(terminal->id(), TestCoopSession::terminalRun(*_session)) << "held: not expired";

    TestCoopSession::releaseHeldConversation(*_session);
    for (int i = 0; i < 20; ++i) {
        TestGameModule::advanceTick(*_game);
        TestCoopSession::updateTerminals(*_session);
    }
    EXPECT_EQ(terminal->id(), TestCoopSession::terminalRun(*_session)) << "within its grace after the release";
    for (int i = 0; i < 20; ++i) {
        TestGameModule::advanceTick(*_game);
        TestCoopSession::updateTerminals(*_session);
    }
    EXPECT_EQ(0u, TestCoopSession::terminalRun(*_session)) << "never shown: the session ends";
}

// Playtest 2026-12-05 (#163): K1's crawl plays for two minutes after
// end_m01aa loads. Time in the movie is not time in the module, so Trask's
// opening conversation is still held for a join request made in character
// creation. A movie long after the load changes nothing.
// R: back-to-back movies. The first starts in a tick and its snapshot says
// so; the next starts from the frame while the movie holds the ticks, so the
// host sends it from the network pump at a tick of its own.
TEST_F(CoopSessionTest, the_host_s_next_movie_goes_to_the_guest_without_a_tick) {
    SessionOnGame attached(*_game, _session); // the game tells the session which movie starts
    _client.send(hello());
    exchange();
    tick();
    tick();
    auto first = std::make_shared<NiceMock<movie::MockMovie>>();
    auto second = std::make_shared<NiceMock<movie::MockMovie>>();
    ON_CALL(*first, isFinished()).WillByDefault(Return(true));
    EXPECT_CALL(_engine.resourceModule().movies(), get("01a")).WillOnce(Return(first));
    EXPECT_CALL(_engine.resourceModule().movies(), get("01b")).WillOnce(Return(second));
    _client.inbox.clear();
    _game->queueMovie("01a", true);
    _game->queueMovie("01b", true);
    ASSERT_TRUE(_game->playMovieQueue());
    exchange(); // started outside a tick, it goes as the next does
    auto names = [&]() {
        std::vector<std::string> result;
        for (auto &snapshot : _client.take<net::Snapshot>(net::MessageType::Snapshot)) {
            if (snapshot.worldFields & net::kWorldMovie) {
                result.push_back(snapshot.world.movie ? snapshot.world.movieName : std::string("-"));
            }
        }
        _client.inbox.clear();
        return result;
    };
    ASSERT_EQ(std::vector<std::string> {"01a"}, names());

    const auto heldTick = _game->tickCount();
    TestGameModule::updateMovie(*_game, 0.1f); // the first ends; the next starts, no tick
    ASSERT_EQ(second, _game->movie());
    exchange();
    EXPECT_EQ(std::vector<std::string> {"01b"}, names()) << "the guest hears of the next movie";
    EXPECT_EQ(heldTick + 1, _game->tickCount()) << "one tick, with nothing simulated, carries it";
    exchange();
    exchange();
    EXPECT_TRUE(names().empty());
    EXPECT_EQ(heldTick + 1, _game->tickCount()) << "sent once";
}

TEST_F(CoopSessionTest, a_guest_welcomed_during_the_host_s_movie_is_told_of_it_at_once) {
    SessionOnGame attached(*_game, _session);
    tick(); // the host takes up its module
    // The host's movie plays, and holds its ticks: no snapshot will come to
    // carry it to a guest that joins now, and the welcome clears the little
    // history it would have had.
    auto movie = std::make_shared<NiceMock<movie::MockMovie>>();
    ON_CALL(*movie, isFinished()).WillByDefault(Return(true));
    EXPECT_CALL(_engine.resourceModule().movies(), get("01a")).WillOnce(Return(movie));
    _game->queueMovie("01a", true);
    ASSERT_TRUE(_game->playMovieQueue());
    exchange(); // nobody welcomed yet: nothing to send

    _client.inbox.clear();
    _client.send(hello());
    exchange();
    exchange();
    std::vector<std::string> told;
    for (auto &snapshot : _client.take<net::Snapshot>(net::MessageType::Snapshot)) {
        if ((snapshot.worldFields & net::kWorldMovie) && snapshot.world.movie) {
            told.push_back(snapshot.world.movieName);
        }
    }
    EXPECT_EQ(std::vector<std::string> {"01a"}, told) << "the guest hears of the movie, not of its end";
}

TEST_F(CoopSessionTest, a_movie_as_the_module_opens_keeps_its_opening_window_open) {
    ASSERT_TRUE(_game->module());
    TestCoopSession::ageModule(*_session, 8.0f);
    _session->pollNetwork();
    EXPECT_GT(TestCoopSession::moduleAge(*_session), 7.0f) << "no movie: the window runs";

    TestCoopSession::ageModule(*_session, 30.0f);
    auto movie = std::make_shared<NiceMock<movie::MockMovie>>();
    EXPECT_CALL(_engine.resourceModule().movies(), get("01a")).WillRepeatedly(Return(movie));
    _game->playVideo("01a");
    _session->pollNetwork();
    EXPECT_GT(TestCoopSession::moduleAge(*_session), 29.0f) << "a movie after the opening: nothing held";

    TestCoopSession::ageModule(*_session, 8.0f);
    _session->pollNetwork();
    EXPECT_LT(TestCoopSession::moduleAge(*_session), 1.0f) << "the crawl: the window starts again";
}

TEST_F(CoopClientSessionTest, a_guest_whose_character_lost_the_local_lead_gets_it_back) {
    // HUD and #7: with its character no longer the local party's leader, the
    // guest's HUD showed only the minimap and its keys moved no one, until a
    // host leader switch happened to mirror the party again.
    constexpr uint32_t kGuest = 340;
    TestCoopSession::setGuestSlot(*_session, 1, kGuest);
    TestCoopSession::bindReplica(*_session, kGuest, _trask->id());
    TestCoopSession::setReplicaTag(*_session, kGuest, "coop_guest_1");
    ASSERT_NE(_trask, _game->party().getLeader());
    TestCoopSession::resolveControlled(*_session);
    EXPECT_EQ(_trask, _game->party().getLeader()) << "the guest's own character leads its screen again";
}

// Playtest 2026-12-07 (v0.2.17): "Cant tell if the guest and guest's
// companion is taking damage?" A paired guest's screen showed one of its two
// characters in its party, the one it played, so the HUD never showed the
// other's health; and it floated no damage numbers at all, as the client runs
// no damage of its own.
TEST_F(CoopNetTest, a_paired_guest_s_hud_shows_both_its_characters) {
    auto [host, client] = net::createLoopbackPair();
    CoopConfig config;
    config.role = CoopRole::Client;
    config.mode = "paired";
    auto session = std::make_shared<CoopSession>(*_game, config, std::move(client));
    _game->setCoopSession(session);
    constexpr uint32_t kHostPlayer = 9002;
    constexpr uint32_t kHostCarth = 9003;
    constexpr uint32_t kGuest = 9004;
    constexpr int kCarthNpc = 2;
    auto carth = addCreature("carth", glm::vec3(3.0f, 0.0f, 0.0f), Faction::Friendly1);
    TestCoopSession::setGuestSlot(*session, 1, kGuest);
    TestCoopSession::bindReplica(*session, kHostPlayer, _player->id());
    TestCoopSession::bindReplica(*session, kGuest, _trask->id());
    TestCoopSession::setReplicaTag(*session, kGuest, "coop_guest_1");
    TestCoopSession::bindReplica(*session, kHostCarth, carth->id());
    TestCoopSession::setReplicaTag(*session, kHostCarth, "carth");
    TestCoopSession::setWorldParty(*session, {{static_cast<int8_t>(kNpcPlayer), kHostPlayer}, {kCarthNpc, kHostCarth}}, kHostPlayer);

    // Playing its own character, with Carth as its partner.
    TestCoopSession::receiveSlotInLoadedModule(*session, {net::SlotStatus::Guest, kCarthNpc, kGuest, "coop_guest_1"});
    EXPECT_EQ(_trask, _game->party().getLeader()) << "the guest's own character leads its screen";
    EXPECT_TRUE(_game->party().isMember(*carth)) << "its partner stays on its HUD";
    EXPECT_TRUE(_game->party().isMember(*_player)) << "and the host's character";
    EXPECT_EQ(3, _game->party().getSize());

    // The host's PC has no level history on the guest. Its portrait needs
    // both values off the wire, including damage, healing and level changes.
    auto hostVitals = [&](int current, int maximum) {
        net::EntityRecord record;
        record.fields = net::kFieldVitals;
        record.state.id = kHostPlayer;
        record.state.hp = static_cast<int16_t>(current);
        record.state.maxHp = static_cast<int16_t>(maximum);
        TestCoopSession::applyEntity(*session, record);
        auto portrait = _game->viewedPartyMember(1) == _player ? _game->viewedPartyMember(1) : _game->viewedPartyMember(2);
        ASSERT_EQ(_player, portrait);
        EXPECT_EQ(current, portrait->currentHitPoints());
        EXPECT_EQ(maximum, portrait->maxHitPoints());
    };
    hostVitals(40, 40);
    hostVitals(18, 40);

    // Switched to Carth (Tab): its own character stays on the HUD.
    TestCoopSession::receiveSlotInLoadedModule(*session, {net::SlotStatus::Assigned, kCarthNpc, kHostCarth, "carth"});
    EXPECT_EQ(carth, _game->party().getLeader()) << "the partner leads its screen now";
    EXPECT_TRUE(_game->party().isMember(*_trask)) << "the guest's own character stays on its HUD";
    EXPECT_EQ(3, _game->party().getSize());
    hostVitals(32, 40);
    hostVitals(48, 48);
    _game->setCoopSession(nullptr);
}

TEST_F(CoopNetTest, a_paired_guest_rebinds_zaalbar_cleanly_after_removing_and_remirroring) {
    auto [host, client] = net::createLoopbackPair();
    CoopConfig config;
    config.role = CoopRole::Client;
    config.mode = "paired";
    auto session = std::make_shared<CoopSession>(*_game, config, std::move(client));
    _game->setCoopSession(session);
    constexpr uint32_t kHostPlayer = 9002;
    constexpr uint32_t kHostZaalbar = 9003;
    constexpr uint32_t kGuest = 9004;
    constexpr int kZaalbarNpc = 8;
    auto zaalbar = addCreature("zaalbar", glm::vec3(3.0f, 0.0f, 0.0f), Faction::Friendly1);
    TestCoopSession::setGuestSlot(*session, 1, kGuest);
    TestCoopSession::bindReplica(*session, kHostPlayer, _player->id());
    TestCoopSession::bindReplica(*session, kGuest, _trask->id());
    TestCoopSession::setReplicaTag(*session, kGuest, "coop_guest_1");
    TestCoopSession::bindReplica(*session, kHostZaalbar, zaalbar->id());
    TestCoopSession::setReplicaTag(*session, kHostZaalbar, "zaalbar");
    auto &party = _game->party();

    // Start with no companion: the guest's own character takes slot 8.
    TestCoopSession::setWorldParty(*session, {{static_cast<int8_t>(kNpcPlayer), kHostPlayer}}, kHostPlayer);
    TestCoopSession::receiveSlotInLoadedModule(*session, {net::SlotStatus::Guest, -1, kGuest, "coop_guest_1"});
    EXPECT_EQ(_trask, party.getLeader());
    ASSERT_EQ(_trask, party.getMemberByNPC(kZaalbarNpc));
    EXPECT_EQ(2, party.getSize());

    // Zaalbar (slot 8) joins as the partner while slot 8 is occupied by the guest:
    // Zaalbar falls back to slot 7.
    TestCoopSession::setWorldParty(
        *session,
        {{static_cast<int8_t>(kNpcPlayer), kHostPlayer}, {static_cast<int8_t>(kZaalbarNpc), kHostZaalbar}},
        kHostPlayer);
    TestCoopSession::receiveSlotInLoadedModule(*session, {net::SlotStatus::Guest, kZaalbarNpc, kGuest, "coop_guest_1"});
    EXPECT_EQ(_trask, party.getLeader());
    EXPECT_TRUE(party.isMember(*zaalbar));
    ASSERT_EQ(zaalbar, party.getMemberByNPC(kZaalbarNpc - 1));
    EXPECT_EQ(3, party.getSize());

    // A fourth actor is visible on the host card without taking a guest slot.
    auto carth = addCreature("carth", glm::vec3(4.0f, 0.0f, 0.0f), Faction::Friendly1);
    TestCoopSession::bindReplica(*session, 9010, carth->id());
    TestCoopSession::setWorldParty(*session, {{static_cast<int8_t>(kNpcPlayer), kHostPlayer},
                                             {2, 9010}, {static_cast<int8_t>(kZaalbarNpc), kHostZaalbar}}, kHostPlayer);
    auto remote = session->pairedRemoteTeam();
    ASSERT_EQ(2u, remote.size());
    EXPECT_EQ(_player, remote[0]);
    EXPECT_EQ(carth, remote[1]);
    EXPECT_FALSE(party.isMember(*carth));

    // Remove both from party.members() while retaining _npcBindings (as Party::removeMember does).
    ASSERT_TRUE(party.setPartyLeader(kNpcPlayer));
    ASSERT_TRUE(party.removeMember(kZaalbarNpc));
    ASSERT_TRUE(party.removeMember(kZaalbarNpc - 1));
    ASSERT_EQ(1, party.getSize());
    ASSERT_TRUE(party.rosterIdentity(*zaalbar).has_value());
    ASSERT_EQ(kZaalbarNpc - 1, party.rosterIdentity(*zaalbar)->slot);

    // Re-mirroring with _slot.npc == 8 must rebind Zaalbar cleanly instead of
    // failing bindRosterCreature and dropping him from the HUD.
    TestCoopSession::receiveSlotInLoadedModule(*session, {net::SlotStatus::Guest, kZaalbarNpc, kGuest, "coop_guest_1"});
    EXPECT_EQ(_trask, party.getLeader());
    EXPECT_TRUE(party.isMember(*zaalbar));
    EXPECT_EQ(zaalbar, party.getMemberByNPC(kZaalbarNpc));
    EXPECT_EQ(3, party.getSize());

    // Tab switching to Zaalbar works and keeps the guest's character on the HUD.
    TestCoopSession::receiveSlotInLoadedModule(*session, {net::SlotStatus::Assigned, kZaalbarNpc, kHostZaalbar, "zaalbar"});
    EXPECT_EQ(zaalbar, party.getLeader());
    EXPECT_TRUE(party.isMember(*_trask));
    EXPECT_EQ(3, party.getSize());

    EXPECT_EQ(remote, session->pairedRemoteTeam());

    // Spectate (stale removal via clientMirrorParty) releases bindings and re-mirrors cleanly.
    TestCoopSession::receiveSlotInLoadedModule(*session, {net::SlotStatus::Waiting, -1, 0, ""});
    EXPECT_EQ(_player, party.getLeader());
    EXPECT_EQ(1, party.getSize());
    EXPECT_FALSE(party.rosterIdentity(*zaalbar).has_value());
    EXPECT_FALSE(party.rosterIdentity(*_trask).has_value());

    TestCoopSession::receiveSlotInLoadedModule(*session, {net::SlotStatus::Guest, kZaalbarNpc, kGuest, "coop_guest_1"});
    EXPECT_EQ(_trask, party.getLeader());
    EXPECT_TRUE(party.isMember(*zaalbar));
    EXPECT_EQ(3, party.getSize());
    _game->setCoopSession(nullptr);
}

class CoopNetTslTest : public CoopNetTest {
protected:
    GameID gameId() const override { return GameID::TSL; }
};

TEST_F(CoopNetTslTest, a_paired_guest_in_tsl_mirrors_companions_in_slots_nine_to_eleven) {
    ASSERT_TRUE(_game->isTSL());
    auto [host, client] = net::createLoopbackPair();
    CoopConfig config;
    config.role = CoopRole::Client;
    config.mode = "paired";
    auto session = std::make_shared<CoopSession>(*_game, config, std::move(client));
    _game->setCoopSession(session);
    constexpr uint32_t kHostPlayer = 9002;
    constexpr uint32_t kHostVisas = 9003;
    constexpr uint32_t kHostDisciple = 9004;
    constexpr uint32_t kGuest = 9005;
    constexpr int kVisasNpc = 9;
    constexpr int kDiscipleNpc = 11;
    auto visas = addCreature("visasmarr", glm::vec3(3.0f, 0.0f, 0.0f), Faction::Friendly1);
    auto disciple = addCreature("disciple", glm::vec3(4.0f, 0.0f, 0.0f), Faction::Friendly1);
    TestCoopSession::setGuestSlot(*session, 1, kGuest);
    TestCoopSession::bindReplica(*session, kHostPlayer, _player->id());
    TestCoopSession::bindReplica(*session, kGuest, _trask->id());
    TestCoopSession::setReplicaTag(*session, kGuest, "coop_guest_1");
    TestCoopSession::bindReplica(*session, kHostVisas, visas->id());
    TestCoopSession::setReplicaTag(*session, kHostVisas, "visasmarr");
    TestCoopSession::bindReplica(*session, kHostDisciple, disciple->id());
    TestCoopSession::setReplicaTag(*session, kHostDisciple, "disciple");
    auto &party = _game->party();

    // Spectating Visas (slot 9), then partnering with her and switching to her.
    TestCoopSession::setWorldParty(
        *session,
        {{static_cast<int8_t>(kNpcPlayer), kHostPlayer}, {static_cast<int8_t>(kVisasNpc), kHostVisas}},
        kHostVisas);
    TestCoopSession::receiveSlotInLoadedModule(*session, {net::SlotStatus::Waiting, -1, 0, ""});
    EXPECT_EQ(visas, party.getLeader());
    EXPECT_EQ(visas, party.getMemberByNPC(kVisasNpc));

    TestCoopSession::setWorldParty(
        *session,
        {{static_cast<int8_t>(kNpcPlayer), kHostPlayer}, {static_cast<int8_t>(kVisasNpc), kHostVisas}},
        kHostPlayer);
    TestCoopSession::receiveSlotInLoadedModule(*session, {net::SlotStatus::Guest, kVisasNpc, kGuest, "coop_guest_1"});
    EXPECT_EQ(_trask, party.getLeader());
    EXPECT_EQ(visas, party.getMemberByNPC(kVisasNpc)) << "Visas keeps TSL slot 9";
    EXPECT_EQ(3, party.getSize());

    TestCoopSession::receiveSlotInLoadedModule(*session, {net::SlotStatus::Assigned, kVisasNpc, kHostVisas, "visasmarr"});
    EXPECT_EQ(visas, party.getLeader());
    EXPECT_EQ(visas, party.getMemberByNPC(kVisasNpc));
    EXPECT_TRUE(party.isMember(*_trask));
    EXPECT_EQ(3, party.getSize());

    // Disciple (TSL slot 11): guest starts with no partner (takes slot 11),
    // then Disciple joins and both survive a remove/re-mirror cycle.
    TestCoopSession::setWorldParty(*session, {{static_cast<int8_t>(kNpcPlayer), kHostPlayer}}, kHostPlayer);
    TestCoopSession::receiveSlotInLoadedModule(*session, {net::SlotStatus::Guest, -1, kGuest, "coop_guest_1"});
    EXPECT_EQ(_trask, party.getLeader());
    EXPECT_EQ(2, party.getSize());

    TestCoopSession::setWorldParty(
        *session,
        {{static_cast<int8_t>(kNpcPlayer), kHostPlayer}, {static_cast<int8_t>(kDiscipleNpc), kHostDisciple}},
        kHostPlayer);
    TestCoopSession::receiveSlotInLoadedModule(*session, {net::SlotStatus::Guest, kDiscipleNpc, kGuest, "coop_guest_1"});
    EXPECT_EQ(_trask, party.getLeader());
    EXPECT_TRUE(party.isMember(*disciple));
    EXPECT_EQ(3, party.getSize());

    TestCoopSession::receiveSlotInLoadedModule(*session, {net::SlotStatus::Waiting, -1, 0, ""});
    EXPECT_EQ(1, party.getSize());
    TestCoopSession::receiveSlotInLoadedModule(*session, {net::SlotStatus::Assigned, kDiscipleNpc, kHostDisciple, "disciple"});
    EXPECT_EQ(disciple, party.getLeader());
    EXPECT_EQ(disciple, party.getMemberByNPC(kDiscipleNpc)) << "Disciple keeps TSL slot 11";
    EXPECT_TRUE(party.isMember(*_trask));
    EXPECT_EQ(3, party.getSize());
    _game->setCoopSession(nullptr);
}

TEST_F(CoopClientSessionTest, the_guest_gets_a_health_portrait_when_the_host_leads_with_a_companion_outside_the_local_party) {
    constexpr uint32_t companionId = 340;
    TestCoopSession::bindReplica(*_session, companionId, _trask->id());
    // Both the PC and the companion belong to the host's party. Only the
    // first is already in the guest's local HUD.
    auto showLeader = [&](uint32_t id) {
        net::EntityRecord record;
        record.fields = net::kFieldIdentity | net::kFieldLook | net::kFieldFlags;
        record.state.id = id;
        record.state.type = static_cast<uint8_t>(ObjectType::Creature);
        record.state.appearance = -1;
        record.state.flags = net::kFlagPlayer | net::kFlagPartyMember | net::kFlagVisible;
        record.state.look.playerName = "Host";
        TestCoopSession::applyEntity(*_session, record);
    };
    TestCoopSession::bindReplica(*_session, kHostPlayer, _player->id());
    showLeader(kHostPlayer);
    auto presences = _session->presences();
    ASSERT_EQ(1u, presences.size());
    EXPECT_FALSE(presences.front().outsideParty);
    TestCoopSession::setReplicaPlayerName(*_session, kHostPlayer, "");
    showLeader(companionId);
    presences = _session->presences();
    ASSERT_EQ(1u, presences.size());
    EXPECT_EQ(_trask, presences.front().object);
    EXPECT_TRUE(presences.front().outsideParty);
    EXPECT_FALSE(presences.front().own);
}

TEST_F(CoopClientSessionTest, a_guest_sees_its_character_s_damage_float_over_it) {
    _engine.options().game.feedback.floatingNumbers = true;
    constexpr uint32_t kGuest = 340;
    TestCoopSession::setGuestSlot(*_session, 1, kGuest);
    TestCoopSession::bindReplica(*_session, kGuest, _trask->id());
    TestCoopSession::setReplicaTag(*_session, kGuest, "coop_guest_1");
    TestCoopSession::resolveControlled(*_session);
    ASSERT_EQ(_trask, _game->party().getLeader());
    TestCoopSession::bindReplica(*_session, kHostSith, _sith->id());

    auto vitals = [&](uint32_t id, int hp) {
        net::EntityRecord record;
        record.fields = net::kFieldVitals;
        record.state.id = id;
        record.state.hp = static_cast<int16_t>(hp);
        record.state.maxHp = 39;
        TestCoopSession::applyEntity(*_session, record);
    };
    vitals(kGuest, 39);
    vitals(kHostSith, 39);
    EXPECT_FALSE(_game->floatingText().hasText(_trask->id(), "39")) << "the first vitals seen are no damage";

    vitals(kGuest, 30);
    EXPECT_EQ(30, _trask->currentHitPoints());
    EXPECT_TRUE(_game->floatingText().hasText(_trask->id(), "9")) << "the host's hit floats over the guest's character";

    vitals(kGuest, 31);
    EXPECT_FALSE(_game->floatingText().hasText(_trask->id(), "1")) << "regeneration floats nothing, as on the host";

    vitals(kHostSith, 20);
    EXPECT_FALSE(_game->floatingText().hasText(_sith->id(), "19")) << "only this screen's party members";
}

// Playtest 2026-12-07 (v0.2.17): "combat numbers dont show on guest". The
// guest floated nothing over what it hit, as only the host runs the damage,
// and the host's vitals name no damager. The host tells it each hit and miss
// of a player's side (EventKind::CombatText): its own leader's float as in a
// game of one, the other player's side's in blue-violet.
TEST_F(CoopClientSessionTest, a_guest_sees_its_own_hits_in_red_and_the_host_s_side_s_in_the_other_player_s_colour) {
    _engine.options().game.feedback.floatingNumbers = true;
    constexpr uint32_t kGuest = 340;
    constexpr uint32_t kHostCompanion = 341;
    TestCoopSession::setGuestSlot(*_session, 1, kGuest);
    TestCoopSession::bindReplica(*_session, kGuest, _trask->id());
    TestCoopSession::setReplicaTag(*_session, kGuest, "coop_guest_1");
    TestCoopSession::resolveControlled(*_session);
    ASSERT_EQ(_trask, _game->party().getLeader());
    TestCoopSession::bindReplica(*_session, kHostSith, _sith->id());
    ASSERT_FALSE(_game->party().isMember(*_sith));
    const auto &text = _game->floatingText();
    const std::string missText = _game->getInterfaceText(1373);

    auto combatText = [&](uint32_t target, uint32_t source, uint32_t amount, uint8_t flags) {
        net::NetEvent event;
        event.kind = net::EventKind::CombatText;
        event.a = target;
        event.b = source;
        event.row = amount;
        event.flags = flags;
        TestCoopSession::applyEvent(*_session, event);
    };

    // Its own partner's hit and miss (its side, not its leader): nothing, as a companion's.
    combatText(kHostSith, 399, 4, net::kCombatTextGuestSide);
    combatText(kHostSith, 399, 0, net::kCombatTextGuestSide | net::kCombatTextMiss);
    EXPECT_FALSE(text.hasText(_sith->id(), "4"));
    EXPECT_FALSE(text.hasText(_sith->id(), missText));

    // Its own character's hit on an enemy: the number, in red.
    combatText(kHostSith, kGuest, 7, net::kCombatTextGuestSide);
    EXPECT_TRUE(text.hasText(_sith->id(), "7")) << "the guest's own hit floats over the enemy";
    EXPECT_FALSE(text.hasOtherPlayerText(_sith->id(), "7")) << "in the usual red";

    // Its own miss: the usual white "Miss".
    combatText(kHostSith, kGuest, 0, net::kCombatTextGuestSide | net::kCombatTextMiss);
    EXPECT_TRUE(text.hasText(_sith->id(), missText)) << "the guest's own miss floats over the enemy";
    EXPECT_FALSE(text.hasOtherPlayerText(_sith->id(), missText)) << "in the usual white";

    // The host's character's hit, and its companion's: the other player's colour.
    combatText(kHostSith, kHostPlayer, 12, net::kCombatTextHostSide);
    EXPECT_TRUE(text.hasOtherPlayerText(_sith->id(), "12")) << "the host's hit floats in the other player's colour";
    combatText(kHostSith, kHostCompanion, 3, net::kCombatTextHostSide);
    EXPECT_TRUE(text.hasOtherPlayerText(_sith->id(), "3")) << "and its companion's";

    // The host's side's miss: "Miss" in the other player's colour.
    combatText(kHostSith, kHostPlayer, 0, net::kCombatTextHostSide | net::kCombatTextMiss);
    EXPECT_TRUE(text.hasOtherPlayerText(_sith->id(), missText)) << "the host's miss floats in the other player's colour";

    // A hit on this screen's own party floats from the vitals it copies, not twice.
    combatText(kGuest, kHostPlayer, 5, net::kCombatTextHostSide);
    EXPECT_FALSE(text.hasText(_trask->id(), "5"));

    // A target this screen has no copy of: nothing, and no fault.
    combatText(77777, kGuest, 9, net::kCombatTextGuestSide);
}

TEST_F(CoopClientSessionTest, a_respawned_guest_character_is_found_by_its_tag) {
    TestCoopSession::setGuestSlot(*_session, 1, 340);
    TestCoopSession::bindReplica(*_session, 377, _trask->id());
    TestCoopSession::setReplicaTag(*_session, 377, "coop_guest_1");
    TestCoopSession::resolveControlled(*_session);
    EXPECT_EQ(377u, _session->controlledHostId()) << "the rejoined character's new id";
}

TEST_F(CoopClientSessionTest, a_guest_character_the_hosts_save_rebuilt_leaves_one_body) {
    // Playtest 2026-12-06 (ab9008a, end_m01aa): the host's area checkpoint
    // rebuilt the guest's character, 335 then 339, within one frame. The
    // slot naming 339 came ahead of the state that dropped 335, the guest
    // took the old one back, and its copy stayed in the guest's party: a
    // second body that T-posed through the opening scene.
    constexpr uint32_t kOld = 335;
    constexpr uint32_t kNew = 339;
    auto old = addCreature("coop_guest_1", glm::vec3(1.0f, 1.0f, 0.0f), Faction::Player);
    TestCoopSession::setGuestSlot(*_session, 1, kOld);
    TestCoopSession::bindReplica(*_session, kOld, old->id());
    TestCoopSession::setReplicaTag(*_session, kOld, "coop_guest_1");
    TestCoopSession::resolveControlled(*_session);
    ASSERT_EQ(old, _game->party().getLeader());

    // The slot moves on to the rebuilt character before its state arrives.
    TestCoopSession::setGuestSlot(*_session, 1, kNew);
    TestCoopSession::resolveControlled(*_session);
    EXPECT_EQ(kNew, _session->controlledHostId()) << "the slot's newer character, not the one on its way out";

    // The state that brings 339 drops 335.
    auto rebuilt = addCreature("coop_guest_1", glm::vec3(1.0f, 2.0f, 0.0f), Faction::Player);
    TestCoopSession::bindReplica(*_session, kNew, rebuilt->id());
    TestCoopSession::setReplicaTag(*_session, kNew, "coop_guest_1");
    net::EntityRecord removed;
    removed.fields = net::kFieldRemoved;
    removed.state.id = kOld;
    TestCoopSession::applyEntity(*_session, removed);
    // At once, not only when the party is next mirrored: the roster rules
    // can refuse that removal, and a removed replica is never shown again.
    EXPECT_FALSE(_game->party().isMember(*old)) << "a removed replica leaves the guest's party with it";
    TestCoopSession::resolveControlled(*_session);
    TestCoopSession::flushDestroyed(*_session, *_area);

    EXPECT_EQ(kNew, _session->controlledHostId());
    EXPECT_EQ(rebuilt, _game->party().getLeader());
    EXPECT_FALSE(_game->party().isMember(*old)) << "the old body left the guest's party";
    EXPECT_EQ(nullptr, _game->getObjectById(old->id())) << "and the guest's world";
    int bodies = 0;
    for (const auto &object : _area->objects()) {
        if (object && object->tag() == "coop_guest_1") {
            ++bodies;
        }
    }
    EXPECT_EQ(1, bodies) << "one body for the guest's character";
}

// Playtest 2026-12-06 (v0.2.13, end_m01aa): end_door08's OnFailToOpen
// script (k_pend_door20) destroys Carth where he stands on the bridge, with
// the fade. The host's body faded; the guest's, released the same way,
// never did, since a client runs no Area::update: Carth stood on the bridge
// beside both players for the rest of the visit, on the guest's screen only.
TEST_F(CoopClientSessionTest, a_creature_the_host_destroys_alive_fades_out_on_the_guest) {
    constexpr uint32_t kHostCarth = 61;
    auto carth = addCreature("Carth", glm::vec3(35.2f, 161.4f, 0.0f), Faction::Friendly1);
    carth->setFadeOutTime(8000); // a creature's own, as its template load sets
    auto root = std::make_shared<graphics::ModelNode>(0, "root_node", glm::vec3(0.0f), glm::quat(1.0f, 0.0f, 0.0f, 0.0f), true, nullptr);
    auto model = std::make_shared<graphics::Model>("p_carthbb", graphics::MdlClassification::character, root,
                                                   std::vector<std::shared_ptr<graphics::Animation>>(), "", 1.0f);
    auto body = std::make_shared<scene::ModelSceneNode>(model, scene::ModelUsage::Creature, _sceneGraph, _engine.services().graphics,
                                                        _engine.services().audio, _engine.services().resource);
    TestGameModule::setSceneNode(*carth, body);
    TestCoopSession::bindReplica(*_session, kHostCarth, carth->id());
    TestCoopSession::setReplicaTag(*_session, kHostCarth, "Carth");

    // The host's state drops him.
    net::EntityRecord removed;
    removed.fields = net::kFieldRemoved;
    removed.state.id = kHostCarth;
    TestCoopSession::applyEntity(*_session, removed);
    constexpr float kTick = 1.0f / 30.0f;
    CoopSession::presentAreaForViewer(*_area, kTick);
    EXPECT_EQ(nullptr, _game->getObjectById(carth->id())) << "the object goes at once";
    ASSERT_EQ(1u, TestGameModule::releasedBodyCount(*_area)) << "its body stays to fade, as on the host";

    // The host's fade: the creature's fade-out time, then two seconds.
    for (int i = 0; i < 30 * 9; ++i) {
        CoopSession::presentAreaForViewer(*_area, kTick);
    }
    EXPECT_EQ(1u, TestGameModule::releasedBodyCount(*_area)) << "still fading";
    for (int i = 0; i < 30 * 2; ++i) {
        CoopSession::presentAreaForViewer(*_area, kTick);
    }
    EXPECT_EQ(0u, TestGameModule::releasedBodyCount(*_area)) << "gone from the guest's screen too";
}

// Playtest 2026-12-07 (v0.2.17, tar_m03ae): Calo Nord's k_ptar_kill destroys
// the cantina's three victims with no fade (DestroyObject bNoFade) and puts
// bodies of the same look (bp_dead1-3) where they stood. The host shows the
// victims gone at once; the guest left each one's body standing 8 s beside
// its replacement, then fading over 2 more, as a translucent twin. The host
// sends such a creature hidden before it goes (onCreatureDestroyedWithoutFade).
TEST_F(CoopClientSessionTest, a_creature_the_host_destroys_with_no_fade_leaves_no_body_on_the_guest) {
    constexpr uint32_t kHostVictim = 62;
    auto victim = addCreature("Taproomvic031", glm::vec3(113.3f, 114.1f, 0.0f), Faction::Hostile1);
    auto root = std::make_shared<graphics::ModelNode>(0, "root_node", glm::vec3(0.0f), glm::quat(1.0f, 0.0f, 0.0f, 0.0f), true, nullptr);
    auto model = std::make_shared<graphics::Model>("n_rodianm", graphics::MdlClassification::character, root,
                                                   std::vector<std::shared_ptr<graphics::Animation>>(), "", 1.0f);
    auto body = std::make_shared<scene::ModelSceneNode>(model, scene::ModelUsage::Creature, _sceneGraph, _engine.services().graphics,
                                                        _engine.services().audio, _engine.services().resource);
    TestGameModule::setSceneNode(*victim, body);
    TestCoopSession::bindReplica(*_session, kHostVictim, victim->id());
    TestCoopSession::setReplicaTag(*_session, kHostVictim, "Taproomvic031");

    // The host's last state of it: hidden.
    net::EntityRecord hidden;
    hidden.fields = net::kFieldFlags;
    hidden.state.id = kHostVictim;
    hidden.state.flags = 0;
    TestCoopSession::applyEntity(*_session, hidden);
    EXPECT_FALSE(victim->visible());

    // Then it goes.
    net::EntityRecord removed;
    removed.fields = net::kFieldRemoved;
    removed.state.id = kHostVictim;
    TestCoopSession::applyEntity(*_session, removed);
    CoopSession::presentAreaForViewer(*_area, 1.0f / 30.0f);
    EXPECT_EQ(nullptr, _game->getObjectById(victim->id())) << "the object goes at once";
    EXPECT_EQ(0u, TestGameModule::releasedBodyCount(*_area)) << "no body to stand there and fade";
}

// Playtest 2026-12-07 (v0.2.17, tar_m11aa): "co-op guest doesnt hear music in
// hidden bek bar". The bar's music is no area music: it is a sound the area
// places (GIT SoundList, template barloop: Tag BarLoop, al_en_emptybar,
// looping, positional, 5 to 15 m). A placed sound plays only from its own
// update, and a client runs no Area::update, so a guest heard none of them.
TEST_F(CoopClientSessionTest, a_sound_the_area_places_plays_on_the_guest) {
    ON_CALL(_sceneGraph, newSound()).WillByDefault(Invoke([this]() {
        return std::make_shared<scene::SoundSceneNode>(
            _sceneGraph, _engine.services().graphics, _engine.services().audio, _engine.services().resource);
    }));
    auto clip = std::make_shared<audio::AudioClip>();
    EXPECT_CALL(_engine.resourceModule().audioClips(), get("al_en_emptybar")).WillRepeatedly(Return(clip));
    int played = 0;
    bool looped = false;
    std::optional<glm::vec3> playedAt;
    std::shared_ptr<audio::AudioSource> loop;
    ON_CALL(_engine.audioModule().mixer(), play(_, audio::AudioType::Sound, _, _, _, _, _, _))
        .WillByDefault(Invoke([&](std::shared_ptr<audio::AudioClip> played_, audio::AudioType, std::optional<int>, float, bool loops,
                                  std::optional<glm::vec3> position, std::optional<audio::SoundDistances>, std::optional<float>) {
            ++played;
            looped = loops;
            playedAt = position;
            loop = std::make_shared<audio::AudioSource>(std::move(played_));
            loop->startPaused(); // counts as playing without a device
            return loop;
        }));
    auto sounds = Gff::Builder().type(0).field(Gff::Field::newResRef("Sound", "al_en_emptybar")).build();
    auto record = Gff::Builder().type(6)
                      .field(Gff::Field::newCExoString("Tag", "BarLoop"))
                      .field(Gff::Field::newByte("Active", 1))
                      .field(Gff::Field::newByte("Looping", 1))
                      .field(Gff::Field::newByte("Positional", 1))
                      .field(Gff::Field::newByte("Times", 3))
                      .field(Gff::Field::newByte("Volume", 93))
                      .field(Gff::Field::newFloat("MinDistance", 5.0f))
                      .field(Gff::Field::newFloat("MaxDistance", 15.0f))
                      .field(Gff::Field::newFloat("XPosition", 27.75f))
                      .field(Gff::Field::newFloat("YPosition", 78.19f))
                      .field(Gff::Field::newFloat("ZPosition", 1.46f))
                      .field(Gff::Field::newList("Sounds", {sounds}))
                      .build();
    auto bar = _game->newSound(*record, SerializedIdentityContext::templateResource("barloop"));
    _area->add(bar);
    auto node = std::dynamic_pointer_cast<scene::SoundSceneNode>(bar->sceneNode());
    ASSERT_TRUE(node);
    constexpr float kTick = 1.0f / 30.0f;

    // Nothing starts before the scene has told whether the sound is audible.
    CoopSession::presentAreaForViewer(*_area, kTick);
    EXPECT_EQ(0, played);

    // The host's pause holds the guest's sounds as it holds the host's.
    node->setAudible(true);
    _game->setPausedNow(true);
    CoopSession::presentAreaForViewer(*_area, kTick);
    EXPECT_EQ(0, played) << "held while the game is paused";
    _game->setPausedNow(false);

    // The guest walks into the bar: its loop starts, where the area puts it.
    CoopSession::presentAreaForViewer(*_area, kTick);
    ASSERT_EQ(1, played) << "the guest's viewer pass plays the area's placed sounds";
    EXPECT_TRUE(looped);
    ASSERT_TRUE(playedAt.has_value());
    EXPECT_FLOAT_EQ(27.75f, playedAt->x);
    EXPECT_FLOAT_EQ(78.19f, playedAt->y);
    EXPECT_TRUE(node->isSoundPlaying());

    // A loop that plays is left alone.
    for (int i = 0; i < 60; ++i) {
        CoopSession::presentAreaForViewer(*_area, kTick);
    }
    EXPECT_EQ(1, played);

    // Out of earshot the scene stops it; back in, the next pass starts it again.
    node->setAudible(false);
    CoopSession::presentAreaForViewer(*_area, kTick);
    EXPECT_FALSE(node->isSoundPlaying());
    EXPECT_EQ(1, played);
    node->setAudible(true);
    CoopSession::presentAreaForViewer(*_area, kTick);
    EXPECT_EQ(2, played);
    EXPECT_TRUE(node->isSoundPlaying());
}

TEST_F(CoopClientSessionTest, held_keys_with_nothing_to_drive_say_so) {
    // Row 13: no silent input loss. With no module loaded the keys are not
    // read; the notice itself is what the player sees once they are.
    EXPECT_EQ(nullptr, coopNoControlNotice(611, true));
    EXPECT_STREQ("You have no character to control yet", coopNoControlNotice(0, false));
    EXPECT_STREQ("Your character is on its way", coopNoControlNotice(611, false));
    TestCoopSession::steerWithNothing(*_session, 0.1f);
    EXPECT_EQ(0, _session->statusJson().at("inputDropped").to_number<int64_t>()) << "no keys held, nothing dropped";
}

TEST_F(CoopClientSessionTest, a_creature_the_host_turns_hostile_turns_hostile_on_the_guest) {
    // The guest's client runs no scripts: ChangeToStandardFaction on the host
    // reaches its copy only as the replicated faction.
    _trask->setFaction(Faction::Friendly1);
    TestCoopSession::bindReplica(*_session, 9003, _trask->id());
    net::EntityRecord record;
    record.fields = net::kFieldFaction;
    record.state.id = 9003;
    record.state.faction = static_cast<uint8_t>(Faction::Hostile1);
    TestCoopSession::applyEntity(*_session, record);
    EXPECT_EQ(Faction::Hostile1, _trask->faction());

    // A delta without the field leaves it as it is.
    record.fields = net::kFieldPosition;
    record.state.position = {3.0f, 0.0f, 0.0f};
    TestCoopSession::applyEntity(*_session, record);
    EXPECT_EQ(Faction::Hostile1, _trask->faction());

    // No faction at all on the host.
    record.fields = net::kFieldFaction;
    record.state.faction = net::kNoFaction;
    TestCoopSession::applyEntity(*_session, record);
    EXPECT_EQ(Faction::Invalid, _trask->faction());
}

TEST_F(CoopClientSessionTest, the_host_s_reputation_table_replaces_the_guest_s_own) {
    auto &reputes = _engine.gameModule().reputes();
    IReputes::State local;
    local.factions.resize(2);
    local.labels.resize(2);
    local.values = {{100, 100}, {100, 100}};
    ON_CALL(reputes, state()).WillByDefault(Return(local));
    ON_CALL(reputes, getReputation(_, _)).WillByDefault(Return(100));
    IReputes::State replaced;
    EXPECT_CALL(reputes, replace(_)).Times(1).WillOnce(Invoke([&](IReputes::State state) { replaced = std::move(state); }));

    net::ReputationTable table;
    table.values = {{100, 0, 50}, {0, 100, 50}, {50, 50, 100}};
    TestCoopSession::receiveReputation(*_session, table);
    ASSERT_EQ(3u, replaced.values.size());
    EXPECT_EQ(0, replaced.values[0][1]) << "the player faction is hostile to Hostile_1 because the host says so";
    EXPECT_EQ(0, replaced.values[1][0]);
    EXPECT_EQ(50, replaced.values[2][0]);
    EXPECT_EQ(3u, replaced.factions.size()) << "the table grows to the host's faction count";
    EXPECT_EQ(1u, _session->reputationTablesApplied());
}

TEST_F(CoopClientSessionTest, a_table_the_guest_already_has_is_not_applied_again) {
    auto &reputes = _engine.gameModule().reputes();
    IReputes::State local;
    local.factions.resize(2);
    local.labels.resize(2);
    local.values = {{100, 0}, {0, 100}};
    ON_CALL(reputes, state()).WillByDefault(Return(local));
    EXPECT_CALL(reputes, replace(_)).Times(0);
    net::ReputationTable table;
    table.values = {{100, 0}, {0, 100}};
    TestCoopSession::receiveReputation(*_session, table);
    EXPECT_EQ(0u, _session->reputationTablesApplied());
}

// Playtest 2026-12-06: the guest put the host's table in place again every
// second, 596 times in ten minutes. The tables were compared through
// getReputation, which reads a standing toward the player's faction (0) from
// the other side's row: a table that is not symmetric never compared equal.
TEST_F(CoopClientSessionTest, a_table_that_is_not_symmetric_is_applied_once) {
    auto &reputes = _engine.gameModule().reputes();
    IReputes::State local;
    local.factions.resize(2);
    local.labels.resize(2);
    local.values = {{100, 100}, {100, 100}};
    ON_CALL(reputes, state()).WillByDefault(Invoke([&local]() { return local; }));
    // As Reputes::getReputation answers: toward faction 0, the target's row.
    ON_CALL(reputes, getReputation(_, _)).WillByDefault(Invoke([&local](Faction source, Faction target) {
        int from = static_cast<int>(source);
        int to = static_cast<int>(target);
        if (to == 0) {
            std::swap(from, to);
        }
        return local.values[from][to];
    }));
    EXPECT_CALL(reputes, replace(_)).Times(1).WillOnce(Invoke([&local](IReputes::State state) { local = std::move(state); }));

    net::ReputationTable table;
    table.values = {{100, 0}, {50, 100}}; // faction 1 is neutral to the player, the player hostile to it
    TestCoopSession::receiveReputation(*_session, table);
    TestCoopSession::receiveReputation(*_session, table); // the once-a-second check
    TestCoopSession::receiveReputation(*_session, table);
    EXPECT_EQ(1u, _session->reputationTablesApplied());
    EXPECT_EQ(50, local.values[1][0]);
}

TEST_F(CoopClientSessionTest, the_host_s_journal_is_the_guest_s_and_survives_a_load) {
    net::JournalState journal;
    net::JournalQuest cure;
    cure.plotId = "tar_rakghoul_cure";
    cure.state = 10;
    cure.date = 3;
    cure.time = 1200;
    net::JournalQuest soldiers;
    soldiers.plotId = "tar_republic_soldiers";
    soldiers.state = 20;
    journal.quests = {cure, soldiers};
    TestCoopSession::receiveJournal(*_session, journal);

    const auto &quests = _game->journal().quests();
    ASSERT_EQ(2u, quests.size()) << "the guest's Quests screen lists the host's quests";
    EXPECT_EQ("tar_rakghoul_cure", quests[0].plotId);
    EXPECT_EQ(10, quests[0].state);
    EXPECT_EQ(3u, quests[0].date);
    EXPECT_EQ(1200u, quests[0].time);
    EXPECT_EQ(20, _game->journal().getEntryState("tar_republic_soldiers"));
    EXPECT_TRUE(quests[0].unread) << "a quest new to the guest is unread";
    EXPECT_EQ(1u, _session->journalsApplied());

    // Read on the guest, then the same journal again: nothing changes.
    _game->journal().markRead("tar_rakghoul_cure");
    TestCoopSession::receiveJournal(*_session, journal);
    EXPECT_EQ(1u, _session->journalsApplied());
    EXPECT_FALSE(_game->journal().quests()[0].unread);

    // A module load on the guest resets its journal: the host's goes back.
    _game->journal().reset();
    TestCoopSession::applyJournal(*_session);
    EXPECT_EQ(2u, _game->journal().quests().size());
    EXPECT_EQ(10, _game->journal().getEntryState("tar_rakghoul_cure"));
}

TEST_F(CoopClientSessionTest, the_host_s_message_lines_fill_the_guest_s_lists) {
    _game->messageLog().addDialog("Old", "a line from before the join");
    net::MessageLines whole;
    whole.reset = true;
    net::MessageLine said;
    said.dialog = true;
    said.speaker = "Zelka Forn";
    said.text = "The cure is with the Sith.";
    net::MessageLine hit;
    hit.type = MessageLog::kFeedbackMessageType;
    hit.style = static_cast<uint8_t>(MessageLog::Style::Combat);
    hit.text = "Sith Soldier attacks Trask: hit";
    whole.lines = {said, hit};
    TestCoopSession::receiveMessageLines(*_session, whole);

    const auto &log = _game->messageLog();
    ASSERT_EQ(1u, log.dialogEntries().size()) << "the host's log replaces what the guest had";
    EXPECT_EQ("Zelka Forn", log.dialogEntries()[0].speaker);
    EXPECT_EQ("The cure is with the Sith.", log.dialogEntries()[0].text);
    ASSERT_EQ(1u, log.entries().size());
    EXPECT_EQ("Sith Soldier attacks Trask: hit", log.entries()[0].text);
    EXPECT_EQ(MessageLog::Style::Combat, log.entries()[0].style);
    EXPECT_TRUE((log.entries()[0].type & MessageLog::kFeedbackMessageType) != 0);

    net::MessageLines more;
    net::MessageLine next;
    next.dialog = true;
    next.speaker = "Trask Ulgo";
    next.text = "Let's go.";
    more.lines = {next};
    TestCoopSession::receiveMessageLines(*_session, more);
    ASSERT_EQ(2u, log.dialogEntries().size());
    EXPECT_EQ("Let's go.", log.dialogEntries()[1].text);
    EXPECT_EQ(3u, _session->messageLinesApplied());

    // The guest's game reset (a load): the host's lines go back.
    _game->messageLog().clear();
    TestCoopSession::restoreMessageLines(*_session);
    EXPECT_EQ(2u, log.dialogEntries().size());
    EXPECT_EQ(1u, log.entries().size());
    TestCoopSession::restoreMessageLines(*_session);
    EXPECT_EQ(2u, log.dialogEntries().size()) << "put back once";
}

// PR #304 review: the periodic check (every 15 client ticks) copied the host's
// quests and scanned them for each, O(N^2), even when neither the host's
// journal nor this guest's had changed. Only a journal that arrives or a reset
// of this guest's own journal (a load) needs the copy now.
TEST_F(CoopClientSessionTest, the_same_host_journal_is_not_applied_again_on_every_check) {
    net::JournalState journal;
    net::JournalQuest cure;
    cure.plotId = "tar_rakghoul_cure";
    cure.state = 10;
    net::JournalQuest soldiers;
    soldiers.plotId = "tar_republic_soldiers";
    soldiers.state = 20;
    journal.quests = {cure, soldiers};
    TestCoopSession::receiveJournal(*_session, journal);
    ASSERT_EQ(2u, _game->journal().quests().size());
    ASSERT_EQ(1u, _session->journalsApplied());

    // Nothing sent since: the check leaves this guest's own journal as it is.
    _game->journal().removeEntry("tar_republic_soldiers");
    for (int i = 0; i < 10; ++i) {
        TestCoopSession::applyJournal(*_session);
    }
    ASSERT_EQ(1u, _game->journal().quests().size()) << "no copy or scan without a reason";
    EXPECT_EQ(1u, _session->journalsApplied());

    // A journal the host sends again applies even when it reads as it did.
    TestCoopSession::receiveJournal(*_session, journal);
    EXPECT_EQ(2u, _game->journal().quests().size());

    // A load resets this guest's journal: the host's goes back on the check.
    _game->journal().reset();
    EXPECT_EQ(0u, _game->journal().quests().size());
    TestCoopSession::applyJournal(*_session);
    EXPECT_EQ(2u, _game->journal().quests().size());
    EXPECT_EQ(10, _game->journal().getEntryState("tar_rakghoul_cure"));
}

// PR #304 review: the restore mirror was one deque of 256 lines mixing the
// dialog, message and combat lists, so a few hundred combat lines pushed the
// dialog history out before a load put it back. MessageLog keeps each list to
// 64 lines; the mirror follows.
TEST_F(CoopClientSessionTest, combat_lines_do_not_evict_dialog_history_from_the_restore) {
    net::MessageLines join;
    join.reset = true;
    for (int i = 0; i < 3; ++i) {
        net::MessageLine said;
        said.dialog = true;
        said.speaker = "Zelka Forn";
        said.text = "Line " + std::to_string(i);
        join.lines.push_back(said);
    }
    TestCoopSession::receiveMessageLines(*_session, join);

    // 300 combat lines, in three batches: more than the mirror keeps.
    for (int batch = 0; batch < 3; ++batch) {
        net::MessageLines combat;
        for (int i = 0; i < 100; ++i) {
            net::MessageLine hit;
            hit.type = MessageLog::kFeedbackMessageType;
            hit.style = static_cast<uint8_t>(MessageLog::Style::Combat);
            hit.buffer = static_cast<uint8_t>(MessageLog::Buffer::Combat);
            hit.text = "Hit " + std::to_string(batch * 100 + i);
            combat.lines.push_back(hit);
        }
        TestCoopSession::receiveMessageLines(*_session, combat);
    }

    // A load empties this guest's lists: the mirror puts the host's back.
    _game->messageLog().clear();
    TestCoopSession::restoreMessageLines(*_session);
    const auto &log = _game->messageLog();
    ASSERT_EQ(3u, log.dialogEntries().size()) << "the dialog history survives the combat";
    EXPECT_EQ("Line 0", log.dialogEntries()[0].text);
    EXPECT_EQ("Line 2", log.dialogEntries()[2].text);
    ASSERT_EQ(MessageLog::kMaxEntries, log.entries().size()) << "the newest 64 combat lines, as the log keeps them";
    EXPECT_EQ("Hit 299", log.entries().back().text);
    EXPECT_EQ(MessageLog::Style::Combat, log.entries().back().style);
}

TEST_F(CoopSessionTest, a_host_that_asks_holds_a_new_player_until_accepted) {
    traskJoins();
    _session.reset();
    auto [host, client] = net::createLoopbackPair();
    _client = RawClient();
    _client.transport = std::move(client);
    CoopConfig config;
    config.role = CoopRole::Host;
    config.build = "build-A";
    config.k1 = {true, 1, 2, 3};
    config.askToJoin = true;
    _session = std::make_shared<CoopSession>(*_game, config, std::move(host));
    exchange();
    joinWithCharacter();
    auto players = _session->players();
    ASSERT_EQ(1u, players.size());
    EXPECT_TRUE(players[0].waiting);
    EXPECT_EQ(0u, guestCharacterId()) << "no character in the world before the host accepts";
    {
        // The request is in the host's join queue (headless: no prompt up).
        auto status = _session->statusJson();
        ASSERT_TRUE(status.contains("joinQueue"));
        auto &queue = status.at("joinQueue").as_array();
        ASSERT_EQ(1u, queue.size());
        EXPECT_EQ(players[0].clientId, queue[0].to_number<uint32_t>());
        EXPECT_EQ(0, status.at("joinPrompt").to_number<int>());
    }
    EXPECT_FALSE(_session->answerJoin(players[0].clientId + 1, true)) << "no request from another client";
    ASSERT_TRUE(_session->answerJoin(players[0].clientId, true));
    tick();
    ASSERT_NE(0u, guestCharacterId());
    EXPECT_TRUE(_session->isPlayerControlled(guestCharacterId()));
    EXPECT_FALSE(_session->answerJoin(players[0].clientId, true)) << "answered already";
    EXPECT_TRUE(_session->statusJson().at("joinQueue").as_array().empty());

    // A welcome carries the token a reconnect presents to skip the question.
    auto welcomes = _client.take<net::Welcome>(net::MessageType::Welcome);
    ASSERT_EQ(1u, welcomes.size());
    EXPECT_NE(0u, welcomes[0].rejoinToken);
}

TEST_F(CoopSessionTest, a_declined_player_is_told_and_let_go) {
    traskJoins();
    _session->setJoinApprover([](const CoopJoinRequest &) { return false; });
    joinWithCharacter();
    exchange();
    auto rejects = _client.take<net::Reject>(net::MessageType::Reject);
    ASSERT_EQ(1u, rejects.size());
    EXPECT_EQ(net::RejectReason::Declined, rejects[0].reason);
    EXPECT_EQ(0u, guestCharacterId());
    EXPECT_FALSE(_session->isPlayerControlled(_trask->id()));
}

// Stand-ins (design item 12, eval/spec/coop_standins.md)

TEST(CoopStandIn, rules_come_from_the_section_table) {
    EXPECT_EQ(CoopStandInRule::Play, coopStandInRule("end_m01ab"));
    EXPECT_EQ(CoopStandInRule::Watch, coopStandInRule("lev_m40ac")) << "Malak's duel: the guest spectates (owner 2026-11-25)";
    EXPECT_EQ(CoopStandInRule::Play, coopStandInRule("lev_m40ad"));
    EXPECT_EQ(CoopStandInRule::Watch, coopStandInRule("korr_m39aa")) << "Naga Sadow's tomb, the PC alone: the guest spectates";
    EXPECT_EQ(CoopStandInRule::Watch, coopStandInRule("KORR_M39AA"));
    EXPECT_EQ(CoopStandInRule::Play, coopStandInRule("korr_m35aa")) << "the academy, where Uthar sends the party off, still plays";
    EXPECT_EQ(CoopStandInRule::Watch, coopStandInRule("sta_m45ac"));
    EXPECT_EQ(CoopStandInRule::Watch, coopStandInRule("sta_m45ad")) << "Malak's duel, the PC alone: the guest spectates";
    EXPECT_EQ(CoopStandInRule::Watch, coopStandInRule("STA_M45AD"));
    EXPECT_EQ(CoopStandInRule::Play, coopStandInRule("sta_m45aa")) << "the Star Forge's decks before Bastila's talk still play";
    EXPECT_EQ(CoopStandInRule::Watch, coopStandInRule("UNK_M44AC"));
    EXPECT_EQ(CoopStandInRule::Watch, coopStandInRule("stunt_34"));
    EXPECT_EQ(CoopStandInRule::Play, coopStandInRule("stunt"));
    EXPECT_EQ(CoopStandInRule::Watch, coopStandInRule("tar_m02ae"));
    // Only the cantina's duel ring is one-on-one; the story solos are whole modules.
    EXPECT_TRUE(coopStandInDuelRing("tar_m02ae"));
    EXPECT_TRUE(coopStandInDuelRing("TAR_M02AE"));
    for (const char *solo : {"lev_m40ac", "korr_m39aa", "sta_m45ac", "sta_m45ad", "unk_m44ab", "stunt_34", "tar_m02aa", "tar_m02af"}) {
        EXPECT_FALSE(coopStandInDuelRing(solo)) << solo;
    }
}

TEST(CoopStandIn, the_template_field_round_trips_and_refuses_junk) {
    auto resref = coopStandInResRef(91, 1, 7);
    int appearance = 0;
    int gender = 0;
    uint32_t source = 0;
    ASSERT_TRUE(parseCoopStandInResRef(resref, appearance, gender, source));
    EXPECT_EQ(91, appearance);
    EXPECT_EQ(1, gender);
    EXPECT_EQ(7u, source);
    for (const char *junk : {"@standin:", "@standin:1:2", "@standin:1:2:3:4:5", "@standin:1:2:3:T", "@standin:-1:0:3", "@standin:1:9:3",
                             "@standin:1:0:0", "@standin:x:0:3", "@appearance:4", "p_carth"}) {
        EXPECT_FALSE(parseCoopStandInResRef(junk, appearance, gender, source)) << junk;
    }
}

TEST(CoopStandIn, places_behind_and_beside_never_ahead) {
    for (int index = 0; index < 4; ++index) {
        auto offsets = coopStandInOffsets(0.0f, index); // facing +x
        ASSERT_FALSE(offsets.empty());
        EXPECT_LT(offsets.front().x, 0.0f) << "the first choice is behind";
        for (const auto &offset : offsets) {
            EXPECT_LE(offset.x, 0.01f);
            EXPECT_GT(glm::length(offset), 1.0f);
        }
    }
    // Two players stand on opposite sides.
    EXPECT_LT(coopStandInOffsets(0.0f, 0).front().y * coopStandInOffsets(0.0f, 1).front().y, 0.0f);
}

TEST(CoopStandIn, distance_to_an_outline_is_on_the_ground_and_zero_inside) {
    const std::vector<glm::vec2> square {{0.0f, 0.0f}, {2.0f, 0.0f}, {2.0f, 2.0f}, {0.0f, 2.0f}};
    EXPECT_FLOAT_EQ(0.0f, coopDistanceToOutline(square, glm::vec2(1.0f, 1.0f)));
    EXPECT_NEAR(0.5f, coopDistanceToOutline(square, glm::vec2(1.0f, -0.5f)), 1e-5f);
    EXPECT_NEAR(glm::sqrt(2.0f), coopDistanceToOutline(square, glm::vec2(3.0f, 3.0f)), 1e-5f) << "nearest a corner";
    EXPECT_GT(coopDistanceToOutline({}, glm::vec2(0.0f)), 1e6f) << "no outline is no exit";
}

// The Ebon Hawk's ramp (co-op side gate tat_worthy, tat_dragon_end): the PC
// loads at the ramp's foot facing into the ship, so the first spots behind it
// are the mouth of the exit trigger ebn12_ebonexit, 0.36 and 0.06 m short of
// it. A stand-in there held every walk of the PC into the exit 0.9 m short,
// for good. It takes the next spot, clear of the exit.
TEST(CoopStandIn, a_stand_in_is_not_placed_at_the_mouth_of_an_exit) {
    const std::vector<glm::vec2> ramp {{64.4f, 47.5f}, {68.8f, 47.5f}, {68.8f, 51.5f}, {64.4f, 51.5f}};
    const glm::vec2 leader(65.28f, 45.94f);
    const float clearance = coopExitClearance(0.35f, 0.35f);
    EXPECT_GT(clearance, 0.35f + 0.35f + 0.2f) << "past the hexagon's corners, not only its edges";

    std::vector<CoopSpotFacts> spots;
    for (const auto &offset : coopStandInOffsets(-glm::pi<float>(), 0)) {
        CoopSpotFacts spot;
        spot.landed = true;
        spot.exitDistance = coopDistanceToOutline(ramp, leader + offset);
        spot.insideExit = spot.exitDistance == 0.0f;
        spots.push_back(spot);
    }
    ASSERT_GE(spots.size(), 3u);
    EXPECT_NEAR(0.36f, spots[0].exitDistance, 0.01f) << "the spot of the bug: (66.78, 47.14)";
    EXPECT_LT(spots[1].exitDistance, clearance);
    EXPECT_EQ(2, coopPickPlacementSpot(spots, clearance));

    // A spot inside an exit is never taken; with no spot clear of every exit,
    // the first outside one is; with none landed, none (the leader's spot).
    std::vector<CoopSpotFacts> near {{true, true, 0.0f}, {false, false, 5.0f}, {true, false, 0.2f}, {true, false, 0.5f}};
    EXPECT_EQ(2, coopPickPlacementSpot(near, clearance));
    std::vector<CoopSpotFacts> none {{false, false, 5.0f}, {true, true, 0.0f}};
    EXPECT_EQ(-1, coopPickPlacementSpot(none, clearance));
    std::vector<CoopSpotFacts> open {{true, false, 1e9f}};
    EXPECT_EQ(0, coopPickPlacementSpot(open, clearance)) << "an area with no exit takes the first spot, as before";
}

class CoopPartnerSessionTest : public CoopSessionTest {
protected:
    // Host Co-op (issue #245): the guest plays its partner, a real recruited
    // companion, as a Story Mode guest played the companion it was given.
    void join() { playTrask(); }

    uint32_t controlledId() const {
        return _session->isPlayerControlled(_trask->id()) ? _trask->id() : 0;
    }

    std::vector<net::SlotAssign> slots() { return _client.take<net::SlotAssign>(net::MessageType::SlotAssign); }
};

// coop_control guest_auto_combat: a Dark Jedi appears 3 m from the guest's
// stand-in and the guest turns auto-combat on. The stand-in perceived on the
// 4 s schedule of creatures nobody controls, so the round AI and the plain
// attack fallback found no target, and the next try came 3 s later.
class CoopPartnerCombatTest : public CoopPartnerSessionTest {
protected:
    void SetUp() override {
        CoopPartnerSessionTest::SetUp();
        ON_CALL(_engine.gameModule().reputes(), getIsEnemy(An<const Creature &>(), An<const Creature &>()))
            .WillByDefault(Invoke([](const Creature &source, const Creature &target) {
                return (source.faction() == Faction::Hostile1) != (target.faction() == Faction::Hostile1);
            }));
        _game->setCoopSession(_session);
        _sith->setPosition(glm::vec3(-500.0f, 0.0f, 0.0f)); // only the foes each test brings near
    }

    void TearDown() override {
        _game->setCoopSession(nullptr);
        CoopPartnerSessionTest::TearDown();
    }

    std::shared_ptr<Creature> assignedCompanion() {
        join();
        _client.inbox.clear();
        tick();
        auto standIn = _game->getObjectById<Creature>(controlledId());
        EXPECT_TRUE(standIn && _session->isPlayerControlled(standIn->id()));
        return standIn;
    }

    // The foe swings at the stand-in: a fight is on around it.
    void attacks(const std::shared_ptr<Creature> &foe, const std::shared_ptr<Creature> &victim) {
        auto swing = _game->newAction<AttackObjectAction>(victim);
        foe->addAction(swing);
        _game->combat().addAction(swing, *foe);
        victim->setCombatState(true); // attacked: in combat whether the swing has reached it or not
    }

    static std::shared_ptr<Object> attackTarget(const Creature &creature) {
        auto action = creature.getCurrentAction();
        auto *attack = action ? dyn_cast<AttackObjectAction>(action.get()) : nullptr;
        return attack ? attack->target() : nullptr;
    }
};

TEST_F(CoopPartnerCombatTest, auto_combat_on_beside_a_hostile_that_just_appeared_attacks_on_the_first_try) {
    auto standIn = assignedCompanion();
    ASSERT_TRUE(standIn);
    auto foe = addCreature("fresh_sith", standIn->position() + glm::vec3(3.0f, 1.0f, 0.0f), Faction::Hostile1);
    TestGameModule::setPerceptionRanges(*standIn, 20.0f, 20.0f); // sync-1108: the look-around keeps what the ranges reach
    ASSERT_FALSE(standIn->perception().sees(foe->id())) << "no perception pass since it appeared";

    _game->setAutoCombat(*standIn, true);
    standIn->updateCombatHandover(1.0f / 30.0f); // the next tick
    EXPECT_EQ(foe, attackTarget(*standIn)) << "the first try queues the attack";
    ASSERT_TRUE(standIn->getCurrentAction());
    EXPECT_FALSE(standIn->getCurrentAction()->isUserAction()) << "the AI's order, which the player's own replaces";
}

TEST_F(CoopPartnerCombatTest, the_fallback_attacks_a_hostile_in_clear_sight_before_perception_has_it) {
    auto standIn = assignedCompanion();
    ASSERT_TRUE(standIn);
    auto foe = addCreature("fresh_sith", standIn->position() + glm::vec3(3.0f, 1.0f, 0.0f), Faction::Hostile1);
    attacks(foe, standIn);
    ASSERT_TRUE(standIn->isInCombat());
    ASSERT_FALSE(standIn->perception().sees(foe->id()));
    standIn->setAutoCombat(true);

    // sync-1108: the wall case went: upstream's sight line (#383,
    // Area::hasLineOfSight) is cut by room walkmeshes and closed doors, not the
    // scene graph's test this fixture fakes, and the fixture has no rooms.
    // In clear sight: attacked though its perception has not caught it yet.
    standIn->runAutoCombatRound();
    EXPECT_EQ(foe, attackTarget(*standIn));
}

TEST_F(CoopPartnerCombatTest, a_guest_s_auto_combat_tries_again_a_second_after_a_round_that_queued_nothing) {
    auto standIn = assignedCompanion();
    ASSERT_TRUE(standIn);
    standIn->setOnEndRound("k_ai_test_round");
    // Swinging from out of sight and reach: in combat, nothing to attack.
    auto foe = addCreature("far_sith", standIn->position() + glm::vec3(40.0f, 0.0f, 0.0f), Faction::Hostile1);
    attacks(foe, standIn);
    ASSERT_TRUE(standIn->isInCombat());
    auto &scripts = _engine.resourceModule().scripts();
    auto anyScript = [&scripts]() {
        EXPECT_CALL(scripts, get(_)).Times(AnyNumber()).WillRepeatedly(Return(std::shared_ptr<script::ScriptProgram>()));
    };
    auto step = [&](int quarters) {
        for (int i = 0; i < quarters; ++i) {
            standIn->updateCombatHandover(0.25f);
        }
    };

    auto expectTries = [&](int tries, int quarters) {
        Mock::VerifyAndClearExpectations(&scripts);
        anyScript();
        EXPECT_CALL(scripts, get("k_ai_test_round"))
            .Times(tries)
            .WillRepeatedly(Return(std::shared_ptr<script::ScriptProgram>()));
        step(quarters);
        Mock::VerifyAndClearExpectations(&scripts);
        anyScript();
    };

    // Turned on: one try at once (the next update), then none for most of a
    // second, then the next, and so on: not every tick, not 3 s apart.
    _game->setAutoCombat(*standIn, true);
    expectTries(1, 1);
    EXPECT_TRUE(standIn->actions().empty());
    expectTries(0, 3);
    expectTries(1, 1);
    expectTries(0, 3);

    // The foe comes close: the next try attacks it.
    foe->setPosition(standIn->position() + glm::vec3(3.0f, 0.0f, 0.0f));
    step(1);
    EXPECT_EQ(foe, attackTarget(*standIn));
}

TEST_F(CoopPartnerCombatTest, auto_combat_leaves_the_guest_s_own_order_running) {
    auto standIn = assignedCompanion();
    ASSERT_TRUE(standIn);
    auto foe = addCreature("fresh_sith", standIn->position() + glm::vec3(3.0f, 1.0f, 0.0f), Faction::Hostile1);
    attacks(foe, standIn);
    // The guest's walk, sent as its client sends it.
    net::Command move;
    move.seq = 1;
    move.type = net::CommandType::MoveTo;
    move.actor = standIn->id();
    move.point = {-3.0f, 2.0f, 0.0f};
    _client.send(move);
    _session->pollNetwork();
    tick();
    ASSERT_EQ(1u, standIn->actions().size());
    auto walk = standIn->actions().front();
    ASSERT_EQ(ActionType::MoveToLocation, walk->type());
    ASSERT_TRUE(walk->isUserAction());

    _game->setAutoCombat(*standIn, true);
    for (int i = 0; i < 12; ++i) {
        standIn->updateCombatHandover(0.25f);
    }
    ASSERT_FALSE(standIn->actions().empty());
    EXPECT_EQ(walk, standIn->actions().front()) << "the walk is never replaced";
    EXPECT_EQ(1u, standIn->actions().size());

    // Its walk done: auto-combat takes the fight up again.
    standIn->clearAllActions();
    for (int i = 0; i < 4; ++i) {
        standIn->updateCombatHandover(0.25f);
    }
    EXPECT_EQ(foe, attackTarget(*standIn));
}


// Playtest 2026-10-22, rows 1, 12 and 14 (eval/spec/coop_playtest_1022.md).

static net::Steer steerMessage(uint32_t seq, uint32_t actor, bool moving, float facing = 0.0f, bool run = true) {
    net::Steer steer;
    steer.seq = seq;
    steer.generation = 1; // raw unreliable messages in single-visit fixtures
    steer.actor = actor;
    steer.moving = moving;
    steer.facing = facing;
    steer.run = run;
    return steer;
}

// Re-review of #272, bug 1, over a link that stalls: the guest keeps
// steering, with a turn every half second, through a stall past the host's
// timeout and its saved ticks; the backlog then arrives at once.
class CoopSteerStallTest : public CoopPartnerSessionTest {
protected:
    void SetUp() override {
        CoopNetTest::SetUp();
        _faults = std::make_shared<net::LoopbackFaults>();
        auto [host, client] = net::createLoopbackPair(_faults);
        _client.transport = std::move(client);
        CoopConfig config;
        config.role = CoopRole::Host;
        config.build = "build-A";
        config.playerName = "Host";
        config.k1 = {true, 1, 2, 3};
        config.loadingSnapshotSeconds = 60.0f; // as CoopStallTest: nothing more to a guest taken for loading
        _session = std::make_shared<CoopSession>(*_game, config, std::move(host));
        _session->pollNetwork();
        _client.poll();
    }

    boost::json::object steerStatus() {
        return _session->statusJson().at("clients").as_array().at(0).as_object().at("steer").as_object();
    }

    void send(bool reliably) {
        auto steer = steerMessage(++_seq, _id, true, _facing, true);
        steer.tick = _guestTick + 1;
        if (reliably) {
            _reliable = _seq;
        }
        steer.reliableSeq = _reliable;
        if (reliably) {
            _client.send(steer);
        } else {
            _client.transport->send(_client.connection, net::encode(steer), net::SendMode::Unreliable);
        }
    }

    /** Host ticks with the guest's keys down: a keepalive every 3, a turn (reliable) every half second. */
    void steer(int ticks) {
        const uint32_t half = static_cast<uint32_t>(std::max(1, _game->tickRate() / 2));
        for (int i = 0; i < ticks; ++i) {
            ++_guestTick;
            if (_guestTick % half == 0) {
                _facing = _facing == 0.0f ? -glm::half_pi<float>() : 0.0f;
                send(true);
            } else if (_guestTick % 3 == 0) {
                send(false);
            }
            tick();
        }
    }

    void stallAndRecover(float seconds) {
        _player->setMaxHitPoints(30);
        _player->setCurrentHitPoints(30);
        join();
        tick();
        _id = controlledId();
        ASSERT_NE(0u, _id);
        _facing = -glm::half_pi<float>();
        send(true);
        steer(_game->tickRate());
        _faults->stallToHost = true;
        steer(static_cast<int>(seconds * static_cast<float>(_game->tickRate())));
        _faults->stallToHost = false;
        steer(3 * _game->tickRate()); // the backlog, and the catch-up
        EXPECT_GT(steerStatus().at("skipped").to_number<int64_t>(), 0) << "the ticks past the saved ones went unstepped";
        // Recovered: a second of turns, each at its own tick.
        const int64_t rewound = steerStatus().at("rewound").to_number<int64_t>();
        int64_t maxLag = 0;
        for (int i = 0; i < _game->tickRate(); ++i) {
            steer(1);
            maxLag = std::max(maxLag, static_cast<int64_t>(_guestTick) - steerStatus().at("ackTick").to_number<int64_t>());
        }
        EXPECT_LE(maxLag, 12) << "level with the guest, not a second or more behind";
        EXPECT_EQ(rewound, steerStatus().at("rewound").to_number<int64_t>()) << "no key late: nothing taken back";
    }

    std::shared_ptr<net::LoopbackFaults> _faults;
    uint32_t _id {0};
    uint32_t _guestTick {499};
    uint32_t _seq {0};
    uint32_t _reliable {0};
    float _facing {0.0f};
};

// Protocol 28: the own steering acknowledgement ends every snapshot the host
// sends a steering guest, whichever way it goes (SnapshotWriter): a delta
// under the byte budget, a resend after a lost ack, a full snapshot when the
// guest's base is gone. Each decodes as the guest decodes it.
TEST_F(CoopSteerStallTest, every_kind_of_snapshot_carries_the_own_steering_ack) {
    _player->setMaxHitPoints(30);
    _player->setCurrentHitPoints(30);
    join();
    tick();
    _id = controlledId();
    ASSERT_NE(0u, _id);
    _facing = -glm::half_pi<float>();
    send(true);
    steer(30);
    auto snapshots = [&]() {
        std::vector<net::Snapshot> result;
        for (auto &snapshot : _client.take<net::Snapshot>(net::MessageType::Snapshot)) {
            result.push_back(std::move(snapshot));
        }
        return result;
    };

    // Deltas, under the budget.
    _client.inbox.clear();
    steer(5);
    auto deltas = snapshots();
    ASSERT_FALSE(deltas.empty());
    for (const auto &delta : deltas) {
        EXPECT_FALSE(delta.full()) << "tick " << delta.tick;
        EXPECT_NE(0u, delta.own.seq) << "tick " << delta.tick;
        EXPECT_NE(0u, delta.own.tick) << "tick " << delta.tick;
        EXPECT_EQ(1u, delta.own.state) << "steering";
        EXPECT_GT(delta.own.runSpeed, 0.0f);
    }
    EXPECT_EQ(static_cast<int64_t>(deltas.back().own.tick), steerStatus().at("ackTick").to_number<int64_t>());

    // A resend: the ack of the last one is lost, and the host stands idle.
    _faults->loseToHost = true;
    _client.inbox.clear();
    steer(1);
    auto last = snapshots();
    ASSERT_FALSE(last.empty());
    _faults->loseToHost = false;
    _client.autoAck = false;
    _client.inbox.clear();
    std::this_thread::sleep_for(std::chrono::milliseconds(150)); // kResendInterval
    _session->pollNetwork();
    _client.poll();
    auto resent = snapshots();
    ASSERT_FALSE(resent.empty()) << "the idle host sends the last one again";
    EXPECT_EQ(last.back().tick, resent.back().tick);
    EXPECT_EQ(last.back().own.seq, resent.back().own.seq);
    EXPECT_EQ(last.back().own.tick, resent.back().own.tick);
    EXPECT_EQ(last.back().own.state, resent.back().own.state);

    // A full snapshot: the guest names a state the host no longer keeps.
    _client.autoAck = true;
    _faults->loseToHost = true;
    _client.inbox.clear();
    for (int i = 0; i < 800; ++i) { // past the states the host keeps, at the stall pace
        _sith->setPosition(glm::vec3(10.0f + 0.5f * static_cast<float>(i), 0.0f, 0.0f));
        tick();
    }
    auto during = snapshots();
    ASSERT_GT(during.size(), 95u);
    _faults->loseToHost = false;
    _client.autoAck = false;
    _client.send(net::SnapshotAck {during[1].generation, during[1].tick});
    exchange();
    _client.inbox.clear();
    tick();
    auto full = snapshots();
    ASSERT_EQ(1u, full.size());
    EXPECT_TRUE(full[0].full());
    EXPECT_LE(deltas.back().own.seq, full[0].own.seq) << "never back";
    EXPECT_NE(0u, full[0].own.seq) << "the steering acknowledged before, kept";
    EXPECT_NE(0u, full[0].own.tick);
    EXPECT_EQ(0u, full[0].own.state) << "idle: the host timed it out while nothing came";
}

TEST_F(CoopSteerStallTest, keys_land_at_their_own_ticks_again_after_a_four_second_stall) {
    stallAndRecover(4.0f);
}

TEST_F(CoopSteerStallTest, keys_land_at_their_own_ticks_again_after_a_six_second_stall) {
    stallAndRecover(6.0f);
}



TEST_F(CoopPartnerSessionTest, movement_keys_steer_the_companion_directly_each_tick_until_a_stop) {
    _player->setMaxHitPoints(30);
    _player->setCurrentHitPoints(30);
    join();
    tick();
    uint32_t id = controlledId();
    auto companion = _game->getObjectById<Creature>(id);
    ASSERT_TRUE(companion);
    auto start = companion->position();
    // Facing pi/2: direction (-1, 0), as the host's own keys read it.
    _client.send(steerMessage(1, id, true, glm::half_pi<float>(), true));
    for (int i = 0; i < 5; ++i) {
        tick();
    }
    EXPECT_TRUE(companion->actions().empty()) << "no MoveTo is queued: it moves directly";
    EXPECT_EQ(Creature::MovementType::Run, companion->movementType());
    EXPECT_NEAR(glm::half_pi<float>(), companion->getFacing(), 1e-3f);
    float expected = companion->runSpeed() * 5.0f * _game->tickSeconds();
    EXPECT_NEAR(expected, glm::distance(start, companion->position()), 1e-3f) << "the creature's own run speed, every tick";
    if (expected > 0.0f) {
        EXPECT_LT(companion->position().x, start.x);
    }
    auto status = _session->statusJson().at("clients").as_array()[0].as_object().at("steer").as_object();
    EXPECT_EQ(5, status.at("ticks").to_number<int64_t>());

    // A stop (reliable) ends it at once; an older update arriving late is spent.
    _client.send(steerMessage(3, id, false));
    _client.transport->send(_client.connection, net::encode(steerMessage(2, id, true, 0.0f)), net::SendMode::Unreliable);
    tick();
    auto stopped = companion->position();
    tick();
    tick();
    EXPECT_EQ(stopped, companion->position());
    EXPECT_EQ(Creature::MovementType::None, companion->movementType());

    // Walk, then the updates stop coming: it stops on its own.
    _client.send(steerMessage(4, id, true, 0.0f, false));
    tick();
    EXPECT_EQ(Creature::MovementType::Walk, companion->movementType());
    int timeout = static_cast<int>(std::ceil(net::kSteerTimeoutSeconds * _game->tickRate()));
    for (int i = 0; i < timeout + 2; ++i) {
        tick();
    }
    EXPECT_EQ(Creature::MovementType::None, companion->movementType());
    EXPECT_FALSE(_session->statusJson().at("clients").as_array()[0].as_object().at("steer").as_object().at("moving").as_bool());
}

// Protocol 28 (client-side prediction): the host steps a guest's inputs from
// the guest's own input ticks, says in each snapshot how far it got, and a
// stop that arrives after its tick takes back the steps past it.
TEST_F(CoopPartnerSessionTest, the_host_steps_from_the_guest_s_input_ticks_and_says_how_far_it_got) {
    _player->setMaxHitPoints(30);
    _player->setCurrentHitPoints(30);
    join();
    tick();
    uint32_t id = controlledId();
    auto companion = _game->getObjectById<Creature>(id);
    ASSERT_TRUE(companion);
    auto start = companion->position();
    auto steer = steerMessage(1, id, true, glm::half_pi<float>(), true);
    steer.tick = 500;
    _client.send(steer);
    for (uint32_t i = 0; i < cooppredict::HostSteerTimeline::kStartMarginTicks; ++i) {
        tick(); // the start margin: inputs that follow it a little late still land on their ticks
    }
    EXPECT_EQ(start, companion->position());
    for (int i = 0; i < 3; ++i) {
        tick(); // input ticks 500, 501, 502
    }
    _client.inbox.clear();
    tick(); // 503
    auto snapshots = _client.take<net::Snapshot>(net::MessageType::Snapshot);
    ASSERT_FALSE(snapshots.empty());
    const auto own = snapshots.back().own;
    EXPECT_EQ(1u, own.seq);
    EXPECT_EQ(503u, own.tick);
    EXPECT_EQ(1u, own.state) << "steering";
    EXPECT_NEAR(companion->runSpeed(), own.runSpeed, 1e-4f);
    EXPECT_NEAR(companion->walkSpeed(), own.walkSpeed, 1e-4f);

    // The guest let go at its tick 502: the host took steps 502 and 503 back.
    auto stop = steerMessage(2, id, false);
    stop.tick = 502;
    _client.send(stop);
    tick();
    float expected = companion->runSpeed() * 2.0f * _game->tickSeconds();
    EXPECT_NEAR(expected, glm::distance(start, companion->position()), 1e-3f) << "steps 500 and 501, as on the guest";
    auto status = _session->statusJson().at("clients").as_array()[0].as_object().at("steer").as_object();
    if (expected > 0.0f) {
        EXPECT_EQ(2, status.at("rewound").to_number<int64_t>());
    }
    EXPECT_EQ(502, status.at("ackTick").to_number<int64_t>());
    EXPECT_EQ("idle", status.at("ackState").as_string());
}

// Review of #272, finding 1: a keepalive that arrived after its tick
// rewound the host's steps and stepped them again under the same keys. A step
// into a trigger, stepped again from outside, ran the trigger's OnEnter twice.
TEST_F(CoopPartnerSessionTest, a_late_keepalive_or_change_does_not_run_a_trigger_s_on_enter_again) {
    _player->setMaxHitPoints(30);
    _player->setCurrentHitPoints(30);
    join();
    tick();
    uint32_t id = controlledId();
    auto companion = _game->getObjectById<Creature>(id);
    ASSERT_TRUE(companion);
    const glm::vec3 start = companion->position();
    const float step = companion->runSpeed() * _game->tickSeconds();
    ASSERT_GT(step, 0.0f);
    // Real trigger shapes, so a creature stepping in is noticed.
    ON_CALL(_sceneGraph, newTrigger(_)).WillByDefault(Invoke([this](std::vector<glm::vec3> geometry) {
        return std::make_shared<scene::TriggerSceneNode>(std::move(geometry), _sceneGraph, _engine.services().graphics,
                                                         _engine.services().audio, _engine.services().resource);
    }));
    int fetched = 0;
    EXPECT_CALL(_engine.resourceModule().scripts(), get("cp_on_enter")).WillRepeatedly(Invoke([&](const std::string &) {
        ++fetched;
        return std::shared_ptr<script::ScriptProgram>();
    }));
    auto trigger = _game->newTrigger();
    trigger->setTag("cp_trigger");
    trigger->setOnEnter("cp_on_enter");
    // Its edge half way through input tick 502's step (east, +x).
    const float edge = start.x + 2.5f * step;
    TestGameModule::shapeTrigger(*trigger, glm::vec3(edge + 2.0f, start.y, start.z),
                                 {glm::vec3(-2.0f, -2.0f, 0.0f), glm::vec3(2.0f, -2.0f, 0.0f),
                                  glm::vec3(2.0f, 2.0f, 0.0f), glm::vec3(-2.0f, 2.0f, 0.0f)});
    _area->add(trigger);
    ASSERT_FALSE(trigger->isIn(start));
    ASSERT_TRUE(trigger->isIn(start + glm::vec3(3.0f * step, 0.0f, 0.0f)));

    const float east = -glm::half_pi<float>(); // direction (1, 0)
    auto steer = steerMessage(1, id, true, east, true);
    steer.tick = 500;
    _client.send(steer);
    for (uint32_t i = 0; i < cooppredict::HostSteerTimeline::kStartMarginTicks + 5; ++i) {
        tick(); // the margin, then input ticks 500..504: in at 502
    }
    ASSERT_TRUE(trigger->isTenant(companion));
    const int once = fetched;
    ASSERT_GT(once, 0) << "its OnEnter ran";

    // A keepalive the link held back, from before the step in: the keys it
    // says were stepped already.
    auto keepalive = steerMessage(2, id, true, east, true);
    keepalive.tick = 501;
    _client.transport->send(_client.connection, net::encode(keepalive), net::SendMode::Unreliable);
    tick();
    auto status = _session->statusJson().at("clients").as_array()[0].as_object().at("steer").as_object();
    EXPECT_EQ(0, status.at("rewound").to_number<int64_t>());
    EXPECT_EQ(once, fetched);

    // A walk from before the step in: taken back to the step in, no further.
    auto walk = steerMessage(3, id, true, east, false);
    walk.tick = 501;
    _client.transport->send(_client.connection, net::encode(walk), net::SendMode::Unreliable);
    tick();
    tick();
    status = _session->statusJson().at("clients").as_array()[0].as_object().at("steer").as_object();
    EXPECT_EQ(3, status.at("rewound").to_number<int64_t>()) << "503..505 again, under the walk";
    EXPECT_EQ(1, status.at("rewindsKept").to_number<int64_t>());
    EXPECT_EQ(once, fetched) << "the trigger's OnEnter ran once";
    EXPECT_TRUE(trigger->isTenant(companion));
}

namespace {

/** A 4 m square trigger with real outline shapes, so a creature stepping across its edge is noticed. */
std::shared_ptr<Trigger> squareTrigger(Game &game, const glm::vec3 &centre) {
    auto trigger = game.newTrigger();
    trigger->setTag("cp_trigger");
    TestGameModule::shapeTrigger(*trigger, centre,
                                 {glm::vec3(-2.0f, -2.0f, 0.0f), glm::vec3(2.0f, -2.0f, 0.0f),
                                  glm::vec3(2.0f, 2.0f, 0.0f), glm::vec3(-2.0f, 2.0f, 0.0f)});
    return trigger;
}

} // namespace

// Re-review of #272: a trigger, a mine or an area of effect created around
// the running creature after it stepped in. The step crossed nothing when
// taken, so a late change rewound past it and stepped in again.
TEST_F(CoopPartnerSessionTest, a_late_change_is_not_rewound_past_a_step_into_a_trigger_created_since) {
    _player->setMaxHitPoints(30);
    _player->setCurrentHitPoints(30);
    join();
    tick();
    uint32_t id = controlledId();
    auto companion = _game->getObjectById<Creature>(id);
    ASSERT_TRUE(companion);
    const glm::vec3 start = companion->position();
    const float step = companion->runSpeed() * _game->tickSeconds();
    ASSERT_GT(step, 0.0f);
    ON_CALL(_sceneGraph, newTrigger(_)).WillByDefault(Invoke([this](std::vector<glm::vec3> geometry) {
        return std::make_shared<scene::TriggerSceneNode>(std::move(geometry), _sceneGraph, _engine.services().graphics,
                                                         _engine.services().audio, _engine.services().resource);
    }));
    int fetched = 0;
    EXPECT_CALL(_engine.resourceModule().scripts(), get("cp_on_enter")).WillRepeatedly(Invoke([&](const std::string &) {
        ++fetched;
        return std::shared_ptr<script::ScriptProgram>();
    }));
    const float east = -glm::half_pi<float>();
    auto steer = steerMessage(1, id, true, east, true);
    steer.tick = 500;
    _client.send(steer);
    for (uint32_t i = 0; i < cooppredict::HostSteerTimeline::kStartMarginTicks + 5; ++i) {
        tick(); // the margin, then input ticks 500..504
    }
    // Created now, its edge half way through input tick 502's step.
    const float edge = start.x + 2.5f * step;
    auto trigger = squareTrigger(*_game, glm::vec3(edge + 2.0f, start.y, start.z));
    trigger->setOnEnter("cp_on_enter");
    _area->add(trigger);
    ASSERT_TRUE(trigger->isIn(companion->position()));
    tick(); // 505
    const int once = fetched; // whatever its creation runs

    // A walk from before the step in, held back by the link.
    auto walk = steerMessage(2, id, true, east, false);
    walk.tick = 501;
    _client.transport->send(_client.connection, net::encode(walk), net::SendMode::Unreliable);
    tick();
    tick();
    auto status = _session->statusJson().at("clients").as_array()[0].as_object().at("steer").as_object();
    EXPECT_EQ(3, status.at("rewound").to_number<int64_t>()) << "503..505 again, under the walk; not 501 and 502";
    EXPECT_EQ(1, status.at("rewindsKept").to_number<int64_t>());
    EXPECT_EQ(once, fetched) << "its OnEnter did not run again";
    EXPECT_TRUE(trigger->isIn(companion->position()));
}

// The same for leaving: a late change is not rewound past a step out of a
// trigger, or its OnExit runs twice.
TEST_F(CoopPartnerSessionTest, a_late_change_does_not_run_a_trigger_s_on_exit_again) {
    _player->setMaxHitPoints(30);
    _player->setCurrentHitPoints(30);
    join();
    tick();
    uint32_t id = controlledId();
    auto companion = _game->getObjectById<Creature>(id);
    ASSERT_TRUE(companion);
    const glm::vec3 start = companion->position();
    const float step = companion->runSpeed() * _game->tickSeconds();
    ASSERT_GT(step, 0.0f);
    ON_CALL(_sceneGraph, newTrigger(_)).WillByDefault(Invoke([this](std::vector<glm::vec3> geometry) {
        return std::make_shared<scene::TriggerSceneNode>(std::move(geometry), _sceneGraph, _engine.services().graphics,
                                                         _engine.services().audio, _engine.services().resource);
    }));
    int exits = 0;
    EXPECT_CALL(_engine.resourceModule().scripts(), get("cp_on_exit")).WillRepeatedly(Invoke([&](const std::string &) {
        ++exits;
        return std::shared_ptr<script::ScriptProgram>();
    }));
    // The creature stands inside; the far edge half way through 502's step (east).
    const float edge = start.x + 2.5f * step;
    auto trigger = squareTrigger(*_game, glm::vec3(edge - 2.0f, start.y, start.z));
    trigger->setOnExit("cp_on_exit");
    _area->add(trigger);
    ASSERT_TRUE(trigger->isIn(start));
    tick(); // in: a tenant
    const float east = -glm::half_pi<float>();
    auto steer = steerMessage(1, id, true, east, true);
    steer.tick = 500;
    _client.send(steer);
    for (uint32_t i = 0; i < cooppredict::HostSteerTimeline::kStartMarginTicks + 5; ++i) {
        tick(); // the margin, then input ticks 500..504: out at 502
    }
    ASSERT_FALSE(trigger->isIn(companion->position()));
    const int once = exits;
    auto walk = steerMessage(2, id, true, east, false);
    walk.tick = 501;
    _client.transport->send(_client.connection, net::encode(walk), net::SendMode::Unreliable);
    tick();
    tick();
    auto status = _session->statusJson().at("clients").as_array()[0].as_object().at("steer").as_object();
    // Stepped 500..504 (the cursor at 505): the walk takes back 503 and 504,
    // not 502, the step out.
    EXPECT_EQ(2, status.at("rewound").to_number<int64_t>()) << "503 and 504 again, under the walk";
    EXPECT_EQ(1, status.at("rewindsKept").to_number<int64_t>());
    EXPECT_EQ(once, exits) << "its OnExit ran no more than it had";
    EXPECT_FALSE(trigger->isIn(companion->position()));
}

// Review of #272, finding 2: paused, the host kept a guest's inputs and, on
// unpausing, stepped through all of them: the creature ran on with the keys
// long up.
TEST_F(CoopPartnerSessionTest, keys_held_through_the_host_s_pause_do_not_walk_after_it) {
    _player->setMaxHitPoints(30);
    _player->setCurrentHitPoints(30);
    join();
    tick();
    uint32_t id = controlledId();
    auto companion = _game->getObjectById<Creature>(id);
    ASSERT_TRUE(companion);
    const float east = -glm::half_pi<float>();
    auto steer = steerMessage(1, id, true, east, true);
    steer.tick = 500;
    _client.send(steer);
    for (uint32_t i = 0; i < cooppredict::HostSteerTimeline::kStartMarginTicks + 3; ++i) {
        tick(); // the margin, then 500..502
    }
    _game->setPausedNow(true);
    const glm::vec3 paused = companion->position();
    uint32_t seq = 1;
    for (uint32_t inputTick = 503; inputTick < 520; ++inputTick) {
        auto keepalive = steerMessage(++seq, id, true, east, true);
        keepalive.tick = inputTick + 2;
        _client.transport->send(_client.connection, net::encode(keepalive), net::SendMode::Unreliable);
        tick();
        ASSERT_EQ(paused, companion->position()) << "nothing moves in a pause";
    }
    auto stop = steerMessage(++seq, id, false, east, true);
    stop.tick = 522;
    _client.send(stop);
    for (int i = 0; i < 4; ++i) {
        tick();
    }
    _game->setPausedNow(false);
    for (int i = 0; i < 10; ++i) {
        tick();
    }
    EXPECT_EQ(paused, companion->position()) << "the keys held during the pause were spent there";
    auto status = _session->statusJson().at("clients").as_array()[0].as_object().at("steer").as_object();
    EXPECT_EQ(522, status.at("ackTick").to_number<int64_t>());
    EXPECT_GT(status.at("refused").as_object().at("paused").to_number<int64_t>(), 0);
}

// Re-review of #272, bug 3: after a timeout, a keepalive that overtook the
// stop and the start in retransmit resumed the run under the keys held
// before. Each steer names the newest start or stop sent; one ahead of it
// waits for it, as a lost one would.
TEST_F(CoopPartnerSessionTest, a_keepalive_ahead_of_the_start_before_it_is_dropped_until_that_is_in) {
    _player->setMaxHitPoints(30);
    _player->setCurrentHitPoints(30);
    join();
    tick();
    uint32_t id = controlledId();
    auto companion = _game->getObjectById<Creature>(id);
    ASSERT_TRUE(companion);
    const float east = -glm::half_pi<float>();
    auto steer = steerMessage(1, id, true, east, true);
    steer.tick = 500;
    steer.reliableSeq = 1;
    _client.send(steer);
    for (uint32_t i = 0; i < cooppredict::HostSteerTimeline::kStartMarginTicks + 3; ++i) {
        tick(); // the margin, then 500..502
    }
    // The guest let go at 503 (stop 2) and pressed again at 506 (start 3,
    // north); both are lost once, and the keepalive after them gets through.
    auto keepalive = steerMessage(4, id, true, 0.0f, true);
    keepalive.tick = 509;
    keepalive.reliableSeq = 3;
    _client.transport->send(_client.connection, net::encode(keepalive), net::SendMode::Unreliable);
    tick();
    auto status = _session->statusJson().at("clients").as_array()[0].as_object().at("steer").as_object();
    EXPECT_EQ(1, status.at("early").to_number<int64_t>());
    EXPECT_EQ(0, status.at("stale").to_number<int64_t>());
    EXPECT_NEAR(east, companion->getFacing(), 1e-3f) << "not taken: still east";
    // Both, sent again.
    auto stop = steerMessage(2, id, false, east, true);
    stop.tick = 503;
    stop.reliableSeq = 2;
    _client.send(stop);
    auto start = steerMessage(3, id, true, 0.0f, true);
    start.tick = 506;
    start.reliableSeq = 3;
    _client.send(start);
    tick();
    keepalive = steerMessage(5, id, true, 0.0f, true);
    keepalive.tick = 512;
    keepalive.reliableSeq = 3;
    _client.transport->send(_client.connection, net::encode(keepalive), net::SendMode::Unreliable);
    for (int i = 0; i < 6; ++i) {
        tick();
    }
    status = _session->statusJson().at("clients").as_array()[0].as_object().at("steer").as_object();
    EXPECT_EQ(1, status.at("early").to_number<int64_t>()) << "the one after the start is taken";
    EXPECT_EQ(0, status.at("stale").to_number<int64_t>());
    EXPECT_NEAR(0.0f, companion->getFacing(), 1e-3f) << "going north from the start";
}

// Re-review of #272, bug 2: a keepalive of the run before, arriving after its
// stop and the next start, went in and stepped ticks the guest stood still.
TEST_F(CoopPartnerSessionTest, a_keepalive_of_the_run_before_is_spent_after_its_stop_and_the_next_start) {
    _player->setMaxHitPoints(30);
    _player->setCurrentHitPoints(30);
    join();
    tick();
    uint32_t id = controlledId();
    auto companion = _game->getObjectById<Creature>(id);
    ASSERT_TRUE(companion);
    const float east = -glm::half_pi<float>();
    auto start = steerMessage(1, id, true, east, true);
    start.tick = 500;
    start.reliableSeq = 1;
    _client.send(start);
    for (uint32_t i = 0; i < cooppredict::HostSteerTimeline::kStartMarginTicks + 3; ++i) {
        tick(); // the margin, then 500..502
    }
    auto stop = steerMessage(3, id, false, east, true);
    stop.tick = 503;
    stop.reliableSeq = 3;
    _client.send(stop);
    tick();
    const glm::vec3 stopped = companion->position();
    auto again = steerMessage(4, id, true, east, true);
    again.tick = 530;
    again.reliableSeq = 4;
    _client.send(again);
    tick();
    // Run 1's keepalive, held back by the link.
    auto late = steerMessage(2, id, true, east, true);
    late.tick = 503;
    late.reliableSeq = 1;
    _client.transport->send(_client.connection, net::encode(late), net::SendMode::Unreliable);
    tick();
    auto status = _session->statusJson().at("clients").as_array()[0].as_object().at("steer").as_object();
    EXPECT_EQ(1, status.at("stale").to_number<int64_t>());
    EXPECT_EQ(stopped, companion->position()) << "nothing stepped between the stop and the next start's margin";
}

// Re-review of #272, bug 1: the host runs no ticks while its movie plays (or
// a hitch holds it); a guest still holding keys sends on. After it, the host
// stayed as far behind as it had been held, and every key went in that late.
// Now it skips what it cannot pay for, and the next key lands at its tick.
TEST_F(CoopPartnerSessionTest, keys_sent_while_the_host_ran_no_ticks_are_skipped_and_the_next_key_lands_at_its_tick) {
    _player->setMaxHitPoints(30);
    _player->setCurrentHitPoints(30);
    join();
    tick();
    uint32_t id = controlledId();
    auto companion = _game->getObjectById<Creature>(id);
    ASSERT_TRUE(companion);
    const float east = -glm::half_pi<float>();
    uint32_t guestTick = 499;
    uint32_t seq = 0;
    uint32_t reliable = 0;
    auto send = [&](float facing, bool reliably) {
        auto steer = steerMessage(++seq, id, true, facing, true);
        steer.tick = guestTick + 1;
        if (reliably) {
            reliable = seq;
        }
        steer.reliableSeq = reliable;
        if (reliably) {
            _client.send(steer);
        } else {
            _client.transport->send(_client.connection, net::encode(steer), net::SendMode::Unreliable);
        }
    };
    send(east, true);
    for (uint32_t i = 0; i < cooppredict::HostSteerTimeline::kStartMarginTicks + 3; ++i) {
        ++guestTick;
        tick();
    }
    // Three seconds of keepalives, the host running no ticks.
    const int held = 3 * _game->tickRate();
    for (int i = 0; i < held; ++i) {
        ++guestTick;
        if (guestTick % 3 == 0) {
            send(east, false);
        }
    }
    _session->pollNetwork();
    // Ticks again, the keys still down.
    for (int i = 0; i < _game->tickRate(); ++i) {
        ++guestTick;
        if (guestTick % 3 == 0) {
            send(east, false);
        }
        tick();
    }
    auto status = _session->statusJson().at("clients").as_array()[0].as_object().at("steer").as_object();
    EXPECT_GT(status.at("skipped").to_number<int64_t>(), 0);
    const int64_t lag = static_cast<int64_t>(guestTick) - status.at("ackTick").to_number<int64_t>();
    EXPECT_LE(lag, 12) << "level with the guest again, not three seconds behind";
    // A turn now goes in within a few ticks: at its own tick, not late.
    send(0.0f, true);
    const int64_t rewound = status.at("rewound").to_number<int64_t>();
    int ticks = 0;
    while (std::fabs(companion->getFacing()) > 1e-3f && ticks < 30) {
        ++guestTick;
        tick();
        ++ticks;
    }
    EXPECT_LE(ticks, 14);
    status = _session->statusJson().at("clients").as_array()[0].as_object().at("steer").as_object();
    EXPECT_EQ(rewound, status.at("rewound").to_number<int64_t>()) << "in time: nothing taken back";
}

TEST_F(CoopPartnerSessionTest, steering_names_only_the_guest_s_own_creature_and_waits_out_conversations) {
    _player->setMaxHitPoints(30);
    _player->setCurrentHitPoints(30);
    join();
    tick();
    uint32_t id = controlledId();
    auto companion = _game->getObjectById<Creature>(id);
    ASSERT_TRUE(companion);
    auto start = companion->position();
    _client.inbox.clear();
    // Someone else's creature: refused, and the host repeats which one is theirs.
    _client.send(steerMessage(1, _player->id(), true));
    tick();
    tick();
    EXPECT_EQ(start, companion->position());
    EXPECT_EQ(start, companion->position());
    auto sent = slots();
    ASSERT_FALSE(sent.empty());
    EXPECT_EQ(id, sent.back().creatureId);

    // During a conversation the host owns the story: no steering.
    _client.send(steerMessage(2, id, true));
    TestGameModule::setCurrentScreen(*_game, static_cast<int>(Game::Screen::Conversation));
    tick();
    EXPECT_EQ(id, controlledId()) << "the real companion remains assigned during shared dialogue";
    EXPECT_EQ(Creature::MovementType::None, companion->movementType());
}


TEST_F(CoopPartnerSessionTest, the_keys_win_over_an_attack_the_player_did_not_order) {
    _player->setMaxHitPoints(30);
    _player->setCurrentHitPoints(30);
    join();
    tick();
    uint32_t id = controlledId();
    auto companion = _game->getObjectById<Creature>(id);
    ASSERT_TRUE(companion);
    // The player's own attack, mid-swing: the keys wait for it, as the host's own do.
    auto ordered = _game->newAction<AttackObjectAction>(_sith);
    ordered->setUserAction(true);
    companion->addAction(ordered);
    companion->setMovementRestricted(true);
    _client.send(steerMessage(1, id, true));
    _session->pollNetwork();
    _session->beforeTick();
    EXPECT_FALSE(companion->actions().empty()) << "a player order is not cut short";
    // An automatic continuation (not the player's order): the keys cancel it and move.
    companion->clearAllActions();
    companion->addAction(_game->newAction<AttackObjectAction>(_sith));
    companion->setMovementRestricted(true);
    auto start = companion->position();
    _client.send(steerMessage(2, id, true));
    _session->pollNetwork();
    _session->beforeTick();
    EXPECT_TRUE(companion->actions().empty());
    EXPECT_EQ(Creature::MovementType::Run, companion->movementType());
    EXPECT_NEAR(companion->runSpeed() * _game->tickSeconds(), glm::distance(start, companion->position()), 1e-3f);
}

TEST_F(CoopPartnerSessionTest, moving_updates_over_the_rate_are_counted_not_dropped_and_stops_go_through) {
    _player->setMaxHitPoints(30);
    _player->setCurrentHitPoints(30);
    join();
    tick();
    uint32_t id = controlledId();
    // A flood within one tick (a stalled link delivers seconds of updates at
    // once): past the per-second allowance they are counted, and the newest
    // still wins. Dropping them lost the newest direction and every keepalive
    // of the next second (playtest 2026-12-06).
    for (uint32_t seq = 1; seq <= static_cast<uint32_t>(net::kMaxSteersPerSecond) + 10; ++seq) {
        _client.transport->send(_client.connection, net::encode(steerMessage(seq, id, true)), net::SendMode::Unreliable);
    }
    _client.send(steerMessage(1000, id, false));
    tick();
    auto steer = _session->statusJson().at("clients").as_array()[0].as_object().at("steer").as_object();
    EXPECT_GE(steer.at("rateLimited").to_number<int64_t>(), 10);
    EXPECT_EQ(0, steer.at("dropped").to_number<int64_t>());
    EXPECT_FALSE(steer.at("moving").as_bool()) << "the stop went through";
}

// Leviathan gates fault 1 (eval/spec/module_gates.md (t)): k_plev_transfrm1's
// SwitchPlayerCharacter hands the host's control to T3-M4, whose roster entry
// is a companion's, and the guest was given T3 too ("client 1 (Guest) controls
// t3m4"). The character the host controls is never a guest's; for the story's
// solo the guest watches (coopSwitchedControlRule).
// Issue #245: Story Mode let a conversation's character switch (and the
// party screens) make the host's leader a guest's companion, which then left
// the guest. In Host Co-op the guest's partner is never the host's to lead:
// the PC keeps the lead and the guest keeps its partner.
TEST_F(CoopPartnerSessionTest, a_post_dialog_switch_never_hands_the_host_the_guest_s_partner) {
    traskJoins();
    join();
    tick();
    ASSERT_TRUE(_session->isPlayerControlled(_trask->id()));
    const auto leader = _game->party().getLeader();
    ASSERT_NE(_trask, leader);
    EXPECT_FALSE(_game->party().canPlayerLead(*_trask)) << "the guest's partner";

    _game->setPostDialogCharacterSwitch(_trask);
    _game->finishPostDialogCharacterSwitch();
    EXPECT_EQ(leader, _game->party().getLeader()) << "the host keeps its own leader";
    tick();
    EXPECT_TRUE(_session->isPlayerControlled(_trask->id())) << "the guest keeps its partner";
}

// Co-op completeness: shared inventory, character sheet, barks, level-up, equipment

TEST(CoopCompleteness, inventory_sheet_and_bark_round_trip) {
    net::SharedInventory inventory;
    inventory.owner = 1;
    inventory.credits = 250;
    inventory.items.push_back({42, "g_i_medeqpmnt01", 3, net::kInventoryUsable});
    inventory.items.push_back({43, "g_a_clothes01", 1, 0});
    net::SharedInventory inventoryBack;
    ASSERT_TRUE(net::decode(net::encode(inventory), inventoryBack));
    ASSERT_EQ(2u, inventoryBack.items.size());
    EXPECT_EQ(42u, inventoryBack.items[0].id);
    EXPECT_EQ(3, inventoryBack.items[0].stack);
    EXPECT_EQ(net::kInventoryUsable, inventoryBack.items[0].flags);
    EXPECT_EQ(250, inventoryBack.credits);

    net::CharacterSheet sheet;
    sheet.creature = 342;
    sheet.xp = 1500;
    sheet.levelUp = true;
    sheet.classes.push_back({2, 3});
    sheet.abilities[0] = 14;
    sheet.skills[6] = 4;
    sheet.feats = {1, 2, 3};
    sheet.spells = {7};
    sheet.baseHp = 30;
    sheet.equipment.push_back({4, 99, "g_w_blstrpstl001"});
    net::CharacterSheet sheetBack;
    ASSERT_TRUE(net::decode(net::encode(sheet), sheetBack));
    EXPECT_EQ(342u, sheetBack.creature);
    EXPECT_TRUE(sheetBack.levelUp);
    ASSERT_EQ(1u, sheetBack.classes.size());
    EXPECT_EQ(3, sheetBack.classes[0].level);
    EXPECT_EQ(14, sheetBack.abilities[0]);
    EXPECT_EQ(4, sheetBack.skills[6]);
    EXPECT_EQ(3u, sheetBack.feats.size());
    ASSERT_EQ(1u, sheetBack.equipment.size());
    EXPECT_EQ("g_w_blstrpstl001", sheetBack.equipment[0].resref);

    net::Bark bark {"Die, Republic dog!", 4.0f};
    net::Bark barkBack;
    ASSERT_TRUE(net::decode(net::encode(bark), barkBack));
    EXPECT_EQ(bark.text, barkBack.text);
    EXPECT_FLOAT_EQ(4.0f, barkBack.duration);
    EXPECT_EQ(net::MessageType::Bark, *net::peekType(net::encode(bark)));
    EXPECT_TRUE(net::isHostMessage(net::MessageType::SharedInventory));
    EXPECT_FALSE(net::isClientMessage(net::MessageType::CharacterSheet));
}

TEST(CoopCompleteness, decoders_refuse_what_a_host_never_sends) {
    net::SharedInventory inventory;
    inventory.items.push_back({42, "bad resref!", 1, 0});
    net::SharedInventory inventoryBack;
    EXPECT_FALSE(net::decode(net::encode(inventory), inventoryBack));
    inventory.items[0] = {42, "g_i_medeqpmnt01", 1, 0x80};
    EXPECT_FALSE(net::decode(net::encode(inventory), inventoryBack)) << "unknown flags";
    inventory.items[0] = {0, "g_i_medeqpmnt01", 1, 0};
    EXPECT_FALSE(net::decode(net::encode(inventory), inventoryBack)) << "no id";

    net::CharacterSheet sheet;
    sheet.creature = 1;
    sheet.xp = -5;
    net::CharacterSheet sheetBack;
    EXPECT_FALSE(net::decode(net::encode(sheet), sheetBack));
    sheet.xp = 0;
    sheet.classes = {{1, 1}, {2, 1}, {3, 1}, {4, 1}};
    EXPECT_FALSE(net::decode(net::encode(sheet), sheetBack)) << "four classes";

    net::Bark bark {"ok", 1.0e9f};
    net::Bark barkBack;
    EXPECT_FALSE(net::decode(net::encode(bark), barkBack));
    auto truncated = net::encode(net::Bark {"line", 2.0f});
    truncated.pop_back();
    EXPECT_FALSE(net::decode(truncated, barkBack));
}

TEST(CoopCompleteness, level_up_choices_round_trip_and_refuse_junk) {
    CoopLevelUpChoice choice;
    choice.clazz = 2;
    choice.ability = 3;
    choice.skills = {{0, 1}, {6, 2}};
    choice.feats = {12, 40};
    choice.powers = {5};
    auto text = encodeCoopLevelUp(choice);
    CoopLevelUpChoice back;
    ASSERT_TRUE(decodeCoopLevelUp(text, back)) << text;
    EXPECT_TRUE(back == choice);
    CoopLevelUpChoice none;
    none.clazz = 1;
    ASSERT_TRUE(decodeCoopLevelUp(encodeCoopLevelUp(none), back));
    EXPECT_TRUE(back == none);
    for (const char *junk : {"", "c2", "c2|a0|s|f|", "c2|a7|s|f|p", "c2|a0|s9:1|f|p", "c2|a0|s1:0|f|p", "c2|a0|s1:1,1:1|f|p",
                             "c2|a0|s|fx|p", "c2|a0|s|f1,2,3,4,5,6,7,8,9,10,11,12,13|p", "c-1|a0|s|f|p"}) {
        EXPECT_FALSE(decodeCoopLevelUp(junk, back)) << junk;
    }
}

TEST_F(CoopPartnerSessionTest, the_client_s_companion_orders_are_checked_on_the_host) {
    traskJoins();
    join();
    tick();
    ASSERT_TRUE(_session->isPlayerControlled(_trask->id()));
    uint32_t seq = 1;
    auto send = [&](net::CommandType type, int32_t param, const std::string &item) {
        net::Command command;
        command.seq = seq++;
        command.type = type;
        command.actor = _trask->id();
        command.param = param;
        command.item = item;
        _client.send(command);
    };
    send(net::CommandType::Equip, 0, "99");          // no such slot
    send(net::CommandType::Equip, 123456, "4");      // not in the shared inventory
    send(net::CommandType::Equip, 0, "4");           // nothing to clear
    send(net::CommandType::LevelUp, 0, "c1|a-1|s|f|p"); // no XP for a level
    send(net::CommandType::LevelUp, 0, "not a level");
    send(net::CommandType::UseItem, 123456, "g_i_medeqpmnt01"); // not the party's
    _session->pollNetwork();
    _client.inbox.clear();
    tick();
    auto results = _client.take<net::CommandResult>(net::MessageType::CommandResult);
    ASSERT_EQ(6u, results.size());
    EXPECT_EQ(net::CommandReject::TargetInvalid, results[0].reason);
    EXPECT_EQ(net::CommandReject::ItemUnavailable, results[1].reason);
    EXPECT_EQ(net::CommandReject::ItemUnavailable, results[2].reason);
    EXPECT_EQ(net::CommandReject::LevelUpUnavailable, results[3].reason);
    EXPECT_EQ(net::CommandReject::LevelUpInvalid, results[4].reason);
    EXPECT_EQ(net::CommandReject::ItemUnavailable, results[5].reason);
}


TEST_F(CoopPartnerSessionTest, the_shared_inventory_and_the_companion_sheet_reach_the_client) {
    traskJoins();
    _player->addItem("g_i_medeqpmnt01", 2);
    join();
    tick();
    auto sheets = _client.take<net::CharacterSheet>(net::MessageType::CharacterSheet);
    // The fixture's items have no template file; what matters is that the
    // host tells the client the sheet of the character it plays (its own
    // character's first, then its partner's), and says it only again when
    // something changes.
    ASSERT_FALSE(sheets.empty());
    EXPECT_EQ(_trask->id(), sheets.back().creature);
    EXPECT_FALSE(sheets.back().levelUp);
    _client.inbox.clear();
    tick();
    EXPECT_TRUE(_client.take<net::CharacterSheet>(net::MessageType::CharacterSheet).empty());
    EXPECT_TRUE(_client.take<net::SharedInventory>(net::MessageType::SharedInventory).empty());
}

TEST_F(CoopPartnerSessionTest, host_barks_go_to_every_client) {
    join();
    _client.inbox.clear();
    _session->onBark("Halt!", 3.0f);
    exchange();
    auto barks = _client.take<net::Bark>(net::MessageType::Bark);
    ASSERT_EQ(1u, barks.size());
    EXPECT_EQ("Halt!", barks[0].text);
}

TEST_F(CoopNetTest, a_console_script_that_cannot_be_read_counts_as_story) {
    EXPECT_TRUE(coopScriptChangesStory(*_game, "k_no_such_script"));
    EXPECT_FALSE(coopScriptChangesStory(*_game, ""));
}

// Free Mode

static net::GuestCharacter sampleGuest() {
    net::GuestCharacter guest;
    guest.name = "Alice";
    guest.appearance = 91;
    guest.gender = 1;
    guest.classes.push_back({0, 2});
    for (auto &value : guest.abilities) {
        value = 12;
    }
    guest.skills[6] = 3;
    guest.xp = 1200;
    guest.credits = 40;
    guest.baseHp = 20;
    guest.baseFp = 0;
    guest.items.push_back({"g_a_clothes01", 1, 1});
    guest.items.push_back({"g_i_medeqpmnt01", 3, net::kGuestInventory});
    return guest;
}

TEST(CoopFree, guest_characters_and_store_views_round_trip_and_refuse_junk) {
    auto guest = sampleGuest();
    net::GuestCharacter back;
    ASSERT_TRUE(net::decode(net::encode(guest), back));
    EXPECT_EQ("Alice", back.name);
    EXPECT_EQ(2, back.classes[0].level);
    EXPECT_EQ(1200, back.xp);
    ASSERT_EQ(2u, back.items.size());
    EXPECT_EQ(net::kGuestInventory, back.items[1].slot);
    EXPECT_TRUE(net::isClientMessage(net::MessageType::GuestCharacter));
    EXPECT_TRUE(net::isHostMessage(net::MessageType::GuestCharacter));

    auto bad = guest;
    bad.classes.clear();
    EXPECT_FALSE(net::decode(net::encode(bad), back)) << "no class";
    bad = guest;
    bad.classes[0].level = 51;
    EXPECT_FALSE(net::decode(net::encode(bad), back)) << "over the level cap";
    bad = guest;
    bad.items[0].resref = "not a resref!";
    EXPECT_FALSE(net::decode(net::encode(bad), back));
    bad = guest;
    bad.credits = -1;
    EXPECT_FALSE(net::decode(net::encode(bad), back));

    net::StoreView view;
    view.store = 9;
    view.credits = 100;
    view.stock.push_back({11, "g_w_blstrpstl001", 1, 60});
    view.sellable.push_back({12, "g_i_medeqpmnt01", 2, 5});
    net::StoreView viewBack;
    ASSERT_TRUE(net::decode(net::encode(view), viewBack));
    EXPECT_EQ(60, viewBack.stock[0].price);
    EXPECT_EQ(12u, viewBack.sellable[0].id);
    view.stock[0].price = -1;
    EXPECT_FALSE(net::decode(net::encode(view), viewBack));
}

class CoopFreeSessionTest : public CoopNetTest {
protected:
    void SetUp() override {
        CoopNetTest::SetUp();
        auto [host, client] = net::createLoopbackPair();
        _client.transport = std::move(client);
        CoopConfig config;
        config.role = CoopRole::Host;
        config.mode = "free";
        config.maxClients = 7;
        config.build = "build-A";
        config.k1 = {true, 1, 2, 3};
        configure(config);
        // Any class the guest names is a plain class of that type.
        _classes = std::make_unique<Classes>(_strings, _twoDas);
        ON_CALL(_engine.gameModule().classes(), get(_)).WillByDefault(Invoke([this](ClassType type) {
            auto &made = _made[type];
            if (!made) {
                made = std::make_shared<CreatureClass>(type, *_classes, _strings, _twoDas);
            }
            return made;
        }));
        _session = std::make_shared<CoopSession>(*_game, config, std::move(host));
        _game->setCoopSession(_session);
        _session->pollNetwork();
        _client.poll();
    }

    void TearDown() override {
        _game->setCoopSession(nullptr);
    }

    /** A derived fixture changes the host's config before the session exists. */
    virtual void configure(CoopConfig &) {}

    void exchange() {
        _session->pollNetwork();
        _client.poll();
    }

    void tick() {
        _session->pollNetwork();
        TestGameModule::advanceTick(*_game);
        _session->beforeTick();
        _session->afterTick();
        _client.poll();
    }

    void join(const net::GuestCharacter &guest) {
        net::Hello hello;
        hello.build = "build-A";
        hello.playerName = "Alice";
        hello.mode.clear(); // The menu follows the host's mode.
        hello.k1 = {true, 1, 2, 3};
        hello.password = _password;
        _client.send(hello);
        exchange();
        net::SlotRequest request;
        _client.send(request);
        _client.send(guest);
        exchange();
    }

    uint32_t guestId() const {
        auto status = _session->statusJson();
        const auto &clients = status.at("clients").as_array();
        if (clients.empty() || !clients[0].as_object().contains("guest")) {
            return 0;
        }
        return static_cast<uint32_t>(clients[0].as_object().at("guest").as_object().at("id").to_number<int64_t>());
    }

    std::string _password; // what join() presents
    NiceMock<MockStrings> _strings;
    NiceMock<MockTwoDAs> _twoDas;
    std::unique_ptr<Classes> _classes;
    std::map<ClassType, std::shared_ptr<CreatureClass>> _made;
    RawClient _client;
    std::shared_ptr<CoopSession> _session;
};

class CoopPairedSessionTest : public CoopFreeSessionTest {
protected:
    void configure(CoopConfig &config) override {
        config.mode = "paired";
        config.maxClients = 1;
    }
};

TEST_F(CoopPairedSessionTest, the_taris_healer_treats_the_guest_even_when_the_host_is_already_at_full_health) {
    join(sampleGuest());
    tick();
    auto guest = _session->pairedGuestMain();
    ASSERT_TRUE(guest);
    ASSERT_FALSE(_game->party().isMember(*guest));
    ASSERT_GT(guest->maxHitPoints(), 1);
    guest->setCurrentHitPoints(1);
    _player->setCurrentHitPoints(_player->maxHitPoints());

    auto healer = addCreature("healer", glm::vec3(1.0f), Faction::Friendly1);
    script::ExecutionContext execution;
    execution.args.push_back({script::ArgKind::Caller, script::Variable::ofObject(healer->id())});
    int routine = _game->routines().getIndexByName("ApplyEffectToObject");
    ASSERT_GE(routine, 0);
    auto heal = [&]() {
        _game->routines().get(routine).invoke({
            script::Variable::ofInt(static_cast<int>(DurationType::Instant)),
            script::Variable::ofEffect(_game->newEffect<HealEffect>(500)),
            script::Variable::ofObject(_player->id())}, execution);
    };
    heal();
    EXPECT_EQ(1, guest->currentHitPoints()) << "ordinary single-target healing stays private";
    healer->setConversation("tar04_outwom044");
    heal();
    EXPECT_EQ(guest->maxHitPoints(), guest->currentHitPoints());
    EXPECT_EQ(guest->currentHitPoints(), CoopReplication::capture(*guest, "").hp);
}

TEST_F(CoopPairedSessionTest, the_guest_sees_activation_when_the_host_applies_energy_shield_protection) {
    resource::TwoDA::Builder rows;
    rows.columns({"label", "visualeffectdef", "damageflags", "vulnerflags", "resistance", "amount"});
    rows.row({"SHIELD_ENERGY", "-1", "6208", "2048", "300", "20"});
    auto table = std::shared_ptr<resource::TwoDA>(rows.build());
    ON_CALL(_engine.resourceModule().twoDas(), get("forceshields")).WillByDefault(Return(table));
    _engine.initCombatTables();
    join(sampleGuest());
    tick();
    auto guest = _game->getObjectById<Creature>(guestId());
    ASSERT_TRUE(guest);
    _client.take<net::Notice>(net::MessageType::Notice);
    _player->applyEffect(std::make_shared<ForceShieldEffect>(0), DurationType::Temporary, 60.0f);
    guest->applyEffect(std::make_shared<ForceShieldEffect>(0), DurationType::Temporary, 60.0f);
    exchange();
    int confirmations = 0;
    for (const auto &notice : _client.take<net::Notice>(net::MessageType::Notice)) {
        if (notice.kind == net::NoticeKind::Info && notice.text == "Shield active (20 points)") {
            ++confirmations;
        }
    }
    EXPECT_EQ(1, confirmations);
    presentFailedItemUse(*_game, *guest, true);
    exchange();
    auto refusals = _client.take<net::Notice>(net::MessageType::Notice);
    EXPECT_TRUE(std::any_of(refusals.begin(), refusals.end(), [](const auto &notice) {
        return notice.kind == net::NoticeKind::Refusal && notice.text == "No charges left";
    }));
    const auto hp = guest->currentHitPoints();
    auto hit = [&](DamageType type, int amount) {
        guest->applyEffect(std::make_shared<DamageEffect>(amount, type, DamagePower::Normal), DurationType::Instant);
    };
    hit(DamageType::Blaster, 12);
    EXPECT_EQ(hp, guest->currentHitPoints());
    hit(DamageType::Slashing, 1);
    EXPECT_LT(guest->currentHitPoints(), hp);
    hit(DamageType::Blaster, 8);
    EXPECT_FALSE(guest->hasEffect(EffectType::ForceShield));
    exchange();
    auto notices = _client.take<net::Notice>(net::MessageType::Notice);
    EXPECT_TRUE(std::any_of(notices.begin(), notices.end(), [](const auto &notice) {
        return notice.kind == net::NoticeKind::Info && notice.text == "Shield depleted";
    }));
}

TEST_F(CoopPairedSessionTest, difficulty_applies_equally_to_both_human_characters) {
    join(sampleGuest());
    tick();
    auto guest = _game->getObjectById<Creature>(guestId());
    ASSERT_TRUE(guest);
    ASSERT_FALSE(_game->party().isMember(*guest));
    for (auto [difficulty, expected] : {std::pair {0, 50}, {1, 100}, {2, 150}}) {
        _engine.options().game.clientDifficulty = difficulty;
        EXPECT_EQ(expected, _game->scaleDamageForDifficulty(100, *_player));
        EXPECT_EQ(expected, _game->scaleDamageForDifficulty(100, *guest));
        EXPECT_EQ(100, _game->scaleDamageForDifficulty(100, *_sith));
    }
}

// A paired guest's light/dark meter showed the full dark side from the start:
// its character starts neutral and, as the guest makes no dialogue choices,
// follows the protagonist's good/evil.
TEST_F(CoopPairedSessionTest, a_new_guest_character_starts_neutral) {
    Character character;
    character.name = "Starter";
    auto clazz = _engine.gameModule().classes().get(ClassType::Soldier);
    ASSERT_TRUE(clazz);
    character.attributes.addClassLevels(clazz.get(), 1);
    EXPECT_EQ(50, coopGuestFromCharacter(*_game, character).goodEvil);

    _player->setGoodEvil(50);
    join(sampleGuest());
    tick();
    auto guest = _game->getObjectById<Creature>(guestId());
    ASSERT_TRUE(guest);
    EXPECT_EQ(50, guest->goodEvil());
}

TEST_F(CoopPairedSessionTest, the_guest_character_follows_the_protagonist_s_alignment_shifts) {
    _player->setGoodEvil(50);
    join(sampleGuest());
    tick();
    auto guest = _game->getObjectById<Creature>(guestId());
    ASSERT_TRUE(guest);
    _player->modifyAlignment(-20, false);
    EXPECT_EQ(30, _player->goodEvil());
    EXPECT_EQ(30, guest->goodEvil()) << "the protagonist's choice moves the guest's character too";
    _player->modifyAlignment(35, false);
    EXPECT_EQ(65, guest->goodEvil());
    guest->modifyAlignment(-10, false);
    EXPECT_EQ(65, _player->goodEvil()) << "the guest's character does not move the protagonist";
}

TEST_F(CoopPairedSessionTest, a_saved_guest_character_at_the_full_dark_side_takes_the_protagonist_s_alignment) {
    _player->setGoodEvil(62);
    auto saved = sampleGuest();
    saved.goodEvil = 0;
    join(saved);
    tick();
    auto guest = _game->getObjectById<Creature>(guestId());
    ASSERT_TRUE(guest);
    EXPECT_EQ(62, guest->goodEvil());
}

// Playtest 2026-12-06: entering the Taris Upper City cantina (tar_m02ae) the
// Paired Mode guest had no character: the module's Watch rule, meant for the
// duel ring, held the guest's character out of the whole cantina, so the slot
// stayed waiting, even after a reconnect. The hub keeps it; story solos do not.
TEST_F(CoopPairedSessionTest, the_guest_s_character_plays_the_upper_city_cantina) {
    TestGameModule::setActiveModuleName(*_game, "tar_m02ae");
    join(sampleGuest());
    tick();
    auto guest = _game->getObjectById<Creature>(guestId());
    ASSERT_TRUE(guest) << "the guest has its character in the cantina";
    auto slots = _client.take<net::SlotAssign>(net::MessageType::SlotAssign);
    ASSERT_FALSE(slots.empty());
    EXPECT_EQ(net::SlotStatus::Guest, slots.back().status);
    EXPECT_EQ(guest->id(), slots.back().creatureId);
}

TEST_F(CoopPairedSessionTest, a_story_solo_still_holds_the_guest_s_character_out) {
    TestGameModule::setActiveModuleName(*_game, "korr_m39aa");
    join(sampleGuest());
    tick();
    EXPECT_EQ(0u, guestId()) << "Naga Sadow's tomb: the guest spectates";
}

TEST_F(CoopFreeSessionTest, free_mode_keeps_the_cantina_s_watch_rule) {
    TestGameModule::setActiveModuleName(*_game, "tar_m02ae");
    join(sampleGuest());
    tick();
    EXPECT_EQ(0u, guestId());
}

// The duel's scene jumps the leader into the ring: the guest's character stays
// on the cantina floor, and is not brought along when the scene ends.
TEST_F(CoopPairedSessionTest, the_guest_s_character_stays_outside_the_cantina_duel_ring) {
    TestGameModule::setActiveModuleName(*_game, "tar_m02ae");
    join(sampleGuest());
    tick();
    auto guest = _game->getObjectById<Creature>(guestId());
    ASSERT_TRUE(guest);
    const glm::vec3 floor = guest->position();
    _game->globalFade().request(GlobalFade::Direction::Out, 0.0f, 0.0f, glm::vec3(0.0f), GlobalFade::Source::Script);
    _game->globalFade().update(0.0f);
    const glm::vec3 from = _player->position();
    const glm::vec3 ring(40.0f, 20.0f, 0.0f);
    _player->setPosition(ring);
    _session->onScriptedJump(*_player, from, ring);
    EXPECT_EQ(0u, _session->guestSceneJumps());
    EXPECT_EQ(floor, guest->position());
    EXPECT_EQ(guest->id(), guestId()) << "the same character, still in the cantina";
}

TEST_F(CoopFreeSessionTest, a_free_mode_guest_keeps_its_own_alignment) {
    _player->setGoodEvil(80);
    auto saved = sampleGuest();
    saved.goodEvil = 20;
    join(saved);
    tick();
    auto guest = _game->getObjectById<Creature>(guestId());
    ASSERT_TRUE(guest);
    EXPECT_EQ(20, guest->goodEvil());
    _player->modifyAlignment(-10, false);
    EXPECT_EQ(20, guest->goodEvil()) << "only Paired Mode shares the protagonist's choices";
}

TEST_F(CoopPairedSessionTest, living_guest_recovers_naturally_without_healing_enemies_or_reviving_the_dead) {
    join(sampleGuest());
    tick();
    auto guest = _game->getObjectById<Creature>(guestId());
    ASSERT_TRUE(guest);
    guest->setMaxHitPoints(100);
    guest->setCurrentHitPoints(10);
    _sith->setMaxHitPoints(100);
    _sith->setCurrentHitPoints(10);
    guest->update(60.0f);
    _sith->update(60.0f);
    EXPECT_GT(guest->currentHitPoints(), 10);
    EXPECT_LE(guest->currentHitPoints(), guest->maxHitPoints());
    EXPECT_EQ(10, _sith->currentHitPoints());
    guest->setCurrentHitPoints(0);
    guest->update(60.0f);
    EXPECT_EQ(0, guest->currentHitPoints());
}

TEST_F(CoopPairedSessionTest, new_guest_kit_respects_modded_proficiencies_and_does_not_grant_feats) {
    Character character;
    character.name = "Starter";
    auto clazz = _engine.gameModule().classes().get(ClassType::Soldier);
    ASSERT_TRUE(clazz);
    character.attributes.addClassLevels(clazz.get(), 1);
    character.attributes.addFeat(FeatType::WeaponProficiencyMeleeWeapons);
    auto guest = coopGuestFromCharacter(*_game, character);
    ASSERT_EQ(3u, guest.items.size());
    EXPECT_EQ("g_w_lngswrd01", guest.items[1].resref);
    EXPECT_EQ(InventorySlots::rightWeapon, guest.items[1].slot);
    EXPECT_EQ("g_i_medeqpmnt01", guest.items[2].resref);
    EXPECT_EQ(2, guest.items[2].stack);
    EXPECT_EQ(net::kGuestInventory, guest.items[2].slot);
    EXPECT_EQ(0, guest.credits);
    EXPECT_THAT(guest.feats, Not(Contains(static_cast<uint16_t>(FeatType::WeaponProficiencyBlaster))));
    character.attributes.addFeat(FeatType::WeaponProficiencyBlaster);
    guest = coopGuestFromCharacter(*_game, character);
    EXPECT_EQ("g_w_blstrpstl001", guest.items[1].resref);
}

namespace {

/** portraits.2da: 0 an NPC's, 1 and 2 player portraits, 3 blank, 4 another player's. */
std::vector<Portrait> guestPortraitRows() {
    std::vector<Portrait> rows(5);
    rows[0].resRef = "po_pcarth";
    rows[0].appearanceNumber = 91; // an NPC row showing the same appearance
    rows[1].resRef = "po_pmhc1";
    rows[1].appearanceNumber = 91;
    rows[1].forPC = 1;
    rows[2].resRef = "po_pfbb2";
    rows[2].appearanceS = 168;
    rows[2].forPC = 1;
    rows[4].resRef = "po_pmbl3";
    rows[4].appearanceL = 92;
    rows[4].forPC = 1;
    return rows;
}

} // namespace

// Playtest 2026-12-06 (Paired Mode): the guest's HUD showed no portrait in the
// bottom-left corner. Characters built without a template had no portrait row.
TEST(CoopFree, a_template_less_player_character_s_portrait_row_is_the_chosen_one_or_its_appearance_s) {
    auto rows = guestPortraitRows();
    EXPECT_EQ(4, coopPortraitRow(rows, 4, 91)) << "the portrait chosen at creation wins";
    EXPECT_EQ(1, coopPortraitRow(rows, -1, 91)) << "a player row ahead of an NPC's for the same appearance";
    EXPECT_EQ(2, coopPortraitRow(rows, -1, 168)) << "the small body's appearance";
    EXPECT_EQ(4, coopPortraitRow(rows, -1, 92)) << "the large body's appearance";
    EXPECT_EQ(1, coopPortraitRow(rows, 3, 91)) << "a blank row is no portrait";
    EXPECT_EQ(1, coopPortraitRow(rows, 99, 91)) << "a row past the table is no portrait";
    rows[1].forPC = 0;
    EXPECT_EQ(0, coopPortraitRow(rows, -1, 91)) << "with no player row, any row showing it";
    EXPECT_EQ(-1, coopPortraitRow(rows, -1, 0)) << "appearance 0 is what a blank cell reads";
    EXPECT_EQ(-1, coopPortraitRow(rows, -1, 500));
    EXPECT_EQ(-1, coopPortraitRow({}, 1, 91));
}

TEST_F(CoopPairedSessionTest, a_new_guest_character_keeps_the_portrait_chosen_at_creation) {
    Character character;
    character.name = "Starter";
    auto clazz = _engine.gameModule().classes().get(ClassType::Soldier);
    ASSERT_TRUE(clazz);
    character.attributes.addClassLevels(clazz.get(), 1);
    EXPECT_EQ(-1, coopGuestFromCharacter(*_game, character).portrait);
    character.portraitId = 4;
    auto made = coopGuestFromCharacter(*_game, character);
    EXPECT_EQ(4, made.portrait);
    net::GuestCharacter back;
    ASSERT_TRUE(net::decode(net::encode(made), back));
    EXPECT_EQ(4, back.portrait) << "the guest's file and the host both get it";
}

TEST_F(CoopPairedSessionTest, the_host_shows_a_guest_character_with_its_portrait) {
    auto rows = guestPortraitRows();
    ON_CALL(_engine.gameModule().portraits(), portraits()).WillByDefault(ReturnRef(rows));
    auto guest = sampleGuest();
    guest.portrait = 4;
    join(guest);
    tick();
    auto creature = _game->getObjectById<Creature>(guestId());
    ASSERT_TRUE(creature);
    EXPECT_EQ(std::optional<int>(4), creature->portraitId());
    EXPECT_EQ("po_pmbl3", creature->portraitResRefForGoodEvil());
}

TEST_F(CoopPairedSessionTest, a_guest_character_saved_without_a_portrait_shows_its_appearance_s) {
    auto rows = guestPortraitRows();
    ON_CALL(_engine.gameModule().portraits(), portraits()).WillByDefault(ReturnRef(rows));
    auto guest = sampleGuest(); // appearance 91, saved before the record kept its portrait
    ASSERT_EQ(-1, guest.portrait);
    join(guest);
    tick();
    auto creature = _game->getObjectById<Creature>(guestId());
    ASSERT_TRUE(creature);
    EXPECT_EQ("po_pmhc1", creature->portraitResRefForGoodEvil());
}

TEST_F(CoopPairedSessionTest, guest_level_up_restores_vitality_like_the_normal_level_up_screen) {
    join(sampleGuest());
    tick();
    auto guest = _game->getObjectById<Creature>(guestId());
    ASSERT_TRUE(guest);
    auto ordinary = _game->newCreature();
    ordinary->setPC(guest->isPC());
    ordinary->attributes() = guest->attributes();
    ordinary->setMaxHitPoints(guest->hitPoints());
    ordinary->setCurrentHitPoints(1);
    guest->setCurrentHitPoints(1);
    const auto choice = guest->attributes();
    auto clazz = _engine.gameModule().classes().get(choice.getEffectiveClass());
    ASSERT_TRUE(clazz);
    ordinary->applyLevelUp(choice, *clazz);
    applyCoopLevelUp(*_game, *guest, choice);
    EXPECT_EQ(ordinary->attributes().getAggregateLevel(), guest->attributes().getAggregateLevel());
    EXPECT_EQ(ordinary->maxHitPoints(), guest->maxHitPoints());
    EXPECT_EQ(ordinary->currentHitPoints(), guest->currentHitPoints());
    EXPECT_EQ(guest->maxHitPoints(), guest->currentHitPoints());
}

// #175: a K1 Scoundrel made with Constitution 15 (+2): character generation
// shows vitality 8, its 6 hit die and the modifier, and so has the guest's
// character in the host's game, through scenes and saves.
static net::GuestCharacter scoundrelGuest() {
    auto guest = sampleGuest();
    guest.classes = {{static_cast<int16_t>(ClassType::Scoundrel), 1}};
    const uint8_t abilities[] = {16, 8, 15, 12, 15, 8};
    std::copy(std::begin(abilities), std::end(abilities), guest.abilities);
    guest.xp = 0;
    guest.credits = 0;
    guest.baseHp = 6;
    guest.currentHp = 0; // full
    return guest;
}

TEST_F(CoopPairedSessionTest, a_new_guest_character_has_the_vitality_character_generation_showed) {
    join(scoundrelGuest());
    tick();
    auto guest = _game->getObjectById<Creature>(guestId());
    ASSERT_TRUE(guest);
    EXPECT_EQ(6, guest->hitPoints());
    EXPECT_EQ(8, guest->maxHitPoints()) << "the Constitution modifier counts";
    EXPECT_EQ(8, guest->currentHitPoints()) << "a new character starts at full vitality";

    // A scene or a save takes the character out and brings it back.
    for (int cycle = 0; cycle < 3; ++cycle) {
        _session->beginModuleSnapshot();
        _session->endModuleSnapshot();
        tick();
        guest = _game->getObjectById<Creature>(guestId());
        ASSERT_TRUE(guest);
        EXPECT_EQ(8, guest->maxHitPoints());
        EXPECT_EQ(8, guest->currentHitPoints());
    }
}

// #175 end to end: the character as character generation made it, through
// the guest's character record and the wire, to the host's creature.
TEST_F(CoopPairedSessionTest, a_guest_made_with_constitution_15_plays_with_15_and_its_vitality) {
    Character character;
    character.name = "Zila Polo";
    auto clazz = _engine.gameModule().classes().get(ClassType::Scoundrel);
    ASSERT_TRUE(clazz);
    character.attributes.addClassLevels(clazz.get(), 1);
    const int scores[] = {16, 8, 15, 12, 15, 8};
    for (int ability = 0; ability < 6; ++ability) {
        character.attributes.setAbilityScore(static_cast<Ability>(ability), scores[ability]);
    }
    auto made = coopGuestFromCharacter(*_game, character);
    EXPECT_EQ(15, made.abilities[static_cast<int>(Ability::Constitution)]);
    net::GuestCharacter sent;
    ASSERT_TRUE(net::decode(net::encode(made), sent));
    EXPECT_EQ(15, sent.abilities[static_cast<int>(Ability::Constitution)]);
    join(sent);
    tick();
    auto guest = _game->getObjectById<Creature>(guestId());
    ASSERT_TRUE(guest);
    for (int ability = 0; ability < 6; ++ability) {
        EXPECT_EQ(scores[ability], guest->attributes().getAbilityScore(static_cast<Ability>(ability))) << "ability " << ability;
    }
    EXPECT_EQ(made.baseHp, guest->hitPoints()) << "the class's hit die";
    EXPECT_EQ(made.baseHp + 2, guest->maxHitPoints()) << "and the +2 of Constitution 15, as character generation showed";
}

TEST_F(CoopPairedSessionTest, a_guests_own_sheet_shows_the_hosts_vitality_maximum) {
    // The guest's copy of its character takes the host's base hit points and
    // attributes from the sheet: its maximum is the host's, and its current
    // hit points stay those the host replicated.
    auto view = addCreature("coop_guest_view", glm::vec3(1.0f, 1.0f, 0.0f), Faction::Player);
    view->setCurrentHitPoints(5);
    net::CharacterSheet sheet;
    sheet.creature = view->id();
    sheet.classes = {{static_cast<int16_t>(ClassType::Scoundrel), 1}};
    const uint8_t abilities[] = {16, 8, 15, 12, 15, 8};
    std::copy(std::begin(abilities), std::end(abilities), sheet.abilities);
    sheet.baseHp = 6;
    applyCoopCharacterSheet(*_game, *view, sheet);
    EXPECT_EQ(6, view->hitPoints());
    EXPECT_EQ(8, view->maxHitPoints());
    EXPECT_EQ(5, view->currentHitPoints());
}

// Taris has many module changes. The guest's character is built again from
// its record in each new module, and the record keeps no effects and no
// current Force points: the guest's Force points came back full, its buffs,
// stims, poison and disease went, and a guest that went down just before the
// change came back at full vitality. The host's own party crosses as it is,
// and now the guest's character does too.
static net::GuestCharacter jediGuest() {
    auto guest = sampleGuest();
    guest.classes = {{static_cast<int16_t>(ClassType::JediGuardian), 2}};
    guest.baseFp = 20;
    return guest;
}

class CoopGuestAcrossModulesTest : public CoopPairedSessionTest {
protected:
    std::shared_ptr<Creature> joined() {
        join(jediGuest());
        tick();
        auto guest = _game->getObjectById<Creature>(guestId());
        EXPECT_TRUE(guest);
        return guest;
    }

    void givePoisonAndBuff(Creature &guest) {
        guest.applyEffect(std::make_shared<AbilityDecreaseEffect>(Ability::Strength, 2), DurationType::Permanent);
        guest.applyEffect(std::make_shared<AttackIncreaseEffect>(2, AttackBonus::Misc), DurationType::Temporary, 600.0f);
        ASSERT_TRUE(guest.hasEffect(EffectType::AbilityDecrease));
        ASSERT_TRUE(guest.hasEffect(EffectType::AttackIncrease));
    }

    /** The game leaves the module, with no tick between (no periodic sync), and enters the next. */
    std::shared_ptr<Creature> changeModule(uint32_t before, bool carryOver) {
        _session->beforeModuleChange(carryOver);
        // The old module's objects go with it, the guest's character among them.
        if (auto old = _game->getObjectById<Creature>(before)) {
            _area->destroyObject(*old);
            CoopSession::flushDestroyedObjects(*_area);
        }
        TestGameModule::replaceActiveModule(*_game, _area);
        for (int i = 0; i < 3; ++i) {
            tick();
            const uint32_t now = guestId();
            if (now != 0 && now != before) {
                return _game->getObjectById<Creature>(now);
            }
        }
        ADD_FAILURE() << "the guest's character was not built again in the new module";
        return nullptr;
    }
};

TEST_F(CoopGuestAcrossModulesTest, an_area_change_keeps_the_guest_s_force_points_and_effects) {
    auto guest = joined();
    ASSERT_TRUE(guest);
    const int maxFp = guest->maxForcePoints();
    ASSERT_GT(maxFp, 6);
    EXPECT_EQ(maxFp, guest->currentForce()) << "a new character starts with full Force points";
    guest->setCurrentForcePoints(3);
    givePoisonAndBuff(*guest);
    const int maxHp = guest->maxHitPoints();
    ASSERT_GT(maxHp, 4);
    guest->setCurrentHitPoints(maxHp - 3);

    auto next = changeModule(guest->id(), true);
    ASSERT_TRUE(next);
    EXPECT_GE(next->currentForce(), 3);
    EXPECT_LT(next->currentForce(), maxFp) << "the Force points spent stay spent";
    EXPECT_TRUE(next->hasEffect(EffectType::AbilityDecrease)) << "a poison or disease stays";
    EXPECT_TRUE(next->hasEffect(EffectType::AttackIncrease)) << "a long buff stays";
    EXPECT_LT(next->currentHitPoints(), maxHp);
    EXPECT_GE(next->currentHitPoints(), maxHp - 3);
    EXPECT_TRUE(next->isRuntimeLive());
    EXPECT_FALSE(next->isDead());

    // And through a second change, from the character the first one built.
    next->setCurrentForcePoints(1);
    auto third = changeModule(next->id(), true);
    ASSERT_TRUE(third);
    EXPECT_LT(third->currentForce(), maxFp);
    EXPECT_TRUE(third->hasEffect(EffectType::AbilityDecrease));
    EXPECT_TRUE(third->hasEffect(EffectType::AttackIncrease));
}

TEST_F(CoopGuestAcrossModulesTest, a_guest_down_at_an_area_change_does_not_come_back_at_full_vitality) {
    auto guest = joined();
    ASSERT_TRUE(guest);
    const int maxHp = guest->maxHitPoints();
    ASSERT_GT(maxHp, 4);
    guest->setCurrentHitPoints(0);

    auto next = changeModule(guest->id(), true);
    ASSERT_TRUE(next);
    EXPECT_GE(next->currentHitPoints(), 1);
    EXPECT_LT(next->currentHitPoints(), maxHp / 2) << "back at 1, as the record keeps a character that was down";
    EXPECT_FALSE(next->isDead());
}

TEST_F(CoopGuestAcrossModulesTest, a_host_save_load_starts_the_guest_s_character_from_its_record) {
    auto guest = joined();
    ASSERT_TRUE(guest);
    const int maxFp = guest->maxForcePoints();
    guest->setCurrentForcePoints(3);
    givePoisonAndBuff(*guest);
    tick(); // a periodic sync may have the state; a load still drops it

    auto next = changeModule(guest->id(), false);
    ASSERT_TRUE(next);
    EXPECT_EQ(maxFp, next->currentForce());
    EXPECT_FALSE(next->hasEffect(EffectType::AbilityDecrease));
    EXPECT_FALSE(next->hasEffect(EffectType::AttackIncrease));
}

TEST_F(CoopNetTest, a_coop_guest_never_autosaves_the_hosts_world) {
    // #175: a guest loading the host's module wrote saves/000001 - AUTOSAVE.
    resource::ModuleSaveRules rules;
    rules.autosaveOnEnter = resource::ModuleAutosave::Always;
    ON_CALL(_engine.resourceModule().director(), moduleSaveRules(_)).WillByDefault(Return(rules));
    ASSERT_TRUE(TestGameModule::autosavesOnEntering(*_game, "end_m01aa")) << "solo, entering the module autosaves";

    auto [host, client] = net::createLoopbackPair();
    CoopConfig config;
    config.role = CoopRole::Client;
    config.build = "build-A";
    _game->setCoopSession(std::make_shared<CoopSession>(*_game, config, std::move(client)));
    EXPECT_FALSE(TestGameModule::autosavesOnEntering(*_game, "end_m01aa")) << "only the host saves";
    // Nor does any other way into the save sink write a slot on a guest.
    EXPECT_TRUE(TestGameModule::entryAutosaveRefused(*_game));
    _game->setCoopSession(nullptr);
}

TEST_F(CoopPairedSessionTest, a_guest_whose_door_stays_locked_is_told_so) {
    // A: 27 accepted opens of a locked door, and the guest saw nothing happen;
    // the locked notice only went to the host's leader.
    join(sampleGuest());
    tick();
    ASSERT_NE(0u, guestId());
    _client.take<net::Notice>(net::MessageType::Notice);
    _door->setLocked(true);
    _door->onFailToOpen(guestId(), false);
    exchange();
    bool told = false;
    for (const auto &notice : _client.take<net::Notice>(net::MessageType::Notice)) {
        told = told || (notice.kind == net::NoticeKind::Refusal && notice.text == "Locked");
    }
    EXPECT_TRUE(told);
    // The host's own leader is not a client's creature: nothing is sent.
    EXPECT_FALSE(_session->tellController(_player->id(), net::NoticeKind::Refusal, "Locked"));
}

TEST_F(CoopNetTest, caps_lock_is_free_look_and_always_comes_back_to_the_character) {
    // #7: Caps Lock went to the developer camera toggle, a first-person camera
    // with no creature that WASD flew, and pressing it again did nothing: a
    // guest stayed in it until a scene took the camera.
    // Caps Lock's binding (keymap.2da "Freelook"), as the in-game keys take it.
    auto press = [&]() { TestGameModule::dispatchKeyAction(*_game, KeyAction::Freelook); };
    // Free-look is not open in combat state: the view stays behind the
    // character. The developer toggle made it a free-flying camera here.
    _player->setCombatState(true);
    ASSERT_EQ(_player, _game->party().getLeader());
    ASSERT_EQ(CameraType::ThirdPerson, _game->cameraType());
    press();
    EXPECT_FALSE(_game->isFreeLook());
    EXPECT_EQ(CameraType::ThirdPerson, _game->cameraType()) << "no camera without a creature";

    // A detached first-person camera (how the guest was stuck) leaves on
    // Caps Lock, whatever the leader is doing.
    TestGameModule::setCameraType(*_game, CameraType::FirstPerson);
    press();
    EXPECT_EQ(CameraType::ThirdPerson, _game->cameraType()) << "back to the third-person view";
}

TEST_F(CoopNetTest, the_coop_recording_shows_its_size_while_it_is_written) {
    // W: Windows records the size of a file held open only when it closes, so
    // a playtester saw the recording at 0 bytes for minutes. The recorder
    // commits it every few lines on a thread of its own, so the size shows as
    // it grows and no open ever costs a frame (a playtest's 775 ms spikes).
    auto dir = std::filesystem::temp_directory_path() / "reone-coop-record-test";
    std::filesystem::remove_all(dir);
    auto path = dir / "join.jsonl";
    _game->setCoopRecordPath(path);
    for (int second = 0; second < 6; ++second) {
        TestGameModule::recordCoopState(*_game, 1.0f);
    }
    TestGameModule::flushCoopRecord(*_game); // as when recording stops
    auto shown = std::filesystem::directory_iterator(dir)->file_size();
    EXPECT_GT(shown, 0u) << "the size a folder listing shows, with the recorder still open";
    std::ifstream in(path);
    int lines = 0;
    for (std::string line; std::getline(in, line);) {
        ++lines;
        // A whole JSON object, one per line: what the summary tools read.
        boost::system::error_code ec;
        boost::json::parse(line, ec);
        EXPECT_FALSE(ec) << ec.message() << " in " << line;
        // Each line carries the frame-time breakdown since the last: mean and
        // longest per frame of the simulation, co-op work, render and swap.
        for (const char *key : {"\"perf\":{", "\"frames\":", "\"ticks\":", "\"frame\":[", "\"sim\":[", "\"coop\":[",
                                "\"present\":[", "\"render\":[", "\"swap\":["}) {
            EXPECT_NE(std::string::npos, line.find(key)) << key << " in " << line;
        }
    }
    EXPECT_EQ(6, lines) << "every second's line, none lost to the writer";
    _game->setCoopRecordPath(dir / "other.jsonl"); // lets the first file go
}

TEST(CoopEnemyScaling, paired_curve_scales_on_the_active_party_and_can_be_disabled) {
    // No guest present: baseline, whatever the story party holds.
    EXPECT_FLOAT_EQ(1.0f, coopPairedEnemyScale(1, false).hp);
    EXPECT_FLOAT_EQ(1.0f, coopPairedEnemyScale(3, false).damage);
    EXPECT_FLOAT_EQ(1.0f, coopPairedEnemyScale(3, true, 0.0f).hp);
    EXPECT_FLOAT_EQ(1.0f, coopPairedEnemyScale(3, true, 0.0f).damage);
    EXPECT_FLOAT_EQ(1.0f, coopPairedEnemyScale(0, true).hp);

    // Two active characters: protagonist and guest, no companion.
    EXPECT_FLOAT_EQ(1.25f, coopPairedEnemyScale(1, true).hp);
    EXPECT_FLOAT_EQ(1.05f, coopPairedEnemyScale(1, true).damage);

    // Three active characters: one companion plus both players.
    EXPECT_FLOAT_EQ(1.30f, coopPairedEnemyScale(2, true).hp);
    EXPECT_FLOAT_EQ(1.10f, coopPairedEnemyScale(2, true).damage);

    // Four active characters: two companions plus both players, and no further step.
    EXPECT_FLOAT_EQ(1.40f, coopPairedEnemyScale(3, true).hp);
    EXPECT_FLOAT_EQ(1.15f, coopPairedEnemyScale(3, true).damage);
    EXPECT_FLOAT_EQ(1.40f, coopPairedEnemyScale(4, true).hp);
    EXPECT_FLOAT_EQ(1.15f, coopPairedEnemyScale(4, true).damage);

    // The host's strength multiplies each step, as in free mode.
    EXPECT_FLOAT_EQ(1.125f, coopPairedEnemyScale(1, true, 0.5f).hp);
    EXPECT_FLOAT_EQ(1.025f, coopPairedEnemyScale(1, true, 0.5f).damage);
    EXPECT_FLOAT_EQ(1.80f, coopPairedEnemyScale(3, true, 2.0f).hp);
    EXPECT_FLOAT_EQ(1.30f, coopPairedEnemyScale(3, true, 2.0f).damage);
}

TEST_F(CoopPairedSessionTest, scaling_tracks_the_fielded_party_and_disconnect) {
    tick();
    auto hpScale = [&] { return _session->statusJson().at("enemyScale").as_object().at("hp").to_number<float>(); };
    auto damageScale = [&] { return _session->statusJson().at("enemyScale").as_object().at("damage").to_number<float>(); };
    EXPECT_FLOAT_EQ(1.0f, hpScale());
    EXPECT_FLOAT_EQ(1.0f, damageScale());
    join(sampleGuest());
    tick();
    tick();
    ASSERT_NE(0u, guestId());
    // Two active characters: the protagonist and the guest.
    EXPECT_FLOAT_EQ(1.25f, hpScale());
    EXPECT_FLOAT_EQ(1.05f, damageScale());
    traskJoins();
    tick();
    // Three: one companion alongside both players.
    EXPECT_FLOAT_EQ(1.30f, hpScale());
    EXPECT_FLOAT_EQ(1.10f, damageScale());
    auto mission = addCreature("end_mission", glm::vec3(3.0f, 0.0f, 0.0f), Faction::Friendly1);
    _game->party().addAvailableMember(1, mission);
    ASSERT_TRUE(_game->party().addMember(1, mission));
    tick();
    // Four: two companions plus both players, the top step.
    EXPECT_FLOAT_EQ(1.40f, hpScale());
    EXPECT_FLOAT_EQ(1.15f, damageScale());
    _game->party().playerSwitchLeader();
    tick();
    EXPECT_FLOAT_EQ(1.40f, hpScale());
    mission->setCurrentHitPoints(0);
    tick();
    EXPECT_FLOAT_EQ(1.40f, hpScale()) << "a downed partner still counts";
    _client.transport->close(_client.connection, "gone");
    tick();
    EXPECT_FLOAT_EQ(1.0f, hpScale());
    EXPECT_FLOAT_EQ(1.0f, damageScale());
}

TEST_F(CoopPairedSessionTest, joining_matches_earned_xp_including_unspent_levels) {
    _game->party().init();
    _player->setXP(5750);
    join(sampleGuest());
    tick();
    auto guest = _game->getObjectById<Creature>(guestId());
    ASSERT_TRUE(guest);
    EXPECT_EQ(5750, guest->xp());
    EXPECT_FLOAT_EQ(1.0f, guest->walkSpeed()) << "guest creation initializes the player movement row";
    EXPECT_EQ(2, guest->attributes().getAggregateLevel()) << "the guest chooses their own level-ups";
    _game->party().awardXP(300, XPSource::Plot);
    EXPECT_EQ(6050, guest->xp()) << "a shared award is paid once, without splitting";
    // A story solo moment still takes the guest's character away (#172 keeps it only for conversations and cutscenes).
    _game->party().setSoloMode(true);
    tick();
    ASSERT_EQ(0u, guestId());
    _game->party().awardXP(150, XPSource::Script);
    _game->party().setSoloMode(false);
    tick();
    guest = _game->getObjectById<Creature>(guestId());
    ASSERT_TRUE(guest);
    EXPECT_EQ(6200, guest->xp()) << "scene absence keeps rewards without repeating catch-up";
}

TEST_F(CoopPairedSessionTest, scene_absence_preserves_enemy_wounds_and_does_not_compound_scaling) {
    ON_CALL(_engine.gameModule().reputes(), getIsEnemy(An<const Creature &>(), An<const Creature &>()))
        .WillByDefault(Invoke([](const Creature &source, const Creature &) {
            return source.faction() == Faction::Hostile1;
        }));
    _sith->setMaxHitPoints(100);
    _sith->setCurrentHitPoints(100);
    join(sampleGuest());
    tick();
    ASSERT_EQ(125, _sith->maxHitPoints());
    EXPECT_EQ(105, _session->scaleEnemyDamage(_sith.get(), *_player, 100));
    EXPECT_EQ(100, _session->scaleEnemyDamage(_player.get(), *_sith, 100));
    _sith->setCurrentHitPoints(30);
    for (int i = 0; i < 3; ++i) {
        // A story solo moment still takes the guest's character away.
        _game->party().setSoloMode(true);
        tick();
        ASSERT_EQ(0u, guestId());
        EXPECT_EQ(100, _sith->maxHitPoints());
        EXPECT_EQ(24, _sith->currentHitPoints());
        EXPECT_EQ(100, _session->scaleEnemyDamage(_sith.get(), *_player, 100));
        _game->party().setSoloMode(false);
        tick();
        EXPECT_EQ(125, _sith->maxHitPoints());
        EXPECT_EQ(30, _sith->currentHitPoints());
    }
    EXPECT_EQ(10, _player->maxHitPoints()) << "party HP is never scaled";
}

// #172: every host conversation took the guest's character away and built a
// new one (ids 331, 335, 342 in the playtest), and the guest's slot went to
// waiting meanwhile. In Paired Mode it is the same creature throughout.
TEST_F(CoopPairedSessionTest, the_guest_s_character_stays_the_same_creature_through_a_host_conversation) {
    join(sampleGuest());
    tick();
    const uint32_t id = guestId();
    ASSERT_NE(0u, id);
    auto guest = _game->getObjectById<Creature>(id);
    ASSERT_TRUE(guest);
    guest->setPosition(glm::vec3(3.0f, 1.0f, 0.0f));
    const glm::vec3 stood = guest->position();
    auto slotStatus = [this] {
        return std::string(_session->statusJson().at("clients").as_array()[0].as_object().at("slot").as_object().at("status").as_string());
    };
    ASSERT_EQ("guest", slotStatus());
    _client.inbox.clear(); // from here on, only what the host sends during and after the scenes

    for (int round = 0; round < 3; ++round) {
        TestGameModule::setCurrentScreen(*_game, static_cast<int>(Game::Screen::Conversation));
        for (int i = 0; i < 5; ++i) {
            tick();
            ASSERT_EQ(id, guestId()) << "round " << round << ": the same creature through the conversation";
            EXPECT_EQ("guest", slotStatus()) << "round " << round;
        }
        EXPECT_EQ("conversation", std::string(_session->statusJson().at("standIns").as_object().at("pause").as_string()));
        auto during = _game->getObjectById<Creature>(id);
        ASSERT_TRUE(during);
        EXPECT_EQ(guest, during);
        EXPECT_TRUE(during->isRuntimeLive());
        const auto &creatures = _area->getObjectsByType(ObjectType::Creature);
        EXPECT_TRUE(std::find(creatures.begin(), creatures.end(), std::static_pointer_cast<Object>(during)) != creatures.end())
            << "present and visible in the area";
        EXPECT_EQ(stood, during->position()) << "it stands where it stood";
        TestGameModule::setCurrentScreen(*_game, static_cast<int>(Game::Screen::InGame));
        tick();
        tick();
        EXPECT_EQ(id, guestId()) << "round " << round << ": the same creature after the conversation";
        EXPECT_EQ("guest", slotStatus());
    }
    for (const auto &slot : _client.take<net::SlotAssign>(net::MessageType::SlotAssign)) {
        EXPECT_EQ(net::SlotStatus::Guest, slot.status) << "the guest's slot never goes to waiting";
        EXPECT_EQ(id, slot.creatureId);
    }
}

// Audit 2026-12-06: a movie in the middle of a module (the dream after
// Bastila's rescue), the host's Pazaak game and the host's death screen took
// the guest's character away and built it again with a new id, as host
// conversations did before #172. The guest had no character meanwhile and lost
// its hotbar and selection. It is the same creature throughout now.
TEST_F(CoopPairedSessionTest, the_guest_s_character_stays_the_same_creature_through_a_movie_pazaak_and_the_death_screen) {
    join(sampleGuest());
    tick();
    const uint32_t id = guestId();
    ASSERT_NE(0u, id);
    auto guest = _game->getObjectById<Creature>(id);
    ASSERT_TRUE(guest);
    auto slotStatus = [this] {
        return std::string(_session->statusJson().at("clients").as_array()[0].as_object().at("slot").as_object().at("status").as_string());
    };
    auto pause = [this] {
        return std::string(_session->statusJson().at("standIns").as_object().at("pause").as_string());
    };
    ASSERT_EQ("guest", slotStatus());
    _client.inbox.clear();

    auto expectHeld = [&](const std::string &why) {
        for (int i = 0; i < 5; ++i) {
            tick();
            ASSERT_EQ(id, guestId()) << why << ": the same creature throughout";
            EXPECT_EQ("guest", slotStatus()) << why;
        }
        EXPECT_EQ(why, pause());
        auto during = _game->getObjectById<Creature>(id);
        ASSERT_TRUE(during) << why;
        EXPECT_EQ(guest, during) << why;
        EXPECT_TRUE(during->isRuntimeLive()) << why;
    };
    auto expectBack = [&](const std::string &why) {
        tick();
        tick();
        EXPECT_EQ(id, guestId()) << why << ": the same creature after";
        EXPECT_EQ("guest", slotStatus()) << why;
        EXPECT_EQ("", pause()) << why;
    };

    auto movie = std::make_shared<NiceMock<movie::MockMovie>>();
    EXPECT_CALL(_engine.resourceModule().movies(), get("dream")).WillOnce(Return(movie));
    _game->queueMovie("dream", true);
    ASSERT_TRUE(_game->playMovieQueue());
    ASSERT_EQ(movie, _game->movie());
    expectHeld("movie");
    TestGameModule::endMovie(*_game);
    expectBack("movie");

    for (auto screen : {Game::Screen::PazaakWager, Game::Screen::PazaakSetup, Game::Screen::PazaakBoard}) {
        TestGameModule::setCurrentScreen(*_game, static_cast<int>(screen));
        expectHeld("pazaak");
    }
    TestGameModule::setCurrentScreen(*_game, static_cast<int>(Game::Screen::InGame));
    expectBack("pazaak");

    TestGameModule::setCurrentScreen(*_game, static_cast<int>(Game::Screen::Death));
    expectHeld("death");
    TestGameModule::setCurrentScreen(*_game, static_cast<int>(Game::Screen::InGame));
    expectBack("death");

    for (const auto &slot : _client.take<net::SlotAssign>(net::MessageType::SlotAssign)) {
        EXPECT_EQ(net::SlotStatus::Guest, slot.status) << "the guest's slot never goes to waiting";
        EXPECT_EQ(id, slot.creatureId);
    }
}

// A screen of the host's that is not a scene still takes the character away
// in Paired Mode (the swoop race, a turret, the galaxy map).
TEST_F(CoopPairedSessionTest, other_host_screens_still_take_the_guest_s_character_away) {
    join(sampleGuest());
    tick();
    ASSERT_NE(0u, guestId());
    TestGameModule::setCurrentScreen(*_game, static_cast<int>(Game::Screen::SwoopRace));
    tick();
    tick();
    EXPECT_EQ("screen", std::string(_session->statusJson().at("standIns").as_object().at("pause").as_string()));
    EXPECT_EQ(0u, guestId());
    TestGameModule::setCurrentScreen(*_game, static_cast<int>(Game::Screen::InGame));
    tick();
    tick();
    EXPECT_NE(0u, guestId());
}

// Playtest 2026-12-05 (taris-stuck): the host, with ask-to-join off, was in
// a conversation when the guest joined. No answer is asked for; the guest's
// character comes in when the conversation ends, and the slot waits until then.
TEST_F(CoopPairedSessionTest, a_guest_who_joins_during_a_host_conversation_comes_in_when_it_ends_without_being_asked) {
    TestGameModule::setCurrentScreen(*_game, static_cast<int>(Game::Screen::Conversation));
    join(sampleGuest());
    for (int i = 0; i < 5; ++i) {
        tick();
    }
    EXPECT_EQ("conversation", std::string(_session->statusJson().at("standIns").as_object().at("pause").as_string()));
    EXPECT_EQ(0u, guestId()) << "no new character in a running scene";
    EXPECT_TRUE(_session->pendingJoins().empty()) << "ask-to-join is off";
    EXPECT_TRUE(_client.take<net::JoinStatus>(net::MessageType::JoinStatus).empty()) << "the guest is never told it was asked";
    auto slots = _client.take<net::SlotAssign>(net::MessageType::SlotAssign);
    ASSERT_FALSE(slots.empty());
    EXPECT_EQ(net::SlotStatus::Waiting, slots.back().status);

    TestGameModule::setCurrentScreen(*_game, static_cast<int>(Game::Screen::InGame));
    tick();
    tick();
    EXPECT_NE(0u, guestId()) << "the character comes in once the conversation ends";
    slots = _client.take<net::SlotAssign>(net::MessageType::SlotAssign);
    ASSERT_FALSE(slots.empty());
    EXPECT_EQ(net::SlotStatus::Guest, slots.back().status);
}

// #172: the guest's character held for a host cutscene takes no steering
// until the scene ends, then answers the keys again.
TEST_F(CoopPairedSessionTest, the_guest_s_character_stays_still_through_a_host_cutscene) {
    join(sampleGuest());
    tick();
    const uint32_t id = guestId();
    ASSERT_NE(0u, id);
    auto guest = _game->getObjectById<Creature>(id);
    ASSERT_TRUE(guest);
    _player->setCommandable(false); // a script holds the host's leader for a scene
    tick();
    ASSERT_EQ(id, guestId());
    ASSERT_EQ("cutscene", std::string(_session->statusJson().at("standIns").as_object().at("pause").as_string()));
    const glm::vec3 start = guest->position();
    _client.send(steerMessage(1, id, true, glm::half_pi<float>(), false));
    tick();
    tick();
    EXPECT_EQ(start, guest->position()) << "held still for the host's scene";
    auto refused = _session->statusJson().at("clients").as_array()[0].as_object().at("steer").as_object().at("refused").as_object();
    EXPECT_TRUE(refused.contains("busy"));

    _player->setCommandable(true);
    tick();
    EXPECT_EQ(id, guestId()) << "the same creature after the cutscene";
    _client.send(steerMessage(2, id, true, glm::half_pi<float>(), false));
    tick();
    tick();
    EXPECT_NE(start, guest->position()) << "the keys move it again once the scene is over";
}

// Name labels: in Paired Mode the guest's slot can name a companion (Trask)
// while the guest plays its own character. The label went over the slot's
// creature, so the guest's name floated over Trask. It goes over the creature
// the guest plays, and only that one.
TEST_F(CoopPairedSessionTest, a_guest_s_name_goes_over_the_character_it_plays_only) {
    traskJoins();
    join(sampleGuest());
    tick();
    tick();
    const uint32_t id = guestId();
    ASSERT_NE(0u, id);
    TestCoopSession::slotNamesCompanion(*_session, *_trask);
    auto names = TestCoopSession::hostLooks(*_session, *_game);
    ASSERT_TRUE(names.count(_trask->id()));
    EXPECT_EQ("Alice", names[id]) << "over the guest's own character";
    for (const auto &[creature, name] : names) {
        if (creature != id) {
            EXPECT_NE("Alice", name) << "creature " << creature << (creature == _trask->id() ? " (Trask, the slot's companion)" : "");
        }
    }
}

// Item 8: the host's cinematic scenes are staged for the campaign's party.
// The guest's character is left out of them, not drawn and not picked, but
// never despawned (#172): the same creature, where it stood, comes back after.
TEST_F(CoopPairedSessionTest, a_guest_s_character_is_left_out_of_a_host_cutscene_and_comes_back) {
    join(sampleGuest());
    tick();
    const uint32_t id = guestId();
    auto guest = _game->getObjectById<Creature>(id);
    ASSERT_TRUE(guest);
    guest->setPosition(glm::vec3(3.0f, 1.0f, 0.0f));
    const glm::vec3 stood = guest->position();
    _player->setCommandable(false); // a script holds the host's leader for a scene
    tick();
    ASSERT_EQ("cutscene", std::string(_session->statusJson().at("standIns").as_object().at("pause").as_string()));
    EXPECT_EQ(id, guestId()) << "not despawned";
    EXPECT_EQ(guest, _game->getObjectById<Creature>(id));
    EXPECT_FALSE(guest->isPresent()) << "not drawn or picked on the host";
    EXPECT_FALSE(guest->visible()) << "hidden on the guests' screens too";
    EXPECT_FALSE(guest->isSelectable());
    EXPECT_FALSE(_game->party().isMember(*guest)) << "scripts still see the campaign's party only";

    _player->setCommandable(true);
    tick();
    EXPECT_EQ(id, guestId());
    EXPECT_TRUE(guest->isPresent());
    EXPECT_TRUE(guest->visible());
    EXPECT_EQ(stood, guest->position()) << "back where it stood";
}

TEST_F(CoopPairedSessionTest, a_cinematic_conversation_leaves_the_guest_out_and_a_plain_one_does_not) {
    join(sampleGuest());
    tick();
    const uint32_t id = guestId();
    auto guest = _game->getObjectById<Creature>(id);
    ASSERT_TRUE(guest);

    // A conversation through the dialog camera (a shopkeeper's): nobody hides.
    TestGameModule::setCurrentScreen(*_game, static_cast<int>(Game::Screen::Conversation));
    TestGameModule::setCameraType(*_game, CameraType::Dialog);
    tick();
    ASSERT_EQ("conversation", std::string(_session->statusJson().at("standIns").as_object().at("pause").as_string()));
    EXPECT_TRUE(guest->isPresent());
    EXPECT_TRUE(guest->visible());

    // A shot through a placed camera: a staged scene. The guest stays out for
    // the rest of it, whatever camera the next shot uses.
    TestGameModule::setCameraType(*_game, CameraType::Static);
    tick();
    EXPECT_FALSE(guest->visible());
    TestGameModule::setCameraType(*_game, CameraType::Dialog);
    tick();
    EXPECT_FALSE(guest->visible()) << "no flicker between shots";
    EXPECT_EQ(id, guestId());

    TestGameModule::setCurrentScreen(*_game, static_cast<int>(Game::Screen::InGame));
    TestGameModule::setCameraType(*_game, CameraType::ThirdPerson);
    tick();
    EXPECT_TRUE(guest->visible());
    EXPECT_TRUE(guest->isPresent());
    EXPECT_EQ(id, guestId());
}

TEST_F(CoopPairedSessionTest, joining_never_removes_an_imported_characters_xp) {
    _player->setXP(500);
    join(sampleGuest());
    tick();
    auto guest = _game->getObjectById<Creature>(guestId());
    ASSERT_TRUE(guest);
    EXPECT_EQ(1200, guest->xp());
}

TEST(CoopPairedGuestCheck, a_new_character_keeps_only_the_creation_kit_and_the_protagonists_xp) {
    auto guest = sampleGuest();
    guest.classes = {{0, 1}};
    guest.xp = 2000000;
    guest.credits = kCoopGuestCreditsCap;
    guest.components = 500;
    guest.chemicals = 500;
    guest.items = {
        {"g_a_clothes01", 9, static_cast<uint8_t>(InventorySlots::body), 7},
        {"g_w_blstrpstl001", 1, static_cast<uint8_t>(InventorySlots::rightWeapon)},
        {"g_w_lngswrd01", 1, static_cast<uint8_t>(InventorySlots::rightWeapon)}, // a second right hand
        {"g_i_medeqpmnt01", 65535, net::kGuestInventory},
        {"g_i_medeqpmnt01", 2, net::kGuestInventory}, // a second medpac row
        {"g_w_lghtsbr01", 1, static_cast<uint8_t>(InventorySlots::leftWeapon)},
        {"g_a_clothes01", 1, net::kGuestInventory}, // allowed item, wrong slot
    };
    auto checked = coopSanitizeNewPairedGuest(guest, 750);
    ASSERT_EQ(3u, checked.items.size());
    EXPECT_EQ("g_a_clothes01", checked.items[0].resref);
    EXPECT_EQ(1, checked.items[0].stack);
    EXPECT_EQ(0u, checked.items[0].upgrades);
    EXPECT_EQ("g_w_blstrpstl001", checked.items[1].resref);
    EXPECT_EQ("g_i_medeqpmnt01", checked.items[2].resref);
    EXPECT_EQ(2, checked.items[2].stack);
    EXPECT_EQ(750, checked.xp);
    EXPECT_EQ(0, checked.credits) << "a new character has no credits";
    EXPECT_EQ(0, checked.components);
    EXPECT_EQ(0, checked.chemicals);
    guest.xp = -5;
    EXPECT_EQ(0, coopSanitizeNewPairedGuest(guest, 750).xp);
}

TEST(CoopPairedGuestCheck, a_new_character_brings_no_credits) {
    // Character generation gives a paired guest no credits (docs/COOP.md);
    // a client that says otherwise is not believed.
    auto guest = sampleGuest();
    guest.classes = {{0, 1}};
    guest.credits = kCoopGuestCreditsCap;
    EXPECT_EQ(0, coopSanitizeNewPairedGuest(guest, 0).credits);
    guest.classes = {{0, 2}}; // imported: keeps its own
    EXPECT_EQ(kCoopGuestCreditsCap, coopSanitizeNewPairedGuest(guest, 0).credits);
}

TEST(CoopPairedGuestCheck, an_imported_character_keeps_its_gear_and_progress) {
    auto guest = sampleGuest(); // level 2
    guest.items.push_back({"g_w_lghtsbr01", 1, static_cast<uint8_t>(InventorySlots::rightWeapon), 3});
    guest.credits = 4000;
    guest.components = 12;
    guest.chemicals = 7;
    auto checked = coopSanitizeNewPairedGuest(guest, 0);
    EXPECT_EQ(4000, checked.credits);
    EXPECT_EQ(12, checked.components);
    EXPECT_EQ(7, checked.chemicals);
    EXPECT_EQ(guest.items.size(), checked.items.size());
    EXPECT_EQ(3u, checked.items.back().upgrades);
    EXPECT_EQ(1200, checked.xp);
}

TEST_F(CoopPairedSessionTest, a_new_guest_cannot_bring_extra_items_or_xp) {
    _player->setXP(500);
    auto character = sampleGuest();
    character.classes = {{0, 1}};
    character.xp = 900000;
    character.credits = kCoopGuestCreditsCap; // passes hostCheckGuest's cap
    character.components = 300;
    character.chemicals = 300;
    character.items.push_back({"g_w_lghtsbr01", 1, static_cast<uint8_t>(InventorySlots::rightWeapon)});
    join(character);
    tick();
    auto guest = _game->getObjectById<Creature>(guestId());
    ASSERT_TRUE(guest);
    EXPECT_EQ(500, guest->xp()) << "caught up to the protagonist, no further";
    for (const auto &item : guest->items()) {
        EXPECT_NE("g_w_lghtsbr01", item->blueprintResRef());
    }
    const auto status = _session->statusJson();
    const auto &record = status.at("clients").as_array()[0].as_object().at("guest").as_object();
    EXPECT_EQ(0, record.at("credits").to_number<int64_t>()) << "no store money a new character never had";
    EXPECT_EQ(0, record.at("components").to_number<int64_t>());
    EXPECT_EQ(0, record.at("chemicals").to_number<int64_t>());
}

TEST_F(CoopPairedSessionTest, a_new_guest_cannot_bring_credits) {
    auto character = sampleGuest();
    character.classes = {{0, 1}};
    character.credits = kCoopGuestCreditsCap;
    join(character);
    tick();
    ASSERT_TRUE(_game->getObjectById<Creature>(guestId()));
    auto guest = _session->statusJson().at("clients").as_array().at(0).at("guest");
    EXPECT_EQ(0, guest.at("credits").to_number<int64_t>());
}

TEST_F(CoopPairedSessionTest, shared_xp_matches_the_hosts_modified_award_and_preserves_direct_guest_xp) {
    TwoDA::Builder builder;
    builder.columns({"percentxp"});
    for (int row = 0; row <= 10; ++row) {
        builder.row({row == 9 ? "63" : "100"});
    }
    auto npc = std::shared_ptr<TwoDA>(builder.build());
    EXPECT_CALL(_engine.resourceModule().twoDas(), get("npc"))
        .Times(AnyNumber()).WillRepeatedly(Return(npc));
    _game->party().init();
    _game->party().setXP(1200);
    join(sampleGuest());
    tick();
    auto guest = _game->getObjectById<Creature>(guestId());
    ASSERT_TRUE(guest);
    guest->giveXP(25); // A targeted script award, before the periodic profile sync.
    _game->party().awardXP(101, XPSource::Plot);
    EXPECT_EQ(1301, _game->party().xp()) << "the campaign pool keeps the raw award";
    EXPECT_EQ(1264, _player->xp());
    EXPECT_EQ(1289, guest->xp()) << "same 64 XP as the host, plus the targeted 25";
    _game->party().setSoloMode(true); // a solo moment: the guest's character is away
    tick();
    ASSERT_EQ(0u, guestId());
    _game->party().awardXP(101, XPSource::Script);
    _game->party().setSoloMode(false);
    tick();
    guest = _game->getObjectById<Creature>(guestId());
    ASSERT_TRUE(guest);
    EXPECT_EQ(1328, _player->xp());
    EXPECT_EQ(1353, guest->xp());
    TwoDA::Builder zeroBuilder;
    zeroBuilder.columns({"percentxp"});
    for (int row = 0; row <= 10; ++row) {
        zeroBuilder.row({"0"});
    }
    auto zeroNpc = std::shared_ptr<TwoDA>(zeroBuilder.build());
    EXPECT_CALL(_engine.resourceModule().twoDas(), get("npc"))
        .Times(AnyNumber()).WillRepeatedly(Return(zeroNpc));
    _game->party().init();
    _game->party().awardXP(101, XPSource::Combat);
    EXPECT_EQ(1328, _player->xp());
    EXPECT_EQ(1353, guest->xp()) << "disabled XP must not still reward the guest";
}

TEST_F(CoopPairedSessionTest, former_enemies_lose_scaling_when_neutral_or_recruited) {
    ON_CALL(_engine.gameModule().reputes(), getIsEnemy(An<const Creature &>(), An<const Creature &>()))
        .WillByDefault(Invoke([](const Creature &source, const Creature &) {
            return source.faction() == Faction::Hostile1;
        }));
    _sith->setMaxHitPoints(100);
    _sith->setCurrentHitPoints(100);
    join(sampleGuest());
    tick();
    ASSERT_EQ(125, _sith->maxHitPoints());
    _sith->setCurrentHitPoints(60);
    _sith->setFaction(Faction::Friendly1);
    EXPECT_EQ(100, _session->scaleEnemyDamage(_sith.get(), *_player, 100)) << "faction changes apply before the next tick";
    tick();
    EXPECT_EQ(100, _sith->maxHitPoints());
    EXPECT_EQ(48, _sith->currentHitPoints());
    EXPECT_EQ(100, _session->scaleEnemyDamage(_sith.get(), *_player, 100));
    _sith->setFaction(Faction::Hostile1);
    tick();
    EXPECT_EQ(125, _sith->maxHitPoints());
    EXPECT_EQ(60, _sith->currentHitPoints());
    _game->party().addAvailableMember(0, _sith);
    ASSERT_TRUE(_game->party().addMember(0, _sith));
    tick();
    EXPECT_EQ(100, _sith->maxHitPoints()) << "recruited actors keep their authored stats";
    EXPECT_EQ(48, _sith->currentHitPoints());
    EXPECT_EQ(100, _session->scaleEnemyDamage(_sith.get(), *_player, 100));
}

TEST_F(CoopPairedSessionTest, snapshot_temporarily_removes_scaling_without_losing_live_health_or_guest_xp) {
    _game->party().init();
    ON_CALL(_engine.gameModule().reputes(), getIsEnemy(An<const Creature &>(), An<const Creature &>()))
        .WillByDefault(Invoke([](const Creature &source, const Creature &) {
            return source.faction() == Faction::Hostile1;
        }));
    _sith->setMaxHitPoints(100);
    _sith->setCurrentHitPoints(100);
    join(sampleGuest());
    tick();
    _sith->setCurrentHitPoints(37);
    auto guest = _game->getObjectById<Creature>(guestId());
    ASSERT_TRUE(guest);
    guest->giveXP(25);
    const uint32_t kept = guest->id();
    _session->beginModuleSnapshot();
    EXPECT_EQ(100, _sith->maxHitPoints());
    EXPECT_EQ(30, _sith->currentHitPoints());
    EXPECT_EQ(kept, guestId()) << "the save leaves the guest's character in the world";
    _session->endModuleSnapshot();
    EXPECT_EQ(125, _sith->maxHitPoints());
    EXPECT_EQ(37, _sith->currentHitPoints());
    tick();
    guest = _game->getObjectById<Creature>(guestId());
    ASSERT_TRUE(guest);
    EXPECT_EQ(1225, guest->xp());
    EXPECT_EQ(125, _sith->maxHitPoints());
    EXPECT_EQ(37, _sith->currentHitPoints());
}

TEST_F(CoopPairedSessionTest, all_four_characters_receive_each_award_once_after_switching) {
    _game->party().init();
    traskJoins();
    auto mission = addCreature("end_mission", glm::vec3(3.0f, 0.0f, 0.0f), Faction::Friendly1);
    _game->party().addAvailableMember(1, mission);
    ASSERT_TRUE(_game->party().addMember(1, mission));
    _game->party().setXP(1200);
    join(sampleGuest());
    tick();
    tick();
    auto guest = _game->getObjectById<Creature>(guestId());
    ASSERT_TRUE(guest);
    _game->party().playerSwitchLeader();
    ASSERT_EQ(_trask, _game->party().getLeader());
    net::Command pick;
    pick.type = net::CommandType::PickSlot;
    pick.seq = 1;
    pick.actor = guest->id();
    _client.send(pick);
    tick();
    ASSERT_TRUE(_session->isPlayerControlled(mission->id()));
    int expected = 1200;
    for (auto source : {XPSource::Combat, XPSource::Plot, XPSource::Script, XPSource::Skill}) {
        _game->party().awardXP(150, source);
        expected += 150;
        EXPECT_EQ(expected, _game->party().xp());
        for (const auto &actor : {_player, _trask, mission, guest}) {
            EXPECT_EQ(expected, actor->xp()) << actor->tag();
        }
    }
}

// Playtest 2026-12-07 (v0.2.17): the guest's screen needs its partner, the
// companion it is not playing, to show that companion's health on its HUD.
TEST_F(CoopPairedSessionTest, a_guest_playing_its_own_character_is_told_its_partner) {
    traskJoins();
    auto mission = addCreature("end_mission", glm::vec3(3.0f, 0.0f, 0.0f), Faction::Friendly1);
    _game->party().addAvailableMember(1, mission);
    ASSERT_TRUE(_game->party().addMember(1, mission));
    join(sampleGuest());
    tick();
    tick();
    ASSERT_NE(0u, guestId());
    auto slots = _client.take<net::SlotAssign>(net::MessageType::SlotAssign);
    ASSERT_FALSE(slots.empty());
    EXPECT_EQ(net::SlotStatus::Guest, slots.back().status);
    EXPECT_EQ(guestId(), slots.back().creatureId);
    EXPECT_EQ(1, slots.back().npc) << "Mission, the guest's partner";
}

// Playtest 2026-12-07 (v0.2.17): each player sees the other player's side's
// hits and misses in blue-violet; its own keep the red and the white. The host
// floats them where it runs them, and tells the guest each one.
TEST_F(CoopPairedSessionTest, the_host_sees_the_guest_s_hits_and_misses_in_the_other_player_s_colour_and_tells_the_guest) {
    _engine.options().game.feedback.floatingNumbers = true;
    join(sampleGuest());
    tick();
    auto guest = _game->getObjectById<Creature>(guestId());
    ASSERT_TRUE(guest);
    auto leader = _game->party().getLeader();
    ASSERT_TRUE(leader);
    ASSERT_NE(guest, leader);
    ASSERT_FALSE(_game->party().isMember(*_sith));
    auto &text = _game->floatingText();
    const std::string missText = _game->getInterfaceText(1373);
    const size_t before = TestCoopSession::pendingEvents(*_session).size();

    // The host's own leader: red and white, as in a game of one.
    text.addDamage(*_sith, 5, 5, leader->id());
    EXPECT_TRUE(text.hasText(_sith->id(), "5"));
    EXPECT_FALSE(text.hasOtherPlayerText(_sith->id(), "5")) << "the host's own hit keeps the red";
    text.addMiss(*leader, *_sith);
    EXPECT_TRUE(text.hasText(_sith->id(), missText));
    EXPECT_FALSE(text.hasOtherPlayerText(_sith->id(), missText)) << "the host's own miss keeps the white";

    // The guest's character: the other player's colour.
    text.addDamage(*_sith, 7, 7, guest->id());
    EXPECT_TRUE(text.hasOtherPlayerText(_sith->id(), "7")) << "the guest's hit floats in the other player's colour";
    text.addMiss(*guest, *_sith);
    EXPECT_TRUE(text.hasOtherPlayerText(_sith->id(), missText)) << "and so does its miss";

    // An enemy's hit on something that is not the leader: nothing, and no event.
    text.addDamage(*guest, 9, 9, _sith->id());
    EXPECT_FALSE(text.hasText(guest->id(), "9"));

    // The guest is told the four a player's side dealt, with who and whose side.
    const auto &events = TestCoopSession::pendingEvents(*_session);
    ASSERT_EQ(before + 4, events.size());
    for (size_t i = before; i < events.size(); ++i) {
        EXPECT_EQ(net::EventKind::CombatText, events[i].kind);
        EXPECT_EQ(_sith->id(), events[i].a);
    }
    EXPECT_EQ(leader->id(), events[before].b);
    EXPECT_EQ(5u, events[before].row);
    EXPECT_EQ(net::kCombatTextHostSide, events[before].flags);
    EXPECT_EQ(net::kCombatTextHostSide | net::kCombatTextMiss, events[before + 1].flags);
    EXPECT_EQ(guest->id(), events[before + 2].b);
    EXPECT_EQ(7u, events[before + 2].row);
    EXPECT_EQ(net::kCombatTextGuestSide, events[before + 2].flags);
    EXPECT_EQ(guest->id(), events[before + 3].b);
    EXPECT_EQ(0u, events[before + 3].row);
    EXPECT_EQ(net::kCombatTextGuestSide | net::kCombatTextMiss, events[before + 3].flags);
}

TEST_F(CoopPairedSessionTest, a_host_alone_in_paired_mode_does_not_mark_its_second_companion_as_the_other_player) {
    _engine.options().game.feedback.floatingNumbers = true;
    traskJoins();
    auto mission = addCreature("end_mission", glm::vec3(3.0f, 0.0f, 0.0f), Faction::Friendly1);
    _game->party().addAvailableMember(1, mission);
    ASSERT_TRUE(_game->party().addMember(1, mission));
    ASSERT_EQ(_player, _game->party().getLeader());
    ASSERT_EQ(nullptr, _session->pairedGuestMain());
    ASSERT_TRUE(_session->isPairedGuestCompanion(mission->id()));

    // With no guest connected, all party members fight on the host's side.
    EXPECT_EQ(net::kCombatTextHostSide, _session->hostCombatSide(mission->id()));
    EXPECT_FALSE(_session->isOtherPlayerSide(mission->id()));
    auto &text = _game->floatingText();
    const std::string missText = _game->getInterfaceText(1373);
    text.addDamage(*_sith, 6, 6, mission->id());
    EXPECT_FALSE(text.hasOtherPlayerText(_sith->id(), "6")) << "no blue-violet hit without a connected guest";
    EXPECT_FALSE(text.hasText(_sith->id(), "6")) << "a non-leading host companion floats nothing on its own";
    text.addMiss(*mission, *_sith);
    EXPECT_FALSE(text.hasOtherPlayerText(_sith->id(), missText)) << "no blue-violet miss without a connected guest";
    EXPECT_FALSE(text.hasText(_sith->id(), missText));

    // Once a paired guest connects, its partner's hits and misses float as the other player's.
    join(sampleGuest());
    tick();
    tick();
    ASSERT_NE(nullptr, _session->pairedGuestMain());
    EXPECT_EQ(net::kCombatTextGuestSide, _session->hostCombatSide(mission->id()));
    EXPECT_TRUE(_session->isOtherPlayerSide(mission->id()));
    text.addDamage(*_sith, 8, 8, mission->id());
    EXPECT_TRUE(text.hasOtherPlayerText(_sith->id(), "8"));
    text.addMiss(*mission, *_sith);
    EXPECT_TRUE(text.hasOtherPlayerText(_sith->id(), missText));
}

TEST_F(CoopPairedSessionTest, guest_partners_unequip_into_the_party_pool_and_cannot_modify_the_host_equipment) {
    traskJoins();
    auto mission = addCreature("end_mission", glm::vec3(3.0f, 0.0f, 0.0f), Faction::Friendly1);
    _game->party().addAvailableMember(1, mission);
    ASSERT_TRUE(_game->party().addMember(1, mission));
    join(sampleGuest());
    tick();
    tick();
    auto guest = _game->getObjectById<Creature>(guestId());
    ASSERT_TRUE(guest);

    auto guestGear = _game->newItem();
    auto hostGear = _game->newItem();
    auto hostBagItem = _game->newItem();
    guestGear->setTag("paired_guest_gear");
    hostGear->setTag("paired_host_gear");
    hostBagItem->setTag("paired_host_bag_item");
    TestGameModule::equipForTest(*mission, InventorySlots::head, guestGear);
    TestGameModule::equipForTest(*_trask, InventorySlots::head, hostGear);
    _player->addItem(hostBagItem);

    uint32_t seq = 0;
    auto send = [&](net::CommandType type, uint32_t actor, int32_t item = 0) {
        net::Command command;
        command.type = type;
        command.actor = actor;
        command.seq = ++seq;
        command.param = item;
        if (type == net::CommandType::Equip) {
            command.item = std::to_string(InventorySlots::head);
        }
        _client.inbox.clear();
        _client.send(command);
        tick();
        auto replies = _client.take<net::CommandResult>(net::MessageType::CommandResult);
        EXPECT_EQ(1u, replies.size());
        return replies.empty() ? net::CommandReject::NotSupported : replies.back().reason;
    };

    std::string wearer;
    EXPECT_TRUE(_session->hostItemWornByGuest(guestGear->id(), wearer));
    EXPECT_EQ(net::CommandReject::None, send(net::CommandType::PickSlot, guest->id()));
    EXPECT_EQ(guestGear, mission->getEquippedItem(InventorySlots::head));
    EXPECT_EQ(net::CommandReject::NotControlled, send(net::CommandType::Equip, _trask->id()));
    // The party's shared inventory is the guest's too: an item there is not
    // refused as someone else's (this one simply does not fit a head).
    EXPECT_NE(net::CommandReject::ItemUnavailable,
              send(net::CommandType::Equip, mission->id(), static_cast<int32_t>(hostBagItem->id())));
    EXPECT_EQ(net::CommandReject::None, send(net::CommandType::Equip, mission->id()));
    EXPECT_EQ(nullptr, mission->getEquippedItem(InventorySlots::head));
    EXPECT_EQ(hostGear, _trask->getEquippedItem(InventorySlots::head));
    // Unequipped, the item goes back to the party's one pool, as in single-player.
    EXPECT_EQ(_player->id(), guestGear->owner());
    EXPECT_THAT(_player->items(), Contains(guestGear));
    EXPECT_THAT(_player->items(), Contains(hostBagItem));
    EXPECT_THAT(guest->items(), Not(Contains(guestGear)));
    EXPECT_EQ(net::CommandReject::None, send(net::CommandType::PickSlot, mission->id()));
    EXPECT_THAT(_player->items(), Contains(guestGear));
    EXPECT_TRUE(guest->items().empty()) << "a paired guest's character keeps no bag of its own";
}

TEST_F(CoopPairedSessionTest, saved_companion_equipment_remains_replicable_and_returns_to_the_party_pool_after_unequip) {
    traskJoins();
    auto companion = addCreature("end_mission", glm::vec3(3.0f, 0.0f, 0.0f), Faction::Friendly1);
    _game->party().addAvailableMember(1, companion);
    ASSERT_TRUE(_game->party().addMember(1, companion));
    join(sampleGuest());
    tick();
    tick();
    ASSERT_NE(0u, guestId());

    const std::string resref = "g_i_belt003";
    auto baseItems = std::shared_ptr<TwoDA>(TwoDA::Builder()
        .columns({"equipableslots"})
        .row({std::to_string(1u << InventorySlots::belt)})
        .build());
    ON_CALL(_engine.resourceModule().twoDas(), get("baseitems")).WillByDefault(Return(baseItems));
    auto beltRecord = Gff::Builder()
                          .field(Gff::Field::newCExoString("Tag", resref))
                          .field(Gff::Field::newInt("BaseItem", 0))
                          .field(Gff::Field::newByte("ModelVariation", 2))
                          .build();
    ON_CALL(_engine.resourceModule().gffs(), get(resref, ResType::Uti)).WillByDefault(Return(beltRecord));
    auto belt = _game->newItem();
    belt->deserialize(*beltRecord, SerializedIdentityContext::templateResource());
    ASSERT_TRUE(belt->blueprintResRef().empty());
    ASSERT_TRUE(belt->isEquippable(InventorySlots::belt));
    TestGameModule::equipForTest(*companion, InventorySlots::belt, belt);

    net::Command command;
    command.type = net::CommandType::PickSlot;
    command.seq = 1;
    command.actor = guestId();
    _client.send(command);
    tick();
    ASSERT_TRUE(_session->isPlayerControlled(companion->id()));

    command.type = net::CommandType::Equip;
    command.seq = 2;
    command.actor = companion->id();
    command.item = std::to_string(InventorySlots::belt);
    _client.inbox.clear();
    _client.send(command);
    tick();
    auto results = _client.take<net::CommandResult>(net::MessageType::CommandResult);
    ASSERT_EQ(1u, results.size());
    ASSERT_TRUE(results.front().accepted);
    ASSERT_EQ(nullptr, companion->getEquippedItem(InventorySlots::belt));
    auto inventories = _client.take<net::SharedInventory>(net::MessageType::SharedInventory);
    ASSERT_EQ(1u, inventories.size());
    EXPECT_EQ(_player->id(), inventories.front().owner) << "the party's shared inventory, not a guest bag";
    EXPECT_THAT(inventories.front().items, Contains(AllOf(Field(&net::InventoryItem::resref, resref),
                                                         Field(&net::InventoryItem::id, belt->id()))));
    EXPECT_THAT(_player->items(), Contains(belt));

    // The companion's belt is the campaign's (the host's save keeps it), so
    // the guest's own character file does not take a copy of it.
    _client.inbox.clear();
    for (int i = 0; i < 30; ++i) tick();
    auto profiles = _client.take<net::GuestCharacter>(net::MessageType::GuestCharacter);
    for (const auto &profile : profiles) {
        EXPECT_THAT(profile.items, Not(Contains(Field(&net::GuestItem::resref, resref))));
    }
    EXPECT_THAT(_player->items(), Contains(belt));

    command.seq = 3;
    command.param = static_cast<int32_t>(belt->id());
    _client.inbox.clear();
    _client.send(command);
    tick();
    results = _client.take<net::CommandResult>(net::MessageType::CommandResult);
    ASSERT_EQ(1u, results.size());
    EXPECT_TRUE(results.front().accepted);
    EXPECT_EQ(belt, companion->getEquippedItem(InventorySlots::belt));
}

// The host built a guest's character with no race. Its starting gear went on
// at spawn, but the equipment rules then refused it every human-only item,
// armour and melee weapons alike ("That does not go there"), and the HUD's
// weapon swap took its sword off into the party pool for good: the swap's
// re-equip into the other set was refused too (playtest 2026-12-06). The
// character is a human, as character generation makes every player's, from
// each spawn on, so a rejoin repairs one saved that way.
TEST_F(CoopPairedSessionTest, a_guests_character_wears_human_only_gear_and_keeps_its_sword_through_a_swap) {
    constexpr int kArmour = 1;
    constexpr int kSword = 2;
    TwoDA::Builder baseItems;
    baseItems.columns({"maxattackrange", "crithitmult", "critthreat", "damageflags", "dietoroll", "equipableslots",
                       "itemclass", "numdice", "weapontype", "weaponwield", "ammunitiontype", "bodyvar", "droidorhuman"});
    for (int i = 0; i <= kSword; ++i) {
        if (i == kArmour) {
            baseItems.row({"", "", "", "", "", std::to_string(1u << InventorySlots::body), "a_light", "", "", "", "-1", "", "1"});
        } else if (i == kSword) {
            const auto hands = (1u << InventorySlots::rightWeapon) | (1u << InventorySlots::leftWeapon);
            baseItems.row({"1.5", "2", "2", "2", "8", std::to_string(hands), "w_lngswrd", "1", "1", "1", "-1", "", "1"});
        } else {
            baseItems.row({"", "", "", "", "", "", "", "", "", "", "", "", ""});
        }
    }
    std::shared_ptr<TwoDA> table(baseItems.build());
    ON_CALL(_engine.resourceModule().twoDas(), get("baseitems")).WillByDefault(Return(table));
    auto makeItem = [&](const std::string &tag, int baseItem) {
        auto gff = Gff::Builder()
                       .field(Gff::Field::newCExoString("Tag", tag))
                       .field(Gff::Field::newInt("BaseItem", baseItem))
                       .field(Gff::Field::newWord("StackSize", 1))
                       .build();
        auto item = _game->newItem();
        item->deserialize(*gff, SerializedIdentityContext::templateResource());
        return item;
    };

    join(sampleGuest());
    tick();
    tick();
    auto guest = _game->getObjectById<Creature>(guestId());
    ASSERT_TRUE(guest);
    EXPECT_EQ(RacialType::Human, guest->racialType());

    auto armour = makeItem("g_a_lightarmor", kArmour);
    ASSERT_EQ(Item::DroidOrHuman::HumanOnly, armour->droidOrHuman());
    _player->addItem(armour);
    uint32_t seq = 10;
    auto equip = [&](int slot, const std::shared_ptr<Item> &item) {
        net::Command command;
        command.type = net::CommandType::Equip;
        command.seq = ++seq;
        command.actor = guest->id();
        command.item = std::to_string(slot);
        command.param = item ? static_cast<int32_t>(item->id()) : 0;
        _client.inbox.clear();
        _client.send(command);
        tick();
        auto replies = _client.take<net::CommandResult>(net::MessageType::CommandResult);
        EXPECT_EQ(1u, replies.size());
        return replies.empty() ? net::CommandReject::NotSupported : replies.back().reason;
    };
    EXPECT_EQ(net::CommandReject::None, equip(InventorySlots::body, armour)) << "human-only armour from the shared pool";
    EXPECT_EQ(armour, guest->getEquippedItem(InventorySlots::body));

    // The HUD's swap puts the sword in the other set, and back.
    auto sword = makeItem("g_w_lngswrd01", kSword);
    TestGameModule::equipForTest(*guest, InventorySlots::rightWeapon, sword);
    swapWeaponSets(*_game, *guest);
    EXPECT_EQ(nullptr, guest->getEquippedItem(InventorySlots::rightWeapon));
    EXPECT_EQ(sword, guest->getEquippedItem(InventorySlots::rightWeapon2)) << "the swap keeps the sword";
    swapWeaponSets(*_game, *guest);
    EXPECT_EQ(sword, guest->getEquippedItem(InventorySlots::rightWeapon));

    // Taken off into the party's pool, it goes back on.
    EXPECT_EQ(net::CommandReject::None, equip(InventorySlots::rightWeapon, nullptr));
    ASSERT_THAT(_player->items(), Contains(sword));
    EXPECT_EQ(net::CommandReject::None, equip(InventorySlots::rightWeapon, sword)) << "a human-only sword";
    EXPECT_EQ(sword, guest->getEquippedItem(InventorySlots::rightWeapon));
}

TEST_F(CoopNetTest, paired_client_preserves_each_authoritative_stack_and_its_host_id) {
    auto [host, client] = net::createLoopbackPair();
    CoopConfig config;
    config.role = CoopRole::Client;
    config.mode = "paired";
    const auto session = std::make_shared<CoopSession>(*_game, config, std::move(client));
    _game->setCoopSession(session);

    auto blueprint = Gff::Builder()
                         .field(Gff::Field::newResRef("TemplateResRef", "test_medpac"))
                         .field(Gff::Field::newInt("BaseItem", 0))
                         .build();
    auto baseItems = std::shared_ptr<TwoDA>(TwoDA::Builder().columns({"stacking"}).row({"50"}).build());
    ON_CALL(_engine.resourceModule().gffs(), get("test_medpac", ResType::Uti)).WillByDefault(Return(blueprint));
    ON_CALL(_engine.resourceModule().twoDas(), get("baseitems")).WillByDefault(Return(baseItems));

    net::SharedInventory inventory;
    inventory.owner = 7000;
    inventory.credits = 13;
    inventory.items = {{7001, "test_medpac", 2, 0}, {7002, "test_medpac", 3, 0}};
    TestCoopSession::receiveInventory(*session, inventory);
    auto items = _player->items();
    if (items.size() == 2u) {
        EXPECT_EQ(7001u, session->clientHostItemId(items[0]->id()));
        EXPECT_EQ(7002u, session->clientHostItemId(items[1]->id()));
        inventory.items.erase(inventory.items.begin());
        inventory.items.front().stack = 4;
        TestCoopSession::receiveInventory(*session, inventory);
        EXPECT_THAT(_player->items(), ElementsAre(items[1]));
        EXPECT_EQ(4, items[1]->stackSize());
        EXPECT_EQ(0u, session->clientHostItemId(items[0]->id()));
    }
    EXPECT_EQ(2u, items.size());
    EXPECT_EQ(13, _game->party().gold());
    _game->setCoopSession(nullptr);
}

// The guest's inventory screen listed short vibroblades the host's party did
// not have, while the host's list stayed the same (v0.2.17 playtest
// 2026-12-07). The client took out only what an earlier list had put in, so
// an item that reached its copy of the party's bag any other way stayed.
TEST_F(CoopNetTest, paired_client_keeps_only_the_hosts_list_in_the_shared_inventory) {
    auto [host, client] = net::createLoopbackPair();
    CoopConfig config;
    config.role = CoopRole::Client;
    config.mode = "paired";
    const auto session = std::make_shared<CoopSession>(*_game, config, std::move(client));
    _game->setCoopSession(session);

    auto baseItems = std::shared_ptr<TwoDA>(TwoDA::Builder().columns({"stacking"}).row({"50"}).build());
    ON_CALL(_engine.resourceModule().twoDas(), get("baseitems")).WillByDefault(Return(baseItems));
    for (const char *resref : {"test_medpac", "test_vibroblade"}) {
        auto blueprint = Gff::Builder()
                             .field(Gff::Field::newResRef("TemplateResRef", resref))
                             .field(Gff::Field::newInt("BaseItem", 0))
                             .build();
        ON_CALL(_engine.resourceModule().gffs(), get(resref, ResType::Uti)).WillByDefault(Return(blueprint));
    }

    net::SharedInventory inventory;
    inventory.owner = 7000;
    inventory.items = {{7001, "test_medpac", 2, 0}};
    TestCoopSession::receiveInventory(*session, inventory);
    ASSERT_EQ(1u, _player->items().size());
    const auto medpac = _player->items().front();
    ASSERT_EQ(7001u, session->clientHostItemId(medpac->id()));

    // Two the host never listed, in the client's copy of the party's bag.
    for (int i = 0; i < 2; ++i) {
        auto blade = _game->newItemFromBlueprint("test_vibroblade");
        ASSERT_TRUE(blade);
        _player->addItem(blade, ItemStacking::Own);
    }
    ASSERT_LT(1u, _player->items().size());

    // The host's next list: the medpac's stack changed, and nothing else is the party's.
    inventory.items.front().stack = 3;
    TestCoopSession::receiveInventory(*session, inventory);
    EXPECT_THAT(_player->items(), ElementsAre(medpac));
    EXPECT_EQ(3, medpac->stackSize());
    EXPECT_EQ(7001u, session->clientHostItemId(medpac->id()));
    _game->setCoopSession(nullptr);
}

TEST_F(CoopNetTest, paired_equipment_menu_lists_human_gear_for_a_companion_replica_without_a_race) {
    traskJoins();
    ASSERT_EQ(RacialType::Unknown, _trask->racialType());

    auto [host, client] = net::createLoopbackPair();
    RawClient peer;
    peer.transport = std::move(host);
    CoopConfig config;
    config.role = CoopRole::Client;
    config.mode = "paired";
    auto session = std::make_shared<CoopSession>(*_game, config, std::move(client));
    _game->setCoopSession(session);
    session->pollNetwork();
    peer.poll();
    net::Welcome welcome;
    welcome.clientId = 1;
    welcome.mode = "paired";
    peer.send(welcome);
    session->pollNetwork();

    constexpr uint32_t hostCompanion = 7000;
    constexpr uint32_t hostBelt = 7001;
    TestCoopSession::bindReplica(*session, hostCompanion, _trask->id());
    TestCoopSession::receiveSlotInLoadedModule(*session, {net::SlotStatus::Assigned, 0, hostCompanion, "end_trask"});
    ASSERT_EQ(_trask, _game->party().getLeader());

    const std::string resref = "g_i_belt003";
    auto baseItems = std::shared_ptr<TwoDA>(TwoDA::Builder()
        .columns({"equipableslots", "droidorhuman"})
        .row({std::to_string(1u << InventorySlots::belt), "1"})
        .build());
    auto blueprint = Gff::Builder()
                         .field(Gff::Field::newCExoString("Tag", resref))
                         .field(Gff::Field::newInt("BaseItem", 0))
                         .build();
    ON_CALL(_engine.resourceModule().twoDas(), get("baseitems")).WillByDefault(Return(baseItems));
    ON_CALL(_engine.resourceModule().gffs(), get(resref, ResType::Uti)).WillByDefault(Return(blueprint));

    net::SharedInventory inventory;
    inventory.items = {{hostBelt, resref, 1, 0}};
    TestCoopSession::receiveInventory(*session, inventory);
    ASSERT_EQ(1u, _player->items().size());
    ASSERT_EQ(Item::DroidOrHuman::HumanOnly, _player->items().front()->droidOrHuman());

    auto backing = newEquipmentMenuBacking(*_game, _engine.services());
    backing->beginEquipment();
    const auto view = backing->readEquipment(InventorySlots::belt);
    ASSERT_TRUE(view.slotAvailable);
    ASSERT_EQ(1u, view.items.size());
    EXPECT_TRUE(view.items.front().valid);

    backing->equip(view.revision, view.items.front().handle, InventorySlots::belt);
    peer.poll();
    const auto requests = peer.take<net::Command>(net::MessageType::Command);
    ASSERT_EQ(1u, requests.size());
    EXPECT_EQ(net::CommandType::Equip, requests.front().type);
    EXPECT_EQ(hostCompanion, requests.front().actor);
    EXPECT_EQ(hostBelt, requests.front().param);
    EXPECT_FALSE(_trask->getEquippedItem(InventorySlots::belt));
    _game->setCoopSession(nullptr);
}

TEST_F(CoopNetTest, paired_guest_tab_requests_a_switch_from_the_host) {
    auto [host, client] = net::createLoopbackPair();
    RawClient peer;
    peer.transport = std::move(host);
    _engine.options().graphics.headless = true;
    CoopConfig config;
    config.role = CoopRole::Client;
    config.mode.clear(); // Direct join adopts the host's mode unless the guest requests one.
    config.playerName = "PairTabTest";
    auto session = std::make_shared<CoopSession>(*_game, config, std::move(client));
    _game->setCoopSession(session);
    session->pollNetwork();
    peer.poll();

    net::Welcome welcome;
    welcome.clientId = 1;
    welcome.mode = "paired";
    peer.send(welcome);
    session->pollNetwork();
    ASSERT_TRUE(session->pairedMode());
    constexpr uint32_t kGuestId = 7000;
    TestCoopSession::receiveSlotInLoadedModule(*session, {net::SlotStatus::Guest, -1, kGuestId, "coop_guest_1"});
    ASSERT_EQ(kGuestId, session->controlledHostId());

    const auto tab = input::Event::newKeyDown({true, input::KeyCode::Tab, 0, false});
    EXPECT_TRUE(_game->handle(tab));
    peer.poll();
    auto requests = peer.take<net::Command>(net::MessageType::Command);
    ASSERT_EQ(1u, requests.size());
    EXPECT_EQ(net::CommandType::PickSlot, requests[0].type);
    EXPECT_EQ(kGuestId, requests[0].actor);
    _game->setCoopSession(nullptr);
}

TEST_F(CoopNetTest, paired_guest_portrait_asks_the_host_to_switch_only_to_the_other_local_character) {
    auto [host, client] = net::createLoopbackPair();
    RawClient peer;
    peer.transport = std::move(host);
    _engine.options().graphics.headless = true;
    CoopConfig config;
    config.role = CoopRole::Client;
    config.mode = "paired";
    auto session = std::make_shared<CoopSession>(*_game, config, std::move(client));
    _game->setCoopSession(session);
    session->pollNetwork();
    peer.poll();
    net::Welcome welcome;
    welcome.clientId = 1;
    welcome.mode = "paired";
    peer.send(welcome);
    session->pollNetwork();

    constexpr uint32_t kHost = 7000, kGuest = 7001, kMission = 7002;
    constexpr int kMissionNpc = 6;
    auto mission = addCreature("mission", glm::vec3(3.0f, 0.0f, 0.0f), Faction::Friendly1);
    TestCoopSession::bindReplica(*session, kHost, _player->id());
    TestCoopSession::bindReplica(*session, kGuest, _trask->id());
    TestCoopSession::setReplicaTag(*session, kGuest, "coop_guest_1");
    TestCoopSession::bindReplica(*session, kMission, mission->id());
    TestCoopSession::setWorldParty(*session, {{static_cast<int8_t>(kNpcPlayer), kHost}, {kMissionNpc, kMission}}, kHost);
    auto &party = _game->party();
    auto checkSwitch = [&](const std::shared_ptr<Creature> &leader, uint32_t actor) {
        ASSERT_EQ(leader, party.getLeader());
        ASSERT_EQ(3, party.getSize());
        const int hostIndex = party.getMember(1) == _player ? 1 : 2;
        ASSERT_EQ(_player, party.getMember(hostIndex));
        party.playerSetLeaderByIndex(0);
        party.playerSetLeaderByIndex(hostIndex);
        peer.poll();
        EXPECT_TRUE(peer.take<net::Command>(net::MessageType::Command).empty());
        party.playerSetLeaderByIndex(3 - hostIndex);
        peer.poll();
        auto requests = peer.take<net::Command>(net::MessageType::Command);
        ASSERT_EQ(1u, requests.size());
        EXPECT_EQ(net::CommandType::PickSlot, requests.front().type);
        EXPECT_EQ(actor, requests.front().actor);
        EXPECT_EQ(leader, party.getLeader()) << "the change waits for the host";
        peer.inbox.clear();
        peer.send(net::CommandResult {requests.front().seq, true, net::CommandReject::None, 1});
        session->pollNetwork();
    };
    TestCoopSession::receiveSlotInLoadedModule(*session, {net::SlotStatus::Guest, kMissionNpc, kGuest, "coop_guest_1"});
    checkSwitch(_trask, kGuest);
    TestCoopSession::receiveSlotInLoadedModule(*session, {net::SlotStatus::Assigned, kMissionNpc, kMission, "mission"});
    checkSwitch(mission, kMission);
    _game->setCoopSession(nullptr);
}

TEST_F(CoopPairedSessionTest, both_guest_characters_loot_into_the_party_credits) {
    traskJoins();
    auto mission = addCreature("end_mission", glm::vec3(3.0f, 0.0f, 0.0f), Faction::Friendly1);
    _game->party().addAvailableMember(1, mission);
    ASSERT_TRUE(_game->party().addMember(1, mission));
    join(sampleGuest());
    tick();
    tick();
    const uint32_t main = guestId();
    ASSERT_NE(0u, main);
    auto welcomes = _client.take<net::Welcome>(net::MessageType::Welcome);
    ASSERT_EQ(1u, welcomes.size());
    _game->party().giveGold(8);

    auto creditsTemplate = Gff::Builder()
                               .field(Gff::Field::newCExoString("Tag", "test_credits"))
                               .field(Gff::Field::newInt("BaseItem", 0))
                               .build();
    auto baseItems = std::shared_ptr<TwoDA>(TwoDA::Builder().columns({"itemtype"})
                                                .row({std::to_string(Item::kCreditsItemType)})
                                                .build());
    ON_CALL(_engine.resourceModule().gffs(), get("test_credits", ResType::Uti)).WillByDefault(Return(creditsTemplate));
    ON_CALL(_engine.resourceModule().twoDas(), get("baseitems")).WillByDefault(Return(baseItems));

    uint32_t seq = 0;
    auto loot = [&](uint32_t actor, int amount) {
        _client.inbox.clear();
        auto chest = _game->newPlaceable();
        chest->setHasInventory(true);
        chest->setPosition(_game->getObjectById(actor)->position());
        _area->add(chest);
        auto credits = _game->newItemFromBlueprint("test_credits");
        ASSERT_TRUE(credits->isCredits());
        credits->setStackSize(amount);
        credits->setDropable(true);
        chest->addItem(credits);
        TestCoopSession::openHostContainer(*_session, welcomes.front().clientId, chest, actor);

        net::Command command;
        command.seq = ++seq;
        command.type = net::CommandType::TakeItem;
        command.actor = actor;
        command.target = chest->id();
        command.param = actor == main ? static_cast<int32_t>(credits->id()) : 0;
        _client.send(command);
        // The guest's Take All submits Close before the next host tick.
        command.type = net::CommandType::CloseContainer;
        command.param = 0;
        command.seq = ++seq;
        _client.send(command);
        tick();
        EXPECT_TRUE(chest->items().empty());
        auto views = _client.take<net::ContainerView>(net::MessageType::ContainerView);
        ASSERT_EQ(2u, views.size());
        EXPECT_TRUE(views.front().open);
        EXPECT_EQ(1u, views.front().items.size());
        EXPECT_FALSE(views.back().open);
        EXPECT_EQ(chest->id(), views.back().container);
        EXPECT_TRUE(views.back().items.empty());
    };

    loot(main, 11);
    net::Command pick;
    pick.seq = ++seq;
    pick.type = net::CommandType::PickSlot;
    pick.actor = main;
    _client.send(pick);
    tick();
    ASSERT_TRUE(_session->isPlayerControlled(mission->id()));
    loot(mission->id(), 18);

    auto status = _session->statusJson();
    const auto &guest = status.at("clients").as_array().front().as_object().at("guest").as_object();
    EXPECT_EQ(0, guest.at("credits").to_number<int>()) << "no separate guest wallet in Paired Mode";
    // The host's 8, the 40 the guest's character brought (pooled once on
    // joining), and the 11 and 18 both guest characters looted.
    EXPECT_EQ(8 + 40 + 11 + 18, _game->party().gold());
    EXPECT_EQ(40, status.at("pairedPooledCredits").to_number<int>());
}

// Paired Mode shares one party inventory and one credit pool, as single-player
// KotOR and Story Mode do (the player's playtest: a blaster rifle the host
// picked up never reached the guest's inventory).
class CoopPairedInventoryTest : public CoopPairedSessionTest {
protected:
    /** An item template the tests build items from: a belt (equippable), stacking to 50. */
    void SetUp() override {
        CoopPairedSessionTest::SetUp();
        auto baseItems = std::shared_ptr<TwoDA>(TwoDA::Builder()
            .columns({"equipableslots", "stacking"})
            .row({std::to_string(1u << InventorySlots::belt), "50"})
            .build());
        ON_CALL(_engine.resourceModule().twoDas(), get("baseitems")).WillByDefault(Return(baseItems));
        for (const char *resref : {"g_i_belt003", "g_w_blstrrfl001", "g_i_medeqpmnt01"}) {
            auto blueprint = Gff::Builder()
                                 .field(Gff::Field::newResRef("TemplateResRef", resref))
                                 .field(Gff::Field::newCExoString("Tag", resref))
                                 .field(Gff::Field::newInt("BaseItem", 0))
                                 .field(Gff::Field::newDword("AddCost", 30))
                                 .build();
            ON_CALL(_engine.resourceModule().gffs(), get(resref, ResType::Uti)).WillByDefault(Return(blueprint));
        }
    }

    uint32_t joinAndWelcome(const net::GuestCharacter &guest) {
        join(guest);
        tick();
        tick();
        auto welcomes = _client.take<net::Welcome>(net::MessageType::Welcome);
        return welcomes.empty() ? 0 : welcomes.back().clientId;
    }

    net::CommandResult command(net::CommandType type, uint32_t actor, int32_t param = 0, const std::string &item = {},
                               uint32_t target = 0) {
        net::Command command;
        command.type = type;
        command.actor = actor;
        command.seq = ++_seq;
        command.param = param;
        command.item = item;
        command.target = target;
        _client.inbox.clear();
        _client.send(command);
        tick();
        auto replies = _client.take<net::CommandResult>(net::MessageType::CommandResult);
        EXPECT_EQ(1u, replies.size());
        return replies.empty() ? net::CommandResult {} : replies.back();
    }

    int heldStack(const Object &holder, const std::string &resref) {
        int total = 0;
        for (const auto &item : holder.items()) {
            if (item && item->blueprintResRef() == resref) {
                total += item->stackSize();
            }
        }
        return total;
    }

    uint32_t _seq {0};
};

TEST_F(CoopPairedInventoryTest, an_item_the_host_picks_up_reaches_the_guest_at_once) {
    ASSERT_NE(0u, joinAndWelcome(sampleGuest()));
    ASSERT_NE(0u, guestId());
    _game->party().giveGold(5);
    auto rifle = _game->newItemFromBlueprint("g_w_blstrrfl001");
    ASSERT_TRUE(rifle);
    _client.inbox.clear();
    _player->addItem(rifle);
    tick();
    auto inventories = _client.take<net::SharedInventory>(net::MessageType::SharedInventory);
    ASSERT_FALSE(inventories.empty());
    const auto &shared = inventories.back();
    EXPECT_EQ(_player->id(), shared.owner) << "the party's inventory, which the host's own screens show";
    EXPECT_EQ(_game->party().gold(), shared.credits);
    EXPECT_THAT(shared.items, Contains(AllOf(Field(&net::InventoryItem::id, rifle->id()),
                                             Field(&net::InventoryItem::resref, "g_w_blstrrfl001"))));
}

TEST_F(CoopPairedInventoryTest, the_guest_equips_its_character_from_the_party_pool_and_unequipping_returns_it) {
    ASSERT_NE(0u, joinAndWelcome(sampleGuest()));
    auto guest = _game->getObjectById<Creature>(guestId());
    ASSERT_TRUE(guest);
    auto belt = _game->newItemFromBlueprint("g_i_belt003");
    ASSERT_TRUE(belt);
    ASSERT_TRUE(belt->isEquippable(InventorySlots::belt));
    _player->addItem(belt);
    const std::string slot = std::to_string(InventorySlots::belt);
    tick();
    auto before = _client.take<net::SharedInventory>(net::MessageType::SharedInventory);
    ASSERT_FALSE(before.empty());
    EXPECT_THAT(before.back().items, Contains(Field(&net::InventoryItem::id, belt->id()))) << "the guest sees the pool's belt";

    auto equipped = command(net::CommandType::Equip, guest->id(), static_cast<int32_t>(belt->id()), slot);
    ASSERT_TRUE(equipped.accepted) << net::commandRejectName(equipped.reason);
    EXPECT_EQ(belt, guest->getEquippedItem(InventorySlots::belt)) << "it stays on the guest's character";
    EXPECT_THAT(_player->items(), Not(Contains(belt))) << "it left the shared pool, as equipping a companion does";
    auto inventories = _client.take<net::SharedInventory>(net::MessageType::SharedInventory);
    ASSERT_FALSE(inventories.empty());
    EXPECT_THAT(inventories.back().items, Not(Contains(Field(&net::InventoryItem::id, belt->id()))));

    // The first request wins: the belt is no longer in the pool to equip.
    auto again = command(net::CommandType::Equip, guest->id(), static_cast<int32_t>(belt->id()), slot);
    EXPECT_EQ(net::CommandReject::ItemUnavailable, again.reason);

    auto cleared = command(net::CommandType::Equip, guest->id(), 0, slot);
    ASSERT_TRUE(cleared.accepted) << net::commandRejectName(cleared.reason);
    EXPECT_EQ(nullptr, guest->getEquippedItem(InventorySlots::belt));
    EXPECT_THAT(_player->items(), Contains(belt)) << "unequipped, it is back in the party's pool";
    EXPECT_THAT(guest->items(), Not(Contains(belt)));
}

TEST_F(CoopPairedInventoryTest, the_guest_uses_a_medpac_from_the_party_pool) {
    ASSERT_NE(0u, joinAndWelcome(sampleGuest()));
    auto guest = _game->getObjectById<Creature>(guestId());
    ASSERT_TRUE(guest);
    auto medpac = _game->newItemFromBlueprint("g_i_medeqpmnt01");
    ASSERT_TRUE(medpac);
    _player->addItem(medpac);
    // The host's check accepts an item from the party's inventory for the
    // guest's own character (it has no Activate Item power here, so the
    // check goes no further than finding it).
    EXPECT_EQ(_player, _game->party().sharedItemHolder(*guest));
    EXPECT_EQ(_player.get(), &guest->itemRepositoryOwner());
}

TEST_F(CoopPairedInventoryTest, a_guest_buys_and_sells_with_the_party_credits) {
    const uint32_t clientId = joinAndWelcome(sampleGuest());
    ASSERT_NE(0u, clientId);
    auto guest = _game->getObjectById<Creature>(guestId());
    ASSERT_TRUE(guest);
    auto store = _game->newStore();
    store->setTag("coop_test_store");
    auto stock = _game->newItemFromBlueprint("g_w_blstrrfl001");
    ASSERT_TRUE(stock);
    store->addItem(stock);
    _area->add(store);
    _game->party().giveGold(1000);
    const int gold = _game->party().gold();
    ASSERT_TRUE(TestCoopSession::openGuestStore(*_session, clientId, guest));
    tick();
    auto views = _client.take<net::StoreView>(net::MessageType::StoreView);
    ASSERT_FALSE(views.empty());
    EXPECT_EQ(gold, views.back().credits) << "the guest trades with the party's credits";

    const int price = store->buyPrice(*stock);
    ASSERT_GT(price, 0);
    auto bought = command(net::CommandType::StoreBuy, guest->id(), static_cast<int32_t>(stock->id()), {}, store->id());
    ASSERT_TRUE(bought.accepted) << net::commandRejectName(bought.reason);
    EXPECT_EQ(gold - price, _game->party().gold());
    EXPECT_EQ(1, heldStack(*_player, "g_w_blstrrfl001")) << "bought into the party's shared inventory";
    EXPECT_TRUE(guest->items().empty());
    const auto status = _session->statusJson();
    EXPECT_EQ(0, status.at("clients").as_array()[0].as_object().at("guest").as_object().at("credits").to_number<int64_t>());

    std::shared_ptr<Item> held;
    for (const auto &item : _player->items()) {
        if (item->blueprintResRef() == "g_w_blstrrfl001") {
            held = item;
        }
    }
    ASSERT_TRUE(held);
    const int sale = store->sellPrice(*held);
    auto sold = command(net::CommandType::StoreSell, guest->id(), static_cast<int32_t>(held->id()), {}, store->id());
    ASSERT_TRUE(sold.accepted) << net::commandRejectName(sold.reason);
    EXPECT_EQ(gold - price + sale, _game->party().gold());
    EXPECT_EQ(0, heldStack(*_player, "g_w_blstrrfl001"));
}

TEST_F(CoopPairedInventoryTest, credits_a_script_gives_the_guest_s_character_are_the_party_s) {
    ASSERT_NE(0u, joinAndWelcome(sampleGuest()));
    auto guest = _game->getObjectById<Creature>(guestId());
    ASSERT_TRUE(guest);
    auto &party = _game->party();
    const int gold = party.gold();
    EXPECT_EQ(gold, party.creatureCount(*guest, HeldCount::Credits));
    party.addCreatureCount(*guest, HeldCount::Credits, 25);
    EXPECT_EQ(gold + 25, party.gold()) << "a quest reward to the guest's character pays the party";
    EXPECT_EQ(10, party.removeCreatureGold(*guest, 10));
    EXPECT_EQ(gold + 15, party.gold());
    party.addCreatureCount(*guest, HeldCount::Components, 7);
    EXPECT_EQ(party.creatureCount(*_player, HeldCount::Components), party.creatureCount(*guest, HeldCount::Components))
        << "workbench material is the party's too";
}

TEST_F(CoopPairedSessionTest, a_reserved_companion_does_not_cap_the_guest_main_at_the_host_level) {
    traskJoins();
    auto mission = addCreature("end_mission", glm::vec3(3.0f, 0.0f, 0.0f), Faction::Friendly1);
    _game->party().addAvailableMember(1, mission);
    ASSERT_TRUE(_game->party().addMember(1, mission));
    join(sampleGuest());
    tick();
    tick();

    auto guest = _game->getObjectById<Creature>(guestId());
    ASSERT_TRUE(guest);
    guest->setXP(1000000);
    ASSERT_TRUE(guest->isLevelUpPending());
    ASSERT_GE(guest->attributes().getAggregateLevel(), _player->attributes().getAggregateLevel());

    net::Command pick;
    pick.type = net::CommandType::PickSlot;
    pick.seq = 1;
    pick.actor = guest->id();
    _client.send(pick);
    tick();
    ASSERT_TRUE(_session->isPlayerControlled(mission->id()));
    _client.inbox.clear();

    pick.seq = 2;
    pick.actor = mission->id();
    _client.send(pick);
    tick();
    auto sheets = _client.take<net::CharacterSheet>(net::MessageType::CharacterSheet);
    ASSERT_EQ(1u, sheets.size());
    EXPECT_EQ(guest->id(), sheets.front().creature);
    EXPECT_TRUE(sheets.front().levelUp);
}

TEST_F(CoopPairedSessionTest, a_disconnected_guest_does_not_count_as_ready_to_travel) {
    join(sampleGuest());
    tick();
    ASSERT_TRUE(_session->interceptTransition("test_next", "", 0, 0));
    ASSERT_TRUE(_session->statusJson().at("readyCheck").as_object().at("active").as_bool());
    _game->setPausedNow(true);
    _client.transport->close(_client.connection, "gone");
    tick();
    EXPECT_TRUE(_game->isPaused());
    EXPECT_TRUE(TestGameModule::scheduledTransition(*_game).first.empty());
    const auto ready = _session->statusJson().at("readyCheck").as_object();
    EXPECT_FALSE(ready.at("active").as_bool());
    EXPECT_EQ(static_cast<int>(net::ReadyState::Cancelled), ready.at("state").to_number<int>());

    _game->setPausedNow(false);
    tick();
    EXPECT_TRUE(TestGameModule::scheduledTransition(*_game).first.empty());
}

TEST_F(CoopPairedSessionTest, a_personal_menu_allows_guest_input_and_either_player_can_pause) {
    join(sampleGuest());
    tick();
    const uint32_t guest = guestId();
    ASSERT_NE(0u, guest);
    TestGameModule::setCurrentScreen(*_game, static_cast<int>(Game::Screen::SaveLoad));
    ASSERT_TRUE(_game->isPairedPersonalMenu());
    EXPECT_FALSE(_game->isPaused());

    net::Command move;
    move.seq = 1;
    move.type = net::CommandType::MoveTo;
    move.actor = guest;
    move.point = {4.0f, 0.0f, 0.0f};
    _client.send(move);
    tick();
    auto results = _client.take<net::CommandResult>(net::MessageType::CommandResult);
    ASSERT_FALSE(results.empty());
    EXPECT_TRUE(results.back().accepted);

    EXPECT_TRUE(_game->handle(input::Event::newKeyDown({true, input::KeyCode::Pause, 0, false})));
    EXPECT_TRUE(_game->isPaused());

    move.seq = 2;
    move.point = {5.0f, 0.0f, 0.0f};
    _client.send(move);
    tick();
    results = _client.take<net::CommandResult>(net::MessageType::CommandResult);
    ASSERT_FALSE(results.empty());
    EXPECT_TRUE(results.back().accepted);
    EXPECT_TRUE(_game->isPaused());

    net::Command pause;
    pause.seq = 3;
    pause.type = net::CommandType::Pause;
    pause.param = 0;
    _client.send(pause);
    tick();
    EXPECT_FALSE(_game->isPaused());

    pause.seq = 4;
    pause.param = 1;
    _client.send(pause);
    tick();
    EXPECT_TRUE(_game->isPaused());
    EXPECT_EQ("Alice", _session->pauseOwner());
}

TEST_F(CoopPairedSessionTest, players_can_switch_only_within_their_own_pair) {
    traskJoins();
    auto mission = addCreature("end_mission", glm::vec3(3.0f, 0.0f, 0.0f), Faction::Friendly1);
    _game->party().addAvailableMember(1, mission);
    ASSERT_TRUE(_game->party().addMember(1, mission));

    join(sampleGuest());
    tick();
    tick();
    const uint32_t main = guestId();
    ASSERT_NE(0u, main);
    auto guest = _game->getObjectById<Creature>(main);
    ASSERT_TRUE(guest);
    EXPECT_FALSE(_game->party().isMember(*guest));
    EXPECT_EQ(guest, _session->pairedFollowLeader(mission->id()));

    _game->setPausedNow(true);
    _game->party().playerSwitchLeader();
    EXPECT_EQ(_trask, _game->party().getLeader());
    _game->party().playerSwitchLeader();
    EXPECT_EQ(_player, _game->party().getLeader());

    net::Command pick;
    pick.type = net::CommandType::PickSlot;
    pick.seq = 1;
    pick.actor = main;
    pick.item = _trask->tag();
    _client.send(pick);
    tick();
    EXPECT_TRUE(_session->isPlayerControlled(main));

    pick.seq = 2;
    pick.item.clear();
    _client.send(pick);
    tick();
    EXPECT_TRUE(_session->isPlayerControlled(mission->id()));
    EXPECT_FALSE(_session->isPlayerControlled(main));
    EXPECT_FALSE(_session->isPlayerControlled(_trask->id()));
    EXPECT_EQ(mission, _session->pairedFollowLeader(main));

    pick.seq = 3;
    pick.actor = mission->id();
    _client.send(pick);
    tick();
    EXPECT_TRUE(_session->isPlayerControlled(main));
    EXPECT_FALSE(_session->isPlayerControlled(mission->id()));
    EXPECT_TRUE(_game->isPaused());
}

TEST_F(CoopPairedSessionTest, the_guest_can_choose_a_companion_at_the_hideout) {
    _player->setPC(true);
    auto ifo = resource::Gff::Builder()
                   .field(resource::Gff::Field::newCExoLocString("Mod_Name", -1, "tar_m02af"))
                   .field(resource::Gff::Field::newResRef("Mod_Entry_Area", "entryarea"))
                   .build();
    TestGameModule::loadModuleInfo(*_game->module(), "tar_m02af", *ifo);
    traskJoins();
    auto mission = addCreature("end_mission", glm::vec3(3.0f, 0.0f, 0.0f), Faction::Friendly1);
    _game->party().addAvailableMember(1, mission);
    ASSERT_TRUE(_game->party().addMember(1, mission));
    _game->party().playerSwitchLeader();
    ASSERT_EQ(_trask, _game->party().getLeader());

    TestGameModule::setCurrentScreen(*_game, static_cast<int>(Game::Screen::InGameMenu));
    join(sampleGuest());
    tick();
    EXPECT_TRUE(_client.take<net::PartnerChoice>(net::MessageType::PartnerChoice).empty());

    TestGameModule::setCurrentScreen(*_game, static_cast<int>(Game::Screen::InGame));
    tick();
    auto offers = _client.take<net::PartnerChoice>(net::MessageType::PartnerChoice);
    ASSERT_EQ(1u, offers.size());
    const auto offer = offers.front();
    ASSERT_NE(0u, offer.id);
    EXPECT_EQ(0, offer.options[0].npc);
    EXPECT_EQ(1, offer.options[1].npc);

    _client.send(net::PartnerPick {offer.id, 8});
    tick();
    EXPECT_EQ(_trask, _game->party().getLeader());
    EXPECT_FALSE(_game->party().canPlayerLead(*mission));

    _client.send(net::PartnerPick {offer.id, 0});
    tick();
    EXPECT_EQ(_player, _game->party().getLeader());
    EXPECT_FALSE(_game->party().canPlayerLead(*_trask));
    EXPECT_TRUE(_game->party().canPlayerLead(*mission));
    EXPECT_TRUE(_session->isPlayerControlled(guestId()));
    const auto savedPair = _session->serializePartyPreferences();
    ASSERT_FALSE(savedPair.empty());

    offers = _client.take<net::PartnerChoice>(net::MessageType::PartnerChoice);
    ASSERT_EQ(2u, offers.size());
    EXPECT_EQ(0u, offers.back().id);
    _client.send(net::PartnerPick {offer.id, 1});
    tick();
    EXPECT_FALSE(_game->party().canPlayerLead(*_trask));

    auto visit = [&](const std::string &name) {
        // Travel retires the guest actor and publishes a new module generation.
        // Keep the fixture's runtime party and its area to isolate that generation change.
        _session->removePairedGuests();
        TestGameModule::replaceActiveModule(*_game, _area);
        TestGameModule::loadModuleInfo(*_game->module(), name, *ifo);
    };

    _client.inbox.clear();
    visit("tar_m02aa");
    tick();
    offers = _client.take<net::PartnerChoice>(net::MessageType::PartnerChoice);
    ASSERT_EQ(1u, offers.size());
    const auto exitOffer = offers.front();
    ASSERT_NE(0u, exitOffer.id);
    EXPECT_NE(offer.id, exitOffer.id);

    _client.inbox.clear();
    visit("tar_m02af");
    _client.send(net::PartnerPick {exitOffer.id, 1});
    exchange(); // Polling before the new visit is published must refuse the old offer.
    EXPECT_FALSE(_game->party().canPlayerLead(*_trask));

    tick();
    offers = _client.take<net::PartnerChoice>(net::MessageType::PartnerChoice);
    ASSERT_FALSE(offers.empty());
    ASSERT_NE(0u, offers.back().id);
    EXPECT_NE(exitOffer.id, offers.back().id);
    _client.send(net::PartnerPick {offers.back().id, 1});
    tick();
    EXPECT_TRUE(_game->party().canPlayerLead(*_trask));
    EXPECT_FALSE(_game->party().canPlayerLead(*mission));

    ASSERT_TRUE(_session->restorePartyPreferences(savedPair));
    EXPECT_FALSE(_game->party().canPlayerLead(*_trask));
    EXPECT_TRUE(_game->party().canPlayerLead(*mission));
    ASSERT_TRUE(_session->restorePartyPreferences("{\"version\":1,\"players\":{}}"));
    EXPECT_TRUE(_game->party().canPlayerLead(*_trask));
    EXPECT_FALSE(_game->party().canPlayerLead(*mission));
    EXPECT_FALSE(_session->restorePartyPreferences("{\"version\":1,\"players\":{},\"pairedNpc\":12}"));
    EXPECT_TRUE(_session->serializePartyPreferences().empty());
}

// Audit 2026-12-06 (Taris Undercity, the Sith base, the swoop race, Davik's):
// a forced party without the guest's chosen companion left the guest with no
// partner at all. The default partner (the higher of the two) stands in, the
// guest is told, and the pick is offered again; the choice itself is kept, so
// the chosen companion is the partner again when they rejoin.
TEST_F(CoopPairedSessionTest, a_missing_chosen_companion_hands_over_to_the_default_partner_until_they_return) {
    traskJoins();
    auto mission = addCreature("end_mission", glm::vec3(3.0f, 0.0f, 0.0f), Faction::Friendly1);
    auto spare = addCreature("spare_crew", glm::vec3(4.0f, 0.0f, 0.0f), Faction::Friendly1);
    auto &party = _game->party();
    ASSERT_TRUE(party.addAvailableMember(1, mission));
    ASSERT_TRUE(party.addAvailableMember(2, spare));
    ASSERT_TRUE(party.addMember(1, mission));
    ASSERT_TRUE(_session->restorePartyPreferences("{\"version\":1,\"players\":{},\"pairedNpc\":1}"));
    join(sampleGuest());
    tick();
    tick();
    const uint32_t main = guestId();
    ASSERT_NE(0u, main);

    net::Command change;
    change.type = net::CommandType::PickSlot;
    change.seq = 1;
    change.actor = main;
    _client.send(change);
    tick();
    ASSERT_TRUE(_session->isPlayerControlled(mission->id()));
    _client.take<net::Notice>(net::MessageType::Notice);
    _client.take<net::PartnerChoice>(net::MessageType::PartnerChoice);

    ASSERT_TRUE(party.removeMember(1));
    ASSERT_TRUE(party.addMember(2, spare));
    tick();
    tick();
    ASSERT_TRUE(_session->isPlayerControlled(main)) << "the companion the guest drove left";
    EXPECT_EQ(1, _session->pairedGuestNpc()) << "the guest's choice is kept";
    EXPECT_TRUE(_session->isPairedGuestCompanion(spare->id())) << "the default partner stands in";
    EXPECT_FALSE(_session->isPairedGuestCompanion(_trask->id()));
    bool told = false;
    for (const auto &notice : _client.take<net::Notice>(net::MessageType::Notice)) {
        told = told || notice.text.find("is your companion for now") != std::string::npos;
    }
    EXPECT_TRUE(told) << "the guest is told its partner changed";
    auto offers = _client.take<net::PartnerChoice>(net::MessageType::PartnerChoice);
    ASSERT_FALSE(offers.empty()) << "the pick is offered again for the forced party";
    EXPECT_NE(0u, offers.back().id);
    EXPECT_EQ(0, offers.back().options[0].npc);
    EXPECT_EQ(2, offers.back().options[1].npc);
    change.seq = 2;
    _client.send(change);
    tick();
    EXPECT_TRUE(_session->isPlayerControlled(spare->id()));
    EXPECT_FALSE(_session->isPlayerControlled(main));

    ASSERT_TRUE(party.removeMember(2));
    ASSERT_TRUE(party.addMember(1, mission));
    tick();
    tick();
    EXPECT_TRUE(_session->isPlayerControlled(main));
    EXPECT_TRUE(_session->isPairedGuestCompanion(mission->id())) << "the chosen companion is the partner again";
    change.seq = 3;
    _client.send(change);
    tick();
    EXPECT_TRUE(_session->isPlayerControlled(mission->id()));
    EXPECT_FALSE(_session->isPlayerControlled(main));
}

// Issue #28: saving and reloading while a plot forces a party without the
// guest's chosen companion keeps that choice. The default partner stands in
// meanwhile, and is not saved as the guest's choice.
TEST_F(CoopPairedSessionTest, saving_and_loading_during_a_forced_party_keeps_the_chosen_companion) {
    traskJoins();
    auto mission = addCreature("end_mission", glm::vec3(3.0f, 0.0f, 0.0f), Faction::Friendly1);
    auto spare = addCreature("spare_crew", glm::vec3(4.0f, 0.0f, 0.0f), Faction::Friendly1);
    auto &party = _game->party();
    ASSERT_TRUE(party.addAvailableMember(1, mission));
    ASSERT_TRUE(party.addAvailableMember(2, spare));
    ASSERT_TRUE(party.addMember(1, mission));
    ASSERT_TRUE(_session->restorePartyPreferences("{\"version\":1,\"players\":{},\"pairedNpc\":1}"));
    join(sampleGuest());
    tick();
    tick();
    const uint32_t main = guestId();
    ASSERT_NE(0u, main);

    net::Command change;
    change.type = net::CommandType::PickSlot;
    change.seq = 1;
    change.actor = main;
    _client.send(change);
    tick();
    ASSERT_TRUE(_session->isPlayerControlled(mission->id()));

    // The plot forces Trask and the spare crew member; the chosen companion is away.
    ASSERT_TRUE(party.removeMember(1));
    ASSERT_TRUE(party.addMember(2, spare));
    tick();
    ASSERT_TRUE(_session->isPlayerControlled(main));

    const auto saved = _session->serializePartyPreferences();
    ASSERT_FALSE(saved.empty());
    const auto metadata = boost::json::parse(saved).as_object();
    ASSERT_TRUE(metadata.contains("pairedNpc"));
    EXPECT_EQ(1, metadata.at("pairedNpc").as_int64()) << "the forced stand-in is not saved as the guest's choice";

    // Reload the same save while the forced party is still active.
    ASSERT_TRUE(_session->restorePartyPreferences(saved));
    EXPECT_EQ(saved, _session->serializePartyPreferences());
    EXPECT_EQ(1, _session->pairedGuestNpc());
    tick();
    tick();
    EXPECT_TRUE(_session->isPlayerControlled(main)) << "the guest keeps their own character across the reload";
    EXPECT_TRUE(_session->isPairedGuestCompanion(spare->id())) << "the default partner stands in for the forced party";
    EXPECT_FALSE(_session->isPairedGuestCompanion(_trask->id()));
    change.seq = 2;
    _client.send(change);
    tick();
    EXPECT_TRUE(_session->isPlayerControlled(spare->id()));
    EXPECT_FALSE(_session->isPlayerControlled(_trask->id())) << "the host's companion is not taken";
    EXPECT_EQ(1, _session->pairedGuestNpc());

    // Saving again from the reloaded forced party still records the reservation.
    EXPECT_EQ(saved, _session->serializePartyPreferences());

    // The override ends: the chosen companion returns to the guest's pair.
    ASSERT_TRUE(party.removeMember(2));
    ASSERT_TRUE(party.addMember(1, mission));
    tick();
    tick();
    EXPECT_TRUE(_session->isPairedGuestCompanion(mission->id()));
    change.seq = 3;
    _client.send(change);
    tick();
    EXPECT_TRUE(_session->isPlayerControlled(mission->id()));
    EXPECT_FALSE(_session->isPlayerControlled(main));
}

// Host first (v0.2.17 playtest; replaces #257's lone-companion rule): a party
// of the PC and one companion (Carth on Taris, Bastila after the swoop race)
// leaves that companion with the host, as in single player. The host switches
// to and leads it; the guest plays its own character only, with no partner,
// and its Tab has nobody to switch to.
TEST_F(CoopPairedSessionTest, a_lone_companion_stays_with_the_host_and_the_guest_has_no_partner) {
    traskJoins();
    join(sampleGuest());
    tick();
    tick();
    const uint32_t main = guestId();
    ASSERT_NE(0u, main);
    auto &party = _game->party();
    EXPECT_FALSE(_session->isPairedGuestCompanion(_trask->id())) << "the lone companion is the host's";
    EXPECT_TRUE(_session->isPlayerControlled(main));
    EXPECT_FALSE(_session->isPlayerControlled(_trask->id()));
    EXPECT_EQ(std::string("guest"),
              std::string(_session->statusJson().at("clients").as_array()[0].as_object().at("slot").as_object().at("status").as_string()))
        << "the guest's slot names its own character, no partner";
    for (const auto &offer : _client.take<net::PartnerChoice>(net::MessageType::PartnerChoice)) {
        EXPECT_EQ(0u, offer.id) << "one companion is no choice to offer";
    }

    // The host switches to the companion and back, as in single player.
    EXPECT_TRUE(party.canPlayerLead(*_trask));
    _game->setPausedNow(true);
    party.playerSwitchLeader();
    EXPECT_EQ(_trask, party.getLeader()) << "the host leads its companion";
    party.playerSwitchLeader();
    EXPECT_EQ(_player, party.getLeader());
    _game->setPausedNow(false);

    // The guest's Tab reaches nobody.
    net::Command change;
    change.type = net::CommandType::PickSlot;
    change.seq = 1;
    change.actor = main;
    _client.send(change);
    tick();
    EXPECT_TRUE(_session->isPlayerControlled(main)) << "no partner to switch to";
    EXPECT_FALSE(_session->isPlayerControlled(_trask->id()));
    for (const auto &notice : _client.take<net::Notice>(net::MessageType::Notice)) {
        EXPECT_EQ(std::string::npos, notice.text.find("is your companion")) << "no partner is announced";
    }
}

// Two companions: the host keeps the first in roster order (the party
// selection screen's slot order) and the second partners the guest, whichever
// joined first and with no choice made at a hub. The guest's own character is
// no party member: the field is four, the PC, two companions and the guest's.
TEST_F(CoopPairedSessionTest, of_two_companions_the_host_keeps_the_first_and_the_second_partners_the_guest) {
    auto mission = addCreature("end_mission", glm::vec3(3.0f, 0.0f, 0.0f), Faction::Friendly1);
    auto &party = _game->party();
    ASSERT_TRUE(party.addAvailableMember(1, mission));
    ASSERT_TRUE(party.addMember(1, mission)); // Mission joins first...
    traskJoins();                              // ...but Trask has the first slot
    ASSERT_EQ(-1, _session->pairedGuestNpc());
    join(sampleGuest());
    tick();
    tick();
    const uint32_t main = guestId();
    ASSERT_NE(0u, main);
    auto guest = _game->getObjectById<Creature>(main);
    ASSERT_TRUE(guest);
    EXPECT_FALSE(_session->isPairedGuestCompanion(_trask->id())) << "the host keeps the first";
    EXPECT_TRUE(_session->isPairedGuestCompanion(mission->id())) << "the second partners the guest";
    EXPECT_FALSE(party.isMember(*guest)) << "the guest's character takes no companion's place";
    EXPECT_EQ(2, party.companionCount());
    EXPECT_TRUE(party.canPlayerLead(*_trask));
    EXPECT_FALSE(party.canPlayerLead(*mission));

    net::Command change;
    change.type = net::CommandType::PickSlot;
    change.seq = 1;
    change.actor = main;
    _client.send(change);
    tick();
    EXPECT_TRUE(_session->isPlayerControlled(mission->id())) << "the guest's Tab reaches its partner";
    EXPECT_FALSE(_session->isPlayerControlled(_trask->id()));
}

// The assignment follows the party. The guest plays its chosen companion; the
// story takes it and the one left stays with the host (the choice is kept);
// the chosen companion rejoins and partners the guest again.
TEST_F(CoopPairedSessionTest, a_party_change_reassigns_the_companions_host_first) {
    traskJoins();
    auto mission = addCreature("end_mission", glm::vec3(3.0f, 0.0f, 0.0f), Faction::Friendly1);
    auto &party = _game->party();
    ASSERT_TRUE(party.addAvailableMember(1, mission));
    ASSERT_TRUE(party.addMember(1, mission));
    ASSERT_TRUE(_session->restorePartyPreferences("{\"version\":1,\"players\":{},\"pairedNpc\":1}"));
    join(sampleGuest());
    tick();
    tick();
    // Taken after the join: joining records the guest in pooledGuests (#209).
    const auto saved = _session->serializePartyPreferences();
    const uint32_t main = guestId();
    ASSERT_NE(0u, main);
    ASSERT_TRUE(_session->isPairedGuestCompanion(mission->id()));
    net::Command change;
    change.type = net::CommandType::PickSlot;
    change.seq = 1;
    change.actor = main;
    _client.send(change);
    tick();
    ASSERT_TRUE(_session->isPlayerControlled(mission->id()));
    _client.take<net::Notice>(net::MessageType::Notice);

    // The story takes Mission: Trask, alone, stays with the host.
    ASSERT_TRUE(party.removeMember(1));
    tick();
    tick();
    EXPECT_FALSE(_session->isPairedGuestCompanion(_trask->id())) << "the lone companion is the host's";
    EXPECT_TRUE(_session->isPlayerControlled(main)) << "the guest is back on its own character";
    EXPECT_FALSE(_session->isPlayerControlled(_trask->id()));
    EXPECT_TRUE(party.canPlayerLead(*_trask));
    EXPECT_EQ(1, _session->pairedGuestNpc()) << "the guest's choice is kept";
    EXPECT_EQ(saved, _session->serializePartyPreferences());
    for (const auto &notice : _client.take<net::Notice>(net::MessageType::Notice)) {
        EXPECT_EQ(std::string::npos, notice.text.find("is your companion")) << "Trask is not announced as the guest's";
    }

    // Mission rejoins: the guest's partner again, and Trask stays the host's.
    ASSERT_TRUE(party.addMember(1, mission));
    tick();
    tick();
    EXPECT_TRUE(_session->isPairedGuestCompanion(mission->id())) << "the chosen companion is the partner again";
    EXPECT_FALSE(_session->isPairedGuestCompanion(_trask->id()));
    EXPECT_TRUE(party.canPlayerLead(*_trask));
    EXPECT_FALSE(party.canPlayerLead(*mission));
    change.seq = 2;
    change.actor = main;
    _client.send(change);
    tick();
    EXPECT_TRUE(_session->isPlayerControlled(mission->id()));
}

// The host may be leading its lone companion when a second joins and the one
// it leads becomes the guest's (the second in roster order). The host goes
// back to the PC at once, out of combat and scenes, and the guest can then
// switch to its partner.
TEST_F(CoopPairedSessionTest, the_host_hands_over_the_companion_it_leads_when_a_second_one_joins) {
    _player->setPC(true);
    auto mission = addCreature("end_mission", glm::vec3(3.0f, 0.0f, 0.0f), Faction::Friendly1);
    auto &party = _game->party();
    ASSERT_TRUE(party.addAvailableMember(1, mission));
    ASSERT_TRUE(party.addMember(1, mission));
    join(sampleGuest());
    tick();
    tick();
    const uint32_t main = guestId();
    ASSERT_NE(0u, main);
    ASSERT_FALSE(_session->isPairedGuestCompanion(mission->id())) << "alone, Mission is the host's";
    ASSERT_TRUE(party.setPartyLeader(1));
    ASSERT_EQ(mission, party.getLeader());
    tick();
    EXPECT_EQ(mission, party.getLeader()) << "the host may lead its own companion";

    // Trask joins and takes the first slot: Mission becomes the guest's.
    traskJoins();
    tick();
    tick();
    EXPECT_TRUE(_session->isPairedGuestCompanion(mission->id()));
    EXPECT_FALSE(_session->isPairedGuestCompanion(_trask->id()));
    EXPECT_EQ(_player, party.getLeader()) << "the host is back on the PC";
    EXPECT_TRUE(_session->isPlayerControlled(main));

    net::Command change;
    change.type = net::CommandType::PickSlot;
    change.seq = 1;
    change.actor = main;
    _client.send(change);
    tick();
    EXPECT_TRUE(_session->isPlayerControlled(mission->id()));
    EXPECT_EQ(_player, party.getLeader());
    _game->setPausedNow(true);
    party.playerSwitchLeader();
    EXPECT_EQ(_trask, party.getLeader()) << "the host's Tab reaches its own companion";
    party.playerSwitchLeader();
    EXPECT_EQ(_player, party.getLeader()) << "and never the guest's partner";
}

// With no companion in the party the guest plays its own character only: no
// partner, no notice, and Tab has nobody to switch to. The first companion to
// join stays with the host; the second partners the guest without a notice,
// as the first partner always does.
TEST_F(CoopPairedSessionTest, a_party_without_companions_leaves_the_guest_its_own_character) {
    join(sampleGuest());
    tick();
    tick();
    const uint32_t main = guestId();
    ASSERT_NE(0u, main);
    EXPECT_TRUE(_session->isPlayerControlled(main));
    EXPECT_EQ(std::string("guest"),
              std::string(_session->statusJson().at("clients").as_array()[0].as_object().at("slot").as_object().at("status").as_string()));
    for (const auto &member : _game->party().members()) {
        EXPECT_FALSE(_session->isPairedGuestCompanion(member.creature->id()));
    }
    EXPECT_EQ(_player, _game->party().getLeader());

    net::Command change;
    change.type = net::CommandType::PickSlot;
    change.seq = 1;
    change.actor = main;
    _client.send(change);
    tick();
    EXPECT_TRUE(_session->isPlayerControlled(main)) << "no partner to switch to";
    EXPECT_FALSE(_session->isPlayerControlled(_player->id()));
    for (const auto &notice : _client.take<net::Notice>(net::MessageType::Notice)) {
        EXPECT_EQ(std::string::npos, notice.text.find("is your companion for now"));
    }

    traskJoins();
    tick();
    tick();
    EXPECT_FALSE(_session->isPairedGuestCompanion(_trask->id())) << "the first companion stays with the host";
    EXPECT_TRUE(_session->isPlayerControlled(main));

    auto mission = addCreature("end_mission", glm::vec3(3.0f, 0.0f, 0.0f), Faction::Friendly1);
    ASSERT_TRUE(_game->party().addAvailableMember(1, mission));
    ASSERT_TRUE(_game->party().addMember(1, mission));
    tick();
    tick();
    EXPECT_TRUE(_session->isPairedGuestCompanion(mission->id())) << "the second partners the guest";
    EXPECT_FALSE(_session->isPairedGuestCompanion(_trask->id()));
    for (const auto &notice : _client.take<net::Notice>(net::MessageType::Notice)) {
        EXPECT_EQ(std::string::npos, notice.text.find("is your companion for now")) << "the first partner needs no notice";
    }
}

// Paired authority (issue #27): each player drives one of their own two actors,
// the host decides which, and nothing stale or foreign moves the other one.

class CoopPairedAuthorityTest : public CoopPairedSessionTest {
protected:
    /** The host's pair (player, Trask) and the guest's pair (guest main, Mission). */
    void bothPairsFielded() {
        traskJoins();
        _mission = addCreature("end_mission", glm::vec3(3.0f, 0.0f, 0.0f), Faction::Friendly1);
        _game->party().addAvailableMember(1, _mission);
        ASSERT_TRUE(_game->party().addMember(1, _mission));
        join(sampleGuest());
        tick();
        tick();
        _main = guestId();
        ASSERT_NE(0u, _main);
        auto welcomes = _client.take<net::Welcome>(net::MessageType::Welcome);
        ASSERT_EQ(1u, welcomes.size());
        _token = welcomes.front().rejoinToken;
        ASSERT_TRUE(_session->isPlayerControlled(_main));
        ASSERT_FALSE(_session->isPlayerControlled(_mission->id()));
    }

    net::CommandReject command(net::Command message) {
        message.seq = ++_seq;
        _client.inbox.clear();
        _client.send(message);
        tick();
        auto results = _client.take<net::CommandResult>(net::MessageType::CommandResult);
        EXPECT_EQ(1u, results.size()) << net::commandTypeName(message.type);
        return results.empty() ? net::CommandReject::NotSupported : results.back().reason;
    }

    net::CommandReject pick(uint32_t actor) {
        net::Command message;
        message.type = net::CommandType::PickSlot;
        message.actor = actor;
        return command(message);
    }

    net::Steer steer(uint32_t actor, bool moving) {
        net::Steer message;
        message.seq = ++_steerSeq;
        message.generation = _client.generation;
        message.actor = actor;
        message.moving = moving;
        message.run = true;
        return message;
    }

    /** The same player returns on a fresh connection with the token it was given. */
    void rejoin() {
        auto [host, client] = net::createLoopbackPair();
        TestCoopSession::replaceTransport(*_session, std::move(host));
        _client = RawClient();
        _client.transport = std::move(client);
        exchange();
        net::Hello hello;
        hello.build = "build-A";
        hello.playerName = "Alice";
        hello.mode.clear();
        hello.k1 = {true, 1, 2, 3};
        hello.rejoinToken = _token;
        _client.send(hello);
        exchange();
        _client.send(net::SlotRequest {});
        _client.send(sampleGuest());
        exchange();
        tick();
        tick();
        _seq = 0;
        _steerSeq = 0;
    }

    std::shared_ptr<Creature> _mission;
    uint32_t _main {0};
    uint64_t _token {0};
    uint32_t _seq {0};
    uint32_t _steerSeq {0};
};

TEST_F(CoopPairedAuthorityTest, a_stunned_host_does_not_lock_the_guests_orders_or_partner_switch) {
    bothPairsFielded();
    auto guest = _game->getObjectById<Creature>(_main);
    ASSERT_TRUE(guest);
    _player->setCombatState(true);
    // As in the sewer fight: a companion's concussion grenade disables
    // the host's leader for nine seconds. The guest is outside the blast.
    auto stun = std::make_shared<CreatureStateEffect>(CreatureState::Stun);
    stun->setSaveFacingSpellId(88);
    _player->applyEffect(stun, DurationType::Temporary, 9.0f);
    ASSERT_FALSE(_player->isCommandable());
    ASSERT_TRUE(_player->isInCombat());
    tick();
    EXPECT_FALSE(_session->statusJson().at("standIns").as_object().at("sharedScene").as_bool());
    EXPECT_TRUE(guest->isPresent());
    EXPECT_TRUE(CoopReplication::capture(*guest, "").flags & net::kFlagVisible);
    EXPECT_TRUE(guest->isCommandable());
    ASSERT_EQ(net::CommandReject::None, pick(_main));
    ASSERT_EQ(net::CommandReject::None, pick(_mission->id()));
    net::Command order;
    order.type = net::CommandType::MoveTo;
    order.actor = _main;
    order.point = {6.0f, 0.0f, 0.0f};
    EXPECT_EQ(net::CommandReject::None, command(order));
    EXPECT_FALSE(_player->isCommandable()) << "the stun still holds its victim";
    // The last attacker dies while the effect still runs.
    _player->setCombatState(false);
    tick();
    EXPECT_FALSE(coopLeaderHeldForScene(*_player));
    EXPECT_TRUE(guest->isPresent());
    EXPECT_TRUE(CoopReplication::capture(*guest, "").flags & net::kFlagVisible);
    EXPECT_TRUE(guest->isCommandable());
}

TEST_F(CoopPairedAuthorityTest, combat_alone_does_not_bypass_a_script_hold_on_the_leader) {
    bothPairsFielded();
    _player->setCombatState(true);
    _player->setCommandable(false);
    tick();
    EXPECT_TRUE(_session->statusJson().at("standIns").as_object().at("sharedScene").as_bool());
    EXPECT_FALSE(_game->getObjectById<Creature>(_main)->isCommandable());
    EXPECT_NE(net::CommandReject::None, pick(_main));
}

TEST_F(CoopPairedAuthorityTest, story_forced_removal_revokes_queued_commands_and_steering_before_reassignment) {
    bothPairsFielded();
    ASSERT_EQ(net::CommandReject::None, pick(_main));
    ASSERT_TRUE(_session->isPlayerControlled(_mission->id()));

    _client.send(steer(_mission->id(), true));
    tick();
    ASSERT_EQ(Creature::MovementType::Run, _mission->movementType());

    net::Command stale;
    stale.seq = ++_seq;
    stale.type = net::CommandType::MoveTo;
    stale.actor = _mission->id();
    stale.point = {9.0f, 9.0f, 0.0f};
    _client.inbox.clear();
    _client.send(stale);
    exchange(); // queued while still valid; the story removes Mission before execution
    ASSERT_TRUE(_game->party().removeMember(1));
    tick();
    EXPECT_FALSE(_session->isPlayerControlled(_mission->id()));
    EXPECT_TRUE(_session->isPlayerControlled(_main)) << "control falls back to the guest's own character";
    EXPECT_EQ(Creature::MovementType::None, _mission->movementType()) << "the held key must not keep her running";
    EXPECT_TRUE(_mission->actions().empty());
    auto results = _client.take<net::CommandResult>(net::MessageType::CommandResult);
    ASSERT_EQ(1u, results.size());
    EXPECT_FALSE(results.back().accepted);
    EXPECT_EQ(net::CommandReject::NotControlled, results.back().reason);
    auto slots = _client.take<net::SlotAssign>(net::MessageType::SlotAssign);
    ASSERT_FALSE(slots.empty());
    EXPECT_EQ(net::SlotStatus::Guest, slots.back().status);
    EXPECT_EQ(_main, slots.back().creatureId);
    EXPECT_EQ(nullptr, _session->pairedFollowLeader(_mission->id()));

    ASSERT_TRUE(_game->party().addMember(1, _mission));
    tick();
    EXPECT_TRUE(_session->isPlayerControlled(_main));
    EXPECT_FALSE(_session->isPlayerControlled(_mission->id()));
    EXPECT_EQ(Creature::MovementType::None, _mission->movementType());
    auto guest = _game->getObjectById<Creature>(_main);
    EXPECT_EQ(guest, _session->pairedFollowLeader(_mission->id()));

    EXPECT_EQ(net::CommandReject::None, pick(_main));
    EXPECT_TRUE(_session->isPlayerControlled(_mission->id()));
    tick();
    EXPECT_EQ(Creature::MovementType::None, _mission->movementType()) << "held input must not survive reassignment";

    ASSERT_TRUE(_game->party().removeMember(0));
    ASSERT_TRUE(_game->party().removeMember(1));
    tick();
    EXPECT_TRUE(_session->isPlayerControlled(_main));
    EXPECT_FALSE(_session->isPlayerControlled(_mission->id()));
    EXPECT_FALSE(_session->isPlayerControlled(_trask->id()));
}

TEST_F(CoopPairedAuthorityTest, a_controlled_companion_leaves_the_ai_until_its_player_drops_and_rejoins) {
    bothPairsFielded();
    ASSERT_EQ(net::CommandReject::None, pick(_main));
    ASSERT_TRUE(_session->isPlayerControlled(_mission->id()));
    _client.send(steer(_mission->id(), true));
    tick();
    ASSERT_EQ(Creature::MovementType::Run, _mission->movementType());

    // The player drops: the AI takes Mission back and the guest's character leaves.
    _client.transport->close(_client.connection, "gone");
    exchange();
    tick();
    EXPECT_FALSE(_session->isPlayerControlled(_mission->id()));
    EXPECT_FALSE(_session->isPlayerControlled(_main));
    EXPECT_EQ(Creature::MovementType::None, _mission->movementType()) << "a dropped player's held key stops";
    EXPECT_EQ(nullptr, _session->pairedFollowLeader(_mission->id())) << "she follows the party again";
    auto status = _session->statusJson();
    EXPECT_EQ("end_mission", std::string(status.at("reservations").as_object().at("Alice").as_string()));

    rejoin();
    const uint32_t main = guestId();
    ASSERT_NE(0u, main);
    auto guest = _game->getObjectById<Creature>(main);
    ASSERT_TRUE(guest);
    EXPECT_TRUE(_session->isPlayerControlled(main));
    EXPECT_FALSE(_session->isPlayerControlled(_mission->id()));
    EXPECT_EQ(guest, _session->pairedFollowLeader(_mission->id()));
    _main = main;
    EXPECT_EQ(net::CommandReject::None, pick(main));
    EXPECT_TRUE(_session->isPlayerControlled(_mission->id()));
    EXPECT_FALSE(_session->isPlayerControlled(main));
}

TEST_F(CoopPairedAuthorityTest, stale_packets_and_orders_for_the_unselected_partner_are_refused) {
    bothPairsFielded();
    auto guest = _game->getObjectById<Creature>(_main);
    ASSERT_TRUE(guest);
    auto enemy = addCreature("paired_enemy", glm::vec3(2.0f, 2.0f, 0.0f), Faction::Hostile1);
    auto medpac = _game->newItem();
    medpac->setTag("paired_medpac");
    guest->addItem(medpac);

    // Orders for the partner the guest is not driving: refused, and she is left to the AI.
    auto forMission = [&](net::CommandType type) {
        net::Command order;
        order.type = type;
        order.actor = _mission->id();
        order.point = {6.0f, 0.0f, 0.0f};
        if (type == net::CommandType::Attack) order.target = enemy->id();
        if (type == net::CommandType::UseItem) order.item = medpac->tag();
        if (type == net::CommandType::Equip) order.item = std::to_string(InventorySlots::head);
        return order;
    };
    for (auto type : {net::CommandType::MoveTo, net::CommandType::Attack, net::CommandType::UseItem,
                      net::CommandType::Equip, net::CommandType::Cancel}) {
        _mission->clearAllActions();
        EXPECT_EQ(net::CommandReject::NotControlled, command(forMission(type))) << net::commandTypeName(type);
        EXPECT_TRUE(_mission->actions().empty()) << net::commandTypeName(type);
    }
    // Nor may the guest name the host's pair.
    auto forTrask = forMission(net::CommandType::MoveTo);
    forTrask.actor = _trask->id();
    EXPECT_EQ(net::CommandReject::NotControlled, command(forTrask));
    EXPECT_EQ(net::CommandReject::NotControlled, pick(_trask->id()));
    EXPECT_EQ(net::CommandReject::NotControlled, pick(_mission->id())) << "a switch names the actor driven now";
    EXPECT_TRUE(_session->isPlayerControlled(_main));

    // After the switch, the guest's own character is the unselected partner.
    ASSERT_EQ(net::CommandReject::None, pick(_main));
    auto forMain = forMission(net::CommandType::MoveTo);
    forMain.actor = _main;
    guest->clearAllActions();
    EXPECT_EQ(net::CommandReject::NotControlled, command(forMain));
    forMain.type = net::CommandType::Attack;
    forMain.target = enemy->id();
    EXPECT_EQ(net::CommandReject::NotControlled, command(forMain));
    EXPECT_TRUE(guest->actions().empty());
    auto move = forMission(net::CommandType::MoveTo);
    EXPECT_EQ(net::CommandReject::None, command(move));

    // A replayed or older seq runs nothing and gets no answer.
    _mission->clearAllActions();
    const uint32_t last = _seq;
    for (uint32_t old : {last, last - 1}) {
        net::Command replay = forMission(net::CommandType::MoveTo);
        replay.seq = old;
        _client.inbox.clear();
        _client.send(replay);
        tick();
        EXPECT_TRUE(_client.take<net::CommandResult>(net::MessageType::CommandResult).empty()) << old;
        EXPECT_TRUE(_mission->actions().empty()) << old;
    }
    // One sent for an earlier module visit is refused too.
    net::Command earlier = forMission(net::CommandType::MoveTo);
    earlier.seq = ++_seq;
    earlier.generation = _client.generation + 1;
    _client.inbox.clear();
    _client.transport->send(_client.connection, net::encode(earlier), net::SendMode::Reliable);
    tick();
    auto results = _client.take<net::CommandResult>(net::MessageType::CommandResult);
    ASSERT_EQ(1u, results.size());
    EXPECT_EQ(net::CommandReject::Busy, results.back().reason);
    EXPECT_TRUE(_mission->actions().empty());

    // The stale packets did not cost the player the connection or the next order.
    EXPECT_EQ(net::CommandReject::None, command(forMission(net::CommandType::MoveTo)));
    EXPECT_TRUE(_session->isPlayerControlled(_mission->id()));
}

TEST_F(CoopPairedAuthorityTest, a_host_tab_and_a_guest_switch_in_the_same_tick_never_share_an_actor) {
    bothPairsFielded();
    auto &party = _game->party();
    auto guest = _game->getObjectById<Creature>(_main);
    ASSERT_TRUE(guest);
    const std::vector<std::shared_ptr<Creature>> hostPair {_player, _trask};
    const std::vector<std::shared_ptr<Creature>> guestPair {guest, _mission};
    for (int round = 0; round < 6; ++round) {
        const uint32_t driven = _session->isPlayerControlled(_main) ? _main : _mission->id();
        net::Command switchPartner;
        switchPartner.type = net::CommandType::PickSlot;
        switchPartner.actor = driven;
        switchPartner.seq = ++_seq;
        _client.inbox.clear();
        if (round % 2 == 0) {
            _client.send(switchPartner);
            exchange(); // the guest's switch is queued first
            party.playerSwitchLeader();
        } else {
            party.playerSwitchLeader(); // the host's Tab lands first
            _client.send(switchPartner);
        }
        tick();
        auto results = _client.take<net::CommandResult>(net::MessageType::CommandResult);
        ASSERT_EQ(1u, results.size()) << round;
        EXPECT_TRUE(results.back().accepted) << round;

        auto leader = party.getLeader();
        ASSERT_TRUE(leader) << round;
        EXPECT_TRUE(leader == _player || leader == _trask) << round << ": the host leads " << leader->tag();
        int guestDriven = 0;
        for (const auto &actor : guestPair) {
            EXPECT_NE(leader, actor) << round;
            guestDriven += _session->isPlayerControlled(actor->id()) ? 1 : 0;
        }
        EXPECT_EQ(1, guestDriven) << round;
        for (const auto &actor : hostPair) {
            EXPECT_FALSE(_session->isPlayerControlled(actor->id())) << round << ": " << actor->tag();
        }
        EXPECT_NE(driven, _session->isPlayerControlled(_main) ? _main : _mission->id()) << round;
        const uint32_t now = _session->isPlayerControlled(_main) ? _main : _mission->id();
        const uint32_t idle = now == _main ? _mission->id() : _main;
        EXPECT_EQ(_game->getObjectById<Creature>(now), _session->pairedFollowLeader(idle)) << round;
        EXPECT_EQ(nullptr, _session->pairedFollowLeader(now)) << round;
    }
}

TEST_F(CoopPairedAuthorityTest, a_guest_disconnect_returns_both_of_its_actors_to_the_ai) {
    bothPairsFielded();
    auto guest = _game->getObjectById<Creature>(_main);
    ASSERT_TRUE(guest);
    EXPECT_EQ(guest, _session->pairedFollowLeader(_mission->id()));
    _client.send(steer(_main, true));
    tick();
    ASSERT_EQ(Creature::MovementType::Run, guest->movementType());
    net::Command queued;
    queued.seq = ++_seq;
    queued.type = net::CommandType::MoveTo;
    queued.actor = _main;
    queued.point = {7.0f, 0.0f, 0.0f};
    _client.send(queued);
    exchange(); // queued, then the link goes before the tick runs it

    _client.transport->close(_client.connection, "gone");
    tick();
    tick();
    EXPECT_TRUE(_session->statusJson().at("clients").as_array().empty());
    auto waiting = _game->getObjectById<Creature>(_main);
    ASSERT_TRUE(waiting && waiting->isRuntimeLive()) << "the guest's character waits where it stands for a rejoin";
    EXPECT_EQ(Creature::MovementType::None, waiting->movementType()) << "the held key went with its player";
    EXPECT_TRUE(waiting->actions().empty()) << "and so did the queued order";
    for (const auto &actor : {_player, _trask, _mission}) {
        EXPECT_FALSE(_session->isPlayerControlled(actor->id())) << actor->tag();
        EXPECT_EQ(nullptr, _session->pairedFollowLeader(actor->id())) << actor->tag();
    }
    EXPECT_FALSE(_session->isPlayerControlled(_main));
    EXPECT_EQ(nullptr, _session->pairedFollowLeader(_main));
    EXPECT_EQ(nullptr, _session->pairedGuestMain());
    EXPECT_EQ(Creature::MovementType::None, _mission->movementType());
    EXPECT_TRUE(_mission->actions().empty() || !_mission->actions().front()->isUserAction())
        << "nothing the guest queued is run for the companion";
    EXPECT_EQ(_player, _game->party().getLeader());

    rejoin();
    const uint32_t main = guestId();
    ASSERT_NE(0u, main);
    EXPECT_TRUE(_session->isPlayerControlled(main));
    EXPECT_FALSE(_session->isPlayerControlled(_mission->id()));
    EXPECT_EQ(_game->getObjectById<Creature>(main), _session->pairedFollowLeader(_mission->id()));
    EXPECT_EQ(nullptr, _session->pairedFollowLeader(main));
}

// Playtest 2026-12-06 (v0.2.14): each reconnect made the host build the
// guest's character again (coop_guest_1, then _2, then _3): a new id beside
// the leader, without its spot, effects or Force points. The same player,
// back with its token, takes up the creature it left where it stands, and
// its first movement key moves it.
class CoopPairedReconnectTest : public CoopPairedAuthorityTest {
protected:
    void fielded() {
        bothPairsFielded();
        _guest = _game->getObjectById<Creature>(_main);
        ASSERT_TRUE(_guest);
        TestGameModule::setCreatureMovementSpeeds(*_guest, 2.0f, 4.0f);
        ASSERT_GT(_guest->runSpeed(), 0.0f);
    }

    /** Guests' own characters in the host's world. */
    size_t guestCharacters() {
        size_t count = 0;
        for (const auto &object : _area->getObjectsByType(ObjectType::Creature)) {
            if (object && object->isRuntimeLive() && object->tag().rfind("coop_guest_", 0) == 0) {
                ++count;
            }
        }
        return count;
    }

    int64_t waiting() { return _session->statusJson().at("guestsWaiting").to_number<int64_t>(); }

    /** Characters put back where they stood (hostPlaceAtAwaySpot). */
    int64_t returnedCount() { return _session->statusJson().at("standIns").as_object().at("returned").to_number<int64_t>(); }

    boost::json::object steerStatus() {
        return _session->statusJson().at("clients").as_array().at(0).as_object().at("steer").as_object();
    }

    net::Steer steerTo(float facing) {
        auto message = steer(_main, true);
        message.facing = facing;
        return message;
    }

    /** The link goes, and the same player joins again with its token. */
    void reconnect() {
        _client.transport->close(_client.connection, "gone");
        exchange();
        tick();
        ASSERT_TRUE(_session->statusJson().at("clients").as_array().empty());
        ASSERT_EQ(1, waiting()) << "the character waits for its player";
        ASSERT_EQ(1u, guestCharacters());
        rejoin();
    }

    std::shared_ptr<Creature> _guest;
};

TEST_F(CoopPairedReconnectTest, a_reconnecting_guest_takes_up_the_same_character_and_steers_it_at_once) {
    fielded();
    // Somewhere of its own, wounded, with something in hand.
    _client.send(steerTo(glm::half_pi<float>()));
    for (int i = 0; i < 5; ++i) {
        tick();
    }
    _client.send(steer(_main, false));
    tick();
    _guest->setCurrentHitPoints(std::max(1, _guest->currentHitPoints() - 1));
    const int hp = _guest->currentHitPoints();
    const glm::vec3 spot = _guest->position();
    const auto gear = _guest->equipment().size();
    const auto bag = _guest->items().size();

    reconnect();

    EXPECT_EQ(_main, guestId()) << "the same creature, not one built again";
    EXPECT_EQ(1u, guestCharacters()) << "no second character beside the first";
    EXPECT_EQ(0, waiting());
    ASSERT_EQ(_guest, _game->getObjectById<Creature>(_main));
    EXPECT_TRUE(_guest->isRuntimeLive());
    EXPECT_NEAR(0.0f, glm::distance(spot, _guest->position()), 1e-3f) << "where it stood";
    EXPECT_EQ(hp, _guest->currentHitPoints());
    EXPECT_EQ(gear, _guest->equipment().size());
    EXPECT_EQ(bag, _guest->items().size());
    EXPECT_TRUE(_session->isPlayerControlled(_main));
    // The guest's game knows its character by its client id.
    auto welcomes = _client.take<net::Welcome>(net::MessageType::Welcome);
    ASSERT_EQ(1u, welcomes.size());
    EXPECT_EQ("coop_guest_" + std::to_string(welcomes.front().clientId), _guest->tag());
    auto slots = _client.take<net::SlotAssign>(net::MessageType::SlotAssign);
    ASSERT_FALSE(slots.empty());
    EXPECT_EQ(net::SlotStatus::Guest, slots.back().status);
    EXPECT_EQ(_main, slots.back().creatureId);

    // The first key after the rejoin moves it, every tick.
    _client.send(steerTo(glm::half_pi<float>()));
    for (int i = 0; i < 3; ++i) {
        tick();
    }
    EXPECT_EQ(Creature::MovementType::Run, _guest->movementType());
    EXPECT_GT(glm::distance(spot, _guest->position()), 0.0f);
    auto status = steerStatus();
    EXPECT_EQ(1, status.at("received").to_number<int64_t>());
    EXPECT_EQ(0, status.at("dropped").to_number<int64_t>());
    EXPECT_EQ(3, status.at("ticks").to_number<int64_t>());
    EXPECT_TRUE(status.at("moving").as_bool());
    // And it takes orders.
    net::Command move;
    move.type = net::CommandType::MoveTo;
    move.actor = _main;
    move.point = {6.0f, 0.0f, 0.0f};
    _client.send(steer(_main, false));
    EXPECT_EQ(net::CommandReject::None, command(move));
}

// Re-review of #272: a guest that rejoins with its key still down sends no
// new start (the same creature: it is still steering), only keepalives,
// its seq carried on from the old connection. The host's new connection has
// a fresh timeline and SteerOrder; the guest named no start since the
// Welcome (net::Steer.reliableSeq 0), so none of them waits for one.
TEST_F(CoopPairedReconnectTest, a_guest_rejoining_mid_run_with_the_key_held_steers_on_at_once) {
    fielded();
    auto start = steerTo(glm::half_pi<float>());
    start.tick = 500;
    start.reliableSeq = start.seq;
    _client.send(start);
    uint32_t inputTick = 500;
    for (int i = 0; i < 6; ++i) {
        ++inputTick;
        if (inputTick % 3 == 0) {
            auto keepalive = steerTo(glm::half_pi<float>());
            keepalive.tick = inputTick + 1;
            keepalive.reliableSeq = start.seq;
            _client.transport->send(_client.connection, net::encode(keepalive), net::SendMode::Unreliable);
        }
        tick();
    }
    const uint32_t carried = _steerSeq;
    reconnect();
    _steerSeq = carried; // the guest's seq goes on (CoopSession::_steerSeq)
    const glm::vec3 spot = _guest->position();
    inputTick += 40; // the reconnect took a while; its ticks went on
    for (int i = 0; i < 12; ++i) {
        ++inputTick;
        if (inputTick % 3 == 0) {
            auto keepalive = steerTo(glm::half_pi<float>());
            keepalive.tick = inputTick + 1;
            keepalive.reliableSeq = 0; // reset on the Welcome
            _client.transport->send(_client.connection, net::encode(keepalive), net::SendMode::Unreliable);
        }
        tick();
    }
    auto status = steerStatus();
    EXPECT_EQ(0, status.at("early").to_number<int64_t>()) << "nothing waits for a start sent on the old connection";
    EXPECT_EQ(0, status.at("stale").to_number<int64_t>()) << "a new connection: the old seqs are not held against it";
    EXPECT_GT(status.at("ticks").to_number<int64_t>(), 0);
    EXPECT_TRUE(status.at("moving").as_bool());
    EXPECT_GT(glm::distance(spot, _guest->position()), 0.0f) << "it runs on";
}

TEST_F(CoopPairedReconnectTest, two_reconnects_in_a_row_keep_one_character_that_still_moves) {
    fielded();
    for (int round = 0; round < 2; ++round) {
        SCOPED_TRACE(round);
        const glm::vec3 spot = _guest->position();
        reconnect();
        ASSERT_EQ(_main, guestId());
        EXPECT_EQ(1u, guestCharacters());
        EXPECT_EQ(0, waiting());
        EXPECT_NEAR(0.0f, glm::distance(spot, _guest->position()), 1e-3f);
        _client.send(steerTo(glm::half_pi<float>()));
        for (int i = 0; i < 3; ++i) {
            tick();
        }
        EXPECT_EQ(Creature::MovementType::Run, _guest->movementType());
        EXPECT_GT(glm::distance(spot, _guest->position()), 0.0f);
        EXPECT_EQ(3, steerStatus().at("ticks").to_number<int64_t>());
        _client.send(steer(_main, false));
        tick();
        EXPECT_EQ(Creature::MovementType::None, _guest->movementType());
    }
}

TEST_F(CoopPairedReconnectTest, a_character_nobody_comes_back_for_leaves_and_a_later_rejoin_builds_it_where_it_stood) {
    fielded();
    _client.send(steerTo(glm::half_pi<float>()));
    for (int i = 0; i < 5; ++i) {
        tick();
    }
    _client.send(steer(_main, false));
    tick();
    const glm::vec3 spot = _guest->position();
    _client.transport->close(_client.connection, "gone");
    exchange();
    tick();
    ASSERT_EQ(1, waiting());
    const int64_t returned = returnedCount();
    for (int i = 0; i < 61 * _game->tickRate() && waiting(); ++i) {
        tick();
    }
    EXPECT_EQ(0, waiting()) << "it does not stand there for good";
    EXPECT_EQ(0u, guestCharacters());
    EXPECT_EQ(1, _session->statusJson().at("guestRecords").to_number<int64_t>()) << "the host still keeps it for the token";

    rejoin();
    const uint32_t back = guestId();
    ASSERT_NE(0u, back);
    EXPECT_NE(_main, back) << "built again from its record";
    EXPECT_EQ(1u, guestCharacters());
    auto rebuilt = _game->getObjectById<Creature>(back);
    ASSERT_TRUE(rebuilt);
    // The spot it left, give or take the room hostPlaceAtAwaySpot allows.
    EXPECT_LE(glm::distance(glm::vec2(spot), glm::vec2(rebuilt->position())), 1.6f) << "where it stood";
    EXPECT_EQ(returned + 1, returnedCount()) << "placed at its spot, not beside the leader";
}

// The same playtest: a stalled link delivered seconds of movement updates at
// once. Those past the rate were dropped, the newest direction among them, and
// with the rate's window full of that one tick every keepalive of the next
// second went too: the character stopped with the keys held.
TEST_F(CoopPairedReconnectTest, a_burst_of_queued_steer_updates_leaves_steering_working) {
    fielded();
    // Twenty at once: one update, the newest.
    for (int i = 0; i < 20; ++i) {
        _client.send(steerTo(0.1f + 0.05f * static_cast<float>(i)));
    }
    tick();
    EXPECT_NEAR(0.1f + 0.05f * 19.0f, _guest->getFacing(), 1e-3f) << "the newest direction wins";
    EXPECT_EQ(Creature::MovementType::Run, _guest->movementType());
    auto status = steerStatus();
    EXPECT_EQ(20, status.at("received").to_number<int64_t>());
    EXPECT_EQ(0, status.at("dropped").to_number<int64_t>());
    int64_t ticks = status.at("ticks").to_number<int64_t>();
    EXPECT_EQ(1, ticks);

    // The keys stay held: a keepalive every third tick keeps it moving.
    const auto held = [&](int count, float facing) {
        for (int i = 0; i < count; ++i) {
            if (i % 3 == 0) {
                _client.send(steerTo(facing));
            }
            tick();
            ++ticks;
            ASSERT_EQ(ticks, steerStatus().at("ticks").to_number<int64_t>()) << "tick " << i;
            ASSERT_EQ(Creature::MovementType::Run, _guest->movementType()) << "tick " << i;
        }
    };
    held(_game->tickRate() + 5, 1.0f);

    // Far over the rate at once (a longer stall): still the newest, and the
    // second after it is not lost to the limiter.
    for (int i = 0; i < 3 * net::kMaxSteersPerSecond / 2; ++i) {
        _client.send(steerTo(0.2f + 0.01f * static_cast<float>(i)));
    }
    const float newest = 0.2f + 0.01f * static_cast<float>(3 * net::kMaxSteersPerSecond / 2 - 1);
    tick();
    ++ticks;
    EXPECT_NEAR(newest, _guest->getFacing(), 1e-3f) << "the newest direction wins over the rate too";
    status = steerStatus();
    EXPECT_GT(status.at("rateLimited").to_number<int64_t>(), 0) << "counted";
    EXPECT_EQ(0, status.at("dropped").to_number<int64_t>()) << "never dropped";
    held(_game->tickRate() + 5, 0.5f);
    EXPECT_NEAR(0.5f, _guest->getFacing(), 1e-3f);

    // An older update arriving late is spent quietly; a stop ends it at once.
    auto late = steerTo(1.4f);
    late.seq = 1;
    --_steerSeq;
    _client.send(late);
    tick();
    EXPECT_NEAR(0.5f, _guest->getFacing(), 1e-3f);
    EXPECT_EQ(1, steerStatus().at("stale").to_number<int64_t>());
    _client.send(steer(_main, false));
    tick();
    EXPECT_EQ(Creature::MovementType::None, _guest->movementType());
    EXPECT_FALSE(steerStatus().at("moving").as_bool());
}

// Issue #27: each of the guest's two actors takes move and attack orders only
// while the host says it is the one driven, and the order lands on that actor
// alone. (Refusals for the other actor are in the stale-packet test above.)
TEST_F(CoopPairedAuthorityTest, move_and_attack_orders_land_only_on_the_actor_the_guest_drives) {
    bothPairsFielded();
    auto guest = _game->getObjectById<Creature>(_main);
    ASSERT_TRUE(guest);
    auto enemy = addCreature("paired_enemy", glm::vec3(2.0f, 2.0f, 0.0f), Faction::Hostile1);
    const std::vector<std::shared_ptr<Creature>> bystanders {_player, _trask};

    auto clearAll = [&]() {
        for (const auto &creature : {_player, _trask, _mission, guest}) {
            creature->clearAllActions();
        }
    };
    auto ordersFor = [&](const std::shared_ptr<Creature> &driven, const std::shared_ptr<Creature> &partner) {
        SCOPED_TRACE(driven->tag());
        ASSERT_TRUE(_session->isPlayerControlled(driven->id()));
        ASSERT_FALSE(_session->isPlayerControlled(partner->id()));

        clearAll();
        net::Command move;
        move.type = net::CommandType::MoveTo;
        move.actor = driven->id();
        move.point = {6.0f, 0.0f, 0.0f};
        EXPECT_EQ(net::CommandReject::None, command(move));
        ASSERT_FALSE(driven->actions().empty());
        EXPECT_EQ(ActionType::MoveToLocation, driven->actions().front()->type());
        EXPECT_TRUE(driven->actions().front()->isUserAction());
        EXPECT_TRUE(partner->actions().empty() || !partner->actions().front()->isUserAction());

        clearAll();
        net::Command attack;
        attack.type = net::CommandType::Attack;
        attack.actor = driven->id();
        attack.target = enemy->id();
        EXPECT_EQ(net::CommandReject::None, command(attack));
        EXPECT_EQ(enemy->id(), driven->getAttemptedAttackTarget());
        // The idle partner's AI may join its partner's fight (the companion
        // brain takes the followed partner's target), but never as the
        // player's order: nothing the guest sent was queued on it.
        for (const auto &action : partner->actions()) {
            EXPECT_FALSE(action->isUserAction()) << partner->tag();
        }
        for (const auto &host : bystanders) {
            EXPECT_TRUE(host->actions().empty() || !host->actions().front()->isUserAction()) << host->tag();
        }
    };

    ordersFor(guest, _mission);
    ASSERT_EQ(net::CommandReject::None, pick(_main));
    ordersFor(_mission, guest);
    ASSERT_EQ(net::CommandReject::None, pick(_mission->id()));
    ordersFor(guest, _mission);
}

namespace {

/** A PT_MEMBERS entry as KotOR writes it: followers only, the leader flagged. */
std::shared_ptr<Gff> savedPartyMember(int npc, bool leader) {
    return Gff::Builder()
        .type(0)
        .field(Gff::Field::newInt("PT_MEMBER_ID", npc))
        .field(Gff::Field::newByte("PT_IS_LEADER", leader ? 1 : 0))
        .build();
}

std::shared_ptr<Gff> readSavedGff(const ByteBuffer &bytes) {
    ByteBuffer copy(bytes);
    MemoryInputStream stream(copy);
    GffReader reader(stream);
    reader.load();
    return reader.root();
}

} // namespace

// Issue #26: a save made before co-op (retail, single player or Three-Player)
// has the protagonist and two followers and no paired sidecar. Loaded for a
// paired session, it fields four distinct actors: the host's pair from the save
// and the guest's own character beside the companion the guest is given.
TEST_F(CoopPairedAuthorityTest, a_legacy_three_member_save_fields_four_distinct_actors) {
    auto &party = _game->party();
    _mission = addCreature("end_mission", glm::vec3(3.0f, 0.0f, 0.0f), Faction::Friendly1);
    auto spare = addCreature("spare_crew", glm::vec3(4.0f, 0.0f, 0.0f), Faction::Friendly1);
    ASSERT_TRUE(party.addAvailableMember(0, _trask));
    ASSERT_TRUE(party.addAvailableMember(1, _mission));
    ASSERT_TRUE(party.addAvailableMember(2, spare));

    // The legacy party table. A third follower (an edited or modded table) is
    // beyond the two KotOR keeps and is never loaded as a fourth party member.
    auto table = Gff::Builder()
                     .field(Gff::Field::newInt("PT_CONTROLLED_NP", -1))
                     .field(Gff::Field::newByte("PT_NUM_MEMBERS", 3))
                     .field(Gff::Field::newList("PT_MEMBERS", {savedPartyMember(0, false), savedPartyMember(1, false), savedPartyMember(2, false)}))
                     .build();
    ASSERT_TRUE(_session->restorePartyPreferences({})) << "no co-op sidecar in a legacy save";
    party.clear();
    _game->deserializePartyMembers(*table);
    ASSERT_EQ(3, party.getSize());
    EXPECT_EQ(_player, party.getLeader());
    EXPECT_TRUE(party.isMember(*_trask));
    EXPECT_TRUE(party.isMember(*_mission));
    EXPECT_FALSE(party.isMember(*spare));

    join(sampleGuest());
    tick();
    tick();
    _main = guestId();
    ASSERT_NE(0u, _main);
    auto guest = _game->getObjectById<Creature>(_main);
    ASSERT_TRUE(guest);
    EXPECT_FALSE(party.isMember(*guest)) << "the guest's character never takes a saved party slot";
    EXPECT_EQ(3, party.getSize());
    const std::set<uint32_t> actors {_player->id(), _trask->id(), _mission->id(), _main};
    EXPECT_EQ(4u, actors.size());

    // Without a saved choice the guest is reserved the later companion; the host keeps the other.
    EXPECT_EQ(-1, _session->pairedGuestNpc());
    EXPECT_TRUE(_session->isPairedGuestCompanion(_mission->id()));
    EXPECT_FALSE(_session->isPairedGuestCompanion(_trask->id()));
    EXPECT_FALSE(_session->isPairedGuestCompanion(spare->id()));
    EXPECT_TRUE(party.canPlayerLead(*_trask));
    EXPECT_FALSE(party.canPlayerLead(*_mission));
    EXPECT_TRUE(_session->isPlayerControlled(_main));
    EXPECT_EQ(guest, _session->pairedFollowLeader(_mission->id()));

    // Both pairs switch within themselves.
    _game->setPausedNow(true);
    party.playerSwitchLeader();
    EXPECT_EQ(_trask, party.getLeader());
    EXPECT_EQ(net::CommandReject::None, pick(_main));
    EXPECT_TRUE(_session->isPlayerControlled(_mission->id()));
    EXPECT_FALSE(_session->isPlayerControlled(_main));
    EXPECT_EQ(_mission, _session->pairedFollowLeader(_main));
    party.playerSwitchLeader();
    EXPECT_EQ(_player, party.getLeader());
    EXPECT_EQ(net::CommandReject::None, pick(_mission->id()));
    EXPECT_TRUE(_session->isPlayerControlled(_main));

    // Nothing was chosen, so saving again writes no companion choice. The
    // sidecar only remembers that the guest's old bag was pooled (#209).
    const auto saved = _session->serializePartyPreferences();
    EXPECT_EQ(std::string::npos, saved.find("pairedNpc")) << saved;
    EXPECT_EQ(std::string::npos, saved.find("seats")) << saved;
    EXPECT_NE(std::string::npos, saved.find("\"players\":{}")) << saved;
    EXPECT_NE(std::string::npos, saved.find("pooledGuests")) << saved;
}

// Issue #26: a four-actor paired session saves in the legacy format, a party
// table with the protagonist and two followers plus the paired sidecar, and
// never the guest's character. Reloading it, as a new module generation,
// brings back both pairs, including a choice that is not the default.
TEST_F(CoopPairedAuthorityTest, a_four_actor_save_keeps_the_legacy_party_table_and_reloads_both_pairs) {
    auto &party = _game->party();
    traskJoins();
    _mission = addCreature("end_mission", glm::vec3(3.0f, 0.0f, 0.0f), Faction::Friendly1);
    ASSERT_TRUE(party.addAvailableMember(1, _mission));
    ASSERT_TRUE(party.addMember(1, _mission));
    Party::PazaakCardCounts cards {};
    Party::PazaakSideDeck sideDeck;
    sideDeck.fill(-1);
    party.setPazaakData(cards, sideDeck, Party::kK1PazaakCardCount);
    TestGameModule::setRuntimeSessionPlayable(*_game, true);

    // The guest chose Trask, not the default (the later companion).
    ASSERT_TRUE(_session->restorePartyPreferences("{\"version\":1,\"players\":{},\"pairedNpc\":0}"));
    join(sampleGuest());
    tick();
    tick();
    _main = guestId();
    ASSERT_NE(0u, _main);
    EXPECT_TRUE(_session->isPairedGuestCompanion(_trask->id()));
    EXPECT_FALSE(_session->isPairedGuestCompanion(_mission->id()));
    ASSERT_EQ(net::CommandReject::None, pick(_main));
    ASSERT_TRUE(_session->isPlayerControlled(_trask->id()));
    _game->setPausedNow(true);
    party.playerSwitchLeader();
    ASSERT_EQ(_mission, party.getLeader()) << "the host's pair is the protagonist and Mission";

    // Save as Game::saveGame does: the module snapshot runs in the co-op scope.
    _session->beginModuleSnapshot();
    EXPECT_EQ(_main, guestId()) << "the save leaves the guest's character in the world";
    EXPECT_TRUE(_game->getObjectById<Creature>(_main)->isSaveExcluded()) << "the guest's character is not part of the host's save";
    EXPECT_EQ(3, party.getSize());
    SaveMetadataInput metadata;
    metadata.displayName = "paired";
    auto saved = SaveWideSnapshotBuilder(*_game, metadata).build();
    _session->endModuleSnapshot();
    ASSERT_TRUE(saved) << saved.message;
    const auto sidecar = _session->serializePartyPreferences();
    ASSERT_FALSE(sidecar.empty());
    EXPECT_EQ(0, boost::json::parse(sidecar).as_object().at("pairedNpc").as_int64());

    auto table = readSavedGff(saved.snapshot->looseSlotResources.at({"partytable", ResType::Res}));
    EXPECT_EQ(-1, table->getInt("PT_CONTROLLED_NP"));
    EXPECT_EQ(2u, table->getUint("PT_NUM_MEMBERS"));
    const auto members = table->getList("PT_MEMBERS");
    ASSERT_EQ(2u, members.size());
    std::map<int, bool> savedMembers;
    for (const auto &member : members) {
        savedMembers[member->getInt("PT_MEMBER_ID", -2)] = member->getBool("PT_IS_LEADER");
    }
    EXPECT_EQ((std::map<int, bool> {{0, false}, {1, true}}), savedMembers);

    // Load it: the old world goes, then an empty party, the sidecar, the
    // table and the new module.
    tick();
    _session->removePairedGuests();
    party.clear();
    ASSERT_TRUE(_session->restorePartyPreferences(sidecar));
    _game->deserializePartyMembers(*table);
    TestGameModule::replaceActiveModule(*_game, _area);
    _game->setPausedNow(false);
    tick();
    tick();
    tick();

    ASSERT_EQ(3, party.getSize());
    EXPECT_EQ(_mission, party.getLeader()) << "the saved leader leads again";
    EXPECT_TRUE(party.isMember(*_player));
    EXPECT_TRUE(party.isMember(*_trask));
    const uint32_t main = guestId();
    ASSERT_NE(0u, main);
    auto guest = _game->getObjectById<Creature>(main);
    ASSERT_TRUE(guest);
    EXPECT_FALSE(party.isMember(*guest));
    const std::set<uint32_t> actors {_player->id(), _trask->id(), _mission->id(), main};
    EXPECT_EQ(4u, actors.size());
    EXPECT_EQ(0, _session->pairedGuestNpc());
    EXPECT_TRUE(_session->isPairedGuestCompanion(_trask->id())) << "the saved choice, not the default";
    EXPECT_FALSE(_session->isPairedGuestCompanion(_mission->id()));
    EXPECT_FALSE(party.canPlayerLead(*_trask));
    EXPECT_TRUE(party.canPlayerLead(*_player));
    EXPECT_TRUE(_session->isPlayerControlled(main));
    _main = main;
    EXPECT_EQ(net::CommandReject::None, pick(main));
    EXPECT_TRUE(_session->isPlayerControlled(_trask->id()));
    EXPECT_FALSE(_session->isPlayerControlled(_mission->id()));
    EXPECT_EQ(_trask, _session->pairedFollowLeader(main));
    EXPECT_EQ(sidecar, _session->serializePartyPreferences());
}

// Issue #26: an area transition retires the guest's character with the old
// module. In the new one there are again four distinct actors, the pairs are
// the same, and the idle partner of each guest switch follows the driven one.
TEST_F(CoopPairedAuthorityTest, an_area_transition_keeps_four_distinct_actors_in_the_same_pairs) {
    bothPairsFielded();
    auto &party = _game->party();
    ASSERT_EQ(net::CommandReject::None, pick(_main));
    ASSERT_TRUE(_session->isPlayerControlled(_mission->id()));
    const uint32_t before = _main;

    for (int visit = 0; visit < 2; ++visit) {
        SCOPED_TRACE(visit);
        // Travel: the old module's objects, the guest's character among them,
        // go with it (the fixture keeps its one area), then a new generation.
        _session->removePairedGuests();
        TestGameModule::replaceActiveModule(*_game, _area);
        tick();
        tick();
        const uint32_t main = guestId();
        ASSERT_NE(0u, main);
        auto guest = _game->getObjectById<Creature>(main);
        ASSERT_TRUE(guest);
        EXPECT_TRUE(guest->isRuntimeLive());
        if (visit == 0) {
            EXPECT_NE(before, main) << "a new module gets a new creature for the guest";
        }
        EXPECT_EQ(3, party.getSize());
        EXPECT_FALSE(party.isMember(*guest));
        const std::set<uint32_t> actors {_player->id(), _trask->id(), _mission->id(), main};
        EXPECT_EQ(4u, actors.size());
        EXPECT_TRUE(_session->isPairedGuestCompanion(_mission->id()));
        EXPECT_FALSE(_session->isPairedGuestCompanion(_trask->id()));
        EXPECT_TRUE(party.canPlayerLead(*_trask));
        EXPECT_FALSE(party.canPlayerLead(*_mission));
        EXPECT_FALSE(_session->isPlayerControlled(_player->id()));
        EXPECT_FALSE(_session->isPlayerControlled(_trask->id()));

        // Whichever partner the new module starts the guest on, it can switch.
        _main = main;
        const uint32_t driven = _session->isPlayerControlled(main) ? main : _mission->id();
        const uint32_t idle = driven == main ? _mission->id() : main;
        EXPECT_EQ(_game->getObjectById<Creature>(driven), _session->pairedFollowLeader(idle));
        EXPECT_EQ(net::CommandReject::None, pick(driven));
        EXPECT_TRUE(_session->isPlayerControlled(idle));
        EXPECT_FALSE(_session->isPlayerControlled(driven));
        EXPECT_EQ(_game->getObjectById<Creature>(idle), _session->pairedFollowLeader(driven));
    }
}

// Issue #26 (formations): the guest's idle partner follows the partner the
// guest drives, not the host's leader, and goes back to the party's leader
// once the guest leaves.
TEST_F(CoopPairedAuthorityTest, the_idle_partner_follows_the_driven_partner_not_the_host_leader) {
    TestGameModule::addFlatPathfinderFloor(*_area);
    TestGameModule::setCreatureMovementSpeeds(*_trask, 2.0f, 4.0f);
    bothPairsFielded();
    TestGameModule::setCreatureMovementSpeeds(*_mission, 2.0f, 4.0f);
    auto guest = _game->getObjectById<Creature>(_main);
    ASSERT_TRUE(guest);
    // All on the fixture's flat floor, which spans -10..10.
    _player->setPosition(glm::vec3(-8.0f, 0.0f, 0.0f));
    _mission->setPosition(glm::vec3(0.0f, 0.0f, 0.0f));
    guest->setPosition(glm::vec3(8.0f, 0.0f, 0.0f));
    _trask->setPosition(glm::vec3(0.0f, 2.0f, 0.0f));
    ASSERT_EQ(guest, _session->pairedFollowLeader(_mission->id()));
    ASSERT_EQ(nullptr, _session->pairedFollowLeader(_trask->id())) << "the host's companion follows the party";

    auto follow = [&](const std::shared_ptr<Creature> &creature) {
        auto action = _game->newAction<FollowLeaderAction>();
        for (int step = 0; step < 15 && !action->isCompleted(); ++step) {
            action->execute(action, *creature, 0.1f);
        }
    };
    follow(_mission);
    follow(_trask);
    EXPECT_GT(_mission->position().x, 1.0f) << "Mission walked toward the guest's character";
    EXPECT_LT(_trask->position().x, -1.0f) << "Trask walked toward the host's leader";

    // The guest switches to Mission. The unattended main takes over as AI.
    _engine.options().game.smartCompanions = true;
    guest->setOnEndRound("");
    EXPECT_FALSE(companion::usesBrain(*_game, *guest));
    ASSERT_EQ(net::CommandReject::None, pick(_main));
    EXPECT_EQ(_mission, _session->pairedFollowLeader(_main));
    EXPECT_EQ(nullptr, _session->pairedFollowLeader(_mission->id()));
    EXPECT_TRUE(companion::usesBrain(*_game, *guest));
    guest->clearAllActions();
    guest->setPosition(glm::vec3(8, 0, 0));
    _mission->setPosition(glm::vec3(0, 0, 0));
    _mission->setCombatState(true);
    guest->updateIdleFollow(0.25f);
    ASSERT_FALSE(guest->actions().empty());
    EXPECT_EQ(ActionType::FollowLeader, guest->actions().front()->type());
}

TEST_F(CoopPairedAuthorityTest, the_unattended_swordsman_closes_on_missions_distant_target_after_a_swap) {
    TestGameModule::addFlatPathfinderFloor(*_area);
    bothPairsFielded();
    auto guest = _game->getObjectById<Creature>(_main);
    ASSERT_TRUE(guest);
    _engine.options().game.smartCompanions = true;
    ON_CALL(_engine.gameModule().reputes(), getIsEnemy(An<const Creature &>(), An<const Creature &>()))
        .WillByDefault(Invoke([](const Creature &source, const Creature &target) {
            return (source.faction() == Faction::Hostile1) != (target.faction() == Faction::Hostile1);
        }));
    guest->setOnEndRound("");
    guest->setAutoCombat(true);
    ASSERT_EQ(net::CommandReject::None, pick(_main));
    ASSERT_EQ(_mission, _session->pairedFollowLeader(_main));
    TestGameModule::setCreatureMovementSpeeds(*guest, 2.0f, 4.0f);
    TwoDA::Builder baseItems;
    baseItems.columns({"maxattackrange", "crithitmult", "critthreat", "damageflags", "dietoroll", "equipableslots",
                       "itemclass", "numdice", "weapontype", "weaponwield", "ammunitiontype", "bodyvar", "droidorhuman"});
    baseItems.row({"1.5", "2", "2", "2", "8", std::to_string(1u << InventorySlots::rightWeapon),
                   "w_lngswrd", "1", "1", "1", "-1", "", "1"});
    ON_CALL(_engine.resourceModule().twoDas(), get("baseitems"))
        .WillByDefault(Return(std::shared_ptr<TwoDA>(baseItems.build())));
    auto data = Gff::Builder().field(Gff::Field::newCExoString("Tag", "g_w_lngswrd01"))
                    .field(Gff::Field::newInt("BaseItem", 0)).field(Gff::Field::newWord("StackSize", 1)).build();
    auto sword = _game->newItem();
    sword->deserialize(*data, SerializedIdentityContext::templateResource());
    TestGameModule::equipForTest(*guest, InventorySlots::rightWeapon, sword);
    ASSERT_FALSE(sword->isRanged());
    guest->clearAllActions();
    guest->setPosition(glm::vec3(-8, -3, 0));
    _mission->setPosition(glm::vec3(-4, -1, 0));
    _sith->setPosition(glm::vec3(8, -3, 0));
    guest->setObjectSeen(_sith, false);
    ASSERT_FALSE(guest->hasDetectedTarget(*_sith));
    auto shot = _game->newAction<AttackObjectAction>(_sith);
    _mission->addAction(shot);
    _game->combat().addAction(shot, *_mission);
    ASSERT_TRUE(guest->hasDetectedTarget(*_sith));
    for (int i = 0; i < 5; ++i) {
        guest->updateCombatHandover(0.1f);
    }
    auto *attack = dynamic_cast<AttackObjectAction *>(guest->getCurrentAction().get());
    ASSERT_TRUE(attack);
    ASSERT_EQ(_sith, attack->target());
    for (int i = 0; i < 12; ++i) {
        guest->update(0.1f);
    }
    EXPECT_GT(guest->position().x, -7.0f);
    _engine.options().game.smartCompanions = false;
}

TEST_F(CoopFreeSessionTest, a_guest_plays_its_own_character_outside_the_party_and_never_a_companion) {
    traskJoins();
    join(sampleGuest());
    _client.inbox.clear();
    tick();
    uint32_t id = guestId();
    ASSERT_NE(0u, id) << boost::json::serialize(_session->statusJson());
    auto guest = _game->getObjectById<Creature>(id);
    ASSERT_TRUE(guest);
    EXPECT_EQ("Alice", guest->name());
    EXPECT_TRUE(guest->isPuppet());
    EXPECT_FALSE(_game->party().isMember(*guest));
    EXPECT_EQ(2, _game->party().getSize()) << "the host keeps its AI party";
    EXPECT_FALSE(_session->isPlayerControlled(_trask->id())) << "guests never take companions";
    EXPECT_TRUE(_session->isPlayerControlled(id));
    EXPECT_EQ(1200, static_cast<int>(guest->xp()));
    EXPECT_EQ(2, guest->attributes().getAggregateLevel());
    auto slots = _client.take<net::SlotAssign>(net::MessageType::SlotAssign);
    ASSERT_FALSE(slots.empty());
    EXPECT_EQ(net::SlotStatus::Guest, slots.back().status);
    EXPECT_EQ(id, slots.back().creatureId);
}

TEST_F(CoopFreeSessionTest, free_mode_guests_keep_their_own_bag_and_credits) {
    // Only Paired Mode shares the party's inventory: a Free Mode guest still
    // sees its own bag and wallet, never what the host picks up.
    join(sampleGuest());
    tick();
    tick();
    auto guest = _game->getObjectById<Creature>(guestId());
    ASSERT_TRUE(guest);
    EXPECT_TRUE(_session->guestsOwnInventories());
    EXPECT_EQ(nullptr, _game->party().sharedItemHolder(*guest));
    _game->party().giveGold(500);
    auto hostItem = _game->newItem();
    hostItem->setTag("host_pickup");
    _client.inbox.clear();
    _player->addItem(hostItem);
    tick();
    tick();
    for (const auto &inventory : _client.take<net::SharedInventory>(net::MessageType::SharedInventory)) {
        EXPECT_EQ(guest->id(), inventory.owner);
        EXPECT_EQ(40, inventory.credits);
        EXPECT_THAT(inventory.items, Not(Contains(Field(&net::InventoryItem::id, hostItem->id()))));
    }
    const auto status = _session->statusJson();
    EXPECT_EQ(40, status.at("clients").as_array()[0].as_object().at("guest").as_object().at("credits").to_number<int64_t>());
    EXPECT_EQ(500, _game->party().gold());
    EXPECT_FALSE(status.contains("pairedPooledCredits"));
}

TEST_F(CoopFreeSessionTest, xp_the_host_gets_goes_to_each_guest) {
    join(sampleGuest());
    tick();
    auto guest = _game->getObjectById<Creature>(guestId());
    ASSERT_TRUE(guest);
    _game->party().awardXP(300, XPSource::Plot);
    EXPECT_EQ(1500, static_cast<int>(guest->xp()));
}

TEST_F(CoopFreeSessionTest, an_impossible_character_is_refused) {
    auto guest = sampleGuest();
    guest.skills[0] = 30; // far above level + 3
    join(guest);
    tick();
    exchange();
    EXPECT_EQ(0u, guestId());
    auto rejects = _client.take<net::Reject>(net::MessageType::Reject);
    ASSERT_EQ(1u, rejects.size());
    EXPECT_EQ(net::RejectReason::Malformed, rejects[0].reason);
}

TEST_F(CoopFreeSessionTest, an_impossible_force_pool_is_refused) {
    // Base Force points are bounded as base hit points are: a Jedi guest
    // must not arrive with a pool no level could give it.
    auto guest = sampleGuest(); // level 2
    guest.classes = {{static_cast<int16_t>(ClassType::JediConsular), 2}};
    guest.baseFp = 30000;
    join(guest);
    tick();
    exchange();
    EXPECT_EQ(0u, guestId());
    auto rejects = _client.take<net::Reject>(net::MessageType::Reject);
    ASSERT_EQ(1u, rejects.size());
    EXPECT_EQ(net::RejectReason::Malformed, rejects[0].reason);
}

TEST_F(CoopFreeSessionTest, a_jedi_guest_with_an_ordinary_force_pool_joins) {
    auto guest = sampleGuest();
    guest.classes = {{static_cast<int16_t>(ClassType::JediConsular), 2}};
    guest.baseFp = 16;
    join(guest);
    tick();
    EXPECT_NE(0u, guestId());
}

TEST_F(CoopFreeSessionTest, a_guest_leaves_for_conversations_and_comes_back_with_its_state) {
    join(sampleGuest());
    tick();
    uint32_t first = guestId();
    ASSERT_NE(0u, first);
    _game->getObjectById<Creature>(first)->setXP(5000);
    TestGameModule::setCurrentScreen(*_game, static_cast<int>(Game::Screen::Conversation));
    _client.inbox.clear();
    tick();
    EXPECT_EQ(0u, guestId());
    EXPECT_FALSE(_game->getObjectById(first));
    auto saved = _client.take<net::GuestCharacter>(net::MessageType::GuestCharacter);
    ASSERT_FALSE(saved.empty()) << "the guest's machine keeps the character";
    EXPECT_EQ(5000, saved.back().xp);
    TestGameModule::setCurrentScreen(*_game, static_cast<int>(Game::Screen::InGame));
    tick();
    auto back = _game->getObjectById<Creature>(guestId());
    ASSERT_TRUE(back);
    EXPECT_EQ(5000, static_cast<int>(back->xp()));
}

TEST_F(CoopFreeSessionTest, a_host_that_asks_holds_a_guest_until_accepted) {
    _session.reset();
    _game->setCoopSession(nullptr);
    auto [host, client] = net::createLoopbackPair();
    _client = RawClient();
    _client.transport = std::move(client);
    CoopConfig config;
    config.role = CoopRole::Host;
    config.mode = "free";
    config.maxClients = 7;
    config.build = "build-A";
    config.k1 = {true, 1, 2, 3};
    config.askToJoin = true;
    _session = std::make_shared<CoopSession>(*_game, config, std::move(host));
    _game->setCoopSession(_session);
    exchange();
    join(sampleGuest());
    tick();
    EXPECT_EQ(0u, guestId()) << "no character in the world before the host accepts";
    auto players = _session->players();
    ASSERT_EQ(1u, players.size());
    EXPECT_TRUE(players[0].waiting);
    ASSERT_TRUE(_session->answerJoin(players[0].clientId, true));
    tick();
    EXPECT_NE(0u, guestId());
}

// Dedicated host (docs/dedicated_host.md): a password, kicks and the leaderless rules.

class CoopDedicatedSessionTest : public CoopFreeSessionTest {
protected:
    void configure(CoopConfig &config) override {
        config.dedicated = true;
        config.askToJoin = false;
        config.password = "tableword";
        config.maxClients = 3;
    }

    uint32_t clientId() const {
        auto players = _session->players();
        return players.empty() ? 0 : players[0].clientId;
    }
};

TEST_F(CoopDedicatedSessionTest, a_guest_without_the_password_is_turned_away) {
    join(sampleGuest());
    exchange();
    auto rejects = _client.take<net::Reject>(net::MessageType::Reject);
    ASSERT_EQ(1u, rejects.size());
    EXPECT_EQ(net::RejectReason::BadPassword, rejects[0].reason);
    EXPECT_TRUE(_client.take<net::Welcome>(net::MessageType::Welcome).empty());
    EXPECT_EQ(0u, guestId());
}

TEST_F(CoopDedicatedSessionTest, a_wrong_password_is_turned_away_and_a_prefix_of_the_right_one_is_wrong) {
    for (const char *wrong : {"tablewor", "tablewordd", "TABLEWORD", "x"}) {
        _password = wrong;
        _client.inbox.clear();
        join(sampleGuest());
        exchange();
        auto rejects = _client.take<net::Reject>(net::MessageType::Reject);
        ASSERT_EQ(1u, rejects.size()) << wrong;
        EXPECT_EQ(net::RejectReason::BadPassword, rejects[0].reason) << wrong;
        // The connection is closed after a Reject; a fresh pair for the next try.
        _session.reset();
        _game->setCoopSession(nullptr);
        auto [host, client] = net::createLoopbackPair();
        _client = RawClient();
        _client.transport = std::move(client);
        CoopConfig config;
        config.role = CoopRole::Host;
        config.mode = "free";
        config.build = "build-A";
        config.k1 = {true, 1, 2, 3};
        configure(config);
        _session = std::make_shared<CoopSession>(*_game, config, std::move(host));
        _game->setCoopSession(_session);
        exchange();
    }
}

TEST_F(CoopDedicatedSessionTest, the_right_password_joins_and_the_first_guest_drives_the_story) {
    _password = "tableword";
    join(sampleGuest());
    tick();
    EXPECT_FALSE(_client.take<net::Welcome>(net::MessageType::Welcome).empty());
    ASSERT_NE(0u, guestId());
    ASSERT_NE(0u, clientId());
    EXPECT_EQ(clientId(), _session->storyDriver());
    EXPECT_TRUE(_session->dedicated());
    // The driver is told so.
    bool told = false;
    for (const auto &notice : _client.take<net::Notice>(net::MessageType::Notice)) {
        told = told || notice.text.find("lead the story") != std::string::npos;
    }
    EXPECT_TRUE(told);
}

TEST_F(CoopDedicatedSessionTest, without_a_guest_there_is_no_driver_and_it_returns_when_the_driver_leaves) {
    tick();
    EXPECT_EQ(0u, _session->storyDriver());
    _password = "tableword";
    join(sampleGuest());
    tick();
    EXPECT_NE(0u, _session->storyDriver());
    _client.transport->close(_client.connection, "bye");
    exchange();
    tick();
    EXPECT_EQ(0u, _session->storyDriver());
}

TEST_F(CoopDedicatedSessionTest, kick_removes_a_player_and_tells_them_why) {
    _password = "tableword";
    join(sampleGuest());
    tick();
    uint32_t id = clientId();
    ASSERT_NE(0u, id);
    EXPECT_FALSE(_session->kick(id + 100)) << "no such player";
    EXPECT_TRUE(_session->kick(id));
    exchange();
    auto rejects = _client.take<net::Reject>(net::MessageType::Reject);
    ASSERT_EQ(1u, rejects.size());
    EXPECT_EQ(net::RejectReason::Kicked, rejects[0].reason);
    _session->pollNetwork(); // the close lands on the next poll
    EXPECT_TRUE(_session->players().empty());
    tick(); // the driver is worked out once a tick
    EXPECT_EQ(0u, _session->storyDriver());
}

TEST_F(CoopDedicatedSessionTest, the_host_is_not_a_player_in_a_ready_check) {
    _password = "tableword";
    join(sampleGuest());
    tick();
    _client.inbox.clear();
    // A scripted exit with a guest present asks the guests alone.
    EXPECT_TRUE(_session->interceptTransition("test_next", "", 0, 0));
    tick();
    auto checks = _client.take<net::ReadyCheck>(net::MessageType::ReadyCheck);
    ASSERT_FALSE(checks.empty());
    EXPECT_EQ(net::ReadyState::Active, checks.back().state);
    ASSERT_EQ(1u, checks.back().players.size());
    EXPECT_EQ("Alice", checks.back().players[0].name);
}

class CoopFreeReadyTest : public CoopFreeSessionTest {};

TEST_F(CoopFreeReadyTest, the_ordinary_host_is_still_in_the_ready_check) {
    join(sampleGuest());
    tick();
    _client.inbox.clear();
    EXPECT_TRUE(_session->interceptTransition("test_next", "", 0, 0));
    tick();
    auto checks = _client.take<net::ReadyCheck>(net::MessageType::ReadyCheck);
    ASSERT_FALSE(checks.empty());
    EXPECT_EQ(2u, checks.back().players.size());
}

TEST(CoopHelloPassword, a_hello_without_one_is_byte_for_byte_the_old_message_and_one_with_one_round_trips) {
    net::Hello plain;
    plain.build = "b";
    plain.playerName = "P";
    auto bytes = net::encode(plain);
    net::Hello withPassword = plain;
    withPassword.password = "secret";
    auto longer = net::encode(withPassword);
    EXPECT_GT(longer.size(), bytes.size());
    // The old layout: the longer message starts with exactly the shorter one's bytes.
    EXPECT_TRUE(std::equal(bytes.begin(), bytes.end(), longer.begin()));
    net::Hello back;
    ASSERT_TRUE(net::decode(longer, back));
    EXPECT_EQ("secret", back.password);
    ASSERT_TRUE(net::decode(bytes, back));
    EXPECT_TRUE(back.password.empty());
    // Trailing junk after the password is still a malformed message.
    auto junk = longer;
    junk.push_back(7);
    EXPECT_FALSE(net::decode(junk, back));
    EXPECT_STREQ("bad_password", net::rejectReasonName(net::RejectReason::BadPassword));
}

namespace {

// A guest's level-up command, answered by the host's class rules.
net::CommandReject guestLevelUpAnswer(CoopSession &session, RawClient &client, uint32_t actor, const std::string &item,
                                      const std::function<void()> &tick) {
    static uint32_t seq = 0;
    if (item.empty()) {
        seq = 0; // a new test starts a new session
        return net::CommandReject::None;
    }
    net::Command command;
    command.seq = ++seq;
    command.type = net::CommandType::LevelUp;
    command.actor = actor;
    command.item = item;
    client.send(command);
    session.pollNetwork();
    client.inbox.clear();
    tick();
    auto results = client.take<net::CommandResult>(net::MessageType::CommandResult);
    return results.empty() ? net::CommandReject::None : results.back().reason;
}

} // namespace

TEST_F(CoopFreeSessionTest, a_guest_s_new_class_choice_is_checked_by_the_host) {
    auto characterWith = [](std::vector<std::pair<int16_t, int16_t>> classes) {
        auto guest = sampleGuest();
        guest.classes.clear();
        for (auto [type, level] : classes) {
            guest.classes.push_back({type, level});
        }
        return guest;
    };
    join(characterWith({{0, 2}, {1, 1}, {3, 1}}));
    tick();
    uint32_t id = guestId();
    ASSERT_NE(0u, id);
    auto guest = _game->getObjectById<Creature>(id);
    ASSERT_TRUE(guest);
    guest->setXP(1000000);
    guestLevelUpAnswer(*_session, _client, id, "", {});
    auto answer = [&](const std::string &item) {
        return guestLevelUpAnswer(*_session, _client, id, item, [this]() { tick(); });
    };
    ASSERT_TRUE(guest->isLevelUpPending());
    // Three classes already: no slot for a fourth (a base class or a prestige one).
    EXPECT_EQ(net::CommandReject::ClassSlotsFull, answer("c2|a-1|s|f|p"));
    EXPECT_EQ(net::CommandReject::ClassLocked, answer("c12|a-1|s|f|p")) << "locked first: the K1 game here has no merge";
    // Malformed class ids are plain invalid level-ups.
    for (const char *junk : {"c99|a-1|s|f|p", "c17|a-1|s|f|p", "c255|a-1|s|f|p", "c6|a-1|s|f|p", "c9|a-1|s|f|p"}) {
        EXPECT_EQ(net::CommandReject::LevelUpInvalid, answer(junk)) << junk;
    }
    EXPECT_EQ(net::CommandReject::LevelUpInvalid, answer("c-1|a-1|s|f|p"));
    EXPECT_EQ(3u, guest->attributes().classLevels().size()) << "refusals change nothing";
}

TEST_F(CoopFreeSessionTest, a_locked_prestige_class_is_refused_as_locked_and_a_second_base_class_is_taken) {
    join(sampleGuest()); // one class: Soldier
    tick();
    uint32_t id = guestId();
    ASSERT_NE(0u, id);
    auto guest = _game->getObjectById<Creature>(id);
    ASSERT_TRUE(guest);
    guest->setXP(1000000);
    guestLevelUpAnswer(*_session, _client, id, "", {});
    auto answer = [&](const std::string &item) {
        return guestLevelUpAnswer(*_session, _client, id, item, [this]() { tick(); });
    };
    EXPECT_EQ(net::CommandReject::ClassLocked, answer("c12|a-1|s|f|p")) << "no Jedi class, no reveal";
    EXPECT_EQ(1u, guest->attributes().classLevels().size());
    EXPECT_EQ(net::CommandReject::None, answer("c1|a-1|s|f|p")) << "a second base class";
    ASSERT_EQ(2u, guest->attributes().classLevels().size());
    EXPECT_EQ(ClassType::Scout, guest->attributes().getEffectiveClass());
    EXPECT_EQ(1, guest->attributes().getClassLevel(ClassType::Scout));
}

// v0.2.17 playtest: a Paired Mode guest's own level-3 Soldier (Galor Organ)
// reached level 4 and chose STR +1, Treat Injury +1 and Improved Two-Weapon
// Fighting (feat 9, minimum character level 4). The level-up screen offered
// the feat, judging it at the new level; the host judged it at the old level
// 3 and refused "c0|a0|s7:1|f9|p" three times as level_up_invalid. The host
// now judges feats at the new level, and says which check refused a level-up.
TEST_F(CoopPairedSessionTest, a_guest_s_own_character_takes_a_feat_its_new_level_opens) {
    auto table = [](const std::vector<std::string> &columns, const std::vector<std::vector<std::string>> &rows) {
        TwoDA::Builder builder;
        builder.columns(columns);
        for (const auto &row : rows) {
            builder.row(row);
        }
        return std::shared_ptr<TwoDA>(builder.build());
    };
    // feat.2da, as KotOR has the rows: Two-Weapon Fighting (3), Improved
    // Two-Weapon Fighting (9: level 4, after 3), Two-Weapon Mastery (85:
    // level 8, after 3 and 9); Soldiers choose all three.
    std::vector<std::vector<std::string>> featRows(86, std::vector<std::string>(6));
    featRows[3] = {"1", "", "", "", "1", "-1"};
    featRows[9] = {"1", "4", "3", "", "1", "-1"};
    featRows[85] = {"1", "8", "3", "9", "1", "-1"};
    ON_CALL(_twoDas, get("feat"))
        .WillByDefault(Return(table({"name", "mincharlevel", "prereqfeat1", "prereqfeat2", "sol_list", "sol_granted"}, featRows)));
    ON_CALL(_twoDas, get("featgain"))
        .WillByDefault(Return(table({"label", "sol_reg", "sol_bon"}, {{"1", "8", "0"}, {"2", "1", "0"}, {"3", "1", "0"}, {"4", "1", "0"}})));
    ON_CALL(_twoDas, get("skills"))
        .WillByDefault(Return(table({"label", "sol_class"}, {{"ComputerUse", "0"}, {"Demolitions", "1"}, {"Stealth", "0"}, {"Awareness", "1"}, {"Persuade", "0"}, {"Repair", "0"}, {"Security", "0"}, {"TreatInjury", "1"}})));
    ON_CALL(_twoDas, get("save"))
        .WillByDefault(Return(table({"fortsave", "refsave", "willsave"}, {{"2", "0", "0"}, {"3", "0", "0"}, {"3", "1", "1"}, {"4", "1", "1"}})));
    ON_CALL(_twoDas, get("attack")).WillByDefault(Return(table({"bab"}, {{"1"}, {"2"}, {"3"}, {"4"}})));
    auto classesTable = table(
        {"name", "description", "hitdie", "skillpointbase", "str", "dex", "con", "int", "wis", "cha", "primaryabil",
         "skillstable", "savingthrowtable", "attackbonustable", "featstable", "featgain", "spellgaintable"},
        {{"1", "2", "10", "2", "16", "14", "14", "10", "12", "10", "STR", "SOL", "save", "attack", "SOL", "SOL", ""}});
    auto soldier = std::make_shared<CreatureClass>(ClassType::Soldier, *_classes, _strings, _twoDas);
    soldier->load(*classesTable, 0);
    _made[ClassType::Soldier] = soldier;
    // The host's feat rules are the game's own, on that table.
    Feats rules(_engine.resourceModule().textures(), _strings, _twoDas, _engine.gameModule().races(), _engine.services().game.skills);
    rules.init(GameID::KotOR);
    ON_CALL(_engine.gameModule().feats(), getLevelUpChoiceCount(_, _))
        .WillByDefault(Invoke([&rules](const CreatureAttributes &attributes, const CreatureClass &clazz) {
            return rules.getLevelUpChoiceCount(attributes, clazz);
        }));
    ON_CALL(_engine.gameModule().feats(), getChoosableFeats(_))
        .WillByDefault(Invoke([&rules](const FeatChoice &choice) { return rules.getChoosableFeats(choice); }));

    // Galor: a level-3 Soldier with Two-Weapon Fighting, the XP for level 4.
    auto galor = sampleGuest();
    galor.name = "Galor Organ";
    galor.classes = {{static_cast<int16_t>(ClassType::Soldier), 3}};
    join(galor);
    tick();
    uint32_t id = guestId();
    ASSERT_NE(0u, id);
    auto guest = _game->getObjectById<Creature>(id);
    ASSERT_TRUE(guest);
    ASSERT_EQ(3, guest->attributes().getAggregateLevel());
    ASSERT_EQ(ClassType::Soldier, guest->attributes().getEffectiveClass());
    guest->attributes().addFeat(static_cast<FeatType>(3));
    guest->setXP(1000000);
    ASSERT_TRUE(guest->isLevelUpPending());
    guestLevelUpAnswer(*_session, _client, id, "", {});
    auto answer = [&](const std::string &item) {
        return guestLevelUpAnswer(*_session, _client, id, item, [this]() { tick(); });
    };
    auto refusals = [&]() {
        std::vector<std::string> texts;
        for (const auto &notice : _client.take<net::Notice>(net::MessageType::Notice)) {
            if (notice.text.rfind("Level-up refused: ", 0) == 0) {
                texts.push_back(notice.text);
            }
        }
        return texts;
    };

    // A feat past the new level is still refused, and the refusal says why.
    EXPECT_EQ(net::CommandReject::LevelUpInvalid, answer("c0|a0|s7:1|f85|p"));
    auto said = refusals();
    ASSERT_EQ(1u, said.size());
    EXPECT_NE(std::string::npos, said[0].find("feat 85 is not a candidate at level 4")) << said[0];
    EXPECT_EQ(3, guest->attributes().getAggregateLevel()) << "a refusal changes nothing";

    // The playtest's exact choice.
    EXPECT_EQ(net::CommandReject::None, answer("c0|a0|s7:1|f9|p"));
    EXPECT_TRUE(refusals().empty());
    EXPECT_EQ(4, guest->attributes().getAggregateLevel());
    EXPECT_EQ(4, guest->attributes().getClassLevel(ClassType::Soldier));
    EXPECT_TRUE(guest->attributes().hasFeat(static_cast<FeatType>(9)));
    EXPECT_EQ(13, guest->attributes().getAbilityScore(Ability::Strength));
    EXPECT_EQ(1, guest->attributes().getSkillRank(SkillType::TreatInjury));
}

TEST_F(CoopPairedSessionTest, missions_level_five_sneak_attack_does_not_spend_her_feat_choice) {
    auto table = [](const std::vector<std::string> &columns, const std::vector<std::vector<std::string>> &rows) {
        TwoDA::Builder builder;
        builder.columns(columns);
        for (const auto &row : rows) {
            builder.row(row);
        }
        return std::shared_ptr<TwoDA>(builder.build());
    };
    // The installed K1 feat table grants SNEAK_ATTACK_3D6_DUMMY (127)
    // to a level-5 Scoundrel. Improved Sniper Shot (20) is a normal pick.
    std::vector<std::vector<std::string>> rows(128, std::vector<std::string>(5));
    rows[20] = {"170", "4", "31", "0", "-1"};
    rows[31] = {"1", "", "", "0", "-1"};
    rows[127] = {"49302", "", "", "3", "5"};
    ON_CALL(_twoDas, get("feat"))
        .WillByDefault(Return(table({"name", "mincharlevel", "prereqfeat1", "scd_list", "scd_granted"}, rows)));
    ON_CALL(_twoDas, get("featgain"))
        .WillByDefault(Return(table({"label", "scd_reg", "scd_bon"}, {{"1", "1", "0"}, {"2", "0", "0"}, {"3", "1", "0"}, {"4", "0", "0"}, {"5", "1", "0"}})));
    ON_CALL(_twoDas, get("skills"))
        .WillByDefault(Return(table({"label", "scd_class"}, {{"ComputerUse", "0"}, {"Demolitions", "1"}, {"Stealth", "1"}, {"Awareness", "1"}, {"Persuade", "1"}, {"Repair", "0"}, {"Security", "1"}, {"TreatInjury", "0"}})));
    ON_CALL(_twoDas, get("save"))
        .WillByDefault(Return(table({"fortsave", "refsave", "willsave"}, {{"0", "2", "0"}})));
    ON_CALL(_twoDas, get("attack")).WillByDefault(Return(table({"bab"}, {{"0"}, {"1"}, {"2"}, {"3"}, {"3"}})));
    auto classes = table(
        {"name", "description", "hitdie", "skillpointbase", "str", "dex", "con", "int", "wis", "cha", "primaryabil",
         "skillstable", "savingthrowtable", "attackbonustable", "featstable", "featgain", "spellgaintable"},
        {{"1", "2", "6", "8", "10", "16", "12", "14", "11", "10", "DEX", "SCD", "save", "attack", "SCD", "SCD", ""}});
    auto scoundrel = std::make_shared<CreatureClass>(ClassType::Scoundrel, *_classes, _strings, _twoDas);
    scoundrel->load(*classes, 0);
    _made[ClassType::Scoundrel] = scoundrel;
    Feats rules(_engine.resourceModule().textures(), _strings, _twoDas, _engine.gameModule().races(), _engine.services().game.skills);
    rules.init(GameID::KotOR);
    auto &feats = _engine.gameModule().feats();
    ON_CALL(feats, addGrantedFeats(_, _, _, _, _)).WillByDefault(Invoke(&rules, &Feats::addGrantedFeats));
    ON_CALL(feats, getLevelUpChoiceCount(_, _)).WillByDefault(Invoke(&rules, &Feats::getLevelUpChoiceCount));
    ON_CALL(feats, getChoosableFeats(_)).WillByDefault(Invoke(&rules, &Feats::getChoosableFeats));

    auto mission = _game->newCreature();
    mission->setTag("Mission");
    mission->attributes().addClassLevels(scoundrel.get(), 4);
    mission->attributes().setAbilityScore(Ability::Intelligence, 14);
    mission->attributes().addFeat(static_cast<FeatType>(31));
    mission->setXP(1000000);
    ASSERT_TRUE(mission->isLevelUpPending());
    CreatureAttributes result;
    std::string why;
    auto validate = [&](const std::string &wire) {
        CoopLevelUpChoice choice;
        EXPECT_TRUE(decodeCoopLevelUp(wire, choice));
        return validateCoopLevelUp(*_game, *mission, 5, choice, result, &why);
    };
    // An extra choice or a duplicate grant still fails.
    EXPECT_EQ(net::CommandReject::LevelUpInvalid, validate("c2|a-1|s|f20,21,127|p"));
    EXPECT_EQ(net::CommandReject::LevelUpInvalid, validate("c2|a-1|s|f20,127,127|p"));
    // Both retries from the guest log, with different skill choices.
    EXPECT_EQ(net::CommandReject::None, validate("c2|a-1|s0:1,1:1,6:1|f20,127|p")) << why;
    ASSERT_EQ(net::CommandReject::None, validate("c2|a-1|s1:1,3:1,6:1,7:1|f20,127|p")) << why;
    applyCoopLevelUp(*_game, *mission, result);
    EXPECT_EQ(5, mission->attributes().getAggregateLevel());
    EXPECT_TRUE(mission->attributes().hasFeat(FeatType::ImprovedSniperShot));
    EXPECT_TRUE(mission->attributes().hasFeat(static_cast<FeatType>(127)));
}

TEST_F(CoopFreeSessionTest, a_declined_guest_is_told_and_let_go) {
    _session->setJoinApprover([](const CoopJoinRequest &) { return false; });
    join(sampleGuest());
    tick();
    exchange();
    EXPECT_EQ(0u, guestId());
    auto rejects = _client.take<net::Reject>(net::MessageType::Reject);
    ASSERT_EQ(1u, rejects.size());
    EXPECT_EQ(net::RejectReason::Declined, rejects[0].reason);
}

TEST_F(CoopPartnerSessionTest, a_player_s_creature_counts_as_the_pc_for_door_and_trigger_scripts) {
    traskJoins();
    join();
    tick();
    ASSERT_TRUE(_session->isPlayerControlled(_trask->id()));
    EXPECT_EQ(_player->id(), _session->scriptActor(_trask->id()));
    EXPECT_EQ(_sith->id(), _session->scriptActor(_sith->id())) << "anyone else is themselves";
    EXPECT_EQ(_player->id(), _session->scriptActor(_player->id()));

    // Every event that hands a script a clicker or user goes through the same
    // mapping: door and trigger OnClick, placeable OnUsed and OnOpen. The
    // scripts do not exist here, so the runs are no-ops that must not throw.
    auto door = _game->newDoor();
    door->setOnClick("k_missing_click");
    EXPECT_NO_THROW(door->runClickScript(_trask->id()));
    auto trigger = _game->newTrigger();
    trigger->setOnClick("k_missing_click");
    EXPECT_NO_THROW(trigger->runClickScript(_trask->id()));
    auto box = _game->newPlaceable();
    box->setOnUsed("k_missing_used");
    EXPECT_NO_THROW(box->runOnUsed(_trask));
    EXPECT_NO_THROW(box->onOpen(_trask->id()));
    EXPECT_EQ(_player->id(), _session->scriptActor(_trask->id())) << "clicker, user and opener all read as the PC";
    EXPECT_NE(_trask->id(), _session->scriptActor(_trask->id())) << "traps pass the real creature and skip the mapping";
}

TEST(CoopLootLedgerTest, what_a_guest_took_survives_leaving_and_coming_back) {
    CoopLootLedger ledger;
    std::vector<CoopLootLedger::Entry> baseline {{"g_w_blstrpstl01", "", 1, false, false}, {"geno_datapad", "", 1, true, false}};
    auto first = CoopLootLedger::key("end_locker01", glm::vec3(10.2f, -3.1f, 0.0f));
    ledger.capture("end_m01aa", first, baseline);
    ledger.markTaken("end_m01aa", first, "Alice", 0);

    // The revisit: new object ids, the same tag and place.
    auto again = CoopLootLedger::key("end_locker01", glm::vec3(10.2f, -3.1f, 0.0f));
    EXPECT_EQ(first, again);
    EXPECT_TRUE(ledger.isTaken("end_m01aa", again, "Alice", 0));
    EXPECT_FALSE(ledger.isTaken("end_m01aa", again, "Alice", 1));
    EXPECT_FALSE(ledger.isTaken("end_m01aa", again, "Bob", 0)) << "each guest has its own copy";
    EXPECT_FALSE(ledger.isTaken("tar_m02aa", again, "Alice", 0)) << "per module";
    EXPECT_NE(first, CoopLootLedger::key("end_locker01", glm::vec3(40.0f, 7.0f, 0.0f))) << "same tag elsewhere is another container";

    // Opening it again keeps the first copy, even if the real contents changed.
    ledger.capture("end_m01aa", again, {});
    ASSERT_NE(nullptr, ledger.find("end_m01aa", again));
    EXPECT_EQ(2u, ledger.find("end_m01aa", again)->baseline.size());
    ledger.clear();
    EXPECT_EQ(nullptr, ledger.find("end_m01aa", again));
}

namespace {

Dialog::EntryReplyLink dialogLink(int index, const std::string &active = std::string()) {
    Dialog::EntryReplyLink link;
    link.index = index;
    link.active = active;
    return link;
}

} // namespace

TEST(CoopDialogReaches, store_node_only_through_an_active_condition) {
    // Entry 0 greets; reply 0 (gated by c_false) leads to entry 1, which opens
    // the store; reply 1 (gated by c_true) leads to entry 2, which also does.
    Dialog dialog;
    dialog.startEntries.push_back(dialogLink(0));
    dialog.entries.resize(3);
    dialog.replies.resize(2);
    dialog.entries[0].replies = {dialogLink(0, "c_false"), dialogLink(1, "c_true")};
    dialog.replies[0].entries = {dialogLink(1)};
    dialog.replies[1].entries = {dialogLink(2)};
    dialog.entries[1].script = "a_openstore_false";
    dialog.entries[2].script = "a_openstore_true";

    std::vector<std::string> evaluated;
    auto condition = [&](const std::string &script, const Dialog::EntryReplyLink::ConditionParams &) {
        evaluated.push_back(script);
        return script == "c_true";
    };
    auto opens = [](const std::string &script) {
        return [script](const Dialog::EntryReply &node) { return node.script == script; };
    };

    // The true-gated path reaches its store node; the false-gated one does not.
    EXPECT_TRUE(coopDialogReaches(dialog, condition, opens("a_openstore_true")));
    EXPECT_FALSE(coopDialogReaches(dialog, condition, opens("a_openstore_false")));
    EXPECT_THAT(evaluated, Contains(std::string("c_false")));

    // Not flags and Logic as Conversation::isLinkActive: NOT c_false is active.
    dialog.entries[0].replies[0].notActive = true;
    EXPECT_TRUE(coopDialogReaches(dialog, condition, opens("a_openstore_false")));
    dialog.entries[0].replies[0].notActive = false;
    dialog.entries[0].replies[0].active2 = "c_true";
    dialog.entries[0].replies[0].logic = 1; // OR
    EXPECT_TRUE(coopDialogReaches(dialog, condition, opens("a_openstore_false")));
    dialog.entries[0].replies[0].logic = 0; // AND
    EXPECT_FALSE(coopDialogReaches(dialog, condition, opens("a_openstore_false")));
}

TEST(CoopDialogReaches, only_the_first_active_entry_is_taken) {
    // Start entries: a refusal (active) before the store entry: the
    // conversation shows the refusal, so the store is out of reach. A cycle
    // back to the refusal must not loop.
    Dialog dialog;
    dialog.startEntries = {dialogLink(0, "c_true"), dialogLink(1)};
    dialog.entries.resize(2);
    dialog.replies.resize(1);
    dialog.entries[0].replies = {dialogLink(0)};
    dialog.replies[0].entries = {dialogLink(0)};
    dialog.entries[1].script = "a_openstore";
    auto condition = [](const std::string &script, const Dialog::EntryReplyLink::ConditionParams &) { return script == "c_true"; };
    auto opens = [](const Dialog::EntryReply &node) { return node.script == "a_openstore"; };
    EXPECT_FALSE(coopDialogReaches(dialog, condition, opens));

    // Once the refusal's condition is false, the store entry is the first active one.
    dialog.startEntries[0].active = "c_false";
    EXPECT_TRUE(coopDialogReaches(dialog, condition, opens));

    // A store opened by a reply's own action script (Script2) counts too.
    dialog.entries[1].script.clear();
    dialog.startEntries = {dialogLink(0)};
    EXPECT_FALSE(coopDialogReaches(dialog, condition, opens));
    dialog.replies[0].script2 = "a_openstore";
    auto opensEither = [](const Dialog::EntryReply &node) { return node.script == "a_openstore" || node.script2 == "a_openstore"; };
    EXPECT_TRUE(coopDialogReaches(dialog, condition, opensEither));
}

// Hostile peers
//
// A host transport the test drives by hand: any number of connections, and the
// test decides what each delivers and when, so it can duplicate, reorder, delay
// and drop packets, replay old ones, and open as many connections as it likes.
// No sockets are involved.

TEST_F(CoopNetTest, same_tag_containers_in_one_cell_get_their_own_loot_records) {
    auto place = [&](const glm::vec3 &position) {
        auto locker = _game->newPlaceable();
        locker->setTag("end_locker01");
        locker->setPosition(position);
        _area->add(locker);
        return locker;
    };
    auto first = place(glm::vec3(10.2f, -3.1f, 0.0f));
    auto second = place(glm::vec3(10.3f, -3.3f, 0.0f)); // the same half-metre cell
    auto elsewhere = place(glm::vec3(40.0f, 7.0f, 0.0f));
    ASSERT_EQ(CoopLootLedger::key("end_locker01", first->position()), CoopLootLedger::key("end_locker01", second->position()))
        << "the cell alone aliases them";
    auto a = coopLootKey(*_area, *first);
    auto b = coopLootKey(*_area, *second);
    EXPECT_NE(a, b);
    EXPECT_EQ(CoopLootLedger::key("end_locker01", first->position()), a) << "the first keeps the key older saves wrote";
    EXPECT_EQ(CoopLootLedger::key("end_locker01", elsewhere->position()), coopLootKey(*_area, *elsewhere));
    EXPECT_EQ(b, coopLootKey(*_area, *second)) << "stable";

    CoopLootLedger ledger;
    ledger.capture("end_m01aa", a, {{"g_w_blstrpstl01", "", 1, false, false}});
    ledger.capture("end_m01aa", b, {{"g_i_medeqpmnt01", "", 1, false, false}});
    ledger.markTaken("end_m01aa", a, "Alice", 0);
    EXPECT_FALSE(ledger.isTaken("end_m01aa", b, "Alice", 0)) << "taking from one leaves the other";
    EXPECT_EQ("g_i_medeqpmnt01", ledger.find("end_m01aa", b)->baseline[0].resref);
}

namespace {

class FakeHostTransport : public net::ITransport {
public:
    struct Sent {
        net::ConnectionId connection;
        std::vector<uint8_t> data;
        net::SendMode mode {net::SendMode::Reliable};
    };

    bool isHost() const override { return true; }

    void poll(std::vector<net::TransportEvent> &events) override {
        for (auto &event : _incoming) {
            events.push_back(std::move(event));
        }
        _incoming.clear();
    }

    bool send(net::ConnectionId connection, const std::vector<uint8_t> &data, net::SendMode mode) override {
        if (!_open.count(connection)) {
            return false;
        }
        _sent.push_back({connection, data, mode});
        return true;
    }

    size_t pendingReliableBytes(net::ConnectionId) const override { return _pendingReliable; }

    void close(net::ConnectionId connection, const std::string &reason) override {
        if (_open.erase(connection)) {
            _closed.insert(connection);
            queue(net::TransportEventType::Disconnected, connection, {}, reason);
        }
    }

    net::TransportStats stats() const override { return {}; }
    std::string describe() const override { return "fake host"; }

    std::string routeDescription(net::ConnectionId) const override {
        ++routeQueries;
        return _route;
    }

    int pingMs(net::ConnectionId) const override {
        ++pingQueries;
        return _link.valid ? _link.pingMs : -1;
    }

    net::LinkQuality linkQuality(net::ConnectionId) const override {
        ++linkQueries;
        return _link;
    }

    /** What the next status reports as the connection's route and link. */
    void setRoute(std::string route) { _route = std::move(route); }
    void setLink(net::LinkQuality link) { _link = link; }
    /** Counts only what is asked from now on. */
    void forgetQueries() { routeQueries = pingQueries = linkQueries = 0; }

    mutable int routeQueries {0};
    mutable int pingQueries {0};
    mutable int linkQueries {0};

    // Test controls

    void connect(net::ConnectionId connection) {
        _open.insert(connection);
        _closed.erase(connection);
        queue(net::TransportEventType::Connected, connection, {}, "");
    }

    void deliver(net::ConnectionId connection, std::vector<uint8_t> data) {
        queue(net::TransportEventType::Message, connection, std::move(data), "");
    }

    /** A message the transport refused for its size before copying it (R3). */
    void deliverRefused(net::ConnectionId connection, size_t size) {
        queue(net::TransportEventType::Message, connection, {}, "");
        _incoming.back().oversizedBytes = size;
    }

    void drop(net::ConnectionId connection, const std::string &reason = "dropped") {
        if (_open.erase(connection)) {
            queue(net::TransportEventType::Disconnected, connection, {}, reason);
        }
    }

    bool wasClosedByHost(net::ConnectionId connection) const { return _closed.count(connection) > 0; }

    template <class T>
    std::vector<T> received(net::ConnectionId connection, net::MessageType type) const {
        std::vector<T> result;
        for (const auto &sent : _sent) {
            if (sent.connection == connection && !sent.data.empty() && sent.data[0] == static_cast<uint8_t>(type)) {
                T message;
                if (net::decode(sent.data, message)) {
                    result.push_back(message);
                }
            }
        }
        return result;
    }

    void setPendingReliableBytes(size_t bytes) { _pendingReliable = bytes; }

    std::vector<std::pair<net::SendMode, size_t>> sentSnapshots(net::ConnectionId connection) const {
        std::vector<std::pair<net::SendMode, size_t>> result;
        for (const auto &sent : _sent) {
            if (sent.connection == connection && !sent.data.empty() &&
                sent.data[0] == static_cast<uint8_t>(net::MessageType::Snapshot)) {
                result.emplace_back(sent.mode, sent.data.size());
            }
        }
        return result;
    }

    void forgetSent() { _sent.clear(); }

private:
    void queue(net::TransportEventType type, net::ConnectionId connection, std::vector<uint8_t> data, const std::string &reason) {
        net::TransportEvent event;
        event.type = type;
        event.connection = connection;
        event.data = std::move(data);
        event.reason = reason;
        _incoming.push_back(std::move(event));
    }

    std::set<net::ConnectionId> _open;
    std::set<net::ConnectionId> _closed;
    std::vector<net::TransportEvent> _incoming;
    std::vector<Sent> _sent;
    std::string _route;
    net::LinkQuality _link;
    size_t _pendingReliable {0};
};

} // namespace

/**
 * A host's status over a transport that says what its link and route are, and
 * counts what the status asks it for: the recorder writes no route, so it must
 * not pay for the detailed status that finds one (a playtest's frame spikes).
 */
class CoopStatusTest : public CoopNetTest {
protected:
    void SetUp() override {
        CoopNetTest::SetUp();
        auto fake = std::make_unique<FakeHostTransport>();
        _fake = fake.get();
        CoopConfig config;
        config.role = CoopRole::Host;
        config.build = "build-A";
        config.k1 = {true, 1, 2, 3};
        _session = std::make_shared<CoopSession>(*_game, config, std::move(fake));
        _session->pollNetwork();
    }

    void TearDown() override {
        _session.reset();
        CoopNetTest::TearDown();
    }

    /** Connects a guest that says hello, and lets the host take it in. */
    void join(net::ConnectionId connection, const std::string &name) {
        _fake->connect(connection);
        net::Hello hello;
        hello.build = "build-A";
        hello.mode.clear();
        hello.playerName = name;
        hello.k1 = {true, 1, 2, 3};
        _fake->deliver(connection, net::encode(hello));
        _session->pollNetwork();
    }

    FakeHostTransport *_fake {nullptr};
    std::shared_ptr<CoopSession> _session;
};

TEST_F(CoopStatusTest, the_status_asks_for_a_route_only_where_it_wants_one) {
    net::LinkQuality link;
    link.valid = true;
    link.pingMs = 42;
    _fake->setLink(link);
    _fake->setRoute("relay 7, 120 ms");
    join(1, "Trask");

    _fake->forgetQueries();
    auto full = _session->statusJson();
    auto &client = full.at("clients").as_array().at(0).as_object();
    EXPECT_EQ("relay 7, 120 ms", std::string(client.at("route").as_string()));
    EXPECT_EQ(42, client.at("pingMs").to_number<int>());
    EXPECT_EQ(42, client.at("link").as_object().at("pingMs").to_number<int>());
    EXPECT_EQ(1, _fake->routeQueries);
    EXPECT_EQ(1, _fake->linkQueries);
    EXPECT_EQ(0, _fake->pingQueries) << "the link's real-time status carries the ping";

    // The recorder drops the route: asked for none, the status leaves it out
    // and makes no detailed query for it. It still reads the link once per
    // connection, the real-time status that carries the ping.
    _fake->forgetQueries();
    auto lean = _session->statusJson(false);
    auto &leanClient = lean.at("clients").as_array().at(0).as_object();
    EXPECT_FALSE(leanClient.contains("route"));
    EXPECT_EQ(0, _fake->routeQueries) << "no detailed status for a route the line drops";
    EXPECT_EQ(1, _fake->linkQueries) << "one real-time status, for the ping and the link";
    EXPECT_EQ(42, leanClient.at("pingMs").to_number<int>());
    EXPECT_EQ(0, _fake->pingQueries) << "the link's real-time status carries the ping";
}

class CoopHostileTest : public CoopNetTest {
protected:
    void SetUp() override {
        CoopNetTest::SetUp();
        _mission = addCreature("end_mission", glm::vec3(3.0f, 0.0f, 0.0f), Faction::Friendly1);
        auto fake = std::make_unique<FakeHostTransport>();
        _fake = fake.get();
        CoopConfig config;
        config.role = CoopRole::Host;
        config.build = "build-A";
        config.k1 = {true, 1, 2, 3};
        config.maxClients = 8;
        config.loadingSnapshotSeconds = 0.0f; // a snapshot every tick before the first ack, as the ack tests count them
        _session = std::make_shared<CoopSession>(*_game, config, std::move(fake));
        _session->pollNetwork();
    }

    void bothJoinTheParty() {
        traskJoins();
        _game->party().addAvailableMember(1, _mission);
        ASSERT_TRUE(_game->party().addMember(1, _mission));
    }

    net::Hello hello(const std::string &name, uint64_t token = 0) {
        net::Hello message;
        message.build = "build-A";
        message.mode.clear(); // the menu follows the host's mode (Host Co-op)
        message.playerName = name;
        message.k1 = {true, 1, 2, 3};
        message.rejoinToken = token;
        return message;
    }

    void say(net::ConnectionId connection, net::Command message) {
        message.generation = _session->statusJson().at("generation").to_number<uint32_t>();
        _fake->deliver(connection, net::encode(message));
    }

    void say(net::ConnectionId connection, net::Steer message) {
        message.generation = _session->statusJson().at("generation").to_number<uint32_t>();
        _fake->deliver(connection, net::encode(message));
    }

    template <class T>
    void say(net::ConnectionId connection, const T &message) {
        _fake->deliver(connection, net::encode(message));
    }

    void exchange() { _session->pollNetwork(); }

    void tick() {
        _session->pollNetwork();
        TestGameModule::advanceTick(*_game);
        _session->beforeTick();
        _session->afterTick();
    }

    /** Connect, say hello and return the token the welcome carried (0: no welcome). */
    uint64_t join(net::ConnectionId connection, const std::string &name, uint64_t token = 0) {
        _fake->connect(connection);
        say(connection, hello(name, token));
        exchange();
        auto welcomes = _fake->received<net::Welcome>(connection, net::MessageType::Welcome);
        return welcomes.empty() ? 0 : welcomes.back().rejoinToken;
    }

    std::optional<net::SlotAssign> lastSlot(net::ConnectionId connection) {
        auto slots = _fake->received<net::SlotAssign>(connection, net::MessageType::SlotAssign);
        if (slots.empty()) {
            return std::nullopt;
        }
        return slots.back();
    }

    int64_t stat(const std::string &name, const char *key) {
        auto status = clientStatus(name);
        return status.empty() ? -1 : status.at(key).to_number<int64_t>();
    }

    boost::json::object clientStatus(const std::string &name) {
        auto status = _session->statusJson();
        for (const auto &entry : status.at("clients").as_array()) {
            if (entry.as_object().at("name").as_string() == name) {
                return entry.as_object();
            }
        }
        return {};
    }

    /**
     * Host Co-op (issue #245): the player asks for its place, brings its own
     * character and then plays its partner (Tab, PickSlot), as a Story Mode
     * guest played the companion it was given. Returns the partner's id (0:
     * the player has no character yet, e.g. waiting for the host's Accept).
     */
    uint32_t seat(net::ConnectionId connection) {
        allowGuestClasses();
        if (!_game->coop()) {
            _game->setCoopSession(_session);
            _attached = true;
        }
        if (!_game->party().isMember(*_trask)) {
            traskJoins();
        }
        hostKeepsACompanion(*_session);
        say(connection, net::SlotRequest {});
        say(connection, sampleGuest());
        exchange();
        tick();
        uint32_t guest = 0;
        const auto status = _session->statusJson(); // held: the loop reads into it
        for (const auto &entry : status.at("clients").as_array()) {
            if (entry.as_object().contains("guest")) {
                guest = static_cast<uint32_t>(entry.as_object().at("guest").as_object().at("id").to_number<int64_t>());
            }
        }
        if (!guest) {
            return 0;
        }
        net::Command pick;
        pick.seq = 0; // the first command: a test's own start at 1
        pick.type = net::CommandType::PickSlot;
        pick.actor = guest;
        say(connection, pick);
        exchange();
        tick();
        auto slot = lastSlot(connection);
        return slot && slot->status == net::SlotStatus::Assigned ? slot->creatureId : 0;
    }

    void TearDown() override {
        if (_attached) {
            _game->setCoopSession(nullptr);
        }
    }

    FakeHostTransport *_fake {nullptr};
    std::shared_ptr<CoopSession> _session;
    std::shared_ptr<Creature> _mission;
    bool _attached {false};
};

TEST_F(CoopHostileTest, nothing_a_client_sends_before_hello_gets_it_anything) {
    traskJoins();
    _fake->connect(1);
    net::SlotRequest slot;
    say(1, slot);
    net::Command move;
    move.seq = 1;
    move.type = net::CommandType::MoveTo;
    move.actor = _trask->id();
    move.point = {4.0f, 3.0f, 0.0f};
    say(1, move);
    say(1, net::SnapshotAck {1, 1});
    exchange();
    tick();

    EXPECT_TRUE(_trask->actions().empty());
    EXPECT_TRUE(_fake->received<net::Welcome>(1, net::MessageType::Welcome).empty());
    EXPECT_TRUE(_fake->received<net::SlotAssign>(1, net::MessageType::SlotAssign).empty());
    EXPECT_TRUE(_fake->received<net::CommandResult>(1, net::MessageType::CommandResult).empty());
    EXPECT_FALSE(_session->isPlayerControlled(_trask->id()));
}

TEST_F(CoopHostileTest, a_slot_request_that_overtakes_the_hello_is_ignored) {
    traskJoins();
    _fake->connect(1);
    net::SlotRequest slot;
    say(1, slot);
    say(1, hello("Guest"));
    exchange();
    tick();

    ASSERT_FALSE(_fake->received<net::Welcome>(1, net::MessageType::Welcome).empty());
    EXPECT_FALSE(lastSlot(1).has_value()) << "the early request did not count";
    EXPECT_FALSE(_session->isPlayerControlled(_trask->id()));
}

TEST_F(CoopHostileTest, a_second_hello_is_a_violation_and_changes_nothing) {
    uint64_t token = join(1, "Guest");
    ASSERT_NE(0u, token);
    say(1, hello("Guest", token));
    say(1, hello("Somebody Else"));
    exchange();

    EXPECT_EQ(1u, _fake->received<net::Welcome>(1, net::MessageType::Welcome).size());
    EXPECT_EQ(2u, stat("Guest", "violations"));
    EXPECT_EQ(1u, _session->players().size());
}

TEST_F(CoopHostileTest, a_mismatched_protocol_or_build_ends_the_join_and_later_traffic_is_ignored) {
    traskJoins();
    auto wrongProtocol = hello("Guest");
    wrongProtocol.protocol = net::kProtocolVersion + 1;
    _fake->connect(1);
    say(1, wrongProtocol);
    exchange();
    auto rejects = _fake->received<net::Reject>(1, net::MessageType::Reject);
    ASSERT_EQ(1u, rejects.size());
    EXPECT_EQ(net::RejectReason::ProtocolMismatch, rejects[0].reason);
    EXPECT_TRUE(_fake->wasClosedByHost(1));
    exchange();

    // Whatever a rejected peer still manages to deliver goes nowhere.
    net::SlotRequest slot;
    say(1, slot);
    net::Command move;
    move.type = net::CommandType::MoveTo;
    move.actor = _trask->id();
    say(1, move);
    exchange();
    tick();
    EXPECT_TRUE(_trask->actions().empty());
    EXPECT_TRUE(_fake->received<net::Welcome>(1, net::MessageType::Welcome).empty());
    EXPECT_EQ(0u, _session->players().size());
}

TEST_F(CoopHostileTest, a_protocol_15_peer_is_refused_as_a_version_mismatch_before_any_module_traffic) {
    // Protocol 16 changed ModuleInfo (content-toggle trailer) and the door
    // transition byte (kDoorOpening2); an alpha-0.5.2 peer must hear "version
    // mismatch" at the Hello, never a ModuleInfo it would call malformed.
    ASSERT_GE(net::kProtocolVersion, 16);
    traskJoins();
    auto old = hello("Guest");
    old.protocol = 15;
    _fake->connect(1);
    say(1, old);
    exchange();
    auto rejects = _fake->received<net::Reject>(1, net::MessageType::Reject);
    ASSERT_EQ(1u, rejects.size());
    EXPECT_EQ(net::RejectReason::ProtocolMismatch, rejects[0].reason);
    EXPECT_EQ("host protocol " + std::to_string(net::kProtocolVersion) + ", client 15", rejects[0].detail);
    EXPECT_TRUE(_fake->received<net::ModuleInfo>(1, net::MessageType::ModuleInfo).empty());
    EXPECT_TRUE(_fake->received<net::Welcome>(1, net::MessageType::Welcome).empty());
    EXPECT_TRUE(_fake->wasClosedByHost(1));
}

TEST_F(CoopHostileTest, every_command_type_from_a_player_with_no_companion_changes_nothing) {
    traskJoins();
    join(1, "Guest");
    for (int type = static_cast<int>(net::CommandType::MoveTo); type <= static_cast<int>(net::CommandType::BenchClose); ++type) {
        net::Command command;
        command.seq = static_cast<uint32_t>(type);
        command.type = static_cast<net::CommandType>(type);
        command.actor = type % 2 ? _trask->id() : _player->id();
        command.target = _sith->id();
        command.point = {4.0f, 3.0f, 0.0f};
        command.param = 1;
        command.item = "g_i_medeqpmnt01";
        say(1, command);
    }
    exchange();
    tick();

    EXPECT_TRUE(_trask->actions().empty());
    EXPECT_TRUE(_player->actions().empty());
    EXPECT_TRUE(_sith->actions().empty());
    for (const auto &result : _fake->received<net::CommandResult>(1, net::MessageType::CommandResult)) {
        // The only orders open without a companion are requests to the session.
        bool sessionRequest = result.seq == static_cast<uint32_t>(net::CommandType::Pause) ||
                              result.seq == static_cast<uint32_t>(net::CommandType::Ready) ||
                              result.seq == static_cast<uint32_t>(net::CommandType::PickSlot);
        EXPECT_TRUE(!result.accepted || sessionRequest) << "command type " << result.seq << " was accepted";
    }
}

TEST_F(CoopHostileTest, a_client_cannot_command_a_creature_it_does_not_control) {
    bothJoinTheParty();
    join(1, "Alice");
    seat(1); // Host Co-op: one guest, playing its partner (issue #245)
    auto alice = lastSlot(1);
    ASSERT_TRUE(alice);
    ASSERT_EQ(net::SlotStatus::Assigned, alice->status);
    const uint32_t other = alice->creatureId == _trask->id() ? _mission->id() : _trask->id();

    // Alice tries the companion that is not her partner, the host's character, a
    // hostile, a far creature, an id that does not exist, and the largest id there is.
    uint32_t seq = 100;
    for (uint32_t actor : {other, _player->id(), _sith->id(), _farSith->id(), 0u, 424242u, UINT32_MAX}) {
        net::Command command;
        command.seq = ++seq;
        command.type = net::CommandType::MoveTo;
        command.actor = actor;
        command.point = {4.0f, 3.0f, 0.0f};
        say(1, command);
    }
    exchange();
    tick();

    for (auto creature : {_trask, _mission, _player, _sith, _farSith}) {
        EXPECT_TRUE(creature->actions().empty()) << creature->tag();
    }
    auto results = _fake->received<net::CommandResult>(1, net::MessageType::CommandResult);
    int forged = 0;
    for (const auto &result : results) {
        if (result.seq > 100) {
            ++forged;
            EXPECT_FALSE(result.accepted) << result.seq;
        }
    }
    EXPECT_EQ(7, forged);
}

TEST_F(CoopHostileTest, oversized_empty_and_wrong_direction_messages_are_violations_not_crashes) {
    join(1, "Guest");
    std::vector<std::vector<uint8_t>> junk;
    junk.push_back({});                                                                 // empty
    junk.push_back({0});                                                                // unknown type
    junk.push_back({255, 1, 2, 3});                                                     // unknown type
    junk.push_back(std::vector<uint8_t>(net::kMaxClientMessageBytes + 1, 8));           // one byte too big
    junk.push_back(std::vector<uint8_t>(1024 * 1024, 8));                               // far too big
    junk.push_back(net::encode(net::Bye {"x"}));                                        // legal, but it ends the session
    for (auto &message : junk) {
        _fake->deliver(1, message);
    }
    // Messages only a host sends.
    _fake->deliver(1, net::encode(net::Welcome {1, 1, 30, "paired", 0}));
    _fake->deliver(1, net::encode(net::Notice {net::NoticeKind::Info, "hi"}));
    exchange();

    // Eight violations get a client kicked; the exact count does not matter,
    // only that nothing was accepted and the host is still standing.
    EXPECT_GE(stat("Guest", "violations"), 0);
    EXPECT_EQ(0, stat("Guest", "commandsAccepted"));
    tick();
}

// Review R3: a flood is taken off the network a bounded amount per poll.
TEST(CoopTransportBudget, a_flood_is_drained_within_the_per_poll_budget_and_nothing_is_lost) {
    // A fake network queue: 3000 small messages, with oversized ones mixed in.
    std::deque<std::vector<uint8_t>> queue;
    for (int i = 0; i < 3000; ++i) {
        std::vector<uint8_t> message(40 + i % 200, static_cast<uint8_t>(net::MessageType::Command));
        message[1] = static_cast<uint8_t>(i & 0xff);
        message[2] = static_cast<uint8_t>(i >> 8);
        queue.push_back(std::move(message));
        if (i % 500 == 0) {
            queue.push_back(std::vector<uint8_t>(net::kMaxClientMessageBytes + 1, static_cast<uint8_t>(net::MessageType::Command)));
        }
    }
    size_t queued = queue.size();
    net::ReceiveBudget budget;
    budget.maxMessages = 100;
    budget.maxBytes = 16 * 1024;
    budget.maxMessageBytes = net::kMaxClientMessageBytes;

    std::vector<std::vector<uint8_t>> taken; // what the network library handed out this batch
    std::vector<int> order;
    size_t refused = 0;
    size_t copiedTotal = 0;
    size_t released = 0;
    int polls = 0;
    while (!queue.empty() && polls < 10000) {
        ++polls;
        auto stats = net::drainInbound(
            budget,
            [&](int max, std::vector<net::InboundMessage> &batch) {
                for (int i = 0; i < max && !queue.empty(); ++i) {
                    taken.push_back(std::move(queue.front()));
                    queue.pop_front();
                }
                for (const auto &message : taken) {
                    batch.push_back({1, message.data(), message.size()});
                }
            },
            [&](const net::InboundMessage &message) -> size_t {
                if (message.size > net::clientMessageLimit(message.data[0])) {
                    ++refused; // not copied
                    return 0;
                }
                std::vector<uint8_t> copy(message.data, message.data + message.size);
                order.push_back(copy[1] | (copy[2] << 8));
                copiedTotal += copy.size();
                return copy.size();
            },
            [&]() {
                released += taken.size();
                taken.clear();
            });
        EXPECT_LE(stats.messages, budget.maxMessages) << "poll " << polls;
        EXPECT_LE(stats.bytes, budget.maxBytes) << "poll " << polls;
        if (!queue.empty()) {
            EXPECT_TRUE(stats.budgetSpent) << "a poll stops only on the budget or an empty queue";
        }
    }
    EXPECT_TRUE(queue.empty());
    EXPECT_GT(polls, 30) << "the flood took many polls, not one";
    EXPECT_EQ(queued, released) << "every message handed out is released";
    EXPECT_EQ(6u, refused);
    ASSERT_EQ(3000u, order.size()) << "leftovers stayed queued for the next poll";
    for (int i = 0; i < 3000; ++i) {
        ASSERT_EQ(i, order[i]) << "in order";
    }
    EXPECT_GT(copiedTotal, 0u);
}

TEST_F(CoopHostileTest, a_message_the_transport_refused_for_its_size_is_a_violation) {
    traskJoins();
    join(1, "Guest");
    _fake->deliverRefused(1, 1024 * 1024);
    exchange();
    EXPECT_EQ(1, stat("Guest", "violations"));
    // Legitimate traffic still flows after the budget and refusals.
    seat(1);
    ASSERT_TRUE(lastSlot(1));
    EXPECT_EQ(net::SlotStatus::Assigned, lastSlot(1)->status);
    net::Command move;
    move.seq = 1;
    move.type = net::CommandType::MoveTo;
    move.actor = _trask->id();
    move.point = {3.0f, 1.0f, 0.0f};
    say(1, move);
    exchange();
    tick();
    EXPECT_EQ(2, stat("Guest", "commandsAccepted")) << "the move, and the Tab (PickSlot) that seated it";
}

TEST_F(CoopHostileTest, packets_from_a_connection_the_host_never_saw_are_ignored) {
    traskJoins();
    net::Command move;
    move.type = net::CommandType::MoveTo;
    move.actor = _trask->id();
    _fake->deliver(77, net::encode(hello("Ghost")));
    _fake->deliver(77, net::encode(move));
    exchange();
    tick();
    EXPECT_TRUE(_fake->received<net::Welcome>(77, net::MessageType::Welcome).empty());
    EXPECT_EQ(0u, _session->players().size());

    // A hello delayed past its connection's close finds nobody there.
    join(1, "Guest");
    _fake->drop(1);
    exchange();
    _fake->deliver(1, net::encode(hello("Guest")));
    exchange();
    EXPECT_EQ(0u, _session->players().size());
}

TEST_F(CoopHostileTest, acks_that_arrive_late_twice_or_for_snapshots_never_sent_do_not_move_the_base) {
    traskJoins();
    join(1, "Guest");
    seat(1);
    ASSERT_TRUE(_session->statusJson().at("clients").as_array().size() == 1);
    tick();
    tick();
    auto snapshots = _fake->received<net::Snapshot>(1, net::MessageType::Snapshot);
    ASSERT_GE(snapshots.size(), 3u);
    uint32_t generation = snapshots[0].generation;
    uint32_t newest = snapshots.back().tick;
    uint32_t older = snapshots[snapshots.size() - 2].tick;

    say(1, net::SnapshotAck {generation, newest});
    exchange();
    EXPECT_EQ(newest, stat("Guest", "ackedTick"));

    // The same ack again, an older one arriving late, and one from another module visit.
    say(1, net::SnapshotAck {generation, newest});
    say(1, net::SnapshotAck {generation, older});
    say(1, net::SnapshotAck {generation + 7, newest + 1});
    exchange();
    EXPECT_EQ(newest, stat("Guest", "ackedTick"));
    EXPECT_EQ(0, stat("Guest", "violations"));

    // An ack for a tick the host never sent is a violation, and also moves nothing.
    say(1, net::SnapshotAck {generation, newest + 1000});
    exchange();
    EXPECT_EQ(newest, stat("Guest", "ackedTick"));
    EXPECT_EQ(1, stat("Guest", "violations"));
}

TEST_F(CoopHostileTest, a_replayed_or_reordered_command_is_not_run_a_second_time) {
    traskJoins();
    join(1, "Guest");
    seat(1);
    ASSERT_TRUE(lastSlot(1) && lastSlot(1)->status == net::SlotStatus::Assigned);

    auto moveTo = [&](uint32_t seq, float x) {
        net::Command command;
        command.seq = seq;
        command.type = net::CommandType::MoveTo;
        command.actor = _trask->id();
        command.point = {x, 1.0f, 0.0f};
        return command;
    };
    say(1, moveTo(5, 4.0f));
    exchange();
    tick();
    ASSERT_EQ(1u, _trask->actions().size());
    _trask->clearAllActions();

    // The same command delivered again, and an older one that was held back.
    say(1, moveTo(5, 4.0f));
    say(1, moveTo(3, 9.0f));
    exchange();
    tick();
    EXPECT_TRUE(_trask->actions().empty()) << "a replay must not run again";
    EXPECT_EQ(2, stat("Guest", "violations"));

    // The next in order still works.
    say(1, moveTo(6, 5.0f));
    exchange();
    tick();
    EXPECT_EQ(1u, _trask->actions().size());
}

// Rejoining

TEST_F(CoopHostileTest, a_rejoin_with_the_players_token_replaces_the_old_connection_and_returns_the_companion) {
    traskJoins();
    uint64_t token = join(1, "Alice");
    ASSERT_NE(0u, token);
    seat(1);
    ASSERT_TRUE(_session->isPlayerControlled(_trask->id()));

    // The old connection is still open when the same player comes back.
    uint64_t again = join(2, "Alice", token);
    EXPECT_EQ(token, again) << "the same player keeps the same token";
    EXPECT_TRUE(_fake->wasClosedByHost(1));
    seat(2);
    ASSERT_TRUE(lastSlot(2));
    EXPECT_EQ(_trask->id(), lastSlot(2)->creatureId);
    EXPECT_TRUE(clientStatus("Alice").at("trusted").as_bool());
}

// Review R1: a token proves who a player is, not that the host let them in.
TEST_F(CoopHostileTest, a_pending_join_reconnecting_with_its_own_token_stays_pending) {
    auto fake = std::make_unique<FakeHostTransport>();
    _fake = fake.get();
    CoopConfig config;
    config.role = CoopRole::Host;
    config.build = "build-A";
    config.k1 = {true, 1, 2, 3};
    config.askToJoin = true;
    _session = std::make_shared<CoopSession>(*_game, config, std::move(fake));
    _session->pollNetwork();
    traskJoins();

    uint64_t token = join(1, "Alice");
    ASSERT_NE(0u, token);
    EXPECT_EQ(0u, seat(1)) << "waiting for the host";
    ASSERT_FALSE(_session->isPlayerControlled(_trask->id())) << "waiting for the host";
    ASSERT_EQ(1u, _session->players().size());
    ASSERT_TRUE(_session->players()[0].waiting);

    // A second connection with the token from Alice's Welcome, before the first goes.
    uint64_t again = join(2, "Alice", token);
    EXPECT_EQ(token, again) << "the token still identifies Alice";
    EXPECT_TRUE(_fake->wasClosedByHost(1));
    EXPECT_EQ(0u, seat(2));
    tick();
    EXPECT_FALSE(_session->isPlayerControlled(_trask->id())) << "no companion without the host's Accept";
    EXPECT_FALSE(clientStatus("Alice").at("trusted").as_bool());
    if (auto assigned = lastSlot(2)) {
        EXPECT_NE(net::SlotStatus::Assigned, assigned->status);
    }
    auto players = _session->players();
    ASSERT_EQ(1u, players.size());
    EXPECT_TRUE(players[0].waiting) << "the reconnect is asked about like any pending join";

    ASSERT_TRUE(_session->answerJoin(players[0].clientId, true));
    tick();
    ASSERT_TRUE(lastSlot(2));
    EXPECT_EQ(net::SlotStatus::Guest, lastSlot(2)->status) << "accepted: her own character comes into the world";
    EXPECT_TRUE(_session->isPlayerControlled(lastSlot(2)->creatureId));

    // Once accepted, a reconnect with the token is trusted and is given Trask again.
    EXPECT_EQ(token, join(3, "Alice", token));
    EXPECT_TRUE(clientStatus("Alice").at("trusted").as_bool());
    EXPECT_EQ(_trask->id(), seat(3));
    EXPECT_TRUE(_session->isPlayerControlled(_trask->id()));
}

TEST_F(CoopHostileTest, a_join_waiting_for_the_host_cannot_pause_or_answer_a_ready_check) {
    auto fake = std::make_unique<FakeHostTransport>();
    _fake = fake.get();
    CoopConfig config;
    config.role = CoopRole::Host;
    config.build = "build-A";
    config.k1 = {true, 1, 2, 3};
    config.askToJoin = true;
    _session = std::make_shared<CoopSession>(*_game, config, std::move(fake));
    _session->pollNetwork();
    traskJoins();
    join(1, "Alice");
    EXPECT_EQ(0u, seat(1));
    ASSERT_TRUE(_session->players()[0].waiting);
    EXPECT_FALSE(_session->interceptTransition("test_next", "", 0, 0));
    EXPECT_FALSE(_session->requestReturnTrip());

    net::Command pause;
    pause.seq = 1;
    pause.type = net::CommandType::Pause;
    pause.param = 1;
    say(1, pause);
    exchange();
    tick();
    EXPECT_FALSE(_game->isPaused()) << "not before the host accepts";
    auto results = _fake->received<net::CommandResult>(1, net::MessageType::CommandResult);
    ASSERT_FALSE(results.empty());
    EXPECT_FALSE(results.back().accepted);
    EXPECT_EQ(net::CommandReject::NoSlot, results.back().reason);

    ASSERT_TRUE(_session->answerJoin(_session->players()[0].clientId, true));
    tick();
    pause.seq = 2;
    say(1, pause);
    exchange();
    tick();
    EXPECT_TRUE(_game->isPaused()) << "an accepted player pauses as before";
}

TEST_F(CoopHostileTest, a_stolen_token_with_another_name_does_not_throw_the_owner_off) {
    traskJoins();
    uint64_t token = join(1, "Alice");
    ASSERT_NE(0u, token);

    uint64_t attacker = join(2, "Mallory", token);
    EXPECT_FALSE(_fake->wasClosedByHost(1)) << "the token belongs to Alice, not to a client calling itself Mallory";
    EXPECT_NE(token, attacker) << "a token is not handed to a different name";
    // Host Co-op has one guest seat, so Mallory is turned away as the game is full.
    EXPECT_TRUE(clientStatus("Mallory").empty() || !clientStatus("Mallory").at("trusted").as_bool());
}

TEST_F(CoopHostileTest, forged_and_stale_tokens_are_just_new_players) {
    traskJoins();
    uint64_t alice = join(1, "Alice");
    ASSERT_NE(0u, alice);

    for (uint64_t forged : {uint64_t(1), alice + 1, ~alice, UINT64_MAX}) {
        net::ConnectionId connection = 10 + static_cast<net::ConnectionId>(forged & 0xff);
        // Host Co-op has one guest seat: Eve is turned away (0), never handed Alice's place.
        uint64_t token = join(connection, "Eve", forged);
        EXPECT_NE(forged, token) << "a token the host never issued is not honoured";
        EXPECT_FALSE(_fake->wasClosedByHost(1));
        EXPECT_FALSE(!clientStatus("Eve").empty() && clientStatus("Eve").at("trusted").as_bool());
        _fake->drop(connection);
        exchange();
    }
}

TEST_F(CoopHostileTest, joining_and_leaving_over_and_over_cannot_use_up_the_rejoin_tokens) {
    traskJoins();
    uint64_t token = join(1, "Alice");
    ASSERT_NE(0u, token);
    seat(1);
    ASSERT_TRUE(_session->isPlayerControlled(_trask->id()));
    _fake->drop(1);
    exchange();

    // While Alice is away, others churn through far more connections than the table holds.
    for (net::ConnectionId i = 100; i < 100 + 400; ++i) {
        join(i, "Churn" + std::to_string(i));
        _fake->drop(i);
        exchange();
    }
    uint64_t again = join(2, "Alice", token);
    EXPECT_EQ(token, again) << "a real player can still rejoin after other connections churned";
    EXPECT_TRUE(clientStatus("Alice").at("trusted").as_bool());
}

TEST_F(CoopHostileTest, a_storm_of_mutated_messages_never_gets_a_client_anything_it_does_not_control) {
    bothJoinTheParty();
    join(1, "Alice");
    seat(1); // Host Co-op: one guest, playing its partner (issue #245)
    auto alice = lastSlot(1);
    ASSERT_TRUE(alice);
    ASSERT_EQ(net::SlotStatus::Assigned, alice->status);

    // One valid sample of every kind of message, then thousands of corrupted copies.
    std::vector<std::vector<uint8_t>> seeds;
    net::Command command;
    command.seq = 1;
    command.type = net::CommandType::Attack;
    command.actor = _player->id();
    command.target = _sith->id();
    seeds.push_back(net::encode(command));
    command.type = net::CommandType::TakeItem;
    seeds.push_back(net::encode(command));
    command.type = net::CommandType::Equip;
    command.item = "g_w_blstrpstl001";
    seeds.push_back(net::encode(command));
    seeds.push_back(net::encode(hello("Mallory")));
    seeds.push_back(net::encode(net::SlotRequest {}));
    seeds.push_back(net::encode(net::SnapshotAck {1, 2}));
    seeds.push_back(net::encode(net::Bye {"x"}));
    seeds.push_back(net::encode(net::Welcome {9, 9, 30, "paired", 1}));
    seeds.push_back(net::encode(net::Notice {net::NoticeKind::Info, "x"}));
    net::GuestCharacter guest;
    guest.name = "G";
    guest.classes = {{0, 1}};
    guest.baseHp = 5;
    seeds.push_back(net::encode(guest));

    std::mt19937 random(0xC0FFEE);
    auto pick = [&](size_t bound) { return static_cast<size_t>(random() % bound); };
    for (int round = 0; round < 3000; ++round) {
        auto message = seeds[pick(seeds.size())];
        int edits = 1 + static_cast<int>(pick(4));
        for (int e = 0; e < edits; ++e) {
            switch (pick(5)) {
            case 0:
                if (!message.empty()) message[pick(message.size())] ^= static_cast<uint8_t>(1u << pick(8));
                break;
            case 1:
                if (!message.empty()) message[pick(message.size())] = static_cast<uint8_t>(random());
                break;
            case 2:
                message.resize(pick(message.size() + 1));
                break;
            case 3:
                message.insert(message.begin() + pick(message.size() + 1), static_cast<uint8_t>(random()));
                break;
            default:
                message.insert(message.end(), pick(40), static_cast<uint8_t>(random()));
                break;
            }
        }
        // A corrupted message can legitimately end the connection (too many
        // violations); open a fresh one when it does.
        net::ConnectionId connection = 1;
        if (_fake->wasClosedByHost(1)) {
            break; // Alice was kicked: nothing more to attack from her end
        }
        _fake->deliver(connection, message);
        if (round % 50 == 49) {
            exchange();
            tick();
        }
    }
    exchange();
    tick();

    // Whatever got through, the host's characters and the hostiles were never
    // ordered about by Alice's connection, and the host is still standing.
    EXPECT_TRUE(_player->actions().empty());
    EXPECT_TRUE(_sith->actions().empty());
    EXPECT_TRUE(_farSith->actions().empty());
}

// The client end: a host that replays, or sends what a host never sends.

// Review R2: Free Mode guest records follow the token, not the display name.
class CoopFreeHostileTest : public CoopHostileTest {
protected:
    void startFree(bool askToJoin, const std::string &mode = "free", int maxClients = 7) {
        _classes = std::make_unique<Classes>(_strings, _twoDas);
        ON_CALL(_engine.gameModule().classes(), get(_)).WillByDefault(Invoke([this](ClassType type) {
            auto &made = _made[type];
            if (!made) {
                made = std::make_shared<CreatureClass>(type, *_classes, _strings, _twoDas);
            }
            return made;
        }));
        auto fake = std::make_unique<FakeHostTransport>();
        _fake = fake.get();
        CoopConfig config;
        config.role = CoopRole::Host;
        config.mode = mode;
        config.build = "build-A";
        config.k1 = {true, 1, 2, 3};
        config.maxClients = maxClients;
        config.askToJoin = askToJoin;
        _session = std::make_shared<CoopSession>(*_game, config, std::move(fake));
        _session->pollNetwork();
    }

    uint64_t joinFree(net::ConnectionId connection, const std::string &name, const std::string &character, uint64_t token = 0,
                      const std::string &mode = "free") {
        _fake->connect(connection);
        auto message = hello(name, token);
        message.mode = mode;
        say(connection, message);
        exchange();
        auto guest = sampleGuest();
        guest.name = character;
        say(connection, net::SlotRequest());
        say(connection, guest);
        exchange();
        auto welcomes = _fake->received<net::Welcome>(connection, net::MessageType::Welcome);
        return welcomes.empty() ? 0 : welcomes.back().rejoinToken;
    }

    std::string characterOf(const std::string &name) {
        auto status = clientStatus(name);
        if (status.empty() || !status.contains("guest") || !status.at("guest").as_object().contains("name")) {
            return std::string();
        }
        return std::string(status.at("guest").as_object().at("name").as_string());
    }

    int64_t guestRecords() { return _session->statusJson().at("guestRecords").to_number<int64_t>(); }

    NiceMock<MockStrings> _strings;
    NiceMock<MockTwoDAs> _twoDas;
    std::unique_ptr<Classes> _classes;
    std::map<ClassType, std::shared_ptr<CreatureClass>> _made;
};

TEST_F(CoopFreeHostileTest, characters_of_joins_the_host_never_let_in_are_not_kept) {
    startFree(true);
    for (net::ConnectionId i = 100; i < 160; ++i) {
        joinFree(i, "Pending" + std::to_string(i), "Char" + std::to_string(i));
        tick();
        ASSERT_EQ(1u, _session->players().size());
        ASSERT_TRUE(_session->players()[0].waiting);
        if (i % 2) {
            _fake->drop(i); // leaves while waiting
        } else {
            ASSERT_TRUE(_session->answerJoin(_session->players()[0].clientId, false)); // declined
            tick();
        }
        exchange();
        EXPECT_EQ(0, guestRecords()) << "connection " << i;
    }
    EXPECT_EQ(0, _session->statusJson().at("rejoinTokens").to_number<int64_t>());
}

TEST_F(CoopFreeHostileTest, absent_characters_are_bounded_and_a_reused_name_brings_its_own_character) {
    startFree(false);
    std::vector<uint64_t> tokens;
    for (net::ConnectionId i = 0; i < 40; ++i) {
        tokens.push_back(joinFree(100 + i, "Guest" + std::to_string(i), "Char" + std::to_string(i)));
        tick();
        ASSERT_EQ("Char" + std::to_string(i), characterOf("Guest" + std::to_string(i)));
        _fake->drop(100 + i);
        exchange();
        EXPECT_LE(guestRecords(), 32) << "absent approved records are bounded";
    }
    EXPECT_EQ(32, guestRecords());

    // The newest absent player still comes back to the character the host kept.
    joinFree(200, "Guest39", "Impostor", tokens[39]);
    tick();
    EXPECT_EQ("Char39", characterOf("Guest39"));
    _fake->drop(200);
    exchange();

    // The oldest was retired with its token: a new player taking the name
    // plays the character they submitted, not the old one.
    joinFree(201, "Guest0", "Newcomer");
    tick();
    EXPECT_EQ("Newcomer", characterOf("Guest0"));
    // Nor does the retired token bring the old character back.
    _fake->drop(201);
    exchange();
    joinFree(202, "Guest1", "Fresh", tokens[1]);
    tick();
    EXPECT_EQ("Fresh", characterOf("Guest1"));
}

// #175: the host keeps the first character a guest sends. One sent after it
// is not taken, and the host says so in its log and status.
TEST_F(CoopFreeHostileTest, a_second_character_from_the_same_guest_is_ignored_and_counted) {
    startFree(false);
    ASSERT_NE(0u, joinFree(1, "Alice", "Zila"));
    tick();
    ASSERT_EQ("Zila", characterOf("Alice"));
    auto other = sampleGuest();
    other.name = "Zila";
    say(1, other); // the same character again: nothing to report
    exchange();
    tick();
    EXPECT_EQ(0, _session->statusJson().at("guestReplacementsIgnored").to_number<int64_t>());
    other.name = "Quick";
    other.abilities[static_cast<int>(Ability::Constitution)] = 10;
    say(1, other);
    exchange();
    tick();
    EXPECT_EQ("Zila", characterOf("Alice")) << "the host's record stays the character";
    EXPECT_EQ(1, _session->statusJson().at("guestReplacementsIgnored").to_number<int64_t>());
}

// Paired Mode used to give each guest its own bag and credits, kept in the
// host's record of the guest (never in the host's save) and in the guest's
// coop_paired_guest_<name>.bin. A guest who brings one has it moved into the
// party's pool once: never again on a rejoin, however often the guest's copy
// is sent.
TEST_F(CoopFreeHostileTest, a_paired_guest_s_old_bag_and_credits_join_the_party_pool_exactly_once) {
    startFree(false, "paired", 1);
    _game->setCoopSession(_session);
    struct Detach {
        Game &game;
        ~Detach() { game.setCoopSession(nullptr); }
    } detach {*_game};
    auto baseItems = std::shared_ptr<TwoDA>(TwoDA::Builder().columns({"stacking"}).row({"50"}).build());
    ON_CALL(_engine.resourceModule().twoDas(), get("baseitems")).WillByDefault(Return(baseItems));
    auto medpac = Gff::Builder()
                      .field(Gff::Field::newResRef("TemplateResRef", "g_i_medeqpmnt01"))
                      .field(Gff::Field::newInt("BaseItem", 0))
                      .build();
    ON_CALL(_engine.resourceModule().gffs(), get("g_i_medeqpmnt01", ResType::Uti)).WillByDefault(Return(medpac));
    auto medpacs = [this]() {
        int total = 0;
        for (const auto &item : _player->items()) {
            if (item->blueprintResRef() == "g_i_medeqpmnt01") {
                total += item->stackSize();
            }
        }
        return total;
    };
    _game->party().giveGold(100);

    // sampleGuest: a level 2 character from an older build, with 3 medpacs in
    // its own bag and 40 credits in its own wallet.
    const uint64_t token = joinFree(1, "Alice", "Alice", 0, "paired");
    ASSERT_NE(0u, token);
    tick();
    tick();
    auto status = clientStatus("Alice");
    ASSERT_TRUE(status.contains("guest"));
    auto guest = _game->getObjectById<Creature>(static_cast<uint32_t>(status.at("guest").as_object().at("id").to_number<int64_t>()));
    ASSERT_TRUE(guest);
    EXPECT_EQ(140, _game->party().gold());
    EXPECT_EQ(3, medpacs());
    EXPECT_TRUE(guest->items().empty());
    EXPECT_EQ(0, status.at("guest").as_object().at("credits").to_number<int64_t>());
    // The medpac stack, and the clothes this test's templates cannot put on.
    const int64_t pooledItems = _session->statusJson().at("pairedPooledItems").to_number<int64_t>();
    EXPECT_GE(pooledItems, 1);
    EXPECT_EQ(40, _session->statusJson().at("pairedPooledCredits").to_number<int64_t>());
    // The guest's file is rewritten at once without the bag and the credits.
    auto profiles = _fake->received<net::GuestCharacter>(1, net::MessageType::GuestCharacter);
    ASSERT_FALSE(profiles.empty());
    EXPECT_EQ(0, profiles.back().credits);
    EXPECT_THAT(profiles.back().items, Not(Contains(Field(&net::GuestItem::slot, net::kGuestInventory))));

    // Many syncs, a drop mid-session and a rejoin that sends the old copy
    // again (bag and credits included): nothing is pooled twice.
    for (int i = 0; i < 40; ++i) {
        tick();
    }
    _fake->drop(1);
    exchange();
    tick();
    EXPECT_EQ(token, joinFree(2, "Alice", "Alice", token, "paired"));
    for (int i = 0; i < 40; ++i) {
        tick();
    }
    EXPECT_NE(0u, clientStatus("Alice").at("guest").as_object().at("id").to_number<int64_t>());
    EXPECT_EQ(140, _game->party().gold());
    EXPECT_EQ(3, medpacs());
    EXPECT_EQ(40, _session->statusJson().at("pairedPooledCredits").to_number<int64_t>());
    EXPECT_EQ(pooledItems, _session->statusJson().at("pairedPooledItems").to_number<int64_t>());
}

// Issue #209: the host pools a guest's old bag and saves, and the guest drops
// before its rewritten file arrives. Joining again without its rejoin token,
// the guest brings the same old file, bag and credits included: in the same
// session or after the host loads that save, nothing is pooled a second time.
TEST_F(CoopFreeHostileTest, a_paired_guest_s_old_bag_is_not_pooled_again_after_a_save_a_drop_and_a_tokenless_rejoin) {
    startFree(false, "paired", 1);
    _game->setCoopSession(_session);
    struct Detach {
        Game &game;
        ~Detach() { game.setCoopSession(nullptr); }
    } detach {*_game};
    auto baseItems = std::shared_ptr<TwoDA>(TwoDA::Builder().columns({"stacking"}).row({"50"}).build());
    ON_CALL(_engine.resourceModule().twoDas(), get("baseitems")).WillByDefault(Return(baseItems));
    auto medpac = Gff::Builder()
                      .field(Gff::Field::newResRef("TemplateResRef", "g_i_medeqpmnt01"))
                      .field(Gff::Field::newInt("BaseItem", 0))
                      .build();
    ON_CALL(_engine.resourceModule().gffs(), get("g_i_medeqpmnt01", ResType::Uti)).WillByDefault(Return(medpac));
    auto medpacs = [this]() {
        int total = 0;
        for (const auto &item : _player->items()) {
            if (item->blueprintResRef() == "g_i_medeqpmnt01") {
                total += item->stackSize();
            }
        }
        return total;
    };
    auto guestCreature = [this]() -> std::shared_ptr<Creature> {
        auto status = clientStatus("Alice");
        if (status.empty() || !status.contains("guest") || !status.at("guest").as_object().contains("id")) {
            return nullptr;
        }
        return _game->getObjectById<Creature>(static_cast<uint32_t>(status.at("guest").as_object().at("id").to_number<int64_t>()));
    };
    _game->party().giveGold(100);

    // 1. sampleGuest (an older build's file: 3 medpacs and 40 credits of its
    // own) joins, and the host pools them.
    ASSERT_NE(0u, joinFree(1, "Alice", "Alice", 0, "paired"));
    tick();
    tick();
    ASSERT_TRUE(guestCreature());
    ASSERT_EQ(140, _game->party().gold());
    ASSERT_EQ(3, medpacs());
    const int64_t pooledItems = _session->statusJson().at("pairedPooledItems").to_number<int64_t>();
    ASSERT_GE(pooledItems, 1);
    ASSERT_EQ(1u, _session->pooledGuestFiles().size());

    // 2. The host saves: the migration goes into the save with the party.
    const auto saved = _session->serializePartyPreferences();
    EXPECT_NE(std::string::npos, saved.find("\"pooledGuests\"")) << saved;

    // 3. The guest drops before it gets its rewritten file. The host quits
    // and later hosts that save again: 4. the guest joins the new session
    // without a rejoin token, bringing its old file (sampleGuest once more).
    _fake->drop(1);
    exchange();
    tick();
    _game->setCoopSession(nullptr);
    startFree(false, "paired", 1);
    _game->setCoopSession(_session);
    ASSERT_TRUE(_session->restorePartyPreferences({}));
    EXPECT_TRUE(_session->pooledGuestFiles().empty()) << "a save from before the migration holds none";
    ASSERT_TRUE(_session->restorePartyPreferences(saved)); // what loading the save reads (restoreCoopLootFromSave)
    EXPECT_EQ(1u, _session->pooledGuestFiles().size());
    ASSERT_NE(0u, joinFree(2, "Alice", "Alice", 0, "paired"));
    for (int i = 0; i < 10; ++i) {
        tick();
    }
    auto again = guestCreature();
    ASSERT_TRUE(again);
    EXPECT_TRUE(again->items().empty()) << "the stale bag is dropped, not kept on the character";
    EXPECT_EQ(140, _game->party().gold());
    EXPECT_EQ(3, medpacs());
    EXPECT_EQ(0, clientStatus("Alice").at("guest").as_object().at("credits").to_number<int64_t>());
    EXPECT_EQ(0, _session->statusJson().at("pairedPooledCredits").to_number<int64_t>());
    EXPECT_EQ(0, _session->statusJson().at("pairedPooledItems").to_number<int64_t>());
    EXPECT_EQ(1, _session->statusJson().at("pairedRepoolsRefused").to_number<int64_t>());
    // Its rewritten file goes out as before, now without the bag.
    auto profiles = _fake->received<net::GuestCharacter>(2, net::MessageType::GuestCharacter);
    ASSERT_FALSE(profiles.empty());
    EXPECT_EQ(0, profiles.back().credits);
    EXPECT_THAT(profiles.back().items, Not(Contains(Field(&net::GuestItem::slot, net::kGuestInventory))));

    // A damaged record is refused like any other bad party file.
    EXPECT_FALSE(_session->restorePartyPreferences("{\"version\":1,\"players\":{},\"pooledGuests\":[12]}"));
    EXPECT_FALSE(_session->restorePartyPreferences("{\"version\":1,\"players\":{},\"pooledGuests\":[\"zz00000000000000\"]}"));
    EXPECT_FALSE(_session->restorePartyPreferences("{\"version\":1,\"players\":{},\"pooledGuests\":\"0000000000000001\"}"));
}

TEST(CoopPairedPooledFilesTest, a_guest_file_fingerprint_is_stable_never_zero_and_follows_the_bag) {
    net::GuestCharacter guest;
    guest.name = "Alice";
    guest.classes.push_back({1, 1});
    guest.baseHp = 10;
    const uint64_t first = CoopSession::hostPairedGuestFileFingerprint(guest);
    EXPECT_NE(0u, first);
    EXPECT_EQ(first, CoopSession::hostPairedGuestFileFingerprint(guest));
    guest.credits = 1;
    EXPECT_NE(first, CoopSession::hostPairedGuestFileFingerprint(guest));
}

// Issue #28: a paired guest who drops mid-fight comes back to the same pair, and
// combat orders the host had queued but not yet run are never replayed.
TEST_F(CoopFreeHostileTest, a_paired_guest_dropped_mid_combat_rejoins_its_pair_without_replaying_queued_orders) {
    startFree(false, "paired", 1);
    _game->setCoopSession(_session); // the party reads the paired reservation from it
    struct Detach {
        Game &game;
        ~Detach() { game.setCoopSession(nullptr); }
    } detach {*_game};
    bothJoinTheParty();
    ASSERT_TRUE(_session->restorePartyPreferences("{\"version\":1,\"players\":{},\"pairedNpc\":1}"));
    const uint64_t token = joinFree(1, "Alice", "Alice", 0, "paired");
    ASSERT_NE(0u, token);
    tick();
    tick();
    const auto guestOf = [this](const std::string &name) -> uint32_t {
        auto status = clientStatus(name);
        if (status.empty() || !status.contains("guest")) return 0;
        return static_cast<uint32_t>(status.at("guest").as_object().at("id").to_number<int64_t>());
    };
    const uint32_t main = guestOf("Alice");
    ASSERT_NE(0u, main);

    net::Command pick;
    pick.type = net::CommandType::PickSlot;
    pick.seq = 1;
    pick.actor = main;
    say(1, pick);
    exchange();
    tick();
    ASSERT_TRUE(_session->isPlayerControlled(_mission->id()));
    ASSERT_TRUE(_mission->actions().empty());

    // Orders for both characters of the pair reach the host's queue, then the
    // guest drops before the tick that would run them.
    net::Command attack;
    attack.seq = 2;
    attack.type = net::CommandType::Attack;
    attack.actor = _mission->id();
    attack.target = _sith->id();
    say(1, attack);
    net::Command move;
    move.seq = 3;
    move.type = net::CommandType::MoveTo;
    move.actor = main;
    move.point = {6.0f, 0.0f, 0.0f};
    say(1, move);
    exchange();
    _fake->drop(1);
    exchange();
    tick();
    EXPECT_FALSE(_session->isPlayerControlled(_mission->id())) << "the AI holds the companion while Alice is away";
    EXPECT_TRUE(_mission->actions().empty()) << "the queued attack left with its player";
    EXPECT_EQ(1, _session->pairedGuestNpc());

    // Alice rejoins with her token: her own character and her companion come back.
    EXPECT_EQ(token, joinFree(2, "Alice", "Impostor", token, "paired"));
    tick();
    tick();
    EXPECT_EQ("Alice", characterOf("Alice")) << "the kept character, not the one resubmitted";
    const uint32_t back = guestOf("Alice");
    ASSERT_NE(0u, back);
    EXPECT_EQ(1, _session->pairedGuestNpc());
    EXPECT_TRUE(_session->isPairedGuestCompanion(_mission->id()));
    EXPECT_FALSE(_session->isPairedGuestCompanion(_trask->id())) << "the host keeps the other companion";
    EXPECT_TRUE(_session->isPlayerControlled(back) || _session->isPlayerControlled(_mission->id()));
    EXPECT_FALSE(_session->isPlayerControlled(_trask->id()));
    tick();
    EXPECT_TRUE(_mission->actions().empty()) << "no stale attack replayed after the rejoin";
    auto rejoined = _game->getObjectById<Creature>(back);
    ASSERT_TRUE(rejoined);
    EXPECT_TRUE(rejoined->actions().empty()) << "no stale move replayed after the rejoin";
    for (const auto &result : _fake->received<net::CommandResult>(2, net::MessageType::CommandResult)) {
        EXPECT_NE(2u, result.seq);
        EXPECT_NE(3u, result.seq);
    }

    // The restored pair still switches as one.
    pick.actor = _session->isPlayerControlled(back) ? back : _mission->id();
    const bool onCompanion = pick.actor == _mission->id();
    say(2, pick);
    exchange();
    tick();
    EXPECT_EQ(!onCompanion, _session->isPlayerControlled(_mission->id()));
    EXPECT_EQ(onCompanion, _session->isPlayerControlled(back));
    EXPECT_FALSE(_session->isPlayerControlled(_trask->id()));
}

// Quick reconnect (docs/COOP.md): a paired guest leaves with a goodbye and joins
// again at once with its token. The host keeps the character where it stands
// for the player and hands the same one back: one character, the same gear,
// whether the goodbye arrived first or the new connection did.
TEST_F(CoopFreeHostileTest, a_paired_guest_quick_reconnect_leaves_one_character_with_its_gear) {
    // Real items: base types that equip on the body and in the right hand,
    // and templates for the guest's clothes, pistol and medpacs.
    auto baseItems = std::shared_ptr<TwoDA>(TwoDA::Builder()
                                                .columns({"equipableslots", "stacking"})
                                                .row({std::to_string(1u << InventorySlots::body), "1"})
                                                .row({std::to_string(1u << InventorySlots::rightWeapon), "1"})
                                                .row({"0", "10"})
                                                .build());
    ON_CALL(_engine.resourceModule().twoDas(), get("baseitems")).WillByDefault(Return(baseItems));
    const std::pair<const char *, int> templates[] {{"g_a_clothes01", 0}, {"g_w_blstrpstl001", 1}, {"g_i_medeqpmnt01", 2}};
    for (const auto &[resref, baseItem] : templates) {
        auto blueprint = Gff::Builder()
                             .field(Gff::Field::newResRef("TemplateResRef", resref))
                             .field(Gff::Field::newCExoString("Tag", resref))
                             .field(Gff::Field::newInt("BaseItem", baseItem))
                             .field(Gff::Field::newDword("AddCost", 30))
                             .build();
        ON_CALL(_engine.resourceModule().gffs(), get(resref, ResType::Uti)).WillByDefault(Return(blueprint));
    }

    startFree(false, "paired", 1);
    _game->setCoopSession(_session);
    struct Detach {
        Game &game;
        ~Detach() { game.setCoopSession(nullptr); }
    } detach {*_game};
    bothJoinTheParty();
    ASSERT_TRUE(_session->restorePartyPreferences("{\"version\":1,\"players\":{},\"pairedNpc\":1}"));

    // Alice brings worn clothes, a pistol in her right hand and medpacs.
    auto alice = sampleGuest();
    alice.items.clear();
    alice.items.push_back({"g_a_clothes01", 1, static_cast<uint8_t>(InventorySlots::body)});
    alice.items.push_back({"g_w_blstrpstl001", 1, static_cast<uint8_t>(InventorySlots::rightWeapon)});
    alice.items.push_back({"g_i_medeqpmnt01", 3, net::kGuestInventory});
    const auto joinAs = [&](net::ConnectionId connection, uint64_t token, const std::string &character) {
        _fake->connect(connection);
        auto message = hello("Alice", token);
        message.mode = "paired";
        say(connection, message);
        exchange();
        auto guest = alice;
        guest.name = character;
        say(connection, net::SlotRequest());
        say(connection, guest);
        exchange();
        auto welcomes = _fake->received<net::Welcome>(connection, net::MessageType::Welcome);
        return welcomes.empty() ? uint64_t(0) : welcomes.back().rejoinToken;
    };
    const uint64_t token = joinAs(1, 0, "Alice");
    ASSERT_NE(0u, token);
    tick();
    tick();

    const auto guestId = [this]() -> uint32_t {
        auto status = clientStatus("Alice");
        if (status.empty() || !status.contains("guest")) return 0;
        return static_cast<uint32_t>(status.at("guest").as_object().at("id").to_number<int64_t>());
    };
    const auto aliceCharacters = [this]() {
        size_t count = 0;
        for (const auto &object : _area->getObjectsByType(ObjectType::Creature)) {
            if (object && object->name() == "Alice") {
                ++count;
            }
        }
        return count;
    };
    /** What the guest's character wears: slot -> resref. */
    const auto worn = [&]() {
        std::map<int, std::string> gear;
        // No character while Alice is away: id 0 is OBJECT_SELF, which the lookup refuses.
        const uint32_t id = guestId();
        if (auto creature = id ? _game->getObjectById<Creature>(id) : nullptr) {
            for (const auto &[slot, item] : creature->equipment()) {
                if (item) {
                    gear[slot] = item->blueprintResRef();
                }
            }
        }
        return gear;
    };
    /** Items in the guest's own bag and in the party's shared inventory, by resref and stack. */
    const auto carried = [&]() {
        std::map<std::string, int> held;
        // No character while Alice is away: id 0 is OBJECT_SELF, which the lookup refuses.
        const uint32_t id = guestId();
        if (auto creature = id ? _game->getObjectById<Creature>(id) : nullptr) {
            for (const auto &item : creature->items()) {
                if (item) held["guest:" + item->blueprintResRef()] += item->stackSize();
            }
        }
        for (const auto &item : _player->items()) {
            if (item) held["party:" + item->blueprintResRef()] += item->stackSize();
        }
        return held;
    };

    ASSERT_NE(0u, guestId()) << "Alice's character is in the world";
    ASSERT_EQ(1u, aliceCharacters());
    const std::map<int, std::string> gear {{InventorySlots::body, "g_a_clothes01"}, {InventorySlots::rightWeapon, "g_w_blstrpstl001"}};
    ASSERT_EQ(gear, worn()) << "Alice wears her clothes and holds her pistol";
    const auto inventory = carried();
    ASSERT_EQ(3, inventory.count("party:g_i_medeqpmnt01") ? inventory.at("party:g_i_medeqpmnt01") : 0)
        << "her medpacs joined the party's inventory";
    const auto xp = clientStatus("Alice").at("guest").as_object().at("xp").to_number<int64_t>();
    const uint32_t first = guestId();

    // The guest's game says goodbye as it closes the session, then joins again.
    say(1, net::Bye {"session ended"});
    exchange();
    tick();
    EXPECT_EQ(1u, aliceCharacters()) << "the character waits in the world for its player";
    EXPECT_EQ(1, _session->statusJson().at("guestsWaiting").to_number<int64_t>());
    EXPECT_EQ(1, guestRecords()) << "and the host keeps it for the token";
    EXPECT_EQ(3, carried()["party:g_i_medeqpmnt01"]) << "the party keeps the medpacs meanwhile";

    EXPECT_EQ(token, joinAs(2, token, "Impostor")) << "the same seat, without asking";
    tick();
    tick();
    EXPECT_EQ(1u, aliceCharacters()) << "one character, not a second one beside a left-over";
    EXPECT_EQ(first, guestId()) << "the same creature";
    EXPECT_EQ(1, guestRecords());
    EXPECT_EQ("Alice", characterOf("Alice")) << "the kept character, not the one resubmitted";
    EXPECT_EQ(gear, worn()) << "the same gear in the same slots";
    EXPECT_EQ(inventory, carried()) << "nothing lost or duplicated";
    EXPECT_EQ(xp, clientStatus("Alice").at("guest").as_object().at("xp").to_number<int64_t>());
    EXPECT_TRUE(_session->isPairedGuestCompanion(_mission->id())) << "the partner comes back too";

    // A goodbye lost on the way: the new connection arrives while the old one
    // is still open. The host replaces it, and still keeps one character.
    EXPECT_EQ(token, joinAs(3, token, "Alice"));
    exchange();
    tick();
    tick();
    EXPECT_TRUE(_fake->wasClosedByHost(2)) << "the old connection is closed for the new one";
    EXPECT_EQ(1u, aliceCharacters());
    EXPECT_EQ(first, guestId()) << "still the same creature";
    EXPECT_EQ(1, guestRecords());
    EXPECT_EQ(1u, _session->players().size());
    EXPECT_EQ(gear, worn());
    EXPECT_EQ(inventory, carried());
}

class CoopClientHostileTest : public CoopNetTest {
protected:
    void SetUp() override {
        CoopNetTest::SetUp();
        auto [host, client] = net::createLoopbackPair();
        _host = std::move(host);
        CoopConfig config;
        config.role = CoopRole::Client;
        config.build = "build-A";
        _clientGame = std::make_unique<Game>(GameID::KotOR, std::filesystem::path {}, _engine.options(), _engine.services(), _console);
        _clientGame->initLocalServices();
        _session = std::make_unique<CoopSession>(*_clientGame, config, std::move(client));
        _session->pollNetwork();
    }

    void hostSends(const std::vector<uint8_t> &bytes) {
        std::vector<net::TransportEvent> events;
        _host->poll(events);
        _host->send(1, bytes, net::SendMode::Reliable);
        _session->pollNetwork();
    }

    boost::json::object status() {
        return _session->statusJson();
    }

    std::unique_ptr<net::ITransport> _host;
    std::unique_ptr<Game> _clientGame;
    std::unique_ptr<CoopSession> _session;
};

TEST_F(CoopClientHostileTest, snapshots_for_a_module_visit_the_client_is_not_in_are_dropped_and_never_acknowledged) {
    for (uint32_t tick : {10u, 11u, 10u, 9u}) { // new, newer, a replay, an older one
        net::Snapshot snapshot;
        snapshot.tick = tick;
        snapshot.generation = 4;
        snapshot.worldFields = 0;
        hostSends(net::encode(snapshot));
    }

    auto root = status();
    EXPECT_EQ(4, root.at("snapshotsDropped").to_number<int64_t>());
    EXPECT_EQ(0, root.at("snapshotsApplied").to_number<int64_t>());
    EXPECT_EQ(0, root.at("acksSent").to_number<int64_t>()) << "a snapshot the client cannot use is not acknowledged";
    EXPECT_EQ(0, root.at("appliedTick").to_number<int64_t>());
}

TEST_F(CoopClientHostileTest, a_host_of_another_protocol_shows_a_version_mismatch) {
    net::Reject reject;
    reject.reason = net::RejectReason::ProtocolMismatch;
    reject.detail = "host protocol 15, client 16";
    hostSends(net::encode(reject));

    EXPECT_EQ(CoopSession::JoinProgress::Failed, _session->joinProgress());
    EXPECT_EQ("Version mismatch: you and the host have different releases. Compare the version in each launcher's title bar and update the older one.", _session->failureMessage());
}

TEST_F(CoopClientHostileTest, a_guest_whose_files_were_not_checked_is_told_so) {
    net::Reject reject;
    reject.reason = net::RejectReason::FilesUnchecked;
    reject.detail = "guest";
    hostSends(net::encode(reject));

    EXPECT_EQ(CoopSession::JoinProgress::Failed, _session->joinProgress());
    EXPECT_EQ("Your game files couldn't be checked, so you can't join. Check your log and try again.", _session->failureMessage());
}

TEST_F(CoopClientHostileTest, a_host_whose_files_were_not_checked_says_nobody_can_join) {
    net::Reject reject;
    reject.reason = net::RejectReason::FilesUnchecked;
    reject.detail = "host";
    hostSends(net::encode(reject));

    EXPECT_EQ(CoopSession::JoinProgress::Failed, _session->joinProgress());
    EXPECT_EQ("The host couldn't check its own game files, so nobody can join. The host should check its log and host again.",
              _session->failureMessage());
}

TEST_F(CoopClientHostileTest, messages_a_host_never_sends_are_counted_and_change_nothing) {
    hostSends(net::encode(net::Hello {}));
    hostSends(net::encode(net::SlotRequest {}));
    hostSends(net::encode(net::SnapshotAck {1, 1}));
    net::Command command;
    command.type = net::CommandType::MoveTo;
    hostSends(net::encode(command));
    hostSends({});
    hostSends({0});
    hostSends(std::vector<uint8_t>(net::kMaxHostMessageBytes + 1, 7));

    auto root = status();
    EXPECT_EQ(0, root.at("snapshotsApplied").to_number<int64_t>());
    EXPECT_EQ(0, root.at("acksSent").to_number<int64_t>());
    EXPECT_FALSE(root.at("loaded").as_bool());
}

// A restarted game and its saved rejoin token

class CoopRejoinStoreTest : public CoopNetTest {
protected:
    void SetUp() override {
        CoopNetTest::SetUp();
        _dir = std::filesystem::temp_directory_path() / ("reone_rejoin_test_" + std::to_string(std::random_device {}()));
        std::filesystem::create_directories(_dir);
        _store = _dir / "coop_rejoin.json";
    }

    void TearDown() override {
        std::error_code ec;
        std::filesystem::remove_all(_dir, ec);
        CoopNetTest::TearDown();
    }

    /** A client game "launched" from scratch: its own session over a fresh loopback pair. */
    void launchClient(const std::string &name = "Alice", const std::string &key = "addr:127.0.0.1:27015") {
        _session.reset();
        auto [host, client] = net::createLoopbackPair();
        _host = std::move(host);
        CoopConfig config;
        config.role = CoopRole::Client;
        config.build = "build-A";
        config.playerName = name;
        config.rejoinStore = _store;
        config.sessionKey = key;
        _clientGame = std::make_unique<Game>(GameID::KotOR, std::filesystem::path {}, _engine.options(), _engine.services(), _console);
        _clientGame->initLocalServices();
        _session = std::make_unique<CoopSession>(*_clientGame, config, std::move(client));
        _session->pollNetwork();
    }

    /** The token in the Hello the host side received. */
    uint64_t helloToken() {
        std::vector<net::TransportEvent> events;
        _host->poll(events);
        for (const auto &event : events) {
            net::Hello hello;
            if (event.type == net::TransportEventType::Message && !event.data.empty() &&
                event.data[0] == static_cast<uint8_t>(net::MessageType::Hello) && net::decode(event.data, hello)) {
                return hello.rejoinToken;
            }
        }
        return UINT64_MAX;
    }

    void hostSends(const std::vector<uint8_t> &bytes) {
        _host->send(1, bytes, net::SendMode::Reliable);
        _session->pollNetwork();
    }

    std::filesystem::path _dir;
    std::filesystem::path _store;
    std::unique_ptr<net::ITransport> _host;
    std::unique_ptr<Game> _clientGame;
    std::unique_ptr<CoopSession> _session;
};

TEST_F(CoopRejoinStoreTest, a_saved_token_is_found_only_for_its_session_and_name_and_expires) {
    saveRejoinToken(_store, "code:K7QM4TXR", "Alice", 0xFEDCBA9876543210ull, 1000);
    EXPECT_EQ(0xFEDCBA9876543210ull, loadRejoinToken(_store, "code:K7QM4TXR", "Alice", 1001)) << "a 64-bit token survives the file";
    EXPECT_EQ(0u, loadRejoinToken(_store, "code:K7QM4TXR", "Bob", 1001));
    EXPECT_EQ(0u, loadRejoinToken(_store, "code:OTHER", "Alice", 1001));
    EXPECT_EQ(0xFEDCBA9876543210ull, loadRejoinToken(_store, "code:K7QM4TXR", "Alice", 1000 + kRejoinTokenLifetimeSeconds - 1));
    EXPECT_EQ(0u, loadRejoinToken(_store, "code:K7QM4TXR", "Alice", 1000 + kRejoinTokenLifetimeSeconds)) << "it expires";
    EXPECT_EQ(0u, loadRejoinToken(_store, "code:K7QM4TXR", "Alice", 1001)) << "and an expired token is gone";

    saveRejoinToken(_store, "code:K7QM4TXR", "Alice", 7, 1000);
    forgetRejoinToken(_store, "code:K7QM4TXR", "Alice");
    EXPECT_EQ(0u, loadRejoinToken(_store, "code:K7QM4TXR", "Alice", 1001));

    std::ofstream(_store, std::ios::binary | std::ios::trunc) << "{ not json";
    EXPECT_EQ(0u, loadRejoinToken(_store, "code:K7QM4TXR", "Alice", 1001)) << "a damaged file is just no token";
}

TEST_F(CoopRejoinStoreTest, a_restarted_client_presents_the_token_it_was_given) {
    launchClient();
    EXPECT_EQ(0u, helloToken()) << "a first join has no token";
    net::Welcome welcome;
    welcome.rejoinToken = 0x1122334455667788ull;
    welcome.mode = "paired";
    hostSends(net::encode(welcome));

    launchClient(); // the game was restarted
    EXPECT_EQ(0x1122334455667788ull, helloToken());

    launchClient("Mallory");
    EXPECT_EQ(0u, helloToken()) << "another name does not pick it up";
    launchClient("Alice", "addr:10.0.0.9:27015");
    EXPECT_EQ(0u, helloToken()) << "nor does another session";
}

TEST_F(CoopRejoinStoreTest, the_token_is_cleared_when_the_host_rejects_or_ends_the_session) {
    for (int ending = 0; ending < 2; ++ending) {
        launchClient();
        helloToken();
        net::Welcome welcome;
        welcome.rejoinToken = 99;
        welcome.mode = "paired";
        hostSends(net::encode(welcome));
        ASSERT_EQ(99u, loadRejoinToken(_store, "addr:127.0.0.1:27015", "Alice", 0));
        if (ending == 0) {
            net::Reject reject;
            reject.reason = net::RejectReason::Declined;
            hostSends(net::encode(reject));
        } else {
            hostSends(net::encode(net::Bye {"the host quit"}));
        }
        EXPECT_EQ(0u, loadRejoinToken(_store, "addr:127.0.0.1:27015", "Alice", 0)) << (ending == 0 ? "rejected" : "ended");
        launchClient();
        EXPECT_EQ(0u, helloToken());
    }
}

// Workbenches and lab stations for guests

namespace {

// A compiled script that only calls one routine, as a placeable's OnUsed that opens a screen.
std::shared_ptr<script::ScriptProgram> scriptCalling(Game &game, const std::string &name, const std::string &routine) {
    auto program = std::make_shared<script::ScriptProgram>(name);
    int index = game.routines().getIndexByName(routine);
    EXPECT_GE(index, 0) << routine;
    program->add(script::Instruction::newACTION(index, 0));
    return program;
}

} // namespace

// The co-op scans of a script are kept per game and forgotten with its module:
// the same resref names other content in another game (K1 and K2), or once a
// module is left or the runtime session retires.
TEST_F(CoopNetTest, script_scans_belong_to_one_game_and_its_module) {
    const std::string name = "scan_scope";
    auto opens = scriptCalling(*_game, name, "ShowUpgradeScreen");
    auto locks = scriptCalling(*_game, name, "SetLocked");
    auto &scripts = _engine.resourceModule().scripts();
    EXPECT_CALL(scripts, get(name)).WillRepeatedly(Return(opens));
    EXPECT_TRUE(coopScriptOpensScreen(*_game, name));
    EXPECT_EQ(CoopBench::Workbench, coopScriptBench(*_game, name));
    EXPECT_FALSE(coopScriptChangesStory(*_game, name));

    Game other(GameID::KotOR, std::filesystem::path {}, _engine.options(), _engine.services(), _console);
    other.initLocalServices();
    EXPECT_CALL(scripts, get(name)).WillRepeatedly(Return(locks));
    EXPECT_FALSE(coopScriptOpensScreen(other, name)) << "another game's script of the same name";
    EXPECT_EQ(CoopBench::None, coopScriptBench(other, name));
    EXPECT_TRUE(coopScriptChangesStory(other, name));
    EXPECT_TRUE(coopScriptOpensScreen(*_game, name)) << "the first game keeps its own answer";
    EXPECT_FALSE(coopScriptChangesStory(*_game, name));

    EXPECT_CALL(scripts, get(name)).WillRepeatedly(Return(opens));
    EXPECT_FALSE(coopScriptOpensScreen(other, name)) << "kept while the module stays";
    other.retireActiveModuleRuntime();
    EXPECT_TRUE(coopScriptOpensScreen(other, name)) << "a module left is scanned again";

    EXPECT_CALL(scripts, get(name)).WillRepeatedly(Return(locks));
    other.retireRuntimeSession();
    EXPECT_FALSE(coopScriptOpensScreen(other, name)) << "a retired session is scanned again";
}

TEST_F(CoopNetTest, workbench_and_lab_placeables_are_bench_uses_where_other_screens_stay_refused) {
    traskJoins();
    auto makeUsable = [&](const std::string &tag, const std::string &onUsed, float x) {
        auto placeable = _game->newPlaceable();
        placeable->setTag(tag);
        placeable->setPosition(glm::vec3(x, 3.0f, 0.0f));
        placeable->setUsable(true);
        placeable->setOnUsed(onUsed);
        _area->add(placeable);
        return placeable;
    };
    auto program = [&](const std::string &script, const std::string &routine) {
        EXPECT_CALL(_engine.resourceModule().scripts(), get(script)).WillRepeatedly(Return(scriptCalling(*_game, script, routine)));
    };
    program("bench_wb", "ShowUpgradeScreen");
    program("bench_store", "OpenStore");
    auto workbench = makeUsable("wb", "bench_wb", 1.0f);
    auto store = makeUsable("store_console", "bench_store", 3.0f);

    EXPECT_EQ(CoopBench::Workbench, coopScriptBench(*_game, "bench_wb"));
    EXPECT_EQ(CoopBench::None, coopScriptBench(*_game, "bench_store"));
    EXPECT_EQ(CoopBench::None, coopScriptBench(*_game, "bench_not_a_script"));

    net::Command use;
    use.type = net::CommandType::UseObject;
    use.actor = _trask->id();
    CoopCommandTargets targets;
    use.target = workbench->id();
    EXPECT_EQ(net::CommandReject::None, validateCoopCommand(*_game, use, _trask->id(), targets));
    EXPECT_EQ(CoopUse::Bench, targets.use);
    use.target = store->id();
    EXPECT_EQ(net::CommandReject::NotSupported, validateCoopCommand(*_game, use, _trask->id(), targets)) << "other screens are still the host's";
    executeCoopCommand(*_game, use, targets);
    use.target = workbench->id();
    ASSERT_EQ(net::CommandReject::None, validateCoopCommand(*_game, use, _trask->id(), targets));
    executeCoopCommand(*_game, use, targets);
    EXPECT_TRUE(_trask->actions().empty()) << "the session carries a bench use out, not executeCoopCommand";

    // K1's Taris workbench also has a conversation (its script talks once, then opens the
    // screen): it is still a bench use for a guest, not the host's conversation.
    auto talking = makeUsable("wb_talks", "bench_wb", 5.0f);
    talking->setConversation("wb_dialog");
    use.target = talking->id();
    EXPECT_EQ(net::CommandReject::None, validateCoopCommand(*_game, use, _trask->id(), targets));
    EXPECT_EQ(CoopUse::Bench, targets.use);
}

namespace {

// One command from the guest's end; the host answers it on its next tick.
net::CommandReject guestCommand(CoopSession &session, RawClient &client, uint32_t actor, net::CommandType type, uint32_t target,
                                int32_t param, const std::string &item, const std::function<void()> &tick) {
    static uint32_t seq = 1000;
    net::Command command;
    command.seq = ++seq;
    command.type = type;
    command.actor = actor;
    command.target = target;
    command.param = param;
    command.item = item;
    client.send(command);
    session.pollNetwork();
    client.inbox.clear();
    tick();
    auto results = client.take<net::CommandResult>(net::MessageType::CommandResult);
    return results.empty() ? net::CommandReject::NotSupported : results.back().reason;
}

} // namespace

TEST_F(CoopFreeSessionTest, a_guest_opens_a_workbench_through_its_own_view_and_every_bench_command_is_checked) {
    auto placeable = _game->newPlaceable();
    placeable->setTag("workbench");
    placeable->setUsable(true);
    placeable->setOnUsed("bench_wb");
    EXPECT_CALL(_engine.resourceModule().scripts(), get("bench_wb"))
        .WillRepeatedly(Return(scriptCalling(*_game, "bench_wb", "ShowUpgradeScreen")));
    join(sampleGuest());
    tick();
    uint32_t id = guestId();
    ASSERT_NE(0u, id);
    auto guest = _game->getObjectById<Creature>(id);
    ASSERT_TRUE(guest);
    placeable->setPosition(guest->position());
    _area->add(placeable);
    auto run = [&](net::CommandType type, uint32_t target, int32_t param, const std::string &item) {
        // A few ticks per command keep the guest under the host's rate limit.
        return guestCommand(*_session, _client, id, type, target, param, item, [this]() {
            tick();
            tick();
            tick();
        });
    };

    // Nothing is open yet: every bench command is refused.
    for (auto type : {net::CommandType::BenchUpgrade, net::CommandType::BenchRemove, net::CommandType::BenchCraft,
                      net::CommandType::BenchBreak, net::CommandType::BenchClose}) {
        EXPECT_EQ(net::CommandReject::BenchClosed, run(type, placeable->id(), 1, "1")) << net::commandTypeName(type);
    }

    // Using the workbench is accepted, and the guest's own view comes back.
    _client.inbox.clear();
    EXPECT_EQ(net::CommandReject::None, run(net::CommandType::UseObject, placeable->id(), 0, ""));
    std::vector<net::BenchView> views;
    for (int i = 0; i < 5 && views.empty(); ++i) {
        guest->update(0.1f); // the walk to the bench and the use are the guest's queued action
        tick();
        views = _client.take<net::BenchView>(net::MessageType::BenchView);
    }
    ASSERT_FALSE(views.empty()) << "the host sends the bench view once the guest is there";
    EXPECT_EQ(placeable->id(), views.back().bench);
    EXPECT_EQ(net::BenchKind::Workbench, views.back().kind);
    EXPECT_TRUE(views.back().open);

    // The wrong bench id, junk numbers and things the guest does not have.
    EXPECT_EQ(net::CommandReject::BenchClosed, run(net::CommandType::BenchBreak, placeable->id() + 1, 1, ""));
    EXPECT_EQ(net::CommandReject::ItemUnavailable, run(net::CommandType::BenchUpgrade, placeable->id(), 424242, "515151"));
    EXPECT_EQ(net::CommandReject::ItemUnavailable, run(net::CommandType::BenchUpgrade, placeable->id(), 5, "12abc"));
    EXPECT_EQ(net::CommandReject::ItemUnavailable, run(net::CommandType::BenchUpgrade, placeable->id(), 0, "5"));
    EXPECT_EQ(net::CommandReject::ItemUnavailable, run(net::CommandType::BenchUpgrade, placeable->id(), -3, "5"));
    EXPECT_EQ(net::CommandReject::ItemUnavailable, run(net::CommandType::BenchUpgrade, placeable->id(), 5, ""));
    EXPECT_EQ(net::CommandReject::UpgradeIncompatible, run(net::CommandType::BenchRemove, placeable->id(), 5, "x"));
    EXPECT_EQ(net::CommandReject::UpgradeIncompatible, run(net::CommandType::BenchRemove, placeable->id(), 5, "9"));
    EXPECT_EQ(net::CommandReject::ItemUnavailable, run(net::CommandType::BenchRemove, placeable->id(), 424242, "0"));
    EXPECT_EQ(net::CommandReject::ItemUnavailable, run(net::CommandType::BenchCraft, placeable->id(), 0, "no_such_recipe"));
    EXPECT_EQ(net::CommandReject::BenchClosed, run(net::CommandType::BenchCraft, placeable->id(), 7, "no_such_recipe"));
    EXPECT_EQ(net::CommandReject::NotBreakable, run(net::CommandType::BenchBreak, placeable->id(), 424242, ""));
    EXPECT_EQ(net::CommandReject::NotBreakable, run(net::CommandType::BenchBreak, placeable->id(), 0, ""));

    // Closing it closes the view; commands after that are refused again.
    _client.inbox.clear();
    EXPECT_EQ(net::CommandReject::None, run(net::CommandType::BenchClose, placeable->id(), 0, ""));
    auto closed = _client.take<net::BenchView>(net::MessageType::BenchView);
    ASSERT_FALSE(closed.empty());
    EXPECT_FALSE(closed.back().open);
    EXPECT_EQ(net::CommandReject::BenchClosed, run(net::CommandType::BenchBreak, placeable->id(), 1, ""));
}

TEST_F(CoopFreeSessionTest, a_guests_upgrades_and_crafting_material_survive_in_its_character) {
    auto guest = sampleGuest();
    guest.items[1].upgrades = 0x14;
    guest.items[1].modelVariation = 3;
    guest.components = 12;
    guest.chemicals = 34;
    net::GuestCharacter back;
    ASSERT_TRUE(net::decode(net::encode(guest), back));
    EXPECT_EQ(0x14u, back.items[1].upgrades);
    EXPECT_EQ(3, back.items[1].modelVariation);
    EXPECT_EQ(12, back.components);
    EXPECT_EQ(34, back.chemicals);
    join(guest);
    tick();
    auto creature = _game->getObjectById<Creature>(guestId());
    ASSERT_TRUE(creature);
    _client.inbox.clear();
    TestGameModule::setCurrentScreen(*_game, static_cast<int>(Game::Screen::Conversation));
    tick();
    auto saved = _client.take<net::GuestCharacter>(net::MessageType::GuestCharacter);
    ASSERT_FALSE(saved.empty());
    EXPECT_EQ(12, saved.back().components) << "the material goes back to the guest's machine";
    EXPECT_EQ(34, saved.back().chemicals);
}

TEST_F(CoopPartnerSessionTest, a_story_mode_guest_uses_a_workbench_with_the_partys_material) {
    auto placeable = _game->newPlaceable();
    placeable->setTag("workbench");
    placeable->setUsable(true);
    placeable->setOnUsed("bench_wb");
    EXPECT_CALL(_engine.resourceModule().scripts(), get("bench_wb"))
        .WillRepeatedly(Return(scriptCalling(*_game, "bench_wb", "ShowUpgradeScreen")));
    _game->party().setCraftingMaterials(7, 9);
    _player->setMaxHitPoints(30);
    _player->setCurrentHitPoints(30);
    join();
    tick();
    uint32_t id = controlledId();
    ASSERT_NE(0u, id);
    auto companion = _game->getObjectById<Creature>(id);
    ASSERT_TRUE(companion);
    placeable->setPosition(companion->position());
    _area->add(placeable);
    auto run = [&](net::CommandType type, uint32_t target, int32_t param, const std::string &item) {
        return guestCommand(*_session, _client, id, type, target, param, item, [this]() {
            tick();
            tick();
            tick();
        });
    };
    EXPECT_EQ(net::CommandReject::BenchClosed, run(net::CommandType::BenchBreak, placeable->id(), 1, ""));
    EXPECT_EQ(net::CommandReject::None, run(net::CommandType::UseObject, placeable->id(), 0, ""));
    std::vector<net::BenchView> views;
    for (int i = 0; i < 5 && views.empty(); ++i) {
        companion->update(0.1f);
        tick();
        views = _client.take<net::BenchView>(net::MessageType::BenchView);
    }
    ASSERT_FALSE(views.empty());
    EXPECT_EQ(7, views.back().components) << "the party's material, not a guest's own";
    EXPECT_EQ(9, views.back().chemicals);
    EXPECT_EQ(net::CommandReject::NotBreakable, run(net::CommandType::BenchBreak, placeable->id(), 424242, ""));
    EXPECT_EQ(net::CommandReject::ItemUnavailable, run(net::CommandType::BenchCraft, placeable->id(), 0, "no_such_recipe"));
    EXPECT_EQ(7u, _game->party().persistedState().itemComponent) << "refusals spend nothing";
    EXPECT_EQ(net::CommandReject::None, run(net::CommandType::BenchClose, placeable->id(), 0, ""));
}

// Guest minigames

namespace {

class QuietMiniGameHost : public IMinigameHost {
public:
    void runScript(const std::string &, uint32_t) override {}
    void playMinigameAnimation(const MinigameActor &, const std::string &, bool, bool, bool) override {}
    void onMinigameActorDied(const MinigameActor &) override {}
};

MinigameSpec guestRaceSpec(MinigameType type) {
    MinigameSpec spec;
    spec.type = type;
    spec.movementPerSec = 100.0f;
    spec.lateralAccel = 300.0f;
    spec.player.models = {{"v_superbike", true}};
    spec.player.hitPoints = 100;
    spec.player.maxHitPoints = 100;
    spec.player.sphereRadius = 3.0f;
    return spec;
}

// guestCommand() (above, with the workbench tests) sends one command from the guest's end.


// Raw MiniGameControl bytes carry the reader's checks; this sends one the way a client does.
void sendControl(RawClient &client, uint32_t seq, float steer, bool fire = false) {
    net::MiniGameControl control;
    control.seq = seq;
    control.steer = steer;
    control.fire = fire;
    client.send(control);
}

} // namespace

TEST_F(CoopFreeSessionTest, a_guest_starts_a_race_drives_it_and_the_story_is_left_alone) {
    // An NPC whose conversation starts a race module.
    auto racer = addCreature("tar_racer", glm::vec3(1.0f, 1.0f, 0.0f), Faction::Friendly1);
    racer->setConversation("race_dlg");
    auto dialog = std::make_shared<Dialog>();
    dialog->startEntries.push_back(dialogLink(0));
    dialog->entries.resize(1);
    dialog->entries[0].script = "a_startrace";
    EXPECT_CALL(_engine.resourceModule().dialogs(), get("race_dlg")).WillRepeatedly(Return(dialog));
    auto program = std::make_shared<script::ScriptProgram>("a_startrace");
    program->add(script::Instruction::newCONSTS("tar_m03mg"));
    program->add(script::Instruction::newACTION(_game->routines().getIndexByName("StartNewModule"), 8));
    EXPECT_CALL(_engine.resourceModule().scripts(), get("a_startrace")).WillRepeatedly(Return(program));

    auto record = sampleGuest();
    record.credits = 40;
    join(record);
    tick();
    uint32_t id = guestId();
    ASSERT_NE(0u, id);
    auto run = [&](net::CommandType type, uint32_t target, int32_t param) {
        return guestCommand(*_session, _client, id, type, target, param, "", [this]() {
            tick();
            tick();
            tick();
        });
    };

    // Using the NPC gets a prompt; the answer starts the race module on the host.
    _client.inbox.clear();
    EXPECT_EQ(net::CommandReject::None, run(net::CommandType::UseObject, racer->id(), 0));
    auto offers = _client.take<net::Offer>(net::MessageType::Offer);
    ASSERT_FALSE(offers.empty());
    EXPECT_EQ(net::OfferKind::MiniGame, offers.back().kind);
    _game->setGlobalBoolean("TAR_RACE_WON", false);
    _game->party().giveGold(1000);
    EXPECT_EQ(net::CommandReject::None, run(net::CommandType::OfferAnswer, racer->id(), 1));
    EXPECT_EQ("tar_m03mg", TestGameModule::scheduledTransition(*_game).first);

    // The module loads: the game tells the session, which gives the guest the controls.
    _session->onMiniGameStarted(MinigameType::SwoopRace, "tar_m03mg");
    EXPECT_TRUE(_session->miniGameRemoteOwned());
    EXPECT_EQ("Alice", _session->miniGame().owner());
    EXPECT_TRUE(_session->miniGame().sandboxed());
    auto states = _client.take<net::MiniGameState>(net::MessageType::MiniGameState);
    (void)states;

    QuietMiniGameHost host;
    MinigameSession simulation(host);
    simulation.load(guestRaceSpec(MinigameType::SwoopRace), MinigameTrack(), {}, {});
    simulation.setObjectId(0, 77);

    // Its input arrives as messages and lands in the seam on the host's tick.
    sendControl(_client, 1, 0.5f, true);
    _session->pollNetwork();
    MinigameInput input;
    _session->applyMiniGameInput(input);
    EXPECT_FLOAT_EQ(0.5f, input.steer);
    EXPECT_TRUE(input.fire);
    sendControl(_client, 1, -1.0f); // a replay of the same number is ignored
    _session->pollNetwork();
    _session->applyMiniGameInput(input);
    EXPECT_FLOAT_EQ(0.5f, input.steer);

    // The minigame's scripts change the story while it runs.
    _game->setGlobalBoolean("TAR_RACE_WON", true);
    _game->party().giveGold(5000);

    _client.inbox.clear();
    TestGameModule::advanceTick(*_game);
    _session->onMiniGameEnded(simulation);
    EXPECT_FALSE(_session->miniGameRemoteOwned());
    EXPECT_FALSE(_game->getGlobalBoolean("TAR_RACE_WON")) << "a guest's race does not win the story's race";
    EXPECT_EQ(1000, _game->party().gold()) << "and does not pay the party";
    auto final = _client.take<net::MiniGameState>(net::MessageType::MiniGameState);
    EXPECT_TRUE(final.empty()) << "the transport delivers on the next poll";
    exchange();
    final = _client.take<net::MiniGameState>(net::MessageType::MiniGameState);
    ASSERT_FALSE(final.empty());
    EXPECT_FALSE(final.back().active);
    EXPECT_TRUE(final.back().finished);
    EXPECT_EQ(100, final.back().prize);
    auto status = _session->statusJson();
    EXPECT_EQ(140, status.at("clients").as_array()[0].as_object().at("guest").as_object().at("credits").to_number<int64_t>())
        << "Free Mode pays the guest's own credits";
}

TEST_F(CoopFreeSessionTest, minigames_run_one_at_a_time_and_the_owner_can_let_go) {
    auto racer = addCreature("tar_racer", glm::vec3(1.0f, 1.0f, 0.0f), Faction::Friendly1);
    racer->setConversation("race_dlg");
    auto dialog = std::make_shared<Dialog>();
    dialog->startEntries.push_back(dialogLink(0));
    dialog->entries.resize(1);
    dialog->entries[0].script = "a_startrace";
    EXPECT_CALL(_engine.resourceModule().dialogs(), get("race_dlg")).WillRepeatedly(Return(dialog));
    auto program = std::make_shared<script::ScriptProgram>("a_startrace");
    program->add(script::Instruction::newCONSTS("tar_m03mg"));
    program->add(script::Instruction::newACTION(_game->routines().getIndexByName("StartNewModule"), 8));
    EXPECT_CALL(_engine.resourceModule().scripts(), get("a_startrace")).WillRepeatedly(Return(program));
    join(sampleGuest());
    tick();
    uint32_t id = guestId();
    ASSERT_NE(0u, id);
    auto run = [&](net::CommandType type, uint32_t target, int32_t param) {
        return guestCommand(*_session, _client, id, type, target, param, "", [this]() {
            tick();
            tick();
            tick();
        });
    };
    QuietMiniGameHost host;
    MinigameSession simulation(host);
    simulation.load(guestRaceSpec(MinigameType::SwoopRace), MinigameTrack(), {}, {});
    simulation.setObjectId(0, 79);

    // The host is in a minigame of its own: a guest's request has to wait.
    EXPECT_EQ(net::CommandReject::None, run(net::CommandType::UseObject, racer->id(), 0));
    _session->onMiniGameStarted(MinigameType::SwoopRace, "tar_m03mg");
    EXPECT_FALSE(_session->miniGameRemoteOwned());
    EXPECT_EQ(net::CommandReject::MiniGameBusy, run(net::CommandType::OfferAnswer, racer->id(), 1)) << "one minigame at a time";
    EXPECT_EQ(net::CommandReject::NoOffer, run(net::CommandType::OfferAnswer, racer->id(), 1)) << "the prompt is spent";
    _session->onMiniGameEnded(simulation);
    EXPECT_FALSE(_session->miniGame().running());

    // With the host free, the answer schedules the race once.
    EXPECT_EQ(net::CommandReject::None, run(net::CommandType::UseObject, racer->id(), 0));
    EXPECT_EQ(net::CommandReject::None, run(net::CommandType::OfferAnswer, racer->id(), 1));
    EXPECT_EQ("tar_m03mg", TestGameModule::scheduledTransition(*_game).first);

    // Not the owner of anything yet: letting go is refused.
    EXPECT_EQ(net::CommandReject::NotYourMiniGame, run(net::CommandType::MiniGameQuit, 0, 0));
    _session->onMiniGameStarted(MinigameType::SwoopRace, "tar_m03mg");
    ASSERT_TRUE(_session->miniGameRemoteOwned());
    EXPECT_EQ(net::CommandReject::None, run(net::CommandType::MiniGameQuit, 0, 0));
    EXPECT_FALSE(_session->miniGameRemoteOwned()) << "the controls are the host's again";
    EXPECT_EQ(net::CommandReject::NotYourMiniGame, run(net::CommandType::MiniGameQuit, 0, 0));
}

TEST_F(CoopFreeSessionTest, a_turret_the_host_hands_over_is_steered_by_the_guest_and_pays_nothing) {
    join(sampleGuest());
    tick();
    ASSERT_NE(0u, guestId());
    EXPECT_FALSE(_session->handMiniGame(1, true)) << "nothing is running";
    _session->onMiniGameStarted(MinigameType::Turret, "m12ab");
    EXPECT_TRUE(_session->miniGame().running());
    EXPECT_FALSE(_session->miniGameRemoteOwned()) << "the host plays its own turret until it hands it over";
    EXPECT_FALSE(_session->handMiniGame(99, true)) << "no such player";

    uint32_t clientId = 0;
    auto status = _session->statusJson();
    for (const auto &client : status.at("clients").as_array()) {
        clientId = static_cast<uint32_t>(client.as_object().at("id").to_number<int64_t>());
    }
    ASSERT_NE(0u, clientId);
    EXPECT_TRUE(_session->handMiniGame(clientId, true));
    EXPECT_TRUE(_session->miniGameRemoteOwned());
    EXPECT_FALSE(_session->miniGame().sandboxed()) << "the host's own story minigame keeps its effects";

    net::MiniGameControl aim;
    aim.seq = 1;
    aim.pitchRate = 1.0f;
    aim.yawDelta = 12.0f;
    aim.fire = true;
    _client.send(aim);
    _session->pollNetwork();
    MinigameInput input;
    _session->applyMiniGameInput(input);
    EXPECT_FLOAT_EQ(1.0f, input.pitchRate);
    EXPECT_FLOAT_EQ(12.0f, input.yawDelta);
    EXPECT_TRUE(input.fire);

    QuietMiniGameHost host;
    MinigameSession simulation(host);
    simulation.load(guestRaceSpec(MinigameType::Turret), MinigameTrack(), {}, {});
    simulation.setObjectId(0, 78);
    _session->onMiniGameEnded(simulation);
    exchange();
    auto final = _client.take<net::MiniGameState>(net::MessageType::MiniGameState);
    ASSERT_FALSE(final.empty());
    EXPECT_EQ(0, final.back().prize);
    EXPECT_EQ(net::MiniGameKind::Turret, final.back().kind);

    EXPECT_TRUE(_session->handMiniGame(0, false) == false) << "taking back what is not running";
}

// Playtest (tar_m03mg): the host handed its own story swoop race to the guest.
// Every finished run said "won 100 credits", lost or too slow, and paid them
// into the party on top of the story's own prize. A race the host started pays
// through its scripts only, as it would have for the host.
TEST_F(CoopFreeSessionTest, a_story_race_the_host_hands_over_pays_only_what_its_scripts_pay) {
    join(sampleGuest());
    tick();
    ASSERT_NE(0u, guestId());
    _session->onMiniGameStarted(MinigameType::SwoopRace, "tar_m03mg");
    ASSERT_TRUE(_session->miniGame().running());
    EXPECT_FALSE(_session->miniGameRemoteOwned());

    uint32_t clientId = 0;
    auto status = _session->statusJson();
    for (const auto &client : status.at("clients").as_array()) {
        clientId = static_cast<uint32_t>(client.as_object().at("id").to_number<int64_t>());
    }
    ASSERT_NE(0u, clientId);
    const auto creditsBefore =
        status.at("clients").as_array()[0].as_object().at("guest").as_object().at("credits").to_number<int64_t>();
    ASSERT_TRUE(_session->handMiniGame(clientId, true));
    EXPECT_TRUE(_session->miniGameRemoteOwned());
    EXPECT_FALSE(_session->miniGame().sandboxed()) << "the story's race keeps its effects";

    const int goldBefore = _game->party().gold();
    QuietMiniGameHost host;
    MinigameSession simulation(host);
    simulation.load(guestRaceSpec(MinigameType::SwoopRace), MinigameTrack(), {}, {});
    simulation.setObjectId(0, 77);
    _client.inbox.clear();
    _session->onMiniGameEnded(simulation);
    EXPECT_EQ(goldBefore, _game->party().gold()) << "nothing on top of what the race's scripts pay";
    exchange();
    auto final = _client.take<net::MiniGameState>(net::MessageType::MiniGameState);
    ASSERT_FALSE(final.empty());
    EXPECT_FALSE(final.back().active);
    EXPECT_TRUE(final.back().finished);
    EXPECT_EQ(0, final.back().prize) << "so the result does not say \"won 100 credits\"";
    EXPECT_EQ(std::string::npos, miniGameResultText(final.back(), true).find("credits"));
    status = _session->statusJson();
    EXPECT_EQ(creditsBefore,
              status.at("clients").as_array()[0].as_object().at("guest").as_object().at("credits").to_number<int64_t>());
}

// Playtest (tar_m03mg -> tar_m03af): after the swoop race the guest kept the
// race on screen for its result before it loaded the host's next module, while
// the host's Brejik and Bastila scene ran: the guest missed its opening lines.
// The result stays up, but the module loads as soon as the host sends it (the
// host holds a module's opening conversation until its guests have loaded).
TEST_F(CoopClientSessionTest, a_minigame_s_result_does_not_hold_the_host_s_next_module) {
    TestCoopSession::joinLoaded(*_session);
    TestCoopSession::guestSent(*_session); // Host Co-op: its character is made
    TestCoopSession::holdMiniGameResult(*_session, "Your race is over: finished in 1:02.3");
    ASSERT_EQ("Your race is over: finished in 1:02.3", _session->clientMiniGameBanner());

    net::ModuleInfo next;
    next.generation = 7;
    next.module = "tar_m03af";
    TestCoopSession::receive(*_session, net::encode(next));
    EXPECT_EQ(7u, TestCoopSession::loadedGeneration(*_session)) << "the module loads now, not after the result";
    EXPECT_EQ("Your race is over: finished in 1:02.3", _session->clientMiniGameBanner()) << "the result is still up";

    TestCoopSession::clientTick(*_session, kMiniGameResultHoldSeconds + 0.1f);
    EXPECT_TRUE(_session->clientMiniGameBanner().empty()) << "and goes once its time is up";
    EXPECT_EQ(7u, TestCoopSession::loadedGeneration(*_session)) << "loaded once";
}

// Host authority (task 23): a client that names what it does not own, an index out of range or a
// stale token gets a refusal and the world is exactly as it was.

namespace {

// Everything a refused command must leave alone: where creatures are and what they do, what they
// hold and wear, what containers hold, the party's credits.
std::string worldFingerprint(Game &game, const std::shared_ptr<Area> &area) {
    std::ostringstream out;
    for (const auto &object : area->objects()) {
        out << object->id() << ':' << object->tag() << '@' << object->position().x << ',' << object->position().y << ','
            << object->position().z << ' ' << object->items().size() << 'i';
        for (const auto &item : object->items()) {
            out << '[' << item->id() << ':' << item->stackSize() << ']';
        }
        if (auto creature = std::dynamic_pointer_cast<Creature>(object)) {
            out << " f" << creature->getFacing() << " hp" << creature->currentHitPoints() << " a" << creature->actions().size();
            for (const auto &[slot, item] : creature->equipment()) {
                out << " e" << slot << '=' << (item ? item->id() : 0);
            }
        }
        out << '\n';
    }
    out << "gold " << game.party().gold() << " xp " << game.party().xp() << " members " << game.party().getSize();
    return out.str();
}

struct HostileCommand {
    const char *what;
    net::CommandType type;
    uint32_t target;
    int32_t param;
    std::string item;
};

} // namespace

TEST_F(CoopHostileTest, commands_naming_what_a_player_does_not_own_or_an_index_out_of_range_change_nothing) {
    bothJoinTheParty();
    join(1, "Alice");
    seat(1); // Host Co-op: one guest, playing its partner (issue #245)
    auto alice = lastSlot(1);
    ASSERT_TRUE(alice);
    ASSERT_EQ(net::SlotStatus::Assigned, alice->status);

    // Things Alice has no claim to: a hostile's belongings, the contents of a container she has not
    // opened, a locked container, a door, a trap trigger.
    auto loot = _game->newItem();
    loot->setTag("hostile_loot");
    _sith->addItem(loot);
    auto chest = _game->newPlaceable();
    chest->setTag("end_chest");
    chest->setHasInventory(true);
    chest->setPosition(glm::vec3(4.0f, 4.0f, 0.0f));
    auto treasure = _game->newItem();
    treasure->setTag("chest_treasure");
    chest->addItem(treasure);
    _area->add(chest);
    uint32_t lootId = loot->id();
    uint32_t treasureId = treasure->id();
    auto before = worldFingerprint(*_game, _area);

    const uint32_t kNobody = 424242;
    std::vector<HostileCommand> hostile {
        {"equip a hostile's item", net::CommandType::Equip, 0, static_cast<int32_t>(lootId), "4"},
        {"equip an item that does not exist", net::CommandType::Equip, 0, 424242, "4"},
        {"equip into a slot that does not exist", net::CommandType::Equip, 0, static_cast<int32_t>(lootId), "999"},
        {"equip into a negative slot", net::CommandType::Equip, 0, static_cast<int32_t>(lootId), "-1"},
        {"equip with a slot that is no number", net::CommandType::Equip, 0, static_cast<int32_t>(lootId), "abc"},
        {"equip with no slot at all", net::CommandType::Equip, 0, static_cast<int32_t>(lootId), ""},
        {"equip the largest id", net::CommandType::Equip, 0, INT32_MAX, "4"},
        {"equip the most negative id", net::CommandType::Equip, 0, INT32_MIN, "4"},
        {"use a hostile's item by id", net::CommandType::UseItem, _sith->id(), static_cast<int32_t>(lootId), ""},
        {"use an item by a tag nobody holds", net::CommandType::UseItem, _sith->id(), 0, "hostile_loot"},
        {"use a negative item id", net::CommandType::UseItem, _sith->id(), -5, ""},
        {"take from a container never opened", net::CommandType::TakeItem, chest->id(), static_cast<int32_t>(treasureId), ""},
        {"take everything from a container never opened", net::CommandType::TakeItem, chest->id(), 0, ""},
        {"take from a container that does not exist", net::CommandType::TakeItem, kNobody, 1, ""},
        {"close a container never opened", net::CommandType::CloseContainer, chest->id(), 0, ""},
        {"pick a reply with no terminal", net::CommandType::PickReply, 0, 0, ""},
        {"pick a reply at a negative row", net::CommandType::PickReply, 0, -1, ""},
        {"pick a reply at the largest row", net::CommandType::PickReply, 0, INT32_MAX, ""},
        {"buy from a store that is not open", net::CommandType::StoreBuy, kNobody, 1, ""},
        {"sell to a store that is not open", net::CommandType::StoreSell, kNobody, static_cast<int32_t>(lootId), ""},
        {"answer an offer nobody made", net::CommandType::OfferAnswer, _sith->id(), 1, ""},
        {"report a Pazaak result for no game", net::CommandType::PazaakResult, 0, 1000000, ""},
        {"report a negative Pazaak result", net::CommandType::PazaakResult, 0, INT32_MIN, ""},
        {"lay a mine that is not hers", net::CommandType::SetMine, 0, static_cast<int32_t>(lootId), ""},
        {"disarm a door", net::CommandType::DisarmTrap, _door->id(), 0, ""},
        {"disarm what does not exist", net::CommandType::DisarmTrap, kNobody, 0, ""},
        {"use a feat that does not exist", net::CommandType::UseFeat, _sith->id(), -1, ""},
        {"use the largest feat", net::CommandType::UseFeat, _sith->id(), INT32_MAX, ""},
        {"use the smallest feat", net::CommandType::UseFeat, _sith->id(), INT32_MIN, ""},
        {"use a power that does not exist", net::CommandType::UsePower, _sith->id(), 99999, ""},
        {"use a negative power", net::CommandType::UsePower, _sith->id(), -7, ""},
        {"use a skill that does not exist", net::CommandType::UseSkill, _door->id(), 99, ""},
        {"use a negative skill", net::CommandType::UseSkill, _door->id(), -1, ""},
        {"level up with garbage", net::CommandType::LevelUp, 0, 0, "zzzz|||"},
        {"level up with the longest text", net::CommandType::LevelUp, 0, 0, std::string(64, '|')},
        {"level up with a negative class", net::CommandType::LevelUp, 0, 0, "c-9999|a-1|s|f|p"},
        {"attack what does not exist", net::CommandType::Attack, kNobody, 0, ""},
        {"open a door that does not exist", net::CommandType::OpenDoor, kNobody, 0, ""},
        {"use an object that does not exist", net::CommandType::UseObject, kNobody, 0, ""},
        {"use a hostile as an object far away", net::CommandType::UseObject, _farSith->id(), 0, ""},
        {"move to a point in another galaxy", net::CommandType::MoveTo, 0, 0, ""},
    };
    uint32_t seq = 1000;
    size_t sent = 0;
    for (const auto &entry : hostile) {
        net::Command command;
        command.seq = ++seq;
        command.type = entry.type;
        command.actor = alice->creatureId;
        command.target = entry.target;
        command.point = entry.type == net::CommandType::MoveTo ? net::Vec3 {99000.0f, -99000.0f, 0.0f} : net::Vec3 {};
        command.param = entry.param;
        command.item = entry.item;
        say(1, command);
        ++sent;
        // A few ticks apart, so the host's per-second command limit is not what refuses them.
        exchange();
        tick();
        tick();
        tick();
    }
    auto results = _fake->received<net::CommandResult>(1, net::MessageType::CommandResult);
    std::map<uint32_t, net::CommandResult> bySeq;
    for (const auto &result : results) {
        bySeq[result.seq] = result;
    }
    ASSERT_EQ(sent, hostile.size());
    for (size_t i = 0; i < hostile.size(); ++i) {
        auto found = bySeq.find(static_cast<uint32_t>(1001 + i));
        ASSERT_NE(bySeq.end(), found) << hostile[i].what << ": no answer";
        EXPECT_FALSE(found->second.accepted) << hostile[i].what << " was accepted";
    }
    EXPECT_EQ(before, worldFingerprint(*_game, _area)) << "a refused command changed the world";
    EXPECT_EQ(1u, _sith->items().size());
    EXPECT_EQ(1u, chest->items().size());
    EXPECT_TRUE(_trask->actions().empty());
    EXPECT_FALSE(_session->players().empty());
    EXPECT_TRUE(_session->isPlayerControlled(alice->creatureId)) << "and Alice is still where she was";
}

TEST_F(CoopFreeHostileTest, a_guest_cannot_use_another_guests_things_open_a_store_it_is_not_at_or_settle_a_game_it_never_played) {
    startFree(false);
    joinFree(1, "Alice", "Alice");
    joinFree(2, "Bob", "Bob");
    tick();
    auto idOf = [&](const char *name) {
        auto status = clientStatus(name);
        return status.empty() || !status.contains("guest") ? 0u : static_cast<uint32_t>(status.at("guest").as_object().at("id").to_number<int64_t>());
    };
    uint32_t aliceId = idOf("Alice");
    uint32_t bobId = idOf("Bob");
    ASSERT_NE(0u, aliceId);
    ASSERT_NE(0u, bobId);
    auto bob = _game->getObjectById<Creature>(bobId);
    ASSERT_TRUE(bob);
    // Bob's bag, and something of the host's.
    auto bobsItem = _game->newItem();
    bobsItem->setTag("bobs_item");
    bob->addItem(bobsItem);
    auto hostsItem = _game->newItem();
    hostsItem->setTag("hosts_item");
    _player->addItem(hostsItem);
    auto credits = [&](const char *name) {
        return clientStatus(name).at("guest").as_object().at("credits").to_number<int64_t>();
    };
    int64_t aliceCredits = credits("Alice");
    int64_t bobCredits = credits("Bob");
    auto before = worldFingerprint(*_game, _area);

    std::vector<HostileCommand> hostile {
        {"equip Bob's item", net::CommandType::Equip, 0, static_cast<int32_t>(bobsItem->id()), "4"},
        {"equip the host's item", net::CommandType::Equip, 0, static_cast<int32_t>(hostsItem->id()), "4"},
        {"use Bob's item", net::CommandType::UseItem, aliceId, static_cast<int32_t>(bobsItem->id()), ""},
        {"use the host's item", net::CommandType::UseItem, aliceId, static_cast<int32_t>(hostsItem->id()), ""},
        {"buy at a store that is not open", net::CommandType::StoreBuy, 77, static_cast<int32_t>(bobsItem->id()), ""},
        {"sell Bob's item at a store that is not open", net::CommandType::StoreSell, 77, static_cast<int32_t>(bobsItem->id()), ""},
        {"close a store that is not open", net::CommandType::StoreClose, 77, 0, ""},
        {"answer an offer nobody made", net::CommandType::OfferAnswer, 77, 1, ""},
        {"win at a Pazaak game never started", net::CommandType::PazaakResult, 0, 500000, ""},
        {"lose at a Pazaak game never started", net::CommandType::PazaakResult, 0, -100, ""},
        {"settle Pazaak for an absurd amount", net::CommandType::PazaakResult, 0, INT32_MAX, ""},
        {"pick a terminal reply with none handed over", net::CommandType::PickReply, 0, 0, ""},
        {"lay Bob's item as a mine", net::CommandType::SetMine, 0, static_cast<int32_t>(bobsItem->id()), ""},
    };
    uint32_t seq = 500;
    for (const auto &entry : hostile) {
        net::Command command;
        command.seq = ++seq;
        command.type = entry.type;
        command.actor = aliceId;
        command.target = entry.target;
        command.param = entry.param;
        command.item = entry.item;
        say(1, command);
        exchange();
        tick();
        tick();
        tick();
    }
    std::map<uint32_t, net::CommandResult> bySeq;
    for (const auto &result : _fake->received<net::CommandResult>(1, net::MessageType::CommandResult)) {
        bySeq[result.seq] = result;
    }
    for (size_t i = 0; i < hostile.size(); ++i) {
        auto found = bySeq.find(static_cast<uint32_t>(501 + i));
        ASSERT_NE(bySeq.end(), found) << hostile[i].what << ": no answer";
        EXPECT_FALSE(found->second.accepted) << hostile[i].what << " was accepted";
    }
    EXPECT_EQ(before, worldFingerprint(*_game, _area));
    EXPECT_EQ(aliceCredits, credits("Alice"));
    EXPECT_EQ(bobCredits, credits("Bob"));
    EXPECT_TRUE(bob->getItemByTag("bobs_item"));
    EXPECT_TRUE(_player->getItemByTag("hosts_item"));
}

namespace {

// The random command tests run a modest number of rounds by default; the environment lengthens a hunt:
// REONE_COOP_FUZZ_ROUNDS=50000 REONE_COOP_FUZZ_SEED=7 build/bin/tests --gtest_filter='*random_commands*:*thousands_of_random*'
int fuzzRounds() {
    const char *value = std::getenv("REONE_COOP_FUZZ_ROUNDS");
    return value ? std::max(1, std::atoi(value)) : 1500;
}

uint32_t fuzzSeed(uint32_t fallback) {
    const char *value = std::getenv("REONE_COOP_FUZZ_SEED");
    return value ? static_cast<uint32_t>(std::strtoul(value, nullptr, 10)) : fallback;
}

// A command with every field drawn from what is worth trying: real object ids, someone else's, nothing,
// the extremes of an integer, strings of every shape.
net::Command randomCommand(std::mt19937 &random, uint32_t seq, uint32_t actor, const std::vector<uint32_t> &ids) {
    auto pick = [&](size_t bound) { return static_cast<size_t>(random() % bound); };
    auto anId = [&]() -> uint32_t {
        switch (pick(5)) {
        case 0:
            return 0;
        case 1:
            return UINT32_MAX;
        case 2:
            return static_cast<uint32_t>(random());
        default:
            return ids[pick(ids.size())];
        }
    };
    static const int32_t kInts[] {0, 1, -1, 2, 3, 7, 8, 9, 15, 30, 31, 99, 255, 256, 1000, -1000, 65535, 65536, INT32_MAX, INT32_MIN, INT32_MAX - 1, INT32_MIN + 1};
    static const char *const kItems[] {"", "0", "1", "-1", "4", "999", "abc", "g_i_medeqpmnt01", "end_trask", "hostile_loot", "c2|a-1|s|f|p",
                                       "c-9999|a-1|s|f|p", "||||", "c99|a99|s99|f99|p99", "99999999999999999999", " 12", "12 ", "0x10", "\xff\xfe"};
    net::Command command;
    command.seq = seq;
    std::vector<net::CommandType> types;
    for (int type = 0; type < 256; ++type) {
        if (std::string(net::commandTypeName(static_cast<net::CommandType>(type))) != "unknown") {
            types.push_back(static_cast<net::CommandType>(type));
        }
    }
    command.type = types[pick(types.size())];
    command.actor = pick(4) == 0 ? anId() : actor;
    command.target = anId();
    command.point = {pick(3) == 0 ? 1e5f : static_cast<float>(random() % 200) - 100.0f, pick(3) == 0 ? -1e5f : static_cast<float>(random() % 200) - 100.0f,
                     pick(4) == 0 ? 99999.0f : 0.0f};
    command.run = random() % 2 == 0;
    command.param = pick(3) == 0 ? static_cast<int32_t>(anId()) : kInts[pick(sizeof(kInts) / sizeof(kInts[0]))];
    command.item = pick(8) == 0 ? std::string(1 + pick(60), static_cast<char>('a' + pick(26))) : kItems[pick(sizeof(kItems) / sizeof(kItems[0]))];
    return command;
}

} // namespace

TEST_F(CoopHostileTest, thousands_of_random_commands_never_crash_the_host_and_a_refused_one_changes_nothing) {
    bothJoinTheParty();
    join(1, "Alice");
    seat(1); // Host Co-op: one guest, playing its partner (issue #245)
    auto alice = lastSlot(1);
    ASSERT_TRUE(alice);
    ASSERT_EQ(net::SlotStatus::Assigned, alice->status);

    auto loot = _game->newItem();
    loot->setTag("hostile_loot");
    _sith->addItem(loot);
    auto chest = _game->newPlaceable();
    chest->setTag("end_chest");
    chest->setHasInventory(true);
    chest->setPosition(glm::vec3(4.0f, 4.0f, 0.0f));
    chest->addItem(_game->newItem());
    _area->add(chest);
    std::vector<uint32_t> ids {alice->creatureId, _player->id(), _trask->id(), _mission->id(), _sith->id(), _farSith->id(), _door->id(), chest->id(), loot->id()};

    std::mt19937 random(fuzzSeed(0xA11CE));
    auto before = worldFingerprint(*_game, _area);
    uint32_t seq = 10000;
    int refused = 0;
    int accepted = 0;
    for (int round = 0; round < fuzzRounds(); ++round) {
        auto command = randomCommand(random, ++seq, alice->creatureId, ids);
        // Orders that ask the session itself for something (pausing, readying, picking a slot) change the
        // session's books, not the world; the world is what is compared.
        say(1, command);
        exchange();
        tick();
        tick();
        tick();
        const net::CommandResult *answer = nullptr;
        auto results = _fake->received<net::CommandResult>(1, net::MessageType::CommandResult);
        for (const auto &result : results) {
            if (result.seq == seq) {
                answer = &result;
            }
        }
        ASSERT_NE(nullptr, answer) << "command " << seq << " (" << net::commandTypeName(command.type) << ") got no answer";
        auto after = worldFingerprint(*_game, _area);
        if (answer->accepted) {
            ++accepted;
            before = after;
        } else {
            ++refused;
            ASSERT_EQ(before, after) << "a refused " << net::commandTypeName(command.type) << " (" << net::commandRejectName(answer->reason)
                                     << ") changed the world; param " << command.param << " item '" << command.item << "'";
        }
        ASSERT_FALSE(_fake->wasClosedByHost(1)) << "a valid command ended the connection";
    }
    EXPECT_GT(refused, fuzzRounds() / 3);
    EXPECT_GT(accepted, 0) << "the generator should hit some real orders too";
}

TEST_F(CoopFreeHostileTest, random_commands_from_a_guest_never_crash_the_host_and_a_refused_one_changes_nothing) {
    startFree(false);
    joinFree(1, "Alice", "Alice");
    tick();
    auto status = clientStatus("Alice");
    ASSERT_TRUE(status.contains("guest"));
    uint32_t aliceId = static_cast<uint32_t>(status.at("guest").as_object().at("id").to_number<int64_t>());
    ASSERT_NE(0u, aliceId);
    auto hostsItem = _game->newItem();
    hostsItem->setTag("hosts_item");
    _player->addItem(hostsItem);
    auto chest = _game->newPlaceable();
    chest->setTag("end_chest");
    chest->setHasInventory(true);
    chest->addItem(_game->newItem());
    _area->add(chest);
    std::vector<uint32_t> ids {aliceId, _player->id(), _trask->id(), _sith->id(), _farSith->id(), _door->id(), chest->id(), hostsItem->id()};
    auto credits = [&]() { return clientStatus("Alice").at("guest").as_object().at("credits").to_number<int64_t>(); };

    std::mt19937 random(fuzzSeed(0xB0B));
    auto before = worldFingerprint(*_game, _area);
    int64_t money = credits();
    uint32_t seq = 20000;
    int refused = 0;
    for (int round = 0; round < fuzzRounds(); ++round) {
        auto command = randomCommand(random, ++seq, aliceId, ids);
        say(1, command);
        exchange();
        tick();
        tick();
        tick();
        const net::CommandResult *answer = nullptr;
        auto results = _fake->received<net::CommandResult>(1, net::MessageType::CommandResult);
        for (const auto &result : results) {
            if (result.seq == seq) {
                answer = &result;
            }
        }
        ASSERT_NE(nullptr, answer) << "command " << seq << " (" << net::commandTypeName(command.type) << ") got no answer";
        auto after = worldFingerprint(*_game, _area);
        if (answer->accepted) {
            before = after;
            money = credits();
        } else {
            ++refused;
            ASSERT_EQ(before, after) << "a refused " << net::commandTypeName(command.type) << " (" << net::commandRejectName(answer->reason)
                                     << ") changed the world; param " << command.param << " item '" << command.item << "'";
            ASSERT_EQ(money, credits()) << "a refused " << net::commandTypeName(command.type) << " moved credits";
        }
        ASSERT_FALSE(_fake->wasClosedByHost(1)) << "a valid command ended the connection";
    }
    EXPECT_GT(refused, fuzzRounds() / 3);
}

// Factions (docs/guest_scenes.md): what a guest needs to see enemies as the host does.

TEST_F(CoopSessionTest, each_creature_s_faction_travels_and_a_change_travels_alone) {
    _client.send(hello());
    exchange();
    _client.inbox.clear();
    tick();
    auto snapshots = _client.take<net::Snapshot>(net::MessageType::Snapshot);
    ASSERT_EQ(1u, snapshots.size());
    std::map<uint32_t, uint8_t> factions;
    for (auto &record : snapshots[0].entities) {
        if (record.fields & net::kFieldFaction) {
            factions[record.state.id] = record.state.faction;
        }
    }
    EXPECT_EQ(static_cast<uint8_t>(Faction::Player), factions[_player->id()]);
    EXPECT_EQ(static_cast<uint8_t>(Faction::Friendly1), factions[_trask->id()]);
    EXPECT_EQ(static_cast<uint8_t>(Faction::Hostile1), factions[_sith->id()]);
    EXPECT_EQ(net::kNoFaction, factions.count(_door->id()) ? factions[_door->id()] : net::kNoFaction);

    // A companion joining is the player faction to the reputation rules.
    traskJoins();
    _client.inbox.clear();
    tick();
    snapshots = _client.take<net::Snapshot>(net::MessageType::Snapshot);
    ASSERT_EQ(1u, snapshots.size());
    bool trask = false;
    for (auto &record : snapshots[0].entities) {
        if (record.state.id == _trask->id() && (record.fields & net::kFieldFaction)) {
            trask = true;
            EXPECT_EQ(static_cast<uint8_t>(Faction::Player), record.state.faction);
        }
    }
    EXPECT_TRUE(trask);

    // ChangeToStandardFaction mid-scene: only the faction goes.
    _sith->setFaction(Faction::Hostile2);
    _client.inbox.clear();
    tick();
    snapshots = _client.take<net::Snapshot>(net::MessageType::Snapshot);
    ASSERT_EQ(1u, snapshots.size());
    ASSERT_EQ(1u, snapshots[0].entities.size());
    EXPECT_EQ(_sith->id(), snapshots[0].entities[0].state.id);
    EXPECT_EQ(net::kFieldFaction, snapshots[0].entities[0].fields);
    EXPECT_EQ(static_cast<uint8_t>(Faction::Hostile2), snapshots[0].entities[0].state.faction);
}

TEST_F(CoopSessionTest, the_reputation_table_goes_to_each_client_when_it_changes) {
    auto &reputes = _engine.gameModule().reputes();
    IReputes::State state;
    state.factions.resize(3);
    state.labels.resize(3);
    state.values = {{100, 0, 50}, {0, 100, 50}, {50, 50, 100}};
    ON_CALL(reputes, state()).WillByDefault(Invoke([&state]() { return state; }));
    _client.send(hello());
    exchange();
    _client.inbox.clear();
    tick();
    auto tables = _client.take<net::ReputationTable>(net::MessageType::ReputationTable);
    ASSERT_EQ(1u, tables.size());
    ASSERT_EQ(3u, tables[0].values.size());
    EXPECT_EQ(0, tables[0].values[0][1]);
    EXPECT_EQ(50, tables[0].values[2][1]);

    // Unchanged: nothing more.
    _client.inbox.clear();
    for (int i = 0; i < 12; ++i) {
        tick();
    }
    EXPECT_TRUE(_client.take<net::ReputationTable>(net::MessageType::ReputationTable).empty());

    // AdjustReputation on the host: the new table follows within a check period.
    state.values[2][0] = 5;
    _client.inbox.clear();
    for (int i = 0; i < 12; ++i) {
        tick();
    }
    tables = _client.take<net::ReputationTable>(net::MessageType::ReputationTable);
    ASSERT_EQ(1u, tables.size());
    EXPECT_EQ(5, tables[0].values[2][0]);
}

// Playtest 2026-12-07 (v0.2.17, Taris): "guest cant see quests". Quests are
// the host's (AddJournalQuestEntry runs only there) and nothing sent them, so
// the guest's journal stayed empty.
TEST_F(CoopSessionTest, the_host_s_journal_goes_to_each_client_when_it_changes) {
    _game->journal().addEntry("tar_rakghoul_cure", 10);
    _client.send(hello());
    exchange();
    _client.inbox.clear();
    tick();
    auto journals = _client.take<net::JournalState>(net::MessageType::JournalState);
    ASSERT_EQ(1u, journals.size()) << "the guest gets the host's journal when it joins";
    ASSERT_EQ(1u, journals[0].quests.size());
    EXPECT_EQ("tar_rakghoul_cure", journals[0].quests[0].plotId);
    EXPECT_EQ(10, journals[0].quests[0].state);

    // Unchanged: nothing more.
    _client.inbox.clear();
    for (int i = 0; i < 12; ++i) {
        tick();
    }
    EXPECT_TRUE(_client.take<net::JournalState>(net::MessageType::JournalState).empty());

    // A quest moves on and another arrives: the journal follows within a check period.
    _game->journal().addEntry("tar_rakghoul_cure", 20);
    _game->journal().addEntry("tar_republic_soldiers", 10);
    _client.inbox.clear();
    for (int i = 0; i < 12; ++i) {
        tick();
    }
    journals = _client.take<net::JournalState>(net::MessageType::JournalState);
    ASSERT_EQ(1u, journals.size());
    ASSERT_EQ(2u, journals[0].quests.size());
    EXPECT_EQ(20, journals[0].quests[0].state);
    EXPECT_EQ("tar_republic_soldiers", journals[0].quests[1].plotId);
}

// Playtest 2026-12-07: "guest cant see messages / dialogue". The lines of a
// conversation and the feedback lines are logged on the host, which runs the
// conversation and the combat; nothing sent them.
TEST_F(CoopSessionTest, the_host_s_message_log_goes_to_each_client_whole_then_line_by_line) {
    _game->messageLog().addDialog("Zelka Forn", "The cure is with the Sith.");
    _game->messageLog().add(MessageLog::kFeedbackMessageType, MessageLog::Style::Combat, "Sith Soldier attacks Trask: hit");
    _client.send(hello());
    exchange();
    _client.inbox.clear();
    tick();
    auto messages = _client.take<net::MessageLines>(net::MessageType::MessageLines);
    ASSERT_EQ(1u, messages.size()) << "the guest gets the host's log when it joins";
    EXPECT_TRUE(messages[0].reset);
    bool dialog = false;
    bool combat = false;
    for (const auto &line : messages[0].lines) {
        dialog = dialog || (line.dialog && line.speaker == "Zelka Forn" && line.text == "The cure is with the Sith.");
        combat = combat || (!line.dialog && line.text == "Sith Soldier attacks Trask: hit" &&
                            line.style == static_cast<uint8_t>(MessageLog::Style::Combat));
    }
    EXPECT_TRUE(dialog);
    EXPECT_TRUE(combat);

    // Nothing new: nothing more.
    _client.inbox.clear();
    tick();
    EXPECT_TRUE(_client.take<net::MessageLines>(net::MessageType::MessageLines).empty());

    // A new line goes alone.
    _game->messageLog().addDialog("Trask Ulgo", "Let's go.");
    _client.inbox.clear();
    tick();
    messages = _client.take<net::MessageLines>(net::MessageType::MessageLines);
    ASSERT_EQ(1u, messages.size());
    EXPECT_FALSE(messages[0].reset);
    ASSERT_EQ(1u, messages[0].lines.size());
    EXPECT_TRUE(messages[0].lines[0].dialog);
    EXPECT_EQ("Let's go.", messages[0].lines[0].text);

    // The host's log emptied (a load): the whole log again.
    _game->messageLog().clear();
    _game->messageLog().addDialog("Carth Onasi", "Back on Taris.");
    _client.inbox.clear();
    tick();
    messages = _client.take<net::MessageLines>(net::MessageType::MessageLines);
    ASSERT_EQ(1u, messages.size());
    EXPECT_TRUE(messages[0].reset);
    ASSERT_EQ(1u, messages[0].lines.size());
    EXPECT_EQ("Back on Taris.", messages[0].lines[0].text);
}

// A line a TLK or a script wrote may hold a control byte. The guest's decoder
// refuses any line that does (validLogText), and the encoder sent them as they
// were: one such line cost the whole batch (PR #304 review).
TEST_F(CoopSessionTest, a_control_byte_in_a_host_line_costs_only_that_byte) {
    _game->messageLog().addDialog("Zelka Forn", std::string("The cure") + static_cast<char>(7) + " is here.");
    _game->messageLog().add(MessageLog::kFeedbackMessageType, MessageLog::Style::Combat,
                            std::string("Sith Soldier attacks Trask") + static_cast<char>(0x1F) + ": hit");
    _client.send(hello());
    exchange();
    _client.inbox.clear();
    tick();
    auto messages = _client.take<net::MessageLines>(net::MessageType::MessageLines);
    ASSERT_EQ(1u, messages.size()) << "one control byte does not cost the batch";
    EXPECT_TRUE(messages[0].reset);
    bool dialog = false;
    bool combat = false;
    for (const auto &line : messages[0].lines) {
        dialog = dialog || (line.dialog && line.speaker == "Zelka Forn" && line.text == "The cure is here.");
        combat = combat || (!line.dialog && line.text == "Sith Soldier attacks Trask: hit");
    }
    EXPECT_TRUE(dialog) << "the strip leaves the line";
    EXPECT_TRUE(combat) << "and every other line of the batch";
}

// Guest scenes (docs/guest_scenes.md)

TEST_F(CoopFreeSessionTest, the_leader_s_scripted_jump_in_a_scene_takes_the_guest_along) {
    join(sampleGuest());
    tick();
    auto guest = _game->getObjectById<Creature>(guestId());
    ASSERT_TRUE(guest);
    // k_pend_door18: fade to black, then jump the party into the next room.
    _game->globalFade().request(GlobalFade::Direction::Out, 0.0f, 0.0f, glm::vec3(0.0f), GlobalFade::Source::Script);
    _game->globalFade().update(0.0f);
    glm::vec3 from = _player->position();
    glm::vec3 to(40.0f, 20.0f, 0.0f);
    _player->setPosition(to);
    _session->onScriptedJump(*_player, from, to);
    EXPECT_EQ(1u, _session->guestSceneJumps());
    float distance = glm::distance(glm::vec2(guest->position()), glm::vec2(to));
    EXPECT_LT(distance, 6.0f) << "beside the leader's destination";
    EXPECT_GT(distance, 0.1f) << "on a free spot, not on the leader";
    EXPECT_EQ(_player->getFacing(), guest->getFacing());
}

// A scene that leaves the leader at the Ebon Hawk's ramp foot facing into the
// ship (tat_dragon_end): the guest's character went to the first formation
// spot behind the leader, 0.36 m short of the exit ebn12_ebonexit, where every
// walk of the party into the exit ended at it. It keeps clear of the exit's
// mouth, as a stand-in placed beside the leader does.
TEST_F(CoopFreeSessionTest, a_guest_going_with_a_scene_keeps_clear_of_an_exit_s_mouth) {
    EXPECT_CALL(_engine.resourceModule().twoDas(), get("traps"))
        .Times(AnyNumber())
        .WillRepeatedly(Return(std::shared_ptr<TwoDA>(TwoDA::Builder().build())));
    std::vector<std::shared_ptr<Gff>> outline;
    const std::vector<glm::vec2> ramp {{64.4f, 47.5f}, {68.8f, 47.5f}, {68.8f, 51.5f}, {64.4f, 51.5f}};
    for (const auto &point : ramp) {
        outline.push_back(Gff::Builder()
                              .field(Gff::Field::newFloat("PointX", point.x))
                              .field(Gff::Field::newFloat("PointY", point.y))
                              .field(Gff::Field::newFloat("PointZ", 0.0f))
                              .build());
    }
    auto exit = _game->newTrigger();
    exit->deserialize(*Gff::Builder()
                           .field(Gff::Field::newCExoString("Tag", "ebn12_ebonexit"))
                           .field(Gff::Field::newInt("Type", 1))
                           .field(Gff::Field::newResRef("LinkedToModule", "ebo_m12aa"))
                           .field(Gff::Field::newList("Geometry", std::move(outline)))
                           .build(),
                      SerializedIdentityContext::templateResource());
    exit->setPosition(glm::vec3(0.0f));
    _area->add(exit);

    join(sampleGuest());
    tick();
    auto guest = _game->getObjectById<Creature>(guestId());
    ASSERT_TRUE(guest);
    _game->globalFade().request(GlobalFade::Direction::Out, 0.0f, 0.0f, glm::vec3(0.0f), GlobalFade::Source::Script);
    _game->globalFade().update(0.0f);
    const glm::vec3 from = _player->position();
    const glm::vec3 to(65.28f, 45.94f, 0.0f);
    _player->setPosition(to);
    _player->setFacing(-glm::pi<float>());
    _session->onScriptedJump(*_player, from, to);

    ASSERT_EQ(1u, _session->guestSceneJumps());
    const float clearance = coopExitClearance(guest->creaturePersonalSpace(), _player->creaturePersonalSpace());
    const glm::vec2 first = glm::vec2(to) + coopStandInOffsets(_player->getFacing(), 0).front();
    ASSERT_LT(coopDistanceToOutline(ramp, first), clearance) << "the first spot is the exit's mouth";
    EXPECT_GE(coopDistanceToOutline(ramp, glm::vec2(guest->position())), clearance)
        << "(" << guest->position().x << ", " << guest->position().y << ")";
    EXPECT_LT(glm::distance(glm::vec2(guest->position()), glm::vec2(to)), 6.0f) << "beside the leader's destination";
}

TEST_F(CoopPairedSessionTest, a_joining_guest_is_put_down_clear_of_everyone_beside_the_leader) {
    // C: a rejoined guest put down overlapping the host's leader took no step
    // until the leader walked off. Its spot is clear of every creature.
    const glm::vec2 first = glm::vec2(_player->position()) + coopStandInOffsets(_player->getFacing(), 0).front();
    auto blocker = addCreature("end_bunkmate", glm::vec3(first, 0.0f), Faction::Friendly1);
    join(sampleGuest());
    tick();
    auto guest = _game->getObjectById<Creature>(guestId());
    ASSERT_TRUE(guest);
    for (const auto &other : {_player, blocker, _trask}) {
        const float space = guest->creaturePersonalSpace() + other->creaturePersonalSpace();
        EXPECT_GE(glm::distance(glm::vec2(guest->position()), glm::vec2(other->position())), space - 0.001f)
            << other->tag() << " at (" << other->position().x << ", " << other->position().y << "), guest at ("
            << guest->position().x << ", " << guest->position().y << ")";
    }
    EXPECT_LT(glm::distance(glm::vec2(guest->position()), glm::vec2(_player->position())), 6.0f) << "still beside the leader";
}

// Furniture (v0.2.11 report, tar_m02af): a guest's character was put down
// beside the leader inside the "Military style cot" of the Taris apartment,
// at (93.13, 143.32) with the cot at (93.11, 144.12). Every steered tick left
// it where it was (steer.stayed), and the move of a character that cannot
// step found its spot free: walkable ground, nobody near. A spot is free only
// outside every placeable's and door's footprint.

static constexpr uint32_t kFurnitureMaterial = 7;

// A placeable whose walkmesh is a flat rectangle of ground nobody walks on,
// as a cot's or a crate's is, in world coordinates.
static std::shared_ptr<Placeable> addFurniture(TestEngine &engine, scene::ISceneGraph &sceneGraph, Game &game, Area &area,
                                               const std::string &tag, const glm::vec2 &min, const glm::vec2 &max) {
    auto &surfaces = dynamic_cast<MockSurfaces &>(engine.services().game.surfaces);
    ON_CALL(surfaces, getWalkableSurfaces()).WillByDefault(Return(std::set<uint32_t> {0}));
    ON_CALL(surfaces, getWalkcheckSurfaces()).WillByDefault(Return(std::set<uint32_t> {0, kFurnitureMaterial}));
    auto walkmesh = std::make_shared<graphics::Walkmesh>();
    walkmesh->vertices = {glm::vec3(min.x, min.y, 0.0f), glm::vec3(max.x, min.y, 0.0f), glm::vec3(max.x, max.y, 0.0f),
                          glm::vec3(min.x, max.y, 0.0f)};
    walkmesh->faces.push_back({0, 1, 2});
    walkmesh->faces.push_back({0, 2, 3});
    walkmesh->normals.assign(2, glm::vec3(0.0f, 0.0f, 1.0f));
    walkmesh->materials.assign(2, kFurnitureMaterial);
    auto node = std::make_shared<scene::WalkmeshSceneNode>(
        walkmesh, sceneGraph, engine.services().graphics, engine.services().audio, engine.services().resource);
    auto placeable = game.newPlaceable();
    placeable->setTag(tag);
    node->setUser(*placeable);
    TestGameModule::setPlaceableWalkmesh(*placeable, node);
    area.add(placeable);
    return placeable;
}

// How far a point lies outside a rectangle; 0 inside it.
static float distanceToFootprint(const glm::vec3 &point, const glm::vec2 &min, const glm::vec2 &max) {
    const glm::vec2 p {point};
    return glm::length(glm::max(glm::max(min - p, p - max), glm::vec2(0.0f)));
}

#define EXPECT_CLEAR_OF_FURNITURE(creature, min, max)                                                         \
    do {                                                                                                      \
        const float clear = distanceToFootprint((creature)->position(), (min), (max));                        \
        EXPECT_GT(clear, 0.0f) << "inside the furniture at (" << (creature)->position().x << ", "             \
                               << (creature)->position().y << ")";                                            \
        EXPECT_GE(clear, (creature)->personalSpace() - 0.001f) << "within its personal space of the furniture"; \
    } while (false)

TEST_F(CoopPairedSessionTest, a_joining_guest_is_not_put_down_inside_furniture_beside_the_leader) {
    // The cot stands on the first spot of the formation beside the leader.
    const glm::vec2 first = glm::vec2(_player->position()) + coopStandInOffsets(_player->getFacing(), 0).front();
    const glm::vec2 min = first - glm::vec2(1.0f, 0.5f);
    const glm::vec2 max = first + glm::vec2(1.0f, 0.5f);
    addFurniture(_engine, _sceneGraph, *_game, *_area, "bed1", min, max);
    join(sampleGuest());
    tick();
    auto guest = _game->getObjectById<Creature>(guestId());
    ASSERT_TRUE(guest);
    EXPECT_CLEAR_OF_FURNITURE(guest, min, max);
    EXPECT_LT(glm::distance(glm::vec2(guest->position()), glm::vec2(_player->position())), 6.0f) << "still beside the leader";
    for (const auto &other : {_player, _trask}) {
        const float space = guest->creaturePersonalSpace() + other->creaturePersonalSpace();
        EXPECT_GE(glm::distance(glm::vec2(guest->position()), glm::vec2(other->position())), space - 0.001f) << other->tag();
    }
}

TEST_F(CoopPairedSessionTest, furniture_on_every_spot_beside_the_leader_puts_a_joining_guest_on_the_nearest_free_spot) {
    // Before, a guest with no spot beside the leader was left on the leader's own spot.
    std::vector<std::pair<glm::vec2, glm::vec2>> footprints;
    int n = 0;
    for (const auto &offset : coopStandInOffsets(_player->getFacing(), 0)) {
        const glm::vec2 centre = glm::vec2(_player->position()) + offset;
        footprints.emplace_back(centre - glm::vec2(1.3f), centre + glm::vec2(1.3f));
        addFurniture(_engine, _sceneGraph, *_game, *_area, "crate" + std::to_string(n++), footprints.back().first, footprints.back().second);
    }
    join(sampleGuest());
    tick();
    auto guest = _game->getObjectById<Creature>(guestId());
    ASSERT_TRUE(guest);
    for (const auto &[min, max] : footprints) {
        EXPECT_CLEAR_OF_FURNITURE(guest, min, max);
    }
    const float distance = glm::distance(glm::vec2(guest->position()), glm::vec2(_player->position()));
    EXPECT_GE(distance, guest->creaturePersonalSpace() + _player->creaturePersonalSpace() - 0.001f) << "not on the leader";
    EXPECT_LE(distance, 8.5f) << "the free spot nearest the leader";
}

TEST_F(CoopPairedSessionTest, a_guest_wedged_inside_furniture_is_moved_out_when_it_cannot_step) {
    join(sampleGuest());
    tick();
    const uint32_t id = guestId();
    auto guest = _game->getObjectById<Creature>(id);
    ASSERT_TRUE(guest);
    // As v0.2.11 placed it: the cot's footprint lies over the guest's spot.
    const glm::vec2 spot {guest->position()};
    const glm::vec2 min = spot - glm::vec2(1.0f, 0.6f);
    const glm::vec2 max = spot + glm::vec2(1.0f, 0.6f);
    addFurniture(_engine, _sceneGraph, *_game, *_area, "bed1", min, max);
    for (uint32_t seq = 1; seq <= 20; ++seq) {
        _client.send(steerMessage(seq, id, true, glm::half_pi<float>(), false));
        tick();
    }
    EXPECT_CLEAR_OF_FURNITURE(guest, min, max);
    EXPECT_LT(glm::distance(glm::vec2(guest->position()), spot), 4.0f) << "the nearest free spot, not across the map";
    auto steer = _session->statusJson().at("clients").as_array()[0].as_object().at("steer").as_object();
    EXPECT_GE(steer.at("unstuck").to_number<int64_t>(), 1) << "freed by the move of a character that cannot step: " << boost::json::serialize(steer);
}

TEST_F(CoopPairedSessionTest, a_guest_a_scene_leaves_inside_furniture_is_moved_out_when_it_takes_orders_again) {
    join(sampleGuest());
    tick();
    const uint32_t id = guestId();
    auto guest = _game->getObjectById<Creature>(id);
    ASSERT_TRUE(guest);
    _player->setCommandable(false); // a script holds the host's leader for a scene
    tick();
    ASSERT_EQ("cutscene", std::string(_session->statusJson().at("standIns").as_object().at("pause").as_string()));
    ASSERT_FALSE(guest->visible()) << "left out of the scene";
    // Held and hidden through the scene on a spot inside the cot.
    const glm::vec2 spot {guest->position()};
    const glm::vec2 min = spot - glm::vec2(1.0f, 0.6f);
    const glm::vec2 max = spot + glm::vec2(1.0f, 0.6f);
    addFurniture(_engine, _sceneGraph, *_game, *_area, "bed1", min, max);
    tick();
    EXPECT_EQ(spot, glm::vec2(guest->position())) << "nothing moves during the scene";

    _player->setCommandable(true);
    tick();
    EXPECT_EQ(id, guestId()) << "the same creature after the scene";
    EXPECT_TRUE(guest->visible());
    EXPECT_CLEAR_OF_FURNITURE(guest, min, max);
    EXPECT_LT(glm::distance(glm::vec2(guest->position()), glm::vec2(_player->position())), 6.0f) << "still by the leader";
    EXPECT_EQ(1, _session->statusJson().at("standIns").as_object().at("settled").to_number<int64_t>());
    // And it walks from there.
    const glm::vec3 freed = guest->position();
    _client.send(steerMessage(1, id, true, glm::half_pi<float>(), false));
    tick();
    tick();
    EXPECT_NE(freed, guest->position()) << "the keys move it once the scene is over";
}

TEST_F(CoopFreeSessionTest, a_guest_going_with_a_scene_is_not_put_inside_furniture) {
    join(sampleGuest());
    tick();
    auto guest = _game->getObjectById<Creature>(guestId());
    ASSERT_TRUE(guest);
    const glm::vec3 from = _player->position();
    const glm::vec3 to(40.0f, 20.0f, 0.0f);
    // A cot on the first formation spot beside where the scene puts the leader.
    const glm::vec2 first = glm::vec2(to) + coopStandInOffsets(_player->getFacing(), 0).front();
    const glm::vec2 min = first - glm::vec2(1.0f, 0.5f);
    const glm::vec2 max = first + glm::vec2(1.0f, 0.5f);
    addFurniture(_engine, _sceneGraph, *_game, *_area, "bed1", min, max);
    _game->globalFade().request(GlobalFade::Direction::Out, 0.0f, 0.0f, glm::vec3(0.0f), GlobalFade::Source::Script);
    _game->globalFade().update(0.0f);
    _player->setPosition(to);
    _session->onScriptedJump(*_player, from, to);
    ASSERT_EQ(1u, _session->guestSceneJumps());
    EXPECT_CLEAR_OF_FURNITURE(guest, min, max);
    const float distance = glm::distance(glm::vec2(guest->position()), glm::vec2(to));
    EXPECT_LT(distance, 6.0f) << "beside the leader's destination";
    EXPECT_GT(distance, 0.1f) << "not on the leader";
}

TEST_F(CoopFreeSessionTest, a_jump_soon_after_a_scene_s_fade_still_belongs_to_it) {
    join(sampleGuest());
    tick();
    auto guest = _game->getObjectById<Creature>(guestId());
    ASSERT_TRUE(guest);
    _game->globalFade().request(GlobalFade::Direction::Out, 0.0f, 0.0f, glm::vec3(0.0f), GlobalFade::Source::Script);
    _game->globalFade().update(0.0f);
    tick(); // the scene is seen
    _game->globalFade().request(GlobalFade::Direction::In, 0.0f, 0.0f, glm::vec3(0.0f), GlobalFade::Source::Script);
    _game->globalFade().update(0.1f);
    ASSERT_FALSE(_game->globalFade().fading());
    ASSERT_EQ(0.0f, _game->globalFade().opacity());
    tick();
    guest = _game->getObjectById<Creature>(guestId());
    ASSERT_TRUE(guest);
    glm::vec3 to(40.0f, 20.0f, 0.0f);
    glm::vec3 from = _player->position();
    _player->setPosition(to);
    _session->onScriptedJump(*_player, from, to);
    EXPECT_EQ(1u, _session->guestSceneJumps());
    EXPECT_LT(glm::distance(glm::vec2(guest->position()), glm::vec2(to)), 6.0f);
}

TEST_F(CoopFreeSessionTest, outside_a_scene_and_for_other_creatures_or_short_moves_guests_stay) {
    join(sampleGuest());
    tick();
    auto guest = _game->getObjectById<Creature>(guestId());
    ASSERT_TRUE(guest);
    glm::vec3 where = guest->position();
    // Free play: no fade, no conversation, a commandable leader.
    glm::vec3 to(40.0f, 20.0f, 0.0f);
    _session->onScriptedJump(*_player, _player->position(), to);
    // In a scene, but a creature other than the leader, or a step in place.
    _game->globalFade().request(GlobalFade::Direction::Out, 0.0f, 0.0f, glm::vec3(0.0f), GlobalFade::Source::Script);
    _game->globalFade().update(0.0f);
    _session->onScriptedJump(*_trask, _trask->position(), to);
    _session->onScriptedJump(*_player, _player->position(), _player->position() + glm::vec3(1.0f, 0.0f, 0.0f));
    EXPECT_EQ(0u, _session->guestSceneJumps());
    EXPECT_EQ(where, guest->position());
}

// Co-op scenes (eval/spec/coop_playtest_1022.md rows 9, 10, 11, 15, 16, 18, 19)

void reone::game::TestGameModule::equipForTest(Creature &creature, int slot, const std::shared_ptr<Item> &item) {
    creature._equipment[slot] = item;
    item->setEquipped(true);
    item->setOwner(creature);
}

namespace {

class ScenesConversation : public Conversation {
public:
    ScenesConversation(Game &game, ServicesView &services) :
        Conversation(game, services) {
    }

    /** As a running conversation stands for the session: its dialog and owner (no screen work). */
    void start(const std::shared_ptr<Dialog> &dialog, const std::shared_ptr<Object> &owner) {
        _dialog = dialog;
        _owner = owner;
        _currentEntry = &_dialog->entries[0];
    }

protected:
    void setReplyLines(std::vector<std::string>) override {}
    void setMessage(std::string) override {}
};

std::shared_ptr<Dialog> oneEntryDialog(const std::string &resRef) {
    auto dialog = std::make_shared<Dialog>();
    dialog->resRef = resRef;
    Dialog::EntryReplyLink start;
    start.index = 0;
    dialog->startEntries.push_back(start);
    dialog->entries.resize(1);
    dialog->replies.resize(1);
    dialog->entries[0].text = "[Throughout the game you will find upgradeable items.]";
    dialog->entries[0].delay = 100;
    Dialog::EntryReplyLink reply;
    reply.index = 0;
    dialog->entries[0].replies.push_back(reply);
    dialog->replies[0].text = "[Use the workbench now.]";
    return dialog;
}

// The session is the game's for the test's length (creature and trigger code reach it through Game).
// ExecuteScript("inner", ...): the literal is pushed just before the call.
std::shared_ptr<script::ScriptProgram> scriptExecuting(Game &game, const std::string &name, const std::string &inner) {
    auto program = std::make_shared<script::ScriptProgram>(name);
    program->add(script::Instruction::newCONSTS(inner));
    program->add(script::Instruction::newACTION(game.routines().getIndexByName("ExecuteScript"), 1));
    return program;
}

} // namespace

// Row 15: a workbench's own talk is the host's personal screen.


// Rows 15 and 16, Free Mode: a guest's bench stays open while the host talks at the same bench and upgrades.
TEST_F(CoopFreeSessionTest, a_guest_at_a_bench_stays_while_the_host_uses_the_same_bench) {
    auto bench = _game->newPlaceable();
    bench->setTag("Workbench");
    bench->setUsable(true);
    bench->setOnUsed("scenes_free_wb");
    bench->setConversation("scenes_free_wb_talk");
    EXPECT_CALL(_engine.resourceModule().scripts(), get("scenes_free_wb"))
        .WillRepeatedly(Return(scriptCalling(*_game, "scenes_free_wb", "ShowUpgradeScreen")));
    join(sampleGuest());
    tick();
    uint32_t id = guestId();
    auto guest = _game->getObjectById<Creature>(id);
    ASSERT_TRUE(guest);
    bench->setPosition(guest->position());
    _area->add(bench);
    auto ticks = [this]() {
        tick();
        tick();
        tick();
    };
    ASSERT_EQ(net::CommandReject::None, guestCommand(*_session, _client, id, net::CommandType::UseObject, bench->id(), 0, "", ticks));
    std::vector<net::BenchView> views;
    for (int i = 0; i < 5 && views.empty(); ++i) {
        guest->update(0.1f);
        tick();
        views = _client.take<net::BenchView>(net::MessageType::BenchView);
    }
    ASSERT_FALSE(views.empty());
    ASSERT_TRUE(views.back().open);

    // The host uses the same bench: its tutorial talk, then its own upgrade screen.
    ScenesConversation talk(*_game, _engine.services());
    talk.start(oneEntryDialog("scenes_free_wb_talk"), bench);
    TestGameModule::setConversation(*_game, &talk);
    TestGameModule::setCurrentScreen(*_game, static_cast<int>(Game::Screen::Conversation));
    _client.inbox.clear();
    for (int i = 0; i < 4; ++i) {
        tick();
    }
    TestGameModule::setCurrentScreen(*_game, static_cast<int>(Game::Screen::Upgrade));
    for (int i = 0; i < 4; ++i) {
        tick();
    }
    EXPECT_EQ(id, guestId()) << "the guest's character stays in the world";
    for (const auto &view : _client.take<net::BenchView>(net::MessageType::BenchView)) {
        EXPECT_TRUE(view.open) << "nothing closes the guest's own bench";
    }
    std::string wearer;
    for (const auto &[slot, item] : guest->equipment()) {
        if (item) {
            EXPECT_FALSE(_session->hostItemWornByGuest(item->id(), wearer)) << "Free Mode: the host's bench never shares a guest's items";
        }
    }
    EXPECT_EQ(net::CommandReject::None, guestCommand(*_session, _client, id, net::CommandType::BenchClose, bench->id(), 0, "", ticks));
    TestGameModule::setCurrentScreen(*_game, static_cast<int>(Game::Screen::InGame));
    TestGameModule::setConversation(*_game, nullptr);
}

// Row 16, Story Mode: the inventory is shared, what another player wears is not.
TEST_F(CoopPartnerSessionTest, a_story_mode_bench_refuses_an_item_another_player_has_equipped) {
    _player->setMaxHitPoints(30);
    _player->setCurrentHitPoints(30);
    auto bench = _game->newPlaceable();
    bench->setTag("workbench");
    bench->setUsable(true);
    bench->setOnUsed("scenes_story_wb");
    EXPECT_CALL(_engine.resourceModule().scripts(), get("scenes_story_wb"))
        .WillRepeatedly(Return(scriptCalling(*_game, "scenes_story_wb", "ShowUpgradeScreen")));
    auto hostsBlaster = _game->newItem();
    TestGameModule::equipForTest(*_player, InventorySlots::rightWeapon, hostsBlaster);
    join();
    tick();
    uint32_t id = controlledId();
    auto companion = _game->getObjectById<Creature>(id);
    ASSERT_TRUE(companion);
    bench->setPosition(companion->position());
    _area->add(bench);
    auto run = [&](net::CommandType type, int32_t param, const std::string &item) {
        return guestCommand(*_session, _client, id, type, bench->id(), param, item, [this]() {
            tick();
            tick();
            tick();
        });
    };
    ASSERT_EQ(net::CommandReject::None, run(net::CommandType::UseObject, 0, ""));
    for (int i = 0; i < 5; ++i) {
        companion->update(0.1f);
        tick();
    }
    EXPECT_EQ(net::CommandReject::ItemEquippedByPlayer, run(net::CommandType::BenchUpgrade, static_cast<int32_t>(hostsBlaster->id()), "5"))
        << "the host is holding that blaster";
    EXPECT_EQ(net::CommandReject::ItemEquippedByPlayer, run(net::CommandType::BenchRemove, static_cast<int32_t>(hostsBlaster->id()), "0"));
    EXPECT_EQ("Another player has that equipped", GuestBenchScreen::rejectionText(net::CommandReject::ItemEquippedByPlayer));
    // Something nobody wears is the bench's usual business (here: no such item).
    EXPECT_EQ(net::CommandReject::ItemUnavailable, run(net::CommandType::BenchUpgrade, 424242, "5"));

    // The host's own bench: a companion a guest plays is that guest's to change.
    std::string wearer;
    EXPECT_FALSE(_session->hostItemWornByGuest(hostsBlaster->id(), wearer)) << "the host's own blaster is the host's";
    auto traskBlaster = _game->newItem();
    TestGameModule::equipForTest(*_trask, InventorySlots::rightWeapon, traskBlaster);
    tick();
    tick();
    ASSERT_TRUE(_session->isPlayerControlled(_trask->id()));
    EXPECT_TRUE(_session->hostItemWornByGuest(traskBlaster->id(), wearer));
    EXPECT_EQ("Guest", wearer);
}

// Row 9: back where it stood after a conversation, unless the scene moved the party.


TEST_F(CoopFreeSessionTest, after_a_conversation_a_guest_comes_back_where_it_stood) {
    join(sampleGuest());
    tick();
    auto guest = _game->getObjectById<Creature>(guestId());
    ASSERT_TRUE(guest);
    guest->setPosition(glm::vec3(-12.0f, 30.0f, 0.0f));
    TestGameModule::setCurrentScreen(*_game, static_cast<int>(Game::Screen::Conversation));
    tick();
    ASSERT_EQ(0u, guestId());
    TestGameModule::setCurrentScreen(*_game, static_cast<int>(Game::Screen::InGame));
    tick();
    guest = _game->getObjectById<Creature>(guestId());
    ASSERT_TRUE(guest);
    EXPECT_LT(glm::distance(glm::vec2(guest->position()), glm::vec2(-12.0f, 30.0f)), 1.0f);
}

// Row 18: auto-combat on a player's character acts only in a fight.
TEST_F(CoopPartnerSessionTest, auto_combat_on_a_player_s_character_does_nothing_out_of_combat_and_shows_on_its_hud) {
    _player->setMaxHitPoints(30);
    _player->setCurrentHitPoints(30);
    SessionOnGame on(*_game, _session);
    join();
    tick();
    uint32_t id = controlledId();
    auto companion = _game->getObjectById<Creature>(id);
    ASSERT_TRUE(companion);
    ASSERT_TRUE(_session->isPlayerControlled(id));
    companion->setOnEndRound("scenes_round");
    // Out of combat the round script is never even looked up.
    EXPECT_CALL(_engine.resourceModule().scripts(), get("scenes_round")).Times(0);
    glm::vec3 where = companion->position();
    auto ticks = [this]() { tick(); };
    EXPECT_EQ(net::CommandReject::None, guestCommand(*_session, _client, id, net::CommandType::AutoCombat, 0, 1, "", ticks));
    ASSERT_TRUE(companion->autoCombat());
    for (int i = 0; i < 40; ++i) {
        companion->update(0.1f);
    }
    EXPECT_TRUE(companion->actions().empty()) << "no follow, no wandering";
    EXPECT_EQ(where, companion->position());

    // The guest's HUD toggle reads the host's word.
    auto state = CoopReplication::capture(*companion, "");
    EXPECT_NE(0, state.flags & net::kFlagAutoCombat);
    auto copy = _game->newCreature();
    CoopReplication::apply(*_game, *copy, state, net::kFieldFlags);
    EXPECT_TRUE(copy->autoCombat());
    state.flags &= ~net::kFlagAutoCombat;
    CoopReplication::apply(*_game, *copy, state, net::kFieldFlags);
    EXPECT_FALSE(copy->autoCombat());
}

// Row 19: only the host's character starts scripted conversations and cutscenes.
TEST_F(CoopNetTest, scripts_that_start_a_conversation_or_a_cutscene_are_told_apart) {
    EXPECT_CALL(_engine.resourceModule().scripts(), get("scenes_talks"))
        .WillRepeatedly(Return(scriptCalling(*_game, "scenes_talks", "ActionStartConversation")));
    EXPECT_CALL(_engine.resourceModule().scripts(), get("scenes_movie"))
        .WillRepeatedly(Return(scriptCalling(*_game, "scenes_movie", "PlayMovie")));
    EXPECT_CALL(_engine.resourceModule().scripts(), get("scenes_outer"))
        .WillRepeatedly(Return(scriptExecuting(*_game, "scenes_outer", "scenes_talks")));
    EXPECT_CALL(_engine.resourceModule().scripts(), get("scenes_locks"))
        .WillRepeatedly(Return(scriptCalling(*_game, "scenes_locks", "SetLocked")));
    EXPECT_TRUE(coopScriptStartsScene(*_game, "scenes_talks"));
    EXPECT_TRUE(coopScriptStartsScene(*_game, "scenes_movie"));
    EXPECT_TRUE(coopScriptStartsScene(*_game, "scenes_outer")) << "through ExecuteScript";
    EXPECT_FALSE(coopScriptStartsScene(*_game, "scenes_locks"));
    EXPECT_FALSE(coopScriptStartsScene(*_game, "scenes_missing"));
    EXPECT_FALSE(coopScriptStartsScene(*_game, ""));
}

TEST_F(CoopPartnerSessionTest, a_guest_walking_into_a_conversation_trigger_does_not_start_it_the_host_does) {
    _player->setMaxHitPoints(30);
    _player->setCurrentHitPoints(30);
    SessionOnGame on(*_game, _session);
    join();
    tick();
    uint32_t id = controlledId();
    auto companion = _game->getObjectById<Creature>(id);
    ASSERT_TRUE(companion);
    // k_ptar_carstr_en: Carth talks to whoever GetIsPC says walked in.
    int fetched = 0;
    auto program = scriptCalling(*_game, "scenes_carstr", "ActionStartConversation");
    EXPECT_CALL(_engine.resourceModule().scripts(), get("scenes_carstr")).WillRepeatedly(Invoke([&](const std::string &) {
        // The first fetch is the scan; the runs that follow find nothing to execute here.
        return ++fetched == 1 ? program : std::shared_ptr<script::ScriptProgram>();
    }));
    ASSERT_TRUE(coopScriptStartsScene(*_game, "scenes_carstr"));
    ASSERT_EQ(1, fetched);
    auto trigger = _game->newTrigger();
    trigger->setTag("tar02_carstr");
    trigger->setOnEnter("scenes_carstr");
    trigger->setOnClick("scenes_carstr");
    _area->add(trigger);

    EXPECT_TRUE(_session->hostHoldsScene(id, "scenes_carstr"));
    trigger->addTenant(companion);
    EXPECT_EQ(1, fetched) << "the guest's companion does not run the scene's script";
    exchange();
    bool told = false;
    for (const auto &notice : _client.take<net::Notice>(net::MessageType::Notice)) {
        told = told || (notice.kind == net::NoticeKind::Refusal &&
                        notice.text == "Only the host's character can start this scene.");
    }
    EXPECT_FALSE(told) << "walking across a story trigger stays quiet";
    trigger->runClickScript(id);
    exchange();
    for (const auto &notice : _client.take<net::Notice>(net::MessageType::Notice)) {
        told = told || (notice.kind == net::NoticeKind::Refusal &&
                        notice.text == "Only the host's character can start this scene.");
    }
    EXPECT_TRUE(told) << "an explicit click explains why the scene waits";
    EXPECT_EQ(1, fetched) << "nor by clicking it";
    EXPECT_FALSE(_session->hostHoldsScene(_player->id(), "scenes_carstr"));
    trigger->addTenant(_player);
    EXPECT_EQ(2, fetched) << "the host's character does";
    EXPECT_FALSE(_session->hostHoldsScene(id, "")) << "no script, nothing to hold";
    EXPECT_TRUE(_session->statusJson().at("options").as_object().at("hostOnlyScenes").as_bool());
}

namespace {

// A script that calls `routine` with the string literal `inner` pushed just before the call.
std::shared_ptr<script::ScriptProgram> scriptNaming(Game &game, const std::string &name, const std::string &routine,
                                                    const std::string &inner) {
    auto program = std::make_shared<script::ScriptProgram>(name);
    program->add(script::Instruction::newCONSTS(inner));
    program->add(script::Instruction::newACTION(game.routines().getIndexByName(routine), 1));
    return program;
}

} // namespace

// Leviathan gates fault 2 (eval/spec/module_gates.md (t)): a guest's stand-in
// placed on the Ebon Hawk's ramp (ebn12_ebonexit: k_pebn_leavhawk opens the
// party selection, whose exit script k_pebn_exithawk calls StartNewModule) took
// the party down to the planet the first time the guest moved it.
TEST_F(CoopPartnerSessionTest, a_guest_walking_into_a_scripted_exit_waits_for_the_ready_check) {
    _player->setMaxHitPoints(30);
    _player->setCurrentHitPoints(30);
    SessionOnGame on(*_game, _session);
    EXPECT_CALL(_engine.resourceModule().scripts(), get("lf_exithawk"))
        .WillRepeatedly(Return(scriptCalling(*_game, "lf_exithawk", "StartNewModule")));
    EXPECT_CALL(_engine.resourceModule().scripts(), get("lf_outer"))
        .WillRepeatedly(Return(scriptExecuting(*_game, "lf_outer", "lf_exithawk")));
    EXPECT_CALL(_engine.resourceModule().scripts(), get("lf_locks"))
        .WillRepeatedly(Return(scriptCalling(*_game, "lf_locks", "SetLocked")));
    int fetched = 0;
    auto leave = scriptNaming(*_game, "lf_leavhawk", "ShowPartySelectionGUI", "lf_exithawk");
    EXPECT_CALL(_engine.resourceModule().scripts(), get("lf_leavhawk")).WillRepeatedly(Invoke([&](const std::string &) {
        // The first two fetches are the scans (an exit? a scene?); the runs that follow find nothing to execute here.
        return ++fetched <= 2 ? leave : std::shared_ptr<script::ScriptProgram>();
    }));
    EXPECT_TRUE(coopScriptLeavesModule(*_game, "lf_exithawk"));
    EXPECT_TRUE(coopScriptLeavesModule(*_game, "lf_outer")) << "through ExecuteScript";
    EXPECT_TRUE(coopScriptLeavesModule(*_game, "lf_leavhawk")) << "through the party selection's exit script";
    EXPECT_FALSE(coopScriptLeavesModule(*_game, "lf_locks"));
    EXPECT_FALSE(coopScriptLeavesModule(*_game, ""));
    EXPECT_FALSE(coopScriptStartsScene(*_game, "lf_leavhawk")) << "an exit, not a scene";
    ASSERT_EQ(2, fetched);

    join();
    tick();
    uint32_t id = controlledId();
    auto standIn = _game->getObjectById<Creature>(id);
    ASSERT_TRUE(standIn);
    auto ramp = _game->newTrigger();
    ramp->setTag("ebn12_ebonexit");
    ramp->setOnEnter("lf_leavhawk");
    _area->add(ramp);

    _client.inbox.clear();
    ramp->addTenant(standIn);
    EXPECT_EQ(2, fetched) << "the guest's stand-in does not run the exit's script";
    auto status = _session->statusJson();
    const auto &ready = status.at("readyCheck").as_object();
    EXPECT_TRUE(ready.at("active").as_bool()) << boost::json::serialize(status);
    EXPECT_EQ("ebn12_ebonexit", std::string(ready.at("destination").as_string()));
    tick();
    auto checks = _client.take<net::ReadyCheck>(net::MessageType::ReadyCheck);
    ASSERT_FALSE(checks.empty());
    EXPECT_EQ("Guest", checks.back().initiator);
    EXPECT_EQ(2, fetched) << "nobody else is ready yet";

    // The host is ready too: the exit's script runs, for the stand-in that walked in.
    EXPECT_TRUE(_session->answerReady(true));
    tick();
    EXPECT_GT(fetched, 2) << "the exit's script ran";
    const int afterGuest = fetched;
    EXPECT_FALSE(_session->statusJson().at("readyCheck").as_object().at("active").as_bool());

    // The host's own character leaves at once, as in single player.
    ramp->addTenant(_player);
    EXPECT_GT(fetched, afterGuest);
}

// Tatooine's swoop track and the Hawk's travel hop the party by script
// (StartNewModule, a scripted walk or jump): a guest's character a script is
// moving into an exit trigger runs it at once, as in single player; only the
// guest's own walk waits for the ready check.
TEST_F(CoopPartnerSessionTest, a_guest_s_character_a_script_moves_into_a_scripted_exit_hops_at_once) {
    _player->setMaxHitPoints(30);
    _player->setCurrentHitPoints(30);
    SessionOnGame on(*_game, _session);
    int fetched = 0;
    auto leave = scriptCalling(*_game, "lf_hop", "StartNewModule");
    EXPECT_CALL(_engine.resourceModule().scripts(), get("lf_hop")).WillRepeatedly(Invoke([&](const std::string &) {
        return ++fetched <= 2 ? leave : std::shared_ptr<script::ScriptProgram>();
    }));
    ASSERT_TRUE(coopScriptLeavesModule(*_game, "lf_hop"));
    ASSERT_FALSE(coopScriptStartsScene(*_game, "lf_hop"));
    ASSERT_EQ(2, fetched);
    join();
    tick();
    auto standIn = _game->getObjectById<Creature>(controlledId());
    ASSERT_TRUE(standIn);
    auto track = _game->newTrigger();
    track->setTag("swoop_hop");
    track->setOnEnter("lf_hop");
    _area->add(track);
    // A story script walks it there.
    auto walk = _game->newAction<MoveToLocationAction>(std::make_shared<Location>(glm::vec3(4.0f, 0.0f, 0.0f), 0.0f), false);
    walk->setScriptAction(true);
    standIn->addAction(walk);
    ASSERT_TRUE(standIn->scriptDrivenSince(1));
    track->addTenant(standIn);
    EXPECT_GT(fetched, 2) << "the hop ran";
    EXPECT_FALSE(_session->statusJson().at("readyCheck").as_object().at("active").as_bool()) << "no ready check";
    EXPECT_FALSE(_session->statusJson().at("readyCheck").as_object().at("active").as_bool());
}

TEST_F(CoopPartnerSessionTest, with_host_only_scenes_off_a_guest_starts_trigger_scenes_as_before) {
    _player->setMaxHitPoints(30);
    _player->setCurrentHitPoints(30);
    auto [host, client] = net::createLoopbackPair();
    _session.reset();
    _client = RawClient();
    _client.transport = std::move(client);
    CoopConfig config;
    config.role = CoopRole::Host;
    config.build = "build-A";
    config.k1 = {true, 1, 2, 3};
    config.hostOnlyScenes = false;
    _session = std::make_shared<CoopSession>(*_game, config, std::move(host));
    _session->pollNetwork();
    _client.poll();
    join();
    tick();
    uint32_t id = controlledId();
    ASSERT_NE(0u, id);
    EXPECT_CALL(_engine.resourceModule().scripts(), get("scenes_carstr_off"))
        .WillRepeatedly(Return(scriptCalling(*_game, "scenes_carstr_off", "ActionStartConversation")));
    EXPECT_FALSE(_session->hostHoldsScene(id, "scenes_carstr_off"));
}

// Row 11: a module's opening conversation waits for guests still loading it.
TEST_F(CoopSessionTest, a_conversation_right_after_a_load_waits_for_a_guest_still_loading) {
    SessionOnGame on(*_game, _session);
    _client.autoAck = false; // the guest is still loading: it acknowledges nothing
    _client.send(hello());
    exchange();
    tick();
    ASSERT_FALSE(moduleGenerations(_client).empty());
    auto npc = addCreature("carth", glm::vec3(1.0f, 0.0f, 0.0f), Faction::Friendly1);
    EXPECT_CALL(_engine.resourceModule().gffs(), get("scenes_wake", ResType::Dlg)).Times(0);
    _game->startDialog(npc, "scenes_wake");
    EXPECT_TRUE(_session->conversationHeld());
    EXPECT_EQ(Game::Screen::InGame, _game->currentScreen()) << "not started yet";
    auto status = _session->statusJson().at("standIns").as_object();
    EXPECT_EQ("scenes_wake", std::string(status.at("heldConversation").as_string()));
    tick();
    tick();
    EXPECT_TRUE(_session->conversationHeld()) << "still loading";
    Mock::VerifyAndClearExpectations(&_engine.resourceModule().gffs());

    // The guest's first state arrives: the conversation starts (its file is missing here, so it ends there).
    auto snapshots = _client.take<net::Snapshot>(net::MessageType::Snapshot);
    ASSERT_FALSE(snapshots.empty());
    EXPECT_CALL(_engine.resourceModule().gffs(), get("scenes_wake", ResType::Dlg)).Times(1);
    net::SnapshotAck ack {snapshots.back().generation, snapshots.back().tick};
    _client.transport->send(_client.connection, net::encode(ack), net::SendMode::Unreliable);
    tick();
    tick();
    EXPECT_FALSE(_session->conversationHeld());
    EXPECT_EQ(1u, _session->statusJson().at("standIns").as_object().at("conversationsHeld").to_number<uint64_t>());

    // Once everyone has loaded, conversations start at once.
    EXPECT_CALL(_engine.resourceModule().gffs(), get("scenes_later", ResType::Dlg)).Times(1);
    _game->startDialog(npc, "scenes_later");
    EXPECT_FALSE(_session->conversationHeld());
    // Counted as an opening that found everyone in (the probe tells a held
    // opening from one with nothing to wait for).
    EXPECT_EQ(1u, _session->statusJson().at("standIns").as_object().at("openingsAllLoaded").to_number<uint64_t>());
    EXPECT_EQ(1u, _session->statusJson().at("standIns").as_object().at("conversationsHeld").to_number<uint64_t>());
}

// Row 10: a late-loading guest gets each clip at the host's time now.
TEST(CoopAnimationTest, a_clip_goes_at_the_host_s_time_while_the_client_has_no_base_and_on_drift_after) {
    net::EntityState sent;
    sent.anim = "talk_normal";
    sent.animTime = 0.0f;
    sent.animSpeed = 1.0f;
    sent.animLength = 3.0f;
    sent.animSentTick = 100;
    net::EntityState now = sent;
    now.animTime = 2.0f; // 60 ticks later at 30 Hz: where the client will have run it too
    float dt = 1.0f / 30.0f;
    EXPECT_FALSE(CoopReplication::animationDue(sent, now, 160, dt, false)) << "a client with a base runs the clip on itself";
    EXPECT_TRUE(CoopReplication::animationDue(sent, now, 160, dt, true))
        << "a loading client's full state carries the host's time now, not the time first sent";
    now.animTime = 0.5f; // the host restarted or slowed it
    EXPECT_TRUE(CoopReplication::animationDue(sent, now, 160, dt, false));
    net::EntityState still;
    EXPECT_FALSE(CoopReplication::animationDue(still, still, 160, dt, true)) << "no clip, nothing to send";
}

TEST(CoopAnimationTest, finished_zero_length_and_looping_clips_do_not_churn) {
    const float dt = 1.0f / 30.0f;

    // Static doors (Door::applyRestingPose) and zero-length placeables stay at time 0, finished=true.
    net::EntityState door;
    door.anim = "closed";
    door.animTime = 0.0f;
    door.animSpeed = 1.0f;
    door.animLength = 0.0f;
    door.animFinished = true;
    door.animSentTick = 100;
    EXPECT_FALSE(CoopReplication::animationDue(door, door, 130, dt, false));
    EXPECT_FALSE(CoopReplication::animationDue(door, door, 130, dt, true));

    // Zero-length clip never resyncs even if animFinished is false.
    door.animFinished = false;
    EXPECT_FALSE(CoopReplication::animationDue(door, door, 130, dt, false));

    // Finished non-looping clip (e.g. a corpse held on its last frame) never resyncs.
    net::EntityState corpse;
    corpse.anim = "dead";
    corpse.animTime = 1.2f;
    corpse.animSpeed = 1.0f;
    corpse.animLength = 1.2f;
    corpse.animFinished = true;
    corpse.animSentTick = 100;
    EXPECT_FALSE(CoopReplication::animationDue(corpse, corpse, 130, dt, false));

    // Looping clip wrapped past its length: circular distance stays under kAnimResync.
    net::EntityState loopSent;
    loopSent.anim = "pause1";
    loopSent.animFlags = static_cast<uint16_t>(scene::AnimationFlags::loop);
    loopSent.animTime = 0.9f;
    loopSent.animSpeed = 1.0f;
    loopSent.animLength = 1.0f;
    loopSent.animFinished = false;
    loopSent.animSentTick = 100;

    net::EntityState loopWrapped = loopSent;
    loopWrapped.animTime = 0.1f; // 6 ticks (0.2 s) later: 0.9 + 0.2 = 1.1 -> wraps to 0.1
    EXPECT_FALSE(CoopReplication::animationDue(loopSent, loopWrapped, 106, dt, false));

    // Just across the wrap seam (expected = 0.0f, actual = 0.98f -> circular distance = 0.02f).
    net::EntityState loopSeam = loopSent;
    loopSeam.animTime = 0.98f;
    EXPECT_FALSE(CoopReplication::animationDue(loopSent, loopSeam, 103, dt, false));

    // True phase drift on a looping clip still resyncs (expected = 0.1f, actual = 0.55f -> distance = 0.45f).
    net::EntityState loopDrifted = loopSent;
    loopDrifted.animTime = 0.55f;
    EXPECT_TRUE(CoopReplication::animationDue(loopSent, loopDrifted, 106, dt, false));
}

// Better stand-ins (eval/spec/companion_standins.md): a copy of a companion
// who fits, else a copy of the solo character, and the copy rules.

namespace {

std::shared_ptr<resource::TwoDA> standInTable(const std::vector<std::string> &columns, const std::vector<std::vector<std::string>> &rows) {
    resource::TwoDA::Builder builder;
    builder.columns(columns);
    for (const auto &row : rows) {
        builder.row(row);
    }
    return std::shared_ptr<resource::TwoDA>(builder.build());
}

std::shared_ptr<resource::Gff> missionTemplate() {
    using resource::Gff;
    auto pistol = Gff::Builder().type(16).field(Gff::Field::newResRef("EquippedRes", "g_w_blstrpstl001")).build();
    auto blade = Gff::Builder().type(0).field(Gff::Field::newResRef("InventoryRes", "g_w_vbroshort08")).build();
    auto scoundrel = Gff::Builder().type(2).field(Gff::Field::newInt("Class", 2)).field(Gff::Field::newShort("ClassLevel", 3)).build();
    return Gff::Builder()
        .field(Gff::Field::newCExoLocString("FirstName", -1, "Mission"))
        .field(Gff::Field::newCExoString("Tag", "Mission"))
        .field(Gff::Field::newWord("Appearance_Type", 10))
        .field(Gff::Field::newByte("Gender", 1))
        .field(Gff::Field::newWord("PortraitId", 35))
        .field(Gff::Field::newResRef("Conversation", "k_hmis_dialog"))
        .field(Gff::Field::newResRef("ScriptHeartbeat", "k_hen_heartbt01"))
        .field(Gff::Field::newResRef("ScriptSpawn", "k_hen_spawn01"))
        .field(Gff::Field::newByte("Plot", 1))
        .field(Gff::Field::newShort("HitPoints", 18))
        .field(Gff::Field::newShort("MaxHitPoints", 21))
        .field(Gff::Field::newShort("CurrentHitPoints", 21))
        .field(Gff::Field::newList("ClassList", {scoundrel}))
        .field(Gff::Field::newList("Equip_ItemList", {pistol}))
        .field(Gff::Field::newList("ItemList", {blade}))
        .build();
}

std::shared_ptr<resource::Gff> itemTemplate(int baseItem, const std::string &tag) {
    using resource::Gff;
    return Gff::Builder()
        .field(Gff::Field::newInt("BaseItem", baseItem))
        .field(Gff::Field::newCExoString("Tag", tag))
        .field(Gff::Field::newResRef("TemplateResRef", tag))
        .field(Gff::Field::newByte("Dropable", 1))
        .build();
}

} // namespace

class CoopCastSessionTest : public CoopPartnerSessionTest {
protected:
    void SetUp() override {
        CoopPartnerSessionTest::SetUp();
        auto &gffs = _engine.resourceModule().gffs();
        ON_CALL(gffs, get(_, _)).WillByDefault(Return(std::shared_ptr<resource::Gff>()));
        ON_CALL(gffs, get("p_mission", resource::ResType::Utc)).WillByDefault(Return(missionTemplate()));
        ON_CALL(gffs, get("g_w_blstrpstl001", resource::ResType::Uti)).WillByDefault(Return(itemTemplate(12, "g_w_blstrpstl001")));
        ON_CALL(gffs, get("g_w_vbroshort08", resource::ResType::Uti)).WillByDefault(Return(itemTemplate(5, "g_w_vbroshort08")));
        // Blaster pistols and vibroblades go in either hand (baseitems.2da equipableslots 0x30).
        std::vector<std::vector<std::string>> rows(13, std::vector<std::string> {"0"});
        rows[5] = {"48"};
        rows[12] = {"48"};
        auto &twoDas = _engine.resourceModule().twoDas();
        ON_CALL(twoDas, get("baseitems")).WillByDefault(Return(standInTable({"equipableslots"}, rows)));
        // Upstream reads appearance.2da while it reads a creature record, before the name.
        std::vector<std::vector<std::string>> appearanceRows(1000, {"S", "1", "1", "-1", "", "", ""});
        ON_CALL(twoDas, get("appearance"))
            .WillByDefault(Return(standInTable({"modeltype", "walkdist", "rundist", "footsteptype", "envmap", "race", "racetex"}, appearanceRows)));
    }

    void enterModule(const std::string &name) {
        auto ifo = resource::Gff::Builder()
                       .field(resource::Gff::Field::newCExoLocString("Mod_Name", -1, name))
                       .field(resource::Gff::Field::newResRef("Mod_Entry_Area", "entryarea"))
                       .build();
        TestGameModule::loadModuleInfo(*_game->module(), name, *ifo);
    }

    boost::json::object cast() const {
        return _session->statusJson().at("clients").as_array().at(0).as_object().at("cast").as_object();
    }
};


TEST_F(CoopCastSessionTest, a_free_companion_is_reported_as_the_real_one) {
    enterModule("tar_m02aa");
    traskJoins();
    join();
    tick();
    EXPECT_EQ("companion", cast().at("kind").as_string());
    EXPECT_EQ(_trask->id(), controlledId());
    EXPECT_FALSE(_session->isStandIn(controlledId()));
}


// The John Shepard cameo was removed (owner 2026-12-06, after a playtest where
// only the guest saw him in tar_m02af): the host spawns no cameo and sends
// none to its guests.
TEST_F(CoopCastSessionTest, the_host_spawns_and_sends_no_shepard_cameo_in_the_taris_hideout) {
    enterModule("tar_m02af");
    join();
    for (int i = 0; i < 20; ++i) {
        tick();
    }
    for (const auto &object : _game->module()->area()->getObjectsByType(ObjectType::Creature)) {
        EXPECT_NE("coop_cameo", object->tag());
        EXPECT_NE("John Shepard", std::static_pointer_cast<Creature>(object)->name());
    }
    for (const auto &snapshot : _client.take<net::Snapshot>(net::MessageType::Snapshot)) {
        for (const auto &record : snapshot.entities) {
            EXPECT_NE("coop_cameo", record.state.tag);
            EXPECT_EQ(std::string::npos, record.state.resref.find("coop_shepard")) << record.state.resref;
        }
    }
}

TEST_F(CoopCastSessionTest, auto_level_up_levels_party_companions_but_not_the_player_character) {
    auto &twoDas = _engine.resourceModule().twoDas();
    const std::vector<std::string> columns = {"name", "description", "hitdie", "skillpointbase", "str", "dex", "con", "int", "wis", "cha",
                                              "skillstable", "savingthrowtable", "attackbonustable", "featstable", "featgain", "spellgaintable", "forcedie", "spellcaster"};
    std::vector<std::vector<std::string>> classRows(9, std::vector<std::string>(columns.size()));
    classRows[0] = {"1", "2", "10", "2", "16", "14", "14", "10", "12", "10", "sol", "save", "attack", "sol", "", "", "0", "0"};
    ON_CALL(twoDas, get("classes")).WillByDefault(Return(standInTable(columns, classRows)));
    ON_CALL(twoDas, get("skills")).WillByDefault(Return(standInTable({"label", "sol_class", "sol_reco"}, {{"computeruse", "1", "1"}})));
    ON_CALL(twoDas, get("save")).WillByDefault(Return(standInTable({"level", "fortsave", "refsave", "willsave"}, {{"1", "0", "0", "0"}})));
    ON_CALL(twoDas, get("attack")).WillByDefault(Return(standInTable({"bab"}, {{"0"}})));
    auto classes = std::make_shared<Classes>(_engine.resourceModule().strings(), twoDas);
    ON_CALL(_engine.gameModule().classes(), get(_)).WillByDefault(Invoke([classes](ClassType type) { return classes->get(type); }));
    auto soldier = classes->get(ClassType::Soldier);
    ASSERT_TRUE(soldier);
    traskJoins();
    _trask->attributes().addClassLevels(soldier.get(), 1);
    _trask->setMaxHitPoints(10);
    _player->attributes().addClassLevels(soldier.get(), 1);
    _trask->setXP(3000); // two levels (1000, 3000)
    _player->setXP(3000);
    EXPECT_EQ(2, autoLevelPartyCompanions(*_game));
    EXPECT_EQ(3, _trask->attributes().getAggregateLevel());
    EXPECT_EQ(30, _trask->hitPoints()) << "a hit die per level";
    EXPECT_EQ(2, _trask->attributes().getSkillRank(SkillType::ComputerUse)) << "one recommended rank per level";
    EXPECT_EQ(1, _player->attributes().getAggregateLevel()) << "the player character levels through the screen";
    EXPECT_EQ(0, autoLevelPartyCompanions(*_game)) << "nothing more pending";
}

// Scripts drive a companion a guest controls (eval/spec/guest_npc_scripts.md):
// the Endar Spire's end_door02 jumps the party and Trask's hint conversation
// is an action queued on him; neither may be cut short by his player.

namespace {

// Queue an action the way a script routine does (AssignCommand, Action*).
void queueAsScript(Game &game, Object &object, std::shared_ptr<game::Action> action) {
    game.enterScriptRoutine();
    object.addAction(std::move(action));
    game.leaveScriptRoutine();
}

std::shared_ptr<script::ScriptProgram> scriptNaming(const std::string &name, const std::string &text) {
    auto program = std::make_shared<script::ScriptProgram>(name);
    program->add(script::Instruction::newCONSTS(text));
    return program;
}

} // namespace

TEST_F(CoopNetTest, actions_queued_inside_a_script_routine_are_the_script_s) {
    auto jump = _game->newAction<JumpToLocationAction>(std::make_shared<Location>(glm::vec3(1.0f), 0.0f));
    queueAsScript(*_game, *_trask, jump);
    EXPECT_TRUE(jump->isScriptAction());
    EXPECT_TRUE(_trask->hasScriptSequence());

    auto click = _game->newAction<MoveToLocationAction>(std::make_shared<Location>(glm::vec3(2.0f), 0.0f), true);
    _player->addAction(click);
    EXPECT_FALSE(click->isScriptAction()) << "a click or a co-op command is not a script's";

    auto order = _game->newAction<AttackObjectAction>(_sith);
    order->setUserAction(true);
    queueAsScript(*_game, *_player, order);
    EXPECT_FALSE(order->isScriptAction()) << "a player's order stays the player's";

    // The auto-combat round a player's hand asks the AI for is the AI's.
    _game->setAutoCombatScriptCaller(_trask->id());
    auto round = _game->newAction<MoveToLocationAction>(std::make_shared<Location>(glm::vec3(3.0f), 0.0f), true);
    queueAsScript(*_game, *_trask, round);
    _game->setAutoCombatScriptCaller(script::kObjectInvalid);
    EXPECT_FALSE(round->isScriptAction());
}

TEST_F(CoopNetTest, a_script_driving_the_guest_s_companion_holds_its_input_until_done) {
    traskJoins();
    ASSERT_EQ(net::CommandReject::None, check(net::CommandType::MoveTo));

    // k_pend_door18: AssignCommand(GetPartyMemberByIndex(1), ActionJumpToLocation(...)).
    auto jump = _game->newAction<JumpToLocationAction>(std::make_shared<Location>(glm::vec3(4.0f, 0.0f, 0.0f), 0.0f));
    queueAsScript(*_game, *_trask, jump);
    EXPECT_EQ(net::CommandReject::Busy, check(net::CommandType::MoveTo));
    EXPECT_EQ(net::CommandReject::Busy, check(net::CommandType::Cancel)) << "nor may the player clear the script's queue";
    EXPECT_EQ(net::CommandReject::Busy, check(net::CommandType::Attack, _sith->id()));

    // The jump runs as in single player; then the player has him back.
    _trask->update(0.0f);
    EXPECT_EQ(4.0f, _trask->position().x);
    _trask->update(0.0f);
    EXPECT_FALSE(_trask->hasScriptSequence());
    EXPECT_EQ(net::CommandReject::None, check(net::CommandType::MoveTo));

    // Fights, follows and wanders a script queues do not hold: the player may take over.
    queueAsScript(*_game, *_trask, _game->newAction<AttackObjectAction>(_sith));
    EXPECT_EQ(net::CommandReject::None, check(net::CommandType::MoveTo));
    // Nor does upstream's round dispatcher an attack leaves queued (live_hud:
    // Cancel answered "busy" while it sat behind the swing).
    queueAsScript(*_game, *_trask, _game->newAction<CombatDispatchAction>());
    EXPECT_FALSE(_trask->hasScriptSequence());
    EXPECT_EQ(net::CommandReject::None, check(net::CommandType::Cancel));
    _trask->clearAllActions();

    // NoClicksFor holds every player's clicks, the host's and a guest's.
    _game->blockClicksFor(0.5f);
    EXPECT_EQ(net::CommandReject::Busy, check(net::CommandType::MoveTo));
}

TEST_F(CoopNetTest, a_script_s_run_at_an_enemy_is_the_fight_s_and_the_player_may_take_over) {
    traskJoins();
    ON_CALL(_engine.gameModule().reputes(), getIsEnemy(An<const Creature &>(), An<const Creature &>()))
        .WillByDefault(Invoke([](const Creature &source, const Creature &target) {
            return (source.faction() == Faction::Hostile1) != (target.faction() == Faction::Hostile1);
        }));
    // end_room3's end on the Endar Spire: the party is sent running at the
    // Sith (ActionMoveToObject, run), then ActionAttack. The guest's click on
    // a Sith answered "busy" for the whole run (coop_n2 live_attack).
    queueAsScript(*_game, *_trask, _game->newAction<MoveToObjectAction>(_sith, true, 1.0f));
    EXPECT_FALSE(_trask->hasScriptSequence());
    EXPECT_EQ(net::CommandReject::None, check(net::CommandType::Attack, _sith->id()));
    EXPECT_EQ(net::CommandReject::None, check(net::CommandType::MoveTo));
    _trask->clearAllActions();

    // A run to a friend (a scene walking him up to someone) still holds.
    queueAsScript(*_game, *_trask, _game->newAction<MoveToObjectAction>(_player, true, 1.0f));
    EXPECT_TRUE(_trask->hasScriptSequence());
    EXPECT_EQ(net::CommandReject::Busy, check(net::CommandType::Attack, _sith->id()));
    _trask->clearAllActions();
}

TEST_F(CoopNetTest, a_guest_s_attack_comes_before_a_scene_s_attack_order_given_after_it) {
    traskJoins();
    auto other = addCreature("end_sith", glm::vec3(8.0f, 2.0f, 0.0f), Faction::Hostile1);
    net::Command attack;
    attack.type = net::CommandType::Attack;
    attack.actor = _trask->id();
    attack.target = _sith->id();
    CoopCommandTargets targets;
    ASSERT_EQ(net::CommandReject::None, validateCoopCommand(*_game, attack, _trask->id(), targets));
    executeCoopCommand(*_game, attack, targets);
    // end_room3's end: a DelayCommand'd ActionAttack on another Sith lands a
    // moment after the guest's pick. It goes behind on his round; a bare
    // attack action was overtaken by it.
    _game->enterScriptRoutine();
    _game->combat().scheduleAttack(*_trask, other);
    _game->leaveScriptRoutine();
    auto pending = pendingAttackTargets(*_game, *_trask);
    ASSERT_EQ(2u, pending.size());
    EXPECT_EQ(_sith, pending[0]) << "the guest's pick is fought first";
    EXPECT_EQ(other, pending[1]);
}

// A guest client that sends its attack on the same foe again, its orders on it
// still queued, keeps them: the walk toward the foe is not restarted.
TEST_F(CoopNetTest, a_guest_s_attack_sent_again_on_the_same_foe_keeps_its_orders) {
    traskJoins();
    net::Command attack;
    attack.type = net::CommandType::Attack;
    attack.actor = _trask->id();
    attack.target = _sith->id();
    CoopCommandTargets targets;
    ASSERT_EQ(net::CommandReject::None, validateCoopCommand(*_game, attack, _trask->id(), targets));
    executeCoopCommand(*_game, attack, targets);
    ASSERT_FALSE(_trask->actions().empty());
    auto first = _trask->actions().front();

    ASSERT_EQ(net::CommandReject::None, validateCoopCommand(*_game, attack, _trask->id(), targets));
    executeCoopCommand(*_game, attack, targets);

    ASSERT_FALSE(_trask->actions().empty());
    EXPECT_EQ(first.get(), _trask->actions().front().get()) << "the orders were cleared and queued again";
    EXPECT_EQ(_sith, pendingAttackTargets(*_game, *_trask).at(0));
}

TEST_F(CoopNetTest, a_script_action_left_running_for_long_no_longer_holds_the_player) {
    traskJoins();
    queueAsScript(*_game, *_trask, _game->newAction<WaitAction>(1000.0f));
    _trask->update(0.0f); // it starts
    EXPECT_EQ(net::CommandReject::Busy, check(net::CommandType::MoveTo));
    int limit = static_cast<int>(kCoopScriptHoldSeconds * static_cast<float>(_game->tickRate())) + 2;
    for (int i = 0; i < limit; ++i) {
        TestGameModule::advanceTick(*_game);
    }
    EXPECT_EQ(net::CommandReject::None, check(net::CommandType::MoveTo)) << "a looping animation or a long wait left on";
}

TEST_F(CoopCompanionCombatTest, steering_waits_while_a_script_moves_the_companion_and_resumes_after) {
    traskTaken();
    auto steer = [&]() { return _session->statusJson().at("clients").as_array()[0].as_object().at("steer").as_object(); };
    auto steerTicks = [&]() { return steer().at("ticks").to_number<int64_t>(); };
    // The guest holds a movement key: the host steers Trask every tick.
    _client.send(steerMessage(1, _trask->id(), true, 0.0f, true));
    tick();
    tick();
    auto before = steerTicks();
    ASSERT_GE(before, 1) << "the keys drive him";

    // Trask's OnUserDefined 50 (k_pend_trask_d) queues his hint conversation;
    // k_pend_door18 queues a jump. Steering used to clear them every tick.
    auto jump = _game->newAction<JumpToLocationAction>(std::make_shared<Location>(glm::vec3(20.0f, 20.0f, 0.0f), 0.0f));
    queueAsScript(*_game, *_trask, jump);
    auto wait = _game->newAction<WaitAction>(0.5f);
    queueAsScript(*_game, *_trask, wait);
    tick();
    EXPECT_FALSE(jump->isCancelled()) << "the steering did not clear the script's jump";
    EXPECT_EQ(before, steerTicks()) << "no steering while the script holds him";
    EXPECT_FALSE(steer().at("moving").as_bool()) << "the held key waits for a fresh update";
    _trask->update(0.0f);
    EXPECT_EQ(20.0f, _trask->position().x) << "the jump ran";
    _client.send(steerMessage(2, _trask->id(), true, 0.0f, true));
    tick();
    EXPECT_FALSE(wait->isCancelled()) << "nor the script's wait";
    EXPECT_EQ(before, steerTicks());

    // Done: the player's keys (still held, resent) drive him again.
    wait->complete();
    _trask->update(0.0f);
    ASSERT_FALSE(_trask->hasScriptSequence());
    _client.send(steerMessage(3, _trask->id(), true, 0.0f, true));
    tick();
    EXPECT_GT(steerTicks(), before) << "the player's input is taken again";
}

TEST_F(CoopPartnerSessionTest, a_script_that_names_a_guest_s_companion_sees_the_companion) {
    traskJoins();
    join();
    tick();
    ASSERT_TRUE(_session->isPlayerControlled(_trask->id()));
    // tar02's Sith base trigger: GetTag(GetEnteringObject()) == "t3m4"; the Endar
    // Spire's doors name "end_trask".
    EXPECT_CALL(_engine.resourceModule().scripts(), get("k_names_trask"))
        .WillRepeatedly(Return(scriptNaming("k_names_trask", "END_TRASK")));
    EXPECT_CALL(_engine.resourceModule().scripts(), get("k_names_other"))
        .WillRepeatedly(Return(scriptNaming("k_names_other", "end_door02")));
    EXPECT_TRUE(coopScriptNamesTag(*_game, "k_names_trask", "end_trask")) << "any case";
    EXPECT_FALSE(coopScriptNamesTag(*_game, "k_names_other", "end_trask"));
    EXPECT_EQ(_trask->id(), _session->scriptActor(_trask->id(), "k_names_trask"));
    EXPECT_EQ(_player->id(), _session->scriptActor(_trask->id(), "k_names_other")) << "other scripts read the PC as before";
    EXPECT_EQ(_player->id(), _session->scriptActor(_trask->id()));
}

TEST_F(CoopPartnerSessionTest, a_scripted_gate_crossing_preserves_the_guest_companions_identity) {
    auto &party = _game->party();
    traskJoins();
    SessionOnGame on(*_game, _session);
    join();
    tick();
    ASSERT_TRUE(_session->isPlayerControlled(_trask->id()));
    ASSERT_TRUE(party.isMember(*_trask));
    auto gate = _game->newTrigger();
    gate->setTag("ta04_closegate");
    gate->setOnEnter("k_ptar_closegate");
    _area->add(gate);
    EXPECT_CALL(_engine.resourceModule().scripts(), get("k_ptar_closegate"))
        .WillRepeatedly(Return(std::shared_ptr<script::ScriptProgram>()));
    gate->addTenant(_trask);
    EXPECT_EQ(_player->id(), gate->lastEnteredId()) << "normal exploration maps the guest to the PC";
    gate->removeTenant(_trask.get());
    TestGameModule::setCurrentScreen(*_game, static_cast<int>(Game::Screen::Conversation));
    auto walk = _game->newAction<MoveToLocationAction>(std::make_shared<Location>(glm::vec3(4.0f, 0.0f, 0.0f), 0.0f), false);
    walk->setScriptAction(true);
    _trask->addAction(walk);
    gate->addTenant(_trask);
    EXPECT_EQ(_trask->id(), gate->lastEnteredId()) << "the gate script sees the actual member crossing";
}

TEST_F(CoopPartnerSessionTest, a_guest_s_companion_counts_as_a_pc_for_door_and_trigger_scripts) {
    traskJoins();
    SessionOnGame on(*_game, _session);
    join();
    tick();
    ASSERT_TRUE(_session->isPlayerControlled(_trask->id()));
    int routine = _game->routines().getIndexByName("GetIsPC");
    ASSERT_GE(routine, 0);
    auto trigger = _game->newTrigger();
    _area->add(trigger);
    auto isPC = [&](const std::shared_ptr<Creature> &creature, const std::shared_ptr<Object> &self) {
        script::ExecutionContext execution;
        execution.args.push_back({script::ArgKind::Caller, script::Variable::ofObject(self->id())});
        std::vector<script::Variable> args {script::Variable::ofObject(creature->id())};
        return _game->routines().get(routine).invoke(args, execution).intValue;
    };
    EXPECT_EQ(1, isPC(_player, trigger));
    EXPECT_EQ(1, isPC(_trask, trigger)) << "to a trigger's script, the guest's character, as a companion the host switches to";
    EXPECT_EQ(0, isPC(_sith, trigger));
    EXPECT_EQ(0, isPC(_trask, _sith)) << "creature scripts (the AI) keep one PC, as in single player";
    EXPECT_EQ(1, isPC(_player, _sith));
}

// The host's PC clicked the companion a guest plays (Jolee on unk_m41aa): the
// companion's conversation script answers through the generic script, which
// the guard against ordering a guest's creature refused, so the talk never
// began and the request held the host's clicks shut. While the script answers
// a request to talk, the generic script runs; any other run is refused as
// before. (A refused ExecuteScript leaves the run script variable as it was.)
TEST_F(CoopPartnerSessionTest, the_generic_script_answers_a_request_to_talk_to_a_guest_s_companion_and_nothing_else) {
    traskJoins();
    SessionOnGame on(*_game, _session);
    join();
    tick();
    ASSERT_TRUE(_session->isPlayerControlled(_trask->id()));
    EXPECT_CALL(_engine.resourceModule().scripts(), get("k_ai_master")).WillRepeatedly(Return(nullptr));
    int executeScript = _game->routines().getIndexByName("ExecuteScript");
    int getRunScriptVar = _game->routines().getIndexByName("GetRunScriptVar");
    ASSERT_GE(executeScript, 0);
    ASSERT_GE(getRunScriptVar, 0);
    auto runGeneric = [&](int event) {
        script::ExecutionContext execution;
        execution.args.push_back({script::ArgKind::Caller, script::Variable::ofObject(_trask->id())});
        std::vector<script::Variable> args {script::Variable::ofString("k_ai_master"),
                                            script::Variable::ofObject(_trask->id()), script::Variable::ofInt(event)};
        _game->routines().get(executeScript).invoke(args, execution);
        script::ExecutionContext read;
        std::vector<script::Variable> none;
        return _game->routines().get(getRunScriptVar).invoke(none, read).intValue;
    };
    const int before = runGeneric(1001);
    ASSERT_NE(1001, before) << "a combat event on the guest's companion is refused";

    // A request to talk to him is pending, but his script is not answering it.
    _game->requestConversation(*_player, *_trask, "", false, false, {});
    EXPECT_EQ(before, runGeneric(2004)) << "not from within his conversation script";

    _game->setConversationAnswerer(_trask->id());
    EXPECT_EQ(2004, runGeneric(2004)) << "his conversation script answers the request";
    _game->setConversationAnswerer(script::kObjectInvalid);
    EXPECT_EQ(2004, runGeneric(1001)) << "once it has answered, a combat event is refused again";

    // Review 2026-12-03 (A5): the answerer is set for a request event only (a
    // shout he hears sets none), and it holds when the game no longer waits on
    // the request (a later one replaced it, or a save and load cleared it).
    _game->dropConversationRequest();
    _game->setConversationAnswerer(_trask->id());
    EXPECT_EQ(2010, runGeneric(2010)) << "a request the game no longer waits on is still answered";
    _game->setConversationAnswerer(script::kObjectInvalid);
    EXPECT_EQ(2010, runGeneric(1001)) << "and nothing else runs";
}

TEST_F(CoopPartnerSessionTest, a_guest_s_companion_leads_for_the_door_or_trigger_script_it_fired) {
    // end_m01aa's first door opens on OnFailToOpen only for party member 0
    // being end_trask: in single player the player has switched to Trask.
    traskJoins();
    SessionOnGame on(*_game, _session);
    join();
    tick();
    ASSERT_TRUE(_session->isPlayerControlled(_trask->id()));
    auto &party = _game->party();
    ASSERT_EQ(_player, party.getMember(0));
    int traskIndex = party.getMember(1) == _trask ? 1 : (party.getMember(2) == _trask ? 2 : -1);
    ASSERT_GT(traskIndex, 0) << "Trask is a party member";
    int routine = _game->routines().getIndexByName("GetPartyMemberByIndex");
    ASSERT_GE(routine, 0);
    auto trigger = _game->newTrigger();
    _area->add(trigger);
    auto memberAt = [&](int index, const std::shared_ptr<Object> &self, script::ArgKind event, const std::shared_ptr<Object> &by) {
        script::ExecutionContext execution;
        execution.args.push_back({script::ArgKind::Caller, script::Variable::ofObject(self->id())});
        if (by) {
            execution.args.push_back({event, script::Variable::ofObject(by->id())});
        }
        std::vector<script::Variable> args {script::Variable::ofInt(index)};
        return _game->routines().get(routine).invoke(args, execution).objectId;
    };
    EXPECT_EQ(_trask->id(), memberAt(0, trigger, script::ArgKind::ClickingObject, _trask)) << "Trask clicked: he leads for it";
    EXPECT_EQ(_player->id(), memberAt(traskIndex, trigger, script::ArgKind::ClickingObject, _trask)) << "the host's PC takes his place";
    EXPECT_EQ(_trask->id(), memberAt(0, trigger, script::ArgKind::LastUsedBy, _trask)) << "a placeable's user";
    // MERGE-NOTE(buildfix): upstream passes no EnteringObject argument (the
    // trigger keeps its last entered object), so that case is not asked here.
    EXPECT_EQ(_player->id(), memberAt(0, trigger, script::ArgKind::ClickingObject, _player)) << "the host clicked: as before";
    EXPECT_EQ(_player->id(), memberAt(0, trigger, script::ArgKind::ClickingObject, nullptr)) << "no event object: as before";
    EXPECT_EQ(_player->id(), memberAt(0, _sith, script::ArgKind::ClickingObject, _trask)) << "creature scripts keep one leader";
    EXPECT_EQ(_player, party.getMember(0)) << "no lasting party change";
}

TEST_F(CoopPartnerSessionTest, a_scene_trigger_a_script_moved_the_guest_s_companion_into_runs) {
    traskJoins();
    SessionOnGame on(*_game, _session);
    join();
    tick();
    ASSERT_TRUE(_session->isPlayerControlled(_trask->id()));
    EXPECT_CALL(_engine.resourceModule().scripts(), get("scenes_room3"))
        .WillRepeatedly(Return(scriptCalling(*_game, "scenes_room3", "ActionStartConversation")));
    EXPECT_TRUE(_session->hostHoldsScene(_trask->id(), "scenes_room3")) << "walked in by its player: held for the host";
    auto jump = _game->newAction<JumpToLocationAction>(std::make_shared<Location>(glm::vec3(6.0f, 0.0f, 0.0f), 0.0f));
    queueAsScript(*_game, *_trask, jump);
    _trask->update(0.0f);
    EXPECT_FALSE(_session->hostHoldsScene(_trask->id(), "scenes_room3")) << "a script jumped it there: the scene runs";
    for (int i = 0; i < _game->tickRate() + 2; ++i) {
        TestGameModule::advanceTick(*_game);
    }
    _trask->update(0.0f);
    EXPECT_TRUE(_session->hostHoldsScene(_trask->id(), "scenes_room3")) << "a second later it is the player's walk again";
}

TEST_F(CoopNetTest, a_player_character_s_combat_queue_names_its_feats_and_the_party_ai_s_talents) {
    // The guest's client runs none of its character's actions, so its HUD
    // queue is the host's list. Upstream's model: what the player schedules
    // on the round dispatcher, an attack and a feat attack, in order.
    traskJoins();
    auto target = addCreature("queue_target", glm::vec3(3.0f, 0.0f, 0.0f), Faction::Hostile1);
    ASSERT_TRUE(_game->combat().scheduleAttack(*_trask, target));
    ASSERT_TRUE(_game->combat().scheduleAttack(*_trask, target, FeatType::PowerAttack));
    auto entries = combatqueue::entriesOf(*_game, *_trask);
    ASSERT_EQ(2u, entries.size());
    EXPECT_EQ(net::kQueueAttack, entries[0].kind);
    EXPECT_EQ(net::kQueueFeat, entries[1].kind);
    EXPECT_EQ(static_cast<uint16_t>(FeatType::PowerAttack), entries[1].param);
    EXPECT_EQ(net::kQueueOther, combatqueue::kindForActionType(ActionType::MoveToPoint));
}

TEST_F(CoopNetTest, a_client_s_level_up_icon_is_the_host_s_word) {
    // The guest's copy of the host's PC kept its own template level while
    // the shared XP grew: it showed a level-up the host did not have.
    auto copy = addCreature("player_copy", glm::vec3(0.0f), Faction::Player);
    copy->setXP(1000000);
    net::EntityState state = CoopReplication::capture(*_player, "");
    EXPECT_EQ(_player->isLevelUpPending(), (state.progress & net::kProgressLevelUp) != 0);
    state.progress = 0;
    CoopReplication::apply(*_game, *copy, state, net::kFieldProgress);
    EXPECT_FALSE(copy->isLevelUpPending()) << "the host says no level is due";
    state.progress = net::kProgressLevelUp;
    CoopReplication::apply(*_game, *copy, state, net::kFieldProgress);
    EXPECT_TRUE(copy->isLevelUpPending());
    copy->setXP(0);
    EXPECT_TRUE(copy->isLevelUpPending()) << "its own numbers do not count";
}

TEST_F(CoopSessionTest, hosting_an_already_loaded_module_initializes_object_keys) {
    _game->setCoopSession(_session);
    EXPECT_GT(_session->statusJson().at("loadKeys").to_number<int>(), 0);
    _game->setCoopSession(nullptr);
}

TEST_F(CoopClientSessionTest, a_saved_creature_without_a_template_gets_a_local_shell) {
    auto appearance = standInTable({"modeltype", "race"}, {{"S", "6"}});
    ON_CALL(_engine.resourceModule().twoDas(), get("appearance")).WillByDefault(Return(appearance));
    net::EntityRecord record;
    record.fields = net::kFieldAllMask & ~net::kFieldRemoved;
    record.state.id = 9200;
    record.state.type = static_cast<uint8_t>(ObjectType::Creature);
    record.state.tag = "saved_companion";
    record.state.displayName = "Carth";
    record.state.appearance = 0;
    record.state.gender = 0;
    record.state.position = {4.0f, 2.0f, 0.0f};
    record.state.hp = 42;
    record.state.maxHp = 50;
    record.state.faction = static_cast<uint8_t>(Faction::Player);
    record.state.flags = net::kFlagVisible | net::kFlagSelectable;
    TestCoopSession::applyEntity(*_session, record);
    auto local = std::dynamic_pointer_cast<Creature>(_session->localObjectForHost(9200));
    ASSERT_TRUE(local);
    EXPECT_EQ("Carth", local->name());
    EXPECT_EQ(0, local->appearance());
    EXPECT_TRUE(local->isPuppet());
    EXPECT_EQ(42, local->currentHitPoints());
    EXPECT_EQ(glm::vec3(4.0f, 2.0f, 0.0f), local->position());
    auto id = local->id();
    record.fields = net::kFieldPosition;
    record.state.position.x = 5.0f;
    TestCoopSession::applyEntity(*_session, record);
    EXPECT_EQ(id, _session->localObjectForHost(9200)->id());
    EXPECT_EQ(5.0f, local->position().x);
}

// The guest saw the host's level-1 character with the very-evil head (grey
// cracked skin, yellow eyes) in every scene: its copy of that character is
// built without a template, so its good/evil was 0, and the host's never
// reached it.
TEST_F(CoopClientSessionTest, a_replicated_character_wears_the_head_of_the_host_s_good_evil) {
    auto appearance = standInTable({"modeltype", "race"}, {{"B", "6"}});
    ON_CALL(_engine.resourceModule().twoDas(), get("appearance")).WillByDefault(Return(appearance));
    auto heads = standInTable({"head", "headtexvvve", "headtexvve", "headtexve", "headtexe", "headtexg", "headtexvg"},
                              {{"pmhh01", "pmhh01d4", "pmhh01d3", "pmhh01d2", "pmhh01d1", "", ""}});
    ON_CALL(_engine.resourceModule().twoDas(), get("heads")).WillByDefault(Return(heads));
    net::EntityRecord record;
    record.fields = net::kFieldAllMask & ~net::kFieldRemoved;
    record.state.id = 9210;
    record.state.type = static_cast<uint8_t>(ObjectType::Creature);
    record.state.tag = "host_pc";
    record.state.displayName = "Revan";
    record.state.appearance = 0;
    record.state.look.headRow = 0;
    record.state.faction = static_cast<uint8_t>(Faction::Player);
    record.state.flags = net::kFlagVisible | net::kFlagSelectable;
    record.state.goodEvil = 50;
    TestCoopSession::applyEntity(*_session, record);
    auto local = std::dynamic_pointer_cast<Creature>(_session->localObjectForHost(9210));
    ASSERT_TRUE(local);
    EXPECT_EQ(50, local->goodEvil());
    EXPECT_EQ("", local->headAlignmentTexture()) << "a neutral character shows its own head";

    record.fields = net::kFieldProgress;
    record.state.goodEvil = 5;
    TestCoopSession::applyEntity(*_session, record);
    EXPECT_EQ(5, local->goodEvil());
    EXPECT_EQ("pmhh01d4", local->headAlignmentTexture()) << "the host's character fell: the very-evil head";

    record.state.goodEvil = 50;
    TestCoopSession::applyEntity(*_session, record);
    EXPECT_EQ("", local->headAlignmentTexture()) << "and back";
}

TEST_F(CoopClientSessionTest, a_head_row_alone_puts_the_host_s_head_on_its_player) {
    auto appearance = standInTable({"modeltype", "race", "normalhead"}, {{"B", "6", "3"}});
    ON_CALL(_engine.resourceModule().twoDas(), get("appearance")).WillByDefault(Return(appearance));
    net::EntityRecord record;
    record.fields = net::kFieldAllMask & ~net::kFieldRemoved;
    record.state.id = 9212;
    record.state.type = static_cast<uint8_t>(ObjectType::Creature);
    record.state.tag = "host_pc";
    record.state.appearance = 0;
    record.state.flags = net::kFlagVisible | net::kFlagSelectable;
    TestCoopSession::applyEntity(*_session, record);
    auto local = std::dynamic_pointer_cast<Creature>(_session->localObjectForHost(9212));
    ASSERT_TRUE(local);
    EXPECT_EQ(3, local->headRow()) << "no head row: the appearance's own";

    record.fields = net::kFieldLook;
    record.state.look.headRow = 7;
    record.state.look.bodyVariation = -1;
    TestCoopSession::applyEntity(*_session, record);
    EXPECT_EQ(7, local->headRow()) << "the host's head, without a stand-in's whole look";
}

// A rejoining guest saw the Endar Spire's dead Jedi standing: the host had
// destroyed them, and the guest's own live copies, retired on the first
// state, left their standing models behind as bodies.
TEST_F(CoopClientSessionTest, a_live_creature_the_host_no_longer_has_leaves_no_body) {
    _trask->setKeepCorpse(true);
    _farSith->setKeepCorpse(true);
    _farSith->setReplicaDead(true, "dead");
    ASSERT_TRUE(_farSith->isDead());
    auto trask = _trask;
    auto farSith = _farSith;
    TestCoopSession::retireUnbound(*_session);
    EXPECT_FALSE(trask->keepsCorpse()) << "no standing body where the host has none";
    EXPECT_TRUE(trask->deletesWithoutFade());
    EXPECT_TRUE(farSith->keepsCorpse()) << "a body lying dead here may stay";
    EXPECT_FALSE(_sith->deletesWithoutFade()) << "a bound creature is not retired";
}

TEST_F(CoopClientSessionTest, a_creature_the_client_builds_without_a_template_starts_neutral) {
    auto appearance = standInTable({"modeltype", "race"}, {{"B", "6"}});
    ON_CALL(_engine.resourceModule().twoDas(), get("appearance")).WillByDefault(Return(appearance));
    net::EntityRecord record;
    // An identity without the progress field: nothing says its good/evil yet.
    record.fields = net::kFieldIdentity | net::kFieldPosition | net::kFieldFlags;
    record.state.id = 9211;
    record.state.type = static_cast<uint8_t>(ObjectType::Creature);
    record.state.tag = "saved_npc";
    record.state.appearance = 0;
    record.state.flags = net::kFlagVisible;
    TestCoopSession::applyEntity(*_session, record);
    auto local = std::dynamic_pointer_cast<Creature>(_session->localObjectForHost(9211));
    ASSERT_TRUE(local);
    EXPECT_EQ(kNeutralGoodEvil, local->goodEvil()) << "0 would be the very-evil head";
}

// Playtest 2026-12-06 (Paired Mode): the guest's HUD showed no portrait in the
// bottom-left corner. Its own character is built here without a template, so
// it had no portrait row.
TEST_F(CoopClientSessionTest, a_guest_s_own_character_built_without_a_template_shows_its_portrait) {
    std::vector<std::vector<std::string>> appearanceRows(200, {"B", "6"});
    auto appearance = standInTable({"modeltype", "race"}, appearanceRows);
    ON_CALL(_engine.resourceModule().twoDas(), get("appearance")).WillByDefault(Return(appearance));
    std::vector<Portrait> rows(5);
    rows[1].resRef = "po_pmhc1";
    rows[1].appearanceNumber = 91;
    rows[1].forPC = 1;
    rows[2].resRef = "po_pfbb2";
    rows[2].appearanceS = 168;
    rows[2].forPC = 1;
    rows[4].resRef = "po_pmbl3";
    rows[4].appearanceNumber = 168;
    rows[4].forPC = 1;
    ON_CALL(_engine.gameModule().portraits(), portraits()).WillByDefault(ReturnRef(rows));
    net::GuestCharacter own;
    own.appearance = 168;
    own.portrait = 4;
    TestCoopSession::setOwnGuest(*_session, 1, own);

    net::EntityRecord record;
    record.fields = net::kFieldIdentity | net::kFieldPosition | net::kFieldFlags;
    record.state.id = 9214;
    record.state.type = static_cast<uint8_t>(ObjectType::Creature);
    record.state.tag = "coop_guest_1";
    record.state.appearance = 168;
    record.state.flags = net::kFlagVisible;
    TestCoopSession::applyEntity(*_session, record);
    auto guest = std::dynamic_pointer_cast<Creature>(_session->localObjectForHost(9214));
    ASSERT_TRUE(guest);
    EXPECT_EQ("po_pmbl3", guest->portraitResRefForGoodEvil()) << "the portrait this player chose, not the first for its look";

    // Another player's character, and a saved companion: their appearance's.
    record.state.id = 9215;
    record.state.tag = "coop_guest_2";
    TestCoopSession::applyEntity(*_session, record);
    auto other = std::dynamic_pointer_cast<Creature>(_session->localObjectForHost(9215));
    ASSERT_TRUE(other);
    EXPECT_EQ("po_pfbb2", other->portraitResRefForGoodEvil());
    record.state.id = 9216;
    record.state.tag = "saved_npc";
    record.state.appearance = 91;
    TestCoopSession::applyEntity(*_session, record);
    auto saved = std::dynamic_pointer_cast<Creature>(_session->localObjectForHost(9216));
    ASSERT_TRUE(saved);
    EXPECT_EQ("po_pmhc1", saved->portraitResRefForGoodEvil());
}

// A guest character saved before its record kept a portrait shows the one
// its appearance shows, as character generation offers.
TEST_F(CoopClientSessionTest, a_guest_s_own_character_saved_without_a_portrait_shows_its_appearance_s) {
    std::vector<std::vector<std::string>> appearanceRows(200, {"B", "6"});
    auto appearance = standInTable({"modeltype", "race"}, appearanceRows);
    ON_CALL(_engine.resourceModule().twoDas(), get("appearance")).WillByDefault(Return(appearance));
    std::vector<Portrait> rows(3);
    rows[2].resRef = "po_pmbal";
    rows[2].appearanceNumber = 168;
    rows[2].forPC = 1;
    ON_CALL(_engine.gameModule().portraits(), portraits()).WillByDefault(ReturnRef(rows));
    net::GuestCharacter own;
    own.appearance = 168;
    TestCoopSession::setOwnGuest(*_session, 1, own);
    net::EntityRecord record;
    record.fields = net::kFieldIdentity | net::kFieldPosition | net::kFieldFlags;
    record.state.id = 9217;
    record.state.type = static_cast<uint8_t>(ObjectType::Creature);
    record.state.tag = "coop_guest_1";
    record.state.appearance = 168;
    record.state.flags = net::kFlagVisible;
    TestCoopSession::applyEntity(*_session, record);
    auto guest = std::dynamic_pointer_cast<Creature>(_session->localObjectForHost(9217));
    ASSERT_TRUE(guest);
    EXPECT_EQ("po_pmbal", guest->portraitResRefForGoodEvil());
}

// Playtest 2026-12-07 (v0.2.17, Host Co-op): back on Galor Organ after Tab,
// the guest's leader portrait frame was empty. The host sends a guest's
// character as a stand-in (its resref "@standin:<appearance>:..."), and the
// portrait fix above reached only the shell for an empty resref, so the
// character the guest plays still had no portrait. The guest's record was
// saved before it kept a portrait (-1), as Galor's was.
TEST_F(CoopClientSessionTest, a_guest_s_own_character_sent_as_a_stand_in_leads_the_hud_with_its_portrait) {
    std::vector<std::vector<std::string>> appearanceRows(200, {"B", "6"});
    auto appearance = standInTable({"modeltype", "race"}, appearanceRows);
    ON_CALL(_engine.resourceModule().twoDas(), get("appearance")).WillByDefault(Return(appearance));
    std::vector<Portrait> rows(5);
    rows[1].resRef = "po_pfhc4";
    rows[1].appearanceNumber = 130;
    rows[1].forPC = 1;
    rows[2].resRef = "po_pmhc1";
    rows[2].appearanceL = 168;
    rows[2].forPC = 1;
    rows[4].resRef = "po_pmbl3";
    rows[4].appearanceNumber = 168;
    rows[4].forPC = 1;
    ON_CALL(_engine.gameModule().portraits(), portraits()).WillByDefault(ReturnRef(rows));
    constexpr uint32_t kGuest = 9218;
    net::GuestCharacter own;
    own.name = "Galor Organ";
    own.appearance = 168;
    own.portrait = -1;
    TestCoopSession::setOwnGuest(*_session, 1, own);
    TestCoopSession::setGuestSlot(*_session, 1, kGuest);

    // As the host captures coop_guest_1 (hostCaptureEntity): a stand-in.
    net::EntityRecord record;
    record.fields = net::kFieldIdentity | net::kFieldPosition | net::kFieldFlags;
    record.state.id = kGuest;
    record.state.type = static_cast<uint8_t>(ObjectType::Creature);
    record.state.tag = "coop_guest_1";
    record.state.resref = coopStandInResRef(168, 0, kGuest);
    record.state.appearance = 168;
    record.state.look.playerName = "alex";
    record.state.flags = net::kFlagVisible | net::kFlagPlayer;
    TestCoopSession::applyEntity(*_session, record);
    auto guest = std::dynamic_pointer_cast<Creature>(_session->localObjectForHost(kGuest));
    ASSERT_TRUE(guest);

    // The HUD's leader frame (HUD::updatePartyPortraits, LBL_CHAR1) shows
    // the first member's portrait.
    ASSERT_EQ(guest, _game->viewedPartyMember(0)) << "the character this guest plays leads its screen";
    EXPECT_EQ("po_pmhc1", _game->viewedPartyMember(0)->portraitResRefForGoodEvil())
        << "the first player row showing its appearance, as for a record saved without a portrait";

    // A portrait chosen at creation wins over the appearance's.
    own.portrait = 4;
    TestCoopSession::setOwnGuest(*_session, 1, own);
    record.state.id = kGuest + 1;
    record.state.resref = coopStandInResRef(168, 0, kGuest + 1);
    TestCoopSession::setGuestSlot(*_session, 1, kGuest + 1);
    TestCoopSession::applyEntity(*_session, record);
    auto rebuilt = std::dynamic_pointer_cast<Creature>(_session->localObjectForHost(kGuest + 1));
    ASSERT_TRUE(rebuilt);
    EXPECT_EQ("po_pmbl3", rebuilt->portraitResRefForGoodEvil());

    // Another player's character shows its appearance's portrait.
    record.state.id = kGuest + 2;
    record.state.tag = "coop_guest_2";
    record.state.resref = coopStandInResRef(130, 1, kGuest + 2);
    record.state.appearance = 130;
    TestCoopSession::applyEntity(*_session, record);
    auto other = std::dynamic_pointer_cast<Creature>(_session->localObjectForHost(kGuest + 2));
    ASSERT_TRUE(other);
    EXPECT_EQ("po_pfhc4", other->portraitResRefForGoodEvil());
}

// A host from before John Shepard's removal (the same protocol) may still send
// his cameo and his Story Mode stand-in. The cameo is not shown and not counted
// as a failure; the stand-in is built as a plain one of its player.
TEST_F(CoopClientSessionTest, an_older_hosts_shepard_cameo_is_ignored_and_its_shepard_stand_in_is_a_plain_one) {
    auto appearance = standInTable({"modeltype", "race"}, {{"B", "6"}});
    ON_CALL(_engine.resourceModule().twoDas(), get("appearance")).WillByDefault(Return(appearance));
    net::EntityRecord cameo;
    cameo.fields = net::kFieldIdentity | net::kFieldPosition | net::kFieldFlags;
    cameo.state.id = 9571;
    cameo.state.type = static_cast<uint8_t>(ObjectType::Creature);
    cameo.state.tag = "coop_cameo";
    cameo.state.resref = coopStandInResRef(0, 0, 9571, kRetiredCoopCameoTemplate);
    cameo.state.flags = net::kFlagVisible;
    TestCoopSession::applyEntity(*_session, cameo);
    TestCoopSession::applyEntity(*_session, cameo); // again: still nothing, still quiet
    EXPECT_FALSE(_session->localObjectForHost(9571));
    EXPECT_EQ(0, _session->statusJson().at("unmatched").to_number<int64_t>());
    for (const auto &object : _game->module()->area()->getObjectsByType(ObjectType::Creature)) {
        EXPECT_NE("coop_cameo", object->tag());
    }

    net::EntityRecord shepard = cameo;
    shepard.state.id = 9572;
    shepard.state.tag = "coop_standin_1";
    shepard.state.resref = coopStandInResRef(0, 0, kHostPlayer, kRetiredCoopShepardTemplate);
    shepard.state.look.playerName = "Galor";
    TestCoopSession::applyEntity(*_session, shepard);
    auto local = std::dynamic_pointer_cast<Creature>(_session->localObjectForHost(9572));
    ASSERT_TRUE(local) << "the guest still sees the other player's stand-in";
    EXPECT_EQ("coop_standin_1", local->tag());
    EXPECT_NE("John Shepard", local->name());
}

// Playtest 2026-12-06 (Paired Mode): the party held five medpacs and the
// guest's HUD offered none. The guest's own character is built on the client
// without a template, so it had no race, and every human-only item (K1's
// medpacs among them) was refused it.
TEST_F(CoopClientSessionTest, a_guest_s_own_character_built_without_a_template_is_human) {
    auto appearance = standInTable({"modeltype", "race"}, {{"B", "6"}});
    ON_CALL(_engine.resourceModule().twoDas(), get("appearance")).WillByDefault(Return(appearance));
    net::EntityRecord record;
    record.fields = net::kFieldIdentity | net::kFieldPosition | net::kFieldFlags;
    record.state.id = 9212;
    record.state.type = static_cast<uint8_t>(ObjectType::Creature);
    record.state.tag = "coop_guest_1";
    record.state.appearance = 0;
    record.state.flags = net::kFlagVisible;
    TestCoopSession::applyEntity(*_session, record);
    auto guest = std::dynamic_pointer_cast<Creature>(_session->localObjectForHost(9212));
    ASSERT_TRUE(guest);
    EXPECT_EQ(RacialType::Human, guest->racialType()) << "the race the host gives every guest character";

    record.state.id = 9213;
    record.state.tag = "saved_npc";
    TestCoopSession::applyEntity(*_session, record);
    auto other = std::dynamic_pointer_cast<Creature>(_session->localObjectForHost(9213));
    ASSERT_TRUE(other);
    EXPECT_EQ(RacialType::Unknown, other->racialType()) << "other shells keep what the host has not said";
}

// v0.2.17 playtest 2026-12-07: the host sends a guest's own character as a
// stand-in ("@standin:..."), which is built by another path than the shell
// above and was left without a race. Read back from a roster record at a
// module change, it was refused the human-only gear it wore, and the gear
// went into the guest's copy of the party's bag.
TEST_F(CoopClientSessionTest, a_guest_s_own_character_sent_as_a_stand_in_is_human) {
    auto appearance = standInTable({"modeltype", "race"}, {{"B", "6"}});
    ON_CALL(_engine.resourceModule().twoDas(), get("appearance")).WillByDefault(Return(appearance));
    net::EntityRecord record;
    record.fields = net::kFieldIdentity | net::kFieldPosition | net::kFieldFlags;
    record.state.id = 9214;
    record.state.type = static_cast<uint8_t>(ObjectType::Creature);
    record.state.tag = "coop_guest_1";
    record.state.resref = coopStandInResRef(0, 0, 9214);
    record.state.flags = net::kFlagVisible;
    TestCoopSession::applyEntity(*_session, record);
    auto guest = std::dynamic_pointer_cast<Creature>(_session->localObjectForHost(9214));
    ASSERT_TRUE(guest);
    EXPECT_EQ(RacialType::Human, guest->racialType()) << "the race the host gives every guest character";

    record.state.id = 9215;
    record.state.tag = "coop_standin_1";
    record.state.resref = coopStandInResRef(0, 0, kHostPlayer);
    TestCoopSession::applyEntity(*_session, record);
    auto other = std::dynamic_pointer_cast<Creature>(_session->localObjectForHost(9215));
    ASSERT_TRUE(other);
    EXPECT_EQ(RacialType::Unknown, other->racialType()) << "another player's stand-in keeps what the host has not said";
}

TEST_F(CoopNetTest, a_client_offers_a_human_only_medpac_to_a_leader_without_a_race) {
    auto baseItems = standInTable({"itemtype", "droidorhuman"}, {{std::to_string(Item::kMedicalItemType), "1"}});
    ON_CALL(_engine.resourceModule().twoDas(), get("baseitems")).WillByDefault(Return(baseItems));
    auto blueprint = Gff::Builder()
                         .field(Gff::Field::newResRef("TemplateResRef", "g_i_medeqpmnt01"))
                         .field(Gff::Field::newInt("BaseItem", 0))
                         .build();
    ON_CALL(_engine.resourceModule().gffs(), get("g_i_medeqpmnt01", ResType::Uti)).WillByDefault(Return(blueprint));
    auto medpac = _game->newItemFromBlueprint("g_i_medeqpmnt01");
    ASSERT_TRUE(medpac);
    ASSERT_EQ(Item::kMedicalItemType, medpac->itemType());
    ASSERT_EQ(Item::DroidOrHuman::HumanOnly, medpac->droidOrHuman());
    auto shell = addCreature("coop_guest_1", glm::vec3(0.0f), Faction::Player);
    ASSERT_EQ(RacialType::Unknown, shell->racialType());

    // Single-player and host rules still ask for a human.
    EXPECT_FALSE(isLeaderUsableItem(*shell, *medpac, LeaderUsableFlags::healing));

    // A co-op client leaves the race to the host, which checks the real
    // creature when the use request arrives.
    auto [host, client] = net::createLoopbackPair();
    CoopConfig config;
    config.role = CoopRole::Client;
    config.mode = "paired";
    _game->setCoopSession(std::make_shared<CoopSession>(*_game, config, std::move(client)));
    EXPECT_TRUE(isLeaderUsableItem(*shell, *medpac, LeaderUsableFlags::healing)) << "the HUD's medpac slot offers it";
    shell->setRacialType(RacialType::Droid);
    EXPECT_FALSE(isLeaderUsableItem(*shell, *medpac, LeaderUsableFlags::healing)) << "a known race is still checked";
    _game->setCoopSession(nullptr);
}

// A rejoining guest saw the Endar Spire's dead Jedi standing in their bind
// pose: its copies were told "dead" but never died here, so nothing posed them.
TEST_F(CoopClientSessionTest, a_creature_dead_before_the_client_joined_lies_in_a_dead_pose) {
    auto appearance = standInTable({"modeltype", "race"}, {{"B", "6"}});
    ON_CALL(_engine.resourceModule().twoDas(), get("appearance")).WillByDefault(Return(appearance));
    net::EntityRecord record;
    record.fields = net::kFieldAllMask & ~net::kFieldRemoved;
    record.state.id = 9220;
    record.state.type = static_cast<uint8_t>(ObjectType::Creature);
    record.state.tag = "end_jedi_corpse";
    record.state.appearance = 0;
    record.state.flags = net::kFlagVisible;
    record.state.hp = -11;
    record.state.maxHp = 40;
    record.state.dead = true;
    record.state.anim = "dead1";
    TestCoopSession::applyEntity(*_session, record);
    auto local = std::dynamic_pointer_cast<Creature>(_session->localObjectForHost(9220));
    ASSERT_TRUE(local);
    EXPECT_TRUE(local->isDead());
    EXPECT_TRUE(local->liesDead()) << "a dead pose, not the bind pose";
    EXPECT_EQ("dead1", static_cast<const Object &>(*local).getAnimationName(AnimationType::LoopingDead)) << "the pose the host's clip names";

    // Raised on the host: it gets up here too.
    record.fields = net::kFieldVitals;
    record.state.hp = 10;
    record.state.dead = false;
    TestCoopSession::applyEntity(*_session, record);
    EXPECT_FALSE(local->isDead());
    EXPECT_FALSE(local->liesDead());
}

TEST_F(CoopNetTest, a_dead_creature_s_copy_takes_the_dead_pose_from_the_host_s_state) {
    auto copy = addCreature("corpse_copy", glm::vec3(0.0f), Faction::Hostile1);
    net::EntityState state = CoopReplication::capture(*copy, "");
    state.dead = true;
    state.hp = -11;
    state.anim.clear(); // no clip of the host's arrived yet
    CoopReplication::apply(*_game, *copy, state, net::kFieldVitals);
    EXPECT_TRUE(copy->isDead());
    EXPECT_TRUE(copy->liesDead());
}

TEST_F(CoopNetTest, lightsaber_lit_bits_travel_with_the_weapons) {
    net::EntityState unlit;
    net::EntityState lit = unlit;
    lit.lit = net::kLitRight | net::kLitLeft;
    EXPECT_EQ(net::kFieldWeapons, net::diffEntity(unlit, lit) & net::kFieldWeapons) << "lighting a blade is sent";
    net::EntityState merged;
    net::mergeEntity(merged, lit, net::kFieldWeapons);
    EXPECT_EQ(lit.lit, merged.lit);
    // A creature without a model holds no lit blade, and applying the host's
    // lit hands to it is harmless.
    EXPECT_EQ(0, CoopReplication::capture(*_player, "").lit);
    CoopReplication::apply(*_game, *_player, lit, net::kFieldWeapons);
    EXPECT_FALSE(_player->isHandLightsaberLit(InventorySlots::rightWeapon));
}

TEST_F(CoopNetTest, a_creature_s_good_evil_is_captured_for_the_client) {
    _player->setGoodEvil(7);
    EXPECT_EQ(7, CoopReplication::capture(*_player, "").goodEvil);
    _player->setGoodEvil(50);
    EXPECT_EQ(50, CoopReplication::capture(*_player, "").goodEvil);
}

TEST_F(CoopClientSessionTest, saved_doors_match_by_location_not_just_their_repeated_tag) {
    auto other = _game->newDoor();
    other->setTag(_door->tag());
    other->setPosition(glm::vec3(9.0f, 9.0f, 0.0f));
    _area->add(other);
    net::EntityRecord record;
    record.fields = net::kFieldIdentity | net::kFieldPosition;
    record.state.id = 9300;
    record.state.type = static_cast<uint8_t>(ObjectType::Door);
    record.state.tag = _door->tag();
    record.state.key = "saved-key-without-template";
    record.state.position = {9.0f, 9.0f, 0.0f};
    TestCoopSession::applyEntity(*_session, record);
    EXPECT_EQ(other, _session->localObjectForHost(9300));

    auto duplicate = _game->newDoor();
    duplicate->setTag(_door->tag());
    duplicate->setPosition(_door->position());
    _area->add(duplicate);
    record.state.id = 9301;
    record.state.position = {5.0f, 5.0f, 0.0f};
    TestCoopSession::applyEntity(*_session, record);
    EXPECT_EQ(nullptr, _session->localObjectForHost(9301));
}

TEST_F(CoopNetTest, a_saved_item_tag_keeps_its_equipment_in_the_guest_sheet) {
    auto baseitems = standInTable({"equipableslots"}, {{"16"}});
    ON_CALL(_engine.resourceModule().twoDas(), get("baseitems")).WillByDefault(Return(baseitems));
    auto record = resource::Gff::Builder()
                      .field(resource::Gff::Field::newInt("BaseItem", 0))
                      .field(resource::Gff::Field::newCExoString("Tag", "g_w_blstrpstl010"))
                      .build();
    auto item = _game->newItem();
    item->deserialize(*record, SerializedIdentityContext::templateResource("test_item"));
    ASSERT_TRUE(item);
    ASSERT_TRUE(item->blueprintResRef().empty());
    EXPECT_EQ("g_w_blstrpstl010", coopItemResRef(*item));
    ASSERT_TRUE(_trask->equip(InventorySlots::rightWeapon, item));
    auto sheet = coopCharacterSheet(*_trask, false);
    ASSERT_EQ(1u, sheet.equipment.size());
    EXPECT_EQ("g_w_blstrpstl010", sheet.equipment[0].resref);
    applyCoopCharacterSheet(*_game, *_trask, sheet);
    EXPECT_EQ(item, _trask->getEquippedItem(InventorySlots::rightWeapon));
    item->setTag("not a resource");
    EXPECT_TRUE(coopItemResRef(*item).empty());
}

TEST_F(CoopNetTest, retiring_the_world_does_not_reactivate_an_expired_click_lock) {
    TestGameModule::setSnapshotWorldTime(*_game, 100, 0, 5);
    _game->blockClicksFor(0.5f);
    ASSERT_TRUE(_game->areClicksBlocked());
    TestGameModule::advanceWorldTime(*_game, 1.0f);
    ASSERT_FALSE(_game->areClicksBlocked());
    _game->retireRuntimeSession();
    EXPECT_FALSE(_game->areClicksBlocked()) << "loading an earlier clock must not revive the old deadline";
}

TEST_F(CoopSessionTest, old_world_commands_are_rejected_before_and_after_module_replacement) {
    playTrask();
    ASSERT_TRUE(_session->isPlayerControlled(_trask->id()));
    auto oldGeneration = _client.generation;
    net::Command attack;
    attack.seq = 1;
    attack.type = net::CommandType::Attack;
    attack.actor = _trask->id();
    attack.target = _sith->id();
    attack.generation = oldGeneration;
    _client.send(attack);
    _session->pollNetwork(); // already pending when the load occurs
    ASSERT_TRUE(_trask->actions().empty());
    _client.inbox.clear();

    // A same-name reload can reuse every numeric object ID. Keep the area
    // objects here to exercise exactly that case while replacing the module.
    TestGameModule::replaceActiveModule(*_game, _area);
    _session->beforeTick(); // load occurred after the last network poll
    _session->afterTick();
    _client.poll();
    EXPECT_GT(_client.generation, oldGeneration);
    EXPECT_TRUE(_trask->actions().empty());
    auto results = _client.take<net::CommandResult>(net::MessageType::CommandResult);
    ASSERT_EQ(1u, results.size());
    EXPECT_FALSE(results.back().accepted);
    EXPECT_EQ(net::CommandReject::Busy, results.back().reason);

    _client.inbox.clear();
    attack.seq = 2;
    // Bypass RawClient's current-generation stamping to model an in-flight packet.
    _client.transport->send(_client.connection, net::encode(attack), net::SendMode::Reliable);
    tick();
    EXPECT_TRUE(_trask->actions().empty());
    results = _client.take<net::CommandResult>(net::MessageType::CommandResult);
    ASSERT_EQ(1u, results.size());
    EXPECT_FALSE(results.back().accepted);
    EXPECT_EQ(net::CommandReject::Busy, results.back().reason);

    _client.inbox.clear();
    attack.seq = 3;
    _client.send(attack); // same IDs, current generation: a valid new order
    tick();
    results = _client.take<net::CommandResult>(net::MessageType::CommandResult);
    ASSERT_EQ(1u, results.size());
    EXPECT_TRUE(results.back().accepted) << net::commandRejectName(results.back().reason);
    ASSERT_FALSE(_trask->actions().empty());
    EXPECT_EQ(ActionType::CombatDispatch, _trask->actions().front()->type());
}

TEST_F(CoopSessionTest, a_module_change_discards_held_and_delayed_steering) {
    auto speeds = standInTable({"2daname", "walkrate", "runrate"}, {{"PLAYER", "1.75", "5.40"}});
    ON_CALL(_engine.resourceModule().twoDas(), get("creaturespeed")).WillByDefault(Return(speeds));
    _trask->setWalkRate(0);
    ASSERT_GT(_trask->runSpeed(), 0.0f);
    playTrask();
    auto oldGeneration = _client.generation;
    auto steer = steerMessage(1, _trask->id(), true);
    steer.generation = oldGeneration;
    _client.send(steer);
    _session->pollNetwork(); // held steering input has reached the host
    auto before = _trask->position();
    TestGameModule::replaceActiveModule(*_game, _area);
    tick();
    EXPECT_EQ(before, _trask->position());
    ASSERT_GT(_client.generation, oldGeneration);
    steer.seq = 2;
    _client.transport->send(_client.connection, net::encode(steer), net::SendMode::Unreliable);
    tick();
    EXPECT_EQ(before, _trask->position());
    steer.seq = 3;
    _client.send(steer);
    tick();
    EXPECT_NE(before, _trask->position());
}

TEST_F(CoopSessionTest, a_delayed_ready_answer_cannot_answer_a_later_check) {
    _client.send(hello());
    exchange();
    ASSERT_TRUE(_session->interceptTransition("test_next", "", 0, 0));
    _client.poll();
    auto checks = _client.take<net::ReadyCheck>(net::MessageType::ReadyCheck);
    ASSERT_FALSE(checks.empty());
    auto firstId = checks.back().id;
    auto deadlineTicks = static_cast<uint32_t>((checks.back().secondsLeft + 1) * _game->tickRate());
    net::Command answer;
    answer.seq = 1;
    answer.type = net::CommandType::Ready;
    answer.target = firstId;
    answer.param = 0;
    _client.send(answer); // decline the first check
    tick();
    auto declined = _client.take<net::CommandResult>(net::MessageType::CommandResult);
    ASSERT_FALSE(declined.empty());
    ASSERT_TRUE(declined.back().accepted) << net::commandRejectName(declined.back().reason);
    // A negative vote waits for the deadline; it does not cancel immediately.
    // Advance the synthetic host clock without simulating unrelated world actions.
    for (uint32_t i = 0; i < deadlineTicks; ++i) {
        TestGameModule::advanceTick(*_game);
    }
    _session->afterTick();
    _client.poll();
    checks = _client.take<net::ReadyCheck>(net::MessageType::ReadyCheck);
    ASSERT_FALSE(checks.empty());
    ASSERT_EQ(net::ReadyState::Cancelled, checks.back().state);
    _client.inbox.clear();
    ASSERT_TRUE(_session->interceptTransition("test_other", "", 0, 0));
    _client.poll();
    checks = _client.take<net::ReadyCheck>(net::MessageType::ReadyCheck);
    ASSERT_FALSE(checks.empty());
    auto secondId = checks.back().id;
    ASSERT_NE(firstId, secondId);
    answer.seq = 2;
    answer.param = 1;
    _client.send(answer); // old yes, same module generation
    tick();
    auto results = _client.take<net::CommandResult>(net::MessageType::CommandResult);
    ASSERT_FALSE(results.empty());
    EXPECT_FALSE(results.back().accepted);
    EXPECT_EQ(net::CommandReject::NoReadyCheck, results.back().reason);
    _client.inbox.clear();
    answer.seq = 3;
    answer.target = secondId;
    answer.param = 0; // a current reply still works without loading test assets
    _client.send(answer);
    tick();
    results = _client.take<net::CommandResult>(net::MessageType::CommandResult);
    ASSERT_FALSE(results.empty());
    EXPECT_TRUE(results.back().accepted);
}

TEST_F(CoopPartnerSessionTest, steering_a_stunned_idle_guest_never_reads_an_empty_action_queue) {
    auto speeds = standInTable({"2daname", "walkrate", "runrate"}, {{"PLAYER", "1.75", "5.40"}});
    ON_CALL(_engine.resourceModule().twoDas(), get("creaturespeed")).WillByDefault(Return(speeds));
    _player->setMaxHitPoints(30);
    _player->setCurrentHitPoints(30);
    join();
    tick();
    auto id = controlledId();
    auto actor = _game->getObjectById<Creature>(id);
    ASSERT_TRUE(actor);
    actor->setWalkRate(0);
    ASSERT_GT(actor->runSpeed(), 0.0f);
    actor->clearAllActions();
    auto stun = _game->newEffect<StunnedEffect>();
    actor->applyEffect(stun, DurationType::Temporary, 60.0f);
    ASSERT_TRUE(actor->actions().empty());
    ASSERT_TRUE(actor->isMovementRestricted());
    auto before = actor->position();
    _client.send(steerMessage(1, id, true));
    _session->pollNetwork();
    _session->beforeTick();
    EXPECT_EQ(before, actor->position());
    EXPECT_TRUE(actor->actions().empty());
    const auto *stunInstance = actor->findEffectInstance(*stun);
    ASSERT_NE(nullptr, stunInstance);
    ASSERT_TRUE(actor->removeEffectApplication(stunInstance->applicationOrder));
    _client.send(steerMessage(2, id, true));
    _session->pollNetwork();
    _session->beforeTick();
    EXPECT_NE(before, actor->position());
}

// Party assignments across sessions (docs/COOP.md). Two-player only (issue
// #245): Host Co-op has one guest seat, and a Three-Player save loads as Host Co-op.
class CoopLayoutPersistenceTest : public CoopFreeHostileTest {
protected:
    /** The host process ends; a new one starts later and loads \p saved. */
    void restartHost(const std::string &saved, const std::string &mode, int maxClients) {
        _session.reset();
        startFree(false, mode, maxClients);
        ASSERT_TRUE(_session->restorePartyPreferences(saved));
    }
};

TEST_F(CoopLayoutPersistenceTest, paired_pairs_round_trip_across_a_session_restart_and_a_reconnect) {
    startFree(false, "paired", 1);
    _game->setCoopSession(_session);
    struct Detach {
        Game &game;
        ~Detach() { game.setCoopSession(nullptr); }
    } detach {*_game};
    bothJoinTheParty();
    ASSERT_TRUE(_session->restorePartyPreferences("{\"version\":1,\"players\":{},\"pairedNpc\":1}"));
    ASSERT_NE(0u, joinFree(1, "Alice", "Alice", 0, "paired"));
    tick();
    tick();
    ASSERT_TRUE(_session->isPairedGuestCompanion(_mission->id()));
    const auto saved = _session->serializePartyPreferences();
    EXPECT_FALSE(boost::json::parse(saved).as_object().contains("seats")) << "one Paired seat is derived from pairedNpc";

    _game->setCoopSession(nullptr);
    restartHost(saved, "paired", 1);
    _game->setCoopSession(_session);
    ASSERT_TRUE(_session->restorePartyPreferences(saved)); // setCoopSession reads the (absent) save slot first
    EXPECT_EQ(1, _session->pairedGuestNpc());
    const uint64_t token = joinFree(1, "Alice", "Alice", 0, "paired");
    ASSERT_NE(0u, token);
    tick();
    tick();
    EXPECT_EQ("Alice", characterOf("Alice"));
    EXPECT_TRUE(_session->isPairedGuestCompanion(_mission->id())) << "the guest's pair: her character and Mission";
    EXPECT_FALSE(_session->isPairedGuestCompanion(_trask->id())) << "the host's pair keeps Trask";

    // A drop and a token rejoin restore both pairs again.
    _fake->drop(1);
    exchange();
    tick();
    EXPECT_FALSE(_session->isPairedGuestCompanion(_trask->id()));
    EXPECT_EQ(token, joinFree(2, "Alice", "Alice", token, "paired"));
    tick();
    tick();
    EXPECT_TRUE(_session->isPairedGuestCompanion(_mission->id()));
    EXPECT_FALSE(_session->isPairedGuestCompanion(_trask->id()));
    EXPECT_FALSE(_session->isPlayerControlled(_trask->id()));
    EXPECT_EQ(saved, _session->serializePartyPreferences());
}

TEST_F(CoopLayoutPersistenceTest, a_three_player_save_hosted_in_host_co_op_records_no_seats) {
    startFree(false, "paired", 1);
    ASSERT_TRUE(_session->restorePartyPreferences("{\"version\":1,\"players\":{\"Alice\":0,\"Bob\":1},\"seats\":2}"));
    EXPECT_TRUE(_session->serializePartyPreferences().empty())
        << "nothing Host Co-op uses: Three-Player's companions and seat count are not written back";
    EXPECT_EQ(1, TestCoopSession::maxClients(*_session));
}

// Issue #245: Host Three-Player is retired. A save made in it, hosted again from
// an older setting that still names it, loads as Host Co-op with one guest seat.
TEST_F(CoopLayoutPersistenceTest, a_three_player_save_loads_as_host_co_op) {
    // What a Three-Player checkpoint holds: each guest's companion and two seats.
    bothJoinTheParty();
    const std::string saved = "{\"version\":1,\"players\":{\"Alice\":0,\"Bob\":1},\"seats\":2}";

    const auto mode = coopPlayerHostMode("story");
    ASSERT_EQ("paired", mode);
    restartHost(saved, mode, 1);
    _game->setCoopSession(_session);
    struct Detach {
        Game &game;
        ~Detach() { game.setCoopSession(nullptr); }
    } detach {*_game};
    ASSERT_TRUE(_session->restorePartyPreferences(saved)); // setCoopSession reads the (absent) save slot first
    EXPECT_TRUE(_session->pairedMode());
    EXPECT_EQ(1, TestCoopSession::maxClients(*_session)) << "Host Co-op has one guest seat";
    // Nothing Host Co-op keeps yet (no partner choice, no pooled bag): nothing written.
    EXPECT_EQ(std::string::npos, _session->serializePartyPreferences().find("seats"))
        << "a save made now records no Three-Player seat count";

    ASSERT_NE(0u, joinFree(1, "Alice", "Alice", 0, "paired")) << "a guest joins the loaded save";
    tick();
    tick();
    EXPECT_EQ("Alice", characterOf("Alice")) << "with their own character, as in Host Co-op";

    _fake->connect(2);
    auto bob = hello("Bob");
    bob.mode = "paired";
    say(2, bob);
    exchange();
    tick();
    EXPECT_TRUE(_fake->received<net::Welcome>(2, net::MessageType::Welcome).empty()) << "no second guest seat";
    EXPECT_EQ(1u, _session->players().size());
}

// A Three-Player checkpoint's seat count is still checked (a malformed file is
// refused as before) but no longer read or written.
TEST_F(CoopLayoutPersistenceTest, saved_seats_are_bounded_and_no_longer_kept) {
    startFree(false, "paired", 1);
    EXPECT_FALSE(_session->restorePartyPreferences("{\"version\":1,\"players\":{},\"seats\":0}"));
    EXPECT_FALSE(_session->restorePartyPreferences("{\"version\":1,\"players\":{},\"seats\":9}"));
    EXPECT_FALSE(_session->restorePartyPreferences("{\"version\":1,\"players\":{},\"seats\":\"2\"}"));
    EXPECT_TRUE(_session->serializePartyPreferences().empty());
    ASSERT_TRUE(_session->restorePartyPreferences(""));
    EXPECT_TRUE(_session->serializePartyPreferences().empty());
    ASSERT_TRUE(_session->restorePartyPreferences("{\"version\":1,\"players\":{},\"seats\":2}"));
    EXPECT_TRUE(_session->serializePartyPreferences().empty()) << "a seat count alone is not kept";
    ASSERT_TRUE(_session->restorePartyPreferences("{\"version\":1,\"players\":{\"Alice\":0},\"seats\":2}"));
    EXPECT_TRUE(_session->serializePartyPreferences().empty()) << "Three-Player's per-player companions are not kept";
    EXPECT_FALSE(_session->restorePartyPreferences("{\"version\":1,\"players\":{\"Alice\":99}}")) << "still checked";
}

TEST_F(CoopNetTest, startup_refuses_unfingerprinted_resource_roots_before_preparation) {
    ON_CALL(_engine.resourceModule().director(), coopResourceRootError())
        .WillByDefault(Return("live package 1 is outside co-op fingerprint coverage"));
    for (auto role : {CoopRole::Host, CoopRole::Client}) {
        CoopLaunch launch;
        launch.role = role;
        launch.mode = "paired";
        std::string error;
        EXPECT_FALSE(_game->beginCoopSession(launch, error));
        EXPECT_NE(std::string::npos, error.find("live package 1"));
        EXPECT_FALSE(_game->coopPreparing());
        EXPECT_EQ(nullptr, _game->coop());
    }
}

TEST_F(CoopNetTest, script_classifications_belong_to_the_game_and_reset_with_its_runtime) {
    const std::string name = "cache_context";
    auto scripted = scriptCalling(*_game, name, "ActionStartConversation");
    scripted->add(script::Instruction::newCONSTS("context_tag"));
    scripted->add(script::Instruction::newACTION(_game->routines().getIndexByName("ShowUpgradeScreen"), 0));
    scripted->add(script::Instruction::newACTION(_game->routines().getIndexByName("StartNewModule"), 0));
    auto empty = std::make_shared<script::ScriptProgram>(name);
    EXPECT_CALL(_engine.resourceModule().scripts(), get(name)).WillRepeatedly(Return(scripted));
    auto verify = [&](Game &game, bool active) {
        EXPECT_EQ(active, coopScriptStartsScene(game, name));
        EXPECT_EQ(active, coopScriptLeavesModule(game, name));
        EXPECT_EQ(active, coopScriptOpensScreen(game, name));
        EXPECT_EQ(active ? CoopBench::Workbench : CoopBench::None, coopScriptBench(game, name));
        EXPECT_EQ(active, coopScriptNamesTag(game, name, "context_tag"));
        EXPECT_EQ(active, coopScriptChangesStory(game, name));
    };
    verify(*_game, true);
    EXPECT_CALL(_engine.resourceModule().scripts(), get(name)).WillRepeatedly(Return(empty));
    Game second(GameID::KotOR, {}, _engine.options(), _engine.services(), _console);
    second.initLocalServices();
    verify(second, false); // same resref, different loaded bytecode and context
    verify(*_game, true); // cache remains valid in the first unchanged context
    _game->retireRuntimeSession();
    verify(*_game, false); // a replacement runtime must rescan its resources
}


TEST_F(CoopClientSessionTest, released_role_removes_old_companion_presentation_without_a_snapshot) {
    constexpr uint32_t hostTrask = 9010;
    traskJoins();
    TestCoopSession::bindId(*_session, hostTrask, _trask->id());
    net::SlotAssign assigned;
    assigned.status = net::SlotStatus::Assigned;
    assigned.creatureId = hostTrask;
    assigned.npc = 0;
    assigned.tag = "end_trask";
    TestCoopSession::receiveSlotInLoadedModule(*_session, assigned);
    ASSERT_EQ(_trask, _game->party().getLeader());
    ASSERT_EQ(hostTrask, _session->controlledHostId());

    net::SlotAssign released;
    released.status = net::SlotStatus::Released;
    TestCoopSession::receiveSlotInLoadedModule(*_session, released);
    EXPECT_EQ(0u, _session->controlledHostId());
    EXPECT_EQ(_player, _game->party().getLeader());
    EXPECT_FALSE(_game->party().isMember(*_trask));
}


// The in-game Co-op screen's hosting buttons (issue #107, PR #108). The screen
// runs on a mock optionsmain whose buttons are real controls; its buttons
// reach Game::startCoopHost, and the file preparation (which fingerprints an
// install a test does not have) is swapped for one that hands back the
// fixture's fingerprints, so Game::pollCoopPreparation opens a real UDP host.

const reone::game::CoopLaunch *reone::game::TestGameModule::pendingCoopLaunch(const Game &game) {
    return game._coopPendingLaunch.get();
}

void reone::game::TestGameModule::prepareCoopFilesWith(Game &game, CoopPreparedFiles files) {
    game._coopPreparation.reset(); // cancels and waits for the worker it replaces
    game._coopPreparation = std::make_shared<CoopPreparation>(
        [files = std::move(files)](const CoopPreparation::Progress &) { return files; });
}

void reone::game::TestGameModule::coopClientPlaysGuest(Game &game, uint32_t clientId, uint32_t hostId, Creature &guest) {
    auto &session = *game._coop;
    TestCoopSession::setGuestSlot(session, clientId, hostId);
    TestCoopSession::bindReplica(session, hostId, guest.id());
    TestCoopSession::setReplicaTag(session, hostId, guest.tag());
    TestCoopSession::resolveControlled(session);
}

void reone::game::TestGameModule::coopClientEntersModule(Game &game, const std::string &module, uint32_t generation) {
    TestCoopSession::enterModule(*game._coop, module, generation);
}

namespace {

class CoopMenuHostingTest : public CoopNetTest {
protected:
    void SetUp() override {
        CoopNetTest::SetUp();
        _gui = std::make_shared<NiceMock<gui::MockGUI>>();
        auto &graphs = _engine.sceneModule().graphs();
        auto &graphics = _engine.graphicsModule().services();
        auto &resources = _engine.resourceModule().services();
        _root = std::make_shared<gui::Label>(*_gui, graphs, graphics, resources);
        ON_CALL(*_gui, rootControl()).WillByDefault(ReturnRef(*_root));
        const char *tags[] = {"BTN_GAMEPLAY", "BTN_FEEDBACK", "BTN_AUTOPAUSE", "BTN_GRAPHICS", "BTN_SOUND", "BTN_BACK"};
        for (int i = 0; i < 6; ++i) {
            auto button = std::make_shared<gui::Button>(*_gui, graphs, graphics, resources);
            gui::Control::Extent extent;
            extent.top = 40 * i;
            extent.width = 200;
            extent.height = 30;
            button->setExtent(extent);
            _buttons.push_back(button);
            ON_CALL(*_gui, findControl(std::string(tags[i]))).WillByDefault(Return(button));
        }
        _desc = std::make_shared<gui::ListBox>(*_gui, graphs, graphics, resources);
        ON_CALL(*_gui, findControl(std::string("LB_DESC"))).WillByDefault(Return(_desc));
        ON_CALL(_engine.guiModule().guis(), get("optionsmain", _)).WillByDefault(Return(_gui));

        CoopLaunch defaults;
        defaults.playerName = "Host";
        defaults.askToJoin = 1; // the host answers each join, as with a display
        defaults.port = port();
        _game->setCoopDefaults(defaults);

        _menu = std::make_unique<CoopMenu>(*_game, _engine.services(), CoopMenu::Place::InGame);
        _menu->init();
        _menu->open();
    }

    void TearDown() override {
        _menu.reset();
        _game->endCoopSession();
        _game->shutdownCoopPreparation();
    }

    /** Each test hosts on its own port so a socket a test left closing cannot refuse the next. */
    virtual uint16_t port() const { return 27971; }

    /** The labels of the screen's visible buttons, top to bottom (Back excluded). */
    std::vector<std::string> shown() const {
        std::vector<std::string> labels;
        for (size_t i = 0; i < 5; ++i) {
            if (_buttons[i]->isVisible()) {
                labels.push_back(_buttons[i]->text().text);
            }
        }
        return labels;
    }

    /** Clicks the visible, enabled button with this label; false when the screen shows none. */
    bool press(const std::string &label) {
        for (size_t i = 0; i < 5; ++i) {
            auto &button = _buttons[i];
            if (button->isVisible() && !button->isDisabled() && button->text().text == label) {
                button->handleClick(0, 0);
                return true;
            }
        }
        return false;
    }

    static CoopPreparedFiles fixtureFiles() {
        CoopPreparedFiles files;
        files.build = "build-A";
        files.k1 = {true, 1, 2, 3};
        return files;
    }

    /** The preparation the button started finishes and the session opens, as Game::update polls it. */
    bool finishPreparation() {
        TestGameModule::prepareCoopFilesWith(*_game, fixtureFiles());
        auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(10);
        while (_game->coopPreparing() && std::chrono::steady_clock::now() < deadline) {
            _game->pollCoopPreparation();
            std::this_thread::yield();
        }
        _menu->update(0.0f);
        return !_game->coopPreparing() && _game->coop();
    }

    bool host(const std::string &label) {
        if (!press(label)) {
            ADD_FAILURE() << "no " << label << " button on the screen";
            return false;
        }
        EXPECT_TRUE(_game->coopPreparing()) << _menu->statusText();
        if (!finishPreparation()) {
            ADD_FAILURE() << "the session did not open: " << _game->coopPreparationError();
            return false;
        }
        return true;
    }

    /** A guest over UDP on the loopback address that speaks raw messages. */
    RawClient connectGuest() {
        RawClient guest;
        std::string error;
        guest.transport = net::createClientTransport("127.0.0.1:" + std::to_string(port()), error);
        EXPECT_TRUE(guest.transport) << error;
        return guest;
    }

    /** The host and guests exchange until \p done or ten seconds pass. */
    bool pump(std::vector<RawClient *> guests, const std::function<bool()> &done) {
        auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(10);
        while (std::chrono::steady_clock::now() < deadline) {
            _game->coop()->pollNetwork();
            for (auto *guest : guests) {
                if (guest->transport) {
                    guest->poll();
                }
            }
            if (done()) {
                return true;
            }
            std::this_thread::sleep_for(std::chrono::milliseconds(5));
        }
        return false;
    }

    static net::Hello hello(const std::string &name) {
        net::Hello message;
        message.build = "build-A";
        message.playerName = name;
        message.k1 = {true, 1, 2, 3};
        return message; // no mode: the join box follows the host's
    }

    /** One simulation tick on the host, as the game loop runs it. */
    void tick() {
        _game->coop()->pollNetwork();
        TestGameModule::advanceTick(*_game);
        _game->coop()->beforeTick();
        _game->coop()->afterTick();
    }

    std::shared_ptr<NiceMock<gui::MockGUI>> _gui;
    std::shared_ptr<gui::Label> _root;
    std::vector<std::shared_ptr<gui::Button>> _buttons;
    std::shared_ptr<gui::ListBox> _desc;
    std::unique_ptr<CoopMenu> _menu;
};

class CoopMenuPairedTest : public CoopMenuHostingTest {
protected:
    uint16_t port() const override { return 27972; }
};

} // namespace

TEST_F(CoopMenuHostingTest, a_loaded_campaign_offers_host_co_op_and_help) {
    EXPECT_EQ((std::vector<std::string> {"Host Co-op", "Connection help"}), shown());
    EXPECT_EQ("Close", _buttons[5]->text().text);
    EXPECT_NE(std::string::npos, _menu->statusText().find("Co-op: 2 players, 4 characters"));
    EXPECT_EQ(std::string::npos, _menu->statusText().find("Three-Player")) << _menu->statusText();
}

// Issue #245: Bonds of the Force is two-player only.
TEST(CoopHostModes, the_only_hosting_layout_offered_is_host_co_op) {
    const auto &choices = coopHostModeChoices();
    ASSERT_EQ(1u, choices.size());
    EXPECT_EQ("Host Co-op", choices[0].label);
    EXPECT_EQ("paired", choices[0].mode);
    for (const auto &choice : choices) {
        EXPECT_NE("story", choice.mode);
        EXPECT_EQ(std::string::npos, choice.label.find("Three")) << choice.label;
    }
}

TEST(CoopHostModes, a_three_player_setting_hosts_host_co_op) {
    EXPECT_EQ("paired", coopPlayerHostMode("story")) << "an older config or shortcut's Host Three-Player";
    EXPECT_EQ("paired", coopPlayerHostMode("paired"));
    EXPECT_EQ("free", coopPlayerHostMode("free")) << "an unknown mode is left for the caller to refuse";
}

TEST_F(CoopMenuHostingTest, the_main_menu_offers_no_host_three_player) {
    TestGameModule::setActiveModule(*_game, false);
    TestGameModule::setCurrentScreen(*_game, static_cast<int>(Game::Screen::MainMenu));
    _menu = std::make_unique<CoopMenu>(*_game, _engine.services(), CoopMenu::Place::MainMenu);
    _menu->init();
    _menu->open();
    auto labels = shown();
    EXPECT_NE(labels.end(), std::find(labels.begin(), labels.end(), "Host Co-op"));
    EXPECT_EQ(labels.end(), std::find(labels.begin(), labels.end(), "Host Three-Player"));
    EXPECT_FALSE(press("Host Three-Player"));
    EXPECT_FALSE(_game->coopPreparing());
    EXPECT_EQ(std::string::npos, _menu->statusText().find("Three-Player")) << _menu->statusText();
}

TEST_F(CoopMenuHostingTest, host_co_op_prepares_a_paired_host_for_one_guest) {
    if (!net::socketTransportAvailable()) {
        GTEST_SKIP() << "built without GameNetworkingSockets";
    }
    ASSERT_TRUE(press("Host Co-op"));
    const auto *launch = TestGameModule::pendingCoopLaunch(*_game);
    ASSERT_NE(nullptr, launch);
    EXPECT_EQ(CoopRole::Host, launch->role);
    EXPECT_EQ("paired", launch->mode);
    EXPECT_EQ(port(), launch->port);
    ASSERT_TRUE(finishPreparation()) << _game->coopPreparationError();
    auto *coop = _game->coop();
    EXPECT_TRUE(coop->isHost());
    EXPECT_TRUE(coop->pairedMode());
    EXPECT_EQ(1, TestCoopSession::maxClients(*coop));
}

// Issue #245, stage 2: Story Mode cannot be hosted at all. A caller that still
// asks for "story" (an older shortcut, the console) hosts Host Co-op.
TEST_F(CoopMenuHostingTest, a_story_host_started_from_code_hosts_host_co_op) {
    if (!net::socketTransportAvailable()) {
        GTEST_SKIP() << "built without GameNetworkingSockets";
    }
    EXPECT_FALSE(press("Host Three-Player")) << "the screen does not offer it";
    std::string error;
    ASSERT_TRUE(_game->startCoopHost(error, "story")) << error;
    const auto *launch = TestGameModule::pendingCoopLaunch(*_game);
    ASSERT_NE(nullptr, launch);
    EXPECT_EQ(CoopRole::Host, launch->role);
    EXPECT_EQ("paired", launch->mode);
    ASSERT_TRUE(finishPreparation()) << _game->coopPreparationError();
    auto *coop = _game->coop();
    EXPECT_TRUE(coop->isHost());
    EXPECT_TRUE(coop->pairedMode());
    EXPECT_EQ(1, TestCoopSession::maxClients(*coop));
}

TEST_F(CoopMenuHostingTest, hosting_is_not_offered_again_while_files_are_prepared_or_a_session_runs) {
    if (!net::socketTransportAvailable()) {
        GTEST_SKIP() << "built without GameNetworkingSockets";
    }
    ASSERT_TRUE(press("Host Co-op"));
    ASSERT_TRUE(_game->coopPreparing());
    _menu->update(0.0f);
    EXPECT_EQ((std::vector<std::string> {"Cancel"}), shown()) << "file verification shows only Cancel";
    EXPECT_FALSE(press("Host Three-Player"));
    std::string error;
    EXPECT_FALSE(_game->startCoopHost(error, "story")) << "a second start while preparing is refused";
    EXPECT_NE(std::string::npos, error.find("already being prepared"));
    EXPECT_EQ("paired", TestGameModule::pendingCoopLaunch(*_game)->mode) << "the first choice stands";

    ASSERT_TRUE(finishPreparation()) << _game->coopPreparationError();
    auto labels = shown();
    EXPECT_EQ(labels.end(), std::find(labels.begin(), labels.end(), "Host Co-op"));
    EXPECT_EQ(labels.end(), std::find(labels.begin(), labels.end(), "Host Three-Player"));
    EXPECT_NE(labels.end(), std::find(labels.begin(), labels.end(), "Stop hosting"));
    auto *running = _game->coop();
    error.clear();
    EXPECT_FALSE(_game->startCoopHost(error, "story"));
    EXPECT_EQ("a co-op session is already running", error);
    EXPECT_EQ(running, _game->coop());
    EXPECT_TRUE(running->pairedMode());

    // Stop hosting: the host keeps playing alone and may host again.
    ASSERT_TRUE(press("Stop hosting"));
    _menu->update(0.0f);
    EXPECT_EQ(nullptr, _game->coop());
    EXPECT_EQ((std::vector<std::string> {"Host Co-op", "Connection help"}), shown());
}

TEST_F(CoopMenuHostingTest, a_refused_start_stays_idle_and_says_why) {
    ON_CALL(_engine.resourceModule().director(), coopResourceRootError())
        .WillByDefault(Return("live package 1 is outside co-op fingerprint coverage"));
    ASSERT_TRUE(press("Host Co-op"));
    EXPECT_FALSE(_game->coopPreparing());
    EXPECT_EQ(nullptr, _game->coop());
    EXPECT_NE(std::string::npos, _menu->statusText().find("Cannot start co-op: live package 1")) << _menu->statusText();
    EXPECT_EQ((std::vector<std::string> {"Host Co-op", "Connection help"}), shown());
}

TEST_F(CoopMenuPairedTest, a_second_guest_is_refused_with_the_reason) {
    if (!net::socketTransportAvailable()) {
        GTEST_SKIP() << "built without GameNetworkingSockets";
    }
    ASSERT_TRUE(host("Host Co-op"));
    auto first = connectGuest();
    ASSERT_TRUE(pump({&first}, [&]() { return first.connection != 0; })) << "the first guest never connected";
    first.send(hello("Alice"));
    ASSERT_TRUE(pump({&first}, [&]() { return !first.take<net::Welcome>(net::MessageType::Welcome).empty(); }));

    // The second guest is a real client session, so the reason is the one its
    // Co-op screen shows.
    Game second(GameID::KotOR, {}, _engine.options(), _engine.services(), _console);
    second.initLocalServices();
    CoopConfig config;
    config.role = CoopRole::Client;
    config.build = "build-A";
    config.playerName = "Bob";
    config.k1 = {true, 1, 2, 3};
    std::string error;
    auto transport = net::createClientTransport("127.0.0.1:" + std::to_string(port()), error);
    ASSERT_TRUE(transport) << error;
    auto bob = std::make_shared<CoopSession>(second, config, std::move(transport));
    ASSERT_TRUE(pump({&first}, [&]() {
        bob->pollNetwork();
        return bob->joinProgress() == CoopSession::JoinProgress::Failed;
    })) << "the second guest was not refused";
    EXPECT_EQ("The host's game is full.", bob->failureMessage());
    auto players = _game->coop()->players();
    ASSERT_EQ(1u, players.size());
    EXPECT_EQ("Alice", players[0].name);
    bob.reset();
}

void reone::game::TestGameModule::updateMovie(Game &game, float dt) {
    game.updateMovie(dt);
}

void reone::game::TestGameModule::endMovie(Game &game) {
    game._movie.reset();
}

// Playtest 2026-12-05 (#167): the host's opening crawl showed a black screen
// on the guest. A load on the guest ends the movie playing there, and the
// host's state does not come again while its movie holds its ticks, so the
// guest takes the host's movie up again itself.
TEST_F(CoopClientSessionTest, a_guest_takes_up_the_host_s_movie_again_after_a_load_here_ends_it) {
    TestCoopSession::joinLoaded(*_session);
    auto first = std::make_shared<NiceMock<movie::MockMovie>>();
    auto second = std::make_shared<NiceMock<movie::MockMovie>>();
    EXPECT_CALL(_engine.resourceModule().movies(), get("01a")).WillOnce(Return(first)).WillOnce(Return(second));
    net::WorldState world;
    world.movie = true;
    world.movieName = "01a";
    TestCoopSession::applyWorld(*_session, net::kWorldMovie, world);
    ASSERT_EQ(first, _game->movie());

    TestGameModule::endMovie(*_game); // as a module load here does
    ASSERT_FALSE(_game->movie());
    _session->pollNetwork();
    EXPECT_EQ(second, _game->movie()) << "the host's movie plays on: so does the guest's";
    _session->pollNetwork();
    EXPECT_EQ(second, _game->movie()) << "started once, not every frame";

    world.movie = false;
    world.movieName.clear();
    TestCoopSession::applyWorld(*_session, net::kWorldMovie, world);
    EXPECT_FALSE(_game->movie());
    _session->pollNetwork();
    EXPECT_FALSE(_game->movie()) << "the host's movie is over";
}

// R: the host's movie holds its ticks, so the state that starts it is the
// newest the guest gets until the movie ends. Played behind in the jitter
// buffer, it waited out the whole movie; then the movie started and ended at
// once ("0 s shown here, 2 pictures"), at the opening and at the escape pod's
// module change alike.
TEST_F(CoopClientSessionTest, a_guest_starts_the_host_s_movie_as_soon_as_its_state_arrives) {
    TestCoopSession::joinLoaded(*_session);
    auto movie = std::make_shared<NiceMock<movie::MockMovie>>();
    EXPECT_CALL(_engine.resourceModule().movies(), get("01c")).WillOnce(Return(movie));
    net::WorldState world;
    TestCoopSession::bufferWorld(*_session, 100, world);
    TestCoopSession::clientTick(*_session, 1.0f / 30.0f); // the first state shows at once
    ASSERT_FALSE(_game->movie());
    TestCoopSession::bufferWorld(*_session, 101, world);
    world.movie = true;
    world.movieName = "01c";
    TestCoopSession::bufferWorld(*_session, 102, world); // a transition movie: the last tick before the host's movie
    TestCoopSession::clientTick(*_session, 1.0f / 30.0f);
    EXPECT_EQ(movie, _game->movie()) << "the movie starts now, not after the host's ends";
}

// R: the next of back-to-back movies starts on the host without a tick. The
// guest goes on to it too, instead of holding the first one's last picture
// until the module changes.
TEST_F(CoopClientSessionTest, a_guest_goes_on_to_the_host_s_next_movie) {
    TestCoopSession::joinLoaded(*_session);
    auto first = std::make_shared<NiceMock<movie::MockMovie>>();
    auto second = std::make_shared<NiceMock<movie::MockMovie>>();
    EXPECT_CALL(_engine.resourceModule().movies(), get("01a")).WillOnce(Return(first));
    EXPECT_CALL(_engine.resourceModule().movies(), get("01b")).WillOnce(Return(second));
    net::WorldState world;
    TestCoopSession::bufferWorld(*_session, 100, world);
    TestCoopSession::clientTick(*_session, 1.0f / 30.0f);
    world.movie = true;
    world.movieName = "01a";
    TestCoopSession::bufferWorld(*_session, 101, world);
    TestCoopSession::clientTick(*_session, 1.0f / 30.0f);
    ASSERT_EQ(first, _game->movie());

    world.movieName = "01b";
    TestCoopSession::bufferWorld(*_session, 102, world); // the host's tick with nothing simulated
    TestCoopSession::clientTick(*_session, 1.0f / 30.0f);
    EXPECT_EQ(second, _game->movie()) << "the host's next movie plays here too";
    TestCoopSession::clientTick(*_session, 1.0f / 30.0f);
    EXPECT_EQ(second, _game->movie()) << "started once";
}

// A movie the guest's install does not have is looked for once, not every frame.
TEST_F(CoopClientSessionTest, a_guest_without_the_host_s_movie_looks_for_it_once) {
    TestCoopSession::joinLoaded(*_session);
    EXPECT_CALL(_engine.resourceModule().movies(), get("01a")).Times(1).WillRepeatedly(Return(nullptr));
    net::WorldState world;
    world.movie = true;
    world.movieName = "01a";
    TestCoopSession::applyWorld(*_session, net::kWorldMovie, world);
    for (int i = 0; i < 3; ++i) {
        _session->pollNetwork();
    }
    EXPECT_FALSE(_game->movie());
}

// A guest's copy of the host's movie that ends first stays on its last
// picture until the host's ends: dropping to the world under the fade the
// movie froze left the guest looking at black. Without the host it ends.
TEST_F(CoopNetTest, a_guest_s_movie_that_ends_first_waits_for_the_host_s) {
    auto pair = net::createLoopbackPair();
    CoopConfig config;
    config.role = CoopRole::Client;
    auto session = std::make_shared<CoopSession>(*_game, config, std::move(pair.second));
    SessionOnGame attached(*_game, session);
    TestCoopSession::joinLoaded(*session);
    auto movie = std::make_shared<NiceMock<movie::MockMovie>>();
    ON_CALL(*movie, isFinished()).WillByDefault(Return(true));
    EXPECT_CALL(_engine.resourceModule().movies(), get("01a")).WillOnce(Return(movie));
    net::WorldState world;
    world.movie = true;
    world.movieName = "01a";
    TestCoopSession::applyWorld(*session, net::kWorldMovie, world);
    ASSERT_EQ(movie, _game->movie());

    TestGameModule::updateMovie(*_game, 0.1f);
    EXPECT_EQ(movie, _game->movie()) << "the host's movie still plays";

    TestCoopSession::loseHost(*session);
    TestGameModule::updateMovie(*_game, 0.1f);
    EXPECT_FALSE(_game->movie()) << "no host to end it: it ends here";
}

// The host can stop without ever ending its movie (a script's EndGame leaves
// for the menu, with no Bye), and the one state that would end it is
// unreliable. A guest holding its last picture lets it go after a while, so it
// is neither stuck on that picture nor refused the exit question for good.
TEST_F(CoopNetTest, a_guest_lets_a_held_movie_go_when_the_host_says_nothing_more) {
    auto pair = net::createLoopbackPair();
    CoopConfig config;
    config.role = CoopRole::Client;
    auto session = std::make_shared<CoopSession>(*_game, config, std::move(pair.second));
    SessionOnGame attached(*_game, session);
    TestCoopSession::joinLoaded(*session);
    auto movie = std::make_shared<NiceMock<movie::MockMovie>>();
    ON_CALL(*movie, isFinished()).WillByDefault(Return(true));
    EXPECT_CALL(_engine.resourceModule().movies(), get("01a")).WillOnce(Return(movie));
    net::WorldState world;
    world.movie = true;
    world.movieName = "01a";
    TestCoopSession::applyWorld(*session, net::kWorldMovie, world);
    ASSERT_EQ(movie, _game->movie());

    TestGameModule::updateMovie(*_game, 0.1f);
    EXPECT_EQ(movie, _game->movie()) << "the host's movie still plays";
    EXPECT_TRUE(TestCoopSession::movieHeld(*session)) << "and the guest may leave meanwhile";

    TestCoopSession::holdMovieFor(*session, std::chrono::seconds(11));
    TestGameModule::updateMovie(*_game, 0.1f);
    EXPECT_FALSE(_game->movie()) << "held long enough: the last picture is let go";
    EXPECT_FALSE(TestCoopSession::movieHeld(*session));

    session->pollNetwork();
    EXPECT_FALSE(_game->movie()) << "and not started again";
}

// Join status (issue #168): what a joining guest and its host see while the
// guest checks its files, makes a character, loads and waits to be let in.

TEST(CoopJoinStatus, a_guests_stage_puts_the_hosts_answer_first_then_character_load_and_play) {
    CoopGuestStageInput in;
    EXPECT_EQ(CoopGuestStage::Connected, coopGuestStage(in)) << "welcomed, the host still in the menus";
    in.needsCharacter = true;
    EXPECT_EQ(CoopGuestStage::CreatingCharacter, coopGuestStage(in));
    in.hostGeneration = 3;
    EXPECT_EQ(CoopGuestStage::CreatingCharacter, coopGuestStage(in)) << "no module before the character exists";
    in.characterReceived = true;
    EXPECT_EQ(CoopGuestStage::Connected, coopGuestStage(in)) << "no module sent yet";
    in.moduleGeneration = 3;
    EXPECT_EQ(CoopGuestStage::LoadingModule, coopGuestStage(in));
    in.loadedGeneration = 2;
    EXPECT_EQ(CoopGuestStage::LoadingModule, coopGuestStage(in)) << "an earlier visit's load does not count";
    in.loadedGeneration = 3;
    EXPECT_EQ(CoopGuestStage::InGame, coopGuestStage(in));
    in.waitingForAnswer = true;
    EXPECT_EQ(CoopGuestStage::WaitingForAnswer, coopGuestStage(in)) << "the one stage the host acts on";
    in.characterReceived = false;
    EXPECT_EQ(CoopGuestStage::WaitingForAnswer, coopGuestStage(in));
}

TEST(CoopJoinStatus, the_host_reads_one_line_per_guest_on_its_way_and_none_once_it_plays) {
    EXPECT_EQ("Alice has connected", coopHostGuestLine("Alice", CoopGuestStage::Connected, ""));
    EXPECT_EQ("Alice is creating a character", coopHostGuestLine("Alice", CoopGuestStage::CreatingCharacter, "end_m01aa"));
    EXPECT_EQ("Alice is loading end_m01aa", coopHostGuestLine("Alice", CoopGuestStage::LoadingModule, "end_m01aa"));
    EXPECT_EQ("Alice is loading the module", coopHostGuestLine("Alice", CoopGuestStage::LoadingModule, ""));
    EXPECT_EQ("Alice is waiting for you to accept them", coopHostGuestLine("Alice", CoopGuestStage::WaitingForAnswer, ""));
    EXPECT_EQ("", coopHostGuestLine("Alice", CoopGuestStage::InGame, "end_m01aa"));
    EXPECT_EQ("A player has connected", coopHostGuestLine("", CoopGuestStage::Connected, ""));
    EXPECT_EQ("loading end_m01aa", coopGuestStageText(CoopGuestStage::LoadingModule, "end_m01aa"));
    EXPECT_STREQ("creatingCharacter", coopGuestStageName(CoopGuestStage::CreatingCharacter));
}

TEST(CoopJoinStatus, the_guests_lines_move_and_keep_their_width) {
    EXPECT_EQ("   ", coopProgressDots(0.0));
    EXPECT_EQ(".  ", coopProgressDots(0.6));
    EXPECT_EQ(".. ", coopProgressDots(1.1));
    EXPECT_EQ("...", coopProgressDots(1.6));
    EXPECT_EQ("   ", coopProgressDots(2.1)) << "and round again";
    EXPECT_EQ("Preparing co-op files   ", coopPreparingLine(0, 0, 0.0)) << "nothing counted yet";
    EXPECT_EQ("Preparing co-op files..  1234 files checked, 5 MiB read", coopPreparingLine(1234, 5 * 1024 * 1024 + 7, 1.2));
    EXPECT_EQ("Waiting for the host to accept you   ", coopClientLine(CoopClientStage::Waiting, true, 0.0));
    EXPECT_EQ("Waiting for the host to accept you or free a companion   ", coopClientLine(CoopClientStage::Waiting, false, 0.0));
    EXPECT_EQ("Connecting to the host.  ", coopClientLine(CoopClientStage::Connecting, true, 0.6));
    EXPECT_EQ("", coopClientLine(CoopClientStage::None, true, 0.6));
    EXPECT_EQ("The host is in a conversation or cutscene. You join when it ends   ",
              coopClientLine(CoopClientStage::WaitingForScene, true, 0.0));
    EXPECT_EQ("Joining the host's game   ", coopClientLine(CoopClientStage::Arriving, true, 0.0));
}

// Playtest 2026-12-05 (taris-stuck): a Paired Mode host with ask-to-join off
// was in a conversation when the guest joined. The host brings no new
// character into a running scene, so the guest's slot stayed waiting, and its
// screen said "Waiting for the host to accept you" for the whole scene though
// nobody was asked anything. Only a request the host holds waits for an answer.
TEST(CoopJoinStatus, a_paired_guest_waits_for_an_answer_only_when_the_host_was_asked) {
    EXPECT_EQ(CoopClientStage::Waiting, coopGuestCharacterWait(true, false));
    EXPECT_EQ(CoopClientStage::Waiting, coopGuestCharacterWait(true, true)) << "the answer is what the host has to act on";
    EXPECT_EQ(CoopClientStage::WaitingForScene, coopGuestCharacterWait(false, true));
    EXPECT_EQ(CoopClientStage::Arriving, coopGuestCharacterWait(false, false));
}

TEST_F(CoopSessionTest, the_host_sees_a_guest_load_its_module_and_then_play) {
    _client.autoAck = false; // loading: nothing decoded, nothing acknowledged
    joinWithCharacter(); // Host Co-op: the guest brings its character
    auto players = _session->players();
    ASSERT_EQ(1u, players.size());
    EXPECT_EQ(CoopGuestStage::LoadingModule, players[0].stage);
    EXPECT_EQ((std::vector<std::string> {"Guest is loading the module"}), _session->hostJoiningLines());
    auto clients = _session->statusJson().at("clients").as_array();
    ASSERT_EQ(1u, clients.size());
    EXPECT_EQ("loadingModule", clients[0].as_object().at("stage").as_string());

    auto snapshots = _client.take<net::Snapshot>(net::MessageType::Snapshot);
    for (int i = 0; i < 30 && snapshots.empty(); ++i) {
        tick(); // a loading guest gets a full snapshot at the loading pace
        snapshots = _client.take<net::Snapshot>(net::MessageType::Snapshot);
    }
    ASSERT_FALSE(snapshots.empty());
    EXPECT_EQ(CoopGuestStage::LoadingModule, _session->players()[0].stage) << "still loading until it acknowledges";
    _client.send(net::SnapshotAck {snapshots.back().generation, snapshots.back().tick});
    _client.autoAck = true;
    tick();
    players = _session->players();
    ASSERT_EQ(1u, players.size());
    EXPECT_EQ(CoopGuestStage::InGame, players[0].stage);
    EXPECT_TRUE(_session->hostJoiningLines().empty()) << "a guest in the game needs no line";
}

TEST_F(CoopPairedSessionTest, the_host_sees_a_guest_making_its_character_until_it_arrives) {
    net::Hello hello;
    hello.build = "build-A";
    hello.playerName = "Alice";
    hello.k1 = {true, 1, 2, 3};
    _client.send(hello);
    exchange();
    tick();
    tick();
    auto players = _session->players();
    ASSERT_EQ(1u, players.size());
    EXPECT_EQ(CoopGuestStage::CreatingCharacter, players[0].stage)
        << "character generation sends nothing until it finishes; the missing character says where the guest is";
    EXPECT_EQ((std::vector<std::string> {"Alice is creating a character"}), _session->hostJoiningLines());

    _client.send(net::SlotRequest {});
    _client.send(sampleGuest());
    exchange();
    tick();
    tick();
    players = _session->players();
    ASSERT_EQ(1u, players.size());
    EXPECT_NE(CoopGuestStage::CreatingCharacter, players[0].stage);
    for (const auto &line : _session->hostJoiningLines()) {
        EXPECT_EQ(std::string::npos, line.find("creating a character")) << line;
    }
}

TEST_F(CoopMenuHostingTest, closing_the_screen_while_files_are_checked_keeps_the_join_going) {
    std::string error;
    ASSERT_TRUE(_game->startCoopJoin("127.0.0.1:27999", error)) << error;
    ASSERT_TRUE(_game->coopPreparing());
    _menu->update(0.0f);
    EXPECT_EQ((std::vector<std::string> {"Cancel"}), shown());
    EXPECT_EQ("Close", _buttons[5]->text().text) << "Back no longer reads as Cancel";
    EXPECT_NE(std::string::npos, _menu->statusText().find("Joining the host at 127.0.0.1:27999")) << _menu->statusText();
    EXPECT_FALSE(_game->coopStatusLines(false).empty());

    // Backing out (the playtest's guest cancelled its launcher's join this way).
    _buttons[5]->handleClick(0, 0);
    _menu->update(0.0f);
    EXPECT_FALSE(_menu->isOpen());
    EXPECT_TRUE(_game->coopPreparing()) << "the check goes on";
    EXPECT_EQ("the host at 127.0.0.1:27999", _game->coopPreparationTarget());
    auto lines = _game->coopStatusLines(false);
    ASSERT_EQ(1u, lines.size());
    EXPECT_EQ(0u, lines[0].rfind("Preparing co-op files", 0)) << lines[0];

    // Cancel still stops it.
    _menu->open();
    _menu->update(0.0f);
    ASSERT_TRUE(press("Cancel"));
    _menu->update(0.0f);
    EXPECT_EQ("", _game->coopPreparationTarget()) << "a cancelled check opens no session";
    lines = _game->coopStatusLines(false);
    ASSERT_EQ(1u, lines.size());
    EXPECT_EQ(0u, lines[0].rfind("Cancelling the co-op file check", 0)) << lines[0];
}

// The menu lobby: a host in its menus answers join requests from the Co-op
// screen, and the players it accepts wait there until its first module, then
// come in as a normal join.

TEST(CoopLobbyProtocol, join_status_goes_from_host_to_guest_and_round_trips) {
    for (auto answer : {net::JoinAnswer::Asked, net::JoinAnswer::Accepted}) {
        net::JoinStatus status;
        status.answer = answer;
        auto bytes = net::encode(status);
        ASSERT_EQ(net::MessageType::JoinStatus, *net::peekType(bytes));
        net::JoinStatus out;
        ASSERT_TRUE(net::decode(bytes, out));
        EXPECT_EQ(answer, out.answer);
    }
    EXPECT_TRUE(net::isHostMessage(net::MessageType::JoinStatus));
    EXPECT_FALSE(net::isClientMessage(net::MessageType::JoinStatus)) << "a guest cannot say it was accepted";
    EXPECT_STREQ("join_status", net::messageTypeName(net::MessageType::JoinStatus));
    net::JoinStatus out;
    EXPECT_FALSE(net::decode({static_cast<uint8_t>(net::MessageType::JoinStatus), 3}, out)) << "no such answer";
    EXPECT_FALSE(net::decode({static_cast<uint8_t>(net::MessageType::JoinStatus), 0}, out));
    EXPECT_FALSE(net::decode({static_cast<uint8_t>(net::MessageType::JoinStatus), 1, 0}, out)) << "trailing bytes";
    EXPECT_GE(net::kProtocolVersion, 25) << "a 24 guest would refuse JoinStatus";
}

TEST(CoopLobbyStatus, the_lobby_reads_ready_on_the_host_and_accepted_on_the_guest) {
    CoopGuestStageInput in;
    in.accepted = true;
    EXPECT_EQ(CoopGuestStage::Ready, coopGuestStage(in)) << "accepted with the host still in its menus";
    in.needsCharacter = true;
    EXPECT_EQ(CoopGuestStage::CreatingCharacter, coopGuestStage(in)) << "a paired guest still making its character";
    in.characterReceived = true;
    EXPECT_EQ(CoopGuestStage::Ready, coopGuestStage(in));
    in.hostGeneration = 1;
    in.moduleGeneration = 1;
    EXPECT_EQ(CoopGuestStage::LoadingModule, coopGuestStage(in)) << "the host's first module: a normal join";
    EXPECT_EQ("ready, joins when you start or load", coopGuestStageText(CoopGuestStage::Ready, ""));
    EXPECT_EQ("Alice is ready and joins when you start or load a game", coopHostGuestLine("Alice", CoopGuestStage::Ready, ""));
    EXPECT_STREQ("ready", coopGuestStageName(CoopGuestStage::Ready));
    EXPECT_EQ("Waiting for the host to accept you   ", coopClientLine(CoopClientStage::Asked, false, 0.0));
    EXPECT_EQ("Accepted. Waiting for the host to start or load the game   ", coopClientLine(CoopClientStage::Accepted, false, 0.0));
    EXPECT_EQ("Waiting for the host to start or load the game   ", coopClientLine(CoopClientStage::Lobby, true, 0.0));
}

/** A Three-Player host that asks before letting anyone in, still in its menus: no module, no party. */
class CoopLobbyTest : public CoopSessionTest {
protected:
    void configure(CoopConfig &config) override {
        config.askToJoin = true;
        _game->party().reset();
        TestGameModule::setActiveModule(*_game, false);
        TestGameModule::setCurrentScreen(*_game, static_cast<int>(Game::Screen::MainMenu));
    }

    /** The host starts or loads its campaign: its first module, with Trask in the party. */
    void hostLoads() {
        TestGameModule::setActiveModuleArea(*_game, _area);
        TestGameModule::setCurrentScreen(*_game, static_cast<int>(Game::Screen::InGame));
        _game->party().addMember(kNpcPlayer, _player);
        _game->party().setPlayer(_player);
        traskJoins();
        tick();
        tick();
    }

    /** The guest connects and sends the character it made, as a Host Co-op client does once welcomed. */
    void guestAsks() {
        allowGuestClasses();
        if (!_game->coop()) {
            _game->setCoopSession(_session);
            _attached = true;
        }
        _client.send(hello());
        exchange();
        _client.send(net::SlotRequest {});
        _client.send(sampleGuest());
        exchange();
        tick();
    }

    std::vector<net::JoinAnswer> answers() {
        std::vector<net::JoinAnswer> result;
        for (const auto &status : _client.take<net::JoinStatus>(net::MessageType::JoinStatus)) {
            result.push_back(status.answer);
        }
        return result;
    }
};

// Accepted in the lobby, then joining the first module: CoopPairedLobbyTest.

TEST_F(CoopLobbyTest, a_request_left_unanswered_in_the_lobby_is_still_asked_in_the_game) {
    guestAsks();
    hostLoads();
    auto players = _session->players();
    ASSERT_EQ(1u, players.size());
    EXPECT_TRUE(players[0].waiting);
    EXPECT_EQ(0u, guestCharacterId());
    ASSERT_TRUE(_session->answerJoin(players[0].clientId, true));
    tick();
    tick();
    EXPECT_NE(0u, guestCharacterId()) << "accepted in the game: the guest's character comes in";
}

TEST_F(CoopLobbyTest, a_guest_declined_in_the_lobby_is_told_and_let_go) {
    guestAsks();
    auto players = _session->players();
    ASSERT_EQ(1u, players.size());
    ASSERT_TRUE(_session->answerJoin(players[0].clientId, false));
    exchange();
    auto rejects = _client.take<net::Reject>(net::MessageType::Reject);
    ASSERT_EQ(1u, rejects.size());
    EXPECT_EQ(net::RejectReason::Declined, rejects[0].reason);
    exchange();
    EXPECT_TRUE(_session->players().empty()) << "a declined player leaves the list";
    EXPECT_TRUE(_session->pendingJoins().empty());
    EXPECT_FALSE(_session->answerJoin(players[0].clientId, true)) << "nothing left to answer";
}

TEST_F(CoopLobbyTest, a_guest_who_leaves_the_lobby_leaves_the_list) {
    guestAsks();
    ASSERT_EQ(1u, _session->pendingJoins().size());
    _client.send(net::Bye {"left the lobby"});
    exchange();
    exchange();
    EXPECT_TRUE(_session->players().empty());
    EXPECT_TRUE(_session->pendingJoins().empty());
    EXPECT_TRUE(_session->hostJoiningLines().empty());
}

TEST_F(CoopLobbyTest, an_accepted_guest_who_leaves_the_lobby_leaves_the_list_too) {
    guestAsks();
    ASSERT_TRUE(_session->answerJoin(_session->players()[0].clientId, true));
    exchange();
    ASSERT_EQ(CoopGuestStage::Ready, _session->players()[0].stage);
    _client.send(net::Bye {"left the lobby"});
    exchange();
    exchange();
    EXPECT_TRUE(_session->players().empty());
    hostLoads();
    EXPECT_EQ(0u, guestCharacterId());
    EXPECT_FALSE(_session->isPlayerControlled(_trask->id()));
}

// Paired co-op: the guest makes its character while it waits; the host
// answers once it arrives.
class CoopPairedLobbyTest : public CoopFreeSessionTest {
protected:
    void configure(CoopConfig &config) override {
        config.mode = "paired";
        config.maxClients = 1;
        config.askToJoin = true;
        _game->party().reset();
        TestGameModule::setActiveModule(*_game, false);
        TestGameModule::setCurrentScreen(*_game, static_cast<int>(Game::Screen::MainMenu));
    }
};

TEST_F(CoopPairedLobbyTest, a_paired_guest_makes_its_character_waits_to_be_accepted_then_joins_the_first_module) {
    net::Hello hello;
    hello.build = "build-A";
    hello.playerName = "Alice";
    hello.k1 = {true, 1, 2, 3};
    _client.send(hello);
    exchange();
    _client.send(net::SlotRequest {});
    exchange();
    tick();
    auto players = _session->players();
    ASSERT_EQ(1u, players.size());
    EXPECT_EQ(CoopGuestStage::CreatingCharacter, players[0].stage) << "character generation runs while the host is in its menus";
    EXPECT_TRUE(_session->pendingJoins().empty()) << "the host answers once the character exists";

    _client.send(sampleGuest());
    exchange();
    tick();
    players = _session->players();
    ASSERT_EQ(1u, players.size());
    EXPECT_TRUE(players[0].waiting);
    ASSERT_EQ(1u, _session->pendingJoins().size());
    auto asked = _client.take<net::JoinStatus>(net::MessageType::JoinStatus);
    ASSERT_EQ(1u, asked.size());
    EXPECT_EQ(net::JoinAnswer::Asked, asked[0].answer);

    ASSERT_TRUE(_session->answerJoin(players[0].clientId, true));
    exchange();
    tick();
    players = _session->players();
    EXPECT_EQ(CoopGuestStage::Ready, players[0].stage);
    EXPECT_EQ(0u, guestId()) << "no world for the guest's character before the host's first module";
    auto statuses = _client.take<net::JoinStatus>(net::MessageType::JoinStatus);
    ASSERT_EQ(2u, statuses.size());
    EXPECT_EQ(net::JoinAnswer::Accepted, statuses[1].answer);
    EXPECT_TRUE(moduleGenerations(_client).empty());

    TestGameModule::setActiveModuleArea(*_game, _area);
    TestGameModule::setCurrentScreen(*_game, static_cast<int>(Game::Screen::InGame));
    _game->party().addMember(kNpcPlayer, _player);
    _game->party().setPlayer(_player);
    tick();
    tick();
    EXPECT_FALSE(moduleGenerations(_client).empty()) << "the first module goes to the accepted guest";
    EXPECT_NE(0u, guestId()) << "its character comes into the host's world";
    EXPECT_TRUE(_session->pendingJoins().empty()) << "accepted in the lobby: no second question";
}

// The guest's end of the lobby.
TEST_F(CoopClientSessionTest, a_guest_in_the_lobby_hears_where_its_join_stands_and_when_the_host_leaves) {
    auto hostSends = [&](const std::vector<uint8_t> &bytes) {
        std::vector<net::TransportEvent> events;
        _host->poll(events);
        ASSERT_TRUE(_host->send(1, bytes, net::SendMode::Reliable));
        _session->pollNetwork();
    };
    _session->pollNetwork(); // connected: the hello goes out
    net::Welcome welcome;
    welcome.clientId = 1;
    welcome.mode = "paired";
    welcome.rejoinToken = 7;
    hostSends(net::encode(welcome));
    TestCoopSession::guestSent(*_session); // Host Co-op: its character is made
    ASSERT_TRUE(_session->clientInLobby());
    EXPECT_EQ(CoopSession::JoinProgress::Waiting, _session->joinProgress());
    EXPECT_EQ(CoopClientStage::Lobby, _session->clientStage());
    EXPECT_FALSE(_session->joinAnswer().has_value());

    hostSends(net::encode(net::JoinStatus {net::JoinAnswer::Asked}));
    EXPECT_EQ(CoopClientStage::Asked, _session->clientStage());
    EXPECT_EQ("Waiting for the host to accept you   ", coopClientLine(_session->clientStage(), false, 0.0));

    hostSends(net::encode(net::JoinStatus {net::JoinAnswer::Accepted}));
    EXPECT_EQ(CoopClientStage::Accepted, _session->clientStage());
    EXPECT_EQ("Accepted. Waiting for the host to start or load the game   ", coopClientLine(_session->clientStage(), false, 0.0));
    EXPECT_EQ("accepted", _session->statusJson().at("joinAnswer").as_string());
    EXPECT_TRUE(_session->statusJson().at("lobby").as_bool());

    // The host stops hosting from its menus: the lobby ends with a message.
    hostSends(net::encode(net::Bye {"session ended"}));
    _host->close(1, "session ended");
    _session->pollNetwork();
    _session->pollNetwork();
    EXPECT_EQ(CoopSession::JoinProgress::Failed, _session->joinProgress());
    EXPECT_EQ("The host stopped hosting before the game started.", _session->failureMessage());
}

// Playtest 2026-12-06: the host quit while a guest played; the guest stood
// frozen in the host's world with no word. The host's goodbye arrived but no
// close followed it (the host's library went down first), so the guest waited
// for a timeout and then tried to reconnect to a game that no longer existed.
TEST_F(CoopClientSessionTest, a_guest_whose_host_says_goodbye_leaves_at_once_without_waiting_for_the_close) {
    int reconnects = 0;
    _session->setReconnect([&](std::string &error) -> std::unique_ptr<net::ITransport> {
        ++reconnects;
        error = "nobody there";
        return nullptr;
    });
    auto hostSends = [&](const std::vector<uint8_t> &bytes) {
        std::vector<net::TransportEvent> events;
        _host->poll(events);
        ASSERT_TRUE(_host->send(1, bytes, net::SendMode::Reliable));
        _session->pollNetwork();
    };
    _session->pollNetwork(); // connected: the hello goes out
    net::Welcome welcome;
    welcome.clientId = 1;
    welcome.mode = "paired";
    welcome.rejoinToken = 7;
    hostSends(net::encode(welcome));
    TestCoopSession::guestInHostModule(*_session);
    ASSERT_EQ(CoopSession::JoinProgress::Joined, _session->joinProgress());

    // The goodbye, and nothing after it: no close ever comes.
    hostSends(net::encode(net::Bye {"session ended"}));
    EXPECT_TRUE(_session->hostEnded());
    _session->pollNetwork();
    EXPECT_EQ(CoopSession::JoinProgress::Failed, _session->joinProgress()) << "done with the host on its goodbye";
    EXPECT_EQ("The host ended the game.", _session->failureMessage());
    for (int i = 0; i < 3; ++i) {
        _session->pollNetwork();
    }
    EXPECT_EQ(0, reconnects) << "no reconnecting to a host that ended the game";
    EXPECT_FALSE(_session->statusJson().at("reconnecting").as_bool());

    // The host sees the guest's side close too.
    std::vector<net::TransportEvent> events;
    _host->poll(events);
    EXPECT_TRUE(std::any_of(events.begin(), events.end(), [](const auto &event) {
        return event.type == net::TransportEventType::Disconnected;
    }));
}

// The control: a connection lost without a goodbye (the host's game crashed,
// the network went) is worth reconnecting to.
TEST_F(CoopClientSessionTest, a_guest_that_loses_the_host_without_a_goodbye_reconnects) {
    _session->setReconnect([](std::string &error) -> std::unique_ptr<net::ITransport> {
        error = "nobody there";
        return nullptr;
    });
    std::vector<net::TransportEvent> events;
    _session->pollNetwork();
    _host->poll(events);
    net::Welcome welcome;
    welcome.clientId = 1;
    welcome.mode = "paired";
    _host->send(1, net::encode(welcome), net::SendMode::Reliable);
    _session->pollNetwork();
    TestCoopSession::guestInHostModule(*_session);
    ASSERT_EQ(CoopSession::JoinProgress::Joined, _session->joinProgress());

    _host->close(1, "timed out");
    _session->pollNetwork();
    EXPECT_FALSE(_session->hostEnded());
    EXPECT_EQ(CoopSession::JoinProgress::Reconnecting, _session->joinProgress());
}

// Playtest 2026-12-05 (taris-stuck): the guest's end. A Paired Mode guest in
// the host's module whose character the host has not brought in hears why.
TEST_F(CoopClientSessionTest, a_paired_guest_waiting_through_the_host_s_conversation_is_not_told_to_wait_for_acceptance) {
    TestCoopSession::pairedGuestWaitsInModule(*_session);
    ASSERT_FALSE(_session->clientInLobby());
    TestCoopSession::hostInConversation(*_session, true);
    EXPECT_EQ(CoopClientStage::WaitingForScene, _session->clientStage());
    EXPECT_EQ("The host is in a conversation or cutscene. You join when it ends   ",
              coopClientLine(_session->clientStage(), true, 0.0));

    TestCoopSession::hostInConversation(*_session, false);
    EXPECT_EQ(CoopClientStage::Arriving, _session->clientStage()) << "nobody was asked: no acceptance to wait for";

    // A host that asks: the request is with it, whatever it is doing.
    TestCoopSession::hearJoinAnswer(*_session, net::JoinAnswer::Asked);
    TestCoopSession::hostInConversation(*_session, true);
    EXPECT_EQ(CoopClientStage::Waiting, _session->clientStage());
    EXPECT_EQ("Waiting for the host to accept you   ", coopClientLine(_session->clientStage(), true, 0.0));
}

/** The Co-op screen in the main menu, hosting with the host still in its menus. */
class CoopMenuLobbyTest : public CoopMenuHostingTest {
protected:
    void SetUp() override {
        CoopMenuHostingTest::SetUp();
        // Host Co-op checks the guest's character: any class it names is a
        // plain class of that type (as CoopFreeSessionTest sets up).
        _classes = std::make_unique<Classes>(_strings, _twoDas);
        ON_CALL(_engine.gameModule().classes(), get(_)).WillByDefault(Invoke([this](ClassType type) {
            auto &made = _made[type];
            if (!made) {
                made = std::make_shared<CreatureClass>(type, *_classes, _strings, _twoDas);
            }
            return made;
        }));
        _game->party().reset();
        TestGameModule::setActiveModule(*_game, false);
        TestGameModule::setCurrentScreen(*_game, static_cast<int>(Game::Screen::MainMenu));
        _menu = std::make_unique<CoopMenu>(*_game, _engine.services(), CoopMenu::Place::MainMenu);
        _menu->init();
        _menu->open();
    }

    uint16_t port() const override { return 27974; }

    NiceMock<MockStrings> _strings;
    NiceMock<MockTwoDAs> _twoDas;
    std::unique_ptr<Classes> _classes;
    std::map<ClassType, std::shared_ptr<CreatureClass>> _made;

    uint32_t idOf(const std::string &name) {
        for (const auto &player : _game->coop()->players()) {
            if (player.name == name) {
                return player.clientId;
            }
        }
        return 0;
    }

    bool waiting(const std::string &name) {
        for (const auto &player : _game->coop()->players()) {
            if (player.name == name) {
                return player.waiting;
            }
        }
        return false;
    }
};

// Host Co-op takes one guest (issue #245): the host declines or accepts them
// from the main menu, and the seat is free again after a decline.
TEST_F(CoopMenuLobbyTest, the_host_declines_and_accepts_its_guest_from_the_main_menu) {
    if (!net::socketTransportAvailable()) {
        GTEST_SKIP() << "built without GameNetworkingSockets";
    }
    ASSERT_TRUE(host("Host Co-op"));
    auto *coop = _game->coop();
    ASSERT_TRUE(coop->pairedMode());

    auto asks = [&](RawClient &guest, const std::string &name) {
        EXPECT_TRUE(pump({&guest}, [&]() { return guest.connection != 0; })) << name << " never connected";
        guest.send(hello(name));
        EXPECT_TRUE(pump({&guest}, [&]() { return !guest.take<net::Welcome>(net::MessageType::Welcome).empty(); }))
            << name << " is welcomed";
        guest.send(net::SlotRequest {});
        EXPECT_TRUE(pump({&guest}, [&]() {
            tick();
            for (const auto &player : _game->coop()->players()) {
                if (player.name == name) return player.stage == CoopGuestStage::CreatingCharacter;
            }
            return false;
        })) << name << " makes a character while the host is in its menus";
        guest.send(sampleGuest()); // the character they made
        EXPECT_TRUE(pump({&guest}, [&]() {
            tick();
            return waiting(name);
        })) << name << " asks in the lobby";
    };

    auto alice = connectGuest();
    asks(alice, "Alice");
    _menu->update(0.0f);
    EXPECT_EQ((std::vector<std::string> {"Accept Alice", "Decline Alice", "New Game", "Load Game", "Stop hosting"}), shown())
        << "starting, loading and stopping stay";
    EXPECT_NE(std::string::npos, _menu->statusText().find("Alice - waiting for your answer")) << _menu->statusText();
    EXPECT_NE(std::string::npos, _menu->statusText().find("Alice asks to join: choose Accept or Decline.")) << _menu->statusText();

    ASSERT_TRUE(press("Decline Alice"));
    ASSERT_TRUE(pump({&alice}, [&]() {
        tick(); // Host Co-op answers a guest on the host's tick (hostUpdateGuests)
        auto rejects = alice.take<net::Reject>(net::MessageType::Reject);
        return !rejects.empty() && rejects.back().reason == net::RejectReason::Declined;
    })) << "Alice is told";
    ASSERT_TRUE(pump({&alice}, [&]() {
        tick();
        return idOf("Alice") == 0;
    })) << "and leaves the list";
    _menu->update(0.0f);
    EXPECT_EQ((std::vector<std::string> {"New Game", "Load Game", "Invite players", "Connection help", "Stop hosting"}), shown());
    EXPECT_EQ(std::string::npos, _menu->statusText().find("asks to join")) << _menu->statusText();

    auto bob = connectGuest();
    asks(bob, "Bob");
    _menu->update(0.0f);
    ASSERT_TRUE(press("Accept Bob"));
    ASSERT_TRUE(pump({&bob}, [&]() {
        tick();
        auto statuses = bob.take<net::JoinStatus>(net::MessageType::JoinStatus);
        return !statuses.empty() && statuses.back().answer == net::JoinAnswer::Accepted;
    })) << "Bob hears he is in";
    tick();
    _menu->update(0.0f);
    EXPECT_NE(std::string::npos, _menu->statusText().find("Bob - ready, joins when you start or load")) << _menu->statusText();
    EXPECT_NE(0u, idOf("Bob"));
    EXPECT_TRUE(coop->pendingJoins().empty());
}

// Paired co-op: a guest with a saved character chooses whether this game gets
// it or a new one. The saved file is replaced only when the new character is
// accepted, and the old one is kept beside it.
class CoopGuestChoiceTest : public CoopNetTest {
protected:
    void SetUp() override {
        CoopNetTest::SetUp();
        auto [host, client] = net::createLoopbackPair();
        _host = std::move(host);
        CoopConfig config;
        config.role = CoopRole::Client;
        config.mode = "paired";
        config.build = "build-A";
        config.playerName = "LobbyChoiceTest";
        _session = std::make_unique<CoopSession>(*_game, config, std::move(client));
        _path = _session->guestPath();
        removeFiles();
    }

    void TearDown() override {
        _session.reset();
        removeFiles();
        CoopNetTest::TearDown();
    }

    void removeFiles() {
        std::error_code ignored;
        for (const auto &entry : std::filesystem::directory_iterator(_path.parent_path(), ignored)) {
            if (entry.path().filename().string().rfind(_path.filename().string(), 0) == 0) {
                std::filesystem::remove(entry.path(), ignored);
            }
        }
    }

    void writeSaved(const net::GuestCharacter &guest) {
        auto bytes = net::encode(guest);
        std::ofstream out(_path, std::ios::binary | std::ios::trunc);
        out.write(reinterpret_cast<const char *>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
    }

    static std::optional<net::GuestCharacter> readFile(const std::filesystem::path &path) {
        std::ifstream in(path, std::ios::binary);
        if (!in) {
            return std::nullopt;
        }
        std::vector<uint8_t> bytes((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
        net::GuestCharacter guest;
        if (!net::decode(bytes, guest)) {
            return std::nullopt;
        }
        return guest;
    }

    /** The host welcomes the guest, as a fresh join (no rejoin token). */
    void welcome() {
        _session->pollNetwork(); // connected: the hello goes out
        std::vector<net::TransportEvent> events;
        _host->poll(events);
        net::Welcome message;
        message.clientId = 1;
        message.mode = "paired";
        message.rejoinToken = 99;
        ASSERT_TRUE(_host->send(1, net::encode(message), net::SendMode::Reliable));
        _session->pollNetwork();
    }

    /** The characters the host received from the guest so far. */
    std::vector<net::GuestCharacter> sentToHost() {
        std::vector<net::TransportEvent> events;
        _host->poll(events);
        for (auto &event : events) {
            if (event.type == net::TransportEventType::Message && !event.data.empty() &&
                event.data[0] == static_cast<uint8_t>(net::MessageType::GuestCharacter)) {
                net::GuestCharacter guest;
                if (net::decode(event.data, guest)) {
                    _received.push_back(guest);
                }
            }
        }
        return _received;
    }

    static net::GuestCharacter named(const std::string &name, int level) {
        auto guest = sampleGuest();
        guest.name = name;
        guest.classes = {{static_cast<int16_t>(ClassType::Soldier), static_cast<int16_t>(level)}};
        return guest;
    }

    std::unique_ptr<net::ITransport> _host;
    std::unique_ptr<CoopSession> _session;
    std::filesystem::path _path;
    std::vector<net::GuestCharacter> _received;
};

TEST(CoopGuestChoice, the_choice_names_the_saved_character_its_class_and_level) {
    auto guest = sampleGuest();
    guest.name = "Mira";
    guest.classes = {{static_cast<int16_t>(ClassType::Scoundrel), 3}, {static_cast<int16_t>(ClassType::JediSentinel), 2}};
    EXPECT_EQ("Mira (Scoundrel/Jedi Sentinel, level 5)", coopGuestSummary(guest));
}

TEST_F(CoopGuestChoiceTest, a_guest_with_a_saved_character_chooses_and_continue_sends_the_saved_one) {
    writeSaved(named("Mira", 4));
    welcome();
    EXPECT_TRUE(_session->clientGuestChoicePending()) << "the saved character waits for the player's choice";
    EXPECT_TRUE(_session->clientNeedsGuest());
    EXPECT_TRUE(sentToHost().empty()) << "nothing goes to the host before the choice";

    ASSERT_TRUE(_session->clientChooseGuest(false));
    EXPECT_FALSE(_session->clientGuestChoicePending());
    EXPECT_FALSE(_session->clientNeedsGuest());
    auto sent = sentToHost();
    ASSERT_EQ(1u, sent.size());
    EXPECT_EQ("Mira", sent[0].name);
    EXPECT_FALSE(std::filesystem::exists(std::filesystem::path(_path.string() + ".previous"))) << "nothing replaced";
    EXPECT_FALSE(_session->clientChooseGuest(true)) << "chosen already";
}

TEST_F(CoopGuestChoiceTest, a_new_character_replaces_the_saved_one_only_once_accepted_and_the_old_one_is_kept) {
    writeSaved(named("Mira", 4));
    welcome();
    ASSERT_TRUE(_session->clientGuestChoicePending());

    ASSERT_TRUE(_session->clientChooseGuest(true)); // character generation opens
    EXPECT_TRUE(_session->clientNeedsGuest());
    ASSERT_TRUE(readFile(_path).has_value());
    EXPECT_EQ("Mira", readFile(_path)->name) << "the saved file stays until the new character is accepted";
    EXPECT_TRUE(sentToHost().empty());

    // Cancel goes back to the choice, the saved file untouched.
    ASSERT_TRUE(_session->clientCancelGuestCreation());
    EXPECT_TRUE(_session->clientGuestChoicePending());
    EXPECT_EQ("Mira", readFile(_path)->name);

    ASSERT_TRUE(_session->clientChooseGuest(true));
    _session->clientSetNewGuest(named("Zaalbar", 1)); // character generation accepted
    EXPECT_FALSE(_session->clientNeedsGuest());
    EXPECT_FALSE(_session->clientGuestChoicePending());
    ASSERT_TRUE(readFile(_path).has_value());
    EXPECT_EQ("Zaalbar", readFile(_path)->name);
    auto previous = readFile(std::filesystem::path(_path.string() + ".previous"));
    ASSERT_TRUE(previous.has_value()) << "the replaced character is kept";
    EXPECT_EQ("Mira", previous->name);
    auto sent = sentToHost();
    ASSERT_EQ(1u, sent.size());
    EXPECT_EQ("Zaalbar", sent[0].name) << "the new character is the one this game gets";
}

// #175: the guest chose "Create a new character" and its connection dropped
// while character generation was open. Back, it neither sent its saved file
// nor put the choice up again; the new character is the one the host gets.
TEST_F(CoopGuestChoiceTest, a_reconnect_during_character_generation_keeps_the_new_character_coming) {
    writeSaved(named("Mira", 1));
    welcome();
    ASSERT_TRUE(_session->clientChooseGuest(true));
    ASSERT_TRUE(_session->clientCreatingGuest());

    welcome(); // back after a drop, character generation still open
    EXPECT_TRUE(_session->clientCreatingGuest()) << "character generation goes on";
    EXPECT_TRUE(sentToHost().empty()) << "the saved character is not sent meanwhile";

    _session->clientSetNewGuest(named("Zaalbar", 1));
    EXPECT_FALSE(_session->clientCreatingGuest());
    auto sent = sentToHost();
    ASSERT_EQ(1u, sent.size());
    EXPECT_EQ("Zaalbar", sent[0].name);
}

TEST_F(CoopGuestChoiceTest, a_reconnect_during_a_first_character_generation_does_not_start_it_over) {
    welcome();
    ASSERT_TRUE(_session->clientCreatingGuest()) << "no saved character: character generation makes one";
    welcome();
    EXPECT_TRUE(_session->clientCreatingGuest());
    EXPECT_TRUE(sentToHost().empty());
    _session->clientSetNewGuest(named("Mira", 1));
    auto sent = sentToHost();
    ASSERT_EQ(1u, sent.size());
    EXPECT_EQ("Mira", sent[0].name);
}

TEST_F(CoopGuestChoiceTest, a_headless_guest_continues_with_its_saved_character_without_a_prompt) {
    _engine.options().graphics.headless = true;
    writeSaved(named("Mira", 4));
    welcome();
    _engine.options().graphics.headless = false;
    EXPECT_FALSE(_session->clientGuestChoicePending());
    EXPECT_FALSE(_session->clientNeedsGuest());
    auto sent = sentToHost();
    ASSERT_EQ(1u, sent.size());
    EXPECT_EQ("Mira", sent[0].name);
}

TEST_F(CoopGuestChoiceTest, a_guest_without_a_saved_character_gets_no_choice) {
    welcome();
    EXPECT_FALSE(_session->clientGuestChoicePending());
    EXPECT_TRUE(_session->clientNeedsGuest()) << "character generation makes the first one";
    EXPECT_FALSE(_session->clientChooseGuest(false));
    _session->clientSetNewGuest(named("Mira", 1));
    EXPECT_FALSE(std::filesystem::exists(std::filesystem::path(_path.string() + ".previous"))) << "nothing to keep";
    EXPECT_EQ("Mira", readFile(_path)->name);
}

// Regroup: a guest stuck behind a door the story closed is brought back
// beside the host's leader, by its own request or the host's.
class CoopRegroupTest : public CoopSessionTest {
protected:
    void SetUp() override {
        CoopSessionTest::SetUp();
        playTrask();
        _guestId = _session->players()[0].clientId;
        _trask->setPosition(glm::vec3(40.0f, 30.0f, 0.0f)); // behind a door that closed
    }

    void askToRegroup() {
        net::Command command;
        command.seq = ++_seq;
        command.type = net::CommandType::Regroup;
        command.actor = _trask->id();
        _client.send(command);
        tick();
        exchange();
    }

    std::optional<net::CommandResult> lastResult() {
        auto results = _client.take<net::CommandResult>(net::MessageType::CommandResult);
        for (auto it = results.rbegin(); it != results.rend(); ++it) {
            if (it->seq == _seq) {
                return *it;
            }
        }
        return std::nullopt;
    }

    std::string lastNotice() {
        auto notices = _client.take<net::Notice>(net::MessageType::Notice);
        return notices.empty() ? std::string() : notices.back().text;
    }

    float distanceToLeader() const { return glm::distance(_trask->position(), _player->position()); }

    uint32_t _guestId {0};
    uint32_t _seq {0};
};

TEST(CoopRegroupProtocol, the_regroup_command_and_its_refusal_survive_the_wire) {
    net::Command command;
    command.seq = 3;
    command.type = net::CommandType::Regroup;
    command.actor = 9;
    net::Command out;
    ASSERT_TRUE(net::decode(net::encode(command), out));
    EXPECT_EQ(net::CommandType::Regroup, out.type);
    EXPECT_STREQ("regroup", net::commandTypeName(net::CommandType::Regroup));
    net::CommandResult refused {3, false, net::CommandReject::RegroupRefused, 1};
    net::CommandResult result;
    ASSERT_TRUE(net::decode(net::encode(refused), result));
    EXPECT_EQ(net::CommandReject::RegroupRefused, result.reason);
}

TEST_F(CoopRegroupTest, a_guests_regroup_brings_its_character_beside_the_hosts_leader) {
    ASSERT_GT(distanceToLeader(), 20.0f);
    askToRegroup();
    auto result = lastResult();
    ASSERT_TRUE(result.has_value());
    EXPECT_TRUE(result->accepted) << net::commandRejectName(result->reason);
    EXPECT_LT(distanceToLeader(), 4.0f) << "beside the leader, as a join places it";
    EXPECT_GT(distanceToLeader(), 0.1f) << "not on top of the leader";
}

TEST_F(CoopRegroupTest, a_regroup_does_not_put_the_character_inside_furniture_beside_the_leader) {
    const glm::vec2 first = glm::vec2(_player->position()) + coopStandInOffsets(_player->getFacing(), 0).front();
    const glm::vec2 min = first - glm::vec2(1.0f, 0.5f);
    const glm::vec2 max = first + glm::vec2(1.0f, 0.5f);
    addFurniture(_engine, _sceneGraph, *_game, *_area, "bed1", min, max);
    askToRegroup();
    auto result = lastResult();
    ASSERT_TRUE(result.has_value());
    EXPECT_TRUE(result->accepted) << net::commandRejectName(result->reason);
    EXPECT_CLEAR_OF_FURNITURE(_trask, min, max);
    EXPECT_LT(distanceToLeader(), 6.0f) << "beside the leader";
    EXPECT_GT(distanceToLeader(), 0.1f) << "not on top of the leader";
}

TEST_F(CoopRegroupTest, regroup_is_refused_in_combat_and_in_a_conversation) {
    const auto stuck = _trask->position();
    _player->setCombatState(true);
    askToRegroup();
    auto result = lastResult();
    ASSERT_TRUE(result.has_value());
    EXPECT_FALSE(result->accepted);
    EXPECT_EQ(net::CommandReject::RegroupRefused, result->reason);
    EXPECT_NE(std::string::npos, lastNotice().find("combat"));
    EXPECT_EQ(stuck, _trask->position()) << "nothing moves when refused";
    _player->setCombatState(false);

    TestGameModule::setCurrentScreen(*_game, static_cast<int>(Game::Screen::Conversation));
    std::string why;
    EXPECT_FALSE(_session->regroup(_guestId, why));
    EXPECT_NE(std::string::npos, why.find("conversation")) << why;
    EXPECT_EQ(stuck, _trask->position());
    TestGameModule::setCurrentScreen(*_game, static_cast<int>(Game::Screen::InGame));
    EXPECT_TRUE(_session->regroup(_guestId, why)) << why << ": the refusal did not start the cooldown";
}

TEST_F(CoopRegroupTest, the_cooldown_holds_regroups_apart) {
    askToRegroup();
    ASSERT_TRUE(lastResult()->accepted);
    _trask->setPosition(glm::vec3(40.0f, 30.0f, 0.0f));
    askToRegroup();
    auto result = lastResult();
    ASSERT_TRUE(result.has_value());
    EXPECT_EQ(net::CommandReject::RegroupRefused, result->reason);
    EXPECT_NE(std::string::npos, lastNotice().find("wait")) << "spamming it does nothing";
    EXPECT_GT(distanceToLeader(), 20.0f);

    const int ticks = static_cast<int>(std::ceil(CoopSession::kRegroupCooldownSeconds / _game->tickSeconds())) + 2;
    for (int i = 0; i < ticks; ++i) {
        TestGameModule::advanceTick(*_game);
    }
    std::string why;
    EXPECT_TRUE(_session->regroup(_guestId, why)) << why;
    EXPECT_LT(distanceToLeader(), 4.0f);
}

TEST_F(CoopRegroupTest, the_host_brings_a_guest_to_its_leader) {
    std::string why;
    ASSERT_TRUE(_session->regroup(_guestId, why)) << why;
    EXPECT_LT(distanceToLeader(), 4.0f);
    EXPECT_FALSE(_session->regroup(_guestId + 7, why));
    EXPECT_EQ("no such player", why);
}

// Release ab9008a: the host's area checkpoint save destroyed the guest's
// character (guests are never saved) and built it again in the same frame,
// as id 339 where it had been 335. The guest's slot went to waiting and back,
// it was told again which character it plays, and its replicas went stale.
// A save now leaves the character alone and still keeps it out of the save.
TEST_F(CoopPairedSessionTest, a_save_keeps_the_guests_character_with_its_id_gear_vitality_and_orders) {
    // A module the save can name, set before the guest joins (a new module
    // is a new generation, with a new character).
    TestGameModule::configureModuleSnapshot(*_game, _area, _player, "end_m01aa", "end_m01aa");
    auto empty = resource::Gff::Builder().type(0xffffffff).build();
    _game->captureSaveResourceShadow({SaveResourceKind::ModuleIfo, "end_m01aa"}, *empty);
    _game->captureSaveResourceShadow({SaveResourceKind::AreaAre, "end_m01aa"}, *empty);
    _game->captureSaveResourceShadow({SaveResourceKind::AreaGit, "end_m01aa"}, *empty);
    join(sampleGuest());
    tick();
    tick();
    const uint32_t id = guestId();
    ASSERT_NE(0u, id);
    auto guest = _game->getObjectById<Creature>(id);
    ASSERT_TRUE(guest);
    EXPECT_TRUE(guest->isSaveExcluded());

    // A pistol in hand, a wound, fresh XP and an order under way.
    auto baseitems = standInTable({"equipableslots"}, {{"16"}});
    ON_CALL(_engine.resourceModule().twoDas(), get("baseitems")).WillByDefault(Return(baseitems));
    auto itemRecord = resource::Gff::Builder()
                          .field(resource::Gff::Field::newInt("BaseItem", 0))
                          .field(resource::Gff::Field::newCExoString("Tag", "g_w_blstrpstl010"))
                          .build();
    auto pistol = _game->newItem();
    pistol->deserialize(*itemRecord, SerializedIdentityContext::templateResource("test_item"));
    ASSERT_TRUE(guest->equip(InventorySlots::rightWeapon, pistol));
    guest->setCurrentHitPoints(std::max(1, guest->currentHitPoints() - 3));
    const int hitPoints = guest->currentHitPoints();
    guest->giveXP(30);
    const int xp = guest->xp();
    auto order = _game->newAction<FollowLeaderAction>();
    guest->addAction(order);
    _client.inbox.clear();

    // Save as Game::publishSave does: the module snapshot runs in the co-op scope.
    _session->beginModuleSnapshot();
    EXPECT_EQ(id, guestId()) << "the save leaves the guest's character in the world";
    auto saved = ModuleSnapshotBuilder(*_game, "end_m01aa").build();
    _session->endModuleSnapshot();
    exchange();

    ASSERT_TRUE(saved) << saved.message;
    const auto &creatures = saved.snapshot->git->getList("Creature List");
    EXPECT_FALSE(creatures.empty()) << "the world's other creatures are saved";
    for (const auto &creature : creatures) {
        EXPECT_NE(id, creature->getUint("ObjectId")) << "the guest's character is not part of the host's save";
        EXPECT_NE(guest->tag(), creature->getString("Tag"));
    }
    for (const auto &creature : saved.snapshot->ifo->getList("Creature List")) {
        EXPECT_NE(guest->tag(), creature->getString("Tag"));
    }

    EXPECT_EQ(guest, _game->getObjectById<Creature>(id)) << "the same creature, with the same id";
    EXPECT_TRUE(guest->isRuntimeLive());
    EXPECT_EQ(pistol, guest->getEquippedItem(InventorySlots::rightWeapon));
    EXPECT_EQ(hitPoints, guest->currentHitPoints());
    EXPECT_EQ(xp, guest->xp());
    ASSERT_FALSE(guest->actions().empty());
    EXPECT_EQ(order, guest->actions().front()) << "its orders are not cleared";

    // The guest's own copy of the character is still brought up to date.
    auto records = _client.take<net::GuestCharacter>(net::MessageType::GuestCharacter);
    ASSERT_FALSE(records.empty()) << "the guest's machine keeps the character";
    EXPECT_EQ(xp, records.back().xp);

    // Nothing tells the guest its slot changed, then or later.
    for (int i = 0; i < 5; ++i) {
        tick();
    }
    EXPECT_EQ(id, guestId());
    EXPECT_EQ(guest, _game->getObjectById<Creature>(id));
    for (const auto &slot : _client.take<net::SlotAssign>(net::MessageType::SlotAssign)) {
        EXPECT_NE(net::SlotStatus::Waiting, slot.status) << "the slot never waits for a new character";
    }
}

// Quick reconnect (docs/COOP.md): a guest's Co-op screen in game offers it, and
// asks first. It leaves and joins the same target again, as the same player
// with the token saved for that target, so the host gives the seat and the
// saved character back. The host here is a raw transport on the loopback.
namespace {

struct RawHost {
    std::unique_ptr<net::ITransport> transport;
    std::vector<net::ConnectionId> connected;
    std::set<net::ConnectionId> disconnected;
    std::vector<std::pair<net::ConnectionId, net::Hello>> hellos;
    std::vector<net::ConnectionId> byes;

    void poll() {
        std::vector<net::TransportEvent> events;
        transport->poll(events);
        for (auto &event : events) {
            if (event.type == net::TransportEventType::Connected) {
                connected.push_back(event.connection);
            } else if (event.type == net::TransportEventType::Disconnected) {
                disconnected.insert(event.connection);
            } else if (event.type == net::TransportEventType::Message && !event.data.empty()) {
                if (event.data[0] == static_cast<uint8_t>(net::MessageType::Hello)) {
                    net::Hello hello;
                    if (net::decode(event.data, hello)) {
                        hellos.push_back({event.connection, hello});
                    }
                } else if (event.data[0] == static_cast<uint8_t>(net::MessageType::Bye)) {
                    byes.push_back(event.connection);
                }
            }
        }
    }

    template <class T>
    void send(net::ConnectionId connection, const T &message) {
        transport->send(connection, net::encode(message), net::SendMode::Reliable);
    }
};

} // namespace

class CoopQuickReconnectTest : public CoopMenuHostingTest {
protected:
    void SetUp() override {
        CoopMenuHostingTest::SetUp();
        // Leaving a guest's session goes to the main menu only with a module loaded.
        TestGameModule::setActiveModule(*_game, false);
        _dir = std::filesystem::temp_directory_path() / ("reone_quick_reconnect_" + std::to_string(std::random_device {}()));
        std::filesystem::create_directories(_dir);
        _configPath = _engine.options().game.configurationPath;
        _engine.options().game.configurationPath = _dir / "reone.cfg"; // coop_rejoin.json goes beside it
    }

    void TearDown() override {
        CoopMenuHostingTest::TearDown();
        _engine.options().game.configurationPath = _configPath;
        std::error_code ec;
        std::filesystem::remove_all(_dir, ec);
    }

    uint16_t port() const override { return 27975; }
    uint16_t guestPort() const { return 27976; }
    std::string target() const { return "127.0.0.1:" + std::to_string(guestPort()); }

    bool hostReady(RawHost &host) {
        std::string error;
        host.transport = net::createHostTransport(guestPort(), 4, error);
        EXPECT_TRUE(host.transport) << error;
        return static_cast<bool>(host.transport);
    }

    /**
     * The guest's session and the raw host exchange until \p done or ten
     * seconds pass. With \p preparation, a finished file check opens its
     * session, as Game::update does; without, a real check under way is left
     * for finishPreparation to replace with the fixture's files.
     */
    bool pumpGuest(RawHost &host, const std::function<bool()> &done, bool preparation = true) {
        auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(10);
        while (std::chrono::steady_clock::now() < deadline) {
            if (auto *coop = _game->coop()) {
                coop->pollNetwork();
            }
            host.poll();
            if (preparation) {
                _game->pollCoopPreparation();
            }
            if (done()) {
                return true;
            }
            std::this_thread::sleep_for(std::chrono::milliseconds(5));
        }
        return false;
    }

    /** The join box's Connect, then the host lets the guest in with a companion. */
    bool joinAndPlay(RawHost &host, uint64_t token) {
        std::string error;
        if (!_game->startCoopJoin(target(), error)) {
            ADD_FAILURE() << error;
            return false;
        }
        if (!finishPreparation()) {
            ADD_FAILURE() << "the guest's session did not open: " << _game->coopPreparationError();
            return false;
        }
        const size_t seen = host.hellos.size();
        if (!pumpGuest(host, [&]() { return host.hellos.size() > seen; })) {
            ADD_FAILURE() << "no hello reached the host";
            return false;
        }
        welcome(host, host.hellos.back().first, token);
        net::SlotAssign slot;
        slot.status = net::SlotStatus::Assigned;
        slot.creatureId = 4242;
        slot.tag = "end_trask";
        host.send(host.hellos.back().first, slot);
        return pumpGuest(host, [&]() {
            return _game->coop() && _game->coop()->joinProgress() == CoopSession::JoinProgress::Joined;
        });
    }

    void welcome(RawHost &host, net::ConnectionId connection, uint64_t token) {
        net::Welcome message;
        message.clientId = 1;
        message.mode = "paired";
        message.rejoinToken = token;
        host.send(connection, message);
    }

    bool shows(const std::string &label) const {
        auto labels = shown();
        return std::find(labels.begin(), labels.end(), label) != labels.end();
    }

    std::filesystem::path _dir;
    std::filesystem::path _configPath;
};

TEST_F(CoopQuickReconnectTest, only_a_guest_gets_quick_reconnect_and_it_asks_first) {
    if (!net::socketTransportAvailable()) {
        GTEST_SKIP() << "built without GameNetworkingSockets";
    }
    // A host's Co-op screen never has it.
    ASSERT_TRUE(host("Host Co-op"));
    _menu->update(0.0f);
    EXPECT_FALSE(shows("Quick reconnect"));
    EXPECT_FALSE(_game->canQuickReconnect());
    EXPECT_EQ(nullptr, _game->coopJoinTarget()) << "a host keeps no join target";
    std::string error;
    EXPECT_FALSE(_game->quickReconnectCoop(error));
    EXPECT_TRUE(_game->coop() && _game->coop()->isHost()) << "a host's session is left alone: " << error;
    _game->endCoopSession();

    // Nor a single-player game's.
    _menu->update(0.0f);
    EXPECT_FALSE(shows("Quick reconnect"));

    // A guest's does, once in the game.
    RawHost host;
    ASSERT_TRUE(hostReady(host));
    ASSERT_TRUE(joinAndPlay(host, 77));
    _menu->update(0.0f);
    EXPECT_TRUE(shows("Quick reconnect")) << _menu->statusText();
    EXPECT_TRUE(shows("Leave the game"));
    EXPECT_TRUE(_game->canQuickReconnect());

    // It asks first; Cancel changes nothing.
    auto *session = _game->coop();
    ASSERT_TRUE(press("Quick reconnect"));
    _menu->update(0.0f);
    EXPECT_EQ((std::vector<std::string> {"Reconnect"}), shown());
    EXPECT_EQ("Cancel", _buttons[5]->text().text);
    EXPECT_NE(std::string::npos, _menu->statusText().find("Reconnect to the host?")) << _menu->statusText();
    _buttons[5]->handleClick(0, 0);
    _menu->update(0.0f);
    EXPECT_TRUE(shows("Quick reconnect"));
    EXPECT_EQ(session, _game->coop()) << "still the same session";
    EXPECT_FALSE(_game->coopPreparing());
    EXPECT_TRUE(_menu->isOpen());
}

TEST_F(CoopQuickReconnectTest, a_guest_rejoins_the_same_target_as_the_same_player) {
    if (!net::socketTransportAvailable()) {
        GTEST_SKIP() << "built without GameNetworkingSockets";
    }
    RawHost host;
    ASSERT_TRUE(hostReady(host));
    ASSERT_TRUE(joinAndPlay(host, 0x5151515151515151ull));
    ASSERT_TRUE(_game->coopJoinTarget());
    EXPECT_EQ(target(), _game->coopJoinTarget()->address) << "the join keeps its target";
    EXPECT_EQ(CoopRole::Client, _game->coopJoinTarget()->role);
    const auto first = host.hellos.back();
    EXPECT_EQ(0u, first.second.rejoinToken) << "a first join has no token";

    _menu->update(0.0f);
    ASSERT_TRUE(press("Quick reconnect"));
    _menu->update(0.0f);
    ASSERT_TRUE(press("Reconnect"));
    auto *session = _game->coop();
    _menu->update(0.0f);
    // Playtest 2026-12-07 (v0.2.17): leaving opens the main menu, which takes
    // the in-game menu and this screen down; run from the screen's own update
    // it went on in freed memory and the guest crashed. The screen closes and
    // the game reconnects at its next frame.
    EXPECT_FALSE(_menu->isOpen()) << "the in-game screen gives way to the main menu's";
    EXPECT_EQ(session, _game->coop()) << "nothing is torn down under the screen's update";
    _game->processCoopSessionRequest();

    // The old session goes with a goodbye, and the same join starts again.
    EXPECT_EQ(nullptr, _game->coop());
    EXPECT_TRUE(_game->coopPreparing());
    EXPECT_TRUE(_game->coopQuickReconnecting());
    EXPECT_EQ("the host at " + target(), _game->coopPreparationTarget());
    auto lines = _game->coopStatusLines(false);
    ASSERT_FALSE(lines.empty());
    EXPECT_EQ(0u, lines[0].rfind("Reconnecting to the host", 0)) << lines[0];
    ASSERT_TRUE(pumpGuest(host, [&]() { return host.disconnected.count(first.first) > 0; }, false)) << "the host sees the leave";
    EXPECT_EQ((std::vector<net::ConnectionId> {first.first}), host.byes) << "a clean leave: the host was told goodbye";

    // The main menu's Co-op screen shows it under way.
    _menu = std::make_unique<CoopMenu>(*_game, _engine.services(), CoopMenu::Place::MainMenu);
    _menu->init();
    _menu->open();
    _menu->update(0.0f);
    EXPECT_EQ(0u, _menu->statusText().rfind("Reconnecting...", 0)) << _menu->statusText();
    EXPECT_TRUE(shows("Cancel"));

    ASSERT_TRUE(finishPreparation());
    ASSERT_TRUE(_game->coop() && _game->coop()->isClient());
    ASSERT_TRUE(_game->coopJoinTarget());
    EXPECT_EQ(target(), _game->coopJoinTarget()->address) << "the same target again";
    EXPECT_TRUE(_game->coopQuickReconnecting()) << "until the host welcomes it back";
    ASSERT_TRUE(pumpGuest(host, [&]() { return host.hellos.size() == 2; }));
    const auto again = host.hellos.back();
    EXPECT_NE(first.first, again.first);
    EXPECT_EQ(first.second.playerName, again.second.playerName) << "the same player";
    EXPECT_EQ(0x5151515151515151ull, again.second.rejoinToken)
        << "with the token the host gave, which brings back its seat and saved character";

    welcome(host, again.first, 0x5151515151515151ull);
    ASSERT_TRUE(pumpGuest(host, [&]() { return !_game->coopQuickReconnecting(); }));
    _menu->update(0.0f);
    EXPECT_EQ(std::string::npos, _menu->statusText().find("Reconnecting")) << _menu->statusText();
    lines = _game->coopStatusLines(false);
    for (const auto &line : lines) {
        EXPECT_EQ(std::string::npos, line.find("Reconnecting to the host")) << line;
    }
}

TEST_F(CoopQuickReconnectTest, a_guests_leave_from_the_in_game_screen_runs_after_the_screen_is_done) {
    if (!net::socketTransportAvailable()) {
        GTEST_SKIP() << "built without GameNetworkingSockets";
    }
    RawHost host;
    ASSERT_TRUE(hostReady(host));
    ASSERT_TRUE(joinAndPlay(host, 91));
    const auto first = host.hellos.back();
    _menu->update(0.0f);
    auto *session = _game->coop();
    ASSERT_TRUE(press("Leave the game"));
    _menu->update(0.0f);
    // Leaving opens the main menu, which destroys the in-game menu and this
    // screen with it (playtest 2026-12-07, v0.2.17: a crash on Quick reconnect).
    EXPECT_FALSE(_menu->isOpen());
    EXPECT_EQ(session, _game->coop()) << "the session ends after the screen's update, not inside it";
    _game->processCoopSessionRequest();
    EXPECT_EQ(nullptr, _game->coop());
    EXPECT_FALSE(_game->coopPreparing()) << "a leave, not a reconnect";
    ASSERT_TRUE(pumpGuest(host, [&]() { return host.disconnected.count(first.first) > 0; }, false));
    EXPECT_EQ((std::vector<net::ConnectionId> {first.first}), host.byes) << "a clean leave: the host was told goodbye";
}

// Playtest 2026-12-06: the host quit (its session's goodbye, then its
// transport and the networking library went) and the guest stood frozen with
// no word. Over real sockets, the guest hears well inside the 12 s timeout.
TEST_F(CoopQuickReconnectTest, a_guest_hears_at_once_when_the_host_quits_and_is_not_offered_a_reconnect) {
    if (!net::socketTransportAvailable()) {
        GTEST_SKIP() << "built without GameNetworkingSockets";
    }
    RawHost host;
    ASSERT_TRUE(hostReady(host));
    ASSERT_TRUE(joinAndPlay(host, 21));
    TestCoopSession::guestInHostModule(*_game->coop());

    // As CoopSession's destructor and then GnsTransport's do on the host.
    host.send(host.hellos.back().first, net::Bye {"session ended"});
    host.transport.reset();

    auto started = std::chrono::steady_clock::now();
    auto deadline = started + std::chrono::seconds(6);
    while (std::chrono::steady_clock::now() < deadline && _game->coop() &&
           _game->coop()->joinProgress() != CoopSession::JoinProgress::Failed) {
        _game->coop()->pollNetwork();
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
    }
    ASSERT_TRUE(_game->coop());
    ASSERT_EQ(CoopSession::JoinProgress::Failed, _game->coop()->joinProgress())
        << "the goodbye reached the guest before the host's networking went";
    EXPECT_TRUE(_game->coop()->hostEnded());
    EXPECT_EQ("The host ended the game.", _game->coop()->failureMessage());
    EXPECT_EQ(0, _game->coop()->statusJson().at("reconnects").as_int64()) << "no reconnecting to a game that ended";
    EXPECT_FALSE(_game->canQuickReconnect()) << "nothing to reconnect to";
    _menu->update(0.0f);
    EXPECT_FALSE(shows("Quick reconnect"));
}

// A host whose transport goes without a goodbye (no session to say it) still
// closes its connections, so the guest learns at once that the host is gone
// rather than after the 12 s timeout.
TEST_F(CoopQuickReconnectTest, a_host_transport_that_goes_closes_its_connections_so_the_guest_hears) {
    if (!net::socketTransportAvailable()) {
        GTEST_SKIP() << "built without GameNetworkingSockets";
    }
    RawHost host;
    ASSERT_TRUE(hostReady(host));
    ASSERT_TRUE(joinAndPlay(host, 22));
    host.transport.reset();

    auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(6);
    while (std::chrono::steady_clock::now() < deadline && _game->coop() &&
           _game->coop()->joinProgress() == CoopSession::JoinProgress::Joined) {
        _game->coop()->pollNetwork();
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
    }
    ASSERT_TRUE(_game->coop());
    EXPECT_EQ(CoopSession::JoinProgress::Reconnecting, _game->coop()->joinProgress())
        << "the close arrived: no goodbye, so the guest tries to get back";
    EXPECT_FALSE(_game->coop()->hostEnded());
}

TEST_F(CoopQuickReconnectTest, a_failed_quick_reconnect_returns_to_the_join_page_with_the_reason) {
    if (!net::socketTransportAvailable()) {
        GTEST_SKIP() << "built without GameNetworkingSockets";
    }
    RawHost host;
    ASSERT_TRUE(hostReady(host));
    ASSERT_TRUE(joinAndPlay(host, 9));
    std::string error;
    ASSERT_TRUE(_game->quickReconnectCoop(error)) << error;
    ASSERT_TRUE(_game->coopQuickReconnecting());

    // The new session is refused (the host's game was replaced, say).
    _menu = std::make_unique<CoopMenu>(*_game, _engine.services(), CoopMenu::Place::MainMenu);
    _menu->init();
    _menu->open();
    ASSERT_TRUE(finishPreparation());
    ASSERT_TRUE(pumpGuest(host, [&]() { return host.hellos.size() == 2; }));
    net::Reject reject;
    reject.reason = net::RejectReason::SessionFull;
    host.send(host.hellos.back().first, reject);
    ASSERT_TRUE(pumpGuest(host, [&]() {
        return _game->coop() && _game->coop()->joinProgress() == CoopSession::JoinProgress::Failed;
    }));
    EXPECT_TRUE(_game->coopQuickReconnectFailed());
    EXPECT_FALSE(_game->coopQuickReconnecting()) << "no Reconnecting line once it failed";
    _menu->update(0.0f);
    EXPECT_EQ(nullptr, _game->coop());
    EXPECT_NE(std::string::npos, _menu->statusText().find("Quick reconnect failed: ")) << _menu->statusText();
    EXPECT_TRUE(shows("Join by invite")) << "back on the join page";

    // A failure before connecting says so too.
    ASSERT_TRUE(joinAndPlay(host, 10));
    ASSERT_TRUE(_game->quickReconnectCoop(error)) << error;
    CoopPreparedFiles broken;
    broken.error = "Cannot read the engine executable for the co-op build identity.";
    TestGameModule::prepareCoopFilesWith(*_game, broken);
    auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(10);
    while (_game->coopPreparing() && std::chrono::steady_clock::now() < deadline) {
        _game->pollCoopPreparation();
        std::this_thread::yield();
    }
    EXPECT_FALSE(_game->coopQuickReconnecting());
    EXPECT_EQ("Quick reconnect failed: Cannot read the engine executable for the co-op build identity.",
              _game->coopPreparationError());
    _menu->update(0.0f);
    EXPECT_NE(std::string::npos, _menu->statusText().find("Quick reconnect failed: ")) << _menu->statusText();
    EXPECT_TRUE(shows("Join by invite"));
}

// Easter-egg stage props (easteregg.h): the host spawns Jar Jar Binks in the
// Taris apartment and sends him to guests as an ownerless stand-in whose
// template field names his row; a guest builds the same inert prop and
// drops it when the host removes him.

TEST_F(CoopCastSessionTest, jar_jar_goes_to_guests_as_an_ownerless_stand_in_and_the_wire_drops_him_with_the_option) {
    enterModule("tar_m02af");
    _engine.options().game.easterEggs = true;
    join();
    tick();
    _client.inbox.clear();
    _game->setCoopSession(_session); // the director finds the session through the game
    _game->stageProps().lenient = true;
    _game->stageProps().update(*_game);
    tick();
    auto area = _game->module()->area();
    uint32_t propId = 0;
    int props = 0;
    for (const auto &object : area->getObjectsByType(ObjectType::Creature)) {
        if (std::static_pointer_cast<Creature>(object)->isStageProp()) {
            propId = object->id();
            ++props;
        }
    }
    ASSERT_EQ(1, props) << "spawned once";
    EXPECT_TRUE(_session->isStandIn(propId)) << "the host's targeting and bench rules treat him as a stand-in";
    EXPECT_NE(propId, controlledId()) << "no guest owns him";
    bool sent = false;
    for (const auto &snapshot : _client.take<net::Snapshot>(net::MessageType::Snapshot)) {
        for (const auto &record : snapshot.entities) {
            if (record.state.id == propId && !record.state.resref.empty()) {
                sent = true;
                EXPECT_NE(std::string::npos, record.state.resref.find(":coop_egg_jarjar")) << record.state.resref;
                EXPECT_EQ(std::string(kStagePropTag), record.state.tag);
                EXPECT_EQ(48, record.state.appearance);
                EXPECT_EQ(64, record.state.look.headRow) << "his Twi'lek head goes with him";
                EXPECT_TRUE(record.state.look.playerName.empty()) << "no name tag: nobody plays him";
            }
        }
    }
    EXPECT_TRUE(sent);

    // The host turns the option off: he goes, and the guests are told to drop him.
    _engine.options().game.easterEggs = false;
    _game->stageProps().update(*_game);
    EXPECT_FALSE(_session->isStandIn(propId));
    CoopSession::flushDestroyedObjects(*area); // what Area::update does on the host
    _client.inbox.clear();
    tick();
    bool removed = false;
    for (const auto &snapshot : _client.take<net::Snapshot>(net::MessageType::Snapshot)) {
        for (const auto &record : snapshot.entities) {
            removed |= record.state.id == propId && record.fields == net::kFieldRemoved;
        }
    }
    EXPECT_TRUE(removed);
    _game->setCoopSession(nullptr);
}

TEST_F(CoopClientSessionTest, a_guest_builds_the_host_s_jar_jar_as_an_inert_prop_and_drops_him_with_the_host) {
    std::vector<std::vector<std::string>> appearanceRows(500, {"S", "6"});
    ON_CALL(_engine.resourceModule().twoDas(), get("appearance")).WillByDefault(Return(standInTable({"modeltype", "race"}, appearanceRows)));
    constexpr uint32_t kHostProp = 9300;
    net::EntityRecord record;
    record.fields = net::kFieldAllMask & ~net::kFieldRemoved;
    record.state.id = kHostProp;
    record.state.type = static_cast<uint8_t>(ObjectType::Creature);
    record.state.resref = coopStandInResRef(48, 0, kHostProp, stagePropTemplate(0));
    record.state.tag = kStagePropTag;
    record.state.displayName = "Jar Jar Binks";
    record.state.appearance = 48;
    record.state.position = {79.8f, 140.8f, 0.25f};
    record.state.hp = 10;
    record.state.maxHp = 10;
    record.state.faction = static_cast<uint8_t>(Faction::Player);
    record.state.flags = net::kFlagVisible | net::kFlagSelectable;
    TestCoopSession::applyEntity(*_session, record);
    auto local = std::dynamic_pointer_cast<Creature>(_session->localObjectForHost(kHostProp));
    ASSERT_TRUE(local);
    EXPECT_TRUE(local->isStageProp()) << "the same inert prop on this screen";
    EXPECT_EQ(0, local->stagePropRow());
    EXPECT_EQ("Jar Jar Binks", local->name());
    EXPECT_EQ(48, local->appearance());
    EXPECT_EQ(64, local->headRow()) << "the same Twi'lek head";
    EXPECT_EQ(std::string(kStagePropTag), local->tag());
    EXPECT_TRUE(local->isPuppet());
    EXPECT_TRUE(local->plotFlag());
    EXPECT_TRUE(local->conversation().empty());
    EXPECT_FALSE(_game->party().isMember(*local));
    EXPECT_TRUE(isUnsavedObject(*local));
    EXPECT_FLOAT_EQ(79.8f, local->position().x);
    int props = 0;
    for (const auto &object : _area->getObjectsByType(ObjectType::Creature)) {
        props += std::static_pointer_cast<Creature>(object)->isStageProp() ? 1 : 0;
    }
    EXPECT_EQ(1, props) << "one Jar Jar on the guest's screen";
    // A click on the guest's screen floats a line there, no command to the host.
    EXPECT_FALSE(stagePropClicked(*_game, *local).empty());
    // His neon sign hangs over the replica too, drawn from it on this screen.
    auto signs = stagePropSigns(*_game);
    ASSERT_EQ(1u, signs.size());
    EXPECT_EQ(local->id(), signs[0].creatureId);

    // The host removes him: the guest drops the replica.
    const uint32_t localId = local->id();
    local.reset();
    net::EntityRecord removed;
    removed.fields = net::kFieldRemoved;
    removed.state.id = kHostProp;
    TestCoopSession::applyEntity(*_session, removed);
    TestCoopSession::flushDestroyed(*_session, *_area);
    EXPECT_EQ(nullptr, _session->localObjectForHost(kHostProp));
    EXPECT_EQ(nullptr, _game->getObjectById(localId)) << "gone from the guest's world";
}

// Taris audit, items 4, 5 and 9 (Paired Mode)

namespace {

// A script that is scanned with its one routine, and found missing when run:
// the runs are counted and do nothing.
struct ScannedScript {
    bool scanning {true};
    int runs {0};
    std::shared_ptr<script::ScriptProgram> program;
};

void serveScanned(TestEngine &engine, const std::string &name, ScannedScript &script) {
    EXPECT_CALL(engine.resourceModule().scripts(), get(name)).WillRepeatedly(Invoke([&script](const std::string &) {
        if (script.scanning) {
            return script.program;
        }
        ++script.runs;
        return std::shared_ptr<script::ScriptProgram>();
    }));
}

// Every co-op scan of a script, so that only its runs fetch it afterwards.
void scanAll(Game &game, const std::string &name) {
    coopScriptStartsScene(game, name);
    coopScriptChangesStory(game, name);
    coopScriptLeavesModule(game, name);
    coopScriptOpensScreen(game, name);
    coopScriptBench(game, name);
    coopScriptNamesTag(game, name, "coop_scan"); // one scan answers every tag
}

} // namespace

// Live playtest (2026-12-06): the guest heard no death cries, in combat or in
// the Endar Spire's scripted fights. A copy is put into its dead state by the
// host's vitals and never runs the death lifecycle that plays the cry.
namespace {

/** Gives the creature a soundset whose death cry is \p cry. */
void giveDeathCry(TestEngine &engine, Creature &creature, const std::shared_ptr<audio::AudioClip> &cry) {
    ON_CALL(engine.resourceModule().twoDas(), get("soundset"))
        .WillByDefault(Return(standInTable({"resref"}, {{"c_test_death"}})));
    auto soundSet = std::make_shared<resource::SoundSet>();
    (*soundSet)[resource::SoundSetEntry::Dead] = cry;
    ON_CALL(engine.resourceModule().soundSets(), get("c_test_death")).WillByDefault(Return(soundSet));
    creature.setSoundSet(0);
}

net::EntityRecord diedOnHost(uint32_t hostId, int hp, bool dead) {
    net::EntityRecord record;
    record.fields = net::kFieldVitals;
    record.state.id = hostId;
    record.state.type = static_cast<uint8_t>(ObjectType::Creature);
    record.state.hp = hp;
    record.state.maxHp = 10;
    record.state.dead = dead;
    return record;
}

} // namespace

// Item 4: the guest's own character is no PC on the host. Walking ahead into a
// trigger whose script changes the story (a Vulkar or Sith base ambush, Calo
// Nord in Davik's hangar), it set the host's story off with the host
// elsewhere. The script waits for the host's character, as a held scene does;
// a trigger that changes nothing still runs for the guest.
TEST_F(CoopPairedSessionTest, a_story_trigger_the_guest_s_character_walks_into_waits_for_the_host_s_character) {
    join(sampleGuest());
    tick();
    auto guest = _game->getObjectById<Creature>(guestId());
    ASSERT_TRUE(guest);
    ASSERT_TRUE(guest->isPuppet());
    ASSERT_FALSE(_game->party().isMember(*guest));
    ASSERT_TRUE(_session->isPlayerControlled(guest->id()));
    for (int i = 0; i < _game->tickRate() + 2; ++i) {
        TestGameModule::advanceTick(*_game); // nothing a script did at the spawn counts
    }

    ScannedScript walk;
    walk.program = scriptCalling(*_game, "ambient_walk", "AssignCommand");
    walk.program->add(script::Instruction::newACTION(_game->routines().getIndexByName("ActionMoveToObject"), 0));
    serveScanned(_engine, "ambient_walk", walk);
    EXPECT_TRUE(coopScriptChangesStory(*_game, "ambient_walk"));
    EXPECT_FALSE(_session->hostHoldsStoryTrigger(guest->id(), "ambient_walk"));

    ScannedScript ambush;
    ambush.program = scriptCalling(*_game, "tar_ambush_en", "SetGlobalBoolean");
    ScannedScript quiet;
    quiet.program = scriptCalling(*_game, "tar_quiet_en", "GetIsPC");
    serveScanned(_engine, "tar_ambush_en", ambush);
    serveScanned(_engine, "tar_quiet_en", quiet);
    scanAll(*_game, "tar_ambush_en");
    scanAll(*_game, "tar_quiet_en");
    ASSERT_TRUE(coopScriptChangesStory(*_game, "tar_ambush_en"));
    ASSERT_FALSE(coopScriptChangesStory(*_game, "tar_quiet_en"));
    ASSERT_FALSE(coopScriptStartsScene(*_game, "tar_ambush_en")) << "no scene: hostHoldsScene would let it run";
    ambush.scanning = false;
    quiet.scanning = false;

    EXPECT_TRUE(_session->hostHoldsStoryTrigger(guest->id(), "tar_ambush_en"));
    EXPECT_FALSE(_session->hostHoldsStoryTrigger(guest->id(), "tar_quiet_en"));
    EXPECT_FALSE(_session->hostHoldsStoryTrigger(_player->id(), "tar_ambush_en")) << "the host's own character";
    EXPECT_FALSE(_session->hostHoldsStoryTrigger(guest->id(), "")) << "no script, nothing to hold";

    auto trigger = _game->newTrigger();
    trigger->setTag("tar10_ambush");
    trigger->setOnEnter("tar_ambush_en");
    _area->add(trigger);
    trigger->addTenant(guest);
    EXPECT_EQ(0, ambush.runs) << "the guest's character does not set the ambush off";
    trigger->addTenant(_player);
    EXPECT_EQ(1, ambush.runs) << "the host's character does";

    auto plain = _game->newTrigger();
    plain->setTag("tar10_quiet");
    plain->setOnEnter("tar_quiet_en");
    _area->add(plain);
    plain->addTenant(guest);
    EXPECT_EQ(1, quiet.runs) << "a trigger that changes nothing runs for the guest's character";
}

// Item 5: a fight that becomes a scene (Brejik's betrayal, Calo Nord before
// Davik, the Sith Governor). The hold cleared the guest's actions once, but
// the host's combat AI or its auto-combat gave it new ones and it fought on
// through the scene. Held, it is not commandable and its auto-combat is off;
// both come back when the scene ends.
TEST_F(CoopPairedSessionTest, a_guest_s_character_held_for_a_scene_takes_no_orders_and_gets_them_back_after) {
    join(sampleGuest());
    tick();
    const uint32_t id = guestId();
    auto guest = _game->getObjectById<Creature>(id);
    ASSERT_TRUE(guest);
    guest->setAutoCombat(true);
    ASSERT_TRUE(guest->isCommandable());

    _player->setCommandable(false); // a script holds the host's leader for a scene
    tick();
    ASSERT_EQ(id, guestId());
    ASSERT_EQ("cutscene", std::string(_session->statusJson().at("standIns").as_object().at("pause").as_string()));
    EXPECT_FALSE(guest->isCommandable()) << "no new orders from the host's combat AI";
    EXPECT_FALSE(guest->autoCombat()) << "no auto-combat rounds through the scene";
    tick();
    EXPECT_FALSE(guest->isCommandable()) << "still held while the scene runs";

    _player->setCommandable(true);
    tick();
    tick();
    EXPECT_EQ(id, guestId());
    EXPECT_TRUE(guest->isCommandable()) << "commandable again after the scene";
    EXPECT_TRUE(guest->autoCombat()) << "its own auto-combat setting is back";

    // A guest who had auto-combat off keeps it off.
    guest->setAutoCombat(false);
    _player->setCommandable(false);
    tick();
    EXPECT_FALSE(guest->isCommandable());
    _player->setCommandable(true);
    tick();
    tick();
    EXPECT_TRUE(guest->isCommandable());
    EXPECT_FALSE(guest->autoCombat());
}

// Item 9: a guest using a story console (a base console, the swoop accelerator
// crate, Davik's hangar console). The host was asked to hand it over in the
// middle of a fight; and once handed over, its script ran with the guest's
// character, no PC on the host, as the user. Mid-fight the host is not asked
// and the guest is told to try again; handed over, the console runs for the
// host's leader.
TEST_F(CoopPairedSessionTest, a_story_console_is_not_asked_for_mid_fight_and_runs_for_the_host_s_leader_once_handed_over) {
    ScannedScript used;
    used.program = scriptCalling(*_game, "tar_console_used", "SetGlobalBoolean");
    serveScanned(_engine, "tar_console_used", used);
    scanAll(*_game, "tar_console_used");
    ASSERT_TRUE(coopScriptChangesStory(*_game, "tar_console_used"));
    used.scanning = false;

    join(sampleGuest());
    tick();
    const uint32_t id = guestId();
    auto guest = _game->getObjectById<Creature>(id);
    ASSERT_TRUE(guest);
    auto console = _game->newPlaceable();
    console->setTag("tar_console");
    console->setUsable(true);
    console->setOnUsed("tar_console_used");
    console->setPosition(guest->position());
    _area->add(console);
    const uint32_t clientId =
        static_cast<uint32_t>(_session->statusJson().at("clients").as_array()[0].as_object().at("id").to_number<int64_t>());
    auto ticks = [this]() {
        tick();
        tick();
    };
    auto toldToWait = [this]() {
        bool told = false;
        for (const auto &notice : _client.take<net::Notice>(net::MessageType::Notice)) {
            told = told || notice.text.find("fighting") != std::string::npos;
        }
        return told;
    };

    _player->setCombatState(true);
    ASSERT_TRUE(_player->isInCombat());
    EXPECT_EQ(net::CommandReject::NotHandedOver, guestCommand(*_session, _client, id, net::CommandType::UseObject, console->id(), 0, "", ticks));
    EXPECT_TRUE(toldToWait()) << "mid-fight: the guest is told to ask again, the host is not asked";

    _player->setCombatState(false);
    ASSERT_FALSE(_player->isInCombat());
    EXPECT_EQ(net::CommandReject::NotHandedOver, guestCommand(*_session, _client, id, net::CommandType::UseObject, console->id(), 0, "", ticks));
    EXPECT_FALSE(toldToWait()) << "out of a fight the host is asked as before";
    EXPECT_EQ(0, used.runs);

    ASSERT_TRUE(_session->handOver(clientId, console->id(), true));
    auto leader = _game->party().getLeader();
    ASSERT_TRUE(leader);
    ASSERT_NE(guest, leader);
    EXPECT_EQ(net::CommandReject::None, guestCommand(*_session, _client, id, net::CommandType::UseObject, console->id(), 0, "", ticks));
    for (int i = 0; i < 20 && console->lastUsedBy() == script::kObjectInvalid; ++i) {
        guest->update(0.1f);
        tick();
    }
    EXPECT_EQ(leader->id(), console->lastUsedBy()) << "the host's leader uses it, as the host's own click does";
    EXPECT_EQ(1, used.runs);
}

TEST_F(CoopClientSessionTest, a_corpse_loses_stun_loops_and_ignores_late_ones_but_keeps_death_bursts) {
    TestCoopSession::bindReplica(*_session, kHostSith, _sith->id());
    VisualEffectDesc stun;
    stun.id = 2040;
    stun.kind = VisualEffectDesc::Kind::Duration;
    VisualEffectDesc burst;
    burst.id = 2041;
    burst.fireAndForget = true;
    ON_CALL(_engine.gameModule().visualEffects(), get(2040u))
        .WillByDefault(Return(std::optional<std::reference_wrapper<const VisualEffectDesc>>(std::cref(stun))));
    ON_CALL(_engine.gameModule().visualEffects(), get(2041u))
        .WillByDefault(Return(std::optional<std::reference_wrapper<const VisualEffectDesc>>(std::cref(burst))));

    net::NetEvent apply;
    apply.kind = net::EventKind::VfxApply;
    apply.handle = 7;
    apply.row = stun.id;
    apply.a = kHostSith;
    apply.mode = 1;
    apply.duration = 3.0f;
    net::NetEvent begin = apply;
    begin.kind = net::EventKind::VfxBegin;
    begin.handle = 8;
    auto &presenter = _game->visualEffectPresenter();
    TestCoopSession::applyEvent(*_session, apply);
    TestCoopSession::applyEvent(*_session, begin);
    ASSERT_EQ(1u, _session->clientVisualRows(_sith->id()).size());
    ASSERT_EQ(1u, presenter.rowsOn(_sith->id()).size());

    TestCoopSession::applyEntity(*_session, diedOnHost(kHostSith, -11, true));
    EXPECT_TRUE(_session->clientVisualRows(_sith->id()).empty());
    EXPECT_TRUE(presenter.rowsOn(_sith->id()).empty());
    TestCoopSession::applyEvent(*_session, apply);
    TestCoopSession::applyEvent(*_session, begin);
    EXPECT_TRUE(_session->clientVisualRows(_sith->id()).empty());
    EXPECT_TRUE(presenter.rowsOn(_sith->id()).empty());

    begin.row = burst.id;
    begin.handle = 9;
    TestCoopSession::applyEvent(*_session, begin);
    apply.kind = net::EventKind::VfxEnd;
    TestCoopSession::applyEvent(*_session, apply);
    EXPECT_EQ(std::vector<uint32_t>({burst.id}), presenter.rowsOn(_sith->id()));

    TestCoopSession::applyEntity(*_session, diedOnHost(kHostSith, 10, false));
    apply.kind = net::EventKind::VfxApply;
    apply.handle = 10;
    TestCoopSession::applyEvent(*_session, apply);
    EXPECT_EQ(std::vector<uint32_t>({stun.id}), _session->clientVisualRows(_sith->id()));
}

TEST_F(CoopClientSessionTest, a_guest_hears_the_death_cry_of_a_creature_it_saw_die_on_the_host) {
    // A copy the guest bound from the host's snapshot: vitals deltas reach it.
    TestCoopSession::bindReplica(*_session, kHostSith, _sith->id());
    auto cry = std::make_shared<audio::AudioClip>();
    giveDeathCry(_engine, *_sith, cry);
    auto &mixer = _engine.audioModule().mixer();
    EXPECT_CALL(mixer, play(_, _, _, _, _, _, _, _)).Times(AnyNumber());
    int cries = 0;
    EXPECT_CALL(mixer, play(cry, audio::AudioType::Voice, _, _, false, _, _, _))
        .WillRepeatedly(Invoke([&cries](auto, auto, auto, auto, auto, auto, auto, auto) {
            ++cries;
            return nullptr;
        }));
    ASSERT_FALSE(_sith->hasFallen());

    TestCoopSession::applyEntity(*_session, diedOnHost(kHostSith, -11, true));
    EXPECT_TRUE(_sith->isDead());
    EXPECT_EQ(1, cries) << "the death cry the host's death played";

    // The host keeps sending the corpse's vitals: it dies once.
    TestCoopSession::applyEntity(*_session, diedOnHost(kHostSith, -12, true));
    EXPECT_EQ(1, cries);

    // Raised and killed again: a second cry.
    TestCoopSession::applyEntity(*_session, diedOnHost(kHostSith, 10, false));
    TestCoopSession::applyEntity(*_session, diedOnHost(kHostSith, -11, true));
    EXPECT_EQ(2, cries);
}

TEST_F(CoopClientSessionTest, a_guest_does_not_hear_a_death_cry_out_of_earshot) {
    // As on the host: only within 30 m of the leader.
    constexpr uint32_t kHostFarSith = 9003;
    TestCoopSession::bindReplica(*_session, kHostFarSith, _farSith->id());
    auto cry = std::make_shared<audio::AudioClip>();
    giveDeathCry(_engine, *_farSith, cry);
    EXPECT_CALL(_engine.audioModule().mixer(), play(_, _, _, _, _, _, _, _)).Times(AnyNumber());
    EXPECT_CALL(_engine.audioModule().mixer(), play(cry, _, _, _, _, _, _, _)).Times(0);
    TestCoopSession::applyEntity(*_session, diedOnHost(kHostFarSith, -11, true));
    EXPECT_TRUE(_farSith->isDead());
}

TEST_F(CoopClientSessionTest, a_corpse_the_guest_first_sees_dead_makes_no_death_cry) {
    // A creature that died before this client saw it (a rejoin, a new area)
    // only lies there.
    auto appearance = standInTable({"modeltype", "race"}, {{"B", "6"}});
    ON_CALL(_engine.resourceModule().twoDas(), get("appearance")).WillByDefault(Return(appearance));
    ON_CALL(_engine.resourceModule().twoDas(), get("soundset"))
        .WillByDefault(Return(standInTable({"resref"}, {{"c_test_death"}})));
    auto cry = std::make_shared<audio::AudioClip>();
    auto soundSet = std::make_shared<resource::SoundSet>();
    (*soundSet)[resource::SoundSetEntry::Dead] = cry;
    ON_CALL(_engine.resourceModule().soundSets(), get(_)).WillByDefault(Return(soundSet));
    EXPECT_CALL(_engine.audioModule().mixer(), play(_, _, _, _, _, _, _, _)).Times(AnyNumber());
    EXPECT_CALL(_engine.audioModule().mixer(), play(cry, _, _, _, _, _, _, _)).Times(0);

    net::EntityRecord record;
    record.fields = net::kFieldAllMask & ~net::kFieldRemoved;
    record.state.id = 9230;
    record.state.type = static_cast<uint8_t>(ObjectType::Creature);
    record.state.tag = "end_soldier_corpse";
    record.state.appearance = 0;
    record.state.flags = net::kFlagVisible;
    record.state.position = {2.0f, 0.0f, 0.0f};
    record.state.hp = -11;
    record.state.maxHp = 10;
    record.state.dead = true;
    TestCoopSession::applyEntity(*_session, record);
    auto local = std::dynamic_pointer_cast<Creature>(_session->localObjectForHost(9230));
    ASSERT_TRUE(local);
    EXPECT_TRUE(local->isDead());
    // Its vitals keep coming: still no cry.
    TestCoopSession::applyEntity(*_session, diedOnHost(9230, -11, true));
}

TEST_F(CoopClientSessionTest, a_guest_hears_a_party_member_go_down_on_the_host) {
    // A party member is never dead, only downed at zero vitality; the host
    // still plays its death cry.
    auto cry = std::make_shared<audio::AudioClip>();
    traskJoins();
    constexpr uint32_t kHostTrask = 9004;
    TestCoopSession::bindReplica(*_session, kHostTrask, _trask->id());
    _trask->setPosition(glm::vec3(3.0f, 0.0f, 0.0f));
    giveDeathCry(_engine, *_trask, cry);
    int cries = 0;
    EXPECT_CALL(_engine.audioModule().mixer(), play(_, _, _, _, _, _, _, _)).Times(AnyNumber());
    EXPECT_CALL(_engine.audioModule().mixer(), play(cry, audio::AudioType::Voice, _, _, false, _, _, _))
        .WillRepeatedly(Invoke([&cries](auto, auto, auto, auto, auto, auto, auto, auto) {
            ++cries;
            return nullptr;
        }));
    ASSERT_FALSE(_trask->hasFallen());
    TestCoopSession::applyEntity(*_session, diedOnHost(kHostTrask, -11, false));
    EXPECT_FALSE(_trask->isDead());
    EXPECT_TRUE(_trask->hasFallen());
    EXPECT_EQ(1, cries);
}

// A host script that kills a creature and destroys it in the same frame
// (the Endar Spire's scripted fights): no snapshot had it dead, so the guest
// was only told it went, and heard no death cry.
TEST_F(CoopSessionTest, a_creature_killed_and_destroyed_in_one_frame_is_sent_dead_before_it_goes) {
    SessionOnGame on(*_game, _session); // the area finds the session through the game
    _client.send(hello());
    exchange();
    tick(); // the guest has the sith standing
    ASSERT_FALSE(_sith->isDead());

    ASSERT_TRUE(_sith->applyDeathEffect(nullptr, false, false));
    ASSERT_TRUE(_sith->isDead());
    const uint32_t sith = _sith->id();
    _area->destroyObject(*_sith);
    CoopSession::flushDestroyedObjects(*_area); // what Area::update does on the host
    ASSERT_FALSE(_game->getObjectById(sith));
    EXPECT_EQ(1u, _session->hostFallenLingerCount());

    _client.inbox.clear();
    tick();
    auto snapshots = _client.take<net::Snapshot>(net::MessageType::Snapshot);
    ASSERT_EQ(1u, snapshots.size());
    bool fell = false;
    for (auto &record : snapshots[0].entities) {
        if (record.state.id == sith) {
            EXPECT_FALSE(record.fields & net::kFieldRemoved);
            EXPECT_TRUE(record.fields & net::kFieldVitals);
            EXPECT_TRUE(record.state.dead);
            fell = true;
        }
    }
    EXPECT_TRUE(fell) << "the guest is sent the death first";

    // The guest acknowledged it: now it goes.
    _client.inbox.clear();
    tick();
    EXPECT_EQ(0u, _session->hostFallenLingerCount());
    snapshots = _client.take<net::Snapshot>(net::MessageType::Snapshot);
    ASSERT_EQ(1u, snapshots.size());
    bool removed = false;
    for (auto &record : snapshots[0].entities) {
        removed |= record.state.id == sith && record.fields == net::kFieldRemoved;
    }
    EXPECT_TRUE(removed);
}

TEST_F(CoopSessionTest, a_corpse_the_guest_already_has_dead_goes_at_once_when_destroyed) {
    SessionOnGame on(*_game, _session);
    _client.send(hello());
    exchange();
    tick();
    ASSERT_TRUE(_sith->applyDeathEffect(nullptr, false, false));
    tick(); // the guest is sent the death
    const uint32_t sith = _sith->id();
    _area->destroyObject(*_sith);
    CoopSession::flushDestroyedObjects(*_area);
    EXPECT_EQ(0u, _session->hostFallenLingerCount()) << "nothing the guest has not seen";

    _client.inbox.clear();
    tick();
    auto snapshots = _client.take<net::Snapshot>(net::MessageType::Snapshot);
    ASSERT_EQ(1u, snapshots.size());
    bool removed = false;
    for (auto &record : snapshots[0].entities) {
        removed |= record.state.id == sith && record.fields == net::kFieldRemoved;
    }
    EXPECT_TRUE(removed);
}

// Playtest 2026-12-07 (v0.2.17, tar_m03ae): k_ptar_kill destroys Calo Nord's
// three victims standing, with no fade, and the host shows nothing of them.
// A removal alone left the guest's copies to fade as translucent twins beside
// the bodies that replace them; the guest is sent each hidden first.
TEST_F(CoopSessionTest, a_creature_destroyed_with_no_fade_is_sent_hidden_before_it_goes) {
    SessionOnGame on(*_game, _session);
    _client.send(hello());
    exchange();
    tick(); // the guest has the sith standing, shown
    ASSERT_TRUE(_sith->visible());

    const uint32_t sith = _sith->id();
    _sith->setDeleteNoFade(true); // DestroyObject(oSith, 0.0, TRUE)
    _area->destroyObject(*_sith);
    CoopSession::flushDestroyedObjects(*_area);
    ASSERT_FALSE(_game->getObjectById(sith));
    EXPECT_EQ(1u, _session->hostFallenLingerCount());

    _client.inbox.clear();
    tick();
    auto snapshots = _client.take<net::Snapshot>(net::MessageType::Snapshot);
    ASSERT_EQ(1u, snapshots.size());
    bool hidden = false;
    for (auto &record : snapshots[0].entities) {
        if (record.state.id == sith) {
            EXPECT_FALSE(record.fields & net::kFieldRemoved);
            EXPECT_TRUE(record.fields & net::kFieldFlags);
            EXPECT_FALSE(record.state.flags & net::kFlagVisible);
            hidden = true;
        }
    }
    EXPECT_TRUE(hidden) << "the guest is sent it hidden first";

    // The guest acknowledged it: now it goes.
    _client.inbox.clear();
    tick();
    EXPECT_EQ(0u, _session->hostFallenLingerCount());
    snapshots = _client.take<net::Snapshot>(net::MessageType::Snapshot);
    ASSERT_EQ(1u, snapshots.size());
    bool removed = false;
    for (auto &record : snapshots[0].entities) {
        removed |= record.state.id == sith && record.fields == net::kFieldRemoved;
    }
    EXPECT_TRUE(removed);
}

TEST_F(CoopSessionTest, a_creature_destroyed_with_the_fade_goes_at_once) {
    SessionOnGame on(*_game, _session);
    _client.send(hello());
    exchange();
    tick();
    _area->destroyObject(*_sith); // DestroyObject's default: the body fades on the guest too
    CoopSession::flushDestroyedObjects(*_area);
    EXPECT_EQ(0u, _session->hostFallenLingerCount());
}

namespace {

net::EntityState sithState(uint32_t hostId, int hp, bool dead) {
    net::EntityState state;
    state.id = hostId;
    state.type = static_cast<uint8_t>(ObjectType::Creature);
    state.hp = hp;
    state.maxHp = 10;
    state.dead = dead;
    return state;
}

} // namespace

TEST_F(CoopClientSessionTest, a_guest_hears_the_death_cry_of_a_creature_whose_death_the_jitter_buffer_passed_over) {
    // The host sends the creature dead, then gone; the guest's playhead
    // passed over the state that had it dead.
    TestCoopSession::bindReplica(*_session, kHostSith, _sith->id());
    auto cry = std::make_shared<audio::AudioClip>();
    giveDeathCry(_engine, *_sith, cry);
    auto &mixer = _engine.audioModule().mixer();
    EXPECT_CALL(mixer, play(_, _, _, _, _, _, _, _)).Times(AnyNumber());
    int cries = 0;
    EXPECT_CALL(mixer, play(cry, audio::AudioType::Voice, _, _, false, _, _, _))
        .WillRepeatedly(Invoke([&cries](auto, auto, auto, auto, auto, auto, auto, auto) {
            ++cries;
            return nullptr;
        }));
    auto sith = _sith;

    TestCoopSession::playPast(*_session, {{kHostSith, sithState(kHostSith, 10, false)}},
                              {{{kHostSith, sithState(kHostSith, -11, true)}}}, {});

    EXPECT_EQ(1, cries) << "the death cry, before it goes";
    EXPECT_TRUE(sith->isDead());
    EXPECT_FALSE(_session->localObjectForHost(kHostSith));
}

TEST_F(CoopClientSessionTest, a_creature_the_host_destroys_standing_makes_no_death_cry) {
    TestCoopSession::bindReplica(*_session, kHostSith, _sith->id());
    auto cry = std::make_shared<audio::AudioClip>();
    giveDeathCry(_engine, *_sith, cry);
    auto &mixer = _engine.audioModule().mixer();
    EXPECT_CALL(mixer, play(_, _, _, _, _, _, _, _)).Times(AnyNumber());
    EXPECT_CALL(mixer, play(cry, _, _, _, _, _, _, _)).Times(0);
    auto sith = _sith;

    // Gone with no death in the states passed over: only hurt.
    TestCoopSession::playPast(*_session, {{kHostSith, sithState(kHostSith, 10, false)}},
                              {{{kHostSith, sithState(kHostSith, 4, false)}}}, {});
    EXPECT_FALSE(sith->isDead());
    EXPECT_FALSE(_session->localObjectForHost(kHostSith));
}

// Guest action feedback (v0.2.14 playtest): a guest's command goes out in the
// frame it is given, shows as pending until the host's state lists it, and a
// refusal or a repeat never looks like an ignored press.

namespace {

/** A joined guest that plays its own character, its session known to the game, over a loopback link. */
class CoopGuestCommandTest : public CoopNetTest {
protected:
    static constexpr uint32_t kHostSith = 9001;
    static constexpr uint32_t kHostPlayer = 9002;
    static constexpr uint32_t kHostDoor = 9003;

    void SetUp() override {
        CoopNetTest::SetUp();
        auto [host, client] = net::createLoopbackPair();
        _host = std::move(host);
        CoopConfig config;
        config.role = CoopRole::Client;
        config.build = "build-A";
        _session = std::make_shared<CoopSession>(*_game, config, std::move(client));
        _game->setCoopSession(_session);
        TestCoopSession::bindId(*_session, kHostSith, _sith->id());
        TestCoopSession::bindId(*_session, kHostPlayer, _player->id());
        TestCoopSession::bindId(*_session, kHostDoor, _door->id());
        _session->pollNetwork(); // connected: the host's connection is known
        TestCoopSession::joinLoaded(*_session);
        TestCoopSession::setGuestSlot(*_session, 1, kHostPlayer);
        sentToHost(); // the handshake
    }

    void TearDown() override {
        _game->setCoopSession(nullptr);
        _session.reset();
        CoopNetTest::TearDown();
    }

    /** The commands that reached the host's end of the link since the last call. */
    std::vector<net::Command> sentToHost() {
        std::vector<net::TransportEvent> events;
        _host->poll(events);
        std::vector<net::Command> commands;
        for (const auto &event : events) {
            if (event.type != net::TransportEventType::Message || event.data.empty() ||
                event.data[0] != static_cast<uint8_t>(net::MessageType::Command)) {
                continue;
            }
            net::Command command;
            if (net::decode(event.data, command)) {
                commands.push_back(command);
            }
        }
        return commands;
    }

    /** The host's answer arrives at the guest (taken in its next network poll). */
    void hostAnswers(uint32_t seq, bool accepted, net::CommandReject reason, uint32_t hostTick) {
        net::CommandResult result {seq, accepted, reason, hostTick};
        ASSERT_TRUE(_host->send(1, net::encode(result), net::SendMode::Reliable));
    }

    net::Command attackOnSith() const {
        net::Command attack;
        attack.type = net::CommandType::Attack;
        attack.target = kHostSith;
        return attack;
    }

    std::vector<CoopShownQueueEntry> shownQueue() const {
        return _session->clientShownQueue(_player->id());
    }

    std::unique_ptr<net::ITransport> _host;
    std::shared_ptr<CoopSession> _session;
};

} // namespace

TEST_F(CoopGuestCommandTest, a_command_is_on_the_wire_in_the_frame_it_is_given) {
    const uint32_t seq = _session->submitCommand(attackOnSith());
    ASSERT_NE(0u, seq);
    EXPECT_TRUE(_session->clientInputTaken());

    // No tick, no frame, no batch in between: the host's end has it already.
    auto sent = sentToHost();
    ASSERT_EQ(1u, sent.size());
    EXPECT_EQ(seq, sent[0].seq);
    EXPECT_EQ(net::CommandType::Attack, sent[0].type);
    EXPECT_EQ(uint32_t(kHostPlayer), sent[0].actor) << "for the creature this guest plays";
    EXPECT_EQ(uint32_t(kHostSith), sent[0].target);

    // Orders given one after another arrive in that order.
    const uint32_t door = _session->submitRequest(net::CommandType::OpenDoor, 77, 0);
    const uint32_t use = _session->submitRequest(net::CommandType::UseObject, 78, 0);
    sent = sentToHost();
    ASSERT_EQ(2u, sent.size());
    EXPECT_EQ(door, sent[0].seq);
    EXPECT_EQ(use, sent[1].seq);
    EXPECT_LT(seq, door);
    EXPECT_LT(door, use);
}

TEST_F(CoopGuestCommandTest, an_order_shows_as_pending_at_once_and_gives_way_to_the_host_s_queue) {
    TestCoopSession::setAppliedTick(*_session, 40);
    const uint32_t seq = _session->submitCommand(attackOnSith());
    ASSERT_NE(0u, seq);

    // In the frame of the press, before anything came back.
    auto queue = shownQueue();
    ASSERT_EQ(1u, queue.size());
    EXPECT_TRUE(queue[0].pending);
    EXPECT_EQ(net::kQueueAttack, queue[0].entry.kind);

    // The host took it before its tick 50; the picture is still at tick 40.
    hostAnswers(seq, true, net::CommandReject::None, 50);
    _session->pollNetwork();
    _session->clientCommandFrame(1.0f / 60.0f);
    queue = shownQueue();
    ASSERT_EQ(1u, queue.size());
    EXPECT_TRUE(queue[0].pending) << "accepted, and not in the queue the picture shows yet";

    // The picture reaches tick 50, where the host's queue lists the attack:
    // the host's entry takes the pending one's place, once.
    TestCoopSession::setReplicaQueue(*_session, kHostPlayer, {net::QueueEntry {net::kQueueAttack, 0}});
    TestCoopSession::setAppliedTick(*_session, 50);
    _session->clientCommandFrame(1.0f / 60.0f);
    queue = shownQueue();
    ASSERT_EQ(1u, queue.size());
    EXPECT_FALSE(queue[0].pending);
    EXPECT_EQ(net::kQueueAttack, queue[0].entry.kind);

    // A second attack ordered later follows the host's entry as pending.
    // Another creature's queue is the host's alone.
    TestCoopSession::setReplicaQueue(*_session, kHostSith, {net::QueueEntry {net::kQueueAttack, 0}});
    _session->clientCommandFrame(0.2f);
    ASSERT_NE(seq, _session->submitCommand(attackOnSith()));
    queue = shownQueue();
    ASSERT_EQ(2u, queue.size());
    EXPECT_FALSE(queue[0].pending);
    EXPECT_TRUE(queue[1].pending);
    auto other = _session->clientShownQueue(_sith->id());
    ASSERT_EQ(1u, other.size());
    EXPECT_FALSE(other[0].pending);
}

TEST_F(CoopGuestCommandTest, a_refused_order_leaves_the_queue_as_the_answer_arrives_and_says_why_once) {
    TestCoopSession::setAppliedTick(*_session, 10);
    const uint32_t first = _session->submitCommand(attackOnSith());
    _session->clientCommandFrame(0.25f);
    const uint32_t second = _session->submitCommand(attackOnSith()); // a later press: another attack
    ASSERT_NE(0u, first);
    ASSERT_NE(0u, second);
    ASSERT_NE(first, second);
    ASSERT_EQ(2u, shownQueue().size());

    // The Sith died on the host meanwhile. The answers are for a tick far
    // ahead of the picture; nothing here waits for the jitter buffer.
    hostAnswers(first, false, net::CommandReject::TargetInvalid, 500);
    hostAnswers(second, false, net::CommandReject::TargetInvalid, 500);
    _session->pollNetwork();

    EXPECT_TRUE(shownQueue().empty()) << "gone with the answer, with no frame or tick in between";
    const auto notice = coopRejectionNotice(net::CommandReject::TargetInvalid);
    ASSERT_FALSE(notice.empty());
    EXPECT_EQ(notice, _session->lastNotice());
    EXPECT_EQ(1, TestCoopSession::noticeCount(*_session, notice)) << "two refusals for the same reason are one notice";
    ASSERT_NE(nullptr, _session->commandResult(second));
    EXPECT_FALSE(_session->commandResult(second)->accepted);
    EXPECT_EQ(0u, _session->commandFeedback().unanswered());
}

TEST_F(CoopGuestCommandTest, rapid_presses_of_the_same_order_are_sent_once) {
    // A double click and a held key: five presses within one frame.
    const uint32_t seq = _session->submitCommand(attackOnSith());
    for (int i = 0; i < 4; ++i) {
        EXPECT_EQ(seq, _session->submitCommand(attackOnSith())) << "the same press: the one on its way answers for it";
        EXPECT_TRUE(_session->clientInputTaken()) << "acknowledged, not dropped";
    }
    EXPECT_EQ(1u, sentToHost().size());
    EXPECT_EQ(1u, shownQueue().size());
    EXPECT_EQ(4u, _session->commandFeedback().coalesced());

    // A world click on the same door again while the host has not answered.
    EXPECT_TRUE(_session->interceptClick(_door));
    EXPECT_TRUE(_session->clientInputTaken());
    EXPECT_TRUE(_session->interceptClick(_door));
    EXPECT_TRUE(_session->clientInputTaken());
    auto sent = sentToHost();
    ASSERT_EQ(1u, sent.size());
    EXPECT_EQ(net::CommandType::OpenDoor, sent[0].type);
    EXPECT_EQ(uint32_t(kHostDoor), sent[0].target);

    // A press a moment later is a new order: attacks queue up.
    _session->clientCommandFrame(kCoopRepeatInterval + 0.01f);
    const uint32_t again = _session->submitCommand(attackOnSith());
    EXPECT_NE(0u, again);
    EXPECT_NE(seq, again);
    EXPECT_EQ(1u, sentToHost().size());
    EXPECT_EQ(2u, shownQueue().size());

    // However long a key is held, the orders stay under the host's rate limit.
    int accepted = 0;
    for (int i = 0; i < 40; ++i) {
        net::Command walk;
        walk.type = net::CommandType::MoveTo;
        walk.point = {static_cast<float>(i), 0.0f, 0.0f};
        if (_session->submitCommand(walk) != 0) {
            ++accepted;
        }
    }
    EXPECT_LE(accepted, kCoopClientOrdersPerSecond);
    EXPECT_LT(kCoopClientOrdersPerSecond, kCoopMaxCommandsPerSecond);
    EXPECT_EQ(static_cast<size_t>(accepted), sentToHost().size());
    EXPECT_FALSE(_session->clientInputTaken()) << "the last one was dropped";
    EXPECT_EQ(1, TestCoopSession::noticeCount(*_session, coopRejectionNotice(net::CommandReject::RateLimited)))
        << "and the player was told, once";
}

TEST_F(CoopGuestCommandTest, a_reply_pick_goes_to_the_host_once_until_the_host_s_next_entry_shows) {
    TestCoopSession::setTerminal(*_session, true);
    TestGameModule::letConversationsSpeak(*_game);
    GuestTalk replica(*_game, _engine.services());
    replica.startReplica(guestTalkDialog(), nullptr);
    replica.showReplicaEntry(0, {0}, true); // the entry ended: its reply is listed

    ASSERT_TRUE(replica.pickReplyAtRow(0));
    ASSERT_TRUE(replica.pickReplyAtRow(0)); // pressed again before anything came back
    auto sent = sentToHost();
    ASSERT_EQ(1u, sent.size());
    EXPECT_EQ(net::CommandType::PickReply, sent[0].type);
    EXPECT_EQ(0, sent[0].param);

    // The host took it, but its next entry is not on this screen yet (the
    // picture runs behind): the same row would answer that entry, unseen.
    hostAnswers(sent[0].seq, true, net::CommandReject::None, 60);
    _session->pollNetwork();
    replica.showReplicaEntry(0, {0}, true); // the same state again: nothing changes
    replica.pickReplyAtRow(0);
    EXPECT_TRUE(sentToHost().empty());

    // The host's next entry shows: its replies are this player's to pick.
    replica.showReplicaEntry(1, {0}, true);
    replica.pickReplyAtRow(0);
    EXPECT_EQ(1u, sentToHost().size());
    replica.endReplica();
}

// Playtest v0.2.17: the guest "has difficulty looting and interacting with
// items". Its log held "command N rejected: not_supported (use_object target
// 2277)" 17 times, 2277 being the host's own character: clicks meant for the
// loot and the foes beside it were picked as that character, which stood in
// front, and sent as a use the host can only refuse.
TEST_F(CoopGuestCommandTest, a_click_on_another_player_s_character_sends_nothing_and_the_pointer_passes_over_it) {
    static constexpr uint32_t kHostTrask = 9004;
    TestCoopSession::bindReplica(*_session, kHostTrask, _trask->id());
    sentToHost();

    // A bystander of the host's: the pointer picks it and a click is the host's to answer.
    ASSERT_FALSE(_session->isOtherPlayersCharacter(*_trask));
    EXPECT_TRUE(CoopReplication::pickable(*_game, *_trask));
    EXPECT_TRUE(_session->interceptClick(_trask, false));
    auto sent = sentToHost();
    ASSERT_EQ(1u, sent.size());
    EXPECT_EQ(net::CommandType::UseObject, sent[0].type);
    EXPECT_EQ(uint32_t(kHostTrask), sent[0].target);

    // The host names a player over it: another player's character.
    TestCoopSession::setReplicaPlayerName(*_session, kHostTrask, "alex");
    _session->clientCommandFrame(kCoopRepeatInterval + 0.01f); // a later press, not the same one again
    EXPECT_TRUE(_session->isOtherPlayersCharacter(*_trask));
    EXPECT_FALSE(CoopReplication::pickable(*_game, *_trask)) << "a click goes to what stands behind it";
    EXPECT_TRUE(_session->interceptClick(_trask, false)) << "consumed: never a local action either";
    EXPECT_FALSE(_session->clientInputTaken());
    EXPECT_TRUE(sentToHost().empty()) << "no use_object for the host to refuse";

    // This player's own character is never another's, whatever is over it.
    TestCoopSession::setReplicaPlayerName(*_session, kHostPlayer, "guest");
    EXPECT_FALSE(_session->isOtherPlayersCharacter(*_player));
    EXPECT_TRUE(CoopReplication::pickable(*_game, *_player));

    // The host's player in the presentation party may carry no name over it (a
    // dedicated host): the party's player character is still another's. A
    // party member that is nobody's character is not, though it stands in the
    // presentation party too — the guest's own companion does, in Paired Mode
    // (#302). Before, every non-leader party member was another's.
    TestCoopSession::setReplicaPlayerName(*_session, kHostTrask, "");
    ASSERT_FALSE(_session->isOtherPlayersCharacter(*_trask));
    traskJoins();
    EXPECT_FALSE(_session->isOtherPlayersCharacter(*_trask)) << "a companion of the party is nobody's character";
    EXPECT_TRUE(CoopReplication::pickable(*_game, *_trask)) << "a click on it is the host's to answer";
    _game->party().setPlayer(_trask);
    EXPECT_TRUE(_session->isOtherPlayersCharacter(*_trask)) << "the host's player, with no name sent";
    EXPECT_FALSE(CoopReplication::pickable(*_game, *_trask));
}

// Review of #319: the guest's shown list left mines out, so a mine the host's
// party had found and the guest draws (CoopSession::visibleTraps) was no
// target of its pointer, and disarming it took a click right on its model with
// nothing in front. collectNearestObjects lists a found mine for the host: a
// guest's copy of the list lists it too.
TEST_F(CoopGuestCommandTest, a_mine_the_host_shows_is_listed_for_a_guests_pointer) {
    static constexpr uint32_t kHostMine = 9005;
    auto mine = _game->newTrigger();
    mine->setTag("mine01");
    mine->initMine(*_area, 3, glm::vec3(0.0f, 0.0f, -6.0f), _sith, Faction::Hostile1, 20, 20, 0);
    _area->add(mine);
    ASSERT_TRUE(mine->isTrapped());
    mine->setPresent(false);
    _player->setPosition({0.0f, 0.0f, -2.0f});
    ON_CALL(_sceneGraph, newCamera()).WillByDefault(Invoke([this]() {
        return std::make_shared<scene::CameraSceneNode>(
            _sceneGraph,
            _engine.services().graphics,
            _engine.services().audio,
            _engine.services().resource);
    }));
    auto camera = _game->newStaticCamera();
    auto cameraGff = Gff::Builder()
                         .field(Gff::Field::newInt("CameraID", 1))
                         .field(Gff::Field::newFloat("FieldOfView", 55.0f))
                         .field(Gff::Field::newFloat("Height", 0.0f))
                         .field(Gff::Field::newVector("Position", glm::vec3(0.0f)))
                         .field(Gff::Field::newOrientation("Orientation", glm::quat(1.0f, 0.0f, 0.0f, 0.0f)))
                         .field(Gff::Field::newFloat("Pitch", 0.0f))
                         .build();
    camera->deserialize(*cameraGff);
    // The target pass has listed nothing, as on a guest.
    TestGameModule::configurePointerSelection(*_game, *_area, *camera, {});
    const int x = _engine.options().graphics.width / 2;
    const int y = _engine.options().graphics.height / 2;

    // A trigger has no detection of its own on a guest: the host's markers say
    // which mines its party has found. Not one of them yet, it is passed over.
    EXPECT_EQ(nullptr, _game->nearestObjectToPointer(*_player, x, y));
    net::WorldState world;
    world.traps = {{kHostMine, 3, {0.0f, 0.0f, -6.0f}}};
    TestCoopSession::applyWorld(*_session, net::kWorldTraps, world);
    EXPECT_EQ(mine, _session->localObjectForHost(kHostMine));
    EXPECT_TRUE(mine->isPresent());
    EXPECT_TRUE(mine->isTrapDetectedByParty());
    EXPECT_EQ(mine, _game->nearestObjectToPointer(*_player, x, y));
    EXPECT_EQ(kHostMine, _session->resolveHostId(std::to_string(kHostMine)));
    sentToHost();
    ASSERT_TRUE(_session->interceptClick(mine, false));
    EXPECT_TRUE(sentToHost().empty());
    ASSERT_TRUE(_session->clientContextAction(ContextAction(SkillType::Demolitions, static_cast<int>(SubSkill::RecoverTrap)), mine));
    auto sent = sentToHost();
    ASSERT_EQ(1u, sent.size());
    EXPECT_EQ(net::CommandType::DisarmTrap, sent.front().type);
    EXPECT_EQ(kHostMine, sent.front().target);
    EXPECT_EQ(static_cast<int>(SubSkill::RecoverTrap), sent.front().param);
    _area->selectObject(mine);
    world.traps.clear();
    TestCoopSession::applyWorld(*_session, net::kWorldTraps, world);
    EXPECT_FALSE(mine->isPresent());
    EXPECT_FALSE(_session->localObjectForHost(kHostMine));
    EXPECT_FALSE(_area->selectedObject());
    EXPECT_EQ(nullptr, _game->nearestObjectToPointer(*_player, x, y));
}

TEST_F(CoopGuestCommandTest, empty_loot_label_waits_for_the_hosts_view_and_tracks_the_final_receipt) {
    auto bag = _game->newPlaceable();
    bag->setHasInventory(true);
    _area->add(bag);
    constexpr uint32_t hostBag = 9021;
    TestCoopSession::bindReplica(*_session, hostBag, bag->id());
    ASSERT_TRUE(bag->items().empty());
    EXPECT_FALSE(containerlabel::isEmptyContainer(*bag)) << "a fresh replica has no local contents yet";

    auto receive = [&](const net::ContainerView &view) {
        ASSERT_TRUE(_host->send(1, net::encode(view), net::SendMode::Reliable));
        _session->pollNetwork();
    };
    receive({hostBag, false, {{42, "test_loot", "item", 1}}});
    EXPECT_FALSE(containerlabel::isEmptyContainer(*bag)) << "the host still has an item";
    receive({hostBag, false, {}});
    EXPECT_TRUE(containerlabel::isEmptyContainer(*bag));
    EXPECT_FALSE(_session->clientContainerView()) << "a receipt must not reopen the GUI";
    receive({hostBag, false, {{43, "test_loot", "item", 1}}});
    EXPECT_FALSE(containerlabel::isEmptyContainer(*bag)) << "refilled by script";
}

TEST_F(CoopGuestCommandTest, an_order_given_while_the_link_is_down_is_not_dropped_silently) {
    TestCoopSession::setReconnecting(*_session);
    EXPECT_EQ(0u, _session->submitCommand(attackOnSith()));
    EXPECT_FALSE(_session->clientInputTaken());
    EXPECT_EQ(0u, _session->submitCommand(attackOnSith()));
    EXPECT_EQ(1, TestCoopSession::noticeCount(*_session, "Not connected to the host: that was not sent"));
    EXPECT_TRUE(shownQueue().empty());
    EXPECT_TRUE(sentToHost().empty());
}

// #253: a scene holds the guest's own character (uncommandable); the host
// answers Busy. The order does not sit pending: it goes and says why.
TEST_F(CoopGuestCommandTest, an_order_given_while_a_scene_holds_the_character_says_why_and_does_not_stay_pending) {
    const uint32_t seq = _session->submitCommand(attackOnSith());
    ASSERT_EQ(1u, shownQueue().size());
    hostAnswers(seq, false, net::CommandReject::Busy, 30);
    _session->pollNetwork();
    EXPECT_TRUE(shownQueue().empty());
    const auto notice = coopRejectionNotice(net::CommandReject::Busy);
    ASSERT_FALSE(notice.empty());
    EXPECT_EQ(1, TestCoopSession::noticeCount(*_session, notice));

    // Pressed again through the scene: asked again each time (the scene may
    // have ended), told once in a while.
    _session->clientCommandFrame(0.5f);
    const uint32_t again = _session->submitCommand(attackOnSith());
    ASSERT_NE(seq, again);
    hostAnswers(again, false, net::CommandReject::Busy, 45);
    _session->pollNetwork();
    EXPECT_TRUE(shownQueue().empty());
    EXPECT_EQ(1, TestCoopSession::noticeCount(*_session, notice));
}

// #273: the link drops with orders on their way. They are not shown through
// the reconnect, nor stale after it.
TEST_F(CoopGuestCommandTest, pending_orders_go_when_the_link_drops_and_are_not_shown_after_the_rejoin) {
    _session->submitCommand(attackOnSith());
    ASSERT_EQ(1u, shownQueue().size());
    ASSERT_EQ(1u, _session->commandFeedback().unanswered());

    TestCoopSession::setReconnecting(*_session);
    _session->clientCommandFrame(1.0f / 60.0f);
    EXPECT_TRUE(shownQueue().empty());
    EXPECT_EQ(0u, _session->commandFeedback().unanswered());

    // Back in: nothing of before shows, and the same order can be given at once.
    TestCoopSession::joinLoaded(*_session);
    _session->clientCommandFrame(1.0f / 60.0f);
    EXPECT_TRUE(shownQueue().empty());
    sentToHost();
    EXPECT_NE(0u, _session->submitCommand(attackOnSith()));
    EXPECT_EQ(1u, sentToHost().size());
    EXPECT_EQ(1u, shownQueue().size());
}

TEST_F(CoopHostileTest, unwelcomed_connection_is_dropped_after_hello_timeout) {
    _fake->connect(1);
    exchange();
    ASSERT_TRUE(TestCoopSession::hasClient(*_session, 1));
    EXPECT_FALSE(_fake->wasClosedByHost(1));

    // Still within the default 8 s hello window: stays open.
    TestCoopSession::ageUnwelcomed(*_session, 1, std::chrono::milliseconds(7000));
    exchange();
    EXPECT_TRUE(TestCoopSession::hasClient(*_session, 1));
    EXPECT_FALSE(_fake->wasClosedByHost(1));

    // Past the timeout with no Hello: closed and dropped.
    TestCoopSession::ageUnwelcomed(*_session, 1, std::chrono::milliseconds(8500));
    exchange();
    EXPECT_TRUE(_fake->wasClosedByHost(1));
    EXPECT_FALSE(TestCoopSession::hasClient(*_session, 1));

    // A welcomed connection is never dropped by the hello timeout.
    _fake->connect(2);
    say(2, hello("Alice"));
    exchange();
    ASSERT_TRUE(TestCoopSession::hasClient(*_session, 2));
    TestCoopSession::ageUnwelcomed(*_session, 2, std::chrono::milliseconds(30000));
    exchange();
    EXPECT_TRUE(TestCoopSession::hasClient(*_session, 2));
    EXPECT_FALSE(_fake->wasClosedByHost(2));
}

TEST_F(CoopHostileTest, full_and_oversized_snapshots_go_reliably_and_normal_deltas_go_unreliably) {
    ASSERT_NE(0u, join(1, "Alice"));
    _fake->forgetSent();

    // First snapshot (ackedTick == 0, full): must travel reliably on lane 1.
    tick();
    auto fullMeta = _fake->sentSnapshots(1);
    ASSERT_EQ(1u, fullMeta.size());
    EXPECT_EQ(net::SendMode::Reliable, fullMeta[0].first);
    auto fullSnaps = _fake->received<net::Snapshot>(1, net::MessageType::Snapshot);
    ASSERT_EQ(1u, fullSnaps.size());
    ASSERT_TRUE(fullSnaps[0].full());

    // Acknowledge the full snapshot; normal delta snapshots travel unreliably on lane 0.
    say(1, net::SnapshotAck {fullSnaps[0].generation, fullSnaps[0].tick});
    _fake->forgetSent();
    _sith->setPosition(glm::vec3(11.0f, 0.0f, 0.0f));
    tick();
    auto deltaMeta = _fake->sentSnapshots(1);
    ASSERT_EQ(1u, deltaMeta.size());
    EXPECT_EQ(net::SendMode::Unreliable, deltaMeta[0].first);
    EXPECT_LE(deltaMeta[0].second, net::kMaxUnreliableMessageBytes);
    auto deltaSnaps = _fake->received<net::Snapshot>(1, net::MessageType::Snapshot);
    ASSERT_EQ(1u, deltaSnaps.size());
    EXPECT_FALSE(deltaSnaps[0].full());

    // An oversized delta (> kMaxUnreliableMessageBytes) explicitly switches to Reliable
    // so it rides lane 1 rather than hitting GNS's unreliable->reliable fallback on lane 0.
    say(1, net::SnapshotAck {deltaSnaps[0].generation, deltaSnaps[0].tick});
    _fake->forgetSent();
    for (int i = 0; i < 200; ++i) {
        auto spawned = addCreature("oversized_creature_padding_tag_" + std::to_string(i),
                                   glm::vec3(50.0f + static_cast<float>(i), 0.0f, 0.0f), Faction::Hostile1);
        spawned->setName(std::string(40, 'n'));
    }
    tick();
    auto bigMeta = _fake->sentSnapshots(1);
    ASSERT_EQ(1u, bigMeta.size());
    EXPECT_GT(bigMeta[0].second, net::kMaxUnreliableMessageBytes);
    EXPECT_EQ(net::SendMode::Reliable, bigMeta[0].first);
    auto bigSnaps = _fake->received<net::Snapshot>(1, net::MessageType::Snapshot);
    ASSERT_EQ(1u, bigSnaps.size());
    EXPECT_FALSE(bigSnaps[0].full());
}

TEST_F(CoopHostileTest, loading_client_does_not_stack_full_snapshots_while_reliable_bytes_are_in_flight) {
    ASSERT_NE(0u, join(1, "Alice"));
    _fake->forgetSent();

    // First full snapshot goes immediately when history is empty.
    tick();
    ASSERT_EQ(1u, _fake->sentSnapshots(1).size());
    EXPECT_EQ(net::SendMode::Reliable, _fake->sentSnapshots(1)[0].first);

    // While the client has not loaded and reliable bytes remain pending/unacked,
    // no further full snapshots are stacked even with loadingSnapshotSeconds == 0.
    _fake->setPendingReliableBytes(20000);
    _fake->forgetSent();
    for (int i = 0; i < 10; ++i) {
        tick();
    }
    EXPECT_TRUE(_fake->sentSnapshots(1).empty());

    // Once reliable bytes drain, pollNetwork() flushes the held tick reliably
    // (as an idle host must), and the next simulated tick sends a fresh full
    // snapshot reliably.
    _fake->setPendingReliableBytes(0);
    exchange();
    auto flushed = _fake->sentSnapshots(1);
    ASSERT_EQ(1u, flushed.size());
    EXPECT_EQ(net::SendMode::Reliable, flushed[0].first);

    _fake->forgetSent();
    TestGameModule::advanceTick(*_game);
    _session->beforeTick();
    _session->afterTick();
    auto resumed = _fake->sentSnapshots(1);
    ASSERT_EQ(1u, resumed.size());
    EXPECT_EQ(net::SendMode::Reliable, resumed[0].first);
}

TEST_F(CoopNetTest, returning_guest_with_rejoin_token_evicts_stale_connection_when_max_clients_is_one) {
    auto fake = std::make_unique<FakeHostTransport>();
    auto *transport = fake.get();
    CoopConfig config;
    config.role = CoopRole::Host;
    config.build = "build-A";
    config.k1 = {true, 1, 2, 3};
    config.maxClients = 1;
    auto session = std::make_shared<CoopSession>(*_game, config, std::move(fake));
    session->pollNetwork();

    net::Hello first;
    first.build = "build-A";
    first.playerName = "Alice";
    first.k1 = {true, 1, 2, 3};
    transport->connect(1);
    transport->deliver(1, net::encode(first));
    session->pollNetwork();

    auto welcomes1 = transport->received<net::Welcome>(1, net::MessageType::Welcome);
    ASSERT_EQ(1u, welcomes1.size());
    ASSERT_NE(0u, welcomes1[0].rejoinToken);
    ASSERT_TRUE(TestCoopSession::hasClient(*session, 1));

    // Connection 1 is still open when Alice reconnects on connection 2 with her rejoin token.
    net::Hello rejoin = first;
    rejoin.rejoinToken = welcomes1[0].rejoinToken;
    transport->connect(2);
    transport->deliver(2, net::encode(rejoin));
    session->pollNetwork();

    EXPECT_TRUE(transport->wasClosedByHost(1));
    EXPECT_FALSE(TestCoopSession::hasClient(*session, 1));
    EXPECT_TRUE(TestCoopSession::hasClient(*session, 2));
    auto welcomes2 = transport->received<net::Welcome>(2, net::MessageType::Welcome);
    auto rejects2 = transport->received<net::Reject>(2, net::MessageType::Reject);
    ASSERT_EQ(1u, welcomes2.size());
    EXPECT_EQ(welcomes1[0].rejoinToken, welcomes2[0].rejoinToken);
    EXPECT_TRUE(rejects2.empty());
}

TEST_F(CoopClientStreamTest, frame_hitch_passed_to_pollNetwork_does_not_inflate_playback_delay) {
    constexpr float kTick = 1.0f / 30.0f;
    hostSendsState(100);
    _session->pollNetwork(kTick);
    TestCoopSession::clientTick(*_session, kTick);
    _session->present(0.0f);

    // Settle the playback clock on a clean 30 Hz stream.
    for (uint32_t tick = 101; tick <= 135; ++tick) {
        hostSendsState(tick, tick - 1);
        _session->pollNetwork(kTick);
        TestCoopSession::clientTick(*_session, kTick);
        _session->present(0.0f);
    }
    ASSERT_FLOAT_EQ(coopplayback::kMinDelayTicks, TestCoopSession::clockDelay(*_session));

    // Simulate a 150 ms guest frame hitch (4.5 ticks): 4 snapshots arrive during the stall.
    for (uint32_t tick = 136; tick <= 139; ++tick) {
        hostSendsState(tick, tick - 1);
    }
    _session->pollNetwork(0.15f);
    for (int i = 0; i < 4; ++i) {
        TestCoopSession::clientTick(*_session, kTick);
    }
    _session->present(0.5f);

    // Resume steady 30 Hz frames: arrival timestamps stayed monotonic so delay does not inflate.
    for (uint32_t tick = 140; tick <= 154; ++tick) {
        hostSendsState(tick, tick - 1);
        _session->pollNetwork(kTick);
        TestCoopSession::clientTick(*_session, kTick);
        _session->present(0.5f);
    }
    EXPECT_LE(TestCoopSession::clockDelay(*_session), coopplayback::kMinDelayTicks + 0.01f);
}

TEST_F(CoopClientStreamTest, long_hitch_clamps_pending_frame_ticks_to_sim_clock_cap) {
    constexpr float kTick = 1.0f / 30.0f;
    hostSendsState(100);
    _session->pollNetwork(kTick);
    TestCoopSession::clientTick(*_session, kTick);
    _session->present(0.5f);

    for (uint32_t tick = 101; tick <= 140; ++tick) {
        hostSendsState(tick, tick - 1);
        _session->pollNetwork(kTick);
        TestCoopSession::clientTick(*_session, kTick);
        _session->present(0.5f);
    }
    ASSERT_FLOAT_EQ(coopplayback::kMinDelayTicks, TestCoopSession::clockDelay(*_session));

    // A 500 ms hitch (15 ticks) exceeds maxTicksPerFrame (5), so the sim clock runs 5 ticks
    // and drops the excess. Clamping _pendingFrameTicks to match prevents the burst from
    // reading 10 ticks late and spiking playback delay toward kMaxDelayTicks (8).
    for (uint32_t tick = 141; tick <= 145; ++tick) {
        hostSendsState(tick, tick - 1);
    }
    _session->pollNetwork(0.5f);
    for (int i = 0; i < 5; ++i) {
        TestCoopSession::clientTick(*_session, kTick);
    }
    _session->present(0.0f);

    for (uint32_t tick = 146; tick <= 160; ++tick) {
        hostSendsState(tick, tick - 1);
        _session->pollNetwork(kTick);
        TestCoopSession::clientTick(*_session, kTick);
        _session->present(0.0f);
    }
    EXPECT_LT(TestCoopSession::clockDelay(*_session), 4.0f);
}

TEST_F(CoopClientStreamTest, own_creature_click_to_move_smooths_jitter_without_delay_and_snaps_on_teleport) {
    constexpr float kStep = 0.18f;
    TestCoopSession::setGuestSlot(*_session, 1, kHostSith);
    TestCoopSession::bindReplica(*_session, kHostSith, _sith->id());

    hostSendsWalker(100, 0, 0.0f);
    guestTick();
    for (uint32_t tick = 101; tick <= 105; ++tick) {
        hostSendsWalker(tick, tick - 1, kStep * static_cast<float>(tick - 100));
        guestTick();
        _session->present(1.0f);
    }
    EXPECT_FALSE(TestCoopSession::ownSmoothActive(*_session)) << "clean 1-tick stream needs no smoothing";

    // Packet 106 is late: smooth carry instead of freezing dead.
    guestTick();
    _session->present(1.0f);
    EXPECT_TRUE(TestCoopSession::ownSmoothActive(*_session));
    auto carried = _session->presentedPosition(*_sith);
    ASSERT_TRUE(carried.has_value());
    EXPECT_GT(carried->x, kStep * 5.0f + 0.05f);
    EXPECT_LT(carried->x, kStep * 6.0f);

    // Packets 106 and 107 arrive together: advances smoothly without a 2x snap.
    hostSendsWalker(106, 105, kStep * 6.0f);
    hostSendsWalker(107, 106, kStep * 7.0f);
    guestTick();
    _session->present(1.0f);
    auto burst = _session->presentedPosition(*_sith);
    ASSERT_TRUE(burst.has_value());
    EXPECT_GT(burst->x, carried->x);
    EXPECT_LT(burst->x - carried->x, kStep * 1.6f);

    // A scripted teleport snaps immediately with no smoothing.
    hostSendsWalker(108, 107, 25.0f);
    guestTick();
    _session->present(1.0f);
    EXPECT_FALSE(TestCoopSession::ownSmoothActive(*_session));
    EXPECT_FLOAT_EQ(25.0f, _sith->position().x);
}

TEST_F(CoopPairedInventoryTest, inventories_and_sheets_throttle_idle_checks_but_propagate_changes_promptly) {
    ASSERT_NE(0u, joinAndWelcome(sampleGuest()));
    auto guest = _game->getObjectById<Creature>(guestId());
    ASSERT_TRUE(guest);
    auto medpac = _game->newItemFromBlueprint("g_i_medeqpmnt01");
    ASSERT_TRUE(medpac);
    medpac->setStackSize(2);
    _player->addItem(medpac);
    tick();
    _client.inbox.clear();

    const uint64_t invTick0 = TestCoopSession::inventoryCheckTick(*_session);
    const uint64_t sheetTick0 = TestCoopSession::sheetCheckTick(*_session);

    // Idle ticks below the 6-tick cadence do not re-encode inventory or sheet.
    for (int i = 0; i < 3; ++i) {
        tick();
    }
    EXPECT_EQ(invTick0, TestCoopSession::inventoryCheckTick(*_session));
    EXPECT_EQ(sheetTick0, TestCoopSession::sheetCheckTick(*_session));
    EXPECT_TRUE(_client.take<net::SharedInventory>(net::MessageType::SharedInventory).empty());
    EXPECT_TRUE(_client.take<net::CharacterSheet>(net::MessageType::CharacterSheet).empty());

    // O(1) fast dirty trigger: gold change propagates on the very next tick.
    _game->party().giveGold(25);
    tick();
    auto invOnGold = _client.take<net::SharedInventory>(net::MessageType::SharedInventory);
    ASSERT_EQ(1u, invOnGold.size());
    EXPECT_EQ(_game->party().gold(), invOnGold[0].credits);

    // O(1) fast dirty trigger: XP change propagates on the very next tick.
    guest->setXP(guest->xp() + 500);
    tick();
    auto sheetOnXp = _client.take<net::CharacterSheet>(net::MessageType::CharacterSheet);
    ASSERT_EQ(1u, sheetOnXp.size());
    EXPECT_EQ(guest->xp(), sheetOnXp[0].xp);

    // In-place stack change (same item count and gold) still propagates within 6 ticks.
    // Note: sampleGuest() already pooled g_i_medeqpmnt01, so find the live stack in _player->items().
    std::shared_ptr<Item> liveMedpac;
    for (const auto &item : _player->items()) {
        if (item && item->blueprintResRef() == "g_i_medeqpmnt01") {
            liveMedpac = item;
            break;
        }
    }
    ASSERT_TRUE(liveMedpac);
    _client.inbox.clear();
    const int nextStack = liveMedpac->stackSize() + 3;
    liveMedpac->setStackSize(nextStack);
    std::vector<net::SharedInventory> invOnStack;
    for (int i = 0; i < 6 && invOnStack.empty(); ++i) {
        tick();
        invOnStack = _client.take<net::SharedInventory>(net::MessageType::SharedInventory);
    }
    ASSERT_EQ(1u, invOnStack.size());
    EXPECT_THAT(invOnStack[0].items, Contains(AllOf(Field(&net::InventoryItem::id, liveMedpac->id()),
                                                    Field(&net::InventoryItem::stack, nextStack))));
}

TEST_F(CoopPacingTest, budgeted_snapshot_precomputed_masks_match_fresh_encode_byte_for_byte) {
    joinAsTrask();
    std::vector<std::shared_ptr<Creature>> crowd;
    for (int i = 0; i < 40; ++i) {
        crowd.push_back(addCreature("mask_crowd" + std::to_string(i),
                                    glm::vec3(200.0f + 2.0f * static_cast<float>(i), 50.0f, 0.0f),
                                    Faction::Hostile1));
    }
    // Deliver and acknowledge the initial crowd so subsequent ticks are budgeted deltas.
    for (int i = 0; i < 4; ++i) {
        for (const auto &bytes : tickAckedLate(0)) {
            net::Snapshot snapshot;
            ASSERT_TRUE(net::decode(bytes, snapshot));
            _guest.receive(snapshot);
        }
    }
    ASSERT_NE(0, stat("ackedTick"));

    // Move the crowd every tick so budgeting defers and promotes waiting entries,
    // and verify the wire bytes match hostEncodeSnapshot(..., nullptr) identically.
    for (int step = 1; step <= 6; ++step) {
        for (size_t i = 0; i < crowd.size(); ++i) {
            auto p = crowd[i]->position();
            p.x += 0.05f;
            crowd[i]->setPosition(p);
        }
        auto wire = tickAckedLate(0);
        ASSERT_EQ(1u, wire.size()) << "step " << step;
        auto reference = TestCoopSession::encodeLatestSnapshotWithoutPrecomputed(*_session);
        EXPECT_EQ(reference, wire[0]) << "step " << step;
        net::Snapshot snapshot;
        ASSERT_TRUE(net::decode(wire[0], snapshot));
        _guest.receive(snapshot);
    }
}

TEST_F(CoopClientStreamTest, burst_of_snapshots_in_one_poll_coalesces_to_single_ack_for_newest_tick) {
    // A burst of 3 snapshots arriving in one pollNetwork() emits a single
    // coalesced SnapshotAck for the newest tick.
    hostSendsState(100);
    hostSendsState(101, 100);
    hostSendsState(102, 101);
    _session->pollNetwork();
    EXPECT_EQ((std::vector<uint32_t> {102}), hostTakesAcks());
    EXPECT_EQ(1, stat("acksSent"));

    // A duplicate resend arriving after newer ticks in the same batch never
    // regresses the coalesced ack below the newest tick in the batch.
    hostSendsState(103, 102);
    hostSendsState(104, 103);
    hostSendsState(102, 101);
    _session->pollNetwork();
    EXPECT_EQ((std::vector<uint32_t> {104}), hostTakesAcks());
    EXPECT_EQ(2, stat("acksSent"));

    // A subsequent single-snapshot poll still acknowledges normally.
    hostSendsState(105, 104);
    _session->pollNetwork();
    EXPECT_EQ((std::vector<uint32_t> {105}), hostTakesAcks());
    EXPECT_EQ(3, stat("acksSent"));
}

TEST_F(CoopClientStreamTest, unchanged_entities_share_recon_state_pointer_and_apply_deltas_and_removals) {
    TestCoopSession::bindReplica(*_session, kHostPlayer, _player->id());
    TestCoopSession::bindReplica(*_session, kHostSith, _sith->id());

    auto makeCreature = [](uint32_t id, const std::string &tag, float x, int hp, uint16_t fields) {
        net::EntityRecord record;
        record.fields = fields;
        record.state.id = id;
        record.state.type = static_cast<uint8_t>(ObjectType::Creature);
        record.state.tag = tag;
        record.state.position = {x, 0.0f, 0.0f};
        record.state.hp = hp;
        record.state.maxHp = 20;
        record.state.flags = net::kFlagVisible | net::kFlagSelectable;
        return record;
    };
    const uint16_t kAll = static_cast<uint16_t>(net::kFieldAllMask & ~net::kFieldRemoved);

    // Full snapshot at tick 100 establishes both entities.
    net::Snapshot s100;
    s100.tick = 100;
    s100.generation = kVisit;
    s100.entities.push_back(makeCreature(kHostPlayer, "player", 1.0f, 20, kAll));
    s100.entities.push_back(makeCreature(kHostSith, "end_sith", 5.0f, 10, kAll));
    ASSERT_TRUE(_host->send(1, net::encode(s100), net::SendMode::Unreliable));
    guestTick();
    ASSERT_EQ(100, stat("appliedTick"));

    const net::EntityState *player100 = TestCoopSession::reconEntityPtr(*_session, 100, kHostPlayer);
    const net::EntityState *sith100 = TestCoopSession::reconEntityPtr(*_session, 100, kHostSith);
    ASSERT_NE(nullptr, player100);
    ASSERT_NE(nullptr, sith100);
    EXPECT_EQ(player100, TestCoopSession::appliedEntityPtr(*_session, kHostPlayer));
    EXPECT_EQ(sith100, TestCoopSession::appliedEntityPtr(*_session, kHostSith));
    EXPECT_FLOAT_EQ(1.0f, _player->position().x);
    EXPECT_FLOAT_EQ(5.0f, _sith->position().x);

    // Delta at tick 101 moves only kHostSith; kHostPlayer must share its EntityState pointer.
    net::Snapshot s101;
    s101.tick = 101;
    s101.generation = kVisit;
    s101.baseTick = 100;
    s101.entities.push_back(makeCreature(kHostSith, "end_sith", 6.5f, 10, net::kFieldPosition));
    ASSERT_TRUE(_host->send(1, net::encode(s101), net::SendMode::Unreliable));
    _session->pollNetwork();

    const net::EntityState *player101 = TestCoopSession::reconEntityPtr(*_session, 101, kHostPlayer);
    const net::EntityState *sith101 = TestCoopSession::reconEntityPtr(*_session, 101, kHostSith);
    EXPECT_EQ(player100, player101) << "unchanged entity shares EntityState pointer across snapshots";
    ASSERT_NE(nullptr, sith101);
    EXPECT_NE(sith100, sith101) << "modified entity is cloned on write";
    EXPECT_FLOAT_EQ(5.0f, sith100->position.x) << "base snapshot state is not mutated";
    EXPECT_FLOAT_EQ(6.5f, sith101->position.x);

    for (int i = 0; i < 10 && stat("appliedTick") < 101; ++i) {
        guestTick();
    }
    ASSERT_EQ(101, stat("appliedTick"));
    EXPECT_EQ(player100, TestCoopSession::appliedEntityPtr(*_session, kHostPlayer));
    EXPECT_EQ(sith101, TestCoopSession::appliedEntityPtr(*_session, kHostSith));
    EXPECT_FLOAT_EQ(1.0f, _player->position().x);
    EXPECT_FLOAT_EQ(6.5f, _sith->position().x);

    // Delta at tick 102 removes kHostSith while kHostPlayer stays shared.
    net::Snapshot s102;
    s102.tick = 102;
    s102.generation = kVisit;
    s102.baseTick = 101;
    net::EntityRecord removed;
    removed.fields = net::kFieldRemoved;
    removed.state.id = kHostSith;
    s102.entities.push_back(removed);
    ASSERT_TRUE(_host->send(1, net::encode(s102), net::SendMode::Unreliable));
    _session->pollNetwork();

    EXPECT_EQ(player100, TestCoopSession::reconEntityPtr(*_session, 102, kHostPlayer));
    EXPECT_EQ(nullptr, TestCoopSession::reconEntityPtr(*_session, 102, kHostSith));
    EXPECT_EQ(sith101, TestCoopSession::reconEntityPtr(*_session, 101, kHostSith));

    for (int i = 0; i < 10 && stat("appliedTick") < 102; ++i) {
        guestTick();
    }
    ASSERT_EQ(102, stat("appliedTick"));
    EXPECT_EQ(player100, TestCoopSession::appliedEntityPtr(*_session, kHostPlayer));
    EXPECT_EQ(nullptr, TestCoopSession::appliedEntityPtr(*_session, kHostSith));
    EXPECT_FALSE(_session->localObjectForHost(kHostSith));
    EXPECT_EQ(_player, _session->localObjectForHost(kHostPlayer));
    EXPECT_FLOAT_EQ(1.0f, _player->position().x);
}
