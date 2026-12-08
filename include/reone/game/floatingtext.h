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

#pragma once

#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include <glm/glm.hpp>

namespace reone {

namespace graphics {

class Font;

}

namespace game {

class Creature;
class Game;
class Object;
struct ServicesView;

/**
 * Target-anchored floating feedback shown over objects in the active area.
 */
class FloatingText {
public:
    FloatingText(Game &game, ServicesView &services) :
        _game(game),
        _services(services) {
    }

    void addDamage(const Object &object, int amount, int adjustedAmount, uint32_t damager);
    void addHeal(const Object &object, int amount);
    /**
     * A co-op guest's copy of a party member lost hit points on the host: the
     * amount over it. The guest runs no damage of its own (addDamage is the
     * host's), so this is how its screen shows its own party's losses.
     *
     * @param object the party member the text is shown over
     * @param amount the hit points lost
     */
    void addReplicaDamage(const Object &object, int amount);
    /**
     * A co-op guest was told of a hit the host ran (EventKind::CombatText):
     * the amount over its copy of the target. The caller picks whose hits
     * the screen shows (CoopSession::clientApplyEvent).
     *
     * @param object the object the text is shown over
     * @param amount the damage dealt
     * @param otherPlayer the other player's side dealt it: shown in that side's colour
     */
    void addRemoteDamage(const Object &object, int amount, bool otherPlayer);
    /** As addRemoteDamage, for an attack that missed `target`. */
    void addRemoteMiss(const Object &target, bool otherPlayer);
    void addMiss(const Creature &attacker, const Object &target);
    /**
     * Shows the experience a kill awarded, over the creature killed.
     *
     * @param object the object the text is shown over
     * @param amount the experience awarded
     */
    void addExperience(const Object &object, int amount);
    /** A line of script-supplied text floated over `object` (FloatingText*OnCreature). */
    void addMessage(const Object &object, const std::string &text);
    /** Whether `object` currently has `text` floating over it. */
    bool hasText(uint32_t objectId, const std::string &text) const;
    /** Whether `object` has `text` floating over it in the other player's colour (co-op). */
    bool hasOtherPlayerText(uint32_t objectId, const std::string &text) const;
    /**
     * Shows the level a creature has reached by levelling up by itself.
     *
     * @param object the object the text is shown over
     * @param level the creature's new level
     */
    void addLevelUp(const Object &object, int level);

    void update(float dt);
    void render();
    void reset();

    /**
     * Draws one floating text with a black edge: four black copies, each
     * shifted by one screen pixel towards a different diagonal, then the text
     * itself in its own colour on top. The copies share the text's alpha, so
     * the edge fades together with the text.
     *
     * @param draw draws the text at a position in a colour with alpha
     * @param position where the text itself is drawn
     * @param color the colour of the text itself
     * @param alpha the opacity of the text and of its edge
     * @param edge the edge's thickness in screen pixels: at 1, four diagonal
     *        copies; thicker, eight copies (the diagonals and the sides)
     */
    static void drawWithEdge(
        const std::function<void(const glm::vec3 &position, const glm::vec4 &color)> &draw,
        const glm::vec2 &position,
        const glm::vec3 &color,
        float alpha,
        float edge = 1.0f);

    /**
     * The opacity of text with \p remaining of its \p duration seconds left:
     * solid for the first part of its time, then fading out to nothing.
     */
    static float fadeAlpha(float remaining, float duration);

private:
    enum class Style {
        Damage,
        Heal,
        Miss,
        Experience,
        LevelUp,
        OtherPlayerDamage, // co-op: a hit by the other player's side
        OtherPlayerMiss,   // co-op: a miss by the other player's side
    };

    struct Entry {
        uint32_t objectId;
        std::string text;
        Style style;
        float remaining;
        int stack;
        std::optional<glm::vec2> anchorOffset;
    };

    Game &_game;
    ServicesView &_services;

    std::vector<Entry> _entries;
    std::shared_ptr<graphics::Font> _font;
    std::string _fontResRef;

    void add(const Object &object, std::string text, Style style);

    /** How long text of the style stays up, in seconds. */
    static float getDuration(Style style);
};

} // namespace game

} // namespace reone
