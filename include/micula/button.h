// Micula / button.h

#pragma once

#include "icon.h"   // `Icon`, and through it the `Painter` a button draws with

#include <algorithm>
#include <cmath>
#include <cwctype>
#include <functional>
#include <string>
#include <vector>

namespace micula {


enum class ButtonStyle {
    Accent,     // the one thing the page wants you to do. One per page, at most.
    Standard,   // everything else with a box around it
    Subtle,     // no box until hovered -- toolbar actions, "open log folder"
    Link,       // accent-coloured text, no box at all
};

namespace detail {
inline constexpr float kButtonIconGap = 6.0f;

// Centre the pair in the actual button, even when a stack stretches it past its preferred size.
inline RectF ButtonIconBox(RectF box, float iconWidth, float labelWidth) {
    const float groupWidth = iconWidth + kButtonIconGap + labelWidth;
    const float left = box.left + (std::max)(0.0f, (Width(box) - groupWidth) * 0.5f);
    return {left, box.top, (std::min)(left + iconWidth, box.right), box.bottom};
}
} // namespace detail

struct Button : Widget {
    std::wstring label;
    Icon         glyph;              // optional, drawn left
    // Left-aligned rather than centred. For a navigation list, where the labels are
    // different lengths and centring each one in its own row makes the column look
    // ragged -- Windows' own Settings left-aligns them against the icon.
    bool         leftAlign = false;
    ButtonStyle  style = ButtonStyle::Standard;
    std::function<void()> onClick;

    Button(std::wstring text, ButtonStyle s, std::function<void()> f)
        : label(std::move(text)), style(s), onClick(std::move(f)) {}

    bool Focusable() const override { return true; }
    bool HandCursor() const override { return style == ButtonStyle::Link; }
    void OnClick() override { if (enabled && onClick) onClick(); }

    // The same forwarding a card does: only a set that is moving asks for frames. See `Card`.
    bool Animating() const override { return glyph.AnimationWanted() || Widget::Animating(); }

    // As wide as its label and Fluent's 12-DIP side padding, and never narrower than the 100-DIP
    // minimum that keeps a row of buttons even; one control tall.
    micula::Want Measure(const Room &room) const override {
        return micula::Want(Axis::Content(PreferredWidth(room.fonts, room.spec->controlH)),
                            Axis::Fixed(room.spec->controlH));
    }

    // What it is to a screen reader: the label, and a button. Invoke lands on OnActivate, which is
    // OnClick -- see the UIA section of window.h.
    //
    // Null rather than an empty string when there is no label. That is what Widget::AccessibleName
    // asks for, and an icon-only button is exactly that case: it has no name of its own, and a page
    // gives it one by setting `accessibleName` -- Widget::AccessibleLabel already prefers that to
    // this. A second `accessibleName` field here would have shadowed the base one, and a name set
    // through a Widget* (or read through AccessibleLabel) would have gone missing.
    const wchar_t *AccessibleName() const override { return label.empty() ? nullptr : label.c_str(); }
    int AccessibleType() const override { return UIA_ButtonControlTypeId; }
    bool AccessibleActionable() const override { return true; }

    void Paint(const Painter &p) override {
        const Palette &c = *p.pal;
        D2D1_COLOR_F fg = enabled ? c.textPrimary : c.textDisabled;

        // **A button does not move.** The first version of this shrank it by 2% on press,
        // on the strength of PointerDownThemeAnimation -- which is real, and belongs to
        // ListViewItem and GridViewItem, not to Button. WinUI's Button template changes
        // exactly one thing over time, its background, and changes it with a
        // BrushTransition; the border and the label are setters. A button that shrinks
        // under the pointer is a button from another platform.
        const D2D1_RECT_F box = rect;

        if (style == ButtonStyle::Accent) {
            // Off, this is not the standard button's grey: the accent keeps a disabled pair of
            // its own, and using the plain control's colours is what made a page's one primary
            // action read as "not the accent button" rather than as "this accent button is off".
            const D2D1_COLOR_F bg =
                !enabled ? c.accentDisabled
                         : Mix(Mix(c.accent, c.accentHover, hoverT), c.accentPressed, pressT);
            p.FillRound(box, metric::kRadiusControl, bg);
            fg = enabled ? c.accentText : c.accentTextDisabled;
        } else if (style == ButtonStyle::Standard) {
            const D2D1_COLOR_F bg =
                !enabled ? c.controlBg
                         : Mix(Mix(c.controlBg, c.controlBgHover, hoverT),
                               c.controlBgPressed, pressT);
            p.FillRound(box, metric::kRadiusControl, bg);
            p.StrokeRound(box, metric::kRadiusControl, c.controlStroke);
            // Fluent's controls have a darker line along the bottom edge only. It is
            // one pixel and it is most of what makes a rectangle read as a button
            // rather than as a box; without it the standard button looks flat next to
            // Windows' own. It goes as the button is pressed, which is what the real
            // one does -- a pressed control is level with the page, not raised over it.
            if (enabled && pressT < 1.0f)
                p.Line(box.left + metric::kRadiusControl, box.bottom - 0.5f,
                       box.right - metric::kRadiusControl, box.bottom - 0.5f,
                       Fade(c.controlStrokeBottom, 1.0f - pressT));
        } else if (style == ButtonStyle::Subtle) {
            // Nothing at all at rest, so the fill fades in from transparent rather than
            // from a colour: its own alpha is what carries it. The press is the next step of
            // the same family -- `SubtleFillColorTertiary` -- rather than the control ramp's
            // white, which on a light page is a white wash on white. See `Palette::subtlePressed`.
            if (enabled && hoverT > 0.0f)
                p.FillRound(box, metric::kRadiusControl,
                            Fade(Mix(c.subtleHover, c.subtlePressed, pressT), hoverT));
        } else {
            fg = !enabled ? c.textDisabled : Mix(c.accent, Shade(c.accent, -0.15f), pressT);
        }

        if (ShowFocusRing()) {
            // Fluent's focus ring is two strokes: a thick one in the text colour and
            // a thin one in the background colour inside it, so it stays visible
            // whatever the button is filled with. One stroke in a single colour
            // disappears against the accent button, which is the button people tab
            // to first.
            const RectF outer = FocusRingBox(rect);
            const float radius = metric::kRadiusControl + rect.left - outer.left;
            p.StrokeRound(outer, radius, c.textPrimary, 2.0f);
            if (Width(outer) > 4.0f && Height(outer) > 4.0f) {
                const RectF inner = { outer.left + 2, outer.top + 2,
                                      outer.right - 2, outer.bottom - 2 };
                p.StrokeRound(inner, radius - 2, c.windowBg, 1.0f);
            }
        }

        D2D1_RECT_F text = box;
        if (!glyph.empty()) {
            if (label.empty()) {
                // An icon with nothing beside it is centred, the way a label with no icon is and
                // for the same reason: what has to land in the middle is the shape, not the box it
                // is drawn in. Measured rather than counted, because the two are not the same
                // width -- the whole point of an icon-only button is that it is as wide as it looks.
                const float gw = glyph.Width(*p.font, p.font->icon);
                const float gl = box.left + (Width(box) - gw) * 0.5f;
                glyph.Paint(p, { gl, box.top, gl + gw, box.bottom }, fg, p.font->icon);
            } else if (leftAlign) {
                glyph.Paint(p, {box.left + 12, box.top, box.left + 32, box.bottom}, fg, p.font->icon);
                text.left += 32;
            } else {
                const auto g = detail::ButtonIconBox(box, glyph.Width(*p.font, p.font->icon),
                                                     p.MeasureWidth(label, p.font->body));
                glyph.Paint(p, g, fg, p.font->icon);
                text.left = g.right + detail::kButtonIconGap;
                if (text.left >= text.right) return;
            }
        } else if (leftAlign) {
            text.left += 12.0f;
        } else {
            const float w = p.MeasureWidth(label, p.font->body);
            text.left += (std::max)(0.0f, (Width(text) - w) / 2);
        }
        p.Text(label, text, p.font->body, fg);
    }

    // **An icon-only button is a square**, and that is what `controlH` is here for: a button's height is
    // the page's control height, and a box as wide as the shape in it is what the comment in `Paint`
    // says an icon-only button is for. The padding and the minimum below are room for a word to sit in
    // and for a row of buttons to come out even, and one glyph in the middle of them is a wide empty
    // pill. The default is the height a page has unless it says otherwise -- what the dialog's own
    // arithmetic measures with, where there is no page to ask.
    float PreferredWidth(const Fonts *f, float controlH = metric::kControlH) const {
        if (label.empty() && !glyph.empty()) return controlH;
        const float prefix = glyph.empty() ? 0.0f : leftAlign ? 32.0f
            : glyph.Width(*f, f->icon) + detail::kButtonIconGap;
        return (std::max)(metric::kButtonMinW, f->Measure(f->body, label) + 24.0f + prefix);
    }
};

}  // namespace micula
