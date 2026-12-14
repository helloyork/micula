#pragma once

#include "stack_layout.h"
#include "window.h"

namespace micula {

// A vertical list of visible rows. Attach a grip by calling BeginReorder from its OnPress.
struct SortableStack : Widget {
    SortableStack() { SetLayout(new Slots()); }

    std::function<void(std::size_t, std::size_t)> on_move;

    StackLayout &Stack() { return *static_cast<Slots *>(layout.get()); }

    std::size_t IndexOf(const Widget *item) const {
        const auto found = std::find_if(children.begin(), children.end(),
            [item](const auto &child) { return child.get() == item; });
        return static_cast<std::size_t>(found - children.begin());
    }

    void Move(std::size_t from, std::size_t to) {
        if (from == to || CurrentReorder()) return;
        MoveRow(from, to);
    }

    bool BeginReorder(Widget &grip, Widget &row, TouchDrag touch = TouchDrag::Handle) {
        const auto index = IndexOf(&row);
        if (!surface() || children.size() < 2 || index >= children.size() || !row.Holds(&grip)) return false;
        Reorder reorder{this, &row, index, {}};
        for (const auto &child : children) {
            if (!child->visible || child->AsLayer()) return false;
            reorder.centers.push_back((child->rect.top + child->rect.bottom) * 0.5f);
        }
        const auto listBox = surface()->DrawnBox(this);
        LocalDrag drag;
        drag.id = row.uid;
        drag.axis = DragAxis::Vertical;
        drag.touch = touch;
        drag.visual = &row;
        drag.lift = drag.relayout = true;
        drag.bounds = Rect(listBox.left, listBox.top + children.front()->rect.top,
                           Width(listBox), children.back()->rect.bottom - children.front()->rect.top);
        drag.valid = [this, item = &row, index, size = children.size()] {
            return children.size() == size && IndexOf(item) == index;
        };
        drag.data = std::move(reorder);
        return grip.ArmDrag(std::move(drag));
    }

    bool IsLifted(const Widget &row) const {
        const auto *w = surface();
        return w && w->LiftedWidget() == &row;
    }

    Widget *FrontChild() const override {
        if (!Animations() || (!layout->Gliding() && !(surface() && surface()->layoutDirty))) return nullptr;
        for (const auto &child : children)
            if (child->uid == raised_) return child.get();
        return nullptr;
    }

    void Tick(float dt) override {
        Widget::Tick(dt);
        if (!FrontChild()) raised_ = 0;
    }

    std::optional<LocalDrop> QueryDrop(const LocalDrag &drag, const DragPosition &position) override {
        const auto *reorder = std::any_cast<Reorder>(&drag.data);
        if (!reorder || reorder->list != this) return {};
        const auto box = surface()->DrawnBox(this);
        if (!Inside(box, position.pointer.x, position.pointer.y)) return {};
        const auto to = PreviewSlot(*reorder, position, *drag.bounds);
        const auto arranged = reorder->row->rect;
        const float gap = Stack().gaps ? Stack().spec.gap : 0.0f;
        float top = box.top + Stack().padY;
        for (std::size_t index = 0, placed = 0; placed < to; ++index) {
            if (index == reorder->from) continue;
            top += Height(children[index]->rect) + gap;
            ++placed;
        }
        const auto slot = Rect(box.left + arranged.left, top, Width(arranged), Height(arranged));
        return LocalDrop{to, slot, {(slot.left + slot.right) * 0.5f, (slot.top + slot.bottom) * 0.5f},
            [this, from = reorder->from, to](const auto &, const auto &final) {
                auto &row = *children[from];
                const auto origin = surface()->DrawnBox(this);
                row.drawn = Rect(final.preview.left - origin.left, final.preview.top - origin.top,
                                 Width(final.preview), Height(final.preview));
                row.placed = true;
                MoveRow(from, to);
            }};
    }

    void Paint(const Painter &p) override {
        const auto *reorder = CurrentReorder();
        const auto *position = surface() ? surface()->DragState() : nullptr;
        if (!reorder || position->phase != DragPhase::Dragging) return;
        const auto box = reorder->row->rect;
        p.StrokeRound(Rect(rect.left + box.left, rect.top + box.top, Width(box), Height(box)),
                      metric::kRadiusCard, p.pal->cardStroke);
    }

private:
    struct Reorder {
        SortableStack *list;
        Widget *row;
        std::size_t from;
        std::vector<float> centers;
    };

    const Reorder *CurrentReorder() const {
        const auto *source = surface() ? surface()->DragSource() : nullptr;
        const auto *reorder = source ? std::any_cast<Reorder>(&source->data) : nullptr;
        return reorder && reorder->list == this && reorder->centers.size() == children.size() &&
            reorder->from < children.size() && children[reorder->from].get() == reorder->row ? reorder : nullptr;
    }

    std::size_t PreviewSlot(const Reorder &reorder, const DragPosition &position, const RectF &bounds) const {
        if (position.preview.top <= bounds.top) return 0;
        if (position.preview.top >= bounds.bottom - Height(position.origin)) return children.size() - 1;
        const float center = (position.preview.top + position.preview.bottom) * 0.5f - surface()->DrawnBox(this).top;
        const auto &centers = reorder.centers;
        const auto nearest = std::min_element(centers.begin(), centers.end(), [center](float a, float b) {
            return std::fabs(a - center) < std::fabs(b - center);
        });
        return static_cast<std::size_t>(nearest - centers.begin());
    }

    struct Slots : StackLayout {
        Slots() { padX = 0; spec.gap = 4; }

        void Arrange(const Room &room, const RectF &box) override {
            auto *list = static_cast<SortableStack *>(host());
            const auto *reorder = list->CurrentReorder();
            const auto *position = list->surface() ? list->surface()->DragState() : nullptr;
            from = to = 0;
            if (reorder && position->phase == DragPhase::Dragging) {
                from = reorder->from;
                to = list->PreviewSlot(*reorder, *position, *list->surface()->DragSource()->bounds);
            }
            StackLayout::Arrange(room, box);
        }

    private:
        std::size_t from{}, to{};

        Widget *ArrangeChild(std::size_t index) const override {
            if (index == to) index = from;
            else if (index >= from && index < to) ++index;
            else if (index > to && index <= from) --index;
            return StackLayout::ArrangeChild(index);
        }
    };

    void MoveRow(std::size_t from, std::size_t to) {
        if (from >= children.size() || to >= children.size()) return;
        raised_ = children[from]->uid;
        auto first = children.begin();
        if (from < to) std::rotate(first + from, first + from + 1, first + to + 1);
        if (to < from) std::rotate(first + to, first + from, first + from + 1);
        InvalidateLayout();
        Invalidate();
        auto notify = on_move;
        if (from != to && notify) notify(from, to);
    }

    std::uint64_t raised_{};
};

}  // namespace micula
