/* Copyright (c) 2026 The reone project contributors */

#pragma once

#include <cstdint>
#include <map>
#include <memory>
#include <set>
#include <string>
#include <vector>

#include <glm/glm.hpp>

namespace reone {

namespace game {

class Area;
class Creature;
class Game;

/**
 * Easter-egg stage props: a few deliberately silly extras who stand in a
 * corner of a place, built from the game's own appearances, and do nothing
 * but say a line when clicked. The first is "Jar Jar Binks" in the Taris
 * apartment: an orange Twi'lek tinted orange some more, his face bones
 * pulled into a long drooping bill and his eyes pushed up into bulges on
 * top of his head (ModelSceneNode::setNodeShape), so he reads as a cheap
 * Gungan.
 *
 * A prop is inert, the same rules for every row:
 *
 * - not in the party, not recruitable, not attackable (plot, immortal, and
 *   nothing perceives it), no scripts, no conversation, no tag any script
 *   keys on (kStagePropTag);
 * - invisible to script searches (nearest creature or object, objects in an
 *   area or a shape, faction members): see Creature::isStageProp;
 * - clicking it floats one of its lines over it, text only (the bark bubble
 *   when floating text is off), cycling through them;
 * - spawned by the host (or in single player) when the Easter eggs option is
 *   on, replicated to co-op guests as an ownerless stand-in whose template
 *   field names the row (kCoopStagePropPrefix + key), gone when the area
 *   unloads or the option goes off (guests drop the replica with it), and
 *   never written into a save.
 *
 * The table is our own data: module, spot, facing, pose, look and lines.
 */

/** User setting (reone_settings.ini) behind Options > Gameplay > "Easter eggs"; on by default. */
constexpr const char *kEasterEggsSetting = "optgameplay.CB_EASTEREGGS";

/** The tag of every stage prop: nothing in the game keys on it. */
constexpr const char *kStagePropTag = "botf_stage_prop";

/**
 * The template field of a stage prop on the co-op wire starts with this; the
 * row's key follows ("coop_egg_jarjar"). A template name is 1-16 of a-z,
 * 0-9 and _ (isCoopTemplateName), so a key is at most 7 characters.
 */
constexpr const char *kCoopStagePropPrefix = "coop_egg_";

/** One node of a prop's models reshaped (ModelSceneNode::setNodeShape). */
struct StagePropShape {
    const char *node;  // node name in the body model or the head attachment
    glm::vec3 offset;  // metres, in the node's parent's space
    glm::vec3 scale;   // in the node's own space
};

/**
 * A tacky neon sign floating over a prop. The HUD draws it on each screen
 * from the local prop (a guest's replica too), so it needs nothing on the wire.
 */
struct StagePropSign {
    const char *text {nullptr};    // the big line; null: no sign
    const char *subtext {nullptr}; // a smaller line under it that blinks; null: none (not "small": a Windows macro)
    glm::vec3 colour {0.0f};       // the big line's neon
    glm::vec3 subtextColour {0.0f}; // the small line's neon
    float height {0.0f};           // metres over the prop's feet
};

/** How a sign is lit at a moment: it hums, stutters off now and then, and its small line blinks. */
struct StagePropSignFrame {
    bool lit {true};      // the big line's tubes are on
    float glow {1.0f};    // their brightness, 0 to 1 (0 when off)
    bool smallLit {true}; // the small line is on
};

/** The sign's flicker at `seconds` (any clock). Deterministic and periodic. */
StagePropSignFrame stagePropSignFrame(float seconds);

/** A sign to draw this frame: its prop and the world point it hangs at. */
struct StagePropSignView {
    uint32_t creatureId {0};
    glm::vec3 anchor {0.0f};
    const StagePropSign *sign {nullptr};
};

/** The signs over the visible stage props of the loaded area, host or guest. */
std::vector<StagePropSignView> stagePropSigns(Game &game);

struct StagePropRow {
    const char *key;        // short id, a-z 0-9 _, at most 7 characters (the wire template)
    const char *module;     // module resref, lower case
    const char *scene;      // what the place is (documentation, logs)
    const char *name;       // the name shown when hovered
    int appearance;         // appearance.2da row
    int head;               // heads.2da row over the appearance's own; -1: its own
    int gender;             // Gender
    float x, y, z;          // metres; z is where the floor roughly is, it lands on the walkmesh
    float yaw;              // degrees counter-clockwise from +y (0 faces +y, 90 faces -x)
    const char *pose;       // idle pose: "stand", "pause1", "pause2", "pause3", "listen", "ready"
    glm::vec3 tint;         // a crude hilite tint over the whole model; all zero: none
    std::vector<StagePropShape> shape; // nodes reshaped on his models
    std::vector<const char *> lines; // what a click floats over it, in turn
    StagePropSign sign;     // a neon sign over it; text null: none
};

const std::vector<StagePropRow> &stagePropRows();

/** Indices into stagePropRows() of the props that stand in this module. Deterministic. */
std::vector<int> stagePropsWanted(const std::string &module, bool enabled);

/** The wire template of a row ("coop_egg_jarjar"). */
std::string stagePropTemplate(int row);

/** The row a wire template names, or -1. */
int stagePropRowForTemplate(const std::string &templ);

/**
 * The prop as a creature (not added to an area): the row's name and look,
 * inert (makeStageProp), the pose started. Never null for a valid row.
 */
std::shared_ptr<Creature> buildStageProp(Game &game, int row);

/** Turns a creature into the row's stage prop: the exclusions, name, tag. Shared with the guest's build. */
void makeStageProp(Game &game, Creature &creature, int row);

/**
 * The row's look on the creature's model: the tint, and the node shapes on
 * the body model or its head attachment. Only what is not there yet (a model
 * loaded or reloaded since comes without). Returns how many shapes are on.
 */
int dressStageProp(Creature &creature);

/** A click on a prop: its next line floats over it (or barks). Returns the line shown, empty for none. */
std::string stagePropClicked(Game &game, Creature &creature);

/**
 * Keeps the stage props of the loaded area in step with the table and the
 * Easter eggs option. Game::tick runs update a few times a second; clients
 * of a co-op session leave the spawning to the host (they see props as
 * replicated stand-ins) and only keep the look on.
 */
class StagePropDirector {
public:
    /** Tests: no screen is required (the test engine has none). */
    bool lenient {false};

    void update(Game &game);

    /** Forget the area (it unloaded: its objects went with it). */
    void forget();

    /** Row indices of the props standing in the loaded area. */
    std::vector<int> active() const;

    std::shared_ptr<Creature> creatureFor(Game &game, int row) const;

private:
    const Area *_area {nullptr};
    std::string _module;
    std::map<int, uint32_t> _spawned; // row -> creature id (0: spent, not respawned until the row stops being wanted)
    std::set<int> _noFloorWarned;

    void despawn(Game &game, Area &area, int row);
    void spawn(Game &game, Area &area, int row);
};

} // namespace game

} // namespace reone
