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

#include "reone/game/coopsession.h"
#include "reone/game/gui/chargen.h"
#include "reone/resource/k2merge.h"
#include "reone/game/d20/prestige.h"
#include "reone/game/d20/forms.h"

#include <unordered_set>

#include "reone/game/d20/classes.h"
#include "reone/game/d20/feats.h"
#include "reone/game/d20/races.h"
#include "reone/game/d20/spells.h"
#include "reone/game/di/services.h"
#include "reone/game/game.h"
#include "reone/game/object/creature.h"
#include "reone/game/object/item.h"
#include "reone/game/party.h"
#include "reone/game/physicalcombatrules.h"
#include "reone/game/portraits.h"
#include "reone/game/types.h"
#include "reone/graphics/di/services.h"
#include "reone/gui/control/label.h"
#include "reone/gui/sceneinitializer.h"
#include "reone/resource/provider/models.h"
#include "reone/resource/resources.h"
#include "reone/resource/strings.h"
#include "reone/scene/di/services.h"
#include "reone/scene/graphs.h"

using namespace reone::audio;

using namespace reone::gui;
using namespace reone::graphics;
using namespace reone::resource;
using namespace reone::scene;

namespace reone {

namespace game {

/** The tutorial windows that the attribute, skill and power screens bring. */
static constexpr int kAttributesTutorial = 16;
static constexpr int kSkillsTutorial = 17;
static constexpr int kPowersTutorial = 19;
/** A new character starts balanced between the light and dark sides. */
static constexpr int kNewCharacterGoodEvil = 50;
/** The TSL globals that record the player character's alignment and level. */
static constexpr char kPlayerAlignmentGlobal[] = "G_PC_Align_Val";
static constexpr char kPlayerLevelGlobal[] = "G_PC_LEVEL";
/** The title of the level-up panel. */
static constexpr int kLevelUpTitleStrRef = 1071;
/** The caption before the level a level-up rises to, on a panel without a separate level caption. */
static constexpr int kLevelValueStrRef = 74696;
/** The movement rate of the player's pace. */
static constexpr int kPlayerMovementRate = 0;
/** The question before cancelling a character past its first step. */
static constexpr int kTSLCancelConfirmStrRef = 109863;
static constexpr int kK1CancelConfirmStrRef = 48541;

/** The controls the panel shows in both titles, at creation or on a level-up. */
static const std::unordered_set<std::string> kPanelControls {
    "MAIN_TITLE_LBL", "LBL_NAME", "LBL_CLASS", "LBL_LEVEL_VAL",
    "STR_LBL", "DEX_LBL", "CON_LBL", "INT_LBL", "WIS_LBL", "CHA_LBL",
    "STR_AB_LBL", "DEX_AB_LBL", "CON_AB_LBL", "INT_AB_LBL", "WIS_AB_LBL", "CHA_AB_LBL",
    "NEW_FORT_LBL", "NEW_REFL_LBL", "NEW_WILL_LBL",
    "LBL_BEVEL_L", "LBL_BEVEL_M", "LBL_BEVEL_R", "LBL_FORTITUDE", "LBL_REFLEX", "LBL_WILL",
    "LBL_VIT", "LBL_DEF", "MODEL_LBL", "PORTRAIT_LBL"};
/** The controls the panel also shows in KotOR: its separate level caption. */
static const std::unordered_set<std::string> kK1PanelControls {"LBL_LEVEL"};
/** The controls the panel also shows in TSL: its statistics frame and captions. */
static const std::unordered_set<std::string> kTSLPanelControls {
    "LBL_STATSBACK", "LBL_STATSBORDER", "LBL_PORTBORDER", "LBL_VIT_NAME", "LBL_DEF_NAME", "LBL_BAR1"};

static constexpr float kModelScale = 1.1f;

const char *charGenScreenName(CharGenScreen screen) {
    switch (screen) {
    case CharGenScreen::ClassSelection:
        return "class";
    case CharGenScreen::QuickOrCustom:
        return "quick or custom";
    case CharGenScreen::Quick:
        return "quick steps";
    case CharGenScreen::PortraitSelection:
        return "portrait";
    case CharGenScreen::Name:
        return "name";
    case CharGenScreen::Custom:
        return "custom steps";
    case CharGenScreen::Abilities:
        return "abilities";
    case CharGenScreen::Skills:
        return "skills";
    case CharGenScreen::Feats:
        return "feats";
    case CharGenScreen::Powers:
        return "powers";
    case CharGenScreen::LevelUp:
        return "level-up steps";
    case CharGenScreen::Prestige:
        return "prestige class";
    }
    return "unknown";
}

CharacterGeneration::CharacterGeneration(Game &game, ServicesView &services) :
    GameGUI(game, services) {
    _resRef = guiResRef("maincg");

    // KotOR's character generation plays its own menu music; TSL's plays its
    // loading screen's music instead, from the loading-screen table.
    _musicResRef = game.isTSL() ? "" : "mus_theme_rep";
}

void CharacterGeneration::onGUILoaded() {
    loadBackground(BackgroundType::Menu);
    bindControls();

    _controls.LBL_NAME->setTextMessage("");
    _creationTitle = _controls.MAIN_TITLE_LBL->text().text;

    showOnlyNamedControls(kPanelControls, isTSL() ? kTSLPanelControls : kK1PanelControls);
    showLevelUpTitle(false);

    loadClassSelection();
    loadQuickOrCustom();
    loadQuick();
    loadPortraitSelection();
    loadNameEntry();
    loadCustom();
    loadAbilities();
    loadSkills();
    loadFeats();
    loadPowers();
    loadLevelUp();
    loadPrestige();
}

void CharacterGeneration::loadClassSelection() {
    _classSelection = std::make_unique<ClassSelection>(*this, _game, _services);
    _classSelection->init();
}

void CharacterGeneration::loadQuickOrCustom() {
    _quickOrCustom = std::make_unique<QuickOrCustom>(*this, _game, _services);
    _quickOrCustom->init();
}

void CharacterGeneration::loadQuick() {
    _quick = std::make_unique<QuickCharacterGeneration>(*this, _game, _services);
    _quick->init();
}

void CharacterGeneration::loadCustom() {
    _custom = std::make_unique<CustomCharacterGeneration>(*this, _game, _services);
    _custom->init();
}

void CharacterGeneration::loadPortraitSelection() {
    _portraitSelection = std::make_unique<PortraitSelection>(*this, _game, _services);
    _portraitSelection->init();
}

void CharacterGeneration::loadAbilities() {
    _abilities = std::make_unique<CharGenAbilities>(*this, _game, _services);
    _abilities->init();
}

void CharacterGeneration::loadSkills() {
    _charGenSkills = std::make_unique<CharGenSkills>(*this, _game, _services);
    _charGenSkills->init();
}

void CharacterGeneration::loadFeats() {
    _charGenFeats = std::make_unique<CharGenFeats>(*this, _game, _services);
    _charGenFeats->init();
}

void CharacterGeneration::loadPowers() {
    _charGenPowers = std::make_unique<CharGenPowers>(*this, _game, _services);
    _charGenPowers->init();
}

void CharacterGeneration::loadNameEntry() {
    _nameEntry = std::make_unique<NameEntry>(*this, _game, _services);
    _nameEntry->init();
}

void CharacterGeneration::loadLevelUp() {
    _levelUp = std::make_unique<LevelUpMenu>(*this, _game, _services);
    _levelUp->init();
}

void CharacterGeneration::loadPrestige() {
    _prestige = std::make_unique<PrestigeSelection>(*this, _game, _services);
    _prestige->init();
}

bool CharacterGeneration::handle(const input::Event &event) {
    // Escape acts as the back button of the panel in front.
    if (event.type == input::EventType::KeyDown && event.key.code == input::KeyCode::Escape && !event.key.repeat) {
        getSubGUI()->clickControl(_screen == CharGenScreen::Powers ? "BACK_BTN" : "BTN_BACK");
        return true;
    }
    if (getSubGUI()->handle(event)) {
        return true;
    }
    return _gui->handle(event);
}

GameGUI *CharacterGeneration::getSubGUI() const {
    switch (_screen) {
    case CharGenScreen::ClassSelection:
        return _classSelection.get();
    case CharGenScreen::QuickOrCustom:
        return _quickOrCustom.get();
    case CharGenScreen::Quick:
        return _quick.get();
    case CharGenScreen::Custom:
        return _custom.get();
    case CharGenScreen::PortraitSelection:
        return _portraitSelection.get();
    case CharGenScreen::Abilities:
        return _abilities.get();
    case CharGenScreen::Skills:
        return _charGenSkills.get();
    case CharGenScreen::Feats:
        return _charGenFeats.get();
    case CharGenScreen::Powers:
        return _charGenPowers.get();
    case CharGenScreen::Name:
        return _nameEntry.get();
    case CharGenScreen::LevelUp:
        return _levelUp.get();
    case CharGenScreen::Prestige:
        return _prestige.get();
    default:
        throw std::logic_error("Invalid screen: " + std::to_string(static_cast<int>(_screen)));
    }
}

void CharacterGeneration::update(float dt) {
    GameGUI::update(dt);
    getSubGUI()->update(dt);
}

void CharacterGeneration::render() {
    GameGUI::render();
    getSubGUI()->render();
}

void CharacterGeneration::openClassSelection() {
    _controls.MODEL_LBL->setVisible(false);
    changeScreen(CharGenScreen::ClassSelection);
}

void CharacterGeneration::changeScreen(CharGenScreen screen) {
    auto gui = getSubGUI();
    if (gui) {
        gui->clearSelection();
    }
    _screen = screen;
    // Each step in the log, so a playtest shows where character generation
    // went (#169); a co-op guest's own character says so.
    const auto *coop = _game.coop();
    info(std::string("Character generation: ") + (_type == Type::LevelUp ? "level-up " : "") + charGenScreenName(screen) +
         " step" + (coop && coop->clientNeedsGuest() ? " (co-op guest character)" : ""));
}

void CharacterGeneration::openQuickOrCustom() {
    setAttributesVisible(false);
    _controls.MODEL_LBL->setVisible(true);
    changeScreen(CharGenScreen::QuickOrCustom);
}

void CharacterGeneration::setAttributesVisible(bool visible) {
    std::vector<Label *> attributesLabels {
        _controls.LBL_VIT.get(),
        _controls.LBL_DEF.get(),
        _controls.STR_AB_LBL.get(),
        _controls.DEX_AB_LBL.get(),
        _controls.CON_AB_LBL.get(),
        _controls.INT_AB_LBL.get(),
        _controls.WIS_AB_LBL.get(),
        _controls.CHA_AB_LBL.get(),
        _controls.NEW_FORT_LBL.get(),
        _controls.NEW_REFL_LBL.get(),
        _controls.NEW_WILL_LBL.get()};
    for (auto &label : attributesLabels) {
        label->setVisible(visible);
    }
}

void CharacterGeneration::startCreation() {
    _type = Type::Quick;
    _character = Character();
    _controls.LBL_NAME->setTextMessage("");
    showLevelUpTitle(false);
    _classSelection->setupClassButtons();
    openClassSelection();
}

void CharacterGeneration::startCustom() {
    _type = Type::Custom;
    showLevelUpTitle(false);
    _custom->setStep(0);
    openSteps();
}

void CharacterGeneration::startQuick() {
    setAttributesVisible(true);
    _type = Type::Quick;
    showLevelUpTitle(false);
    // A quick character is made at once: its class's scores, feats,
    // recommended feats and recommended skills.
    Character character(_character);
    character.attributes = quickCharacterAttributes(
        *_services.game.classes.get(_character.attributes.getEffectiveClass()),
        _services.game.feats, _services.game.skills, _game.isTSL());
    setCharacter(std::move(character));
    _quick->setStep(0);
    openSteps();
}

void CharacterGeneration::startLevelUp(const std::shared_ptr<Creature> &member, bool forced) {
    _type = Type::LevelUp;
    _levelUpForced = forced;
    _levelUp->setCanCancel(!forced);

    std::shared_ptr<Creature> partyLeader(member ? member : _game.party().getLeader());
    _levelUpMember = partyLeader;

    Character character;
    character.name = partyLeader->name();
    character.appearance = partyLeader->appearance();
    character.portraitId = partyLeader->portraitId();
    character.gender = partyLeader->gender();
    character.attributes = partyLeader->attributes();
    const bool sameAppearance = character.appearance == _character.appearance;
    setCharacter(std::move(character));
    // The preview shows what the member wears now, so it is made again even
    // when the appearance is the one it last showed.
    if (sameAppearance) {
        reloadCharacterModel();
    }

    // The level the character is rising to, after its caption when the
    // panel has no separate level caption.
    const std::string level = std::to_string(partyLeader->attributes().getAggregateLevel() + 1);
    _controls.LBL_LEVEL_VAL->setTextMessage(_game.isTSL() ? _services.resource.strings.getText(kLevelValueStrRef) + level : level);
    showLevelUpTitle(true);

    // The coming level grants its feats and powers at once when it offers no
    // choice of them, and otherwise when their screens open.
    if (!_levelUp->hasFeatChoices()) {
        addLevelFeats();
    }
    if (!_levelUp->hasPowerChoices()) {
        addLevelPowers();
    }

    int nextLevel = partyLeader->attributes().getAggregateLevel() + 1;
    bool hasAttributes = gainsAbilityPoint(nextLevel);
    _levelUp->setStep(hasAttributes ? 0 : 1);

    // K2 prestige classes (eval/spec/k2_merge.md): once unlocked, a level-up
    // starts with the choice.
    // A co-op guest's own character is a player character to the host's rules.
    auto *coop = _game.coop();
    auto offered = _game.prestigeOffersFor(*partyLeader, coop && coop->isClient());
    if (!offered.empty()) {
        _prestige->reset(std::move(offered));
        openPrestige();
        return;
    }

    openSteps();
}

void CharacterGeneration::openPrestige() {
    setAttributesVisible(true);
    _controls.MODEL_LBL->setVisible(false);
    changeScreen(CharGenScreen::Prestige);
}

void CharacterGeneration::choosePrestigeClass(ClassType type) {
    std::shared_ptr<CreatureClass> clazz;
    try {
        clazz = _services.game.classes.get(type);
    } catch (const std::exception &) {
        clazz.reset();
    }
    auto member = levelUpMember();
    if (!clazz || !member) {
        declinePrestigeClass();
        return;
    }
    Character character(_character);
    if (character.attributes.addPrestigeClass(clazz.get())) {
        // The Grey feat (ours): taken while in the neutral band.
        if (prestige::grantsGreyFeat(member->goodEvil())) {
            if (auto *merge = _services.resource.k2Merge) {
                int grey = merge->ownRowIndex("feat", prestige::kGreyFeatLabel);
                if (grey >= 0) {
                    character.attributes.addFeat(static_cast<FeatType>(grey));
                }
            }
        }
    }
    setCharacter(std::move(character));
    int nextLevel = _character.attributes.getAggregateLevel() + 1;
    _levelUp->setStep(nextLevel % 4 == 0 ? 0 : 1);
    openSteps();
}

void CharacterGeneration::declinePrestigeClass() {
    openSteps();
}

void CharacterGeneration::grantDueForms(CreatureAttributes &attributes, int goodEvil) const {
    if (!_game.k2ContentInK1()) { // the merge mounted and k2_content_in_k1 on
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

std::shared_ptr<Creature> CharacterGeneration::levelUpMember() const {
    if (auto member = _levelUpMember.resolve()) {
        return member;
    }
    return _game.party().getLeader();
}

void CharacterGeneration::openSteps() {
    switch (_type) {
    case Type::LevelUp:
        openLevelUp();
        break;
    case Type::Custom:
        openCustom();
        break;
    default:
        openQuick();
        break;
    }
}

void CharacterGeneration::openQuick() {
    _quick->refreshStep();
    _controls.MODEL_LBL->setVisible(true);
    changeScreen(CharGenScreen::Quick);
}

void CharacterGeneration::openCustom() {
    _custom->refreshStep();
    setAttributesVisible(_custom->step() > 1);
    _controls.MODEL_LBL->setVisible(true);
    changeScreen(CharGenScreen::Custom);
}

void CharacterGeneration::openPortraitSelection() {
    _controls.MODEL_LBL->setVisible(false);
    changeScreen(CharGenScreen::PortraitSelection);
}

void CharacterGeneration::openAbilities() {
    _abilities->reset(_type != Type::LevelUp);
    _controls.MODEL_LBL->setVisible(false);
    changeScreen(CharGenScreen::Abilities);
    _game.requestTutorialWindow(kAttributesTutorial);
}

void CharacterGeneration::openSkills() {
    // A level-up on its skills screen is at its skills step, so accepting the
    // skills enters its feats step again.
    if (_type == Type::LevelUp) {
        _levelUp->setStep(1);
    }
    _charGenSkills->reset(_type != Type::LevelUp);
    _controls.MODEL_LBL->setVisible(false);
    changeScreen(CharGenScreen::Skills);
    _game.requestTutorialWindow(kSkillsTutorial);
}

void CharacterGeneration::openFeats() {
    // A level-up that gains no normal feats chooses its bonus feats.
    bool bonus = false;
    if (_type == Type::LevelUp) {
        const auto levelled = levelledAttributes();
        const auto &[clazz, classLevel] = levelled.classLevels().back();
        bonus = clazz->getFeatGain(classLevel) == 0;
    }
    openFeatsScreen(bonus);
}

void CharacterGeneration::openBonusFeats() {
    openFeatsScreen(true);
}

void CharacterGeneration::openFeatsScreen(bool bonus) {
    std::set<FeatType> originalFeats;
    std::vector<FeatType> grantedFeats;
    if (_type == Type::LevelUp) {
        originalFeats = _character.attributes.feats();
        // On a level that offers only bonus feats, reone grants the level's
        // feats when the bonus screen opens, as the normal screen does.
        const auto levelled = levelledAttributes();
        const auto &[clazz, classLevel] = levelled.classLevels().back();
        if (!bonus || clazz->getFeatGain(classLevel) == 0) {
            grantedFeats = addLevelFeats();
        }
    } else if (bonus) {
        originalFeats = _character.attributes.feats();
    } else {
        // A new character's feats screen starts from the feats its class
        // grants, taking back any it was given before.
        grantedFeats = regrantCreationFeats(true);
    }
    _charGenFeats->reset(_type == Type::LevelUp, bonus, std::move(originalFeats), grantedFeats);
    if (_charGenFeats->remainingPicks() == 0) {
        _charGenFeats->accept();
        return;
    }
    _controls.MODEL_LBL->setVisible(false);
    changeScreen(CharGenScreen::Feats);
}

void CharacterGeneration::openPowers() {
    if (_type == Type::LevelUp) {
        addLevelPowers();
    }
    _charGenPowers->reset();
    _controls.MODEL_LBL->setVisible(false);
    changeScreen(CharGenScreen::Powers);
    // TSL asks only when powers are granted, which is not presented yet.
    if (!_game.isTSL()) {
        _game.requestTutorialWindow(kPowersTutorial);
    }
}

void CharacterGeneration::openNameEntry() {
    _nameEntry->reset();
    _controls.MODEL_LBL->setVisible(false);
    changeScreen(CharGenScreen::Name);
}

void CharacterGeneration::openLevelUp() {
    _levelUp->reset();
    // A chargen screen shown earlier may have hidden them; level-up always
    // shows the member's current attributes.
    setAttributesVisible(true);
    _levelUp->refreshStep();
    _controls.MODEL_LBL->setVisible(true);
    changeScreen(CharGenScreen::LevelUp);
}

void CharacterGeneration::resetCreationFeats() {
    regrantCreationFeats(false);
}

void CharacterGeneration::resetLevelFeats() {
    // A level-up only adds feats, so those the leader does not hold are the
    // level's.
    const CreatureAttributes &held = levelUpMember()->attributes();
    auto feats = _character.attributes.featOrder();
    for (auto feat : feats) {
        if (!held.hasFeat(feat)) {
            _character.attributes.removeFeat(feat);
        }
    }
}

std::vector<FeatType> CharacterGeneration::regrantCreationFeats(bool newCharacter) {
    auto held = _character.attributes.featOrder();
    for (auto feat : held) {
        _character.attributes.removeFeat(feat);
    }
    return addCreationFeats(_character.attributes, _services.game.feats, newCharacter);
}

std::vector<FeatType> addCreationFeats(CreatureAttributes &attributes, const IFeats &feats, bool newCharacter) {
    // A new character has no experience.
    return feats.addGrantedFeats(attributes, kNewCharacterRace, 0, kObjectTagPlayer, newCharacter);
}

void CharacterGeneration::cancelSteps(int step, std::function<void()> restart) {
    auto cancel = [this, restart = std::move(restart)]() {
        restart();
        resetCreationFeats();
        openQuickOrCustom();
    };
    if (step == 0) {
        cancel();
        return;
    }
    const int strRef = _game.isTSL() ? kTSLCancelConfirmStrRef : kK1CancelConfirmStrRef;
    _game.showConfirmPopup(_services.resource.strings.getText(strRef), std::move(cancel));
}

void CharacterGeneration::cancel() {
    if (_type == Type::LevelUp) {
        if (_levelUpForced) {
            return;
        }
        _game.closeLevelUp(false);
    } else if (auto *coop = _game.coop(); coop && coop->clientNeedsGuest() && coop->clientCancelGuestCreation()) {
        // A co-op guest with a saved character: back to continue or create new.
    } else {
        _game.openMainMenu();
    }
}

// Ours: the level goes to the member the level-up was opened for (a co-op
// host's guest character included), which is the leader unless one was
// named; K2 Force forms due at the new Force-class level come with it.
void CharacterGeneration::applyLevelUpToLeader() {
    ClassType classType = _character.attributes.getEffectiveClass();
    std::shared_ptr<CreatureClass> clazz(_services.game.classes.get(classType));
    std::shared_ptr<Creature> partyLeader(levelUpMember());
    if (!partyLeader || !clazz) {
        return;
    }
    partyLeader->applyLevelUp(std::move(_character.attributes), *clazz);
    // K2 Force forms due at the new Force-class level (K2 merge only).
    grantDueForms(partyLeader->attributes(), partyLeader->goodEvil());
    if (partyLeader->isPlayerCreated()) {
        _game.party().recomputeCompanionInfluence();
    }
    _game.notifyLevelUpStillAvailable(*partyLeader);
    // The module hears of a player character's level-up.
    _game.signalPlayerLevelUp(*partyLeader);
}

void CharacterGeneration::finish() {
    if (_type == Type::LevelUp) {
        if (auto *coop = _game.coop(); coop && coop->isClient()) {
            // Co-op (design item 5): the host checks the choices and applies
            // the level; the companion's sheet comes back with it.
            if (auto member = levelUpMember()) {
                coop->clientLevelUp(member->attributes(), _character.attributes,
                                    static_cast<int>(_character.attributes.getEffectiveClass()));
            }
            _game.openInGame();
            return;
        }
        // A co-op host levels the member it was opened for, a guest's
        // character included.
        if (!levelUpMember()) {
            _game.openInGame();
            return;
        }
        applyLevelUpToLeader();
        _game.closeLevelUp(_levelUpForced);
    } else {
        if (auto *coop = _game.coop(); coop && coop->clientNeedsGuest()) {
            // Co-op Free Mode: this is the guest's own character. It is saved
            // on this machine and brought to the host's game.
            // #175: which way it was made, and the scores it leaves with. A
            // guest's character arrived with its class's Quick scores (CON
            // 10) after Custom showed CON 15; this tells the two apart.
            const auto &made = _character.attributes;
            info(std::string("Character generation: the co-op guest's ") + (_type == Type::Custom ? "custom" : "quick") +
                 " character leaves with STR " + std::to_string(made.strength()) + " DEX " + std::to_string(made.dexterity()) +
                 " CON " + std::to_string(made.constitution()) + " INT " + std::to_string(made.intelligence()) + " WIS " +
                 std::to_string(made.wisdom()) + " CHA " + std::to_string(made.charisma()));
            coop->clientSetNewGuest(coopGuestFromCharacter(_game, _character));
            if (_game.module()) {
                _game.openInGame();
            } // else the host's module loads next and opens the game
            return;
        }
        // Character preview objects belong to the pre-playable character-
        // generation runtime. Retire them before publishing the new game.
        _game.retireRuntimeSession();

        std::vector<std::shared_ptr<Object>> noObsolete;
        std::shared_ptr<Creature> player;
        _game.replaceRuntimeObjectGraph(
            noObsolete,
            [&]() {
                player = _game.newCreature();
                player->setTag(kObjectTagPlayer);
                player->setPlayerCreated(true);
                // The entered name is the first name.
                player->setFirstAndLastName(
                    resource::LocString(-1, _character.name, _services.resource.strings), resource::LocString());
                player->setGender(_character.gender);
                player->setAppearance(_character.appearance);
                player->setPortraitId(_character.portraitId);
                player->setSoundSet(_character.soundSet);
                player->loadAppearance();
                // A new character moves at the player's pace.
                player->setMovementRate(kPlayerMovementRate);
                player->setFaction(Faction::Player);
                player->setRacialType(kNewCharacterRace);
                player->setGoodEvil(kNewCharacterGoodEvil);
                // Retail player characters can die; --immortal-player keeps
                // the developer shortcut.
                player->setImmortal(_game.options().game.immortalPlayer);
                player->setAutoCombat(_game.options().game.autoCombat);
                player->attributes() = _character.attributes;
                // Retail saves mark the player character IsPC; its force
                // points follow the player progression (c03_stats.md).
                player->setIsPC(true);
                player->initializeGeneratedVitality();

                player->setOnHeartbeat("k_hen_heartbt01");
                player->setOnSpawn("k_hen_spawn01");
                player->setOnNotice("k_hen_percept01");
                player->setOnEndRound("k_hen_combend01");
                player->setOnSpellAt("k_def_spellat01");
                player->setOnAttacked("k_hen_attacked01");
                player->setOnDamaged("k_def_damage01");
                player->setOnBlocked("k_def_blocked01");
                player->setOnDialogue("k_hen_dialogue01");
                player->setOnUserDefined("k_def_userdef01");
            },
            []() noexcept {});

        Party &party = _game.party();
        party.reset();
        party.initializeNewGameState();
        party.addMember(kNpcPlayer, player);
        party.setPlayer(player);
        // The canonical PC has to exist before any script hands control to a
        // stand-in, or there is nothing to hand control back to.
        party.setActualPlayer(player);
        // TSL starts the player character's recorded alignment balanced, and
        // records the new character's level before the first module loads, so
        // creatures balanced there freeze it rather than following it later.
        if (_game.isTSL()) {
            _game.setGlobalNumber(kPlayerAlignmentGlobal, kNewCharacterGoodEvil);
            _game.setGlobalNumber(kPlayerLevelGlobal, player->attributes().getAggregateLevel());
            // A finished game is remembered by the configuration and told to
            // every new game.
            _game.tellGameCompleted();
        }

        // Starting the game first fades the menu music out.
        _game.fadeOutMenuMusic();

        std::string moduleName(!_game.isTSL() ? "end_m01aa" : "001ebo");
        // The new game's loading screen plays the module's music; TSL first
        // stops character generation's.
        if (_game.isTSL()) {
            _game.stopLoadMusic();
        }
        _game.setLoadMusicForModule(moduleName);
        _game.loadModule(moduleName);
    }
}

void CharacterGeneration::finishQuickForAutomation(int classSlot, std::string name) {
    const Character *slot = _classSelection ? _classSelection->classButtonCharacter(classSlot) : nullptr;
    if (!slot) {
        throw std::out_of_range("Class slot is out of range: " + std::to_string(classSlot));
    }
    setCharacter(*slot);
    // A new appearance rolls a random name, as on entering the name screen;
    // an explicit name replaces it.
    if (!name.empty()) {
        setCharacterName(std::move(name));
    }
    _type = Type::Quick;
    // MERGE-NOTE(next/scenefix): as startQuick, which the Quick button takes:
    // upstream grants a quick character its class's feats there (a Soldier's
    // Power Attack), and this shortcut never passes through it.
    _services.game.feats.addGrantedFeats(_character.attributes, RacialType::Human, 0, kObjectTagPlayer, true);
    finish();
}

void CharacterGeneration::setCharacter(Character character) {
    bool appearanceChanged = character.appearance != _character.appearance;

    _character = std::move(character);
    _controls.LBL_NAME->setTextMessage(_character.name);

    if (appearanceChanged) {
        reloadCharacterModel();
        _portraitSelection->updatePortraits();
    }

    updateAttributes();
}

void CharacterGeneration::setCharacterName(std::string name) {
    _character.name = std::move(name);
    _controls.LBL_NAME->setTextMessage(_character.name);
}

void CharacterGeneration::reloadCharacterModel() {
    auto &sceneGraph = _services.scene.graphs.get(kSceneCharGen);
    const Control::Extent &extent = _controls.MODEL_LBL->extent();
    float aspect = extent.width / static_cast<float>(extent.height);

    SceneInitializer(sceneGraph)
        .aspect(aspect)
        .depth(kDefaultClipPlaneNear, 10.0f)
        .modelSupplier(bind(&CharacterGeneration::getCharacterModel, this, std::placeholders::_1))
        .modelScale(kModelScale)
        .cameraFromModelNode("camerahook")
        .invoke();

    _controls.MODEL_LBL->setSceneName(kSceneCharGen);
    _controls.PORTRAIT_LBL->setBorderFill(_services.game.portraits.getTextureByAppearance(_character.appearance));
}

std::shared_ptr<ModelSceneNode> CharacterGeneration::getCharacterModel(ISceneGraph &sceneGraph) {
    std::shared_ptr<Creature> creature =
        _game.newPresentationCreature(sceneGraph.name());
    creature->setFacing(-glm::half_pi<float>());
    creature->setAppearance(_character.appearance);
    dressPreview(*creature);
    creature->loadAppearance();
    creature->updateModelAnimation();

    auto model = sceneGraph.newModel(_services.resource.models.get("cgbody_light"), ModelUsage::GUI);
    model->attach("cgbody_light", *creature->sceneNode());

    return model;
}

// A new character wears the starting clothes. A level-up shows the member
// as they are dressed: their armour and headgear, made afresh from the
// items' blueprints so the member's own items stay theirs. Before this the
// level-up always showed the starting clothes.
void CharacterGeneration::dressPreview(Creature &preview) {
    std::shared_ptr<Creature> member = _type == Type::LevelUp ? _levelUpMember.resolve() : nullptr;
    if (!member) {
        preview.equip("g_a_clothes01");
        return;
    }
    for (int slot : {InventorySlots::body, InventorySlots::head}) {
        std::shared_ptr<Item> item = member->getEquippedItem(slot);
        if (item && !item->blueprintResRef().empty()) {
            preview.equip(item->blueprintResRef());
        }
    }
}

void CharacterGeneration::updateAttributes() {
    std::shared_ptr<CreatureClass> clazz(_services.game.classes.get(_character.attributes.getEffectiveClass()));
    _controls.LBL_CLASS->setTextMessage(clazz->name());

    const CreatureAttributes &attributes = _character.attributes;
    int vitality = 0;
    int defense = 0;
    int fortitude = 0;
    int reflex = 0;
    int will = 0;
    if (_type == Type::LevelUp) {
        // A level-up shows what the levelled creature's character sheet will:
        // its own statistics with the coming level and the choices made.
        const LevelUpPreview preview = _game.party().getLeader()->previewLevelUp(levelledAttributes(), clazz->hitdie());
        vitality = preview.maxHitPoints;
        defense = preview.defense;
        fortitude = preview.fortitude;
        reflex = preview.reflex;
        will = preview.will;
    } else {
        // A new character, with no effects or equipment, counts as the made
        // character will: its class's hit die, the Constitution modifier and
        // its vitality feats; its class defense and Dexterity modifier; and
        // its class saves, Conditioning and ability modifiers.
        const auto modifier = [this, &attributes](Ability ability) {
            const int adjustment = _services.game.races.get(kNewCharacterRace).abilityAdjustments[static_cast<size_t>(ability)];
            return getAbilityModifierFromScore(getAbilityScoreFromParts(attributes.getAbilityScore(ability), 0, adjustment));
        };
        const auto hasFeat = [&attributes](FeatType feat) { return attributes.hasFeat(feat); };
        const int hitDie = attributes.classLevels().back().first->hitdie();
        const int constitution = modifier(Ability::Constitution);
        vitality = attributes.getLevelHistoryMaxHitPoints([hitDie](int) { return hitDie; }, constitution, hasFeat);
        defense = kBaseDefense + attributes.getAggregateDefenseBonus(_game.isTSL()) + modifier(Ability::Dexterity);
        const SavingThrows throws = attributes.getAggregateSavingThrows();
        const int conditioning = conditioningSavingThrowBonus(hasFeat);
        const auto save = [conditioning](int classSave, int abilityModifier) {
            return getDerivedSavingThrowBonus(getBaseSavingThrowBonus(classSave, conditioning, 0), abilityModifier, 0);
        };
        fortitude = save(throws.fortitude, constitution);
        reflex = save(throws.reflex, modifier(Ability::Dexterity));
        will = save(throws.will, modifier(Ability::Wisdom));
    }
    _controls.LBL_VIT->setTextMessage(std::to_string(vitality));
    _controls.LBL_DEF->setTextMessage(std::to_string(defense));
    _controls.NEW_FORT_LBL->setTextMessage(std::to_string(fortitude));
    _controls.NEW_REFL_LBL->setTextMessage(std::to_string(reflex));
    _controls.NEW_WILL_LBL->setTextMessage(std::to_string(will));

    _controls.STR_AB_LBL->setTextMessage(std::to_string(attributes.strength()));
    _controls.DEX_AB_LBL->setTextMessage(std::to_string(attributes.dexterity()));
    _controls.CON_AB_LBL->setTextMessage(std::to_string(attributes.constitution()));
    _controls.INT_AB_LBL->setTextMessage(std::to_string(attributes.intelligence()));
    _controls.WIS_AB_LBL->setTextMessage(std::to_string(attributes.wisdom()));
    _controls.CHA_AB_LBL->setTextMessage(std::to_string(attributes.charisma()));
}

void CharacterGeneration::showLevelUpTitle(bool levelUp) {
    _controls.MAIN_TITLE_LBL->setTextMessage(levelUp ? _services.resource.strings.getText(kLevelUpTitleStrRef) : _creationTitle);
    _controls.LBL_LEVEL_VAL->setVisible(levelUp);
    // The separate level caption is KotOR's layout's (a K1 session can
    // present the K2 layout).
    if (!isTSL() && _controls.LBL_LEVEL) {
        _controls.LBL_LEVEL->setVisible(levelUp);
    }
}

CreatureAttributes CharacterGeneration::levelledAttributes() const {
    return _character.attributes.withComingLevel();
}

std::vector<FeatType> CharacterGeneration::addLevelFeats() {
    auto partyLeader = levelUpMember();
    return addLevelGrantedFeats(_character.attributes, _services.game.feats, partyLeader->racialType(), partyLeader->xp(), partyLeader->tag());
}

void CharacterGeneration::addLevelPowers() {
    auto partyLeader = levelUpMember();
    addLevelGrantedPowers(_character.attributes, _services.game.spells, [&partyLeader](SpellType power, ClassType clazz) {
        return partyLeader->canLearnPower(power, clazz);
    });
}

void CharacterGeneration::goToNextStep() {
    switch (_type) {
    case Type::LevelUp:
        _levelUp->goToNextStep();
        break;
    case Type::Custom:
        _custom->goToNextStep();
        break;
    default:
        _quick->goToNextStep();
        break;
    }
}

} // namespace game

} // namespace reone
