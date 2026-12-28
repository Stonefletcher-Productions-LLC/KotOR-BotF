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

#include "reone/game/game.h"

#include "reone/game/pathfinder.h"
#include "reone/game/autolevel.h"
#include "reone/input/focus.h"

#include "reone/game/coopsession.h"
#include "reone/game/savedgame.h"
#include "reone/game/savedruntime.h"

#include <algorithm>
#include <array>
#include <cassert>
#include <cctype>
#include <cmath>
#include <exception>
#include <limits>
#include <numeric>
#include <optional>
#include <set>

#include <chrono>
#include <thread>

#include <boost/algorithm/string/case_conv.hpp>
#include <boost/algorithm/string/predicate.hpp>
#include <imgui.h>
#include "reone/game/minigame.h"
#include "reone/game/object/minigameobject.h"
#include "reone/graphics/mesh.h"
#include "reone/graphics/modelnode.h"

#include "reone/audio/context.h"
#include "reone/audio/di/services.h"
#include "reone/audio/mixer.h"
#include "reone/game/action/attackobject.h"
#include "reone/game/action/castspellatobject.h"
#include "reone/game/action/startconversation.h"
#include "reone/game/action/usefeat.h"
#include "reone/game/action/useskill.h"
#include "reone/game/camerastyle.h"
#include "reone/game/combat.h"
#include "reone/game/d20/classes.h"
#include "reone/game/d20/races.h"
#include "reone/game/d20/spells.h"
#include "reone/game/debug.h"
#include "reone/game/di/services.h"
#include "reone/game/difficultyoptions.h"
#include "reone/game/effect/creaturestate.h"
#include "reone/game/effect/heal.h"
#include "reone/game/effect/healforcepoints.h"
#include "reone/game/effect/resurrection.h"
#include "reone/game/equipmentrules.h"
#include "reone/game/gui/chargen.h"
#include "reone/game/gui/computer.h"
#include "reone/game/gui/confirmpopup.h"
#include "reone/game/gui/container.h"
#include "reone/game/gui/conversation.h"
#include "reone/game/gui/crafting.h"
#include "reone/game/gui/credits.h"
#include "reone/game/gui/deathdisplay.h"
#include "reone/game/gui/dialog.h"
#include "reone/game/gui/galaxymap.h"
#include "reone/game/gui/hud.h"
#include "reone/game/gui/ingame.h"
#include "reone/game/gui/loadscreen.h"
#include "reone/game/gui/mainmenu.h"
#include "reone/game/gui/map.h"
#include "reone/game/gui/partyselect.h"
#include "reone/game/gui/pazaak.h"
#include "reone/game/gui/saveload.h"
#include "reone/game/gui/sounds.h"
#include "reone/game/gui/store.h"
#include "reone/game/location.h"
#include "reone/game/minigame.h"
#include "reone/game/object/area.h"
#include "reone/game/object/areaofeffect.h"
#include "reone/game/object/camera/animated.h"
#include "reone/game/object/camera/dialog.h"
#include "reone/game/object/camera/firstperson.h"
#include "reone/game/object/camera/static.h"
#include "reone/game/object/camera/thirdperson.h"
#include "reone/game/object/creature.h"
#include "reone/game/object/door.h"
#include "reone/game/object/encounter.h"
#include "reone/game/object/item.h"
#include "reone/game/object/minigameobject.h"
#include "reone/game/object/module.h"
#include "reone/game/object/placeable.h"
#include "reone/game/object/sound.h"
#include "reone/game/object/store.h"
#include "reone/game/object/trigger.h"
#include "reone/game/object/waypoint.h"
#include "reone/game/party.h"
#include "reone/game/returntrip.h"
#include "reone/game/player.h"
#include "reone/game/projectiles.h"
#include "reone/game/reputes.h"
#include "reone/game/room.h"
#include "reone/game/savedruntime.h"
#include "reone/game/gameclock.h"
#include "reone/game/savewidesnapshot.h"
#include "reone/game/script/routines.h"
#include "reone/game/d20/class.h"
#include "reone/game/d20/prestige.h"
#include "reone/resource/k2merge.h"
#include "reone/game/surfaces.h"
#include "reone/game/twodautil.h"
#include "reone/game/worldtime.h"
#include "reone/graphics/context.h"
#include "reone/graphics/grading.h"
#include "reone/graphics/di/services.h"
#include "reone/graphics/font.h"
#include "reone/graphics/format/tgawriter.h"
#include "reone/graphics/mesh.h"
#include "reone/graphics/meshregistry.h"
#include "reone/graphics/model.h"
#include "reone/graphics/modelnode.h"
#include "reone/graphics/renderbuffer.h"
#include "reone/graphics/shaderprogram.h"
#include "reone/graphics/shaderregistry.h"
#include "reone/graphics/texture.h"
#include "reone/graphics/textureutil.h"
#include "reone/graphics/texturewarmup.h"
#include "reone/graphics/uniforms.h"
#include "reone/gui/gui.h"
#include "reone/gui/guis.h"
#include "reone/movie/format/bikreader.h"
#include "reone/resource/2da.h"
#include "reone/game/object/camera.h"
#include "reone/resource/di/services.h"
#include "reone/resource/director.h"
#include "reone/resource/exception/notfound.h"
#include "reone/resource/format/erfreader.h"
#include "reone/resource/format/erfwriter.h"
#include "reone/resource/format/gffreader.h"
#include "reone/resource/format/gffwriter.h"
#include "reone/resource/parser/gff/git.h"
#include "reone/resource/parser/gff/gvt.h"
#include "reone/resource/parser/gff/nfo.h"
#include "reone/resource/provider/2das.h"
#include "reone/resource/provider/audioclips.h"
#include "reone/resource/provider/cursors.h"
#include "reone/resource/provider/dialogs.h"
#include "reone/resource/provider/fonts.h"
#include "reone/resource/provider/gffs.h"
#include "reone/resource/provider/layouts.h"
#include "reone/resource/provider/lips.h"
#include "reone/resource/provider/models.h"
#include "reone/resource/provider/movies.h"
#include "reone/resource/provider/paths.h"
#include "reone/resource/provider/scripts.h"
#include "reone/resource/provider/soundsets.h"
#include "reone/resource/provider/textures.h"
#include "reone/resource/provider/visibilities.h"
#include "reone/resource/provider/walkmeshes.h"
#include "reone/resource/resources.h"
#include "reone/resource/saveworkingstate.h"
#include "reone/resource/strings.h"
#include "reone/scene/di/services.h"
#include "reone/scene/drawdebug.h"
#include "reone/scene/graphs.h"
#include "reone/scene/interp.h"
#include "reone/scene/render/pipeline.h"
#include "reone/script/di/services.h"
#include "reone/system/frameperf.h"
#include "reone/system/binarywriter.h"
#include "reone/system/clock.h"
#include "reone/system/di/services.h"
#include "reone/system/exception/validation.h"
#include "reone/system/fileutil.h"
#include "reone/system/logutil.h"
#include "reone/system/memoryutil.h"
#include "reone/system/randomutil.h"
#include "reone/system/smallset.h"
#include "reone/system/stream/memoryinput.h"
#include "reone/system/threadutil.h"

using namespace reone::audio;
using namespace reone::graphics;
using namespace reone::gui;
using namespace reone::movie;
using namespace reone::resource;
using namespace reone::scene;
using namespace reone::script;

namespace reone {

namespace game {

Game::Game(
    resource::GameID gameId,
    std::filesystem::path path,
    OptionsView &options,
    ServicesView &services,
    IConsole &console,
    std::shared_ptr<PresentationPointer> pointer) :
    _gameId(gameId),
    _path(std::move(path)),
    _options(options),
    _services(services),
    _console(console),
    _party(*this),
    _combat(*this, services),
    _swoopRace(*this, services),
    _turret(*this, services),
    _journal(services.resource.gffs, services.resource.strings, services.resource.twoDas),
    _floatingText(*this, services),
    _areaMusic(services),
    _pointer(pointer ? std::move(pointer) : std::make_shared<PresentationPointer>(services.resource.cursors)) {
    initJournalNotifications();
    // TSL keeps combat lines in a list of their own.
    _messageLog.setCombatBufferEnabled(gameId == resource::GameID::TSL);
}

std::shared_ptr<Module> Game::newModule() {
    return newObject<Module>(*this, _services);
}

std::shared_ptr<Module> Game::newSavedModule() {
    // The module is not part of the serialized object graph, but it still
    // needs a live identity: authored OnLoad scripts run with the module
    // as OBJECT_SELF and may schedule commands back onto it.
    return newObject<Module>(*this, _services);
}

std::shared_ptr<Area> Game::newArea(std::string sceneName) {
    return newObject<Area>(std::move(sceneName), *this, _services);
}

std::shared_ptr<Creature> Game::newCreature(std::string sceneName) {
    return newObject<Creature>(std::move(sceneName), *this, _services);
}

std::shared_ptr<Creature> Game::newPresentationCreature(
    std::string sceneName) {
    auto creature = newPresentationObject<Creature>(
        std::move(sceneName), *this, _services);
    creature->setGoodEvil(kNeutralGoodEvil);
    return creature;
}

std::shared_ptr<Placeable> Game::newPlaceable(std::string sceneName) {
    return newObject<Placeable>(std::move(sceneName), *this, _services);
}

std::shared_ptr<Door> Game::newDoor(std::string sceneName) {
    return newObject<Door>(std::move(sceneName), *this, _services);
}

std::shared_ptr<Waypoint> Game::newWaypoint(std::string sceneName) {
    return newObject<Waypoint>(std::move(sceneName), *this, _services);
}

std::shared_ptr<Trigger> Game::newTrigger(std::string sceneName) {
    return newObject<Trigger>(std::move(sceneName), *this, _services);
}

std::shared_ptr<Sound> Game::newSound(std::string sceneName) {
    return newObject<Sound>(std::move(sceneName), *this, _services);
}

std::shared_ptr<AnimatedCamera> Game::newAnimatedCamera(std::string sceneName) {
    return newObject<AnimatedCamera>(std::move(sceneName), *this, _services);
}

std::shared_ptr<DialogCamera> Game::newDialogCamera(std::string sceneName) {
    return newObject<DialogCamera>(std::move(sceneName), *this, _services);
}

std::shared_ptr<FirstPersonCamera> Game::newFirstPersonCamera(float fovy, std::string sceneName) {
    return newObject<FirstPersonCamera>(fovy, std::move(sceneName), *this, _services);
}

std::shared_ptr<StaticCamera> Game::newStaticCamera(std::string sceneName) {
    return newObject<StaticCamera>(std::move(sceneName), *this, _services);
}

std::shared_ptr<ThirdPersonCamera> Game::newThirdPersonCamera(CameraStyle style, std::string sceneName) {
    return newObject<ThirdPersonCamera>(std::move(style), std::move(sceneName), *this, _services);
}

std::shared_ptr<AreaOfEffect> Game::newAreaOfEffect(std::string sceneName) {
    return newObject<AreaOfEffect>(std::move(sceneName), *this, _services);
}

std::shared_ptr<Encounter> Game::newEncounter(std::string sceneName) {
    return newObject<Encounter>(std::move(sceneName), *this, _services);
}

std::shared_ptr<Store> Game::newStore(std::string sceneName) {
    return newObject<Store>(std::move(sceneName), *this, _services);
}

bool Game::isAnimatedCutsceneShowing() const {
    return isConversationActive() && _conversation && _conversation->isAnimatedCutscene();
}

bool Game::isConversationSpeakerOrListener(const Object &object) const {
    return isConversationActive() && _conversation == _dialog.get() && _dialog->isSpeakerOrListener(object);
}

ModuleLoadContext resolveModuleLoadContext(
    bool initialSaveRestore,
    bool savedModuleSnapshot) {

    if (initialSaveRestore) {
        return savedModuleSnapshot
                   ? ModuleLoadContext::InitialSaveRestore
                   : ModuleLoadContext::InitialTemplateRestore;
    }
    return savedModuleSnapshot
               ? ModuleLoadContext::SavedModuleTransition
               : ModuleLoadContext::FreshModule;
}

bool restoresSavedWorld(ModuleLoadContext context) {
    return context == ModuleLoadContext::InitialSaveRestore ||
           context == ModuleLoadContext::SavedModuleTransition;
}

bool restoresSavedSession(ModuleLoadContext context) {
    return context == ModuleLoadContext::InitialTemplateRestore ||
           context == ModuleLoadContext::InitialSaveRestore;
}

bool preservesSavedPlacement(ModuleLoadContext context) {
    return context == ModuleLoadContext::InitialSaveRestore;
}

bool Game::bindEffectCreator(EffectInstance &effect) const {
    if (effect._runtimeSession &&
        *effect._runtimeSession != _runtimeSessionGeneration) {
        effect.creator.reset();
        for (auto &object : effect.objectParameterObjects) {
            object.reset();
        }
        return false;
    }
    const auto &serializedContext = effect.serializedReferenceContext;
    if (!effect._runtimeSession) {
        effect._runtimeSession = _runtimeSessionGeneration;
    }
    auto resolve = [this, &serializedContext](uint32_t id) {
        return serializedContext
                   ? resolveSerializedObjectReference(id, *serializedContext)
                   : getObjectById(id);
    };
    bool allBound = true;
    if (effect.creatorId != kSavedEffectInvalidObjectId &&
        effect.creatorId != kSavedRuntimeInvalidObjectId) {
        allBound = effect.bindCreator(resolve(effect.creatorId));
    }
    for (size_t index = 0; index < effect.objectParameters.size(); ++index) {
        uint32_t id = effect.objectParameters[index];
        if (id == kSavedEffectInvalidObjectId ||
            id == kSavedRuntimeInvalidObjectId) {
            continue;
        }
        allBound = effect.bindObjectParameter(index, resolve(id)) &&
                   allBound;
    }
    if (serializedContext) {
        // Object identities are stable: once bound, the creator and object
        // parameters are the identities of the objects they name, and a
        // reference with no object names none.
        auto rebase = [](uint32_t &id, const std::shared_ptr<Object> &object) {
            if (id == kSavedEffectInvalidObjectId || id == kSavedRuntimeInvalidObjectId) {
                return;
            }
            id = object ? object->id() : kSavedEffectInvalidObjectId;
        };
        rebase(effect.creatorId, effect.boundCreator());
        for (size_t index = 0; index < effect.objectParameters.size(); ++index) {
            rebase(effect.objectParameters[index], effect.boundObjectParameter(index));
        }
        effect.serializedReferenceContext.reset();
    }
    return allBound;
}

bool Game::bindSavedObjectReference(SavedObjectReference &reference) const {
    if (reference._runtimeSession && *reference._runtimeSession != _runtimeSessionGeneration) {
        reference._object.reset();
        return false;
    }
    if (reference.isInvalid() || reference.isRawValue()) {
        reference._object.reset();
        return false;
    }
    if (!reference._runtimeSession) {
        reference._runtimeSession = _runtimeSessionGeneration;
    }
    const auto &serializedContext = reference.serializedIdentityContext();
    const bool moduleGraphReference =
        serializedContext &&
        serializedContext->domain == SerializedIdentityDomain::ModuleGraph;
    if (moduleGraphReference && reference._savedGraph &&
        *reference._savedGraph != _savedGraphGeneration) {
        reference._object.reset();
        return false;
    }
    if (moduleGraphReference && !reference._savedGraph) {
        reference._savedGraph = _savedGraphGeneration;
    }

    auto object = serializedContext
                      ? resolveSerializedObjectReference(
                            reference.id, *serializedContext)
                      : getObjectById(reference.id);
    if (!object) {
        reference._object.reset();
        return false;
    }
    reference._object = object;
    return true;
}

std::shared_ptr<Object> Game::resolveSerializedObjectReference(
    uint32_t id,
    const SerializedIdentityContext &identityContext) const {
    switch (identityContext.domain) {
    case SerializedIdentityDomain::ModuleGraph:
        if (!_reservedSavedIdentityNamespace ||
            *_reservedSavedIdentityNamespace != identityContext.identityNamespace) {
            return nullptr;
        }
        return getObjectBySavedId(id);
    case SerializedIdentityDomain::Template:
        // ObjectId-shaped blueprint fields are not references into a live serialized graph.
        return nullptr;
    case SerializedIdentityDomain::DetachedRecord: {
        std::shared_ptr<Object> result;
        for (const auto &[_, candidate] : _objectById) {
            auto identity = candidate->serializedObjectIdentity();
            if (!identity || !(identity->context == identityContext) ||
                identity->id != id) {
                continue;
            }
            if (result && result.get() != candidate.get()) {
                throw ValidationException(
                    "Ambiguous detached-record object reference " +
                    identityContext.identityNamespace + ":" +
                    std::to_string(id));
            }
            result = candidate;
        }
        return result;
    }
    }
    return nullptr;
}

static constexpr char kDeveloperOverlayToggleHelp[] = "Ctrl+Shift+D";
static constexpr char kDeveloperTriggerToggleHelp[] = "Ctrl+Shift+T";
static constexpr char kDeveloperActorToggleHelp[] = "Ctrl+Shift+A";
static constexpr char kDeveloperActorLongToggleHelp[] = "Ctrl+Shift+L";
static constexpr char kDeveloperWatchToggleHelp[] = "Ctrl+Shift+W";
static constexpr float kDeveloperActorLabelDistance = 32.0f;

static std::shared_ptr<Gff> decodeSaveGff(std::optional<Resource> resource) {
    if (!resource) {
        return {};
    }
    MemoryInputStream stream(resource->data);
    GffReader reader(stream);
    reader.load();
    return reader.root();
}

static const char *screenName(Game::Screen screen) {
    switch (screen) {
    case Game::Screen::None:
        return "None";
    case Game::Screen::MainMenu:
        return "MainMenu";
    case Game::Screen::Options:
        return "Options";
    case Game::Screen::Loading:
        return "Loading";
    case Game::Screen::CharacterGeneration:
        return "CharacterGeneration";
    case Game::Screen::InGame:
        return "InGame";
    case Game::Screen::InGameMenu:
        return "InGameMenu";
    case Game::Screen::Conversation:
        return "Conversation";
    case Game::Screen::Container:
        return "Container";
    case Game::Screen::Store:
        return "Store";
    case Game::Screen::PartySelection:
        return "PartySelection";
    case Game::Screen::SaveLoad:
        return "SaveLoad";
    case Game::Screen::GalaxyMap:
        return "GalaxyMap";
    case Game::Screen::UpgradeSelection:
        return "UpgradeSelection";
    case Game::Screen::LabStation:
        return "LabStation";
    case Game::Screen::SwoopRace:
        return "SwoopRace";
    case Game::Screen::PazaakWager:
        return "PazaakWager";
    case Game::Screen::PazaakSetup:
        return "PazaakSetup";
    case Game::Screen::PazaakBoard:
        return "PazaakBoard";
    case Game::Screen::Upgrade:
        return "Upgrade";
    case Game::Screen::Credits:
        return "Credits";
    default:
        return "Unknown";
    }
}

// The menus and panels that pause the world while they are shown over a
// running module; levelling up is the only character generation with a
// module behind it. Their pause freezes the area: its scene stops animating,
// its animated camera included, and a conversation shown under them waits
// for them to close.
static bool pausesWorld(Game::Screen screen) {
    switch (screen) {
    case Game::Screen::CharacterGeneration:
    case Game::Screen::InGameMenu:
    case Game::Screen::Container:
    case Game::Screen::Store:
    case Game::Screen::PartySelection:
    case Game::Screen::SaveLoad:
    case Game::Screen::GalaxyMap:
    case Game::Screen::Upgrade:
    case Game::Screen::UpgradeSelection:
    case Game::Screen::LabStation:
        return true;
    default:
        return false;
    }
}

// The crafting stations, whose panels open over whatever is shown.
static bool isStationScreen(Game::Screen screen) {
    return screen == Game::Screen::UpgradeSelection || screen == Game::Screen::LabStation;
}

// The screens that leave the world running: play, a conversation, the death
// sequence, the turret, whose scripts are the module's, and pazaak.
static bool runsWorld(Game::Screen screen) {
    switch (screen) {
    case Game::Screen::InGame:
    case Game::Screen::Conversation:
    case Game::Screen::Death:
    case Game::Screen::SwoopRace:
    case Game::Screen::Turret:
    case Game::Screen::PazaakWager:
    case Game::Screen::PazaakSetup:
    case Game::Screen::PazaakBoard:
        return true;
    default:
        return false;
    }
}

// The screens that hold the input as menus: all but play, a conversation and
// the minigames.
static bool holdsInputAsMenu(Game::Screen screen) {
    switch (screen) {
    case Game::Screen::None:
    case Game::Screen::Loading:
    case Game::Screen::InGame:
    case Game::Screen::Conversation:
    case Game::Screen::SwoopRace:
    case Game::Screen::Turret:
        return false;
    default:
        return true;
    }
}

bool Game::holdsWorld() const {
    // A menu holds the world only while the world does not run under it: in
    // co-op, and by default (GameOptions::pauseInMenus off), it keeps running.
    return _paused || (pausesWorld(_screen) && !worldRunsOnScreen());
}

bool Game::isWorldFrozen() const {
    // The test that stops the scene's update roots (updateSceneGraph): the
    // pause, a time stop, or a screen that freezes the area behind it.
    return _paused || _timeStopped || pausesWorld(_screen);
}

// The menus over a module keep music, its stingers and the GUI's sounds
// playing; the player's pause also keeps area-wide ambients.
static const std::set<int> kMenuKeptSoundGroups {kStingerSoundGroup, kMusicSoundGroup, kGuiSoundGroup};
static const std::set<int> kPauseKeptSoundGroups {kStingerSoundGroup, kMusicSoundGroup, kGuiSoundGroup,
                                                  kAreaWideAmbientSoundGroup};

// The screens that pause the world's sounds as a menu over the module.
static bool isSoundPausingMenu(Game::Screen screen) {
    switch (screen) {
    case Game::Screen::InGameMenu:
    case Game::Screen::SaveLoad:
    case Game::Screen::PartySelection:
    case Game::Screen::GalaxyMap:
    case Game::Screen::CharacterGeneration:
    case Game::Screen::PazaakWager:
    case Game::Screen::PazaakSetup:
    case Game::Screen::PazaakBoard:
        return true;
    default:
        return false;
    }
}

// Writing a save pauses every sound, music included. A loading screen keeps
// music, its stingers and the GUI's sounds only when it has loading music,
// and otherwise pauses every sound too. Other sounds play as usual during a
// movie and with no module. In TSL a conversation plays on under the
// player's pause.
void Game::applySoundMode() {
    auto mode = SoundMode::Playing;
    if (_saveInProgress) {
        mode = SoundMode::AllPaused;
    } else if (_screen == Screen::Loading) {
        mode = _loadMusicResRef.empty() ? SoundMode::AllPaused : SoundMode::Menu;
    } else if (!_movie && _module) {
        if (isSoundPausingMenu(_screen)) {
            mode = SoundMode::Menu;
        } else if (isPausedAtFrameEnd() && (_screen != Screen::Conversation || !isTSL())) {
            // Sound pauses as soon as a pause is asked for.
            mode = SoundMode::PlayerPause;
        }
    }
    if (mode == _soundMode) {
        return;
    }
    liftSoundMode();
    switch (mode) {
    case SoundMode::Menu:
        _services.audio.mixer.pauseSources(kMenuKeptSoundGroups);
        break;
    case SoundMode::PlayerPause:
        _services.audio.mixer.pauseSources(kPauseKeptSoundGroups);
        break;
    case SoundMode::AllPaused:
        _services.audio.mixer.pauseSources({});
        break;
    case SoundMode::Playing:
        break;
    }
    _soundMode = mode;
}

void Game::liftSoundMode() {
    _services.audio.mixer.resumeSources();
    _soundMode = SoundMode::Playing;
}

bool Game::isNightTime() const {
    if (!_module) {
        return false;
    }
    const auto &info = _module->info();
    const int hour = static_cast<int>(worldTimeHour());
    if (info.dawnHour == info.duskHour || hour == info.dawnHour) {
        return false;
    }
    if (hour == info.duskHour) {
        return true;
    }
    if (info.dawnHour < info.duskHour) {
        return hour < info.dawnHour || hour > info.duskHour;
    }
    return hour >= info.duskHour && hour <= info.dawnHour;
}

void Game::setMusicVolume(float volume) {
    // The mixer scales the music group (upstream); the scale is kept for diagnostics.
    _musicVolumeScale = std::clamp(volume, 0.0f, 1.0f);
    _services.audio.mixer.setMusicVolume(_musicVolumeScale);
}

static pazaak::HandSelection randomPazaakHandSelection(const pazaak::SideDeck &) {
    std::array<size_t, pazaak::kSideDeckSize> indices;
    std::iota(indices.begin(), indices.end(), 0);
    for (size_t i = indices.size() - 1; i > 0; --i) {
        size_t swapIndex = static_cast<size_t>(randomInt(0, static_cast<int>(i)));
        std::swap(indices[i], indices[swapIndex]);
    }
    return {indices[0], indices[1], indices[2], indices[3]};
}

// Developer-only KotOR II showcase hand selection. The showcase side deck is
// built in a fixed order, so rotating the four-card window across sets exposes
// every supported card family during a single match while still obeying the
// ordinary ten-card side deck and four-card hand rules.
static PazaakSession::HandSelector showcasePazaakHandSelector() {
    auto set = std::make_shared<size_t>(0);
    return [set](const pazaak::SideDeck &) {
        static const std::array<pazaak::HandSelection, 3> windows {
            pazaak::HandSelection {0, 1, 2, 3},
            pazaak::HandSelection {4, 5, 6, 7},
            pazaak::HandSelection {8, 9, 0, 1},
        };
        pazaak::HandSelection selection = windows[*set % windows.size()];
        ++*set;
        return selection;
    };
}

static pazaak::MainDeck randomPazaakMainDeck() {
    std::vector<int> cards(pazaak::MainDeck::standardOrdered().cards());
    for (size_t i = cards.size() - 1; i > 0; --i) {
        size_t swapIndex = static_cast<size_t>(randomInt(0, static_cast<int>(i)));
        std::swap(cards[i], cards[swapIndex]);
    }
    return pazaak::MainDeck(std::move(cards));
}

// KotOR II owns five extra card types after the numbered ones. Their order
// follows the authored side-deck screen: Tiebreaker, Double, Flip 2&4, Flip 3&6
// and Value Change.
static std::optional<pazaak::CardDefinition> getPazaakCardDefinition(int cardId, bool tsl) {
    if (cardId < 0 || cardId >= (tsl ? 23 : 18)) {
        return std::nullopt;
    }
    if (cardId >= 18) {
        switch (cardId) {
        case 18:
            return pazaak::CardDefinition::tiebreaker();
        case 19:
            return pazaak::CardDefinition::doubleCard();
        case 20:
            return pazaak::CardDefinition::flipTwoFour();
        case 21:
            return pazaak::CardDefinition::flipThreeSix();
        default:
            return pazaak::CardDefinition::valueChange();
        }
    }
    int magnitude = cardId % 6 + 1;
    if (cardId < 6) {
        return pazaak::CardDefinition::fixedPositive(magnitude);
    }
    if (cardId < 12) {
        return pazaak::CardDefinition::fixedNegative(magnitude);
    }
    return pazaak::CardDefinition::signSelectable(magnitude);
}

// The card a pazaakdecks.2da cell names. The first character picks the kind:
// '-' and '*' for the negative and sign-selectable cards and, in KotOR II, '$'
// for Double and T, F and V (in either case) for Tiebreaker, the Flip cards
// (F1 is Flip 2&4, any other Flip 3&6) and Value Change. Any other first
// character is a positive card. The second character is the card's value.
static std::optional<pazaak::CardDefinition> parsePazaakDeckCard(
    const std::string &token, bool tsl) {

    const char kind = token.empty() ? '\0' : token[0];
    const char value = token.size() > 1 ? token[1] : '\0';
    int cardId = value - '1';
    if (kind == '-') {
        cardId = value - '1' + 6;
    } else if (kind == '*') {
        cardId = value - '1' + 12;
    } else if (tsl) {
        switch (kind) {
        case '$':
            cardId = 19;
            break;
        case 'T':
        case 't':
            cardId = 18;
            break;
        case 'F':
        case 'f':
            cardId = value == '1' ? 20 : 21;
            break;
        case 'V':
        case 'v':
            cardId = 22;
            break;
        default:
            break;
        }
    }
    return getPazaakCardDefinition(cardId, tsl);
}

// The opponent's side deck is a row's first ten columns; a negative row is a
// random one.
static std::optional<pazaak::SideDeck> loadPazaakOpponentDeck(
    const resource::TwoDA &decks,
    int row, bool tsl) {

    if (row < 0 && decks.getRowCount() > 0) {
        row = randomInt(0, decks.getRowCount() - 1);
    }
    if (row < 0 || row >= decks.getRowCount()) {
        return std::nullopt;
    }
    std::vector<pazaak::CardDefinition> cards;
    cards.reserve(pazaak::kSideDeckSize);
    for (size_t i = 0; i < pazaak::kSideDeckSize; ++i) {
        auto card = parsePazaakDeckCard(decks.getString(row, static_cast<int>(i)), tsl);
        if (!card) {
            return std::nullopt;
        }
        cards.push_back(*card);
    }
    return pazaak::SideDeck {
        cards[0], cards[1], cards[2], cards[3], cards[4],
        cards[5], cards[6], cards[7], cards[8], cards[9],
    };
}

static const char *cameraTypeName(CameraType type) {
    switch (type) {
    case CameraType::FirstPerson:
        return "FirstPerson";
    case CameraType::ThirdPerson:
        return "ThirdPerson";
    case CameraType::Static:
        return "Static";
    case CameraType::Animated:
        return "Animated";
    case CameraType::Dialog:
        return "Dialog";
    default:
        return "Unknown";
    }
}

static const char *objectTypeName(ObjectType type) {
    switch (type) {
    case ObjectType::Creature:
        return "creature";
    case ObjectType::Item:
        return "item";
    case ObjectType::Trigger:
        return "trigger";
    case ObjectType::Door:
        return "door";
    case ObjectType::Waypoint:
        return "waypoint";
    case ObjectType::Placeable:
        return "placeable";
    case ObjectType::Store:
        return "store";
    case ObjectType::Encounter:
        return "encounter";
    case ObjectType::Sound:
        return "sound";
    case ObjectType::Module:
        return "module";
    case ObjectType::Area:
        return "area";
    case ObjectType::Room:
        return "room";
    case ObjectType::Camera:
        return "camera";
    default:
        return "object";
    }
}

static bool isDeveloperOverlayChord(const input::KeyEvent &event) {
    bool control = (event.mod & input::KeyModifiers::control) != 0;
    bool shift = (event.mod & input::KeyModifiers::shift) != 0;
    return control && shift;
}

static const char *triggerDebugStateName(Trigger::DebugState state) {
    switch (state) {
    case Trigger::DebugState::Entered:
        return "enter";
    case Trigger::DebugState::Inside:
        return "inside";
    case Trigger::DebugState::Tested:
        return "tested";
    default:
        return "default";
    }
}

static int getDebugFaction(const std::shared_ptr<Object> &object) {
    if (!object) {
        return -1;
    }
    if (auto creature = dyn_cast<Creature>(object)) {
        return static_cast<int>(creature->faction());
    }
    if (auto door = dyn_cast<Door>(object)) {
        return static_cast<int>(door->faction());
    }
    if (auto placeable = dyn_cast<Placeable>(object)) {
        return static_cast<int>(placeable->faction());
    }
    return -1;
}

void Game::init() {
    // Co-op fork: our Keymap owns the key bindings (owner decision
    // 2026-11-08). reone.cfg's "Keybinds N" section only seeds it
    // (Game::loadUserSettings). The options keep upstream's defaults: the
    // keys its handlers react to once Keymap::translate has run.
    _options.game.activeKeybindsIndex = loadActiveKeybinds(_options.game.configurationPath, _options.game.activeKeybindsIndex);
    _options.game.autoPause = AutoPauseOptions::load(_options.game.configurationPath, isTSL());
    _options.game.feedback = FeedbackOptions::load(_options.game.configurationPath);
    _coopLogConsent = loadCoopLogConsent(coopLogConsentPath());
    // TSL stretches a border fill of the whole-extent style over its
    // control, keeps frames and fill art at their own size, stretches the
    // fills of its bar labels and mirrors its frames' side corners.
    gui::FillRules fillRules;
    fillRules.extentFills = isTSL();
    fillRules.unscaledArt = isTSL();
    fillRules.mirroredCorners = isTSL();
    if (isTSL()) {
        fillRules.stretchesFill = [](const gui::Control &control) {
            return control.type() == gui::ControlType::Label && control.tag().find("LBL_BAR") != std::string::npos;
        };
    }
    _services.gui.guis.setFillRules(std::move(fillRules));
    _services.gui.guis.setSmallFonts(_options.game.feedback.smallFonts);
    _services.gui.guis.tooltip().setEnabled(_options.game.feedback.tooltips);
    _options.game.clientDifficulty = loadDifficultyLevel(_options.game.configurationPath, _options.game.clientDifficulty);
    // The configuration names one of the levels the player can pick: any row
    // of the difficulty table but the last.
    if (_options.game.clientDifficulty < 0 || _options.game.clientDifficulty > _services.game.difficultyOptions.count() - 2) {
        throw ValidationException("Invalid difficulty level in configuration: " + std::to_string(_options.game.clientDifficulty));
    }
    _options.game.mouse = MouseOptions::load(_options.game.configurationPath);
    _options.game.gameplay = GameplayOptions::load(_options.game.configurationPath);
    _options.game.moviesShown = loadMoviesShown(_options.game.configurationPath);
    _options.game.unlockedPlanetSongs = loadUnlockedPlanetSongs(_options.game.configurationPath);
    _simClock.setTickRate(_options.game.tickRate);
    _tickGate = _options.game.tickGate;
    if (_options.graphics.headless || _tickGate) {
        // A headless or tick-gated (harness) run has nobody to close a
        // tutorial window or lift an autopause, and either pauses the world
        // until then (upstream's popups and autopause). Both stay off there;
        // the configuration file is not rewritten.
        _options.game.feedback.tutorialPopups = false;
        _options.game.autoPause = AutoPauseOptions {false, false, false, false, false, false};
        // Nor do the player's reversed mouse buttons (they would flip the
        // harness's scripted clicks) or brightness (its gamma pass would
        // shift the captures) apply there.
        _options.game.mouse.reverseButtons = false;
        _neutralGamma = true;
    }
    _options.game.gameCompleted = loadGameCompleted(_options.game.configurationPath, _options.game.gameCompleted);
    initConsole();
    initTables();
    loadTooltipPanel();
    resetGalaxyMap();
    initLocalServices();
    setSceneSurfaces();
    setCursorType(CursorType::Default);
    loadUserSettings();
    // The frame is drawn at the brightness's gamma, and the sound runs at the
    // EAX level asked for, as far as the device renders it (upstream; after
    // our user settings, so the audio options they set are the ones used).
    setBrightness(_options.game.brightness);
    setEAXLevel(_options.audio.eaxLevel);

    _moduleNames = _services.resource.director.moduleNames();
    _saveNames = _services.resource.director.saveNames();

    // No movie plays at start-up: the main menu opens, and its music starts,
    // at once.
    openMainMenu();
}

// The number of strings a dialogue token may give, strref1 to strref4.
static constexpr int kStringTokenStrRefCount = 4;
// How much louder than its table volume TSL plays the streamed music and the
// other creatures' chat.
static constexpr float kTslStreamedGroupBoost = 1.4f;

// The sound priority groups, by row. A blank priority is the first and a
// blank volume the loudest; the two distances replace the defaults only when
// both are given, and the playback variance is kept between 0 and 1. A blank
// maximum lets 255 play at once, and a blank interrupt interrupts. The fade
// time column is not read: nothing uses it.
static std::vector<audio::PriorityGroup> readPriorityGroups(resource::ITwoDAs &twoDas, bool tsl) {
    auto groups = getRequiredTwoDA(twoDas, "prioritygroups");
    std::vector<audio::PriorityGroup> priorityGroups;
    for (int row = 0; row < groups->getRowCount(); ++row) {
        audio::PriorityGroup group;
        if (auto priority = groups->getIntOpt(row, "priority")) {
            group.priority = *priority;
        }
        if (auto volume = groups->getIntOpt(row, tsl ? "volume_pc" : "volume")) {
            const bool boosted = tsl && (row == kMusicSoundGroup || row == kNonPlayerChatSoundGroup);
            group.volume = boosted ? static_cast<int>(*volume * kTslStreamedGroupBoost) : *volume;
        }
        // The table's maximum volume distance is where full volume ends, and
        // its minimum volume distance is where the sound stops.
        auto fullVolumeDistance = groups->getFloatOpt(row, tsl ? "maxvolumedist_pc" : "maxvolumedist");
        auto cutoffDistance = groups->getFloatOpt(row, tsl ? "minvolumedist_pc" : "minvolumedist");
        if (fullVolumeDistance && cutoffDistance) {
            group.fullVolumeDistance = *fullVolumeDistance;
            group.cutoffDistance = *cutoffDistance;
        }
        group.playbackVariance = std::clamp(groups->getFloatOpt(row, "playbackvariance").value_or(0.0f), 0.0f, 1.0f);
        if (auto maxPlaying = groups->getIntOpt(row, "maxplaying")) {
            group.maxPlaying = std::clamp(*maxPlaying, 0, 255);
        }
        if (auto interrupt = groups->getIntOpt(row, "interrupt")) {
            group.interrupt = *interrupt != 0;
        }
        priorityGroups.push_back(group);
    }
    return priorityGroups;
}

void Game::initTables() {
    auto &twoDas = _services.resource.twoDas;
    const bool tsl = isTSL();

    // TSL's table suffixes its colour columns with _pc.
    auto effects = getRequiredTwoDA(twoDas, "videoeffects");
    _videoEffects.clear();
    for (int row = 0; row < effects->getRowCount(); ++row) {
        VideoEffectRow effect;
        effect.scanNoise = effects->getInt(row, "enablescannoise") != 0;
        effect.saturation = effects->getInt(row, "enablesaturation") != 0;
        effect.clairvoyance = effects->getInt(row, "enableclairvoyance") != 0 ||
                              effects->getInt(row, "enableclairvoyancefull") != 0;
        effect.forceSight = effects->getInt(row, "enableforcesight") != 0;
        effect.fury = effects->getInt(row, "enablefury");
        effect.modulation = glm::vec3(
            effects->getFloat(row, tsl ? "modulationred_pc" : "modulationred"),
            effects->getFloat(row, tsl ? "modulationgreen_pc" : "modulationgreen"),
            effects->getFloat(row, tsl ? "modulationblue_pc" : "modulationblue"));
        effect.saturationAmount = effects->getFloat(row, tsl ? "saturation_pc" : "saturation");
        _videoEffects.push_back(effect);
    }

    auto tokens = getRequiredTwoDA(twoDas, "stringtokens");
    _stringTokens.clear();
    for (int row = 0; row < tokens->getRowCount(); ++row) {
        StringTokenRow token;
        for (int i = 0; i < kStringTokenStrRefCount; ++i) {
            token.strRefs[i] = tokens->getInt(row, "strref" + std::to_string(i + 1), -1);
        }
        token.defaultStrRef = tokens->getInt(row, "default", -1);
        token.action = tokens->getInt(row, "actioncode", -1);
        _stringTokens.emplace(tokens->getString(row, "token"), token);
    }
    initInputEvents();

    // Each game reads its own message columns; the pages run while the table
    // has a column for them.
    auto tutorials = getRequiredTwoDA(twoDas, "tutorial");
    const std::string messagePrefix = tsl ? "Message_PC" : "Message";
    std::vector<std::string> messageColumns;
    for (int page = 0;; ++page) {
        auto column = messagePrefix + std::to_string(page);
        if (tutorials->getColumnIndex(column) == -1) {
            break;
        }
        messageColumns.push_back(std::move(column));
    }
    _tutorials.clear();
    for (int row = 0; row < tutorials->getRowCount(); ++row) {
        TutorialRow tutorial;
        for (const auto &column : messageColumns) {
            tutorial.messages.push_back(tutorials->getIntOpt(row, column));
        }
        tutorial.icon = tutorials->getString(row, "Icon");
        _tutorials.push_back(std::move(tutorial));
    }

    auto feedback = getRequiredTwoDA(twoDas, "feedbacktext");
    _feedbackTexts.clear();
    for (int row = 0; row < feedback->getRowCount(); ++row) {
        _feedbackTexts.push_back(feedback->getIntOpt(row, "strref"));
    }

    // What the lab station makes, which the workbench leaves out of its
    // breakdown. A missing table, as in KotOR, has no rows.
    _chemicalCreate = tsl ? twoDas.get("chemicalcreate") : nullptr;
    if (!_chemicalCreate) {
        _chemicalCreate = TwoDA::Builder().build();
    }

    // A missing gender table has no rows.
    _genderLetters.clear();
    if (auto genders = twoDas.get("gender")) {
        for (int row = 0; row < genders->getRowCount(); ++row) {
            const auto letter = genders->getString(row, "GENDER");
            _genderLetters.push_back(letter.empty() ? std::nullopt : std::optional<char>(letter.front()));
        }
    }

    _trapTypes = Trap::readTypes(twoDas);

    _services.audio.mixer.setPriorityGroups(readPriorityGroups(twoDas, tsl));
    // Music, ambience and speech stream; the rest play on positional or 2D
    // voices.
    _services.audio.mixer.setStreamedGroups({kStingerSoundGroup,
                                             kMusicSoundGroup,
                                             kAreaWideAmbientSoundGroup,
                                             kLoopingPositionalAmbientSoundGroup,
                                             kPlayerChatSoundGroup,
                                             kNonPlayerChatSoundGroup,
                                             kLargeCreatureVocalizationSoundGroup,
                                             kCreatureVocalizationSoundGroup,
                                             kBarkSoundGroup});
    _services.audio.mixer.setDryGroups({kBarkSoundGroup});
    _services.audio.mixer.setAmbientGroups({kAreaWideAmbientSoundGroup, kSingleShotGlobalSoundGroup});
    _services.audio.mixer.setObstructionTest([this](const glm::vec3 &source, const glm::vec3 &listener) {
        auto module = _module;
        auto area = module ? module->area() : nullptr;
        return area ? area->soundObstruction(source, listener) : 0.0f;
    });
    _areaMusic.init(isTSL());
    if (isTSL()) {
        _areaMusic.setLoadMusicHandover([this](const std::string &resRef) {
            return takeLoadMusic(resRef);
        });
    }
    _party.init();
    _journal.init();
}

std::optional<int> Game::feedbackTextStrRef(int row) const {
    return row >= 0 && row < static_cast<int>(_feedbackTexts.size()) ? _feedbackTexts[row] : std::nullopt;
}

std::optional<char> Game::itemModelGenderLetter() const {
    const auto leader = _party.getLeader();
    if (!leader) {
        return 'M';
    }
    const auto row = static_cast<size_t>(leader->gender());
    return row < _genderLetters.size() ? _genderLetters[row] : std::nullopt;
}

const TrapTypeRow &Game::trapType(int type) const {
    static const TrapTypeRow kBlankType;
    return type >= 0 && type < static_cast<int>(_trapTypes.size()) ? _trapTypes[type] : kBlankType;
}

void Game::initJournalNotifications() {
    _journal.setOnQuestChanged([this](const Journal::EntryChange &change) {
        // The journal row comes with the notice of a new or completed quest.
        submitStatusSummary(StatusSummaryCategory::Journal);
        _statusSummary.submitQuestSound(change.end);
        awardPlotXPByIndex(change.plotIndex, change.xpPercentage);
    });
    _journal.setClock([this]() { return std::pair<uint32_t, uint32_t>(worldTimeDay(), worldTimeOfDay()); });
}

void Game::registerConsoleCommand(std::string name, std::string description, ConsoleCommandHandler handler) {
    static const std::set<std::string> cheatCommands {
        "playanim", "warp", "kill", "additem", "givexp", "givegold",
        "spawncreature", "spawncompanion", "setfaction", "setposition",
        "professionaltools", "killroom", "setability", "setskill",
        "addfeat", "removefeat", "addspell", "removespell",
        "castspellatobject", "opendoor", "closedoor",
        "giveitem", "heal", "invulnerability", "whereami"};
    bool marksCheatUsed = cheatCommands.count(name) != 0;
    _console.registerCommand(
        name, description,
        [this, handler, marksCheatUsed](const ConsoleArgs &args) {
            (this->*handler)(args);
            if (marksCheatUsed) {
                _cheatUsed = true;
            }
        });
}

void Game::initConsole() {
    registerConsoleCommand("info", "information on selected object", &Game::consoleInfo);
    registerConsoleCommand("listglobals", "list global variables", &Game::consoleListGlobals);
    registerConsoleCommand("listlocals", "list local variables", &Game::consoleListLocals);
    registerConsoleCommand("runscript", "run script", &Game::consoleRunScript);
    registerConsoleCommand("listanim", "list animations of selected object", &Game::consoleListAnim);
    registerConsoleCommand("playanim", "play animation on selected object", &Game::consolePlayAnim);
    registerConsoleCommand("warp", "warp to a module", &Game::consoleWarp);
    registerConsoleCommand("camera", "select camera (free)", &Game::consoleCamera);
    registerConsoleCommand("campos", "set free camera position", &Game::consoleCamPos);
    registerConsoleCommand("camlook", "aim free camera at a point", &Game::consoleCamLook);
    registerConsoleCommand("camstatus", "print free camera viewpoint commands", &Game::consoleCamStatus);
    registerConsoleCommand("openmenu", "open the main menu or an in-game menu tab", &Game::consoleOpenMenu);
    registerConsoleCommand("openchargen", "open a character-generation screen", &Game::consoleOpenCharacterGeneration);
    registerConsoleCommand("skipmovie", "skip the active movie", &Game::consoleSkipMovie);
    registerConsoleCommand("showbark", "show a timed HUD bark message", &Game::consoleShowBark);
    registerConsoleCommand("showpopup", "show the confirmation popup with an optional icon", &Game::consoleShowPopup);
    registerConsoleCommand("showgallerymode", "open a deterministic gameplay-mode gallery fixture", &Game::consoleShowGalleryMode);
    registerConsoleCommand("graphics", "toggle 3D scene rendering: graphics on|off", &Game::consoleGraphics);
    registerConsoleCommand("seed", "reseed the gameplay random stream: seed <number>", &Game::consoleSeed);
    registerConsoleCommand("cosmeticseed", "reseed the cosmetic (visual/audio) random stream: cosmeticseed <number>", &Game::consoleCosmeticSeed);
    registerConsoleCommand("showhud", "open the third-person gameplay HUD for a scripted capture", &Game::consoleShowHUD);
    registerConsoleCommand("showtransition", "show an area-transition banner for a scripted capture", &Game::consoleShowTransition);
    registerConsoleCommand("showloadscreen", "hold the loading screen for a scripted capture: showloadscreen [image]", &Game::consoleShowLoadScreen);
    registerConsoleCommand("opencontainer", "open the container screen on the party leader for a scripted capture", &Game::consoleOpenContainer);
    registerConsoleCommand("selectdialogoption", "select a dialog option without activating it for a scripted capture", &Game::consoleSelectDialogOption);
    registerConsoleCommand("kill", "kill selected object", &Game::consoleKill);
    registerConsoleCommand("additem", "add item to selected object", &Game::consoleAddItem);
    registerConsoleCommand("givexp", "give experience to selected creature", &Game::consoleGiveXP);
    registerConsoleCommand("givegold", "give credits to the party", &Game::consoleGiveGold);
    registerConsoleCommand("giveitem", "give an item to the party", &Game::consoleGiveItem);
    registerConsoleCommand("heal", "fully heal and revive the party leader", &Game::consoleHeal);
    registerConsoleCommand("invulnerability", "toggle god mode for the party", &Game::consoleInvulnerability);
    registerConsoleCommand("whereami", "print the module and the party leader's position", &Game::consoleWhereAmI);
    registerConsoleCommand("explain", "list the sources holding a resource, the one in use first: explain <resref.ext>", &Game::consoleExplain);
    registerConsoleCommand("showaabb", "toggle rendering AABB", &Game::consoleShowAABB);
    registerConsoleCommand("showwalkmesh", "toggle rendering walkmesh", &Game::consoleShowWalkmesh);
    registerConsoleCommand("showtriggers", "toggle rendering triggers", &Game::consoleShowTriggers);
    registerConsoleCommand("spawncreature", "spawn a creature", &Game::consoleSpawnCreature);
    registerConsoleCommand("spawncompanion", "spawn a companion", &Game::consoleSpawnCompanion);
    registerConsoleCommand("addavailablenpc", "add an NPC to the party selection roster", &Game::consoleAddAvailableNpc);
    registerConsoleCommand("selectobjectbyid", "select an object by id", &Game::consoleSelectObjectById);
    registerConsoleCommand("selectobjectbytag", "select an object by tag", &Game::consoleSelectObjectByTag);
    registerConsoleCommand("selectleader", "select the party leader", &Game::consoleSelectLeader);
    registerConsoleCommand("setfaction", "change faction of a creature", &Game::consoleSetFaction);
    registerConsoleCommand("setposition", "change position of a creature", &Game::consoleSetPosition);
    registerConsoleCommand("professionaltools", "add various combat items to the inventory", &Game::consoleProfessionalTools);
    registerConsoleCommand("killroom", "kill all hostile creatures in a room of the selected object", &Game::consoleKillRoom);
    registerConsoleCommand("autoskipenable", "enable auto-skip for conversations", &Game::consoleAutoSkipEnable);
    registerConsoleCommand("autoskipentries", "add a sequence of entries to skip", &Game::consoleAutoSkipEntries);
    registerConsoleCommand("autoskipreplies", "add a sequence of replies to pick", &Game::consoleAutoSkipReplies);
    registerConsoleCommand("startconversation", "start a conversation with the selected object or a DLG resref", &Game::consoleStartConversation);
    // Presentation probe: the recorded sound cues, one JSON line. Kept out of
    // dumpstate, whose body must match across runs; cue choice is cosmetic.
    registerCutsceneAuditCommand();
    // Harness probe: how the pathfinder plans a walk for a creature (faces, region, door barriers in force).
    _console.registerCommand("pathprobe", "pathprobe x y [id|tag] [fromx fromy]: plan a walk from the creature (leader by default), or from (fromx, fromy) at its height, to (x, y)",
                             [this](const ConsoleArgs &args) {
        auto x = args.get<float>(1);
        auto y = args.get<float>(2);
        auto who = args[3];
        auto fromX = args.get<float>(4);
        auto fromY = args.get<float>(5);
        if (!x || !y || !_module || !_module->area()) {
            _console.printLine("Usage: pathprobe x y [id|tag] [fromx fromy]");
            return;
        }
        auto actor = findConsoleActor(who ? std::optional<std::string>(std::string(*who)) : std::nullopt);
        auto &area = *_module->area();
        const glm::vec3 to {*x, *y, actor->position().z};
        const glm::vec3 from = fromX && fromY ? glm::vec3(*fromX, *fromY, actor->position().z) : actor->position();
        _console.printLine("pathprobe " + actor->tag() + " " + describePlan(area.pathfinder(), from, to));
    });
    // Harness probe: where a creature would use an object from, and whether it is there now.
    _console.registerCommand("useprobe", "useprobe id|tag [id|tag]: the use point and range of an object for the creature (leader by default)",
                             [this](const ConsoleArgs &args) {
        auto what = args[1];
        auto who = args[2];
        if (!what || !_module || !_module->area()) {
            _console.printLine("Usage: useprobe id|tag [id|tag]");
            return;
        }
        auto target = findConsoleObject(std::string(*what));
        auto actor = findConsoleActor(who ? std::optional<std::string>(std::string(*who)) : std::nullopt);
        if (!target) {
            _console.printLine("useprobe: no object " + std::string(*what));
            return;
        }
        auto &area = *_module->area();
        const Creature::UseRange use = actor->useRange(*target);
        const glm::vec3 lift {0.0f, 0.0f, 1.5f};
        const bool eye = area.isEyeLineClear(actor->position() + lift, use.point + lift, *actor, *target);
        const float dist = glm::distance(glm::vec2(actor->position()), glm::vec2(use.point));
        _console.printLine(str(boost::format("useprobe %s -> %s point=[%.2f, %.2f, %.2f] range=%.2f dist=%.2f inRange=%d eyeLine=%d safePoint=%d plan=%s") %
                               actor->tag() % target->tag() % use.point.x % use.point.y % use.point.z % use.range % dist %
                               actor->isInUseRange(*target, 0.0f) % eye % area.isSafeLocationPoint(use.point, *actor) %
                               describePlan(area.pathfinder(), actor->position(), use.point)));
        // A door's use point is one of its two action points: both are
        // listed, with whether each stands on walkable ground.
        if (auto *door = dyn_cast<Door>(target.get())) {
            if (auto points = door->actionPoints(door->actionState())) {
                std::string line = "useprobe actionPoints";
                for (const glm::vec3 &point : *points) {
                    line += str(boost::format(" [%.2f, %.2f, %.2f] walkable=%d dist=%.2f") % point.x % point.y % point.z %
                                area.isPositionWalkable(point) % glm::distance(glm::vec2(actor->position()), glm::vec2(point)));
                }
                _console.printLine(line);
            }
        }
    });
    // Harness: a map button pressed as a player clicks it (KotOR): the Party
    // Selection button opens the party screen while travel is open.
    _console.registerCommand("mappress", "mappress partyselect|return: press a button of the in-game map as a click does",
                             [this](const ConsoleArgs &args) {
        auto which = args[1];
        if (!which || !_inGame || !_module) {
            _console.printLine("Usage: mappress partyselect|return");
            return;
        }
        openInGameMenu(InGameMenuTab::Map);
        auto *map = _inGame->mapMenu();
        if (!map) {
            _console.printLine("mappress: no map menu");
            return;
        }
        if (*which == "partyselect") {
            const int refusal = map->pressPartySelection();
            _console.printLine(refusal == 0 ? std::string("mappress partyselect: opened")
                                            : "mappress partyselect: refused (" + _services.resource.strings.getText(refusal) + ")");
        } else if (*which == "return") {
            // Pressed and its question answered yes. The trip runs here, or in
            // co-op becomes a ready check (a host with guests) or a request to
            // the host (a guest).
            const std::string caption = _services.resource.strings.getText(_party.returnStrRef());
            const int refusal = map->pressReturn();
            if (refusal != 0) {
                _console.printLine("mappress return: refused (" + _services.resource.strings.getText(refusal) + ") [" + caption + "]");
                openInGame();
            } else {
                _console.printLine(std::string("mappress return: ") +
                                   (isModuleTransitionScheduled() ? "started to " + _nextModule + " " + _nextEntry
                                                                  : std::string("requested")) +
                                   " [" + caption + "]");
            }
        } else {
            _console.printLine("Usage: mappress partyselect|return");
        }
    });
    _console.registerCommand("soundcues", "print the recorded sound cues as JSON", [this](const ConsoleArgs &args) {
        std::string out("[");
        for (const auto &cue : _soundCues) {
            if (out.size() > 1) {
                out += ",";
            }
            out += str(boost::format("{\"tick\":%u,\"category\":\"%s\",\"resref\":\"%s\"}") % cue.tick % cue.category % cue.resRef);
        }
        out += "]";
        _console.printLine(out);
    });
    // Presentation probe: EnableVideoEffect/DisableVideoEffect from the console.
    _console.registerCommand("videoeffect", "videoeffect <row>|-1: show a videoeffects.2da row, or clear it", [this](const ConsoleArgs &args) {
        auto row = args.get<int>(1);
        if (!row || *row < 0) {
            disableVideoEffect();
        } else {
            enableVideoEffect(*row);
        }
    });
    // Presentation probe for upstream #356's scene support: frame effects and
    // per-model looks. None of it reaches the simulation.
    _console.registerCommand("sceneeffect",
                             "sceneeffect speedblur <0|1> [ratio] | forcesight <0|1> | fade <id> <alpha> | hilite <id> <r g b>|off | "
                             "sightstyle <id> grey|translucent|glow [r g b a] | lookat <id> <bone> <x y z>|off",
                             [this](const ConsoleArgs &args) {
        auto text = [&args](size_t index, const char *def) { auto arg = args[index]; return arg ? std::string(*arg) : std::string(def); };
        auto what = text(1, "");
        auto &graph = _services.scene.graphs.get(kSceneMain);
        auto modelArg = [&](int index) -> scene::ModelSceneNode * {
            auto id = args.get<int>(index);
            auto object = id ? getObjectById(static_cast<uint32_t>(*id)) : nullptr;
            auto node = object ? object->sceneNode() : nullptr;
            if (!node || node->type() != scene::SceneNodeType::Model) {
                throw std::runtime_error("no model for that object id");
            }
            return static_cast<scene::ModelSceneNode *>(node.get());
        };
        auto number = [&](int index, float def) { return args.get<float>(index).value_or(def); };
        if (what == "speedblur") {
            graph.setSpeedBlur(args.get<int>(2).value_or(0) != 0);
            graph.setSpeedBlurRatio(number(3, 0.75f));
        } else if (what == "forcesight") {
            if (args.get<int>(2).value_or(0) != 0) {
                scene::VideoEffect effect;
                effect.forceSight = true;
                graph.setVideoEffect(effect);
            } else {
                graph.setVideoEffect(std::nullopt);
            }
        } else if (what == "fade") {
            modelArg(2)->setFadeAlpha(number(3, 1.0f));
        } else if (what == "hilite") {
            auto model = modelArg(2);
            if (text(3, "off") == "off") {
                model->setHiliteColor(std::nullopt);
            } else {
                model->setHiliteColor(glm::vec3(number(3, 0.0f), number(4, 0.0f), number(5, 0.0f)));
            }
        } else if (what == "sightstyle") {
            auto model = modelArg(2);
            auto style = text(3, "grey");
            if (style == "glow") {
                model->setForceSightStyle(scene::ModelSceneNode::ForceSightStyle::Glow,
                                          glm::vec4(number(4, 1.0f), number(5, 0.2f), number(6, 0.2f), number(7, 0.6f)));
            } else if (style == "translucent") {
                model->setForceSightStyle(scene::ModelSceneNode::ForceSightStyle::Translucent);
            } else {
                model->setForceSightStyle(scene::ModelSceneNode::ForceSightStyle::Grey);
            }
        } else if (what == "lookat") {
            auto model = modelArg(2);
            // A K1 creature's head is a model of its own, at the head hook.
            if (!model->getNodeByName(text(3, "")) && text(3, "off") != "off") {
                if (auto head = model->getAttachment("headhook"); head && head->type() == scene::SceneNodeType::Model) {
                    model = static_cast<scene::ModelSceneNode *>(head);
                }
            }
            auto bone = text(3, "off");
            if (bone == "off") {
                model->endLookAt();
                if (auto head = model->getAttachment("headhook"); head && head->type() == scene::SceneNodeType::Model) {
                    static_cast<scene::ModelSceneNode *>(head)->endLookAt();
                }
            } else {
                if (!model->isLookingAt() && !model->beginLookAt(bone, 60.0f, 30.0f)) {
                    throw std::runtime_error("no such bone");
                }
                model->setLookAtPoint(glm::vec3(number(4, 0.0f), number(5, 0.0f), number(6, 0.0f)));
            }
        } else {
            throw std::runtime_error("Usage: sceneeffect speedblur|forcesight|fade|hilite|sightstyle|lookat ...");
        }
        _console.printLine("sceneeffect " + what);
    });
    registerConsoleCommand("cutsceneattack", "attack an object by id with a pre-determined animation and result", &Game::consoleCutsceneAttack);
    registerConsoleCommand("setability", "set ability value (strength, dexterity, etc.)", &Game::consoleSetAbility);
    registerConsoleCommand("setskill", "set skill value (computer use, repair, etc.)", &Game::consoleSetSkill);
    registerConsoleCommand("addfeat", "add feat by type", &Game::consoleAddOrRemoveFeat);
    registerConsoleCommand("removefeat", "remove feat by type", &Game::consoleAddOrRemoveFeat);
    registerConsoleCommand("addspell", "add spell by type", &Game::consoleAddOrRemoveSpell);
    registerConsoleCommand("removespell", "remove spell by type", &Game::consoleAddOrRemoveSpell);
    registerConsoleCommand("castspellatobject", "cast spell at object", &Game::consoleCastSpellAtObject);
    registerConsoleCommand("opendoor", "open a selected door object", &Game::consoleOpenCloseDoor);
    registerConsoleCommand("closedoor", "close a selected door object", &Game::consoleOpenCloseDoor);
    registerConsoleCommand("listgames", "list savegames", &Game::consoleListGames);
    registerConsoleCommand("loadgame", "load a savegame", &Game::consoleLoadGame);
    registerConsoleCommand("savegame", "save to a semantic slot", &Game::consoleSaveGame);
    registerConsoleCommand("startpazaak", "start a development Pazaak match", &Game::consoleStartPazaak);
    registerConsoleCommand("showpath", "show debug overlay for pathfinding", &Game::consoleShowPath);
    registerConsoleCommand("dumpstate", "print the game state as one line of JSON: dumpstate [radius]", &Game::consoleDumpState);
    registerConsoleCommand("dumpobject", "print one object as one line of JSON: dumpobject <id|tag>", &Game::consoleDumpObject);
    registerConsoleCommand("newgame", "start a quick new game: newgame [class slot 0-5] [name]", &Game::consoleNewGame);
    registerConsoleCommand("moveto", "walk a creature to a point through the pathfinder: moveto x y [z] [run=1] [@id|tag]", &Game::consoleMoveTo);
    registerConsoleCommand("movetoobject", "walk a creature to an object through the pathfinder: movetoobject id|tag [run=1] [distance] [@id|tag]", &Game::consoleMoveToObject);
    registerConsoleCommand("click", "click an object as the player does, select then act: click id|tag [now|attack]", &Game::consoleClick);
    registerConsoleCommand("targetmenu", "list the target menu the leader gets on an object, or pick an entry as the menu does: targetmenu id|tag [pick=N]", &Game::consoleTargetMenu);
    registerConsoleCommand("instantdoors", "harness only: a transition door click leaves at once, with no walk to the door: instantdoors [1|0]", &Game::consoleInstantDoors);
    registerConsoleCommand("clearactions", "clear a creature's action queue: clearactions [@id|tag]", &Game::consoleClearActions);
    registerConsoleCommand("cancelcombat", "Cancel Combat as the HUD button does: cancelcombat [@id|tag]", &Game::consoleCancelCombat);
    registerConsoleCommand("stealth", "enter or leave Stealth Mode as the Stealth key does (solo mode is turned on as if the player said yes): stealth [1|0] [@id|tag]", &Game::consoleStealth);
    registerConsoleCommand("autocombat", "toggle or set a character's auto-combat: autocombat [1|0] [@id|tag]", &Game::consoleAutoCombat);
    registerConsoleCommand("waitidle", "hold command execution until a creature's action queue is empty; prints nothing: waitidle [@id|tag] [maxframes=600]", &Game::consoleWaitIdle);
    registerConsoleCommand("idlestatus", "print whether a creature's action queue is empty: idlestatus [@id|tag]", &Game::consoleIdleStatus);
    registerConsoleCommand("closescreen", "close a container or in-game menu as its Close button does", &Game::consoleCloseScreen);
    registerConsoleCommand("pickreply", "pick the conversation reply at a list row, as clicking it does: pickreply <row>", &Game::consolePickReply);
    registerConsoleCommand("takeall", "take every item from the open container, as its OK button does", &Game::consoleTakeAll);
    registerConsoleCommand("containergive", "move one item (or one of a stack) from the leader into a placeable container, as the container Give does: containergive <item resref> <container tag>", &Game::consoleContainerGive);
    registerConsoleCommand("equipauto", "equip inventory items into empty slots: equipauto [@id|tag]", &Game::consoleEquipAuto);
    registerConsoleCommand("equipslot", "equip an inventory item into a named or numbered slot, as the equipment screen does: equipslot <item tag|template> <slot|rightweapon2|leftweapon2|...> [@id|tag]", &Game::consoleEquipSlot);
    registerConsoleCommand("unequip", "take an item out of a slot back to the inventory, as the equipment screen does: unequip <slot|rightweapon|leftweapon|...> [@id|tag]", &Game::consoleUnequip);
    registerConsoleCommand("swapweapons", "switch weapon sets as the HUD's swap button does: swapweapons [@id|tag]", &Game::consoleSwapWeapons);
    registerConsoleCommand("partyselect", "add NPCs on the party selection screen and press Done: partyselect available|none|<npc>...", &Game::consolePartySelect);
    registerConsoleCommand("switchleader", "switch the party leader as Tab does, until <tag> leads: switchleader [tag]", &Game::consoleSwitchLeader);
    registerConsoleCommand("useskill", "use a skill on a target as the target menu does: useskill <security|demolitions|computeruse|repair|treatinjury|...> <id|tag> [@actor]", &Game::consoleUseSkill);
    registerConsoleCommand("vfx", "present a visual effect row fire-and-forget, as a hit does: vfx <visualeffects row> <id|tag>; with a source, a beam from it: vfx <row> <target> <source> [seconds]", &Game::consoleVfx);
    registerConsoleCommand("giveloot", "create a droppable item on an object as CreateItemOnObject does: giveloot <id|tag> <item template> [stack]", &Game::consoleGiveLoot);
    registerConsoleCommand("upgrade", "the upgrade workbench: upgrade open [item tag] | list <item> | install <item> <slot> <upgrade> | remove <item> <slot> (an item is a tag or template of a party item, carried or worn)", &Game::consoleUpgrade);
    registerConsoleCommand("tickgate", "close (1) or open (0) the tick gate; closed, the simulation runs only granted ticks: tickgate [1|0]", &Game::consoleTickGate);
    registerConsoleCommand("step", "run exactly n simulation ticks, holding command execution until they have run: step <ticks>", &Game::consoleStep);
    registerConsoleCommand("untiltick", "hold command execution until the simulation reaches a tick: untiltick <tick>", &Game::consoleUntilTick);
    registerConsoleCommand("stepidle", "run ticks until a creature's action queue is empty: stepidle [@id|tag] [maxticks=300]", &Game::consoleStepIdle);
    registerConsoleCommand("spawnfollowers", "spawn friendly co-op party characters that follow the leader: spawnfollowers <template> <count>", &Game::consoleSpawnFollowers);
    registerConsoleCommand("setvitals", "set a creature's current hit points and force points: setvitals [hp=<n>] [fp=<n>] [@id|tag]", &Game::consoleSetVitals);
    registerConsoleCommand("setalign", "set a creature's good/evil value (0 dark to 100 light) directly: setalign <0-100> [@id|tag]", &Game::consoleSetAlign);
    registerConsoleCommand("interp", "render interpolation between ticks: interp [status|0|1|headless 0|1|trace <frames> [@id|tag]|dump]", &Game::consoleInterp);
    registerConsoleCommand("tickstatus", "print the simulation tick, tick gate and gameplay random stream state", &Game::consoleTickStatus);
    registerConsoleCommand("usedefitem", "use a defensive item (stim, energy shield) as the action bar does: usedefitem <item tag>", &Game::consoleUseDefensiveItem);
    registerConsoleCommand("usehealitem", "use a healing item as the action bar does: usehealitem [n|item tag]", &Game::consoleUseHealItem);
    registerConsoleCommand("useattackitem", "use an attacking item (grenade) on a target as the target menu does: useattackitem <item tag> <target id|tag>", &Game::consoleUseAttackItem);
    registerConsoleCommand("k2merge", "K2 systems merge report, one JSON line per merged table: k2merge [table] | addclass <class id> [@member] | prestige [@member] | craft [status|list|create <template>|breakdown <item>|materials <c> <ch>] [@crafter]", &Game::consoleK2Merge);
    registerConsoleCommand("form", "K2 Force forms: form [list|set <spell id>|clear|grant <spell id>] [@member]", &Game::consoleForm);
    registerConsoleCommand("levelup", "take a pending level through the level-up screen, each step's Recommended pick then Accept: levelup [recommended=1] [@member]", &Game::consoleLevelUp);
    registerConsoleCommand("store", "trade through the store screen: store [status|open <tag>|list [buy|sell]|buy <item> [n]|sell <item> [n]|close]", &Game::consoleStore);
    registerConsoleCommand("credits", "the end credits: credits [status|start|skip]", &Game::consoleCredits);
    registerConsoleCommand("guiclick", "click a control of the current screen, or of the confirmation pop-up when one is up, as the mouse does: guiclick <tag> [clicks=1|2]", &Game::consoleGuiClick);
    registerConsoleCommand("guidump", "print named controls of the current screen: guidump <tag>...", &Game::consoleGuiDump);
    registerConsoleCommand("guishow", "show or hide a control of the current screen: guishow <tag> 0|1", &Game::consoleGuiShow);
    registerConsoleCommand("key", "press a key as the keyboard does (keymap applies): key <name> [down|up]", &Game::consoleKey);
    registerConsoleCommand("pointer", "move the mouse pointer as the mouse does: pointer <x> <y> [middle]", &Game::consolePointer);
    registerConsoleCommand("options", "open an options page over the in-game Options, as its button does: options [status|open <panel>|back]", &Game::consoleOptions);

    registerConsoleCommand("setglobal", "set a global as a script does: setglobal number|boolean <name> <value>", &Game::consoleSetGlobal);
    registerConsoleCommand("mgstate", "print the running minigame as one line of JSON", &Game::consoleMiniGameState);
    registerConsoleCommand("mginput", "set the minigame input seam: mginput [steer=-1..1] [fire=0|1] [brake=0|1] [pitch=-1..1] [yaw=-1..1] [dpitch=deg] [dyaw=deg]", &Game::consoleMiniGameInputCommand);
    registerConsoleCommand("startswooprace", "start the swoop race of the current module, or start it again", &Game::consoleStartSwoopRace);
    registerConsoleCommand("swoopauto", "swoop autopilot: shift once per gear at its top speed and steer for the pads: swoopauto [1|0]", &Game::consoleSwoopAuto);
    registerConsoleCommand("turretauto", "turret autopilot: aim at the nearest fighter and fire: turretauto [1|0]", &Game::consoleTurretAuto);
    registerConsoleCommand("pazaakstate", "print the Pazaak session as one line of JSON", &Game::consolePazaakState);
    registerConsoleCommand("pazaakwager", "set and confirm the Pazaak wager: pazaakwager <credits>|confirm", &Game::consolePazaakWager);
    registerConsoleCommand("pazaakdeck", "fill the side deck and confirm it: pazaakdeck [auto|confirm]", &Game::consolePazaakDeck);
    registerConsoleCommand("pazaakplay", "play a hand card: pazaakplay <hand index> [plus|minus]", &Game::consolePazaakPlay);
    registerConsoleCommand("pazaakend", "end the player's Pazaak turn", &Game::consolePazaakEnd);
    registerConsoleCommand("pazaakstand", "stand in the current Pazaak set", &Game::consolePazaakStand);
    registerConsoleCommand("pazaakforfeit", "forfeit the Pazaak match", &Game::consolePazaakForfeit);
    initCoopConsole();
    registerConsoleCommand("coopsharelogs", "share this game's log with the co-op host you join: coopsharelogs 1|0|ask", &Game::consoleCoopShareLogs);

    if (_options.game.developer) {
        registerConsoleCommand("minigameinfo", "print minigame metadata for current area", &Game::consoleMiniGameInfo);
        registerConsoleCommand("showimgui", "open imgui demo", &Game::consoleShowImGui);
    }
}

std::shared_ptr<Spell> Game::getSpell(SpellType type) const {
    return _services.game.spells.get(type);
}

void Game::initLocalServices() {
    auto routines = std::make_unique<Routines>(_gameId, this, &_services);
    routines->init();
    _routines = std::move(routines);

    _scriptRunner = std::make_unique<ScriptRunner>(*_routines, _services.resource.scripts);
    initK2Routines();

    if (!_saveSeams.captureScreenshot) {
        _saveSeams.captureScreenshot = [this]() {
            return captureSaveScreenshot();
        };
    }

    _map = std::make_unique<Map>(*this, _services);
}

/**
 * K2 programs that the K2 systems merge runs (appended power rows, forms)
 * call routines by K2's numbering; they get K2's routine table. K2's ids for
 * rows of visualeffects.2da (row labels) and effecticon.2da (row indices) are
 * mapped to the merged table's on the way in (eval/spec/k2_merge.md).
 */
void Game::initK2Routines() {
    auto *merge = _services.resource.k2Merge;
    if (!merge) {
        return;
    }
    auto routines = std::make_unique<Routines>(GameID::TSL, this, &_services);
    routines->init();
    routines->setArgumentRemap([merge](int routine, std::vector<script::Variable> &args) {
        auto remapInt = [&](size_t index, const char *table) {
            if (index < args.size() && args[index].type == script::VariableType::Int) {
                int mapped = merge->mapK2Id(table, args[index].intValue);
                if (mapped >= 0) {
                    args[index].intValue = mapped;
                }
            }
        };
        switch (routine) {
        case 180: // EffectVisualEffect
        case 207: // EffectBeam
        case 677: // PlayVisualAreaEffect
            remapInt(0, "visualeffects");
            break;
        case 552: // SetEffectIcon
            remapInt(1, "effecticon");
            break;
        default:
            break;
        }
    });
    _k2Routines = std::move(routines);
    _scriptRunner->setK2Routines(_k2Routines.get());
}

void Game::setSceneSurfaces() {
    auto walkable = _services.game.surfaces.getWalkableSurfaces();
    auto walkcheck = _services.game.surfaces.getWalkcheckSurfaces();
    auto lineOfSight = _services.game.surfaces.getLineOfSightSurfaces();
    auto camera = _services.game.surfaces.getCameraSurfaces();
    for (auto &name : _services.scene.graphs.sceneNames()) {
        auto &scene = _services.scene.graphs.get(name);
        scene.setWalkableSurfaces(walkable);
        scene.setWalkcheckSurfaces(walkcheck);
        scene.setLineOfSightSurfaces(lineOfSight);
        scene.setCameraSurfaces(camera);
    }
}

static constexpr uint32_t kConversationClickCooldownMillis = 750;

void Game::coolDownConversationClicks() {
    _clickCooldownStart = _services.system.clock.millis();
}

bool Game::isCoolingDown(const input::Event &event) {
    if (!_clickCooldownStart) {
        return false;
    }
    if (_services.system.clock.millis() - *_clickCooldownStart >= kConversationClickCooldownMillis) {
        _clickCooldownStart.reset();
        return false;
    }
    const bool leftButton = (event.type == input::EventType::MouseButtonDown || event.type == input::EventType::MouseButtonUp) &&
                            event.button.button == input::MouseButton::Left;
    const bool returnKey = (event.type == input::EventType::KeyDown || event.type == input::EventType::KeyUp) &&
                           event.key.code == input::KeyCode::Return;
    return leftButton || returnKey;
}

PadMode Game::padMode() const {
    if (topShownPopup()) {
        return PadMode::Menu;
    }
    if (_movie || _credits) {
        return PadMode::None;
    }
    switch (_screen) {
    case Screen::InGame:
        if (_cameraType == CameraType::ThirdPerson) {
            return PadMode::World;
        }
        if (_cameraType == CameraType::FirstPerson) {
            return PadMode::FirstPerson;
        }
        return PadMode::None;
    case Screen::SwoopRace:
    case Screen::Turret:
        return PadMode::Minigame;
    default:
        return PadMode::Menu;
    }
}

bool Game::handlePad(const input::Event &event) {
    if (_padCapture) {
        if (event.type == input::EventType::GamepadButtonDown) {
            auto capture = _padCapture;
            if (capture(event.padButton.button)) {
                return true;
            }
        } else if (event.type == input::EventType::GamepadAxisMotion &&
                   (event.padAxis.axis == input::GamepadAxis::LeftTrigger ||
                    event.padAxis.axis == input::GamepadAxis::RightTrigger)) {
            const bool isLeft = event.padAxis.axis == input::GamepadAxis::LeftTrigger;
            bool &latched = isLeft ? _padCaptureLeftTrigger : _padCaptureRightTrigger;
            if (!latched && event.padAxis.value >= 0.5f) {
                latched = true;
                auto capture = _padCapture;
                if (capture(isLeft ? input::GamepadButton::LeftTrigger : input::GamepadButton::RightTrigger)) {
                    return true;
                }
            } else if (latched && event.padAxis.value <= 0.3f) {
                latched = false;
            }
            return true;
        }
    }
    if (event.type == input::EventType::GamepadDevice && !event.padDevice.connected &&
        _padInput.activePad() == event.padDevice.pad) {
        _padRumble.stopAll();
    }
    if (_playerInputBlocked && !_movie && event.type == input::EventType::GamepadButtonDown) {
        return true;
    }
    if (event.type == input::EventType::GamepadButtonDown && acceptsPairedPauseInput() &&
        event.padButton.button == _padBindings.buttonFor(KeyAction::Pause) &&
        event.padButton.button != input::GamepadButton::A &&
        event.padButton.button != input::GamepadButton::B) {
        togglePauseAsKey();
        return true;
    }
    for (const auto &output : _padInput.handle(event, padMode())) {
        applyPadOutput(output);
    }
    syncAnalogPadInputs();
    return true;
}

void Game::updatePad(float dt) {
    for (const auto &output : _padInput.update(dt, padMode())) {
        applyPadOutput(output);
    }
    syncAnalogPadInputs();
    _padRumble.update(dt);
}

void Game::releasePadInput() {
    _padRumble.stopAll();
    for (const auto &output : _padInput.releaseAll()) {
        applyPadOutput(output);
    }
    syncAnalogPadInputs();
}

void Game::syncAnalogPadInputs() {
    const PadMode mode = padMode();
    const bool blocked = _playerInputBlocked && !_movie;
    const glm::vec2 left = blocked ? glm::vec2(0.0f) : _padInput.leftStick();
    const glm::vec2 right = blocked ? glm::vec2(0.0f) : _padInput.rightStick();

    if (_module) {
        if (_module->hasPlayer()) {
            _module->player().setPadMove(mode == PadMode::World ? glm::vec2(left.x, -left.y) : glm::vec2(0.0f));
        }
        if (auto area = _module->area()) {
            if (auto *thirdPerson = area->getCamera<ThirdPersonCamera>(CameraType::ThirdPerson)) {
                thirdPerson->setPadLook(mode == PadMode::World ? right : glm::vec2(0.0f));
            }
            if (auto *firstPerson = area->getCamera<FirstPersonCamera>(CameraType::FirstPerson)) {
                firstPerson->setPadLook(mode == PadMode::FirstPerson ? right : glm::vec2(0.0f));
                firstPerson->setPadMove(mode == PadMode::FirstPerson ? glm::vec2(left.x, -left.y) : glm::vec2(0.0f));
            }
        }
    }
    if (mode == PadMode::Minigame && _screen == Screen::SwoopRace) {
        float steer = left.x != 0.0f ? left.x : right.x;
        _swoopRace.setPadSteer(steer);
    } else {
        _swoopRace.setPadSteer(0.0f);
    }
    if (mode == PadMode::Minigame && _screen == Screen::Turret &&
        (!_coop || (!_coop->miniGameRemoteOwned() && (!_coop->isClient() || _coop->clientOwnsMiniGame())))) {
        glm::vec2 aim = right != glm::vec2(0.0f) ? right : left;
        _turret.setPadAim(aim);
    } else {
        _turret.setPadAim(glm::vec2(0.0f));
    }
}

void Game::applyPadOutput(const PadOutput &output) {
    switch (output.kind) {
    case PadOutput::Kind::Key: {
        auto key = input::KeyEvent(output.pressed, output.key, 0, false);
        handle(output.pressed ? input::Event::newKeyDown(key) : input::Event::newKeyUp(key));
        break;
    }
    case PadOutput::Kind::Navigate: {
        auto event = input::Event::newNavigate(output.navigate);
        if (ConfirmPopup *popup = topShownPopup()) {
            popup->handle(event);
        } else if (!_movie && !_credits) {
            if (auto gui = getScreenGUI()) {
                gui->handle(event);
            }
        }
        break;
    }
    case PadOutput::Kind::Action: {
        // As the action's own key would do, whatever that key is bound to now (or if it is bound to none).
        auto translation = _keymap.translateAction(output.action);
        if (translation.dispatch) {
            if (output.pressed) {
                dispatchKeyAction(*translation.dispatch);
            }
        } else {
            auto key = input::KeyEvent(output.pressed, translation.forward, 0, false);
            handleTranslated(output.pressed ? input::Event::newKeyDown(key) : input::Event::newKeyUp(key));
        }
        break;
    }
    }
}

// The mouse buttons act as the player has them. The pointer is on the
// control the screens shown find under it, or on none; a move no screen
// follows starts the tooltip's wait again.
bool Game::handle(const input::Event &event) {
    // With the mouse buttons reversed, each acts as the other.
    const bool button = event.type == input::EventType::MouseButtonDown || event.type == input::EventType::MouseButtonUp;
    if (button && _options.game.mouse.reverseButtons &&
        (event.button.button == input::MouseButton::Left || event.button.button == input::MouseButton::Right)) {
        input::Event reversed = event;
        reversed.button.button = event.button.button == input::MouseButton::Left ? input::MouseButton::Right : input::MouseButton::Left;
        return handleInput(reversed);
    }
    if (event.type == input::EventType::MouseMotion) {
        auto &tooltip = _services.gui.guis.tooltip();
        tooltip.beginPointerMove();
        const bool taken {handleInput(event)};
        tooltip.endPointerMove();
        return taken;
    }
    return handleInput(event);
}

bool Game::handleInput(const input::Event &rawEvent) {
    if (rawEvent.isGamepad()) {
        return handlePad(rawEvent);
    }
    // Either Shift is the alternate actions key: pressing one holds it and
    // releasing one lets it go. While a menu, the credits or a popup holds
    // the input, a Shift is taken only when its keymap row lets menus take
    // it; otherwise the key stays as it was when the menu opened.
    const bool menuHoldsInput = holdsInputAsMenu(_screen) || _credits || (_confirmPopup && _confirmPopup->isVisible()) ||
                                (_tutorialPopup && _tutorialPopup->isVisible()) ||
                                (_datapadBox && _datapadBox->isVisible());
    if ((rawEvent.type == input::EventType::KeyDown || rawEvent.type == input::EventType::KeyUp) &&
        (rawEvent.key.code == input::KeyCode::LeftShift || rawEvent.key.code == input::KeyCode::RightShift) &&
        (!menuHoldsInput || _menusTakeAlternateActions[rawEvent.key.code == input::KeyCode::LeftShift ? 0 : 1])) {
        _alternateActionsHeld = rawEvent.type == input::EventType::KeyDown;
    }
    // While the player's input is held only releases pass, except to a movie,
    // which takes the input while it plays.
    if (_playerInputBlocked && !_movie && rawEvent.type != input::EventType::KeyUp &&
        rawEvent.type != input::EventType::MouseButtonUp) {
        return true;
    }
    // The left button's state follows its every press and release, before any
    // screen takes them.
    if ((rawEvent.type == input::EventType::MouseButtonDown || rawEvent.type == input::EventType::MouseButtonUp) &&
        rawEvent.button.button == input::MouseButton::Left) {
        _leftButtonHeld = rawEvent.type == input::EventType::MouseButtonDown;
    }
    // In KotOR the right button's every press and release starts and ends the
    // mouse-look hold, whatever screen takes them.
    if (!isTSL() &&
        (rawEvent.type == input::EventType::MouseButtonDown || rawEvent.type == input::EventType::MouseButtonUp) &&
        rawEvent.button.button == input::MouseButton::Right) {
        _mouseLookHeld = rawEvent.type == input::EventType::MouseButtonDown;
    }
    if (isCoolingDown(rawEvent)) {
        return true;
    }
    if (_credits) {
        _credits->handle(rawEvent);
        return true;
    }
    if (rawEvent.type == input::EventType::KeyDown && acceptsPairedPauseInput() &&
        (rawEvent.key.code == _keymap.keyFor(KeyAction::PauseKey) ||
         (rawEvent.key.code == _keymap.keyFor(KeyAction::Pause) && _coop->hasReadyPrompt()))) {
        if (!rawEvent.key.repeat) {
            togglePauseAsKey();
        }
        return true;
    }
    // The message box on top takes the input first.
    if (ConfirmPopup *popup = topShownPopup()) {
        // The drawn pointer keeps following the mouse while the popup takes
        // the input.
        if (rawEvent.type == input::EventType::MouseMotion) {
            // The game's cursor position too (focus state, the next click's
            // pick): setting only the drawn pointer left it where it was when
            // the pop-up came up (a player joining: the host's Accept / Decline).
            handleMouseMotion(rawEvent.motion);
        } else if ((rawEvent.type == input::EventType::MouseButtonDown || rawEvent.type == input::EventType::MouseButtonUp) &&
                   rawEvent.button.button == input::MouseButton::Left) {
            _pointer->setPressed(rawEvent.type == input::EventType::MouseButtonDown);
        }
        popup->handle(rawEvent);
        // A release belongs to whatever saw the press: swallowing it here left
        // mouse-look (and the hidden pointer) stuck on once the pop-up closed.
        if (input::FocusTracker::reachesGameUnderModal(rawEvent.type)) {
            handleTranslated(rawEvent);
        }
        return true;
    }

    // In the world, keys go through the player's bindings (keymap.2da
    // defaults): an action the game performs, or the key the existing
    // handlers expect for it (eval/spec/p1_ui.md, "Key bindings").
    if (handleChatInput(rawEvent)) {
        return true;
    }
    input::Event event = rawEvent;
    bool keyEvent = event.type == input::EventType::KeyDown || event.type == input::EventType::KeyUp;
    if (keyEvent && !_movie && _screen == Screen::InGame && _cameraType == CameraType::ThirdPerson) {
        auto translation = _keymap.translate(event.key.code);
        if (translation.dispatch) {
            if (event.type == input::EventType::KeyUp) {
                return true;
            }
            if (event.key.repeat || dispatchKeyAction(*translation.dispatch)) {
                return true;
            }
        } else {
            event.key.code = translation.forward;
            if (event.key.code == input::KeyCode::Unknown) {
                return true;
            }
        }
    }

    return handleTranslated(event);
}

bool Game::isPopupVisible() const {
    return _confirmPopup && _confirmPopup->isVisible();
}

bool Game::relativeMouseMode() const {
    // In play the cursor is also held while the mouse turns the camera, unless a
    // popup takes the input.
    bool wanted = _relativeMouseMode;
    if (!wanted && _screen == Screen::InGame && _cameraType == CameraType::ThirdPerson && !hasModalPanel()) {
        auto camera = getActiveCamera();
        wanted = camera && camera->isMouseLookMode();
    }
    bool screenUsesIt = _screen == Screen::InGame || _screen == Screen::Turret;
    return input::FocusTracker::allowRelativeMouse(wanted && screenUsesIt && !_movie, isPopupVisible(), true);
}

void Game::releaseHeldInput(const std::vector<input::Event> &releases) {
    for (auto &event : releases) {
        if (isPopupVisible()) {
            _confirmPopup->handle(event);
        }
        handleTranslated(event);
    }
}

bool Game::handleTranslated(const input::Event &event) {
    switch (event.type) {
    case input::EventType::KeyDown:
        if (handleKeyDown(event.key)) {
            return true;
        }
        break;
    case input::EventType::MouseMotion:
        if (handleMouseMotion(event.motion)) {
            return true;
        }
        break;
    case input::EventType::MouseButtonDown:
        if (handleMouseButtonDown(event.button)) {
            return true;
        }
        break;
    case input::EventType::MouseButtonUp:
        if (handleMouseButtonUp(event.button)) {
            return true;
        }
        break;
    default:
        break;
    }

    if (!_movie) {
        auto gui = getScreenGUI();
        if (gui && gui->handle(event)) {
            return true;
        }
        // Let menus handle text entry and key capture before taking the pause binding.
        if (event.type == input::EventType::KeyDown && isPairedPersonalMenu() &&
            event.key.code == _keymap.keyFor(KeyAction::Pause)) {
            if (!event.key.repeat) {
                togglePauseAsKey();
            }
            return true;
        }
        // Escape on a screen that did not take it: close it (keymap "GUI").
        if (event.type == input::EventType::KeyDown && !event.key.repeat &&
            event.key.code == input::KeyCode::Escape && handleEscape()) {
            return true;
        }
        switch (_screen) {
        case Screen::InGame: {
            if (_party.handle(event)) {
                return true;
            }
            auto camera = getActiveCamera();
            if (camera && camera->handle(event)) {
                return true;
            }
            if (_module->handle(event)) {
                return true;
            }
            break;
        }
        case Screen::SwoopRace:
            if (_coop && _coop->miniGameRemoteOwned()) {
                return true; // a guest has the controls: the host's keys do nothing
            }
            if (_coop && _coop->isClient() && event.type == input::EventType::KeyDown &&
                event.key.code == input::KeyCode::Escape && _coop->clientQuitMiniGame()) {
                return true; // the owner lets go: the host plays it out
            }
            if (_swoopRace.handle(event)) {
                return true;
            }
            break;
        case Screen::Turret:
            if (_coop && (_coop->miniGameRemoteOwned() || (_coop->isClient() && !_coop->clientOwnsMiniGame()))) {
                return true;
            }
            if (_coop && _coop->isClient() && event.type == input::EventType::KeyDown &&
                event.key.code == input::KeyCode::Escape && _coop->clientQuitMiniGame()) {
                return true;
            }
            if (_turret.handle(event)) {
                return true;
            }
            break;
        default:
            break;
        }
    }

    return false;
}

bool Game::consumeTimingDiscontinuity() {
    bool discontinuity = _timingDiscontinuity;
    _timingDiscontinuity = false;
    if (discontinuity) {
        // A load: nothing on screen continues from the last tick drawn.
        scene::interp::snapAll();
    }
    return discontinuity;
}

std::optional<glm::ivec2> Game::consumePointerWarp() {
    auto warp = _pointerWarp;
    _pointerWarp.reset();
    return warp;
}

// The frame runs as play stood when it began, input handled before it
// included; a pause asked for during it is taken at its end.
void Game::update(float frameTime) {
    updateFrame(frameTime);
    applyPauseRequest();
    showStartedMoviePicture();
}

void Game::updateFrame(float frameTime) {
    ++_frameCount;
    // Asked last frame from a screen the session's end takes down: now that
    // its call stack has unwound.
    processCoopSessionRequest();
    updateCoopLogPrompt();
    pollCoopPreparation(); // file workers finish on the main thread, even in menus/movies
    pollAsyncSave();       // background save publications adopt and finalize on the main thread
    updatePad(frameTime);
    // Last frame's blend is presentation only: gone before anything else runs.
    scene::interp::restore();
    updateMouseLookPointer();
    // What the pointer is over is picked once a frame, after the frame's
    // mouse moves, and also while paused; a frame without play on the screen,
    // or with a message box over it, leaves the next pick to be made afresh.
    if (_module && _screen == Screen::InGame && !_movie && !topShownPopup()) {
        _module->updateHover();
    } else if (_module) {
        _module->markHoverStale();
    }
    // The death sequence sets how fast the world, its presentation and the
    // fade run this frame. A pending end keeps the death GUI up while its
    // delay lasts, then returns to the main menu once the game is not over.
    updateDeathSequence();
    // The GUIs' clock, their pulses and cycling art, runs through pauses,
    // whatever the screen, and slows with the world under the sequel's
    // gameover panel.
    _services.gui.guis.updateClock(frameTime * _deathTimeScale);
    if (_endGamePending) {
        if (_endGameDelay <= 0.0f) {
            if (!_gameOver) {
                openMainMenu();
                return;
            }
        } else if (_showEndGameGui && !isDeathMessageDisplayed()) {
            displayDeathMessage();
        } else if (!isTSL()) {
            _endGameDelay -= frameTime * _gameSpeed * _deathTimeScale;
        }
    }
    float frameDt = frameTime * _gameSpeed * _deathTimeScale;
    if (_coop) {
        frameperf::Scope coopScope(frameperf::Phase::Coop);
        {
            frameperf::Scope netScope(frameperf::Phase::CoopNet);
            _coop->pollNetwork(frameTime);
        }
        // A guest's movement keys go out in the frame they change, not at the next tick.
        _coop->clientSteerFrame(frameTime);
        // Its commands too (submitCommand); here what the host has not answered yet is kept up.
        _coop->clientCommandFrame(frameTime);
    }
    updateCoopArrivalHold(); // its wait may be over; the state itself comes in a tick, below
    if (_chatInput.isOpen() && (!_coop || _screen != Screen::InGame || _movie)) {
        // A conversation, a menu or the session ending takes the chat line away.
        _chatInput.close();
        if (_coop) {
            _coop->chatLog().setOpen(false);
        }
    }
    if (_coopRecord) {
        frameperf::Scope recordScope(frameperf::Phase::Record);
        recordCoopState(frameTime);
    }
    // A movie runs from the frame after it is started, so the code that
    // started it carries on as if it had already finished, save a script that
    // waits for it. While it runs, the fade is frozen and takes no requests.
    _globalFade.setMovieOverride(static_cast<bool>(_movie));
    _partyKilledAutoPauseDelay = std::max(0.0f, _partyKilledAutoPauseDelay - frameTime);
    updateDeferredAutoPause(frameTime);
    // Every other sound waits while a movie plays and goes on after it
    // (upstream #356); the movie's own audio plays.
    _services.audio.mixer.setSoundsHeldForMovie(static_cast<bool>(_movie), nullptr);
    if (_movie) {
        _worldClockSample.reset();
        _areaMusic.updateMusicFade();
        // Movies play on wall time and hold the simulation: no ticks accrue.
        updateMovie(frameDt);
        if (_coop && _coop->isClient() && _movie) {
            // A co-op client keeps reading the host's state: the host's skip
            // (or its movie ending) is what ends this one.
            frameperf::Scope coopScope(frameperf::Phase::Coop);
            frameperf::Scope tickScope(frameperf::Phase::CoopTick);
            _coop->clientTick(frameDt);
        }
        if (_exitQueryPending && _coop && _coop->guestMovieHeld()) {
            // A guest holding the last picture of the host's movie is not
            // watching a movie the question must not interrupt: it goes
            // through, or the guest would have no way out but the hold's end.
            queryExit();
        }
        return;
    }
    // Scripts that wait at a movie go on once no movie is left to play, and
    // the engine steps held for them after, before anything else the frame
    // does. One that starts another movie stops the frame there, as a movie
    // playing does.
    if (_scriptRunner) {
        _scriptRunner->resumeWaitingRuns();
        if (_scriptRunner->hasWaitingRuns()) {
            return;
        }
    }
    {
        frameperf::Scope musicScope(frameperf::Phase::Present);
        updateMusic(frameTime);
    }

    // Simulation: whole fixed ticks. The developer game speed scales how many
    // ticks a frame runs, never how long a tick is, so the clamp scales too.
    int speed = std::max(1, static_cast<int>(std::ceil(_gameSpeed)));
    const uint64_t frameTicksBefore = _tickCount;
    if (_options.game.variableStep) {
        // Test hosts: one step of exactly this frame's length.
        if (_coop) {
            frameperf::Scope coopScope(frameperf::Phase::Coop);
            _coop->beforeTick();
        }
        frameperf::Scope simScope(frameperf::Phase::Sim);
        frameperf::addTicks(1);
        tick(frameDt);
        if (_coop) {
            frameperf::Scope coopScope(frameperf::Phase::Coop);
            _coop->afterTick();
        }
        checkTickWait();
        speed = 0; // no fixed-step ticks below
    }
    int due = speed == 0 ? 0 : _simClock.advance(static_cast<double>(frameTime) * _gameSpeed, std::max(1, _options.game.maxTicksPerFrame) * speed);
    if (_tickGate) {
        due = static_cast<int>(std::min<uint64_t>(static_cast<uint64_t>(due), _tickAllowance));
    }
    uint64_t ticksBefore = _tickCount;
    for (int i = 0; i < due; ++i) {
        frameperf::Scope simScope(frameperf::Phase::Sim);
        if (_tickGate) {
            --_tickAllowance;
        }
        if (_coop) {
            frameperf::Scope coopScope(frameperf::Phase::Coop);
            _coop->beforeTick();
        }
        // Defer bone pose evaluation on intermediate catch-up ticks: another
        // tick will run before rendering, so only the final tick needs posed
        // bone transforms. Minigames read animated track hooks every tick, so
        // keep full poses while one is active.
        const bool expectMoreTicks = i + 1 < due && !(_tickGate && _tickAllowance == 0);
        const bool applyPose = !expectMoreTicks || static_cast<bool>(_miniGame);
        tick(_simClock.stepSeconds(), applyPose);
        if (_coop) {
            frameperf::Scope coopScope(frameperf::Phase::Coop);
            // A frame that catches up runs its ticks back to back: the host
            // sends one snapshot for them, of the last (CoopSession::afterTick).
            const bool moreTicksFollow = expectMoreTicks && !_movie && !_timingDiscontinuity;
            _coop->afterTick(moreTicksFollow);
        }
        checkTickWait();
        if (_tickGate && _tickAllowance == 0) {
            break;
        }
        if (_movie || _timingDiscontinuity) {
            // A tick blocked on a load or started a movie: the wall time this
            // frame measured is stale, so do not spend it on further ticks.
            _simClock.reset();
            scene::interp::snapAll();
            break;
        }
    }

    frameperf::addTicks(static_cast<int>(_tickCount - ticksBefore));
    if (_coop) {
        frameperf::Scope coopScope(frameperf::Phase::Coop);
        _coop->afterTicks(static_cast<int>(_tickCount - frameTicksBefore));
    }
    // A guest's first state of this visit was applied in a tick above: the
    // loading screen goes in the same frame, and the frame counts as a load.
    updateCoopArrivalHold();

    // Per-frame presentation. Nothing below may change simulation state or
    // draw from the gameplay random stream.
    GameplayRandomForbidden presentation;
    frameperf::Scope presentScope(frameperf::Phase::Present);
    if (_coop) {
        frameperf::Scope coopScope(frameperf::Phase::Coop);
        _coop->present(tickAlpha());
    }
    presentInterpolation();
    updateCamera(frameDt);
    if (_module) {
        updateLeaderVideoEffect();
    }
    auditCutsceneFrame();
    bool updModule = !_movie && _module && worldRunsOnScreen();
    if (updModule && !_paused) {
        _floatingText.update(frameDt);
        updateHostileHilites(frameDt);
    }
    commitTutorialWindow();
    auto gui = getScreenGUI();
    if (gui) {
        gui->update(frameDt);
    }
    if (isPairedPersonalMenu() && _hud) {
        _hud->barkBubble().update(frameDt);
    }
    if (_screen == Screen::MainMenu && _mainMenu && _mainMenu->themeSwitchRequested()) {
        switchMainMenuTheme();
    }
    if (_confirmPopup && _confirmPopup->isVisible()) {
        _confirmPopup->update(frameDt);
    }
    if (_datapadBox && _datapadBox->isVisible()) {
        _datapadBox->update(frameDt);
    }
    if (_tutorialPopup && _tutorialPopup->isVisible()) {
        _tutorialPopup->update(frameDt);
    }
    // Sound modes and TSL's conversation ducking are presentation: they run
    // on every peer, co-op guests included.
    applySoundMode();
    {
        static const std::set<int> kDuckedSoundGroups {kAreaWideAmbientSoundGroup, kLoopingPositionalAmbientSoundGroup};
        _services.audio.mixer.setDucked(isTSL() && isConversationActive(), kDuckedSoundGroups);
    }
    // The tooltip waits in real time, and not at all in free-look.
    if (!_freeLook) {
        _services.gui.guis.tooltip().update(frameTime);
    }
    // The credits run in real time and hold still while the game is paused.
    if (_credits) {
        if (!_paused) {
            _credits->update(frameTime);
        }
        if (_credits->isFinished()) {
            _credits.reset();
        }
    }
    if (_exitQueryPending && !_movie && !_credits) {
        queryExit();
    }
    updateSoloModeQuery();
    updateVisualEffects(_paused ? 0.0f : frameDt);
    updateSceneGraph(frameDt);
    if (!_paused) {
        updateDrawDebug(frameDt);
    }
    if (_showImGui) {
        updateImGui(frameDt);
    }
}

bool Game::isPairedPersonalMenu() const {
    if (!_coop || !_coop->pairedMode() || !_module) {
        return false;
    }
    switch (_screen) {
    case Screen::InGameMenu:
    case Screen::Container:
    case Screen::Store:
    case Screen::Upgrade:
    case Screen::UpgradeSelection:
    case Screen::LabStation:
    case Screen::SaveLoad:
        return true;
    case Screen::CharacterGeneration:
        return static_cast<bool>(levelUpInProgress());
    default:
        return false;
    }
}

bool Game::acceptsPairedPauseInput() const {
    return _coop && _coop->pairedMode() && !_movie &&
           (_screen == Screen::InGame || isPairedPersonalMenu());
}

bool Game::worldRunsOnScreen() const {
    if (isPairedPersonalMenu()) {
        return true;
    }
    switch (_screen) {
    case Screen::InGame:
    case Screen::Conversation:
    case Screen::SwoopRace:
    case Screen::Turret:
    // The world keeps running behind the death sequence.
    case Screen::Death:
        return true;
    case Screen::InGameMenu:
    case Screen::Container:
    case Screen::Store:
    case Screen::Upgrade:
    case Screen::UpgradeSelection:
    case Screen::LabStation:
        return !_options.game.pauseInMenus;
    case Screen::Credits:
        // The end-game check that waits for the credits is a heartbeat.
        return true;
    default:
        return false;
    }
}

void Game::tick(float dt, bool applyPose) {
    // Scene-node writes from here on are simulation; the first of each node
    // this tick keeps its previous transform for render interpolation.
    scene::interp::TickScope interpTick;
    ++_tickCount;
    if (_coop && _coop->isClient()) {
        // A co-op client does not simulate: it plays back the host's state.
        tickCoopClient(dt, applyPose);
        // The stage props' look on the host's replicas (a client spawns
        // none: StagePropDirector::update). This returned before the call
        // below, so a client never ran it.
        if (_tickCount % 15 == 0) {
            _stageProps.update(*this);
        }
        return;
    }
    // The screen fade advances once per tick, before this tick's scripts can
    // replace its request, so every frame rate sees the same fade state.
    {
        GameplayRandomForbidden fade;
        _globalFade.update(dt);
    }
    // Co-op fork: locks on the player's clicks or input that nothing owns.
    updateDialogLocks(dt);
    // The conversation gate's second after arrival (upstream #494) counts in
    // simulation ticks, so a tick-gated or fixed-step run sees the same wait.
    advanceDialogGate(dt);
    // The death sequence slows the world (upstream); 1 otherwise.
    dt *= _deathTimeScale;
    updateCameraType();

    // Requests made by scripts, console handlers or UI code in the previous
    // update execute only after those call stacks have unwound. This precedes
    // deferred module transition handling, so save+transition in one script
    // deterministically captures the source module first.
    {
        frameperf::Scope perfScope(frameperf::Phase::SimSave);
        processPendingSave();
    }
    processPendingScreens();

    if (_partyDefeatPending) {
        _partyDefeatPending = false;
        info("Game: the party is defeated");
        if (_partyDefeatHandler) {
            // Co-op host: the session tells the guests and shows the choice.
            _partyDefeatHandler();
        } else if (!_gameOver) {
            // MERGE-NOTE: single player takes upstream's death sequence
            // (updateTemporaryDeath -> runDeathSequence); our module-side
            // defeat report only starts it when it has not started already.
            runDeathSequence();
        }
    }
    processAutosaveOnEnter();
    processCheckpointOnEnter();
    // Upstream's Auto Level Up NPCs (Party::levelUpByItself) levels a
    // companion as an award pays it; here, while play shows the main
    // interface, a TSL follower that can level up does so by itself rather
    // than showing a mark. Ours: the simulation's tick, on a co-op host or
    // in single player, never on a client.
    if (_module && _screen == Screen::InGame && !(_coop && _coop->isClient())) {
        _party.levelUpFollowersByThemselves();
    }

    if (_tickCount % 15 == 0) {
        _stageProps.update(*this);
    }

    // Pazaak's boxes that waited behind a box over them, as the window's
    // close question, show once nothing is over them, the one put aside
    // first.
    const bool pazaakScreen =
        _screen == Screen::PazaakWager || _screen == Screen::PazaakSetup || _screen == Screen::PazaakBoard;
    if (pazaakScreen && _pazaakSession && !_pazaakBoxes.empty() && !topShownPopup()) {
        showNextPazaakBox();
    }
    // A box over the board, a question or a result, holds it until it
    // closes.
    if (_screen == Screen::PazaakBoard && _pazaakSession && !topShownPopup()) {
        static constexpr float kPazaakOpponentEventDelay = 0.45f;
        if (_pazaakSession->advanceResultPresentation(dt)) {
            if (_pazaakBoard) {
                _pazaakBoard->refresh();
            }
            completePazaakIfReady();
        } else if (_pazaakSession && _pazaakSession->opponentStepDue()) {
            // Each paced step is due a delay after the one before, however
            // long the frame, until one opens a box or starts a result. A
            // step that became due since the last frame, as after the
            // player's End Turn at this frame's start, counts no time until
            // the next, so its wait is never short.
            if (_pazaakStepWasDue) {
                _pazaakOpponentEventElapsed += dt;
            }
            _pazaakStepWasDue = true;
            while (_pazaakSession && _pazaakSession->opponentStepDue() && !topShownPopup() &&
                   _pazaakOpponentEventElapsed >= kPazaakOpponentEventDelay) {
                _pazaakOpponentEventElapsed -= kPazaakOpponentEventDelay;
                if (_pazaakSession->advanceOpponentEvent() == PazaakOpponentEvent::None) {
                    break;
                }
                if (_pazaakBoard) {
                    _pazaakBoard->refresh();
                }
                completePazaakIfReady();
            }
        }
        // While no step is due, as on the player's own turn, the wait starts
        // afresh, so the next step waits the whole delay.
        if (_pazaakSession && !_pazaakSession->opponentStepDue()) {
            _pazaakOpponentEventElapsed = 0.0f;
            _pazaakStepWasDue = false;
        }
    }

    if (!_nextModule.empty()) {
        loadNextModule();
    }
    // Sounds wait while a movie runs and resume once the tick's module
    // transition, if any, has been made.
    _services.audio.mixer.setSoundsHeldForMovie(static_cast<bool>(_movie), nullptr);
    // Passive target selection and party combat mode (upstream). They run on
    // the host and in single player; a co-op guest returned above and shows
    // the host's state.
    syncPartyCombatMode();
    syncEngineCameraMode();
    if (_screen == Screen::InGame && _globalFade.opacity() <= 0.0f) {
        updatePassiveSelection(dt);
        // Each member's party combat mode follows its own targets. A door or
        // placeable stored by a member in combat mode also counts for the
        // members after it in this pass. Leaving the mode lets the next enemy
        // sighting count at once.
        std::shared_ptr<Object> carried;
        for (int i = 0; i < _party.getSize(); ++i) {
            auto member = _party.getMember(i);
            if (!member) {
                continue;
            }
            const Creature *storedCreature = nullptr;
            if (member->partyCombatMode()) {
                if (auto stored = _party.members()[i].lastTarget.resolve()) {
                    if (auto creature = Creature::asCreature(stored)) {
                        storedCreature = &creature->get();
                    } else {
                        carried = std::move(stored);
                    }
                }
            }
            if (member->updatePartyCombatMode(storedCreature, carried.get(), i == 0 && isDeadTargetHoldRunning())) {
                _enemySightingHold = -1.0f;
            }
        }
        syncPartyCombatMode();
    }

    // MERGE-NOTE: minigames run through our MinigameSession (co-op
    // replicated); upstream's swoop/turret lifecycle auto-finish is not wired.
    tickMiniGame(dt);

    if (_module && _module->area()) {
        _party.updateFollowPath();
    }
    updateTemporaryDeath();

    bool updModule = !_movie && _module && worldRunsOnScreen();
    if (updModule && !_paused) {
        _attackMashTime = std::max(0.0f, _attackMashTime - dt);
        // While time is stopped the world clock waits and only the excluded
        // objects' clock runs. The clock advances by the tick, never by wall
        // time, so co-op peers and replays agree.
        if (_timeStopped) {
            advanceTimeStopClock(static_cast<double>(dt));
        } else {
            advanceWorldTime(static_cast<double>(dt));
        }
        advancePlayedTime(dt);
        // Inventory and equipped items are not necessarily area objects.
        // Refresh their readiness before scripts can query item talents.
        for (const auto &[id, object] : _objectById) {
            if (auto *item = dyn_cast<Item>(object.get())) {
                if (item->isRuntimeLive()) {
                    item->refreshSpellReadiness();
                }
            }
        }
        auto updatedModule = _module;
        auto generation = _runtimeSessionGeneration;
        {
            frameperf::Scope perfScope(frameperf::Phase::SimModule);
            updatedModule->update(dt);
        }
        // A movie started in the update holds the rest of the world, and the
        // arrival, until it ends.
        auto current = [&]() {
            return _module == updatedModule && _runtimeSessionGeneration == generation && !_movie;
        };
        if (current()) {
            frameperf::Scope perfScope(frameperf::Phase::SimCombat);
            _combat.update(dt);
        }
        if (current()) {
            _party.runFollowerScripts(dt);
        }
        // Projectiles in flight stand still while time is stopped.
        if (current() && !_timeStopped) {
            _services.game.projectiles.update(dt, *this, _services);
        }
        if (current()) {
            frameperf::Scope perfScope(frameperf::Phase::SimEvents);
            updatedModule->dispatchDueSavedEvents();
            // MERGE-NOTE: natural regeneration is upstream's (Creature::
            // updateRegeneration); our Regeneration pass is gone.
        }
        if (current()) {
            settleFadeArrival();
        }
    }
    // Due events are delivered on every tick the module is live, also while
    // the game is paused or a menu is open over it. Only the world clock
    // waits then, so what comes due is an event posted meanwhile with no delay.
    // While the world is held, creatures new to it still run their creation
    // script and every object its actions, with the clock stopped; an event
    // an action posts is delivered in the same tick.
    const bool moduleLive = updModule || (!_movie && _module && pausesWorld(_screen));
    if (moduleLive && !(updModule && !_paused)) {
        auto heldModule = _module;
        auto generation = _runtimeSessionGeneration;
        auto current = [&]() {
            return _module == heldModule && _runtimeSessionGeneration == generation && !_movie;
        };
        heldModule->dispatchDueSavedEvents();
        if (holdsWorld() && current()) {
            heldModule->runObjectActions();
            if (current()) {
                heldModule->dispatchDueSavedEvents();
            }
        }
    }
    // The room view is redone on every tick the area is there to show,
    // paused, under a menu or in a conversation alike.
    if (_module && _module->area() && !_movie) {
        _module->area()->updateRoomVisibility();
    }
    // The party explores the map wherever it stands on every frame the module
    // is live. An action run while the world is held can still move a member.
    if (moduleLive) {
        _module->area()->updateMapData();
    }
    // A companion brought into being outside the area, such as one the party
    // selection screen shows, runs its creation script on the next tick,
    // whether or not the world is paused.
    if (moduleLive && _module && !_movie) {
        _module->runSpawnScriptsOutsideArea();
    }

    if (_screen == Screen::SwoopRace) {
        settleFadeArrival();
    }

    if (isConversationActive()) {
        clearPlayerHostileActions();
    }
    syncPartyCombatMode();

    // Conversation timing: when an entry ends decides when its scripts run.
    if (_screen == Screen::Conversation && _conversation && !_movie) {
        _conversation->updateSimulation(dt);
    }

    // Model animation is simulation: creatures and doors wait for their
    // animations to finish. It advances here, at the tick rate, so an
    // animation ends on the same tick at any frame rate.
    if (!_movie && getActiveCamera()) {
        auto &sceneGraph = _services.scene.graphs.get(kSceneMain);
        sceneGraph.setUpdateRoots(!_paused);
        frameperf::Scope perfScope(frameperf::Phase::SimAnimation);
        const bool applyModelPose = applyPose || static_cast<bool>(_miniGame);
        sceneGraph.updateModelRoots(dt, applyModelPose);
    }
}

void Game::setTickGate(bool closed) {
    _tickGate = closed;
    if (!closed) {
        _tickAllowance = 0;
    }
    _simClock.reset();
}

void Game::beginTickWait(std::string label, uint64_t untilTick, std::function<bool()> done) {
    _tickWait.untilTick = untilTick;
    _tickWait.done = std::move(done);
    _tickWait.finished = false;
    _tickWait.startTick = _tickCount;
    _tickWait.label = std::move(label);
    if ((_tickWait.done && _tickWait.done()) || _tickCount >= untilTick) {
        _tickWait.finished = true;
        info(LogChannel::Global, "%s: done tick=%u ticks=0", _tickWait.label, _tickCount);
        return;
    }
    if (_tickGate) {
        // Grant exactly the ticks the wait may take. A condition met early
        // takes the rest back in checkTickWait.
        _tickAllowance = untilTick - _tickCount;
    }
    setCommandBlocker([this]() {
        return !_tickWait.finished;
    });
}

void Game::checkTickWait() {
    if (_tickWait.finished) {
        return;
    }
    bool satisfied = _tickWait.done && _tickWait.done();
    if (!satisfied && _tickCount < _tickWait.untilTick) {
        return;
    }
    _tickWait.finished = true;
    if (_tickGate) {
        _tickAllowance = 0;
    }
    info(LogChannel::Global, "%s: %s tick=%u ticks=%u",
         _tickWait.label,
         (satisfied || !_tickWait.done ? "done" : "timeout"),
         _tickCount,
         (_tickCount - _tickWait.startTick));
}

void Game::render() {
    GameplayRandomForbidden presentation;
    if (_movie) {
        _movie->render();
    } else {
        // The credits draw their own background over everything (renderGUI).
        renderScene();
        if (_options.graphics.reshade && _lastRenderedSceneOutput) {
            // ReShade-friendly mode (eval/spec/graphics_preset.md): the GUI
            // goes inside a "reone.ui" debug group, the hook point for a
            // ReShade add-on that renders effects before the UI, and the
            // scene depth is written again after it, so whatever the GUI
            // drew to depth never reaches ReShade.
            writeSceneDepthToWindow();
            _services.graphics.context.pushDebugGroup("reone.ui");
            renderGUI();
            _services.graphics.context.popDebugGroup();
            writeSceneDepthToWindow();
        } else {
            renderGUI();
        }
    }
    renderGamma();
    // The frame is drawn: put the simulated transforms back.
    scene::interp::restore();
}

// The finished frame is drawn over itself with each colour channel raised to
// the gamma, unless that leaves it unchanged.
void Game::renderGamma() {
    const float exponent = _options.graphics.gamma;
    if (exponent == 1.0f || _neutralGamma) {
        return;
    }
    auto &graphics = _services.graphics;
    auto &context = graphics.context;
    const glm::ivec4 viewport = context.viewport();
    if (!_gammaFrame || _gammaFrame->width() != viewport[2] || _gammaFrame->height() != viewport[3]) {
        _gammaFrame = std::make_shared<Texture>("gamma_frame", TextureType::TwoDim, getTextureProperties(TextureUsage::ColorBuffer));
        _gammaFrame->clear(viewport[2], viewport[3], PixelFormat::RGB8);
        _gammaFrame->init();
    }
    context.resetDrawFramebuffer();
    context.copyBackBuffer(*_gammaFrame);
    auto &program = graphics.shaderRegistry.get(ShaderProgramId::postGamma);
    context.useProgram(program);
    program.setUniform("uGammaExponent", exponent);
    context.bindTexture(*_gammaFrame);
    context.withDepthTestMode(DepthTestMode::None, [&graphics]() {
        graphics.context.withBlendMode(BlendMode::None, [&graphics]() {
            graphics.meshRegistry.get(MeshName::quadNDC).draw(graphics.statistic);
        });
    });
}

float Game::presentationAlpha() const {
    // Headless runs and a closed tick gate draw the last tick as it is, so
    // captures and harness checkpoints do not depend on the frame rate.
    if (!_options.game.interpolate || _options.game.variableStep) {
        return 1.0f;
    }
    if ((_options.graphics.headless || _tickGate) && !_interpHeadless) {
        return 1.0f;
    }
    return tickAlpha();
}

void Game::presentInterpolation() {
    float alpha = presentationAlpha();
    scene::interp::apply(alpha);
    recordInterpTrace(alpha);
    // A client's replica and prediction transforms are presented separately
    // above, even with frame interpolation off. No local movement tick will
    // refresh the camera hook for a host-directed walk or cinematic jump.
    const bool replica = _coop && _coop->isClient();
    if ((!replica && !(alpha < 1.0f)) || _cameraType != CameraType::ThirdPerson || !_module || !_module->area()) {
        return;
    }
    // The third-person camera follows the leader as drawn this frame (also
    // when nothing blends, so it settles on the last tick's position).
    _module->area()->update3rdPersonCameraTarget();
}

bool Game::handleKeyDown(const input::KeyEvent &event) {
    if (event.repeat)
        return false;

    if (_screen == Screen::InGame && handleFreeLookKey(event)) {
        return true;
    }
    if (_gameOver && handleDeathSequenceKey(event)) {
        return true;
    }

    if (handleDeveloperKeyDown(event)) {
        return true;
    }

    switch (event.code) {
    case input::KeyCode::F4:
        if (_screen == Screen::InGame) {
            requestQuickSave();
            return true;
        }
        break;

    case input::KeyCode::U:
        // Auto-combat toggle for the leader (the HUD button does the same).
        if (_screen == Screen::InGame) {
            toggleLeaderAutoCombat();
            return true;
        }
        break;

    case input::KeyCode::Minus:
        if (_options.game.developer && _gameSpeed > 1.0f) {
            _gameSpeed = glm::max(1.0f, _gameSpeed - 1.0f);
            return true;
        }
        break;

    case input::KeyCode::Equals:
        if (_options.game.developer && _gameSpeed < 8.0f) {
            _gameSpeed = glm::min(8.0f, _gameSpeed + 1.0f);
            return true;
        }
        break;

    case input::KeyCode::V:
        if (_options.game.developer && _screen == Screen::InGame) {
            toggleInGameCameraType();
            return true;
        }
        break;

    default:
        break;
    }

    return false;
}

bool Game::handleDeveloperKeyDown(const input::KeyEvent &event) {
    if (!_options.game.developer || _screen != Screen::InGame) {
        return false;
    }
    if (!isDeveloperOverlayChord(event)) {
        return false;
    }

    switch (event.code) {
    case input::KeyCode::D:
        _developerOverlay.visible = !_developerOverlay.visible;
        return true;
    case input::KeyCode::T:
        if (!_developerOverlay.visible) {
            _developerOverlay.visible = true;
            _developerOverlay.triggers = true;
        } else {
            _developerOverlay.triggers = !_developerOverlay.triggers;
        }
        return true;
    case input::KeyCode::A:
        if (!_developerOverlay.visible) {
            _developerOverlay.visible = true;
            _developerOverlay.actorLabels = true;
        } else {
            _developerOverlay.actorLabels = !_developerOverlay.actorLabels;
        }
        return true;
    case input::KeyCode::L:
        if (!_developerOverlay.visible) {
            _developerOverlay.visible = true;
            _developerOverlay.actorLabels = true;
            _developerOverlay.longActorLabels = true;
        } else if (!_developerOverlay.actorLabels) {
            _developerOverlay.actorLabels = true;
            _developerOverlay.longActorLabels = true;
        } else {
            _developerOverlay.longActorLabels = !_developerOverlay.longActorLabels;
        }
        return true;
    case input::KeyCode::W:
        if (!_developerOverlay.visible) {
            _developerOverlay.visible = true;
            _developerOverlay.watchedValues = true;
        } else {
            _developerOverlay.watchedValues = !_developerOverlay.watchedValues;
        }
        return true;
    default:
        return false;
    }
}

bool Game::handleMouseMotion(const input::MouseMotionEvent &event) {
    _pointer->setPosition({event.x, event.y});
    _cursorPosition = {event.x, event.y};
    // The world's hover is picked again wherever the pointer moves, a HUD
    // control or the target menu taking the move included.
    if (_module) {
        _module->notePointerMove({event.x, event.y});
    }
    return false;
}

bool Game::handleMouseButtonDown(const input::MouseButtonEvent &event) {
    // Clicks do nothing in free-look.
    if (_freeLook && _screen == Screen::InGame) {
        return true;
    }
    if (event.button == input::MouseButton::Middle && _coop && !_movie && _screen == Screen::InGame) {
        // Co-op: the middle button pings, as the CoopPing key does.
        pingAtCursor();
        return true;
    }
    if (event.button != input::MouseButton::Left) {
        return false;
    }
    _pointer->setPressed(true);
    if (_movie) {
        // A queued movie flagged not skippable ignores the click.
        skipMovie();
        return true;
    }
    return areWorldClicksBlocked();
}

bool Game::handleMouseButtonUp(const input::MouseButtonEvent &event) {
    if (event.button != input::MouseButton::Left) {
        return false;
    }
    _pointer->setPressed(false);
    return areWorldClicksBlocked();
}

// NoClicksFor's lock runs on the world clock, which stands still under a
// screen that holds the world: there it would never lift, and the screen's
// own buttons would take no click (#166: the Endar Spire party selection).
bool Game::areWorldClicksBlocked() const {
    return worldRunsOnScreen() && areClicksBlocked();
}

static int64_t toMillis(std::chrono::steady_clock::duration duration) {
    return std::chrono::duration_cast<std::chrono::milliseconds>(duration).count();
}

Game::PreparedDestinationModule Game::prepareDestinationModule(
    const std::string &name,
    bool initialSaveRestore,
    std::shared_ptr<const resource::SaveWorkingState> workingState) {
    // Content toggles are read once per module load (content_toggles.md).
    refreshContentToggles();
    const auto start = std::chrono::steady_clock::now();
    PreparedDestinationModule prepared;
    prepared.resources = _services.resource.director.prepareModuleLoad(
        name, std::move(workingState));
    if (!prepared.resources || !prepared.resources->structurallyValidated()) {
        throw ValidationException("Destination module was not structurally validated");
    }
    prepared.ifo = prepared.resources->moduleIfo();
    prepared.are = prepared.resources->areaAre();
    prepared.git = prepared.resources->areaGit();
    prepared.name = prepared.resources->moduleName();
    // GIT.UseTemplates is the world-representation discriminator.
    // Mod_IsSaveGame describes the surrounding IFO but cannot turn a
    // template GIT into an authoritative instance graph (or vice versa).
    const bool authoritativeSavedWorld =
        prepared.git &&
        resource::generated::parseGIT(*prepared.git).UseTemplates == 0;
    prepared.context = resolveModuleLoadContext(
        initialSaveRestore, authoritativeSavedWorld);
    validatePreparedDestination(prepared);
    debug(LogChannel::Global, "Module '%s' prepared in %d ms", prepared.name, toMillis(std::chrono::steady_clock::now() - start));
    return prepared;
}

void Game::validatePreparedDestination(
    const PreparedDestinationModule &prepared) const {
    if (!prepared.ifo || !prepared.are || !prepared.git) {
        throw ResourceNotFoundException(
            "Prepared destination is missing IFO/ARE/GIT state");
    }
    auto ifo = resource::generated::parseIFO(*prepared.ifo);
    if (ifo.Mod_Entry_Area.empty()) {
        throw ValidationException("Mod_Entry_Area must not be empty");
    }
    (void)resource::generated::parseARE(*prepared.are);
    (void)resource::generated::parseGIT(*prepared.git);

    // Initial disk restoration may legitimately fall back to an installed
    // module when the save has no archived current-module graph (#325). Only a
    // non-template GIT owns the authoritative ModuleGraph namespace;
    // template-local numbers are not saved identities.
    if (!restoresSavedWorld(prepared.context)) {
        return;
    }

    const auto identityContext = SerializedIdentityContext::moduleGraph(
        prepared.resources->moduleName());
    std::map<uint32_t, std::string> claims;
    auto validateClaims = [&](const resource::Gff &record,
                              SerializedGraphRoot root,
                              const std::string &prefix) {
        for (auto claim : collectSerializedObjectIdClaims(
                 record, identityContext, root)) {
            if (claim.id == kSavedRuntimeModuleObjectId ||
                claim.id == std::numeric_limits<uint32_t>::max()) {
                throw ValidationException(
                    "Invalid authoritative saved ObjectId " +
                    std::to_string(claim.id) + " at " + prefix + claim.path);
            }
            auto [found, inserted] = claims.emplace(
                claim.id, prefix + claim.path);
            if (!inserted) {
                throw ValidationException(
                    "Duplicate authoritative saved ObjectId " +
                    std::to_string(claim.id) + " at " + found->second +
                    " and " + prefix + claim.path);
            }
        }
    };
    validateClaims(
        *prepared.ifo, SerializedGraphRoot::ModuleIfo, "module/");
    validateClaims(
        *prepared.git, SerializedGraphRoot::AreaGit, "area/");

    uint32_t nextObjectId = kFirstRuntimeObjectId;
    if (prepared.ifo->readDword(nextObjectId, "Mod_NextObjId0") &&
        nextObjectId != 0 && nextObjectId < kFirstRuntimeObjectId) {
        throw ValidationException("Invalid Mod_NextObjId0");
    }
    uint64_t nextEffectId = 0;
    if (prepared.ifo->readDword64(nextEffectId, "Mod_Effect_NxtId") &&
        (nextEffectId == kUnassignedEffectId ||
         nextEffectId == std::numeric_limits<EffectId>::max())) {
        throw ValidationException("Invalid Mod_Effect_NxtId");
    }
}

// The world is drawn at the render size and stretched to the screen's
// pixels, which on a high-density display outnumber its units, or at the
// pixels themselves at full resolution.
static glm::ivec2 worldRenderSize(const graphics::GraphicsOptions &options, const graphics::IContext &context) {
    const glm::ivec4 &viewport = context.viewport();
    return options.worldFullResolution ? glm::ivec2(viewport[2], viewport[3]) : glm::ivec2(options.width, options.height);
}

// The GPU work the first frame after a load would otherwise start with, done
// behind the loading screen. Drivers ready a texture in video memory, and a
// render target or pass, on the first draw that uses it: the first frame after
// a load waited on all of the module's textures (and, on the first module of a
// session, on a new render pipeline) at once, in its buffer swap - seconds with
// a large texture pack. Nothing drawn here is shown, and what the first frame
// draws does not change. Off where nothing is drawn (texturewarmup.h).
static void prepareFirstFrame(scene::ISceneGraph &scene, graphics::IContext &context, const graphics::GraphicsOptions &options) {
    if (!graphics::texturewarmup::enabled()) {
        return;
    }
    auto start = std::chrono::steady_clock::now();
    if (options.sceneRender) {
        scene.prepareRender(worldRenderSize(options, context));
    }
    size_t textures = graphics::texturewarmup::warm();
    context.finish();
    float ms = std::chrono::duration<float, std::milli>(std::chrono::steady_clock::now() - start).count();
    info(LogChannel::Global, "First frame prepared behind the loading screen in %.1f ms (%d textures)", ms, textures);
}

static double steadyNowSeconds() {
    return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count();
}

void Game::updateCoopArrivalHold() {
    if (!_coopArrival.held()) {
        return;
    }
    const bool guest = _coop && _coop->isClient() && _module;
    const double now = steadyNowSeconds();
    if (!_coopArrival.release(guest, guest && _coop->clientFirstStateApplied(), now)) {
        return;
    }
    if (guest && !_coop->clientFirstStateApplied()) {
        warn("Co-op: no state from the host " + std::to_string(static_cast<int>(CoopArrivalHold::kMaxSeconds)) +
             " s after the module loaded; showing the world as loaded");
    }
    // Whatever the state built (the party, the guests' characters, the host's
    // spawns) is readied on the GPU like the rest of the module was.
    if (_module && !_movie) {
        prepareFirstFrame(_services.scene.graphs.get(kSceneMain), _services.graphics.context, _options.graphics);
    }
    // The state's own screen stays: the host's conversation, or its movie.
    if (_screen == Screen::Loading && _module && !isConversationActive()) {
        openInGame();
    } else {
        _runtimeSessionPlayable = static_cast<bool>(_module); // as openInGame leaves it
    }
    // The apply took what a load takes: none of it is the world's time, and
    // the frame is a load frame, not a hitch (engine.cpp).
    _timingDiscontinuity = true;
    _worldClockSample.reset();
}

bool Game::loadModule(
    const std::string &name,
    std::string entry,
    bool initialSaveRestore) {
    drainAsyncSave();
    info("Preparing module '" + name + "'");
    // Every module the sequel loads but 950COR opens the music list's songs
    // of its planet, the leading digit of its name.
    if (isTSL() && !name.empty() && std::isdigit(static_cast<unsigned char>(name.front())) &&
        !boost::iequals(name, "950cor")) {
        unlockPlanetSongs(1 << (name.front() - '0'));
    }
    PreparedDestinationModule prepared;
    try {
        prepared = prepareDestinationModule(
            name,
            initialSaveRestore,
            _services.resource.director.committedSaveWorkingState());
    } catch (const std::exception &e) {
        error("Failed preparing module '" + name + "': " + e.what());
        return false;
    }
    return loadPreparedModule(
        std::move(prepared),
        std::move(entry),
        initialSaveRestore,
        /*resourcesCommitted=*/false);
}

// Before anything is stored, leaving the module clears the actions of the
// creature the player controls and of every roster creature and puppet in the
// world, each that can be commanded; what an uncommandable creature was doing
// goes with it.
void Game::clearDepartingActions() {
    const size_t npcCount = isTSL() ? Party::kK2NpcCount : Party::kK1NpcCount;
    for (size_t npc = 0; npc < npcCount; ++npc) {
        if (auto creature = _party.rosterCreature({RosterKind::Npc, static_cast<int>(npc)})) {
            creature->clearAllActions(true);
        }
    }
    if (isTSL()) {
        for (size_t puppet = 0; puppet < Party::kMaxPuppetCount; ++puppet) {
            if (auto creature = _party.rosterCreature({RosterKind::Puppet, static_cast<int>(puppet)})) {
                creature->clearAllActions(true);
            }
        }
    }
    if (auto player = _party.player()) {
        player->clearAllActions(true);
    }
}

// Resident party creatures cross the transition as the same objects, but
// their live action and timer objects still belong to the outgoing Area.
// Capture the save-facing forms of what is left in their queues now and
// reconstruct them only after the destination is authoritative.
std::vector<Game::PartyTransitionState> Game::captureResidentPartyActions() {
    std::vector<PartyTransitionState> states;
    const auto &residentCreatures = _module->area()->getObjectsByType(ObjectType::Creature);
    std::set<const Creature *> captured;
    for (const auto &object : _party.runtimeObjects()) {
        auto creature = std::dynamic_pointer_cast<Creature>(object);
        if (!creature || !captured.insert(creature.get()).second ||
            std::find(residentCreatures.begin(), residentCreatures.end(), creature) == residentCreatures.end()) {
            continue;
        }
        PartyTransitionState state;
        state.creature = creature;
        // A party member's in-progress action with no save form (a talent
        // cast) is dropped rather than refusing the move, as for NPCs; the
        // AI picks a new action in the destination.
        state.actions.actions = creature->saveActionSnapshot(true);
        for (auto &action : state.actions.actions) {
            // Bind references while their source registry is authoritative.
            // Preserve the exact runtime incarnation rather than
            // reinterpreting its numeric ID.
            state.actionReferencesBound.push_back(action.bindObjectReferences(*this));
        }
        // Pending delayed commands are events of the outgoing module. They
        // stay in its queue and are stored with it.
        states.push_back(std::move(state));
    }
    return states;
}

// Destination structure and the source snapshot are both viable. Technical
// teardown belongs on the commit side of that boundary: a rejected destination
// or failed snapshot must not abort an otherwise valid gameplay session.
void Game::endSourceSession(const std::string &destination) {
    abortPazaak();
    // MERGE-NOTE: minigames are our MinigameSession (co-op replicated); it
    // ends here in place of upstream's swoop/turret lifecycle teardown.
    endMiniGame();
    // The loading screen is already up here (withLoadingScreen changes the
    // screen first), so a conversation the transition cuts off is found by its
    // own state too: left running, its participants would keep their
    // in-conversation flag in the next module (for co-op, a leader held "in
    // conversation" keeps every guest out of the world).
    if (_conversation && (_screen == Screen::Conversation || _conversation->isRunning())) {
        _conversation->cleanupForModuleTransition();
    }
    // A station open across the change has nothing to return to; left
    // listed, it could not be opened again until a load.
    _stationReturnScreens.clear();
    releasePopupsUnderStation();
    // Every module starts the conversation's top panel afresh, taken down,
    // and no bark of the module left stays on screen.
    if (_dialog) {
        _dialog->takeDownTopPanel();
        _dialog->resetTopPanel();
    }
    clearBarkBubble();

    if (_module) {
        // The source snapshot is already frozen. Module retirement now owns
        // the full Area-departure boundary itself.
        retireActiveModuleRuntime();
    }

    // Do not carry a displayed or pending batch, indicator, or GUI controls
    // across module teardown. OnLoad events start a new batch for the
    // destination module.
    _floatingText.reset();
    _statusSummary.reset();
    if (_hud) {
        _hud->resetStatusSummaryPresentation();
    }
}

// The module itself needs a transient runtime identity even though it is not
// serialized. Keep that allocation clear of identities explicitly owned by the
// saved IFO graph (notably the Area).
void Game::publishDestinationModule(const std::string &name, const resource::Gff &ifo, bool restoringSavedWorld) {
    if (restoringSavedWorld) {
        reserveSavedObjectIds(ifo, SerializedIdentityContext::moduleGraph(name), SerializedGraphRoot::ModuleIfo);
    }
    std::shared_ptr<Module> destinationModule;
    std::vector<std::shared_ptr<Object>> noObsolete;
    replaceRuntimeObjectGraph(
        noObsolete,
        [&]() {
            destinationModule = restoringSavedWorld ? newSavedModule() : newModule();
            if (restoringSavedWorld) {
                registerSavedModuleReferenceTarget(destinationModule, SerializedIdentityContext::moduleGraph(name));
            }
        },
        [&]() noexcept {
            _module = std::move(destinationModule);
            // A module starts with the camera on a stick.
            _cameraMode = kOnAStickCameraMode;
            _engineCameraMode = kOnAStickCameraMode;
            _updatedCameraType.reset();
        });
}

// Publish the exact runtime incarnations already bound in their source graph.
// Do not look up their serialized numbers again in the destination.
void Game::restorePartyTransitionState(std::vector<PartyTransitionState> &states) {
    for (auto &state : states) {
        auto creature = state.creature.resolve();
        if (!creature) {
            continue;
        }
        creature->_savedEffects.clear();
        creature->_savedActionQueue = std::move(state.actions);
        creature->_savedActionReferencesBound = std::move(state.actionReferencesBound);
        creature->_savedRuntimeParsed = true;
        creature->_savedRuntimePublished = false;
        creature->_actions.clear();
        creature->_publishedSavedActions.clear();
        creature->refillForceShieldPools();
        // A member arrives with its hand items unlit and unheld.
        creature->resetHandPower();
    }
}

// A companion following the party out of a module, and in TSL a puppet in the
// party, is saved to its roster record as it leaves, while what it refers to
// is still there. The player character and a companion under control cross as
// they are.
std::vector<Game::TravellingCompanion> Game::captureTravellingCompanions() {
    std::vector<TravellingCompanion> companions;
    const auto &residentCreatures = _module->area()->getObjectsByType(ObjectType::Creature);
    const auto travel = [&](const RosterIdentity &identity, const std::shared_ptr<Creature> &creature) {
        if (std::find(residentCreatures.begin(), residentCreatures.end(), creature) == residentCreatures.end()) {
            return;
        }
        TravellingCompanion companion;
        companion.identity = identity;
        companion.creature = creature;
        companion.record = SaveWideSnapshotBuilder::availableNpcRecord(*this, *creature);
        companions.push_back(std::move(companion));
    };
    for (const auto &member : _party.members()) {
        const auto &creature = member.creature;
        if (!creature || !_party.isCompanion(member) || creature == _party.player() ||
            creature == _party.actualPlayer()) {
            continue;
        }
        const auto identity = _party.rosterIdentity(*creature);
        if (identity && identity->kind == RosterKind::Npc && identity->slot == member.npc) {
            travel(*identity, creature);
        }
    }
    for (int puppet : _party.persistedState().puppetIds) {
        const RosterIdentity identity {RosterKind::Puppet, puppet};
        if (auto creature = _party.rosterCreature(identity)) {
            travel(identity, creature);
        }
    }
    return companions;
}

// Each companion and puppet is made again from its roster record in the
// module it arrives in: a new object that takes up its effects anew and runs
// its creation script again. A companion's place in the party stays, naming
// no one, until the vacant followers come back from their records; a puppet
// stays in the party's puppets until it is made again.
void Game::retireTravellingCompanions(std::vector<TravellingCompanion> &companions) {
    for (auto &companion : companions) {
        auto creature = companion.creature.resolve();
        if (!creature || _party.rosterCreature(companion.identity) != creature) {
            continue;
        }
        saveRosterRecord(companion.identity, std::move(companion.record));
        _party.vacateMemberEntries(*creature);
        _party.releaseRosterSlot(*creature);
        destroyRuntimeObjectGraph(creature);
    }
}

// The TSL globals that count a human, beast or droid confusion power as at work.
static constexpr std::array<const char *, 3> kConfusionActiveGlobals {"000_Human_Conf_Active", "000_Beast_Conf_Active", "000_Droid_Conf_Active"};

bool Game::loadPreparedModule(
    PreparedDestinationModule prepared,
    std::string entry,
    bool initialSaveRestore,
    bool resourcesCommitted,
    std::shared_ptr<const resource::SaveWorkingState> sourceWorkingState) {
    const std::string name = prepared.name;
    info("Loading module '" + name + "'");
    const auto loadStart = std::chrono::steady_clock::now();
    auto phaseStart = loadStart;
    const auto endPhase = [&name, &phaseStart](const char *phase) {
        const auto now = std::chrono::steady_clock::now();
        debug(LogChannel::Global, "Module '%s' %s took %d ms", name, phase, toMillis(now - phaseStart));
        phaseStart = now;
    };
    drainAsyncSave();
    _transitionInProgress = true;
    struct TransitionGuard {
        bool &value;
        ~TransitionGuard() { value = false; }
    } transitionGuard {_transitionInProgress};
    // Equipment read during the load waits for its place in it; none of it
    // outlives the load.
    struct EquippedOnLoadGuard {
        std::vector<EquippedOnLoad> &kept;
        ~EquippedOnLoadGuard() { kept.clear(); }
    } equippedOnLoadGuard {_equippedOnLoad};

    // Restoring a save is the only load an authored script may see as such,
    // and only while it runs: the flag falls away on completion, on failure
    // and on the way out of any exception.
    _loadingFromSaveGame = initialSaveRestore;
    struct LoadFromSaveGuard {
        bool &value;
        ~LoadFromSaveGuard() { value = false; }
    } loadFromSaveGuard {_loadingFromSaveGame};

    std::vector<PartyTransitionState> partyTransitionState;
    std::vector<TravellingCompanion> travellingCompanions;
    bool entryAutosaved = false;

    // Exit scripts are part of the source module's last observable state. The
    // resulting working state remains a candidate until the resource/runtime
    // commit below; a capture failure leaves the source graph authoritative.
    if (_module) {
        // In TSL leaving a module counts no confusion as still at work, so
        // each confusion power is offered again.
        if (isTSL()) {
            for (const auto &global : kConfusionActiveGlobals) {
                setGlobalNumber(global, 0);
            }
        }
        try {
            _module->area()->runOnExitScript();
        } catch (const std::exception &e) {
            error("Source module exit script failed: " + std::string(e.what()));
            return false;
        }
        clearDepartingActions();
        // Co-op: a guest's character is not one of the party's creatures that
        // cross as they are. Its state is taken now, while it is still here.
        if (_coop) {
            _coop->beforeModuleChange(!initialSaveRestore);
        }
        // A console-chosen leader does not take local orders past the module.
        _party.forgetConsoleLeader();
        sourceWorkingState = prepareCurrentModuleWorkingState(name);
        if (!sourceWorkingState) {
            return false;
        }

        try {
            partyTransitionState = captureResidentPartyActions();
            travellingCompanions = captureTravellingCompanions();
        } catch (const std::exception &e) {
            error(
                "Unable to snapshot Party transition state: " +
                std::string(e.what()));
            return false;
        }

        // Re-entering the same module must inspect the snapshot just captured,
        // not the previously committed visit, and a module that discards its
        // own saved state on entry is built afresh. Other destinations are
        // unaffected because the candidate changed only the source archive
        // and the discarded group.
        if (boost::iequals(_module->name(), name) ||
            modulesDiscardedOnEntering(name).count(boost::to_lower_copy(name)) > 0) {
            try {
                prepared = prepareDestinationModule(
                    name, initialSaveRestore, sourceWorkingState);
            } catch (const std::exception &e) {
                error("Failed preparing snapshotted module '" + name +
                      "': " + e.what());
                return false;
            }
        }

        // Entering a module can write the autosave first, from the state the
        // game is leaving and before the destination exists, so loading it
        // enters the module again.
        if (autosavesOnEntering(name)) {
            writeEntryAutosave(prepared, entry, sourceWorkingState);
            entryAutosaved = true;
        }
        endPhase("leaving the source module");
    }

    bool loaded = false;

    // The party comes from the module being left, rather than from a save or
    // a new game.
    const bool partyCarriedOver = _module && !initialSaveRestore;

    const auto sourceScreen = _screen;
    bool commitStarted = false;
    try {
        withLoadingScreen(name, [this,
                                 &prepared,
                                 &name,
                                 &entry,
                                 initialSaveRestore,
                                 resourcesCommitted,
                                 &sourceWorkingState,
                                 &partyTransitionState,
                                 &travellingCompanions,
                                 &commitStarted,
                                 &loaded,
                                 partyCarriedOver,
                                 entryAutosaved,
                                 &endPhase,
                                 loadStart]() {
            try {
                commitStarted = true;
                _globalFade.request(GlobalFade::Direction::Out);
                endSourceSession(name);
                // No conversation speaks from a module start, a transition's
                // or a save's, until the player arrives.
                closeDialogGate();

                if (!resourcesCommitted) {
                    _services.resource.director.commitModuleLoad(
                        std::move(prepared.resources));
                }
                // The module's resources are now the destination's: a resref
                // scanned before may name other content.
                _coopScriptAnalysis.reset();

                // Resource publication is the only fallible destination commit.
                // Adopt the frozen source snapshot only after it succeeds, so a
                // destination that never publishes does not alter working state.
                if (sourceWorkingState) {
                    _services.resource.director.adoptSaveWorkingState(
                        std::move(sourceWorkingState));
                }

                loadInGameMenus();
                endPhase("loading screen, resources and menus");

                if (_loadScreen) {
                    _loadScreen->setProgress(50);
                }
                render();

                _visualEffectPresenter.clear();
                auto &mainScene = _services.scene.graphs.get(kSceneMain);
                mainScene.clear();
                pruneUnusedResourceCaches();
                logModuleMemorySummary(name, mainScene.nodeCount());
                // A module starts with no conversation under way or asked for.
                setDialogUnderWay(false);
                dropConversationRequest();
                _conversationRequestAdmitted = false;
                if (isTSL()) {
                    _mouseLookHeld = false;
                }

                const auto &ifo = prepared.ifo;
                ModuleLoadContext context = prepared.context;
                bool restoringSavedWorld = restoresSavedWorld(context);

                // Every module start takes its hour length from the module. A
                // restored save has already set the calendar day and time of day
                // from its own module record; any other start (a new game or a
                // transition) keeps the day and time of day the world had and
                // counts them in the destination's hours.
                if (!initialSaveRestore) {
                    restoreWorldTime(*ifo, worldTimeDay(), worldTimeOfDay());
                }

                publishDestinationModule(name, *ifo, restoringSavedWorld);
                _fadeArrival = _globalFade.beginArrival();
                _fadeArrivalModule = _module;
                auto destination = _module;
                auto arrival = _fadeArrival;
                auto stillCurrent = [&]() {
                    return destination == _module && arrival == _fadeArrival;
                };
                destination->load(
                    name,
                    *ifo,
                    *prepared.are,
                    *prepared.git,
                    restoringSavedWorld);
                if (!stillCurrent()) {
                    return;
                }
                if (_coop) {
                    // GIT objects exist and no script has run: co-op load keys.
                    _coop->onModuleStructureLoaded();
                }
                _loadedModules.insert(std::make_pair(name, destination));
                endPhase("building the area");

                // The IFO start fields set the clock for the first fresh module
                // after a new game or a load; later modules carry it on.
                if (_clockStartPending && context == ModuleLoadContext::FreshModule) {
                    const ModuleInfo &info = destination->info();
                    _minutesPerHour = info.minutesPerHour == 0 ? 5 : static_cast<uint8_t>(info.minutesPerHour);
                    _worldTimeMilliseconds =
                        calendarDayIndex(info.startYear, info.startMonth, info.startDay) * millisecondsPerWorldDay() +
                        static_cast<uint64_t>(std::clamp(info.startHour, 0, 23)) * _minutesPerHour * 60000u;
                    _worldTimeFraction = 0.0;
                }
                _clockStartPending = false;

                // Structural construction is complete and the destination module
                // is now the authoritative script caller. Authored gameplay begins
                // here; failures from this point are terminal rather than rolled
                // back as if arbitrary NWScript mutation were transactional. The
                // creatures run their creation scripts on the area's first update,
                // after the events the load has queued.

                // Only a session without a player character gets the default
                // party; one whose controlled companion was taken out keeps its
                // parked player character.
                if (_party.isEmpty() && !_party.actualPlayer()) {
                    loadDefaultParty();
                }
                // A companion or puppet that followed the party here is
                // made again from the record it left with. A follower whose
                // creature was destroyed is still listed with the party, and
                // comes back from its roster record. The party's puppets are
                // made again here too, before the area places the party.
                retireTravellingCompanions(travellingCompanions);
                _party.respawnVacantFollowers();
                for (int puppet : _party.persistedState().puppetIds) {
                    _party.getAvailablePuppet(puppet, true);
                }

                // The game makes restored effects, actions and events visible before
                // authored OnLoad/OnEnter scripts inspect or mutate them. Binding
                // remains explicit and graph-local; only publication moves ahead
                // of the entry hooks.
                //
                // A restored world names the party's representations by party
                // identity. The roster is bound on every path by now - rebuilt
                // from the save on a disk load, carried over on a revisit - so
                // each one claims its identity before saved values bind
                // through it.
                if (restoringSavedWorld) {
                    registerSavedPartyIdentities(
                        *ifo, SerializedIdentityContext::moduleGraph(name));
                }
                bindSavedRuntimeState();

                restorePartyTransitionState(partyTransitionState);
                publishSavedRuntimeState();

                // Whether the world came from persisted state decides what gets
                // restored, not whether the module's authored entry hook runs.
                // Content relies on that hook every time it is entered, including
                // when revisiting a module whose world state is restored. It runs
                // as an event after the area's creature entries.
                destination->signalLoaded();

                // The party is formed anew in the destination: a place that names
                // no one does not come along, the first member there leads, and
                // a party carried over is formed again from its members. The
                // creature under control takes the party's items, each
                // announced once; only then do the other members' carried
                // items join, and a companion leading the party takes the
                // shared inventory.
                _party.removeVacantMembers();
                _party.takeItemsOnModuleLoad();
                signalPartyEquipment();
                if (partyCarriedOver) {
                    _party.formAgainOnModuleLoad();
                }
                if (_party.player() && _party.getLeader() != _party.player()) {
                    _party.passItemsToLeader();
                }
                destination->loadParty(
                    entry,
                    preservesSavedPlacement(context) && !prepared.placesPartyAtEntry);
                if (!stillCurrent()) {
                    return;
                }
                signalKeptEquippedOnLoad();
                endPhase("party and saved state");

                info(LogChannel::Global, "Module '%s' loaded in %d ms", name, toMillis(std::chrono::steady_clock::now() - loadStart));
                deleteSaveGroupOnEnter(name);
                if (!initialSaveRestore && !entryAutosaved) {
                    queueAutosaveOnEnter(name);
                }
                // The area checkpoint (CO-OP_DESIGN.md "Party wipe"): every area
                // entry, loads included, so "Retry this area" always has one.
                // Not for a co-op client, whose world is the host's.
                _checkpointOnEnterPending = !(_coop && _coop->isClient());

                if (_loadScreen) {
                    _loadScreen->setProgress(100);
                }
                render();
                prepareFirstFrame(_services.scene.graphs.get(kSceneMain), _services.graphics.context, _options.graphics);

                // The area's music replaces any menu music. It starts on arrival.
                playMusic("");
                _areaMusic.load(_module->area());

                _globalFade.finishLoading(arrival);
                if (_coop && _coop->isClient() && !isConversationActive()) {
                    // A guest's load ends with the host's first state: the
                    // loading screen stays until it is in (cooparrival.h).
                    _coopArrival.begin(steadyNowSeconds());
                } else if (!isConversationActive()) {
                    openInGame();
                }
                loaded = true;
                // A module whose area declares a minigame starts it (co-op
                // replicated MinigameSession).
                if (_module && _module->area() && _module->area()->hasMinigame()) {
                    startMiniGame();
                }
            } catch (const std::exception &e) {
                error("Failed loading module '" + name + "': " + std::string(e.what()));
                // Source retirement is the commit boundary for an ordinary
                // transition, just as resetGame is for a disk load. Authored or
                // otherwise post-commit failure cannot resurrect the old world;
                // retire the partial destination and land somewhere deliberate.
                retireToMainMenu();
            }
        });
    } catch (const std::exception &e) {
        error("Module load escaped its failure boundary for '" + name +
              "': " + e.what());
        if (!commitStarted) {
            // Loading-screen preparation precedes runtime/resource commit. Its
            // presentation work is reversible without a parallel scene: the
            // authoritative source world remains the current session.
            _screen = sourceScreen;
        } else {
            // A terminal-path dependency failed while retiring the published
            // destination. Do not expose a blank or resurrected old world.
            retireToMainMenu();
        }
        return false;
    }

    // However long that took, none of it was time the game world lived
    // through. Whoever drives the frame clock has to start a new epoch before
    // the next update, or the whole load lands on the world as one enormous
    // step. The world clock does not run during a load either.
    _timingDiscontinuity = true;
    _worldClockSample.reset();
    return loaded;
}

void Game::retireActiveModuleRuntime() {
    _recoveryHeldBy = script::kObjectInvalid;
    _globalFade.invalidateModule();
    _fadeArrival.reset();
    _fadeArrivalModule.reset();
    _lastTarget.reset();
    _nearestObjects.clear();
    // Leaving a module forgets both sightings and both sighting holds, and the
    // autopause delay window and any deferred autopause.
    _autoPauseDelayWindow = 0.0f;
    _deferredAutoPauseDelay = 0.0f;
    _enemySighted = false;
    _mineSighted = false;
    _enemySightingHold = 0.0f;
    _mineSightingHold = 0.0f;
    _lastRenderedSceneOutput = nullptr;
    _runtimeSessionPlayable = false;

    // This is also the failed-destination cleanup boundary. If construction
    // attached only part of the retained party, Area retirement inspects
    // actual residency and safely ignores every not-yet-attached object.
    retireActiveAreaRuntime();

    std::set<uint32_t> sessionObjectIds;
    for (const auto &object : _party.runtimeObjects()) {
        if (object) sessionObjectIds.insert(object->id());
    }

    _coopScriptAnalysis.reset();
    _combat.reset();
    // Leaving a module ends the player's pause and a time stop, and the stop's
    // exclusions go with it. A Time Stop effect applied again afterwards, a
    // restored one included, stops time anew.
    setPausedNow(false);
    _timeStopped = false;
    _timeStopExclusions.clear();
    _module.reset();
    _loadedModules.clear();
    std::vector<std::shared_ptr<Object>> retiredObjects;
    for (const auto &[id, object] : _objectById) {
        if (sessionObjectIds.count(id) == 0) {
            retiredObjects.push_back(object);
        }
    }
    for (const auto &object : retiredObjects) {
        auto graph = collectRuntimeObjectGraph({object});
        for (auto it = graph.rbegin(); it != graph.rend(); ++it) {
            unregisterRuntimeObject(*it);
            // Break Object -> Action -> target Object shared_ptr cycles without
            // invoking arbitrary cancellation scripts during module retirement.
            (*it)->_actions.clear();
            (*it)->_executingActionNode.reset();
        }
    }
    retireSavedObjectGraph();
    // Source module snapshot capture has already completed before
    // endSourceSession() invokes module retirement; drop per-module GFF
    // shadows while preserving session-wide records (NFO/GVT/PT/FAC/INV).
    _saveResourceShadows.clearModuleScoped();
}

void Game::pruneUnusedResourceCaches() {
    // SoundSets own AudioClip refs; sweep them before AudioClips so retired
    // voice/creature sound sets release their clips in the same pass.
    _services.resource.soundSets.pruneUnused();
    _services.resource.audioClips.pruneUnused();
    _services.resource.models.pruneUnused();
    _services.resource.textures.pruneUnused();
    _services.resource.walkmeshes.pruneUnused();
    _services.resource.dialogs.pruneUnused();
    _services.resource.lips.pruneUnused();
    _services.resource.paths.pruneUnused();
    _services.resource.visibilities.pruneUnused();
    _services.resource.gffs.pruneUnused();
}

void Game::logModuleMemorySummary(const std::string &moduleName, size_t sceneNodes) const {
    if (!Logger::instance.isEnabled(LogChannel::Global, LogSeverity::Info)) {
        return;
    }
    ModuleMemorySummary summary;
    summary.process = currentProcessMemory();
    summary.sceneNodes = sceneNodes;
    const auto textureStats = _services.resource.textures.cacheStats();
    summary.textures = textureStats.textures;
    summary.surfaceTextures = textureStats.surfaceTextures;
    summary.iconTextures = textureStats.iconTextures;
    summary.audioClips = _services.resource.audioClips.cacheSize();
    summary.soundSets = _services.resource.soundSets.cacheSize();
    summary.models = _services.resource.models.cacheSize();
    summary.objects = _objectById.size();
    info(formatModuleMemorySummary(moduleName, summary), LogChannel::Global);
}

void Game::retireActiveAreaRuntime() {
    _services.game.projectiles.retireAreaRuntime();
    _areaMusic.unload();
    // The area's rooms go with it. The ambient scale carries on into the next
    // area, which eases it from there.
    _soundRoom = nullptr;
    auto module = _module;
    auto area = module ? module->area() : nullptr;
    if (area) {
        area->retirePartyAreaRuntime();
    }
}

void Game::retireSavedObjectGraph() {
    ++_savedGraphGeneration;
    _reservedSavedObjectIds.clear();
    _reservedSavedIdentityNamespace.reset();
    _reservedSavedObjectIdClaims.clear();
    _objectBySavedId.clear();
    _savedIdByObject.clear();
}

void Game::retireRuntimeSession() {
    // Finish any already-captured background publication before tearing down
    // the session so its on-disk slot completes durably without adopting onto
    // the retiring session.
    drainAsyncSave(/*allowAdopt=*/false, /*finalize=*/true);
    // Stable-frame save capture is synchronous and cannot ordinarily overlap
    // retirement. A re-entrant retirement from an injected/service callback is
    // an invariant violation; the local request owner in processPendingSave()
    // still remains responsible for terminalization.
    if (_saveInProgress) {
        error("Runtime session retirement re-entered synchronous save execution");
    }
    if (_pendingSave) {
        auto request = std::move(*_pendingSave);
        _pendingSave.reset();
        SaveResult cancelled;
        cancelled.status = SaveStatus::Cancelled;
        cancelled.message = "Runtime session retired before save execution";
        finalizeSaveRequest(request, std::move(cancelled));
    }
    ++_runtimeSessionGeneration;
    _coopScriptAnalysis.reset();
    // Sounds played outside a session, the credits' music among them, play
    // at full.
    _services.audio.mixer.jumpAmbientScale(1.0f);
    _globalFade.resetSession();
    disableVideoEffect();
    _fadeArrival.reset();
    _fadeArrivalModule.reset();
    _runtimeSessionPlayable = false;
    _screen = Screen::None;
    _stationReturnScreens.clear();
    releasePopupsUnderStation();
    _lastRenderedSceneOutput = nullptr;

    abortPazaak();
    _lastPazaakResult.reset();
    _pazaakDevelopmentSelectedObjectOverride.reset();
    endMiniGame();

    if (_conversation) {
        _conversation->cleanupForModuleTransition();
        _conversation = nullptr;
    }

    _services.audio.mixer.stopAll();
    _music.reset();
    _loadMusic.reset();
    _loadComesWithMovies = false;
    _movie.reset();
    _musicResRef.clear();
    _fadingAudio.clear();
    _movieQueue.clear();
    _queuedMoviesPlaying = std::queue<QueuedMovie>();
    while (!_moduleTransitionMovies.empty()) {
        _moduleTransitionMovies.pop();
    }
    // A script waiting at a movie belongs to the session left, and never goes
    // on; nor does what was held for it.
    if (_scriptRunner) {
        _scriptRunner->dropWaitingRuns();
    }
    setCursorType(CursorType::Default);
    _cameraType = CameraType::ThirdPerson;
    _savedCameraType = CameraType::ThirdPerson;
    _cameraMode = kOnAStickCameraMode;
    _engineCameraMode = kOnAStickCameraMode;
    _updatedCameraType.reset();
    _followCameraZoom = 1.0f;
    _freeLook = false;
    disableVideoEffect();
    _scriptVideoEffectHeld = false;
    _playerInputBlocked = false;
    _postDialogCharacterSwitch.reset();
    setPausedNow(false);
    _timeStopped = false;
    _timeStopExclusions.clear();
    _timeStopMilliseconds = 0;
    _timeStopFraction = 0.0;
    _partyCombatMode = false;
    _partyCombatLeader.reset();
    _partyCombatArea.reset();
    _keepStealthInDialog = false;
    _relativeMouseMode = false;
    closeDialogGate();

    _statusSummary.reset();
    if (_hud) {
        _hud->resetStatusSummaryPresentation();
    }
    _dialogLocks.clear();
    _tutorialWindowsShown.clear();

    // Drop GUI-owned object selections, conversation participants and
    // container/party bindings before releasing the runtime graph.
    _hud.reset();
    _inGame.reset();
    _dialog.reset();
    _computer.reset();
    _container.reset();
    _storeGUI.reset();
    _partySelect.reset();

    if (_map) {
        _map->retireRuntimeSession();
    }

    // Full-session teardown can follow a partially failed destination load.
    // Retire retained Area residency before Party bindings or the owning
    // Module/Area/Pathfinder disappear. A prior failure cleanup is harmless.
    retireActiveAreaRuntime();

    _combat.reset();
    _party.retireRuntimeSession();

    _visualEffectPresenter.clear();
    _services.scene.graphs.get(kSceneMain).clear();
    _module.reset();
    _loadedModules.clear();

    // Storage retained by actions, effects or presentation holders remains
    // allocated, but every exact runtime incarnation becomes semantically dead
    // before the registry is emptied and numeric IDs may restart.
    while (!_objectById.empty()) {
        // Copy: unregistering erases the map node that owns the reference.
        auto object = _objectById.begin()->second;
        unregisterRuntimeObject(object);
        // Break Object -> Action -> target Object shared_ptr cycles without
        // invoking arbitrary cancellation scripts during session retirement.
        if (object) {
            object->_actions.clear();
            object->_executingActionNode.reset();
        }
    }
    // Party and runtime objects have all been retired, so kSceneMain can be
    // renewed (preserving its render pipeline and surface tables) to release
    // its node arena.
    _services.scene.graphs.renew(kSceneMain);
    pruneUnusedResourceCaches();
    retireSavedObjectGraph();
    _publishedRuntimeObjectIds.clear();
    _nextObjectId = kFirstRuntimeObjectId;
    _effectIds.reset();
    _worldTimeMilliseconds = 0;
    _noClickDay = 0;
    _noClickTime = 0;
    _noClickMilliseconds = 0;
    _coopScriptAnalysis.reset();
    _minutesPerHour = kDefaultMinutesPerHour;
    _worldTimeFraction = 0.0;
    _worldClockSample.reset();
    _clockStartPending = true;

    _nextModule.clear();
    _nextEntry.clear();
    _atStableSavePoint = false;
}

void Game::resetGame() {
    _temporaryDeathRecovery.reset(static_cast<std::uint32_t>(_services.system.clock.millis()));
    _recoveryHeldBy = script::kObjectInvalid;
    _gameOver = false;
    _endGamePending = false;
    _endGameDelay = 0.0f;
    _showEndGameGui = true;
    _lastPartyMemberTempKilled = script::kObjectInvalid;
    _deathTimeScale = 1.0f;
    // A load started from the death panel's own button comes through here, so
    // the death GUIs are taken down rather than destroyed.
    if (_deathMessage) {
        _deathMessage->hide();
    }
    if (_deathDisplay) {
        _deathDisplay->dismiss();
    }
    _lastTarget.reset();
    _lastTargetLook = false;
    _hostileHilites.clear();
    _nearestObjects.clear();
    _tutorialPending.reset();
    if (_tutorial) {
        _tutorialPopup->hide();
        finishTutorialWindow(false);
    }
    retireRuntimeSession();
    if (_coop && _coop->isHost()) _coop->restorePartyPreferences({});

    _quitRequested = false;
    _globalStrings.clear();
    _globalBooleans.clear();
    _globalNumbers.clear();
    _globalLocations.clear();
    _customTokens.clear();
    _saveResourceShadows.clear();

    _party.reset();
    _journal.reset();
    _floatingText.reset();
    _cheatUsed = false;
    _playedTimeFraction = 0.0;
    // The message lists are the session's: a load reads its own back, and a
    // new game starts with none.
    _messageLog.clear();
    // A new game and a load each start the autosave interval afresh.
    _secondsSinceSave = 0.0;
    _services.resource.director.onNewGame();
}

/**
 * Resolve and validate a save without disturbing the running game.
 *
 * Every read goes through the unpublished candidate rather than the director,
 * because the director still answers for the committed session: consulting it
 * here would validate the save that is already loaded. Records that the loader
 * treats as mandatory are proven now, so the failures that used to strand a
 * half-torn-down session are raised while the old one is still authoritative.
 */
Game::PreparedSaveLoad Game::prepareSaveLoad(const resource::SaveSlotDescriptor &slot) {
    PreparedSaveLoad prepared;
    prepared.session = _services.resource.director.prepareGameLoad(slot);

    prepared.saveInfo = decodeSaveGff(
        prepared.session->findMetadata(ResourceId("savenfo", ResType::Res)));
    if (!prepared.saveInfo) {
        throw ResourceNotFoundException("saveinfo.res not found");
    }
    prepared.nfo = resource::parseNFO(*prepared.saveInfo);

    prepared.globalVars = decodeSaveGff(
        prepared.session->findMetadata(ResourceId("globalvars", ResType::Res)));
    if (!prepared.globalVars) {
        throw ResourceNotFoundException("globalvars.res not found");
    }
    (void)resource::parseGVT(*prepared.globalVars);

    // Optional save-wide records are decoded while the candidate is still private.
    prepared.partyTable = decodeSaveGff(
        prepared.session->findMetadata(ResourceId("partytable", ResType::Res)));
    prepared.inventory = decodeSaveGff(
        prepared.session->findWorking(ResourceId("inventory", ResType::Res)));
    prepared.destination = prepareDestinationModule(
        prepared.nfo.lastModule,
        /*initialSaveRestore=*/true,
        prepared.session->workingState());
    // A save with no state for its module, and an autosave taken on the way
    // into a module, rebuild the player from the save's own player list and
    // start the party where the save's parameters say. An autosave into a
    // module the game had already saved restores that module's world.
    auto params = prepared.saveInfo->findStruct("AUTOSAVEPARAMS");
    const bool templateWorld = prepared.destination.context ==
                               ModuleLoadContext::InitialTemplateRestore;
    if (templateWorld || params) {
        prepared.playerInfo = decodeSaveGff(
            prepared.session->findMetadata(ResourceId("pifo", ResType::Ifo)));
        if (!prepared.playerInfo ||
            prepared.playerInfo->getList("Mod_PlayerList").empty()) {
            throw ValidationException(
                templateWorld
                    ? "Template-world save restore requires pifo.ifo player state"
                    : "Autosave restore requires pifo.ifo player state");
        }
        // The player is rebuilt from pifo.ifo after the commit, where an
        // appearance with no model the game can show would strand the load:
        // refuse such a record now, while the current session is untouched.
        if (auto appearances = _services.resource.twoDas.get("appearance")) {
            int appearance = prepared.playerInfo->getList("Mod_PlayerList").front()->getInt("Appearance_Type", -1);
            std::string modelType = appearance >= 0 && appearance < appearances->getRowCount()
                                        ? appearances->getString(appearance, "modeltype")
                                        : std::string();
            if (modelType != "S" && modelType != "L" && modelType != "F" && modelType != "B") {
                throw ValidationException("pifo.ifo: the player's appearance has no model");
            }
        }
        if (!params) {
            throw ValidationException(
                "Template-world save restore requires AUTOSAVEPARAMS");
        }
        prepared.destination.placesPartyAtEntry = !templateWorld;
        PreparedSaveLoad::AutosaveRestoreState autosave;
        autosave.startWaypoint = params->getString("STARTWAYPOINT");
        if (autosave.startWaypoint == "*") {
            autosave.startWaypoint.clear();
        }
        autosave.pauseDay = params->getUint("TIME_PAUSEDAY");
        autosave.pauseTime = params->getUint("TIME_PAUSETIME");
        autosave.loadMusic = params->getString("LOADMUSIC");
        prepared.autosave = std::move(autosave);
    }
    validatePartyLoad(prepared.partyTable.get());

    return prepared;
}

bool Game::loadGame(const resource::SaveSlotDescriptor &slot) {
    drainAsyncSave();
    info(LogChannel::Global, "Loading savegame '%s'", slot.directory.filename().string());

    // Resolve and validate the replacement before anything is given up. A
    // throw here leaves the current session and its mounts untouched, so the
    // player keeps playing instead of being left with nothing to render.
    auto prepared = prepareSaveLoad(slot);

    try {
        // Commit. The old runtime and the old mounts retire together, and only
        // then does the candidate become authoritative: no runtime ever
        // observes the other session's resources.
        // A save loads with no loading-screen music, except an autosave of the
        // world's template, which plays the one it recorded.
        _loadMusicResRef.clear();
        if (prepared.autosave) {
            _loadMusicResRef = prepared.autosave->loadMusic;
        }
        resetGame();
        _services.resource.director.commitGameLoad(std::move(prepared.session));
        restoreCoopLootFromSave();
        return restoreSaveLoad(std::move(prepared));
    } catch (const std::exception &e) {
        // Past the commit boundary the previous session no longer exists and
        // cannot be restored. Retire whatever was half-built and land on a
        // deliberate screen rather than the blank one an abandoned session
        // leaves behind.
        error("Failed restoring savegame '" +
              slot.directory.filename().string() + "': " + std::string(e.what()));
        retireToMainMenu();
        return false;
    }
}

bool Game::restoreSaveLoad(PreparedSaveLoad prepared) {
    const NFO &nfo = prepared.nfo;
    _cheatUsed = nfo.cheatUsed;
    captureSaveResourceShadow({SaveResourceKind::Nfo, {}}, *prepared.saveInfo);

    // The exact plan inspected before reset now replaces the active module
    // owners. A file changing between preparation and this point is a
    // post-commit failure and follows #325's deliberate terminal policy.
    _services.resource.director.commitModuleLoad(
        std::move(prepared.destination.resources));

    // Restore the save-wide faction table before any module objects can query
    // disposition. A missing or malformed optional FAC starts from fresh base
    // data; it must never preserve relationships from the previous save.
    std::optional<IReputes::State> reputesState;
    try {
        if (auto reputesGff = decodeSaveGff(
                _services.resource.director.findSaveWorking(
                    ResourceId("repute", ResType::Fac)))) {
            captureSaveResourceShadow(
                {SaveResourceKind::FactionTable, {}}, *reputesGff);
            reputesState = _services.game.reputes.parse(*reputesGff);
        }
    } catch (const std::exception &e) {
        warn("Game: invalid repute.fac: " + std::string(e.what()));
    }
    if (!reputesState) {
        reputesState = _services.game.reputes.baseState();
    }
    _services.game.reputes.replace(std::move(*reputesState));

    // Deserialize global variables, proven present while the candidate was
    // still unpublished.
    deserializeGlobalVariables(*prepared.globalVars);

    // Deserialize the party from records read before retiring the previous session.
    // A save may contain save-wide state without an instantiated module graph;
    // transition autosaves build the module from templates and the player from pifo.ifo.
    const auto &ifo = prepared.destination.ifo;
    replaceCustomTokens(parseCustomTokens(*ifo));
    std::string entry;
    if (restoresSavedWorld(prepared.destination.context)) {
        captureSaveResourceShadow(
            {SaveResourceKind::ModuleIfo, prepared.destination.name}, *ifo);
        const auto moduleIdentityContext =
            SerializedIdentityContext::moduleGraph(prepared.destination.name);
        prepareSavedRuntimeNamespace(*ifo, moduleIdentityContext);

        // Detached save-wide records are deliberately not traversed here:
        // their ObjectId fields do not claim identities in the module graph.
        reserveSavedObjectIds(
            *prepared.destination.git,
            moduleIdentityContext,
            SerializedGraphRoot::AreaGit);
        if (prepared.autosave) {
            restoreWorldTime(
                *ifo, prepared.autosave->pauseDay, prepared.autosave->pauseTime);
            deserializeParty(
                *prepared.playerInfo,
                prepared.partyTable,
                SerializedIdentityContext::detachedRecord("pifo.ifo"));
            entry = prepared.autosave->startWaypoint;
        } else {
            deserializeParty(*ifo, prepared.partyTable, moduleIdentityContext);
        }
    } else {
        if (!prepared.autosave || !prepared.playerInfo) {
            throw ValidationException(
                "Template-world save restore state was not prepared");
        }
        restoreWorldTime(
            *ifo, prepared.autosave->pauseDay, prepared.autosave->pauseTime);
        deserializeParty(
            *prepared.playerInfo,
            prepared.partyTable,
            SerializedIdentityContext::detachedRecord("pifo.ifo"));
        entry = prepared.autosave->startWaypoint;
    }

    // Party creation clears the detached companion ActionList before binding
    // its representation into the active area.
    auto discardDetachedRosterActions = [](const std::shared_ptr<Creature> &creature) {
        if (!creature) return;
        creature->_savedActionQueue = SavedActionQueue {};
        creature->_savedActionReferencesBound.clear();
        creature->_actions.clear();
        creature->_publishedSavedActions.clear();
    };
    for (const auto &member : _party.members()) {
        if (member.creature && member.creature != _party.player() &&
            member.creature != _party.actualPlayer()) {
            discardDetachedRosterActions(member.creature);
        }
    }
    if (isTSL()) {
        for (int puppet : _party.persistedState().puppetIds) {
            discardDetachedRosterActions(
                _party.getAvailablePuppet(puppet, true));
        }
    }

    // Once the player is loaded, deserialize player's inventory.
    if (prepared.inventory) {
        captureSaveResourceShadow(
            {SaveResourceKind::Inventory, {}}, *prepared.inventory);
        deserializeInventory(*prepared.inventory);
    }

    return loadPreparedModule(
        std::move(prepared.destination),
        std::move(entry),
        /*initialSaveRestore=*/true,
        /*resourcesCommitted=*/true);
}

void Game::validatePartyLoad(const resource::Gff *partyTable) const {
    if (!partyTable) {
        return;
    }

    const auto state = parsePartyTable(*partyTable).party;
    const auto validNpc = [this](int npc) {
        const int count = isTSL()
                              ? static_cast<int>(Party::kK2NpcCount)
                              : static_cast<int>(Party::kK1NpcCount);
        return npc >= 0 && npc < count;
    };
    if (state.controlledNpc != -1 && !validNpc(state.controlledNpc)) {
        throw ValidationException("PartyTable controlled NPC is out of range");
    }
    // The controlled creature binds to its roster slot once the module is up;
    // a slot the table does not list as available would fail only then, past
    // the point where the running session can still be kept.
    if (state.controlledNpc != -1 && !state.npcAvailable[state.controlledNpc]) {
        throw ValidationException("PartyTable controlled NPC is not an available roster member");
    }

    std::set<int> members;
    for (int npc : state.memberIds) {
        if (npc != kNpcPlayer && !validNpc(npc)) {
            throw ValidationException("PartyTable member is out of range");
        }
        if (!members.insert(npc).second) {
            throw ValidationException("PartyTable contains a duplicate member");
        }
    }
    if (state.leader != -1 && state.leader != kNpcPlayer &&
        members.count(state.leader) == 0) {
        throw ValidationException("PartyTable leader is not an active member");
    }

    std::set<int> puppets;
    for (int puppet : state.puppetIds) {
        if (!isTSL() || puppet < 0 ||
            puppet >= static_cast<int>(Party::kMaxPuppetCount)) {
            throw ValidationException("PartyTable puppet is out of range");
        }
        if (!puppets.insert(puppet).second) {
            throw ValidationException("PartyTable contains a duplicate puppet");
        }
    }
}

std::map<int, std::string> Game::parseCustomTokens(
    const resource::Gff &ifoGff) const {

    std::map<int, std::string> result;
    for (const auto &entry : ifoGff.getList("Mod_Tokens")) {
        uint32_t token = 0;
        if (!entry->readDword(token, "Mod_TokensNumber") ||
            token > static_cast<uint32_t>(std::numeric_limits<int>::max())) {
            continue;
        }
        result[static_cast<int>(token)] = entry->getString("Mod_TokensValue");
    }
    return result;
}

void Game::replaceCustomTokens(std::map<int, std::string> tokens) {
    _customTokens = std::move(tokens);
}

void Game::deserializeGlobalVariables(resource::Gff &gvtGff) {
    captureSaveResourceShadow({SaveResourceKind::GlobalVars, {}}, gvtGff);
    GVT gvt = resource::parseGVT(gvtGff);
    _globalStrings.clear();
    _globalBooleans.clear();
    _globalNumbers.clear();
    _globalLocations.clear();

    for (auto &[name, value] : gvt.strings) {
        setGlobalString(name, value);
    }

    for (auto &[name, value] : gvt.booleans) {
        setGlobalBoolean(name, value);
    }

    for (auto &[name, value] : gvt.numbers) {
        setGlobalNumber(name, value);
    }

    for (auto &[name, value] : gvt.locations) {
        auto &[pos, rot] = value;
        setGlobalLocation(name, std::make_shared<Location>(pos, rot));
    }
}

void Game::deserializeParty(
    resource::Gff &ifoGff,
    const std::shared_ptr<Gff> &ptGff,
    const SerializedIdentityContext &moduleIdentityContext) {
    resetGalaxyMap();

    std::shared_ptr<Gff> pcGff;
    const auto &players = ifoGff.getList("Mod_PlayerList");
    if (!players.empty()) {
        const int controlledNpc =
            ptGff ? parsePartyTable(*ptGff).party.controlledNpc : -1;
        // K2 may mark the controlled module creature primary even while
        // pc.utc holds a distinct canonical player. PARTYTABLE is authoritative.
        if (controlledNpc != -1) {
            try {
                pcGff = decodeSaveGff(
                    _services.resource.director.findSaveWorking(ResourceId("pc", ResType::Utc)));
            } catch (const std::exception &e) {
                warn("Game: invalid pc.utc: " + std::string(e.what()));
            }
        }
    }

    publishPartyRuntimeState(ifoGff, ptGff, pcGff, moduleIdentityContext);
}

void Game::publishPartyRuntimeState(
    resource::Gff &ifoGff,
    const std::shared_ptr<resource::Gff> &ptGff,
    const std::shared_ptr<resource::Gff> &pcGff,
    const SerializedIdentityContext &moduleIdentityContext) {
    if (ptGff) {
        captureSaveResourceShadow({SaveResourceKind::PartyTable, {}}, *ptGff);
        deserializeGalaxyMap(*ptGff);
        uint32_t gold = 0;
        if (ptGff->readDword(gold, "PT_GOLD")) {
            _party.takeGold(_party.gold());
            _party.giveGold(gold);
        }

        uint32_t xp = 0;
        if (ptGff->readDword(xp, "PT_XP_POOL")) {
            // Restore the party pool before any member is added; members keep
            // their own saved experience and companions catch up with the pool.
            _party.setXP(xp);
        }

        std::vector<float> costMultipliers;
        for (const auto &entry : ptGff->getList("PT_COST_MULT_LIST")) {
            costMultipliers.push_back(entry->getFloat("PT_COST_MULT_VALUE", 1.0f));
        }
        _party.setItemCostMultipliers(std::move(costMultipliers));

        replacePartyTable(parsePartyTable(*ptGff));
        deserializePazaakPartyTable(*ptGff);
    }

    const auto &players = ifoGff.getList("Mod_PlayerList");
    if (players.empty()) {
        return;
    }

    // The player's record is read as a party member's.
    const auto &playerRecord = *players.front();
    auto modulePlayer = newObjectFromRecord<Creature>(
        playerRecord, moduleIdentityContext,
        [&playerRecord, &moduleIdentityContext](Creature &creature) {
            creature.deserializeAsPartyMember(playerRecord, moduleIdentityContext);
        },
        std::string(kSceneMain), *this, _services);
    modulePlayer->captureSaveRecord(
        *players.front(), moduleIdentityContext, {SaveRecordOriginKind::ModulePlayer, {}});
    if (modulePlayer->tag().empty()) {
        modulePlayer->setTag(kObjectTagPlayer);
    }

    auto actualPlayer = modulePlayer;
    const auto &partyState = _party.persistedState();
    // PT_CONTROLLED_NP, not Mod_IsPrimaryPlr, defines whether pc.utc is the
    // canonical player distinct from the currently controlled module creature.
    if (partyState.controlledNpc != -1 && pcGff) {
        const auto pcIdentityContext =
            SerializedIdentityContext::detachedRecord("pc.utc");
        actualPlayer = newCreature(*pcGff, pcIdentityContext);
        actualPlayer->captureSaveRecord(
            *pcGff, pcIdentityContext, {SaveRecordOriginKind::PrimaryPlayerUtc, {}});
    }

    _party.setPlayer(modulePlayer);
    _party.setActualPlayer(actualPlayer);
    if (partyState.controlledNpc != -1 &&
        !_party.bindRosterCreature(
            {RosterKind::Npc, partyState.controlledNpc}, modulePlayer)) {
        throw ValidationException(
            "Controlled NPC could not bind its logical roster slot");
    }

    if (ptGff) {
        deserializePartyMembers(*ptGff);
        deserializeJournal(*ptGff);
    } else {
        _party.addMember(kNpcPlayer, actualPlayer);
    }
}

void Game::registerSavedPartyIdentities(
    const resource::Gff &ifoGff,
    const SerializedIdentityContext &moduleIdentityContext) {
    auto claim = [&](const resource::Gff &record) {
        uint32_t kind = 0;
        if (!record.readDword(kind, "PartyIdKind")) {
            return;
        }
        const int slot = record.getInt("PartyIdSlot");
        std::shared_ptr<Creature> creature;
        switch (kind) {
        case kSavedPartyIdentityCanonicalPlayer:
            creature = _party.actualPlayer();
            break;
        case kSavedPartyIdentityPuppet:
            creature = _party.rosterCreature({RosterKind::Puppet, slot});
            break;
        case kSavedPartyIdentityNpc:
            creature = _party.rosterCreature({RosterKind::Npc, slot});
            break;
        default:
            break;
        }
        // A slot the party no longer holds leaves its identity unclaimed, and
        // a saved value that names it reads as the invalid object.
        if (!creature) {
            return;
        }
        registerSavedObjectIdentity(
            record.getUint("ObjectId"), creature, moduleIdentityContext,
            /*assignIdentity=*/false);
    };
    for (const auto &player : ifoGff.getList("Mod_PlayerList")) {
        claim(*player);
    }
    for (const auto &record : ifoGff.getList("Mod_PartyObjIds")) {
        claim(*record);
    }
}

Game::PartyTable Game::parsePartyTable(const resource::Gff &ptGff) const {
    PartyTable table;
    Party::PersistedState &state = table.party;
    state.pcName = ptGff.getString("PT_PCNAME");
    // GFF labels are capped at sixteen bytes. KotOR II stores the
    // component count under this exact truncated label.
    state.itemComponent = ptGff.getUint("PT_ITEM_COMPONEN");
    state.itemChemical = ptGff.getUint("PT_ITEM_CHEMICAL");
    state.swoopUpgrades[0] = ptGff.getUint("PT_SWOOP1");
    state.swoopUpgrades[1] = ptGff.getUint("PT_SWOOP2");
    state.swoopUpgrades[2] = ptGff.getUint("PT_SWOOP3");
    state.playedSeconds = ptGff.getUint("PT_PLAYEDSECONDS");
    uint32_t playedMinutes = ptGff.getUint("PT_PLAYEDMINUTES");
    if (playedMinutes != 0) {
        state.playedSeconds = playedMinutes * 60;
    }
    state.controlledNpc = ptGff.getInt("PT_CONTROLLED_NP", -1);
    state.soloMode = ptGff.getBool("PT_SOLOMODE");

    const auto memberList = ptGff.getList("PT_MEMBERS");
    size_t memberCount = std::min<size_t>(
        std::min<size_t>(ptGff.getUint("PT_NUM_MEMBERS"), memberList.size()), 2);
    for (size_t index = 0; index < memberCount; ++index) {
        int npc = memberList[index]->getInt("PT_MEMBER_ID", -1);
        state.memberIds.push_back(npc);
        if (memberList[index]->getBool("PT_IS_LEADER")) {
            state.leader = npc;
        }
    }

    const auto puppetList = ptGff.getList("PT_PUPPETS");
    size_t puppetCount = std::min<size_t>(
        std::min<size_t>(ptGff.getUint("PT_NUM_PUPPETS"), puppetList.size()),
        Party::kMaxPuppetCount);
    for (size_t index = 0; index < puppetCount; ++index) {
        state.puppetIds.push_back(puppetList[index]->getInt("PT_PUPPET_ID", -1));
    }

    const auto availableNpcs = ptGff.getList("PT_AVAIL_NPCS");
    size_t npcCount = std::min(
        availableNpcs.size(), isTSL() ? Party::kK2NpcCount : Party::kK1NpcCount);
    for (size_t npc = 0; npc < npcCount; ++npc) {
        state.npcAvailable[npc] = availableNpcs[npc]->getBool("PT_NPC_AVAIL");
        state.npcSelectable[npc] = availableNpcs[npc]->getBool("PT_NPC_SELECT", true);
    }

    const auto influences = ptGff.getList("PT_INFLUENCE");
    for (size_t npc = 0; npc < std::min(influences.size(), Party::kMaxNpcCount); ++npc) {
        state.influence[npc] = influences[npc]->getInt("PT_NPC_INFLUENCE", -1);
    }

    const auto availablePuppets = ptGff.getList("PT_AVAIL_PUPS");
    for (size_t puppet = 0;
         puppet < std::min(availablePuppets.size(), Party::kMaxPuppetCount);
         ++puppet) {
        state.puppetAvailable[puppet] =
            availablePuppets[puppet]->getBool("PT_PUP_AVAIL");
        state.puppetSelectable[puppet] =
            availablePuppets[puppet]->getBool("PT_PUP_SELECT", true);
    }

    state.aiState = ptGff.getInt("PT_AISTATE");
    state.followState = ptGff.getInt("PT_FOLLOWSTATE");
    if (auto galaxy = ptGff.findStruct("GlxyMap")) {
        state.galaxyPointCount = galaxy->getUint("GlxyMapNumPnts");
        uint32_t mask = galaxy->getUint("GlxyMapPlntMsk");
        for (size_t planet = 0; planet < Party::kGalaxyPlanetCount; ++planet) {
            state.planetAvailable[planet] = (mask & (1u << planet)) != 0;
            state.planetSelectable[planet] = (mask & (1u << (planet + 16))) != 0;
        }
        state.selectedPlanet = galaxy->getInt("GlxyMapSelPnt", -1);
    }
    state.mapDisabled = ptGff.getBool("PT_DISABLEMAP");
    state.regenerationDisabled = ptGff.getBool("PT_DISABLEREGEN");
    state.forfeitViolation = ptGff.getInt("FORFEITVIOL");
    state.forfeitConditions = ptGff.getInt("FORFEITCONDS");

    for (const auto &entry : ptGff.getList("PT_DLG_MSG_LIST")) {
        table.dialogMessages.push_back(
            {entry->getString("PT_DLG_MSG_SPKR"), entry->getString("PT_DLG_MSG_MSG")});
    }
    // The saved colour is the highlight flag.
    auto logMessage = [](const Gff &entry, const char *colorLabel, const char *typeLabel, const char *textLabel,
                         MessageLog::Buffer buffer) {
        uint8_t color = 0;
        uint32_t type = 0;
        entry.readByte(color, colorLabel);
        entry.readDword(type, typeLabel);
        return MessageLog::Entry {
            type, color == 1 ? MessageLog::Style::Combat : MessageLog::Style::Normal, entry.getString(textLabel), buffer};
    };
    for (const auto &entry : ptGff.getList("PT_FB_MSG_LIST")) {
        table.logMessages.push_back(
            logMessage(*entry, "PT_FB_MSG_COLOR", "PT_FB_MSG_TYPE", "PT_FB_MSG_MSG", MessageLog::Buffer::Messages));
    }
    for (const auto &entry : ptGff.getList("PT_COM_MSG_LIST")) {
        table.logMessages.push_back(
            logMessage(*entry, "PT_COM_MSG_COOR", "PT_COM_MSG_TYPE", "PT_COM_MSG_MSG", MessageLog::Buffer::Combat));
    }
    // PT_TUT_WND_SHOWN holds one bit per tutorial window, eight windows to a
    // byte. A missing field leaves every tutorial unseen.
    const auto tutorialShown = ptGff.getData("PT_TUT_WND_SHOWN");
    const size_t tutorialBytes = std::min(
        tutorialShown.size(), isTSL() ? Party::kTutorialShownBytes : Party::kK1TutorialShownBytes);
    for (size_t byte = 0; byte < tutorialBytes; ++byte) {
        const auto bits = static_cast<uint8_t>(tutorialShown[byte]);
        for (int bit = 0; bit < 8; ++bit) {
            if ((bits & (1 << bit)) != 0) {
                state.tutorialsShown.insert(static_cast<int>(byte) * 8 + bit);
            }
        }
    }
    return table;
}

void Game::replacePartyTable(PartyTable table) {
    // The saved message lists are appended back to the log's lists.
    for (auto &message : table.dialogMessages) {
        _messageLog.addDialog(std::move(message.speaker), std::move(message.text));
    }
    for (auto &message : table.logMessages) {
        _messageLog.add(message.type, message.style, std::move(message.text), message.buffer);
    }
    _party.loadPersistedState(std::move(table.party));
}

void Game::resetGalaxyMap() {
    // K1 takes its planet count from content; K2 ignores the table and always
    // carries sixteen rows.
    auto planetary = _services.resource.twoDas.get("planetary");
    _party.galaxyMap().reset(_gameId, planetary ? planetary->getRowCount() : 0);
}

void Game::deserializeGalaxyMap(resource::Gff &ptGff) {
    _party.galaxyMap().loadFromPartyTable(ptGff);
}

void Game::deserializePazaakPartyTable(resource::Gff &ptGff) {
    const auto &pazaakCards = ptGff.getList("PT_PAZAAKCARDS");
    const auto &pazaakSide = ptGff.getList("PT_PAZSIDELIST");
    // Each title stores its own number of ownership entries, so the saved table
    // is accepted at either authored length and the card-type ID range follows
    // from it.
    size_t expectedCards = isTSL() ? Party::kK2PazaakCardCount : Party::kK1PazaakCardCount;
    size_t cardTypes = expectedCards - 1;
    if (pazaakCards.size() == expectedCards &&
        pazaakSide.size() == Party::kK1PazaakSideDeckSize) {
        Party::PazaakCardCounts counts {};
        Party::PazaakSideDeck sideDeck;
        bool valid = true;
        for (size_t i = 0; i < expectedCards; ++i) {
            counts[i] = pazaakCards[i]->getInt("PT_PAZAAKCOUNT", -1);
            valid = valid && counts[i] >= 0 && counts[i] <= 255;
        }
        bool allEmpty = true;
        bool allSelected = true;
        Party::PazaakCardCounts selectedCounts {};
        for (size_t i = 0; i < sideDeck.size(); ++i) {
            sideDeck[i] = pazaakSide[i]->getInt("PT_PAZSIDECARD", -2);
            allEmpty = allEmpty && sideDeck[i] == -1;
            bool owned = sideDeck[i] >= 0 && static_cast<size_t>(sideDeck[i]) < cardTypes;
            allSelected = allSelected && owned;
            if (owned) {
                ++selectedCounts[sideDeck[i]];
            }
        }
        valid = valid && (allEmpty || allSelected);
        if (allSelected) {
            for (size_t i = 0; i < cardTypes; ++i) {
                valid = valid && selectedCounts[i] <= counts[i];
            }
        }
        if (valid) {
            _party.setPazaakData(std::move(counts), std::move(sideDeck), expectedCards);
        } else {
            warn("Game: invalid Pazaak state in PARTYTABLE.res");
        }
    } else if (!pazaakCards.empty() || !pazaakSide.empty()) {
        warn("Game: invalid Pazaak list sizes in PARTYTABLE.res");
    }

}

void Game::saveNpcState(int npc) {
    // The game bounds the roster flat, then treats an empty slot as nothing to
    // save rather than an error.
    if (npc < 0 || npc >= static_cast<int>(Party::kMaxNpcCount)) {
        return;
    }
    auto creature = _party.getAvailableMember(npc);
    if (!creature) {
        return;
    }

    saveRosterState({RosterKind::Npc, npc}, *creature);
}

void Game::saveRosterState(
    const RosterIdentity &identity,
    const Creature &creature) {
    saveRosterRecord(identity, SaveWideSnapshotBuilder::availableNpcRecord(*this, creature));
}

void Game::saveRosterRecord(
    const RosterIdentity &identity,
    ByteBuffer record) {
    if (!_party.isRosterIdentityValid(identity)) {
        throw ValidationException("Roster slot is outside the title range");
    }
    const std::string prefix =
        identity.kind == RosterKind::Npc ? "availnpc" : "availpup";
    auto committed = _services.resource.director.committedSaveWorkingState();
    if (!committed) {
        committed = std::make_shared<const resource::SaveWorkingState>();
    }
    auto candidate =
        resource::SaveWorkingStateCandidate::fromCommitted(std::move(committed));
    candidate.put(
        ResourceId(prefix + std::to_string(identity.slot), ResType::Utc),
        std::move(record));
    _services.resource.director.adoptSaveWorkingState(candidate.freeze());
}

std::shared_ptr<Creature> Game::materializeRosterCreature(
    const RosterIdentity &identity) {
    if (!_party.isRosterAvailable(identity)) return nullptr;
    if (auto existing = _party.rosterCreature(identity)) return existing;

    const std::string prefix =
        identity.kind == RosterKind::Npc ? "availnpc" : "availpup";
    const std::string name = prefix + std::to_string(identity.slot);
    std::shared_ptr<Gff> record;
    try {
        record = decodeSaveGff(
            _services.resource.director.findSaveWorking(
                ResourceId(name, ResType::Utc)));
    } catch (const std::exception &e) {
        warn("Game: invalid " + name + ".utc: " + std::string(e.what()));
        return nullptr;
    }
    if (!record) {
        warn("Game: missing " + name + ".utc");
        return nullptr;
    }

    // A creature made from its roster record takes the record's word on
    // whether its creation script has run: a companion that has been in the
    // game does not run it, or the heartbeat that follows it, a second time.
    const auto context =
        SerializedIdentityContext::detachedRecord(name + ".utc");
    auto creature = newCreature(*record, context);
    try {
        creature->captureSaveRecord(
            *record,
            context,
            {identity.kind == RosterKind::Npc
                 ? SaveRecordOriginKind::AvailableNpc
                 : SaveRecordOriginKind::AvailablePuppet,
             std::to_string(identity.slot)});
        if (!_party.bindRosterCreature(identity, creature)) {
            throw ValidationException("Could not bind materialized roster creature");
        }
        // Initial restoration performs one graph-wide bind/publication after
        // every object exists. A lazy GetNPCObject call in an
        // already playable session must complete the same detached-record
        // publication for this one newly materialized object immediately.
        if (_runtimeSessionPlayable) {
            creature->resolveSavedReferences(
                [this, context](uint32_t id) {
                    return resolveSerializedObjectReference(id, context);
                });
            creature->bindSavedRuntimeState();
            creature->publishSavedRuntimeState();
        }
    } catch (...) {
        destroyRuntimeObjectGraph(creature);
        throw;
    }
    return creature;
}

bool Game::killRosterCreature(const RosterIdentity &identity) {
    auto creature = _party.rosterCreature(identity);
    if (!creature) {
        _party.clearRosterCreature(identity);
        return false;
    }
    // A creature that leads hands the lead to the player character, quietly,
    // as it starts to fade out, which is at once. The change of leader runs
    // its script at once, and a creature that script kills or destroys is
    // gone already. Otherwise its place in the party stays, naming nothing,
    // and the events still pending for it go with it.
    if (_party.getLeader() == creature) {
        _party.leadWithPlayerCharacter();
        if (_party.rosterCreature(identity) != creature) {
            return true;
        }
    }
    _party.vacateMemberEntries(*creature);
    if (_module) {
        _module->dropPendingEvents(*creature);
    }
    if (_module && _module->area()) {
        _module->area()->retirePartyMemberAreaRuntime(creature);
    }
    destroyRuntimeObjectGraph(creature);
    return true;
}

void Game::deserializePartyMembers(resource::Gff &ptGff) {
    auto savedMembers = ptGff.getList("PT_MEMBERS");
    size_t memberCount = std::min<size_t>(
        std::min<size_t>(ptGff.getUint("PT_NUM_MEMBERS"), savedMembers.size()), 2);
    savedMembers.resize(memberCount);
    auto leader = std::find_if(savedMembers.begin(), savedMembers.end(), [](auto &member) {
        return member->getBool("PT_IS_LEADER");
    });

    auto addMember = [&](resource::Gff &memberGff) {
        int32_t npc = -1;
        if (!memberGff.readInt(npc, "PT_MEMBER_ID")) {
            warn("Game: missing PT_MEMBER_ID");
            return;
        }
        if (_party.isMember(npc)) {
            return;
        }

        const bool controlled =
            npc == _party.persistedState().controlledNpc &&
            _party.player() != _party.actualPlayer();
        auto member = controlled ? _party.player() : _party.getAvailableMember(npc, true);
        if (!member) {
            warn("Game: NPC is not available: " + std::to_string(npc));
            return;
        }
        if (!controlled) {
            _party.spawnIntoPlayerFaction(*member);
        }

        _party.addMember(npc, member);
    };

    // Party leader is the first runtime member. A controlled companion is the
    // module player while pc.utc remains the actual player in limbo.
    if (leader != savedMembers.end()) {
        addMember(**leader);
    }

    auto actualPlayer = _party.actualPlayer();
    // While a companion is controlled in its place, the player character is
    // out of the world and no member of the party; PT_MEMBERS lists only the
    // followers.
    const bool canonicalPlayerIsActive = _party.persistedState().controlledNpc == -1;
    if (canonicalPlayerIsActive && actualPlayer && !_party.isMember(*actualPlayer)) {
        _party.addMember(kNpcPlayer, actualPlayer);
    }

    if (_party.player() != actualPlayer &&
        !_party.isMember(_party.persistedState().controlledNpc)) {
        _party.addMember(_party.persistedState().controlledNpc, _party.player());
    }

    for (auto &savedMember : savedMembers) {
        if (leader == savedMembers.end() || savedMember != *leader) {
            addMember(*savedMember);
        }
    }
}

void Game::deserializeJournal(const resource::Gff &ptGff) {
    for (const auto &jnlEntry : ptGff.getList("JNL_Entries")) {
        std::string plotId(jnlEntry->getString("JNL_PlotID"));
        if (plotId.empty()) {
            warn("Game: missing JNL_PlotID");
            continue;
        }
        int state = jnlEntry->getInt("JNL_State");
        uint32_t date = jnlEntry->getUint("JNL_Date");
        uint32_t time = jnlEntry->getUint("JNL_Time");
        _journal.restoreEntry(std::move(plotId), state, date, time);
    }
}

void Game::deserializeInventory(resource::Gff &inventoryGff) {
    std::shared_ptr<Creature> player = _party.actualPlayer();
    if (!player) {
        return;
    }
    player->deserializeOwnedItems(
        inventoryGff,
        SerializedIdentityContext::detachedRecord("inventory.res"),
        SaveRecordOriginKind::PartyInventoryItem,
        "inventory");
}

bool Game::loadParty() {
    std::shared_ptr<Gff> ifo(_services.resource.gffs.get("module", ResType::Ifo));
    if (!ifo) {
        throw ResourceNotFoundException("module.ifo not found");
    }

    return true;
}

void Game::loadDefaultParty() {
    _party.initializeNewGameState();
    std::string member1, member2, member3;
    _party.defaultMembers(member1, member2, member3);

    // A member without a template is left out.
    std::shared_ptr<Creature> player =
        member1.empty() ? nullptr : newCreatureFromBlueprint(member1);
    if (player) {
        player->setTag(kObjectTagPlayer);
        // The stand-in is the player character, in the player faction.
        // MERGE-NOTE: upstream's Creature::setPC; ours called setIsPC (creature.h owner keeps one).
        player->setPC(true);
        player->setFaction(Faction::Player);
        // Developer option (--immortal-player); upstream made it always immortal.
        player->setImmortal(_options.game.immortalPlayer);
        _party.addMember(kNpcPlayer, player);
        _party.setPlayer(player);
        _party.setActualPlayer(player);
    }
    if (auto companion = member2.empty() ? nullptr : newCreatureFromBlueprint(member2)) {
        companion->setImmortal(_options.game.immortalPlayer);
        companion->equip("g_w_dblsbr001");
        _party.addAvailableMember(0, companion);
        _party.addMember(0, companion);
    }
    if (auto companion = member3.empty() ? nullptr : newCreatureFromBlueprint(member3)) {
        companion->setImmortal(_options.game.immortalPlayer);
        _party.addAvailableMember(1, companion);
        _party.addMember(1, companion);
    }
}

void Game::setCursorType(CursorType type) {
    _pointer->setType(type);
}

bool Game::playVideo(const std::string &name, bool streamingMusic) {
    _moduleTransitionMovies = std::queue<std::string>();
    // A script's movie empties the transition list when it ends.
    _loadComesWithMovies = false;
    return startVideo(name, streamingMusic);
}

// TSL's end scripts keep the games finished, by side, in this global.
static constexpr char kGameCompleteGlobal[] = "GBL_GAME_COMPLETE";

// A global number holds a signed byte, so the record stops at the byte's top.
void Game::tellGameCompleted() {
    const int top = std::numeric_limits<int8_t>::max();
    setGlobalNumber(kGameCompleteGlobal, std::clamp(_options.game.gameCompleted, 0, top));
}

void Game::queueMovie(const std::string &name, bool skippable) {
    const bool queued = std::any_of(_movieQueue.begin(), _movieQueue.end(), [&name](const auto &movie) {
        return movie.name == name;
    });
    if (!queued) {
        _movieQueue.push_back(QueuedMovie {name, skippable});
    }
}

bool Game::playMovieQueue() {
    for (auto &movie : _movieQueue) {
        _queuedMoviesPlaying.push(std::move(movie));
    }
    _movieQueue.clear();
    if (!_movie) {
        playNextMovie();
    }
    return static_cast<bool>(_movie);
}

// Stopping or switching music fades the old track (spec/c04_audio.md).
static constexpr float kMusicFadeSeconds = 0.8f;

void Game::playMusic(const std::string &resRef, resource::IAudioClips *clips) {
    if (_musicResRef == resRef && _musicClips == clips) {
        return;
    }
    _musicClips = clips;
    if (_music) {
        fadeOutAudio(std::move(_music), kMusicFadeSeconds);
        _music.reset();
    }
    _musicResRef = resRef;
    // Menu music suspends the area music.
    if (!resRef.empty()) {
        if (_areaMusic.started()) {
            info("Area music: menu music " + resRef + " suspends the area's music");
        }
        _areaMusic.stopSounds();
    }
}

void Game::fadeOutAudio(std::shared_ptr<audio::AudioSource> source, float seconds) {
    if (!source) {
        return;
    }
    if (seconds <= 0.0f || !source->isPlaying()) {
        source->stop();
        return;
    }
    FadingSource fading;
    fading.from = source->gainFactor();
    fading.source = std::move(source);
    fading.total = seconds;
    fading.left = seconds;
    _fadingAudio.push_back(std::move(fading));
}

// A new game, TSL's character generation and the module picker set the
// loading-screen music from the module's row of the loading-screen table.
void Game::setLoadMusicForModule(const std::string &moduleName) {
    _loadMusicResRef = loadMusicForModule(moduleName);
}

std::string Game::loadMusicForModule(const std::string &moduleName) {
    if (!_loadScreen) {
        _loadScreen = tryLoadGUI<LoadingScreen>();
    }
    return _loadScreen ? _loadScreen->musicResRef(moduleName) : "";
}

// Every loading screen shown with music starts it: the menu music stops;
// nothing starts while transition movies are listed for the load; music that
// is there but not playing is resumed; else the set track starts, looping, in
// the streamed music group, at that group's volume.
void Game::startLoadMusic() {
    playMusic("");
    if (_loadComesWithMovies) {
        return;
    }
    if (_loadMusic) {
        if (!_loadMusic->isPlaying()) {
            _loadMusic->resume();
        }
        return;
    }
    if (_loadMusicResRef.empty()) {
        return;
    }
    _loadMusic = _services.audio.mixer.play(
        _services.resource.audioClips.get(_loadMusicResRef),
        AudioType::Music,
        kMusicSoundGroup,
        1.0f,
        true);
}

// KotOR's loading screen stops the loading music when it goes; both titles
// stop it when the area's sounds start, and TSL when character generation
// ends.
void Game::stopLoadMusic() {
    if (_loadMusic) {
        _loadMusic->stop();
        _loadMusic.reset();
    }
}

// The menu music fades out over 2500 ms; only the sound runs until 750 ms have
// passed, and then the menu music stops at once.
static constexpr uint32_t kMenuMusicFadeMilliseconds = 2500;
static constexpr uint32_t kMenuMusicWaitMilliseconds = 750;

// The wait is real time.
void Game::fadeOutMenuMusic() {
    using namespace std::chrono;
    const auto start = steady_clock::now();
    for (auto elapsed = milliseconds(0); elapsed < milliseconds(kMenuMusicWaitMilliseconds);
         elapsed = duration_cast<milliseconds>(steady_clock::now() - start)) {
        if (_music) {
            _music->setGainScale(1.0f - static_cast<float>(elapsed.count()) / kMenuMusicFadeMilliseconds);
        }
        _services.audio.mixer.render();
        std::this_thread::sleep_for(milliseconds(1));
    }
    playMusic("");
}

// Loading-screen music of the track asked for (ignoring case) leaves the
// loading screen and plays on once through as the background music.
std::shared_ptr<AudioSource> Game::takeLoadMusic(const std::string &resRef) {
    if (!_loadMusic || !boost::iequals(resRef, _loadMusicResRef)) {
        return nullptr;
    }
    auto music = std::move(_loadMusic);
    music->setLooping(false);
    return music;
}

void Game::renderScene() {
    if (!_module || !_options.graphics.sceneRender) {
        _lastRenderedSceneOutput = nullptr;
        return;
    }
    // A station covers the world, which is not drawn while it is up.
    if (isStationScreen(_screen)) {
        return;
    }
    auto &scene = _services.scene.graphs.get(kSceneMain);
    // Camera shake from visual effects moves only the drawn view: the offset
    // goes on for this render and comes straight off again.
    std::shared_ptr<scene::CameraSceneNode> shakenCamera;
    glm::mat4 unshaken(1.0f);
    const glm::vec3 &shake = _visualEffectPresenter.cameraShake();
    if (shake != glm::vec3(0.0f)) {
        if (Camera *camera = getActiveCamera()) {
            shakenCamera = camera->cameraSceneNode();
            if (shakenCamera) {
                unshaken = shakenCamera->localTransform();
                shakenCamera->setLocalTransform(glm::translate(shake) * unshaken);
            }
        }
    }
    captureReflectionProbeIfDue();
    updateConversationFocus();
    // The grading profile follows the module (presentation state only).
    _options.graphics.gradingProfile = graphics::gradingProfileForModule(_module->name());
    auto &output = scene.render(worldRenderSize(_options.graphics, _services.graphics.context));
    if (shakenCamera) {
        shakenCamera->setLocalTransform(unshaken);
    }
    _lastRenderedSceneOutput = &output;
    _services.graphics.uniforms.setLocals(std::bind(&LocalUniforms::reset, std::placeholders::_1));
    _services.graphics.context.useProgram(_services.graphics.shaderRegistry.get(ShaderProgramId::ndcTexture));
    _services.graphics.context.bindTexture(output);
    _services.graphics.meshRegistry.get(MeshName::quadNDC).draw(_services.graphics.statistic);
    _services.graphics.uniforms.setLocals(std::bind(&LocalUniforms::reset, std::placeholders::_1));
}

void Game::updateConversationFocus() {
    auto &gfx = _options.graphics;
    float dt = std::min(_dofFrameTime, 0.25f);
    _dofFrameTime = 0.0f;
    if (!gfx.dof) {
        gfx.dofAmount = 0.0f;
        return;
    }
    // The focus: the dialog camera's own target when it frames the pair,
    // else the speaker's head seen from whatever camera is active.
    bool active = false;
    float focus = gfx.dofFocus;
    if (_screen == Screen::Conversation && _dialog && getActiveCamera()) {
        auto report = _dialog->presentationReport();
        if (report.dialogShot) {
            focus = glm::distance(report.eye, report.target);
            active = true;
        } else if (report.speaker) {
            auto cameraNode = getActiveCamera()->cameraSceneNode();
            if (cameraNode) {
                focus = glm::distance(cameraNode->origin(), report.speaker->position() + glm::vec3(0.0f, 0.0f, 1.6f));
                active = true;
            }
        }
    }
    // Ease in over about 0.4 s and out faster; a focus jump (a new shot) is taken at once.
    float target = active ? 1.0f : 0.0f;
    float rate = active ? 2.5f : 5.0f;
    gfx.dofAmount += (target - gfx.dofAmount) * (1.0f - std::exp(-rate * dt));
    if (std::abs(target - gfx.dofAmount) < 0.002f) {
        gfx.dofAmount = target;
    }
    if (active) {
        gfx.dofFocus = glm::clamp(focus, 0.5f, 30.0f);
    }
}

void Game::captureReflectionProbeIfDue() {
    // A static probe per area, captured on the first in-game frame there
    // (and again when the pipeline is remade, e.g. reflections switched on)
    // at the leader's eye height. Rendering only.
    if (!_options.graphics.reflections) {
        _reflectionProbeArea.clear();
        return;
    }
    if (_screen != Screen::InGame || !_module || !_module->area()) {
        return;
    }
    auto leader = _party.getLeader();
    if (!leader) {
        return;
    }
    auto &scene = _services.scene.graphs.get(kSceneMain);
    std::string key = _module->area()->name() + "|" + scene::renderPipelineKey(_options.graphics);
    if (key == _reflectionProbeArea) {
        return;
    }
    _reflectionProbeArea = key;
    scene.captureReflectionProbe(leader->position() + glm::vec3(0.0f, 0.0f, 1.6f),
                                 {_options.graphics.width, _options.graphics.height});
}

void Game::writeSceneDepthToWindow() {
    auto *depth = _services.scene.graphs.get(kSceneMain).sceneDepth();
    if (!depth) {
        return;
    }
    auto &context = _services.graphics.context;
    context.resetDrawFramebuffer();
    context.useProgram(_services.graphics.shaderRegistry.get(ShaderProgramId::postDepthCopy));
    context.bindTexture(*depth, TextureUnits::gBufDepth);
    context.withViewport(glm::ivec4(0, 0, _options.graphics.width, _options.graphics.height), [this, &context]() {
        context.withDepthTestMode(DepthTestMode::Always, [this, &context]() {
            context.withDepthMask(true, [this, &context]() {
                context.withColorWrites(false, [this]() {
                    _services.graphics.meshRegistry.get(MeshName::quadNDC).draw(_services.graphics.statistic);
                });
            });
        });
    });
}

// Temporary death

// Recovered party members are placed within this radius of where they lie,
// or of their follow point when they are further than kRegroupDistance from
// the leader and the party is not solo.
static constexpr float kRecoveryPlacementRadius = 5.0f;
static constexpr float kRegroupDistance = 40.0f;
// The death fade holds the view for twelve seconds before a one second fade to
// black; hurrying it fades at once over half a second.
static constexpr float kDeathFadeWait = 12.0f;
static constexpr float kDeathFadeLength = 1.0f;
static constexpr float kHurriedFadeLength = 0.5f;
// The sequel's gameover panel runs the world at a quarter of its speed.
static constexpr float kDeathPanelTimeScale = 0.25f;
// The first title's death message.
static constexpr int kStrRefDeathMessage = 42351;
// A script ending the game with the end-game GUI keeps it up this long: the
// sequel never counts it down, the first title counts it in world time.
static constexpr float kEndGameGuiDelayTSL = 60.0f;
static constexpr float kEndGameGuiDelayKotOR = 5.0f;

void Game::updateTemporaryDeath() {
    // Party members lie down only in a module's area: the main menu and
    // character generation have none.
    if (!_module) {
        return;
    }
    // Readiness and game over are common; the second title also waits while
    // a modal panel is up. Pausing the simulation does not hold recovery back.
    if (_gameOver || _screen == Screen::Loading || (isTSL() && hasModalPanel())) {
        return;
    }
    auto &area = *_module->area();

    std::shared_ptr<Creature> reference;
    const auto guest = _coop && _coop->isHost() && _coop->pairedMode() ? _coop->pairedGuestMain() : nullptr;
    bool anyDown = false;
    bool allDown = true;
    auto countMember = [&](const std::shared_ptr<Creature> &creature) {
        // The last member's creature anchors the hostile scan; a member without
        // one keeps the party from counting as fallen.
        reference = creature;
        if (!reference) {
            allDown = false;
        } else if (reference->isTemporarilyDead()) {
            anyDown = true;
        } else {
            allDown = false;
        }
    };
    for (const Party::Member &member : _party.members()) {
        countMember(member.creature);
    }
    if (guest) {
        countMember(guest);
    }
    if (allDown && !_party.members().empty()) {
        if (_partyDefeatHandler) {
            // Co-op host: a party wipe goes to the session, which tells the
            // guests and shows the host the defeat choice (once per wipe).
            if (!_coopDefeatRaised) {
                _coopDefeatRaised = true;
                onPartyDefeated();
            }
        } else {
            runDeathSequence();
        }
    } else {
        _coopDefeatRaised = false;
    }

    const auto milliseconds = _services.system.clock.millis();
    const bool recover = _temporaryDeathRecovery.sample(
        static_cast<std::uint32_t>(milliseconds), anyDown, [&]() {
            if (!reference) {
                return false;
            }
            for (const auto &object : area.getObjectsByType(ObjectType::Creature)) {
                const auto creature = dyn_cast<Creature>(object);
                // Dead nonparty candidates are not excluded by the scan.
                if (!creature || creature == guest || _party.isMember(*creature)) {
                    continue;
                }
                if (!isEnemyReputation(creature->getReputationToward(*reference))) {
                    continue;
                }
                const bool seesMember = std::any_of(
                    _party.members().begin(), _party.members().end(), [&](const Party::Member &member) {
                        return member.creature && creature->perception().seen.count(member.creature->id()) != 0;
                    });
                if (seesMember || (guest && creature->perception().seen.count(guest->id()) != 0)) {
                    _recoveryHeldBy = creature->id();
                    return true;
                }
            }
            _recoveryHeldBy = script::kObjectInvalid;
            return false;
        });
    if (!recover) {
        return;
    }

    auto recoverMember = [&](Creature &creature) {
        if (!creature.isTemporarilyDead()) {
            return;
        }
        const glm::vec3 lying {creature.position()};
        creature.setPosition(area.computeSafeLocation(lying, kRecoveryPlacementRadius, creature, false).value_or(lying));
        area.determineObjectRoom(creature);
        creature.applyEffect(newEffect<ResurrectionEffect>(0), DurationType::Instant);
        // A first attempt may be refused until the creature becomes raiseable.
        creature.setRaiseable(true);
    };
    if (guest) {
        recoverMember(*guest);
    }
    const auto leader = _party.getLeader();
    if (!leader) {
        return;
    }
    // The leader's position is taken before anyone moves. Every member, fallen
    // or not, that ends up too far from it regroups at its follow point.
    const glm::vec3 leaderPosition {leader->position()};
    const auto &members = _party.members();
    for (size_t slot = 0; slot < members.size(); ++slot) {
        const auto &creature = members[slot].creature;
        if (!creature) {
            continue;
        }
        recoverMember(*creature);
        // Only the follow slots have follow points.
        if (slot >= static_cast<size_t>(kPartyFollowSlots) || _party.isSoloMode() ||
            (guest && !_party.canPlayerLead(*creature))) {
            continue;
        }
        const glm::vec3 offset {creature->position() - leaderPosition};
        if (glm::dot(offset, offset) <= kRegroupDistance * kRegroupDistance) {
            continue;
        }
        const glm::vec3 followPoint {_party.followPoint(static_cast<int>(slot))};
        creature->setPosition(area.computeSafeLocation(followPoint, kRecoveryPlacementRadius, *creature, false).value_or(followPoint));
        area.determineObjectRoom(*creature);
    }
}

bool Game::hasModalPanel() const {
    if (_screen == Screen::InGame) {
        return (_confirmPopup && _confirmPopup->isVisible()) || (_tutorialPopup && _tutorialPopup->isVisible()) ||
               (_datapadBox && _datapadBox->isVisible());
    }
    // These exclusive screens own input instead of the world. The complete
    // modal stack of the GUI manager is not exposed to scripts.
    switch (_screen) {
    case Screen::InGameMenu:
    case Screen::Container:
    case Screen::Store:
    case Screen::PartySelection:
    case Screen::UpgradeSelection:
    case Screen::LabStation:
    case Screen::SaveLoad:
    case Screen::PazaakWager:
    case Screen::PazaakSetup:
    case Screen::PazaakBoard:
    case Screen::Death:
    case Screen::MainMenu:
    case Screen::Options:
        return true;
    default:
        return false;
    }
}

void Game::setLastPartyMemberTempKilled(const Creature &creature) {
    if (_party.isMember(creature)) {
        _lastPartyMemberTempKilled = creature.id();
    }
}

// The death sequence ends play: panels close, the title's death message comes
// up, the camera starts orbiting the last party member to fall, and the view
// holds before fading to black. Only a fallen party in a module's area starts it.
void Game::runDeathSequence() {
    _gameOver = true;
    // Every panel closes, a tutorial window about to open included.
    _tutorialPending.reset();
    stopMovement();
    const Camera *view = getActiveCamera();
    const glm::mat4 viewTransform {view ? view->sceneNode()->absoluteTransform() : glm::mat4 {1.0f}};
    exitFreeLook();
    displayDeathMessage();
    auto &camera = *_module->area()->getCamera<ThirdPersonCamera>(CameraType::ThirdPerson);
    const auto fallen = getObjectById(_lastPartyMemberTempKilled);
    if (fallen && fallen->type() == ObjectType::Creature) {
        camera.startDeathOrbit(fallen, viewTransform);
        _cameraType = CameraType::ThirdPerson;
    }
    _globalFade.request(GlobalFade::Direction::Out, kDeathFadeWait, kDeathFadeLength, glm::vec3 {0.0f});
}

void Game::displayDeathMessage() {
    setRelativeMouseMode(false);
    changeScreen(Screen::Death);
    if (isTSL()) {
        if (!_deathDisplay) {
            _deathDisplay = std::make_unique<DeathDisplay>(*this, _services);
            _deathDisplay->init();
        }
        _deathDisplay->present();
    } else {
        if (!_deathMessage) {
            _deathMessage = std::make_unique<ConfirmPopup>(*this, _services);
            _deathMessage->init();
        }
        // Queue end-game so the GUI isn't destroyed in its own callback.
        _deathMessage->show(_services.resource.strings.getText(kStrRefDeathMessage), "", [this]() { requestEndGame(); });
    }
}

bool Game::isDeathMessageDisplayed() const {
    if (isTSL()) {
        return _deathDisplay && _deathDisplay->isPresented();
    }
    return _deathMessage && _deathMessage->isVisible();
}

// Ending the game with the end-game GUI puts the first title's game over, so
// the world slows as after a party wipe and a fallen party starts no death
// sequence of its own. It plays no movie and stops nothing; the world and its
// scripts run on until the game returns to the main menu.
void Game::endGame(bool showGui) {
    _endGamePending = true;
    _showEndGameGui = showGui;
    _endGameDelay = showGui ? (isTSL() ? kEndGameGuiDelayTSL : kEndGameGuiDelayKotOR) : 0.0f;
    if (showGui && !isTSL()) {
        _gameOver = true;
    }
}

// The credits go over whatever is on screen and take every input while they
// are up; the world and its scripts run on underneath.
void Game::startCreditSequence(bool transparentBackground, const std::string &music) {
    if (_credits) {
        return;
    }
    // Credits that cannot be loaded are not shown, so nothing is left up to
    // take the input.
    auto credits = std::make_unique<CreditsGUI>(*this, _services, transparentBackground, music);
    try {
        credits->init();
    } catch (const std::exception &e) {
        error("Game: unable to load the credits: " + std::string(e.what()));
        return;
    }
    _credits = std::move(credits);
    if (++_creditsSequence == 0) {
        ++_creditsSequence;
    }
    _areaMusic.fadeOutSounds();
}

// MERGE-NOTE: for our harness and credits callers. Not to be called from
// inside CreditsGUI itself (it is destroyed here); upstream's CreditsGUI ends
// through isFinished, which Game::update reads.
void Game::endCreditSequence() {
    _credits.reset();
}

void Game::hurryDeathSequence() {
    _globalFade.request(GlobalFade::Direction::Out, 0.0f, kHurriedFadeLength, glm::vec3 {0.0f});
}

// The first title ends the game once the fade to black has finished or an end
// was asked for, and the death message of a scripted end has had its time; its
// world keeps full speed throughout. The sequel's gameover panel slows the
// world for as long as it is up.
void Game::updateDeathSequence() {
    if (isTSL()) {
        _deathTimeScale = _deathDisplay && _deathDisplay->isPresented() ? kDeathPanelTimeScale : 1.0f;
        return;
    }
    if (!_gameOver) {
        return;
    }
    if ((_globalFade.fading() && !_endGamePending) || _endGameDelay > 0.0f) {
        return;
    }
    _gameOver = false;
    _globalFade.stop();
    requestEndGame();
    if (_deathMessage) {
        _deathMessage->hide();
    }
}

Game::LastSaveLaunch Game::launchMostRecentSave() {
    _saveLoad->setMode(SaveLoadMode::LoadAfterDeath);
    _saveLoad->refresh();
    if (_saveLoad->savedGameCount() == 0) {
        return LastSaveLaunch::NoSaves;
    }
    return _saveLoad->launchMostRecentSave() ? LastSaveLaunch::Launched : LastSaveLaunch::Unavailable;
}

// While the game is over and the controlled character lies dead, the menu key
// and the menu page keys hurry the death sequence to black.
bool Game::handleDeathSequenceKey(const input::KeyEvent &event) {
    switch (event.code) {
    case input::KeyCode::Escape:
    case input::KeyCode::U:
    case input::KeyCode::I:
    case input::KeyCode::P:
    case input::KeyCode::K:
    case input::KeyCode::J:
    case input::KeyCode::L:
    case input::KeyCode::M:
    case input::KeyCode::O: {
        auto leader = _party.getLeader();
        if (!leader || !leader->isTemporarilyDead()) {
            return false;
        }
        hurryDeathSequence();
        return true;
    }
    default:
        return false;
    }
}

// END Temporary death

// Free-look toggles on Caps Lock. Neither way works while the leader is in
// combat state; it opens only with nothing queued for the leader and play
// running.
bool Game::handleFreeLookKey(const input::KeyEvent &event) {
    auto leader = _party.getLeader();
    if (event.code == input::KeyCode::CapsLock) {
        if (!_freeLook && _cameraType == CameraType::FirstPerson && _screen == Screen::InGame && _module && _module->area()) {
            // A first-person camera that is not free-look (the developer
            // camera, with no creature): Caps Lock always takes it back to
            // the third-person view, with or without a leader.
            _cameraType = CameraType::ThirdPerson;
            setRelativeMouseMode(false);
            _module->area()->updateRoomVisibility();
            return true;
        }
        if (!leader || leader->isInCombat() || _gameOver) {
            return true;
        }
        if (_freeLook) {
            exitFreeLook();
        } else if (_cameraType == CameraType::ThirdPerson && !leader->hasOrdinaryActionsPending() && !_paused) {
            enterFreeLook();
        }
        return true;
    }
    if (!_freeLook) {
        return false;
    }
    // The turn keys only leave free-look; TSL's also end the party-target mode.
    auto &keybinds = _options.game.activeKeybinds();
    if (keybinds.cameraRotateLeft.check(event.code) || keybinds.cameraRotateRight.check(event.code)) {
        if (isTSL()) {
            cancelPartyItemTarget();
        }
        exitFreeLook();
        return true;
    }
    switch (event.code) {
    // Selection, the solo query and the menu keys only leave free-look.
    case input::KeyCode::V:
    case input::KeyCode::Escape:
    case input::KeyCode::Return:
        exitFreeLook();
        return true;
    case input::KeyCode::Tab:
        exitFreeLook();
        _services.game.guiSounds.play(_services.game.guiSounds.getActionAccepted());
        return true;
    // The pause key and the menu pages leave free-look and then act.
    case input::KeyCode::Pause:
    case input::KeyCode::U:
    case input::KeyCode::I:
    case input::KeyCode::P:
    case input::KeyCode::K:
    case input::KeyCode::J:
    case input::KeyCode::L:
    case input::KeyCode::M:
    case input::KeyCode::O:
        exitFreeLook();
        return false;
    // Keys free-look does not take.
    case input::KeyCode::Space:
    case input::KeyCode::G:
    case input::KeyCode::X:
    case input::KeyCode::Y:
    case input::KeyCode::F5:
        return true;
    default:
        return false;
    }
}

// Entering turns the leader to where the camera looked and looks from its
// head. Free-look is entered and left only in a module's area.
void Game::enterFreeLook() {
    auto leader = _party.getLeader();
    auto &area = *_module->area();
    _module->player().stopMovement();
    auto &thirdPerson = *area.getCamera<ThirdPersonCamera>(CameraType::ThirdPerson);
    auto &firstPerson = *area.getCamera<FirstPersonCamera>(CameraType::FirstPerson);
    leader->setFacing(thirdPerson.facing());
    firstPerson.attach(leader, area.camStyleDefault());
    enableVideoEffect(leader->freeLookVideoEffect());
    _cameraType = CameraType::FirstPerson;
    _freeLook = true;
    // The leader at rest shows its pause or ready loop, never the injured one.
    leader->refreshPauseAnimation();
    setRelativeMouseMode(true);
    area.updateRoomVisibility();
}

void Game::exitFreeLook() {
    if (!_freeLook) {
        return;
    }
    _freeLook = false;
    disableVideoEffect();
    auto &area = *_module->area();
    area.getCamera<FirstPersonCamera>(CameraType::FirstPerson)->detach();
    if (_cameraType == CameraType::FirstPerson) {
        _cameraType = CameraType::ThirdPerson;
    }
    // Out of free-look an injured leader standing in its pause shows the
    // injured pause again.
    if (auto leader = _party.getLeader(); leader && leader->showsPauseReadyAnimation()) {
        leader->refreshPauseAnimation();
    }
    setRelativeMouseMode(false);
    area.updateRoomVisibility();
}

// Free-look ends when play leaves the world, a party member is in combat
// state, or the leader has something queued.
void Game::updateFreeLookExits() {
    if (!_freeLook) {
        return;
    }
    auto leader = _party.getLeader();
    auto &firstPerson = *_module->area()->getCamera<FirstPersonCamera>(CameraType::FirstPerson);
    bool exit = _screen != Screen::InGame || !leader || !firstPerson.isAttached() ||
                leader->hasOrdinaryActionsPending();
    for (int i = 0; !exit && i < _party.getSize(); ++i) {
        auto member = _party.getMember(i);
        if (member && member->isInCombat()) {
            exit = true;
        }
    }
    if (exit) {
        exitFreeLook();
    }
}

void Game::toggleInGameCameraType() {
    switch (_cameraType) {
    case CameraType::FirstPerson:
        if (_party.getLeader()) {
            _cameraType = CameraType::ThirdPerson;
        }
        break;
    case CameraType::ThirdPerson: {
        _module->player().stopMovement();
        std::shared_ptr<Area> area(_module->area());
        auto thirdPerson = area->getCamera<ThirdPersonCamera>(CameraType::ThirdPerson);
        auto firstPerson = area->getCamera<FirstPersonCamera>(CameraType::FirstPerson);
        firstPerson->setPosition(thirdPerson->sceneNode()->origin());
        firstPerson->setFacing(thirdPerson->facing());
        _cameraType = CameraType::FirstPerson;
        break;
    }
    default:
        break;
    }

    setRelativeMouseMode(_cameraType == CameraType::FirstPerson);

    _module->area()->updateRoomVisibility();
}

Camera *Game::getActiveCamera() const {
    if (!_module) {
        return nullptr;
    }
    std::shared_ptr<Area> area(_module->area());
    if (!area) {
        return nullptr;
    }
    return area->getCamera(_cameraType);
}

std::shared_ptr<Object> Game::getObjectById(uint32_t id) const {
    switch (id) {
    case kObjectSelf:
        throw std::invalid_argument("Invalid id: " + std::to_string(id));
    case kObjectInvalid:
        return nullptr;
    default: {
        auto it = _objectById.find(id);
        return it != _objectById.end() ? it->second : nullptr;
    }
    }
}

int Game::scaleDamageForDifficulty(
    int damage,
    const Object &target) const {
    const auto guest = _coop && _coop->isHost() && _coop->pairedMode() ? _coop->pairedGuestMain() : nullptr;
    if (damage <= 0 || !(_party.isMember(target) || (guest && guest->id() == target.id()))) {
        return damage;
    }

    const DifficultyOption &difficulty =
        _services.game.difficultyOptions.get(_options.game.clientDifficulty);
    int scaled = static_cast<int>(
        static_cast<float>(damage) * difficulty.damageMultiplier);
    // diffsettings MinHP1 (off at the game's fixed "normal" column): damage
    // never takes a party member below 1 hit point.
    return applyMinHP1(_services.game.difficultyOptions, scaled, target.currentHitPoints());
}

std::shared_ptr<Object> Game::conversationOwner() const {
    // A station a reply opened (upstream's workbench, #449) shows over the
    // conversation, which stays under way beneath it.
    const bool station = (_screen == Screen::UpgradeSelection || _screen == Screen::LabStation) &&
                         _conversation && _conversation->isRunning();
    if ((_screen != Screen::Conversation && !station) || !_conversation) {
        return nullptr;
    }
    return _conversation->inspectionState().owner;
}

void Game::setAutoCombat(Creature &creature, bool on) {
    creature.setAutoCombat(on);
    if (on) {
        // Co-op host: a guest's character looks around before its first
        // round, so the AI and the fallback attack see a hostile that only
        // just appeared beside it (coop_control guest_auto_combat).
        if (_coop && _coop->isPlayerControlled(creature.id()) && _module && _module->area()) {
            _module->area()->perceiveNow(getObjectById<Creature>(creature.id()));
        }
        creature.requestCombatHandover();
    }
}

void Game::toggleLeaderAutoCombat() {
    if (_coop && _coop->isClient()) {
        // Co-op: the host switches the player's creature's AI.
        if (auto leader = _party.getLeader()) {
            _coop->submitRequest(net::CommandType::AutoCombat, 0, leader->autoCombat() ? 0 : 1);
            leader->setAutoCombat(!leader->autoCombat()); // the button's look until the host's sheet says so
        }
        return;
    }
    if (auto leader = _party.getLeader(); leader && _party.canTakeLocalOrders(*leader)) {
        setAutoCombat(*leader, !leader->autoCombat());
    }
}

// The difficulty settings that shift TSL trap DCs.
static constexpr int kEasyDifficulty = 0;
static constexpr int kDifficultDifficulty = 2;
static constexpr int kTrapDifficultyShift = 5;

int Game::trapDifficultyModifier() const {
    if (!isTSL()) {
        return 0;
    }
    switch (_options.game.clientDifficulty) {
    case kEasyDifficulty:
        return -kTrapDifficultyShift;
    case kDifficultDifficulty:
        return kTrapDifficultyShift;
    default:
        return 0;
    }
}

bool Game::isRuntimeObjectLive(const Object &object) const {
    if (!object.isRuntimeLive()) {
        return false;
    }
    auto found = _objectById.find(object.id());
    return found != _objectById.end() && found->second.get() == &object;
}

bool Game::isRuntimeObjectAttachable(const Object &object) const {
    if (isRuntimeObjectLive(object)) {
        return true;
    }
    if (object._runtimeState != Object::RuntimeState::Constructing ||
        !_stagedRuntimeObjectGraph) {
        return false;
    }
    auto found = _stagedRuntimeObjectGraph->objectById.find(object.id());
    return found != _stagedRuntimeObjectGraph->objectById.end() &&
           found->second.get() == &object;
}

Game::~Game() {
    drainAsyncSave(/*allowAdopt=*/false, /*finalize=*/false);
    shutdownCoopPreparation();
    // Session teardown uses the script runner and other live game services.
    _coop.reset();
    // Take back the obstruction test given to the audio mixer, which calls into the game.
    _services.audio.mixer.setObstructionTest({});
    // An object owns its queued actions and an action can own its target, so
    // an object that converses with itself (or two that target each other) is
    // a shared_ptr cycle nothing else breaks. Drop the queues, without running
    // any callback, so the registry's objects can be freed with the game.
    for (auto &[id, object] : _objectById) {
        object->_actions.clear();
        object->_executingActionNode.reset();
    }
}

void Game::unregisterRuntimeObject(const std::shared_ptr<Object> &object) {
    if (!object) {
        return;
    }
    // Retained storage is no longer an action owner after this boundary.
    // Retire only transient dialogue admissions: arbitrary cancellation scripts
    // must not run while an outgoing or replaced graph is being retired.
    for (const auto &action : object->actions()) {
        if (auto conversation = dyn_cast<StartConversationAction>(action)) {
            conversation->cancel(action, *object);
            action->markCancelled();
        }
    }
    object->_runtimeState = Object::RuntimeState::Retired;
    if (auto creature = std::dynamic_pointer_cast<Creature>(object)) {
        // A PartyTable binding denotes a live runtime object, not storage
        // ownership. Pointer-guarded clearing cannot disturb a replacement
        // that reused the same runtime number.
        _party.clearRosterCreature(*creature);
    }
    auto registered = _objectById.find(object->id());
    if (registered != _objectById.end() &&
        registered->second.get() == object.get()) {
        _objectById.erase(registered);
    }

    // Include the structural Module alias, which deliberately has no reverse
    // serialized identity on the Module object itself.
    for (auto it = _objectBySavedId.begin(); it != _objectBySavedId.end();) {
        if (it->second.lock().get() == object.get()) {
            it = _objectBySavedId.erase(it);
        } else {
            ++it;
        }
    }
    _savedIdByObject.erase(object.get());
}

void Game::destroyRuntimeObjectGraph(const std::shared_ptr<Object> &object) {
    if (!object) {
        return;
    }
    auto graph = collectRuntimeObjectGraph({object});
    // Children cease to exist before their owner. The pointer guard makes this
    // idempotent and protects a newer object if an explicit ID was reused.
    for (auto it = graph.rbegin(); it != graph.rend(); ++it) {
        unregisterRuntimeObject(*it);
    }
}

std::vector<std::shared_ptr<Object>> Game::collectRuntimeObjectGraph(
    const std::vector<std::shared_ptr<Object>> &roots) const {
    std::vector<std::shared_ptr<Object>> pending(roots);
    std::set<const Object *> seen;
    std::vector<std::shared_ptr<Object>> graph;
    while (!pending.empty()) {
        auto current = std::move(pending.back());
        pending.pop_back();
        if (!current || !seen.insert(current.get()).second) {
            continue;
        }
        graph.push_back(current);
        for (auto &owned : current->ownedRuntimeObjects()) {
            pending.push_back(std::move(owned));
        }
    }
    return graph;
}

void Game::discardStagedRuntimeObjects(
    const std::vector<std::shared_ptr<Object>> &objects) {
    if (!_stagedRuntimeObjectGraph) {
        throw ValidationException("No staged runtime object graph is active");
    }
    auto &staged = *_stagedRuntimeObjectGraph;
    for (const auto &object : objects) {
        if (!object) {
            continue;
        }
        auto byId = staged.objectById.find(object->id());
        if (byId != staged.objectById.end() &&
            byId->second.get() == object.get()) {
            staged.objectById.erase(byId);
        }
        for (auto it = staged.objectBySavedId.begin();
             it != staged.objectBySavedId.end();) {
            if (it->second.lock().get() == object.get()) {
                it = staged.objectBySavedId.erase(it);
            } else {
                ++it;
            }
        }
        staged.savedIdByObject.erase(object.get());
        staged.publishedRuntimeObjectIds.erase(object->id());
        staged.reservedSavedObjectIdsToRelease.erase(object->id());
        object->_runtimeState = Object::RuntimeState::Retired;
    }
    staged.candidateObjects.erase(
        std::remove_if(
            staged.candidateObjects.begin(),
            staged.candidateObjects.end(),
            [&](const auto &candidate) {
                return std::find(objects.begin(), objects.end(), candidate) !=
                       objects.end();
            }),
        staged.candidateObjects.end());
    // Equipment replaced before it was ever live is never announced.
    staged.equippedOnLoad.erase(
        std::remove_if(
            staged.equippedOnLoad.begin(),
            staged.equippedOnLoad.end(),
            [&](const auto &equipped) {
                return std::find(objects.begin(), objects.end(), equipped.item) !=
                       objects.end();
            }),
        staged.equippedOnLoad.end());
}

void Game::beginRuntimeObjectGraphReplacement(
    const std::vector<std::shared_ptr<Object>> &obsoleteObjects) {
    if (_stagedRuntimeObjectGraph) {
        throw ValidationException("Nested runtime object graph replacement");
    }
    _stagedRuntimeObjectGraph.emplace(StagedRuntimeObjectGraph {});
    _stagedRuntimeObjectGraph->initialNextObjectId = _nextObjectId;

    _stagedRuntimeObjectGraph->obsoleteGraph =
        collectRuntimeObjectGraph(obsoleteObjects);
    for (const auto &object : _stagedRuntimeObjectGraph->obsoleteGraph) {
        _stagedRuntimeObjectGraph->replaceableObjectIds.insert(object->id());
    }
}

std::vector<Game::EquippedOnLoad> Game::commitRuntimeObjectGraphReplacement(
    const std::vector<std::shared_ptr<Object>> &) {
    if (!_stagedRuntimeObjectGraph) {
        throw ValidationException("No runtime object graph replacement is active");
    }

    auto staged = std::move(*_stagedRuntimeObjectGraph);
    _stagedRuntimeObjectGraph.reset();

    // The complete old graph was discovered before candidate construction and
    // before the no-throw ownership publication. Nothing below walks ownership
    // or allocates graph bookkeeping after that irreversible boundary.
    for (auto it = staged.obsoleteGraph.rbegin();
         it != staged.obsoleteGraph.rend(); ++it) {
        unregisterRuntimeObject(*it);
    }
    _objectById.merge(staged.objectById);
    _publishedRuntimeObjectIds.merge(staged.publishedRuntimeObjectIds);
    _objectBySavedId.merge(staged.objectBySavedId);
    _savedIdByObject.merge(staged.savedIdByObject);
    for (const auto &object : staged.candidateObjects) {
        auto found = _objectById.find(object->id());
        if (found != _objectById.end() &&
            found->second.get() == object.get()) {
            object->_runtimeState = Object::RuntimeState::Live;
        }
    }
    for (uint32_t id : staged.reservedSavedObjectIdsToRelease) {
        _reservedSavedObjectIds.erase(id);
    }

    // All collisions are rejected while staging. A non-empty source here
    // would mean the supposedly atomic publication silently lost a node.
    if (!staged.objectById.empty() ||
        !staged.publishedRuntimeObjectIds.empty() ||
        !staged.objectBySavedId.empty() ||
        !staged.savedIdByObject.empty()) {
        std::terminate();
    }
    return std::move(staged.equippedOnLoad);
}

void Game::abortRuntimeObjectGraphReplacement() {
    if (!_stagedRuntimeObjectGraph) {
        return;
    }
    for (const auto &object : _stagedRuntimeObjectGraph->candidateObjects) {
        object->_runtimeState = Object::RuntimeState::Retired;
    }
    _nextObjectId = _stagedRuntimeObjectGraph->initialNextObjectId;
    _stagedRuntimeObjectGraph.reset();
}

std::shared_ptr<Object> Game::getObjectBySavedId(uint32_t id) const {
    auto found = _objectBySavedId.find(id);
    if (found == _objectBySavedId.end()) {
        return nullptr;
    }
    auto object = found->second.lock();
    return object && isRuntimeObjectLive(*object) ? object : nullptr;
}

uint32_t Game::savedObjectId(const resource::Gff &gff) const {
    uint32_t id = 0;
    if (!gff.readDword(id, "ObjectId")) {
        throw ValidationException("Saved runtime object is missing ObjectId");
    }
    return id;
}

void Game::registerObject(
    const std::shared_ptr<Object> &object,
    bool allowReserved) {
    uint32_t id = object->id();
    if (id == std::numeric_limits<uint32_t>::max()) {
        throw ValidationException("Invalid saved ObjectId");
    }
    if (!allowReserved && id < kFirstRuntimeObjectId) {
        throw ValidationException("Reserved saved ObjectId: " + std::to_string(id));
    }
    if (object->_runtimeState != Object::RuntimeState::Constructing ||
        object->_runtimeIncarnation != 0) {
        throw ValidationException("Runtime object storage cannot be republished");
    }
    if (_objectById.count(id) != 0) {
        throw ValidationException("Duplicate runtime ObjectId: " + std::to_string(id));
    }
    if (_publishedRuntimeObjectIds.count(id) != 0) {
        throw ValidationException(
            "Runtime ObjectId was already published in this session: " +
            std::to_string(id));
    }
    object->_runtimeIncarnation = _nextRuntimeIncarnation++;
    if (_stagedRuntimeObjectGraph) {
        if (!_stagedRuntimeObjectGraph->publishedRuntimeObjectIds.insert(id).second) {
            throw ValidationException(
                "Runtime ObjectId was already staged in this session: " +
                std::to_string(id));
        }
        if (!_stagedRuntimeObjectGraph->objectById.emplace(id, object).second) {
            throw ValidationException(
                "Duplicate staged runtime ObjectId: " + std::to_string(id));
        }
        _stagedRuntimeObjectGraph->candidateObjects.push_back(object);
        _stagedRuntimeObjectGraph->reservedSavedObjectIdsToRelease.insert(id);
    } else {
        _publishedRuntimeObjectIds.insert(id);
        _objectById.emplace(id, object);
        object->_runtimeState = Object::RuntimeState::Live;
        _reservedSavedObjectIds.erase(id);
    }
}

void Game::registerSavedObjectIdentity(
    uint32_t id,
    const std::shared_ptr<Object> &object,
    const SerializedIdentityContext &identityContext,
    bool assignIdentity) {
    if (!identityContext.hasAuthoritativeObjectIds()) {
        throw ValidationException(
            "Cannot register a non-authoritative saved object identity");
    }
    if (!_reservedSavedIdentityNamespace) {
        _reservedSavedIdentityNamespace = identityContext.identityNamespace;
    } else if (*_reservedSavedIdentityNamespace !=
               identityContext.identityNamespace) {
        throw ValidationException("Saved object identity namespace is not active");
    }
    if (id == std::numeric_limits<uint32_t>::max() || !object) {
        throw ValidationException("Invalid saved ObjectId mapping");
    }
    auto existing = getObjectBySavedId(id);
    if (existing && existing.get() != object.get() &&
        (!_stagedRuntimeObjectGraph ||
         !_stagedRuntimeObjectGraph->replaceableObjectIds.count(existing->id()))) {
        throw ValidationException(
            "Duplicate authoritative saved ObjectId mapping: " +
            std::to_string(id));
    }
    if (_stagedRuntimeObjectGraph) {
        auto staged = _stagedRuntimeObjectGraph->objectBySavedId.find(id);
        if (staged != _stagedRuntimeObjectGraph->objectBySavedId.end() &&
            staged->second.lock().get() != object.get()) {
            throw ValidationException(
                "Duplicate authoritative saved ObjectId mapping: " +
                std::to_string(id));
        }
    }
    const auto &reverseMap = _stagedRuntimeObjectGraph
                                 ? _stagedRuntimeObjectGraph->savedIdByObject
                                 : _savedIdByObject;
    auto reverse = reverseMap.find(object.get());
    if (reverse != reverseMap.end() && reverse->second != id) {
        throw ValidationException("Runtime object has multiple saved ObjectIds");
    }
    auto &savedMap = _stagedRuntimeObjectGraph
                         ? _stagedRuntimeObjectGraph->objectBySavedId
                         : _objectBySavedId;
    savedMap[id] = object;
    auto &canonicalId = _stagedRuntimeObjectGraph
                            ? _stagedRuntimeObjectGraph->savedIdByObject[object.get()]
                            : _savedIdByObject[object.get()];
    canonicalId = id;
    // A roster-bound representation is owned by its own detached record and
    // keeps that record's identity: the module graph only needs to be able to
    // reach it by the identity it gave it, not to rename it.
    if (assignIdentity) {
        object->assignSerializedObjectIdentity({identityContext, id});
    }
}

void Game::registerSavedModuleReferenceTarget(
    const std::shared_ptr<Module> &module,
    const SerializedIdentityContext &identityContext) {
    if (!identityContext.hasAuthoritativeObjectIds() || !module) {
        throw ValidationException("Invalid saved structural Module target");
    }
    if (!_reservedSavedIdentityNamespace) {
        _reservedSavedIdentityNamespace = identityContext.identityNamespace;
    } else if (*_reservedSavedIdentityNamespace !=
               identityContext.identityNamespace) {
        throw ValidationException("Saved object identity namespace is not active");
    }
    if (_reservedSavedObjectIds.count(kSavedRuntimeModuleObjectId) != 0) {
        throw ValidationException(
            "Saved ObjectId 0 collides with the structural Module target");
    }
    auto existing = getObjectBySavedId(kSavedRuntimeModuleObjectId);
    if (existing && existing.get() != module.get()) {
        throw ValidationException("Duplicate saved structural Module target");
    }
    auto &savedMap = _stagedRuntimeObjectGraph
                         ? _stagedRuntimeObjectGraph->objectBySavedId
                         : _objectBySavedId;
    auto [found, inserted] = savedMap.emplace(
        kSavedRuntimeModuleObjectId, module);
    if (!inserted) {
        auto existing = found->second.lock();
        if (!existing || existing.get() != module.get()) {
            throw ValidationException(
                "Duplicate saved structural Module target");
        }
    }
}

std::shared_ptr<Item> Game::newItem(
    const resource::Gff &gff,
    const SerializedIdentityContext &identityContext) {
    return newObjectFromGff<Item>(gff, identityContext, *this, _services);
}

std::shared_ptr<Item> Game::newItemFromBlueprint(const std::string &resRef) {
    std::vector<std::shared_ptr<Object>> noObsolete;
    std::shared_ptr<Item> item;
    replaceRuntimeObjectGraph(
        noObsolete,
        [&]() {
            item = newItem();
            item->loadFromBlueprint(resRef);
        },
        []() noexcept {});
    return item;
}

std::shared_ptr<Item> Game::newItemClone(const Item &source) {
    std::vector<std::shared_ptr<Object>> noObsolete;
    std::shared_ptr<Item> item;
    replaceRuntimeObjectGraph(
        noObsolete,
        [&]() {
            item = newItem();
            item->clone(source);
        },
        []() noexcept {});
    return item;
}

std::shared_ptr<Item> Game::newOwnedItem(
    const resource::Gff &gff,
    const SerializedIdentityContext &identityContext) {
    return newObjectFromGff<Item>(gff, identityContext, *this, _services);
}

std::shared_ptr<Area> Game::newSavedArea(
    uint32_t id,
    const SerializedIdentityContext &identityContext,
    std::string sceneName) {
    std::vector<std::shared_ptr<Object>> noObsolete;
    std::shared_ptr<Area> area;
    replaceRuntimeObjectGraph(
        noObsolete,
        [&]() {
            area = newArea(std::move(sceneName));
            registerSavedObjectIdentity(id, area, identityContext);
        },
        []() noexcept {});
    return area;
}

std::shared_ptr<Creature> Game::newCreature(
    const resource::Gff &gff,
    const SerializedIdentityContext &identityContext,
    std::string sceneName) {
    return newObjectFromGff<Creature>(
        gff, identityContext, std::move(sceneName), *this, _services);
}

std::shared_ptr<Creature> Game::newCreatureFromBlueprint(
    const std::string &resRef,
    std::string sceneName) {
    std::vector<std::shared_ptr<Object>> noObsolete;
    std::shared_ptr<Creature> creature;
    bool loaded = false;
    replaceRuntimeObjectGraph(
        noObsolete,
        [&]() {
            creature = newCreature(std::move(sceneName));
            loaded = creature->loadFromBlueprint(resRef);
        },
        []() noexcept {});
    // A creature without a template is not created.
    if (!loaded) {
        destroyRuntimeObjectGraph(creature);
        return nullptr;
    }
    return creature;
}

std::shared_ptr<Placeable> Game::newPlaceable(
    const resource::Gff &gff,
    const SerializedIdentityContext &identityContext,
    std::string sceneName) {
    return newObjectFromGff<Placeable>(
        gff, identityContext, std::move(sceneName), *this, _services);
}

std::shared_ptr<Placeable> Game::newPlaceableFromGff(
    const resource::Gff &gff,
    const std::string &identity,
    std::string sceneName) {
    std::vector<std::shared_ptr<Object>> noObsolete;
    std::shared_ptr<Placeable> placeable;
    replaceRuntimeObjectGraph(
        noObsolete,
        [&]() {
            placeable = newPlaceable(std::move(sceneName));
            placeable->deserialize(gff, SerializedIdentityContext::templateResource(identity));
        },
        []() noexcept {});
    return placeable;
}

std::shared_ptr<Placeable> Game::newPlaceableFromBlueprint(
    const std::string &resRef,
    std::string sceneName) {
    std::vector<std::shared_ptr<Object>> noObsolete;
    std::shared_ptr<Placeable> placeable;
    replaceRuntimeObjectGraph(
        noObsolete,
        [&]() {
            placeable = newPlaceable(std::move(sceneName));
            placeable->loadFromBlueprint(resRef);
        },
        []() noexcept {});
    return placeable;
}

std::shared_ptr<Door> Game::newDoor(
    const resource::Gff &gff,
    const SerializedIdentityContext &identityContext,
    std::string sceneName) {
    return newObjectFromGff<Door>(
        gff, identityContext, std::move(sceneName), *this, _services);
}

std::shared_ptr<Waypoint> Game::newWaypoint(
    const resource::Gff &gff,
    const SerializedIdentityContext &identityContext,
    std::string sceneName) {
    return newObjectFromGff<Waypoint>(
        gff, identityContext, std::move(sceneName), *this, _services);
}

std::shared_ptr<Waypoint> Game::newWaypointFromBlueprint(const std::string &resRef) {
    std::vector<std::shared_ptr<Object>> noObsolete;
    std::shared_ptr<Waypoint> waypoint;
    replaceRuntimeObjectGraph(
        noObsolete,
        [&]() {
            waypoint = newWaypoint();
            waypoint->loadFromBlueprint(resRef);
        },
        []() noexcept {});
    return waypoint;
}

std::shared_ptr<Trigger> Game::newTrigger(
    const resource::Gff &gff,
    const SerializedIdentityContext &identityContext,
    std::string sceneName) {
    return newObjectFromGff<Trigger>(
        gff, identityContext, std::move(sceneName), *this, _services);
}

std::shared_ptr<Sound> Game::newSound(
    const resource::Gff &gff,
    const SerializedIdentityContext &identityContext,
    std::string sceneName) {
    return newObjectFromGff<Sound>(
        gff, identityContext, std::move(sceneName), *this, _services);
}

std::shared_ptr<AreaOfEffect> Game::newAreaOfEffect(
    const resource::Gff &gff,
    const SerializedIdentityContext &identityContext,
    std::string sceneName) {
    return newObjectFromGff<AreaOfEffect>(
        gff, identityContext, std::move(sceneName), *this, _services);
}

std::shared_ptr<Encounter> Game::newEncounter(
    const resource::Gff &gff,
    const SerializedIdentityContext &identityContext,
    std::string sceneName) {
    return newObjectFromGff<Encounter>(
        gff, identityContext, std::move(sceneName), *this, _services);
}

std::shared_ptr<Store> Game::newStore(
    const resource::Gff &gff,
    const SerializedIdentityContext &identityContext,
    std::string sceneName) {
    return newObjectFromGff<Store>(
        gff, identityContext, std::move(sceneName), *this, _services);
}

std::shared_ptr<Store> Game::newStoreFromBlueprint(const std::string &resRef) {
    std::vector<std::shared_ptr<Object>> noObsolete;
    std::shared_ptr<Store> store;
    replaceRuntimeObjectGraph(
        noObsolete,
        [&]() {
            store = newStore();
            store->loadFromBlueprint(resRef);
        },
        []() noexcept {});
    return store;
}

void Game::prepareSavedRuntimeNamespace(
    const resource::Gff &ifo,
    const SerializedIdentityContext &identityContext) {
    reserveSavedObjectIds(ifo, identityContext, SerializedGraphRoot::ModuleIfo);

    uint32_t nextObjectId = kFirstRuntimeObjectId;
    if (ifo.readDword(nextObjectId, "Mod_NextObjId0") &&
        nextObjectId != 0 &&
        nextObjectId < kFirstRuntimeObjectId) {
        throw ValidationException("Invalid Mod_NextObjId0");
    }
    _nextObjectId = std::max(nextObjectId, kFirstRuntimeObjectId);

    uint64_t nextEffectId = 0;
    if (ifo.readDword64(nextEffectId, "Mod_Effect_NxtId")) {
        if (!setNextEffectId(nextEffectId)) {
            throw ValidationException("Invalid Mod_Effect_NxtId");
        }
    }

    const uint32_t pauseDay = ifo.getUint("Mod_PauseDay");
    const uint32_t pauseTime = ifo.getUint("Mod_PauseTime");
    restoreWorldTime(ifo, pauseDay, pauseTime);
}

void Game::restoreWorldTime(
    const resource::Gff &moduleIfo,
    uint32_t pauseDay,
    uint32_t pauseTime) {
    // Mod_MinPerHour first: it defines the day length that Mod_PauseTime is
    // measured against.
    uint32_t minutesPerHour = moduleIfo.getUint("Mod_MinPerHour");
    if (minutesPerHour > std::numeric_limits<uint8_t>::max()) {
        throw ValidationException("Invalid Mod_MinPerHour");
    }
    _minutesPerHour = minutesPerHour == 0 ? kDefaultMinutesPerHour : static_cast<uint8_t>(minutesPerHour);

    // The clock is the saved day and time; an oversized time carries into
    // later days.
    _worldTimeMilliseconds = toWorldMilliseconds(pauseDay, pauseTime);
    _worldTimeFraction = 0.0;
    _worldClockSample.reset();
}

void Game::reserveSavedObjectIds(
    const resource::Gff &gff,
    const SerializedIdentityContext &identityContext,
    SerializedGraphRoot graphRoot) {
    if (!identityContext.hasAuthoritativeObjectIds()) {
        return;
    }
    if (!_reservedSavedIdentityNamespace) {
        _reservedSavedIdentityNamespace = identityContext.identityNamespace;
    } else if (*_reservedSavedIdentityNamespace != identityContext.identityNamespace) {
        throw ValidationException("Cannot mix authoritative saved object namespaces");
    }
    for (auto &claim : collectSerializedObjectIdClaims(gff, identityContext, graphRoot)) {
        if (claim.id == std::numeric_limits<uint32_t>::max()) {
            throw ValidationException("Invalid saved ObjectId");
        }
        auto [found, inserted] = _reservedSavedObjectIdClaims.emplace(claim.id, claim.path);
        if (!inserted && found->second != claim.path) {
            throw ValidationException(
                "Duplicate authoritative saved ObjectId " +
                std::to_string(claim.id) + " at " + found->second +
                " and " + claim.path);
        }
        _reservedSavedObjectIds.insert(claim.id);
    }
}

void Game::resolveSavedObjectReferences() {
    for (const auto &[_, object] : _objectById) {
        const auto identityContext = object->_savedRuntimeIdentityContext;
        object->resolveSavedReferences(
            [this, identityContext](uint32_t id) {
                return resolveSerializedObjectReference(id, identityContext);
            });
    }
}

void Game::bindSavedRuntimeState() {
    if (!_module) {
        return;
    }
    resolveSavedObjectReferences();
    for (const auto &[_, object] : _objectById) {
        object->bindSavedRuntimeState();
    }
    _module->bindSavedEventQueue();
}

void Game::publishSavedRuntimeState() {
    if (!_module) {
        return;
    }
    for (const auto &[_, object] : _objectById) {
        object->publishSavedRuntimeState();
    }
    for (const auto &[_, object] : _objectById) {
        auto actor = std::dynamic_pointer_cast<Creature>(object);
        if (!actor) {
            continue;
        }
        actor->resumeSavedScriptLoop();
        for (const auto &action : actor->actions()) {
            const auto &saved = action->originalSavedAction();
            if (saved && saved->round) {
                _combat.restoreRound(action, actor, *saved->round);
            }
        }
        // Rounds no queued command carries: one still running after its
        // command was cleared, or a side ended while its partner's runs on.
        for (const auto &saved : actor->_savedRounds) {
            _combat.restoreRound(actor, saved);
        }
        actor->_savedRounds.clear();
    }
    for (const auto &[_, object] : _objectById) {
        auto actor = std::dynamic_pointer_cast<Creature>(object);
        if (actor)
            _combat.restoreScheduled(actor, actor->_savedScheduledActions,
                                     actor->_savedScheduledReferencesBound, actor->_savedScheduledTime);
        // A creature's round has one pause: a round restored with its own
        // keeps it, and only a creature owning no round is held by the saved one.
        if (actor && actor->_savedOwnerHold > 0.0f) {
            if (!_combat.ownsRound(*actor)) {
                _combat.restoreOwnerHold(actor, actor->_savedOwnerHold, actor->_savedOwnerHoldBy.boundObject());
            }
            actor->_savedOwnerHold = 0.0f;
        }
    }
    _module->restoreProjectilePresentations();
    _module->publishSavedEventQueue();
    syncPartyCombatMode();
}

void Game::setTimeOfDayForward(uint32_t timeOfDay) {
    uint64_t day = worldTimeDay();
    if (timeOfDay <= worldTimeOfDay()) {
        ++day;
    }
    _worldTimeMilliseconds = day * millisecondsPerWorldDay() + timeOfDay % millisecondsPerWorldDay();
    _worldTimeFraction = 0.0;
}

// One simulation second advances a clock by a second's milliseconds.
static void advanceClock(uint64_t &milliseconds, double &fraction, double dt) {
    if (dt <= 0.0) {
        return;
    }
    double gameMilliseconds = fraction + dt * kMillisecondsInSecond;
    uint64_t wholeMilliseconds =
        static_cast<uint64_t>(std::floor(gameMilliseconds));
    fraction = gameMilliseconds - static_cast<double>(wholeMilliseconds);
    milliseconds += wholeMilliseconds;
}

void Game::advanceWorldTime(double dt) {
    // Mod_MinPerHour changes the day boundary, not the clock rate; scaling the
    // clock rate would shorten effect durations and delayed actions.
    advanceClock(_worldTimeMilliseconds, _worldTimeFraction, dt);
}

void Game::advanceTimeStopClock(double dt) {
    advanceClock(_timeStopMilliseconds, _timeStopFraction, dt);
}

void Game::toggleTimeStop() {
    _timeStopped = !_timeStopped;
    _timeStopMilliseconds = _worldTimeMilliseconds;
    _timeStopFraction = 0.0;
}

void Game::addTimeStopExclusion(Object &object) {
    if (isExcludedFromTimeStop(object)) {
        return;
    }
    _timeStopExclusions.emplace_back(getObjectById(object.id()));
}

void Game::removeTimeStopExclusion(const Object &object) {
    auto excluded = std::find_if(_timeStopExclusions.begin(), _timeStopExclusions.end(),
                                 [&object](const auto &ref) { return ref.resolve().get() == &object; });
    if (excluded != _timeStopExclusions.end()) {
        _timeStopExclusions.erase(excluded);
    }
}

bool Game::isExcludedFromTimeStop(const Object &object) const {
    return std::any_of(_timeStopExclusions.begin(), _timeStopExclusions.end(),
                       [&object](const auto &ref) { return ref.resolve().get() == &object; });
}

void Game::updateTimeStop() {
    if (!_timeStopped) {
        return;
    }
    const bool held = std::any_of(_timeStopExclusions.begin(), _timeStopExclusions.end(), [](const auto &ref) {
        auto creature = std::dynamic_pointer_cast<Creature>(ref.resolve());
        return creature && creature->hasEffect(EffectType::TimeStop);
    });
    if (!held) {
        toggleTimeStop();
    }
}

void Game::queueScriptEvent(Object &target, std::optional<std::reference_wrapper<const Object>> caller, const Event &event,
                            uint32_t delayMilliseconds) {
    SavedEventRecord queued;
    setEventDueAfter(queued, delayMilliseconds);
    queued.object = SavedObjectReference::fromRuntimeId(target.id());
    // An absent object is carried as no reference, so it never holds the event back.
    auto reference = [](uint32_t id) {
        return id == script::kObjectInvalid ? SavedObjectReference {} : SavedObjectReference::fromRuntimeId(id);
    };
    queued.caller = reference(caller ? caller->get().id() : script::kObjectInvalid);
    queued.eventId = static_cast<uint32_t>(SavedEventType::SignalEvent);
    SavedScriptEvent payload;
    payload.type = static_cast<uint16_t>(event.number());
    payload.integers = event.integers();
    payload.floats = event.floats();
    payload.strings = event.strings();
    for (uint32_t id : event.objects()) {
        payload.objects.push_back(reference(id));
    }
    queued.payload = std::move(payload);
    _module->enqueueSaveEvent(std::move(queued));
}

void Game::queueClick(const Object &target, const Object &sender, const Object &clicker, std::optional<int> transition,
                      uint32_t delayMilliseconds) {
    static constexpr int kClickedEvent = static_cast<int>(SavedSignalEventType::Clicked);
    std::vector<int32_t> integers;
    if (transition) {
        integers.push_back(*transition);
    }
    queueScriptEvent(*getObjectById(target.id()), sender,
                     Event(kClickedEvent, std::move(integers), {}, {}, {getObjectById(clicker.id())}), delayMilliseconds);
}

void Game::queuePassage(Object &subArea, const std::shared_ptr<Creature> &creature, bool inside) {
    static constexpr int kEnteredEvent = static_cast<int>(SavedSignalEventType::Entered);
    static constexpr int kExitedEvent = static_cast<int>(SavedSignalEventType::Exited);
    for (int number : {inside ? kExitedEvent : kEnteredEvent, inside ? kEnteredEvent : kExitedEvent}) {
        queueScriptEvent(subArea, *creature, Event(number, {}, {}, {}, {creature}));
    }
}

void Game::setEventDue(SavedEventRecord &event, uint64_t milliseconds) const {
    event.day = calendarDay(milliseconds);
    event.time = calendarTimeOfDay(milliseconds);
}

void Game::queueEffectApplication(Object &target, EffectInstance effect, uint32_t delayMilliseconds) {
    SavedEventRecord event;
    setEventDueAfter(event, delayMilliseconds);
    event.object = SavedObjectReference::fromRuntimeId(target.id());
    event.eventId = static_cast<uint32_t>(SavedEventType::ApplyEffect);
    event.payload = std::move(effect);
    bindSavedObjectReference(event.object);
    _module->enqueueBoundSaveEvent(std::move(event));
}

std::optional<uint64_t> Game::delayedWorldTime(float seconds) const {
    // The delay, in whole milliseconds, is added in full, however many days
    // it spans, at most to the last time a saved event's day holds. A delay a
    // millisecond or more below zero, or one that is not a number, posts
    // nothing; one less below zero is due at once.
    if (!(seconds * static_cast<float>(kMillisecondsInSecond) > -1.0f)) {
        return std::nullopt;
    }
    return getCalendarTimeAfter(_worldTimeMilliseconds, getWholeMilliseconds(seconds),
                                millisecondsPerWorldDay(), SavedEventRecord::kLastDay);
}

void Game::postDelayedCommand(Object &owner, std::optional<std::reference_wrapper<const Object>> caller, std::shared_ptr<Action> command, float seconds) {
    const auto when = delayedWorldTime(seconds);
    if (!when) {
        return;
    }
    SavedEventRecord event;
    setEventDue(event, *when);
    event.object = SavedObjectReference::fromRuntimeId(owner.id());
    if (caller) {
        event.caller = SavedObjectReference::fromRuntimeId(caller->get().id());
    }
    event.eventId = static_cast<uint32_t>(SavedEventType::Timed);
    _module->enqueueSaveEvent(std::move(event), std::move(command));
}

static constexpr float kMotionBlurRatio = 0.75f;

// While a minigame runs, its script owns the speed blur.
bool Game::isMiniGameActive() const {
    return _swoopRace.isActive() || _turret.isActive();
}

void Game::addMotionBlurProgram(bool onPlayer) {
    ++_motionBlurPrograms;
    if (!onPlayer || _motionBlurPrograms != 1 || isMiniGameActive()) {
        return;
    }
    setSpeedBlurRatio(kMotionBlurRatio);
    setSpeedBlur(true);
}

void Game::removeMotionBlurProgram() {
    _motionBlurPrograms = std::max(0, _motionBlurPrograms - 1);
    if (_motionBlurPrograms == 0 && !isMiniGameActive()) {
        setSpeedBlur(false);
    }
}

void Game::setAutoLevelUpNPCs(bool on) {
    _options.game.gameplay.autoLevelUpNPCs = on;
    if (on) {
        _party.levelUpCompanionsByThemselves();
    }
}

void Game::setBrightness(int brightness) {
    _options.game.brightness = brightness;
    _options.graphics.gamma = gammaForBrightness(brightness, isTSL());
}

// The speed blur asked for stays asked for while Force Speed is off, so
// turning the option back on draws it again.
void Game::setForceSpeed(bool on) {
    _options.game.forceSpeed = on;
    _services.scene.graphs.get(kSceneMain).setSpeedBlur(on && _speedBlurWanted);
}

int Game::bestEAXLevel() const {
    static constexpr int kStandardReverbEAXLevel = 2;
    switch (_services.audio.context.reverbTier()) {
    case ReverbTier::EaxReverb:
        return AudioOptions::kMaxEAXLevel;
    case ReverbTier::Reverb:
        return kStandardReverbEAXLevel;
    case ReverbTier::None:
    default:
        return 0;
    }
}

void Game::setEAXLevel(int level) {
    auto &audio = _options.audio;
    audio.eaxLevel = std::clamp(level, 0, AudioOptions::kMaxEAXLevel);
    const int effectiveLevel = audio.forceSoftware ? 0 : std::min(audio.eaxLevel, bestEAXLevel());
    _services.audio.mixer.setReverbEnabled(effectiveLevel > 0);
}

// TSL draws the blur only while Force Speed is on.
void Game::setSpeedBlur(bool enabled) {
    _speedBlurWanted = enabled;
    _services.scene.graphs.get(kSceneMain).setSpeedBlur(enabled && _options.game.forceSpeed);
}

void Game::setSpeedBlurRatio(float ratio) {
    _services.scene.graphs.get(kSceneMain).setSpeedBlurRatio(ratio);
}

// The fury overlays fx_fury01 to fx_fury03, by fury level.
static constexpr int kMaxFuryLevel = 3;

// A row outside the table lays nothing.
void Game::enableVideoEffect(int row) {
    disableVideoEffect();
    if (row < 0 || row >= static_cast<int>(_videoEffects.size())) {
        return;
    }
    const auto &video = _videoEffects[row];
    scene::VideoEffect effect;
    // The fury level picks its texture and 0 is no fury.
    const int furyLevel = std::clamp(video.fury, 0, kMaxFuryLevel);
    // A row enabling any of its parts is the current effect.
    if (video.scanNoise || video.saturation || video.clairvoyance || video.forceSight || video.fury != 0) {
        _videoEffectType = row;
    }
    if (video.scanNoise) {
        effect.scanNoise = _services.resource.textures.get("filmnoisetex", TextureUsage::Sprite);
    }
    effect.forceSight = video.forceSight;
    if (video.clairvoyance || furyLevel > 0) {
        effect.distortion = _services.resource.textures.get("distortiontex", TextureUsage::Sprite);
        if (!effect.distortion) {
            warn("Game: video effect " + std::to_string(row) + " has no distortion texture, its overlay is laid undistorted");
        }
    }
    if (video.clairvoyance) {
        effect.clairvoyance = _services.resource.textures.get("fx_clair01", TextureUsage::Sprite);
    }
    if (furyLevel > 0) {
        effect.fury = _services.resource.textures.get("fx_fury0" + std::to_string(furyLevel), TextureUsage::Sprite);
    }
    if (video.saturation) {
        effect.saturation = true;
        effect.modulation = video.modulation;
        effect.saturationAmount = video.saturationAmount;
    }
    if (!effect.scanNoise && !effect.saturation && !effect.forceSight && !effect.clairvoyance && !effect.fury) {
        return;
    }
    _services.scene.graphs.get(kSceneMain).setVideoEffect(std::move(effect));
}

// A camera that changed earlier in the frame sets the engine's mode first,
// so the script's mode outlasts it. TSL's dialog mode turns off the Force
// Sight look until a video effect is next shown.
void Game::setCameraMode(int mode) {
    syncEngineCameraMode();
    _cameraMode = mode;
    if (isTSL() && mode == kDialogCameraMode) {
        _services.scene.graphs.get(kSceneMain).clearForceSight();
    }
}

// The follow camera is on a stick, or in combat; free look and the cameras of
// conversations and cutscenes are modes of their own.
void Game::syncEngineCameraMode() {
    int mode = kOnAStickCameraMode;
    switch (_cameraType) {
    case CameraType::FirstPerson:
        mode = kFreeLookCameraMode;
        break;
    case CameraType::ThirdPerson: {
        auto *camera = _module && _module->area() ? dynamic_cast<ThirdPersonCamera *>(getActiveCamera()) : nullptr;
        mode = camera && camera->isCombat() ? kCombatCameraMode : kOnAStickCameraMode;
        break;
    }
    default:
        mode = kDialogCameraMode;
        break;
    }
    if (mode != _engineCameraMode) {
        _engineCameraMode = mode;
        _cameraMode = mode;
    }
}

void Game::disableVideoEffect() {
    if (_videoEffectType == kNoVideoEffect) {
        return;
    }
    _videoEffectType = kNoVideoEffect;
    _services.scene.graphs.get(kSceneMain).setVideoEffect(std::nullopt);
}

// The videoeffects rows of the leader's Force Sight and of its three Fury levels.
static constexpr int kForceSightVideoEffect = 4;
static constexpr int kFirstFuryVideoEffect = 7;
static constexpr int kLastFuryVideoEffect = 9;

void Game::updateLeaderVideoEffect() {
    if (!isTSL()) {
        return;
    }
    const auto isLeaderEffectRow = [](int row) {
        return row == kForceSightVideoEffect || (row >= kFirstFuryVideoEffect && row <= kLastFuryVideoEffect);
    };
    if (_dialogUnderWay) {
        if (isLeaderEffectRow(_videoEffectType)) {
            disableVideoEffect();
        }
        return;
    }
    const auto leader = _party.getLeader();
    if (!leader) {
        return;
    }
    // Showing the row that is already the current effect changes nothing.
    const auto show = [this](int row) {
        if (_videoEffectType != row) {
            enableVideoEffect(row);
        }
    };
    bool fury = false;
    for (const auto &effect : leader->effects()) {
        if (effect.type() == EffectType::ForceSight) {
            show(kForceSightVideoEffect);
            return;
        }
        fury |= effect.type() == EffectType::Fury;
    }
    if (_services.scene.graphs.get(kSceneMain).isSpeedBlurEnabled()) {
        disableVideoEffect();
    } else if (fury) {
        show(leader->furySpellState());
    } else if (isLeaderEffectRow(_videoEffectType)) {
        disableVideoEffect();
    }
}

void Game::enableScriptVideoEffect(int row) {
    if (isTSL()) {
        _scriptVideoEffectHeld = true;
    }
    enableVideoEffect(row);
}

void Game::disableScriptVideoEffect() {
    if (isTSL()) {
        _scriptVideoEffectHeld = false;
    }
    disableVideoEffect();
}

void Game::postObjectDestruction(Object &target, uint32_t callerId, float seconds, bool keepsCallerFade) {
    const auto when = delayedWorldTime(seconds);
    if (!when) {
        return;
    }
    SavedEventRecord event;
    setEventDue(event, *when);
    event.eventId = static_cast<uint32_t>(SavedEventType::DestroyObject);
    event.object = SavedObjectReference::fromRuntimeId(target.id());
    event.caller = SavedObjectReference::fromRuntimeId(callerId);
    _module->enqueueSaveEvent(std::move(event), nullptr, keepsCallerFade);
}

void Game::queueEffectRemoval(Object &target, EffectId id) {
    SavedEventRecord event;
    setEventDueAfter(event, 0);
    event.object = SavedObjectReference::fromRuntimeId(target.id());
    event.eventId = static_cast<uint32_t>(SavedEventType::RemoveEffect);
    EffectInstance value;
    value.id = id;
    value.creatorId = kSavedEffectInvalidObjectId;
    event.payload = std::move(value);
    bindSavedObjectReference(event.object);
    _module->enqueueBoundSaveEvent(std::move(event));
}

std::optional<float> Game::remainingEffectDuration(const EffectInstance &effect, uint64_t now) const {
    if (effect.durationType() != DurationType::Temporary) {
        return std::nullopt;
    }
    if (effect.expiryOrigin == EffectExpiryOrigin::RuntimeCountdown ||
        effect.expiryOrigin == EffectExpiryOrigin::None)
        return effect.duration;
    const uint64_t expiry = toWorldMilliseconds(effect.expiryDay, effect.expiryTime);
    const auto millisecondsInSecond = static_cast<float>(kMillisecondsInSecond);
    return expiry >= now ? static_cast<float>(expiry - now) / millisecondsInSecond
                         : -static_cast<float>(now - expiry) / millisecondsInSecond;
}

void Game::renderGUI() {
    _services.graphics.uniforms.setGlobals([this](auto &globals) {
        globals.reset();
        globals.projection = glm::ortho(
            0.0f,
            static_cast<float>(_options.graphics.width),
            static_cast<float>(_options.graphics.height),
            0.0f, 0.0f, 100.0f);
        globals.projectionInv = glm::inverse(globals.projection);
    });
    bool gameplayHUD = _screen == Screen::InGame || _screen == Screen::SwoopRace || _screen == Screen::Turret;
    if (_screen == Screen::InGame) {
        if (_cameraType == CameraType::ThirdPerson) {
            renderHUD();
        }
    } else if (gameplayHUD) {
        if (auto gui = getScreenGUI()) {
            gui->render();
        }
        if (_hud) {
            _hud->renderMinigamePause();
        }
    }
    renderFade(_globalFade);
    if ((_screen == Screen::SwoopRace || _screen == Screen::Turret) && _coop) {
        renderMiniGameResult();
    }
    if (_screen == Screen::InGame && _cameraType == CameraType::ThirdPerson && _hud) {
        _hud->renderModal();
    }
    if (!gameplayHUD) {
        // A station is drawn alone, over its own backdrop: the screen it
        // covers is not. Pazaak's wager is a box over the side deck.
        if (_screen == Screen::PazaakWager && _pazaakSetup) {
            _pazaakSetup->render();
        }
        auto gui = getScreenGUI();
        if (gui) {
            gui->render();
        }
    }
    // The message box opened last is drawn over the other; a box held under
    // a station is not drawn.
    const bool tutorialOver = isTutorialPopupOver();
    const auto renderPopup = [](const std::unique_ptr<ConfirmPopup> &popup, bool held) {
        if (popup && popup->isVisible() && !held) {
            popup->render();
        }
    };
    if ((_confirmPopup && _confirmPopup->isVisible()) || (_tutorialPopup && _tutorialPopup->isVisible())) {
        // Over a pop-up the pointer is the plain one, whatever the world
        // under it last asked for (a hidden trigger cursor draws nothing).
        setCursorType(CursorType::Default);
    }
    if (isPairedPersonalMenu() && _hud) {
        _hud->barkBubble().render();
    }
    if (isPaused() && acceptsPairedPauseInput()) {
        const auto &name = _coop->pauseOwner();
        // Large and toward the middle of the screen, above the characters,
        // so neither player misses whose pause holds the game (2026-12-07).
        const float scale = glm::clamp(static_cast<float>(_options.graphics.height) / 540.0f, 1.5f, 3.0f);
        renderCoopBanner(name.empty() ? "Paused by the host" : "Paused by " + name, 0.3f, scale);
    }
    renderCoopStatusLines();
    if (tutorialOver) {
        renderPopup(_confirmPopup, _messageBoxUnderStation);
        renderPopup(_tutorialPopup, _tutorialUnderStation);
    } else {
        renderPopup(_tutorialPopup, _tutorialUnderStation);
        renderPopup(_confirmPopup, _messageBoxUnderStation);
    }
    renderPopup(_datapadBox, _datapadUnderStation);
    // The tooltip shows over the screens, but not in free-look.
    if (!_freeLook) {
        _services.gui.guis.tooltip().render();
    }
    // The credits cover everything, the fade included, and hide the pointer.
    // The pointer also hides while the mouse turns the camera.
    if (_credits) {
        _credits->render();
    } else {
        _pointer->render(_options.graphics, relativeMouseMode());
    }
    renderDeveloperOverlay();
}

void Game::recordSoundCue(const std::string &category, const std::string &resRef) {
    static constexpr size_t kMaxSoundCues = 64;
    if (_soundCues.size() >= kMaxSoundCues) {
        _soundCues.pop_front();
    }
    _soundCues.push_back(SoundCue {_tickCount, category, resRef});
    debug(LogChannel::Audio, "Sound cue %s: %s", category, resRef);
}

std::shared_ptr<audio::AudioSource> Game::playSoundCue(
    const std::string &category,
    const std::string &resRef,
    std::optional<glm::vec3> position,
    audio::AudioType type,
    bool loop,
    float gain) {
    if (resRef.empty()) {
        return nullptr;
    }
    std::string lower(boost::to_lower_copy(resRef));
    recordSoundCue(category, lower);
    auto clip = _services.resource.audioClips.get(lower);
    if (!clip) {
        return nullptr;
    }
    // Upstream's priority groups: music in the music group, any other cue as a
    // one-shot (or loop) at its place or everywhere.
    int group = type == audio::AudioType::Music ? kMusicSoundGroup
                : loop                          ? (position ? kLoopingPositionalAmbientSoundGroup : kAreaWideAmbientSoundGroup)
                : position                      ? kSingleShotPositionalSoundGroup
                                                : kSingleShotGlobalSoundGroup;
    return _services.audio.mixer.play(std::move(clip), type, group, gain, loop, std::move(position));
}

void Game::renderFade(const GlobalFade &fade) {
    float alpha = fade.renderOpacity(tickAlpha());
    if (alpha <= 0.0f) {
        return;
    }
    // Compatibility approximation: color, then blackfill.
    for (auto color : {_globalFade.color(), glm::vec3(0.0f)}) {
        renderScreenFill(color, alpha);
    }
}

void Game::renderScreenFill(const glm::vec3 &color, float alpha) {
    auto &graphics = _services.graphics;
    auto &context = graphics.context;
    GlobalUniforms previousGlobals;
    LocalUniforms previousLocals;
    graphics.uniforms.setGlobals([&](auto &globals) {
        previousGlobals = globals;
        globals.reset();
        globals.projection = glm::ortho(0.0f, static_cast<float>(_options.graphics.width),
                                        static_cast<float>(_options.graphics.height), 0.0f, 0.0f, 100.0f);
        globals.projectionInv = glm::inverse(globals.projection);
    });
    graphics.uniforms.setLocals([&](auto &locals) { previousLocals = locals; });
    context.withDepthTestMode(DepthTestMode::None, [&]() {
        context.withDepthMask(false, [&]() {
            context.withBlendMode(BlendMode::Normal, [&]() {
                context.withFaceCullMode(FaceCullMode::None, [&]() {
                    context.withPolygonMode(PolygonMode::Fill, [&]() {
                        // Inherit the GUI viewport, including window/drawable
                        // scaling. Logical GUI dimensions need not be pixels.
                        graphics.uniforms.setLocals([&](auto &locals) {
                            locals.reset();
                            locals.model = glm::scale(glm::mat4(1.0f),
                                                      glm::vec3(_options.graphics.width, _options.graphics.height, 1.0f));
                            locals.color = glm::vec4(color, alpha);
                        });
                        context.useProgram(graphics.shaderRegistry.get(ShaderProgramId::mvpColor));
                        graphics.meshRegistry.get(MeshName::quad).draw(graphics.statistic);
                    });
                });
            });
        });
    });
    graphics.uniforms.setLocals([&](auto &locals) { locals = previousLocals; });
    graphics.uniforms.setGlobals([&](auto &globals) { globals = previousGlobals; });
}

// The pause, an autopause included, refuses before anything else. The wait
// passes once more than a second has counted; once passed, it stays passed.
bool Game::passDialogGate() {
    static constexpr float kDialogGateWait = 1.0f;
    // A co-op client plays back the host's conversation, which the host's
    // gate has already let speak.
    if (_coop && _coop->isClient()) {
        return true;
    }
    if (_paused) {
        return false;
    }
    if (_dialogGatePassed) {
        return true;
    }
    if (!_dialogGateOpen || _dialogGateWait <= kDialogGateWait) {
        return false;
    }
    _dialogGatePassed = true;
    return true;
}

void Game::closeDialogGate() {
    _dialogGateOpen = false;
    _dialogGatePassed = false;
    _dialogGateWait = 0.0f;
}

void Game::openDialogGate() {
    _dialogGateOpen = true;
    _dialogGatePassed = false;
    _dialogGateWait = 0.0f;
}

void Game::advanceDialogGate(float dt) {
    if (_dialogGateOpen && !_dialogGatePassed && !holdsWorld() && !_timeStopped && !_movie) {
        _dialogGateWait += dt;
    }
}

void Game::settleFadeArrival() {
    if (!_fadeArrival) {
        return;
    }
    if (_fadeArrivalModule.lock() == _module && _module) {
        // The area's music and ambient loop start on arrival, after the enter
        // script and any movie it plays. Menu music keeps them suspended.
        if (_musicResRef.empty()) {
            _areaMusic.setNight(isNightTime());
            _areaMusic.start();
        }
        stopLoadMusic();
        // Conversations may speak a second after arrival.
        openDialogGate();
        _globalFade.settleArrival(_fadeArrival);
    }
    _fadeArrival.reset();
    _fadeArrivalModule.reset();
}

void Game::renderDeveloperOverlay() {
    if (!_options.game.developer || !_developerOverlay.visible || !_module || _screen != Screen::InGame) {
        return;
    }
    if (!_developerFont) {
        _developerFont = _services.resource.fonts.get("fnt_console");
    }
    if (!_developerFont) {
        return;
    }

    auto camera = getActiveCamera();
    bool hasCamera = camera != nullptr;
    glm::mat4 projection(1.0f);
    glm::mat4 view(1.0f);
    if (camera) {
        projection = camera->cameraSceneNode()->camera()->projection();
        view = camera->cameraSceneNode()->camera()->view();
    }

    _services.graphics.uniforms.setGlobals([this](auto &globals) {
        globals.reset();
        globals.projection = glm::ortho(
            0.0f,
            static_cast<float>(_options.graphics.width),
            static_cast<float>(_options.graphics.height),
            0.0f, 0.0f, 100.0f);
        globals.projectionInv = glm::inverse(globals.projection);
    });
    _services.graphics.context.withBlendMode(BlendMode::Normal, [this]() {
        renderDeveloperBanner();
    });
    _services.graphics.context.withBlendMode(BlendMode::Normal, [this, hasCamera, &projection, &view]() {
        if (_developerOverlay.triggers && hasCamera) {
            renderDeveloperTriggerOverlay(projection, view);
        }
        if (_developerOverlay.actorLabels && hasCamera) {
            renderDeveloperActorLabels(projection, view);
        }
        if (_developerOverlay.watchedValues) {
            renderDeveloperWatchedValues();
        }
    });
}

void Game::renderDeveloperBanner() {
    std::vector<std::string> lines;
    lines.push_back("DEV OBSERVABILITY");
    lines.push_back(str(boost::format("%s overlay | %s triggers") %
                        kDeveloperOverlayToggleHelp %
                        kDeveloperTriggerToggleHelp));
    lines.push_back(str(boost::format("%s labels (%s) | %s verbose") %
                        kDeveloperActorToggleHelp %
                        (_developerOverlay.longActorLabels ? "long" : "short") %
                        kDeveloperActorLongToggleHelp));
    lines.push_back(str(boost::format("%s watch | ` console | F5 profiler") %
                        kDeveloperWatchToggleHelp));
    lines.push_back("V camera | +/- speed");

    float maxWidth = 0.0f;
    for (const auto &line : lines) {
        maxWidth = glm::max(maxWidth, _developerFont->measure(line));
    }
    renderDeveloperPanel(
        lines,
        glm::vec2(0.5f * (static_cast<float>(_options.graphics.width) - maxWidth - 14.0f), 12.0f),
        glm::vec3(0.58f, 1.0f, 0.58f));
}

void Game::renderDeveloperTriggerOverlay(const glm::mat4 &projection, const glm::mat4 &view) {
    static glm::vec4 viewport(0.0f, 0.0f, 1.0f, 1.0f);
    auto area = _module ? _module->area() : nullptr;
    if (!area) {
        return;
    }

    const auto &opts = _options.graphics;
    for (const auto &object : area->getObjectsByType(ObjectType::Trigger)) {
        auto trigger = dyn_cast<Trigger>(object);
        if (!trigger) {
            continue;
        }
        const auto &geometry = trigger->geometry();
        if (geometry.empty()) {
            continue;
        }

        glm::vec3 centroid(0.0f);
        for (const auto &localPoint : geometry) {
            centroid += trigger->position() + localPoint;
        }

        // Trigger geometry now renders through the main scene pipeline; the overlay only adds labels.
        auto state = trigger->debugState();
        glm::vec4 color = trigger->debugColor();
        centroid /= static_cast<float>(geometry.size());
        glm::vec3 labelScreen = glm::project(centroid, view, projection, viewport);
        if (labelScreen.z >= 0.0f && labelScreen.z < 1.0f) {
            std::string label = str(boost::format("#%u %s") %
                                    trigger->id() %
                                    trigger->tag());
            if (!trigger->blueprintResRef().empty()) {
                label += " " + trigger->blueprintResRef();
            }
            label += str(boost::format(" [%s]") % triggerDebugStateName(state));
            glm::vec3 position(opts.width * labelScreen.x, opts.height * (1.0f - labelScreen.y), 0.0f);
            renderDeveloperText(label, position, glm::vec3(color), TextGravity::CenterBottom);
        }
    }
}

void Game::renderDeveloperActorLabels(const glm::mat4 &projection, const glm::mat4 &view) {
    auto area = _module ? _module->area() : nullptr;
    auto leader = _party.getLeader();
    if (!area || !leader) {
        return;
    }

    const auto &opts = _options.graphics;
    int rendered = 0;
    for (const auto &object : area->objects()) {
        bool supported = object->type() == ObjectType::Creature ||
                         object->type() == ObjectType::Door ||
                         object->type() == ObjectType::Placeable;
        bool inspected = object == area->hilightedObject() || object == area->selectedObject();
        if (!supported && !inspected) {
            continue;
        }

        float distance = object->getDistanceTo(*leader);
        if (!inspected && distance > kDeveloperActorLabelDistance) {
            continue;
        }

        glm::vec3 screen = area->getSelectableScreenCoords(object, projection, view);
        if (screen.z >= 1.0f) {
            continue;
        }

        int faction = getDebugFaction(object);
        bool hostile = false;
        auto creature = dyn_cast<Creature>(object);
        if (creature) {
            hostile = !creature->isDead() && _services.game.reputes.getIsEnemy(*creature, *leader);
        }

        glm::vec3 color = inspected ? glm::vec3(1.0f, 1.0f, 1.0f) : (hostile ? glm::vec3(1.0f, 0.42f, 0.36f) : glm::vec3(0.68f, 0.92f, 1.0f));
        std::string label;
        if (_developerOverlay.longActorLabels) {
            label = str(boost::format("#%u %s %s f=%d H=%d sel=%d cmd=%d vis=%d plot=%d") %
                        object->id() %
                        object->tag() %
                        object->blueprintResRef() %
                        faction %
                        static_cast<int>(hostile) %
                        static_cast<int>(object->isSelectable()) %
                        static_cast<int>(object->isCommandable()) %
                        static_cast<int>(object->visible()) %
                        static_cast<int>(object->plotFlag()));
        } else {
            label = str(boost::format("#%u %s") %
                        object->id() %
                        object->tag());
            if (!object->blueprintResRef().empty()) {
                label += " " + object->blueprintResRef();
            }
            if (hostile) {
                label += " [enemy]";
            }
            if (inspected) {
                label += str(boost::format(" [%s") % objectTypeName(object->type()));
                if (faction >= 0) {
                    label += str(boost::format(" f=%d") % faction);
                }
                label += "]";
            }
        }

        glm::vec3 position(opts.width * screen.x, opts.height * (1.0f - screen.y) - 18.0f - (rendered % 2) * 10.0f, 0.0f);
        renderDeveloperText(label, position, color, TextGravity::CenterBottom);
        if (++rendered >= 16) {
            break;
        }
    }
}

void Game::renderDeveloperWatchedValues() {
    auto area = _module ? _module->area() : nullptr;
    auto leader = _party.getLeader();
    auto selected = area ? area->selectedObject() : nullptr;
    auto hover = area ? area->hilightedObject() : nullptr;
    std::string room = leader && leader->room() ? leader->room()->name() : "-";
    glm::vec3 position = leader ? leader->position() : glm::vec3(0.0f);

    std::vector<std::string> lines;
    lines.push_back(str(boost::format("Watch (%s)") % kDeveloperWatchToggleHelp));
    lines.push_back(str(boost::format("screen=%s module=%s area=%s camera=%s") %
                        screenName(_screen) %
                        (_module ? _module->name() : "-") %
                        (area ? area->localizedName() : "-") %
                        cameraTypeName(_cameraType)));
    lines.push_back(str(boost::format("speed=%.1fx paused=%d relativeMouse=%d room=%s") %
                        _gameSpeed %
                        static_cast<int>(_paused) %
                        static_cast<int>(_relativeMouseMode) %
                        room));
    lines.push_back(str(boost::format("leader=#%u %s hp=%d/%d pos=%.2f,%.2f,%.2f") %
                        (leader ? leader->id() : 0) %
                        (leader ? leader->tag() : "-") %
                        (leader ? leader->currentHitPoints() : -1) %
                        (leader ? leader->maxHitPoints() : -1) %
                        position.x %
                        position.y %
                        position.z));
    lines.push_back(str(boost::format("selected=#%u %s/%s type=%s hp=%d/%d") %
                        (selected ? selected->id() : 0) %
                        (selected ? selected->tag() : "-") %
                        (selected ? selected->blueprintResRef() : "-") %
                        (selected ? objectTypeName(selected->type()) : "-") %
                        (selected ? selected->currentHitPoints() : -1) %
                        (selected ? selected->maxHitPoints() : -1)));
    lines.push_back(str(boost::format("hover=#%u %s/%s type=%s hp=%d/%d") %
                        (hover ? hover->id() : 0) %
                        (hover ? hover->tag() : "-") %
                        (hover ? hover->blueprintResRef() : "-") %
                        (hover ? objectTypeName(hover->type()) : "-") %
                        (hover ? hover->currentHitPoints() : -1) %
                        (hover ? hover->maxHitPoints() : -1)));

    float maxWidth = 0.0f;
    for (const auto &line : lines) {
        maxWidth = glm::max(maxWidth, _developerFont->measure(line));
    }
    float panelWidth = maxWidth + 14.0f;
    float panelHeight = (_developerFont->height() + 2.0f) * static_cast<float>(lines.size()) + 10.0f;
    renderDeveloperPanel(
        lines,
        glm::vec2(static_cast<float>(_options.graphics.width) - panelWidth - 4.0f, 16.0f + panelHeight),
        glm::vec3(0.92f));
}

void Game::renderMiniGameResult() {
    // A co-op client's minigame just ended: its result over the last picture (even
    // a race's closing fade to black) until the host's next module loads.
    renderCoopBanner(_coop->clientMiniGameBanner(), 0.42f);
}

void Game::renderCoopBanner(const std::string &text, float heightFraction, float scale) {
    if (text.empty()) {
        return;
    }
    if (!_resultFont) {
        _resultFont = _services.resource.fonts.get("dialogfont16x16");
    }
    if (!_resultFont) {
        return;
    }
    glm::vec3 position(_options.graphics.width * 0.5f, _options.graphics.height * heightFraction, 0.0f);
    _services.graphics.context.withBlendMode(graphics::BlendMode::Normal, [&]() {
        const float shadow = 2.0f * scale;
        _resultFont->render(text, position + glm::vec3(shadow, shadow, 0.0f), glm::vec3(0.0f), graphics::TextGravity::CenterCenter, scale);
        _resultFont->render(text, position, glm::vec3(1.0f, 0.86f, 0.45f), graphics::TextGravity::CenterCenter, scale);
    });
}

void Game::renderCoopStatusLines() {
    if (!_coopPreparation && !_coop) {
        return;
    }
    // The Co-op screen says all of it, at more length.
    if (coopMenuOpen()) {
        return;
    }
    // The HUD (and its notice bubble) is drawn in play with the usual camera,
    // unless a fade covers it.
    const bool hudNoticeVisible = _screen == Screen::InGame && _cameraType == CameraType::ThirdPerson &&
                                  _globalFade.renderOpacity(tickAlpha()) < 0.5f;
    const auto lines = coopStatusLines(hudNoticeVisible);
    // Near the top of the screen (the pause banner is lower, at 0.3), one
    // line after another.
    static constexpr size_t kMaxLines = 4;
    for (size_t i = 0; i < lines.size() && i < kMaxLines; ++i) {
        renderCoopBanner(lines[i], 0.11f + 0.045f * static_cast<float>(i));
    }
}

void Game::renderDeveloperText(const std::string &text, const glm::vec3 &position, const glm::vec3 &color, TextGravity gravity) {
    if (!_developerFont) {
        return;
    }
    _developerFont->render(text, position + glm::vec3(1.0f, 1.0f, 0.0f), glm::vec3(0.0f), gravity);
    _developerFont->render(text, position, color, gravity);
}

void Game::renderDeveloperPanel(const std::vector<std::string> &lines, glm::vec2 position, glm::vec3 color) {
    if (!_developerFont || lines.empty()) {
        return;
    }

    float maxWidth = 0.0f;
    for (const auto &line : lines) {
        maxWidth = glm::max(maxWidth, _developerFont->measure(line));
    }
    float lineHeight = _developerFont->height() + 2.0f;
    glm::vec2 size(maxWidth + 14.0f, lineHeight * lines.size() + 10.0f);
    position.x = glm::clamp(position.x, 4.0f, static_cast<float>(_options.graphics.width) - size.x - 4.0f);
    position.y = glm::clamp(position.y, 4.0f, static_cast<float>(_options.graphics.height) - size.y - 4.0f);

    renderDeveloperRect(position, size, glm::vec4(0.0f, 0.0f, 0.0f, 0.58f));
    glm::vec3 textPosition(position.x + 7.0f, position.y + 5.0f, 0.0f);
    for (const auto &line : lines) {
        renderDeveloperText(line, textPosition, color, TextGravity::RightBottom);
        textPosition.y += lineHeight;
    }
}

void Game::renderDeveloperRect(glm::vec2 position, glm::vec2 size, glm::vec4 color) {
    glm::mat4 transform(1.0f);
    transform = glm::translate(transform, glm::vec3(position.x, position.y, 0.0f));
    transform = glm::scale(transform, glm::vec3(size.x, size.y, 1.0f));

    _services.graphics.uniforms.setLocals([transform, color](auto &locals) {
        locals.reset();
        locals.model = transform;
        locals.color = color;
    });
    _services.graphics.context.useProgram(_services.graphics.shaderRegistry.get(ShaderProgramId::mvpColor));
    _services.graphics.meshRegistry.get(MeshName::quad).draw(_services.graphics.statistic);
}

void Game::updateAmbientRoomScale(float dt) {
    // are Rooms/AmbientScale of the leader's room scales upstream's area-wide
    // ambient loop (AreaMusicPlayer), eased towards the new room's value over 1 s.
    float target = 1.0f;
    if (_module && _module->area()) {
        if (auto leader = _party.getLeader(); leader && leader->room()) {
            target = _module->area()->roomAmbientScale(leader->room()->name());
        }
    }
    float step = std::max(0.0f, dt);
    if (_ambientRoomScale < target) {
        _ambientRoomScale = std::min(target, _ambientRoomScale + step);
    } else {
        _ambientRoomScale = std::max(target, _ambientRoomScale - step);
    }
    _areaMusic.setRoomAmbientScale(_ambientRoomScale);
}

void Game::updateMusic(float dt) {
    // The area's music and ambient loop (upstream's AreaMusicPlayer).
    _areaMusic.setNight(isNightTime());
    _areaMusic.update(dt, _soundMode != SoundMode::AllPaused);
    updateAmbientRoomScale(dt);
    for (auto it = _fadingAudio.begin(); it != _fadingAudio.end();) {
        it->left -= dt;
        if (it->left <= 0.0f || !it->source->isPlaying()) {
            it->source->stop();
            it = _fadingAudio.erase(it);
            continue;
        }
        it->source->setGainFactor(it->from * (it->left / it->total));
        ++it;
    }
    if (_options.audio.muted) {
        // Unattended headless runs: nothing to hear, so start nothing. The
        // requested tracks stay set and play once audio is unmuted.
        return;
    }
    // Menu music decodes off the main thread (a whole track is hundreds of
    // milliseconds of MP3 decoding) and starts once ready.
    bool pending = false;
    if (_musicResRef.empty()) {
        return;
    }
    if (_music && _music->isPlaying()) {
        return;
    }
    auto clip = (_musicClips ? *_musicClips : _services.resource.audioClips).getInBackground(_musicResRef, pending);
    if (pending) {
        return;
    }
    _music = _services.audio.mixer.play(std::move(clip), AudioType::Music, kMusicSoundGroup);
}

void Game::releaseInputOnModuleEntry() {
    _leftButtonHeld = false;
    _alternateActionsHeld = false;
}

void Game::loadNextModule() {
    // The party leaves the module it is in: its OnClientLeave runs while it
    // is still loaded. The script may redirect the transition.
    if (_module) {
        if (auto leader = _party.getLeader()) {
            _module->runOnClientLeaveScript(*leader);
        }
        if (_nextModule.empty()) {
            return;
        }
    }
    releaseInputOnModuleEntry();
    bool loaded = loadModule(_nextModule, _nextEntry);

    _nextModule.clear();
    _nextEntry.clear();
    if (!loaded) {
        return;
    }

    // A module whose area declares a minigame starts it once loaded (see
    // loadModule); its scripts end it with StartNewModule.
    // MERGE-NOTE: upstream's swoop/turret lifecycle (auto-start with a return
    // origin, forced success, startturretgame) is not merged: minigames are
    // our co-op replicated MinigameSession.
}

void Game::stopMovement() {
    // Reached with no module while one is being swapped in: loadGame resets the
    // game before the destination module is up, and the menus that call this
    // outlive that reset. There is no player to halt and no in-game camera for
    // getActiveCamera to find, so there is nothing to stop.
    if (!_module) {
        return;
    }

    auto camera = getActiveCamera();
    if (camera) {
        camera->stopMovement();
    }
    if (_module->hasPlayer()) {
        _module->player().stopMovement();
    }
}

void Game::resetDriveAcceleration() {
    if (_module) {
        _module->resetPlayerDrive();
    }
}

void Game::scheduleModuleTransition(const std::string &moduleName, const std::string &entry) {
    _nextModule = moduleName;
    _nextEntry = entry;
    _moduleTransitionMovies = std::queue<std::string>();
}

void Game::scheduleModuleTransitionWithMovies(const std::string &moduleName, const std::string &entry, std::vector<std::string> movies) {
    _nextModule = moduleName;
    _nextEntry = entry;
    _moduleTransitionMovies = std::queue<std::string>();
    for (auto &movie : movies) {
        _moduleTransitionMovies.push(std::move(movie));
    }

    if (!_movie) {
        playNextMovie();
    }
}

bool Game::startVideo(const std::string &name, bool streamingMusic) {
    _movie = _services.resource.movies.get(name);
    if (_coop && _movie) {
        _coop->onMovieStarted(name);
    }
    _timingDiscontinuity = true;
    if (!_movie) {
        return false;
    }
    markMovieShown(name);
    _movieAwaitsPicture = true;
    _movieSkippable = true;
    // A movie ends the area's music and ambient loop for good; one that
    // comes before arrival, as an enter script's, leaves the music to start
    // on arrival but no ambient loop. Every other sound waits for it, including
    // sounds started before it is first shown; a movie that lets music play
    // leaves area music set to play through movies sounding while it fades.
    _areaMusic.stopSoundsForMovie();
    _services.audio.mixer.setSoundsHeldForMovie(true, streamingMusic ? _areaMusic.musicPlayingThroughMovies() : nullptr);
    return true;
}

bool Game::playNextMovie() {
    while (!_queuedMoviesPlaying.empty()) {
        QueuedMovie movie = std::move(_queuedMoviesPlaying.front());
        _queuedMoviesPlaying.pop();
        if (startVideo(movie.name, false)) {
            _movieSkippable = movie.skippable;
            return true;
        }
    }
    while (!_moduleTransitionMovies.empty()) {
        auto name = std::move(_moduleTransitionMovies.front());
        _moduleTransitionMovies.pop();

        if (startVideo(name, false)) {
            // A transition list holds only movies that exist, and its load
            // plays no loading-screen music.
            if (!_nextModule.empty()) {
                _loadComesWithMovies = true;
            }
            return true;
        }
    }
    return false;
}

void Game::updateMovie(float dt) {
    _movieAwaitsPicture = false;
    _movie->update(dt);

    if (_movie->isFinished()) {
        if (_coop && _coop->holdFinishedGuestMovie()) {
            // A co-op guest's copy ended before the host's: its last picture
            // stays until the host's ends, as the host's state says.
            return;
        }
        _movie.reset();
        _timingDiscontinuity = true;
        playNextMovie();
    }
}

// Issue #164: the host's opening crawl starts in a simulation tick, after
// the frame's movie update, and the same frame drew it before it had a
// picture: one frame of the movie's empty placeholder texture across the
// screen. A guest starts the host's movie from the network, before its
// update, so its first drawn frame already had a picture. A movie that has
// not been updated yet is updated with no time passed, which decodes its
// first picture (and starts its sound with it). One that ends at once makes
// way for the next, which gets the same.
void Game::showStartedMoviePicture() {
    while (_movie && _movieAwaitsPicture) {
        updateMovie(0.0f);
    }
}

static constexpr float kThirdPersonListenerShare = 0.75f;

// The camera the screen asks for: simulation, run once per tick (and before
// each frame's camera update).
void Game::updateCameraType() {
    // The world cameras belong to a module's area: the main menu and character
    // generation have none.
    if (!_module || !_module->area()) {
        return;
    }
    auto &area = *_module->area();
    CameraType cameraOverride;
    int cameraOverrideId = 0;
    if (_coop && _coop->clientCameraOverride(cameraOverride, cameraOverrideId)) {
        // The host's placed or animated shot: the guest watches what it watches.
        if (cameraOverride == CameraType::Static) {
            area.setStaticCamera(cameraOverrideId);
        }
        _cameraType = cameraOverride;
        return;
    }
    auto &thirdPerson = *area.getCamera<ThirdPersonCamera>(CameraType::ThirdPerson);
    switch (_screen) {
    case Screen::Conversation: {
        int cameraId;
        CameraType cameraType = getConversationCamera(cameraId);
        if (cameraType == CameraType::Static) {
            area.setStaticCamera(cameraId);
        }
        _cameraType = cameraType;
        break;
    }
    case Screen::InGame:
        if (_cameraType != CameraType::FirstPerson && _cameraType != CameraType::ThirdPerson) {
            _cameraType = CameraType::ThirdPerson;
            // Returning to play during combat aims the camera from the leader
            // toward the last target.
            auto leader = _party.getLeader();
            auto target = _lastTarget.resolve();
            // The combat camera starts turning from rest again.
            if (_partyCombatMode) {
                thirdPerson.resetCombatTurn();
            }
            if (_partyCombatMode && leader && target) {
                thirdPerson.faceAlong(leader->position(), target->position());
            }
        }
        break;
    // A minigame looks through the first-person camera it drives, including
    // after a conversation over it has taken a camera of its own.
    case Screen::Turret:
    case Screen::SwoopRace:
        _cameraType = CameraType::FirstPerson;
        break;
    default:
        break;
    }
}

void Game::updateCamera(float dt) {
    // The world cameras belong to a module's area: the main menu and character
    // generation have none.
    if (!_module || !_module->area()) {
        return;
    }
    updateCameraType();
    auto &area = *_module->area();
    updateFreeLookExits();
    // Client combat mode holds the third-person camera in its combat behavior.
    area.setThirdPersonCombat(_partyCombatMode);
    // The combat camera follows the leader's posed head every frame.
    if (_partyCombatMode) {
        area.update3rdPersonCameraTarget();
    }
    auto &thirdPerson = *area.getCamera<ThirdPersonCamera>(CameraType::ThirdPerson);
    Camera *camera = getActiveCamera();
    if (camera) {
        // Play moves the view's tilt limits each frame, while the leader is not
        // down for the moment.
        if (_screen == Screen::InGame) {
            auto leader = _party.getLeader();
            if (leader && !leader->isTemporarilyDead()) {
                thirdPerson.updateTiltLimits(_leftButtonHeld, _module->player().steersBack(), dt);
            }
        }
        // The follow camera is placed at its first update since another
        // camera showed the scene, whatever was placed while it was away.
        if (_cameraType == CameraType::ThirdPerson && _updatedCameraType != CameraType::ThirdPerson) {
            thirdPerson.placeAtNextUpdate();
        }
        _updatedCameraType = _cameraType;
        // An animated camera's shot stands still while the world is held, the
        // player's pause included.
        camera->update(_cameraType == CameraType::Animated && holdsWorld() ? 0.0f : dt);

        // Behind the leader the listener sits three quarters of the way from
        // the camera to the point it follows, the leader's camera hook; any
        // other view, the death orbit included, listens from the camera.
        glm::vec3 listenerPosition {camera->sceneNode()->origin()};
        if (_cameraType == CameraType::ThirdPerson && !thirdPerson.isDeathOrbit() && _party.getLeader()) {
            listenerPosition += kThirdPersonListenerShare * (thirdPerson.targetPosition() - listenerPosition);
        }
        _services.audio.context.setListenerPosition(std::move(listenerPosition));
        // The listener faces where the camera looks: down its local -Z, with
        // its local +Y up.
        const glm::mat4 &cameraTransform = camera->sceneNode()->absoluteTransform();
        _services.audio.context.setListenerOrientation(-glm::normalize(glm::vec3(cameraTransform[2])),
                                                       glm::normalize(glm::vec3(cameraTransform[1])));
        updateEnvironment(camera->sceneNode()->origin());
        // A walkmesh that came, went or moved may now stand between a sound
        // and the listener, or no longer stand there.
        if (auto area = _module ? _module->area() : nullptr) {
            auto &graph = area->graph();
            const std::pair<const scene::ISceneGraph *, uint32_t> revision {&graph, graph.walkmeshRevision()};
            if (revision != _obstructionRevision) {
                _obstructionRevision = revision;
                _services.audio.mixer.invalidateObstruction();
            }
        }
    }
}

void Game::updateVisualEffects(float dt) {
    // Presentation: spawn, follow and retire the models of visual effects the
    // simulation started or ended since the last frame.
    if (!_module) {
        return;
    }
    VisualEffectPresenter::Context ctx;
    ctx.graph = &_services.scene.graphs.get(kSceneMain);
    // The swoop minigame's speed blur (SWMG_SetSpeedBlurEffect), laid over
    // the frame by the render pipeline (upstream #356's frame effect).
    // Outside a minigame the blur belongs to upstream's Force Speed motion-blur
    // programs (addMotionBlurProgram); only clear it when none is running.
    // Either is drawn only while the Force Speed option is on (setSpeedBlur).
    if (_miniGame) {
        bool speedBlur = _options.game.forceSpeed && _miniGame->speedBlurEnabled() && _miniGame->speedBlurRatio() > 0.0f;
        ctx.graph->setSpeedBlur(speedBlur);
        if (speedBlur) {
            ctx.graph->setSpeedBlurRatio(_miniGame->speedBlurRatio());
        }
    } else if (_motionBlurPrograms == 0) {
        ctx.graph->setSpeedBlur(false);
    }
    ctx.mixer = &_services.audio.mixer;
    ctx.modelOf = [this](uint32_t id) -> scene::ModelSceneNode * {
        auto object = getObjectById(id);
        if (!object) {
            return nullptr;
        }
        auto node = object->sceneNode();
        return node && node->type() == scene::SceneNodeType::Model ? static_cast<scene::ModelSceneNode *>(node.get()) : nullptr;
    };
    if (Camera *camera = getActiveCamera()) {
        if (camera->sceneNode()) {
            ctx.cameraPosition = camera->sceneNode()->origin();
        }
    }
    ctx.onRumble = [this](int pattern, float scale) {
        _padRumble.playPattern(pattern, scale);
    };
    _visualEffectPresenter.update(dt, ctx);
}

bool Game::conversationCameraFrames() const {
    return (_dialogUnderWay || isConversationActive()) &&
           (_cameraType == CameraType::Dialog || _cameraType == CameraType::Static || _cameraType == CameraType::Animated);
}

void Game::updateEnvironment(const glm::vec3 &cameraPosition) {
    auto module = _module;
    auto area = module ? module->area() : nullptr;
    if (!area) {
        return;
    }
    const bool conversationShot = conversationCameraFrames();
    const Room *room = nullptr;
    if (conversationShot) {
        room = area->roomUnder(cameraPosition);
    } else if (auto leader = _party.getLeader()) {
        room = leader->room();
    }
    if (!room || room == _soundRoom) {
        return;
    }
    // Every change of room eases the ambient scale, an area's first room
    // included.
    _soundRoom = room;
    const auto [envAudio, ambientScale] = area->roomAudio(*room);
    _services.audio.mixer.setAmbientScale(ambientScale);
    if (envAudio == _envAudio) {
        return;
    }
    _envAudio = envAudio;
    debug(LogChannel::Audio, "Room EnvAudio %d in %s", envAudio, room->name());
    if (auto environment = environmentOfEnvAudio(envAudio)) {
        _services.audio.context.setEnvironment(*environment);
    }
    _services.audio.mixer.setRoomReverb(envAudioReverberates(envAudio));
}

void Game::updateSceneGraph(float dt) {
    auto camera = getActiveCamera();
    if (!camera) {
        return;
    }
    auto &sceneGraph = _services.scene.graphs.get(kSceneMain);
    sceneGraph.setActiveCamera(camera->cameraSceneNode().get());
    // The party leader's feet decide which light casts shadows, so that they
    // do not shift as the camera moves.
    if (auto leader = _party.getLeader()) {
        sceneGraph.setShadowPoint(leader->position());
    } else {
        sceneGraph.clearShadowPoint();
    }
    const bool worldFrozen = isWorldFrozen();
    sceneGraph.setUpdateRoots(!worldFrozen);
    // While time is stopped only the excluded objects' models animate; a
    // frozen area stops them too.
    if (_timeStopped && !_paused && !pausesWorld(_screen)) {
        for (const auto &excluded : _timeStopExclusions) {
            auto object = excluded.resolve();
            auto model = object ? std::dynamic_pointer_cast<ModelSceneNode>(object->sceneNode()) : nullptr;
            if (model) {
                model->update(dt);
            }
        }
    }
    sceneGraph.setRenderAABB(isShowAABBEnabled());
    sceneGraph.setRenderWalkmeshes(isShowWalkmeshEnabled());
    bool renderDeveloperTriggers = _options.game.developer &&
                                   _screen == Screen::InGame &&
                                   _developerOverlay.visible &&
                                   _developerOverlay.triggers;
    sceneGraph.setRenderTriggers(isShowTriggersEnabled() || renderDeveloperTriggers);
    // Model animation advanced in tick(); this is the per-frame half.
    sceneGraph.updatePresentation(dt);
    _dofFrameTime += dt;
}

bool Game::getGlobalBoolean(const std::string &name) const {
    auto it = _globalBooleans.find(name);
    return it != _globalBooleans.end() ? it->second : false;
}

int Game::getGlobalNumber(const std::string &name) const {
    auto it = _globalNumbers.find(name);
    return it != _globalNumbers.end() ? it->second : 0;
}

std::string Game::getGlobalString(const std::string &name) const {
    auto it = _globalStrings.find(name);
    return it != _globalStrings.end() ? it->second : "";
}

std::shared_ptr<Location> Game::getGlobalLocation(const std::string &name) const {
    auto it = _globalLocations.find(name);
    return it != _globalLocations.end() ? it->second : nullptr;
}

void Game::setCustomToken(int token, std::string value) {
    _customTokens[token] = std::move(value);
}

// kUnrecognizedToken: game.h.

// The calendar the date and time tokens read: years of 12 months of 28 days,
// days of 24 hours. A year beyond the last one the calendar counts reads 1340.
static constexpr uint32_t kCalendarDaysInMonth = 28;
static constexpr uint32_t kCalendarMonthsInYear = 12;
static constexpr uint32_t kCalendarHoursInDay = 24;
static constexpr uint32_t kCalendarLastYear = 32767;
static constexpr uint32_t kCalendarYearPastLast = 1340;
// SetTime moves the calendar no further than this year.
static constexpr uint32_t kCalendarLastAdvanceYear = 32000;

void Game::advanceToTime(int hours, int minutes, int seconds, int milliseconds) {
    if ((hours | minutes | seconds | milliseconds) < 0) {
        return;
    }
    // The fields carry up from the milliseconds, in 64 bits so that no sum of
    // them wraps; the minutes carry by sixty, as the seconds do, whatever an
    // hour's length, and the hours carry whole days.
    static constexpr uint64_t kClockMinutesInHour = 60;
    const uint64_t totalSeconds =
        static_cast<uint64_t>(milliseconds) / kMillisecondsInSecond + static_cast<uint64_t>(seconds);
    const uint64_t totalMinutes = totalSeconds / kSecondsInMinute + static_cast<uint64_t>(minutes);
    const uint64_t totalHours = totalMinutes / kClockMinutesInHour + static_cast<uint64_t>(hours);
    const auto millisecond = static_cast<uint32_t>(milliseconds) % kMillisecondsInSecond;
    const auto second = static_cast<uint32_t>(totalSeconds % kSecondsInMinute);
    const auto minute = static_cast<uint32_t>(totalMinutes % kClockMinutesInHour);
    const auto hour = static_cast<uint32_t>(totalHours % kHoursInDay);
    uint64_t daysCarried = totalHours / kHoursInDay;

    const uint32_t timeOfDay =
        hour * millisecondsPerWorldHour() + minute * kMillisecondsInMinute + second * kMillisecondsInSecond + millisecond;

    // A time of day already past today is tomorrow's.
    if (daysCarried == 0 && timeOfDay < millisecondsPerWorldDay() && worldTimeOfDay() > timeOfDay) {
        daysCarried = 1;
    }
    // The days carried are counted on from today, within the years the
    // calendar moves to.
    const uint64_t day = static_cast<uint64_t>(worldTimeDay()) + daysCarried;
    if (day / (kCalendarDaysInMonth * kCalendarMonthsInYear) > kCalendarLastAdvanceYear) {
        return;
    }
    _worldTimeMilliseconds = toWorldMilliseconds(static_cast<uint32_t>(day), timeOfDay);
}

// What a token of stringtokens.2da stands for, by its actioncode.
enum class StringTokenAction {
    Deity = 0,
    GenderForm = 1,
    FullName = 2,
    FirstName = 3,
    LastName = 4,
    Race = 5,
    RaceLower = 6,
    Subrace = 7,
    Class = 8,
    ClassLower = 9,
    Level = 10,
    Alignment = 11,
    AlignmentLower = 12,
    LawChaos = 13,
    GoodEvil = 14,
    GameYear = 15,
    GameTime = 16,
    GameMonth = 17,
    PartOfDay = 18,
    StartAction = 19,
    StartCheck = 20,
    StartHighlight = 21,
    EndStart = 22,
    PlayerName = 23,
    Button = 24,
    KeyName = 25,
    MouseButton = 26,
    Bounty = 27
};

// The mouse-button texts a MouseButton token picks by its default value,
// with the buttons as they are and with them reversed.
static constexpr std::array<int, 4> kMouseButtonStrRefsK1 {48483, 48482, 48485, 48484};
static constexpr std::array<int, 4> kMouseButtonStrRefsTSL {48726, 48725, 48728, 48727};
static constexpr std::array<int, 4> kReversedMouseButtonStrRefsK1 {48482, 48483, 48484, 48485};
static constexpr std::array<int, 4> kReversedMouseButtonStrRefsTSL {48725, 48726, 48727, 48728};
// The bounty token reads this global number and names that many times this
// amount of credits.
static constexpr char kBountyGlobal[] = "300NAR_Bounty";
static constexpr int kBountyCreditsPerPoint = 500;

// Keys are numbered from the mouse's, then the keyboard's from Return, in
// bindablekeys.2da order, then the controller's. Key 0 names nothing.
static constexpr int kFirstKeyboardKey = 6;
static constexpr int kFirstControllerKey = 110;
// What a key outside the keyboard reads, and a keyboard key without a name.
static constexpr int kNonKeyboardKeyStrRefK1 = 48144;
static constexpr int kNonKeyboardKeyStrRefTSL = 48724;
static constexpr char kUnnamedKey[] = "N/A";
// Single-key input events in this range take their keys from keymap.2da rows
// "action<event>", two-key ones from rows "action<event>a" and "b".
static constexpr int kFirstMappedInputEvent = 200;
static constexpr int kLastMappedInputEventK1 = 265;
static constexpr int kLastMappedInputEventTSL = 269;
static constexpr int kFirstTwoKeyInputEvent = 280;
static constexpr int kLastTwoKeyInputEvent = 286;
// The alternate actions events, the left Shift's and then the right's.
static constexpr int kAlternateActionsInputEvent = 221;
// KotOR's free-look and left look-about bindings.
static constexpr int kFreeLookInputEventK1 = 208;
static constexpr int kLeftLookAboutInputEventK1 = 219;
static constexpr int kLeftAltKey = 26;

/** An input event the engine defines itself, and the key it takes. */
struct EngineInputEvent {
    int event {0};
    int key {0};
};

static constexpr std::array<EngineInputEvent, 24> kEngineInputEventsK1 {{
    {0x03, 110},
    {0x04, 111},
    {0x07, 111},
    {0x08, 110},
    {0x0b, 124},
    {0x0c, 113},
    {0x0d, 114},
    {0x17, 3},
    {0x18, 4},
    {0x19, 0},
    {0x41, 3},
    {0x42, 4},
    {0x43, 0},
    {0x44, 1},
    {0x45, 2},
    {0x46, 5},
    {0x50, 38},
    {0xb5, 6},
    {0xb6, 9},
    {0xb7, 10},
    {0xb8, 7},
    {0xb9, 8},
    {0xbb, 88},
    {0xbc, 89},
}};
static constexpr std::array<EngineInputEvent, 29> kEngineInputEventsTSL {{
    {0x01, 125},
    {0x03, 110},
    {0x04, 111},
    {0x07, 111},
    {0x08, 110},
    {0x0b, 122},
    {0x0c, 113},
    {0x0d, 114},
    {0x17, 3},
    {0x18, 4},
    {0x19, 0},
    {0x1a, 1},
    {0x33, 111},
    {0x34, 110},
    {0x37, 117},
    {0x38, 116},
    {0x41, 3},
    {0x42, 4},
    {0x43, 0},
    {0x44, 1},
    {0x45, 2},
    {0x46, 5},
    {0x50, 38},
    {0xb5, 6},
    {0xb6, 9},
    {0xb7, 10},
    {0xb8, 7},
    {0xb9, 8},
    {0xbb, 88},
}};

void Game::initInputEvents() {
    const bool tsl = isTSL();
    _inputEvents.clear();
    const auto addEngineEvents = [this](const auto &events) {
        for (const EngineInputEvent &engineEvent : events) {
            _inputEvents[engineEvent.event] = InputEventKeys {engineEvent.key, std::nullopt};
        }
    };
    if (tsl) {
        addEngineEvents(kEngineInputEventsTSL);
    } else {
        addEngineEvents(kEngineInputEventsK1);
    }

    auto keymap = getRequiredTwoDA(_services.resource.twoDas, "keymap");
    const int lastMappedEvent = tsl ? kLastMappedInputEventTSL : kLastMappedInputEventK1;
    const auto rowOf = [&keymap](int event, const std::string &suffix) {
        return keymap->indexByLabel("action" + std::to_string(event) + suffix);
    };
    // A disabled row makes no event.
    const auto enabled = [&keymap](int row) {
        return row != -1 && keymap->getInt(row, "disabled", 0) != 1;
    };
    const auto makesEvent = [&](int event, int row) {
        return enabled(row) && (tsl || event != kFreeLookInputEventK1);
    };
    // Keys are read from the column of the talk table's language when an
    // enabled single-key row gives a key there, else from the first
    // language's.
    std::string column = "language" + std::to_string(static_cast<int>(_services.resource.strings.language()));
    bool languageHasKeys = false;
    for (int event = kFirstMappedInputEvent; event <= lastMappedEvent && !languageHasKeys; ++event) {
        const int row = rowOf(event, "");
        languageHasKeys = makesEvent(event, row) && keymap->getInt(row, column, -1) >= 0;
    }
    if (!languageHasKeys) {
        column = "language0";
    }
    // A single-key row makes an event only when it gives a key that is not
    // negative.
    for (int event = kFirstMappedInputEvent; event <= lastMappedEvent; ++event) {
        const int row = rowOf(event, "");
        const int key = makesEvent(event, row) ? keymap->getInt(row, column, -1) : -1;
        if (key < 0) {
            continue;
        }
        const bool leftAlt = !tsl && event == kLeftLookAboutInputEventK1;
        _inputEvents[event] = InputEventKeys {leftAlt ? kLeftAltKey : key, std::nullopt};
    }
    // A two-key event is made from its A and B rows when both give a key that
    // is not negative and the two differ, or are both 0: the B key is its key
    // and the A key its alternate. Only the A row can disable it.
    for (int event = kFirstTwoKeyInputEvent; event <= kLastTwoKeyInputEvent; ++event) {
        const int rowA = rowOf(event, "a");
        const int rowB = rowOf(event, "b");
        if (!enabled(rowA) || rowB == -1) {
            continue;
        }
        const int keyA = keymap->getInt(rowA, column, -1);
        const int keyB = keymap->getInt(rowB, column, -1);
        if (keyA < 0 || keyB < 0 || (keyA == keyB && keyA != 0)) {
            continue;
        }
        _inputEvents[event] = InputEventKeys {keyB, keyA};
    }
    // A menu that holds the input takes an alternate actions event only when
    // its row's ICPCGUI is set.
    for (size_t i = 0; i < _menusTakeAlternateActions.size(); ++i) {
        const int row = rowOf(kAlternateActionsInputEvent + static_cast<int>(i), "");
        _menusTakeAlternateActions[i] = enabled(row) && keymap->getInt(row, "icpcgui", 0) != 0;
    }

    auto keys = getRequiredTwoDA(_services.resource.twoDas, "bindablekeys");
    _keyNameStrRefs.clear();
    for (int row = 0; row < keys->getRowCount(); ++row) {
        _keyNameStrRefs.push_back(keys->getInt(row, "keynamestrref", -1));
    }
}

// Text between "<" and ">" names a token; "<<" and "{{" stand for "<" and
// "{". Text between "{" and "}" is dropped, as is text that a StartAction or
// StartCheck token hides; token values are kept either way. A string with no
// token or note is returned as it is.
std::string Game::parseTokens(const std::string &text, const std::map<int, std::string> &customTokens,
                              std::optional<std::reference_wrapper<const Creature>> subject, bool hideActions,
                              bool &hidden) const {
    hidden = false;
    if (text.find_first_of("<{") == std::string::npos) {
        return text;
    }
    std::string result;
    size_t start = 0;
    size_t i = 0;
    const auto appendLiteral = [&](size_t end) {
        if (!hidden) {
            result.append(text, start, end - start);
        }
    };
    while (i < text.size()) {
        const char c = text[i];
        if (c != '<' && c != '{') {
            ++i;
            continue;
        }
        if (i + 1 < text.size() && text[i + 1] == c) {
            appendLiteral(i + 1);
            i += 2;
            start = i;
            continue;
        }
        appendLiteral(i);
        const size_t close = text.find(c == '<' ? '>' : '}', i + 1);
        if (c == '<') {
            if (close == std::string::npos) {
                result += kUnrecognizedToken;
            } else {
                result += getTokenValue(text.substr(i + 1, close - i - 1), customTokens, subject, hideActions,
                                        hidden);
            }
        }
        i = close == std::string::npos ? text.size() : close + 1;
        start = i;
    }
    appendLiteral(text.size());
    return result;
}

std::string Game::getTokenValue(const std::string &name, const std::map<int, std::string> &customTokens,
                                std::optional<std::reference_wrapper<const Creature>> subject, bool hideActions,
                                bool &hidden) const {
    static constexpr char kCustomTokenPrefix[] = "CUSTOM";
    static constexpr size_t kCustomTokenPrefixLength = 6;
    if (name.size() > kCustomTokenPrefixLength && name.compare(0, kCustomTokenPrefixLength, kCustomTokenPrefix) == 0) {
        uint32_t token = 0;
        for (size_t i = kCustomTokenPrefixLength; i < name.size(); ++i) {
            if (!std::isdigit(static_cast<unsigned char>(name[i]))) {
                return kUnrecognizedToken;
            }
            token = token * 10 + static_cast<uint32_t>(name[i] - '0');
        }
        auto it = customTokens.find(static_cast<int>(token));
        return it != customTokens.end() ? it->second : kUnrecognizedToken;
    }

    const auto found = _stringTokens.find(name);
    if (found == _stringTokens.end()) {
        return kUnrecognizedToken;
    }
    const auto &token = found->second;
    auto &strings = _services.resource.strings;
    const auto strRef = [&](int index) { return token.strRefs[index]; };
    const int defaultValue = token.defaultStrRef;
    // Interface text is itself parsed, on the same hiding state.
    const auto guiText = [&](int textStrRef) {
        return parseTokens(strings.getText(textStrRef), customTokens, subject, hideActions, hidden);
    };
    const auto action = static_cast<StringTokenAction>(token.action);
    // TSL also asks for a subject before naming the player.
    const bool needsSubject = (action >= StringTokenAction::FullName && action <= StringTokenAction::AlignmentLower) ||
                              action == StringTokenAction::GoodEvil ||
                              (isTSL() && action == StringTokenAction::PlayerName);
    std::string value;
    if (needsSubject && !subject) {
        value = guiText(defaultValue);
    } else {
        const std::string pcName = _party.playerCharacterName();
        const size_t space = pcName.find(' ');
        switch (action) {
        case StringTokenAction::Deity:
            value = guiText(strRef(0));
            break;
        case StringTokenAction::GenderForm:
            // Only a female creature takes the second form.
            value = guiText(strRef(subject && subject->get().gender() == Gender::Female ? 1 : 0));
            break;
        case StringTokenAction::FullName:
            // TSL names the player character; K1 names the subject.
            value = isTSL() ? pcName : subject->get().name();
            break;
        case StringTokenAction::PlayerName:
            value = pcName;
            break;
        case StringTokenAction::FirstName:
            value = !isTSL() ? subject->get().firstName() : space == std::string::npos ? pcName
                                                                                       : pcName.substr(0, space);
            break;
        case StringTokenAction::LastName:
            if (!isTSL()) {
                value = subject->get().lastName();
            } else {
                // A name without a second word is its own last name.
                const std::string last = space == std::string::npos ? std::string() : pcName.substr(space + 1);
                value = last.empty() ? pcName : last;
            }
            break;
        case StringTokenAction::Race:
        case StringTokenAction::RaceLower: {
            const Race &race = subject->get().race();
            value = strings.getText(action == StringTokenAction::Race ? race.converName : race.converNameLower);
            break;
        }
        case StringTokenAction::Subrace:
            // A creature without subrace text reads its race's name.
            value = strings.getText(subject->get().race().name);
            break;
        case StringTokenAction::Class:
        case StringTokenAction::ClassLower:
        case StringTokenAction::Level: {
            // The first class is the one named; a creature without one has none to name.
            const auto &classLevels = subject->get().attributes().classLevels();
            if (classLevels.empty()) {
                break;
            }
            const auto &[firstClass, firstClassLevel] = classLevels.front();
            if (action == StringTokenAction::Level) {
                value = std::to_string(firstClassLevel);
            } else if (action == StringTokenAction::Class) {
                value = firstClass->name();
            } else {
                value = strings.getText(firstClass->lowerNameStrRef());
            }
            break;
        }
        case StringTokenAction::Alignment:
        case StringTokenAction::AlignmentLower:
            value = strings.getText(0);
            break;
        case StringTokenAction::GoodEvil: {
            // The good-evil forms: the evil one, the neutral one and the good one.
            const Alignment alignment = subject->get().alignment();
            value = guiText(strRef(alignment == Alignment::DarkSide  ? 2
                                   : alignment == Alignment::Neutral ? 1
                                                                     : 0));
            break;
        }
        case StringTokenAction::GameYear: {
            const uint32_t year = worldTimeDay() / (kCalendarDaysInMonth * kCalendarMonthsInYear);
            value = std::to_string(year > kCalendarLastYear ? kCalendarYearPastLast : year);
            break;
        }
        case StringTokenAction::GameTime:
            // A 12-hour clock: midnight and noon read 12.
            value = std::to_string((worldTimeHour() + kCalendarHoursInDay / 2 - 1) % (kCalendarHoursInDay / 2) + 1);
            break;
        case StringTokenAction::GameMonth:
            value = std::to_string(worldTimeDay() / kCalendarDaysInMonth % kCalendarMonthsInYear + 1);
            break;
        case StringTokenAction::PartOfDay: {
            // The hours before dawn and after dusk take the first form; the
            // hours from dawn to dusk split evenly into the other three.
            const auto &info = _module->info();
            const int hour = static_cast<int>(worldTimeHour());
            int part = 0;
            if (hour >= info.dawnHour && hour <= info.duskHour) {
                part = 3 * (hour - info.dawnHour) / (info.duskHour - info.dawnHour + 1) + 1;
            }
            value = guiText(strRef(part));
            break;
        }
        case StringTokenAction::StartAction:
        case StringTokenAction::StartCheck:
            hidden = hideActions;
            break;
        case StringTokenAction::StartHighlight:
            break;
        case StringTokenAction::EndStart:
            hidden = false;
            break;
        case StringTokenAction::Button:
            value = std::string(1, static_cast<char>(defaultValue));
            break;
        case StringTokenAction::KeyName: {
            // The name of the key bound to the input event the default names;
            // a two-key event names its alternate key when strref1 is 2 or
            // more. Without an event or a key it reads string 0. A keyboard
            // key is named by its bindablekeys.2da text.
            value = strings.getText(0);
            const auto event = _inputEvents.find(defaultValue);
            if (event == _inputEvents.end()) {
                break;
            }
            const auto &eventKeys = event->second;
            const int key = eventKeys.alternateKey && strRef(0) >= 2 ? *eventKeys.alternateKey : eventKeys.key;
            if (key == 0) {
                break;
            }
            if (key < kFirstKeyboardKey || key >= kFirstControllerKey) {
                value = strings.getText(isTSL() ? kNonKeyboardKeyStrRefTSL : kNonKeyboardKeyStrRefK1);
                break;
            }
            const size_t keyRow = key - kFirstKeyboardKey;
            value = keyRow < _keyNameStrRefs.size() ? strings.getText(_keyNameStrRefs[keyRow]) : kUnnamedKey;
            break;
        }
        case StringTokenAction::MouseButton: {
            // A default outside the four texts reads string 0.
            const bool reversed = _options.game.mouse.reverseButtons;
            const auto &mouseButtons = isTSL() ? (reversed ? kReversedMouseButtonStrRefsTSL : kMouseButtonStrRefsTSL)
                                               : (reversed ? kReversedMouseButtonStrRefsK1 : kMouseButtonStrRefsK1);
            const bool known = defaultValue >= 0 && defaultValue < static_cast<int>(mouseButtons.size());
            value = strings.getText(known ? mouseButtons[defaultValue] : 0);
            break;
        }
        case StringTokenAction::Bounty:
            // Only TSL has the bounty token.
            value = isTSL() ? std::to_string(getGlobalNumber(kBountyGlobal) * kBountyCreditsPerPoint)
                            : kUnrecognizedToken;
            break;
        default:
            value = kUnrecognizedToken;
            break;
        }
    }
    // TSL trims the spaces from both ends of a token's value; KotOR keeps it
    // as it is.
    if (isTSL()) {
        value.erase(0, value.find_first_not_of(' '));
        value.erase(value.find_last_not_of(' ') + 1);
    }
    return value;
}

std::string Game::substituteCustomTokens(std::string str) const {
    bool hidden = false;
    const auto leader = _party.getLeader();
    return parseTokens(str, _customTokens, Creature::asCreature(leader), false, hidden);
}

std::string Game::getInterfaceText(int strRef) const {
    return substituteCustomTokens(_services.resource.strings.getText(strRef));
}

std::string Game::getInterfaceText(int strRef, const std::map<int, std::string> &tokens) {
    for (const auto &[token, value] : tokens) {
        setCustomToken(token, value);
    }
    return getInterfaceText(strRef);
}

std::string Game::getFeedbackText(int strRef) const {
    bool hidden = false;
    return parseTokens(_services.resource.strings.getText(strRef), _customTokens, std::nullopt, false, hidden);
}

std::string Game::getFeedbackText(int strRef, const std::map<int, std::string> &tokens) {
    for (const auto &[token, value] : tokens) {
        setCustomToken(token, value);
    }
    return getFeedbackText(strRef);
}

std::string Game::substituteLogTokens(std::string str) const {
    bool hidden = false;
    const auto leader = _party.getLeader();
    return parseTokens(str, _customTokens, Creature::asCreature(leader), true, hidden);
}

std::string Game::substituteLogTokens(std::string str, const Creature &subject) const {
    bool hidden = false;
    return parseTokens(str, _customTokens, subject, true, hidden);
}

// Our callers resolve a string with some custom tokens standing in for (or
// added to) the set ones, without keeping them; upstream's token parser does
// the resolving.
std::string Game::substituteCustomTokens(std::string str, const std::map<int, std::string> &tokens) const {
    auto customTokens = _customTokens;
    for (const auto &[token, value] : tokens) {
        customTokens[token] = value;
    }
    bool hidden = false;
    const auto leader = _party.getLeader();
    return parseTokens(str, customTokens, Creature::asCreature(leader), false, hidden);
}

std::string Game::substituteCustomToken(std::string str, int token, std::string value) const {
    return substituteCustomTokens(std::move(str), {{token, std::move(value)}});
}

void Game::setGlobalBoolean(const std::string &name, bool value) {
    // K2 systems merge: the prestige classes are offered by the PC's
    // alignment at the Revan reveal, so it is recorded the first time K1's
    // reveal flag is set (eval/spec/k2_merge.md, "Prestige classes").
    if (value && k2ContentInK1() && name == prestige::kRevealGlobal &&
        !getGlobalBoolean(name) && getGlobalNumber(prestige::kRevealAlignmentGlobal) <= 0) {
        if (auto pc = _party.actualPlayer()) {
            setGlobalNumber(prestige::kRevealAlignmentGlobal, pc->goodEvil() + 1);
        }
    }
    _globalBooleans[name] = value;
}

std::shared_ptr<Creature> Game::levelUpInProgress() const {
    if (_screen != Screen::CharacterGeneration || !_charGen || _charGen->type() != CharacterGeneration::Type::LevelUp) {
        return nullptr;
    }
    return _charGen->levelUpMember();
}

bool Game::k2Merged() const {
    return _services.resource.k2Merge != nullptr;
}

bool Game::hidesK2Row(const std::string &table, int row) const {
    auto *merge = _services.resource.k2Merge;
    if (isTSL() || !merge || k2ContentInK1()) {
        return false;
    }
    const int k1Rows = merge->k1RowCount(table);
    return k1Rows >= 0 && row >= k1Rows;
}

void Game::refreshContentToggles() {
    auto toggles = ContentToggles::fromSettings(_userSettings);
    if (_coop && _coop->isClient()) {
        // A guest plays by the host's content (ModuleInfo carries it).
        if (auto host = _coop->hostContentToggleBits()) {
            toggles = ContentToggles::fromBits(*host);
        }
    }
    if (toggles != _contentToggles) {
        info("Content toggles: " + std::to_string(static_cast<int>(toggles.toBits())));
    }
    _contentToggles = toggles;
    if (!_contentTogglesRead) {
        _contentTogglesRead = true;
        _k2UiArtAtStartup = _contentToggles.k2UiArtInK1;
    }
    // Blue K2 icons only under a K1 presentation; the textures keep their own
    // K2-merge condition (resource module).
    _services.resource.textures.setK1IconPaletteAllowed(_contentToggles.k2FeatIconsBlue);
}

prestige::Facts Game::prestigeFactsFor(const Creature &creature, bool asPlayerCharacter) const {
    prestige::Facts facts;
    // k2_content_in_k1 off: K1 offers no prestige classes (upstream).
    facts.k2Merged = k2ContentInK1();
    auto pc = _party.actualPlayer();
    facts.playerCharacter = asPlayerCharacter || pc.get() == &creature;
    facts.revealed = getGlobalBoolean(prestige::kRevealGlobal);
    int recorded = getGlobalNumber(prestige::kRevealAlignmentGlobal);
    if (recorded > 0) {
        facts.revealGoodEvil = recorded - 1;
    }
    facts.goodEvil = creature.goodEvil();
    for (const auto &[clazz, level] : creature.attributes().classLevels()) {
        facts.classes.push_back(clazz->type());
    }
    return facts;
}

std::vector<ClassType> Game::prestigeOffersFor(const Creature &creature, bool asPlayerCharacter) const {
    if (!k2ContentInK1()) {
        return {};
    }
    auto offered = prestige::offeredClasses(prestigeFactsFor(creature, asPlayerCharacter));
    // Only classes the merged classes.2da defines.
    auto classes = _services.resource.twoDas.get("classes");
    offered.erase(std::remove_if(offered.begin(), offered.end(), [&classes](ClassType type) {
                      return !classes || static_cast<int>(type) >= classes->getRowCount();
                  }),
                  offered.end());
    return offered;
}

void Game::setGlobalNumber(const std::string &name, int value) {
    // SetGlobalNumber stores the low byte in its signed-char table.
    // Express that conversion portably instead of relying on plain-char
    // signedness or an implementation-defined narrowing conversion.
    uint8_t raw = static_cast<uint8_t>(value);
    _globalNumbers[name] = raw <= 0x7f ? static_cast<int>(raw)
                                       : static_cast<int>(raw) - 0x100;
}

std::vector<SavedGame> Game::savedGames() const {
    return discoverSavedGames(_path);
}

void Game::setGlobalString(const std::string &name, const std::string &value) {
    _globalStrings[name] = value;
}

void Game::setGlobalLocation(const std::string &name, const std::shared_ptr<Location> &location) {
    _globalLocations[name] = location;
}

// Combat mode is the leader's, in the area it stands in. Outside a module (the
// main menu, character generation) nobody is in combat mode.
void Game::syncPartyCombatMode() {
    auto leader = _party.getLeader();
    std::shared_ptr<Area> area;
    if (_module) {
        area = _module->area();
    }
    _partyCombatLeader = RuntimeObjectRef<Creature>(leader);
    _partyCombatArea = RuntimeObjectRef<Area>(area);
    _partyCombatMode = leader && area && area->isObjectResident(*leader) && leader->partyCombatMode();
    if (!_partyCombatMode) {
        _attackMashTime = 0.0f;
    }
}

// NoClicksFor in seconds, for our callers: upstream's world-time click mark.
void Game::blockClicksFor(float seconds) {
    if (!(seconds > 0.0f)) {
        return;
    }
    markNoClickEvent(static_cast<uint32_t>(std::llround(seconds * 1000.0f)));
}

bool Game::isMouseLooking() const {
    if (_screen != Screen::InGame || _cameraType != CameraType::ThirdPerson || hasModalPanel()) {
        return false;
    }
    // Without a module there is no world camera to turn.
    const auto *camera = getActiveCamera();
    return camera && camera->isMouseLookMode();
}

bool Game::isPointerOnHUD(int x, int y) const {
    return _hud && getScreenGUI() == _hud.get() && _hud->holdsPointer(x, y);
}

TargetMenuPart Game::targetMenuPartAt(int x, int y) const {
    return _hud && getScreenGUI() == _hud.get() ? _hud->targetMenuPartAt(x, y) : TargetMenuPart::None;
}

void Game::updateMouseLookPointer() {
    const bool looking = isMouseLooking();
    if (looking && !_mouseLookPointer) {
        _mouseLookPointer = _pointer->position();
    } else if (!looking && _mouseLookPointer) {
        const glm::ivec2 position = *_mouseLookPointer;
        _mouseLookPointer.reset();
        _pointerWarp = position;
        handle(input::Event::newMouseMotion(input::MouseMotionEvent {position.x, position.y, 0.0f, 0.0f}));
    }
}

void Game::setRelativeMouseMode(bool relative) {
    _relativeMouseMode = relative;
}

void Game::withLoadingScreen(const std::string &moduleName, const std::function<void()> &block) {
    if (!_loadScreen) {
        _loadScreen = tryLoadGUI<LoadingScreen>();
    }
    if (_loadScreen) {
        _loadScreen->setModuleImage(moduleName);
        _loadScreen->setProgress(0);
        // A gameplay hint from loadscreenhints.2da, picked on the cosmetic
        // stream (presentation only).
        std::string hint;
        if (auto hints = _services.resource.twoDas.get("loadscreenhints"); hints && hints->getRowCount() > 0) {
            int strref = loadScreenHint(*hints, cosmeticRandomInt(0, hints->getRowCount() - 1));
            if (strref >= 0) {
                hint = _services.resource.strings.getText(strref);
            }
        }
        _loadScreen->setHint(hint);
    }
    changeScreen(Screen::Loading);
    applySoundMode();
    render();
    startLoadMusic();
    block();
    // KotOR's loading screen takes its music with it; TSL's plays on until
    // the area's sounds start. The transition list is cleared at the load's
    // end.
    if (!isTSL()) {
        stopLoadMusic();
    }
    _loadComesWithMovies = false;
    // Player input returns once a load is done.
    _playerInputBlocked = false;
}

/**
 * Terminal destination for a load that failed after the commit boundary.
 *
 * openMainMenu retires whatever was half-built and drops the candidate mounts
 * with it, so nothing of either session survives.
 */
void Game::retireToMainMenu() {
    openMainMenu();
}

// The selector of the TSL menu that shows the party leader.
static constexpr int kLeaderMenuSelector = 4;

void Game::openMainMenu() {
    // A host that leaves its world for the menu (a script's EndGame goes
    // straight here, and a load that cannot be retired lands here) has no game
    // left for its guests to follow and sends them nothing more: a guest on the
    // host's movie would hold its last picture until the session's reconnect
    // expiry. End the session, so its Bye tells them.
    if (_coop && _coop->isHost() && _module) {
        endCoopSession();
    }
    // Only a committed playable session may replace the durable menu snapshot.
    // Cold startup and recovery from a partial load must not erase it.
    if (isTSL() && _runtimeSessionPlayable) {
        // Leaving a game keeps the completion record its scripts left, for
        // the games after it; an older game's lower record does not replace it.
        const int completed = getGlobalNumber(kGameCompleteGlobal);
        if (completed > _options.game.gameCompleted) {
            _options.game.gameCompleted = completed;
            saveGameCompleted(_options.game.configurationPath, completed);
        }
        MenuPresentation state;
        state.selector = MenuPresentation::validateSelector(getGlobalNumber("GBL_MAIN_SITH_LORD"));
        if (state.selector == kLeaderMenuSelector) {
            if (auto leader = _party.getLeader()) {
                state.leader = leader->presentation();
            }
        }
        _options.game.menuPresentation = state;
        state.save(_options.game.configurationPath);
    }
    resetGame();
    if (menuThemesAvailable()) {
        // Each show of the menu picks the next theme (spec p1_k2menus.md).
        _menuIdleSwitches = 0;
        _mainMenu = newThemedMainMenu();
    } else if (!_mainMenu) {
        // The main menu is the game's home screen: failing to load it is an error
        // of its own, not a screen left blank.
        auto mainMenu = std::make_unique<MainMenu>(*this, _services);
        mainMenu->init();
        _mainMenu = std::move(mainMenu);
    } else {
        _mainMenu->refreshScene();
    }
    if (!_saveLoad) {
        _saveLoad = tryLoadGUI<SaveLoad>();
    }
    playMusic(_mainMenu->musicResRef(), _mainMenu->musicClips());
    changeScreen(Screen::MainMenu);
}

void Game::openMainMenuOptions() {
    if (!_mainMenuOptions) {
        _mainMenuOptions = std::make_unique<OptionsMenu>(*this, _services, false);
        _mainMenuOptions->init();
    }
    changeScreen(Screen::Options);
}

// The main menu's music plays on under its options.
void Game::closeMainMenuOptions() {
    changeScreen(Screen::MainMenu);
}

static constexpr int kPauseTutorial = 6;

void Game::pressPauseKey() {
    // Pausing asks for the pause tutorial; the sound plays unless it opens.
    const bool paused = togglePlayerPause();
    if (paused && requestTutorialWindow(kPauseTutorial)) {
        return;
    }
    _services.game.guiSounds.play(_services.game.guiSounds.getActionAccepted());
}

void Game::pressPauseButton() {
    // The HUD toggle asks for the pause tutorial whichever way it turns play.
    togglePlayerPause();
    requestTutorialWindow(kPauseTutorial);
}

static constexpr int kSoloModeOnStrRef = 37889;
static constexpr int kSoloModeForStealthStrRef = 37890;
static constexpr int kSoloModeOffStrRef = 37891;
static constexpr int kSoloModeOffStealthedStrRef = 37892;
static constexpr char kSoloModeScript[] = "k_sup_solo";

void Game::requestStealth() {
    auto leader = _party.getLeader();
    if (!leader || !leader->isStealthCapable()) {
        return;
    }
    if (_party.isSoloMode() || _party.getSize() == 1) {
        leader->useSkill(SkillType::Stealth, leader);
    } else {
        showSoloModeQuery(true);
    }
}

// The open query closes by itself, without restoring the pause, once a
// conversation or a transition starts or the leader goes down.
void Game::updateSoloModeQuery() {
    if (!_soloModeQueryOpen) {
        return;
    }
    if (!_confirmPopup || !_confirmPopup->isVisible()) {
        _soloModeQueryOpen = false;
        return;
    }
    // The query is up only in play.
    auto leader = _party.getLeader();
    if (_dialogUnderWay || _module->area()->transitionPending() ||
        (leader && (leader->isDead() || (_party.isMember(*leader) && leader->currentHitPoints() <= 0)))) {
        _soloModeQueryOpen = false;
        _confirmPopup->hide();
    }
}

// The query pauses play while it is up, unless play was already paused.
void Game::showSoloModeQuery(bool forStealth) {
    auto leader = _party.getLeader();
    if (_dialogUnderWay || _module->area()->transitionPending() || !leader || leader->isDead() ||
        leader->currentHitPoints() <= 0 || _party.getSize() <= 1) {
        _services.game.guiSounds.play(_services.game.guiSounds.getActionUnavailable());
        return;
    }
    if (!_confirmPopup) {
        _confirmPopup = tryLoadGUI<ConfirmPopup>();
    }
    if (!_confirmPopup) {
        return;
    }
    int strRef = kSoloModeOnStrRef;
    if (forStealth) {
        strRef = kSoloModeForStealthStrRef;
    } else if (_party.isSoloMode()) {
        strRef = leader->isStealthed() ? kSoloModeOffStealthedStrRef : kSoloModeOffStrRef;
    }
    const bool pausedBefore = isPausedAtFrameEnd();
    if (!pausedBefore) {
        setPaused(true);
    }
    auto restorePause = [this, pausedBefore]() {
        _soloModeQueryOpen = false;
        if (!pausedBefore) {
            setPaused(false);
        }
    };
    putMessagePopupOnTop();
    _confirmPopup->showConfirm(
        _services.resource.strings.getText(strRef),
        [this, forStealth, restorePause]() {
            _soloModeQueryOpen = false;
            _party.setSoloMode(!_party.isSoloMode());
            _scriptRunner->run(kSoloModeScript, script::kObjectInvalid);
            if (forStealth) {
                if (auto leader = _party.getLeader()) {
                    leader->useSkill(SkillType::Stealth, leader);
                }
            }
            restorePause();
        },
        restorePause);
    _soloModeQueryOpen = true;
}

// The party-killed autopause comes at most once in this many seconds.
static constexpr float kPartyKilledAutoPauseInterval = 2.0f;
// After a door is opened, unlocked or bashed, an autopause requested within
// this many seconds is deferred by the second constant.
static constexpr float kAutoPauseDelayWindow = 5.0f;
static constexpr float kDeferredAutoPauseDelay = 1.0f;

// Co-op (ours): while a session runs, as host or guest, upstream's autopause
// and tutorial windows stay off, as in headless runs (Game::init). Either
// would pause the shared world until this player lifts it, holding everyone
// else; the co-op pause (CommandType::Pause) is the session's own. The
// configuration is not rewritten, so single player keeps the player's
// settings.
static bool coopHoldsUpstreamPauses(const Game &game) {
    return game.coop() != nullptr;
}

void Game::requestAutoPause(AutoPauseReason reason) {
    if (coopHoldsUpstreamPauses(*this)) {
        return;
    }
    const auto &options = _options.game.autoPause;
    bool enabled = false;
    switch (reason) {
    case AutoPauseReason::EnemySighted:
        enabled = options.enemySighted;
        break;
    case AutoPauseReason::EndOfCombatRound:
        enabled = options.endOfCombatRound;
        break;
    case AutoPauseReason::ActionMenu:
        enabled = options.actionMenu;
        break;
    case AutoPauseReason::PartyKilled:
        enabled = options.partyKilled;
        break;
    case AutoPauseReason::MineSighted:
        enabled = options.mineSighted;
        break;
    case AutoPauseReason::NewTargetSelected:
        enabled = options.newTargetSelected;
        break;
    }
    if (!enabled) {
        return;
    }
    autoPause(reason);
}

void Game::deferAutoPause(AutoPauseReason reason) {
    _deferredAutoPauseDelay = kDeferredAutoPauseDelay;
    _autoPauseDelayWindow = 0.0f;
    _deferredAutoPauseReason = reason;
}

void Game::autoPause(AutoPauseReason reason) {
    // Autopause never stacks on an existing pause.
    if (_autoPaused || isPausedAtFrameEnd() || coopHoldsUpstreamPauses(*this)) {
        return;
    }
    // Within the delay window the request is deferred, even one made during
    // a conversation.
    if (_autoPauseDelayWindow > 0.0f) {
        deferAutoPause(reason);
        return;
    }
    // Autopause applies only over live play, and never while a conversation
    // is under way.
    if (_screen != Screen::InGame || _dialogUnderWay) {
        return;
    }
    if (reason == AutoPauseReason::PartyKilled) {
        if (_partyKilledAutoPauseDelay > 0.0f) {
            return;
        }
        _partyKilledAutoPauseDelay = kPartyKilledAutoPauseInterval;
    }
    static const std::map<AutoPauseReason, PauseReason> kPauseReasons {
        {AutoPauseReason::EnemySighted, PauseReason::EnemySighted},
        {AutoPauseReason::EndOfCombatRound, PauseReason::EndOfCombatRound},
        {AutoPauseReason::ActionMenu, PauseReason::ActionMenu},
        {AutoPauseReason::PartyKilled, PauseReason::PartyKilled},
        {AutoPauseReason::MineSighted, PauseReason::MineSighted},
        {AutoPauseReason::NewTargetSelected, PauseReason::NewTargetSelected}};
    setPaused(true, kPauseReasons.at(reason), true);
}

void Game::setPaused(bool paused, PauseReason reason, bool autoPause) {
    // A transition under way has unpaused play and keeps it so.
    if (_module && _module->area() && _module->area()->transitionPending()) {
        return;
    }
    if (_pauseRequest) {
        if (paused == _paused) {
            _pauseRequest.reset();
        }
        return;
    }
    if (paused != _paused) {
        _pauseRequest = PauseRequest {paused, reason, autoPause};
    }
}

void Game::setPausedNow(bool paused) {
    _pauseRequest.reset();
    _paused = paused;
    if (!paused) {
        _autoPaused = false;
    }
}

void Game::applyPauseRequest() {
    if (!_pauseRequest) {
        return;
    }
    const PauseRequest request {*_pauseRequest};
    _pauseRequest.reset();
    _paused = request.paused;
    if (request.paused) {
        _pauseReason = request.reason;
        _autoPaused = request.autoPause;
    } else {
        _autoPaused = false;
    }
}

void Game::delayNextEnemyAutoPause() {
    if (_deferredAutoPauseDelay <= 0.0f) {
        _autoPauseDelayWindow = kAutoPauseDelayWindow;
    }
}

// A deferred autopause is dropped when the leader is in combat mode once it
// is due. TSL pauses for an enemy sighting first; otherwise the stored reason
// pauses.
void Game::updateDeferredAutoPause(float frameTime) {
    if (_deferredAutoPauseDelay > 0.0f) {
        _deferredAutoPauseDelay -= frameTime;
        if (_deferredAutoPauseDelay <= 0.0f && !_partyCombatMode) {
            if (isTSL()) {
                autoPause(AutoPauseReason::EnemySighted);
            }
            autoPause(_deferredAutoPauseReason);
        }
    } else if (_autoPauseDelayWindow > 0.0f) {
        _autoPauseDelayWindow -= frameTime;
    }
}

void Game::setAutoPauseOptions(const AutoPauseOptions &options) {
    _options.game.autoPause = options;
}

void Game::setFeedbackOptions(const FeedbackOptions &options) {
    const bool smallFontsTurned = options.smallFonts != _options.game.feedback.smallFonts;
    _options.game.feedback = options;
    if (smallFontsTurned) {
        _services.gui.guis.setSmallFonts(options.smallFonts);
    }
    _services.gui.guis.tooltip().setEnabled(options.tooltips);
}

// The tooltips' panel. KotOR has one for each screen height, scaled by the
// screen's height over three quarters of the width the panel was made for.
// TSL has one for all, scaled from 800x600 keeping its shape.
void Game::loadTooltipPanel() {
    const int width = _options.graphics.width;
    const int height = _options.graphics.height;
    std::string resRef {"tooltip8X6_p"};
    int layoutWidth {800};
    int layoutHeight {600};
    if (!isTSL()) {
        struct Panel {
            int minHeight;
            const char *resRef;
            int madeWidth;
        };
        static constexpr std::array<Panel, 5> kPanels {{{1200, "tooltip16X12", 1600},
                                                        {1024, "tooltip12x10", 1280},
                                                        {960, "tooltip12X9", 1280},
                                                        {768, "tooltip10X8", 1024},
                                                        {0, "tooltip8X6", 800}}};
        const auto found = std::find_if(kPanels.begin(), kPanels.end(), [height](const Panel &candidate) {
            return height >= candidate.minHeight;
        });
        const Panel &chosen = found != kPanels.end() ? *found : kPanels.back();
        resRef = chosen.resRef;
        // The width keeps the screen's shape, so the height alone sets the
        // scale.
        layoutHeight = chosen.madeWidth * 3 / 4;
        layoutWidth = height > 0
                          ? static_cast<int>(std::lround(static_cast<float>(width) * static_cast<float>(layoutHeight) / static_cast<float>(height)))
                          : chosen.madeWidth;
    }
    auto panel = _services.gui.guis.get(resRef, [](gui::IGUI &gui) {
        gui.setScaling(gui::IGUI::ScalingMode::PositionRelativeToCenter);
    });
    // Without its panel the game runs without tooltips.
    if (!panel) {
        warn("Game: tooltip panel not found: " + resRef);
        return;
    }
    panel->setResolution(layoutWidth, layoutHeight);
    panel->refreshLayout();
    _services.gui.guis.tooltip().setPanel(std::move(panel));
}

void Game::saveAutoPauseOptions() const {
    _options.game.autoPause.save(_options.game.configurationPath);
}

void Game::saveFeedbackOptions() const {
    _options.game.feedback.save(_options.game.configurationPath);
}

void Game::saveDifficultyLevel() const {
    reone::game::saveDifficultyLevel(_options.game.configurationPath, _options.game.clientDifficulty);
}

void Game::saveMouseOptions() const {
    _options.game.mouse.save(_options.game.configurationPath);
}

void Game::saveGameplayOptions() const {
    _options.game.gameplay.save(_options.game.configurationPath);
}

void Game::saveKeybindOptions() const {
    for (int i = 0; i < _options.game.keybinds.size(); ++i) {
        _options.game.keybinds[i].save(_options.game.configurationPath, i);
    }
}

void Game::saveSoundOptions() const {
    reone::game::saveSoundOptions(_options.game.configurationPath, _options.audio);
}

void Game::saveGraphicsOptions() const {
    reone::game::saveGraphicsOptions(_options.game.configurationPath, _options.graphics);
    saveDisplayOptions(_options.game.configurationPath, _options.game.brightness,
                       isTSL() ? std::optional<bool>(_options.game.forceSpeed) : std::nullopt);
}

void Game::unlockPlanetSongs(int songs) {
    if ((_options.game.unlockedPlanetSongs | songs) == _options.game.unlockedPlanetSongs) {
        return;
    }
    _options.game.unlockedPlanetSongs |= songs;
    saveUnlockedPlanetSongs(_options.game.configurationPath, _options.game.unlockedPlanetSongs);
}

// The configuration is written the first time a movie is seen.
void Game::markMovieShown(const std::string &name) {
    if (_options.game.moviesShown.insert(boost::to_lower_copy(name)).second) {
        saveMoviesShown(_options.game.configurationPath, _options.game.moviesShown);
    }
}

// Tutorial windows

static constexpr int kTutorialNextStrRef = 38623;
static constexpr int kTutorialCloseStrRef = 1580;
static constexpr int kK1LastTutorial = 42;
// Tutorial windows are numbered from 0 to 255.
static constexpr int kLastTutorial = 255;
static constexpr int kCombatFeatTutorial = 0;
static constexpr int kGrenadeTutorial = 1;
static constexpr int kSetMineTutorial = 2;
static constexpr int kFriendlyPowerTutorial = 3;
static constexpr int kHostilePowerTutorial = 4;
static constexpr int kClearOneActionTutorial = 32;
static constexpr int kBashTutorial = 33;
static constexpr int kAttackTutorial = 34;
static constexpr int kAttackMashTutorial = 35;
static constexpr int kMenuCastRefusedStrRef = 1434;

// A page of a tutorial window: the string reference of its message, none
// when the cell is blank or the window has no such page.
static std::optional<int> tutorialMessage(const std::vector<std::optional<int>> &messages, int page) {
    return page >= 0 && page < static_cast<int>(messages.size()) ? messages[page] : std::nullopt;
}

// A tutorial window exists when its row has a first page.
bool Game::isTutorialWindowValid(int id) const {
    if (id < 0 || id > kLastTutorial || id >= static_cast<int>(_tutorials.size())) {
        return false;
    }
    return tutorialMessage(_tutorials[id].messages, 0).has_value();
}

bool Game::requestTutorialWindow(int id, uint32_t actor, uint32_t subject, uint32_t param) {
    if (!tutorialWindowsEnabled() || coopHoldsUpstreamPauses(*this) || id < 0 || id > kLastTutorial) {
        return false;
    }
    if (!isTSL() && id > kK1LastTutorial) {
        return false;
    }
    if (_party.isTutorialShown(id) || _dialogUnderWay || !isTutorialWindowValid(id)) {
        return false;
    }
    // One slot: a later request before the next frame replaces this one.
    _tutorialPending = TutorialRequest {id, actor, subject, param};
    return true;
}

bool Game::requestTutorialWindow(int id, std::function<void()> onClosed) {
    if (!requestTutorialWindow(id)) {
        return false;
    }
    _tutorialPending->onClosed = std::move(onClosed);
    return true;
}

void Game::commitTutorialWindow() {
    if (!_tutorialPending) {
        return;
    }
    const auto request = *_tutorialPending;
    _tutorialPending.reset();
    if (!tutorialWindowsEnabled() || coopHoldsUpstreamPauses(*this) || _party.isTutorialShown(request.id)) {
        return;
    }
    _party.setTutorialShown(request.id);
    // A window already open takes the new text; the game stays as it was paused.
    if (!_tutorial) {
        _tutorialPausedGame = !isPausedAtFrameEnd();
        if (_tutorialPausedGame) {
            setPaused(true);
        }
    }
    _tutorial = request;
    _tutorialPage = 0;
    // A window that cannot be shown gives its action back at once.
    if (!showTutorialPage()) {
        finishTutorialWindow(true);
    }
}

bool Game::showTutorialPage() {
    const auto &tutorial = _tutorials[_tutorial->id];
    auto message = tutorialMessage(tutorial.messages, _tutorialPage);
    if (!message) {
        return false;
    }
    const bool hasNext = tutorialMessage(tutorial.messages, _tutorialPage + 1).has_value();

    std::string icon;
    const auto &iconResRef = tutorial.icon;
    if (!iconResRef.empty()) {
        // TSL leaves out controller button glyphs.
        static const std::array<const char *, 14> controllerGlyphs {
            "WHITEBUTTON", "STARTBUTTON", "XBUTTON", "YBUTTON", "Abutton", "Backbutton", "Bbutton",
            "Blbutton", "Whbutton", "Xbutton", "Ybutton", "uibut_Start", "uibut_X", "uibut_Y"};
        const bool glyph = isTSL() && std::any_of(controllerGlyphs.begin(), controllerGlyphs.end(), [&](const char *name) {
                               return boost::iequals(iconResRef, name);
                           });
        if (!glyph) {
            icon = boost::to_lower_copy(iconResRef);
        }
    }

    if (!_tutorialPopup) {
        _tutorialPopup = tryLoadGUI<ConfirmPopup>();
    }
    if (!_tutorialPopup) {
        return false;
    }
    if (_tutorialPopup->isVisible()) {
        // A window open takes the new tutorial in place: its first page, and
        // its icon only when it has one, the old icon staying otherwise.
        if (!icon.empty()) {
            _tutorialPopup->setIcon(icon);
        }
        _tutorialPopup->setMessage(getInterfaceText(*message));
    } else {
        // The popup takes all input, so the steering and mouse-look held when
        // it opens stop now. It opens over the other message box.
        stopMovement();
        _tutorialPopupOnTop = true;
        // The window's pages turn in place; it closes after the last.
        _tutorialPopup->setMessageFont("fnt_d16x16");
        _tutorialPopup->showPages(
            getInterfaceText(*message), icon,
            [this]() { return showNextTutorialPage(); },
            [this]() { finishTutorialWindow(true); });
    }
    _tutorialPopup->setConfirmText(_services.resource.strings.getText(hasNext ? kTutorialNextStrRef : kTutorialCloseStrRef));
    _tutorialUnderStation = false;
    return true;
}

bool Game::showNextTutorialPage() {
    const auto &tutorial = _tutorials[_tutorial->id];
    auto message = tutorialMessage(tutorial.messages, _tutorialPage + 1);
    if (!message) {
        return false;
    }
    ++_tutorialPage;
    const bool hasNext = tutorialMessage(tutorial.messages, _tutorialPage + 1).has_value();
    _tutorialPopup->setMessage(getInterfaceText(*message));
    _tutorialPopup->setConfirmText(_services.resource.strings.getText(hasNext ? kTutorialNextStrRef : kTutorialCloseStrRef));
    return true;
}

void Game::finishTutorialWindow(bool takeAction) {
    const auto tutorial = *_tutorial;
    _tutorial.reset();
    if (_tutorialPausedGame) {
        setPaused(false);
    }
    _tutorialPausedGame = false;
    if (!takeAction) {
        return;
    }
    // The window finishes the action it interrupted.
    if (tutorial.onClosed) {
        tutorial.onClosed();
        return;
    }
    auto actor = getObjectById<Creature>(tutorial.actor);
    if (!actor) {
        return;
    }
    auto subject = getObjectById(tutorial.subject);
    std::shared_ptr<Action> action;
    switch (tutorial.id) {
    case kCombatFeatTutorial:
        if (subject) {
            sendAttack(*actor, subject, static_cast<FeatType>(tutorial.param));
        }
        break;
    case kGrenadeTutorial: {
        // The grenade may be the party's, carried by the player for whoever leads.
        auto item = getObjectById<Item>(tutorial.param);
        const auto spell = item ? item->activateSpell() : std::nullopt;
        if (subject && spell) {
            useMenuItem(*actor, item, item->spellProperty(*spell), subject, menuItemLocation(*actor, *subject));
        }
        break;
    }
    case kSetMineTutorial:
        // The kit is set where the setter stands, not on the door or placeable it was chosen for.
        if (auto item = std::dynamic_pointer_cast<Item>(subject)) {
            action = newAction<UseSkillAction>(SkillType::Demolitions, actor, 0, item);
        }
        break;
    case kFriendlyPowerTutorial:
    case kHostilePowerTutorial:
        if (auto spell = _services.game.spells.get(static_cast<SpellType>(tutorial.param)); spell && subject) {
            sendMenuCast(*actor, spell, subject);
        }
        break;
    case kClearOneActionTutorial:
        clearOneCombatAction(*actor);
        break;
    // The bash and the attack come back through their menu entries, whose
    // windows have now been shown.
    case kBashTutorial:
        if (prepareMenuBash(*actor, subject)) {
            sendAttack(*actor, subject);
        }
        break;
    case kAttackTutorial:
        if (prepareMenuAttack(*actor, subject)) {
            sendAttack(*actor, subject);
        }
        break;
    default:
        break;
    }
    // A creature that cannot be commanded sets no mine. Using the kit clears
    // the setter's actions out of combat, and so does setting the mine
    // whenever the area takes another, unless the setter is busy.
    if (action && actor->isCommandable()) {
        if (!actor->isInCombat() || _module->area()->playerCanSetMines()) {
            actor->clearOrdersUnlessBusy();
        }
        action->setUserAction(true);
        actor->addAction(std::move(action));
    }
}

void Game::beginMenuAttack(Creature &attacker) {
    attacker.setPartyCombatMode(true);
    if (isTSL() && _party.isMember(attacker)) {
        for (const auto &member : _party.members()) {
            if (member.creature && member.creature.get() != &attacker) {
                member.creature->setPartyCombatMode(true);
            }
        }
    }
    _attackMashTime = kAttackMashWindow;
}

// TSL takes up forms and casts the powers its feats grant straight away,
// whatever the caster's class.
static bool isImmediateMenuCast(bool tsl, SpellType spell) {
    static const std::array<SpellType, 5> kFeatPowers {
        SpellType::DroidTrick, SpellType::DroidConfusion, SpellType::WookieeRageI, SpellType::WookieeRageII,
        SpellType::WookieeRageIII};
    const bool form = spell >= SpellType::FormSaberIShiiCho && spell <= SpellType::FormForceIVMastery;
    return tsl && (form || std::find(kFeatPowers.begin(), kFeatPowers.end(), spell) != kFeatPowers.end());
}

bool Game::canMenuCast(const Creature &caster, const Spell &spell) const {
    if (isImmediateMenuCast(isTSL(), spell.type)) {
        return true;
    }
    // The Jedi classes, and in TSL the prestige classes.
    auto isJedi = [this](ClassType clazz) {
        return (clazz >= ClassType::JediGuardian && clazz <= ClassType::JediSentinel) ||
               (isTSL() && clazz >= ClassType::JediWeaponMaster && clazz <= ClassType::SithAssassin);
    };
    const auto &attributes = caster.attributes();
    return isJedi(attributes.getClassByPosition(1)) || isJedi(attributes.getClassByPosition(2));
}

void Game::refuseMenuCast(Creature &caster) {
    if (caster.racialType() == RacialType::Droid) {
        useMenuItem(caster, nullptr, std::nullopt, nullptr, glm::vec3(0.0f));
    }
}

void Game::useMenuItem(Creature &user, const std::shared_ptr<Item> &item, std::optional<size_t> property,
                       const std::shared_ptr<Object> &target, const glm::vec3 &location) {
    // Out of combat the order clears the user's actions unless the user is busy.
    if (!user.isInCombat()) {
        user.clearOrdersUnlessBusy();
    }
    const auto *entry = item && property && *property < item->properties().size() ? &item->properties()[*property] : nullptr;
    const auto spell = entry && entry->propertyName == static_cast<uint16_t>(ItemProperty::ActivateItem)
                           ? _services.game.spells.get(static_cast<SpellType>(entry->subtype))
                           : nullptr;
    if (!spell) {
        addFeedbackMessage(kMenuCastRefusedStrRef);
        return;
    }
    // A creature that cannot be commanded uses no item.
    if (!user.isCommandable()) {
        return;
    }
    auto action = newAction<CastSpellAtObjectAction>(spell, target, std::optional(item), false,
                                                     ProjectilePathType::Default, false, property);
    action->setCommandLocation(location);
    action->setUserAction(true);
    if (!useItem(user, *item, *property, action)) {
        addFeedbackMessage(kMenuCastRefusedStrRef);
    }
}

bool Game::useItem(Creature &user, const Item &item, size_t property, const std::shared_ptr<Action> &use) {
    if (!canUseItem(user, item, false) || property >= item.properties().size()) {
        return false;
    }
    const auto &entry = item.properties()[property];
    const bool usable = entry.propertyName == static_cast<uint16_t>(ItemProperty::ActivateItem) &&
                        item.isPropertyActive(entry) && entry.usable;
    if (usable) {
        _combat.scheduleCast(user, use);
    }
    // Using anything but forearm bands breaks the condition that allows only a shield.
    if (!breakForfeitCondition(user, Party::kForfeitNoItems) && item.itemType() != Item::kForearmBandsItemType) {
        breakForfeitCondition(user, Party::kForfeitNoItemButShield);
    }
    return usable;
}

void Game::sendMenuCast(Creature &caster, const std::shared_ptr<Spell> &spell, const std::shared_ptr<Object> &target) {
    if (!caster.isCommandable()) {
        return;
    }
    // Out of combat the order clears the caster's actions unless the caster is busy.
    if (!caster.isInCombat()) {
        caster.clearOrdersUnlessBusy();
    }
    auto action = newAction<CastSpellAtObjectAction>(spell, target, std::nullopt);
    action->setUserAction(true);
    _combat.scheduleCast(caster, action);
    breakForfeitCondition(caster, Party::kForfeitNoForcePowers);
}

// The user-defined event a broken forfeit condition signals to the area.
static constexpr int kForfeitViolationEvent = 4001;

bool Game::breakForfeitCondition(const Creature &member, int condition) {
    if (!_party.isMember(member) || (_party.forfeitConditions() & condition) == 0) {
        return false;
    }
    _party.setLastForfeitViolation(condition);
    if (auto area = member.spatialArea()) {
        queueScriptEvent(area->get(), area->get(), *newEvent(static_cast<int>(SavedSignalEventType::UserDefined), std::vector<int32_t> {kForfeitViolationEvent}, std::vector<float> {}, std::vector<std::string> {}, std::vector<std::shared_ptr<Object>> {}));
    }
    return true;
}

// The only tag the Dxun battle circle allows in a hand.
static constexpr char kDxunSwordTag[] = "pl_sword";

void Game::breakEquipForfeit(const Creature &member, int slot, const Item &item) {
    if (!_party.isMember(member)) {
        return;
    }
    const int conditions = _party.forfeitConditions();
    std::optional<int> condition;
    if (slot == InventorySlots::body) {
        if (conditions & Forfeit::noArmor) {
            condition = Forfeit::noArmor;
        }
    } else if (slot == InventorySlots::rightWeapon || slot == InventorySlots::leftWeapon) {
        // The first condition the item breaks is the one recorded.
        if (conditions & Forfeit::noWeapons) {
            condition = Forfeit::noWeapons;
        } else if ((conditions & Forfeit::dxunSwordOnly) && !boost::iequals(item.tag(), kDxunSwordTag)) {
            condition = Forfeit::dxunSwordOnly;
        } else if ((conditions & Forfeit::noRanged) && item.isRanged()) {
            condition = Forfeit::noRanged;
        } else if ((conditions & Forfeit::noLightsaber) && item.isLightsaber()) {
            condition = Forfeit::noLightsaber;
        }
    }
    if (condition) {
        breakForfeitCondition(member, *condition);
    }
}

void Game::finishEquip(Creature &wearer, int slot, const std::shared_ptr<Item> &item, bool instant) {
    // A weapon in a hand readies its wearer for combat outside a conversation.
    if (!instant && !_dialogUnderWay && (slot == InventorySlots::rightWeapon || slot == InventorySlots::leftWeapon)) {
        wearer.setCombatState(true, CombatActivation::Indirect);
    }
    signalItemEquipped(wearer, slot, item);
    breakEquipForfeit(wearer, slot, *item);
    if (slot == InventorySlots::body) {
        wearer.updateArmourAppearance(item);
    }
}

static constexpr int kItemEquippedEvent = 38;

void Game::signalItemEquipped(Creature &wearer, int slot, const std::shared_ptr<Item> &item) {
    // Character generation equips its creatures with no module to tell.
    if (!_module || slot == InventorySlots::rightWeapon2 || slot == InventorySlots::leftWeapon2) {
        return;
    }
    queueScriptEvent(*_module, wearer, *newEvent(kItemEquippedEvent, std::vector<int32_t> {}, std::vector<float> {}, std::vector<std::string> {}, std::vector<std::shared_ptr<Object>> {item}));
}

void Game::recordEquippedOnLoad(int slot, const std::shared_ptr<Item> &item, bool acquired) {
    assert(_stagedRuntimeObjectGraph && "equipment is read inside a runtime object graph");
    _stagedRuntimeObjectGraph->equippedOnLoad.push_back({slot, item, acquired});
}

void Game::recordCarriedOnLoad(const std::shared_ptr<Item> &item) {
    assert(_stagedRuntimeObjectGraph && "items are read inside a runtime object graph");
    _stagedRuntimeObjectGraph->equippedOnLoad.push_back({kCarriedOnLoad, item, true});
}

void Game::signalReadOnLoad(Creature &wearer, const EquippedOnLoad &read) {
    if (read.acquired) {
        read.item->announceKept();
    }
    if (read.slot != kCarriedOnLoad) {
        signalItemEquipped(wearer, read.slot, read.item);
    }
}

std::shared_ptr<Creature> Game::equippedOnLoadWearer(const EquippedOnLoad &equipped) const {
    return std::dynamic_pointer_cast<Creature>(getObjectById(equipped.item->owner()));
}

void Game::releaseEquippedOnLoad(const std::vector<EquippedOnLoad> &equipped) {
    if (_transitionInProgress) {
        _equippedOnLoad.insert(_equippedOnLoad.end(), equipped.begin(), equipped.end());
        return;
    }
    for (const auto &read : equipped) {
        auto wearer = equippedOnLoadWearer(read);
        assert(wearer && "equipment read on load is worn by a live creature");
        signalReadOnLoad(*wearer, read);
    }
}

// An item destroyed during the load tells the module nothing.
void Game::signalEquippedOnLoad(const Creature &wearer) {
    for (auto it = _equippedOnLoad.begin(); it != _equippedOnLoad.end();) {
        auto creature = equippedOnLoadWearer(*it);
        if (creature.get() != &wearer) {
            ++it;
            continue;
        }
        if (isRuntimeObjectLive(*it->item)) {
            signalReadOnLoad(*creature, *it);
        }
        it = _equippedOnLoad.erase(it);
    }
}

// The party arrives in every module as if read anew: each member other than
// the creature under control, then each puppet, tells the module of every item
// it wears, in slot order; the creature under control has told it as it took
// the party's items. What any of them was read wearing during the load is not
// told twice.
void Game::signalPartyEquipment() {
    std::vector<std::shared_ptr<Creature>> arriving;
    auto player = _party.player();
    if (player) {
        arriving.push_back(player);
    }
    for (const auto &member : _party.members()) {
        if (member.creature && member.creature != player) {
            arriving.push_back(member.creature);
        }
    }
    for (int puppet : _party.persistedState().puppetIds) {
        if (auto creature = _party.getAvailablePuppet(puppet, true)) {
            arriving.push_back(creature);
        }
    }
    for (const auto &creature : arriving) {
        // What a member other than the creature under control was read
        // acquiring is told first; the creature under control has told it as
        // it took the party's items.
        if (creature != player) {
            for (const auto &read : _equippedOnLoad) {
                if (read.acquired && equippedOnLoadWearer(read) == creature && isRuntimeObjectLive(*read.item)) {
                    read.item->announceKept();
                }
            }
        }
        _equippedOnLoad.erase(
            std::remove_if(
                _equippedOnLoad.begin(),
                _equippedOnLoad.end(),
                [&](const EquippedOnLoad &kept) { return equippedOnLoadWearer(kept) == creature; }),
            _equippedOnLoad.end());
        if (creature == player) {
            continue;
        }
        for (const auto &[slot, item] : creature->equipment()) {
            signalItemEquipped(*creature, slot, item);
        }
    }
}

// Creatures made by scripts during the load tell the module last. A wearer or
// item destroyed during the load tells it nothing.
void Game::signalKeptEquippedOnLoad() {
    auto kept = std::move(_equippedOnLoad);
    _equippedOnLoad.clear();
    for (const auto &equipped : kept) {
        auto wearer = equippedOnLoadWearer(equipped);
        if (wearer && isRuntimeObjectLive(*equipped.item)) {
            signalReadOnLoad(*wearer, equipped);
        }
    }
}

std::optional<int> Game::forcePowerTutorial(const Spell &spell) const {
    if (isImmediateMenuCast(isTSL(), spell.type)) {
        return std::nullopt;
    }
    return spell.hostileSlot ? kHostilePowerTutorial : kFriendlyPowerTutorial;
}

void Game::clearOneAction() {
    auto leader = _party.getLeader();
    if (!leader || !_partyCombatMode) {
        return;
    }
    if (requestTutorialWindow(kClearOneActionTutorial, leader->id())) {
        return;
    }
    clearOneCombatAction(*leader);
}

// The last pending round entry goes; without one, a forced clear takes the
// leader's actions, the one its round has taken up included.
void Game::clearOneCombatAction(Creature &leader) {
    if (_combat.removeLastScheduled(leader)) {
        return;
    }
    leader.clearAllActions(true);
}

void Game::cancelCombat() {
    auto leader = _party.getLeader();
    if (!leader || !_partyCombatMode) {
        return;
    }
    leader->setPartyCombatMode(false);
    _combat.clearAllOrders(*leader);
}

void Game::markNoClickEvent(uint32_t milliseconds) {
    _noClickDay = worldTimeDay();
    _noClickTime = worldTimeOfDay();
    _noClickMilliseconds = milliseconds;
}

// A whole day on, or the marked time past, a click works again; so does one
// made from a world time earlier than the mark.
bool Game::canClick() const {
    const uint64_t mark = toWorldMilliseconds(_noClickDay, _noClickTime);
    if (_worldTimeMilliseconds < mark) {
        return true;
    }
    const uint64_t since = worldTimeSince(mark);
    return since >= millisecondsPerWorldDay() || since >= _noClickMilliseconds;
}

void Game::clearPlayerHostileActions() {
    auto player = _party.getLeader();
    if (!player) {
        return;
    }
    const ObjectList creatures = _module->area()->getObjectsByType(ObjectType::Creature);
    for (const auto &object : creatures) {
        auto &creature = static_cast<Creature &>(*object);
        if (_party.isMember(creature) || !isEnemyReputation(creature.getReputationToward(*player))) {
            continue;
        }
        creature.clearAllActions(true);
        _combat.clearAllOrders(creature);
    }
}

bool Game::prepareMenuBash(Creature &basher, const std::shared_ptr<Object> &target) {
    if (!target) {
        return false;
    }
    const bool door = target->type() == ObjectType::Door;
    if (requestTutorialWindow(kBashTutorial, basher.id(), target->id(), door ? 1 : 0)) {
        return false;
    }
    // A door is bashed after everything else the basher was doing is dropped,
    // as the player's controls clear it.
    if (door) {
        _combat.clearAllOrders(basher);
        delayNextEnemyAutoPause();
    }
    return true;
}

bool Game::prepareMenuAttack(Creature &attacker, const std::shared_ptr<Object> &target) {
    if (!target) {
        return false;
    }
    // A repeated attack soon after the last one asks not to mash, and is dropped.
    if (attackMashActive() && requestTutorialWindow(kAttackMashTutorial, attacker.id(), target->id())) {
        return false;
    }
    if (requestTutorialWindow(kAttackTutorial, attacker.id(), target->id())) {
        return false;
    }
    beginMenuAttack(attacker);
    return true;
}

static constexpr char kNihilusTag[] = "darthnihilus";
static constexpr int kNihilusUnassailableBoolean = 52;

void Game::sendAttack(Creature &attacker, const std::shared_ptr<Object> &target, FeatType feat) {
    if (!target) {
        return;
    }
    // TSL ignores attacks on Nihilus while his local boolean 52 is set.
    if (isTSL()) {
        auto nihilus = _module->area()->getObjectByTag(kNihilusTag);
        if (nihilus && nihilus == target && nihilus->getLocalBoolean(kNihilusUnassailableBoolean)) {
            return;
        }
    }
    if (auto action = _combat.scheduleAttack(attacker, target, feat)) {
        action->setUserAction(true);
    }
    // TSL party members with no attack target of their own join an attack on a
    // creature, at once and in front of anything else. Each of them remembers
    // it as the player's order, whether or not it can join.
    auto targetCreature = std::dynamic_pointer_cast<Creature>(target);
    if (isTSL() && targetCreature && _party.isMember(attacker) && !_party.isSoloMode() && _party.getSize() >= 2) {
        for (const auto &member : _party.members()) {
            auto creature = member.creature;
            if (!creature || creature.get() == &attacker || creature->getAttemptedAttackTarget() != script::kObjectInvalid) {
                continue;
            }
            creature->setOrderedAttackTarget(target->id());
            // A member who is down does not join.
            if (creature->isDead() || creature->isTemporarilyDead()) {
                continue;
            }
            // A confused member joins whether or not it can be commanded, and
            // whatever it thinks of the target.
            const auto state = static_cast<CreatureState>(creature->effectState());
            const bool stateExempt = state == CreatureState::Confusion || state == CreatureState::DroidConfused;
            if (!creature->isCommandable() && !stateExempt) {
                continue;
            }
            if (_services.game.reputes.getIsFriend(*targetCreature, *creature) && !stateExempt) {
                continue;
            }
            creature->clearAllActions(true);
            creature->addActionOnTop(newAction<AttackObjectAction>(target));
        }
    }
    // An order on a target other than the one the attacker is attempting is
    // remembered as the player's order.
    if (attacker.getAttemptedAttackTarget() != target->id()) {
        attacker.setOrderedAttackTarget(target->id());
    }
}

// END Tutorial windows

static constexpr float kSightingHold = 10.0f;
static constexpr int kTargetCyclingTutorial = 8;
static constexpr int kHostileCreatureTutorial = 21;
static constexpr float kNearestHostileRange = 30.0f;
static constexpr float kNearestOtherRangeTSL = 10.0f;
static constexpr float kNearestOtherRange = 30.0f;
static constexpr float kNearestConeApexOffset = 4.0f;
static constexpr float kNearestConeCosine = 0.866f;
static constexpr float kDegreesPerRadian = 57.2958f;
static constexpr float kTargetUnseenGrace = 1.0f;
static constexpr float kDeadTargetHold = 1.5f;
static constexpr float kTargetMoveSpeedTime = 0.5f;
static constexpr int kHostileStanding = 11;

// A creature that is dead, or (TSL) a party member at zero vitality, or
// (KotOR) temporarily dead, cannot hold the target.
bool Game::isDownForSelection(const Creature &creature) const {
    if (creature.isDead()) {
        return true;
    }
    if (isTSL()) {
        return _party.isMember(creature) && creature.currentHitPoints() <= 0;
    }
    return creature.isTemporarilyDead();
}

// Whether the leader sees an object is asked once per pass.
bool Game::isNearestObjectSeen(NearestObject &entry, const Creature &leader, const Area &area) {
    if (!entry.seen) {
        auto object = entry.object.resolve();
        entry.seen = object && area.isObjectSeen(leader, *object);
    }
    return *entry.seen;
}

// Rebuilds the objects that can hold the leader's target, sorted by bearing
// from the leader's facing, and returns the ones in the forward cone sorted by
// distance. Hostile objects count out to 30 m; others to 10 m in TSL, 30 m in KotOR.
std::vector<size_t> Game::collectNearestObjects(const Creature &leader, const Area &area) {
    struct Candidate {
        NearestObject entry;
        float bearing;
        float distance2;
    };
    const float otherRange = isTSL() ? kNearestOtherRangeTSL : kNearestOtherRange;
    const glm::vec3 facing {-std::sin(leader.getFacing()), std::cos(leader.getFacing()), 0.0f};
    const float facingYaw = std::atan2(-facing.x, facing.y) * kDegreesPerRadian;
    auto &reputes = _services.game.reputes;
    std::vector<Candidate> candidates;
    for (const auto &object : area.objects()) {
        // Only what exists for the player can be listed.
        if (object.get() == &leader || !object->isPresent()) {
            continue;
        }
        bool rangeHostile = false;
        bool hostile = false;
        if (auto *creature = dyn_cast<Creature>(object.get())) {
            if (isDownForSelection(*creature)) {
                // A lootable corpse is what the player targets to search it.
                if (!creature->isSelectable()) {
                    continue;
                }
            } else {
                // Listed once seen, or when spotted now while heard.
                const auto &perception = leader.perception();
                if (!perception.sees(creature->id()) &&
                    !(perception.hears(creature->id()) &&
                      leader.detectsBySight(*creature, false)))
                    continue;
                rangeHostile = hostile = _module->isHostileToPartyLeader(*creature);
            }
        } else if (auto *trigger = dyn_cast<Trigger>(object.get())) {
            // Hostile mines are listed once the leader has found them, and at the shorter range.
            if (!trigger->isTrap() ||
                (!trigger->trapDetection().isDetectedBy(leader.id()) && trigger->isTrapHostileTo(leader)))
                continue;
            hostile = trigger->isTrapHostileTo(leader);
        } else if (auto *placeable = dyn_cast<Placeable>(object.get())) {
            if (!placeable->isUsable()) {
                continue;
            }
            hostile = placeable->isHostileAppearance();
            rangeHostile = hostile && reputes.getReputation(placeable->faction(), leader.faction()) < kHostileStanding;
        } else if (auto *door = dyn_cast<Door>(object.get())) {
            if (door->state() != DoorState::Closed || door->isStatic()) {
                continue;
            }
        } else {
            continue;
        }
        const glm::vec3 offset {object->position() - leader.position()};
        const float distance2 = glm::dot(offset, offset);
        const float range = rangeHostile ? kNearestHostileRange : otherRange;
        if (distance2 >= range * range) {
            continue;
        }
        float bearing = std::atan2(-offset.x, offset.y) * kDegreesPerRadian - facingYaw;
        while (bearing < 0.0f) {
            bearing += 360.0f;
        }
        while (bearing > 359.0f) {
            bearing -= 360.0f;
        }
        const glm::vec3 fromApex {object->position() - (leader.position() - kNearestConeApexOffset * facing)};
        const bool inCone = glm::dot(facing, offset) >= 0.0f &&
                            glm::dot(facing, glm::normalize(fromApex)) > kNearestConeCosine;
        Candidate candidate {NearestObject {RuntimeObjectRef<Object>(object), inCone, hostile, std::nullopt}, bearing, distance2};
        candidates.push_back(std::move(candidate));
    }
    std::stable_sort(candidates.begin(), candidates.end(), [](const auto &left, const auto &right) {
        return left.bearing < right.bearing;
    });
    _nearestObjects.clear();
    std::vector<size_t> cone;
    for (size_t i = 0; i < candidates.size(); ++i) {
        _nearestObjects.push_back(candidates[i].entry);
        if (candidates[i].entry.inCone) {
            cone.push_back(i);
        }
    }
    std::stable_sort(cone.begin(), cone.end(), [&candidates](size_t left, size_t right) {
        return candidates[left].distance2 < candidates[right].distance2;
    });
    return cone;
}

// Driving out of combat mode lets go of the target after half a second of
// world time.
void Game::releaseTargetOnMove(float frameTime) {
    // While the leader is down for the moment, the count stands as it is.
    auto leader = _party.getLeader();
    if (leader && leader->isTemporarilyDead()) {
        return;
    }
    // A deferred autopause holds the target too. World time stands still while
    // paused and in a time stop.
    if (!_partyCombatMode && _deferredAutoPauseDelay <= 0.0f && _lastTarget.resolve() &&
        _module->player().driveSpeed() >= Player::kMovingDriveSpeed) {
        _targetMoveTime += _paused || _timeStopped ? 0.0f : frameTime * _gameSpeed * _deathTimeScale;
        if (_targetMoveTime >= kTargetMoveSpeedTime) {
            _targetMoveTime = 0.0f;
            _lastTarget.reset();
        }
    } else {
        _targetMoveTime = 0.0f;
    }
}

// In combat mode a dead target stays for a moment before another is picked.
bool Game::holdsDeadTarget(const std::shared_ptr<Object> &target, float frameTime) {
    auto targetCreature = std::dynamic_pointer_cast<Creature>(target);
    const bool down = targetCreature && isDownForSelection(*targetCreature);
    if (_deadTargetHold <= 0.0f) {
        if (down) {
            _deadTargetHold = kDeadTargetHold;
            return true;
        }
        return false;
    }
    _deadTargetHold -= frameTime;
    if (_deadTargetHold <= 0.0f) {
        return false;
    }
    if (!down) {
        _deadTargetHold = 0.0f;
        return false;
    }
    return true;
}

// The first enemy or mine to come into view takes the target, unless play is
// paused. A sighting holds while anything of its kind stays in view and for
// ten seconds after the last one leaves, so only a fresh one counts.
void Game::takeSightedTarget(TargetPass &pass, bool hostileCreature, bool hostileTrigger,
                             const Creature &leader, const Area &area, float frameTime) {
    bool enemyInView = false;
    bool mineInView = false;
    if (hostileCreature || hostileTrigger) {
        bool enemyDone = !hostileCreature;
        bool mineDone = !hostileTrigger;
        for (auto &entry : _nearestObjects) {
            auto object = entry.object.resolve();
            if (!object || !entry.hostile || !isNearestObjectSeen(entry, leader, area)) {
                continue;
            }
            auto *trigger = dyn_cast<Trigger>(object.get());
            const bool mine = trigger && trigger->isTrap();
            if (mine) {
                mineInView = true;
            } else {
                enemyInView = true;
            }
            if (!_paused) {
                bool &done = mine ? mineDone : enemyDone;
                done = true;
                if (!(mine ? _mineSighted : _enemySighted)) {
                    if (!mine) {
                        requestTutorialWindow(kHostileCreatureTutorial);
                    }
                    if (!_partyCombatMode) {
                        requestAutoPause(mine ? AutoPauseReason::MineSighted : AutoPauseReason::EnemySighted);
                    }
                    pass.target = object;
                    pass.keep = true;
                    pass.sighted = true;
                    _passTargetGone = false;
                    break;
                }
            }
            if (enemyDone && mineDone) {
                break;
            }
        }
    }
    auto updateSighting = [frameTime](bool inView, bool &sighted, float &hold) {
        if (sighted && !inView) {
            if (hold < 0.0f) {
                sighted = false;
            } else {
                hold -= frameTime;
            }
        } else {
            sighted = inView;
            hold = kSightingHold;
        }
    };
    updateSighting(enemyInView, _enemySighted, _enemySightingHold);
    updateSighting(mineInView, _mineSighted, _mineSightingHold);
}

// A kept target must stay in view, or return to it within a second.
bool Game::isTargetLost(TargetPass &pass, const Creature &leader, const Area &area, float frameTime) {
    auto listed = std::find_if(_nearestObjects.begin(), _nearestObjects.end(), [&pass](const auto &entry) {
        return entry.object.resolve() == pass.target;
    });
    const bool seen = listed != _nearestObjects.end()
                          ? isNearestObjectSeen(*listed, leader, area)
                          : area.isObjectSeen(leader, *pass.target);
    if (seen) {
        _targetUnseenTime = 0.0f;
        return false;
    }
    _targetUnseenTime += frameTime;
    if (_targetUnseenTime >= kTargetUnseenGrace) {
        _targetUnseenTime = 0.0f;
        return true;
    }
    pass.unseenGrace = true;
    return false;
}

// In combat mode with a hostile creature about: the nearest visible hostile
// ahead, then any visible hostile, then the nearest other object ahead.
// Otherwise the nearest visible object ahead.
std::shared_ptr<Object> Game::pickTarget(const std::vector<size_t> &cone, bool hostileCreature,
                                         const Creature &leader, const Area &area) {
    if (!_partyCombatMode || !hostileCreature) {
        for (size_t index : cone) {
            auto &entry = _nearestObjects[index];
            auto object = entry.object.resolve();
            if (object && isNearestObjectSeen(entry, leader, area)) {
                return object;
            }
        }
        return nullptr;
    }
    std::shared_ptr<Object> ahead;
    for (size_t index : cone) {
        auto &entry = _nearestObjects[index];
        auto object = entry.object.resolve();
        if (!object) {
            continue;
        }
        if (!entry.hostile) {
            if (!ahead) {
                ahead = object;
            }
        } else if (isNearestObjectSeen(entry, leader, area)) {
            return object;
        }
    }
    for (auto &entry : _nearestObjects) {
        auto object = entry.object.resolve();
        if (object && entry.hostile && isNearestObjectSeen(entry, leader, area)) {
            return object;
        }
    }
    return ahead;
}

// Holds the target among the objects around the leader, or picks another.
void Game::selectPassTarget(TargetPass &pass, const Creature &leader, const Area &area, float frameTime) {
    const auto cone = collectNearestObjects(leader, area);
    if (_nearestObjects.empty()) {
        return;
    }
    // Whether a hostile creature or mine is around, and whether the target is listed.
    bool hostileCreature = false;
    bool hostileTrigger = false;
    for (const auto &entry : _nearestObjects) {
        auto object = entry.object.resolve();
        if (!hostileCreature && object && entry.hostile) {
            if (isa<Creature>(object.get())) {
                hostileCreature = true;
            } else if (isa<Trigger>(object.get())) {
                hostileTrigger = true;
            }
        }
        if (object && object == pass.target && !_passTargetGone) {
            pass.keep = true;
        }
    }
    if (hostileCreature && _partyCombatMode && !pass.keep) {
        pass.keep = holdsDeadTarget(pass.target, frameTime);
    } else {
        _deadTargetHold = 0.0f;
    }
    takeSightedTarget(pass, hostileCreature, hostileTrigger, leader, area, frameTime);
    const bool repick = !pass.keep || !pass.target || isTargetLost(pass, leader, area, frameTime);
    if (!repick) {
        return;
    }
    pass.keep = false;
    if (auto picked = pickTarget(cone, hostileCreature, leader, area)) {
        pass.target = std::move(picked);
        pass.keep = true;
        pass.repicked = true;
        _passTargetGone = false;
    }
}

// The target held is the leader's and the HUD's, and a new one is looked at;
// a sighting also swings the camera to it.
void Game::presentPassTarget(const TargetPass &pass) {
    _lastTarget = pass.keep ? RuntimeObjectRef<Object>(pass.target) : RuntimeObjectRef<Object>();
    _party.setLeaderLastTarget(_lastTarget);
    _passTarget = _lastTarget;
    auto targetCreature = pass.keep ? std::dynamic_pointer_cast<Creature>(pass.target) : nullptr;
    _passTargetUp = targetCreature && !isDownForSelection(*targetCreature);
    // The HUD shows the target unless the console pinned a selection.
    auto &area = *_module->area();
    if (!area.isSelectionForced()) {
        area.selectObject(pass.keep ? pass.target : nullptr);
    }
    if (pass.keep && pass.target) {
        const bool look = pass.repicked || (!pass.unseenGrace && (pass.sighted || _lastTargetLook));
        showTarget(pass.target, look, !pass.repicked && !pass.unseenGrace && pass.sighted);
    } else {
        showTarget(nullptr, false, false);
    }
    _lastTargetLook = false;
}

// Keeps the leader's target on a valid nearby object, every in-game frame and
// also while paused. A first enemy or mine sighting takes the target and may
// pause play. A target that stays listed and in view, or out of view for less
// than a second, is kept; otherwise one is picked from what lies ahead.
void Game::updatePassiveSelection(float frameTime) {
    releaseTargetOnMove(frameTime);
    TargetPass pass;
    pass.target = _lastTarget.resolve();
    if (!pass.target || pass.target != _passTarget.resolve()) {
        _passTargetGone = false;
    } else if (_passTargetUp) {
        auto creature = std::dynamic_pointer_cast<Creature>(pass.target);
        if (creature && isDownForSelection(*creature)) {
            _passTargetGone = true;
        }
    }
    if (auto leader = _party.getLeader()) {
        selectPassTarget(pass, *leader, *_module->area(), frameTime);
    }
    presentPassTarget(pass);
}

std::shared_ptr<Object> Game::selectNearestObject(int direction) {
    requestTutorialWindow(kTargetCyclingTutorial);
    auto leader = _party.getLeader();
    if (!leader || _nearestObjects.empty()) {
        return nullptr;
    }
    // Targets are cycled only in play.
    const auto area = _module->area();
    auto hostileCreature = [](const NearestObject &entry, const Object &object) {
        return entry.hostile && isa<Creature>(&object);
    };
    // In combat mode only hostile creatures qualify, if any visible one remains.
    // Entries that are gone or out of view are dropped on the way.
    bool hostilesOnly = _partyCombatMode;
    if (hostilesOnly) {
        bool found = false;
        for (size_t i = _nearestObjects.size(); i-- > 0;) {
            auto object = _nearestObjects[i].object.resolve();
            if (!object || !isNearestObjectSeen(_nearestObjects[i], *leader, *area)) {
                _nearestObjects.erase(_nearestObjects.begin() + i);
                continue;
            }
            if (hostileCreature(_nearestObjects[i], *object)) {
                found = true;
                break;
            }
        }
        hostilesOnly = found;
    }
    if (_nearestObjects.empty()) {
        _lastTarget.reset();
        if (!area->isSelectionForced()) {
            area->selectObject(nullptr);
        }
        showTarget(nullptr, true, false);
        return nullptr;
    }

    const auto target = _lastTarget.resolve();
    int count = static_cast<int>(_nearestObjects.size());
    int current = -1;
    for (int i = 0; target && i < count; ++i) {
        if (_nearestObjects[i].object.resolve() == target) {
            current = i;
            break;
        }
    }
    int index;
    if (current >= 0) {
        index = direction == 0 ? (current < count - 1 ? current + 1 : 0) : (current == 0 ? count - 1 : current - 1);
    } else {
        index = direction == 0 ? 0 : count - 1;
    }
    std::shared_ptr<Object> found;
    for (int steps = count; steps > 0 && count > 0; --steps) {
        auto &entry = _nearestObjects[index];
        auto object = entry.object.resolve();
        bool removed = false;
        if (!object) {
            removed = true;
        } else if (!hostilesOnly || hostileCreature(entry, *object)) {
            if (isNearestObjectSeen(entry, *leader, *area)) {
                found = object;
                break;
            }
            removed = true;
        }
        if (removed) {
            _nearestObjects.erase(_nearestObjects.begin() + index);
            --count;
            if (count == 0) {
                break;
            }
        } else if (direction == 0) {
            ++index;
        }
        if (direction == 0) {
            if (index >= count) {
                index = 0;
            }
        } else {
            index = (index <= 0 || index > count) ? count - 1 : index - 1;
        }
    }
    if (found) {
        _lastTarget = RuntimeObjectRef<Object>(found);
        if (!area->isSelectionForced()) {
            area->selectObject(found);
        }
        showTarget(found, true, true);
    } else if (_nearestObjects.empty()) {
        _lastTarget.reset();
        if (!area->isSelectionForced()) {
            area->selectObject(nullptr);
        }
        showTarget(nullptr, true, false);
    }
    return found;
}

// A pointer on no object picks the nearby object whose reticle point it is
// closest to on screen. Its reach is a tenth of the screen's width and of its
// height, taken together. Objects the leader does not see, and those outside
// the camera's projected depth, are passed over.
std::shared_ptr<Object> Game::nearestObjectToPointer(const Creature &leader, int x, int y) {
    // Without a camera nothing is near the pointer.
    const Camera *activeCamera = getActiveCamera();
    if (!activeCamera) {
        return nullptr;
    }
    const auto area = _module->area();
    const auto camera = activeCamera->cameraSceneNode();
    const glm::mat4 projection(camera->camera()->projection());
    const glm::mat4 view(camera->camera()->view());
    const GraphicsOptions &opts = _options.graphics;
    const float reachX = opts.width / 10.0f;
    const float reachY = opts.height / 10.0f;
    const float reach2 = reachX * reachX + reachY * reachY;

    // A co-op guest keeps no list of its own: the pass that builds it
    // (updatePassiveSelection) is the simulation's and asks the leader's
    // perception, which a guest does not run. Its pointer found nothing near
    // it, so a foe or a container took a click right on its model with
    // nothing in front (playtest v0.2.17). Its list is made here, from what
    // the host shows.
    std::vector<NearestObject> shown;
    const bool client = _coop && _coop->isClient();
    if (client) {
        shown = collectShownObjects(leader, *area);
    }
    std::shared_ptr<Object> found;
    float nearest2 = std::numeric_limits<float>::max();
    for (auto &entry : client ? shown : _nearestObjects) {
        auto object = entry.object.resolve();
        if (!object) {
            continue;
        }
        const glm::vec3 coords(area->getSelectableScreenCoords(object, projection, view));
        if (coords.z < 0.0f || coords.z > 1.0f) {
            continue;
        }
        const glm::vec2 offset(opts.width * coords.x - x, opts.height * (1.0f - coords.y) - y);
        const float distance2 = glm::dot(offset, offset);
        // The sight line is asked last, of the ones in reach and nearer.
        if (distance2 <= reach2 && distance2 < nearest2 && isNearestObjectSeen(entry, leader, *area)) {
            nearest2 = distance2;
            found = std::move(object);
        }
    }
    return found;
}

// A co-op guest's objects for the pointer, as collectNearestObjects lists the
// host's: what is present, selectable and in range. A living creature is
// listed when the host shows it, since the guest's own leader perceives
// nothing; another player's character is left out, and a mine stays because
// the host's party has found it (a mine is no selectable model of its own: the
// guest draws it from the host's trap markers).
std::vector<Game::NearestObject> Game::collectShownObjects(const Creature &leader, const Area &area) const {
    const float otherRange = isTSL() ? kNearestOtherRangeTSL : kNearestOtherRange;
    // The mines the host's party sees, on this screen's own objects
    // (CoopSession::visibleTraps; the trigger of a mine carries no detection
    // of its own on a guest).
    std::set<const Object *> shownMines;
    if (_coop && _coop->isClient()) {
        for (const auto &marker : _coop->visibleTraps()) {
            if (auto mine = _coop->localObjectForHost(marker.id)) {
                shownMines.insert(mine.get());
            }
        }
    }
    std::vector<NearestObject> shown;
    for (const auto &object : area.objects()) {
        if (!object || object.get() == &leader || !object->isPresent()) {
            continue;
        }
        const bool mine = shownMines.count(object.get()) != 0;
        if (!mine && !object->isSelectable()) {
            continue;
        }
        bool hostile = false;
        if (auto *creature = dyn_cast<Creature>(object.get())) {
            if (_coop && _coop->isOtherPlayersCharacter(*creature)) {
                continue;
            }
            if (!isDownForSelection(*creature)) {
                if (!creature->visible()) {
                    continue;
                }
                hostile = _module->isHostileToPartyLeader(*creature);
            }
        } else if (auto *trigger = dyn_cast<Trigger>(object.get())) {
            if (!mine) {
                continue;
            }
            hostile = trigger->isTrapHostileTo(leader);
        } else if (auto *placeable = dyn_cast<Placeable>(object.get())) {
            if (!placeable->isUsable()) {
                continue;
            }
        } else if (auto *door = dyn_cast<Door>(object.get())) {
            if (door->state() != DoorState::Closed || door->isStatic()) {
                continue;
            }
        } else {
            continue;
        }
        const glm::vec3 offset {object->position() - leader.position()};
        const float range = hostile ? kNearestHostileRange : otherRange;
        if (glm::dot(offset, offset) >= range * range) {
            continue;
        }
        shown.push_back(NearestObject {RuntimeObjectRef<Object>(object), false, hostile, std::nullopt});
    }
    return shown;
}

// Target presentation

static constexpr float kTargetLookDistance = 10.0f;
static constexpr float kHostileHiliteTime = 0.25f;
static const glm::vec3 kHostileHiliteColor(0.74f, 0.11f, 0.0f);

// The leader's head turns to a newly presented target; the camera swings to
// it when asked or in combat mode (the combat camera itself never swings);
// and in combat mode a hostile creature flashes red for a quarter second.
void Game::showTarget(const std::shared_ptr<Object> &object, bool look, bool camera) {
    auto leader = _party.getLeader();
    if (!object) {
        if (leader) {
            leader->lookAt(nullptr, kTargetLookDistance);
        }
        return;
    }
    if (!look) {
        return;
    }
    if (leader) {
        leader->lookAt(object, kTargetLookDistance);
    }
    if ((camera || _partyCombatMode) && _cameraType == CameraType::ThirdPerson) {
        _module->area()->getCamera<ThirdPersonCamera>(CameraType::ThirdPerson)->setLookAtTarget(object);
    }
    auto creature = std::dynamic_pointer_cast<Creature>(object);
    if (_partyCombatMode && creature && _module->isHostileToPartyLeader(*creature)) {
        auto model = creature->sceneNode();
        if (model && model->type() == SceneNodeType::Model) {
            static_cast<ModelSceneNode &>(*model).setHiliteColor(kHostileHiliteColor);
        }
        auto hilite = std::find_if(_hostileHilites.begin(), _hostileHilites.end(), [&creature](const auto &entry) {
            return entry.creature.resolve() == creature;
        });
        if (hilite != _hostileHilites.end()) {
            hilite->timer = kHostileHiliteTime;
        } else {
            _hostileHilites.push_back(HostileHilite {RuntimeObjectRef<Creature>(creature), kHostileHiliteTime});
        }
    }
}

// The red flash runs on game time: it holds while play is paused.
void Game::updateHostileHilites(float dt) {
    for (size_t i = _hostileHilites.size(); i-- > 0;) {
        auto &entry = _hostileHilites[i];
        entry.timer -= dt;
        if (entry.timer > 0.0f) {
            continue;
        }
        if (auto creature = entry.creature.resolve()) {
            auto model = creature->sceneNode();
            if (model && model->type() == SceneNodeType::Model) {
                static_cast<ModelSceneNode &>(*model).setHiliteColor(std::nullopt);
            }
        }
        _hostileHilites.erase(_hostileHilites.begin() + i);
    }
}

// END Target presentation

// A minigame outlives the menus and conversations that come up over it, so
// closing one returns to the minigame rather than to the world behind it.
Game::Screen Game::gameplayScreen() const {
    if (_turret.isActive()) {
        return Screen::Turret;
    }
    if (_swoopRace.isActive()) {
        return Screen::SwoopRace;
    }
    return Screen::InGame;
}

void Game::openInGame() {
    _runtimeSessionPlayable = static_cast<bool>(_module);
    changeScreen(gameplayScreen());
}

namespace {

// Runs a minigame's scripts through the game's script runner and forwards
// everything else to the active view (swoop or turret).
class GameMiniGameHost : public IMinigameHost {
public:
    using Record = std::function<void(const MinigameActor &, const std::string &, uint8_t)>;

    GameMiniGameHost(std::function<void(const std::string &, uint32_t)> run, Record record = Record()) :
        _run(std::move(run)), _record(std::move(record)) {
    }

    void setView(IMinigameView *view) { _view = view; }

    void runScript(const std::string &resRef, uint32_t callerId) override {
        _run(resRef, callerId);
    }
    void playMinigameAnimation(const MinigameActor &actor, const std::string &name, bool looping, bool queue, bool overlay) override {
        if (_view) {
            _view->playMinigameAnimation(actor, name, looping, queue, overlay);
        }
        if (_record) {
            using A = net::MiniGameAnimation;
            _record(actor, name, static_cast<uint8_t>((looping ? A::Looping : 0) | (queue ? A::Queue : 0) | (overlay ? A::Overlay : 0)));
        }
    }
    void removeMinigameAnimation(const MinigameActor &actor, const std::string &name) override {
        if (_view) {
            _view->removeMinigameAnimation(actor, name);
        }
        if (_record) {
            _record(actor, name, net::MiniGameAnimation::Remove);
        }
    }
    void playMinigameSound(const std::string &resRef, const glm::vec3 &position) override {
        if (_view) {
            _view->playMinigameSound(resRef, position);
        }
        if (_sound) {
            _sound(resRef);
        }
    }

    void setSoundRecord(std::function<void(const std::string &)> sound) { _sound = std::move(sound); }
    void onMinigameActorDied(const MinigameActor &actor) override {
        if (_view) {
            _view->onMinigameActorDied(actor);
        }
    }
    void onMinigameGunFired(const MinigameActor &actor, size_t bankIndex) override {
        if (_view) {
            _view->onMinigameGunFired(actor, bankIndex);
        }
    }

private:
    std::function<void(const std::string &, uint32_t)> _run;
    Record _record;
    std::function<void(const std::string &)> _sound;
    IMinigameView *_view {nullptr};
};

// World-space box of an obstacle model's "hitbump" node placed at \p position.
bool obstacleHitbump(const graphics::Model &model, const glm::vec3 &position, glm::vec3 &outMin, glm::vec3 &outMax) {
    auto node = model.getNodeByNameRecursive("hitbump");
    if (!node || !node->mesh() || !node->mesh()->mesh) {
        return false;
    }
    const auto &aabb = node->mesh()->mesh->aabb();
    glm::vec3 lo(std::numeric_limits<float>::max());
    glm::vec3 hi(-std::numeric_limits<float>::max());
    glm::mat4 transform = glm::translate(position) * node->absoluteTransform();
    for (int corner = 0; corner < 8; ++corner) {
        glm::vec3 local((corner & 1) ? aabb.max().x : aabb.min().x,
                        (corner & 2) ? aabb.max().y : aabb.min().y,
                        (corner & 4) ? aabb.max().z : aabb.min().z);
        glm::vec3 world(transform * glm::vec4(local, 1.0f));
        lo = glm::min(lo, world);
        hi = glm::max(hi, world);
    }
    outMin = lo;
    outMax = hi;
    return true;
}

} // namespace

bool Game::startMiniGame() {
    if (_miniGame) {
        return false;
    }
    if (!_module || !_module->area()) {
        return false;
    }
    auto area = _module->area();
    if (!area->hasMinigame()) {
        return false;
    }
    const MinigameSpec spec = area->miniGame();
    if (spec.type != MinigameType::SwoopRace && spec.type != MinigameType::Turret) {
        return false;
    }

    // A co-op host passes on what the scripts animate (the gear lights, the engine glow): clients run no script.
    GameMiniGameHost::Record record;
    if (_coop && _coop->isHost()) {
        record = [this](const MinigameActor &actor, const std::string &name, uint8_t flags) {
            if (_miniGame && _coop) {
                _coop->onMiniGameAnimation(static_cast<size_t>(&actor - _miniGame->actors().data()), name, flags);
            }
        };
    }
    auto host = std::make_unique<GameMiniGameHost>([this](const std::string &resRef, uint32_t callerId) {
        if (_scriptRunner) {
            _scriptRunner->run(resRef, callerId);
        }
    }, std::move(record));
    host->setSoundRecord([this](const std::string &resRef) { recordMiniGameSound(resRef); });
    auto *hostView = host.get();
    auto session = std::make_unique<MinigameSession>(*host);
    session->setTSL(isTSL());

    // Tracks and obstacles from the area layout.
    auto layout = _services.resource.layouts.get(area->name());
    auto trackFor = [&](const std::string &resRef) {
        glm::vec3 placement(0.0f);
        if (layout) {
            if (auto track = layout->findTrackByName(resRef)) {
                placement = track->get().position;
            }
        }
        auto model = resRef.empty() ? nullptr : _services.resource.models.get(resRef);
        std::optional<MinigameTrack> track;
        if (model) {
            track = buildMinigameTrack(*model, placement);
        }
        return track ? std::move(*track) : MinigameTrack::fixed(placement);
    };
    MinigameTrack playerTrack = trackFor(spec.player.trackResRef);
    std::vector<MinigameTrack> enemyTracks;
    for (const auto &enemy : spec.enemies) {
        enemyTracks.push_back(trackFor(enemy.trackResRef));
    }
    std::vector<MinigameSession::ObstaclePlacement> obstacles;
    std::vector<glm::vec3> obstaclePositions;
    for (const auto &obstacleSpec : spec.obstacles) {
        MinigameSession::ObstaclePlacement placement;
        placement.name = obstacleSpec.name;
        if (layout) {
            if (auto obstacle = layout->findObstacleByName(obstacleSpec.name)) {
                placement.position = obstacle->get().position;
            }
        }
        if (auto model = _services.resource.models.get(obstacleSpec.name)) {
            placement.hasHitbump = obstacleHitbump(*model, placement.position, placement.hitbumpMin, placement.hitbumpMax);
        }
        obstaclePositions.push_back(placement.position);
        obstacles.push_back(std::move(placement));
    }
    session->load(spec, std::move(playerTrack), std::move(enemyTracks), std::move(obstacles));

    // Every actor is a registered object: scripts see it as OBJECT_SELF and
    // DelayCommand queues on it.
    std::vector<std::shared_ptr<Object>> objects;
    for (size_t i = 0; i < session->actors().size(); ++i) {
        auto object = newObject<MinigameObject>(kSceneMain, *this, _services);
        object->setActorIndex(i);
        object->setTag(session->actors()[i].name);
        session->setObjectId(i, object->id());
        objects.push_back(object);
    }

    auto camera = area->getCamera<FirstPersonCamera>(CameraType::FirstPerson);
    if (camera) {
        camera->stopMovement();
    }
    _savedCameraType = _cameraType;
    _miniGameInput = MinigameInput();
    // A co-op client loads the same module, models and camera as the host, and draws the
    // host's simulation from MiniGameState: nothing here runs a script or moves an actor.
    bool replica = _coop && _coop->isClient();
    _turret.setReplica(replica);

    bool started = false;
    if (spec.type == MinigameType::SwoopRace) {
        started = _swoopRace.start(*session, spec, obstaclePositions, camera);
        hostView->setView(&_swoopRace);
    } else {
        started = _turret.start(*session, spec, camera, area->name());
        hostView->setView(&_turret);
    }
    if (!started) {
        for (auto &object : objects) {
            unregisterRuntimeObject(object);
        }
        error("minigame: the " + std::string(minigameTypeName(spec.type)) + " view failed to start");
        return false;
    }

    _miniGameHost = std::move(host);
    _miniGame = std::move(session);
    _miniGameObjects = std::move(objects);
    _miniGameModule = _module->name();
    _miniGameReplica = replica;

    _cameraType = CameraType::FirstPerson;
    setRelativeMouseMode(spec.type == MinigameType::Turret);
    changeScreen(spec.type == MinigameType::SwoopRace ? Screen::SwoopRace : Screen::Turret);

    // The minigame owns the party now: drop what it had queued, and hide it.
    // Vanilla does not add the party to the scene in a minigame module; the
    // minigame actor represents the player.
    for (auto &member : _party.members()) {
        if (member.creature) {
            member.creature->teardownActions();
        }
    }
    setPartyVisible(false);
    if (!spec.music.empty()) {
        playMusic(spec.music);
    }

    info(LogChannel::Global, "minigame: started %s module=%s actors=%zu enemies=%d obstacles=%d",
         minigameTypeName(spec.type), _miniGameModule, _miniGame->actors().size(),
         _miniGame->enemyCount(), _miniGame->obstacleCount());

    if (_coop) {
        _coop->onMiniGameStarted(spec.type, _miniGameModule);
    }
    if (replica) {
        info("minigame: drawing the host's " + std::string(minigameTypeName(spec.type)) + " (co-op client)");
        return true;
    }

    // The module-load hook initializes the turret encounter. In m12ab it
    // clears the fighter count and each fighter's OnCreate increments it.
    // Waiting for the next world tick to deliver ModuleLoaded erased all
    // six increments and the first kill then ended the encounter.
    if (spec.type == MinigameType::Turret) {
        auto module = _module;
        auto session = _miniGame.get();
        module->dispatchDueSavedEvents();
        if (_module != module || _miniGame.get() != session || isModuleTransitionScheduled()) {
            return false;
        }
    }
    // Creation scripts last: they may already use the view.
    _miniGame->start();
    return true;
}

void Game::endMiniGame() {
    if (!_miniGame) {
        return;
    }
    if (_coop) {
        _coop->onMiniGameEnded(*_miniGame);
    }
    info(LogChannel::Global, "minigame: ended %s module=%s ticks=%llu scripts=%zu",
         minigameTypeName(_miniGame->type()), _miniGameModule,
         static_cast<unsigned long long>(_miniGame->tickCount()), _miniGame->scriptsRun());
    if (_swoopRace.isActive()) {
        _swoopRace.stop();
    }
    if (_turret.isActive()) {
        _turret.stop();
    }
    if (auto host = dynamic_cast<GameMiniGameHost *>(_miniGameHost.get())) {
        host->setView(nullptr);
    }
    for (auto &object : _miniGameObjects) {
        unregisterRuntimeObject(object);
    }
    _miniGameObjects.clear();
    _miniGame.reset();
    _miniGameHost.reset();
    _miniGameInput = MinigameInput();
    _swoopAutopilot = false;
    _swoopPilot.reset();
    _turretAutopilot = false;
    _miniGameReplica = false;
    _turret.setReplica(false);
    _miniGameModule.clear();
    _cameraType = _savedCameraType;
    setPartyVisible(true);
}

void Game::tickMiniGame(float dt) {
    if (!_miniGame) {
        return;
    }
    // A host deciding who takes the gun cannot aim. Keep serving the
    // network while the prompt is up or the assigned gunner loads.
    if (_turret.isActive() && (_movie || isPopupVisible() || (_coop && _coop->waitForGunner()))) {
        return;
    }
    if (_coop && _coop->miniGameRemoteOwned()) {
        // A guest steers it: its input replaces the host's before anything reads the seam.
        _coop->applyMiniGameInput(_miniGameInput);
    }
    if (_swoopAutopilot) {
        applySwoopAutopilot();
    }
    if (_turret.isActive()) {
        if (_turretAutopilot) {
            applyTurretAutopilot();
        }
        _turret.prepare(dt);
    }
    auto session = _miniGame.get();
    session->update(dt, _miniGameInput);
    if (_miniGame.get() != session) {
        return;
    }
    // The minigame objects' own action queues: delayed commands scheduled by
    // the slot scripts run here.
    auto objects = _miniGameObjects;
    for (auto &object : objects) {
        object->update(dt);
        if (_miniGame.get() != session) {
            return;
        }
    }
    if (_swoopRace.isActive()) {
        _swoopRace.update(dt);
    }
    if (_turret.isActive()) {
        _turret.update(dt);
    }
}

void Game::recordMiniGameSound(const std::string &resRef) {
    if (_coop && _coop->isHost() && _miniGame && !resRef.empty()) {
        _coop->onMiniGameSound(resRef);
    }
}

void Game::tickMiniGameReplica(float dt) {
    if (!_miniGame || !_coop) {
        return;
    }
    auto &replay = _coop->miniGameReplay();
    // The harness autopilots steer from what is drawn, as a player would.
    if (!replay.empty()) {
        if (_swoopAutopilot) {
            applySwoopAutopilot();
        }
        if (_turretAutopilot && _turret.isActive()) {
            applyTurretAutopilot();
        }
    }
    // The owner's input goes to the host, whose simulation is what everyone sees. A turret's
    // keyboard aim is turned into the angle it gives this tick, for drawing the aim ahead.
    glm::vec2 rateStep(0.0f);
    if (_turret.isActive() && _coop->clientOwnsMiniGame()) {
        rateStep = _turret.replicaRateStep(_miniGameInput, dt);
    }
    _coop->clientMiniGameInput(_miniGameInput, rateStep);
    if (replay.empty()) {
        return; // the host's first state is on its way: the scene stays as loaded
    }
    replay.advance(dt);
    auto state = replay.sample();
    _coop->clientPredictMiniGame(state);
    auto died = applyMiniGameState(*_miniGame, state);
    auto &actors = _miniGame->actors();
    // What the host's scripts animated, on the same actors' models.
    IMinigameView *view = _swoopRace.isActive() ? static_cast<IMinigameView *>(&_swoopRace)
                          : _turret.isActive()  ? static_cast<IMinigameView *>(&_turret)
                                                : nullptr;
    for (const auto &animation : _coop->takeMiniGameAnimations()) {
        if (!view || animation.actor >= actors.size()) {
            continue;
        }
        const auto &actor = actors[animation.actor];
        if ((animation.flags & net::MiniGameAnimation::Remove) != 0) {
            view->removeMinigameAnimation(actor, animation.name);
        } else {
            view->playMinigameAnimation(actor, animation.name, (animation.flags & net::MiniGameAnimation::Looping) != 0,
                                        (animation.flags & net::MiniGameAnimation::Queue) != 0,
                                        (animation.flags & net::MiniGameAnimation::Overlay) != 0);
        }
    }
    // What the host played: script sounds, deaths, hits.
    for (const auto &resRef : _coop->takeMiniGameSounds()) {
        if (auto clip = _services.resource.audioClips.get(resRef)) {
            _services.audio.mixer.play(std::move(clip), audio::AudioType::Sound, kSingleShotGlobalSoundGroup);
        }
    }
    for (size_t index : died) {
        if (_swoopRace.isActive()) {
            _swoopRace.onMinigameActorDied(actors[index]);
        }
        if (_turret.isActive()) {
            _turret.onMinigameActorDied(actors[index]);
        }
    }
    if (_swoopRace.isActive()) {
        _swoopRace.update(dt);
    }
    if (_turret.isActive()) {
        _turret.prepareReplica(dt, state.firing && state.active);
        _turret.update(dt);
    }
}

void Game::applySwoopAutopilot() {
    auto session = _miniGame.get();
    if (!session || !session->player()) {
        return;
    }
    SwoopAutopilot::Reading reading;
    reading.replica = _miniGameReplica;
    reading.tsl = isTSL();
    reading.dt = 1.0f / kMiniGameTicksPerSecond;
    // The K1 races count down below gear 0 (the dashboard's S3, S2, S1, Go).
    reading.countingDown = !_miniGameReplica && getGlobalNumber("MIN_RACE_GEAR") < 0;
    _swoopPilot.update(*session, reading, _miniGameInput);
}

void Game::applyTurretAutopilot() {
    auto session = _miniGame.get();
    if (!session) {
        return;
    }
    const auto &aim = _turret.aim();
    glm::mat4 eye = _turret.eyeTransform();
    glm::vec3 eyePos(eye[3]);
    float bulletSpeed = glm::max(_turret.playerBulletSpeed(), 1.0f);
    const Turret::Enemy *best = nullptr;
    float bestDistance = std::numeric_limits<float>::max();
    for (const auto &enemy : _turret.enemies()) {
        if (!enemy.alive || !enemy.modelNode) {
            continue;
        }
        float distance = glm::distance(enemy.position, eyePos);
        if (distance < bestDistance) {
            bestDistance = distance;
            best = &enemy;
        }
    }
    _miniGameInput.pitchRate = 0.0f;
    _miniGameInput.yawRate = 0.0f;
    if (!best) {
        _miniGameInput.fire = false;
        return;
    }
    // Lead the target by its motion over the bolt's flight time.
    glm::vec3 velocity = (best->position - best->previousPosition) * 30.0f;
    float lead = bestDistance / bulletSpeed;
    if (_miniGameReplica && _coop && !_coop->miniGameReplay().empty()) {
        // A co-op client sees the fighters a few ticks late: lead them by that too.
        lead += (static_cast<float>(_coop->miniGameReplay().newest().tick) - _coop->miniGameReplay().clock() + kMiniGameStateEveryTicks) /
                kMiniGameTicksPerSecond;
    }
    glm::vec3 target = best->position + velocity * lead;
    // Aim in the anchor frame: the turret's forward is Rz(yaw) * Rx(pitch) * +Y.
    glm::mat4 anchor = _turret.anchorTransform();
    glm::vec3 local(glm::inverse(anchor) * glm::vec4(target, 1.0f));
    local -= glm::vec3(glm::inverse(anchor) * glm::vec4(eyePos, 1.0f));
    float desiredYaw = std::atan2(-local.x, local.y);
    float desiredPitch = std::atan2(local.z, glm::length(glm::vec2(local.x, local.y)));
    auto wrap = [](float a) {
        while (a > glm::pi<float>()) {
            a -= glm::two_pi<float>();
        }
        while (a < -glm::pi<float>()) {
            a += glm::two_pi<float>();
        }
        return a;
    };
    float yawError = wrap(desiredYaw - aim.yaw());
    float pitchError = desiredPitch - aim.pitch();
    // At most 6 degrees per tick (180 degrees per second).
    constexpr float kMaxStep = 6.0f;
    _miniGameInput.yawDelta = glm::clamp(glm::degrees(yawError), -kMaxStep, kMaxStep);
    _miniGameInput.pitchDelta = glm::clamp(glm::degrees(pitchError), -kMaxStep, kMaxStep);
    _miniGameInput.fire = glm::abs(glm::degrees(yawError)) < 4.0f && glm::abs(glm::degrees(pitchError)) < 4.0f;
}

void Game::setPartyVisible(bool visible) {
    for (auto &member : _party.members()) {
        if (member.creature) {
            member.creature->setVisible(visible);
        }
    }
}

static constexpr char kInGameMenuOpenScript[] = "k_sup_guiopen";

void Game::openInGameMenu(InGameMenuTab tab) {
    // The menu runs its opening script with no caller when it opens over the
    // game, not when it moves between pages, and before any page reads what
    // the script sets.
    // Its script looks things up in the area: with none loaded (the main
    // menu) there is nothing for it to read.
    if (_screen != Screen::InGameMenu && _module && _module->area()) {
        _scriptRunner->run(kInGameMenuOpenScript);
    }
    setCursorType(CursorType::Default);
    // The menus end the choice of a party member to use an item on.
    cancelPartyItemTarget();
    switch (tab) {
    case InGameMenuTab::Equipment:
        _inGame->openEquipment();
        break;
    case InGameMenuTab::Inventory:
        _inGame->openInventory();
        break;
    case InGameMenuTab::Character:
        _inGame->openCharacter();
        break;
    case InGameMenuTab::Abilities:
        _inGame->openAbilities();
        break;
    case InGameMenuTab::Party:
        _inGame->openPartySelection();
        break;
    case InGameMenuTab::Messages:
        _inGame->openMessages();
        break;
    case InGameMenuTab::Journal:
        _inGame->openJournal();
        break;
    case InGameMenuTab::Map:
        _inGame->openMap();
        break;
    case InGameMenuTab::Options:
        _inGame->openOptions();
        break;
    default:
        break;
    }
    changeScreen(Screen::InGameMenu);
}

void Game::openContainer(const std::shared_ptr<Object> &container) {
    stopMovement();
    setRelativeMouseMode(false);
    setCursorType(CursorType::Default);
    if (_container) {
        _container->open(container);
    }
    if (_coop) {
        _coop->onContainerOpened(*container);
    }
    changeScreen(Screen::Container);
}

// A container closed from outside its screen leaves everything in it to the
// controlled creature.
void Game::closeContainer(const Object &container) {
    if (_screen == Screen::Container && _container->displays(container)) {
        _container->closeTakingAll();
    }
}

void Game::openStore(const std::shared_ptr<Store> &store) {
    if (!_module || _screen == Screen::InGameMenu || _dialogUnderWay || !_storeGUI) {
        return;
    }
    stopMovement();
    setRelativeMouseMode(false);
    setCursorType(CursorType::Default);
    _storeGUI->open(store);
    _storeSession.open(store, _party.getLeader()); // co-op fork: the trades' session
    if (_screen != Screen::Store) {
        _storeUnderneath = _screen;
    }
    changeScreen(Screen::Store);
    _services.game.guiSounds.play(_services.game.guiSounds.getPanelAdded());
}

void Game::closeStore() {
    // co-op fork: a guest tells the host; the session ends with the screen.
    if (_coop && _coop->isClient()) {
        _coop->clientStoreClosed();
    }
    _storeSession.close();
    if (_storeUnderneath == Screen::InGame) {
        openInGame();
    } else {
        changeScreen(_storeUnderneath);
    }
}

void Game::openPartySelection(const PartySelectionContext &ctx) {
    stopMovement();
    setRelativeMouseMode(false);
    setCursorType(CursorType::Default);
    _partySelect->prepare(ctx);
    changeScreen(Screen::PartySelection);
}

bool Game::isPartySelectionRealized(
    const std::vector<int> &selectedNpcs) const {
    if (!_module || !_module->area()) {
        return false;
    }
    const auto &area = *_module->area();
    std::array<bool, Party::kMaxNpcCount> requested {};
    for (int npc : selectedNpcs) {
        const RosterIdentity identity {RosterKind::Npc, npc};
        if (!_party.isRosterIdentityValid(identity) || requested[npc]) {
            return false;
        }
        requested[npc] = true;
    }

    std::array<bool, Party::kMaxNpcCount> realized {};
    for (const auto &member : _party.members()) {
        if (member.npc == kNpcPlayer) {
            continue;
        }
        const RosterIdentity identity {RosterKind::Npc, member.npc};
        if (!_party.isRosterIdentityValid(identity) ||
            !requested[member.npc] || realized[member.npc] ||
            !member.creature) {
            return false;
        }
        auto bound = _party.rosterCreature(identity);
        if (bound != member.creature ||
            !isRuntimeObjectLive(*bound) ||
            area.isObjectPendingDestruction(*bound) ||
            !area.isObjectResident(*bound)) {
            return false;
        }
        realized[member.npc] = true;
    }

    return realized == requested;
}

bool Game::reconcilePartySelection(
    const std::vector<int> &selectedNpcs) {
    if (!_module || !_module->area()) {
        warn("Party selection: no active Area");
        return false;
    }

    std::array<bool, Party::kMaxNpcCount> requested {};
    for (int npc : selectedNpcs) {
        const RosterIdentity identity {RosterKind::Npc, npc};
        if (!_party.isRosterIdentityValid(identity) || requested[npc] ||
            !_party.isRosterAvailable(identity)) {
            warn("Party selection: NPC is not available: " +
                 std::to_string(npc));
            return false;
        }
        requested[npc] = true;
    }
    if (isPartySelectionRealized(selectedNpcs)) {
        return true;
    }

    auto area = _module->area();

    // A queued representation remains live and Area-resident until the next
    // update, but it cannot satisfy a selection which must survive that
    // update. Drop only its exact roster binding so detached Party state can
    // materialize a new incarnation. The queued destruction remains aimed at
    // the obsolete object and cannot clear the replacement binding.
    for (int npc : selectedNpcs) {
        const RosterIdentity identity {RosterKind::Npc, npc};
        auto bound = _party.rosterCreature(identity);
        if (bound &&
            (!isRuntimeObjectLive(*bound) ||
             area->isObjectPendingDestruction(*bound))) {
            _party.clearRosterCreature(identity, bound.get());
        }
    }

    // The creature under control when the selection is accepted perceives
    // each companion the selection brings in: in KotOR the player character,
    // who took the lead when the selection opened.
    const auto viewer = _party.getLeader();
    const auto currentMembers = _party.members();
    bool leadHandedBack = false;
    for (const auto &member : currentMembers) {
        // The actor standing in for the player character is not a follower,
        // and a follower whose creature was destroyed is not on the screen to
        // be deselected: it keeps its place.
        if (member.creature && member.npc != kNpcPlayer && member.npc != _party.controlledNpc() &&
            (member.npc < 0 ||
             member.npc >= static_cast<int>(requested.size()) ||
             !requested[member.npc])) {
            // In TSL the player character takes the lead back before the
            // first deselected companion leaves.
            if (isTSL() && !leadHandedBack) {
                _party.leadWithPlayerCharacter();
                leadHandedBack = true;
            }
            // A deselected companion leaves the party as any removed member
            // does: its effects are cleared, its record saved and its puppet
            // dismissed. Its creature stays where it stands.
            _party.removeMember(member.npc, true);
        }
    }

    // The party keeps its controlled character, or the place of one no longer
    // there, and its remaining companions where they stand; a selected
    // companion not travelling with it joins at the end.
    for (int npc : selectedNpcs) {
        // A follower whose creature was destroyed cannot join again.
        if (_party.isMember(npc) || _party.isFollower(npc)) {
            continue;
        }
        auto member = _party.getAvailableMember(npc, true);
        if (member) {
            _party.spawnIntoPlayerFaction(*member);
            // A companion newly brought in drops its actions, commandable or not.
            const bool kept = std::any_of(currentMembers.begin(), currentMembers.end(),
                                          [npc](const Party::Member &current) { return current.npc == npc; });
            if (!kept) {
                member->clearAllActions(true, true);
            }
        }
        if (!member || !_party.addMember(npc, member)) {
            warn("Party selection: could not realize NPC: " +
                 std::to_string(npc));
            return false;
        }
        // A companion joining takes up the alignment its influence gives.
        member->recomputeInfluenceAlignment();
        viewer->perceiveAtOnce(member);
    }

    area->repositionParty();
    return isPartySelectionRealized(selectedNpcs);
}

std::shared_ptr<Creature> Game::spawnPuppet(int puppet, const glm::vec3 &position, float facing) {
    auto creature = _party.getAvailablePuppet(puppet, true);
    auto area = _module ? _module->area() : nullptr;
    if (!creature || !area) {
        return nullptr;
    }
    creature->setPuppet(true);
    // A spawned puppet drops its actions, commandable or not.
    creature->clearAllActions(true, true);
    creature->setPosition(area->partySpawnPosition(position, *creature));
    creature->setFacing(facing);
    area->landObject(*creature);
    const bool alreadyResident = std::find(
        area->objects().begin(), area->objects().end(), creature) !=
        area->objects().end();
    if (!alreadyResident) {
        area->add(creature);
    } else if (!creature->isDead()) {
        // One already standing here leaves the area and comes back, which
        // the area hears as an exit.
        area->signalExited(*creature);
    }
    return creature;
}

void Game::openSaveLoad(SaveLoadMode mode) {
    drainAsyncSave();
    setRelativeMouseMode(false);
    setCursorType(CursorType::Default);
    _saveLoad->setMode(mode);
    _saveLoad->refresh();
    changeScreen(Screen::SaveLoad);
}

bool Game::canPanelTakeScreenFrom(Screen screen) {
    switch (screen) {
    case Screen::None:
    case Screen::InGame:
    case Screen::InGameMenu:
    case Screen::Conversation:
        return true;
    default:
        // Every other screen owns the whole display and has somewhere of its
        // own to return to. Taking it over would strand it.
        return false;
    }
}

bool Game::isTravelScriptRunning() const {
    return _runningReturnScript || (_galaxyMap && _galaxyMap->isRunningTravelScript());
}

static constexpr char kReturnToBaseScript[] = "k_sup_gohawk";

/** What the trip's heal restores at least: k_sup_gohawk's EffectHeal(500) and EffectHealForcePoints(500). */
static constexpr int kReturnTripHeal = 500;

void Game::returnToBase() {
    openInGame();
    if (_coop && _coop->requestReturnTrip()) {
        return;
    }
    runReturnTrip();
}

void Game::runReturnTrip() {
    // KotOR runs the script with no caller.
    _runningReturnScript = true;
    _scriptRunner->run(kReturnToBaseScript, 0);
    _runningReturnScript = false;
    if (!isModuleTransitionScheduled()) {
        return;
    }
    // The script heals party indices 0-2 before it starts the module. In
    // co-op every player's character goes along and comes back healed too.
    std::vector<uint32_t> party;
    for (const auto &member : _party.members()) {
        if (member.creature) {
            party.push_back(member.creature->id());
        }
    }
    std::vector<uint32_t> players;
    if (_coop && _coop->isHost()) {
        players = _coop->playerCreatureIds();
    }
    int healed = 0;
    for (uint32_t id : returntrip::healTargets(party, players)) {
        auto creature = getObjectById<Creature>(id);
        if (!creature || creature->isDead()) {
            continue;
        }
        creature->applyEffect(newEffect<HealEffect>(std::max(kReturnTripHeal, creature->maxHitPoints())), DurationType::Instant);
        creature->applyEffect(newEffect<HealForcePointsEffect>(std::max(kReturnTripHeal, creature->maxForcePoints())), DurationType::Instant);
        ++healed;
    }
    info("Return trip: to " + _nextModule + " at " + _nextEntry + ", " + std::to_string(healed) + " healed");
}

void Game::refreshReturnOption() {
    if (!isTSL() && _module) {
        _scriptRunner->run(kInGameMenuOpenScript);
    }
}

returntrip::Refusal Game::returnRefusal() {
    if (isTSL()) {
        return returntrip::Refusal::NotOffered;
    }
    returntrip::Situation situation;
    auto *map = _inGame ? _inGame->mapMenu() : nullptr;
    if (!_module || !_module->area()) {
        situation.unescapable = true;
    } else if (map) {
        situation = map->travelSituation();
    } else {
        situation.unescapable = _module->area()->isUnescapable();
    }
    situation.offered = _party.isReturnOffered();
    return returntrip::returnRefusal(situation);
}

void Game::openGalaxyMap(int initialPlanet) {
    if (isTravelScriptRunning()) {
        // The travel script this panel dispatched must not reopen it.
        return;
    }
    if (!canPanelTakeScreenFrom(_screen)) {
        return;
    }
    const bool opened = openPanelScreen(_galaxyMap, Screen::GalaxyMap, [initialPlanet](GalaxyMap &map) {
        // The panel decides what the routine's planet means: K2 has to record
        // where the party already is before anything can move the selection.
        map.prepare(initialPlanet);
    });
    // The map opens with the sound of a panel coming up.
    if (opened) {
        _services.game.guiSounds.play(_services.game.guiSounds.getPanelAdded());
    }
}

// A workbench is also opened from a conversation, which waits under it.
void Game::openUpgradeScreen(UpgradeScreenRequest request) {
    // Each opening makes the workbench afresh; one already open is left as it is.
    if (_stationReturnScreens.count(Screen::UpgradeSelection) == 0) {
        _upgradeSelection.reset();
    }
    openStationScreen(_upgradeSelection, Screen::UpgradeSelection, [&request](UpgradeSelectionGUI &workbench) {
        workbench.open(std::move(request));
    });
}

void Game::openLabStation(std::shared_ptr<Creature> character) {
    openStationScreen(_labStation, Screen::LabStation, [&character](LabStationPanel &station) {
        station.open(character);
    });
}

void Game::closeStation(Screen station) {
    auto found = _stationReturnScreens.find(station);
    // A station closed already has nothing to return to.
    if (found == _stationReturnScreens.end()) {
        return;
    }
    const Screen underneath = found->second;
    _stationReturnScreens.erase(found);
    // The message boxes held under it come back with the screen.
    if (!isStationScreen(underneath)) {
        releasePopupsUnderStation();
    }
    if (auto gui = getScreenGUI()) {
        gui->clearSelection();
    }
    // The covered screen comes back as it was left. A conversation that a
    // reply's script ended under the station is gone, and play takes its
    // place.
    const bool conversationGone = underneath == Screen::Conversation && !_conversation->isRunning();
    if (underneath == Screen::InGame || conversationGone) {
        _runtimeSessionPlayable = static_cast<bool>(_module);
        _screen = Screen::InGame;
        return;
    }
    _screen = underneath;
}

bool Game::holdsConversation() const {
    return pausesWorld(_screen);
}

void Game::serializePazaakPartyTable(resource::Gff &ptGff) const {
    auto replaceField = [&ptGff](resource::Gff::Field replacement) {
        auto &fields = ptGff.fields();
        auto found = std::find_if(fields.begin(), fields.end(), [&replacement](const auto &field) {
            return field.label == replacement.label;
        });
        if (found == fields.end()) {
            fields.push_back(std::move(replacement));
        } else {
            *found = std::move(replacement);
        }
    };

    replaceField(resource::Gff::Field::newDword(
        "PT_GOLD",
        static_cast<uint32_t>(std::max(0, _party.gold()))));
    if (!_party.hasValidPazaakData()) {
        return;
    }

    // Only the entries the running title actually stores are written back.
    std::vector<std::shared_ptr<resource::Gff>> cardEntries;
    const auto &savedCounts = _party.pazaakCardCounts();
    for (size_t i = 0; i < _party.pazaakCardCount(); ++i) {
        int count = savedCounts[i];
        cardEntries.push_back(
            resource::Gff::Builder()
                .field(resource::Gff::Field::newByte(
                    "PT_PAZAAKCOUNT",
                    static_cast<uint32_t>(count)))
                .build());
    }
    replaceField(resource::Gff::Field::newList(
        "PT_PAZAAKCARDS",
        std::move(cardEntries)));

    std::vector<std::shared_ptr<resource::Gff>> sideEntries;
    for (int cardId : _party.pazaakSideDeck()) {
        sideEntries.push_back(
            resource::Gff::Builder()
                .field(resource::Gff::Field::newInt(
                    "PT_PAZSIDECARD",
                    cardId))
                .build());
    }
    replaceField(resource::Gff::Field::newList(
        "PT_PAZSIDELIST",
        std::move(sideEntries)));
}

bool Game::playPazaak(
    int opponentDeck,
    std::string continuationScript,
    int maximumWager,
    bool tutorialRequested,
    const std::shared_ptr<Object> &opponent) {

    if (!opponent) {
        return false;
    }

    PazaakSessionParams params;
    params.opponentDeck = opponentDeck;
    params.continuationScript = std::move(continuationScript);
    params.maximumWager = maximumWager;
    params.tutorialRequested = tutorialRequested;
    params.opponentId = opponent->id();
    params.opponentName = opponent->name().empty() ? opponent->tag() : opponent->name();
    // TSL shows a creature opponent's name with its actions hidden, resolved
    // for the opponent.
    if (auto creature = std::dynamic_pointer_cast<Creature>(opponent); creature && isTSL()) {
        params.opponentName = substituteLogTokens(std::move(params.opponentName), *creature);
    }

    // A match always plays with the cards the player actually owns, read
    // from PARTYTABLE.res. Only the developer command uses temporary cards.
    if (!_party.hasValidPazaakData()) {
        error("Unable to start Pazaak: PARTYTABLE.res has no valid Pazaak data");
        return false;
    }
    int cardTypes = static_cast<int>(
        (isTSL() ? Party::kK2PazaakCardCount : Party::kK1PazaakCardCount) - 1);
    std::array<std::optional<size_t>, Party::kMaxPazaakCardCount> collectionIndex;
    const auto &counts = _party.pazaakCardCounts();
    size_t ownedCards = 0;
    for (int cardId = 0; cardId < cardTypes; ++cardId) {
        if (counts[cardId] == 0) {
            continue;
        }
        auto definition = getPazaakCardDefinition(cardId, isTSL());
        if (!definition) {
            error("Unable to start Pazaak: invalid player collection card ID");
            return false;
        }
        collectionIndex[cardId] = params.collection.size();
        params.collection.push_back(
            {*definition, static_cast<size_t>(counts[cardId]), cardId});
        ownedCards += static_cast<size_t>(counts[cardId]);
    }
    if (ownedCards < pazaak::kSideDeckSize) {
        error("Unable to start Pazaak: player owns fewer than ten side-deck cards");
        return false;
    }

    const auto &savedSideDeck = _party.pazaakSideDeck();
    if (std::all_of(savedSideDeck.begin(), savedSideDeck.end(), [](int id) {
            return id >= 0;
        })) {
        for (int cardId : savedSideDeck) {
            if (cardId >= cardTypes || !collectionIndex[cardId]) {
                error("Unable to start Pazaak: saved side deck is not owned");
                return false;
            }
            params.initialChosenCards.push_back(*collectionIndex[cardId]);
        }
    }

    if (_pazaakOpponentDeckOverride) {
        params.opponentSideDeck = _pazaakOpponentDeckOverride;
    } else {
        try {
            auto decks = _services.resource.twoDas.get("pazaakdecks");
            if (!decks) {
                error("Unable to start Pazaak: pazaakdecks.2da is missing");
                return false;
            }
            params.opponentSideDeck = loadPazaakOpponentDeck(*decks, opponentDeck, isTSL());
        } catch (const std::exception &e) {
            error("Unable to read pazaakdecks.2da: " + std::string(e.what()));
            return false;
        }
        if (!params.opponentSideDeck) {
            error("Unable to start Pazaak: invalid opponent deck row in pazaakdecks.2da");
            return false;
        }
    }
    return startPazaakFlow(std::move(params), false);
}

bool Game::startDevelopmentPazaak(std::string opponentName, int maximumWager) {
    PazaakSessionParams params;
    params.opponentDeck = 0;
    params.maximumWager = maximumWager;
    params.opponentName = opponentName.empty() ? "Pazaak Opponent" : std::move(opponentName);
    // The developer route never touches save-owned cards or credits: it uses a
    // temporary, title-appropriate collection and opponent deck only.
    if (isTSL()) {
        params.collection = PazaakSession::makeDebugCollection(true);
        params.opponentSideDeck = PazaakSession::makeDebugOpponentSideDeck(true);
        // Deterministic showcase deck covering every KotOR II family. The first
        // four entries become the opening hand: a Value Change card, a
        // sign-selectable card, a fixed card and a non-switchable special.
        params.initialChosenCards = PazaakSession::specialCardShowcaseSelection();
        _pazaakShowcaseHands = true;
    } else {
        params.collection = PazaakSession::makeDebugCollection(false);
        params.opponentSideDeck = PazaakSession::makeDebugOpponentSideDeck(false);
    }
    return startPazaakFlow(std::move(params), true);
}

bool Game::startPazaakFlow(
    PazaakSessionParams params,
    bool developmentLaunch) {

    if (_pazaakSession) {
        return false;
    }

    _pazaakOriginScreen = _screen;
    _pazaakDevelopmentLaunch = developmentLaunch;
    _pazaakSelectionPersisted = false;
    _pazaakSettlementApplied = false;
    _pazaakOpponentEventElapsed = 0.0f;
    _pazaakStepWasDue = false;
    _pazaakBoxes.clear();
    _pazaakBoxShown = false;
    _pazaakBoxesHeld = false;
    _pazaakTutorial = {};
    params.availableCredits = _party.gold();
    params.paceAutomaticDraws = _pazaakPaceAutomaticDraws;
    if (auto player = _party.player()) {
        params.playerName = player->name();
    }

    auto playerSelector = _pazaakPlayerHandSelector
                              ? _pazaakPlayerHandSelector
                              : (_pazaakShowcaseHands
                                     ? showcasePazaakHandSelector()
                                     : PazaakSession::HandSelector(randomPazaakHandSelection));
    auto opponentSelector = _pazaakOpponentHandSelector
                                ? _pazaakOpponentHandSelector
                                : PazaakSession::HandSelector(randomPazaakHandSelection);
    auto mainDeckFactory = _pazaakMainDeckFactory
                               ? _pazaakMainDeckFactory
                               : PazaakSession::MainDeckFactory(randomPazaakMainDeck);
    pazaak::Participant firstParticipant =
        randomInt(0, 1) == 0 ? pazaak::Participant::One : pazaak::Participant::Two;
    auto firstParticipantSelector = _pazaakFirstParticipantSelector
                                        ? _pazaakFirstParticipantSelector
                                        : PazaakSession::FirstParticipantSelector(
                                              [firstParticipant](size_t setIndex) {
                                                  bool useInitial = setIndex % 2 == 0;
                                                  if (useInitial) {
                                                      return firstParticipant;
                                                  }
                                                  return firstParticipant == pazaak::Participant::One
                                                             ? pazaak::Participant::Two
                                                             : pazaak::Participant::One;
                                              });

    try {
        _pazaakSession = std::make_unique<PazaakSession>(
            std::move(params),
            std::move(playerSelector),
            std::move(opponentSelector),
            std::move(mainDeckFactory),
            std::move(firstParticipantSelector));
    } catch (const std::exception &e) {
        error("Unable to create Pazaak session: " + std::string(e.what()));
        releasePazaakFlow(true);
        return false;
    }

    if (!loadPazaakGUIs()) {
        releasePazaakFlow(true);
        return false;
    }

    if (_module && _module->area()) {
        stopMovement();
    }
    setRelativeMouseMode(false);
    setCursorType(CursorType::Default);
    if (_pazaakSession->screen() == PazaakFlowScreen::Wager) {
        // The wager is asked over the side deck, which shows beneath it.
        if (_pazaakSetup) {
            _pazaakSetup->refresh();
        }
        if (_pazaakWager) {
            _pazaakWager->refresh();
        }
        changeScreen(Screen::PazaakWager);
        introducePazaakSideDeck();
    } else {
        showPazaakSetup();
    }
    return true;
}

bool Game::loadPazaakGUIs() {
    if (_pazaakGuiLoadOverride) {
        _pazaakGUIsReady = _pazaakGuiLoadOverride();
        return _pazaakGUIsReady;
    }

    _pazaakWager = tryLoadGUI<PazaakWagerGUI>();
    _pazaakSetup = tryLoadGUI<PazaakSetupGUI>();
    _pazaakBoard = tryLoadGUI<PazaakBoardGUI>();
    _pazaakGUIsReady = _pazaakWager && _pazaakSetup && _pazaakBoard;
    if (!_pazaakGUIsReady) {
        _pazaakWager.reset();
        _pazaakSetup.reset();
        _pazaakBoard.reset();
    }
    return _pazaakGUIsReady;
}

// The tutorial's buttons and pages, the same in both games.
static constexpr int kPazaakContinueStrRef = 38623;
static constexpr int kPazaakBackStrRef = 38624;
static constexpr int kPazaakQuitTutorialStrRef = 38625;
static constexpr int kPazaakCancelStrRef = 38626;
static const std::vector<int> kPazaakSideDeckHelp {38627, 38628, 38629};
static const std::vector<int> kPazaakStartHelp {38631, 38632};
static constexpr int kPazaakFirstDrawHelp = 38633;
static const std::vector<int> kPazaakHandHelp {38634, 38635, 38636, 38643, 38644};
static const std::vector<int> kPazaakTurnHelp {38637, 38638, 38639};
static constexpr int kPazaakOpponentTurnHelp = 38645;
static constexpr int kPazaakTwentyHelp = 38646;
static constexpr int kPazaakBustHelp = 38647;
static constexpr int kPazaakNextSetHelp = 38648;
static constexpr int kPazaakMatchOverHelp = 38649;

void Game::showPazaakSetup() {
    if (!_pazaakSession ||
        !_pazaakGUIsReady ||
        _pazaakSession->screen() != PazaakFlowScreen::Setup) {
        return;
    }
    if (_pazaakSetup) {
        _pazaakSetup->refresh();
    }
    changeScreen(Screen::PazaakSetup);
    introducePazaakSideDeck();
}

// The tutorial introduces the side deck as it first opens, over the wager
// when one is asked.
void Game::introducePazaakSideDeck() {
    if (!_pazaakTutorial.sideDeck) {
        _pazaakTutorial.sideDeck = true;
        queuePazaakHelp({kPazaakSideDeckHelp});
    }
}

void Game::showPazaakBoard() {
    if (!_pazaakSession ||
        !_pazaakGUIsReady ||
        _pazaakSession->screen() != PazaakFlowScreen::Board ||
        !_pazaakSession->match()) {
        return;
    }
    if (!_pazaakDevelopmentLaunch && !_pazaakSelectionPersisted) {
        Party::PazaakSideDeck selected;
        const auto &collection = _pazaakSession->collection();
        const auto &chosen = _pazaakSession->chosenCards();
        if (chosen.size() != selected.size()) {
            error("Unable to persist Pazaak side deck: selection is incomplete");
            return;
        }
        for (size_t i = 0; i < chosen.size(); ++i) {
            if (chosen[i] >= collection.size() ||
                collection[chosen[i]].persistentId < 0) {
                error("Unable to persist Pazaak side deck: invalid collection mapping");
                return;
            }
            selected[i] = collection[chosen[i]].persistentId;
        }
        _party.setPazaakSideDeck(std::move(selected));
        _pazaakSelectionPersisted = true;
    }
    // The boxes the board's opening brings wait for its screen, which puts
    // away a box shown before it. The tutorial gives the game's object and
    // its sets before the match's first draw.
    _pazaakBoxesHeld = true;
    if (!_pazaakTutorial.start) {
        _pazaakTutorial.start = true;
        queuePazaakHelp({kPazaakStartHelp});
    }
    if (_pazaakBoard) {
        _pazaakBoard->refresh();
    }
    changeScreen(Screen::PazaakBoard);
    _pazaakBoxesHeld = false;
    if (!_pazaakBoxShown || !_confirmPopup || !_confirmPopup->isVisible()) {
        showNextPazaakBox();
    }
    completePazaakIfReady();
}

// Both games end a match quit before the board as lost, for no credits, and
// run its end script.
void Game::quitPazaak() {
    if (!_pazaakSession || _pazaakSession->screen() == PazaakFlowScreen::Board) {
        return;
    }
    _pazaakSettlementApplied = true;
    finishPazaak(PazaakCompletedResult::PlayerForfeited);
}

// The questions and results of pazaak, in TSL's dark gold.
static constexpr int kPazaakQuitStrRef = 42424;
static constexpr int kPazaakForfeitStrRef = 42425;
static const PopupColors kTSLPazaakPopupColors {kTSLColorDarkGold, kTSLColorNewHighlight};

std::optional<PopupColors> Game::pazaakPopupColors() const {
    return isTSL() ? std::optional<PopupColors>(kTSLPazaakPopupColors) : std::nullopt;
}

// Quitting forfeits; a box that cannot be shown leaves no way to ask, so the
// match is quit at once.
void Game::queryPazaakQuit() {
    if (!_pazaakSession || _pazaakSession->screen() == PazaakFlowScreen::Board) {
        return;
    }
    const bool asked = showConfirmPopup(
        _services.resource.strings.getText(kPazaakQuitStrRef),
        [this]() { quitPazaak(); },
        {},
        pazaakPopupColors());
    if (!asked) {
        quitPazaak();
    }
}

// The match can be given up on either participant's turn while a set is
// played; it ends lost at once, with no result box.
bool Game::queryPazaakForfeit() {
    if (!_pazaakSession || _pazaakSession->screen() != PazaakFlowScreen::Board || _pazaakSession->terminal() ||
        _pazaakSession->presentationPending()) {
        return false;
    }
    auto forfeit = [this]() {
        if (_pazaakSession && _pazaakSession->forfeit()) {
            completePazaakIfReady();
        }
    };
    const bool asked = showConfirmPopup(
        _services.resource.strings.getText(kPazaakForfeitStrRef),
        forfeit,
        {},
        pazaakPopupColors());
    if (!asked) {
        forfeit();
    }
    return true;
}

// A box put away without closing, as a change of screen does, no longer
// holds the others back.
void Game::queuePazaakBox(std::function<bool(std::function<void()>)> box) {
    _pazaakBoxes.push_back(std::move(box));
    if (!_pazaakBoxesHeld && (!_pazaakBoxShown || !_confirmPopup || !_confirmPopup->isVisible())) {
        showNextPazaakBox();
    }
}

// Until it shows, no other pazaak box is let out over the box that put it
// aside.
void Game::requeuePazaakBox(std::function<bool(std::function<void()>)> box) {
    _pazaakBoxes.push_front(std::move(box));
    _pazaakBoxShown = true;
}

// A box that cannot be shown is passed over.
void Game::showNextPazaakBox() {
    while (!_pazaakBoxes.empty()) {
        auto box = std::move(_pazaakBoxes.front());
        _pazaakBoxes.pop_front();
        _pazaakBoxShown = true;
        if (box([this]() {
                _pazaakBoxShown = false;
                showNextPazaakBox();
            })) {
            return;
        }
        _pazaakBoxShown = false;
    }
}

void Game::queuePazaakHelp(std::vector<std::vector<int>> groups, std::vector<PazaakHelpPlace> places) {
    if (!_pazaakSession || !_pazaakSession->tutorialRequested()) {
        return;
    }
    queuePazaakBox([this, groups = std::move(groups), places = std::move(places)](std::function<void()> closed) {
        auto help = std::make_shared<PazaakHelp>();
        help->groups = groups;
        help->places = places;
        help->onDone = std::move(closed);
        return showPazaakHelpPage(help, 0);
    });
}

// A run's page that cannot be shown ends it.
bool Game::showPazaakHelpPage(const std::shared_ptr<PazaakHelp> &help, size_t page) {
    const auto &pages = help->groups[help->group];
    const bool first = help->group == 0 && page == 0;
    auto &strings = _services.resource.strings;
    auto turn = [this, help](size_t to) {
        if (!showPazaakHelpPage(help, to) && help->onDone) {
            help->onDone();
        }
    };
    auto next = [this, help, page, turn]() {
        if (page + 1 < help->groups[help->group].size()) {
            turn(page + 1);
        } else if (help->group + 1 < help->groups.size()) {
            ++help->group;
            turn(0);
        } else if (help->onDone) {
            help->onDone();
        }
    };
    const std::string text(strings.getText(pages[page]));
    bool shown;
    if (page > 0 || (first && help->cancelStrRef >= 0)) {
        auto back = [help, page, turn]() {
            if (page > 0) {
                turn(page - 1);
            } else if (help->onCancel) {
                help->onCancel();
            }
        };
        shown = showConfirmPopup(text, next, back);
        if (shown) {
            _confirmPopup->setCancelText(strings.getText(page > 0 ? kPazaakBackStrRef : help->cancelStrRef));
        }
    } else {
        shown = showMessagePopup(text, "", next);
    }
    if (shown) {
        _confirmPopup->setConfirmText(strings.getText(kPazaakContinueStrRef));
        // A group placed beside a board control keeps that place on each of
        // its pages.
        if (help->group < help->places.size() && _pazaakBoard) {
            const auto &place = help->places[help->group];
            if (auto target = _pazaakBoard->screenExtentOf(place.control)) {
                _confirmPopup->placeBeside(place.placement, *target);
            }
        }
        // Put aside by another box, the page is neither turned nor quit: it
        // shows again once that box has closed.
        _confirmPopup->setOnWithdraw([this, help, page]() {
            requeuePazaakBox([this, help, page](std::function<void()>) { return showPazaakHelpPage(help, page); });
        });
    }
    return shown;
}

void Game::showPazaakResult(int strRef) {
    queuePazaakBox([this, strRef](std::function<void()> closed) { return showPazaakResultBox(strRef, std::move(closed)); });
}

// A result whose set has passed while it waited is not shown. Put aside by
// another box, it shows again once that box has closed.
bool Game::showPazaakResultBox(int strRef, std::function<void()> closed) {
    if (!_pazaakSession || !_pazaakSession->presentationPending()) {
        return false;
    }
    const bool shown = showMessagePopup(
        _services.resource.strings.getText(strRef), "",
        [this, closed]() { followPazaakResult(closed); },
        pazaakPopupColors());
    if (shown) {
        _confirmPopup->setOnWithdraw([this, strRef]() {
            requeuePazaakBox([this, strRef](std::function<void()> closed) {
                return showPazaakResultBox(strRef, std::move(closed));
            });
        });
    }
    return shown;
}

// With the tutorial on, the match's end says so before it comes; between
// sets the player may go on or quit, which ends the match on the sets won.
// The box counts as closed once the board has moved on, so the boxes the
// next set brings wait for it, and before the match ends, whose end script
// may start another match.
void Game::followPazaakResult(std::function<void()> closed) {
    auto finish = [this, closed]() {
        _pazaakBoxesHeld = true;
        if (_pazaakSession && _pazaakSession->finishResultPresentation() && _pazaakBoard) {
            _pazaakBoard->refresh();
        }
        _pazaakBoxesHeld = false;
        closed();
        completePazaakIfReady();
    };
    if (!_pazaakSession || !_pazaakSession->tutorialRequested()) {
        finish();
        return;
    }
    auto help = std::make_shared<PazaakHelp>();
    help->onDone = finish;
    if (_pazaakSession->completedResult()) {
        help->groups = {{kPazaakMatchOverHelp}};
    } else {
        help->groups = {{kPazaakNextSetHelp}};
        help->cancelStrRef = kPazaakQuitTutorialStrRef;
        help->onCancel = [this, closed]() {
            const bool quit = _pazaakSession && _pazaakSession->quitBetweenSets();
            closed();
            if (quit) {
                completePazaakIfReady();
            }
        };
    }
    if (!showPazaakHelpPage(help, 0)) {
        finish();
    }
}

void Game::askPazaakTutorial(int helpStrRef, int actionStrRef, std::function<void()> action) {
    if (!_pazaakSession || !_pazaakSession->tutorialRequested() ||
        !showConfirmPopup(_services.resource.strings.getText(helpStrRef), action)) {
        action();
        return;
    }
    _confirmPopup->setConfirmText(_services.resource.strings.getText(actionStrRef));
    _confirmPopup->setCancelText(_services.resource.strings.getText(kPazaakCancelStrRef));
}

// The player's turn ending says so for a bust, and once a set for twenty;
// the player's first draw of the match and the opponent's first turn bring
// their help, and the opponent reaching twenty brings twenty's.
void Game::notePazaakTutorial(const std::vector<PazaakPresentationEvent> &events) {
    if (!_pazaakSession || !_pazaakSession->tutorialRequested()) {
        return;
    }
    const auto projection = _pazaakSession->boardProjection();
    const bool playerTurn = projection.playerActive && projection.setResult == pazaak::SetResult::InProgress;
    if (_pazaakTutorial.playerTurn && !playerTurn) {
        if (projection.playerTotal > pazaak::kTargetTotal) {
            queuePazaakHelp({{kPazaakBustHelp}});
        } else if (projection.playerTotal == pazaak::kTargetTotal && !_pazaakTutorial.twenty) {
            _pazaakTutorial.twenty = true;
            queuePazaakHelp({{kPazaakTwentyHelp}});
        }
    }
    _pazaakTutorial.playerTurn = playerTurn;
    for (const auto &event : events) {
        const bool opponent = event.participant == pazaak::Participant::Two;
        switch (event.type) {
        case PazaakPresentationEventType::TurnStarted:
            if (opponent && !_pazaakTutorial.opponentTurn) {
                _pazaakTutorial.opponentTurn = true;
                queuePazaakHelp({{kPazaakOpponentTurnHelp}});
            }
            break;
        case PazaakPresentationEventType::MainDeckDrawn:
            if (!opponent && !_pazaakTutorial.firstDraw) {
                _pazaakTutorial.firstDraw = true;
                // The first draw's box sits right of the board's first card,
                // the hand's above the first hand card and the turn's above
                // End Turn.
                queuePazaakHelp({{kPazaakFirstDrawHelp}, kPazaakHandHelp, kPazaakTurnHelp},
                                {{PopupPlacement::RightOf, "BTN_PLR0"},
                                 {PopupPlacement::Above, "BTN_PLRSIDE0"},
                                 {PopupPlacement::Above, "BTN_XTEXT"}});
            }
            [[fallthrough]];
        case PazaakPresentationEventType::HandCardPlayed:
            if (opponent && projection.opponentTotal == pazaak::kTargetTotal && !_pazaakTutorial.twenty) {
                _pazaakTutorial.twenty = true;
                queuePazaakHelp({{kPazaakTwentyHelp}});
            }
            break;
        default:
            break;
        }
    }
    // Twenty's help is given once a set.
    if (projection.setResult != pazaak::SetResult::InProgress) {
        _pazaakTutorial.twenty = false;
    }
}

void Game::abortPazaak() {
    if (!_pazaakSession) {
        return;
    }
    releasePazaakFlow(true);
}

void Game::completePazaakIfReady() {
    if (!_pazaakSession ||
        !_pazaakSession->completedResult() ||
        _pazaakSession->presentationPending()) {
        return;
    }
    finishPazaak(*_pazaakSession->completedResult());
}

void Game::finishPazaak(PazaakCompletedResult result) {
    if (!_pazaakSession) {
        return;
    }

    std::string continuation(_pazaakSession->continuationScript());
    bool developmentLaunch = _pazaakDevelopmentLaunch;
    int wager = _pazaakSession->wager();
    _lastPazaakResult = result;

    if (_coop && _coop->isClient()) {
        // Co-op Free Mode: a guest's own game; its credits are the host's to settle.
        _coop->clientPazaakFinished(result == PazaakCompletedResult::PlayerWon, wager);
    }
    if (!developmentLaunch && !_pazaakSettlementApplied) {
        // A wager is won onto the party's credits or lost from them, down to
        // none; the change the wager makes, if any, is reported in the status
        // summary.
        if (wager > 0) {
            const int before = _party.gold();
            const int after = result == PazaakCompletedResult::PlayerWon ? before + wager : std::max(before - wager, 0);
            if (after != before) {
                if (after > before) {
                    _party.giveGold(after - before);
                } else {
                    _party.takeGold(before - after);
                }
                submitStatusSummary(StatusSummaryCategory::Credits, after - before);
            }
        }
        _pazaakSettlementApplied = true;
    }

    // Release ownership before external script execution so re-entrant or
    // repeated completion cannot invoke the continuation twice.
    releasePazaakFlow(true);

    if (developmentLaunch) {
        switch (result) {
        case PazaakCompletedResult::PlayerWon:
            _console.printLine("pazaak: development match completed - player won");
            break;
        case PazaakCompletedResult::OpponentWon:
            _console.printLine("pazaak: development match completed - opponent won");
            break;
        case PazaakCompletedResult::PlayerForfeited:
            _console.printLine("pazaak: development match completed - player forfeited");
            break;
        }
    }

    // The end script runs without a caller, whatever became of the opponent.
    if (continuation.empty()) {
        return;
    }
    if (_pazaakContinuationOverride) {
        _pazaakContinuationOverride(continuation, script::kObjectInvalid);
    } else if (_scriptRunner) {
        _scriptRunner->run(continuation, script::kObjectInvalid);
    }
}

Game::Screen Game::safePazaakOriginScreen() const {
    switch (_pazaakOriginScreen) {
    case Screen::PazaakWager:
    case Screen::PazaakSetup:
    case Screen::PazaakBoard:
        return _module ? Screen::InGame : Screen::None;
    case Screen::Conversation:
        // The dialogue may finish after its action script opens Pazaak.
        // Returning to the world cannot strand an ended conversation GUI.
        return _module ? Screen::InGame : Screen::None;
    default:
        return _pazaakOriginScreen;
    }
}

void Game::releasePazaakFlow(bool restoreOrigin) {
    Screen restore = safePazaakOriginScreen();
    _pazaakSession.reset();
    _pazaakWager.reset();
    _pazaakSetup.reset();
    _pazaakBoard.reset();
    _pazaakGUIsReady = false;
    _pazaakDevelopmentLaunch = false;
    _pazaakSelectionPersisted = false;
    _pazaakSettlementApplied = false;
    _pazaakBoxes.clear();
    _pazaakBoxShown = false;
    _pazaakBoxesHeld = false;
    _pazaakTutorial = {};
    _pazaakShowcaseHands = false;
    _pazaakOpponentEventElapsed = 0.0f;
    _pazaakStepWasDue = false;
    if (restoreOrigin) {
        changeScreen(restore);
    }
    _pazaakOriginScreen = Screen::None;
}

void Game::openLevelUp(const std::shared_ptr<Creature> &member) {
    if (_coop && _coop->isClient() && !_coop->clientMayLevelUp()) {
        // Co-op: only the companion's own level, within the host's level.
        return;
    }
    openLevelUpScreen(false, member);
}

bool Game::openLevelUp(bool forced) {
    auto leader = _party.getLeader();
    // A level-up already open is not opened again.
    if (!leader || !leader->isLevelUpPending() || _screen == Screen::CharacterGeneration) {
        return false;
    }
    return openLevelUpScreen(forced);
}

bool Game::openLevelUpScreen(bool forced, const std::shared_ptr<Creature> &member) {
    if (!_charGen) {
        _charGen = tryLoadGUI<CharacterGeneration>();
    }
    if (!_charGen) {
        return false;
    }

    // Asked again for the member a script's forced level-up is open for (the
    // harness `levelup`, the character screen's Auto), the level-up starts
    // over but stays forced: finishing it must still lift the pause it put on
    // and go back to the screen it was opened over. Started over as an
    // ordinary level-up it closed to play and left the game paused.
    auto target = member ? member : _party.getLeader();
    const bool forcedOpen = isForcedLevelUpOpen();
    if (levelUpTakesOverForced(forced, forcedOpen, forcedOpen ? _charGen->levelUpMember().get() : nullptr, target.get())) {
        _charGen->startLevelUp(member, true);
        return true;
    }
    if (forced) {
        _levelUpReturnScreen = _screen;
        _levelUpPaused = !_paused;
        if (_levelUpPaused) {
            setPaused(true);
        }
    }
    setRelativeMouseMode(false);
    setCursorType(CursorType::Default);
    _charGen->startLevelUp(member, forced);
    changeScreen(Screen::CharacterGeneration);
    return true;
}

bool Game::isForcedLevelUpOpen() const {
    return _screen == Screen::CharacterGeneration && _charGen && _charGen->isLevelUpForced();
}

// Finishing a forced level-up resumes play if the level-up paused it; a pause
// the player had put on stays.
void Game::closeLevelUp(bool forced) {
    if (!forced) {
        openInGameMenu(InGameMenuTab::Character);
        return;
    }
    if (_levelUpPaused) {
        _levelUpPaused = false;
        setPaused(false);
    }
    returnToScreen(_levelUpReturnScreen);
}

// A conversation that a script ended under the closing screen, or that went
// with the session, is gone.
void Game::returnToScreen(Screen underneath) {
    const bool conversationGone = underneath == Screen::Conversation && (!_conversation || !_conversation->isRunning());
    if (underneath == Screen::InGame || conversationGone) {
        openInGame();
        return;
    }
    changeScreen(underneath);
}

static constexpr int kLevelUpAvailableStrRef = 1438;
static constexpr char kLevelUpDialogFiredGlobal[] = "000_Level_Dlg_Fired";
static constexpr char kLevelUpDialogScript[] = "k_level_dlg";

void Game::notifyLevelUpAvailable(const Creature &creature, bool newlyAvailable) {
    if (!_party.isMember(creature)) {
        return;
    }
    // Only the controlled creature is told.
    if (&creature != _party.getLeader().get()) {
        return;
    }
    if (newlyAvailable) {
        addFeedbackMessage(kLevelUpAvailableStrRef);
    }
    // TSL introduces levelling up the first time the player character can,
    // while no conversation is under way.
    if (isTSL() && creature.isPlayerCreated() && !_dialogUnderWay) {
        runLevelUpDialogOnce();
    }
}

void Game::notifyLevelUpStillAvailable(const Creature &creature) {
    if (creature.isLevelUpPending()) {
        addFeedbackMessage(kLevelUpAvailableStrRef);
    }
}

void Game::signalPlayerLevelUp(const Creature &creature) {
    if (!_module || !creature.isPC()) {
        return;
    }
    queueScriptEvent(*_module, creature, Event(static_cast<int>(SavedSignalEventType::PlayerLevelUp)));
}

void Game::runLevelUpDialogOnce() {
    if (getGlobalNumber(kLevelUpDialogFiredGlobal) != 0) {
        return;
    }
    setGlobalNumber(kLevelUpDialogFiredGlobal, 1);
    _scriptRunner->run(kLevelUpDialogScript);
}

/** The name character generation loads under. */
static constexpr char kClassSelectionLoadScreen[] = "classsel";

void Game::startCharacterGeneration() {
    resetGame();
    if (!_charGen) {
        _charGen = tryLoadGUI<CharacterGeneration>();
    }
    if (!_charGen) {
        return;
    }
    // Character generation loads as the class selection does, and every new
    // character starts from a new class selection.
    // TSL's character generation plays its loading screen's music throughout;
    // KotOR's plays its menu music once the panel is up.
    if (isTSL()) {
        setLoadMusicForModule(kClassSelectionLoadScreen);
    }
    withLoadingScreen(kClassSelectionLoadScreen, [this]() {
        _charGen->startCreation();
        _loadScreen->setProgress(100);
        render();
        if (!isTSL()) {
            playMusic(_charGen->musicResRef());
        }
        changeScreen(Screen::CharacterGeneration);
    });
}

bool Game::startDialog(const std::shared_ptr<Object> &owner, const std::string &resRef,
                       GlobalFade::DialogTicket admission, const std::shared_ptr<Object> &listener,
                       const std::function<void()> &prepareParticipants) {
    if (_captureHUDPresentation) {
        return false;
    }
    if (admission && !_globalFade.isCurrentDialog(admission)) {
        return false;
    }
    if (_coop && _coop->holdConversation(owner, resRef, admission)) {
        // Co-op host: a module's opening conversation waits for guests still
        // loading the module; the session starts it when they are in.
        return true;
    }
    std::shared_ptr<resource::Dialog> dialog;
    try {
        if (_services.resource.gffs.get(resRef, ResType::Dlg)) {
            dialog = _services.resource.dialogs.get(resRef);
        }
    } catch (const std::exception &e) {
        warn("Game: conversation load failed: " + resRef + ": " + e.what());
        _globalFade.finishDialog(admission);
        setDialogUnderWay(false);
        return false;
    }
    if (!dialog) {
        warn("Game: conversation not found or invalid: " + resRef);
        _globalFade.finishDialog(admission);
        setDialogUnderWay(false);
        return false;
    }

    _lastConversation = resRef;
    bool computerConversation = dialog->conversationType == ConversationType::Computer;
    auto conversation = computerConversation ? _computer.get() : static_cast<Conversation *>(_dialog.get());
    if (!conversation) {
        _globalFade.finishDialog(admission);
        setDialogUnderWay(false);
        return false;
    }

    _dialogUnderWay = true;

    // Starting a conversation other than a computer's also quietly ends the
    // stealth of the controlled creature and the party members, a one-liner's
    // as well.
    // Computers are a mundane task (TLK 38064). Ours: the fork's stealth
    // ends through endStealthForConversation.
    if (!computerConversation && (!isTSL() || !_keepStealthInDialog)) {
        endStealthForConversation();
    }
    _conversation = conversation;
    _conversation->setAutoSkip(&_conversationAutoSkip);
    // Play turns to the conversation only once it opens. A one-liner is
    // barked over play, which goes on: the player keeps moving and the screen
    // stays as it is.
    _conversation->start(dialog, owner, std::move(admission), listener, [this, &prepareParticipants]() {
        if (prepareParticipants) {
            prepareParticipants();
        }
        stopMovement();
        setRelativeMouseMode(false);
        setCursorType(CursorType::Default);
        // A bark from before is over once a conversation opens.
        clearBarkBubble();
        changeScreen(Screen::Conversation);
    });
    return true;
}

static constexpr int kConversationEventNumber = static_cast<int>(SavedSignalEventType::Conversation);

// The request carries -1 for its count and pattern number, its privacy and
// start range, and the dialog it names.
void Game::requestConversation(const Object &speaker, Object &target, const std::string &resRef,
                               bool privateConversation, bool ignoreStartRange,
                               GlobalFade::DialogTicket admission) {
    dropConversationRequest();
    if (!target.hearsConversationEvents()) {
        // Co-op fork: its event would never reach it (a waypoint, a trigger,
        // an item), so nothing would answer: the request is refused, and the
        // conversation it raised is no longer under way.
        warn("Game: a request to talk to " + target.tag() + ", which hears no conversation event, is refused");
        _globalFade.finishDialog(admission);
        if (!isConversationActive() && !(_coop && _coop->conversationHeld())) {
            setDialogUnderWay(false);
        }
        return;
    }
    _conversationRequest = std::move(admission);
    _conversationRequestTarget = target.id();
    _conversationRequestSeconds = 0.0f;
    queueScriptEvent(target, speaker,
                     Event(kConversationEventNumber, {-1, -1, privateConversation ? 1 : 0, ignoreStartRange ? 1 : 0},
                           {}, {resRef}, {}));
}

void Game::dropConversationRequest() {
    _globalFade.finishDialog(_conversationRequest);
    _conversationRequest.reset();
    _conversationRequestTarget = script::kObjectInvalid;
    _conversationRequestSeconds = 0.0f;
}

// Co-op fork: the click that asked for the conversation shut the player's
// clicks off (Module::onCreatureClick), and only a conversation that begins,
// or a script's ResetDialogState, opened them again. A conversation script
// that answers with neither (co-op: a guest's companion whose generic script
// did not run; it held every later click of the host's for good) leaves no
// conversation under way. One the script queued for later still begins: a
// BeginConversation with no conversation under way needs no request.
void Game::releaseUnansweredConversationRequest(const Object &target) {
    if (!isConversationRequestedOf(target.id())) {
        return;
    }
    // The request is done either way; it no longer waits, nor holds the
    // host's clicks (updateDialogLocks). The conversation under way stays
    // with one that runs, or one co-op holds for loading players.
    dropConversationRequest();
    _conversationRequestAdmitted = false;
    if (!isConversationActive() && !(_coop && _coop->conversationHeld())) {
        setDialogUnderWay(false);
    }
}

// Co-op fork: how long the conversation under way, or the player's input shut
// off, may go with no owner before updateDialogLocks lets it go.
static constexpr float kDialogLockGraceSeconds = 5.0f;
// Co-op fork: how long, in seconds of play, a request to talk may wait on its
// answer. Its event is delivered on the next tick the world runs; a request
// still waiting long after was lost on the way.
static constexpr float kConversationRequestSeconds = 5.0f;

void Game::updateDialogLocks(float dt) {
    if (!_module || !_module->area()) {
        _ownerlessDialogSeconds = 0.0f;
        _ownerlessInputBlockSeconds = 0.0f;
        return;
    }
    Area &area = *_module->area();
    const bool held = _coop && _coop->conversationHeld();
    // A request to talk reaches its target as a conversation event; one whose
    // target was destroyed, or left the area, before the event ran never
    // reaches it, and kept its admission and the clicks shut for good.
    if (_conversationRequestTarget != script::kObjectInvalid) {
        auto target = getObjectById(_conversationRequestTarget);
        if (!target || !target->isRuntimeLive() || !area.isObjectResident(*target)) {
            warn(str(boost::format("Game: the request to talk to %s (id %u) lost its target before it answered; let go") %
                     (target ? target->tag() : std::string("a destroyed object")) % _conversationRequestTarget));
            dropConversationRequest();
            _conversationRequestAdmitted = false;
            if (!isConversationActive() && !held) {
                setDialogUnderWay(false);
            }
            ++_dialogLockReleases;
        } else if (!holdsWorld() && !_movie) {
            _conversationRequestSeconds += dt;
            if (_conversationRequestSeconds >= kConversationRequestSeconds) {
                warn(str(boost::format("Game: the request to talk to %s (id %u) went unanswered for %.1f s; let go") %
                         target->tag() % _conversationRequestTarget % _conversationRequestSeconds));
                dropConversationRequest();
                _conversationRequestAdmitted = false;
                if (!isConversationActive() && !held) {
                    setDialogUnderWay(false);
                }
                ++_dialogLockReleases;
            }
        }
    }
    // An admission whose holder went without finishing it (a creature walking
    // up to talk, destroyed on the way: GlobalFade::update) leaves the
    // conversation it raised under way with nothing to start it.
    const bool requestWaiting = _conversationRequestTarget != script::kObjectInvalid;
    if (_globalFade.takeAbandonedDialog() && _dialogUnderWay && !isConversationActive() && !held && !requestWaiting &&
        !_globalFade.dialogPending()) {
        warn("Game: the admission of the conversation under way died with its holder; the conversation is no longer under way");
        setDialogUnderWay(false);
        ++_dialogLockReleases;
    }
    // Backstop. Every conversation under way has an owner that ends it: one
    // running, an admission held (a walk to talk, a hand-off, an opening
    // conversation), a request waiting on its answer, or a co-op conversation
    // held for loading guests. None for the grace is a path the precise
    // releases above missed: say so loudly.
    const bool dialogOwned = isConversationActive() || _globalFade.dialogPending() || requestWaiting || held;
    _ownerlessDialogSeconds = _dialogUnderWay && !dialogOwned ? _ownerlessDialogSeconds + dt : 0.0f;
    if (_ownerlessDialogSeconds >= kDialogLockGraceSeconds) {
        warn(str(boost::format("Game: DIALOG LOCK: a conversation was under way with no owner for %.1f s; released") %
                 _ownerlessDialogSeconds));
        _ownerlessDialogSeconds = 0.0f;
        setDialogUnderWay(false);
        ++_dialogLockReleases;
    }
    // The player's input is shut off by an area transition under way, or by
    // a hand-off's fade (which holds its admission).
    const bool inputOwned = area.transitionPending() || _globalFade.dialogPending() || isConversationActive();
    _ownerlessInputBlockSeconds = _playerInputBlocked && !inputOwned ? _ownerlessInputBlockSeconds + dt : 0.0f;
    if (_ownerlessInputBlockSeconds >= kDialogLockGraceSeconds) {
        warn(str(boost::format("Game: INPUT LOCK: the player's input was shut off with no owner for %.1f s; released") %
                 _ownerlessInputBlockSeconds));
        _ownerlessInputBlockSeconds = 0.0f;
        _playerInputBlocked = false;
        ++_dialogLockReleases;
    }
}

bool Game::beginConversation(const std::shared_ptr<Object> &self, std::string resRef, std::shared_ptr<Object> target) {
    const bool requested = _conversationRequestAdmitted;
    _conversationRequestAdmitted = false;
    auto admission = std::move(_conversationRequest);
    _conversationRequest.reset();
    _conversationRequestTarget = script::kObjectInvalid;
    if (self && (!_dialogUnderWay || requested)) {
        if (!target) {
            target = getObjectById(self->lastSpeaker());
        }
    } else {
        target.reset();
    }
    bool started = false;
    if (target) {
        // Once the conversation opens, each of the two stops what it was
        // doing, unless it is the player's, and shows its pause; a one-liner
        // leaves both as they were. Each faces as it did should nothing start.
        const auto player = _party.getLeader();
        std::vector<std::pair<std::shared_ptr<Creature>, float>> facings;
        for (const auto &object : {target, self}) {
            if (auto creature = std::dynamic_pointer_cast<Creature>(object)) {
                facings.emplace_back(creature, creature->getFacing());
            }
        }
        auto prepareParticipants = [&facings, &player]() {
            for (const auto &[creature, facing] : facings) {
                if (creature != player) {
                    creature->clearAllActions(true);
                }
                creature->showDialogPause();
            }
        };
        if (resRef.empty()) {
            resRef = self->lastConversation();
        }
        // The player's partner owns the conversation, and so does the one a
        // party member speaks to.
        auto selfCreature = std::dynamic_pointer_cast<Creature>(self);
        const bool selfListens = target != player &&
                                 (self == player || (selfCreature && _party.isMember(*selfCreature)));
        const auto &owner = selfListens ? target : self;
        const auto &listener = selfListens ? self : target;
        const std::string dialog = resRef.empty() ? owner->conversation() : resRef;
        started = !dialog.empty() && startDialog(owner, dialog, admission, listener, prepareParticipants);
        if (!started) {
            for (auto &[creature, facing] : facings) {
                creature->dropOrientationLock();
                creature->setFacing(facing);
            }
        }
    }
    if (!started) {
        _globalFade.finishDialog(admission);
        setDialogUnderWay(false);
    }
    return started;
}

void Game::endConversationStealth(const std::shared_ptr<Object> &owner, const std::shared_ptr<Object> &listener) {
    if (isTSL() && _keepStealthInDialog) {
        return;
    }
    for (const auto &object : {listener, owner}) {
        if (auto creature = std::dynamic_pointer_cast<Creature>(object)) {
            creature->setStealthMode(false, true);
        }
    }
}

void Game::resumeConversation() {
    if (!_conversation || !isConversationActive()) {
        return;
    }
    _conversation->resume();
}

// Conversations are paused and resumed by callers that are still standing.
static bool canHoldConversation(Party &party, Object &caller) {
    if (caller.isDead()) {
        return false;
    }
    auto *creature = dyn_cast<Creature>(&caller);
    return !creature || !party.isMember(*creature) || creature->currentHitPoints() > 0;
}

void Game::pauseConversationBy(Object &caller) {
    if (!_conversation || !isConversationActive() || !canHoldConversation(_party, caller)) {
        return;
    }
    _conversation->pause(getObjectById(caller.id()));
    if (auto *creature = dyn_cast<Creature>(&caller)) {
        creature->setConversationPaused(true);
    }
}

void Game::resumeConversationBy(Object &caller) {
    if (!canHoldConversation(_party, caller)) {
        return;
    }
    resumeConversation();
    if (auto *creature = dyn_cast<Creature>(&caller)) {
        creature->setConversationPaused(false);
        creature->setStealthMode(false);
    }
}

void Game::releaseConversationPauseBy(Object &caller) {
    auto *creature = dyn_cast<Creature>(&caller);
    if (creature && !creature->isConversationPaused()) {
        return;
    }
    resumeConversation();
    if (creature) {
        creature->setConversationPaused(false);
    }
}

void Game::stopConversationParticipation(const Object &object) {
    if (!_conversation || !isConversationActive()) {
        return;
    }
    _conversation->stopParticipant(object);
}

void Game::showConversationPlacedCamera(int cameraId) {
    if (!_conversation || !isConversationActive()) {
        return;
    }
    _conversation->showPlacedCamera(cameraId);
}

void Game::pauseConversation() {
    if (!_conversation || !isConversationActive()) {
        return;
    }
    _conversation->pause();
}

void Game::loadInGameMenus() {
    if (!_hud) {
        _hud = tryLoadGUI<HUD>();
    }
    if (!_inGame) {
        _inGame = tryLoadGUI<InGameMenu>();
    }
    if (!_dialog) {
        _dialog = tryLoadGUI<DialogGUI>();
    }
    if (!_computer) {
        _computer = tryLoadGUI<ComputerGUI>();
    }
    // Conversation timing runs on the fixed simulation tick (updateSimulation).
    for (Conversation *conversation : {static_cast<Conversation *>(_dialog.get()), static_cast<Conversation *>(_computer.get())}) {
        if (conversation) {
            conversation->setFixedStepTiming(true);
        }
    }
    if (!_container) {
        _container = tryLoadGUI<ContainerGUI>();
    }
    if (!_storeGUI) {
        _storeGUI = tryLoadGUI<StoreGUI>();
    }
    if (!_partySelect) {
        _partySelect = tryLoadGUI<PartySelection>();
    }
}

int Game::inventoryMenuCharacter() const {
    return _screen == Screen::InGameMenu && _inGame ? _inGame->inventoryCharacter() : -1;
}

int Game::subScreenId() const {
    return _screen == Screen::InGameMenu && _inGame ? game::subScreenId(_inGame->activeTab()) : 0;
}

void Game::finishPostDialogCharacterSwitch() {
    if (_postDialogCharacterSwitch.empty()) {
        return;
    }
    auto companion = _postDialogCharacterSwitch.resolve();
    _postDialogCharacterSwitch.reset();
    // While the party selection is open, the lead stays where it is and the
    // hand-back is dropped.
    if (_screen == Screen::PartySelection) {
        return;
    }
    // Host Co-op: the lead never goes back to a companion the host may not
    // lead, the guest's partner or one a guest plays (Party::canPlayerLead).
    // Story Mode let the host's leader become a guest's companion this way;
    // the PC keeps the lead instead (issue #245).
    if (companion && _coop && _coop->isHost() && !_party.canPlayerLead(*companion)) {
        return;
    }
    // The lead passes to the next member, one step at a time, until the
    // companion leads; each step is a leader change of its own. A companion
    // that is gone never leads, so the lead goes once round the party.
    for (int step = 0; step < _party.getSize() && _party.getLeader() != companion; ++step) {
        _party.switchLeader(false);
    }
}

// Co-op fork: the multipliers ChangeItemCost sets are the party's, saved
// with it (PT_COST_MULT_LIST, as K2 saves them).
float Game::baseItemCostMultiplier(int baseItem) const {
    return _party.itemCostMultiplier(baseItem);
}

void Game::setBaseItemCostMultiplier(int baseItem, float multiplier) {
    _party.setItemCostMultiplier(baseItem, multiplier);
}

// A station opening over a screen leaves that screen as it was, as a panel
// added over it does: the in-game menu keeps its tab and sub-screen, and an
// open message box or tutorial window stays up. Its close returns to the
// screen the same way (closeStation).
void Game::changeScreen(Screen screen) {
    if (_coop && _coop->pairedMode() && _screen == Screen::InGame && screen != Screen::InGame) {
        stopMovement();
    }
    // In TSL a screen opening over play ends a mouse look the right button
    // toggled on; the Mouse Look option holds.
    if (isTSL() && screen != _screen && screen != Screen::InGame) {
        _mouseLookHeld = false;
    }
    if (isStationScreen(screen)) {
        _screen = screen;
        return;
    }
    if (_screen == Screen::InGameMenu && screen != Screen::InGameMenu && _inGame) {
        _inGame->leaveTab(InGameMenuTab::None);
    }
    auto gui = getScreenGUI();
    if (gui) {
        gui->clearSelection();
    }
    if (_confirmPopup) {
        _confirmPopup->hide();
    }
    if (_datapadBox) {
        _datapadBox->hide();
    }
    _pendingDatapads.clear();
    releaseMessageBoxPause();
    if (_tutorial) {
        _tutorialPopup->hide();
        finishTutorialWindow(false);
    }
    _screen = screen;
    if (auto opened = getScreenGUI()) {
        opened->hoverOnOpening(pointerPosition());
    }
}

GameGUI *Game::getScreenGUI() const {
    return guiForScreen(_screen);
}

bool Game::wantsTextInput() const {
    auto gui = getScreenGUI();
    return gui && gui->wantsTextInput();
}

GameGUI *Game::guiForScreen(Screen screen) const {
    switch (screen) {
    case Screen::Death:
        return isTSL() ? static_cast<GameGUI *>(_deathDisplay.get()) : static_cast<GameGUI *>(_deathMessage.get());
    case Screen::MainMenu:
        return _mainMenu.get();
    case Screen::Options:
        return _mainMenuOptions.get();
    case Screen::Loading:
        return _loadScreen.get();
    case Screen::CharacterGeneration:
        return _charGen.get();
    case Screen::InGame:
        return _cameraType == game::CameraType::ThirdPerson ? _hud.get() : nullptr;
    case Screen::InGameMenu:
        return _inGame.get();
    case Screen::Conversation:
        return _conversation;
    case Screen::Container:
        return _container.get();
    case Screen::Store:
        return _storeGUI.get();
    case Screen::PartySelection:
        return _partySelect.get();
    case Screen::SaveLoad:
        return _saveLoad.get();
    case Screen::GalaxyMap:
        return _galaxyMap.get();
    case Screen::UpgradeSelection:
        return _upgradeSelection.get();
    case Screen::LabStation:
        return _labStation.get();
    case Screen::SwoopRace:
        return nullptr; // race skeleton has no HUD yet
    case Screen::PazaakWager:
        return _pazaakWager.get();
    case Screen::PazaakSetup:
        return _pazaakSetup.get();
    case Screen::PazaakBoard:
        return _pazaakBoard.get();
    case Screen::Turret:
        return nullptr; // the turret HUD is part of the player model set
    case Screen::Upgrade:
        return _upgrade.get();
    case Screen::Credits:
        return _credits.get();
    default:
        return nullptr;
    }
}

void Game::setBarkBubbleText(std::string text, float duration, uint32_t speaker, bool ignoresDistance) {
    if (_coop && _coop->isHost()) {
        // Co-op: the host's barks show on every player's screen.
        _coop->onBark(text, duration);
    }
    if (_hud) {
        _hud->barkBubble().setBarkText(text, duration, speaker, ignoresDistance);
    }
}

// Local only: every player's screen clears its own as its module loads or a
// conversation opens there; a co-op guest's opens with the host's.
void Game::clearBarkBubble() {
    if (_hud && _hud->hasBarkBubble()) {
        _hud->barkBubble().setBarkText("", 0.0f);
    }
}

bool Game::isBarkBubbleShown() const {
    return _hud && _hud->hasBarkBubble() && _hud->barkBubble().isBarking();
}

void Game::setBarkBubblePlace(int x, int y) {
    if (_hud) {
        _hud->barkBubble().setPlace(x, y);
    }
}

void Game::bark(Object &speaker, int strRef) {
    const std::string text = getInterfaceText(strRef);
    if (_coop) info(LogChannel::Global, "Co-op bark: speaker=%s#%u strref=%d", speaker.tag(), speaker.id(), strRef);
    setBarkBubbleText(text, Conversation::spokenLineSeconds(text), speaker.id());
    playBarkSound(speaker, _services.resource.strings.getSound(strRef));
}

void Game::bark(int strRef) {
    if (_coop) info(LogChannel::Global, "Co-op bark: no speaker strref=%d", strRef);
    const std::string text = getInterfaceText(strRef);
    setBarkBubbleText(text, Conversation::spokenLineSeconds(text));
    startBarkVoice(_services.resource.strings.getSound(strRef), std::nullopt);
}

void Game::startBarkVoice(const std::string &sound, std::optional<glm::vec3> position) {
    if (_barkVoice) {
        _barkVoice->stop();
    }
    auto clip = _services.resource.audioClips.get(sound);
    _barkVoice = clip ? _services.audio.mixer.play(std::move(clip), AudioType::Voice, kBarkSoundGroup, 1.0f, false, position)
                      : nullptr;
}

void Game::playBarkSound(Object &speaker, const std::string &sound) {
    startBarkVoice(sound, speaker.position());
    if (auto *creature = dyn_cast<Creature>(&speaker)) {
        if (auto lip = _services.resource.lips.get(sound)) {
            creature->talkOnce(lip);
        }
    }
}

void Game::addFeedbackMessage(int strRef, const std::map<int, std::string> &tokens) {
    auto text = getFeedbackText(strRef, tokens);
    // An empty line is not written.
    if (text.empty()) {
        return;
    }
    _messageLog.add(MessageLog::kFeedbackMessageType, MessageLog::Style::Normal, std::move(text));
}

void Game::presentCombatMessage(int strref) {
    if (_hud) {
        _hud->setCombatMessage(strref);
    }
}

void Game::cancelPartyItemTarget() {
    if (_hud) {
        _hud->cancelPartyItemTarget();
    }
}

void Game::submitStatusSummary(
    StatusSummaryCategory category,
    int amount,
    std::vector<std::string> items) {

    // A suppressed report leaves no trace; the summary option decides at
    // presentation.
    _statusSummary.submit(category, amount, std::move(items));
}

void Game::finishStatusSummaryCycle() {
    static constexpr char kAlignmentMovieScript[] = "k_align_movie";
    if (!isTSL()) {
        return;
    }
    _scriptRunner->run(kAlignmentMovieScript);
    const auto &player = *_party.player();
    if (player.isPlayerCreated() && player.isLevelUpPending()) {
        runLevelUpDialogOnce();
    }
}

void Game::awardPlotXP(const std::string &plotName, int percentage) {
    if (plotName.empty() || percentage == 0) {
        return;
    }
    int baseXP = _journal.plotXP(plotName);
    if (baseXP == 0) {
        return;
    }
    int amount = static_cast<int>((static_cast<int64_t>(baseXP) * percentage) / 100);
    _party.awardXP(amount, XPSource::Plot);
}

void Game::awardPlotXPByIndex(int plotIndex, float fraction) {
    if (plotIndex < 0 || fraction == 0.0f) {
        return;
    }
    int baseXP = _journal.plotXP(plotIndex);
    if (baseXP == 0) {
        return;
    }
    int amount = static_cast<int>(baseXP * fraction);
    _party.awardXP(amount, XPSource::Plot);
}

void Game::registerCutsceneAuditCommand() {
    _console.registerCommand("cutsceneaudit", "cutsceneaudit on|off|stats: report visible scripted jumps in conversations", [this](const ConsoleArgs &args) {
        auto &audit = _cutsceneAudit;
        auto mode = args[1];
        if (mode && *mode == "on") {
            audit = CutsceneAudit();
            audit.enabled = true;
            if (auto dir = args[2]) {
                audit.captureDir = std::string(*dir);
            }
        } else if (mode && *mode == "off") {
            audit.enabled = false;
            audit.pending.clear();
        }
        _console.printLine(str(boost::format("{\"enabled\":%s,\"jumps\":%d,\"cut\":%d,\"fade\":%d,\"offscreen\":%d,\"visible\":%d}") %
                               (audit.enabled ? "true" : "false") % audit.jumps % audit.hiddenByCut % audit.hiddenByFade %
                               audit.offscreen % audit.visible));
    });
}

void Game::noteScriptedJump(const Object &actor, const glm::vec3 &from, const glm::vec3 &to) {
    if (!_cutsceneAudit.enabled || _screen != Screen::Conversation) {
        return;
    }
    CutsceneAudit::Jump jump;
    jump.tick = _tickCount;
    jump.tag = actor.tag();
    jump.from = from;
    jump.to = to;
    _cutsceneAudit.pending.push_back(std::move(jump));
}

void Game::auditCutsceneFrame() {
    // Presentation only: reads the camera that is about to render and the
    // jumps since the last frame; changes nothing.
    auto &audit = _cutsceneAudit;
    if (!audit.enabled) {
        return;
    }
    Camera *camera = getActiveCamera();
    if (!camera || !camera->sceneNode()) {
        audit.pending.clear();
        audit.havePose = false;
        return;
    }
    const glm::mat4 &transform = camera->sceneNode()->absoluteTransform();
    glm::vec3 eye(transform[3]);
    glm::vec3 forward(-glm::vec3(transform[2]));
    if (glm::dot(forward, forward) > 0.0f) {
        forward = glm::normalize(forward);
    }
    int cameraId = 0;
    if (_screen == Screen::Conversation && _conversation) {
        _conversation->getCamera(cameraId);
    }
    int type = static_cast<int>(_cameraType);
    static const float kCutCos = std::cos(glm::radians(25.0f));
    static const float kViewCos = std::cos(glm::radians(50.0f));
    bool cut = !audit.havePose || type != audit.cameraType || cameraId != audit.cameraId ||
               glm::distance(eye, audit.eye) > 1.0f || glm::dot(forward, audit.forward) < kCutCos;
    float fade = _globalFade.renderOpacity(tickAlpha());
    auto seen = [](glm::vec3 point, const glm::vec3 &from, const glm::vec3 &dir) {
        point.z += 1.0f;
        glm::vec3 d(point - from);
        float length = glm::length(d);
        if (length < 0.1f) {
            return true;
        }
        return length < 40.0f && glm::dot(d / length, dir) > kViewCos;
    };
    for (const auto &jump : audit.pending) {
        if (glm::distance(jump.from, jump.to) < 0.5f) {
            continue; // a jump on the spot shows nothing
        }
        ++audit.jumps;
        bool fromSeen = audit.havePose && seen(jump.from, audit.eye, audit.forward);
        bool toSeen = seen(jump.to, eye, forward);
        const char *verdict;
        if (fade >= 0.75f) {
            verdict = "hidden-fade";
            ++audit.hiddenByFade;
        } else if (cut) {
            verdict = "hidden-cut";
            ++audit.hiddenByCut;
        } else if (!fromSeen && !toSeen) {
            verdict = "offscreen";
            ++audit.offscreen;
        } else {
            verdict = "VISIBLE";
            ++audit.visible;
            if (!audit.captureDir.empty() && !audit.pendingCapture) {
                audit.pendingCapture = str(boost::format("%s/visible_%06u_%s.tga") % audit.captureDir % jump.tick % jump.tag);
            }
        }
        std::string where;
        if (_screen == Screen::Conversation && _conversation) {
            auto state = _conversation->inspectionState();
            if (state.dialog) {
                where = state.dialog->resRef;
                const auto &entries = state.dialog->entries;
                if (state.entry && !entries.empty() && state.entry >= entries.data() && state.entry < entries.data() + entries.size()) {
                    where += str(boost::format(" E%d") % (state.entry - entries.data()));
                }
            }
        }
        info(LogChannel::Global, "Cutscene audit: tick %u jump %s %s (%.1f, %.1f) -> (%.1f, %.1f) in %s, camera %d/%d%s, fade %.2f",
             jump.tick, jump.tag, verdict, jump.from.x, jump.from.y, jump.to.x, jump.to.y, where, type,
             cameraId, (cut ? " cut" : ""), fade);
    }
    audit.pending.clear();
    audit.havePose = true;
    audit.cameraType = type;
    audit.cameraId = cameraId;
    audit.eye = eye;
    audit.forward = forward;
}

bool Game::setDialogPlaceableCamera(int cameraId) {
    debug(LogChannel::Conversation, "Cutscene: tick %u placeable camera %d (conversation %s)", _tickCount, cameraId,
          (isConversationActive() ? "active" : "inactive"));
    if (!isConversationActive() || !_conversation || !_module || !_module->area()) {
        return false;
    }
    bool found = false;
    for (const auto &object : _module->area()->objects()) {
        if (object->type() != ObjectType::Camera) {
            continue;
        }
        if (static_cast<const Camera &>(*object).cameraId() == cameraId) {
            found = true;
            break;
        }
    }
    if (!found) {
        return false;
    }
    _conversation->setPlaceableCamera(cameraId);
    return true;
}

void Game::resetDialogState() {
    if (isConversationActive()) {
        return;
    }
    _globalFade.releaseDialogHold();
}

void Game::showMessageBox(const std::string &text) {
    if (text.empty()) {
        return;
    }
    if (!_confirmPopup) {
        _confirmPopup = tryLoadGUI<ConfirmPopup>();
    }
    if (_confirmPopup) {
        _confirmPopup->show(text);
    }
}

std::string tutorialKeyText(std::string text) {
    // The tutorial strings name keys by binding ("<ActionLeft>", "<MGActionRight>"),
    // which the retail game fills in from its key map. These are this engine's keys:
    // movement on W/A/S/D, and the minigames steer with A/D (or the arrows).
    static const std::pair<const char *, const char *> kKeys[] = {
        {"<ActionUp>", "W"}, {"<ActionDown>", "S"}, {"<ActionLeft>", "A"}, {"<ActionRight>", "D"},
        {"<MGActionUp>", "W"}, {"<MGActionDown>", "S"}, {"<MGActionLeft>", "A"}, {"<MGActionRight>", "D"}};
    for (const auto &[token, key] : kKeys) {
        boost::replace_all(text, token, key);
    }
    return text;
}

bool Game::showTutorialWindow(int window) {
    if (!tutorialWindowsEnabled() || coopHoldsUpstreamPauses(*this) || window < 0 || wasTutorialWindowShown(window)) {
        return false;
    }
    std::shared_ptr<TwoDA> table(_services.resource.twoDas.get("tutorial"));
    if (!table) {
        return false;
    }
    // nWindow is a TUTORIAL_WINDOW_* constant of nwscript.nss, not a row: the
    // constants name rows of tutorial.2da by label (the swoop race's 0 is the
    // Start_Swoop_Race row, 9). Any other number is taken as a row.
    int row = window;
    static const char *kWindowLabels[] = {"Start_Swoop_Race", "Return_To_Base", "Movement_Keys"};
    if (window < static_cast<int>(std::size(kWindowLabels))) {
        row = -1;
        for (int r = 0; r < table->getRowCount(); ++r) {
            if (boost::iequals(table->getString(r, "label"), kWindowLabels[window])) {
                row = r;
                break;
            }
        }
    }
    if (row < 0 || row >= table->getRowCount()) {
        return false;
    }
    int strref = table->getInt(row, "message0", -1);
    if (strref < 0) {
        return false;
    }
    std::string text(tutorialKeyText(_services.resource.strings.getText(strref)));
    if (text.empty()) {
        return false;
    }
    _tutorialWindowsShown.insert(window);
    info(LogChannel::Global, "Tutorial window %d: %s", window, table->getString(row, "label"));
    if (!_confirmPopup) {
        _confirmPopup = tryLoadGUI<ConfirmPopup>();
    }
    if (_confirmPopup) {
        _confirmPopup->show(text);
    }
    return true;
}

void Game::onModuleSelected(const std::string &module) {
    _mainMenu->onModuleSelected(module);
}

void Game::renderHUD() {
    _hud->render();
}

CameraType Game::getConversationCamera(int &cameraId) const {
    return _conversation->getCamera(cameraId);
}

void Game::updateImGui(float dt) {
    ImGui::ShowDemoWindow(&_showImGui);
}

// Sharing logs with the host (cooplogshare.h, docs/COOP.md)

std::filesystem::path Game::coopLogConsentPath() const {
    const auto &config = _options.game.configurationPath;
    return config.empty() ? std::filesystem::path(kCoopLogConsentFileName) : config.parent_path() / kCoopLogConsentFileName;
}

void Game::enableCoopLogPrompt() {
    _coopLogPromptAllowed = true;
    _coopLogPrompt = _coopLogConsent.askAtStart;
    _coopLogPromptDontAsk = false;
}

void Game::answerCoopLogPrompt(bool share) {
    _coopLogConsent.share = share;
    _coopLogConsent.askAtStart = !_coopLogPromptDontAsk;
    _coopLogPrompt = false;
    if (!saveCoopLogConsent(coopLogConsentPath(), _coopLogConsent)) {
        warn("Co-op: could not save the log-sharing answer to " + coopLogConsentPath().string());
    }
    info(std::string("Co-op: log sharing ") + (share ? "on" : "off") + (_coopLogConsent.askAtStart ? "; asked again at the next start" : "; not asked again"));
}

void Game::updateCoopLogPrompt() {
    // Opt-in, asked up front: a modal over the main menu at each start until
    // the player ticks "Don't show this again". Only a game with a window
    // asks (the engine's enableCoopLogPrompt), and only out of a movie.
    if (!_coopLogPrompt || !_coopLogPromptAllowed || _movie) {
        return;
    }
    static constexpr char kTitle[] = "Help fix Bonds of the Force###coop_log_share";
    if (!ImGui::IsPopupOpen(kTitle)) {
        ImGui::OpenPopup(kTitle);
    }
    const ImGuiIO &io = ImGui::GetIO();
    ImGui::SetNextWindowPos(ImVec2(io.DisplaySize.x * 0.5f, io.DisplaySize.y * 0.5f), ImGuiCond_Always, ImVec2(0.5f, 0.5f));
    ImGui::SetNextWindowSize(ImVec2(std::min(io.DisplaySize.x - 32.0f, 760.0f), 0.0f), ImGuiCond_Always);
    // A fixed width with the height fitted to the text (0): an auto-resizing
    // window would wrap its text to its own, ever narrower, width.
    constexpr ImGuiWindowFlags kFlags = ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoCollapse |
                                        ImGuiWindowFlags_NoSavedSettings;
    if (!ImGui::BeginPopupModal(kTitle, nullptr, kFlags)) {
        return;
    }
    ImGui::TextWrapped("Share your game log with the host when you play co-op?");
    ImGui::Spacing();
    ImGui::TextWrapped("Bonds of the Force is still in development. When you join someone's co-op game, your game can send "
                       "its log to that host, so crashes and bugs can be found and fixed.");
    ImGui::Spacing();
    ImGui::Bullet();
    ImGui::TextWrapped("What is sent: this game's log (engine.log) as it is written, and your previous run's log "
                       "(engine.prev.log). They hold game events, warnings, errors, crash reports and connection details.");
    ImGui::Bullet();
    ImGui::TextWrapped("Your user name and home folder are removed first. Chat, saves and your files are never sent.");
    ImGui::Bullet();
    ImGui::TextWrapped("It only goes to the host of a game you join, while you play. When you host, players who agreed "
                       "send theirs to you, into the coop-logs folder beside the game.");
    ImGui::Bullet();
    ImGui::TextWrapped("Change your mind any time: coopsharelogs 1, 0 or ask in the console.");
    ImGui::Spacing();
    ImGui::TextDisabled("Right now: %s", _coopLogConsent.share ? "your log is shared" : "your log is not shared");
    ImGui::Separator();
    ImGui::Checkbox("Don't show this again", &_coopLogPromptDontAsk);
    ImGui::Spacing();
    bool answered = false;
    if (ImGui::Button("Share my log", ImVec2(220.0f, 0.0f))) {
        answerCoopLogPrompt(true);
        answered = true;
    }
    ImGui::SameLine();
    if (ImGui::Button("Don't share", ImVec2(220.0f, 0.0f))) {
        answerCoopLogPrompt(false);
        answered = true;
    }
    if (answered) {
        ImGui::CloseCurrentPopup();
    }
    ImGui::EndPopup();
}

std::shared_ptr<Object> Game::getConsoleTargetObject() {
    auto object = getConsoleArea()->selectedObject();
    if (!object) {
        object = party().getLeader();
    }
    if (object) {
        return object;
    }
    throw std::runtime_error("No object is selected");
}

std::shared_ptr<Creature> Game::getConsoleTargetCreature() {
    if (auto object = getConsoleArea()->selectedObject()) {
        if (auto creature = dyn_cast<Creature>(object)) {
            return creature;
        }
        throw std::runtime_error("Selected object must be a creature");
    }

    return getConsoleLeader();
}

std::shared_ptr<Creature> Game::getConsoleLeader() {
    if (std::shared_ptr<Creature> leader = _party.getLeader()) {
        return leader;
    }
    throw std::runtime_error("No party leader");
}

// An unknown code is rejected, since an item without a template arrives blank.
// So is a size the base item does not stack to, since an item stores its size
// unchecked.
void Game::addConsoleItem(const std::shared_ptr<Object> &receiver, const std::string &resRef, int stackSize) {
    if (!_services.resource.gffs.get(resRef, ResType::Uti)) {
        throw std::runtime_error("Unknown item: " + resRef);
    }
    auto item = newItemFromBlueprint(resRef);
    const int maxStackSize = item->maxStackSize();
    if (stackSize < 1 || stackSize > maxStackSize) {
        destroyRuntimeObjectGraph(item);
        throw std::runtime_error(str(boost::format("Stack size must be from 1 to %d") % maxStackSize));
    }
    item->setStackSize(stackSize);
    item->setDropable(true);
    _party.sharedInventoryReceiver(receiver)->addItem(item);
}

std::shared_ptr<Area> Game::getConsoleArea() {
    std::shared_ptr<Module> mod = module();
    if (!mod) {
        throw std::runtime_error("Module is not loaded");
    }

    if (std::shared_ptr<Area> area = mod->area()) {
        return area;
    }
    throw std::runtime_error("Area is not loaded");
}

static void consoleCheckUsage(const ConsoleArgs &args,
                              size_t minArgs, size_t maxArgs,
                              std::string_view usage) {
    size_t numArgs = args.size() - 1;
    if (numArgs < minArgs || numArgs > maxArgs) {
        throw std::runtime_error(str(boost::format("Usage: %s %s") % args[0].value() % usage));
    }
}

void Game::consoleInfo(const ConsoleArgs &args) {
    auto object = getConsoleTargetObject();
    glm::vec3 position(object->position());

    std::stringstream ss;
    ss << std::setprecision(2) << std::fixed
       << "id=" << object->id()
       << " "
       << "tag=\"" << object->tag() << "\""
       << " "
       << "tpl=\"" << object->blueprintResRef() << "\""
       << " "
       << "pos=[" << position.x << ", " << position.y << ", " << position.z << "]";

    if (auto creature = dyn_cast<Creature>(object)) {
        ss << " "
           << "app=" << creature->appearance()
           << " "
           << "fac=" << static_cast<int>(creature->faction());
    } else if (auto placeable = dyn_cast<Placeable>(object)) {
        ss << " "
           << "app=" << placeable->appearance();
    }

    _console.printLine(ss.str());
}

void Game::consoleListGlobals(const ConsoleArgs &args) {
    auto &strings = globalStrings();
    for (auto &var : strings) {
        _console.printLine(var.first + " = " + var.second);
    }

    auto &booleans = globalBooleans();
    for (auto &var : booleans) {
        _console.printLine(var.first + " = " + (var.second ? "true" : "false"));
    }

    auto &numbers = globalNumbers();
    for (auto &var : numbers) {
        _console.printLine(var.first + " = " + std::to_string(var.second));
    }

    auto &locations = globalLocations();
    for (auto &var : locations) {
        _console.printLine(str(boost::format("%s = (%.04f, %.04f, %.04f, %.04f") %
                               var.first %
                               var.second->position().x %
                               var.second->position().y %
                               var.second->position().z %
                               var.second->facing()));
    }
}

void Game::consoleListLocals(const ConsoleArgs &args) {
    auto object = getConsoleTargetObject();

    auto &booleans = object->localBooleans();
    for (auto &var : booleans) {
        _console.printLine(std::to_string(var.first) + " -> " + (var.second ? "true" : "false"));
    }

    auto &numbers = object->localNumbers();
    for (auto &var : numbers) {
        _console.printLine(std::to_string(var.first) + " -> " + std::to_string(var.second));
    }
}

void Game::consoleListAnim(const ConsoleArgs &args) {
    auto object = getConsoleTargetObject();
    auto substr = args[1];

    auto model = std::static_pointer_cast<ModelSceneNode>(object->sceneNode());
    std::vector<std::string> anims(model->model().getAnimationNames());
    sort(anims.begin(), anims.end());

    for (auto &anim : anims) {
        if (!substr || boost::contains(anim, substr.value())) {
            _console.printLine(anim);
        }
    }
}

void Game::consolePlayAnim(const ConsoleArgs &args) {
    consoleCheckUsage(args, 1, 1, "anim_name");
    std::string anim(args[1].value());

    auto object = getConsoleTargetObject();
    auto model = std::static_pointer_cast<ModelSceneNode>(object->sceneNode());
    model->playAnimation(anim, nullptr, AnimationProperties::fromFlags(AnimationFlags::loop));
}

void Game::consoleKill(const ConsoleArgs &args) {
    auto object = getConsoleTargetObject();
    if (args.size() > 1 && args[1] && *args[1] == "force") {
        // Harness: past Min1HP and immortality too (a party wipe where the
        // story keeps the party at 1 HP, as on the Endar Spire).
        object->setMinOneHP(false);
        if (auto creature = std::dynamic_pointer_cast<Creature>(object)) {
            creature->setImmortal(false);
        }
    }
    auto effect = newEffect<DamageEffect>(
        100000,
        DamageType::Universal,
        DamagePower::Normal);
    object->applyEffect(std::move(effect), DurationType::Instant);
}

void Game::consoleAddItem(const ConsoleArgs &args) {
    consoleCheckUsage(args, 1, 2, "item_tpl [size]");
    addConsoleItem(getConsoleTargetObject(), std::string(args[1].value()), args.get<int>(2).value_or(1));
}

void Game::consoleGiveXP(const ConsoleArgs &args) {
    consoleCheckUsage(args, 1, 1, "amount");
    auto creature = getConsoleTargetCreature();
    int amount = args.get<int>(1).value();
    if (_party.isMember(*creature)) {
        _party.awardXP(amount, XPSource::Console);
    } else {
        creature->giveXP(amount);
    }
}

void Game::consoleGiveGold(const ConsoleArgs &args) {
    consoleCheckUsage(args, 1, 1, "amount");
    _party.giveGold(args.get<int>(1).value());
    _console.printLine(str(boost::format("party gold: %d") % _party.gold()));
}

// The item always goes to the party, whatever is selected.
void Game::consoleGiveItem(const ConsoleArgs &args) {
    consoleCheckUsage(args, 1, 1, "item_tpl");
    addConsoleItem(getConsoleLeader(), std::string(args[1].value()), 1);
}

// Only the leader is healed. The resurrection effect also revives a dead leader
// that can be raised.
void Game::consoleHeal(const ConsoleArgs &args) {
    consoleCheckUsage(args, 0, 0, "");
    auto leader = getConsoleLeader();
    leader->applyEffect(newEffect<ResurrectionEffect>(0), DurationType::Permanent);
    leader->applyEffect(newEffect<HealEffect>(leader->maxHitPoints()), DurationType::Permanent);
    leader->setCurrentForcePoints(leader->maxForcePoints());
}

// God mode is the plot flag. The whole party takes the opposite of the
// leader's flag, so members whose flags differ end up matching.
void Game::consoleInvulnerability(const ConsoleArgs &args) {
    consoleCheckUsage(args, 0, 0, "");
    auto leader = getConsoleLeader();
    bool invulnerable = !leader->plotFlag();
    for (const auto &member : _party.members()) {
        if (member.creature) {
            member.creature->setPlotFlag(invulnerable);
        }
    }
    _console.printLine(invulnerable ? "invulnerability on" : "invulnerability off");
}

void Game::consoleWhereAmI(const ConsoleArgs &args) {
    consoleCheckUsage(args, 0, 0, "");
    auto leader = getConsoleLeader();
    if (_module) {
        _console.printLine("module: " + _module->name());
    }
    const glm::vec3 &position = leader->position();
    _console.printLine(str(boost::format("position: (%3.2f, %3.2f, %3.2f)") % position.x % position.y % position.z));
}

// Every line goes to the log as well as the console, so the answer can be
// passed on.
void Game::consoleExplain(const ConsoleArgs &args) {
    consoleCheckUsage(args, 1, 1, "resref.ext");
    std::string name(*args[1]);
    auto dot = name.find_last_of('.');
    auto type = dot == std::string::npos ? ResType::Invalid : getResTypeByExt(boost::to_lower_copy(name.substr(dot + 1)), false);
    if (type == ResType::Invalid) {
        throw std::invalid_argument("usage: explain resref.ext, with the extension of a resource type");
    }
    ResourceId id(name.substr(0, dot), type);
    auto print = [this](const std::string &line) {
        _console.printLine(line);
        info(line, LogChannel::Resources);
    };
    auto sources = _services.resource.resources.explain(id);
    if (sources.empty()) {
        print(id.string() + ": no source holds it");
        return;
    }
    print(id.string() + ": read from the first of " + std::to_string(sources.size()));
    for (size_t i = 0; i < sources.size(); ++i) {
        print("  " + std::to_string(i + 1) + ". " + describe(sources[i]));
    }
}

// The free camera is the first-person camera flown off the player: WASD/QZ
// move it, the mouse aims it. These commands exist so a viewpoint found by
// hand can be replayed exactly from a commands file - camstatus prints the
// line to paste - and the same commands drive other builds, which keeps
// captures comparable between them.
void Game::consoleCamera(const ConsoleArgs &args) {
    consoleCheckUsage(args, 1, 1, "free");
    if (args[1].value() != "free") {
        throw std::runtime_error("Unknown camera: " + std::string(args[1].value()));
    }
    if (_screen != Screen::InGame) {
        throw std::runtime_error("The free camera needs the in-game screen");
    }
    if (_cameraType != CameraType::FirstPerson) {
        toggleInGameCameraType();
    }
}

void Game::consoleCamPos(const ConsoleArgs &args) {
    consoleCheckUsage(args, 3, 3, "x y z");
    auto camera = getConsoleArea()->getCamera<FirstPersonCamera>(CameraType::FirstPerson);
    camera->setPosition({args.get<float>(1).value(), args.get<float>(2).value(), args.get<float>(3).value()});
}

void Game::consoleCamLook(const ConsoleArgs &args) {
    consoleCheckUsage(args, 3, 3, "x y z");
    auto camera = getConsoleArea()->getCamera<FirstPersonCamera>(CameraType::FirstPerson);
    camera->setLookAt({args.get<float>(1).value(), args.get<float>(2).value(), args.get<float>(3).value()});
}

void Game::consoleCamStatus(const ConsoleArgs &args) {
    consoleCheckUsage(args, 0, 0, "");
    auto camera = getConsoleArea()->getCamera<FirstPersonCamera>(CameraType::FirstPerson);
    glm::vec3 pos = camera->position();
    glm::vec3 forward(-glm::sin(camera->facing()) * glm::cos(camera->pitch()),
                      glm::cos(camera->facing()) * glm::cos(camera->pitch()),
                      glm::sin(camera->pitch()));
    glm::vec3 target = pos + forward;
    std::string result = str(boost::format("camera free; campos %.6f %.6f %.6f; camlook %.6f %.6f %.6f") %
                             pos.x % pos.y % pos.z % target.x % target.y % target.z);
    _console.printLine(result);
    info(result);
}

void Game::consoleWarp(const ConsoleArgs &args) {
    consoleCheckUsage(args, 1, 2, "module [entry waypoint]");
    // Gallery states share an engine process for speed. A warp is their scene
    // boundary, so fixture-only HUD state must not bleed into the next image.
    _captureHUDPresentation = false;
    if (_hud) {
        _hud->clearCapturePresentation();
    }
    loadModule(std::string(args[1].value()), args.size() > 2 ? std::string(args[2].value()) : std::string());
}

void Game::consoleOpenMenu(const ConsoleArgs &args) {
    consoleCheckUsage(args, 1, 1, "main|save|load|equipment|equipment-items|inventory|character|abilities|party|partyselect|messages|journal|map|options");

    std::string_view name(args[1].value());
    if (boost::iequals(name, "main")) {
        openMainMenu();
        return;
    }
    if (boost::iequals(name, "partyselect")) {
        // The stand-alone screen, as ShowPartySelectionGUI opens it.
        openPartySelection(PartySelectionContext());
        return;
    }
    if (boost::iequals(name, "save") || boost::iequals(name, "load")) {
        bool save = boost::iequals(name, "save");
        openSaveLoad(save ? SaveLoadMode::Save
                          : (_module ? SaveLoadMode::LoadFromInGame : SaveLoadMode::LoadFromMainMenu));
        return;
    }
    if (boost::iequals(name, "equipment-items")) {
        setCursorType(CursorType::Default);
        _inGame->openEquipmentItems();
        changeScreen(Screen::InGameMenu);
        return;
    }

    static const std::array<std::pair<std::string_view, InGameMenuTab>, 9> kTabs {{
        {"equipment", InGameMenuTab::Equipment},
        {"inventory", InGameMenuTab::Inventory},
        {"character", InGameMenuTab::Character},
        {"abilities", InGameMenuTab::Abilities},
        {"party", InGameMenuTab::Party},
        {"messages", InGameMenuTab::Messages},
        {"journal", InGameMenuTab::Journal},
        {"map", InGameMenuTab::Map},
        {"options", InGameMenuTab::Options},
    }};
    // The in-game menu is the game's: from the main menu there is none.
    if (!_module || !_module->area() || _screen == Screen::MainMenu) {
        throw std::runtime_error("openmenu " + std::string(name) + ": no game is loaded");
    }
    if (boost::iequals(name, "party") && _inGame && !_inGame->hasPartySelection()) {
        // K1's in-game menu has no Party tab; its party screen is the
        // stand-alone one, as the map's Party Selection button opens it.
        openPartySelection(PartySelectionContext());
        return;
    }
    for (const auto &[tabName, tab] : kTabs) {
        if (boost::iequals(name, tabName)) {
            openInGameMenu(tab);
            return;
        }
    }
    throw std::runtime_error("Unknown in-game menu tab: " + std::string(name));
}

static std::string joinConsoleArgs(const ConsoleArgs &args, size_t first) {
    std::string result;
    for (size_t i = first; i < args.size(); ++i) {
        if (!result.empty()) {
            result += ' ';
        }
        result += args[i].value();
    }
    return result;
}

void Game::consoleOpenCharacterGeneration(const ConsoleArgs &args) {
    consoleCheckUsage(args, 1, 2, "class|quick-or-custom|quick|portrait|name|custom|abilities|skills|feats|powers|level-up|prestige [select]");

    std::string_view screen(args[1].value());
    bool selectFirst = args.size() > 2 && boost::iequals(std::string(args[2].value()), "select");
    if (boost::iequals(screen, "class")) {
        startCharacterGeneration();
        if (_charGen) {
            _charGen->openClassSelection();
        }
        return;
    }

    if (!_module || !_party.getLeader()) {
        throw std::runtime_error("Character-generation capture screens require a loaded party");
    }
    // A capture opens the level-up whether or not a level is waiting.
    openLevelUpScreen(false);
    if (!_charGen) {
        throw std::runtime_error("Character generation GUI is unavailable");
    }
    if (boost::iequals(screen, "level-up")) {
        _charGen->openLevelUp();
        return;
    }
    if (boost::iequals(screen, "prestige")) {
        // The K2 prestige step the level-up opened on (when it is offered).
        if (!_charGen->isPrestigeScreenOpen()) {
            throw std::runtime_error("No prestige class is offered to the party leader");
        }
        return;
    }

    Character character(_charGen->character());
    ClassType captureClass = boost::iequals(screen, "powers")
                                 ? ClassType::JediConsular
                                 : (isTSL() ? ClassType::JediGuardian : ClassType::Soldier);
    std::shared_ptr<CreatureClass> clazz(_services.game.classes.get(captureClass));
    if (!clazz) {
        throw std::runtime_error("Starting class is unavailable");
    }
    character.attributes = clazz->defaultAttributes();
    // The character is made as a new one, with a new character's voice.
    character.soundSet = playerSoundSet(character.gender, _services.resource.twoDas);
    _charGen->setCharacter(std::move(character));

    if (boost::iequals(screen, "quick")) {
        _charGen->startQuick();
        return;
    }
    _charGen->startCustom();
    if (boost::iequals(screen, "quick-or-custom")) {
        _charGen->openQuickOrCustom();
        return;
    }
    if (boost::iequals(screen, "portrait")) {
        _charGen->openPortraitSelection();
        return;
    }
    if (boost::iequals(screen, "name")) {
        _charGen->openNameEntry();
        return;
    }
    if (boost::iequals(screen, "custom")) {
        _charGen->openCustom();
        return;
    }
    if (boost::iequals(screen, "abilities")) {
        _charGen->openAbilities();
        return;
    }
    if (boost::iequals(screen, "skills")) {
        _charGen->openSkills();
        if (selectFirst) {
            _charGen->skills().selectFirstEntryForCapture();
        }
        return;
    }
    if (boost::iequals(screen, "feats")) {
        _charGen->openFeats();
        if (selectFirst) {
            _charGen->feats().selectFirstEntryForCapture();
        }
        return;
    }
    if (boost::iequals(screen, "powers")) {
        _charGen->openPowers();
        if (selectFirst) {
            _charGen->powers().selectFirstEntryForCapture();
        }
        return;
    }
    throw std::runtime_error("Unknown character-generation screen: " + std::string(screen));
}

void Game::consoleShowBark(const ConsoleArgs &args) {
    consoleCheckUsage(args, 2, 1024, "seconds message ...");
    auto duration = args.get<float>(1);
    if (!duration || *duration <= 0.0f) {
        throw std::invalid_argument("showbark duration must be positive");
    }
    if (!_hud) {
        throw std::runtime_error("HUD is unavailable; load a module first");
    }
    setBarkBubbleText(joinConsoleArgs(args, 2), *duration);
}

void Game::consoleSkipMovie(const ConsoleArgs &args) {
    consoleCheckUsage(args, 0, 0, "");
    if (!_movie) {
        return;
    }
    // End the movie as finishing it does. Leaving the movie override set froze
    // the global fade at whatever it was when the movie started, so a skipped
    // opening left the whole session behind an opaque fade.
    _movie.reset();
    _globalFade.setMovieOverride(false);
    _timingDiscontinuity = true;
    playNextMovie();
}

void Game::consoleShowPopup(const ConsoleArgs &args) {
    consoleCheckUsage(args, 2, 1024, "icon|none message ...");
    std::string iconResRef(args[1].value());
    if (iconResRef.rfind("buttons:", 0) == 0) {
        // Harness capture of the stacked-button layouts: buttons:confirm (OK +
        // Cancel) or buttons:0..4 (the death screen's choices).
        std::string mode(iconResRef.substr(8));
        std::string message = joinConsoleArgs(args, 2);
        if (boost::iequals(mode, "confirm")) {
            _confirmPopup->showConfirm(message, []() {});
            return;
        }
        int count = std::clamp(std::atoi(mode.c_str()), 0, 4);
        std::vector<ConfirmPopup::Choice> choices;
        for (int i = 1; i <= count; ++i) {
            choices.push_back({"Choice " + std::to_string(i), []() {}});
        }
        _confirmPopup->showChoices(message, std::move(choices));
        return;
    }
    if (boost::iequals(iconResRef, "none")) {
        iconResRef.clear();
    }
    if (!showMessagePopup(joinConsoleArgs(args, 2), iconResRef)) {
        throw std::runtime_error("Confirmation popup GUI is unavailable");
    }
}

bool Game::isTutorialPopupOver() const {
    return _tutorialPopup && _tutorialPopup->isVisible() &&
           (_tutorialPopupOnTop || !_confirmPopup || !_confirmPopup->isVisible());
}

// A message box shown again while it is open keeps its place. The box it was
// showing gives way: a question it asked goes unanswered, and a pause a
// script's box held is let go. A box held under a station is the station's
// now.
void Game::putMessagePopupOnTop() {
    _messageBoxUnderStation = false;
    if (!_confirmPopup->isVisible()) {
        _tutorialPopupOnTop = false;
        return;
    }
    // A box that the one giving way opens, as its question goes unanswered,
    // gives way in turn, a few deep; the new box then takes the place of any
    // still shown.
    static constexpr int kMaxWithdrawals = 8;
    for (int i = 0; i < kMaxWithdrawals && _confirmPopup->isVisible(); ++i) {
        _confirmPopup->withdraw();
        releaseBoxPause(_scriptBoxHoldsPause);
    }
}

void Game::holdPopupsUnderStation() {
    _messageBoxUnderStation = _messageBoxUnderStation || (_confirmPopup && _confirmPopup->isVisible());
    _tutorialUnderStation = _tutorialUnderStation || (_tutorialPopup && _tutorialPopup->isVisible());
    _datapadUnderStation = _datapadUnderStation || (_datapadBox && _datapadBox->isVisible());
}

void Game::releasePopupsUnderStation() {
    _messageBoxUnderStation = false;
    _tutorialUnderStation = false;
    _datapadUnderStation = false;
}

// The datapad box is over the message boxes, and the message box opened last
// is over the other.
ConfirmPopup *Game::topShownPopup() const {
    const auto shown = [](const std::unique_ptr<ConfirmPopup> &popup, bool held) {
        return popup && popup->isVisible() && !held;
    };
    if (shown(_datapadBox, _datapadUnderStation)) {
        return _datapadBox.get();
    }
    const bool tutorial = shown(_tutorialPopup, _tutorialUnderStation);
    const bool messageBox = shown(_confirmPopup, _messageBoxUnderStation);
    if (tutorial && (!messageBox || isTutorialPopupOver())) {
        return _tutorialPopup.get();
    }
    return messageBox ? _confirmPopup.get() : nullptr;
}

void Game::closeMessagePopup() {
    _pendingDatapads.clear();
    if (_datapadBox && _datapadBox->isVisible()) {
        _datapadBox->close();
    }
    if (_confirmPopup && _confirmPopup->isVisible()) {
        _confirmPopup->close();
    }
    // A tutorial window closes whatever pages it has left, and the action it
    // interrupted is not taken.
    if (_tutorialPopup && _tutorialPopup->isVisible()) {
        _tutorialPopup->hide();
        if (_tutorial) {
            finishTutorialWindow(false);
        }
    }
}

static constexpr int kExamineCloseStrRef = 1582;

void Game::showExamineBox(const std::string &message) {
    if (showMessagePopup(message)) {
        _confirmPopup->setConfirmText(_services.resource.strings.getText(kExamineCloseStrRef));
    }
}

bool Game::showMessagePopup(
    const std::string &message,
    const std::string &iconResRef,
    std::function<void()> onConfirm,
    const std::optional<PopupColors> &colors) {
    if (!_confirmPopup) {
        _confirmPopup = tryLoadGUI<ConfirmPopup>();
    }
    if (!_confirmPopup) {
        return false;
    }
    // The popup takes all input, key and button releases included, so the
    // steering and mouse-look held when it opens stop now.
    stopMovement();
    putMessagePopupOnTop();
    _confirmPopup->show(message, iconResRef, std::move(onConfirm), colors);
    return true;
}

void Game::showScriptMessageBox(const std::string &text, const std::string &iconResRef) {
    if (!showMessagePopup(text, boost::to_lower_copy(iconResRef), [this]() { releaseBoxPause(_scriptBoxHoldsPause); })) {
        return;
    }
    holdBoxPause(_scriptBoxHoldsPause);
}

// A box opening while play runs pauses it; one opening while the boxes hold a
// pause holds it too, so play resumes only once the last of them closes.
void Game::holdBoxPause(bool &holder) {
    if (!_paused && !_dialogUnderWay) {
        setPaused(true);
        _messageBoxPausedGame = true;
    }
    if (_messageBoxPausedGame) {
        holder = true;
    }
}

void Game::releaseBoxPause(bool &holder) {
    holder = false;
    if (!_scriptBoxHoldsPause && !_datapadHoldsPause) {
        releaseMessageBoxPause();
    }
}

void Game::releaseMessageBoxPause() {
    _scriptBoxHoldsPause = false;
    _datapadHoldsPause = false;
    if (_messageBoxPausedGame) {
        _messageBoxPausedGame = false;
        setPaused(false);
    }
}

bool Game::showConfirmPopup(
    const std::string &message,
    std::function<void()> onConfirm,
    std::function<void()> onCancel,
    const std::optional<PopupColors> &colors) {
    if (!_confirmPopup) {
        _confirmPopup = tryLoadGUI<ConfirmPopup>();
    }
    if (!_confirmPopup) {
        return false;
    }
    stopMovement();
    putMessagePopupOnTop();
    _confirmPopup->showConfirm(message, std::move(onConfirm), std::move(onCancel), colors);
    return true;
}

// Only an animated cutscene ignores the close. During another conversation
// the question is asked, but play is not paused: a conversation refuses the
// pause. Nothing is drawn over a movie or the credits, and the credits take
// the input first, so there the question waits for their end. A co-op guest
// merely holding the last picture of the host's finished movie has no movie
// left to wait for, so the question goes through there too.
void Game::queryExit() {
    _exitQueryPending = false;
    if (isAnimatedCutsceneShowing()) {
        return;
    }
    // A movie the guest is only holding the last picture of is not one to
    // wait for: the host's state or the hold's end comes next either way.
    if ((_movie && !(_coop && _coop->guestMovieHeld())) || _credits) {
        _exitQueryPending = true;
        return;
    }
    // A message box or solo mode question up gives way, unanswered, before
    // the pause is settled: a box that held play paused lets it go, and the
    // pause below takes it again.
    if (_confirmPopup) {
        putMessagePopupOnTop();
    }
    // Free look ends unless the leader is in combat or the game is over.
    if (auto leader = _party.getLeader(); _module && leader && !leader->isInCombat() && !_gameOver) {
        exitFreeLook();
    }
    if (!isPausedAtFrameEnd() && !_dialogUnderWay) {
        // The pause also counts as an autopause, unless the autopause delay
        // window is open, which it uses up instead.
        const bool delayed = _autoPauseDelayWindow > 0.0f;
        setPaused(true, PauseReason::Player, !delayed);
        if (delayed) {
            deferAutoPause(AutoPauseReason::EnemySighted);
        }
    }
    showConfirmPopup(_services.resource.strings.getText(kExitGameQuestionStrRef), [this]() { quit(); });
}

void Game::showDatapad(Item &datapad) {
    datapad.setLocalBoolean(Item::kDatapadShownBoolean, true);
    if (!_datapadBox) {
        _datapadBox = tryLoadGUI<DatapadBox>();
    }
    if (!_datapadBox) {
        return;
    }
    if (_datapadBox->isVisible()) {
        _pendingDatapads.push_back(datapad.descIdentified());
        return;
    }
    openDatapadBox(datapad.descIdentified());
}

void Game::openDatapadBox(const std::string &text) {
    stopMovement();
    _datapadUnderStation = false;
    _datapadBox->showDatapad(text, [this]() { onDatapadBoxClosed(); });
    holdBoxPause(_datapadHoldsPause);
}

void Game::onDatapadBoxClosed() {
    if (_pendingDatapads.empty()) {
        releaseBoxPause(_datapadHoldsPause);
        return;
    }
    const std::string text = std::move(_pendingDatapads.front());
    _pendingDatapads.pop_front();
    openDatapadBox(text);
}

void Game::consoleSeed(const ConsoleArgs &args) {
    consoleCheckUsage(args, 1, 1, "number");
    setRandomSeed(static_cast<uint32_t>(args.get<int>(1).value()));
}

void Game::consoleCosmeticSeed(const ConsoleArgs &args) {
    consoleCheckUsage(args, 1, 1, "number");
    setCosmeticRandomSeed(static_cast<uint32_t>(args.get<int>(1).value()));
}

void Game::consoleGraphics(const ConsoleArgs &args) {
    consoleCheckUsage(args, 1, 1, "on|off");
    auto mode = std::string(args[1].value());
    if (boost::iequals(mode, "on")) {
        _options.graphics.sceneRender = true;
    } else if (boost::iequals(mode, "off")) {
        _options.graphics.sceneRender = false;
    } else {
        throw std::runtime_error("Expected on or off");
    }
}

void Game::consoleOpenContainer(const ConsoleArgs &args) {
    consoleCheckUsage(args, 0, 0, "");
    auto leader = getConsoleLeader();
    if (!leader || !_container) {
        throw std::runtime_error("Container fixture requires a loaded module");
    }
    openContainer(leader);
}

void Game::consoleShowHUD(const ConsoleArgs &args) {
    consoleCheckUsage(args, 0, 1, "[combat]");
    if (!_module || !_hud) {
        throw std::runtime_error("HUD capture fixture requires a loaded module");
    }
    bool combat = args.size() > 1 && boost::iequals(std::string(args[1].value()), "combat");
    if (args.size() > 1 && !combat) {
        throw std::runtime_error("Unknown HUD capture presentation: " + std::string(args[1].value()));
    }
    _captureHUDPresentation = true;
    _cameraType = CameraType::ThirdPerson;
    openInGame();
    _hud->showCapturePresentation(combat);
}

void Game::consoleShowTransition(const ConsoleArgs &args) {
    consoleCheckUsage(args, 1, 1024, "destination ...");
    if (!_module || !_hud) {
        throw std::runtime_error("Area-transition capture fixture requires a loaded module");
    }
    _captureHUDPresentation = true;
    _cameraType = CameraType::ThirdPerson;
    openInGame();
    _hud->showCapturePresentation(false);
    _hud->showTransitionCapturePresentation(joinConsoleArgs(args, 1));
}

void Game::consoleSelectDialogOption(const ConsoleArgs &args) {
    consoleCheckUsage(args, 1, 1, "index");
    if (_screen != Screen::Conversation || _conversation != _dialog.get()) {
        throw std::runtime_error("Dialog selection fixture requires an active character conversation");
    }
    _dialog->selectReplyForCapture(args.get<int>(1).value());
}

void Game::consoleShowGalleryMode(const ConsoleArgs &args) {
    consoleCheckUsage(args, 1, 2, "swoop|pazaak wager|setup|board");

    std::string_view mode(args[1].value());
    if (boost::iequals(mode, "swoop")) {
        if (!_swoopRace.isActive()) {
            startMiniGame();
        }
        if (!_swoopRace.isActive()) {
            throw std::runtime_error("Swoop gallery fixture requires a loaded swoop minigame module");
        }
        return;
    }

    if (!boost::iequals(mode, "pazaak") || args.size() != 3) {
        throw std::runtime_error("Unknown gallery mode; expected swoop or pazaak wager|setup|board");
    }
    if (!_module) {
        throw std::runtime_error("Pazaak gallery fixture requires a loaded module");
    }

    std::string_view screen(args[2].value());
    bool showWager = boost::iequals(screen, "wager");
    bool showSetup = boost::iequals(screen, "setup");
    bool showBoard = boost::iequals(screen, "board");
    if (!showWager && !showSetup && !showBoard) {
        throw std::runtime_error("Unknown Pazaak gallery screen: " + std::string(screen));
    }

    abortPazaak();
    if (!startDevelopmentPazaak("Gallery Opponent", showWager ? 100 : 0)) {
        throw std::runtime_error("Unable to start Pazaak gallery fixture");
    }
    if (showWager || showSetup) {
        return;
    }

    for (size_t collectionIndex = 0;
         collectionIndex < _pazaakSession->collection().size() &&
         _pazaakSession->chosenCards().size() < pazaak::kSideDeckSize;
         ++collectionIndex) {
        while (_pazaakSession->remainingCopies(collectionIndex) > 0 &&
               _pazaakSession->chosenCards().size() < pazaak::kSideDeckSize) {
            _pazaakSession->selectCard(collectionIndex);
        }
    }
    if (!_pazaakSession->confirmSetup()) {
        throw std::runtime_error("Unable to prepare Pazaak board gallery fixture");
    }
    showPazaakBoard();
}

void Game::consoleRunScript(const ConsoleArgs &args) {
    consoleCheckUsage(args, 1, 1024, "resref [scriptvar] [kind:value ...]");

    std::string resRef(args[1].value());
    // A number after the script's name is the script variable every script
    // reads from then on, as GetRunScriptVar returns it.
    size_t first = 2;
    if (auto scriptVar = args.get<int>(2)) {
        scriptRunner().setRunScriptVar(*scriptVar);
        first = 3;
    }
    std::vector<script::Argument> vars;
    for (size_t i = first; i < args.size(); ++i) {
        vars.push_back(script::Argument::fromString(std::string(args[i].value())));
    }

    int result = scriptRunner().run(resRef, vars);
    _console.printLine(str(boost::format("%s -> %d") % resRef % result));
}

void Game::consoleShowAABB(const ConsoleArgs &args) {
    consoleCheckUsage(args, 1, 1, "1|0");
    bool show = args.get<int>(1).value();
    setShowAABB(show);
}

void Game::consoleShowWalkmesh(const ConsoleArgs &args) {
    consoleCheckUsage(args, 1, 1, "1|0");
    bool show = args.get<int>(1).value();
    setShowWalkmesh(show);
}

void Game::consoleShowTriggers(const ConsoleArgs &args) {
    consoleCheckUsage(args, 1, 1, "1|0");
    bool show = args.get<int>(1).value();
    setShowTriggers(show);
}

void Game::consoleSpawnCreature(const ConsoleArgs &args) {
    consoleCheckUsage(args, 1, 2, "res [id]");

    std::string res(args[1].value());
    std::optional<uint32_t> id = args.get<uint32_t>(2);

    auto area = getConsoleArea();
    auto leader = getConsoleLeader();

    std::shared_ptr<Creature> creature;
    if (auto explicitId = args.get<uint32_t>(2)) {
        if (getObjectById(*explicitId)) {
            throw std::runtime_error("Object already exists");
        }
        std::vector<std::shared_ptr<Object>> noObsolete;
        replaceRuntimeObjectGraph(
            noObsolete,
            [&]() {
                creature = newObjectAtId<Creature>(
                    *explicitId, false, kSceneMain, *this, _services);
                if (!creature->loadFromBlueprint(res)) {
                    throw std::runtime_error("Creature template not found");
                }
            },
            []() noexcept {});
    } else {
        creature = newCreatureFromBlueprint(res);
        if (!creature) {
            throw std::runtime_error("Creature template not found");
        }
    }
    creature->setPosition(leader->position());
    creature->setFacing(leader->getFacing());
    creature->setFaction(Faction::Neutral);

    area->landObject(*creature);
    area->add(creature);
}

void Game::consoleSpawnCompanion(const ConsoleArgs &args) {
    consoleCheckUsage(args, 2, 3, "res npcindex [id]");

    std::string res(args[1].value());
    int npc = args.get<int>(2).value();
    std::optional<uint32_t> id = args.get<uint32_t>(3);

    auto leader = getConsoleLeader();
    auto area = getConsoleArea();

    std::shared_ptr<Creature> companion;
    if (id) {
        if (getObjectById(id.value())) {
            throw std::runtime_error("Object already exists");
        }
        std::vector<std::shared_ptr<Object>> noObsolete;
        replaceRuntimeObjectGraph(
            noObsolete,
            [&]() {
                companion = newObjectAtId<Creature>(
                    id.value(), false, kSceneMain, *this, _services);
                if (!companion->loadFromBlueprint(res)) {
                    throw std::runtime_error("Creature template not found");
                }
            },
            []() noexcept {});
    } else {
        companion = newCreatureFromBlueprint(res);
        if (!companion) {
            throw std::runtime_error("Creature template not found");
        }
    }
    companion->setPosition(leader->position());
    companion->setFacing(leader->getFacing());
    companion->setFaction(leader->faction());

    area->landObject(*companion);
    area->add(companion);
    _party.addAvailableMember(npc, companion);
    _party.addMember(npc, companion);
}

void Game::consoleAddAvailableNpc(const ConsoleArgs &args) {
    consoleCheckUsage(args, 2, 2, "npcindex blueprint");

    int npc = args.get<int>(1).value();
    std::string blueprint(args[2].value());

    if (!_party.addAvailableMember(npc, blueprint)) {
        throw std::runtime_error("NPC is already available: " + std::to_string(npc));
    }
}

void Game::consoleSelectObjectById(const ConsoleArgs &args) {
    consoleCheckUsage(args, 1, 1, "id");
    int id = args.get<int>(1).value();

    std::shared_ptr<Object> object = getObjectById(id);
    if (!object) {
        throw std::runtime_error("Object not found");
    }

    getConsoleArea()->selectObject(object, /*force=*/true);
}

void Game::consoleSelectObjectByTag(const ConsoleArgs &args) {
    consoleCheckUsage(args, 1, 1, "tag");
    // Objects keep their tags in lower case, as a script routine looks them up.
    std::string tag(boost::to_lower_copy(std::string(args[1].value())));

    auto area = getConsoleArea();
    for (auto &object : area->objects()) {
        if (object->tag() == tag) {
            area->selectObject(object, /*force=*/true);
            return;
        }
    }

    throw std::runtime_error("Object not found");
}

void Game::consoleSelectLeader(const ConsoleArgs &args) {
    consoleCheckUsage(args, 0, 0, "");
    getConsoleArea()->selectObject(getConsoleLeader(), /*force=*/true);
}

void Game::consoleSetFaction(const ConsoleArgs &args) {
    consoleCheckUsage(args, 1, 1, "number");
    Faction faction = args.getEnum<Faction>(1).value();
    getConsoleTargetCreature()->setFaction(faction);
}

void Game::consoleSetPosition(const ConsoleArgs &args) {
    consoleCheckUsage(args, 3, 3, "x y z");

    glm::vec3 pos(args.get<float>(1).value(),
                  args.get<float>(2).value(),
                  args.get<float>(3).value());

    std::shared_ptr<Creature> creature = getConsoleTargetCreature();
    std::shared_ptr<Area> area = getConsoleArea();

    creature->setPosition(pos);
    area->determineObjectRoom(*creature);

    auto leader = party().getLeader();
    if (creature == leader) {
        area->onPartyLeaderMoved(/*roomChanged=*/true);
    }
}

void Game::consoleProfessionalTools(const ConsoleArgs &args) {
    consoleCheckUsage(args, 0, 0, "");

    std::vector<std::pair<std::string, int>> items = {
        // Ranged weapons
        {"g_w_blstrcrbn001", 1},
        {"g_w_blstrpstl001", 2},
        {"g_w_blstrrfl001", 1},
        {"g_w_bowcstr001", 1},
        {"g_w_dsrptpstl001", 2},
        {"g_w_dsrptrfl001", 1},
        {"g_w_ionblstr02", 2},
        {"g_w_ionrfl01", 1},
        {"g_w_rptnblstr01", 1},
        {"g_w_sonicpstl01", 2},
        {"g_w_sonicrfl01", 1},

        // Melee weapons
        {"g_w_dblsbr001", 1},
        {"g_w_dblswrd001", 1},
        {"g_w_gaffi001", 1},
        {"g_w_lghtsbr01", 2},
        {"g_w_lngswrd01", 2},
        {"g_w_stunbaton01", 1},
        {"g_w_waraxe001", 1},

        // Grenades
        {"g_w_adhsvgren001", 10},
        {"g_w_cryobgren001", 10},
        {"g_w_firegren001", 10},
        {"g_w_flashgren001", 10},
        {"g_w_fraggren01", 10},
        {"g_w_iongren01", 10},
        {"g_w_poisngren01", 10},
        {"g_w_sonicgren01", 10},
        {"g_w_stungren01", 10},
        {"g_w_thermldet01", 10},

        // Mines
        {"g_i_trapkit001", 10},
        {"g_i_trapkit004", 10},
        {"g_i_trapkit007", 10},
        {"g_i_trapkit010", 10},

        // Consumables
        {"g_i_frarmbnds01", 10},
        {"g_i_medeqpmnt01", 10},
        {"g_i_medeqpmnt04", 10},
        {"g_i_adrnaline001", 10},
        {"g_i_adrnaline002", 10},
        {"g_i_adrnaline003", 10},
    };

    std::shared_ptr<Creature> creature = getConsoleTargetCreature();
    if (!creature) {
        return;
    }
    for (auto &kv : items) {
        creature->addItem(kv.first, kv.second);
    }
}

void Game::consoleKillRoom(const ConsoleArgs &args) {
    consoleCheckUsage(args, 0, 0, "");

    std::shared_ptr<Creature> target = getConsoleTargetCreature();
    Room *room = target->room();
    if (!room) {
        throw std::runtime_error("No room found for the selected creature");
    }

    auto leader = party().getLeader();
    bool killEnemies = target == leader;

    // Tenants are ordered by address; kill them in id order so the deaths
    // (and the scripts they fire) happen in the same order on every run.
    std::vector<Object *> tenants(room->tenants().begin(), room->tenants().end());
    std::sort(tenants.begin(), tenants.end(), [](const Object *a, const Object *b) { return a->id() < b->id(); });
    SmallSet<Creature *, 16> targets;
    for (Object *object : tenants) {
        Creature *creature = dyn_cast<Creature>(object);
        if (!creature || creature->isDead()) {
            continue;
        }

        if (killEnemies) {
            // Kill the creatures hostile to the leader
            if (_services.game.reputes.getIsEnemy(*creature, *target)) {
                targets.insert(creature);
            }
        } else {
            // Kill all creatures with the same faction as the selected target
            if (target->faction() == creature->faction()) {
                targets.insert(creature);
            }
        }
    }

    for (Creature *creature : targets) {
        creature->damage(std::numeric_limits<int>::max(), nullptr);
    }
}

void Game::consoleAutoSkipEnable(const ConsoleArgs &args) {
    consoleCheckUsage(args, 1, 1, "1|0");
    _conversationAutoSkip.enabled = args.get<int>(1).value();
}

void Game::consoleAutoSkipEntries(const ConsoleArgs &args) {
    consoleCheckUsage(args, 0, 1024, "1|0 ...");

    auto &entries = _conversationAutoSkip.entries;
    entries = std::queue<bool>();

    if (args.size() <= 1) {
        return;
    }

    for (size_t i = 1; i < args.size(); ++i) {
        entries.push(args.get<int>(i).value());
    }
}

void Game::consoleAutoSkipReplies(const ConsoleArgs &args) {
    consoleCheckUsage(args, 0, 1024, "number|? ...");

    auto &replies = _conversationAutoSkip.replies;
    replies = std::queue<std::optional<int>>();

    if (args.size() <= 1) {
        return;
    }

    for (size_t i = 1; i < args.size(); ++i) {
        int val = args.get<int>(i).value();
        if (!val) {
            replies.push(std::optional<int>());
            continue;
        }
        replies.push(val - 1);
    }
}

void Game::consoleStartConversation(const ConsoleArgs &args) {
    consoleCheckUsage(args, 0, 1, "[dlg_resref]");

    auto leader = getConsoleLeader();
    _captureHUDPresentation = false;
    auto resRef = args[1];
    if (resRef) {
        // No conversation replaces one under way, as none started otherwise does.
        if (_dialogUnderWay) {
            _console.printLine("startconversation: a conversation is under way");
            return;
        }
        startDialog(leader, std::string(resRef.value()), {}, _party.player());
        return;
    }

    auto target = getConsoleTargetObject();

    auto action = newAction<StartConversationAction>(target, "");
    leader->addAction(std::move(action));
}

void Game::consoleCutsceneAttack(const ConsoleArgs &args) {
    consoleCheckUsage(args, 4, 4, "target_id animation_id result damage");

    std::shared_ptr<Creature> actor = getConsoleTargetCreature();

    std::shared_ptr<Object> target = getObjectById(args.get<uint32_t>(1).value());
    if (!target) {
        throw std::runtime_error("Target not found");
    }

    const CutsceneAttack cutscene {args.get<int>(2).value(), args.get<int>(3).value(), args.get<int>(4).value()};
    _combat.scheduleAttack(*actor, target, FeatType::Invalid, cutscene);
}

void Game::consoleSetAbility(const ConsoleArgs &args) {
    consoleCheckUsage(args, 2, 2, "ability value");
    std::shared_ptr<Creature> actor = getConsoleTargetCreature();
    std::optional<Ability> ability = args.getEnum<Ability>(1);
    if (!ability) {
        throw std::runtime_error("Invalid ability: must be a number");
    }
    std::optional<int> value = args.get<int>(2);
    if (!value) {
        throw std::runtime_error("Invalid value");
    }
    actor->attributes().setAbilityScore(ability.value(), value.value());
    if (ability.value() == Ability::Constitution) {
        actor->recalculatePermanentVitality();
    }
}

void Game::consoleSetSkill(const ConsoleArgs &args) {
    consoleCheckUsage(args, 2, 2, "skill value");
    std::shared_ptr<Creature> actor = getConsoleTargetCreature();
    std::optional<SkillType> skill = args.getEnum<SkillType>(1);
    if (!skill) {
        throw std::runtime_error("Invalid skill: must be a number");
    }

    std::optional<int> value = args.get<int>(2);
    if (!value) {
        throw std::runtime_error("Invalid value");
    }
    actor->attributes().setSkillRank(skill.value(), value.value());
}

void Game::consoleAddOrRemoveFeat(const ConsoleArgs &args) {
    consoleCheckUsage(args, 1, 1, "feat");
    std::shared_ptr<Creature> actor = getConsoleTargetCreature();
    std::optional<FeatType> feat = args.getEnum<FeatType>(1);
    if (!feat) {
        throw std::runtime_error("Invalid feat: must be a number");
    }

    CreatureAttributes &attrs = actor->attributes();
    if (args[0].value() == "addfeat") {
        attrs.addFeat(feat.value());
    } else {
        attrs.removeFeat(feat.value());
    }
    actor->recalculatePermanentVitality();
}

void Game::consoleAddOrRemoveSpell(const ConsoleArgs &args) {
    consoleCheckUsage(args, 1, 1, "spell");
    std::shared_ptr<Creature> actor = getConsoleTargetCreature();
    std::optional<SpellType> spell = args.getEnum<SpellType>(1);
    if (!spell) {
        throw std::runtime_error("Invalid spell: must be a number");
    }

    CreatureAttributes &attrs = actor->attributes();
    if (args[0].value() == "addspell") {
        attrs.addSpell(spell.value());
    } else {
        attrs.removeSpell(spell.value());
    }
}

void Game::consoleCastSpellAtObject(const ConsoleArgs &args) {
    consoleCheckUsage(args, 1, 3, "spell ischeat item");

    auto leader = getConsoleLeader();
    auto target = getConsoleTargetObject();

    std::optional<SpellType> spellType = args.getEnum<SpellType>(1);
    if (!spellType) {
        throw std::runtime_error("Invalid spell: must be a number");
    }

    std::shared_ptr<Spell> spell = _services.game.spells.get(spellType.value());
    if (!spell) {
        throw std::runtime_error("Unknown spell");
    }

    bool cheat = args.get<int>(2).value_or(false);
    std::optional<std::string_view> spellItem = args[3];
    std::optional<std::shared_ptr<Item>> item;
    if (spellItem) {
        for (const std::shared_ptr<Item> &inventoryItem : leader->items()) {
            if (inventoryItem->tag() == spellItem.value()) {
                item = inventoryItem;
                break;
            }
        }
        if (!cheat && !item) {
            throw std::runtime_error("Item is not in the inventory");
        }
    }

    auto action = newAction<CastSpellAtObjectAction>(
        spell, target, std::move(item), cheat);
    // The command carries where its target stands now.
    action->setCommandLocation(target->position());

    _combat.scheduleCast(*leader, action);
}

void Game::consoleOpenCloseDoor(const ConsoleArgs &args) {
    consoleCheckUsage(args, 0, 1, "[triggerer_id]");

    auto target = dyn_cast<Door>(getConsoleTargetObject());
    if (!target) {
        throw std::runtime_error("Selected object must be a door");
    }

    auto triggerer_id = args.get<uint32_t>(1);
    std::shared_ptr<Object> triggerer;
    if (triggerer_id) {
        if (uint32_t id = triggerer_id.value()) {
            triggerer = getObjectById(id);
        }
    } else {
        triggerer = getConsoleLeader();
    }

    if (args[0].value() == "opendoor") {
        if (triggerer) {
            target->open(*triggerer);
            target->onOpen(triggerer->id());
        } else {
            target->open();
        }
    } else {
        target->close();
        if (triggerer) {
            target->onClosed(triggerer->id());
        }
    }
}

void Game::consoleListGames(const ConsoleArgs &args) {
    consoleCheckUsage(args, 0, 0, "");

    // Indices must address the same list consoleLoadGame indexes.
    std::stringstream ss;
    unsigned index = 0;
    const char *newline = "";
    for (const auto &save : savedGames()) {
        ss << newline << "[" << index++ << "] "
           << save.descriptor.directory.filename().string();
        newline = "\n";
    }
    _console.printLine(ss.str());
}

void Game::consoleLoadGame(const ConsoleArgs &args) {
    consoleCheckUsage(args, 1, 1, "save_id");
    size_t id = *args.get<size_t>(1);
    auto saves = savedGames();
    if (id >= saves.size()) {
        throw std::runtime_error("Invalid savegame id");
    }
    loadGame(saves[id].descriptor);
}

void Game::consoleSaveGame(const ConsoleArgs &args) {
    consoleCheckUsage(args, 1, std::numeric_limits<size_t>::max(), "slot [name]");
    auto slot = args.get<uint32_t>(1);
    if (!slot) {
        throw std::runtime_error("Invalid save slot");
    }
    std::string name;
    for (size_t i = 2; i < args.size(); ++i) {
        if (!name.empty()) {
            name += " ";
        }
        name += std::string(*args[i]);
    }
    auto result = requestSave(
        {SaveKind::Developer, *slot, std::move(name), true});
    _console.printLine(result.message);
}

void Game::consoleStartPazaak(const ConsoleArgs &args) {
    consoleCheckUsage(args, 0, 0, "");
    if (!_options.game.developer) {
        _console.printLine("pazaak: developer mode required");
        return;
    }
    if (_pazaakSession) {
        _console.printLine("pazaak: already active");
        return;
    }
    if (!_module || _screen != Screen::InGame) {
        _console.printLine("pazaak: no active in-game module");
        return;
    }

    std::shared_ptr<Object> selected(
        _pazaakDevelopmentSelectedObjectOverride.resolve());
    if (!selected) {
        if (auto area = _module->area()) {
            selected = area->selectedObject();
        }
    }

    std::string opponentName("Pazaak Opponent");
    if (selected && selected->type() == ObjectType::Creature) {
        if (!selected->name().empty()) {
            opponentName = selected->name();
        } else if (!selected->tag().empty()) {
            opponentName = selected->tag();
        }
    }

    if (!startDevelopmentPazaak(opponentName)) {
        _console.printLine("pazaak: development launch failed");
        return;
    }
    _console.printLine("pazaak: development match started against " + opponentName);
}

void Game::consoleMiniGameInfo(const ConsoleArgs &args) {
    auto area = getConsoleArea();
    if (!area->hasMinigame()) {
        _console.printLine("minigame: none");
        return;
    }
    const auto &mg = area->miniGame();
    _console.printLine(str(boost::format("minigame: type=%s track=%s models=%zu enemies=%zu obstacles=%zu movePerSec=%.1f lateralAccel=%.1f inertia=%d fov=%.1f")
                           % minigameTypeName(mg.type) % mg.player.trackResRef % mg.player.models.size()
                           % mg.enemies.size() % mg.obstacles.size() % mg.movementPerSec % mg.lateralAccel
                           % static_cast<int>(mg.useInertia) % mg.cameraViewAngle));
    const auto playerSlots = minigameScripts(mg.player.scripts);
    for (size_t slot = 0; slot < kMinigameSlotCount; ++slot) {
        const auto &script = playerSlots[slot];
        if (!script.empty()) {
            _console.printLine(str(boost::format("  player %s=%s") % minigameSlotName(static_cast<MinigameSlot>(slot)) % script));
        }
    }
    _console.printLine(str(boost::format("  running=%d") % static_cast<int>(_miniGame != nullptr)));
}

void Game::consoleStartSwoopRace(const ConsoleArgs &args) {
    consoleCheckUsage(args, 0, 0, "");
    auto area = _module ? _module->area() : nullptr;
    if (!area) {
        _console.printLine("swoop: no module loaded");
        return;
    }
    if (!area->hasMinigame() || area->miniGame().type != MinigameType::SwoopRace) {
        _console.printLine("swoop: current area has no swoop minigame");
        return;
    }
    // A race already running starts again from its creation scripts.
    endMiniGame();
    _console.printLine(startMiniGame() ? "swoop: race started" : "swoop: the race did not start");
}

void Game::consoleShowImGui(const ConsoleArgs &args) {
    consoleCheckUsage(args, 1, 1, "1|0");
    bool show = args.get<int>(1).value();
    _showImGui = show;
}

void Game::consoleCoopShareLogs(const ConsoleArgs &args) {
    consoleCheckUsage(args, 1, 1, "1|0|ask");
    std::string_view value = args[1].value();
    if (value == "ask") {
        _coopLogConsent.askAtStart = true;
        _coopLogPrompt = _coopLogPromptAllowed;
        _coopLogPromptDontAsk = false;
    } else if (value == "1" || value == "0") {
        _coopLogConsent.share = value == "1";
    } else {
        throw std::runtime_error("Usage: coopsharelogs 1|0|ask");
    }
    saveCoopLogConsent(coopLogConsentPath(), _coopLogConsent);
    _console.printLine(std::string("coopsharelogs: your log is ") + (_coopLogConsent.share ? "shared" : "not shared") +
                       " with the co-op host you join" + (_coopLogConsent.askAtStart ? "; asked at each start" : ""));
}

void Game::consoleNewGame(const ConsoleArgs &args) {
    consoleCheckUsage(args, 0, 1024, "[class slot 0-5] [name ...]");
    // Slot 2 is the male Soldier in KotOR and the male Jedi Guardian in TSL.
    int slot = 2;
    if (args.size() > 1) {
        auto parsed = args.get<int>(1);
        if (!parsed) {
            throw std::runtime_error("Usage: newgame [class slot 0-5] [name ...]");
        }
        slot = *parsed;
    }
    std::string name = args.size() > 2 ? joinConsoleArgs(args, 2) : std::string();
    startCharacterGeneration();
    if (!_charGen) {
        throw std::runtime_error("Character generation GUI is unavailable");
    }
    _charGen->finishQuickForAutomation(slot, std::move(name));
}

void Game::consoleShowPath(const ConsoleArgs &args) {
    consoleCheckUsage(args, 1, 1, "1|0");
    bool show = args.get<int>(1).value();
    setShowPath(show);
}

bool Game::menuThemesAvailable() const {
    return _gameId == resource::GameID::KotOR && hudPresentationId() == resource::GameID::TSL;
}

MenuThemeMode Game::menuThemeMode() const {
    auto value = _userSettings.get(kMenuThemeKey);
    auto mode = value ? parseMenuThemeMode(*value) : std::nullopt;
    return mode.value_or(MenuThemeMode::Rotate);
}

std::unique_ptr<MainMenu> Game::newThemedMainMenu(bool advanceTheme) {
    auto last = _userSettings.get(kMenuLastThemeKey);
    auto lastTheme = last ? parseMenuTheme(*last) : std::nullopt;
    auto theme = nextMenuTheme(menuThemeMode(), menuThemesAvailable(), lastTheme);
    if (!advanceTheme && lastTheme && nextMenuTheme(menuThemeMode(), menuThemesAvailable(), theme) == *lastTheme) {
        // Only the character rotates: keep the theme shown now.
        theme = *lastTheme;
    }
    _userSettings.set(kMenuLastThemeKey, menuThemeName(theme));
    _userSettings.save();
    auto menu = std::make_unique<MainMenu>(*this, _services, theme);
    try {
        menu->init();
    } catch (const std::exception &e) {
        error(str(boost::format("Error loading GUI: %s") % std::string(e.what())));
        return nullptr;
    }
    return menu;
}

void Game::switchMainMenuTheme() {
    // Idle: the next character every switch, the next theme every few.
    bool advanceTheme = ++_menuIdleSwitches % MenuThemeFade::kSwitchesPerTheme == 0;
    auto previousMusic = _mainMenu ? _mainMenu->musicResRef() : std::string();
    auto menu = newThemedMainMenu(advanceTheme);
    if (!menu) {
        return;
    }
    menu->beginThemeFadeIn();
    _mainMenu = std::move(menu);
    if (_mainMenu->musicResRef() != previousMusic) {
        playMusic(_mainMenu->musicResRef(), _mainMenu->musicClips());
    }
}

resource::GameID Game::hudPresentationId() const {
    switch (_options.game.hud) {
    case HudProfile::K1:
        // A K1 HUD in a K2 session has no resource set; the engine rejects it.
        return _gameId;
    case HudProfile::K2:
        // k2_ui_art_in_k1 off: a K1 session keeps K1's UI (upstream). The HUD
        // and menus load their layouts once, so this follows the toggle as
        // read at startup.
        if (_gameId == resource::GameID::TSL || (_services.gui.k2Guis && _k2UiArtAtStartup)) {
            return resource::GameID::TSL;
        }
        return _gameId;
    case HudProfile::Default:
    default:
        return _gameId;
    }
}

HudPresentationServices Game::hudPresentation() const {
    auto id = hudPresentationId();
    bool k2Set = id == resource::GameID::TSL && _gameId != resource::GameID::TSL &&
                 _services.gui.k2Guis && _services.gui.k2Resources;
    if (k2Set) {
        return {id, *_services.gui.k2Guis, *_services.gui.k2Resources};
    }
    return {id, _services.gui.guis, _services.resource};
}

} // namespace game

} // namespace reone

namespace reone {

namespace game {

// Party death (eval/spec/p1_game.md "Death screen").
static constexpr int kStrRefPartyKilled = 42351;
static constexpr int kStrRefNoSavedGames = 42491;
static constexpr int kStrRefMainMenu = 49466;
static constexpr int kStrRefLoadLastSave = 49467;
static constexpr int kStrRefLoadGameList = 49468;

static std::string textOr(resource::IStrings &strings, int strRef, const char *fallback) {
    std::string text = strings.getText(strRef);
    return text.empty() ? std::string(fallback) : text;
}

void Game::showDeathScreen() {
    if (!_confirmPopup) {
        _confirmPopup = tryLoadGUI<ConfirmPopup>();
    }
    if (!_confirmPopup) {
        warn("Game: no popup for the death screen; returning to the main menu");
        openMainMenu();
        return;
    }
    auto &strings = _services.resource.strings;
    // K1's line adds "Return to Main Menu." on a second line; the buttons
    // say what happens now.
    std::string message = textOr(strings, kStrRefPartyKilled, "Your entire party has been killed.");
    if (auto newline = message.find('\n'); newline != std::string::npos) {
        message.resize(newline);
    }
    setRelativeMouseMode(false);
    setCursorType(CursorType::Default);
    std::vector<ConfirmPopup::Choice> choices;
    // Party wipe (CO-OP_DESIGN.md): the area checkpoint first.
    if (canRetryArea()) {
        choices.push_back({"Retry this area", [this]() { chooseDefeatOption("retry"); }});
    }
    choices.push_back({textOr(strings, kStrRefLoadLastSave, "Load Last Saved Game"), [this]() { chooseDefeatOption("last"); }});
    choices.push_back({textOr(strings, kStrRefLoadGameList, "Go to Load Game List"), [this]() { chooseDefeatOption("load"); }});
    choices.push_back({textOr(strings, kStrRefMainMenu, "Main Menu"), [this]() { chooseDefeatOption("menu"); }});
    _confirmPopup->showChoices(message, std::move(choices));
}

namespace {

const SavedGame *areaCheckpoint(const std::vector<SavedGame> &saves) {
    for (const auto &save : saves) {
        if (save.slot == kAreaCheckpointSlot) {
            return &save;
        }
    }
    return nullptr;
}

} // namespace

bool Game::canRetryArea() const {
    if (!_module) {
        return false;
    }
    if (hasAsyncCheckpoint()) {
        return true;
    }
    auto saves = discoverSavedGames(_path);
    return areaCheckpoint(saves) != nullptr;
}

bool Game::retryArea() {
    if (!_module) {
        return false;
    }
    drainAsyncSave();
    auto saves = discoverSavedGames(_path);
    auto save = areaCheckpoint(saves);
    if (!save) {
        return false;
    }
    info("Game: retrying from the area checkpoint (" + save->metadata.lastModule + ")");
    return loadGame(save->descriptor);
}

bool Game::chooseDefeatOption(const std::string &choice) {
    if (_confirmPopup && _confirmPopup->isVisible()) {
        _confirmPopup->hide();
    }
    auto &strings = _services.resource.strings;
    if (choice == "retry" || choice == "last") {
        bool loaded = choice == "retry" ? retryArea() : loadLastSave();
        if (!loaded && _confirmPopup) {
            _confirmPopup->showChoices(
                choice == "retry" ? std::string("There is no area checkpoint yet.")
                                  : textOr(strings, kStrRefNoSavedGames, "You have no Saved Games."),
                {{"OK", [this]() { showDeathScreen(); }}});
        }
        return loaded;
    }
    if (choice == "load") {
        if (_coop && _coop->isHost()) {
            // Keep the session: the load list over the game, and the
            // clients follow whatever loads.
            openSaveLoad(SaveLoadMode::LoadFromInGame);
            return true;
        }
        openMainMenu();
        if (_saveLoad) {
            openSaveLoad(SaveLoadMode::LoadFromMainMenu);
        }
        return true;
    }
    if (choice == "menu") {
        endCoopSession();
        openMainMenu();
        return true;
    }
    return false;
}

bool Game::loadLastSave() {
    drainAsyncSave();
    auto saves = discoverSavedGames(_path);
    const SavedGame *latest = nullptr;
    std::filesystem::file_time_type latestTime;
    for (const auto &save : saves) {
        std::error_code ec;
        auto time = std::filesystem::last_write_time(save.descriptor.directory, ec);
        if (ec) {
            continue;
        }
        if (save.slot == kAreaCheckpointSlot) {
            continue; // "Load last save" is the player's saves; Retry is the checkpoint
        }
        if (!latest || time > latestTime || (time == latestTime && save.slot < latest->slot)) {
            latest = &save;
            latestTime = time;
        }
    }
    if (!latest) {
        return false;
    }
    info("Game: loading the last save, slot " + std::to_string(latest->slot));
    return loadGame(latest->descriptor);
}

// Autosave on module entry (modulesave.2da; eval/spec/c11_data.md "Autosave").
static constexpr auto kAutosaveInterval = std::chrono::minutes(15);

AutosaveOnEnter parseAutosaveOnEnter(const std::optional<std::string> &cell) {
    if (!cell) {
        return AutosaveOnEnter::Missing;
    }
    std::string value = boost::to_lower_copy(*cell);
    if (value == "force") {
        return AutosaveOnEnter::Force;
    }
    if (value == "no") {
        return AutosaveOnEnter::No;
    }
    if (value == "yes") {
        return AutosaveOnEnter::Yes;
    }
    return AutosaveOnEnter::Missing;
}

bool shouldAutosaveOnEnter(AutosaveOnEnter mode, bool autosaveOption, bool intervalElapsed) {
    switch (mode) {
    case AutosaveOnEnter::Force:
        return true;
    case AutosaveOnEnter::No:
        return false;
    case AutosaveOnEnter::Yes:
        return autosaveOption && intervalElapsed;
    case AutosaveOnEnter::Missing:
    default:
        return intervalElapsed;
    }
}

void Game::queueAutosaveOnEnter(const std::string &moduleName) {
    if (_coop && _coop->isClient()) {
        // Only the host saves in co-op (requestSave refuses a client).
        _autosaveOnEnterPending = false;
        return;
    }
    auto table = _services.resource.twoDas.get("modulesave");
    std::optional<std::string> cell;
    if (table) {
        int row = table->indexByLabel(boost::to_lower_copy(moduleName));
        if (row != -1) {
            cell = table->getStringOpt(row, "autosaveonenter");
        }
    }
    auto now = std::chrono::steady_clock::now();
    if (!_lastSaveClock) {
        // The interval counts from the start of the session.
        _lastSaveClock = now;
    }
    bool elapsed = now - *_lastSaveClock >= kAutosaveInterval;
    // The AutoSave game option defaults to on; there is no option screen
    // toggle for it yet.
    _autosaveOnEnterPending = shouldAutosaveOnEnter(parseAutosaveOnEnter(cell), true, elapsed);
    if (_autosaveOnEnterPending) {
        info("Game: autosave queued on entering '" + moduleName + "'");
    }
}

std::vector<std::string> modulesDeletedOnEnter(const resource::TwoDA &modulesave, const std::string &moduleName) {
    std::vector<std::string> result;
    std::string entered = boost::to_lower_copy(moduleName);
    int row = modulesave.indexByLabel(entered);
    if (row == -1) {
        return result;
    }
    auto group = modulesave.getStringOpt(row, "deletesavegrouponenter");
    if (!group || group->empty()) {
        return result;
    }
    for (int i = 0; i < modulesave.getRowCount(); ++i) {
        auto savegroup = modulesave.getStringOpt(i, "savegroup");
        if (!savegroup || *savegroup != *group) {
            continue;
        }
        std::string name = boost::to_lower_copy(
            modulesave.getString(i, "modulename", modulesave.rows()[i].label));
        if (!name.empty() && name != entered) {
            result.push_back(std::move(name));
        }
    }
    return result;
}

std::string loadScreenImage(const resource::TwoDA *loadscreens, const std::string &moduleName) {
    std::string name = boost::to_lower_copy(moduleName);
    if (loadscreens) {
        int row = loadscreens->indexByLabel(name);
        if (row != -1) {
            std::string image = boost::to_lower_copy(loadscreens->getString(row, "bmpresref"));
            if (!image.empty()) {
                return image;
            }
        }
    }
    return "load_" + name;
}

int loadScreenHint(const resource::TwoDA &hints, int row) {
    if (row < 0 || row >= hints.getRowCount()) {
        return -1;
    }
    return hints.getInt(row, "gameplayhint", -1);
}

void Game::deleteSaveGroupOnEnter(const std::string &moduleName) {
    auto table = _services.resource.twoDas.get("modulesave");
    if (!table) {
        return;
    }
    auto modules = modulesDeletedOnEnter(*table, moduleName);
    auto committed = _services.resource.director.committedSaveWorkingState();
    if (modules.empty() || !committed) {
        return;
    }
    auto candidate = resource::SaveWorkingStateCandidate::fromCommitted(committed);
    bool changed = false;
    for (const auto &name : modules) {
        for (auto type : {ResType::Sav, ResType::Rsv}) {
            ResourceId id(name, type);
            if (candidate.contains(id)) {
                candidate.erase(id);
                changed = true;
            }
        }
    }
    if (changed) {
        info("Game: dropped the cached states of save group entered from '" + moduleName + "'");
        _services.resource.director.adoptSaveWorkingState(candidate.freeze());
    }
}

void Game::processAutosaveOnEnter() {
    if (!_autosaveOnEnterPending) {
        return;
    }
    if (saveEligibility(false) != SaveEligibilityReason::None || _nextModule.size() > 0) {
        return;
    }
    _autosaveOnEnterPending = false;
    auto result = requestAutoSave();
    if (result.status == SaveStatus::Accepted) {
        _lastSaveClock = std::chrono::steady_clock::now();
    }
}

void Game::processCheckpointOnEnter() {
    // After the retail autosave (one save request at a time), never instead
    // of it. It does not count as a save for the autosave interval.
    if (!_checkpointOnEnterPending || _autosaveOnEnterPending || isSaveBusy()) {
        return;
    }
    if (saveEligibility(false) != SaveEligibilityReason::None || _nextModule.size() > 0) {
        return;
    }
    _checkpointOnEnterPending = false;
    requestSave({SaveKind::Checkpoint, kAreaCheckpointSlot, "Area checkpoint", false});
}

} // namespace game

} // namespace reone
