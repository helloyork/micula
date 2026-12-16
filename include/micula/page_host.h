#pragma once

#include "stack_layout.h"
#include "view.h"
#include "window.h"

namespace micula {

enum class PageTransition { None, Fade, Entrance, Slide };

inline constexpr float kPageRise = 24.0f;

// A viewport for retained pages. Show selects a direct child; nullptr clears the viewport.
// A slide direction names the side the new page enters from, in viewport coordinates.
struct PageHost : View {
    inline static constexpr PointF FromLeft{ -1.0f, 0.0f };
    inline static constexpr PointF FromRight{ 1.0f, 0.0f };
    inline static constexpr PointF FromTop{ 0.0f, -1.0f };
    inline static constexpr PointF FromBottom{ 0.0f, 1.0f };

    PageHost() {
        auto *stack = new StackLayout();
        stack->padX = 0.0f;
        SetLayout(stack);
    }

    template <typename T> T *AddPage(T *page) {
        page->visible = false;
        return Add(page);
    }

    // The first page is shown immediately. Later switches default to a slide from the right.
    // Custom directions keep their angle and extend far enough to start outside the viewport.
    // A zero or non-finite direction requests an instant switch.
    bool Show(Widget *page, PageTransition effect = PageTransition::Slide, PointF from = FromRight);
    Widget *Current() const { return FindPage(current_); }
    micula::Want Measure(const Room &) const override { return { Axis::Fill(), Axis::Fill() }; }
    bool Clips() const override { return true; }
    bool Animating() const override { return running_ || View::Animating(); }
    float PaintOpacity() const override { return opacity * arrivalOpacity_; }
    PointF ChildVisualOffset(const Widget &child) const override;
    void Tick(float dt) override;
    void Paint(const Painter &p) override;

private:
    static constexpr float kSlideDuration = 0.30f;
    static constexpr float kArrivalStart = 0.12f;
    static constexpr float kDepartureEnd = 0.17f;

    // Progress starts quickly and settles over the remainder of the interval.
    static float Settle(float t) {
        constexpr float tail = 1.0f / 4096.0f;
        return (std::exp2(-12.0f * std::clamp(t, 0.0f, 1.0f)) - tail) / (1.0f - tail);
    }

    Widget *FindPage(int pageUid) const {
        if (pageUid != 0)
            for (const auto &child : children)
                if (child->uid == pageUid) return child.get();
        return nullptr;
    }
    PointF SlideDistance() const {
        float distance = from_.x == 0.0f ? Height(rect) / std::fabs(from_.y)
                                         : Width(rect) / std::fabs(from_.x);
        if (from_.y != 0.0f) distance = (std::min)(distance, Height(rect) / std::fabs(from_.y));
        return { distance * from_.x, distance * from_.y };
    }

    int current_ = 0;
    int departing_ = 0;
    PageTransition effect_ = PageTransition::None;
    PointF from_ = FromRight;
    PointF departureStart_{};
    float departureOpacity_ = 1.0f;
    float arrivalOpacity_ = 1.0f;
    float time_ = 0.0f;
    bool running_ = false;
};

inline bool PageHost::Show(Widget *page, PageTransition effect, PointF from) {
    if (page && std::none_of(children.begin(), children.end(),
                            [page](const auto &child) { return child.get() == page; })) return false;
    Widget *old = Current();
    if (old == page && (page || !running_)) return false;
    const int oldUid = old ? old->uid : 0;
    departureStart_ = old ? ChildVisualOffset(*old) : PointF{};
    departureOpacity_ = arrivalOpacity_;

    if (effect == PageTransition::Slide) {
        const float extent = (std::max)(std::fabs(from.x), std::fabs(from.y));
        if (extent > 0.0f && std::isfinite(from.x) && std::isfinite(from.y))
            from_ = { from.x / extent, from.y / extent };
        else
            effect = PageTransition::None;
    }

    effect_ = effect;
    running_ = old && old->placed && page && effect != PageTransition::None && Animations();
    departing_ = running_ && effect == PageTransition::Slide ? oldUid : 0;
    current_ = page ? page->uid : 0;
    time_ = 0.0f;
    arrivalOpacity_ = running_ && effect != PageTransition::Slide ? 0.0f : 1.0f;
    for (auto &child : children) child->visible = child.get() == page;
    if (page) UnplaceSubtree(page);
    InvalidateLayout();
    Invalidate();
    if (old) {
        if (Surface *s = surface()) {
            s->DragRemoving(old);
            if (auto *departed = FindPage(oldUid);
                departed && (departed->Holds(s->capture) || departed->Holds(s->panning))) {
                s->CancelCapture();
                if (!s->capture && s->hwnd && GetCapture() == s->hwnd) ReleaseCapture();
            }
            if (auto *departed = FindPage(oldUid); departed && departed->Holds(s->hovered))
                s->HoverTo(nullptr);
            if (auto *departed = FindPage(oldUid); departed && departed->Holds(s->focused))
                s->SetFocusTo(nullptr);
        }
    }
    return true;
}

inline PointF PageHost::ChildVisualOffset(const Widget &child) const {
    if (!running_ || child.uid != current_) return {};
    if (effect_ == PageTransition::Slide) {
        const auto distance = SlideDistance();
        const float remaining = Settle((time_ - kArrivalStart) / (kSlideDuration - kArrivalStart));
        return { distance.x * remaining, distance.y * remaining };
    }
    if (effect_ == PageTransition::Entrance) return { 0.0f, kPageRise * (1.0f - arrivalOpacity_) };
    return {};
}

inline void PageHost::Tick(float dt) {
    View::Tick(dt);
    if (!running_) return;
    const float duration = effect_ == PageTransition::Slide ? kSlideDuration : motion::kNormal;
    time_ += dt;
    running_ = Animations() && time_ < duration && Current();
    arrivalOpacity_ = running_ && effect_ != PageTransition::Slide ? motion::Decel(time_ / duration) : 1.0f;
    if (!running_) departing_ = 0;
}

inline void PageHost::Paint(const Painter &p) {
    Widget *old = FindPage(departing_);
    if (!old || time_ >= kDepartureEnd) return;
    const float t = time_ / kDepartureEnd;
    const float remaining = 1.0f - t;
    const float travel = Settle(1.0f - t);
    const auto distance = SlideDistance();
    // The old page is hidden from layout and input. Draw its last geometry under the new page.
    const auto transform = p.Save();
    p.PushClip(rect);
    PaintTree(p, old, transform._31 + rect.left + departureStart_.x - distance.x * travel,
              transform._32 + rect.top + departureStart_.y - distance.y * travel, nullptr, true,
              departureOpacity_ * remaining * remaining * remaining);
    p.PopClip();
    p.Restore(transform);
}

}  // namespace micula
