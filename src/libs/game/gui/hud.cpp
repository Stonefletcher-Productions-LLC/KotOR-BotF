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

#include "reone/game/gui/hud.h"

#include <algorithm>
#include <cmath>
#include <functional>
#include <optional>
#include <vector>

#include "reone/audio/mixer.h"
#include "reone/game/action/castspellatlocation.h"
#include "reone/game/action/castspellatobject.h"
#include "reone/game/action/usefeat.h"
#include "reone/game/combat.h"
#include "reone/game/d20/feat.h"
#include "reone/game/d20/feats.h"
#include "reone/game/d20/spell.h"
#include "reone/game/di/services.h"
#include "reone/game/effect/visual.h"
#include "reone/game/game.h"
#include "reone/game/gui/map.h"
#include "reone/game/gui/sounds.h"
#include "reone/game/object/area.h"
#include "reone/game/object/camera.h"
#include "reone/game/object/creature.h"
#include "reone/game/object/item.h"
#include "reone/game/object/module.h"
#include "reone/game/party.h"
#include "reone/game/talents.h"
#include "reone/game/savedruntime.h"
#include "reone/game/coopsession.h"
#include "reone/graphics/context.h"
#include "reone/graphics/font.h"
#include "reone/resource/provider/fonts.h"
#include "reone/graphics/mesh.h"
#include "reone/graphics/meshregistry.h"
#include "reone/graphics/shaderregistry.h"
#include "reone/graphics/uniforms.h"
#include "reone/gui/control/label.h"
#include "reone/gui/guis.h"
#include "reone/resource/exception/notfound.h"
#include "reone/resource/provider/audioclips.h"
#include "reone/resource/provider/textures.h"
#include "reone/resource/strings.h"
#include "reone/system/logutil.h"
#include "reone/system/smallvector.h"
#include "reone/resource/2da.h"
#include "reone/resource/di/services.h"
#include "reone/resource/provider/2das.h"

#include "reone/game/action/attackobject.h"
#include "reone/game/combatqueue.h"
#include "reone/game/action/switchweapons.h"
#include "reone/game/creaturestates.h"

using namespace reone::audio;

using namespace reone::graphics;
using namespace reone::gui;
using namespace reone::resource;

namespace reone {

namespace game {

/**
 * TSL enlarges parts of its interface by half for each full 1024 pixels of
 * screen width past 1022.
 */
static float interfaceScalar(bool tsl, int screenWidth) {
    return tsl && screenWidth > 1022 ? 1.0f + ((screenWidth - 1022) / 1024) * 0.5f : 1.0f;
}

/**
 * The state a party portrait shows, in order of precedence: fallen, able to
 * level up, held helpless. A fallen member shows no mark; a pending level-up
 * shows ahead of being held helpless.
 */
enum class PortraitState {
    Normal,
    Down,
    LevelUp,
    Debilitated
};

static PortraitState portraitState(const Creature &member) {
    if (member.isDead() || member.isTemporarilyDead()) {
        return PortraitState::Down;
    }
    if (member.isLevelUpPending()) {
        return PortraitState::LevelUp;
    }
    if (member.isDebilitated()) {
        return PortraitState::Debilitated;
    }
    return PortraitState::Normal;
}

// Effect stacks
//
// Each portrait shows one icon for every beneficial effect on its member and
// one for every harmful effect, stacked over the portrait. A member who is
// fallen, able to level up or held helpless shows no stacks. The icons are
// laid out to the pixel by the rules below.

/** The leader's portrait stacks at most nine icons of a kind; another member's at most five. */
static constexpr int kLeaderEffectStackMax = 9;
static constexpr int kMemberEffectStackMax = 5;
/** A stack of up to four icons is centred on the portrait's effect icon. */
static constexpr int kCentredEffectStackMax = 4;
/** A longer harmful stack starts this far above the bottom of the portrait. */
static constexpr int kLeaderEffectStackBottomMargin = 16;
static constexpr int kMemberEffectStackBottomMargin = 8;

/** The distance between the icons of a stack, before scaling. */
static int effectStackSpacing(int count, bool leader) {
    if (!leader) {
        return 5;
    }
    switch (count) {
    case 6:
        return 8;
    case 7:
        return 7;
    case 8:
        return 6;
    case 9:
        return 5;
    default:
        return 10;
    }
}

/** In a stack of seven or eight icons, the gaps after the first and the third icon are a pixel narrower. */
static bool isEffectStackGapNarrowed(int count, int index) {
    return (count == 7 || count == 8) && (index == 0 || index == 2);
}

/**
 * Draw \p label once for each icon of a stack of \p effects, clipped to the
 * portrait. Beneficial icons are drawn from the top down, harmful ones from the
 * bottom up.
 */
static void renderEffectStack(
    Label &label,
    const Control::Extent &portrait,
    int effects,
    bool leader,
    bool beneficial,
    float scalar,
    const glm::ivec2 &screenSize,
    const glm::ivec2 &controlOffset,
    scene::IRenderPass &pass,
    graphics::IContext &context) {

    const int count = std::min(effects, leader ? kLeaderEffectStackMax : kMemberEffectStackMax);
    if (count == 0) {
        return;
    }
    const int spacing = static_cast<int>(effectStackSpacing(count, leader) * scalar);
    const int direction = beneficial ? 1 : -1;
    int top;
    if (count <= kCentredEffectStackMax) {
        top = label.extent().top - direction * (count - 1) * (spacing / 2);
    } else if (beneficial) {
        top = portrait.top + 1;
    } else {
        const int bottomMargin = leader ? kLeaderEffectStackBottomMargin : kMemberEffectStackBottomMargin;
        top = portrait.top + portrait.height - bottomMargin - 1;
    }

    const glm::ivec4 clip {controlOffset.x + portrait.left, controlOffset.y + portrait.top, portrait.width, portrait.height};

    bool wasVisible = label.isVisible();
    label.setVisible(true);
    graphics::withScissorRect(context, screenSize, clip, [&]() {
        for (int index = 0; index < count; ++index) {
            glm::ivec2 offset = controlOffset;
            offset.y += top - label.extent().top;
            label.render(screenSize, offset, pass);
            top += direction * spacing;
            if (isEffectStackGapNarrowed(count, index)) {
                top -= direction;
            }
        }
    });
    label.setVisible(wasVisible);
}

// END Effect stacks

// Pause indicator

/** Pause indicator text for a pause reason; `press` shows the unpause prompt. */
struct PauseReasonText {
    int k1StrRef;
    int k2StrRef;
    bool press;
};

/** The indicator's text for \p reason; the reasons it leaves out show no indicator. */
static std::optional<PauseReasonText> pauseReasonText(PauseReason reason) {
    switch (reason) {
    case PauseReason::Player:
        return PauseReasonText {1508, 1508, true};
    case PauseReason::EnemySighted:
        return PauseReasonText {48212, 48732, false};
    case PauseReason::EndOfCombatRound:
        return PauseReasonText {42432, 42432, true};
    case PauseReason::ActionMenu:
        return PauseReasonText {42482, 42482, true};
    case PauseReason::NewTargetSelected:
        return PauseReasonText {42481, 42481, true};
    case PauseReason::PartyKilled:
        return PauseReasonText {42397, 42397, true};
    case PauseReason::MineSighted:
        return PauseReasonText {49118, 48735, false};
    case PauseReason::CombatOrder:
        return PauseReasonText {48423, 48734, true};
    default:
        return std::nullopt;
    }
}

/** TSL's unpause prompt under the reason. */
static constexpr int kK2PausePressStrRef = 136311;
/** TSL's unpause prompts in a swoop race and in any other minigame. */
static constexpr int kK2SwoopPausePressStrRef = 136309;
static constexpr int kK2MinigamePausePressStrRef = 136318;
/** The prompt sits this far below the reason, and the panel ends this far below its last line, before scaling. */
static constexpr int kPausePromptGap = 2;
static constexpr int kPausePanelBottomPadding = 5;
/** The panel's distance below the menu bar and from the right edge of the screen: KotOR's, and TSL's before scaling. */
static constexpr int kK1PausePanelMargin = 3;
static constexpr float kK2PausePanelTop = 11.0f;
static constexpr float kK2PausePanelRight = 6.0f;

// END Pause indicator

static std::string g_attackIcon("i_attack");
static std::string g_switchWeaponsIcon("i_swtchwpn");

/** The action queue's icons for round entries that show no command of their own. */
static const std::string kEquipIcon {"i_equip"};
static const std::string kUnequipIcon {"i_unequip"};
static const std::string kDefensiveStanceIcon {"i_stancedef"};
static const std::string kSwitchWeaponsIcon {"i_swtchwpn"};
/** The number of icons in the action queue. */
static constexpr size_t kActionQueueSize = 4;
/** The alpha of the queue's first icon while no round action is under way. */
static constexpr float kIdleActionQueueOpacity = 0.25f;
// A co-op guest's own order the host has not listed yet (coopcommandfeedback.h).
static constexpr float kPendingActionQueueOpacity = 0.5f;

/**
 * A cast shows its spell's icon. The use of an item shows the item's icon
 * while the item is still in the game, and nothing once it is gone.
 */
static std::shared_ptr<graphics::Texture> castIcon(const Spell &spell, const std::optional<std::shared_ptr<Item>> &item) {
    if (!item) {
        return spell.icon;
    }
    return *item && (*item)->isRuntimeLive() ? (*item)->icon() : nullptr;
}

/**
 * A co-op guest's queued item use: the host's queue lists it as the cast of
 * the item's spell (kQueueSpell), and the item ability rows of spells.2da
 * (grenades, medpacs) have no icon. It shows the icon of the item the guest's
 * character uses it through, as castIcon shows the host's: carried or worn,
 * or in the party's shared inventory.
 */
static std::shared_ptr<graphics::Texture> itemUseIcon(const Party &party, const std::shared_ptr<Creature> &user, SpellType spell) {
    std::shared_ptr<Item> item = findItemGrantingSpell(*user, spell);
    if (!item) {
        if (auto holder = party.sharedInventoryReceiver(user)) {
            for (const auto &carried : holder->items()) {
                if (carried && carried->activateSpell() == spell) {
                    item = carried;
                    break;
                }
            }
        }
    }
    return item ? item->icon() : nullptr;
}

/** Authored-canvas gap between the minimap frame and the TSL bark bubble. */
static constexpr int kBarkBubbleMapGap = 8;

/**
 * TSL's box of the action bar's announcements and prompts: its place on the
 * authored canvas, its frame in the interface's green, its fill tinted like
 * the rest of the HUD, and its text in the highlight colour.
 */
static constexpr char kNoticeBoxTag[] = "LBL_ACTIONNOTICE";
static const gui::Control::Extent kNoticeBoxExtent {4, 398, 252, 96};
static constexpr char kNoticeBoxCorner[] = "uibit_brdr_16bct";
static constexpr char kNoticeBoxEdge[] = "uibit_brdr_16bet";
static constexpr char kNoticeBoxFill[] = "uibit_fill_2bt";
static constexpr int kNoticeBoxBorderDimension = 16;
static const glm::vec3 kNoticeBoxBorderColor = kTSLColorNewGreen;
static const glm::vec3 kNoticeBoxTextColor {0.7f, 0.7f, 0.6f};
static constexpr char kNoticeBoxFont[] = "dialogfont16x16";

/** The combat line shown while the leader is held helpless. */
static constexpr int kLeaderDebilitatedCombatMessage = 47915;
/** The visuals the player character shows on a shift to the dark or light side (TSL). */
static constexpr int kDarkSideVisual = 9014;
static constexpr int kLightSideVisual = 9015;

static void tintHUDMenuButton(const std::shared_ptr<Button> &button, const glm::vec3 &baseColor) {
    if (!button) {
        return;
    }
    button->setBorderColor(baseColor);
}

void HUD::preload(IGUI &gui) {
    gui.setResolution(800, 600);
    gui.setScaling(GUI::ScalingMode::PositionRelativeToCenter);
    // A high-resolution layout pack (K1 HR Menus) authors mipc28x6 on its
    // own 1920x1080 canvas. Laid out on the stock 800x600 one, every control
    // came out 2.4 times the pack's size at 2560x1440: the top-left status
    // flashes (LBL_PLOTXP and its row) ballooned beside the minimap and the
    // controls anchored right or bottom were pushed off the screen. The HUD
    // takes the layout's canvas as the other game GUIs do (#173); a stock
    // layout keeps 800x600.
    gui.enableAuthoredMenuCanvas();
    gui.setImageButtonTextPulses(isTSL());

    static constexpr const char *kCentredCombatControls[] = {
        "BTN_CLEARALL", "BTN_CLEARONE", "BTN_CLEARONE2",
        "LBL_CMBTMODEMSG", "LBL_CMBTMSGBG", "LBL_COMBATBG1", "LBL_COMBATBG2", "LBL_COMBATBG3",
        "LBL_QUEUE0", "LBL_QUEUE1", "LBL_QUEUE2", "LBL_QUEUE3"};
    for (auto tag : kCentredCombatControls) {
        gui.setControlScaling(tag, GUI::ScalingMode::ScaledRelativeToCenter);
    }
}

template <class T>
static void setVisible(const std::shared_ptr<T> &control, bool visible) {
    if (control) {
        control->setVisible(visible);
    }
}

template <class T>
static void setOnClick(const std::shared_ptr<T> &control, std::function<void()> fn) {
    if (control) {
        control->setOnClick(std::move(fn));
    }
}

std::vector<std::string> HUD::expectedTags(bool tsl) {
    // The tags this HUD binds by name and that its layout authors. K1 and K2
    // share the rest; any one may be missing without the HUD failing.
    std::vector<std::string> tags {
        "BTN_ABI", "BTN_CHAR", "BTN_CHAR1", "BTN_CHAR2", "BTN_CHAR3", "BTN_CLEARALL", "BTN_CLEARONE",
        "BTN_CLEARONE2", "BTN_EQU", "BTN_INV", "BTN_JOU", "BTN_MAP", "BTN_MINIMAP", "BTN_MSG", "BTN_OPT",
        "BTN_TARGET0", "BTN_TARGET1", "BTN_TARGET2", "BTN_TARGETDOWN0", "BTN_TARGETDOWN1", "BTN_TARGETDOWN2",
        "BTN_TARGETUP0", "BTN_TARGETUP1", "BTN_TARGETUP2", "LBL_ARROW", "LBL_ARROW_MARGIN", "LBL_BACK1",
        "LBL_BACK2", "LBL_BACK3", "LBL_CASH", "LBL_CHAR1", "LBL_CHAR2", "LBL_CHAR3", "LBL_CMBTEFCTINC1",
        "LBL_CMBTEFCTINC2", "LBL_CMBTEFCTINC3", "LBL_CMBTEFCTRED1", "LBL_CMBTEFCTRED2", "LBL_CMBTEFCTRED3",
        "LBL_CMBTMODEMSG", "LBL_CMBTMSGBG", "LBL_COMBATBG3", "LBL_DARKSHIFT", "LBL_DEBILATATED1",
        "LBL_DEBILATATED2", "LBL_DEBILATATED3", "LBL_DISABLE1", "LBL_DISABLE2", "LBL_DISABLE3", "LBL_HEALTHBG",
        "LBL_ITEMLOST", "LBL_ITEMRCVD", "LBL_JOURNAL", "LBL_LEVELUP1", "LBL_LEVELUP2", "LBL_LEVELUP3",
        "LBL_LIGHTSHIFT", "LBL_MAP", "LBL_MAPBORDER", "LBL_MAPVIEW", "LBL_MENUBG", "LBL_MOULDING1",
        "LBL_MOULDING3", "LBL_NAME", "LBL_NAMEBG", "LBL_PLOTXP", "LBL_QUEUE0", "LBL_QUEUE1", "LBL_QUEUE2",
        "LBL_QUEUE3", "LBL_STEALTHXP", "LBL_TARGET0", "LBL_TARGET1", "LBL_TARGET2", "PB_FORCE1", "PB_FORCE2",
        "PB_FORCE3", "PB_HEALTH", "PB_VIT1", "PB_VIT2", "PB_VIT3", "TB_PAUSE", "TB_SOLO", "TB_STEALTH",
        "LBL_ACTIONDESC", "LBL_ACTIONDESCBG"};
    for (int i = 0; i < (tsl ? 6 : 4); ++i) {
        for (auto prefix : {"BTN_ACTION", "LBL_ACTION", "BTN_ACTIONUP", "BTN_ACTIONDOWN"}) {
            tags.push_back(prefix + std::to_string(i));
        }
    }
    if (tsl) {
        tags.push_back("BTN_SWAPWEAPONS");
    } else {
        for (auto tag : {"LBL_COMBATBG1", "LBL_COMBATBG2", "LBL_LVLUPBG1", "LBL_LVLUPBG2", "LBL_LVLUPBG3", "LBL_MOULDING2"}) {
            tags.push_back(tag);
        }
    }
    return tags;
}

void HUD::addAutoCombatButton() {
    if (!isTSL()) {
        // K1 layout: the toggle joins the weapon-set controls left of the
        // quick bar, in K1 art (K1HUDControls).
        auto firstSlot = findControl<gui::Button>("BTN_ACTION0");
        _k1Controls = std::make_unique<K1HUDControls>(*_gui);
        _k1Controls->build(
            firstSlot ? firstSlot->authoredExtent() : K1HUDControls::defaultFirstQuickSlot(),
            [this]() {
                if (auto leader = _game.viewedCreature()) {
                    if (auto *coop = _game.coop(); (coop && coop->isClient()) || _game.party().canTakeLocalOrders(*leader)) {
                        requestWeaponSwitch(_game, *leader);
                    }
                }
            },
            [this]() {
                _game.toggleLeaderAutoCombat();
            });
        return;
    }
    std::shared_ptr<Control> anchor = isTSL() && _controls.BTN_SWAPWEAPONS
                                          ? std::static_pointer_cast<Control>(_controls.BTN_SWAPWEAPONS)
                                          : std::static_pointer_cast<Control>(_controls.BTN_CLEARALL);
    if (!anchor) {
        return;
    }
    auto button = std::shared_ptr<Control>(_gui->newControl(ControlType::Button, "BTN_AUTOCOMBAT"));
    button->setBorder(anchor->border());
    button->setText(anchor->text());
    button->setTextMessage("AI");
    // Authored coordinates, so every layout pass places it as it places the
    // anchor.
    auto extent = anchor->authoredExtent();
    const int gap = std::max(2, extent.width / 8);
    extent.left -= extent.width + gap;
    button->setAuthoredExtent(extent);
    button->setExtent(extent);
    button->setOnClick([this]() {
        _game.toggleLeaderAutoCombat();
    });
    _gui->addControlToFront(button, IGUI::ControlCoordinates::Authored);
    _autoCombatButton = std::move(button);
    _autoCombatButton->setVisible(false);
}

void HUD::refreshAutoCombatButton(bool visible) {
    if (!_autoCombatButton) {
        return;
    }
    _autoCombatButton->setVisible(visible);
    auto leader = _game.viewedCreature();
    bool on = leader && leader->autoCombat();
    // Lit while on, dimmed while off.
    _autoCombatButton->setTextColor(on ? glm::vec3(0.4f, 1.0f, 0.4f) : glm::vec3(0.6f, 0.6f, 0.6f));
}

void HUD::onGUILoaded() {
    bindControls();
    addAutoCombatButton();

    // Both layouts ship the literal placeholder "Combat mode message" in this
    // label; it only ever shows text the game gives it.
    if (_controls.LBL_CMBTMODEMSG) {
        _controls.LBL_CMBTMODEMSG->setTextMessage("");
    }

    // Every branch below keys off the presentation (isTSL()), never the
    // running game: a K1 session can present the K2 layout. Any control the
    // loaded layout lacks is simply skipped.
    if (!isTSL()) {
        // The GUI control tree outlives this wrapper in the GUI cache. Derive
        // from the live layout inputs so rebuilding a HUD cannot feed the
        // previous presentation scale back into itself.
        const float combatTextScale = _gui->scale() * _gui->textScale() * kK1CombatTextScale;
        for (Control *control : {
                 static_cast<Control *>(_controls.LBL_CMBTMODEMSG.get()),
                 static_cast<Control *>(_controls.BTN_CLEARALL.get()),
                 static_cast<Control *>(_controls.BTN_CLEARONE.get()),
                 static_cast<Control *>(_controls.BTN_CLEARONE2.get())}) {
            if (control) {
                control->setScale(combatTextScale);
            }
        }
        if (auto actionDescription = findControl<gui::Label>("LBL_ACTIONDESC")) {
            actionDescription->setScale(combatTextScale);
        }
    }

    // TSL's party bars show their art at the bar's size, cut to the value.
    if (_game.isTSL()) {
        for (auto &bar : {_controls.PB_VIT1, _controls.PB_VIT2, _controls.PB_VIT3,
                          _controls.PB_FORCE1, _controls.PB_FORCE2, _controls.PB_FORCE3}) {
            bar->setRevealsArt(true);
        }
    }

    // The menu strip and the action queue are icon artwork, magnified on any
    // modern screen, so they get their alpha edge reconstructed.
    for (auto &icon : {_controls.BTN_EQU, _controls.BTN_INV, _controls.BTN_CHAR,
                       _controls.BTN_ABI, _controls.BTN_MSG, _controls.BTN_JOU,
                       _controls.BTN_MAP, _controls.BTN_OPT}) {
        if (icon) {
            icon->setSharpenBorderFillAlpha(true);
        }
    }
    for (auto &icon : {_controls.LBL_QUEUE0, _controls.LBL_QUEUE1,
                       _controls.LBL_QUEUE2, _controls.LBL_QUEUE3}) {
        if (icon) {
            icon->setSharpenBorderFillAlpha(true);
        }
    }

    _actionBar.addDescription(
        findControl<gui::Label>("LBL_ACTIONDESC"),
        findControl<gui::Label>("LBL_ACTIONDESCBG"));
    if (_game.isTSL()) {
        loadNoticeBox();
    }

    // TSL adds a sixth slot, the forms.
    const int actionSlots = _game.isTSL() ? 6 : 5;
    for (int i = 0; i < actionSlots; ++i) {
        auto action = findControl<gui::Button>(str(boost::format("BTN_ACTION%d") % i));
        auto icon = findControl<gui::Button>(str(boost::format("LBL_ACTION%d") % i));
        auto up = findControl<gui::Button>(str(boost::format("BTN_ACTIONUP%d") % i));
        auto down = findControl<gui::Button>(str(boost::format("BTN_ACTIONDOWN%d") % i));

        if (action && icon && up && down) {
            _actionBar.addSlot(action, icon, up, down);
        }
    }
    for (auto control : std::initializer_list<std::shared_ptr<Control>> {
             _controls.BTN_CLEARALL, _controls.BTN_TARGET0, _controls.BTN_TARGET1, _controls.BTN_TARGET2,
             _controls.BTN_TARGETDOWN0, _controls.BTN_TARGETDOWN1, _controls.BTN_TARGETDOWN2,
             _controls.BTN_TARGETUP0, _controls.BTN_TARGETUP1, _controls.BTN_TARGETUP2,
             _controls.LBL_ARROW_MARGIN, _controls.LBL_CASH,
             _controls.LBL_CMBTEFCTINC1, _controls.LBL_CMBTEFCTINC2, _controls.LBL_CMBTEFCTINC3,
             _controls.LBL_CMBTEFCTRED1, _controls.LBL_CMBTEFCTRED2, _controls.LBL_CMBTEFCTRED3,
             _controls.LBL_CMBTMODEMSG, _controls.LBL_CMBTMSGBG, _controls.LBL_COMBATBG3,
             _controls.LBL_DARKSHIFT, _controls.LBL_DEBILATATED1, _controls.LBL_DEBILATATED2,
             _controls.LBL_DEBILATATED3, _controls.LBL_DISABLE1, _controls.LBL_DISABLE2, _controls.LBL_DISABLE3,
             _controls.LBL_JOURNAL, _controls.LBL_HEALTHBG, _controls.PB_HEALTH, _controls.LBL_ITEMRCVD, _controls.LBL_ITEMLOST,
             _controls.LBL_LIGHTSHIFT, _controls.LBL_MAP, _controls.LBL_MOULDING1, _controls.LBL_MOULDING3,
             _controls.LBL_NAME, _controls.LBL_NAMEBG, _controls.LBL_PLOTXP, _controls.LBL_STEALTHXP,
             _controls.LBL_ARROW}) {
        setVisible(control, false);
    }
    // Pause, solo mode and Stealth Mode are live (k1hud_parity_2.md,
    // stealth.md): their SELECTED art shows the state. K1's mipc2* layouts
    // author TB_STEALTH right of solo; its mipc* ones get one there.
    addK1StealthToggle();
    for (auto &toggle : {_controls.TB_PAUSE, _controls.TB_SOLO, _controls.TB_STEALTH}) {
        if (toggle) {
            toggle->setShowCheckedFill(true);
            toggle->setSharpenBorderFillAlpha(true);
        }
    }
    // The toggles act as upstream's buttons; a co-op client hands each to the
    // host first (pause for everyone, the host's follow mode and stealth).
    setOnClick(_controls.TB_PAUSE, [this]() {
        if (auto *coop = _game.coop(); coop && coop->handlePauseKey()) {
            return;
        }
        _game.pressPauseButton();
    });
    setOnClick(_controls.TB_SOLO, [this]() {
        if (auto *coop = _game.coop(); coop && coop->isClient()) {
            return;
        }
        _game.showSoloModeQuery(false);
    });
    setOnClick(_controls.TB_STEALTH, [this]() {
        if (auto *coop = _game.coop(); coop && coop->isClient()) {
            _game.toggleStealthAsKey(); // submits the request to the host
            return;
        }
        _game.requestStealth();
    });
    setVisible(_controls.TB_STEALTH, false);

    if (isTSL()) {
        // KotOR shows its three mouldings; TSL only the second (upstream).
        setVisible(_controls.LBL_MOULDING1, false);
        setVisible(_controls.LBL_MOULDING3, false);
        tintHUDMenuButton(_controls.BTN_EQU, _baseColor);
        tintHUDMenuButton(_controls.BTN_INV, _baseColor);
        tintHUDMenuButton(_controls.BTN_CHAR, _baseColor);
        tintHUDMenuButton(_controls.BTN_ABI, _baseColor);
        tintHUDMenuButton(_controls.BTN_MSG, _baseColor);
        tintHUDMenuButton(_controls.BTN_JOU, _baseColor);
        tintHUDMenuButton(_controls.BTN_MAP, _baseColor);
        tintHUDMenuButton(_controls.BTN_OPT, _baseColor);
        tintHUDMenuButton(_controls.BTN_SWAPWEAPONS, _baseColor);
        // The portrait frames and the quick-bar arrows are colour masks too;
        // untinted they draw white and khaki. (Border fills follow the
        // border colour since upstream #421.)
        for (auto &frame : {_controls.LBL_BACK1, _controls.LBL_BACK2, _controls.LBL_BACK3}) {
            if (frame) {
                frame->setBorderColor(_baseColor);
            }
        }
        for (int i = 0; i < 6; ++i) {
            for (auto prefix : {"BTN_ACTIONUP", "BTN_ACTIONDOWN"}) {
                if (auto arrow = findControl<gui::Button>(prefix + std::to_string(i))) {
                    arrow->setBorderColor(_baseColor);
                    arrow->setHilightColor(_hilightColor);
                }
            }
        }
    } else {
        setVisible(_controls.LBL_COMBATBG1, false);
        setVisible(_controls.LBL_COMBATBG2, false);
    }

    setOnClick(_controls.BTN_EQU, [this]() {
        _game.openInGameMenu(InGameMenuTab::Equipment);
    });
    setOnClick(_controls.BTN_INV, [this]() {
        _game.openInGameMenu(InGameMenuTab::Inventory);
    });
    setOnClick(_controls.BTN_CHAR, [this]() {
        _game.openInGameMenu(InGameMenuTab::Character);
    });
    setOnClick(_controls.BTN_ABI, [this]() {
        _game.openInGameMenu(InGameMenuTab::Abilities);
    });
    setOnClick(_controls.BTN_MSG, [this]() {
        // K2's menu bar puts Party here; its screen lists K1's roster in a K1
        // session (p1_k2menus.md). K1's opens Messages.
        if (isTSL()) {
            _game.openInGameMenu(InGameMenuTab::Party);
        } else {
            _game.openInGameMenu(InGameMenuTab::Messages);
        }
    });
    setOnClick(_controls.BTN_JOU, [this]() {
        _game.openInGameMenu(InGameMenuTab::Journal);
    });
    setOnClick(_controls.BTN_MAP, [this]() {
        _game.openInGameMenu(InGameMenuTab::Map);
    });
    setOnClick(_controls.BTN_OPT, [this]() {
        _game.openInGameMenu(InGameMenuTab::Options);
    });
    // The weapon swap queues through the leader's combat round; a co-op
    // client asks the host (requestWeaponSwitch).
    setOnClick(_controls.BTN_SWAPWEAPONS, [this]() {
        if (auto leader = _game.viewedCreature()) {
            if (auto *coop = _game.coop(); (coop && coop->isClient()) || _game.party().canTakeLocalOrders(*leader)) {
                requestWeaponSwitch(_game, *leader);
            }
        }
    });
    // Clear All leaves combat mode and clears the leader's actions, which one
    // that cannot be commanded keeps, its pending round entries and its targets.
    // The button shows only while the leader is in combat mode.
    // It also takes the rejection message off the action bar.
    setOnClick(_controls.BTN_CLEARALL, [this]() {
        // Co-op: a client's character fights on the host, which clears it.
        if (auto *coop = _game.coop(); coop && coop->isClient()) {
            coop->submitRequest(net::CommandType::Cancel, 0, 1);
            return;
        }
        const auto leader = _game.viewedCreature();
        if (!leader || !_game.party().canTakeLocalOrders(*leader)) {
            return;
        }
        leader->setPartyCombatMode(false);
        _game.combat().clearAllOrders(*leader);
        _actionBar.clearRejection();
    });
    // Both clear-one buttons clear one action.
    auto clearOne = [this]() {
        if (auto *coop = _game.coop(); coop && coop->isClient()) {
            coop->submitRequest(net::CommandType::Cancel, 0, 2); // the host clears it
            return;
        }
        const auto leader = _game.viewedCreature();
        if (leader && _game.party().canTakeLocalOrders(*leader)) _game.clearOneAction();
    };
    setOnClick(_controls.BTN_CLEARONE, clearOne);
    setOnClick(_controls.BTN_CLEARONE2, clearOne);
    // While the action bar waits for the party member to use an item on, a
    // portrait picks its member, and pointing at one names it.
    const std::array<std::shared_ptr<gui::Button>, 3> portraitButtons {
        _controls.BTN_CHAR1, _controls.BTN_CHAR2, _controls.BTN_CHAR3};
    for (int portrait = 0; portrait < 3; ++portrait) {
        if (!portraitButtons[portrait]) {
            continue;
        }
        portraitButtons[portrait]->setOnSelectionChanged([this, portrait](bool selected) {
            _actionBar.pointAtPartyItemTarget(selected ? portraitMemberIndex(portrait) : std::nullopt);
        });
    }
    setOnClick(_controls.BTN_CHAR1, [this]() {
        if (_actionBar.isChoosingPartyItemTarget()) {
            _actionBar.usePartyItemOn(0);
            return;
        }
        // The controlled character's portrait opens the character sheet
        // while a level-up is due, the equipment otherwise.
        auto viewed = _game.viewedCreature();
        const bool levelUp = viewed && viewed->isLevelUpPending();
        _game.openInGameMenu(levelUp ? InGameMenuTab::Character : InGameMenuTab::Equipment);
    });
    // Otherwise a member who is down cannot take control. The player's
    // choice of leader goes through the party's co-op leadership rule.
    auto selectMember = [this](int portrait) {
        auto index = portraitMemberIndex(portrait);
        if (!index) {
            return;
        }
        if (_actionBar.isChoosingPartyItemTarget()) {
            _actionBar.usePartyItemOn(*index);
            return;
        }
        auto member = _game.party().getMember(*index);
        if (!member || member->isDead() || member->isTemporarilyDead()) {
            return;
        }
        _game.party().playerSetLeaderByIndex(*index);
    };
    setOnClick(_controls.BTN_CHAR2, [selectMember]() { selectMember(1); });
    setOnClick(_controls.BTN_CHAR3, [selectMember]() { selectMember(2); });

    // The target menu's columns stand as the layout places them.
    _select.init(_controls.LBL_ARROW_MARGIN,
                 {SelectionOverlay::ColumnControls {_controls.BTN_TARGET0, _controls.BTN_TARGETUP0, _controls.BTN_TARGETDOWN0, _controls.LBL_TARGET0},
                  SelectionOverlay::ColumnControls {_controls.BTN_TARGET1, _controls.BTN_TARGETUP1, _controls.BTN_TARGETDOWN1, _controls.LBL_TARGET1},
                  SelectionOverlay::ColumnControls {_controls.BTN_TARGET2, _controls.BTN_TARGETUP2, _controls.BTN_TARGETDOWN2, _controls.LBL_TARGET2}},
                 _gui->authoredUnitScale());

    _barkBubble = std::make_unique<BarkBubble>(_game, _services);
    if (isTSL() && _controls.LBL_MAPBORDER) {
        // TSL authors the bark bubble over the minimap frame. Keep it below;
        // both GUIs share the 800x600 authored canvas.
        const auto &mapBorder = _controls.LBL_MAPBORDER->authoredExtent();
        _barkBubble->setAuthoredTop(mapBorder.top + mapBorder.height + kBarkBubbleMapGap);
    }
    _barkBubble->init();

    _statusSummary = std::make_unique<StatusSummary>(_game, _services, _game.statusSummary());
    _statusSummary->init();
    _statusSummary->setOnStatusFlash([this](StatusSummaryCategory category) { flashStatus(category); });

    _areaTransition = std::make_unique<AreaTransition>(_game, _services);
    _areaTransition->init();

    loadPausePanel();
}

void HUD::loadNoticeBox() {
    auto notice = std::static_pointer_cast<gui::Button>(std::shared_ptr<Control>(_gui->newControl(ControlType::Button, kNoticeBoxTag)));
    notice->setAuthoredExtent(kNoticeBoxExtent);
    gui::Control::Border border;
    border.corner = _services.resource.textures.get(kNoticeBoxCorner, TextureUsage::GUI);
    border.edge = _services.resource.textures.get(kNoticeBoxEdge, TextureUsage::GUI);
    border.fill = _services.resource.textures.get(kNoticeBoxFill, TextureUsage::GUI);
    border.color = kNoticeBoxBorderColor;
    border.dimension = kNoticeBoxBorderDimension;
    notice->setBorder(border);
    notice->setHilight(border);
    notice->setTextFont(kNoticeBoxFont);
    notice->setTextAlignment(Control::TextAlign::LeftTop);
    notice->setTextColor(kNoticeBoxTextColor);
    _actionBar.addNotice(notice);
    _gui->addControlToFront(notice, IGUI::ControlCoordinates::Authored);
}

std::optional<int> HUD::portraitMemberIndex(int portrait) const {
    const Party &party = _game.party();
    if (auto *coop = _game.coop(); coop && coop->pairedMode() && portrait > 0 &&
        (coop->pairedGuestMain() || (coop->isClient() && coop->controlledHostId()))) {
        // Use the two-member layout. Preserve the real index for targeting and selection.
        if (portrait == 2) {
            for (int i = 1; i < party.getSize(); ++i) {
                auto member = party.getMember(i);
                if (member && (coop->isHost() ? !coop->isPairedGuestCompanion(member->id()) : member != party.player())) {
                    return i;
                }
            }
        }
        return std::nullopt;
    }
    int index = portrait;
    if (party.getSize() == 2 && portrait > 0) {
        if (portrait == 1) {
            return std::nullopt;
        }
        index = 1;
    }
    if (!party.getMember(index)) {
        return std::nullopt;
    }
    return index;
}

void HUD::loadPausePanel() {
    _pauseGUI = _presentation.guis.get(guiResRef("pause"), [this](IGUI &gui) {
        GameGUI::preload(gui);
        gui.setScaling(GUI::ScalingMode::PositionRelativeToCenter);
    });
    if (!_pauseGUI) {
        throw ResourceNotFoundException("GUI not found: " + guiResRef("pause"));
    }
    _pauseGUI->setEventListener(*this);
    auto find = [this](const std::string &tag) { return _pauseGUI->findControl(tag); };
    _pauseControls.BTN_UNPAUSE = std::static_pointer_cast<Button>(find("BTN_UNPAUSE"));
    _pauseControls.LBL_PAUSEREASON = std::static_pointer_cast<Label>(find("LBL_PAUSEREASON"));
    _pauseControls.LBL_PRESS = std::static_pointer_cast<Label>(find("LBL_PRESS"));
    // The prompt's authored text takes custom tokens.
    _pauseControls.LBL_PRESS->setTextMessage(_game.substituteCustomTokens(_pauseControls.LBL_PRESS->text().text));
    // The reason and the prompt pulse.
    _pauseControls.LBL_PAUSEREASON->setTextPulsing(true);
    _pauseControls.LBL_PRESS->setTextPulsing(true);
    // A click anywhere on the indicator resumes play.
    _pauseControls.BTN_UNPAUSE->setOnClick([this]() {
        _game.togglePlayerPause();
    });
    _pauseLayoutReason.reset();
}

bool HUD::isPausePanelShown() const {
    return _game.isPaused() && pauseReasonText(_game.pauseReason()).has_value();
}

void HUD::updatePausePanel(float dt) {
    if (!isPausePanelShown()) {
        if (_pauseLayoutReason) {
            _pauseGUI->clearSelection();
            _pauseLayoutReason.reset();
        }
        return;
    }
    const PauseReason reason = _game.pauseReason();
    if (_pauseLayoutReason != reason || _pauseLayoutPlace != pausePlace()) {
        layoutPausePanel(reason);
    }
    _pauseGUI->update(dt);
}

int HUD::pausePlace() const {
    switch (_game.currentScreen()) {
    case Game::Screen::SwoopRace:
        return 1;
    case Game::Screen::Turret:
        return 2;
    default:
        return 0;
    }
}

void HUD::renderMinigamePause() {
    if (isPausePanelShown() && _pauseLayoutReason) {
        _pauseGUI->render();
    }
}

void HUD::layoutPausePanel(PauseReason reason) {
    _pauseLayoutReason = reason;
    _pauseLayoutPlace = pausePlace();
    const bool swoop = _pauseLayoutPlace == 1;
    const bool minigame = _pauseLayoutPlace != 0;
    const auto text = *pauseReasonText(reason);
    const bool tsl = _game.isTSL();
    auto &root = _pauseGUI->rootControl();
    auto &reasonLabel = *_pauseControls.LBL_PAUSEREASON;
    auto &pressLabel = *_pauseControls.LBL_PRESS;
    auto &unpause = *_pauseControls.BTN_UNPAUSE;

    const float scale = _pauseGUI->scale();
    // The margins are in the stock panel's units; a high-resolution layout's
    // own units are smaller.
    const float marginScale = scale * _pauseGUI->authoredUnitScale();
    auto scaled = [scale](const Control::Extent &authored) {
        return Control::Extent {
            static_cast<int>(std::lround(authored.left * scale)),
            static_cast<int>(std::lround(authored.top * scale)),
            static_cast<int>(std::lround(authored.width * scale)),
            static_cast<int>(std::lround(authored.height * scale))};
    };
    auto textHeight = [](const Label &label) {
        return label.textBlockHeight(std::max(1, static_cast<int>(label.textLines().size())));
    };
    for (Control *control : {static_cast<Control *>(&root), static_cast<Control *>(&reasonLabel),
                             static_cast<Control *>(&pressLabel), static_cast<Control *>(&unpause)}) {
        control->setPresentationScale(scale);
    }

    // Panel-relative layout.
    Control::Extent reasonExtent = scaled(reasonLabel.authoredExtent());
    reasonLabel.setExtent(reasonExtent);
    // TSL resolves the reason's tokens a second time.
    std::string reasonText = _game.getInterfaceText(tsl ? text.k2StrRef : text.k1StrRef);
    if (tsl) {
        reasonText = _game.substituteCustomTokens(std::move(reasonText));
    }
    reasonLabel.setTextMessage(reasonText);
    reasonExtent.height = textHeight(reasonLabel);
    Control::Extent last = reasonExtent;
    Control::Extent pressExtent = scaled(pressLabel.authoredExtent());
    pressLabel.setVisible(text.press);
    if (text.press) {
        pressLabel.setExtent(pressExtent);
        if (tsl) {
            const int press = !minigame ? kK2PausePressStrRef : (swoop ? kK2SwoopPausePressStrRef : kK2MinigamePausePressStrRef);
            pressLabel.setTextMessage(_game.getInterfaceText(press));
        }
        pressExtent.top = reasonExtent.top + reasonExtent.height + static_cast<int>(std::lround(kPausePromptGap * marginScale));
        pressExtent.height = textHeight(pressLabel);
        last = pressExtent;
    }
    Control::Extent panelExtent = scaled(root.authoredExtent());
    panelExtent.height = last.top + last.height + static_cast<int>(std::lround(kPausePanelBottomPadding * marginScale));
    Control::Extent unpauseExtent {reasonExtent.left, reasonExtent.top, reasonExtent.width, panelExtent.height};

    // Top-right, just under the menu bar; in a minigame, centred.
    const int screenWidth = _game.options().graphics.width;
    const auto &menuButton = _controls.BTN_EQU->extent();
    panelExtent.top = menuButton.top + menuButton.height - 1;
    if (minigame) {
        panelExtent.left = (screenWidth - panelExtent.width) / 2;
        panelExtent.top = (_game.options().graphics.height - panelExtent.height) / 2;
    } else if (tsl) {
        const float scalar = interfaceScalar(true, screenWidth);
        panelExtent.top += static_cast<int>(kK2PausePanelTop * scalar);
        panelExtent.left = static_cast<int>(static_cast<float>(screenWidth - panelExtent.width) - scalar * kK2PausePanelRight);
    } else {
        panelExtent.top += kK1PausePanelMargin;
        panelExtent.left = screenWidth - panelExtent.width - kK1PausePanelMargin;
    }

    auto place = [&panelExtent](Control::Extent extent) {
        extent.left += panelExtent.left;
        extent.top += panelExtent.top;
        return extent;
    };
    root.setExtent(panelExtent);
    reasonLabel.setExtent(place(reasonExtent));
    if (text.press) {
        pressLabel.setExtent(place(pressExtent));
    }
    unpause.setExtent(place(unpauseExtent));
}

std::optional<std::reference_wrapper<gui::Label>> HUD::statusFlashLabel(StatusSummaryCategory category) const {
    // A category flashes the indicator the HUD's layout has for it, if any.
    auto present = [](const std::shared_ptr<gui::Label> &label) -> std::optional<std::reference_wrapper<gui::Label>> {
        if (!label) {
            return std::nullopt;
        }
        return *label;
    };
    switch (category) {
    case StatusSummaryCategory::Journal:
        return present(_controls.LBL_JOURNAL);
    case StatusSummaryCategory::Credits:
        return present(_controls.LBL_CASH);
    case StatusSummaryCategory::PlotXP:
        return present(_controls.LBL_PLOTXP);
    case StatusSummaryCategory::StealthXP:
        return present(_controls.LBL_STEALTHXP);
    case StatusSummaryCategory::DarkSideShift:
        return present(_controls.LBL_DARKSHIFT);
    case StatusSummaryCategory::LightSideShift:
        return present(_controls.LBL_LIGHTSHIFT);
    case StatusSummaryCategory::ItemsReceived:
        return present(_controls.LBL_ITEMRCVD);
    case StatusSummaryCategory::ItemsLost:
        return present(_controls.LBL_ITEMLOST);
    default:
        return std::nullopt;
    }
}

void HUD::presentAlignmentShift(const StatusSummaryBatch &batch) {
    if (!_game.isTSL()) {
        return;
    }
    const int dark = batch.entry(StatusSummaryCategory::DarkSideShift).amount;
    const int light = batch.entry(StatusSummaryCategory::LightSideShift).amount;
    if (dark == light) {
        return;
    }
    _services.game.guiSounds.play(_services.game.guiSounds.getAlignmentShift(light > dark));
    auto leader = _game.viewedCreature();
    if (!leader || !leader->isPlayerCreated()) {
        return;
    }
    auto visual = std::make_shared<VisualEffect>(light > dark ? kLightSideVisual : kDarkSideVisual, false, _services);
    auto instance = visual->saveFacingInstance();
    instance.effect = visual;
    instance.creatorId = leader->id();
    _game.bindEffectCreator(instance);
    instance.setDuration(DurationType::Instant, 0.0f);
    leader->applyEffect(std::move(instance));
}

void HUD::playSummarySounds(const StatusSummaryBatch &batch) {
    auto &sounds = _services.game.guiSounds;
    if (batch.levelUpSound) {
        sounds.play(sounds.getOnLevelUpNotify());
    }
    if (batch.questNewSound) {
        sounds.play(sounds.getQuestNewNotify());
    }
    if (batch.questCompleteSound) {
        sounds.play(sounds.getQuestCompleteNotify());
    }
}

void HUD::flashStatus(StatusSummaryCategory category) {
    auto shared = [](StatusSummaryCategory flashed) -> std::optional<StatusSummaryCategory> {
        switch (flashed) {
        case StatusSummaryCategory::PlotXP:
            return StatusSummaryCategory::StealthXP;
        case StatusSummaryCategory::StealthXP:
            return StatusSummaryCategory::PlotXP;
        case StatusSummaryCategory::DarkSideShift:
            return StatusSummaryCategory::LightSideShift;
        case StatusSummaryCategory::LightSideShift:
            return StatusSummaryCategory::DarkSideShift;
        default:
            return std::nullopt;
        }
    };
    if (auto other = shared(category)) {
        _statusFlashes[static_cast<size_t>(*other)].reset();
        if (auto label = statusFlashLabel(*other)) {
            label->get().setVisible(false);
        }
    }
    // The net shift and the influence and Force rows have no indicator to flash.
    auto label = statusFlashLabel(category);
    if (!label) {
        return;
    }
    _statusFlashes[static_cast<size_t>(category)].activate();
    label->get().setVisible(true);
}

void HUD::resetStatusSummaryPresentation() {
    for (size_t i = 0; i < _statusFlashes.size(); ++i) {
        _statusFlashes[i].reset();
        if (auto label = statusFlashLabel(static_cast<StatusSummaryCategory>(i))) {
            label->get().setVisible(false);
        }
    }
    if (_statusSummary) {
        _statusSummary->reset();
    }
}

void HUD::onClick(const std::string &control) {
    // The pause, solo and stealth toggles click like checkboxes.
    if (control == "TB_PAUSE" || control == "TB_SOLO" || control == "TB_STEALTH") {
        _audioSource = _services.game.guiSounds.play(_services.game.guiSounds.getCheckboxCheck());
        return;
    }
    // An action slot sounds its own acceptance or rejection, with no click before it.
    if (!_actionBar.ownsActionControl(control)) {
        GameGUI::onClick(control);
    }
}

void HUD::activateTargetAction(int index) {
    _select.activateActionSlot(index);
}

void HUD::activatePersonalAction(int index) {
    // Retail key order: power, medical, other, mines; the bar's slots are
    // power, medical, other (defensive), mines.
    _actionBar.activateSlot(index);
}

bool HUD::handle(const input::Event &event) {
    if (_statusSummary && _statusSummary->isVisible()) {
        return _statusSummary->handle(event);
    }
    // The pause indicator is not modal: it takes only what lands on it. It is
    // laid out by the first update after play pauses.
    if (isPausePanelShown() && _pauseLayoutReason) {
        if (_pauseGUI->handle(event)) {
            return true;
        }
        if (event.type == input::EventType::MouseButtonDown &&
            _pauseControls.BTN_UNPAUSE->extent().contains(event.button.x, event.button.y)) {
            return true;
        }
    }
    if (handleCoopPortraitClick(event)) {
        return true;
    }
    // The HUD's controls come before the world, and the target menu's
    // controls, drawn over them, before both (holdsPointer).
    switch (event.type) {
    case input::EventType::MouseMotion: {
        if (holdsPointer(event.motion.x, event.motion.y)) {
            _select.clearHover();
            return _gui->handle(event);
        }
        // Off the HUD's controls, or on a target menu control over them, the
        // HUD leaves the control it hovered, then the target menu takes the
        // move.
        bool taken {false};
        if (_select.controlAt(event.motion.x, event.motion.y)) {
            _gui->clearSelection();
        } else {
            taken = _gui->handle(event);
        }
        return _select.handle(event) || taken;
    }
    case input::EventType::MouseButtonDown:
        if (holdsPointer(event.button.x, event.button.y)) {
            return _gui->handle(event);
        }
        // A press while the mouse turns the camera moves the leader; the
        // hidden pointer clicks no HUD control.
        if (event.button.button == input::MouseButton::Left && _game.isMouseLooking()) {
            return _select.handle(event);
        }
        // A press on a target menu control goes to the menu alone; one on
        // the target's name or health bar is left to the world, as a press
        // on the target.
        if (_select.controlAt(event.button.x, event.button.y)) {
            return _select.handle(event);
        }
        break;
    default:
        break;
    }
    if (_select.handle(event)) {
        return true;
    }
    return _gui->handle(event);
}

HUD::MemberStatus HUD::memberStatus(resource::ITwoDAs &twoDas, const Creature &member) {
    MemberStatus status;
    status.down = member.isDead() || member.currentHitPoints() <= 0;
    // Cannot act: stunned, paralysed, asleep, held, choked (a knockdown
    // passes and is not shown).
    bool held = member.isDebilitated() || member.hasEffect(EffectType::Choke);
    for (auto type : {EffectType::Paralyze, EffectType::CutSceneParalyze, EffectType::CutSceneStunned,
                      EffectType::Sleep, EffectType::DroidStun, EffectType::Horrified,
                      EffectType::CutSceneHorrified, EffectType::Crush, EffectType::WhirlWind}) {
        held = held || member.hasEffect(type);
    }
    status.debilitated = !status.down && held;
    status.icons = creatureEffectIcons(twoDas, member);
    for (const auto &icon : status.icons) {
        (icon.good ? status.helped : status.hindered) = true;
    }
    return status;
}

// The party portraits: portrait, level-up and status marks, vitality and force.
void HUD::updatePartyPortraits() {
    Party &party = _game.party();
    auto &summary = _game.statusSummary();
    const std::array<Label *, 3> charLabels {
        _controls.LBL_CHAR1.get(),
        _controls.LBL_CHAR2.get(),
        _controls.LBL_CHAR3.get()};
    const std::array<Label *, 3> backLabels {
        _controls.LBL_BACK1.get(),
        _controls.LBL_BACK2.get(),
        _controls.LBL_BACK3.get()};
    // K1 layouts only; null in a K2 layout, which a K1 session can present.
    const std::array<Label *, 3> lvlUpBgLabels {
        _controls.LBL_LVLUPBG1.get(),
        _controls.LBL_LVLUPBG2.get(),
        _controls.LBL_LVLUPBG3.get()};
    const std::array<Label *, 3> levelUpLabels {
        _controls.LBL_LEVELUP1.get(),
        _controls.LBL_LEVELUP2.get(),
        _controls.LBL_LEVELUP3.get()};
    const std::array<Label *, 3> debilitatedLabels {
        _controls.LBL_DEBILATATED1.get(),
        _controls.LBL_DEBILATATED2.get(),
        _controls.LBL_DEBILATATED3.get()};
    const std::array<Label *, 3> disableLabels {
        _controls.LBL_DISABLE1.get(),
        _controls.LBL_DISABLE2.get(),
        _controls.LBL_DISABLE3.get()};
    const std::array<ProgressBar *, 3> vitalityBars {
        _controls.PB_VIT1.get(),
        _controls.PB_VIT2.get(),
        _controls.PB_VIT3.get()};
    const std::array<ProgressBar *, 3> forceBars {
        _controls.PB_FORCE1.get(),
        _controls.PB_FORCE2.get(),
        _controls.PB_FORCE3.get()};
    // Any control the presented layout lacks is skipped.
    auto show = [](Control *control, bool visible) {
        if (control) {
            control->setVisible(visible);
        }
    };

    for (int i = 0; i < 3; ++i) {
        auto memberIndex = portraitMemberIndex(i);
        if (i == 1 || i == 2) {
            show(i == 1 ? _controls.BTN_CHAR2.get() : _controls.BTN_CHAR3.get(), memberIndex.has_value());
        }
        std::shared_ptr<Creature> member(memberIndex ? _game.viewedPartyMember(*memberIndex) : nullptr);
        if (member) {
            show(charLabels[i], true);
            if (charLabels[i]) {
                charLabels[i]->setBorderFill(member->portraitResRefForGoodEvil());
            }
            show(backLabels[i], true);
            // A fallen member shows no mark; otherwise a pending level-up
            // shows ahead of being held helpless.
            // k1_hud_parity (k1hud_parity_2.md gap 3): a member down (dead or
            // at 0 hit points) shows LBL_DISABLE, and every cannot-act effect
            // (memberStatus) shows LBL_DEBILATATED, on both layouts.
            const bool parity = _game.contentToggles().k1HudParity;
            const auto status = parity ? std::optional<MemberStatus>(memberStatus(_services.resource.twoDas, *member))
                                       : std::nullopt;
            const bool down = member->isDead() || member->isTemporarilyDead() || (status && status->down);
            const bool levelUp = !down && member->isLevelUpPending();
            const bool debilitated = !down && !levelUp && (status ? status->debilitated : member->isDebilitated());
            show(disableLabels[i], parity && down);
            // A member standing able to level up raises the level-up chime
            // once, until it levels up again.
            if (levelUp && member->isLevelUpChimeArmed()) {
                summary.submitLevelUpSound();
                member->setLevelUpChimeArmed(false);
            }
            show(levelUpLabels[i], levelUp);
            show(lvlUpBgLabels[i], levelUp);
            show(debilitatedLabels[i], debilitated);
            // A helpless leader says so on the combat line. Any member able
            // to act, the leader included, returns it to the idle line, so
            // it stays only while the whole party is helpless or fallen.
            if (*memberIndex == 0 && debilitated) {
                setCombatMessage(kLeaderDebilitatedCombatMessage);
            }
            if (!member->isDebilitated() && _combatMessageStrref == kLeaderDebilitatedCombatMessage) {
                setCombatMessage(party.idleCombatMessage());
            }
            int maxHitPoints = member->maxHitPoints();
            show(vitalityBars[i], true);
            if (vitalityBars[i]) {
                vitalityBars[i]->setMaxValue(100);
                vitalityBars[i]->setCurValue(maxHitPoints > 0
                    ? std::clamp(100 * member->currentHitPoints() / maxHitPoints, 0, 100)
                    : 0);
            }
            int forcePoints = member->maxForcePoints();
            show(forceBars[i], forcePoints > 0);
            if (forceBars[i]) {
                forceBars[i]->setMaxValue(100);
                forceBars[i]->setCurValue(forcePoints > 0
                    ? std::clamp(100 * member->currentForce() / forcePoints, 0, 100)
                    : 0);
            }
        } else {
            for (Control *control : {static_cast<Control *>(charLabels[i]), static_cast<Control *>(backLabels[i]),
                                     static_cast<Control *>(levelUpLabels[i]), static_cast<Control *>(lvlUpBgLabels[i]),
                                     static_cast<Control *>(debilitatedLabels[i]), static_cast<Control *>(disableLabels[i]),
                                     static_cast<Control *>(vitalityBars[i]),
                                     static_cast<Control *>(forceBars[i])}) {
                show(control, false);
            }
        }
    }
}

bool HUD::holdsPointer(int x, int y) const {
    if (_game.isMouseLooking()) {
        return false;
    }
    if (pairedCardAt(x, y)) {
        return true;
    }
    if (isPausePanelShown() && _pauseLayoutReason && _pauseGUI && _pauseGUI->hasSelectableControlAt(x, y)) {
        return true;
    }
    // The target menu's controls are drawn over the HUD's and take the
    // pointer before them; the gaps between its columns do not.
    if (_select.controlAt(x, y)) {
        return false;
    }
    return _gui && _gui->hasSelectableControlAt(x, y);
}

TargetMenuPart HUD::targetMenuPartAt(int x, int y) const {
    if (_game.isMouseLooking() || holdsPointer(x, y)) {
        return TargetMenuPart::None;
    }
    return _select.partAt(x, y);
}

void HUD::update(float dt) {
    _gui->update(dt);
    // The pause toggle shows any pause, not only the player's; solo mode
    // shows with companions, stealth when the leader can use it.
    updateModeToggles();
    updatePausePanel(dt);

    // Module/script work is updated before the HUD. Snapshotting here gives
    // all status events in that batch one deterministic coalescing boundary,
    // without a user-visible timer or synchronous popup from the mutation.
    // A pending level-up chime plays when its batch is presented, or at once
    // when the batch has nothing to show.
    auto &summary = _game.statusSummary();
    summary.advance(dt);
    if (_statusSummary && !_game.feedbackOptions().statusSummary) {
        // With the summary option off, the pending rows only flash their
        // indicators, the pending sounds play, and the batch is dropped.
        const auto &pending = summary.pending();
        for (auto category : pending.activeCategories()) {
            if (pending.flashes(category, _game.isTSL())) {
                flashStatus(category);
            }
        }
        playSummarySounds(pending);
        presentAlignmentShift(pending);
        const bool reported = !pending.empty();
        summary.discardPending();
        if (reported) {
            _game.finishStatusSummaryCycle();
        }
    } else if (_statusSummary && _statusSummary->presentPending()) {
        // The summary takes all input, releases included; steering stops.
        _game.stopMovement();
        playSummarySounds(*summary.displayed());
        presentAlignmentShift(*summary.displayed());
    } else if (const auto sounds = summary.takeSoundBatch()) {
        playSummarySounds(*sounds);
    }

    Party &party = _game.party();
    updatePartyPortraits();

    // With no one under control there is no combat mode to show. A co-op
    // client's creature fights on the host: its combat state is the
    // replicated one, so the combat box (Cancel Combat, clear) shows for it.
    auto leader = _game.viewedCreature();
    bool inCombat = leader && leader->partyCombatMode();
    if (auto *coop = _game.coop(); coop && coop->isClient() && leader) {
        inCombat = inCombat || coop->clientInCombat(leader->id());
    }
    if (inCombat) {
        toggleCombat(true);
        refreshActionQueueItems();
    } else {
        toggleCombat(false);
    }
    if (_k1Controls) {
        // k1_hud_parity off: the K1 weapon-set and auto-combat controls stay
        // hidden (upstream's K1 HUD has none).
        _k1Controls->update(_game.contentToggles().k1HudParity ? leader.get() : nullptr,
                            leader && leader->isInCombat());
    }

    updateCombatMessage(dt);
    for (size_t i = 0; i < _statusFlashes.size(); ++i) {
        const auto category = static_cast<StatusSummaryCategory>(i);
        auto label = statusFlashLabel(category);
        if (!label) {
            continue;
        }
        // An indicator other than the journal's sounds the new quest notice
        // as its flash gets under way; it plays with the next summary.
        if (_statusFlashes[i].update(dt) && category != StatusSummaryCategory::Journal) {
            summary.submitQuestSound(false);
        }
        label->get().setVisible(_statusFlashes[i].visible());
    }

    _select.update(dt);
    _actionBar.update(dt);
    updateTransitionPresentation();
    _barkBubble->update(dt);
    if (_statusSummary && _statusSummary->isVisible()) {
        _statusSummary->update(dt);
    }

    // The minimap and its button show only while there is a map to show and
    // the party's map isn't disabled.
    const bool minimap = _game.map().isLoaded() && !_game.map().isDisabled();
    _controls.LBL_MAPBORDER->setVisible(minimap);
    _controls.BTN_MINIMAP->setVisible(minimap);

    if (_capturePresentation) {
        setVisible(_controls.LBL_CHAR1, true);
        setVisible(_controls.LBL_BACK1, true);
        for (auto [bar, value] : std::initializer_list<std::pair<ProgressBar *, int>> {
                 {_controls.PB_VIT1.get(), 65}, {_controls.PB_FORCE1.get(), 45}}) {
            if (bar) {
                bar->setVisible(true);
                bar->setMaxValue(100);
                bar->setCurValue(value);
            }
        }
        if (_captureCombatPresentation) {
            toggleCombat(true);
            for (auto &queue : {_controls.LBL_QUEUE0, _controls.LBL_QUEUE1,
                                _controls.LBL_QUEUE2, _controls.LBL_QUEUE3}) {
                if (queue) {
                    queue->setBorderFill(g_attackIcon);
                }
            }
        }
    }
}

void HUD::showCapturePresentation(bool combat) {
    _capturePresentation = true;
    _captureCombatPresentation = combat;
    _gui->rootControl().setVisible(true);
}

void HUD::showTransitionCapturePresentation(const std::string &destination) {
    if (!_areaTransition) {
        throw std::runtime_error("Area-transition GUI is unavailable");
    }
    _captureTransitionPresentation = true;
    _areaTransition->show(destination, _game.party().isReadyToTravel());
}

void HUD::clearCapturePresentation() {
    _capturePresentation = false;
    _captureCombatPresentation = false;
    _captureTransitionPresentation = false;
    if (_barkBubble) {
        _barkBubble->setBarkText("", 0.0f);
    }
    if (_areaTransition) {
        _areaTransition->hide();
    }
}

void HUD::updateTransitionPresentation() {
    if (!_areaTransition) {
        return;
    }
    if (_captureTransitionPresentation) {
        return;
    }
    auto candidate = currentTransitionCandidate();
    if (candidate) {
        _areaTransition->show(candidate->destination, _game.party().isReadyToTravel());
    } else {
        _areaTransition->hide();
    }
}

std::optional<TransitionPortal> HUD::currentTransitionCandidate() const {
    auto module = _game.module();
    if (!module || !module->area()) {
        return std::nullopt;
    }
    auto leader = _game.viewedCreature();
    if (!leader) {
        return std::nullopt;
    }
    auto camera = _game.getActiveCamera();
    if (!camera) {
        return std::nullopt;
    }
    auto cameraSceneNode = camera->cameraSceneNode();
    if (!cameraSceneNode || !cameraSceneNode->camera()) {
        return std::nullopt;
    }
    auto &graphicsCamera = *cameraSceneNode->camera();

    TransitionView view;
    view.leaderPosition = leader->position();
    view.cameraViewProjection = graphicsCamera.projection() * graphicsCamera.view();

    return pickTransitionPortal(module->area()->transitionPresentationPortals(), view);
}

void HUD::render() {
    _gui->render();
    renderMinimap();
    renderGuestList();

    _barkBubble->render();
    if (_areaTransition && _areaTransition->isVisible()) {
        _areaTransition->render();
    }
    // The target menu is drawn over the action bar, as it takes the pointer
    // before it, and the floating text and the portraits' effects over the
    // menu.
    _actionBar.render();
    _select.render(_actionBar.isLeaderDown());
    // An easter-egg prop's neon sign, under the lines a click floats over it.
    renderStagePropSigns();
    _game.floatingText().render();
    renderEffectStacks();
    renderCoopNameTags();
    renderCoopChat();
    // The pause indicator is drawn over the rest, the target menu included,
    // as it takes the pointer before them.
    if (isPausePanelShown() && _pauseLayoutReason) {
        _pauseGUI->render();
    }
}

void HUD::renderModal() {
    if (_statusSummary && _statusSummary->isVisible()) {
        _statusSummary->render();
    }
}

void HUD::renderGuestList() {
    // Co-op Free Mode (design, "HUD"): the guests as a compact list of
    // names, level and hit points, under the minimap. Text only, so it is
    // the same on the K1 and K2 layouts and carries no layout's art.
    auto *coop = _game.coop();
    if (!coop || !coop->freeMode()) {
        return;
    }
    auto guests = coop->guestList();
    if (guests.empty()) {
        return;
    }
    const auto &options = _game.options().graphics;
    std::string fontResRef(options.width > 1279 ? "fnt_d16x16b" : "fnt_d16x16a");
    if (!_guestListFont) {
        _guestListFont = _services.resource.fonts.get(fontResRef);
    }
    if (!_guestListFont) {
        return;
    }
    float scale = std::min(options.width / 800.0f, options.height / 600.0f) * options.guiScale * options.guiTextScale * 1.1f;
    float right = static_cast<float>(options.width) - 12.0f * scale;
    float top = 12.0f * scale;
    if (_controls.LBL_MAPVIEW) {
        const auto &extent = _controls.LBL_MAPVIEW->extent();
        right = static_cast<float>(_gui->controlOffset().x + extent.left + extent.width);
        top = static_cast<float>(_gui->controlOffset().y + extent.top + extent.height) + 8.0f * scale;
    }
    float lineHeight = _guestListFont->height() * scale * 1.15f;
    _services.graphics.uniforms.setGlobals([&options](auto &globals) {
        globals.reset();
        globals.projection = glm::ortho(0.0f, static_cast<float>(options.width), static_cast<float>(options.height), 0.0f, 0.0f, 100.0f);
        globals.projectionInv = glm::inverse(globals.projection);
    });
    _services.graphics.context.withBlendMode(graphics::BlendMode::Normal, [&]() {
        float y = top;
        for (const auto &guest : guests) {
            float share = guest.maxHp > 0 ? std::clamp(static_cast<float>(guest.hp) / guest.maxHp, 0.0f, 1.0f) : 0.0f;
            // Green when well, yellow when hurt, red when near death; grey while away.
            glm::vec3 color = !guest.present ? glm::vec3(0.6f) :
                              share > 0.5f  ? glm::vec3(0.55f, 0.95f, 0.55f) :
                              share > 0.25f ? glm::vec3(0.95f, 0.85f, 0.4f) :
                                              glm::vec3(0.95f, 0.4f, 0.35f);
            std::string line = guest.name + "  Lv " + std::to_string(guest.level) + "  " + std::to_string(std::max(0, static_cast<int>(guest.hp))) +
                               "/" + std::to_string(guest.maxHp);
            _guestListFont->render(line, glm::vec3(right, y, 0.0f), color, graphics::TextGravity::LeftCenter, scale);
            y += lineHeight;
        }
    });
}

void HUD::addK1StealthToggle() {
    if (isTSL() || _controls.TB_STEALTH || !_controls.TB_PAUSE || !_controls.TB_SOLO) {
        return;
    }
    // K1's mipc2* layouts author TB_STEALTH right of TB_SOLO (i_mistealth,
    // 37,500 in 800x600); its mipc* layouts have none. Those get one in the
    // same place and art, in authored coordinates.
    auto control = std::shared_ptr<Control>(_gui->newControl(ControlType::ToggleButton, "TB_STEALTH"));
    auto toggle = std::static_pointer_cast<ToggleButton>(control);
    if (auto border = _controls.TB_SOLO->borderOrNull()) {
        toggle->setBorder(*border);
    }
    if (auto hilight = _controls.TB_SOLO->hilightOrNull()) {
        toggle->setHilight(*hilight);
    }
    auto texture = [this](const char *name) {
        return _services.resource.textures.get(name, graphics::TextureUsage::GUI);
    };
    toggle->setCheckedFills(texture("i_mistealth"), texture("i_mistealth1"), texture("i_mistealth3"), texture("i_mistealth2"));
    static constexpr int kK1StealthOffset = 31; // TB_STEALTH.left - TB_SOLO.left in K1's mipc28x6
    auto extent = _controls.TB_SOLO->authoredExtent();
    extent.left += static_cast<int>(std::lround(kK1StealthOffset * _gui->authoredUnitScale()));
    toggle->setAuthoredExtent(extent);
    toggle->setExtent(extent);
    _gui->addControlToFront(toggle, IGUI::ControlCoordinates::Authored);
    _controls.TB_STEALTH = std::move(toggle);
    _k1StealthAdded = true;
}

bool HUD::stealthToggleAvailable() const {
    auto leader = _game.viewedCreature();
    if (!leader) {
        return false;
    }
    // A co-op client asks the host, which knows its equipment.
    auto *coop = _game.coop();
    if (coop && coop->isClient()) {
        return true;
    }
    return leader->isStealthed() || leader->isStealthCapable();
}

bool HUD::soloToggleAvailable() const {
    // Co-op: the party's follow mode is the host's (as the V key).
    auto *coop = _game.coop();
    return !(coop && coop->isClient());
}

static void syncToggle(const std::shared_ptr<ToggleButton> &toggle, bool visible, bool on) {
    if (!toggle) {
        return;
    }
    toggle->setVisible(visible);
    if (toggle->isOn() != on) {
        toggle->toggle();
    }
}

void HUD::updateModeToggles() {
    const bool present = _game.viewedCreature() != nullptr;
    syncToggle(_controls.TB_PAUSE, present, _game.isPaused());
    syncToggle(_controls.TB_SOLO, present && soloToggleAvailable() && _game.party().companionCount() > 0,
               _game.party().isSoloMode());
    auto leader = _game.viewedCreature();
    // The K1 stealth toggle we add to layouts without one follows k1_hud_parity.
    const bool stealthShown = !_k1StealthAdded || _game.contentToggles().k1HudParity;
    syncToggle(_controls.TB_STEALTH, present && stealthShown && stealthToggleAvailable(), leader && leader->isStealthed());
    if (!isTSL()) {
        // K1's left moulding frames the toggle column and its backing.
        setVisible(_controls.LBL_MOULDING1, present);
        setVisible(_controls.LBL_MOULDING2, present);
    }
}

void HUD::renderMinimap() {
    if (!_controls.LBL_MAPVIEW || !_game.module()) {
        return;
    }
    const Control::Extent &extent = _controls.LBL_MAPVIEW->extent();

    glm::vec4 bounds;
    bounds[0] = static_cast<float>(_gui->controlOffset().x + extent.left);
    bounds[1] = static_cast<float>(_gui->controlOffset().y + extent.top);
    bounds[2] = static_cast<float>(extent.width);
    bounds[3] = static_cast<float>(extent.height);

    // The frame is a control and scales with the layout; the map drawn inside
    // it is not, so it has to be told.
    _game.map().render(Map::Mode::Minimap, bounds, _gui->scale(), _gui->pulsingAlpha());
}

// Combat-mode lines

/** The seconds a timed combat-mode line is shown. */
static constexpr float kCombatMessageDuration = 2.5f;
static const glm::vec3 kCombatMessageColor {0.7f, 0.7f, 0.6f};

/** The leader moves where the player sent it. */
static constexpr int kMovingCombatMessage = 42476;
/** Another line KotOR draws in the moving line's green. */
static constexpr int kGreenCombatMessage = 42478;
/** The leader cannot get around a creature in its way. */
static constexpr int kCannotGetAroundCombatMessage = 47859;
/** TSL draws every combat-mode line in one colour; KotOR colours it by line. */
static glm::vec3 combatMessageColor(bool tsl, int strref, int idle) {
    if (tsl) {
        return kCombatMessageColor;
    }
    if (strref == idle) {
        return {0.74f, 0.11f, 0.0f}; // red
    }
    switch (strref) {
    case kLeaderDebilitatedCombatMessage:
        return {0.98f, 0.45f, 0.0f}; // orange
    case kMovingCombatMessage:
    case kGreenCombatMessage:
        return {0.28f, 0.92f, 0.11f}; // green
    case kCannotGetAroundCombatMessage:
        return {0.95f, 0.0f, 0.85f}; // purple
    default:
        return {0.0f, 0.66f, 0.98f}; // blue
    }
}

void HUD::setCombatMessage(int strref) {
    if (_combatMessageRemaining > 0.0f) {
        return;
    }
    const int idle = _game.party().idleCombatMessage();
    // Lines about the leader's movement give way to an autopause.
    const bool movement = strref == kMovingCombatMessage ||
                          strref == Party::kMovingToAttackCombatMessage ||
                          strref == kCannotGetAroundCombatMessage;
    if (movement && _game.isAutoPaused()) {
        return;
    }
    const bool persistent = strref == idle ||
                            strref == kLeaderDebilitatedCombatMessage ||
                            strref == kMovingCombatMessage ||
                            strref == Party::kMovingToAttackCombatMessage;
    auto &label = *_controls.LBL_CMBTMODEMSG;
    label.setTextColor(combatMessageColor(_game.isTSL(), strref, idle));
    label.setTextMessage(_game.getInterfaceText(strref));
    label.setTextOpacity(1.0f);
    _combatMessageStrref = strref;
    _combatMessageDuration = persistent ? 0.0f : kCombatMessageDuration;
    _combatMessageRemaining = _combatMessageDuration;
}

// A timed line holds for half its time, fades over the rest, then yields to
// the controlled character's idle line.
void HUD::updateCombatMessage(float dt) {
    if (_combatMessageRemaining <= 0.0f) {
        return;
    }
    _combatMessageRemaining -= dt;
    if (_combatMessageRemaining > 0.0f) {
        _controls.LBL_CMBTMODEMSG->setTextOpacity(
            std::min(1.0f, 2.0f * _combatMessageRemaining / _combatMessageDuration));
        return;
    }
    _combatMessageRemaining = 0.0f;
    setCombatMessage(_game.party().idleCombatMessage());
}

// END Combat-mode lines

void HUD::toggleCombat(bool enabled) {
    // The auto-combat toggle is usable out of combat too (owner, playtest 3).
    refreshAutoCombatButton(_game.viewedCreature() != nullptr);
    for (auto control : std::initializer_list<std::shared_ptr<Control>> {
             _controls.BTN_CLEARALL, _controls.BTN_CLEARONE, _controls.BTN_CLEARONE2,
             _controls.LBL_CMBTMODEMSG, _controls.LBL_CMBTMSGBG,
             _controls.LBL_QUEUE0, _controls.LBL_QUEUE1, _controls.LBL_QUEUE2, _controls.LBL_QUEUE3,
             _controls.LBL_COMBATBG3}) {
        setVisible(control, enabled);
    }
    if (!isTSL()) {
        // K1's backings all follow combat. The first two TSL backings are
        // persistent HUD art (and are absent from a K2 layout); the third is
        // the combat-sequence extension.
        setVisible(_controls.LBL_COMBATBG1, enabled);
        setVisible(_controls.LBL_COMBATBG2, enabled);
    }
}

void HUD::refreshActionQueueItems() const {
    const auto leader = _game.viewedCreature();
    if (!leader) {
        return;
    }
    // Any label the presented layout lacks is skipped.
    const std::array<Label *, kActionQueueSize> queueLabels {
        _controls.LBL_QUEUE0.get(),
        _controls.LBL_QUEUE1.get(),
        _controls.LBL_QUEUE2.get(),
        _controls.LBL_QUEUE3.get()};
    // A co-op client's character fights on the host: there is no round
    // under way here, only the replicated queue.
    auto *coop = _game.coop();
    const bool replicated = coop && coop->isClient();
    // The entry the leader's dispatcher last handed on, if any, and whether
    // the leader's round action is under way.
    const auto current = replicated ? std::nullopt : _game.combat().currentRoundAction(*leader);
    const bool running = !replicated && _game.combat().isRoundActionUnderWay(*leader);
    // An icon takes the next slot and no icon takes none. The first slot is
    // dimmed while no round action is under way.
    size_t shown = 0;
    // Co-op client: an order of its own the host has not listed yet is drawn dimmed.
    bool ownPending = false;
    auto show = [&](const std::shared_ptr<graphics::Texture> &icon) {
        if (!icon || shown == queueLabels.size()) {
            return;
        }
        if (Label *label = queueLabels[shown]) {
            label->setBorderFill(icon);
            label->setBorderAlpha(ownPending ? kPendingActionQueueOpacity
                                          : shown == 0 && !running && !replicated ? kIdleActionQueueOpacity : 1.0f);
            label->setVisible(true);
        }
        ++shown;
    };
    auto namedIcon = [this](const std::string &resRef) {
        return _services.resource.textures.get(resRef, graphics::TextureUsage::GUI);
    };
    // K1 has no switch icon: with k1_hud_parity the K1 layout shows its swap
    // button's K1 art for a queued swap (k1hud_parity.md).
    const std::string switchIcon = !isTSL() && _game.contentToggles().k1HudParity
                                       ? std::string(K1HUDControls::kQueuedSwapIcon)
                                       : kSwitchWeaponsIcon;

    if (replicated) {
        // The host's queue for this character (protocol 15), drawn with the
        // same icons the host's own queue uses. K1 has no switch icon; the K1
        // HUD uses its swap button's K1 art.
        // This player's own orders follow it from the frame they were given
        // (pending), until the host's queue lists them or the host refuses.
        for (const CoopShownQueueEntry &slot : coop->clientShownQueue(leader->id())) {
            if (shown == queueLabels.size()) {
                break;
            }
            const net::QueueEntry &entry = slot.entry;
            ownPending = slot.pending;
            switch (entry.kind) {
            case net::kQueueAttack:
                show(namedIcon(g_attackIcon));
                break;
            case net::kQueueSwap:
                show(namedIcon(switchIcon));
                break;
            case net::kQueueFeat: {
                std::shared_ptr<Feat> feat(_services.game.feats.get(static_cast<FeatType>(entry.param)));
                // A feat attack without art is an attack.
                show(feat && feat->icon ? feat->icon : namedIcon(g_attackIcon));
                break;
            }
            case net::kQueueSpell: {
                std::shared_ptr<Spell> spell(_services.game.spells.get(static_cast<SpellType>(entry.param)));
                // A power shows its icon; an item use (a grenade) its item's.
                show(spell && spell->icon ? spell->icon
                                          : itemUseIcon(_game.party(), leader, static_cast<SpellType>(entry.param)));
                break;
            }
            default:
                break;
            }
        }
        for (size_t i = shown; i < queueLabels.size(); ++i) {
            if (queueLabels[i]) {
                queueLabels[i]->setVisible(false);
            }
        }
        return;
    }

    // A cast shows its spell's icon or its item's, a feat its own.
    auto commandIcon = [this](Action &action) -> std::shared_ptr<graphics::Texture> {
        if (auto *cast = dyn_cast<CastSpellAction>(&action)) {
            return castIcon(*cast->spell(), cast->item());
        }
        if (auto *feat = dyn_cast<UseFeatAction>(&action)) {
            std::shared_ptr<Feat> row(_services.game.feats.get(feat->feat()));
            return row ? row->icon : nullptr;
        }
        return nullptr;
    };
    // The icon of a round entry. A stance or a weapon swap shows only on the
    // round dispatcher; a pause or a move shows nothing.
    auto roundActionIcon = [&](const Combat::PendingEntry &entry, bool dispatcher) -> std::shared_ptr<graphics::Texture> {
        switch (entry.type) {
        case SavedScheduledAction::kAttackType:
            return namedIcon(g_attackIcon);
        case SavedScheduledAction::kEquipType:
            return namedIcon(kEquipIcon);
        case SavedScheduledAction::kUnequipType:
            return namedIcon(kUnequipIcon);
        case SavedScheduledAction::kCastSpellType:
        case SavedScheduledAction::kItemCastSpellType:
        case SavedScheduledAction::kFeatAttackType:
            return entry.command ? commandIcon(entry.command->get().combatAction()) : nullptr;
        case SavedScheduledAction::kCombatStanceType:
            return dispatcher ? namedIcon(kDefensiveStanceIcon) : nullptr;
        case SavedScheduledAction::kSwitchWeaponsType:
            return dispatcher ? namedIcon(switchIcon) : nullptr;
        default:
            return nullptr;
        }
    };

    // Only attacks, casts, item uses and the round dispatcher show. The first
    // attack, cast or item use, or the dispatcher while a round action is
    // under way, shows the entry last handed on: an attack as that entry, a cast
    // or item use as itself. Without one an attack shows nothing. The
    // dispatcher then shows each entry still pending, or with none pending
    // and nothing shown yet, the attack its round serves.
    SmallVector<Combat::PendingEntry, kActionQueueSize> pending;
    _game.combat().pendingScheduled(*leader, pending);
    bool currentShown = false;
    for (const auto &node : leader->actions().nodes) {
        if (shown == queueLabels.size()) {
            break;
        }
        if (!node->action || node->action->isCompleted() || node->action->isCancelled()) {
            continue;
        }
        const SavedActionType type = node->type();
        const bool dispatcher = type == SavedActionType::CombatDispatch;
        const bool cast = type == SavedActionType::CastSpell || type == SavedActionType::ItemCastSpell;
        if (((dispatcher && running && current) || cast || type == SavedActionType::AttackObject) && !currentShown) {
            currentShown = true;
            if (cast) {
                show(commandIcon(node->action->combatAction()));
            } else if (current) {
                show(roundActionIcon(*current, dispatcher));
            }
        }
        if (!dispatcher) {
            continue;
        }
        if (pending.empty()) {
            if (!currentShown) {
                show(namedIcon(g_attackIcon));
            }
            continue;
        }
        for (const auto &entry : pending) {
            if (shown == queueLabels.size()) {
                break;
            }
            show(roundActionIcon(entry, true));
        }
    }
    for (size_t i = shown; i < queueLabels.size(); ++i) {
        if (queueLabels[i]) {
            queueLabels[i]->setVisible(false);
        }
    }
}

void HUD::renderEffectStacks() {
    Party &party = _game.party();
    const std::array<Label *, 3> portraits {
        _controls.LBL_BACK1.get(),
        _controls.LBL_BACK2.get(),
        _controls.LBL_BACK3.get()};
    const std::array<Label *, 3> beneficialIcons {
        _controls.LBL_CMBTEFCTINC1.get(),
        _controls.LBL_CMBTEFCTINC2.get(),
        _controls.LBL_CMBTEFCTINC3.get()};
    const std::array<Label *, 3> harmfulIcons {
        _controls.LBL_CMBTEFCTRED1.get(),
        _controls.LBL_CMBTEFCTRED2.get(),
        _controls.LBL_CMBTEFCTRED3.get()};

    auto &options = _game.options().graphics;
    glm::ivec2 screenSize {options.width, options.height};
    const glm::ivec2 &controlOffset = _gui->controlOffset();
    const float scalar = interfaceScalar(isTSL(), screenSize.x);
    auto &context = _services.graphics.context;

    _gui->withRenderPass([&](scene::IRenderPass &pass) {
        for (int portraitIndex = 0; portraitIndex < 3; ++portraitIndex) {
            auto memberIndex = portraitMemberIndex(portraitIndex);
            if (!memberIndex) {
                continue;
            }
            auto member = party.getMember(*memberIndex);
            // Any label the presented layout lacks is skipped. A member
            // fallen, able to level up or held helpless shows no stacks.
            if (!member || !portraits[portraitIndex] || !beneficialIcons[portraitIndex] || !harmfulIcons[portraitIndex] ||
                portraitState(*member) != PortraitState::Normal) {
                continue;
            }
            const bool leader = *memberIndex == 0;
            const auto &portrait = portraits[portraitIndex]->extent();
            auto counts = member->effectStackCounts();
            renderEffectStack(*beneficialIcons[portraitIndex], portrait, counts.positive, leader, true,
                              scalar, screenSize, controlOffset, pass, context);
            renderEffectStack(*harmfulIcons[portraitIndex], portrait, counts.negative, leader, false,
                              scalar, screenSize, controlOffset, pass, context);
        }
    });
}

} // namespace game

} // namespace reone
