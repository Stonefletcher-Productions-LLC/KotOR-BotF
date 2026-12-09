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

#include "reone/game/gui/optionspanels.h"

#include "reone/gui/control/button.h"
#include "reone/gui/control/listbox.h"
#include "reone/gui/control/slider.h"
#include "reone/gui/control/togglebutton.h"
#include "reone/system/logutil.h"

#include "reone/game/contenttoggles.h"
#include "reone/game/coopsession.h"
#include "reone/game/game.h"
#include "reone/game/keymap.h"
#include "reone/game/menupresentation.h"
#include "reone/game/options.h"
#include "reone/graphics/preset.h"
#include "reone/graphics/window.h"
#include "reone/resource/2da.h"
#include "reone/resource/provider/2das.h"
#include "reone/resource/strings.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <memory>

using namespace reone::gui;

namespace reone {

namespace game {

namespace {

// Buttons that leave a panel, as its Close / OK / Cancel do.
const char *const kBackTags[] {"BTN_BACK", "BTN_Accept", "BTN_OK", "BTN_Cancel", "BTN_CANCEL", "BTN_EXIT"};
const char *const kSmartCompanionsTag = "CB_SMARTCOMPANIONS";
const char *const kEasterEggsTag = "CB_EASTEREGGS";
const char *const kControllerButtonTag = "BTN_CONTROLLER";
const char *const kDefaultTags[] {"BTN_DEFAULT", "BTN_Default"};

// Volume sliders and the settings they drive (0..100).
struct SliderSetting {
    const char *tag;
    const char *key;
};
const SliderSetting kSliders[] {
    {"SLI_MUSIC", "audio.music"},
    {"SLI_VO", "audio.voice"},
    {"SLI_FX", "audio.sound"},
    {"SLI_MOVIE", "audio.movie"},
};

// The panel name without the K2 "_p" / "_x" suffix: settings are shared.
std::string panelStem(const std::string &base) {
    if (base.size() > 2 && base[base.size() - 2] == '_') {
        return base.substr(0, base.size() - 2);
    }
    return base;
}

} // namespace

// MERGE-NOTE: upstream keeps the autopause, feedback, mouse, gameplay,
// display and sound options in the configuration (Game::save*Options); these
// panels read and write those options, not our user settings, for the
// controls upstream's options menu had.
std::optional<bool> upstreamToggle(const Game &game, const std::string &stem, const std::string &tag) {
    if (stem == "optautopause") {
        const auto &options = game.autoPauseOptions();
        if (tag == "CB_ENDROUND") return options.endOfCombatRound;
        if (tag == "CB_ENEMYSIGHTED") return options.enemySighted;
        if (tag == "CB_MINESIGHTED") return options.mineSighted;
        if (tag == "CB_PARTYKILLED") return options.partyKilled;
        if (tag == "CB_ACTIONMENU") return options.actionMenu;
        if (tag == "CB_TRIGGERS") return options.newTargetSelected;
    }
    if (stem == "optgameplay" && tag == "CB_INVERTCAM") {
        return game.mouseLook(); // upstream: the box is mouse look
    }
    if (stem == "optgameplay" && tag == "CB_LEVELUP") {
        return game.autoLevelUpNPCs(); // upstream: Auto Level Up NPCs
    }
    if (stem == "optgameplay") {
        if (tag == "CB_AUTOSAVE") return game.autoSave();
        if (tag == "CB_REVERSE") return game.reverseMinigameYAxis();
        if (tag == "CB_REVERSE_INGAME") return game.reverseInGameYAxis();
        if (tag == "CB_DISABLEMOVE") return game.combatMovement();
    }
    if (stem == "optmouse" && tag == "CB_REVBUTTONS") {
        return game.options().game.mouse.reverseButtons;
    }
    if (stem == "optgraphics" && tag == "CB_FORCESPEED") {
        return game.forceSpeed();
    }
    if (stem == "optsoundadv" && tag == "CB_FORCESOFTWARE") {
        return game.options().audio.forceSoftware;
    }
    return std::nullopt;
}

std::optional<bool> upstreamToggleDefault(const std::string &stem, const std::string &tag) {
    const GameplayOptions gameplay;
    if (stem == "optgameplay") {
        if (tag == "CB_INVERTCAM") return MouseOptions().mouseLook;
        if (tag == "CB_LEVELUP") return gameplay.autoLevelUpNPCs;
        if (tag == "CB_AUTOSAVE") return gameplay.autoSave;
        if (tag == "CB_REVERSE") return gameplay.reverseMinigameYAxis;
        if (tag == "CB_REVERSE_INGAME") return gameplay.reverseInGameYAxis;
        if (tag == "CB_DISABLEMOVE") return gameplay.combatMovement;
    }
    if (stem == "optmouse" && tag == "CB_REVBUTTONS") {
        return MouseOptions().reverseButtons;
    }
    if (stem == "optgraphics" && tag == "CB_FORCESPEED") {
        return GameOptions().forceSpeed;
    }
    if (stem == "optsoundadv" && tag == "CB_FORCESOFTWARE") {
        return audio::AudioOptions().forceSoftware;
    }
    return std::nullopt;
}

bool writeUpstreamToggle(Game &game, const std::string &stem, const std::string &tag, bool on) {
    if (stem == "optautopause") {
        auto options = game.autoPauseOptions();
        if (tag == "CB_ENDROUND") {
            options.endOfCombatRound = on;
        } else if (tag == "CB_ENEMYSIGHTED") {
            options.enemySighted = on;
        } else if (tag == "CB_MINESIGHTED") {
            options.mineSighted = on;
        } else if (tag == "CB_PARTYKILLED") {
            options.partyKilled = on;
        } else if (tag == "CB_ACTIONMENU") {
            options.actionMenu = on;
        } else if (tag == "CB_TRIGGERS") {
            options.newTargetSelected = on;
        } else {
            return false;
        }
        game.setAutoPauseOptions(options);
        game.saveAutoPauseOptions();
        return true;
    }
    if (stem == "optgameplay" && tag == "CB_INVERTCAM") {
        game.setMouseLook(on);
        game.saveMouseOptions();
        return true;
    }
    if (stem == "optgameplay" && tag == "CB_LEVELUP") {
        game.setAutoLevelUpNPCs(on);
        game.saveGameplayOptions();
        return true;
    }
    if (stem == "optgameplay" && (tag == "CB_AUTOSAVE" || tag == "CB_REVERSE" || tag == "CB_REVERSE_INGAME" || tag == "CB_DISABLEMOVE")) {
        if (tag == "CB_AUTOSAVE") {
            game.setAutoSave(on);
        } else if (tag == "CB_REVERSE") {
            game.setReverseMinigameYAxis(on);
        } else if (tag == "CB_REVERSE_INGAME") {
            game.setReverseInGameYAxis(on);
        } else {
            game.setCombatMovement(on);
        }
        game.saveGameplayOptions();
        return true;
    }
    if (stem == "optmouse" && tag == "CB_REVBUTTONS") {
        game.setReverseMouseButtons(on);
        game.saveMouseOptions();
        return true;
    }
    if (stem == "optgraphics" && tag == "CB_FORCESPEED") {
        game.setForceSpeed(on);
        // Only the display keys: saveGraphicsOptions would write the running
        // graphics, which our settings and the command line set, as well.
        saveDisplayOptions(game.options().game.configurationPath, game.brightness(),
                           game.isTSL() ? std::optional<bool>(game.forceSpeed()) : std::nullopt);
        return true;
    }
    if (stem == "optsoundadv" && tag == "CB_FORCESOFTWARE") {
        // The sound runs at the EAX level asked for again: none while forced.
        game.options().audio.forceSoftware = on;
        game.setEAXLevel(game.options().audio.eaxLevel);
        game.saveSoundOptions();
        return true;
    }
    return false;
}

namespace {

// Upstream's feedback rows: the option, its name and its description.
struct FeedbackRow {
    bool FeedbackOptions::*option;
    int nameStrRef;
    int descriptionStrRef;
};

std::vector<FeedbackRow> feedbackRows(bool tsl) {
    std::vector<FeedbackRow> rows {
        {&FeedbackOptions::hideUnequippable, 42279, 42286},
        {&FeedbackOptions::tutorialPopups, 42280, 42287},
        {&FeedbackOptions::subtitles, 42281, 42288},
        {&FeedbackOptions::miniMap, 42283, 42289},
        {&FeedbackOptions::floatingNumbers, 42285, 42291},
        {&FeedbackOptions::statusSummary, 42450, 42451},
        {&FeedbackOptions::hideInGameGui, tsl ? 48693 : 49061, tsl ? 48700 : 49065},
    };
    if (!tsl) {
        rows.push_back({&FeedbackOptions::smallFonts, 49062, 49066});
    }
    rows.push_back({&FeedbackOptions::tooltips, tsl ? 48696 : 49115, tsl ? 48703 : 49114});
    return rows;
}

// A list's rows are drawn at the GUI's list density, denser than authored.
// For these panels' lists (check boxes, a resolution per row) that squeezes
// the rows into one another, so they take their authored height back; with
// \p rows to show at once, no more than an even share of the list.
void restoreRowHeight(ListBox &list, float density, size_t rows = 0) {
    auto *proto = list.protoItemOrNull();
    if (!proto) {
        return;
    }
    const int authored = proto->authoredExtent().height;
    int height = static_cast<int>(std::lround(authored / (density > 0.0f ? density : 1.0f)));
    if (rows > 0) {
        height = std::min(height, list.authoredExtent().height / static_cast<int>(rows + 1));
    }
    if (height > authored) {
        list.setItemAuthoredHeight(height);
    }
}

bool isPopup(const std::string &base) {
    return base.rfind("optresolution", 0) == 0 || base.rfind("optkeyentry", 0) == 0;
}

// Check-box label legibility (K1): the checked art is a bright blob, so an on
// box is tinted blue with a white label, and labels shrink to sit inside the
// ring rather than run across it.
constexpr float kToggleTextFit = 0.52f;
void styleToggleLabel(ToggleButton &toggle, bool tsl, const glm::vec3 &baseColor) {
    toggle.setTextFitWidth(kToggleTextFit);
    if (!tsl) {
        toggle.setOnColor(glm::vec3(0.25f, 0.6f, 1.0f));
        toggle.setOnTextColor(glm::vec3(1.0f));
    } else {
        // K2's checked art is bright strokes in the screen palette; dimmed,
        // it lets a white label read over it.
        toggle.setOnColor(baseColor * 0.5f);
        toggle.setOnTextColor(glm::vec3(1.0f));
    }
}

// "Smarter companions" (C13): a check box of our own at the foot of the
// gameplay panel's column, styled as its neighbours. Both layouts are full,
// so the column makes room: K1 moves its two buttons into the space below
// them; K2, which has none, closes the gaps between its check boxes.
OptionsScroll addGameplayRow(IGUI &gui, const char *newTag, const char *text, bool disabled, bool scrolls,
                             ControlType controlType = ControlType::ToggleButton) {
    OptionsScroll result;
    std::vector<std::shared_ptr<Control>> column;
    for (const char *tag : {"CB_LEVELUP", "CB_INVERTCAM", "CB_AUTOSAVE", "CB_REVERSE_INGAME", "CB_REVERSE", "CB_DISABLEMOVE",
                            kSmartCompanionsTag, kEasterEggsTag, kControllerButtonTag}) {
        if (auto control = gui.findControl(tag)) {
            column.push_back(std::move(control));
        }
    }
    if (column.empty() || gui.findControl(newTag)) {
        return result;
    }
    std::stable_sort(column.begin(), column.end(), [](const auto &a, const auto &b) {
        return a->authoredExtent().top < b->authoredExtent().top;
    });
    const Control &last = *column.back();
    int pitch = column.size() >= 2
                    ? last.authoredExtent().top - column[column.size() - 2]->authoredExtent().top
                    : last.authoredExtent().height;
    Control::Extent extent = last.authoredExtent();
    extent.top += pitch;

    auto mouse = gui.findControl("BTN_MOUSE");
    auto keymap = gui.findControl("BTN_KEYMAP");
    if (scrolls && mouse && extent.top + extent.height > mouse->authoredExtent().top) {
        // K1: the buttons move below the new row and the whole column scrolls
        // above the panel's bottom bar rather than being squeezed.
        int need = extent.top + extent.height - mouse->authoredExtent().top;
        int mouseTop = mouse->authoredExtent().top;
        int floor = std::numeric_limits<int>::max();
        for (const char *tag : {"BTN_BACK", "BTN_DEFAULT", "LBL_BAR3"}) {
            if (auto control = gui.findControl(tag); control && control->authoredExtent().top >= mouseTop) {
                floor = std::min(floor, control->authoredExtent().top);
            }
        }
        for (const auto &button : {mouse, keymap}) {
            if (button) {
                auto moved = button->authoredExtent();
                moved.top += need;
                button->setAuthoredExtent(moved);
            }
        }
        if (floor != std::numeric_limits<int>::max()) {
            result.controls = column;
            result.controls.push_back(mouse);
            if (keymap) {
                result.controls.push_back(keymap);
            }
            result.view.viewTop = column.front()->authoredExtent().top;
            if (auto difficulty = gui.findControl("BTN_DIFFICULTY")) {
                // Rows may come up as far as the difficulty selector's foot.
                result.view.viewTop = std::min(result.view.viewTop,
                                               difficulty->authoredExtent().top + difficulty->authoredExtent().height);
            }
            result.view.viewBottom = floor - 6;
            result.view.step = std::max(1, pitch);
        }
    } else if (mouse && extent.top + extent.height > mouse->authoredExtent().top) {
        int need = extent.top + extent.height - mouse->authoredExtent().top;
        int bottom = mouse->authoredExtent().top + mouse->authoredExtent().height;
        if (keymap) {
            bottom = std::max(bottom, keymap->authoredExtent().top + keymap->authoredExtent().height);
        }
        int floor = std::numeric_limits<int>::max();
        for (const char *tag : {"BTN_BACK", "BTN_DEFAULT", "LBL_BAR3"}) {
            if (auto control = gui.findControl(tag); control && control->authoredExtent().top >= bottom) {
                floor = std::min(floor, control->authoredExtent().top);
            }
        }
        if (floor != std::numeric_limits<int>::max() && bottom + need <= floor) {
            for (const auto &button : {mouse, keymap}) {
                if (button) {
                    auto moved = button->authoredExtent();
                    moved.top += need;
                    button->setAuthoredExtent(moved);
                }
            }
        } else {
            int top = column.front()->authoredExtent().top;
            for (const auto &control : column) {
                auto moved = control->authoredExtent();
                moved.top = top;
                control->setAuthoredExtent(moved);
                top += moved.height;
            }
            extent.top = top;
        }
    }

    auto toggle = std::shared_ptr<Control>(gui.newControl(controlType, newTag));
    toggle->setBorder(last.border());
    toggle->setHilight(last.hilight());
    toggle->setText(last.text());
    toggle->setTextMessage(text);
    toggle->setPadding(last.padding());
    toggle->setAuthoredExtent(extent);
    toggle->setExtent(extent);
    toggle->setDisabled(disabled);
    // Without the neighbours' checked art the box never drew its on state.
    if (controlType == ControlType::ToggleButton) {
        if (auto added = std::dynamic_pointer_cast<ToggleButton>(toggle)) {
            // The column's last row may carry no checked art of its own.
            for (auto it = column.rbegin(); it != column.rend(); ++it) {
                auto source = std::dynamic_pointer_cast<ToggleButton>(*it);
                if (source && source->hasCheckedFill()) {
                    added->copyCheckedFill(*source);
                    break;
                }
            }
        }
    }
    gui.addControlToBack(toggle, IGUI::ControlCoordinates::Authored);
    if (!result.controls.empty()) {
        result.controls.insert(result.controls.begin() + column.size(), toggle);
        for (const auto &control : result.controls) {
            const auto &e = control->authoredExtent();
            result.view.contentBottom = std::max(result.view.contentBottom, e.top + e.height);
        }
        // A column that fits once it starts as high as the window allows just
        // moves up; only one that still does not fit scrolls.
        int shift = std::max(0, result.view.contentBottom - result.view.viewBottom);
        if (column.front()->authoredExtent().top - shift >= result.view.viewTop) {
            for (const auto &control : result.controls) {
                auto moved = control->authoredExtent();
                moved.top -= shift;
                control->setAuthoredExtent(moved);
            }
            result.controls.clear();
        } else if (!result.view.scrollable()) {
            result.controls.clear();
        }
    }
    gui.refreshLayout();
    return result;
}

// Enhanced preset controls (eval/spec/graphics_scope.md, Tier 1).
const char *const kEnhancedTag = "CB_ENHANCED";
struct AddedToggle {
    const char *tag;
    const char *text;
};
const AddedToggle kGraphicsToggles[] {{kEnhancedTag, "Enhanced Graphics"}};
const AddedToggle kAdvancedToggles[] {
    {"CB_BLOOM", "Bloom"},
    {"CB_AMBIENTOCC", "Ambient Occlusion"},
    {"CB_HIRESSHADOWS", "High-Res Shadows"},
    {"CB_SHARPEN", "Sharpening"},
};
const char *const kAntiAliasingNames[] {"Off", "FXAA", "SMAA", "TAA"};
// The graphics page's brightness slider: upstream's brightness, kept in the configuration.
const char *const kBrightnessSlider = "SLI_GAMMA";
const char *const kBrightnessKey = "display.brightness";
// The names of EAX levels 0 (none) to 3 on the advanced sound page (upstream's strrefs).
const int kEAXNamesK1[] {48573, 48574, 48575, 48576};
const int kEAXNamesTSL[] {48746, 48747, 48748, 48749};
const char *const kAnisotropyNames[] {"Off", "2x", "4x", "8x", "16x"};

bool isAdvancedGraphics(const std::string &stem) {
    return stem == "optgraphicsadv" || stem == "optgraphicadv";
}

// Add check boxes of our own under a panel's column of options (check boxes
// and arrow selectors), styled as its last check box. When the column would
// run into what is below it, every row moves up to an even, closer pitch.
void addColumnToggles(IGUI &gui, const std::vector<AddedToggle> &additions) {
    static const char *const kColumnTags[] {
        "CB_SHADOWS", "CB_GRASS", "CB_FORCESPEED", "BTN_TEXQUAL", "BTN_ANTIALIAS", "BTN_ANISOTROPY",
        "CB_FRAMEBUFF", "CB_SOFTSHADOWS", "CB_VSYNC", "CB_FORCESOFTWARE"};
    static const char *const kLimitTags[] {
        "BTN_RESOLUTION", "BTN_ADVANCED", "LBL_BAR3", "LBL_BAR4", "BTN_BACK", "BTN_DEFAULT", "BTN_CANCEL"};
    std::vector<std::shared_ptr<Control>> rows;
    std::shared_ptr<Control> lastToggle;
    for (const char *tag : kColumnTags) {
        if (auto control = gui.findControl(tag)) {
            rows.push_back(control);
        }
    }
    if (rows.empty() || gui.findControl(additions.front().tag)) {
        return;
    }
    std::stable_sort(rows.begin(), rows.end(), [](const auto &a, const auto &b) {
        return a->authoredExtent().top < b->authoredExtent().top;
    });
    for (auto &row : rows) {
        if (row->controlType() == ControlType::ToggleButton) {
            lastToggle = row;
        }
    }
    if (!lastToggle) {
        return;
    }
    const auto first = rows.front()->authoredExtent();
    int pitch = rows.size() >= 2
                    ? (rows.back()->authoredExtent().top - first.top) / static_cast<int>(rows.size() - 1)
                    : first.height + 4;
    int rowHeight = lastToggle->authoredExtent().height;
    int lastBottom = rows.back()->authoredExtent().top + rows.back()->authoredExtent().height;
    int limit = std::numeric_limits<int>::max();
    for (const char *tag : kLimitTags) {
        auto control = gui.findControl(tag);
        if (!control) {
            continue;
        }
        const auto &e = control->authoredExtent();
        bool overlapsColumn = e.left < first.left + first.width && e.left + e.width > first.left;
        if (!overlapsColumn) {
            continue;
        }
        if (e.top >= lastBottom) {
            limit = std::min(limit, e.top);
        } else if (e.top + e.height > lastBottom) {
            limit = std::min(limit, e.top + e.height); // a frame around the column
        }
    }
    // New rows keep the authored check-box height, so their art matches the
    // rows above; the authored rows already overlap their neighbours.
    int count = static_cast<int>(rows.size() + additions.size());
    if (limit != std::numeric_limits<int>::max() && first.top + (count - 1) * pitch + rowHeight > limit) {
        pitch = std::max(1, (limit - first.top - rowHeight) / std::max(1, count - 1));
    }
    // Lay out the column again: each row with its arrows, then the new rows.
    int top = first.top;
    for (auto &row : rows) {
        int dy = top - row->authoredExtent().top;
        for (const char *suffix : {"", "LEFT", "RIGHT"}) {
            auto control = suffix[0] == 0 ? row : gui.findControl(row->tag() + suffix);
            if (!control) {
                continue;
            }
            auto moved = control->authoredExtent();
            moved.top += dy;
            control->setAuthoredExtent(moved);
        }
        top += pitch;
    }
    for (const auto &addition : additions) {
        Control::Extent extent = lastToggle->authoredExtent();
        extent.top = top;
        extent.height = rowHeight;
        auto toggle = std::shared_ptr<Control>(gui.newControl(ControlType::ToggleButton, addition.tag));
        toggle->setBorder(lastToggle->border());
        toggle->setHilight(lastToggle->hilight());
        toggle->setText(lastToggle->text());
        toggle->setTextMessage(addition.text);
        toggle->setPadding(lastToggle->padding());
        toggle->setAuthoredExtent(extent);
        toggle->setExtent(extent);
        auto added = std::static_pointer_cast<ToggleButton>(toggle);
        if (auto source = std::dynamic_pointer_cast<ToggleButton>(lastToggle)) {
            added->copyCheckedFill(*source);
        }
        gui.addControlToBack(toggle, IGUI::ControlCoordinates::Authored);
        top += pitch;
    }
    gui.refreshLayout();
}

// The Tier 2 check boxes go in a second column where the panel's (unused)
// description box is, styled as the first column's last check box and at its
// pitch. The box is hidden.
OptionsScroll addSideColumnToggles(IGUI &gui, const std::vector<AddedToggle> &additions) {
    OptionsScroll result;
    auto box = gui.findControl("LB_DESC");
    auto upper = gui.findControl("CB_BLOOM");
    auto lower = gui.findControl("CB_AMBIENTOCC");
    if (additions.empty() || !box || !upper || !lower || gui.findControl(additions.front().tag)) {
        return result;
    }
    auto style = std::dynamic_pointer_cast<ToggleButton>(lower);
    const auto boxExtent = box->authoredExtent();
    const auto rowExtent = lower->authoredExtent();
    int pitch = std::max(1, rowExtent.top - upper->authoredExtent().top);
    int top = boxExtent.top;
    if (auto first = gui.findControl("BTN_TEXQUAL")) {
        top = std::max(top, first->authoredExtent().top); // level with the first column
    }
    // The rows keep the panel's own pitch; what does not fit in the box
    // scrolls inside it.
    int limit = boxExtent.top + boxExtent.height;
    int rowHeight = rowExtent.height;
    for (const auto &addition : additions) {
        Control::Extent extent = rowExtent;
        extent.height = rowHeight;
        extent.left = boxExtent.left + (boxExtent.width - rowExtent.width) / 2;
        extent.top = top;
        auto toggle = std::shared_ptr<Control>(gui.newControl(ControlType::ToggleButton, addition.tag));
        toggle->setBorder(lower->border());
        toggle->setHilight(lower->hilight());
        toggle->setText(lower->text());
        toggle->setTextMessage(addition.text);
        toggle->setPadding(lower->padding());
        toggle->setAuthoredExtent(extent);
        toggle->setExtent(extent);
        if (style) {
            std::static_pointer_cast<ToggleButton>(toggle)->copyCheckedFill(*style);
        }
        gui.addControlToBack(toggle, IGUI::ControlCoordinates::Authored);
        result.controls.push_back(toggle);
        top += pitch;
    }
    box->setVisible(false);
    result.view.viewTop = result.controls.front()->authoredExtent().top;
    result.view.viewBottom = limit;
    result.view.contentBottom = result.controls.back()->authoredExtent().top + rowHeight;
    result.view.step = pitch;
    result.barLeft = boxExtent.left + boxExtent.width - 12;
    if (!result.view.scrollable()) {
        result.controls.clear();
    }
    gui.refreshLayout();
    return result;
}

// The Content page (content_toggles.md) has no layout of its own: it uses the
// auto-pause panel's, whose column of check boxes takes our toggles.
const char *const kContentPanel = "optcontent";
const char *const kContentLayout = "optautopause";
const char *const kContentButtonTag = "BTN_CONTENT";
const char *const kContentDescription =
    "Our content on top of upstream reone. Every box off plays as upstream does. "
    "A change applies on the next module load. The graphics preset is on the Graphics page.";

// The Controller page reuses the auto-pause panel's six rows for Xbox & PlayStation settings.
const char *const kControllerPanel = "optcontroller";
const char *const kPadRumbleTag = "CB_PAD_RUMBLE";
const char *const kPadInvertYTag = "CB_PAD_INVERTY";
const char *const kPadPromptsTag = "BTN_PAD_PROMPTS";
const char *const kPadDeadzoneTag = "BTN_PAD_DEADZONE";
const char *const kPadSensitivityTag = "BTN_PAD_SENSITIVITY";
const char *const kPadTestRumbleTag = "BTN_PAD_TESTRUMBLE";
const float kDeadzoneSteps[] {0.15f, 0.20f, 0.25f, 0.30f, 0.35f};
const float kSensitivitySteps[] {0.50f, 0.75f, 1.00f, 1.25f, 1.50f, 2.00f};

// One more button under a column of panel buttons, styled as the last one,
// a row further down.
void addColumnButton(IGUI &gui, const std::vector<const char *> &columnTags, const char *newTag, const char *text) {
    if (gui.findControl(newTag)) {
        return;
    }
    std::vector<std::shared_ptr<Control>> column;
    for (const char *tag : columnTags) {
        if (auto control = gui.findControl(tag)) {
            column.push_back(std::move(control));
        }
    }
    if (column.empty()) {
        return;
    }
    std::stable_sort(column.begin(), column.end(), [](const auto &a, const auto &b) {
        return a->authoredExtent().top < b->authoredExtent().top;
    });
    const Control &last = *column.back();
    int pitch = column.size() >= 2
                    ? last.authoredExtent().top - column[column.size() - 2]->authoredExtent().top
                    : last.authoredExtent().height + 4;
    Control::Extent extent = last.authoredExtent();
    extent.top += pitch;
    auto button = std::shared_ptr<Control>(gui.newControl(ControlType::Button, newTag));
    button->setBorder(last.border());
    button->setHilight(last.hilight());
    button->setText(last.text());
    button->setTextMessage(text);
    button->setPadding(last.padding());
    button->setAuthoredExtent(extent);
    button->setExtent(extent);
    gui.addControlToBack(button, IGUI::ControlCoordinates::Authored);
    gui.refreshLayout();
}

// The Content page's rows: one check box per content toggle, in the places
// (and art) of the layout's own check boxes, which are hidden.
std::vector<std::shared_ptr<ToggleButton>> addContentToggles(IGUI &gui, bool disabled) {
    std::vector<std::shared_ptr<ToggleButton>> result;
    std::vector<std::shared_ptr<Control>> rows;
    for (const char *tag : {"CB_ENDROUND", "CB_ENEMYSIGHTED", "CB_MINESIGHTED", "CB_PARTYKILLED", "CB_ACTIONMENU", "CB_TRIGGERS"}) {
        if (auto control = gui.findControl(tag)) {
            rows.push_back(std::move(control));
        }
    }
    if (rows.empty()) {
        return result;
    }
    std::stable_sort(rows.begin(), rows.end(), [](const auto &a, const auto &b) {
        return a->authoredExtent().top < b->authoredExtent().top;
    });
    int pitch = rows.size() >= 2
                    ? (rows.back()->authoredExtent().top - rows.front()->authoredExtent().top) / static_cast<int>(rows.size() - 1)
                    : rows.front()->authoredExtent().height + 4;
    const auto &infos = contentToggleInfos();
    for (size_t i = 0; i < infos.size(); ++i) {
        const Control &style = *rows[std::min(i, rows.size() - 1)];
        Control::Extent extent = style.authoredExtent();
        if (i >= rows.size()) {
            extent.top += pitch * static_cast<int>(i - rows.size() + 1);
        }
        auto control = std::shared_ptr<Control>(gui.newControl(ControlType::ToggleButton, infos[i].key));
        control->setBorder(style.border());
        control->setHilight(style.hilight());
        control->setText(style.text());
        control->setTextMessage(infos[i].label);
        control->setPadding(style.padding());
        control->setAuthoredExtent(extent);
        control->setExtent(extent);
        control->setDisabled(disabled);
        auto toggle = std::static_pointer_cast<ToggleButton>(control);
        if (auto source = std::dynamic_pointer_cast<ToggleButton>(rows.front()); source && source->hasCheckedFill()) {
            toggle->copyCheckedFill(*source);
        }
        gui.addControlToBack(control, IGUI::ControlCoordinates::Authored);
        result.push_back(std::move(toggle));
    }
    for (auto &row : rows) {
        row->setVisible(false);
        row->setDisabled(true);
    }
    gui.refreshLayout();
    return result;
}

} // namespace

OptionsPanel::OptionsPanel(OptionsPanels &stack, Game &game, ServicesView &services, std::string base) :
    GameGUI(game, services),
    _stack(stack),
    _base(std::move(base)) {
    _resRef = _base;
    if (panelStem(_base) == kContentPanel) {
        // "optcontent" or "optcontent_p": the auto-pause layout of the same profile.
        _resRef = std::string(kContentLayout) + _base.substr(std::string(kContentPanel).size());
    } else if (panelStem(_base) == kControllerPanel) {
        // "optcontroller" or "optcontroller_p": reuses the auto-pause 6-row layout.
        _resRef = std::string(kContentLayout) + _base.substr(std::string(kControllerPanel).size());
    }
}

std::string OptionsPanel::settingKey(const Control &control) const {
    std::string stem = panelStem(_base);
    if (stem == kContentPanel) {
        if (const auto *info = findContentToggle(control.tag().c_str())) {
            return info->settingKey;
        }
    }
    if (control.tag() == kPadRumbleTag) {
        return "pad.rumble";
    }
    if (control.tag() == kPadInvertYTag) {
        return "pad.invertY";
    }
    if (isAdvancedGraphics(stem)) {
        stem = "optgraphicsadv"; // K2's panel drops the "s"; one setting for both
    }
    return stem + "." + control.tag();
}

int OptionsPanel::currentVolume(const std::string &key) const {
    auto &audio = _game.options().audio;
    if (key == "audio.music") return audio.musicVolume;
    if (key == "audio.voice") return audio.voiceVolume;
    if (key == "audio.sound") return audio.soundVolume;
    if (key == kBrightnessKey) return _game.brightness();
    return audio.movieVolume;
}

void OptionsPanel::onGUILoaded() {
    if (!isPopup(_base)) {
        loadBackground(BackgroundType::Menu);
    }
    if (!isPopup(_base)) {
        centerRootInCanvas(isTSL() ? 800 : 640, isTSL() ? 600 : 480);
    }

    // The sub-panels each panel's buttons open.
    struct Link {
        const char *panel;
        const char *tag;
        std::string target;
    };
    const std::vector<Link> links {
        {"optionsmain", "BTN_GAMEPLAY", guiResRef("optgameplay")},
        {"optionsmain", "BTN_FEEDBACK", guiResRef("optfeedback")},
        {"optionsmain", "BTN_AUTOPAUSE", guiResRef("optautopause")},
        {"optionsmain", "BTN_GRAPHICS", guiResRef("optgraphics")},
        {"optionsmain", "BTN_SOUND", guiResRef("optsound")},
        {"optionsmain", kContentButtonTag, guiResRef(kContentPanel)},
        {"optgameplay", "BTN_KEYMAP", guiResRef("optkeymapping")},
        {"optgameplay", "BTN_MOUSE", guiResRef("optmouse")},
        {"optgameplay", kControllerButtonTag, guiResRef(kControllerPanel)},
        {"optgraphics", "BTN_RESOLUTION", guiResRef("optresolution")},
        // K2 names this panel without the "s".
        {"optgraphics", "BTN_ADVANCED", isTSL() ? guiResRef("optgraphicadv") : guiResRef("optgraphicsadv")},
        {"optsound", "BTN_ADVANCED", guiResRef("optsoundadv")},
    };
    if (panelStem(_base) == "optionsmain") {
        addColumnButton(*_gui, {"BTN_GAMEPLAY", "BTN_FEEDBACK", "BTN_AUTOPAUSE", "BTN_GRAPHICS", "BTN_SOUND"},
                        kContentButtonTag, "Content");
    }
    for (const auto &link : links) {
        if (_base.rfind(link.panel, 0) != 0) {
            continue;
        }
        if (auto button = findControl<Button>(link.tag)) {
            std::string target = link.target;
            button->setOnClick([this, target]() {
                _stack.open(target);
            });
        }
    }

    for (const char *tag : kBackTags) {
        if (auto button = findControl<Button>(tag)) {
            button->setOnClick([this]() {
                _stack.back();
            });
        }
    }

    if (panelStem(_base) == kContentPanel) {
        // Content toggles: the host's in co-op, so a client sees them but cannot change them.
        auto *coop = _game.coop();
        for (auto &toggle : addContentToggles(*_gui, coop && coop->isClient())) {
            if (isTSL()) {
                toggle->setBorderColor(_baseColor);
                toggle->setHilightColor(_hilightColor);
                toggle->setOnColor(_baseColor);
            }
            toggle->setShowCheckedFill(true);
            styleToggleLabel(*toggle, isTSL(), _baseColor);
            _toggles.push_back(toggle);
            ToggleButton *raw = toggle.get();
            toggle->setOnClick([this, raw]() {
                raw->toggle();
                _game.userSettings().setBool(settingKey(*raw), raw->isOn());
                _game.applyUserSettings(false); // saved; read at the next module load
            });
        }
        if (auto title = _gui->findControl("LBL_TITLE")) {
            title->setTextMessage("Content");
        }
        if (auto desc = findControl<ListBox>("LB_DESC")) {
            desc->clearItems();
            desc->addTextLinesAsItems(kContentDescription);
        }
    }

    if (panelStem(_base) == kControllerPanel) {
        std::vector<std::shared_ptr<Control>> rows;
        for (const char *tag : {"CB_ENDROUND", "CB_ENEMYSIGHTED", "CB_MINESIGHTED", "CB_PARTYKILLED", "CB_ACTIONMENU", "CB_TRIGGERS"}) {
            if (auto control = _gui->findControl(tag)) {
                rows.push_back(std::move(control));
            }
        }
        std::stable_sort(rows.begin(), rows.end(), [](const auto &a, const auto &b) {
            return a->authoredExtent().top < b->authoredExtent().top;
        });
        struct RowSpec {
            const char *tag;
            const char *label;
            bool isToggle;
        };
        const RowSpec specs[] {
            {kPadRumbleTag, "Controller Vibration", true},
            {kPadInvertYTag, "Invert Camera Y-Axis", true},
            {kPadPromptsTag, "Button Prompts: Auto", false},
            {kPadDeadzoneTag, "Stick Deadzone: 25%", false},
            {kPadSensitivityTag, "Camera Sensitivity: 100%", false},
            {kPadTestRumbleTag, "Test Vibration", false},
        };
        auto sourceToggle = !rows.empty() ? std::dynamic_pointer_cast<ToggleButton>(rows.front()) : nullptr;
        for (size_t i = 0; i < std::size(specs) && i < rows.size(); ++i) {
            const Control &style = *rows[i];
            auto control = std::shared_ptr<Control>(
                _gui->newControl(specs[i].isToggle ? ControlType::ToggleButton : ControlType::Button, specs[i].tag));
            control->setBorder(style.border());
            control->setHilight(style.hilight());
            control->setText(style.text());
            control->setTextMessage(specs[i].label);
            control->setPadding(style.padding());
            control->setAuthoredExtent(style.authoredExtent());
            control->setExtent(style.authoredExtent());
            if (specs[i].isToggle) {
                auto toggle = std::static_pointer_cast<ToggleButton>(control);
                if (sourceToggle && sourceToggle->hasCheckedFill()) {
                    toggle->copyCheckedFill(*sourceToggle);
                }
                if (isTSL()) {
                    toggle->setBorderColor(_baseColor);
                    toggle->setHilightColor(_hilightColor);
                    toggle->setOnColor(_baseColor);
                }
                toggle->setShowCheckedFill(true);
                styleToggleLabel(*toggle, isTSL(), _baseColor);
                _toggles.push_back(toggle);
                ToggleButton *raw = toggle.get();
                toggle->setOnClick([this, raw]() {
                    raw->toggle();
                    _game.userSettings().setBool(settingKey(*raw), raw->isOn());
                    _game.applyUserSettings(false);
                    refresh();
                });
            }
            _gui->addControlToBack(control, IGUI::ControlCoordinates::Authored);
        }
        for (auto &row : rows) {
            row->setVisible(false);
            row->setDisabled(true);
        }
        _gui->refreshLayout();

        if (auto btn = findControl<Button>(kPadPromptsTag)) {
            btn->setOnClick([this]() {
                GamepadPromptStyle next = GamepadPromptStyle::Auto;
                switch (_game.padPromptStyle()) {
                case GamepadPromptStyle::Auto:
                    next = GamepadPromptStyle::Xbox;
                    break;
                case GamepadPromptStyle::Xbox:
                    next = GamepadPromptStyle::PlayStation;
                    break;
                case GamepadPromptStyle::PlayStation:
                    next = GamepadPromptStyle::Auto;
                    break;
                }
                _game.userSettings().set("pad.prompts", gamepadPromptStyleName(next));
                _game.applyUserSettings(false);
                refresh();
            });
        }
        if (auto btn = findControl<Button>(kPadDeadzoneTag)) {
            btn->setOnClick([this]() {
                float cur = _game.padInput().deadZone();
                size_t nextIdx = 0;
                for (size_t i = 0; i < std::size(kDeadzoneSteps); ++i) {
                    if (kDeadzoneSteps[i] > cur + 0.01f) {
                        nextIdx = i;
                        break;
                    }
                }
                _game.userSettings().setFloat("pad.deadzone", kDeadzoneSteps[nextIdx]);
                _game.applyUserSettings(false);
                refresh();
            });
        }
        if (auto btn = findControl<Button>(kPadSensitivityTag)) {
            btn->setOnClick([this]() {
                float cur = _game.padInput().sensitivity();
                size_t nextIdx = 0;
                for (size_t i = 0; i < std::size(kSensitivitySteps); ++i) {
                    if (kSensitivitySteps[i] > cur + 0.01f) {
                        nextIdx = i;
                        break;
                    }
                }
                _game.userSettings().setFloat("pad.sensitivity", kSensitivitySteps[nextIdx]);
                _game.applyUserSettings(false);
                refresh();
            });
        }
        if (auto btn = findControl<Button>(kPadTestRumbleTag)) {
            btn->setOnClick([this]() {
                _game.padRumble().pulse(0.75f, 0.75f, 0.30f);
            });
        }
        if (auto title = _gui->findControl("LBL_TITLE")) {
            title->setTextMessage("Controller");
        }
    }

    if (panelStem(_base) == "optgameplay") {
        // A host setting in co-op: a client sees it but cannot change it.
        auto *coop = _game.coop();
        // The extra rows go in one after the other; the last one's scroll window covers them all.
        if (isTSL()) {
            addGameplayRow(*_gui, kSmartCompanionsTag, "Smarter companions", coop && coop->isClient(), false);
            installScroll(addGameplayRow(*_gui, kControllerButtonTag, "Controller", false, true, ControlType::Button));
        } else {
            // K1: the easter eggs (easteregg.h) are K1's places.
            addGameplayRow(*_gui, kSmartCompanionsTag, "Smarter companions", coop && coop->isClient(), true);
            addGameplayRow(*_gui, kEasterEggsTag, "Easter eggs", coop && coop->isClient(), true);
            installScroll(addGameplayRow(*_gui, kControllerButtonTag, "Controller", false, true, ControlType::Button));
        }
        if (auto btn = findControl<Button>(kControllerButtonTag)) {
            std::string target = guiResRef(kControllerPanel);
            btn->setOnClick([this, target]() {
                _stack.open(target);
            });
        }
    }

    if (panelStem(_base) == "optgraphics") {
        addColumnToggles(*_gui, std::vector<AddedToggle>(std::begin(kGraphicsToggles), std::end(kGraphicsToggles)));
        if (auto toggle = std::dynamic_pointer_cast<ToggleButton>(_gui->findControl(kEnhancedTag))) {
            if (isTSL()) {
                toggle->setBorderColor(_baseColor);
                toggle->setHilightColor(_hilightColor);
                toggle->setOnColor(_baseColor);
            }
            toggle->setShowCheckedFill(true);
            styleToggleLabel(*toggle, isTSL(), _baseColor);
            _toggles.push_back(toggle);
            // The preset writes the feature settings it covers; the box shows
            // whether they all match it (it is not a setting of its own).
            toggle->setOnClick([this]() {
                bool enhanced = !graphics::matchesGraphicsPreset(_game.options().graphics, graphics::GraphicsPreset::Enhanced);
                graphics::GraphicsOptions preset;
                graphics::applyGraphicsPreset(preset, enhanced ? graphics::GraphicsPreset::Enhanced : graphics::GraphicsPreset::Retail);
                auto &settings = _game.userSettings();
                settings.setBool(kGraphicsBloomSetting, preset.bloom);
                settings.setBool(kGraphicsAOSetting, preset.gtao);
                settings.setBool(kGraphicsSoftShadowsSetting, preset.softShadows);
                settings.setBool(kGraphicsSharpenSetting, preset.sharpen);
                settings.setInt(kGraphicsAntiAliasingSetting, static_cast<int>(graphics::antiAliasing(preset)));
                for (const auto &feature : graphics::graphicsFeatureToggles()) {
                    settings.setBool(graphicsFeatureSetting(feature.settingTag), preset.*feature.field);
                }
                // High-res shadows and anisotropy are not part of a preset.
                _game.applyUserSettings(false);
                refresh();
            });
        }
    }
    if (isAdvancedGraphics(panelStem(_base))) {
        addColumnToggles(*_gui, std::vector<AddedToggle>(std::begin(kAdvancedToggles), std::end(kAdvancedToggles)));
        std::vector<AddedToggle> tier2;
        for (const auto &feature : graphics::graphicsFeatureToggles()) {
            tier2.push_back({feature.settingTag, feature.label});
        }
        installScroll(addSideColumnToggles(*_gui, tier2));
        auto stepper = [this](const char *key, int count, int current, int delta) {
            int value = std::clamp(_game.userSettings().getInt(key, current) + delta, 0, count - 1);
            _game.userSettings().setInt(key, value);
            _game.applyUserSettings(false);
            refresh();
        };
        auto aaNow = [this]() { return static_cast<int>(graphics::antiAliasing(_game.options().graphics)); };
        auto anisoNow = [this]() { return _game.options().graphics.anisotropicFiltering; };
        if (auto left = findControl<Button>("BTN_ANTIALIASLEFT")) {
            left->setOnClick([stepper, aaNow]() { stepper(kGraphicsAntiAliasingSetting, 4, aaNow(), -1); });
        }
        if (auto right = findControl<Button>("BTN_ANTIALIASRIGHT")) {
            right->setOnClick([stepper, aaNow]() { stepper(kGraphicsAntiAliasingSetting, 4, aaNow(), 1); });
        }
        if (auto left = findControl<Button>("BTN_ANISOTROPYLEFT")) {
            left->setOnClick([stepper, anisoNow]() { stepper(kGraphicsAnisotropySetting, 5, anisoNow(), -1); });
        }
        if (auto right = findControl<Button>("BTN_ANISOTROPYRIGHT")) {
            right->setOnClick([stepper, anisoNow]() { stepper(kGraphicsAnisotropySetting, 5, anisoNow(), 1); });
        }
        for (const char *tag : {"BTN_ANTIALIAS", "BTN_ANISOTROPY"}) {
            if (auto button = findControl<Button>(tag)) {
                _stepperLabels[tag] = button->text().text;
                // K2 authors the label across its arrows: clicks go to the arrows.
                button->setSelectable(false);
            }
        }
    }

    // Check boxes are toggle buttons; each remembers its setting.
    std::vector<const char *> toggleTags {kSmartCompanionsTag, kEasterEggsTag, "CB_BLOOM", "CB_AMBIENTOCC", "CB_HIRESSHADOWS", "CB_SHARPEN", "CB_INVERTCAM", "CB_LEVELUP", "CB_AUTOSAVE", "CB_REVERSE", "CB_DISABLEMOVE",
                                          "CB_ENEMYSIGHTED", "CB_PARTYKILLED", "CB_ACTIONMENU", "CB_ENDROUND", "CB_TRIGGERS",
                                          "CB_MINESIGHTED", "CB_SHADOWS", "CB_GRASS", "CB_FRAMEBUFF", "CB_VSYNC",
                                          "CB_SOFTSHADOWS", "CB_FORCESOFTWARE", "CB_REVBUTTONS",
                                          "CB_REVERSE_INGAME", "CB_FORCESPEED"};
    if (isAdvancedGraphics(panelStem(_base))) {
        for (const auto &feature : graphics::graphicsFeatureToggles()) {
            toggleTags.push_back(feature.settingTag);
        }
    }
    for (const char *tag : toggleTags) {
        auto toggle = std::dynamic_pointer_cast<ToggleButton>(_gui->findControl(tag));
        if (!toggle || panelStem(_base) == kContentPanel) {
            continue; // the Content page binds its own rows (above)
        }
        if (isTSL()) {
            // K2 authors its check-box art as white masks with a white
            // border colour; tint them with the screen palette like its
            // other masks, or they draw as grey rings.
            toggle->setBorderColor(_baseColor);
            toggle->setHilightColor(_hilightColor);
            toggle->setOnColor(_baseColor); // the checked art too
        }
        toggle->setShowCheckedFill(true);
        styleToggleLabel(*toggle, isTSL(), _baseColor);
        _toggles.push_back(toggle);
        ToggleButton *raw = toggle.get();
        toggle->setOnClick([this, raw]() {
            raw->toggle();
            if (writeUpstreamToggle(_game, panelStem(_base), raw->tag(), raw->isOn())) {
                refresh(); // a box can change what its panel's other rows show (Force Software and EAX)
                return;
            }
            _game.userSettings().setBool(settingKey(*raw), raw->isOn());
            _game.applyUserSettings(false);
        });
    }
    // Feedback: upstream's option list (a click flips a row and saves it).
    if (panelStem(_base) == "optfeedback") {
        if (auto list = findControl<ListBox>("LB_OPTIONS")) {
            auto rows = feedbackRows(isTSL());
            list->clearItems();
            for (size_t i = 0; i < rows.size(); ++i) {
                ListBox::Item item;
                item.tag = std::to_string(i);
                item.text = _services.resource.strings.getText(rows[i].nameStrRef);
                item.on = _game.feedbackOptions().*rows[i].option;
                list->addItem(std::move(item));
            }
            // Each row is a check box whose ring art is drawn at the row's
            // height. At the list's denser row height the ring flattens
            // through its label, so the rows take their authored height
            // back, or an even share of the list when that is less.
            if (auto *proto = list->protoItemOrNull(); proto && !rows.empty()) {
                // A row that is on draws the check art's bright fill behind
                // its label: tinted and with a white label, as the panels'
                // own check boxes are, it stays legible.
                if (auto *toggle = dynamic_cast<ToggleButton *>(proto)) {
                    if (isTSL()) {
                        toggle->setOnColor(_baseColor);
                    }
                    styleToggleLabel(*toggle, isTSL(), _baseColor);
                }
                restoreRowHeight(*list, _gui->listScale(), rows.size());
            }
            ListBox *rawList = list.get();
            list->setOnItemClick([this, rawList, rows](const std::string &tag) {
                const size_t index = static_cast<size_t>(std::stoi(tag));
                if (index >= rows.size()) {
                    return;
                }
                auto options = _game.feedbackOptions();
                options.*rows[index].option = !(options.*rows[index].option);
                _game.setFeedbackOptions(options);
                _game.saveFeedbackOptions();
                rawList->setItemOn(static_cast<int>(index), options.*rows[index].option);
                if (auto desc = findControl<ListBox>("LB_DESC")) {
                    desc->clearItems();
                    desc->addTextLinesAsItems(_services.resource.strings.getText(rows[index].descriptionStrRef));
                }
            });
        }
    }
    // Screen Resolution: the primary display's modes. The display mode is
    // taken only as the game starts, so OK keeps the choice in the
    // configuration for the next start.
    if (panelStem(_base) == "optresolution") {
        // A pop-up over the Graphics page: opaque, so the page's check
        // boxes do not show through it.
        _gui->rootControl().setBorderFill("blackfill");
        const auto &configuration = _game.options().game.configurationPath;
        auto start = std::make_shared<StartGraphicsOptions>(
            StartGraphicsOptions::load(configuration, _game.options().graphics));
        if (auto list = findControl<ListBox>("LB_RESOLUTIONS")) {
            // One row per size, at the best refresh rate the display offers for it.
            std::vector<graphics::DisplayMode> modes;
            for (const auto &mode : graphics::Window::displayModes()) {
                auto same = std::find_if(modes.begin(), modes.end(), [&mode](const graphics::DisplayMode &other) {
                    return other.width == mode.width && other.height == mode.height;
                });
                if (same == modes.end()) {
                    modes.push_back(mode);
                } else {
                    same->refreshRate = std::max(same->refreshRate, mode.refreshRate);
                }
            }
            if (modes.empty()) {
                modes.push_back(start->displayMode); // no display to ask: the one in use
            }
            std::sort(modes.begin(), modes.end(), [](const graphics::DisplayMode &a, const graphics::DisplayMode &b) {
                return a.width != b.width ? a.width > b.width : a.height > b.height;
            });
            list->clearItems();
            int current = -1;
            for (size_t i = 0; i < modes.size(); ++i) {
                ListBox::Item item;
                item.tag = std::to_string(i);
                item.text = std::to_string(modes[i].width) + " x " + std::to_string(modes[i].height);
                list->addItem(std::move(item));
                if (modes[i].width == start->displayMode.width && modes[i].height == start->displayMode.height) {
                    current = static_cast<int>(i);
                }
            }
            restoreRowHeight(*list, _gui->listScale());
            list->setSelectionMode(ListBox::SelectionMode::OnClick);
            if (current >= 0) {
                list->setSelectedItemIndex(current);
            }
            ListBox *rawList = list.get();
            list->setOnItemClick([start, modes, rawList](const std::string &tag) {
                const size_t index = static_cast<size_t>(std::stoi(tag));
                if (index < modes.size()) {
                    start->displayMode.width = modes[index].width;
                    start->displayMode.height = modes[index].height;
                    start->displayMode.refreshRate = modes[index].refreshRate;
                    rawList->setSelectedItemIndex(static_cast<int>(index));
                }
            });
        }
        if (auto ok = findControl<Button>("BTN_OK")) {
            ok->setOnClick([this, start, configuration]() {
                if (!configuration.empty()) {
                    try {
                        start->save(configuration);
                    } catch (const std::exception &e) {
                        warn(std::string("Screen resolution was not saved: ") + e.what());
                    }
                }
                _stack.back();
            });
        }
        if (auto label = _gui->findControl("LBL_RESOLUTION")) {
            label->setTextMessage(label->text().text + " (from the next start)");
        }
    }

    // Volume sliders move and apply at once; the file is written on close.
    for (const auto &setting : kSliders) {
        auto slider = std::dynamic_pointer_cast<Slider>(_gui->findControl(setting.tag));
        if (!slider) {
            continue;
        }
        std::string key = setting.key;
        _sliders.push_back({slider, key});
        Slider *raw = slider.get();
        slider->setOnValueChanged([this, key, raw](int) {
            _game.userSettings().setInt(key, static_cast<int>(raw->fraction() * 100.0f + 0.5f));
            _game.applyUserSettings(false);
        });
    }
    // Brightness (upstream): the frame's gamma follows at once, and the
    // configuration keeps it.
    if (auto slider = std::dynamic_pointer_cast<Slider>(_gui->findControl(kBrightnessSlider))) {
        _sliders.push_back({slider, kBrightnessKey});
        Slider *raw = slider.get();
        slider->setOnValueChanged([this, raw](int) {
            _game.setBrightness(std::clamp(static_cast<int>(raw->fraction() * kMaxBrightness + 0.5f), 0, kMaxBrightness));
            saveDisplayOptions(_game.options().game.configurationPath, _game.brightness(),
                               isTSL() ? std::optional<bool>(_game.forceSpeed()) : std::nullopt);
        });
    }
    // EAX (upstream): the arrows step the level, from none to the highest the
    // device renders, and the sound runs at it at once.
    if (panelStem(_base) == "optsoundadv") {
        auto step = [this](int delta) {
            const int level = _game.options().audio.eaxLevel + delta;
            if (_game.options().audio.forceSoftware || level < 0 || level > _game.bestEAXLevel()) {
                return;
            }
            _game.setEAXLevel(level);
            _game.saveSoundOptions();
            refresh();
        };
        if (auto left = findControl<Button>("BTN_EAXLEFT")) {
            left->setOnClick([step]() { step(-1); });
        }
        if (auto right = findControl<Button>("BTN_EAXRIGHT")) {
            right->setOnClick([step]() { step(1); });
        }
    }

    // Difficulty: the arrows step through difficultyopt.2da's named rows.
    if (panelStem(_base) == "optgameplay") {
        auto stepDifficulty = [this](int delta) {
            int value = _game.userSettings().getInt("gameplay.difficulty", _game.options().game.clientDifficulty);
            value = std::clamp(value + delta, 0, 2);
            _game.userSettings().setInt("gameplay.difficulty", value);
            _game.applyUserSettings(false);
            _game.saveDifficultyLevel(); // upstream's configuration too
            refresh();
        };
        if (auto left = findControl<Button>("BTN_DIFFLEFT")) {
            left->setOnClick([stepDifficulty]() { stepDifficulty(-1); });
        }
        if (auto right = findControl<Button>("BTN_DIFFRIGHT")) {
            right->setOnClick([stepDifficulty]() { stepDifficulty(1); });
        }
    }

    // Key mapping: the bindable actions and their keys.
    if (panelStem(_base) == "optkeymapping") {
        if (auto events = findControl<ListBox>("LST_EventList")) {
            events->setOnItemDoubleClick([this](const std::string &tag) {
                auto action = keyActionByName(tag);
                if (action && keyActionInfo(*action).remappable) {
                    _stack.beginKeyEntry(*action);
                }
            });
        }
    }

    for (const char *tag : kDefaultTags) {
        if (auto button = findControl<Button>(tag)) {
            button->setOnClick([this]() {
                auto &settings = _game.userSettings();
                const std::string stem = panelStem(_base);
                for (auto &toggle : _toggles) {
                    if (auto upstream = upstreamToggleDefault(stem, toggle->tag())) {
                        writeUpstreamToggle(_game, stem, toggle->tag(), *upstream);
                    } else {
                        settings.erase(settingKey(*toggle));
                    }
                }
                for (auto &slider : _sliders) {
                    if (slider.key == kBrightnessKey) {
                        _game.setBrightness(kDefaultBrightness);
                        saveDisplayOptions(_game.options().game.configurationPath, _game.brightness(),
                                           isTSL() ? std::optional<bool>(_game.forceSpeed()) : std::nullopt);
                    } else {
                        settings.erase(slider.key);
                    }
                }
                if (stem == "optsoundadv") {
                    // The default EAX level is the highest the device renders (upstream).
                    _game.setEAXLevel(_game.bestEAXLevel());
                    _game.saveSoundOptions();
                }
                if (panelStem(_base) == "optgameplay") {
                    settings.erase("gameplay.difficulty");
                }
                if (isAdvancedGraphics(panelStem(_base))) {
                    settings.erase(kGraphicsAntiAliasingSetting);
                    settings.erase(kGraphicsAnisotropySetting);
                }
                if (panelStem(_base) == "optkeymapping") {
                    _game.keymap().resetToDefaults();
                    _game.keymap().storeSettings(settings);
                    _game.padBindings().resetToDefaults();
                    _game.padBindings().storeSettings(settings);
                }
                if (panelStem(_base) == kControllerPanel) {
                    settings.erase("pad.rumble");
                    settings.erase("pad.invertY");
                    settings.erase("pad.prompts");
                    settings.erase("pad.deadzone");
                    settings.erase("pad.sensitivity");
                }
                _game.applyUserSettings(false);
                refresh();
            });
        }
    }
    refresh();
}

void OptionsPanel::refreshKeyList() {
    auto events = findControl<ListBox>("LST_EventList");
    if (!events) {
        return;
    }
    std::shared_ptr<resource::TwoDA> table;
    try {
        table = _services.resource.twoDas.get("keymap");
    } catch (const std::exception &) {
    }
    events->clearItems();
    for (const auto &info : keyActionInfos()) {
        std::string label = info.name;
        if (table) {
            for (int row = 0; row < table->getRowCount(); ++row) {
                if (table->getString(row, "name") == info.name) {
                    int strref = table->getInt(row, "actionstrref", -1);
                    if (strref >= 0) {
                        label = _services.resource.strings.getText(strref);
                    }
                    break;
                }
            }
        }
        ListBox::Item item;
        item.tag = info.name;
        std::string text = label + ": " + keyName(_game.keymap().keyFor(info.action));
        if (PadBindings::bindable(info.action)) {
            auto button = _game.padBindings().buttonFor(info.action);
            text += "  [" + (button ? gamepadButtonLabel(*button, _game.effectiveGamepadFamily()) : std::string("-")) + "]";
        }
        item.text = std::move(text);
        events->addItem(std::move(item));
    }
}

void OptionsPanel::refresh() {
    auto &settings = _game.userSettings();
    for (auto &toggle : _toggles) {
        auto upstream = upstreamToggle(_game, panelStem(_base), toggle->tag());
        bool on = upstream ? *upstream : settings.getBool(settingKey(*toggle), toggleDefault(toggle->tag()));
        if (toggle->isOn() != on) {
            toggle->toggle();
        }
    }
    for (auto &slider : _sliders) {
        slider.control->setFraction(currentVolume(slider.key) / 100.0f);
    }
    if (panelStem(_base) == "optgameplay") {
        if (auto label = findControl<Button>("BTN_DIFFICULTY")) {
            int value = _game.options().game.clientDifficulty;
            std::string name;
            try {
                if (auto table = _services.resource.twoDas.get("difficultyopt")) {
                    int strref = table->getInt(value, "name", -1);
                    if (strref >= 0) {
                        name = _services.resource.strings.getText(strref);
                    }
                }
            } catch (const std::exception &) {
            }
            label->setTextMessage(name.empty() ? std::to_string(value) : name);
        }
    }
    if (panelStem(_base) == "optkeymapping") {
        refreshKeyList();
    }
    if (panelStem(_base) == kControllerPanel) {
        refreshControllerPanel();
    }
    if (panelStem(_base) == "optsoundadv") {
        // The level's name, its arrows only where there is a level to step
        // to, and none of it while software sound is forced (upstream).
        const auto &sound = _game.options().audio;
        const int level = std::clamp(sound.eaxLevel, 0, audio::AudioOptions::kMaxEAXLevel);
        if (auto label = findControl<Button>("BTN_EAX")) {
            label->setTextMessage(_services.resource.strings.getText(isTSL() ? kEAXNamesTSL[level] : kEAXNamesK1[level]));
            label->setDisabled(sound.forceSoftware);
        }
        if (auto left = findControl<Button>("BTN_EAXLEFT")) {
            left->setVisible(level > 0);
            left->setDisabled(sound.forceSoftware);
        }
        if (auto right = findControl<Button>("BTN_EAXRIGHT")) {
            right->setVisible(level < _game.bestEAXLevel());
            right->setDisabled(sound.forceSoftware);
        }
    }
    if (isAdvancedGraphics(panelStem(_base))) {
        const auto &gfx = _game.options().graphics;
        auto label = [this](const char *tag, const std::string &value) {
            auto button = findControl<Button>(tag);
            auto authored = _stepperLabels.find(tag);
            if (button && authored != _stepperLabels.end()) {
                button->setTextMessage(authored->second + ": " + value);
            }
        };
        label("BTN_ANTIALIAS", kAntiAliasingNames[static_cast<int>(graphics::antiAliasing(gfx))]);
        label("BTN_ANISOTROPY", kAnisotropyNames[std::clamp(gfx.anisotropicFiltering, 0, 4)]);
    }
}

void OptionsPanel::refreshControllerPanel() {
    const auto family = _game.effectiveGamepadFamily();
    if (auto btn = findControl<Button>(kPadPromptsTag)) {
        std::string label = "Button Prompts: " + gamepadPromptStyleName(_game.padPromptStyle());
        if (_game.padPromptStyle() == GamepadPromptStyle::Auto) {
            label += " (" + gamepadFamilyName(family) + ")";
        }
        btn->setTextMessage(label);
    }
    if (auto btn = findControl<Button>(kPadDeadzoneTag)) {
        int pct = static_cast<int>(std::lround(_game.padInput().deadZone() * 100.0f));
        btn->setTextMessage("Stick Deadzone: " + std::to_string(pct) + "%");
    }
    if (auto btn = findControl<Button>(kPadSensitivityTag)) {
        int pct = static_cast<int>(std::lround(_game.padInput().sensitivity() * 100.0f));
        btn->setTextMessage("Camera Sensitivity: " + std::to_string(pct) + "%");
    }
    if (auto desc = findControl<ListBox>("LB_DESC")) {
        desc->clearItems();
        std::string status = _game.padInput().activePad()
                                 ? ("Connected: " + gamepadFamilyName(_game.padInput().activeFamily()) + " controller.")
                                 : "No controller connected. Plug in an Xbox or PlayStation controller at any time.";
        std::string summary =
            family == input::GamepadFamily::PlayStation
                ? " Left stick moves, right stick orbits/tilts camera. Cross acts, Circle cancels/backs out, Square pauses, Triangle/Touchpad opens Map, L1/R1 switch targets & menu tabs, L2/R2 switch leader & solo mode, Options opens Menu."
                : " Left stick moves, right stick orbits/tilts camera. A acts, B cancels/backs out, X pauses, Y opens Map, LB/RB switch targets & menu tabs, LT/RT switch leader & solo mode, Menu opens Menu.";
        desc->addTextLinesAsItems(status + summary);
    }
}

bool OptionsPanel::toggleDefault(const std::string &tag) const {
    // Check boxes that mirror a running option start as that option.
    auto &graphics = _game.options().graphics; // already the setting or its launch value
    if (tag == "CB_GRASS") return graphics.grass;
    if (tag == "CB_SHADOWS") return graphics.shadows;
    if (tag == "CB_VSYNC") return graphics.vsync;
    if (tag == kEnhancedTag) return graphics::matchesGraphicsPreset(graphics, graphics::GraphicsPreset::Enhanced);
    if (tag == "CB_BLOOM") return graphics.bloom;
    if (tag == "CB_AMBIENTOCC") return graphics.gtao;
    if (tag == "CB_SOFTSHADOWS") return graphics.softShadows;
    if (tag == "CB_HIRESSHADOWS") return graphics.shadowResolution > 2048;
    if (tag == "CB_SHARPEN") return graphics.sharpen;
    if (tag == kSmartCompanionsTag) return _game.options().game.smartCompanions;
    if (tag == kEasterEggsTag) return true; // on unless the player turned it off
    if (tag == kPadRumbleTag) return true;
    if (tag == kPadInvertYTag) return false;
    if (findContentToggle(tag.c_str())) return true; // content toggles default on
    for (const auto &feature : graphics::graphicsFeatureToggles()) {
        if (tag == feature.settingTag) return graphics.*feature.field;
    }
    return false;
}

void OptionsPanel::installScroll(OptionsScroll scroll) {
    if (scroll.controls.empty() || !scroll.view.scrollable()) {
        return;
    }
    _scroll = scroll.view;
    _scrollBarLeft = scroll.barLeft;
    _scrollItems.clear();
    int right = 0;
    for (const auto &control : scroll.controls) {
        _scrollItems.push_back({control, control->authoredExtent()});
        const auto &e = control->authoredExtent();
        right = std::max(right, e.left + e.width);
    }
    // A bar of K1 button frames beside the column: the track is two buttons
    // (the upper half scrolls up, the lower half down), the thumb a frame
    // between them showing where the window is.
    auto style = findControl<Button>("BTN_BACK");
    if (!style) {
        style = findControl<Button>("BTN_DEFAULT");
    }
    if (style) {
        const int width = 7;
        Control::Extent track {_scrollBarLeft >= 0 ? _scrollBarLeft : right + 5, _scroll.viewTop, width, _scroll.viewBottom - _scroll.viewTop};
        auto make = [&](const char *tag, Control::Extent extent) {
            auto control = std::shared_ptr<Control>(_gui->newControl(ControlType::Button, tag));
            control->setBorder(style->border());
            control->setHilight(style->hilight());
            control->setPadding(0);
            control->setAuthoredExtent(extent);
            control->setExtent(extent);
            _gui->addControlToBack(control, IGUI::ControlCoordinates::Authored);
            return control;
        };
        int half = track.height / 2;
        auto upper = make("SCROLL_UP", {track.left, track.top, width, half});
        auto lower = make("SCROLL_DOWN", {track.left, track.top + half, width, track.height - half});
        auto up = std::dynamic_pointer_cast<Button>(upper);
        auto down = std::dynamic_pointer_cast<Button>(lower);
        if (up) up->setOnClick([this]() { scrollBy(-1); });
        if (down) down->setOnClick([this]() { scrollBy(1); });
        _scrollTrack = upper;
        _scrollThumb = make("SCROLL_THUMB", track);
        _scrollThumb->setSelectable(false);
        _scrollThumb->setBorderColor(glm::vec3(0.25f, 0.85f, 1.0f));
    }
    applyScroll();
}

void OptionsPanel::applyScroll() {
    for (const auto &item : _scrollItems) {
        auto extent = item.authored;
        extent.top = _scroll.shiftedTop(item.authored.top);
        item.control->setAuthoredExtent(extent);
        item.control->setVisible(_scroll.isVisible(item.authored.top, item.authored.height));
    }
    if (_scrollThumb) {
        int track = _scroll.viewBottom - _scroll.viewTop;
        auto extent = _scrollThumb->authoredExtent();
        extent.top = _scroll.viewTop + static_cast<int>(_scroll.thumbStart() * static_cast<float>(track));
        extent.height = std::max(8, static_cast<int>(_scroll.thumbSize() * static_cast<float>(track)));
        _scrollThumb->setAuthoredExtent(extent);
    }
    _gui->refreshLayout();
}

void OptionsPanel::scrollBy(int rows) {
    if (!scrollActive()) {
        return;
    }
    int before = _scroll.offset;
    _scroll.scrollBy(rows);
    if (_scroll.offset != before) {
        applyScroll();
    }
}

bool OptionsPanel::handle(const input::Event &event) {
    if (scrollActive()) {
        if (event.type == input::EventType::MouseWheel && event.wheel.y != 0) {
            scrollBy(event.wheel.y > 0 ? -1 : 1);
            return true;
        }
        if (event.type == input::EventType::Navigate &&
            (event.navigate.action == input::NavigateAction::Up || event.navigate.action == input::NavigateAction::Down)) {
            // Focus moving past the last shown row brings the next hidden one in.
            bool down = event.navigate.action == input::NavigateAction::Down;
            const ScrollItem *focused = nullptr;
            for (const auto &item : _scrollItems) {
                if (item.control->isSelected() && item.control->isVisible()) {
                    focused = &item;
                }
            }
            if (focused) {
                const ScrollItem *next = nullptr;
                for (const auto &item : _scrollItems) {
                    int delta = item.authored.top - focused->authored.top;
                    if (down ? delta > 0 : delta < 0) {
                        if (!next || std::abs(delta) < std::abs(next->authored.top - focused->authored.top)) {
                            next = &item;
                        }
                    }
                }
                if (next && !next->control->isVisible() &&
                    _scroll.scrollIntoView(next->authored.top, next->authored.height)) {
                    applyScroll();
                }
            }
        }
    }
    // The key-entry popup takes the next key as the new binding.
    if (_stack.keyEntryAction() && event.type == input::EventType::KeyDown && !event.key.repeat &&
        panelStem(_base) == "optkeyentry") {
        if (event.key.code != input::KeyCode::Escape) {
            _game.keymap().bind(*_stack.keyEntryAction(), event.key.code);
            _game.keymap().storeSettings(_game.userSettings());
            _game.applyUserSettings(false);
        }
        _stack.back();
        return true;
    }
    if (event.type == input::EventType::KeyDown && !event.key.repeat &&
        event.key.code == input::KeyCode::Escape) {
        _stack.back();
        return true;
    }
    return GameGUI::handle(event);
}

std::string OptionsPanels::panelResRef(const std::string &requested) const {
    // Panels follow the menu profile, whichever main-menu theme asked: a K1
    // file served through the K2 loader resolves its K1 strrefs against
    // K2's TLK ("Gender Required" for Sound).
    if (_game.hudPresentationId() == resource::GameID::TSL && panelStem(requested) == requested) {
        return requested + "_p";
    }
    return requested;
}

bool OptionsPanels::open(const std::string &requested) {
    std::string base = panelResRef(requested);
    auto it = _panels.find(base);
    if (it == _panels.end()) {
        auto panel = std::make_unique<OptionsPanel>(*this, _game, _services, base);
        try {
            panel->init();
        } catch (const std::exception &e) {
            warn("Options: panel " + base + " did not load: " + e.what());
            return false;
        }
        it = _panels.emplace(base, std::move(panel)).first;
    }
    it->second->refresh();
    _stack.push_back(base);
    return true;
}

void OptionsPanels::beginKeyEntry(KeyAction action) {
    // A pad button pressed now binds the pad side of this action; Start cancels, as Escape does.
    _game.setPadCapture([this](input::GamepadButton button) {
        if (!_keyEntry) {
            return false;
        }
        if (button != input::GamepadButton::Start && button != input::GamepadButton::Guide) {
            _game.padBindings().bind(*_keyEntry, button);
            _game.padBindings().storeSettings(_game.userSettings());
            _game.applyUserSettings(false);
        }
        back();
        return true;
    });
    auto current = active();
    std::string keyEntry = current && current->base().size() > 2 && current->base()[current->base().size() - 2] == '_'
                               ? "optkeyentry" + current->base().substr(current->base().size() - 2)
                               : "optkeyentry";
    _keyEntry = action;
    if (!open(keyEntry)) {
        _keyEntry.reset();
        _game.setPadCapture(nullptr);
    }
}

void OptionsPanels::back() {
    if (_stack.empty()) {
        return;
    }
    bool leftKeyEntry = panelStem(_stack.back()) == "optkeyentry";
    _stack.pop_back();
    if (leftKeyEntry) {
        _keyEntry.reset();
        _game.setPadCapture(nullptr);
    }
    // Leaving a panel keeps what it set.
    _game.userSettings().save();
    if (auto panel = active()) {
        panel->refresh();
    }
    if (_stack.empty() && _onClosed) {
        _onClosed();
    }
}

void OptionsPanels::closeAll() {
    bool wasOpen = !_stack.empty();
    _stack.clear();
    _keyEntry.reset();
    _game.setPadCapture(nullptr);
    if (wasOpen && _onClosed) {
        _onClosed();
    }
}

OptionsPanel *OptionsPanels::active() const {
    if (_stack.empty()) {
        return nullptr;
    }
    auto it = _panels.find(_stack.back());
    return it != _panels.end() ? it->second.get() : nullptr;
}

bool OptionsPanels::handle(const input::Event &event) {
    auto panel = active();
    return panel && panel->handle(event);
}

void OptionsPanels::update(float dt) {
    if (auto panel = active()) {
        panel->update(dt);
    }
}

void OptionsPanels::render() {
    if (_stack.empty()) {
        return;
    }
    // A popup panel draws over the panel that opened it.
    size_t first = _stack.size() - 1;
    while (first > 0 && isPopup(_stack[first])) {
        --first;
    }
    for (size_t i = first; i < _stack.size(); ++i) {
        auto it = _panels.find(_stack[i]);
        if (it != _panels.end()) {
            it->second->render();
        }
    }
}

} // namespace game

} // namespace reone
