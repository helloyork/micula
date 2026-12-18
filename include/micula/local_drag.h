#pragma once

#include "platform.h"

#include <any>
#include <cstdint>
#include <functional>
#include <optional>

namespace micula {

struct Painter;
struct Widget;

enum class DragAxis { Free, Horizontal, Vertical };
enum class TouchDrag { Handle, Hold, Disabled };
enum class DragPhase { Prepared, Dragging };
enum class MouseButton { None, Left, Right, Middle, X1, X2 };

struct DragPosition {
    DragPhase phase = DragPhase::Prepared;
    PointF press{}, pointer{}, previewAnchor{};
    RectF origin{}, preview{};
    struct Target {
        std::uint64_t id{};
        RectF bounds{};
        PointF anchor{};
        bool accepted{};
    };
    std::optional<Target> target;
    // Physical screen pixels of the most recently presented desktop preview.
    std::optional<RECT> desktopPreview;
    MouseButton button = MouseButton::None;
};

struct LocalDrag {
    std::uint64_t id{};
    std::any data;
    DragAxis axis = DragAxis::Free;
    TouchDrag touch = TouchDrag::Disabled;
    float threshold = 6.0f;
    double holdSeconds = 0.4;
    // The visual rectangle is kept inside these surface coordinates when provided.
    std::optional<RectF> bounds;
    // Defaults to the capture widget. A handle can lift its entire parent card.
    Widget *visual = nullptr;
    bool lift = false;
    bool relayout = false;
    std::function<bool()> valid;
    std::function<void(const Painter &, const DragPosition &)> paint;
    bool desktopOverlay = false;
    float previewOpacity = 1.0f;
    // Draws indicators independently of the preview's opacity.
    std::function<void(const Painter &, const DragPosition &)> feedback;
    // With desktopOverlay enabled, moves feedback into its own overlay. Return its
    // full drawing bounds in the source window's DIPs, including strokes.
    std::function<RectF(const DragPosition &)> desktopFeedbackBounds;
    // Released without a drop target. Never called for cancellation or a rejected target.
    std::function<void(const DragPosition &)> onUnhandledDrop;
};

struct LocalDrop {
    std::uint64_t id{};
    RectF bounds{};
    PointF anchor{};
    // An empty callback describes a visible but rejected target.
    std::function<void(const LocalDrag &, const DragPosition &)> commit;
};

}  // namespace micula
