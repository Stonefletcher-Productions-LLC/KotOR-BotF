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

#pragma once

#include <optional>

#include "button.h"

namespace reone {

namespace gui {

class ToggleButton : public Button {
public:
    ToggleButton(
        IGUI &gui,
        scene::ISceneGraphs &sceneGraphs,
        graphics::GraphicsServices &graphicsSvc,
        resource::ResourceServices &resourceSvc) :
        Button(
            gui,
            ControlType::ToggleButton,
            sceneGraphs,
            graphicsSvc,
            resourceSvc) {
    }

    /**
     * Loads the button and the frames it shows while on: the SELECTED and
     * HILIGHTSELECTED borders.
     */
    void load(const resource::generated::GUI_BASECONTROL &gui, bool protoItem = false) override;

    using Button::setPresentationScale;
    void setPresentationScale(float frameLayoutScale, float textLayoutScale) override;

    const glm::vec3 &getBorderColor() const override;
    /**
     * The part the inner extents of its border, hilight and on frames share;
     * a checkbox's text, beside its box, takes the whole area.
     */
    Extent innerExtent(const Extent &area) const override;

    void toggle();
    /** Turns the button on or off; the checked fills follow (setShowCheckedFill). */
    void setOn(bool on) {
        if (_on != on) {
            toggle();
        }
    }

    bool isOn() const { return _on; }
    /** Whether the control carries checked art to show (SELECTED fill). */
    bool hasCheckedFill() const { return _onFill != nullptr; }

    void setOnColor(const glm::vec3 &color);
    /**
     * Label colour while on and not under the cursor, for art whose checked
     * fill would swallow the usual label colour. The colour the label has now
     * is the off colour.
     */
    void setOnTextColor(const glm::vec3 &color);

    /**
     * Show the authored check-box art: the SELECTED and HILIGHTSELECTED
     * fills while on, the BORDER and HILIGHT fills while off. Off by
     * default; screens whose toggles mark their state otherwise keep it off.
     */
    void setShowCheckedFill(bool show);
    /** Copy the checked art (and whether it shows) from another toggle. */
    void copyCheckedFill(const ToggleButton &other);
    /** Set the four fills a layout would author (BORDER, HILIGHT, SELECTED, HILIGHTSELECTED). */
    void setCheckedFills(std::shared_ptr<graphics::Texture> off, std::shared_ptr<graphics::Texture> offHilight,
                         std::shared_ptr<graphics::Texture> on, std::shared_ptr<graphics::Texture> onHilight);

    /**
     * The button is drawn as a checkbox: its borders in a box at its left and
     * its text beside the box, both in \p color, or in \p hilightColor while
     * the button is selected. All of it still takes clicks.
     */
    void showAsCheckBox(const glm::vec3 &color, const glm::vec3 &hilightColor);

    Extent borderExtent() const override;
    Extent textExtent() const override;

protected:
    const std::shared_ptr<Border> &shownBorder() const override;
    const std::shared_ptr<Border> &shownHilight() const override;

private:
    bool _on {false};
    bool _checkBox {false};
    /** How many screen pixels each authored pixel of the layout covers. */
    float _layoutScale {1.0f};
    std::optional<glm::vec3> _onColor;
    std::shared_ptr<Border> _onBorder;  /**< drawn while on, in place of the border */
    std::shared_ptr<Border> _onHilight; /**< drawn while on, in place of the hilight */

    // MERGE-NOTE: our opt-in checked-fill art (K1 HUD stealth toggle, options
    // panels) is kept beside upstream's on frames. While it is shown, the fills
    // govern and the on frames are not swapped in.
    bool _showCheckedFill {false};
    bool _hasOnTextColor {false};
    glm::vec3 _onTextColor {1.0f};
    glm::vec3 _offTextColor {1.0f};
    std::shared_ptr<graphics::Texture> _offFill;
    std::shared_ptr<graphics::Texture> _offHilightFill;
    std::shared_ptr<graphics::Texture> _onFill;
    std::shared_ptr<graphics::Texture> _onHilightFill;

    void applyCheckedFill();
    /** Gives the on frames the presentation scale, and the inner offsets, of the frames they replace. */
    void scaleOwnFrames() override;
};

} // namespace gui

} // namespace reone
