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

#include "reone/game/gui/ingame/options.h"

#include "reone/game/game.h"
#include "reone/game/types.h"
#include "reone/gui/control/button.h"
#include "reone/resource/parser/gff/gui.h"
#include "reone/resource/provider/gffs.h"
#include "reone/system/logutil.h"

using namespace reone::audio;
using namespace reone::graphics;
using namespace reone::gui;
using namespace reone::resource;

namespace reone {

namespace game {

static constexpr int kAuthoredPanelWidth = 640;

void OptionsMenu::onGUILoaded() {
    loadBackground(BackgroundType::Menu);
    bindControls();

    if (isTSL()) {
        fillK2SectionStrip(_controls.LBL_BAR1, _controls.LBL_BAR2);
        useK2ShellTitle(_controls.LBL_TITLE);
    }
    if (_controls.BTN_LOADGAME) {
        _controls.BTN_LOADGAME->setOnClick([this]() {
            _game.openSaveLoad(SaveLoadMode::LoadFromInGame);
        });
    }
    if (_controls.BTN_SAVEGAME) {
        _controls.BTN_SAVEGAME->setOnClick([this]() {
            _game.openSaveLoad(SaveLoadMode::Save);
        });
    }
    if (_inGame) {
        if (_controls.BTN_EXIT) {
            _controls.BTN_EXIT->setOnClick([this]() {
                _game.openInGame();
            });
        }
        // Exit Game asks, then leaves the game for the main menu. In co-op it
        // closes the session first: the host's guests are told it ended, and
        // a guest leaves the host's world.
        if (_controls.BTN_QUIT) {
            _controls.BTN_QUIT->setOnClick([this]() {
                _game.showConfirmPopup(
                    _services.resource.strings.getText(kExitGameQuestionStrRef),
                    [&game = _game]() {
                        // A guest's leave opens the main menu, which destroys
                        // this screen: nothing of it is used after.
                        game.endCoopSession();
                        if (game.currentScreen() != Game::Screen::MainMenu) {
                            game.requestEndGame();
                        }
                    });
            });
        }
        addCoopButton();
        addContentButton();
    } else {
        // The main menu's options screen (upstream's Game::openMainMenuOptions):
        // its back button returns to the title screen.
        for (const char *tag : {"BTN_BACK", "BTN_EXIT"}) {
            if (auto back = findControl<Button>(tag)) {
                back->setOnClick([this]() {
                    _game.closeMainMenuOptions();
                });
            }
        }
        addContentButton();
    }

    // The option pages open over this one; their Close comes back here.
    struct Page {
        std::shared_ptr<gui::Button> button;
        std::string panel;
    };
    const Page pages[] {
        {_controls.BTN_GAMEPLAY, guiResRef("optgameplay")},
        {_controls.BTN_FEEDBACK, guiResRef("optfeedback")},
        {_controls.BTN_AUTOPAUSE, guiResRef("optautopause")},
        {_controls.BTN_GRAPHICS, guiResRef("optgraphics")},
        {_controls.BTN_SOUND, guiResRef("optsound")}};
    for (const auto &page : pages) {
        if (!page.button) {
            continue;
        }
        std::string panel = page.panel;
        page.button->setOnClick([this, panel]() {
            _panels.open(panel);
        });
    }
}

void OptionsMenu::addContentButton() {
    // Content toggles (content_toggles.md): one more button in the column, a
    // copy of the last authored one. K1's Co-op sits in the bottom bar, so
    // Content takes the free row below Quit; K2's Co-op takes that row, so
    // Content goes one further.
    if (findControl<Button>("BTN_CONTENT")) {
        return;
    }
    auto gff = _presentationResources.gffs.get(_resRef, resource::ResType::Gui);
    if (!gff) {
        return;
    }
    auto parsed = resource::generated::parseGUI(*gff);
    auto byTag = [&](const char *tag) {
        return std::find_if(parsed.CONTROLS.begin(), parsed.CONTROLS.end(), [tag](const auto &c) { return c.TAG == tag; });
    };
    auto last = byTag("BTN_QUIT");
    auto above = byTag("BTN_SOUND");
    if (last == parsed.CONTROLS.end() || above == parsed.CONTROLS.end()) {
        return;
    }
    auto copy = *last;
    copy.TAG = "BTN_CONTENT";
    const int pitch = last->EXTENT.TOP - above->EXTENT.TOP;
    copy.EXTENT.TOP = last->EXTENT.TOP + (isTSL() ? 2 : 1) * pitch;
    const auto close = byTag("BTN_EXIT");
    if (!isTSL() && _inGame && _gui->authoredMenuCanvas().x > 0 && close != parsed.CONTROLS.end() &&
        copy.EXTENT.TOP + copy.EXTENT.HEIGHT > close->EXTENT.TOP) {
        // A taller Quit stack leaves no extra row. Put Content in the free
        // part of the footer between Co-op and Close.
        const int gapStart = parsed.EXTENT.WIDTH - close->EXTENT.LEFT;
        const int gapWidth = close->EXTENT.LEFT - gapStart;
        if (gapWidth > 0) {
            copy.EXTENT = close->EXTENT;
            copy.EXTENT.WIDTH = std::min(gapWidth, close->EXTENT.WIDTH);
            copy.EXTENT.LEFT = gapStart + (gapWidth - copy.EXTENT.WIDTH) / 2;
        }
    }
    auto control = _gui->newControl(gui::ControlType::Button, copy.TAG);
    if (!control) {
        return;
    }
    control->load(copy);
    auto button = std::shared_ptr<Button>(static_cast<Button *>(control.release()));
    _gui->addControlToFront(button, gui::IGUI::ControlCoordinates::Authored);
    button->setTextMessage("Content");
    button->setOnClick([this]() {
        _panels.open(guiResRef("optcontent"));
    });
}

void OptionsMenu::addCoopButton() {
    // Co-op (CO-OP_DESIGN.md, "Menus"): one more button in the column, a copy
    // of the last authored one a row further down (K1 and K2 layouts both
    // leave that row empty).
    if (auto existing = findControl<Button>("BTN_COOP")) {
        _coopButton = existing;
    } else {
        auto gff = _presentationResources.gffs.get(_resRef, resource::ResType::Gui);
        if (!gff) {
            return;
        }
        auto parsed = resource::generated::parseGUI(*gff);
        auto byTag = [&](const char *tag) {
            return std::find_if(parsed.CONTROLS.begin(), parsed.CONTROLS.end(), [tag](const auto &c) { return c.TAG == tag; });
        };
        auto last = byTag("BTN_QUIT");
        auto above = byTag("BTN_SOUND");
        if (last == parsed.CONTROLS.end() || above == parsed.CONTROLS.end()) {
            return;
        }
        auto copy = *last;
        copy.TAG = "BTN_COOP";
        copy.EXTENT.TOP = last->EXTENT.TOP + (last->EXTENT.TOP - above->EXTENT.TOP);
        auto close = byTag("BTN_EXIT");
        if (!isTSL() && close != parsed.CONTROLS.end()) {
            // K1's bottom bar holds one slot per side of the curve: mirror
            // Close across the panel's centre line, same size and row.
            copy = *close;
            copy.TAG = "BTN_COOP";
            const int width = std::max(kAuthoredPanelWidth, parsed.EXTENT.WIDTH);
            copy.EXTENT.LEFT = width - (close->EXTENT.LEFT + close->EXTENT.WIDTH);
        }
        auto control = _gui->newControl(gui::ControlType::Button, copy.TAG);
        if (!control) {
            return;
        }
        control->load(copy);
        _coopButton = std::shared_ptr<Button>(static_cast<Button *>(control.release()));
        _gui->addControlToFront(_coopButton, gui::IGUI::ControlCoordinates::Authored);
        if (!isTSL() && _controls.BTN_EXIT) {
            // Same frame, fill and hover art as the Close button beside it.
            // Close's dark slot is painted into the panel art; the slot at
            // Co-op's place has none, so give the button its own fill in
            // near-black.
            auto border = _controls.BTN_EXIT->borderOrNull() ? _controls.BTN_EXIT->border() : Control::Border();
            _coopButton->setBorder(std::move(border));
            _coopButton->setBorderFill("blackfill");
            if (_controls.BTN_EXIT->hilightOrNull()) {
                _coopButton->setHilight(_controls.BTN_EXIT->hilight());
            }
        }
    }
    _coopButton->setTextMessage("Co-op");
    _coopButton->setOnClick([this]() {
        openCoop();
    });
}

void OptionsMenu::openCoop() {
    if (!_coop) {
        auto menu = std::make_unique<CoopMenu>(_game, _services, CoopMenu::Place::InGame);
        try {
            menu->init();
        } catch (const std::exception &e) {
            warn(std::string("Co-op page did not load: ") + e.what());
            return;
        }
        _coop = std::move(menu);
    }
    _coop->open();
}

void OptionsMenu::closeCoop() {
    if (_coop) {
        _coop->close();
    }
}

bool OptionsMenu::handle(const input::Event &event) {
    if (_coop && _coop->isOpen()) {
        return _coop->handle(event);
    }
    if (_panels.isOpen()) {
        _panels.handle(event);
        return true;
    }
    if (!_inGame && event.type == input::EventType::KeyDown && event.key.code == input::KeyCode::Escape) {
        _game.closeMainMenuOptions();
        return true;
    }
    return GameGUI::handle(event);
}

void OptionsMenu::update(float dt) {
    if (_coop && _coop->isOpen()) {
        _coop->update(dt);
        return;
    }
    if (_panels.isOpen()) {
        _panels.update(dt);
        return;
    }
    GameGUI::update(dt);
}

void OptionsMenu::render() {
    if (_coop && _coop->isOpen()) {
        _coop->render();
        return;
    }
    if (_panels.isOpen()) {
        _panels.render();
        return;
    }
    GameGUI::render();
}

// The co-op menu's join box takes typing while it is open.
bool OptionsMenu::wantsTextInput() const {
    return _coop && _coop->wantsTextInput();
}

} // namespace game

} // namespace reone
