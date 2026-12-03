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

#include <optional>
#include "reone/gui/control/button.h"
#include "reone/gui/control/listbox.h"

#include "../gui.h"
#include "popupcolors.h"

namespace reone {

namespace graphics {

class Font;
class Texture;

}

namespace game {

/**
 * Centered in-game message popup based on the game's confirmation dialog,
 * dismissed with the OK button. An optional icon is shown left of the
 * message text.
 */
/**
 * Height of a popup panel (authored units) that holds a stack of buttons whose
 * last one starts at lastButtonTop: the button's bottom plus the same inset the
 * panel keeps above its first element, plus any growth for a long message.
 */
inline int confirmPanelHeight(int lastButtonTop, int lastButtonHeight, int inset, int growth = 0) {
    return lastButtonTop + lastButtonHeight + inset + growth;
}

class ConfirmPopup : public GameGUI {
public:
    ConfirmPopup(Game &game, ServicesView &services) :
        ConfirmPopup(game, services, false) {}

    // MERGE-NOTE: our popup (stacked choices for the co-op flows, message
    // growth) is kept; upstream's API is added on it. Upstream's sizing of
    // OK to its label is not ported.
    /**
     * Shows an OK box, in the given colours or in those it has. A box given
     * an icon resref shows the icon beside the message, blank when the
     * resref names no texture (upstream's resref API, #557).
     */
    void show(const std::string &message, const std::string &iconResRef = "",
              std::function<void()> onConfirm = {},
              const std::optional<PopupColors> &colors = std::nullopt);
    /** Shows an OK/Cancel box, in the given colours or in those it has. */
    void showConfirm(
        const std::string &message,
        std::function<void()> onConfirm,
        std::function<void()> onCancel = {},
        const std::optional<PopupColors> &colors = std::nullopt);
    /** Closes the box; in TSL a box shown closes in the interface green and the highlight colour. */
    void hide();
    /** Close as its key would: cancelled when it offers Cancel, otherwise confirmed. */
    void close();
    /** Relabel OK until the next show. */
    void setConfirmText(const std::string &text);

    // Upstream's API, on our popup.
    /**
     * Shows an OK box with pages. OK, and closing the box as its key would,
     * first turn to the next page, which replaces the message while the box
     * stays open; the box closes and confirms only when no page follows.
     */
    void showPages(const std::string &message, const std::string &iconResRef,
                   std::function<bool()> nextPage, std::function<void()> onConfirm = {});
    /** Shows an OK box with a datapad's text, aligned left in the datapad font, until it closes. */
    void showDatapad(const std::string &message, std::function<void()> onConfirm);
    /** Replaces the message of the box shown, which stays open; its tokens are resolved. */
    void setMessage(const std::string &message);
    /** Shows the icon \p iconResRef names beside the message, in place of any icon shown. */
    void setIcon(const std::string &iconResRef);
    /** Sets the font the message is drawn in, from the next message laid out; the box's own font returns when it closes. */
    void setMessageFont(std::string baseFont);
    /**
     * The box shown gives way to another: one given a call for that makes
     * it; otherwise one offering Cancel is cancelled, as its question goes
     * unanswered, and an OK box closes without confirming.
     */
    void withdraw();
    /** Made in place of Cancel when the box shown gives way to another, until the next show (upstream). */
    void setOnWithdraw(std::function<void()> onWithdraw);
    /** Relabel Cancel until the next show (upstream). */
    void setCancelText(const std::string &text);
    /**
     * Places the box shown beside \p target, a control's extent on screen,
     * until the next show: right of it, centred on it from top to bottom, or
     * above it, flush with its left edge. Mid-screen places it as laid out
     * (upstream).
     */
    void placeBeside(PopupPlacement placement, const gui::Control::Extent &target);

    /**
     * Up to four stacked buttons, top to bottom, each running its action
     * after the popup closes. The death screen uses it. No choices: the
     * message alone, until hide().
     */
    struct Choice {
        std::string label;
        std::function<void()> action;
    };
    void showChoices(const std::string &message, std::vector<Choice> choices);

    bool isVisible() const { return _visible; }
    /** Changes with every show and hide: tells a caller whether what it put up is still what shows. */
    uint64_t serial() const { return _serial; }

protected:
    /** @param datapad whether the box is TSL's datapad box, on the datapad's layout */
    ConfirmPopup(Game &game, ServicesView &services, bool datapad) :
        GameGUI(game, services),
        _datapad(datapad) {
        _resRef = guiResRef(datapad ? "datapad" : "confirm");
        // Each box, the tutorial window and the message box among them,
        // takes its OK and Cancel for itself.
        _ownGUI = true;
    }

private:
    uint64_t _serial {0};
    bool _datapad {false};
    /** Turns a box with pages to its next page; false when none follows. */
    std::function<bool()> _nextPage;
    /** Made when the box shown gives way to another; none to cancel it. */
    std::function<void()> _onWithdraw;
    /** Where the box shown is placed, and the extent on screen it is placed beside. */
    PopupPlacement _placement {PopupPlacement::MidScreen};
    gui::Control::Extent _placementTarget;
    /** The message and icon shown, as given. */
    std::string _message;
    std::string _iconResRef;
    /** The message's font and alignment as the box was loaded. */
    std::string _messageFont;
    gui::Control::TextAlign _messageAlign {gui::Control::TextAlign::CenterTop};
    struct Controls {
        std::shared_ptr<gui::Button> BTN_CANCEL;
        std::shared_ptr<gui::Button> BTN_OK;
        std::shared_ptr<gui::ListBox> LB_MESSAGE;
    };

    Controls _controls;
    bool _visible {false};
    std::function<void()> _onConfirm;
    std::function<void()> _onCancel;
    std::function<void()> _onThird;
    std::function<void()> _onFourth;
    std::shared_ptr<gui::Button> _thirdButton;
    std::shared_ptr<gui::Button> _fourthButton;
    gui::Control::Extent _fourChoicesRootExtent;
    std::string _okLabel;
    std::string _cancelLabel;
    gui::Control::Extent _trimmedRootExtent;
    gui::Control::Extent _choicesRootExtent;
    gui::Control::Extent _twoChoicesRootExtent;

    std::shared_ptr<gui::Control> _icon;
    gui::Control::Extent _messageExtent;
    int _iconSize {0};
    int _iconPadding {0};

    // Authored extents of what moves when a long message needs more room
    // (the panel is sized for about two lines), and the growth applied now.
    gui::Control::Extent _baseOk;
    gui::Control::Extent _baseCancel;
    gui::Control::Extent _baseThird;
    gui::Control::Extent _baseFourth;
    gui::Control::Extent _baseMessageList;
    int _growth {0};

    void applyGrowth(int growth);
    /** Moves the box beside its placement target; a mid-screen box stays as laid out. */
    void applyPlacement();
    void fitPanelForTwoButtons();
    int growthForMessageLines(size_t lines) const;

    void preload(gui::IGUI &gui) override;
    void onGUILoaded() override;
    void createThirdButton(int bottomInset);
    /** Draws the frame and the buttons' borders, and the message's and the buttons' text, in the given colours. */
    void applyColors(const PopupColors &colors);

    void bindControls() {
        _controls.BTN_CANCEL = findControl<gui::Button>("BTN_CANCEL");
        _controls.BTN_OK = findControl<gui::Button>("BTN_OK");
        _controls.LB_MESSAGE = findControl<gui::ListBox>("LB_MESSAGE");
    }
};

/**
 * TSL's datapad box: a message box on the datapad's layout, its frame drawn
 * over the datapad's background, which TSL shows a datapad's text in.
 */
class DatapadBox : public ConfirmPopup {
public:
    DatapadBox(Game &game, ServicesView &services) :
        ConfirmPopup(game, services, true) {}
};

} // namespace game

} // namespace reone
