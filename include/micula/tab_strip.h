#pragma once

#include "window.h"
#include <limits>

namespace micula {

struct TabItem {
    std::wstring title;
    Glyph icon;
    bool closable = false;
};

// A selector only. The application owns the pages and decides whether to honour requests.
struct TabStrip : Widget {
    float tabWidth = 180, minTabWidth = 92, tabHeight = 32;
    bool shrinkToFit = false;
    bool flushLeft = false;
    TextAlign titleAlign = TextAlign::Left;
    std::function<void(int)> onSelectionChanged;
    std::function<void()> onAddRequested;
    std::function<void(int)> onCloseRequested;
    // Providing a handler enables reordering. Mirror the move in the application's page list.
    std::function<void(int from, int to)> onReordered;
    int fixedPrefix = 0, fixedSuffix = 0;
    float fixedTabWidth = 0; // zero follows tabWidth, or 44 DIP in icon-only mode
    bool fixedIconOnly = false, keepFixedVisible = false;
    std::function<void(int, POINT)> onDetachRequested; // screen pixels

    int Count() const { return static_cast<int>(items_.size()); }
    int Selected() const { return selected_; }
    const TabItem &At(int index) const { return items_.at(index); }
    int AddTab(std::wstring title, Glyph icon = {}, bool closable = false) {
        ++revision_;
        const int at = MiddleEnd();
        items_.insert(items_.begin()+at,TabItem{std::move(title),icon,closable});
        if (selected_ >= at) ++selected_;
        if (selected_ < 0) selected_ = 0;
        Reveal(placed);
        Invalidate();
        return at;
    }
    void SetTab(int index, TabItem item) {
        items_.at(index) = std::move(item);
        ++revision_;
        Invalidate();
    }
    bool Select(int index) {
        if (index < 0 || index >= Count()) return false;
        const bool changed = index != selected_;
        selected_ = index;
        Reveal(placed);
        Invalidate();
        if (changed && onSelectionChanged) onSelectionChanged(index);
        return changed;
    }
    void RemoveTab(int index) {
        if (index < 0 || index >= Count()) return;
        const bool notify = index <= selected_;
        if (index < Prefix()) --fixedPrefix;
        else if (index >= MiddleEnd()) --fixedSuffix;
        ++revision_;
        items_.erase(items_.begin() + index);
        if (index < selected_ || selected_ == Count()) --selected_;
        down_ = {};
        Jump(Geometry().offset);
        Reveal(placed);
        Invalidate();
        if (notify && onSelectionChanged) onSelectionChanged(selected_);
    }
    micula::Want Measure(const Room &) const override {
        return { Axis::Fill(), Axis::Fixed((std::max)(26.f, tabHeight)) };
    }
    bool Focusable() const override { return Count() || onAddRequested; }
    void OnFocus() override { if (ShowFocusRing()) Reveal(placed); }
    bool TracksPointer() const override { return hover; }
    bool AcceptsMouseButton(MouseButton b) const override {
        return b == MouseButton::Left || b == MouseButton::Middle;
    }
    bool Covers(float x, float y) const override {
        if (x < coveredUntil_) return false;
        return (Reordering() && Inside(rect,x,y)) || Hit(x,y).part != Blank;
    }
    void OnPress(float x, float y, MouseButton button) override;
    std::optional<LocalDrop> QueryDrop(const LocalDrag &, const DragPosition &) override;
    void OnPressCanceled() override { down_ = {}; }
    void OnDoubleClick() override { OnClick(MouseButton::Left); }
    void OnClick(MouseButton b) override {
        const auto pt = Cursor();
        const auto hit = Hit(pt.x, pt.y);
        const auto down = down_;
        down_ = {};
        if (hit.part != down.part || hit.index != down.index) return;
        if (b == MouseButton::Middle || hit.part == Close) RequestClose(hit.index);
        else if (hit.part == Tab) Select(hit.index);
        else if (hit.part == Plus && onAddRequested) onAddRequested();
        else if (hit.part == Prev || hit.part == Next) Scroll(hit.part == Prev ? -1.f : 1.f);
    }
    bool OnWheel(float, float, float delta) override {
        if (!Geometry().overflow || !delta) return false;
        Scroll(-delta);
        return true;
    }
    bool OnHorizontalWheel(float x, float y, float delta) override { return OnWheel(x,y,-delta); }
    bool Pans() const override { return Geometry().overflow; }
    void PanMove(float dx, float) override {
        Jump(scroll_.value - dx);
        Invalidate();
    }
    void PanRelease(float vx, float) override {
        if (!Animations() || std::fabs(vx) < fling::kSlowest) return;
        const float speed = (std::min)(std::fabs(vx), fling::kFastest);
        flingFrom_ = scroll_.value;
        flingBy_ = -std::copysign(fling::Distance(speed),vx);
        flingTime_ = 0;
        flingDuration_ = fling::Duration(speed);
        Invalidate();
    }
    bool Animating() const override {
        return scroll_.Moving() || flingDuration_ > 0 || Widget::Animating();
    }
    void Tick(float dt) override;
    bool OnKey(WPARAM key) override {
        if (key == VK_INSERT && onAddRequested) { onAddRequested(); return true; }
        if (!Count()) return false;
        switch (key) {
        case VK_LEFT: Select((selected_ + Count() - 1) % Count()); break;
        case VK_RIGHT: Select((selected_ + 1) % Count()); break;
        case VK_HOME: Select(0); break;
        case VK_END: Select(Count() - 1); break;
        case VK_DELETE: RequestClose(selected_); break;
        default: return false;
        }
        return true;
    }
    int AccessibleType() const override { return UIA_TabControlTypeId; }
    int AccessibleItems() const override { return Count(); }
    bool AccessibleSelect(int i) override {
        if (!enabled || i < 0 || i >= Count()) return false;
        Select(i);
        return true;
    }
    bool AccessibleItem(int i, Item &out) const override {
        if (i < 0 || i >= Count()) return false;
        const auto g = Geometry();
        const auto box = VisibleCell(g,i);
        out = {At(i).title.c_str(), UIA_TabItemControlTypeId, i, i == selected_,box,Width(box)>0};
        return true;
    }
    Tip TipAt(float x, float y) const override {
        const auto h = Hit(x,y);
        if (h.part == Tab) return {At(h.index).title, VisibleCell(Geometry(),h.index), false};
        return {};
    }
    void Paint(const Painter &p) override;
    void OnGeometryChanged() override {
        if (previousWidth_ == Width(rect)) return;
        previousWidth_ = Width(rect);
        Reveal();
    }
    // stripLeft is the strip's origin in the panel parent's coordinates.
    void PaintPagePanel(const Painter &p, RectF page, float stripLeft,
                        unsigned edges = edge::kAll) const;

private:
    friend struct NavigationView;
    float coveredUntil_ = -(std::numeric_limits<float>::max)(); // a peeking pane covers a page-level strip
    float detachedUntil_ = 0.f; // caption tabs stay interactive above a covering pane
    float PaintJoinedPanel(const Painter &p, RectF page, float stripLeft, unsigned edges) const;
    std::vector<TabItem> items_;
    int selected_ = -1;
    unsigned revision_ = 0;
    motion::Track scroll_;
    float flingFrom_ = 0, flingBy_ = 0, flingTime_ = 0, flingDuration_ = 0;
    enum Part { Blank, Tab, Close, Plus, Prev, Next };
    struct Target { Part part = Blank; int index = -1; };
    Target down_;
    int Prefix() const { return std::clamp(fixedPrefix,0,Count()); }
    int MiddleEnd() const { return Count()-std::clamp(fixedSuffix,0,Count()-Prefix()); }
    struct Metrics {
        float start, width, end, offset, limit, pinnedWidth, viewportLeft, viewportRight;
        int begin, endIndex;
        bool overflow, sticky;
        bool Fixed(int i) const { return i < begin || i >= endIndex; }
        float MiddleLeft() const { return (sticky ? viewportLeft : start+begin*pinnedWidth)-offset; }
        float DragLeft() const { return (std::max)(viewportLeft,MiddleLeft()); }
        float DragRight() const {
            return (std::min)(viewportRight,MiddleLeft() + (endIndex-begin)*width);
        }
    };
    // Scroll the cells behind a clipped viewport. Arrow and add buttons stay stationary.
    Metrics Geometry() const {
        const float inset = flushLeft ? 0.f : 8.f;
        const float room = (std::max)(0.f, Width(rect) - inset - 8 - (onAddRequested ? 30 : 0));
        const float preferred = (std::max)(64.f, tabWidth);
        const float minimum = shrinkToFit ? std::clamp(minTabWidth,64.f,preferred) : preferred;
        const int begin = Prefix(), end = MiddleEnd(), middle = end-begin, fixed = Count()-middle;
        const float pin = fixedTabWidth > 0 ? (std::max)(36.f,fixedTabWidth)
                                           : (fixedIconOnly ? 44.f : preferred);
        const bool overflow = Count() > 1 && fixed*pin + middle*minimum > room;
        const float available = (std::max)(0.f, room - (overflow ? 56 : 0));
        // Keep a usable middle viewport. If even one middle cell cannot fit, scroll all groups.
        const bool sticky = keepFixedVisible && fixed && fixed*pin + (middle ? 64.f : 0.f) <= available;
        const float pins = (std::min)(pin,available);
        const float free = available - fixed*pins;
        const float width = (std::min)(sticky ? free : available,
            std::clamp(free / (std::max)(1,middle),minimum,preferred));
        const float start = rect.left + inset + (overflow && !sticky ? 28 : 0);
        const float total = fixed*pins + middle*width;
        const float limit = overflow ? (std::max)(0.f,total-available) : 0;
        const float offset = std::clamp(scroll_.value,0.f,limit);
        const float arrow = overflow && sticky ? 28.f : 0.f;
        const float right = start + (overflow ? available+2*arrow : total);
        return {start,width,right,offset,limit,pins,start+(sticky ? begin*pins+arrow : 0),
                right-(sticky ? (Count()-end)*pins+arrow : 0),begin,end,overflow,sticky};
    }
    void Jump(float at) {
        flingDuration_ = 0;
        scroll_.Set(std::clamp(at,0.f,Geometry().limit));
    }
    void Seek(float at, bool animate) {
        flingDuration_ = 0;
        if (animate && Animations()) scroll_.To(std::clamp(at,0.f,Geometry().limit));
        else Jump(at);
    }
    void Reveal(bool animate = false) {
        const auto g = Geometry();
        if (!g.overflow || selected_ < 0) return Jump(0);
        if (g.sticky && g.Fixed(selected_)) return Jump(g.offset);
        const auto r = Cell(g,selected_);
        Seek(g.offset + (std::min)(0.f,r.left-g.viewportLeft)
                      + (std::max)(0.f,r.right-g.viewportRight),animate);
    }
    float previousWidth_ = -1;
    void Scroll(float step) {
        const auto g = Geometry();
        Seek((scroll_.Moving() ? scroll_.to : g.offset) + step*g.width,true);
        Invalidate();
    }
    void RequestClose(int i) {
        if (i >= 0 && i < Count() && At(i).closable && onCloseRequested) onCloseRequested(i);
    }
    float CellTop() const { return rect.top + 1; }
    RectF Cell(const Metrics &g, int i) const {
        // Compute both sides from the same origin, even for fractional shrink-to-fit widths.
        float x = g.MiddleLeft(), width = g.width;
        int slot = i-g.begin;
        if (g.Fixed(i)) {
            width = g.pinnedWidth;
            const float offset = g.sticky ? 0.f : g.offset;
            if (i < g.begin) {
                x = g.start-offset;
                slot = i;
            } else {
                x = g.start+g.begin*width+(g.endIndex-g.begin)*g.width-offset;
                if (g.sticky) x = g.end-(Count()-g.endIndex)*width;
                slot = i-g.endIndex;
            }
        }
        return {x+slot*width,CellTop(),x+(slot+1)*width,rect.bottom};
    }
    RectF VisibleCell(const Metrics &g, int i) const {
        auto r = Cell(g,i);
        if (g.sticky && g.Fixed(i)) return r;
        r.left = std::clamp(r.left,g.viewportLeft,g.viewportRight);
        r.right = std::clamp(r.right,g.viewportLeft,g.viewportRight);
        return r;
    }
    template<class F> void VisibleSlots(const Metrics &g, F visit) const {
        auto range = [&](int first, int last, float width) {
            if (first == last || width <= 0) return;
            const float x = Cell(g,first).left;
            const int lo = (std::max)(0,int(std::floor((g.start-x)/width)));
            const int hi = (std::min)(last-first,int(std::ceil((g.end-x)/width)));
            for (int k=lo;k<hi;++k) if (Width(VisibleCell(g,first+k)) > 0) visit(first+k);
        };
        range(0,g.begin,g.pinnedWidth);
        range(g.begin,g.endIndex,g.width);
        range(g.endIndex,Count(),g.pinnedWidth);
    }
    bool ShowClose(const Metrics &g, int i) const {
        return At(i).closable && (!g.Fixed(i) || (!fixedIconOnly && g.pinnedWidth >= 64));
    }
    RectF ButtonBox(const Metrics &g, Part part, int i = -1) const {
        float x = part == Prev ? g.viewportLeft - 28 : g.viewportRight + 4;
        if (part == Plus)
            x = (std::min)(g.end + 4 + (g.overflow && !g.sticky ? 28.f : 0.f),rect.right - 24);
        if (part == Close) x = Cell(g,i).right - 29;
        const float y = (CellTop() + rect.bottom - 24) / 2;
        return {x, y, x+24, y+24};
    }
    Target Hit(float x, float y) const {
        if (!Inside(rect,x,y)) return {};
        const auto g = Geometry();
        if (onAddRequested && Inside(ButtonBox(g,Plus),x,y)) return {Plus};
        if (g.overflow) {
            if (Inside(ButtonBox(g,Prev),x,y)) return {Prev};
            if (Inside(ButtonBox(g,Next),x,y)) return {Next};
        }
        if (x < g.start || x >= g.end) return {};
        Target result;
        VisibleSlots(g,[&](int i) {
            if (Inside(VisibleCell(g,i),x,y))
                result = {ShowClose(g,i) && Inside(ButtonBox(g,Close,i),x,y) ? Close : Tab,i};
        });
        return result;
    }
    static void SelectedShape(const Painter &p, RectF r, bool flush);
    struct Reorder { int from; float grab; };
    bool Detaching(const DragPosition &pos) const {
        if (!onDetachRequested) return false;
        const auto box = surface()->DrawnBox(this);
        return pos.pointer.y < box.top-16 || pos.pointer.y > box.bottom+16 ||
               pos.pointer.x < box.left-16 || pos.pointer.x > box.right+16;
    }
    const Reorder *Reordering() const;
    int Destination(const Metrics &g, const Reorder &drag) const;
    void MoveTab(int from, int to);
};

inline void TabStrip::PaintPagePanel(const Painter &p, RectF page, float stripLeft,
                                    unsigned edges) const {
    PaintJoinedPanel(p,page,stripLeft,edges);
}

inline float TabStrip::PaintJoinedPanel(const Painter &p, RectF page, float stripLeft,
                                        unsigned edges) const {
    if (Width(page) <= 0 || Height(page) <= 0) return 0.f;
    const auto g = Geometry();
    const auto *drag = Reordering();
    int slot = selected_;
    if (drag) {
        const int to = Destination(g,*drag);
        if (slot == drag->from) slot = -1;
        else if (drag->from < slot && slot <= to) --slot;
        else if (to <= slot && slot < drag->from) ++slot;
    }
    const auto cell = slot < 0 ? RectF{} : VisibleCell(g,slot);
    const float dx = stripLeft - rect.left;
    constexpr float radius = metric::kRadiusCard;
    // Limit the corner to the gap between the moving edge and the selected
    // tab's reverse curves. The corner collapses while the tab spans the edge.
    const bool middle = g.sticky && slot >= 0 && !g.Fixed(slot);
    const float first = g.overflow ? dx+(middle ? g.viewportLeft : g.start) : stripLeft;
    const float last = g.overflow ? dx+(middle ? g.viewportRight : g.end) : page.right;
    const float start = (std::max)(first,cell.left+dx-6);
    const float end = (std::min)(last,cell.right+dx+6);
    const bool hasTab = Width(cell) > 0 && start < end;
    float corner = radius;
    if (hasTab && (detachedUntil_ > 0 || coveredUntil_ > rect.left))
        corner = std::clamp((std::max)(start-page.left,page.left-end),0.f,radius);
    else if (hasTab && flushLeft && slot == 0 && std::fabs(cell.left+dx-page.left) < 0.01f)
        corner = 0.f;
    const Corners corners(corner, edges & edge::kRight ? radius : 0.f,
                          edges == edge::kAll ? radius : 0.f, edges & edge::kBottom ? radius : 0.f);
    auto panel = [&](float left, float right, unsigned mask) {
        if (right <= left) return;
        p.PushClip({left,page.top,right,page.bottom});
        p.Panel(page,corners,p.pal->layerBg,p.pal->cardStroke,mask);
        p.PopClip();
    };
    if (!hasTab || end <= page.left || start >= page.right) {
        panel(page.left,page.right,edges);
    } else {
        panel(page.left,start,edges);
        panel((std::max)(page.left,start),(std::min)(page.right,end),edges & ~edge::kTop);
        panel(end,page.right,edges);
    }
    return corner;
}

inline void TabStrip::OnPress(float x, float y, MouseButton button) {
    Jump(Geometry().offset);
    down_ = Hit(x,y);
    const auto g = Geometry();
    if (down_.part != Tab || g.Fixed(down_.index) || button == MouseButton::Middle ||
        (!onDetachRequested && (!onReordered || g.endIndex-g.begin < 2))) return;
    LocalDrag drag;
    drag.axis = DragAxis::Horizontal;
    drag.touch = TouchDrag::Hold;
    const int index = down_.index;
    drag.data = Reorder{index,x - Cell(g,index).left};
    drag.valid = [this, version = revision_, prefix = fixedPrefix, suffix = fixedSuffix] {
        return (onReordered || onDetachRequested) && revision_ == version &&
               fixedPrefix == prefix && fixedSuffix == suffix;
    };
    if (onDetachRequested) {
        // A little vertical tolerance keeps an imprecise reorder from tearing off a page.
        drag.onUnhandledDrop = [this,index](const DragPosition &pos) {
            if (!Detaching(pos)) return;
            const auto *s = surface();
            POINT pt{std::lround(pos.pointer.x*s->scale()),std::lround(pos.pointer.y*s->scale())};
            if (ClientToScreen(s->hwnd,&pt)) onDetachRequested(index,pt);
        };
        const auto preview = [this,width=g.width](const DragPosition &pos) {
            return Detaching(pos) ? Rect(pos.pointer.x-width/2,pos.pointer.y-16,width,32) : RectF{};
        };
        drag.desktopOverlay = true;
        drag.desktopFeedbackBounds = preview;
        drag.feedback = [title=At(index).title,preview](const Painter &p,const DragPosition &pos) {
            auto box = preview(pos);
            if (Width(box) <= 0) return;
            p.FillRound(box,6,p.pal->flyoutBg);
            p.StrokeRound(box,6,p.pal->accent);
            box.left += 10;
            box.right -= 10;
            p.Text(title,box,p.font->body,p.pal->textPrimary);
        };
    }
    ArmDrag(std::move(drag));
}

inline const TabStrip::Reorder *TabStrip::Reordering() const {
    const auto *s = surface();
    const auto *drag = s ? s->DragSource() : nullptr;
    if (!drag || drag->visual != this || s->DragState()->phase != DragPhase::Dragging) return nullptr;
    const auto *move = std::any_cast<Reorder>(&drag->data);
    return move && drag->valid() ? move : nullptr;
}

inline int TabStrip::Destination(const Metrics &g, const Reorder &drag) const {
    if (!onReordered || g.width <= 0) return drag.from;
    const float x = Cursor().x - drag.grab - g.MiddleLeft();
    return std::clamp(g.begin+int(std::round(x/g.width)),g.begin,g.endIndex-1);
}

inline std::optional<LocalDrop> TabStrip::QueryDrop(const LocalDrag &source, const DragPosition &) {
    const auto *drag = Reordering();
    if (!drag || source.visual != this) return {};
    const auto g = Geometry();
    const auto at = Cursor();
    if (!onReordered || at.x < g.DragLeft() || at.x >= g.DragRight()) return {};
    const int to = Destination(g,*drag);
    const auto slot = Cell(g,to);
    const auto origin = surface()->OriginOf(this);
    const auto bounds = Rect(origin.x+slot.left,origin.y+slot.top,g.width,Height(slot));
    return LocalDrop{static_cast<std::uint64_t>(to),bounds,{bounds.left,bounds.top},
        [this,from=drag->from,to](const auto &,const auto &) { MoveTab(from,to); }};
}

inline void TabStrip::MoveTab(int from, int to) {
    if (from == to) return;
    auto item = std::move(items_[from]);
    items_.erase(items_.begin()+from);
    items_.insert(items_.begin()+to,std::move(item));
    ++revision_;
    if (selected_ == from) selected_ = to;
    else if (from < selected_ && selected_ <= to) --selected_;
    else if (to <= selected_ && selected_ < from) ++selected_;
    if (selected_ == to) Reveal(true);
    Invalidate();
    onReordered(from,to);
}

inline void TabStrip::Tick(float dt) {
    Widget::Tick(dt);
    const auto g = Geometry();
    if (Reordering() && g.overflow) {
        const auto pt = Cursor();
        if (!Inside(rect,pt.x,pt.y) ||
            (g.sticky && (pt.x < g.viewportLeft || pt.x >= g.viewportRight))) return;
        const float edge = (std::min)(32.f,(g.viewportRight-g.viewportLeft)*0.25f);
        if (edge <= 0) return;
        const float speed = std::clamp((pt.x-g.viewportRight+edge)/edge,0.f,1.f)
                          - std::clamp((g.viewportLeft+edge-pt.x)/edge,0.f,1.f);
        Jump(g.offset + dt*speed*600.f);
    } else if (flingDuration_ > 0) {
        flingTime_ += dt;
        const float t = (std::min)(1.f,flingTime_/flingDuration_);
        const float at = flingFrom_ + flingBy_*fling::Position(t);
        scroll_.Set(std::clamp(at,0.f,g.limit));
        if (!Animations() || t >= 1 || at <= 0 || at >= g.limit) flingDuration_ = 0;
    } else {
        scroll_.Step(dt,motion::kFast,motion::Decel);
    }
}

// One open contour. Fill closes along the page edge, stroke leaves the join open.
inline void TabStrip::SelectedShape(const Painter &p, RectF r, bool flush) {
    using Microsoft::WRL::ComPtr;
    ComPtr<ID2D1Factory> factory;
    p.rt->GetFactory(&factory);
    ComPtr<ID2D1PathGeometry> path;
    ComPtr<ID2D1GeometrySink> sink;
    if (FAILED(factory->CreatePathGeometry(&path)) || FAILED(path->Open(&sink))) return;
    // At the strip's outer clip, keep the full 1 DIP stroke inside like Painter::Panel.
    const float l=r.left+(flush ? 0.5f : 0.f), t=r.top, b=r.bottom, right=r.right;
    constexpr float k = 0.55228475f * 6;
    sink->BeginFigure({flush ? l : l-6,b},D2D1_FIGURE_BEGIN_FILLED);
    if (!flush) sink->AddBezier({{l-6+k,b},{l,b-6+k},{l,b-6}});
    sink->AddLine({l,t+6});
    sink->AddBezier({{l,t+6-k},{l+6-k,t},{l+6,t}});
    sink->AddLine({right-6,t});
    sink->AddBezier({{right-6+k,t},{right,t+6-k},{right,t+6}});
    sink->AddLine({right,b-6});
    sink->AddBezier({{right,b-6+k},{right+6-k,b},{right+6,b}});
    sink->EndFigure(D2D1_FIGURE_END_OPEN);
    if (FAILED(sink->Close())) return;
    p.rt->FillGeometry(path.Get(),p.Brush(p.pal->layerBg));
    p.rt->DrawGeometry(path.Get(),p.Brush(p.pal->cardStroke),1);
}

inline void TabStrip::Paint(const Painter &p) {
    if (Width(rect) <= 0 || Height(rect) <= 0) return;
    const auto g = Geometry();
    const auto &c = *p.pal;
    const auto pt = Cursor();
    const auto *drag = Reordering();
    const Target hot = hover && enabled && !drag ? Hit(pt.x,pt.y) : Target{};
    const auto fg = enabled ? c.textPrimary : c.textDisabled;
    auto clip = rect;
    clip.left = (std::max)(clip.left,coveredUntil_);
    if (clip.left >= clip.right) return;
    p.rt->PushAxisAlignedClip(clip,D2D1_ANTIALIAS_MODE_ALIASED);
    auto action = [&](Part part, Glyph icon, bool available, int i = -1, float shift = 0) {
        auto r = ButtonBox(g,part,i);
        r.left += shift;
        r.right += shift;
        if (available && hot.part == part && hot.index == i)
            p.FillRound(r,4,pressed ? c.cardStroke : c.controlBgHover);
        r.left += (24 - p.MeasureWidth(icon,p.font->iconSmall))/2;
        p.Text(icon,r,p.font->iconSmall,enabled && available ? fg : c.textDisabled);
    };
    if (g.overflow) {
        action(Prev,glyph::kChevronLeft,g.offset > 0);
        action(Next,glyph::kChevronRight,g.offset < g.limit);
    }
    if (onAddRequested) action(Plus,glyph::kAdd,true);
    if (g.overflow) p.PushClip({g.start,rect.top,g.end,rect.bottom});
    const auto middleClip = RectF{g.viewportLeft,rect.top,g.viewportRight,rect.bottom};
    if (hot.index >= 0 && hot.index != selected_) {
        if (g.sticky && !g.Fixed(hot.index)) p.PushClip(middleClip);
        p.FillRound(Cell(g,hot.index),6,c.subtleHover);
        if (g.sticky && !g.Fixed(hot.index)) p.PopClip();
    }
    auto paintTab = [&](int i, RectF r, bool lifted) {
        const auto &item = At(i);
        if (lifted) {
            p.FillRound(r,6,c.flyoutBg);
            p.StrokeRound(r,6,c.accent);
        } else if (i == selected_) {
            const bool flush = flushLeft && r.left == rect.left;
            SelectedShape(p,r,flush);
            const float left = flush ? r.left : r.left-6;
            const float right = (std::min)(detachedUntil_,r.right+6);
            if (right > left)
                p.Fill({left,r.bottom-1,right,r.bottom},c.cardStroke);
        }
        if (!drag && i > 0 && r.left > g.start && i != selected_ && i-1 != selected_ && hot.index != i && hot.index != i-1)
            p.Line(r.left,r.top+7,r.left,r.bottom-7,c.controlStroke);
        if (ShowFocusRing() && i == selected_)
            p.StrokeRound({r.left+3,r.top+1,r.right-3,r.bottom-2},5,fg,1.5f);
        if (g.Fixed(i) && fixedIconOnly && item.icon) {
            r.left += (Width(r)-p.MeasureWidth(item.icon,p.font->icon))/2;
            p.Text(item.icon,r,p.font->icon,enabled ? c.accent : fg);
            return;
        }
        const bool close = ShowClose(g,i);
        if (close) action(Close,glyph::kClose,bool(onCloseRequested),i,r.left-Cell(g,i).left);
        r.left += 10;
        r.right -= close ? 30.f : 10.f;
        const bool showIcon = item.icon && Width(r) >= 44;
        p.AlignTitle(r,titleAlign,item.title,p.font->body,showIcon ? 24.f : 0.f);
        if (showIcon) {
            p.Text(item.icon,r,p.font->icon,enabled ? c.accent : fg);
            r.left += 24;
        }
        if (Width(r)>0) p.Text(item.title,r,p.font->body,fg);
    };
    // Preview the insertion without changing the page model until a successful drop.
    const int to = drag ? Destination(g,*drag) : -1;
    VisibleSlots(g,[&](int slot) {
        if (slot == to) return;
        int i = slot;
        if (drag && drag->from <= slot && slot < to) ++i;
        if (drag && to < slot && slot <= drag->from) --i;
        if (g.sticky && g.overflow && !g.Fixed(slot)) p.PushClip(middleClip);
        paintTab(i,Cell(g,slot),false);
        if (g.sticky && g.overflow && !g.Fixed(slot)) p.PopClip();
    });
    // Keep the in-strip preview until the desktop preview takes over, including
    // the tolerance band just outside the strip. Fixed tabs still bound its motion.
    if (drag && g.DragRight() > g.DragLeft() &&
        !(surface()->DragSource()->desktopFeedbackBounds && Detaching(*surface()->DragState()))) {
        const float left = std::clamp(pt.x-drag->grab,g.DragLeft(),(std::max)(g.DragLeft(),g.DragRight()-g.width));
        p.PushClip({g.DragLeft(),rect.top,g.DragRight(),rect.bottom});
        paintTab(drag->from,{left,CellTop(),left+g.width,rect.bottom},true);
        p.PopClip();
    }
    if (g.overflow) p.PopClip();
    p.rt->PopAxisAlignedClip();
}

} // namespace micula
