/* Copyright (c) 2026 The reone project contributors */

// Easter-egg stage props (easteregg.h): the table, the build, the click and
// the director that keeps the loaded area in step with them; and the host's
// co-op registration, which sends a prop to guests as an ownerless stand-in.

#include "reone/game/easteregg.h"

#include <algorithm>
#include <cmath>
#include <cstring>

#include <boost/algorithm/string.hpp>

#include "reone/game/action/playanimation.h"
#include "reone/game/coopsession.h"
#include "reone/game/coopstandin.h"
#include "reone/game/game.h"
#include "reone/game/object/area.h"
#include "reone/game/object/creature.h"
#include "reone/game/object/item.h"
#include "reone/game/object/module.h"
#include "reone/game/party.h"
#include "reone/scene/collision.h"
#include "reone/scene/node/model.h"
#include "reone/system/logutil.h"

namespace reone {

namespace game {

namespace {

// appearance.2da row 48, "Alien_Twilek_Male_01": the Twi'lek commoner's
// outfit (N_TwilekM, skin N_TwilekMA01), a dark top over bright orange
// trousers. Loud enough for him.
constexpr int kTwilekMaleOutfit = 48;

// heads.2da row 64 (twilek_m02): the commoner Twi'lek with the orange head,
// the one appearance row 450 ("Alien_Twilek_Male_Orange") uses. His lekku
// hang down like a Gungan's ears; that is as close as KotOR's own models
// come, and it is meant to look cheap.
constexpr int kOrangeTwilekHead = 64;

// Over the whole model (ModelSceneNode::setHiliteColor): the diffuse is
// multiplied by it and it is added as glow, so he comes out a flat,
// faintly glowing orange-tan. Crude on purpose.
const glm::vec3 kJarJarTint(0.62f, 0.40f, 0.18f);

float clampedLineSeconds(const std::string &line) {
    return std::clamp(1.5f + 0.06f * static_cast<float>(line.size()), 2.5f, 5.0f);
}

constexpr glm::vec3 kNoScale(1.0f);

// The Gungan job, on the Twi'lek head (twilek_m02, through heads.2da row
// 64). The head's skin follows its face bones, so pushing the upper mouth,
// jaw, mouth corners and nostrils forward and down pulls the face into a long
// drooping bill; the brows and lower lids go up and out, and the eyeballs
// go up into the bulges that makes and swell, eyelids gone. Offsets are in
// metres, in each bone's parent's space (y forward, z up). Picked on renders
// of the game's own model (tmp/jarjar-render, variant "e").
const std::vector<StagePropShape> kGunganShape {
    {"f_um_g", {0.0f, 0.14f, -0.05f}, {1.5f, 2.0f, 1.3f}},
    {"f_jaw_g", {0.0f, 0.11f, -0.075f}, {1.4f, 1.8f, 1.2f}},
    {"f_lmc_g", {-0.018f, 0.1f, -0.055f}, kNoScale},
    {"f_rmc_g", {0.018f, 0.1f, -0.055f}, kNoScale},
    {"f_lns_g", {-0.005f, 0.07f, -0.01f}, kNoScale},
    {"f_rns_g", {0.005f, 0.07f, -0.01f}, kNoScale},
    {"teethUa", {0.0f, 0.13f, -0.05f}, kNoScale},
    {"f_llweye_g", {-0.012f, -0.005f, 0.045f}, kNoScale},
    {"f_rlweye_g", {0.012f, -0.005f, 0.045f}, kNoScale},
    {"f_lbrw_g", {-0.02f, -0.01f, 0.065f}, kNoScale},
    {"f_rbrw_g", {0.02f, -0.01f, 0.065f}, kNoScale},
    {"f_mdbrw_g", {0.0f, -0.005f, 0.03f}, kNoScale},
    {"eyeLA", {-0.024f, 0.035f, 0.065f}, glm::vec3(2.3f)},
    {"eyeRA", {0.024f, 0.035f, 0.065f}, glm::vec3(2.3f)},
    {"eyeLlid", glm::vec3(0.0f), glm::vec3(0.01f)},
    {"eyeRlid", glm::vec3(0.0f), glm::vec3(0.01f)},
};

// Over his head (the bulges reach about 2 m): pink tubes, a cyan blinker.
const StagePropSign kJarJarSign {
    "JAR JAR WILL DESTROY THE UNIVERSE",
    "(BY ACCIDENT)",
    glm::vec3(1.0f, 0.18f, 0.72f),
    glm::vec3(0.2f, 0.95f, 1.0f),
    2.2f,
};

// The flicker: a 6 s cycle that hums and stutters off three times near its
// end; the small line blinks once a second.
constexpr float kSignCycle = 6.0f;
constexpr float kSignOff[][2] {{4.0f, 4.07f}, {4.15f, 4.25f}, {4.4f, 4.45f}};

} // namespace

StagePropSignFrame stagePropSignFrame(float seconds) {
    StagePropSignFrame frame;
    float phase = std::fmod(seconds, kSignCycle);
    if (phase < 0.0f) {
        phase += kSignCycle;
    }
    for (const auto &off : kSignOff) {
        if (phase >= off[0] && phase < off[1]) {
            frame.lit = false;
        }
    }
    // The hum: a quick wobble between 0.8 and 1.
    frame.glow = frame.lit ? 0.9f + 0.1f * std::sin(phase * 2.0f * 3.14159265f * 7.0f) : 0.0f;
    float blink = std::fmod(phase, 1.0f);
    frame.smallLit = blink < 0.6f;
    return frame;
}

std::vector<StagePropSignView> stagePropSigns(Game &game) {
    std::vector<StagePropSignView> result;
    auto module = game.module();
    auto area = module ? module->area() : nullptr;
    if (!area) {
        return result;
    }
    const auto &rows = stagePropRows();
    for (const auto &object : area->getObjectsByType(ObjectType::Creature)) {
        auto &creature = static_cast<Creature &>(*object);
        const int row = creature.stagePropRow();
        if (row < 0 || row >= static_cast<int>(rows.size()) || !rows[row].sign.text) {
            continue;
        }
        // A prop on its way out (the option went off) takes its sign with it.
        if (!creature.visible() || creature.isDead() || area->isObjectPendingDestruction(creature)) {
            continue;
        }
        // Over the model as drawn (a replica's scene node may lead its position).
        glm::vec3 feet = creature.sceneNode() ? creature.sceneNode()->origin() : creature.position();
        result.push_back({creature.id(), feet + glm::vec3(0.0f, 0.0f, rows[row].sign.height), &rows[row].sign});
    }
    return result;
}

const std::vector<StagePropRow> &stagePropRows() {
    static const std::vector<StagePropRow> rows {
        // The Taris apartment (the hideout, tar_m02af): the west corner, off
        // Carth's and Bastila's marks and out of the way of the scenes that
        // play there (the spot the removed Shepard cameo stood on: picked from the
        // walkmesh a metre off the walls and at least 2 m from every
        // waypoint, creature, door, placeable and trigger the module authors).
        {"jarjar",
         "tar_m02af",
         "Taris apartment",
         "Jar Jar Binks",
         kTwilekMaleOutfit,
         kOrangeTwilekHead,
         0,
         79.8f, 140.8f, 0.0f,
         -90.0f,
         "pause3",
         kJarJarTint,
         kGunganShape,
         {"Meesa Jar Jar Binks!",
          "Ex-squeeze me!",
          "Meesa not supposed to be in dis game.",
          "Yousa no tell da Sith meesa here, okeyday?",
          "Meesa stay in da corner. Meesa no trouble!",
          "Bombad hideout yousa got!"},
         kJarJarSign},
    };
    return rows;
}

std::vector<int> stagePropsWanted(const std::string &module, bool enabled) {
    std::vector<int> wanted;
    if (!enabled) {
        return wanted;
    }
    auto name = boost::to_lower_copy(module);
    const auto &rows = stagePropRows();
    for (int i = 0; i < static_cast<int>(rows.size()); ++i) {
        if (name == rows[i].module) {
            wanted.push_back(i);
        }
    }
    return wanted;
}

std::string stagePropTemplate(int row) {
    return std::string(kCoopStagePropPrefix) + stagePropRows().at(row).key;
}

int stagePropRowForTemplate(const std::string &templ) {
    const size_t prefix = std::strlen(kCoopStagePropPrefix);
    if (templ.size() <= prefix || templ.compare(0, prefix, kCoopStagePropPrefix) != 0) {
        return -1;
    }
    auto key = templ.substr(prefix);
    const auto &rows = stagePropRows();
    for (int i = 0; i < static_cast<int>(rows.size()); ++i) {
        if (key == rows[i].key) {
            return i;
        }
    }
    return -1;
}

namespace {

bool poseAnimation(const std::string &pose, AnimationType &animation) {
    if (pose == "pause1") {
        animation = AnimationType::LoopingPause;
    } else if (pose == "pause2") {
        animation = AnimationType::LoopingPause2;
    } else if (pose == "pause3") {
        animation = AnimationType::LoopingPause3;
    } else if (pose == "listen") {
        animation = AnimationType::LoopingListen;
    } else if (pose == "ready") {
        animation = AnimationType::LoopingReady;
    } else {
        return false;
    }
    return true;
}

} // namespace

void makeStageProp(Game &game, Creature &creature, int row) {
    const auto &spec = stagePropRows().at(row);
    creature.setStagePropRow(row);
    creature.setTag(kStagePropTag);
    creature.setName(spec.name);
    creature.setConversation(std::string());
    creature.setOnHeartbeat(std::string());
    creature.setOnSpawn(std::string());
    creature.setOnDeath(std::string());
    creature.setOnNotice(std::string());
    creature.setOnEndRound(std::string());
    creature.setOnSpellAt(std::string());
    creature.setOnAttacked(std::string());
    creature.setOnDamaged(std::string());
    creature.setOnDisturbed(std::string());
    creature.setOnEndDialogue(std::string());
    creature.setOnRested(std::string());
    creature.setOnBlocked(std::string());
    creature.setOnDialogue(std::string());
    creature.setFaction(Faction::Player);
    creature.setPuppet(true);   // outside every party table
    creature.setPlotFlag(true); // nothing can hurt him
    creature.setImmortal(true);
    for (const auto &[slot, item] : creature.equipment()) {
        if (item) {
            item->setDropable(false);
        }
    }
}

std::shared_ptr<Creature> buildStageProp(Game &game, int row) {
    const auto &spec = stagePropRows().at(row);
    auto prop = game.newCreature();
    prop->setPC(false); // MERGE-NOTE(tests): upstream creatures start as PCs, whose maximum is a level history we do not build
    prop->setGender(static_cast<Gender>(spec.gender));
    prop->setAppearance(spec.appearance);
    if (spec.head >= 0) {
        prop->setHeadOverride(spec.head);
    }
    try {
        prop->loadAppearance();
    } catch (const std::exception &e) {
        // Without the model he still stands there (and says his lines).
        warn(std::string("Easter egg: ") + spec.name + "'s appearance did not load: " + e.what());
    }
    prop->setMaxHitPoints(10);
    prop->setCurrentHitPoints(10);
    makeStageProp(game, *prop, row);
    AnimationType animation;
    if (poseAnimation(spec.pose, animation)) {
        // An hour of it: the pose holds until the area unloads.
        prop->addAction(game.newAction<PlayAnimationAction>(static_cast<int>(animation), 1.0f, 3600.0f));
    }
    return prop;
}

int dressStageProp(Creature &creature) {
    if (!creature.isStageProp()) {
        return 0;
    }
    const auto &spec = stagePropRows().at(creature.stagePropRow());
    auto node = creature.sceneNode();
    if (!node || node->type() != scene::SceneNodeType::Model) {
        return 0;
    }
    auto &model = static_cast<scene::ModelSceneNode &>(*node);
    // A new model (an appearance reload) comes without them: put them back.
    if (spec.tint != glm::vec3(0.0f) && (!model.hiliteColor() || *model.hiliteColor() != spec.tint)) {
        model.setHiliteColor(spec.tint);
    }
    scene::ModelSceneNode *head = nullptr;
    if (auto *attached = model.getAttachment("headhook"); attached && attached->type() == scene::SceneNodeType::Model) {
        head = static_cast<scene::ModelSceneNode *>(attached);
    }
    int shaped = 0;
    for (const auto &shape : spec.shape) {
        if (model.hasNodeShape(shape.node) || (head && head->hasNodeShape(shape.node))) {
            ++shaped;
            continue;
        }
        if (model.setNodeShape(shape.node, shape.offset, shape.scale) ||
            (head && head->setNodeShape(shape.node, shape.offset, shape.scale))) {
            ++shaped;
        }
    }
    return shaped;
}

std::string stagePropClicked(Game &game, Creature &creature) {
    if (!creature.isStageProp()) {
        return std::string();
    }
    const auto &spec = stagePropRows().at(creature.stagePropRow());
    if (spec.lines.empty()) {
        return std::string();
    }
    // Each row cycles through its lines, whoever clicks.
    static std::map<int, size_t> next;
    size_t &index = next[creature.stagePropRow()];
    std::string line = spec.lines[index % spec.lines.size()];
    index = (index + 1) % spec.lines.size();
    if (game.floatingTextEnabled()) {
        game.floatingText().addMessage(creature, line);
    } else {
        // Floating text is off: the bark bubble says it instead.
        game.setBarkBubbleText(line, clampedLineSeconds(line), creature.id());
    }
    return line;
}

// Director

void StagePropDirector::forget() {
    _area = nullptr;
    _module.clear();
    _spawned.clear();
    _noFloorWarned.clear();
}

std::vector<int> StagePropDirector::active() const {
    std::vector<int> result;
    for (const auto &[row, id] : _spawned) {
        if (id) {
            result.push_back(row);
        }
    }
    return result;
}

std::shared_ptr<Creature> StagePropDirector::creatureFor(Game &game, int row) const {
    auto found = _spawned.find(row);
    return found != _spawned.end() && found->second ? game.getObjectById<Creature>(found->second) : nullptr;
}

void StagePropDirector::update(Game &game) {
    auto module = game.module();
    auto area = module ? module->area() : nullptr;
    if (!area || !game.party().getLeader()) {
        forget();
        return;
    }
    if (area.get() != _area || module->name() != _module) {
        forget();
        _area = area.get();
        _module = module->name();
    }
    // The look, on this screen's props (a guest's replicas too): a model
    // loaded or reloaded since the last look comes without it.
    for (const auto &object : area->getObjectsByType(ObjectType::Creature)) {
        auto &creature = static_cast<Creature &>(*object);
        if (creature.isStageProp()) {
            dressStageProp(creature);
        }
    }
    auto *coop = game.coop();
    if (coop && coop->isClient()) {
        // The host's props arrive as replicated stand-ins; any of our own
        // from before the session (single player) leave.
        std::vector<int> own;
        for (const auto &[row, id] : _spawned) {
            own.push_back(row);
        }
        for (int row : own) {
            despawn(game, *area, row);
        }
        _spawned.clear();
        return;
    }
    auto wanted = stagePropsWanted(_module, game.options().game.easterEggs);
    std::vector<int> gone;
    for (const auto &[row, id] : _spawned) {
        if (std::find(wanted.begin(), wanted.end(), row) == wanted.end()) {
            gone.push_back(row);
        }
    }
    for (int row : gone) {
        despawn(game, *area, row);
        _spawned.erase(row);
    }
    // Not during a conversation's setup frames or a movie: the area is ready once the screen is the game's.
    auto screen = game.currentScreen();
    if (!lenient && screen != Game::Screen::InGame && screen != Game::Screen::Conversation) {
        return;
    }
    for (int row : wanted) {
        if (!_spawned.count(row)) {
            spawn(game, *area, row);
        }
    }
}

void StagePropDirector::despawn(Game &game, Area &area, int row) {
    auto found = _spawned.find(row);
    if (found == _spawned.end() || !found->second) {
        return;
    }
    auto creature = game.getObjectById<Creature>(found->second);
    if (!creature) {
        return;
    }
    if (auto *coop = game.coop()) {
        coop->hostForgetStageProp(creature->id());
    }
    creature->clearAllActions();
    area.destroyObject(*creature);
    info(std::string("Easter egg: ") + stagePropRows().at(row).name + " leaves the " + stagePropRows().at(row).scene);
}

void StagePropDirector::spawn(Game &game, Area &area, int row) {
    const auto &spec = stagePropRows().at(row);
    _spawned[row] = 0; // spent whatever happens below; respawned only after the row stops being wanted
    // On the floor, exactly there (the ray starts a little above the spot, so a floor a
    // few decimetres higher than the table's z still counts): a spot the walkmesh does
    // not have gets no prop.
    scene::Collision collision;
    bool floor = false;
    for (float lift : {0.0f, 0.6f, 1.5f}) {
        if (area.graph().testElevation(glm::vec3(spec.x, spec.y, spec.z + lift), collision)) {
            floor = true;
            break;
        }
    }
    if (!floor) {
        // The room's walkmesh may not be streamed in yet: try again on a later look; say so once.
        if (_noFloorWarned.insert(row).second) {
            warn(std::string("Easter egg: no floor at the ") + spec.scene + " spot yet; " + spec.name + " waits for it");
        }
        _spawned.erase(row);
        return;
    }
    std::shared_ptr<Creature> prop;
    try {
        prop = buildStageProp(game, row);
    } catch (const std::exception &e) {
        warn(std::string("Easter egg: cannot build ") + spec.name + ": " + e.what());
        return;
    }
    if (!prop) {
        return;
    }
    prop->setFacing(glm::radians(spec.yaw));
    prop->setPosition(collision.intersection);
    area.add(prop);
    dressStageProp(*prop);
    _spawned[row] = prop->id();
    if (auto *coop = game.coop()) {
        coop->hostRegisterStageProp(prop->id(), stagePropTemplate(row));
    }
    info(std::string("Easter egg: ") + spec.name + " at the " + spec.scene + " (" + std::to_string(prop->position().x) + ", " +
         std::to_string(prop->position().y) + ", " + std::to_string(prop->position().z) + ")");
}

// Co-op host: a prop goes out as a stand-in with no owner (its own source),
// the template field naming its row; the client builds the same prop.

void CoopSession::hostRegisterStageProp(uint32_t creatureId, const std::string &templ) {
    if (!isHost() || !creatureId) {
        return;
    }
    _standInSource[creatureId] = creatureId;
    _standInTemplate[creatureId] = templ;
}

void CoopSession::hostForgetStageProp(uint32_t creatureId) {
    if (!isHost() || !creatureId) {
        return;
    }
    hostReleaseStandInIds(creatureId);
}

std::shared_ptr<Object> CoopSession::clientSpawnStageProp(Replica &replica, int row) {
    const auto &s = replica.state;
    auto module = _game.module();
    if (!module || !module->area()) {
        return nullptr;
    }
    std::shared_ptr<Creature> prop;
    try {
        prop = buildStageProp(_game, row);
    } catch (const std::exception &e) {
        warn(std::string("Co-op: cannot build the easter-egg prop: ") + e.what());
        return nullptr;
    }
    if (!prop) {
        return nullptr;
    }
    prop->clearAllActions(); // the host's pose follows with its state
    prop->setPosition(glm::vec3(s.position.x, s.position.y, s.position.z));
    prop->setFacing(s.facing);
    module->area()->add(prop);
    dressStageProp(*prop);
    replica.spawned = true;
    return prop;
}

} // namespace game

} // namespace reone
