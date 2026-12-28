/* Copyright (c) 2026 The reone project contributors */

// Co-op progression (CO-OP_DESIGN.md items 4 and 5): the character sheet a
// client needs for its companion's screens, and the client's level-up, which
// the host checks against its own rules before applying.

#include "reone/game/coopprogress.h"

#include <algorithm>
#include <set>

#include <boost/algorithm/string.hpp>

#include "reone/game/d20/attributes.h"
#include "reone/game/d20/class.h"
#include "reone/game/d20/classes.h"
#include "reone/game/d20/feats.h"
#include "reone/game/d20/forms.h"
#include "reone/game/d20/k2feats.h"
#include "reone/game/d20/prestige.h"
#include "reone/game/d20/spells.h"
#include "reone/game/game.h"
#include "reone/game/coopreplication.h"
#include "reone/game/object/creature.h"
#include "reone/game/object/item.h"
#include "reone/resource/k2merge.h"

using namespace reone::net;

namespace reone {

namespace game {

namespace {

constexpr size_t kMaxChoiceList = 12;
constexpr int kSkillCount = 8;
constexpr int kAbilityCount = 6;

bool parseInt(const std::string &text, int lo, int hi, int &out) {
    if (text.empty() || text.size() > 6) {
        return false;
    }
    size_t start = text[0] == '-' ? 1 : 0;
    if (start == text.size() ||
        !std::all_of(text.begin() + start, text.end(), [](unsigned char c) { return std::isdigit(c) != 0; })) {
        return false;
    }
    int value = std::stoi(text);
    if (value < lo || value > hi) {
        return false;
    }
    out = value;
    return true;
}

bool parseList(const std::string &text, std::vector<int> &out) {
    out.clear();
    if (text.empty()) {
        return true;
    }
    std::vector<std::string> parts;
    boost::split(parts, text, boost::is_any_of(","));
    if (parts.size() > kMaxChoiceList) {
        return false;
    }
    for (const auto &part : parts) {
        int value = 0;
        if (!parseInt(part, 0, 65535, value)) {
            return false;
        }
        out.push_back(value);
    }
    return true;
}

std::string joinList(const std::vector<int> &values) {
    std::string out;
    for (size_t i = 0; i < values.size(); ++i) {
        if (i) {
            out += ",";
        }
        out += std::to_string(values[i]);
    }
    return out;
}

// The class's own skill list, or a Class Skill feat (K2 merge) the character
// owns: as the level-up skills screen decides.
bool isClassSkill(const CreatureClass &clazz, const CreatureAttributes &attributes, SkillType skill) {
    if (clazz.isClassSkill(skill)) {
        return true;
    }
    auto feat = k2feats::classSkillFeat(skill);
    return feat != FeatType::Invalid && attributes.hasFeat(feat);
}

// K2 Force forms due at the new Force-class level (K2 merge only), as the
// level-up screen grants them.
void grantDueForms(Game &game, CreatureAttributes &attributes, int goodEvil) {
    if (!game.k2ContentInK1()) { // the merge mounted and k2_content_in_k1 on
        return;
    }
    ClassType line = ClassType::Invalid;
    int forceLevel = 0;
    for (const auto &[clazz, level] : attributes.classLevels()) {
        if (clazz->forcePointsPerLevel() <= 0) {
            continue;
        }
        forceLevel += level;
        if (prestige::isPrestigeClass(clazz->type()) || line == ClassType::Invalid) {
            line = clazz->type();
        }
    }
    for (int form : forms::formsDue(line, forceLevel, goodEvil)) {
        attributes.addSpell(static_cast<SpellType>(form));
    }
}

} // namespace

std::string encodeCoopLevelUp(const CoopLevelUpChoice &choice) {
    std::string skills;
    for (const auto &[skill, ranks] : choice.skills) {
        if (!skills.empty()) {
            skills += ",";
        }
        skills += std::to_string(skill) + ":" + std::to_string(ranks);
    }
    return "c" + std::to_string(choice.clazz) + "|a" + std::to_string(choice.ability) + "|s" + skills + "|f" +
           joinList(choice.feats) + "|p" + joinList(choice.powers);
}

bool decodeCoopLevelUp(const std::string &text, CoopLevelUpChoice &choice) {
    choice = CoopLevelUpChoice();
    if (text.size() > kMaxStringBytes) {
        return false;
    }
    std::vector<std::string> parts;
    boost::split(parts, text, boost::is_any_of("|"));
    if (parts.size() != 5 || parts[0].rfind("c", 0) != 0 || parts[1].rfind("a", 0) != 0 || parts[2].rfind("s", 0) != 0 ||
        parts[3].rfind("f", 0) != 0 || parts[4].rfind("p", 0) != 0) {
        return false;
    }
    if (!parseInt(parts[0].substr(1), 0, 255, choice.clazz) || !parseInt(parts[1].substr(1), -1, kAbilityCount - 1, choice.ability)) {
        return false;
    }
    auto skills = parts[2].substr(1);
    if (!skills.empty()) {
        std::vector<std::string> entries;
        boost::split(entries, skills, boost::is_any_of(","));
        if (entries.size() > static_cast<size_t>(kSkillCount)) {
            return false;
        }
        for (const auto &entry : entries) {
            auto colon = entry.find(':');
            int skill = 0;
            int ranks = 0;
            if (colon == std::string::npos || !parseInt(entry.substr(0, colon), 0, kSkillCount - 1, skill) ||
                !parseInt(entry.substr(colon + 1), 1, 60, ranks) || choice.skills.count(skill)) {
                return false;
            }
            choice.skills[skill] = ranks;
        }
    }
    if (!parseList(parts[3].substr(1), choice.feats) || !parseList(parts[4].substr(1), choice.powers)) {
        return false;
    }
    return true;
}

CoopLevelUpChoice coopLevelUpDiff(const CreatureAttributes &before, const CreatureAttributes &after, int clazz) {
    CoopLevelUpChoice choice;
    choice.clazz = clazz;
    for (int ability = 0; ability < kAbilityCount; ++ability) {
        auto type = static_cast<Ability>(ability);
        if (after.getAbilityScore(type) > before.getAbilityScore(type)) {
            choice.ability = ability;
        }
    }
    for (int skill = 0; skill < kSkillCount; ++skill) {
        auto type = static_cast<SkillType>(skill);
        int added = after.getSkillRank(type) - before.getSkillRank(type);
        if (added > 0) {
            choice.skills[skill] = added;
        }
    }
    for (auto feat : after.feats()) {
        if (!before.hasFeat(feat)) {
            choice.feats.push_back(static_cast<int>(feat));
        }
    }
    for (auto spell : after.spells()) {
        if (!before.hasSpell(spell)) {
            choice.powers.push_back(static_cast<int>(spell));
        }
    }
    return choice;
}

CommandReject validateCoopLevelUp(Game &game, const Creature &companion, int hostLevel,
                                  const CoopLevelUpChoice &choice, CreatureAttributes &result, std::string *why) {
    // Each refusal says which check failed, for the host's log (v0.2.17
    // playtest: a guest's level-up was refused three times with no clue why).
    auto refuse = [why](CommandReject reason, const std::string &text) {
        if (why) {
            *why = text;
        }
        return reason;
    };
    const auto &before = companion.attributes();
    int level = before.getAggregateLevel();
    if (!companion.isLevelUpPending()) {
        return refuse(CommandReject::LevelUpUnavailable,
                      "no level-up pending at level " + std::to_string(level) + " with " + std::to_string(companion.xp()) + " XP");
    }
    if (level + 1 > hostLevel) {
        return refuse(CommandReject::LevelUpUnavailable,
                      "level " + std::to_string(level + 1) + " would pass the cap of " + std::to_string(hostLevel));
    }
    auto &services = game.services().game;
    if (choice.clazz < 0 || choice.clazz > static_cast<int>(ClassType::SithAssassin)) {
        return refuse(CommandReject::LevelUpInvalid, "class " + std::to_string(choice.clazz) + " is not a class");
    }
    auto classType = static_cast<ClassType>(choice.clazz);
    // The level goes into the class the level-up screen offers: the
    // character's current one, or a new one the host's rules allow: a second
    // base class, or a K2 prestige class once unlocked.
    bool newClass = classType != before.getEffectiveClass();
    bool known = false;
    for (const auto &[existing, existingLevel] : before.classLevels()) {
        known = known || existing->type() == classType;
    }
    if (newClass && known) {
        // Going back to an earlier slot is not something the screen offers.
        return refuse(CommandReject::LevelUpInvalid,
                      "class " + std::to_string(choice.clazz) + " is an earlier class, not the newest (class " +
                          std::to_string(static_cast<int>(before.getEffectiveClass())) + ")");
    }
    if (newClass) {
        const std::string named = "new class " + std::to_string(choice.clazz);
        switch (prestige::checkNewClass(game.prestigeFactsFor(companion, true), classType)) {
        case prestige::NewClassVerdict::Allowed:
            break;
        case prestige::NewClassVerdict::Locked:
            return refuse(CommandReject::ClassLocked, named + " is locked");
        case prestige::NewClassVerdict::Alignment:
            return refuse(CommandReject::ClassAlignment, named + " needs another alignment");
        case prestige::NewClassVerdict::SlotsFull:
            return refuse(CommandReject::ClassSlotsFull, named + ": no class slot left");
        default:
            return refuse(CommandReject::LevelUpInvalid, named + " cannot be taken");
        }
    }
    std::shared_ptr<CreatureClass> clazz;
    try {
        clazz = services.classes.get(classType);
    } catch (const std::exception &) {
        clazz.reset();
    }
    if (!clazz) {
        return refuse(CommandReject::LevelUpInvalid, "class " + std::to_string(choice.clazz) + " has no rules here");
    }
    result = before;
    if (newClass) {
        bool added = prestige::isPrestigeClass(classType)
                         ? result.addPrestigeClass(clazz.get())
                         : result.addMultiClass(clazz.get());
        if (!added) {
            return refuse(CommandReject::ClassSlotsFull, "new class " + std::to_string(choice.clazz) + " could not be added");
        }
        if (prestige::isPrestigeClass(classType) && prestige::grantsGreyFeat(companion.goodEvil())) {
            if (auto *merge = game.services().resource.k2Merge) {
                int grey = merge->ownRowIndex("feat", prestige::kGreyFeatLabel);
                if (grey >= 0) {
                    result.addFeat(static_cast<FeatType>(grey));
                }
            }
        }
    }
    int newLevel = level + 1;
    // Abilities: one point on every fourth level, never otherwise.
    if (choice.ability >= 0) {
        if (newLevel % 4 != 0) {
            return refuse(CommandReject::LevelUpInvalid, "ability " + std::to_string(choice.ability) + " raised at level " +
                                                             std::to_string(newLevel) + ", which gives no ability point");
        }
        auto ability = static_cast<Ability>(choice.ability);
        result.setAbilityScore(ability, result.getAbilityScore(ability) + 1);
    }
    // Skills: paid from this level's points; class skills cost one, others
    // two; ranks capped at level + 3 (half for cross-class).
    int points = std::max(1, (clazz->skillPointBase() + result.getAbilityModifier(Ability::Intelligence)) / 2);
    for (const auto &[skill, ranks] : choice.skills) {
        auto type = static_cast<SkillType>(skill);
        bool classSkill = isClassSkill(*clazz, result, type);
        int cost = (classSkill ? 1 : 2) * ranks;
        int cap = classSkill ? newLevel + 3 : (newLevel + 3) / 2;
        int rank = result.getSkillRank(type) + ranks;
        const std::string kind = classSkill ? " (class skill)" : " (cross-class)";
        if (cost > points) {
            return refuse(CommandReject::LevelUpInvalid, "skill " + std::to_string(skill) + " +" + std::to_string(ranks) +
                                                             " costs " + std::to_string(cost) + kind + " with " +
                                                             std::to_string(points) + " point(s) left");
        }
        if (rank > cap) {
            return refuse(CommandReject::LevelUpInvalid, "skill " + std::to_string(skill) + " rank " + std::to_string(rank) +
                                                             " passes its cap of " + std::to_string(cap) + kind);
        }
        points -= cost;
        result.setSkillRank(type, rank);
    }
    // The guest sends a diff of the finished character. It includes automatic
    // grants as well as choices (e.g. Mission's level-5 Sneak Attack and her
    // chosen Improved Sniper Shot). Reproduce the screen's grants using the
    // host's rules, including companion exclusions, before counting picks.
    int featChoices = services.feats.getLevelUpChoiceCount(result, *clazz);
    addLevelGrantedFeats(result, services.feats, companion.racialType(), companion.xp(), companion.tag());
    std::vector<int> picks;
    std::set<FeatType> grantsSeen;
    for (int feat : choice.feats) {
        auto type = static_cast<FeatType>(feat);
        if (result.hasFeat(type) && !before.hasFeat(type) && grantsSeen.insert(type).second) {
            continue;
        }
        picks.push_back(feat);
    }
    if (static_cast<int>(picks.size()) > featChoices) {
        return refuse(CommandReject::LevelUpInvalid, std::to_string(picks.size()) + " feat(s) chosen, the level gives " +
                                                         std::to_string(featChoices));
    }
    // A feat is judged for the character as it is with the level it gains
    // (FeatChoice::attributes), as the level-up feats screen judges it
    // (CharacterGeneration::levelledAttributes): a feat whose minimum
    // character level is the new level is open at that level. Judged at the
    // old level, Improved Two-Weapon Fighting (feat 9, minimum level 4) was
    // refused to a guest's level-3 Soldier reaching level 4 (v0.2.17).
    CreatureAttributes levelled(result.withComingLevel());
    for (int feat : picks) {
        auto type = static_cast<FeatType>(feat);
        if (result.hasFeat(type)) {
            return refuse(CommandReject::LevelUpInvalid, "feat " + std::to_string(feat) + " is already held");
        }
        if (!isLevelUpFeatCandidate(services.feats, type, levelled, *clazz)) {
            return refuse(CommandReject::LevelUpInvalid,
                          "feat " + std::to_string(feat) + " is not a candidate at level " +
                              std::to_string(levelled.getAggregateLevel()) + " (class " +
                              std::to_string(static_cast<int>(classType)) + " level " +
                              std::to_string(levelled.getClassLevel(classType)) + ")");
        }
        result.addFeat(type);
        levelled.addFeat(type);
    }
    // Powers: as many as the class gains at its new level.
    int powerGain = std::max(0, clazz->getPowerGain(result.getClassLevel(classType) + 1));
    addLevelGrantedPowers(result, services.spells, [&companion](SpellType power, ClassType line) {
        return companion.canLearnPower(power, line);
    });
    std::set<SpellType> chosen;
    std::set<SpellType> grantedPowersSeen;
    for (int power : choice.powers) {
        auto type = static_cast<SpellType>(power);
        if (result.hasSpell(type) && !before.hasSpell(type) && grantedPowersSeen.insert(type).second) {
            continue;
        }
        if (static_cast<int>(chosen.size()) >= powerGain) {
            return refuse(CommandReject::LevelUpInvalid, "too many powers chosen, the level gives " + std::to_string(powerGain));
        }
        // Spells::isLevelUpCandidate counts the coming level itself, so it
        // takes the attributes before it.
        if (result.hasSpell(type) || chosen.count(type)) {
            return refuse(CommandReject::LevelUpInvalid, "power " + std::to_string(power) + " is already known or chosen");
        }
        if (!services.spells.isLevelUpCandidate(type, result, *clazz, chosen)) {
            return refuse(CommandReject::LevelUpInvalid, "power " + std::to_string(power) + " is not a candidate");
        }
        chosen.insert(type);
    }
    for (auto type : chosen) {
        result.addSpell(type);
    }
    return CommandReject::None;
}

void applyCoopLevelUp(Game &game, Creature &companion, const CreatureAttributes &result) {
    // The level-up screen's finish, on the host's creature.
    CreatureAttributes attributes(result);
    ClassType classType = attributes.getEffectiveClass();
    auto clazz = game.services().game.classes.get(classType);
    if (!clazz) {
        return;
    }
    // Validation already applied the grants for this level and companion.
    companion.applyLevelUp(std::move(attributes), *clazz);
    grantDueForms(game, companion.attributes(), companion.goodEvil());
}

CharacterSheet coopCharacterSheet(const Creature &creature, bool levelUpAllowed) {
    CharacterSheet sheet;
    sheet.creature = creature.id();
    const auto &attributes = creature.attributes();
    sheet.xp = static_cast<int32_t>(creature.xp());
    sheet.levelUp = levelUpAllowed && creature.isLevelUpPending();
    for (const auto &[clazz, level] : attributes.classLevels()) {
        if (clazz && sheet.classes.size() < 3) {
            sheet.classes.push_back({static_cast<int16_t>(clazz->type()), static_cast<int16_t>(level)});
        }
    }
    for (int ability = 0; ability < kAbilityCount; ++ability) {
        sheet.abilities[ability] = static_cast<uint8_t>(std::clamp(attributes.getAbilityScore(static_cast<Ability>(ability)), 0, 255));
    }
    for (int skill = 0; skill < kSkillCount; ++skill) {
        sheet.skills[skill] = static_cast<uint8_t>(std::clamp(attributes.getSkillRank(static_cast<SkillType>(skill)), 0, 255));
    }
    for (auto feat : attributes.feats()) {
        if (sheet.feats.size() < kMaxSheetEntries && static_cast<int>(feat) >= 0) {
            sheet.feats.push_back(static_cast<uint16_t>(feat));
        }
    }
    for (auto spell : attributes.spells()) {
        if (sheet.spells.size() < kMaxSheetEntries && static_cast<int>(spell) >= 0) {
            sheet.spells.push_back(static_cast<uint16_t>(spell));
        }
    }
    sheet.baseHp = static_cast<int16_t>(std::clamp(creature.hitPoints(), 0, 32767));
    sheet.baseFp = static_cast<int16_t>(std::clamp(creature.forcePoints(), 0, 32767));
    for (const auto &[slot, item] : creature.equipment()) {
        if (!item || slot < 0 || slot > 255 || sheet.equipment.size() >= kMaxSheetEquipment) {
            continue;
        }
        auto resref = coopItemResRef(*item);
        if (resref.empty() || resref.size() > 16) {
            continue;
        }
        sheet.equipment.push_back({static_cast<uint8_t>(slot), item->id(), resref});
    }
    return sheet;
}

void applyCoopCharacterSheet(Game &game, Creature &creature, const CharacterSheet &sheet) {
    auto &services = game.services().game;
    CreatureAttributes attributes;
    for (const auto &entry : sheet.classes) {
        if (auto clazz = services.classes.get(static_cast<ClassType>(entry.clazz))) {
            attributes.addClassLevels(clazz.get(), entry.level);
        }
    }
    for (int ability = 0; ability < kAbilityCount; ++ability) {
        attributes.setAbilityScore(static_cast<Ability>(ability), sheet.abilities[ability]);
    }
    for (int skill = 0; skill < kSkillCount; ++skill) {
        attributes.setSkillRank(static_cast<SkillType>(skill), sheet.skills[skill]);
    }
    for (auto feat : sheet.feats) {
        attributes.addFeat(static_cast<FeatType>(feat));
    }
    for (auto spell : sheet.spells) {
        attributes.addSpell(static_cast<SpellType>(spell));
    }
    creature.attributes() = attributes;
    // The host's base hit points with these attributes make the maximum the
    // host's, Constitution term included (#175). The current hit points stay
    // as the host's state last replicated them.
    const int current = creature.currentHitPointsWithoutTemporary();
    creature.setMaxHitPoints(sheet.baseHp);
    creature.Object::setCurrentHitPoints(current);
    creature.setXP(sheet.xp);
    // Every equipment slot, by the client's own copy of the host's item.
    std::set<int> slots;
    for (const auto &entry : sheet.equipment) {
        slots.insert(entry.slot);
        auto have = creature.getEquippedItem(entry.slot);
        if (have && boost::iequals(coopItemResRef(*have), entry.resref)) {
            continue;
        }
        if (have) {
            if (auto taken = creature.takeEquippedItem(have)) {
                game.destroyRuntimeObjectGraph(taken);
            }
        }
        auto item = game.newItemFromBlueprint(entry.resref);
        if (item && !creature.equip(entry.slot, item)) {
            game.destroyRuntimeObjectGraph(item);
        }
    }
    std::vector<std::shared_ptr<Item>> stale;
    for (const auto &[slot, item] : creature.equipment()) {
        if (item && !slots.count(slot)) {
            stale.push_back(item);
        }
    }
    for (auto &item : stale) {
        if (auto taken = creature.takeEquippedItem(item)) {
            game.destroyRuntimeObjectGraph(taken);
        }
    }
}

} // namespace game

} // namespace reone
