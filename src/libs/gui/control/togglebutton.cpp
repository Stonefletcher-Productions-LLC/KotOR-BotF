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

#include "reone/gui/control/togglebutton.h"

#include <cmath>

#include "reone/graphics/renderbuffer.h"
#include "reone/graphics/texture.h"
#include "reone/resource/parser/gff/gui.h"
#include "reone/resource/provider/textures.h"
#include "reone/resource/di/services.h"

namespace reone {

namespace gui {

// A checkbox's box is 25 pixels square, at the button's left and two pixels
// below its middle; the text starts 30 pixels in.
static constexpr int kCheckBoxSize = 25;
static constexpr int kCheckBoxDrop = 2;
static constexpr int kCheckBoxTextInset = 30;

void ToggleButton::load(const resource::generated::GUI_BASECONTROL &gui, bool protoItem) {
    Button::load(gui, protoItem);
    if (protoItem) {
        // A list prototype keeps its on frames for rows that carry a state;
        // it starts off, since every row shares it.
        auto &proto = static_cast<const resource::generated::GUI_CONTROLS_PROTOITEM &>(gui);
        if (namesArt(proto.SELECTED)) {
            _onBorder = createBorder(proto.SELECTED);
        }
        if (namesArt(proto.HILIGHTSELECTED)) {
            _onHilight = createBorder(proto.HILIGHTSELECTED);
        }
    } else {
        auto &controlStruct = static_cast<const resource::generated::GUI_CONTROLS &>(gui);
        if (controlStruct.SELECTED) {
            _onBorder = createBorder(*controlStruct.SELECTED);
        }
        if (controlStruct.HILIGHTSELECTED) {
            _onHilight = createBorder(*controlStruct.HILIGHTSELECTED);
        }
        _on = controlStruct.ISSELECTED != 0;
        // Our checked-fill art: the fills of the four authored frames.
        auto texture = [this](const std::string &resRef) -> std::shared_ptr<graphics::Texture> {
            if (resRef.empty() || resRef == "0") {
                return nullptr;
            }
            return _resourceSvc.textures.get(resRef, graphics::TextureUsage::GUI);
        };
        _offFill = _border ? _border->fill : nullptr;
        _offHilightFill = _hilight ? _hilight->fill : nullptr;
        if (controlStruct.SELECTED) {
            _onFill = texture(controlStruct.SELECTED->FILL);
        }
        if (controlStruct.HILIGHTSELECTED) {
            _onHilightFill = texture(controlStruct.HILIGHTSELECTED->FILL);
        }
    }
    scaleOwnFrames();
}

void ToggleButton::setPresentationScale(float frameLayoutScale, float textLayoutScale) {
    // A checkbox lays its text out beside the box, so the box must be sized
    // before the text is broken into lines.
    _layoutScale = frameLayoutScale;
    Button::setPresentationScale(frameLayoutScale, textLayoutScale);
}

void ToggleButton::showAsCheckBox(const glm::vec3 &color, const glm::vec3 &hilightColor) {
    _checkBox = true;
    for (auto *border : {&_border, &_onBorder}) {
        if (*border) {
            (*border)->color = color;
        }
    }
    for (auto *border : {&_hilight, &_onHilight}) {
        if (*border) {
            (*border)->color = hilightColor;
        }
    }
    _text.color = color;
    setSelectedTextColor(hilightColor);
    updateTextLines();
}

Control::Extent ToggleButton::borderExtent() const {
    if (!_checkBox) {
        return Button::borderExtent();
    }
    const int size = static_cast<int>(std::lround(kCheckBoxSize * _layoutScale));
    const int drop = static_cast<int>(std::lround(kCheckBoxDrop * _layoutScale));
    return Extent(_extent.left, _extent.top + (_extent.height - size) / 2 + drop, size, size);
}

Control::Extent ToggleButton::textExtent() const {
    if (!_checkBox) {
        return Button::textExtent();
    }
    const int inset = static_cast<int>(std::lround(kCheckBoxTextInset * _layoutScale));
    return Extent(_extent.left + inset, _extent.top, _extent.width - inset, _extent.height);
}

void ToggleButton::scaleOwnFrames() {
    if (_onBorder && _border) {
        _onBorder->dimension = _border->dimension;
        _onBorder->innerOffset = _border->innerOffset;
        _onBorder->innerOffsetY = _border->innerOffsetY;
    }
    if (_onHilight && _hilight) {
        _onHilight->dimension = _hilight->dimension;
        _onHilight->innerOffset = _hilight->innerOffset;
        _onHilight->innerOffsetY = _hilight->innerOffsetY;
    }
}

Control::Extent ToggleButton::innerExtent(const Extent &area) const {
    // A checkbox's frames are its box, which its text sits beside.
    if (_checkBox) {
        return area;
    }
    Extent inner = Button::innerExtent(area);
    for (const Border *frame : {_onBorder.get(), _onHilight.get()}) {
        if (frame) {
            inner = intersection(inner, borderInnerExtent(*frame, area));
        }
    }
    return inner;
}

const std::shared_ptr<Control::Border> &ToggleButton::shownBorder() const {
    return _on && _onBorder && !_showCheckedFill ? _onBorder : _border;
}

const std::shared_ptr<Control::Border> &ToggleButton::shownHilight() const {
    return _on && _onHilight && !_showCheckedFill ? _onHilight : _hilight;
}
const glm::vec3 &ToggleButton::getBorderColor() const {
    return _on && _onColor ? *_onColor : Button::getBorderColor();
}

void ToggleButton::toggle() {
    _on = !_on;
    applyCheckedFill();
}

void ToggleButton::setShowCheckedFill(bool show) {
    _showCheckedFill = show;
    applyCheckedFill();
}

void ToggleButton::copyCheckedFill(const ToggleButton &other) {
    _offFill = other._offFill;
    _offHilightFill = other._offHilightFill;
    _onFill = other._onFill;
    _onHilightFill = other._onHilightFill;
    setShowCheckedFill(other._showCheckedFill);
}

void ToggleButton::setCheckedFills(std::shared_ptr<graphics::Texture> off, std::shared_ptr<graphics::Texture> offHilight,
                                   std::shared_ptr<graphics::Texture> on, std::shared_ptr<graphics::Texture> onHilight) {
    _offFill = std::move(off);
    _offHilightFill = std::move(offHilight);
    _onFill = std::move(on);
    _onHilightFill = std::move(onHilight);
    if (_border) {
        _border->fill = _on && _showCheckedFill && _onFill ? _onFill : _offFill;
    }
    applyCheckedFill();
}

void ToggleButton::setOnTextColor(const glm::vec3 &color) {
    _offTextColor = _text.color;
    _onTextColor = color;
    _hasOnTextColor = true;
    setTextColor(_on ? _onTextColor : _offTextColor);
}

void ToggleButton::applyCheckedFill() {
    if (_hasOnTextColor) {
        setTextColor(_on ? _onTextColor : _offTextColor);
    }
    if (!_showCheckedFill || !_onFill) {
        return;
    }
    if (_border) {
        _border->fill = _on ? _onFill : _offFill;
    }
    if (_hilight) {
        auto fill = _on ? (_onHilightFill ? _onHilightFill : _onFill) : _offHilightFill;
        if (fill) {
            _hilight->fill = fill;
        }
    }
}

void ToggleButton::setOnColor(const glm::vec3 &color) {
    _onColor = color;
}

} // namespace gui

} // namespace reone
