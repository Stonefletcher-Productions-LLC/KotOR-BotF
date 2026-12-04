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

// Player settings at startup: every built-in default and every saved value
// reaches the running options exactly as the options screens' own change
// handler (set the key, then applyUserSettings) puts it there.

#include <gmock/gmock.h>
#include <gtest/gtest.h>

#include <functional>
#include <set>

#include "../fixtures/engine.h"
#include "../fixtures/game.h"
#include "../fixtures/scene.h"

#include "reone/game/game.h"
#include "reone/game/gui/optionspanels.h"
#include "reone/game/options.h"
#include "reone/game/usersettings.h"
#include "reone/graphics/preset.h"

using namespace reone;
using namespace reone::game;
using namespace reone::resource;
using namespace testing;

namespace {

class StartupSettingsTest : public Test {
protected:
    void SetUp() override {
        _engine.init();
        // Launch values as the command line leaves them: everything off.
        _engine.options().game.smartCompanions = false;
        _engine.options().graphics.grass = false;
        _engine.options().graphics.shadows = false;
        _game = std::make_unique<Game>(GameID::KotOR, std::filesystem::path {}, _engine.options(), _engine.services(), _console);
    }

    /** Startup: no settings file, the built-in defaults. */
    void startUp() { _game->applyUserSettings(false); }

    GameOptions &gameOptions() { return _engine.options().game; }
    graphics::GraphicsOptions &gfx() { return _engine.options().graphics; }
    audio::AudioOptions &audio() { return _engine.options().audio; }

    TestEngine _engine;
    StubConsole _console;
    std::unique_ptr<Game> _game;
};

} // namespace

TEST_F(StartupSettingsTest, gameplay_defaults_apply_at_startup) {
    ASSERT_FALSE(gameOptions().smartCompanions);
    startUp();
    EXPECT_TRUE(gameOptions().smartCompanions); // "better companion movement"
    EXPECT_TRUE(_game->userSettings().getBool(kSmartCompanionsSetting, false));
}

TEST_F(StartupSettingsTest, a_saved_gameplay_value_beats_the_default_at_startup) {
    _game->userSettings().setBool(kSmartCompanionsSetting, false);
    startUp();
    EXPECT_FALSE(gameOptions().smartCompanions);
    _game->userSettings().setBool(kSmartCompanionsSetting, true);
    startUp();
    EXPECT_TRUE(gameOptions().smartCompanions);
}

TEST_F(StartupSettingsTest, startup_equals_toggling_every_gameplay_option) {
    startUp();
    bool atStartup = gameOptions().smartCompanions;
    // The options page: toggle off, toggle on.
    _game->userSettings().setBool(kSmartCompanionsSetting, false);
    _game->applyUserSettings(false);
    EXPECT_FALSE(gameOptions().smartCompanions);
    _game->userSettings().setBool(kSmartCompanionsSetting, true);
    _game->applyUserSettings(false);
    EXPECT_EQ(atStartup, gameOptions().smartCompanions);
}

TEST_F(StartupSettingsTest, graphics_defaults_apply_at_startup) {
    startUp();
    const auto &defaults = UserSettings::builtinDefaults();
    auto on = [&](const char *key) { return defaults.at(key) == "1"; };
    EXPECT_EQ(on("optgraphicsadv.CB_BLOOM"), gfx().bloom);
    EXPECT_EQ(on("optgraphicsadv.CB_AMBIENTOCC"), gfx().gtao);
    EXPECT_EQ(on("optgraphicsadv.CB_SOFTSHADOWS"), gfx().softShadows);
    EXPECT_EQ(on("optgraphicsadv.CB_SHARPEN"), gfx().sharpen);
    EXPECT_EQ(2, static_cast<int>(graphics::antiAliasing(gfx())));
    for (const auto &toggle : graphics::graphicsFeatureToggles()) {
        std::string key = std::string("optgraphicsadv.") + toggle.settingTag;
        ASSERT_TRUE(defaults.count(key)) << key << " has no built-in default";
        EXPECT_EQ(on(key.c_str()), gfx().*toggle.field) << key;
    }
}

TEST_F(StartupSettingsTest, saved_graphics_values_apply_at_startup_as_if_toggled) {
    auto &settings = _game->userSettings();
    settings.setBool("optgraphics.CB_GRASS", true);
    settings.setBool("optgraphics.CB_SHADOWS", true);
    settings.setBool(kGraphicsBloomSetting, false);
    settings.setInt(kGraphicsAntiAliasingSetting, 1);
    startUp();
    EXPECT_TRUE(gfx().grass);
    EXPECT_TRUE(gfx().shadows);
    EXPECT_FALSE(gfx().bloom);
    EXPECT_EQ(1, static_cast<int>(graphics::antiAliasing(gfx())));
}

TEST_F(StartupSettingsTest, audio_defaults_apply_at_startup) {
    startUp();
    EXPECT_EQ(39, audio().musicVolume);
    EXPECT_EQ(89, audio().voiceVolume);
    EXPECT_EQ(60, audio().soundVolume);
    EXPECT_EQ(62, audio().movieVolume);
}

TEST_F(StartupSettingsTest, saved_audio_values_apply_at_startup_and_are_clamped) {
    auto &settings = _game->userSettings();
    settings.setInt("audio.music", 10);
    settings.setInt("audio.voice", 250);
    startUp();
    EXPECT_EQ(10, audio().musicVolume);
    EXPECT_EQ(100, audio().voiceVolume);
    EXPECT_EQ(60, audio().soundVolume); // untouched: still the default
}

void reone::game::TestGameModule::loadUserSettings(Game &game) {
    game.loadUserSettings();
}

// Review 2026-12-03 (B1): the check boxes upstream keeps in its configuration
// show and set upstream's options; they set nothing of ours before.
TEST_F(StartupSettingsTest, upstream_option_boxes_show_and_set_upstream_s_options) {
    NiceMock<scene::MockSceneGraph> graph;
    ON_CALL(_engine.sceneModule().graphs(), get(_)).WillByDefault(ReturnRef(graph));
    struct Box {
        const char *stem;
        const char *tag;
        std::function<bool()> option;
    };
    const std::vector<Box> boxes {
        {"optgameplay", "CB_AUTOSAVE", [this]() { return _game->autoSave(); }},
        {"optgameplay", "CB_REVERSE", [this]() { return _game->reverseMinigameYAxis(); }},
        {"optgameplay", "CB_REVERSE_INGAME", [this]() { return _game->reverseInGameYAxis(); }},
        {"optgameplay", "CB_DISABLEMOVE", [this]() { return _game->combatMovement(); }},
        {"optmouse", "CB_REVBUTTONS", [this]() { return _game->options().game.mouse.reverseButtons; }},
        {"optgraphics", "CB_FORCESPEED", [this]() { return _game->forceSpeed(); }},
        {"optsoundadv", "CB_FORCESOFTWARE", [this]() { return _game->options().audio.forceSoftware; }},
    };
    for (const auto &box : boxes) {
        for (bool on : {true, false, true}) {
            ASSERT_TRUE(writeUpstreamToggle(*_game, box.stem, box.tag, on)) << box.tag;
            EXPECT_EQ(on, box.option()) << box.tag;
            EXPECT_EQ(std::optional<bool>(on), upstreamToggle(*_game, box.stem, box.tag)) << box.tag << " shows the option";
        }
        EXPECT_TRUE(upstreamToggleDefault(box.stem, box.tag).has_value()) << box.tag;
    }
    // K2's panels share K1's stems; a box of our settings is not upstream's.
    EXPECT_FALSE(upstreamToggle(*_game, "optgraphicsadv", "CB_BLOOM").has_value());
    EXPECT_FALSE(writeUpstreamToggle(*_game, "optgameplay", "CB_SMARTCOMPANIONS", true));
    EXPECT_EQ(std::optional<bool>(true), upstreamToggleDefault("optgameplay", "CB_AUTOSAVE"));
    EXPECT_EQ(std::optional<bool>(false), upstreamToggleDefault("optmouse", "CB_REVBUTTONS"));
}

// C: an option given on the command line wins over the settings file and the
// built-in defaults for the run (--aa taa came up as SMAA, --ssgi 1 as off),
// while one not given keeps them; the file keeps its own value, and a change
// on an options page wins again.
TEST_F(StartupSettingsTest, a_command_line_option_beats_the_settings_file_and_the_defaults) {
    graphics::setAntiAliasing(gfx(), graphics::AntiAliasing::TAA);
    gfx().ssgi = true;
    gfx().vignette = false;
    gameOptions().commandLineOptions = {"aa", "ssgi", "musicvol"};
    audio().musicVolume = 7;
    auto &settings = _game->userSettings();
    settings.setInt(kGraphicsAntiAliasingSetting, 2); // the file: SMAA

    TestGameModule::loadUserSettings(*_game);

    EXPECT_EQ(graphics::AntiAliasing::TAA, graphics::antiAliasing(gfx()));
    EXPECT_TRUE(gfx().ssgi) << "over the built-in default (off)";
    EXPECT_EQ(7, audio().musicVolume);
    EXPECT_TRUE(gfx().vignette) << "not given: the built-in default (on) as before";
    EXPECT_EQ("2", settings.values().at(kGraphicsAntiAliasingSetting)) << "the file keeps its value";
    EXPECT_FALSE(settings.has(graphicsFeatureSetting("CB_SSGI"))) << "nothing written for it";

    // The player picks FXAA on the options page.
    settings.setInt(kGraphicsAntiAliasingSetting, 1);
    _game->applyUserSettings(false);
    EXPECT_EQ(graphics::AntiAliasing::FXAA, graphics::antiAliasing(gfx()));
    EXPECT_TRUE(gfx().ssgi);
}

TEST(CommandLineSettingKeys, map_each_flag_to_the_setting_it_overrides) {
    auto keys = commandLineSettingKeys({"smaa", "taa", "grass", "game", "width"});
    EXPECT_EQ((std::set<std::string> {kGraphicsAntiAliasingSetting, "optgraphics.CB_GRASS"}), keys);
    auto enhanced = commandLineSettingKeys({"enhanced"});
    EXPECT_TRUE(enhanced.count(kGraphicsBloomSetting));
    EXPECT_TRUE(enhanced.count(kGraphicsAntiAliasingSetting));
    for (const auto &toggle : graphics::graphicsFeatureToggles()) {
        EXPECT_TRUE(enhanced.count(graphicsFeatureSetting(toggle.settingTag))) << toggle.name;
    }
    EXPECT_EQ(1u, commandLineSettingKeys({"vignette"}).count(graphicsFeatureSetting("CB_VIGNETTE")));
}
