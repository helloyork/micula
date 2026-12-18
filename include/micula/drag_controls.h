// Micula / drag_controls.h
#pragma once

#include "window.h"

namespace micula {

struct DropZone : Widget {
    using Receive = std::function<bool(const DropEvent &, DropAction)>;

    std::wstring label;
    Receive onDrop;
    // Optional replacement for the default file/text filter and action selection.
    std::function<DropAction(const DropEvent &)> chooseAction;
    float height = 88.0f;

    explicit DropZone(std::wstring text, Receive receive)
        : label(std::move(text)), onDrop(std::move(receive)) {}

    bool AcceptsDrops() const override { return static_cast<bool>(onDrop); }
    DropAction OnDropOver(const DropEvent &event) override {
        auto choose = chooseAction;
        if (choose) return choose(event);
        if ((event.keyState & MK_SHIFT) || !AllowsDrop(event.allowed, DropAction::Copy))
            return DropAction::None;
        return event.data.HasFiles() || event.data.HasText() ? DropAction::Copy : DropAction::None;
    }
    void OnDropHoverChanged(bool inside) override { dragOver_ = inside; }
    bool OnDrop(const DropEvent &event, DropAction action) override {
        auto receive = onDrop;
        return receive && receive(event, action);
    }

    micula::Want Measure(const Room &) const override {
        return micula::Want(Axis::Fill(), Axis::Fixed(height));
    }
    const wchar_t *AccessibleName() const override { return label.c_str(); }
    void Paint(const Painter &p) override {
        const auto &c = *p.pal;
        const bool over = enabled && dragOver_;
        p.FillRound(rect, metric::kRadiusControl, over ? c.controlBgHover : c.controlBg);
        p.StrokeRound(rect, metric::kRadiusControl, over ? c.accent : c.controlStroke,
                      over ? 2.0f : 1.0f);
        p.TextWrappedCentred(label, rect, p.font->body, enabled ? c.textPrimary : c.textDisabled);
    }

private:
    bool dragOver_ = false;
};

struct DragHandle : Widget {
    using Prepare = std::function<std::optional<DragData>()>;

    std::wstring label;
    Prepare prepare;
    std::function<void(const DragResult &)> onFinished;
    DropAction allowed = DropAction::Copy;
    DropAction preferred = DropAction::None;

    explicit DragHandle(std::wstring text, Prepare makeData)
        : label(std::move(text)), prepare(std::move(makeData)) {}

    bool HandCursor() const override { return enabled && static_cast<bool>(prepare); }
    const wchar_t *AccessibleName() const override { return label.c_str(); }
    micula::Want Measure(const Room &room) const override {
        return micula::Want(Axis::Fill(), Axis::Fixed(room.spec->controlH));
    }
    void Paint(const Painter &p) override {
        const auto &c = *p.pal;
        const auto bg = enabled ? Mix(Mix(c.controlBg, c.controlBgHover, hoverT),
                                      c.controlBgPressed, pressT) : c.controlBg;
        p.FillRound(rect, metric::kRadiusControl, bg);
        p.StrokeRound(rect, metric::kRadiusControl, c.controlStroke);
        p.TextWrappedCentred(label, rect, p.font->body, enabled ? c.textPrimary : c.textDisabled);
    }

    void OnPress(float, float) override {
        ArmOleDrag({prepare, onFinished, allowed, preferred});
    }
};

}  // namespace micula
