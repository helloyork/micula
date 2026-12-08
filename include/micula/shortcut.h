#pragma once

#ifndef _WIN32
#error "Micula shortcut recording and global hotkeys are Windows-only; the Android backend does not support this header."
#else

#include "dialog.h"
#include "key_combination.h"

namespace micula {

inline constexpr float kCompactKeycapWidth = 100.f / 3.f;
inline constexpr float kCompactKeycapHeight = 30.f;
inline constexpr float kCompactKeycapPaddingY = 3.f;

inline float KeycapWidth(const Fonts &fonts, const std::wstring &label, bool large) {
    if (label == L"Win") return large ? 59.f : kCompactKeycapWidth;
    return (std::max)(large ? 52.f : kCompactKeycapWidth,
                      fonts.Measure(fonts.body, label) + (large ? 40.f : 16.f));
}

inline float KeycapWidth(const Fonts &fonts, const std::vector<std::wstring> &labels, bool large) {
    float width = 0;
    for (const auto &label : labels) width += KeycapWidth(fonts, label, large);
    if (!labels.empty()) width += float(labels.size() - 1) * (large ? 8.f : 4.f);
    return width;
}

inline D2D1_COLOR_F ShortcutWarningText(const Palette &palette) {
    return Rgb(palette.dark ? 0xFFCE73 : 0x805000);
}

inline void PaintKeycaps(const Painter &p, D2D1_RECT_F box, KeyCombination keys, bool large,
                         bool warning = false, bool enabled = true) {
    const auto labels = keys.Labels();
    const Palette &palette = *p.pal;
    const D2D1_COLOR_F bg = warning ? Rgb(palette.dark ? 0x3B2D13 : 0xFFF4CE)
                              : enabled ? palette.accent : palette.accentDisabled;
    const D2D1_COLOR_F fg = warning ? ShortcutWarningText(palette)
                              : enabled ? palette.accentText : palette.accentTextDisabled;
    float x = (box.left + box.right - KeycapWidth(*p.font, labels, large)) / 2;
    float halfHeight = large ? 25.5f : kCompactKeycapHeight / 2;
    float center = (box.top + box.bottom) / 2;
    for (size_t i = 0; i < labels.size(); ++i) {
        const auto &label = labels[i];
        float width = KeycapWidth(*p.font, label, large);
        D2D1_RECT_F cap{x, center - halfHeight, x + width, center + halfHeight};
        p.FillRound(cap, 5, bg);
        if (warning) p.StrokeRound(cap, 5, fg);
        if (i == 0 && (keys.modifiers & MOD_WIN)) {
            const float tile = large ? 7.f : 5.f;
            const float stride = tile + (large ? 2.f : 1.f);
            const float left = x + (width - tile - stride) / 2;
            const float top = center - (tile + stride) / 2;
            for (int row = 0; row < 2; ++row) {
                for (int column = 0; column < 2; ++column) {
                    const float l = left + column * stride;
                    const float t = top + row * stride;
                    p.Fill({l, t, l + tile, t + tile}, fg);
                }
            }
        } else {
            cap.left += (width - p.MeasureWidth(label, p.font->body)) / 2;
            p.Text(label, cap, p.font->body, fg);
        }
        x += width + (large ? 8.f : 4.f);
    }
}

// An empty diagnostic accepts the candidate. Applications can name the action
// that owns a binding, or use ProbeGlobalShortcut for desktop-wide bindings.
struct ShortcutRules {
    unsigned requireAnyModifier = 0;
    std::function<std::wstring(KeyCombination)> validate;
};

// A snapshot of RegisterHotKey availability. Skip the action's own registered
// combination in the caller. Registration at commit time is still authoritative.
inline std::wstring ProbeGlobalShortcut(KeyCombination keys) {
    if (!keys.Valid()) return L"Invalid shortcut.";
    HWND probe = CreateWindowExW(0, L"STATIC", L"", 0, 0, 0, 0, 0,
                                 HWND_MESSAGE, nullptr, nullptr, nullptr);
    if (!probe) return L"Could not check shortcut availability.";
    bool available = RegisterHotKey(probe, 1, keys.modifiers, keys.key) != FALSE;
    DWORD error = available ? ERROR_SUCCESS : GetLastError();
    if (available) UnregisterHotKey(probe, 1);
    DestroyWindow(probe);
    if (available) return {};
    if (error == ERROR_HOTKEY_ALREADY_REGISTERED) return L"This shortcut is already in use.";
    return L"Windows could not register this shortcut.";
}

struct ShortcutDialog : Dialog {
    KeyCombination candidate, defaults, preview;
    ShortcutRules rules;
    std::wstring diagnostic;
    Button *reset, *clear;
    std::function<void(KeyCombination)> onSave;

    struct Arrangement : DialogLayout {
        void Arrange(const Room &room, const D2D1_RECT_F &box) override {
            DialogLayout::Arrange(room, box);
            auto *d = static_cast<ShortcutDialog *>(host_);
            const float resetWidth = 40.f + room.fonts->Measure(room.fonts->body, d->reset->label);
            const float clearWidth = 40.f + room.fonts->Measure(room.fonts->body, d->clear->label);
            const float gap = 12.f;
            const float center = (d->frame.panel.left + d->frame.panel.right) / 2;
            const float x = center - (resetWidth + gap + clearWidth) / 2 + box.left - d->rect.left;
            const float y = d->frame.footer.top - d->rect.top + box.top - 48;
            d->reset->rect = {x, y, x + resetWidth, y + 32};
            const float clearLeft = x + resetWidth + gap;
            d->clear->rect = {clearLeft, y, clearLeft + clearWidth, y + 32};
        }
    };

    ShortcutDialog(KeyCombination current, KeyCombination defaultKeys,
                   std::function<void(KeyCombination)> save, ShortcutRules options = {})
        : Dialog(L"Shortcut", L"Press a key or key combination."), candidate(current),
          defaults(defaultKeys), preview(current), rules(std::move(options)), onSave(std::move(save)) {
        SetLayout(new Arrangement());
        reset = Add(new Button(L"Reset", ButtonStyle::Link, [this] { Select(defaults); }));
        clear = Add(new Button(L"Clear", ButtonStyle::Link, [this] { Select({}); }));
        reset->glyph = glyph::kRefresh;
        clear->glyph = glyph::kCancel;
        AddButton(L"Cancel", 0);
        AddButton(L"Save", 1, ButtonStyle::Accent);
        if (rules.requireAnyModifier) {
            body = L"Include at least one of these modifiers: ";
            auto labels = KeyCombination{rules.requireAnyModifier, 0}.Labels();
            for (size_t i = 0; i < labels.size(); ++i) {
                if (i) body += L", ";
                body += labels[i];
            }
        }
        buttons.back()->onClick = [this] {
            Select(candidate);
            if (diagnostic.empty()) Pick(1);
        };
        Select(current);
        onResult = [this](int result) { if (result == 1 && onSave) onSave(candidate); };
    }

    void Select(KeyCombination keys) {
        candidate = preview = keys;
        diagnostic.clear();
        if (keys.key || keys.modifiers) {
            if (!keys.Valid()) diagnostic = L"Choose a valid key.";
            else if (rules.requireAnyModifier && !(keys.modifiers & rules.requireAnyModifier))
                diagnostic = body;
            else if (rules.validate) diagnostic = rules.validate(keys);
        }
        buttons.back()->enabled = diagnostic.empty();
        InvalidateLayout();
        if (auto *window = surface()) window->Invalidate();
    }
    std::vector<Widget *> FocusRing() override { return {reset, clear, buttons[0], buttons[1]}; }
    D2D1_SIZE_F PanelSize(const Fonts &fonts, const Spec &spec) const override {
        auto size = Dialog::PanelSize(fonts, spec);
        size.width = 546;
        size.height += 152 + (diagnostic.empty() ? 0 : fonts.WrappedHeight(fonts.body, diagnostic, size.width - 2*kPad) + 8);
        return size;
    }
    void Paint(const Painter &p) override {
        Dialog::Paint(p);
        D2D1_RECT_F area{frame.body.left,frame.body.bottom+12,frame.body.right,frame.footer.top-56};
        if (!diagnostic.empty()) {
            float height = p.font->WrappedHeight(p.font->body, diagnostic, Width(area));
            D2D1_RECT_F message{area.left, area.bottom-height, area.right, area.bottom};
            p.TextWrapped(diagnostic, message, p.font->body, ShortcutWarningText(*p.pal), false, true);
            area.bottom = message.top - 8;
        }
        p.FillRound(area, 6, p.pal->controlBg);
        PaintKeycaps(p, area, preview, true, preview.key && !diagnostic.empty());
    }
    bool ShortcutInput(UINT message, WPARAM key, LPARAM data) override {
        if (Leaving()) return false;
        if (message == WM_HOTKEY) {
            Select({LOWORD(data), HIWORD(data)});
            return true;
        }
        unsigned mods = 0;
        for (int vk : {VK_CONTROL,VK_MENU,VK_SHIFT,VK_LWIN,VK_RWIN})
            if (GetKeyState(vk) < 0) mods |= KeyCombination::Modifier(vk);
        unsigned modifier = KeyCombination::Modifier(static_cast<unsigned>(key));
        if (message == WM_KEYUP || message == WM_SYSKEYUP) {
            if (!preview.key) preview = mods ? KeyCombination{mods,0} : candidate;
            return modifier != 0;
        }
        if (message != WM_KEYDOWN && message != WM_SYSKEYDOWN)
            return message == WM_SYSCHAR || message == WM_CHAR;
        if (modifier) {
            preview = {mods | modifier,0};
            return true;
        }
        if (key == VK_TAB && (!mods || mods == MOD_SHIFT)) return false;
        if (!mods && (key == VK_ESCAPE || key == VK_RETURN || key == VK_SPACE)) return false;
        if (data & (1LL << 30)) return true;
        Select({mods,static_cast<unsigned>(key)});
        return true;
    }
};

struct ShortcutButton : Button {
    KeyCombination value;
    bool showEditIcon = true;

    explicit ShortcutButton(KeyCombination keys, std::function<void()> edit = {})
        : Button(L"Edit shortcut", ButtonStyle::Subtle, std::move(edit)), value(keys) {}

    void SetWarning(std::wstring message) {
        warning = std::move(message);
        if (auto *window = surface()) window->Invalidate();
    }
    const std::wstring &Warning() const { return warning; }
    bool Focusable() const override { return bool(onClick); }
    bool AccessibleActionable() const override { return bool(onClick); }
    int AccessibleType() const override {
        return onClick ? UIA_ButtonControlTypeId : UIA_TextControlTypeId;
    }
    const wchar_t *AccessibleName() const override {
        spoken = onClick ? label + L": " : L"";
        const auto labels = value.Labels();
        if (labels.empty()) spoken += L"No shortcut";
        for (size_t i = 0; i < labels.size(); ++i) {
            if (i) spoken += L" + ";
            spoken += labels[i];
        }
        if (!warning.empty()) spoken += L". " + warning;
        return spoken.c_str();
    }

    Tip TipAt(float x, float y) const override {
        if (warning.empty()) return Button::TipAt(x, y);
        return {warning, rect, false};
    }

    micula::Want Measure(const Room &room) const override {
        const float width = value.key ? KeycapWidth(*room.fonts, value.Labels(), false)
            : room.fonts->Measure(room.fonts->body, onClick ? label : L"No shortcut");
        const float height = value.key
            ? (std::max)(room.spec->controlH, kCompactKeycapHeight + 2 * kCompactKeycapPaddingY)
            : room.spec->controlH;
        return micula::Want(Axis::Content(width + 12.f + EditWidth()), Axis::Fixed(height));
    }

    void Paint(const Painter &p) override {
        const Palette &palette = *p.pal;
        if (onClick && enabled && hoverT > 0.f) {
            p.FillRound(rect, metric::kRadiusControl,
                        Fade(Mix(palette.subtleHover, palette.subtlePressed, pressT), hoverT));
            p.StrokeRound(rect, metric::kRadiusControl, Fade(palette.controlStroke, hoverT));
        }
        if (onClick && ShowFocusRing()) {
            D2D1_RECT_F outer{rect.left - 2, rect.top - 2, rect.right + 2, rect.bottom + 2};
            p.StrokeRound(outer, metric::kRadiusControl + 2, palette.textPrimary, 2.f);
            p.StrokeRound(rect, metric::kRadiusControl, palette.windowBg);
        }

        D2D1_RECT_F keys{rect.left + 6, rect.top, rect.right - 6 - EditWidth(), rect.bottom};
        const D2D1_COLOR_F text = enabled ? palette.textSecondary : palette.textDisabled;
        if (value.key) PaintKeycaps(p, keys, value, false, !warning.empty(), enabled);
        else {
            const std::wstring caption = onClick ? label : L"No shortcut";
            keys.left += (std::max)(0.f, (Width(keys) - p.MeasureWidth(caption, p.font->body)) / 2);
            p.Text(caption, keys, p.font->body, text);
        }

        if (EditWidth()) {
            const float glyphWidth = p.MeasureWidth(glyph::kEdit, p.font->iconSmall);
            const float left = keys.right + (EditWidth() - glyphWidth) / 2;
            p.Text(glyph::kEdit, {left, rect.top, rect.right, rect.bottom},
                   p.font->iconSmall, text);
        }
    }

private:
    float EditWidth() const { return onClick && showEditIcon ? 20.f : 0.f; }
    std::wstring warning;
    mutable std::wstring spoken;
};

}

#endif // _WIN32
