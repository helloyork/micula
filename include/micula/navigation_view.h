#pragma once

// The shell a navigation window is: a pane down the left, and one page at a time beside it.
//
// WinUI calls this NavigationView, and the pane in it is `SideNav` -- which stays a control: it is a
// column that selects, and it says which row was chosen. What this adds is the other half of that
// question, which is what a row *is*:
//
//     auto *nav = root->Add(new NavigationView());
//     nav->pane->style = PaneStyle::Peek;
//
//     auto *home = nav->AddPage({ glyph::kHome, L"Home" }, new ScrollView());
//     home->Add(new Heading(L"Home"));
//
// **A row and a page are one thing said twice**, so `AddPage` adds both in one call: a page nobody
// can reach is a page that is not there, and a row that leads nowhere is a row with nothing to show.
// A row that is not a page -- a heading, or a name that is only a name -- is `AddRow`.
//
// The shell owns the page host and the sidebar:
//
//     NavigationView     the shell: what the pane takes, and what is left for the page
//       PageHost        the viewport for the pages
//         View          a page and its own layout, or any other widget passed to AddPage
//       SideNav         the pane, drawn above the page area
//
// The pane supplies the direction for a slide.
//
// The pane's own two questions -- does it push the page or cover it, and how wide is it -- are the
// pane's, and this is the one place that acts on the answer: a pane that pushes is given the room it
// is *drawn* at, so the page follows it while it moves; a pane that covers is given the rail, and the
// page stays where it was. See `SideNav::Reserved` and `SideNav::Pushes`.

#include "side_nav.h"
#include "page_host.h"
#include "tab_strip.h"

#include <functional>
#include <string>
#include <vector>

namespace micula {

struct NavigationView;
enum class CaptionTabLayout { Fixed, Dynamic, Page };

// The shell's own layout: the page's box, and the pane's beside it.
//
// It has one thing to work out, and it is a question only the pane can answer -- how much room the
// pane is taking -- so the arrangement is a method of the shell's rather than arithmetic of the
// layout's: the layout is what asks for it, and `NavigationView::Tick` asks for the same placement
// once the pane has moved. See `Place`.
struct NavigationLayout : Layout {
    Want Measure(const Room &room) const override;
    void Arrange(const Room &room, const D2D1_RECT_F &box) override;
};

struct NavigationView : View {
    NavigationView();

    // The pane, and the rows in it. Its style, its width, its scrim and the rest are its own fields:
    // a shell that repeated them would be a second place to look for the same answer.
    SideNav *pane = nullptr;
    // The viewport that owns the pages.
    PageHost *content = nullptr;

    // A page puts its widgets in the page area. The shell's own children are its two, and the pane of
    // it is last for a reason that has nothing to do with the order a page builds in.
    template <typename T> T *Add(T *w) { return content->Add(w); }

    // A row and the page it shows, added together and hidden until it is the chosen one.
    template <typename T> T *AddPage(NavItem item, T *page) {
        item.header = false;
        rows.push_back({ std::move(item), page, false });
        SyncRows();
        content->AddPage(page);
        Show(pane->selected);
        return page;
    }
    // A row that shows nothing: a heading, or a name that is a name. It is a row of the pane like any
    // other -- it can be hovered, and it takes its place in the list -- and choosing it shows no page,
    // which is what a row with no page is.
    void AddRow(NavItem item) {
        rows.push_back({ std::move(item), nullptr, false });
        SyncRows();
    }
    // A row pinned to the bottom of the pane, where Settings lives. It is the last row that can be
    // chosen whatever order the pages were added in, which is the pane's own rule and the reason the
    // page is found by walking the rows rather than counted. See PageAt.
    void AddFooter(NavItem item) {
        rows.push_back({ std::move(item), nullptr, true });
        SyncRows();
    }
    template <typename T> T *AddFooter(NavItem item, T *page) {
        item.header = false;
        rows.push_back({ std::move(item), page, true });
        SyncRows();
        content->AddPage(page);
        Show(pane->selected);
        return page;
    }

    // Which page is showing. The pane's callback is what calls this, so a row chosen by the pointer,
    // the keyboard or the wheel all arrive here; `AddPage` calls it too, to put the first page up.
    void Show(int i);
    // The row that is chosen, and hence the page that is showing. The pane's, read here.
    int Selected() const { return pane->selected; }
    // Choose from outside -- a page's own button, or a state asked for on the command line -- and the
    // pages follow: the pane is told first, and shows its mark moving to the row it was given.
    bool Select(int i) { return pane->Select(i); }

    // The pane's rectangle and the page's, from the box the shell was arranged into. Called by the
    // arrangement, and again by `Tick` -- see there for why the second one is needed.
    void Place(const D2D1_RECT_F &box);
    void Tick(float dt) override;
    // Slide follows the pane's visual order, including footer rows.
    using Transition = PageTransition;
    Transition transition = Transition::Entrance;

    // **The page area is a surface rather than part of the window** -- WinUI's NavigationView content
    // is a layer over the backdrop: its top-left corner rounded and its other three square, tucked
    // under the title bar and flush with the other edges. The layer colour and a border inside the two
    // edges that face the rest of the window are what make it read as a surface, and the right and
    // bottom edges are the window's own -- where a line would double a boundary that is already there,
    // and where a translucent layer's border shows up darkest, the layer ending with nothing behind
    // the half-covered pixel. Off is the same shell on a flat background, which is what a window that
    // paints its own background has nothing for a translucent layer to be over.
    bool pageSurface = true;
    // Call after Window::SetCaptionContent. The window keeps ownership. A replacement
    // caption cannot be mistaken for the original, even if it reuses its address.
    // An optional direct page restricts the strip to that page, even if row indices change.
    bool BindCaptionTabs(TabStrip &tabs, Widget *page = nullptr, bool flushLeft = true) {
        auto *win = surface() ? surface()->AsWindow() : nullptr;
        if (!win || win->CaptionContent() != &tabs || (page && page->parent != content)) return false;
        captionTabsUid_ = tabs.uid;
        captionPageUid_ = page ? page->uid : 0;
        tabs.flushLeft = flushLeft;
        SyncCaptionTabs(true);
        InvalidateLayout();
        Invalidate();
        return true;
    }
    // Dynamic reserves the tallest caption above the pane even on pages without tabs.
    // Fixed shares one caption height. Page puts the strip beneath the ordinary title.
    void SetTabLayout(CaptionTabLayout mode) {
        SetTabLayout(mode,mode == CaptionTabLayout::Dynamic ? 48.f : kCaptionH);
    }
    void SetTabLayout(CaptionTabLayout mode, float height) {
        if (!std::isfinite(height)) return;
        tabLayout_ = mode;
        tabCaptionHeight_ = (std::max)(kCaptionH,height);
        ApplyTabLayout();
        InvalidateLayout();
        Invalidate();
    }
    void Paint(const Painter &p) override;

    // A row was chosen. The pages have already followed it; this is the page's own, for a row that is
    // something other than a page, or for a page that wants to know it is back.
    std::function<void(int)> onSelect;

private:
    int captionTabsUid_ = 0;
    int captionPageUid_ = 0;
    CaptionTabLayout tabLayout_ = CaptionTabLayout::Fixed;
    float tabCaptionHeight_ = 0; // preserve the window's own height until configured
    void ApplyTabLayout() {
        auto *tabs = CaptionTabs();
        if (!tabs || !tabCaptionHeight_) return;
        auto *win = surface()->AsWindow();
        win->SetCaptionContentBelow(tabLayout_ == CaptionTabLayout::Page);
        win->SetCaptionHeight(tabLayout_ == CaptionTabLayout::Dynamic && !tabs->visible
                              ? kCaptionH : tabCaptionHeight_);
    }
    void SyncCaptionTabs(bool binding = false) {
        auto *tabs = CaptionTabs();
        if (!tabs) return;
        const auto *page = content->Current();
        const bool show = !captionPageUid_ || (page && page->uid == captionPageUid_);
        if (tabs->visible == show) {
            if (binding) ApplyTabLayout();
            return;
        }
        if (!show) {
            auto *s = surface();
            if (tabs->Holds(s->capture)) {
                s->CancelCapture();
                if (s->hwnd && GetCapture() == s->hwnd) ReleaseCapture();
            }
            if (tabs->Holds(s->hovered)) s->HoverTo(nullptr);
            if (tabs->Holds(s->focused)) s->SetFocusTo(nullptr);
        }
        tabs->visible = show;
        ApplyTabLayout();
        InvalidateLayout();
        Invalidate();
    }
    TabStrip *CaptionTabs() const {
        if (!captionTabsUid_) return nullptr;
        auto *win = surface() ? surface()->AsWindow() : nullptr;
        auto *bar = win ? win->CaptionContent() : nullptr;
        return bar && bar->uid == captionTabsUid_ ? static_cast<TabStrip *>(bar) : nullptr;
    }
    // A row, and the page it shows. The pane's own two lists are built from these, so a row and its
    // page cannot come apart -- including the case that makes that worth saying: a footer row counts
    // *after* the rows above it, so a page's index is not the index it was added at.
    struct Row {
        NavItem item;
        Widget *page = nullptr;
        bool footer = false;
    };
    std::vector<Row> rows;
    void SyncRows();
    // The page the `i`-th row that can be chosen shows, or null.
    Widget *PageAt(int i) const;
    int shownRow_ = -1;
};

inline NavigationView::NavigationView() {
    SetLayout(new NavigationLayout());
    content = Widget::Add(new PageHost());
    pane = Widget::Add(new SideNav());
    // The pane's answer to a row being chosen, wherever the choice came from. The pages follow the
    // row here, and the page is told after: `AddPage` calls `Show` instead, because a page arriving
    // is not a row being chosen.
    pane->onSelect = [this](int i) {
        Show(i);
        if (onSelect) onSelect(i);
    };
}

inline void NavigationView::Paint(const Painter &p) {
    pane->overlayRadius_ = 0;
    pane->overlayPageTop_ = pane->OverlayTop();
    if (!pageSurface || !content) return;
    // Move only the painted outline. The viewport and its children keep
    // their layout, scroll position and input coordinates throughout a peek.
    const auto &r = content->rect;
    auto page = Rect(rect.left+r.left,rect.top+r.top,Width(r),Height(r));
    page.left += pane->BackdropOverlap();
    if (page.left >= page.right) return;
    pane->overlayPageTop_ = r.top;
    if (auto *tabs = CaptionTabs(); tabs && tabs->visible) {
        const auto box = surface()->DrawnBox(this);
        if (std::fabs(box.top + content->rect.top - tabs->rect.bottom) < 0.01f) {
            pane->overlayRadius_ = tabs->PaintJoinedPanel(p,page,rect.left+tabs->rect.left-box.left,
                                                         edge::kTop | edge::kLeft);
            return;
        }
    }
    // Behind the page and not around it: the layer *is* the page area's box, so what a page draws on it
    // starts at the frame's own edge. This node is painted before its children -- see PaintTree -- and
    // the pane is the last of them, so a pane over the page is over this too.
    pane->overlayRadius_ = metric::kRadiusCard;
    p.Panel(page, Corners(metric::kRadiusCard, 0.0f, 0.0f, 0.0f), p.pal->layerBg,
            p.pal->cardStroke, edge::kTop | edge::kLeft);
}

inline void NavigationView::Show(int i) {
    const PointF from = i >= shownRow_ ? PageHost::FromBottom : PageHost::FromTop;
    shownRow_ = i;
    content->Show(PageAt(i), transition, from);
    SyncCaptionTabs();
}

inline Widget *NavigationView::PageAt(int i) const {
    if (i < 0) return nullptr;
    for (bool footer : { false, true }) {
        for (const Row &row : rows) {
            if (row.footer != footer || row.item.header) continue;
            if (i-- == 0) return row.page;
        }
    }
    return nullptr;
}

inline void NavigationView::SyncRows() {
    pane->items.clear();
    pane->footer.clear();
    for (const Row &r : rows) (r.footer ? pane->footer : pane->items).push_back(r.item);
}

inline void NavigationView::Place(const D2D1_RECT_F &box) {
    // What the pane takes is the pane's own answer -- `Reserved`, which is also what its layout answers
    // `Measure` with -- so the room is not consulted, and a shell in the middle of a frame can ask it
    // without having one.
    const float paneW = pane->Reserved();
    // The page's box is what the pane *takes*, which is not always what it draws. A pane that pushes
    // takes the room it is drawn at, so the page follows it while it moves -- the pane is what is
    // moving, and a page gliding toward where the pane is going would be a page seen getting there
    // first. A pane that covers takes the rail and hangs over the page, so the page does not move
    // when a pane opens over it -- a page pushed around by a pointer that is only passing through
    // would be worse than one covered.
    //
    // A pane that has not ticked yet has not started moving either: it comes up at the width its state
    // asks for, so that is what the page is laid out around -- and a window's first arrangement runs
    // before its first tick, and `--dump` has no ticks at all.
    const bool pushes = pane->Pushes();
    const float taken = pushes ? (pane->primed ? pane->Width() : paneW) : paneW;
    auto *tabs = CaptionTabs();
    const bool below = tabs && surface()->AsWindow()->CaptionContentBelow();
    const float row = below && tabs->visible ? Height(tabs->rect) : 0.f;
    // The body already starts at the animated caption bottom. Only the pane
    // gets the difference, keeping its top and bottom fixed in client space.
    const float reserve = tabs && tabLayout_ == CaptionTabLayout::Dynamic
        ? (std::max)(0.f,tabCaptionHeight_ - surface()->AsWindow()->CaptionHeight()) : 0.f;
    content->rect = { box.left + taken, box.top + row, box.right, box.bottom };
    pane->rect = { box.left, box.top + reserve, box.left + paneW, box.bottom };
    pane->overlayInset_ = reserve;
    // A pushing pane's page follows it exactly, frame by frame, and so does the pane's own rectangle:
    // the width the pane animates is *inside* its box, and a box gliding toward the width it will
    // have is a page and a pane that agree a frame late. With the pane covering, the page's box does
    // not depend on the animation at all, and the glide is left to carry whatever else moved.
    if (pushes || below) {
        content->drawn = content->rect;
        content->placed = true;
    } else if (tabs) {
        content->drawn.top = content->rect.top;
        content->drawn.bottom = content->rect.bottom;
    }
    pane->drawn = pane->rect;
    pane->placed = true;
    if (tabs && tabs->visible) {
        // A covering pane leaves the page edge in place. A pushing pane moves both
        // surfaces together, including intermediate frames of the width animation.
        const float inset = tabs->flushLeft ? 0.f : metric::kRadiusCard;
        const float origin = surface()->DrawnBox(this).left;
        const float left = origin + content->rect.left + inset;
        tabs->coveredUntil_ = below && !pushes ? origin + pane->rect.left + pane->Width() : left;
        tabs->detachedUntil_ = !below && pageSurface && pane->BackdropOverlap() > 0
            ? origin + pane->rect.left + pane->Width() : 0.f;
        const float x = (std::min)(left,tabs->rect.right);
        if (tabs->rect.left != x) {
            tabs->drawn.left = tabs->rect.left = x;
            tabs->OnGeometryChanged();
        }
    }
}

inline void NavigationView::Tick(float dt) {
    // The pane's own tick is what moves its width, and this frame's arrangement has already run by the
    // time this does. Two things follow, and they are the same reason:
    //
    //   - the two boxes are placed here, because a box a frame behind the pane's edge is a box the pane
    //     is drawn over -- and a pane that pushes has no opaque surface of its own to hide behind;
    //   - the page area's contents are arranged again here with them. **The page's box moving is not
    //     the page's contents moving**: a card that fills the room it is in is a card whose width
    //     changed with the room, and a layout is arranged in the arrangement. Left to the frame's own,
    //     the page is laid out for the width the pane had a frame ago -- a margin that breathes while
    //     the pane moves, and contents that never catch up at all when nothing else marks the tree
    //     dirty: after the pane has retracted, a page still laid out for the room it had while it was
    //     open, which is a row of cards stopping two hundred DIPs short of the page's corner until
    //     something happens to scroll.
    //
    // It is the shell that does this rather than the pane, because the shell is the one that knows its
    // content follows another widget's animation. The pane goes on being a control that animates
    // itself, so a page that arranges one by hand gets a pane that works without knowing any of this.
    Widget::Tick(dt);
    const D2D1_RECT_F was = content->rect;
    Place({ 0.0f, 0.0f, micula::Width(rect), Height(rect) });
    // Only where the box moved: this runs every frame the shell ticks, which is every frame of any
    // animation anywhere in the window, and a page standing still is arranged once.
    if (!SameRect(was, content->rect)) {
        if (Surface *w = surface()) {
            micula::ArrangeSubtree(content, w->fonts);
            // **And placed, not glided.** A widget whose rectangle has moved is drawn on its way there,
            // which is what makes a card step down when something above it opens -- but a page
            // following a *moving* pane is not that. The glide closes a fraction of the gap per frame,
            // so a target that keeps moving leaves the page permanently several frames behind it, and
            // the page catching up at the end of the animation is a bounce rather than a move. The
            // page tracks the pane exactly, which is what it did before there was a tree at all: the
            // old page moved its cards by hand, one frame at a time, and glided none of them.
            micula::PlaceSubtree(content);
        }
    }
}

inline Want NavigationLayout::Measure(const Room &room) const {
    // The shell is as big as the window it is in. What the pane wants is the pane's own business, and
    // it is the arrangement below that acts on the answer.
    (void)room;
    return Want(Axis::Fill(), Axis::Fill());
}

inline void NavigationLayout::Arrange(const Room &room, const D2D1_RECT_F &box) {
    (void)room;
    static_cast<NavigationView *>(host_)->Place(box);
}

}  // namespace micula
