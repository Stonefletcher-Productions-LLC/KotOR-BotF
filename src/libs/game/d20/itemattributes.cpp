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

#include "reone/game/d20/itemattributes.h"
#include "reone/game/d20/spells.h"
#include "reone/game/di/services.h"
#include "reone/game/object/item.h"

namespace reone {
namespace game {

bool ItemAttributes::ItemById::operator()(const std::shared_ptr<Item> &a, const std::shared_ptr<Item> &b) const {
    if (a && b && a->id() != b->id()) {
        return a->id() < b->id();
    }
    return std::less<const Item *>()(a.get(), b.get());
}

std::optional<std::pair<ItemAttributes::Kind, std::shared_ptr<Spell>>> ItemAttributes::classify(const Item &item, GameServices &game) {
    std::optional<SpellType> spellType = item.activateSpell();
    if (!spellType) {
        return std::nullopt;
    }
    std::shared_ptr<Spell> spell = game.spells.get(spellType.value());
    if (!spell) {
        return std::nullopt;
    }
    if (spell->hostile) {
        return std::make_pair(Kind::Attacking, std::move(spell));
    }
    if (spell->itemTargeting) {
        return std::make_pair(Kind::Defensive, std::move(spell));
    }
    return std::make_pair(Kind::Healing, std::move(spell));
}

void ItemAttributes::addItem(std::shared_ptr<Item> item, GameServices &game) {
    auto kind = classify(*item, game);
    if (!kind) {
        return;
    }
    switch (kind->first) {
    case Kind::Attacking:
        _attackingSpells.emplace(std::move(item), std::move(kind->second));
        break;
    case Kind::Defensive:
        _defensiveSpells.emplace(std::move(item), std::move(kind->second));
        break;
    default:
        _healingSpells.emplace(std::move(item), std::move(kind->second));
        break;
    }
}

void ItemAttributes::removeItem(std::shared_ptr<Item> item) {
    _healingSpells.erase(item);
    _defensiveSpells.erase(item);
    _attackingSpells.erase(item);
}

const ItemAttributes::ItemSpells &ItemAttributes::spells(Kind kind) const {
    switch (kind) {
    case Kind::Healing:
        return _healingSpells;
    case Kind::Defensive:
        return _defensiveSpells;
    default:
        return _attackingSpells;
    }
}

ItemAttributes::ItemSpells ItemAttributes::merge(const ItemSpells &own, const ItemSpells *shared) {
    ItemSpells result(own);
    if (shared) {
        result.insert(shared->begin(), shared->end());
    }
    return result;
}

} // namespace game
} // namespace reone
