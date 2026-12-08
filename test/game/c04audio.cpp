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

// Campaign batch C04: audio, music and cinematic camera routines.
// Behaviour notes: eval/spec/c04_audio.md.

#include <map>
#include <utility>
#include <vector>

#include <gmock/gmock.h>
#include <gtest/gtest.h>

#include "../fixtures/engine.h"
#include "../fixtures/game.h"
#include "../fixtures/scene.h"

#include "reone/audio/clip.h"
#include "reone/audio/source.h"
#include "reone/scene/node/sound.h"
#include "reone/game/game.h"
#include "reone/game/location.h"
#include "reone/game/object/area.h"
#include "reone/game/object/creature.h"
#include "reone/game/object/module.h"
#include "reone/game/object/sound.h"
#include "reone/game/party.h"
#include "reone/game/saveprovenance.h"
#include "reone/game/script/routines.h"
#include "reone/resource/2da.h"
#include "reone/resource/gff.h"
#include "reone/script/executioncontext.h"
#include "reone/script/variable.h"
#include "reone/system/randomutil.h"

using namespace reone;
using namespace reone::audio;
using namespace reone::game;
using namespace reone::resource;
using namespace reone::script;
using namespace testing;

namespace {

std::shared_ptr<TwoDA> makeTable(
    const std::vector<std::string> &columns,
    const std::vector<std::vector<std::string>> &rows) {
    TwoDA::Builder builder;
    builder.columns(columns);
    for (const auto &row : rows) {
        builder.row(row);
    }
    return std::shared_ptr<TwoDA>(builder.build());
}

/**
 * A private engine (its mocks take expectations), a game and the routine
 * table, with an area installed as the current module area.
 */
class C04Test : public Test {
protected:
    void SetUp() override {
        _engine.init();
        _game = std::make_unique<Game>(GameID::KotOR, std::filesystem::path {}, _engine.options(), _engine.services(), _console);
        _routines = std::make_unique<Routines>(GameID::KotOR, _game.get(), &_engine.services());
        _routines->init();
        ON_CALL(_engine.sceneModule().graphs(), get(_)).WillByDefault(ReturnRef(_sceneGraph));
        ON_CALL(_sceneGraph, newSound()).WillByDefault(Invoke([this]() {
            return std::make_shared<scene::SoundSceneNode>(
                _sceneGraph, _engine.services().graphics, _engine.services().audio, _engine.services().resource);
        }));
        _area = _game->newArea();
        TestGameModule::setActiveModuleArea(*_game, _area);

        auto &twoDas = _engine.resourceModule().twoDas();
        ON_CALL(twoDas, get("ambientmusic")).WillByDefault(Return(makeTable(
            {"description", "resource", "stinger1", "stinger2", "stinger3"},
            {{"0", "", "", "", ""},
             {"1", "mus_area_one", "", "", ""},
             {"2", "mus_area_two", "", "", ""},
             {"3", "mus_bat_three", "mus_sting_three", "", ""}})));
        ON_CALL(twoDas, get("ambientsound")).WillByDefault(Return(makeTable(
            {"description", "resource"},
            {{"0", "al_en_zero"}, {"1", "al_en_one"}})));
        ON_CALL(twoDas, get("prioritygroups")).WillByDefault(Return(makeTable(
            {"label", "volume", "volume_pc"},
            {{"0", "", ""}, {"1", "", ""}, {"2", "", ""}, {"3", "", ""}, {"4", "", ""}})));
        ON_CALL(twoDas, get("excitedduration")).WillByDefault(Return(makeTable(
            {"label", "duration"},
            {{"None", "0"}, {"Damage", "10000"}, {"SpellCast", "10000"}})));
        // Only Hostile1 is hostile, to everyone else.
        auto &reputes = static_cast<MockReputes &>(_engine.services().game.reputes);
        ON_CALL(reputes, getReputation(_, _)).WillByDefault(Invoke([](Faction source, Faction target) {
            return (source == Faction::Hostile1) != (target == Faction::Hostile1) ? 0 : 100;
        }));
    }

    /**
     * Enter the area with upstream's player: day track 2 and battle track 3
     * (which has a stinger), background music on.
     */
    void startAreaMusic() {
        _game->areaMusic().unload();
        _game->areaMusic().init(false);
        _area->setMusicDayTrack(2, false);
        _area->setBattleMusicTrack(3);
        _area->playBattleMusic(false);
        _area->playMusic(true);
        _game->areaMusic().load(_area);
        _game->areaMusic().start();
    }

    Variable call(const std::string &name, std::vector<Variable> args, std::shared_ptr<Object> caller = nullptr) {
        Routine &routine = _routines->get(_routines->getIndexByName(name));
        ExecutionContext execution;
        execution.routines = _routines.get();
        if (caller) {
            execution.args.push_back(Argument(ArgKind::Caller, Variable::ofObject(caller->id())));
        }
        return routine.invoke(args, execution);
    }

    Variable areaArg() { return Variable::ofObject(_area->id()); }

    void hostile(Faction source, Faction target) {
        auto &reputes = static_cast<MockReputes &>(_engine.services().game.reputes);
        EXPECT_CALL(reputes, getIsEnemy(An<const Creature &>(), An<const Creature &>()))
            .Times(AnyNumber())
            .WillRepeatedly(Invoke([source, target](const Creature &from, const Creature &to) {
                return (from.faction() == source && to.faction() == target) ||
                       (from.faction() == target && to.faction() == source);
            }));
    }

    std::shared_ptr<Creature> addCreature(Faction faction, glm::vec3 position) {
        auto creature = _game->newCreature();
        creature->setFaction(faction);
        creature->setPosition(position);
        creature->setMaxHitPoints(100);
        creature->setCurrentHitPoints(100);
        _area->add(creature);
        return creature;
    }

    std::shared_ptr<Creature> addLeader() {
        auto leader = addCreature(Faction::Friendly1, glm::vec3(0.0f));
        _game->party().addMember(kNpcPlayer, leader);
        _game->party().setPlayer(leader);
        return leader;
    }

    std::shared_ptr<Sound> newSound(float pitchVariation, int volumeVariation) {
        auto sounds = Gff::Builder().type(0).field(Gff::Field::newResRef("Sound", "as_test")).build();
        auto gff = Gff::Builder().type(6)
                       .field(Gff::Field::newCExoString("Tag", "wind"))
                       .field(Gff::Field::newByte("Active", 1))
                       .field(Gff::Field::newByte("Times", 3)) // always (upstream reads the times of day)
                       .field(Gff::Field::newByte("Volume", 100))
                       .field(Gff::Field::newByte("VolumeVrtn", static_cast<uint32_t>(volumeVariation)))
                       .field(Gff::Field::newFloat("PitchVariation", pitchVariation))
                       .field(Gff::Field::newFloat("MaxDistance", 20.0f))
                       .field(Gff::Field::newList("Sounds", {sounds}))
                       .build();
        auto sound = _game->newSound(*gff, SerializedIdentityContext::templateResource("test"));
        _area->add(sound);
        return sound;
    }

    TestEngine _engine;
    NiceMock<scene::MockSceneGraph> _sceneGraph;
    StubConsole _console;
    std::unique_ptr<Game> _game;
    std::unique_ptr<Routines> _routines;
    std::shared_ptr<Area> _area;
};

} // namespace

// Area music: upstream's AreaMusicPlayer, which the area tells of its changes.
// The mixer plays nothing in tests, so what the player has on is read from it.

// MusicBackgroundChangeDay / Night, getters, SetMusicVolume.

TEST_F(C04Test, music_background_change_day_switches_the_track_and_starts_it) {
    startAreaMusic();
    call("MusicBackgroundStop", {areaArg()});
    EXPECT_FALSE(_area->ambientAudio().musicPlaying);
    call("MusicBackgroundChangeDay", {areaArg(), Variable::ofInt(1)});
    EXPECT_EQ(1, call("MusicBackgroundGetDayTrack", {areaArg()}).intValue);
    EXPECT_EQ("mus_area_one", _game->areaMusic().playingResRef());
    call("MusicBackgroundChangeDay", {areaArg(), Variable::ofInt(2)});
    EXPECT_EQ("mus_area_two", _game->areaMusic().playingResRef());
}

TEST_F(C04Test, music_background_change_night_is_stored_and_not_heard) {
    startAreaMusic();
    call("MusicBackgroundChangeDay", {areaArg(), Variable::ofInt(1)});
    call("MusicBackgroundChangeNight", {areaArg(), Variable::ofInt(2)});
    EXPECT_EQ(2, call("MusicBackgroundGetNightTrack", {areaArg()}).intValue);
    // There is no time of day: the day track stays the background music.
    EXPECT_EQ("mus_area_one", _game->areaMusic().playingResRef());
    call("MusicBattleChange", {areaArg(), Variable::ofInt(1)});
    EXPECT_EQ(1, call("MusicBackgroundGetBattleTrack", {areaArg()}).intValue);
}

TEST_F(C04Test, music_routines_ignore_objects_that_are_not_areas) {
    auto creature = _game->newCreature();
    call("MusicBackgroundChangeDay", {Variable::ofObject(creature->id()), Variable::ofInt(2)});
    EXPECT_EQ(0, call("MusicBackgroundGetDayTrack", {Variable::ofObject(creature->id())}).intValue);
}

TEST_F(C04Test, set_music_volume_clamps_to_0_1) {
    call("SetMusicVolume", {Variable::ofFloat(0.25f)});
    EXPECT_FLOAT_EQ(0.25f, _game->musicVolume());
    call("SetMusicVolume", {Variable::ofFloat(3.0f)});
    EXPECT_FLOAT_EQ(1.0f, _game->musicVolume());
    call("SetMusicVolume", {Variable::ofFloat(-1.0f)});
    EXPECT_FLOAT_EQ(0.0f, _game->musicVolume());
}

// AmbientSoundPlay / Stop and the ambient setters.

TEST_F(C04Test, ambient_sound_stop_and_play_switch_the_ambient_bed) {
    call("AmbientSoundSetDayVolume", {areaArg(), Variable::ofInt(60)});
    call("AmbientSoundStop", {areaArg()});
    EXPECT_FALSE(_area->ambientAudio().ambientSoundPlaying);
    call("AmbientSoundPlay", {areaArg()});
    EXPECT_TRUE(_area->ambientAudio().ambientSoundPlaying);
    call("AmbientSoundChangeDay", {areaArg(), Variable::ofInt(0)});
    EXPECT_EQ(0, _area->ambientAudio().ambientSoundDay);
    // Volumes outside 0-100 are ignored.
    call("AmbientSoundSetDayVolume", {areaArg(), Variable::ofInt(150)});
    EXPECT_EQ(60, _area->ambientAudio().ambientSoundDayVolume);
}

// A room's AmbientScale (are Rooms) scales upstream's area-wide ambient loop.
TEST_F(C04Test, the_leaders_room_scales_upstreams_area_ambient_loop) {
    startAreaMusic();
    call("AmbientSoundSetDayVolume", {areaArg(), Variable::ofInt(64)});
    auto &music = _game->areaMusic();
    EXPECT_FLOAT_EQ(1.0f, music.roomAmbientScale());
    EXPECT_FLOAT_EQ(64.0f / 127.0f, music.ambientGainScale()) << "upstream's volume";
    music.setRoomAmbientScale(0.25f);
    EXPECT_FLOAT_EQ(0.25f, music.roomAmbientScale());
    EXPECT_FLOAT_EQ(0.25f * 64.0f / 127.0f, music.ambientGainScale());
    music.setRoomAmbientScale(2.0f);
    EXPECT_FLOAT_EQ(1.0f, music.roomAmbientScale()) << "kept within 0..1";
}

// Battle music.

TEST_F(C04Test, battle_music_play_and_stop_switch_the_player_and_end_on_a_stinger) {
    startAreaMusic();
    EXPECT_EQ("mus_area_two", _game->areaMusic().playingResRef());
    call("MusicBattlePlay", {areaArg()});
    EXPECT_TRUE(_area->ambientAudio().battleMusicPlaying);
    EXPECT_TRUE(_game->areaMusic().battleOn());
    EXPECT_EQ("mus_bat_three", _game->areaMusic().playingResRef());
    EXPECT_EQ(0, _game->areaMusic().stingersPlayed());

    call("MusicBattleStop", {areaArg()});
    EXPECT_FALSE(_game->areaMusic().battleOn());
    EXPECT_EQ("mus_area_two", _game->areaMusic().playingResRef());
    EXPECT_EQ(1, _game->areaMusic().stingersPlayed());
    EXPECT_EQ("mus_sting_three", _game->areaMusic().lastStinger());
}

// Battle music that ends fades out and the background music waits for the
// area's music delay: in between nothing sounds, and the player does not
// report the battle track as playing.
TEST_F(C04Test, after_battle_music_fades_out_no_track_is_reported_until_the_background_returns) {
    auto &mixer = _engine.audioModule().mixer();
    std::vector<std::shared_ptr<AudioSource>> music;
    ON_CALL(mixer, play(_, AudioType::Music, _, _, _, _, _, _))
        .WillByDefault(Invoke([&music](std::shared_ptr<AudioClip> clip, AudioType, std::optional<int>, float, bool, std::optional<glm::vec3>, std::optional<SoundDistances>, std::optional<float>) {
            auto source = std::make_shared<AudioSource>(std::move(clip));
            source->startPaused(); // counts as playing without a device
            music.push_back(source);
            return source;
        }));
    startAreaMusic();
    auto &player = _game->areaMusic();
    EXPECT_EQ("mus_area_two", player.playingResRef());

    // With the background track over, battle music starts at once (the mock
    // clock stands still, so no fade or countdown runs out by itself).
    music.back()->stop();
    call("MusicBattlePlay", {areaArg()});
    ASSERT_TRUE(player.battleOn());
    ASSERT_EQ("mus_bat_three", player.playingResRef());
    auto battle = music.back();

    call("MusicBattleStop", {areaArg()});
    EXPECT_FALSE(player.battleOn());
    EXPECT_EQ("mus_bat_three", player.playingResRef()) << "still fading out";

    battle->stop(); // the fade has ended
    player.update(0.0f);
    EXPECT_EQ("", player.playingResRef()) << "nothing sounds before the music delay has run";
}

// Playtest 2026-12-06: no music in the Taris Upper City cantina (tar_m02ae,
// MusicDelay 0). A source the mixer hands back without starting it (no voice
// for it) is a track that did not play: it is tried again after the retry
// delay, not on every other frame as a track that played and ended at once.
TEST_F(C04Test, a_track_the_mixer_does_not_start_waits_for_the_retry_delay_in_an_area_with_no_music_delay) {
    auto &mixer = _engine.audioModule().mixer();
    int asked = 0;
    std::shared_ptr<AudioSource> refused;
    ON_CALL(mixer, play(_, AudioType::Music, _, _, _, _, _, _))
        .WillByDefault(Invoke([&](std::shared_ptr<AudioClip> clip, AudioType, std::optional<int>, float, bool, std::optional<glm::vec3>, std::optional<SoundDistances>, std::optional<float>) {
            ++asked;
            refused = std::make_shared<AudioSource>(std::move(clip)); // never played
            return refused;
        }));
    _area->setMusicDelay(0);
    startAreaMusic();
    auto &player = _game->areaMusic();
    ASSERT_EQ(1, asked);
    EXPECT_FALSE(refused->isPlaying());

    for (int frame = 0; frame < 120; ++frame) {
        player.update(1.0f / 60.0f);
    }
    EXPECT_EQ(1, asked) << "two seconds of frames: not asked again before the retry delay";

    for (int second = 0; second < 9; ++second) {
        player.update(1.0f);
    }
    EXPECT_EQ(2, asked) << "asked again once the ten-second retry delay has run";
}

// The same area whose track does start keeps it: nothing asks for it again
// while it plays.
TEST_F(C04Test, a_track_that_plays_in_an_area_with_no_music_delay_is_not_restarted) {
    auto &mixer = _engine.audioModule().mixer();
    int asked = 0;
    std::shared_ptr<AudioSource> track;
    ON_CALL(mixer, play(_, AudioType::Music, _, _, _, _, _, _))
        .WillByDefault(Invoke([&](std::shared_ptr<AudioClip> clip, AudioType, std::optional<int>, float, bool, std::optional<glm::vec3>, std::optional<SoundDistances>, std::optional<float>) {
            ++asked;
            track = std::make_shared<AudioSource>(std::move(clip));
            track->startPaused(); // counts as playing without a device
            return track;
        }));
    _area->setMusicDelay(0);
    startAreaMusic();
    auto &player = _game->areaMusic();
    for (int frame = 0; frame < 120; ++frame) {
        player.update(1.0f / 60.0f);
    }
    EXPECT_EQ(1, asked);
    EXPECT_EQ("mus_area_two", player.playingResRef());

    // Once it ends it comes back after the delay of zero (a millisecond).
    track->stop();
    player.update(1.0f / 60.0f);
    player.update(1.0f / 60.0f);
    EXPECT_EQ(2, asked);
}

TEST_F(C04Test, combat_excitement_near_an_enemy_starts_battle_music_and_its_end_stops_it) {
    _engine.initCombatTables();
    startAreaMusic();
    auto leader = addLeader();
    auto enemy = addCreature(Faction::Hostile1, glm::vec3(10.0f, 0.0f, 0.0f));
    leader->setObjectSeen(enemy, true);

    leader->setExcitedState(1);
    EXPECT_TRUE(_area->ambientAudio().battleMusicPlaying);
    EXPECT_TRUE(_game->areaMusic().battleOn());
    EXPECT_EQ("mus_bat_three", _game->areaMusic().playingResRef());

    // A creature's update covers its own clock's time since the last one
    // (upstream #556), so the world clock moves between updates.
    leader->update(0.0f);
    TestGameModule::advanceWorldTime(*_game, 9.0f);
    leader->update(9.0f);
    EXPECT_TRUE(_game->areaMusic().battleOn());
    // The excitement runs out ten seconds on: battle music ends on a stinger.
    TestGameModule::advanceWorldTime(*_game, 1.0f);
    leader->update(1.0f);
    EXPECT_FALSE(_area->ambientAudio().battleMusicPlaying);
    EXPECT_FALSE(_game->areaMusic().battleOn());
    EXPECT_EQ("mus_area_two", _game->areaMusic().playingResRef());
    EXPECT_EQ(1, _game->areaMusic().stingersPlayed());
}

TEST_F(C04Test, no_battle_music_without_an_enemy_within_30m_or_for_one_outside_the_party) {
    _engine.initCombatTables();
    startAreaMusic();
    auto leader = addLeader();
    auto farEnemy = addCreature(Faction::Hostile1, glm::vec3(40.0f, 0.0f, 0.0f));
    leader->setObjectSeen(farEnemy, true);
    leader->setExcitedState(1);
    EXPECT_FALSE(_area->ambientAudio().battleMusicPlaying);

    auto stranger = addCreature(Faction::Friendly1, glm::vec3(35.0f, 0.0f, 0.0f));
    stranger->setObjectSeen(farEnemy, true);
    stranger->setExcitedState(1);
    EXPECT_FALSE(_area->ambientAudio().battleMusicPlaying);
    EXPECT_FALSE(_game->areaMusic().battleOn());
}

// The stinger that ends battle music is upstream's in K1 as in K2 (K1's
// ambientmusic.2da has stinger1), so k2_content_in_k1 does not gate it:
// toggle off is upstream, and on adds nothing to it.
TEST_F(C04Test, the_battle_stinger_plays_in_k1_with_k2_content_in_k1_off_and_on) {
    for (bool on : {false, true}) {
        _game->userSettings().setBool("content.k2_content_in_k1", on);
        _game->refreshContentToggles();
        startAreaMusic();
        int before = _game->areaMusic().stingersPlayed();
        call("MusicBattlePlay", {areaArg()});
        call("MusicBattleStop", {areaArg()});
        EXPECT_EQ(before + 1, _game->areaMusic().stingersPlayed()) << "k2_content_in_k1 " << on;
        EXPECT_EQ("mus_sting_three", _game->areaMusic().lastStinger());
    }
}

// Sound objects.

TEST_F(C04Test, sound_object_setters_and_getters) {
    auto sound = newSound(0.1f, 0);
    auto arg = Variable::ofObject(sound->id());
    EXPECT_FLOAT_EQ(0.1f, call("SoundObjectGetPitchVariance", {arg}).floatValue);

    call("SoundObjectSetVolume", {arg, Variable::ofInt(200)});
    EXPECT_EQ(127, call("SoundObjectGetVolume", {arg}).intValue);
    call("SoundObjectSetVolume", {arg, Variable::ofInt(-5)});
    EXPECT_EQ(0, sound->volume());

    call("SoundObjectSetFixedVariance", {arg, Variable::ofFloat(1.5f)});
    EXPECT_FLOAT_EQ(1.5f, call("SoundObjectGetFixedVariance", {arg}).floatValue);
    EXPECT_FLOAT_EQ(1.5f, sound->basePitch());
    // Out of the audio layer's range: the recorded rate.
    call("SoundObjectSetFixedVariance", {arg, Variable::ofFloat(0.0f)});
    EXPECT_FLOAT_EQ(1.0f, sound->basePitch());

    call("SoundObjectSetPitchVariance", {arg, Variable::ofFloat(0.3f)});
    EXPECT_FLOAT_EQ(0.3f, sound->pitchVariation());
}

TEST_F(C04Test, sound_object_getters_answer_zero_for_other_objects) {
    auto creature = _game->newCreature();
    EXPECT_FLOAT_EQ(0.0f, call("SoundObjectGetPitchVariance", {Variable::ofObject(creature->id())}).floatValue);
    EXPECT_EQ(0, call("SoundObjectGetVolume", {Variable::ofObject(creature->id())}).intValue);
}

// Upstream's fade (edcd2be87): the sound plays on while it fades, and stops
// when the fade is over.
TEST_F(C04Test, sound_object_fade_and_stop_stops_when_the_fade_is_over) {
    auto sound = newSound(0.0f, 0);
    ASSERT_TRUE(sound->isActive());
    call("SoundObjectFadeAndStop", {Variable::ofObject(sound->id()), Variable::ofFloat(1.5f)});
    EXPECT_TRUE(sound->isActive());
    EXPECT_TRUE(sound->isFading());
    sound->advanceFade(1.5f);
    EXPECT_FALSE(sound->isActive());
}

// Upstream plays a sound only once the scene has told it is audible.
TEST_F(C04Test, sound_variance_draws_from_the_cosmetic_stream_only) {
    // Upstream draws the variance only for a sound whose clip loads.
    EXPECT_CALL(_engine.resourceModule().audioClips(), get("as_test")).WillRepeatedly(Return(std::make_shared<AudioClip>()));
    auto sound = newSound(0.2f, 10);
    auto node = std::dynamic_pointer_cast<scene::SoundSceneNode>(sound->sceneNode());
    ASSERT_TRUE(node);
    node->setAudible(true);
    uint64_t gameplayBefore = gameplayRandom().draws();
    uint64_t cosmeticBefore = cosmeticRandom().draws();
    sound->update(0.1f);
    EXPECT_EQ(gameplayBefore, gameplayRandom().draws());
    EXPECT_LT(cosmeticBefore, cosmeticRandom().draws());
}

// PlaySound.

TEST_F(C04Test, play_sound_plays_once_at_the_caller) {
    auto &clips = _engine.resourceModule().audioClips();
    auto clip = std::make_shared<AudioClip>();
    EXPECT_CALL(clips, get("cs_puzzledone")).WillRepeatedly(Return(clip));
    auto &mixer = _engine.audioModule().mixer();
    auto creature = addCreature(Faction::Friendly1, glm::vec3(1.0f, 2.0f, 3.0f));
    // Upstream (#477): the sound is queued as the creature's action, and plays
    // once the action runs.
    call("PlaySound", {Variable::ofString("cs_puzzledone")}, creature);
    EXPECT_EQ(1u, creature->actions().size());
    Mock::VerifyAndClearExpectations(&mixer);

    // Areas and the module have no place in the world: silent.
    EXPECT_CALL(mixer, play(_, _, _, _, _, _, _, _)).Times(0);
    call("PlaySound", {Variable::ofString("cs_puzzledone")}, _area);
}

// DuplicateHeadAppearance.

TEST_F(C04Test, duplicate_head_appearance_copies_the_head_row) {
    auto &twoDas = _engine.resourceModule().twoDas();
    ON_CALL(twoDas, get("appearance")).WillByDefault(Return(makeTable(
        {"label", "normalhead"},
        {{"a", "5"}, {"b", "12"}})));
    auto revan = _game->newCreature();
    auto pc = _game->newCreature();
    pc->setAppearance(1);
    EXPECT_EQ(0 + 5, revan->headRow());
    call("DuplicateHeadAppearance", {Variable::ofObject(revan->id()), Variable::ofObject(pc->id())});
    EXPECT_EQ(12, revan->headRow());
}

// PlayRoomAnimation, PlayVisualAreaEffect.

TEST_F(C04Test, play_room_animation_on_an_unknown_room_does_nothing) {
    EXPECT_FALSE(_area->playRoomAnimation("m12aa_01q", 1));
    EXPECT_NO_THROW(call("PlayRoomAnimation", {Variable::ofString("m12aa_01q"), Variable::ofInt(1)}));
}

TEST_F(C04Test, play_visual_area_effect_applies_at_the_location) {
    auto location = std::make_shared<Location>(glm::vec3(1.0f, 2.0f, 0.0f), 0.0f);
    EXPECT_NO_THROW(call("PlayVisualAreaEffect", {Variable::ofInt(1016), Variable::ofLocation(location)}));
}

namespace {

class SlowAreaAudioClips : public IAudioClips {
public:
    void clear() override {}

    std::shared_ptr<AudioClip> get(const std::string &key) override {
        ++synchronousGets;
        return clipOf(key);
    }

    std::shared_ptr<AudioClip> getInBackground(const std::string &key, bool &pending) override {
        ++backgroundAsks;
        auto left = asksLeft.find(key);
        if (left != asksLeft.end() && left->second > 0) {
            --left->second;
            pending = true;
            return nullptr;
        }
        pending = false;
        return clipOf(key);
    }

    bool hasMp3(const std::string &) override { return false; }

    std::shared_ptr<AudioClip> clipOf(const std::string &key) {
        auto &clip = clips[key];
        if (!clip) {
            clip = std::make_shared<AudioClip>();
        }
        return clip;
    }

    std::map<std::string, int> asksLeft;
    std::map<std::string, std::shared_ptr<AudioClip>> clips;
    int synchronousGets {0};
    int backgroundAsks {0};
};

struct AsyncAreaMusicServices {
    ResourceServices resource;
    ServicesView view;

    AsyncAreaMusicServices(ServicesView &base, IAudioClips &clips) :
        resource(
            base.resource.gffs,
            base.resource.resources,
            base.resource.replacements,
            base.resource.strings,
            base.resource.twoDas,
            base.resource.scripts,
            base.resource.movies,
            clips,
            base.resource.cursors,
            base.resource.fonts,
            base.resource.lips,
            base.resource.models,
            base.resource.textures,
            base.resource.walkmeshes,
            base.resource.dialogs,
            base.resource.layouts,
            base.resource.paths,
            base.resource.soundSets,
            base.resource.visibilities,
            base.resource.ltrs,
            base.resource.shaders,
            base.resource.director),
        view(
            base.game,
            base.movie,
            base.audio,
            base.graphics,
            base.scene,
            base.gui,
            base.script,
            resource,
            base.system) {
    }
};

} // namespace

TEST_F(C04Test, area_music_player_starts_async_clips_when_ready_without_synchronous_decode) {
    SlowAreaAudioClips clips;
    clips.asksLeft["mus_area_two"] = 2;
    clips.asksLeft["al_en_zero"] = 2;
    clips.asksLeft["mus_bat_three"] = 1;
    clips.asksLeft["mus_sting_three"] = 1;
    clips.asksLeft["mus_dlg_theme"] = 1;

    AsyncAreaMusicServices services(_engine.services(), clips);
    AreaMusicPlayer player(services.view);
    player.init(false);

    struct PlayedClip {
        std::shared_ptr<AudioClip> clip;
        AudioType type;
        std::shared_ptr<AudioSource> source;
    };
    std::vector<PlayedClip> played;
    auto &mixer = _engine.audioModule().mixer();
    ON_CALL(mixer, play(_, _, _, _, _, _, _, _))
        .WillByDefault(Invoke([&played](std::shared_ptr<AudioClip> clip, AudioType type, std::optional<int>, float, bool, std::optional<glm::vec3>, std::optional<SoundDistances>, std::optional<float>) {
            auto source = std::make_shared<AudioSource>(clip);
            source->startPaused();
            played.push_back(PlayedClip {std::move(clip), type, source});
            return source;
        }));

    _area->setMusicDayTrack(2, false);
    _area->setBattleMusicTrack(3);
    _area->setAmbientSoundDayTrack(0);
    _area->playMusic(true);
    _area->playBattleMusic(false);
    _area->playAmbientSound(true);

    player.load(_area);
    player.start();
    EXPECT_EQ(0, clips.synchronousGets);
    EXPECT_TRUE(played.empty()) << "neither music nor ambient plays while decoding";
    EXPECT_EQ("mus_area_two", player.playingResRef());

    player.update(1.0f / 60.0f);
    EXPECT_TRUE(played.empty()) << "still waiting on background decode";

    player.update(1.0f / 60.0f);
    ASSERT_EQ(2u, played.size());
    EXPECT_EQ(clips.clips["al_en_zero"], played[0].clip);
    EXPECT_EQ(AudioType::Sound, played[0].type);
    EXPECT_EQ(clips.clips["mus_area_two"], played[1].clip);
    EXPECT_EQ(AudioType::Music, played[1].type);

    // Dialog ambient track decodes off the main thread too.
    player.playDialogAmbientTrack("mus_dlg_theme");
    EXPECT_EQ(2u, played.size());
    player.update(1.0f / 60.0f);
    ASSERT_EQ(3u, played.size());
    EXPECT_EQ(clips.clips["mus_dlg_theme"], played[2].clip);

    // Battle track and stinger decode asynchronously.
    played[1].source->stop();
    player.playBattleMusic(*_area, true);
    EXPECT_EQ(3u, played.size());
    player.update(1.0f / 60.0f);
    ASSERT_EQ(4u, played.size());
    EXPECT_EQ(clips.clips["mus_bat_three"], played[3].clip);

    // Stopping battle music while it plays fades it out and queues the stinger
    // asynchronously; background music waits for the fade.
    player.playBattleMusic(*_area, false);
    EXPECT_EQ(4u, played.size()) << "stinger still decoding";
    player.update(1.0f / 60.0f);
    ASSERT_EQ(5u, played.size());
    EXPECT_EQ(clips.clips["mus_sting_three"], played[4].clip);
    EXPECT_EQ(0, clips.synchronousGets);
}

TEST_F(C04Test, area_music_player_supersedes_and_cancels_pending_async_tracks_cleanly) {
    SlowAreaAudioClips clips;
    AsyncAreaMusicServices services(_engine.services(), clips);

    std::vector<std::shared_ptr<AudioClip>> playedClips;
    auto &mixer = _engine.audioModule().mixer();
    ON_CALL(mixer, play(_, _, _, _, _, _, _, _))
        .WillByDefault(Invoke([&playedClips](std::shared_ptr<AudioClip> clip, AudioType, std::optional<int>, float, bool, std::optional<glm::vec3>, std::optional<SoundDistances>, std::optional<float>) {
            playedClips.push_back(clip);
            auto source = std::make_shared<AudioSource>(std::move(clip));
            source->startPaused();
            return source;
        }));

    // Superseding a pending background track with battle music cancels the
    // background track so only the battle track starts.
    {
        AreaMusicPlayer player(services.view);
        player.init(false);
        clips.asksLeft["mus_area_two"] = 3;
        clips.asksLeft["mus_bat_three"] = 1;
        _area->setMusicDayTrack(2, false);
        _area->setBattleMusicTrack(3);
        _area->playMusic(true);
        _area->playBattleMusic(false);
        _area->playAmbientSound(false);

        player.load(_area);
        player.start();
        EXPECT_TRUE(playedClips.empty());

        player.playBattleMusic(*_area, true);
        EXPECT_EQ("mus_bat_three", player.playingResRef());
        for (int i = 0; i < 4; ++i) {
            player.update(1.0f / 60.0f);
        }
        ASSERT_EQ(1u, playedClips.size());
        EXPECT_EQ(clips.clips["mus_bat_three"], playedClips[0]);
        EXPECT_EQ(0u, clips.clips.count("mus_area_two")) << "superseded track never started";
    }

    // Stopping sounds and fading dialog ambient before decodes finish cancels
    // all pending clips so nothing pops in later.
    {
        AreaMusicPlayer player(services.view);
        player.init(false);
        playedClips.clear();
        clips.asksLeft["mus_area_two"] = 1;
        clips.asksLeft["al_en_zero"] = 1;
        clips.asksLeft["mus_dlg_cancel"] = 1;
        _area->setAmbientSoundDayTrack(0);
        _area->playMusic(true);
        _area->playBattleMusic(false);
        _area->playAmbientSound(true);

        player.load(_area);
        player.start();
        player.playDialogAmbientTrack("mus_dlg_cancel");
        player.stopSounds();
        player.fadeDialogAmbientTrack();
        EXPECT_EQ("", player.playingResRef());
        for (int i = 0; i < 3; ++i) {
            player.update(1.0f / 60.0f);
        }
        EXPECT_TRUE(playedClips.empty());
    }

    // While all sounds are paused (clockRuns == false), a ready music clip
    // waits until the clock resumes.
    {
        AreaMusicPlayer player(services.view);
        player.init(false);
        clips.asksLeft["mus_area_two"] = 1;
        _area->playMusic(true);
        _area->playAmbientSound(false);
        player.load(_area);
        player.start();
        player.update(1.0f / 60.0f, /*clockRuns=*/false);
        EXPECT_TRUE(playedClips.empty()) << "music stays held while paused";
        player.update(1.0f / 60.0f, /*clockRuns=*/true);
        ASSERT_EQ(1u, playedClips.size());
        EXPECT_EQ(clips.clips["mus_area_two"], playedClips[0]);
        EXPECT_EQ(0, clips.synchronousGets);
    }
}
