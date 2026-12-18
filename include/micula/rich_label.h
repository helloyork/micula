#pragma once

#include "text.h"
#include "text_run.h"

#include <vector>

namespace micula {

struct RichLabel : Label {
    using Label::Label;

    void SetRuns(std::vector<Run> runs) {
        runs_ = std::move(runs);
        InvalidateLayout();
        Invalidate();
    }

    micula::Want Measure(const Room &room) const override {
        if (runs_.empty() || text.empty() || (wrap && room.width <= 0.0f))
            return Label::Measure(room);
        const auto layout = MakeLayout(*room.fonts, wrap ? room.width : 100000.0f, 100000.0f);
        DWRITE_TEXT_METRICS metrics = {};
        if (!layout || FAILED(layout->GetMetrics(&metrics))) return Label::Measure(room);
        if (wrap) return micula::Want(Axis::Fill(), Axis::Content(metrics.height));
        return micula::Want(Axis::Content(metrics.width),
                            Axis::Fixed((std::max)(metrics.height, room.spec->labelH)));
    }

    void Paint(const Painter &p) override {
        if (runs_.empty()) {
            Label::Paint(p);
            return;
        }
        if (text.empty() || Width(rect) <= 0.0f || Height(rect) <= 0.0f) return;
        const auto layout = MakeLayout(*p.font, Width(rect), Height(rect), &p);
        if (!layout) {
            Label::Paint(p);
            return;
        }
        const auto fg = secondary ? p.pal->textSecondary : p.pal->textPrimary;
        p.rt->PushAxisAlignedClip(rect, D2D1_ANTIALIAS_MODE_ALIASED);
        p.rt->DrawTextLayout(D2D1::Point2F(rect.left, rect.top), layout.Get(), p.Brush(fg));
        p.rt->PopAxisAlignedClip();
    }

private:
    std::vector<Run> runs_;

    Microsoft::WRL::ComPtr<IDWriteTextLayout> MakeLayout(const Fonts &fonts, float width, float height,
                                                       const Painter *p = nullptr) const {
        auto layout = MakeTextLayout(fonts, width, height);
        if (!layout) return {};
        for (const Run &run : runs_) {
            if (run.len == 0 || run.at >= text.size()) continue;
            const DWRITE_TEXT_RANGE range = {
                static_cast<UINT32>(run.at),
                static_cast<UINT32>((std::min)(run.len, text.size() - run.at))
            };
            detail::ApplyRunFormat(layout.Get(), run, range);
            if (p && run.hasColor) {
                // The layout retains the brush for the duration of this paint.
                Microsoft::WRL::ComPtr<ID2D1SolidColorBrush> brush;
                if (SUCCEEDED(p->rt->CreateSolidColorBrush(run.color, brush.GetAddressOf())))
                    layout->SetDrawingEffect(brush.Get(), range);
            }
        }
        return layout;
    }
};

} // namespace micula
