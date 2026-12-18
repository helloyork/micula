// Micula / side_nav.h

#pragma once

#include "icon.h"   // `Icon`, and through it the `Painter` a pane draws with
#include "scroll_bar.h"
#include "window.h"
#include "glyphs.h"   // the hamburger beside the pane's label

#include <algorithm>
#include <cmath>
#include <cwctype>
#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace micula {


// One row of a navigation pane: an icon and a label, or -- with `header` -- the name of a
// group, which is drawn quieter and is not something to choose.
//
// An aggregate, so that a pane's contents are a list of literals:
//
//     pane->items = { { glyph::kSettings, L"General" }, NavItem::Heading(L"Pages"),
//                     { kIconCalendar, L"Schedule" } };
struct NavItem {
    Icon glyph;
    std::wstring label;
    bool header = false;

    static NavItem Heading(std::wstring text) {
        NavItem h;
        h.label = std::move(text);
        h.header = true;
        return h;
    }
};

// When the pane expands. Four shapes, and they differ in nothing but that: the drawing is
// the same one in all of them.
//
// `Fixed`   part of the layout, and it never moves
// `Toggle`  the button opens and closes it, and it stays where it was put
// `Peek`    resting the pointer on the rail opens the pane for as long as it is there, and the
//           button pins it open instead -- a pinned pane is a `Toggle` and the page makes room
// `Minimal` the rail alone: it never expands, so there is nothing to open and no button
//
// `Peek` is not WinUI: NavigationView has no such property, and Task Manager -- which is
// NavigationView -- does not open on hover either. It is Visual Studio's auto-hide tool
// window, and it is here because a rail that only ever shows icons is a rail whose labels
// are unreachable without deciding to. Off by default, like everything else here.
enum class PaneStyle { Fixed, Toggle, Peek, Minimal };

// The pane's own layout, and it places one thing: the bar.
//
// A pane's rows are not children -- forty rows is one control drawing forty rows, the way a
// drop-down's list is one widget -- so what is left for a layout here is the bar, and the numbers the
// bar is told, which are the pane's own geometry.
//
// It is also where the pane's *want* is answered, because `Widget::Measure` asks the layout of a
// widget that has one: what a pane asks the page for is the room its state needs, which is
// `Reserved`.
struct NavLayout : Layout {
    Want Measure(const Room &room) const override;
    void Arrange(const Room &room, const D2D1_RECT_F &box) override;
};

// The list of pages down the left of a window, the way Windows 11's own settings window has
// it. WinUI calls the whole thing NavigationView and what is here is its pane: the content
// stays the page's business, and switching to another one is what the callback is for.
//
// A control rather than something the window provides, because what a window does with it
// is the window's business -- a page of cards and a page of text want different things from
// the same pane, and the four styles above are four answers to one question rather than four
// controls.
//
// **It is a node, not a thing a layout is handed.** In the flat list a page had to mark it
// persistent, because choosing a page rebuilt the page and the rebuild would have taken the open
// state, the width half way through its animation, the hover and the accent bar's travel with it. A
// widget under a page that hides one child and shows another is not rebuilt at all, and nothing about
// the pane is the page's to keep in step.
//
// **What it asks for is the room its state needs** -- `Reserved`, which is what its own layout answers
// `Measure` with -- and whether the page makes room for it is not a setting: it follows from what the
// pane *is*, and from who asked for it. A pane that stays -- `Fixed`, `Toggle`, and a `Peek` the
// button pinned -- is part of the layout, and a page laid out around it is the whole point of it; a
// pane that comes and goes covers what it is over, and pushing the page around under a pointer that
// is only passing through would be worse than covering it. That is the whole of what a peek is: the
// same pane, with the room only for the shape a person asked for.
//
// **A pane that covers draws wider than the box it was arranged into**, and it is the one control
// here that does. Painting is never clipped, so it is drawn over the page; and `Covers` answers with
// the same box the drawing uses, so it is reached over the page as well -- a click on a pane hanging
// over the page belongs to the pane. What stands in for `z` is order: a page that wants the pane over
// its content puts the pane after the content, because children are painted in order and hit-tested
// in the reverse of it.
//
// WinUI's own pane is `Toggle` over a rail, which is `LeftCompact`, and it was here as a third
// axis for a while. It came out: a pane the user asked to open and which then covers the
// content is a pane nobody asked for, and WinUI earns that shape by choosing it *for you* in a
// window too narrow to give up the room. This library has no such mode, so there is nothing to
// choose between.
struct SideNav : Widget {
    // --- what it shows -----------------------------------------------------------
    std::vector<NavItem> items;    // headings and rows, top to bottom
    std::vector<NavItem> footer;   // rows pinned to the bottom, which is where Settings lives
    // Which row is chosen. Counts the rows that can be chosen and not the headings, and
    // carries on through the footer, so a heading may be added to `items` without the page's
    // own indices moving.
    int selected = 0;
    std::function<void(int)> onSelect;
    // The pane opened or closed, by its own button or by SetOpen. A page in Push mode lays
    // itself out again here; a page in Overlay mode has nothing to do.
    std::function<void(bool)> onToggle;

    // --- how it behaves ----------------------------------------------------------
    PaneStyle style = PaneStyle::Toggle;
    // Whether the width slides. Off, it arrives in one frame, which is what a pane that is
    // part of the layout wants and what Windows' own task manager does.
    bool animate = true;
    // Draw the button that opens and closes the pane, at the top of the rail. Off, the page
    // puts a button of its own somewhere and calls SetOpen.
    bool ownToggle = true;
    // Darken the page while an overlay pane is open, so that the pane reads as being over it.
    bool scrim = false;
    // For a pane directly over the window backdrop. Nested panes normally
    // keep the flyout fill so they don't erase their parent's background.
    bool useWindowBackdrop = false;
    // Whether Up and Down move the choice or only the focus ring. WinUI has the same switch
    // under the same name (NavigationView.SelectionFollowsFocus) and both answers have their
    // users: a pane whose pages are expensive to build does not want to build one on the way
    // past, and a pane whose pages are cheap wants the arrow keys to be the whole of it.
    bool followsFocus = true;

    // WinUI's CompactPaneLength and OpenPaneLength, and its row: 36 DIPs with 4 between rows,
    // which is what Windows 11's own panes are laid out on.
    float compactW = 48.0f;
    float openW    = 320.0f;
    float rowH     = 36.0f;
    static constexpr float kRowGap    = 4.0f;
    static constexpr float kGroupGap  = 16.0f;   // above a heading
    static constexpr float kToggle    = 36.0f;   // the button's square
    static constexpr float kTogglePad = 6.0f;    // and its inset from the pane's own edge
    static constexpr float kBottomPad = 8.0f;
    // Peek: how long the pointer has to *rest* on the rail before the pane opens. Crossing a
    // rail on the way to somewhere else is not asking for a pane, and without this every
    // crossing costs a 272-DIP animation. Closing has no such delay -- a pane that lingers
    // over the page after the pointer has left is in the way, and the animation is already
    // the time it takes to leave.
    float peekIn = 0.20f;

    // --- state -------------------------------------------------------------------
    // What the button and the page have asked for.
    bool open = false;
    // Peek's second reason to be open, which the pointer owns and a click does not.
    bool peeking = false;
    // Peek: the pointer has arrived and is resting, and the delay above has been counted
    // from then.
    ULONGLONG arrivedAt = 0;
    bool wasHover = false;
    // Peek, and the pane was closed by a click: the pointer is still on the rail, and opening
    // again at once is what makes the button look broken. It has to leave first.
    bool peekHeld = false;
    // Peek, and the page is still making room for the pane: it was pinned a moment ago and is on
    // its way back to the rail. Without it `Pushes()` follows `open`, which the click has already
    // cleared -- and the retraction then happens over a page that has closed up behind it, with a
    // flyout's fill and its shadow and a raised z, like a pane arriving rather than one leaving.
    // Set by the toggle and cleared in the frame the width reaches the rail, so the next hover is
    // a peek again: the pointer covers the page, the button does not. A style switched to Peek
    // while the pane is already open is the case that wants this to be written where the pane is
    // *closed* rather than where it is opened.
    bool peekPushes = false;
    // 0 is the rail, 1 is the pane at its full width, and what is between them is a pane
    // still arriving. A track rather than a follower: this is one move per decision, and the
    // two directions are different shapes -- a pane arriving settles, a pane leaving gets out
    // of the way. Same pair as the drop-down's lid, for the same reason.
    motion::Track wide;
    // The dim over the page, on its own clock. Its strength used to be a function of how far the pane
    // had grown past the rail -- full at 48 DIP of a 212-DIP move, which the pane's own 167 ms curve
    // covers in five milliseconds: the dim arrived in one frame and left in one, so there was nothing
    // to see. It is a smoke layer, and a smoke layer fades. See Tick.
    motion::Track dim;
    // Whether the pane is *over* the page: it is not pushing the page aside and it is asking to be
    // open. **The state, and not the width** -- the width is still on its way back to the rail when
    // the pointer has already left, and a dim that waited for that would be a dim outliving the pane
    // it is a dim of. The pane's paint asks the geometric question separately, because a surface and
    // its shadow must wait for the pane to be past the rail: see Paint.
    bool OverPage() const { return !Pushes() && Expanded(); }
    // The accent bar, which travels between rows rather than appearing under the new one. The
    // two edges a row apart while it moves is what makes it stretch across the gap and close
    // up on arrival, which is what examples/settings used to do by hand. Its edges are DIPs and
    // not places in the list -- see Tick: a place is not where a row is drawn.
    motion::Span bar;
    // How much of the mark's height is showing, 0.5 to 1. A mark whose row was off the pane is not
    // moved onto the new row: it is put there and grows from half its height, which is the motion
    // a move has after its unseen half -- see Tick.
    float barGrow = 1.0f;
    // The choice the mark was last aimed at. Whether it was showing when a move began is a
    // question asked once, when the target changes, and never again while it is on its way: a
    // mark that travels from the list to the pinned footer leaves the band on the way, and it is
    // over the pane the whole time.
    int aimed = -1;
    // Where the mark's row was drawn on the last frame. What it has moved by since then is what the
    // mark is carried by, whenever nobody has chosen anything -- see Tick.
    float barWant = 0.0f;
    // The row the mark is on: the target of the last move, which is where it has settled -- and
    // for as long as a move is in flight, the row it left. That row is what says which of the
    // pane's two lists the mark belongs to, and the list is what its clip follows, what the
    // scroll carries, and whether a move has a beginning to watch.
    int barFrom = -1;
    // Whether the move now in flight crosses from one list to the other. No single one of the
    // pane's clips holds a row in the list and a row in the pinned footer, so that one move is
    // drawn under the whole pane -- see Paint.
    bool barCross = false;
    // The first frame has nothing to animate *from*: a pane that comes up open is open, not
    // a pane growing out of the rail. Both the width and the bar are set rather than moved
    // on that frame, which is what this remembers.
    bool primed = false;
    // One hover fade per row that can be chosen, so that moving down a pane cross-fades
    // instead of swapping, and the button's own two.
    std::vector<float> hot;
    float toggleT = 0.0f, togglePressT = 0.0f;
    // The row the keyboard is on, when `followsFocus` is off: the ring moves on its own and
    // the choice waits for Enter.
    int ringRow = 0;
    // The row the pointer was last *on*, for a tip: a rail is one widget and the window cannot tell the
    // rows apart, so the pane says when the answer has changed -- see OnPointerMove.
    int tipRow = -1;
    // The arrow a press is holding down, -1 up and 1 down, and the timer that repeats it. See
    // OnPress: the same shape as ScrollBar's own, because it is the same gesture.
    Timer repeat;
    int   held = 0;
    // How far the rows have been scrolled, in DIPs, and where they are going. Followed rather
    // than stepped, the way the page's own scroll is: a wheel spun through several notches
    // retargets this several times inside one frame, and a curve with a duration would restart
    // that often. Nothing is snapped to a row at the end of it -- the range is the clamp's
    // business, and a range that leaves half a row at either end is a range that is wrong.
    float scrolled = 0.0f;
    float scrollTo = 0.0f;
    // **A throw, as `fling` wants it**: where the rows were when the hand let go, how far the throw is
    // worth, how long it takes, and how much of that has gone by. What the wheel and the arrows do not
    // have and a finger does. See `PanRelease`.
    float flingFrom = 0.0f, flingBy = 0.0f, flingFor = 0.0f, flingSpent = 0.0f;
    // How long the scroll takes to close most of its gap, in seconds.
    static constexpr float kGlide = 0.05f;
    // The pane's own scroll bar, for the wide pane: WinUI's NavigationView keeps its rows in a
    // ScrollViewer, and this is the bar every ScrollViewer has -- the same control the page uses and
    // the drop-down puts in its list. A *child* of the pane, so the tree paints it, hit-tests it and
    // ticks it, and last of the children, because it is painted over the rows it belongs to. Never
    // shown in the rail: there the arrows at the ends of the band are what moves the list, which is
    // what Windows' own compact pane has down its middle.
    ScrollBar *scrollBar = nullptr;
    // In from the pane's own edge, about where the rows' own pills stop: the bar is over the rows,
    // and one hanging off the edge would be over the page beside the pane.
    static constexpr float kBarPad = 4.0f;
    // The mark's pace. A step between two rows that touch keeps `Span`'s own, `kMarkSlide` -- and
    // `kMarkClose` is `Span`'s other, kept here because Tick works the trailing edge out from the
    // leading one. A way longer than a step is walked at `kMarkSpeed` instead, and no way at all
    // is given longer than `kMarkMost`: a move that would need longer than that is walked faster.
    // A stretch of `kMarkStretch` of a row is what the two edges are held apart by.
    static constexpr float kMarkSlide   = 0.05f;
    static constexpr float kMarkClose   = 0.028f;
    static constexpr float kMarkSpeed   = 1500.0f;
    static constexpr float kMarkMost    = 0.10f;
    static constexpr float kMarkStretch = 0.6f;
    // The selection the view has already been brought to. A page sets `selected` straight as
    // often as it chooses through Select, so which row the view owes a look at is remembered
    // rather than assumed.
    int seenSelected = -1;

    // The first look at itself, and there is nothing to animate *from* on it: a pane that comes up
    // open is open, not a pane growing out of the rail. Both the width and the mark are *set* rather
    // than moved, which is what this remembers.
    //
    // It is the placement that runs it and not a tick, because the first thing anything asks of a pane
    // is where it goes: a window's first arrangement, a `--dump` that has no ticks at all, and a frame
    // then all see the same pane instead of three widths.
    void Prime() {
        if (primed) return;
        wide.Set(Expanded() ? 1.0f : 0.0f);
        // And the mark with it: a pane that comes up with a choice already made comes up with its mark
        // on that choice, rather than one gliding down to it from the top of the list -- that move
        // belongs to somebody having chosen the row, and nobody has.
        aimed = selected;
        barFrom = selected;
        barWant = TopOf((float)selected);
        bar.Set(barWant);
        primed = true;
    }

    SideNav();

    // **The rows, one element each** -- which is what a pane is: a client reads "A long page, 2 of 5,
    // selected" rather than one pane with a name and nothing under it. A heading is an item too, since
    // a client has to be able to read the group it labels, and it is not a place a choice can be: the
    // difference is the index, which a heading does not have. See `Widget::AccessibleItems`.
    int AccessibleType() const override { return UIA_ListControlTypeId; }
    int AccessibleItems() const override {
        // **Its own copy of the rows, never the frame's.** A screen reader asks from the thread
        // UIAutomationCore made for it, and `Build` writes a member: a list shared with the frame would
        // be one the frame cleared and refilled under it, which is a crash rather than a wrong answer.
        // See `RowsInto`.
        std::vector<Row> local;
        RowsInto(local);
        return (int)local.size();
    }
    bool AccessibleItem(int i, Item &out) const override {
        std::vector<Row> local;
        RowsInto(local);
        if (i < 0 || i >= (int)local.size()) return false;
        const Row &r = local[i];
        if (!r.item) return false;
        out.name = r.item->label.c_str();
        out.type = r.item->header ? UIA_TextControlTypeId : UIA_ListItemControlTypeId;
        out.index = r.item->header ? -1 : r.index;
        out.selected = !r.item->header && r.index == selected;
        // The row's box in this widget's own space, which is the space its `rect` is in and the space the
        // element adds this widget's accumulated origin to. The right edge is the width the pane *draws* to
        // rather than the one the page has arranged it in: on a rail a row is 48 DIPs wide whatever room the
        // page made for the pane, and a row reported as wide as the room is a row over the page.
        out.box = { rect.left, r.top, rect.left + Width(), r.top + rowH };
        // A row the scroll has taken out of the band is a row a client is told about and cannot reach;
        // a footer row is never out of it, because the footer is what the band stops above.
        const D2D1_RECT_F band = Band();
        out.onscreen = r.pinned || (r.top + rowH > band.top && r.top < band.bottom);
        return true;
    }
    // Whether the pane is out. A pane that cannot be closed -- `Fixed`, or a rail that is only a rail
    // -- has nothing to open, and says so by having no such state at all.
    int AccessibleExpanded() const override {
        if (style == PaneStyle::Fixed) return -1;
        return open ? 1 : 0;
    }
    bool AccessibleWritable() const override { return true; }
    // **Choosing a row, which is what a click on it is**: the page's own `Select`, `onSelect` included.
    // The index is the page's own and not the row's place, which is what the item's `index` carries.
    bool AccessibleSelect(int index) override {
        if (index < 0 || index >= Selectable()) return false;
        Select(index);
        return true;
    }
    bool AccessibleSetExpanded(bool o) override {
        if (style == PaneStyle::Fixed || style == PaneStyle::Minimal) return false;
        SetOpen(o);
        return true;
    }

    // --- geometry ------------------------------------------------------------------
    struct Row {
        const NavItem *item = nullptr;
        float top = 0.0f;
        int index = -1;      // its place among the rows that can be chosen; -1 for a heading
        bool pinned = false; // a footer row: stacked from the bottom and never scrolled
    };
    // **The rows are worked out from the state that is current, into a list the caller owns.** A dozen
    // float adds, and both the item list and the rectangle change under them -- a pane that survives a
    // layout is handed a new `rect` by every one of them -- so they are never older than the question.
    // Which list they are written into is the caller's business because of *who* asks: a client of the
    // accessibility tree asks from a thread of its own, and a list it shared with `Build` would be one
    // the frame cleared and refilled while it was reading. Returns the height of the scrolling rows.
    float RowsInto(std::vector<Row> &out) const {
        out.clear();
        const D2D1_RECT_F band = Band();
        const float frac = wide.value;
        // The rows are laid out in their own coordinates -- zero at the top of the band, going
        // down -- and the offset is taken off the whole of them at once. Laid out in the pane's
        // coordinates instead, the offset would be inside the number the offset is measured
        // from, and the range that keeps the last row in view would move as it was used.
        float y = 0.0f;
        int index = 0;
        for (const NavItem &it : items) {
            // A heading is a label for a group of rows, and a rail of icons has no groups to
            // label: its gap and its own height go with the pane's width, so the icons close up
            // into one column as it collapses. WinUI's compact pane does the same, and the
            // alternative is the empty band this used to leave behind -- which reads as a bug in
            // the layout rather than as a group that is not being labelled.
            if (it.header) y += kGroupGap * frac;
            out.push_back({ &it, band.top - scrolled + y, it.header ? -1 : index++, false });
            y += it.header ? (rowH + kRowGap) * frac : (rowH + kRowGap);
        }
        // The footer is stacked from the band's bottom and is never scrolled, so it is outside the
        // range rather than part of it -- this is where the height stops.
        const float itemsH = y;
        // The footer is stacked up from the bottom, so that the two lists cannot push each
        // other around as one of them grows -- and so that it stands still while the rows above
        // it are scrolled past: it is where Settings lives. It begins a `kRowGap` below the band
        // rather than on the band's own edge, which is the gap `Band()` already keeps for it: a
        // list whose last row is cut off flush against Settings reads as one list with a gap
        // missing out of the middle of it, and the second footer row is what made that obvious.
        float fy = band.bottom + kRowGap;
        for (const NavItem &it : footer) {
            out.push_back({ &it, fy, it.header ? -1 : index++, true });
            fy += rowH + kRowGap;
        }
        return itemsH;
    }
    // The frame's own copy of the rows, and the height of the scrolling ones. **Written only by the
    // thread that owns the window**: Paint, Tick and every question about where a row is read it, and
    // the accessibility side has its own -- see `RowsInto`.
    mutable std::vector<Row> rows;
    // How tall the scrolling rows are, from the top of the band down. In the rows' own
    // coordinates and not the pane's, so that the offset can be taken off it: this is what the
    // scroll range is worked out from.
    mutable float contentH = 0.0f;
    void Build() const { contentH = RowsInto(rows); }
    // The band the rows scroll in: under the button when there is one, and above the footer when
    // there is one. Both of those are the pane's own and are drawn whole, wherever the scroll has
    // got to -- the button is a door and the footer is where Settings lives, and a pane whose
    // settings row could be scrolled away is a pane whose settings row cannot be reached.
    //
    // Worked out from the width as it is drawn rather than from the state being asked for, like
    // everything else here, so that a pane half way open is not a pane with a band in the wrong
    // place.
    D2D1_RECT_F BandIn(const D2D1_RECT_F &r) const {
        // From the button's bottom to the footer's top, and nothing taken out of it: the arrows sit
        // *over* the rows at either end (see ArrowBox) rather than in a strip of their own, because
        // a strip is space taken from the rows at both ends all the time and needed only when
        // something is hidden in that direction -- and the ends of the list are exactly where
        // nothing is.
        float top = r.top + (ShowsToggle() ? kTogglePad + kToggle + kTogglePad : kTogglePad);
        float bottom = r.bottom - kBottomPad;
        if (!footer.empty()) bottom -= (float)footer.size() * (rowH + kRowGap);
        return { r.left, top, r.left + Width(), (std::max)(top, bottom) };
    }
    // The pane's own rectangle. The version above takes a box instead, because a layout arranges its
    // children in the host's own space -- where the same band starts at zero -- and the bar is a
    // child that has to be arranged in it. See NavLayout::Arrange.
    D2D1_RECT_F Band() const { return BandIn(rect); }
    // The bar's place: the pane's own right edge, over the rows and no taller than they are. Worked
    // out from the width as it is drawn, like everything else here, so that a pane on its way out
    // takes its bar with it rather than leaving one behind at the width it used to be.
    D2D1_RECT_F BarBoxIn(const D2D1_RECT_F &r) const {
        const D2D1_RECT_F band = BandIn(r);
        const float right = r.left + Width() - kBarPad;
        return { right - ScrollBar::kSize, band.top, right, band.bottom };
    }
    D2D1_RECT_F BarBox() const { return BarBoxIn(rect); }
    // Waking the bar, for the things the pane does to its own rows: a scroll it asked for, a choice
    // it followed, a band that moved under them. The pointer's own moves are the bar's -- it watches
    // the band from outside itself (ExternalRegion) and is woken by them without the pane in the
    // middle, which is what the old flat list needed a hand-written forward for.
    void WakeBar() {
        if (!scrollBar) return;
        scrollBar->Wake();
        scrollBar->Poll();
    }
    // Everything the bar is told, from the box the pane was arranged into: its rectangle, the strip
    // of rows it watches, and the range it is showing. In the pane's own space, which is also the
    // space a layout arranges a child in -- see NavLayout::Arrange, and Tick, which is the other
    // caller and the reason this is a method of the pane's own.
    void PlaceBar(const D2D1_RECT_F &box) {
        if (!scrollBar) return;
        // A pane that is being placed is a pane that has been arranged, and the first arrangement is
        // the first thing anything asks of it: see Prime, which is what makes a dump, a measurement and
        // a frame agree about a pane that comes up open.
        Prime();
        Build();
        const D2D1_RECT_F band = BandIn(box);
        scrollBar->rect = BarBoxIn(box);
        // The rows' own strip, in the bar's own space: a move anywhere over them is a move over a
        // scrolling area, which is what an overlay bar is shown for. Not a hit-test area -- a click
        // out there is a click on the rows, which is what the click on a row is for.
        scrollBar->area = { box.left - scrollBar->rect.left, band.top - scrollBar->rect.top,
                            box.right - scrollBar->rect.left, band.bottom - scrollBar->rect.top };
        scrollBar->viewport = band.bottom - band.top;
        scrollBar->extent = contentH;
        scrollBar->value = scrollTo;
        // The thumb goes where the rows are *drawn*, through the same glide they are: a thumb that
        // went straight to the new place while the rows were still on their way would be the one
        // thing on a pane that is not moving with its own scroll.
        scrollBar->drawn = scrolled;
        // The pane's own width is the bar's fade, so a pane on its way back to the rail takes its bar
        // with it rather than leaving one standing over the icons it ends as. A pane that has not
        // started moving yet is at the width its state asks for -- see Prime, which has already run.
        scrollBar->alpha = wide.value;
        scrollBar->visible = wide.value > 0.0f && ScrollMax() > 0.0f;
        // Placed exactly where it was arranged: the bar's edge *is* the pane's edge, so a bar gliding
        // toward it would be one seen arriving after the pane it belongs to. Every other child of
        // every other layout is the glide's; this one is not. Qualified, because `ScrollBar::drawn` is
        // the offset the thumb follows and `Widget::drawn` is where the bar itself is -- two things a
        // bar has, with the one name.
        scrollBar->Widget::drawn = scrollBar->rect;
        scrollBar->placed = true;
        // The last thing any of those numbers is told to, since they are all read by the bar's own
        // clock: a bar that is out is being tweened and one that is not out yet is not animating
        // yet, so without this nothing would ever come out.
        scrollBar->Poll();
    }
    // How much of the rows is hidden at each end of the band. Nothing to hide is zero or negative
    // -- a list shorter than the band is not cut at all -- and the two marks are drawn only when
    // there is something there to hide.
    float CutTop() const { return scrolled; }
    float CutBottom() const {
        Build();
        const D2D1_RECT_F band = Band();
        return contentH - scrolled - (band.bottom - band.top);
    }
    // How far the rows can be scrolled: their own height against the band's, and no more than
    // that, so that the end of the list is a row wholly in view rather than half of one. The
    // clamp is the whole of what keeps a row from being cut off at an end.
    float ScrollMax() const {
        Build();
        const D2D1_RECT_F band = Band();
        return (std::max)(0.0f, contentH - (band.bottom - band.top));
    }
    // Scroll the least that puts a row wholly inside the band. The view follows the choice, and
    // a choice nobody can see is a choice that was not made -- but no further than that, so a
    // pane the reader has scrolled where they want it is left alone while the row is in view.
    void BringIntoView(int i) {
        Build();
        const D2D1_RECT_F band = Band();
        const float room = band.bottom - band.top;
        for (const Row &r : rows) {
            if (r.index != i || r.pinned) continue;
            const float top = r.top - band.top + scrolled;   // where it sits with no scroll
            if (top - scrollTo < 0.0f) {
                scrollTo = top;
            } else if (top - scrollTo + rowH > room) {
                scrollTo = top + rowH - room;
            }
            return;
        }
    }

    // --- what the window and the page ask it ---------------------------------------
    // The width the rail rests at: the closed pane, in every style. A closed pane is a rail of
    // icons first and a button second, and the style whose button the page owns is no
    // exception -- there the rail is all there is, which is what makes it worth having.
    float RailW() const { return compactW; }
    // Whether the pane is expanded, which is the state the width animates towards. `Fixed` is
    // always and `Minimal` is never -- neither has anything to ask -- and the two that open are
    // asked by `open`, with a peek counting only in the style that has one: anything left behind
    // in `peeking`, from a pointer that has since left or a style that has since changed, is not
    // a reason for a pane with no hover to be open.
    bool Expanded() const {
        if (style == PaneStyle::Fixed) return true;
        if (style == PaneStyle::Minimal) return false;
        return open || (style == PaneStyle::Peek && peeking);
    }
    // Whether the page makes room for it, or the pane goes over it. See the note above the
    // struct: this is what the style is, and not a second question -- except that a Peek is
    // both, and which one it is comes down to who asked. The hover is the pointer passing over
    // the rail and covers the page; the button is a person asking, and a pane a person asked to
    // be open is a pane the page is laid out around, or it is in the way of the page it was
    // asked to show.
    bool Pushes() const {
        if (style == PaneStyle::Fixed || style == PaneStyle::Toggle) return true;
        // Pinned, or on its way back from having been pinned: a peek the pointer asked for goes
        // over the page, and one a person asked for is a pane the page is laid out around -- for
        // as long as it is wider than the rail, and not only while `open` says so.
        return style == PaneStyle::Peek && (open || peekPushes);
    }
    // The width the pane is drawn at right now.
    float Width() const { return RailW() + (openW - RailW()) * wide.value; }
    // The room the button needs when the rail is narrower than it, which a page that sets
    // `compactW` small will have made it: a button drawn at the pane's corner is over the page,
    // so the page has to be told about it or the first card is under it.
    float ButtonRoom() const {
        return ShowsToggle() ? 2 * kTogglePad + kToggle : 0.0f;
    }
    // The width a page has to leave for it. A pane that pushes: the width of the state being
    // asked for, so that the window lays itself out again on the toggle and the pane then slides
    // into the room it has made rather than over the page. A pane that covers: the rail, always
    // -- the page does not move when the pane opens over it.
    float Reserved() const {
        if (Pushes() && Expanded()) return openW;
        return (std::max)(RailW(), ButtonRoom());
    }
    // How many rows can be chosen: the items that are not headings, then the footer.
    int Selectable() const {
        int n = 0;
        for (const NavItem &it : items) if (!it.header) n++;
        for (const NavItem &it : footer) if (!it.header) n++;
        return n;
    }
    // Whether there is a button to draw. A Fixed pane has nothing to open or close, and Minimal
    // is the one style whose button is the page's: the pane rests as a rail and the app puts a
    // button in its own header, which is what the style is for -- on a window too narrow for a
    // pane that pushes, the button belongs to the page rather than to the pane. `ownToggle` is
    // not asked.
    bool ShowsToggle() const {
        return ownToggle && style != PaneStyle::Fixed && style != PaneStyle::Minimal;
    }
    D2D1_RECT_F ToggleBox() const {
        // Centred in the rail, and at the pane's own corner when a page has made the rail
        // narrower than the button: `Reserved()` leaves the wider of the two, so the corner is
        // inside the room the page gave up either way.
        const float x = RailW() >= kToggle + 2 * kTogglePad
                            ? rect.left + (RailW() - kToggle) / 2
                            : rect.left + kTogglePad;
        return { x, rect.top + kTogglePad, x + kToggle, rect.top + kTogglePad + kToggle };
    }

    // The top of the row that is `at`-th among the rows that can be chosen, as a real number,
    // because the accent bar sits between two of them while it travels. The rows are not
    // evenly spaced -- a heading is a gap, and so is the jump down to the footer -- so this
    // interpolates between the two rows it is between rather than doing arithmetic on the
    // index.
    float TopOf(float at) const {
        Build();
        const int i = (int)std::floor(at);
        const float f = at - (float)i;
        float a = 0.0f, b = 0.0f;
        bool gotA = false, gotB = false;
        for (const Row &r : rows) {
            if (r.index < 0) continue;
            if (r.index == i)     { a = r.top; gotA = true; }
            if (r.index == i + 1) { b = r.top; gotB = true; }
        }
        if (!gotA) return rect.top;
        return gotB ? a + (b - a) * f : a;
    }
    // The row that can be chosen at this point, or -1. Boxed in on both sides, like the
    // drop-down's: a pane is a column, and the height alone would answer for a pointer
    // resting beside it.
    int RowAt(float x, float y) const {
        Build();
        if (x < rect.left || x >= rect.left + Width()) return -1;
        // The button's box and not the field: whether there *is* a button is `ShowsToggle`'s
        // question, and asking `ownToggle` here took the first row's place away in the two styles
        // that draw no button -- `Fixed` and `Minimal` -- where the rows start at the top of the
        // pane and the first of them sits exactly where a button would have been. A click on it
        // went nowhere at all: not a row, and not a button either.
        if (ShowsToggle() && Inside(ToggleBox(), x, y)) return -1;
        const D2D1_RECT_F band = Band();
        for (const Row &r : rows) {
            if (r.index < 0 || y < r.top || y >= r.top + rowH) continue;
            // A row the scroll has carried out of the band is not there to be clicked, in the
            // same way that a row the drop-down has scrolled out of its panel is not -- but the
            // search goes on, because the rows after it are the pinned footer's, and a row left
            // over the footer's place by the scroll must not stand in front of it. Returning here
            // instead of carrying on was why the footer took no clicks until the list was at its
            // end: the row below the band came first in the list and answered for all of them.
            if (!r.pinned && (y < band.top || y >= band.bottom)) continue;
            return r.index;
        }
        return -1;
    }
    // The hovered or pressed row, or -1 over the button, a heading or off the pane.
    // Touch has a press without a hover and must still light the row before selection.
    int HotRow() const {
        if ((!hover && !pressed) || !enabled) return -1;
        const D2D1_POINT_2F at = Cursor();
        return RowAt(at.x, at.y);
    }
    // Whether the words are beside the icons. Not a state of its own but the width, because a pane on
    // its way open is a pane whose labels are arriving, and a label half drawn is one the eye is already
    // reading -- a tip beside it would be answering a question nobody asked. The same threshold the
    // arrows use, for the same reason: past half way the pane is the wide thing, on this side of it the
    // rail.
    bool LabelsShown() const { return wide.value > 0.5f; }

    // **A rail of icons under a pointer.** The labels are not drawn while the pane *is* a rail -- that is
    // what a rail is -- so a row's own name is what hovering it says, and hovering it is how a person
    // reads a column of glyphs. A row is not a widget, so it cannot carry the string the way a control's
    // `tips` does: the pane is the widget the tip belongs to, and the row is *where* the tip is about.
    // Which is what `Widget::TipAt` is for -- asked of the point, because the point is the whole of the
    // difference between one icon and the next.
    //
    // Nothing at all while the words are drawn. A tip that repeats the label already beside the cursor is
    // noise, and that covers all four styles: `Minimal` never expands, and the two that do are a rail
    // whenever they are closed.
    Widget::Tip TipAt(float x, float y) const override {
        if (LabelsShown()) return {};
        const int i = RowAt(x, y);
        if (i < 0) return {};
        for (const Row &r : rows) {
            if (r.index != i) continue;
            // The row's box, in the space the pointer was handed -- which is the space `rows` are laid
            // out in -- and **beside the row rather than under it**: a column of icons has the next one
            // under every one of them, and words that land there hide the thing the hand is going to.
            // The right edge is the one the pane *draws* to rather than the one it was arranged in: a
            // rail is `Width()` wide whatever the page has made room for, and a tip hung off the room a
            // closed pane was given would be a tip out in the page, beside nothing.
            return { r.item->label, { rect.left, r.top, rect.left + Width(), r.top + rowH }, true };
        }
        return {};
    }
    // **And the pane has to say when the row under the pointer has changed**, because a tip's own hover
    // hook fires when the *widget* does and a rail is one widget from the first icon to the last: moving
    // from one row to the one under it is no change at all as far as the window is concerned, so nothing
    // would ever ask the question twice. Said when the answer changes and not on every move, which is the
    // rule Windows' own hover tracking uses: a pointer that has not left the row it was on has not asked a
    // new question, and a dwell restarted on each of the hundred moves down one column is a tip that never
    // arrives. See `Surface::TipChanged` and `Tips::Moved`, which is what hears it.
    void OnPointerMove(float x, float y) override {
        const int row = LabelsShown() ? -1 : RowAt(x, y);
        if (row == tipRow) return;
        tipRow = row;
        if (surface()) surface()->TipChanged();
    }
    // The pane's own rectangle, and not `rect`: the page hands it a fresh one in every Layout
    // with the right edge at zero, because that edge is the pane's to derive -- and deriving it
    // again is a frame's work, which a layout with no animation after it does not get. A hit
    // test that read `rect` therefore saw a pane no wider than nothing, drawn and unclickable
    // both, until something else in the window happened to animate.
    bool Covers(float x, float y) const override {
        const float right = rect.left + (std::max)(Width(), ButtonRoom());
        const float top = OverlayWidth() > 0.f ? OverlayTop() : rect.top;
        return x >= rect.left && x < right && y >= top && y < rect.bottom;
    }

    // --- what the page calls -------------------------------------------------------
    bool Select(int i) {
        const int n = Selectable();
        if (n <= 0) return false;
        i = (std::min)((std::max)(i, 0), n - 1);
        if (i == selected) return false;
        selected = i;
        ringRow = i;
        if (onSelect) onSelect(selected);
        Invalidate();
        return true;
    }
    // Nothing at all in `Minimal`, which never expands: a page can wire a button to this, or to
    // `Toggle`, whatever style the pane is in without asking which one that is.
    void SetOpen(bool o) {
        if (style == PaneStyle::Minimal || open == o) return;
        // A peek a person touched is a pane the page makes room for, in both directions and from
        // here: opening is the state, and closing is the retraction that has to be pushed too.
        if (style == PaneStyle::Peek) peekPushes = true;
        open = o;
        // Closed while the pointer is still resting on the rail: the peek is held back until it
        // leaves and comes back, or the pane opens again from under the button that closed it and
        // that button looks like it did nothing. Held here rather than in the pane's own click,
        // because who closed it is not the question -- the page's button closes it too, and the
        // pane is in the same place either way.
        if (!o && style == PaneStyle::Peek && hover) peekHeld = true;
        if (onToggle) onToggle(open);
        // The room the pane asks for has changed, so the tree is arranged again and the page makes
        // it: the width slides into the room rather than over the page. See Reserved.
        InvalidateLayout();
        Invalidate();
    }
    void Toggle() { SetOpen(!open); }

    // --- the pointer and the keyboard ----------------------------------------------
    bool Focusable() const override { return true; }
    // The rows' hover follows the pointer *inside* this control, which is the one thing the window
    // cannot see: the same widget is hovered from the first row to the last. The bar's own hover is
    // the bar's -- it is a widget now, and the window tells it.
    bool TracksPointer() const override { return true; }

    bool OnWheel(float /*x*/, float /*y*/, float notches) override {
        if (!enabled) return false;
        // A wheel over the pane is the pane's wherever in it the pointer is: a pane is its own
        // region, and the page is not what is under it. Where there is nothing to scroll the
        // turn is taken and nothing is done with it, which is the same rule the drop-down's open
        // list follows -- the page moves for neither.
        if (ScrollMax() <= 0.0f) return true;
        int lines = 3;
        SystemParametersInfoW(SPI_GETWHEELSCROLLLINES, 0, &lines, 0);
        if (lines == WHEEL_PAGESCROLL) lines = 6;
        ScrollBy(-notches * (float)lines * (rowH + kRowGap));
        Invalidate();
        return true;
    }

    void OnClick() override {
        const D2D1_POINT_2F at = Cursor();
        // An arrow is asked before the rows are: it is drawn over the row that is at that end,
        // and that row is not what the pointer can have meant by a click in the arrow's own box.
        // The scroll itself happened on the press, and the repeat is the timer's -- see OnPress.
        if (AtArrow(at.y, true) || AtArrow(at.y, false)) return;
        if (ShowsToggle() && Inside(ToggleBox(), at.x, at.y)) {
            // The peek is the pointer's and the button has just overruled it, so it is settled
            // here rather than in the next Tick: pinned, the pane is a `Toggle` and nothing about
            // it is a peek, and closed it is not to peek back out from under the button. The hold
            // that stops the second one is `SetOpen`'s -- the pointer is on the rail by
            // definition when this runs.
            peeking = false;
            Toggle();
            return;
        }
        const int i = RowAt(at.x, at.y);
        if (i >= 0) Select(i);
    }
    // The arrows are a scroll bar's arrows and are driven the way a scroll bar drives its own: the
    // first row on the press, then a repeat that starts after a pause and then runs fast, so that
    // a held arrow keeps going and a tapped one moves once. The two numbers are ScrollBar's own.
    void OnPress(float /*x*/, float y) override {
        // A press on the bar never arrives here: the bar is a child, and the tree hands it the press
        // before the pane -- which is also why the pane forwards no drag to it below.
        held = AtArrow(y, true) ? -1 : (AtArrow(y, false) ? 1 : 0);
        if (held == 0 || !surface()) return;
        ScrollBy((rowH + kRowGap) * (float)held);
        repeat.Start(surface(), 250, [this] { RepeatTick(); });
        Invalidate();
    }
    void OnRelease() override {
        held = 0;
        repeat.Stop();
    }
    void RepeatTick() {
        if (held == 0 || !enabled || !surface()) { held = 0; repeat.Stop(); return; }
        ScrollBy((rowH + kRowGap) * (float)held);
        repeat.Start(surface(), 50, [this] { RepeatTick(); });
        Invalidate();
    }
    // Space and Enter. With `followsFocus` the choice has already caught up with the ring, so
    // this is what the arrow keys have arrived at; without it, this is what picks it up.
    void OnActivate() override { Select(followsFocus ? selected : ringRow); }
    bool OnKey(WPARAM vk) override {
        if (vk != VK_UP && vk != VK_DOWN) return false;
        const int n = Selectable();
        if (n <= 0) return false;
        const int dir = vk == VK_DOWN ? 1 : -1;
        if (followsFocus) { Select(selected + dir); return true; }
        ringRow = (std::min)((std::max)(ringRow + dir, 0), n - 1);
        Invalidate();
        return true;
    }
    // A press somewhere else puts away the peek it was showing, and nothing else: a pinned pane
    // is a decision and stays.
    void Dismiss() override {
        if (peeking) { peeking = false; peekHeld = true; }
    }

    // --- animation ------------------------------------------------------------------
    bool Animating() const override {
        if (Widget::Animating()) return true;
        if (wide.Wants(Expanded() ? 1.0f : 0.0f) || bar.Wants(MarkY())) return true;
        if (barGrow != 1.0f) return true;
        // **A throw, which the follower above cannot be asked for.** It moves both of its own numbers to
        // the same place on every frame of the fling -- nothing is following anything -- so the line
        // below would stop the loop after the first frame of one. This is the only thing that asks for
        // the next frame while a throw is running.
        if (flingFor > 0.0f) return true;
        if (scrolled != scrollTo) return true;
        // And the dim, which answers to the pane's state rather than to its geometry: a pane over the
        // page dims it and one back at the rail does not, and the fade between the two is the dim's
        // own. See Tick.
        if (dim.Wants(OverPage() && scrim ? 1.0f : 0.0f)) return true;
        // The bar's own states are frames to keep running for too -- the indicator going out at the
        // end of its two seconds, the pointer arriving on it to expand it -- and they are the child
        // walk's now: `Widget::Animating` asks the bar, because the bar is a child.
        // The peek's delay is a wait, and a wait nobody animates is a wait that never ends:
        // the frame loop has to keep running while the pointer rests on the rail.
        if (style == PaneStyle::Peek && hover && !Expanded() && !peekHeld) return true;
        // And a peek the pointer has already left is a frame's work to clear. Nothing else will
        // ask for that frame -- the width is where the pane wants it, and the pointer has stopped
        // moving -- so without this the pane stays open over a page nobody is pointing at, and
        // stays that way until something else in the window animates.
        if (style == PaneStyle::Peek && peeking && (!hover || peekHeld)) return true;
        const int want = HotRow();
        for (int i = 0; i < (int)hot.size(); i++)
            if (hot[i] != Want(i == want)) return true;
        if (ShowsToggle() && (toggleT != Want(hover && OverToggle()) ||
                              togglePressT != Want(pressed && OverToggle()))) return true;
        return false;
    }
    bool OverToggle() const {
        const D2D1_POINT_2F at = Cursor();
        return Inside(ToggleBox(), at.x, at.y);
    }
    void Tick(float dt) override {
        Widget::Tick(dt);

        // Peek first, since it is the only thing here that can change the target.
        if (style == PaneStyle::Peek) {
            const ULONGLONG now = GetTickCount64();
            if (!hover || peekHeld) {
                peeking = false;
                if (!hover) { peekHeld = false; wasHover = false; }
            } else {
                if (!wasHover) { wasHover = true; arrivedAt = now; }
                if (!open && now - arrivedAt >= (ULONGLONG)(peekIn * 1000.0f)) {
                    // The pointer has taken the pane over from whatever a person asked for -- a
                    // close from a page's own button leaves the pointer free to rest on the rail
                    // while the pane is still on its way out. From here it is a peek, and a peek
                    // covers the page, retraction or not.
                    peekPushes = false;
                    peeking = true;
                }
            }
        }

        const float target = Expanded() ? 1.0f : 0.0f;
        wide.To(target);
        Prime();
        if (!animate || style == PaneStyle::Fixed) wide.Set(target);
        else if (target > 0.0f) wide.Step(dt, motion::kFast, motion::Decel);
        else                    wide.Step(dt, motion::kFast, motion::Accel);
        // The dim, on its own clock rather than on the pane's. It used to be `overlap / 48` -- a
        // strength that reached full 48 DIP into a 212-DIP move, which the curve above covers in five
        // milliseconds, so the smoke arrived in one frame and left in one. What the pane's state can say
        // is *whether* it is over the page; how strong the dim is, is a fade, and a fade is a duration.
        // The panel's, since this is a surface over another surface. See OverPage.
        {
            const bool over = OverPage();
            dim.To(over && scrim ? 1.0f : 0.0f);
            dim.Step(dt, motion::kNormal, over ? motion::Decel : motion::Accel);
        }
        // The retraction is over when the width reaches the rail, and the page stops making room
        // in the same frame -- this runs while the width is still moving, so the frame that
        // settles is also the frame that clears it, and nothing is left behind for the next
        // hover to be mistaken for.
        if (peekPushes && !open && style == PaneStyle::Peek && wide.value <= 0.0f) peekPushes = false;

        // The scroll comes before the mark: the mark is placed against where the rows are *now*, and
        // is carried by what this has just done to them.
        //
        // The wheel, the arrows and the bar all set a target, and this is what makes the movement
        // one rather than a jump. Clamped here and not only where it is set, because the band's
        // height follows the pane's width and the window's -- a pane collapsing takes its
        // headings' height with it, and the range moves with it.
        scrollTo = (std::min)((std::max)(scrollTo, 0.0f), ScrollMax());
        if (selected != seenSelected) {
            seenSelected = selected;
            // The choice is followed by the view, because a page sets `selected` as directly as
            // a person chooses, and a choice nobody can see is a choice that was not made.
            const float was = scrollTo;
            BringIntoView(selected);
            scrollTo = (std::min)((std::max)(scrollTo, 0.0f), ScrollMax());
            // Brought there at once rather than glided to: a choice that has left the band is a
            // row that has to be visible *now*, and a follower on its way to it is a band that
            // springs the wrong way first and a choice that arrives late.
            scrolled = scrollTo;
            // And the bar is woken only where the view actually moved: a bar that comes out for a
            // choice that was in sight all along is a bar answering a scroll nobody made.
            if (scrollTo != was) WakeBar();
        }
        if (flingFor > 0.0f) {
            flingSpent += dt;
            const float t = flingSpent / flingFor;
            float at = flingFrom + flingBy * fling::Position(t);
            if (t >= 1.0f) {
                at = flingFrom + flingBy;
                flingFor = 0.0f;
            }
            // **No rubber band here.** The pane's range is a clamp and not a stretch: a rail with rows
            // drawn past its own end is a rail with rows outside it, and the pane is not a page. A throw
            // that runs into an end simply stops there.
            if (at < 0.0f || at > ScrollMax()) {
                at = std::clamp(at, 0.0f, ScrollMax());
                flingFor = 0.0f;
            }
            BarScrolled(at, false);
        } else if (scrolled != scrollTo) {
            motion::Follow(scrolled, scrollTo, dt, kGlide, 0.5f);
        }

        // The bar is a child, so the tree runs it -- but everything it is told is the pane's own
        // geometry, and the pane's width and its scroll are what are moving. It is placed here,
        // after the width has been stepped and before the frame paints, rather than left to the
        // arrangement: an arrangement runs *before* the tick, so a bar placed there is a bar sitting
        // at the width the pane had a frame ago -- and at the fast end of the opening that is tens of
        // DIPs of daylight between the pane's edge and its own bar.
        PlaceBar({ 0.0f, 0.0f, micula::Width(rect), Height(rect) });

        // The mark is aimed at where the row is *drawn* rather than at its place in the list. The
        // rows the scroll has carried away are laid out far below the pane -- the whole hidden end
        // of the list is down there -- and a mark walking the places walked down with them and
        // came back up, which is a mark that leaves the window at the middle of its move. The pace
        // a place gives it is no better: rows are not evenly spaced on the screen, so the same
        // move was a crawl through one part of the list and a dash through another. A straight
        // line between the two drawn rows is the move a person sees, and the only one worth
        // animating.
        const float wantY = MarkY();
        // The rows move under the mark for reasons that are no choice of anybody's: a scroll, the
        // headings going away when the pane narrows -- which takes the height of every row below
        // them with it -- and a window changing size. However far the row has moved, the mark moves
        // with it, before and not after: a mark left standing where its row used to be is one seen
        // to catch up, and the slower it was already moving, the longer it is seen doing it -- a
        // mark in the last of its travel is barely moving at all, which is exactly when the row
        // moving matters most. A mark on its way somewhere is carried the same way, so a scroll in
        // the middle of a move does not tear that move in two. It is the difference in where the
        // *row* is drawn, and not the scroll: a heading going away is not a scroll, and a pinned
        // row going nowhere is not a distance to travel either.
        const float drift = wantY - barWant;
        barWant = wantY;
        if (drift != 0.0f && aimed == selected) {
            bar.lead  += drift;
            bar.trail += drift;
        }
        bar.To(wantY);
        // Whether it was showing is asked here, once, when the target changes -- and not again
        // while it is on its way. A mark travelling from the list down to the pinned footer
        // leaves the band halfway through, and asking in every frame made it give up there, jump
        // to the end of the move and grow on arrival: a move that ended before it was seen, which
        // is the one thing the growing is meant to stand in for.
        if (aimed != selected) {
            aimed = selected;
            const bool fromItem = (float)barFrom < (float)FooterAt();
            // A mark whose row was off the pane has nothing to travel *from*: the stretch would
            // start off the edge, and what arrives is a bar from nowhere. It is put on the new
            // row instead, straight there, and grows from half its height -- the half of that
            // move somebody would have been able to see.
            if (!RowShown(barFrom)) {
                bar.Set(wantY);
                barGrow = 0.5f;
            }
            // And whether this move crosses between the two lists, which is a question about the
            // row it left and the row it is going to, both of them -- see Paint.
            barCross = fromItem != ((float)selected < (float)FooterAt());
            barFrom = selected;
        }
        // A step between two rows that touch keeps `Span`'s own pace. A longer way is walked at
        // one speed rather than in the time a row's step takes -- a dash across the gap is what
        // that was -- and no way at all is given longer than `kMarkMost`: an animation is a thing
        // to watch, not a thing to wait out, and a move that would need longer is walked faster.
        // Both, and not one or the other: the cap is what makes a choice at the bottom of a long
        // list as quick to make as the same choice in a short one, which is the only difference
        // between the two lists a person should ever be able to feel.
        const float way = std::fabs(wantY - bar.lead);
        bar.slide = (std::min)(kMarkMost, (std::max)(kMarkSlide, way / kMarkSpeed));
        // And the trailing edge is held about `kMarkStretch` of a row behind, so that the stretch
        // is a shape rather than a distance: the faster the mark goes, the tighter the two edges
        // are kept, and a long way walked fast is not a long smear down the pane. `min` against
        // `Span`'s own, because a mark that has nearly arrived is not going fast and has nothing
        // to close up quickly.
        bar.close = (std::min)(kMarkClose, kMarkStretch * rowH * bar.slide / way);
        bar.Step(dt);
        motion::Ramp(&barGrow, 1.0f, dt, motion::kFast);

        const int want = HotRow();
        if ((int)hot.size() != Selectable()) hot.resize((size_t)Selectable(), 0.0f);
        for (int i = 0; i < (int)hot.size(); i++)
            motion::Ramp(&hot[i], Want(i == want), dt, motion::kFaster);

        const bool button = ShowsToggle() && OverToggle();
        motion::Ramp(&toggleT, Want(hover && button), dt, motion::kFaster);
        motion::Ramp(&togglePressT, Want(pressed && button), dt, motion::kFaster);

        // The rectangle is the layout's now. What the pane is *drawn* at is `Width`, and a pane wider
        // than the box it was arranged into is a pane over the page -- which is `Covers`'s answer and
        // the paint's, and not something to write back into the arrangement. A pane that pushes is
        // never over the page, however wide it is on the way past; a peek is, for the whole of its
        // retraction, because `Pushes` follows what was asked for rather than how wide it came out.
    }

    void Paint(const Painter &p) override {
        const Palette &c = *p.pal;
        Build();
        const int downRow = pressed ? HotRow() : -1;
        const float w    = Width();
        const float frac = wide.value;
        const D2D1_RECT_F band = Band();
        const D2D1_RECT_F box = { rect.left, OverlayTop(), rect.left + w, rect.bottom };
        // How far the pane has grown past the room the page left for it, which is exactly how
        // far it is over the page -- and *only a pane that covers the page is over it at all*:
        // one that pushes is part of the layout, and the page's room is the width it asked for.
        //
        // Asking the difference rather than the style was what made opening and closing look
        // like two different controls. `Reserved()` reports the state being asked for, so on the
        // way out it is already the rail while the pane is still most of its width, and the closing
        // half of the animation was painted with a flyout's fill and a shadow around it: a pane
        // that pushes appearing as an overlay for as long as it takes to leave. None of it is
        // drawn for one that pushes, so both directions are the same pane on the same backdrop.
        const float overlap = OverlayWidth();
        const bool backdrop = useWindowBackdrop && surface() && surface()->AsWindow();
        const float corner = backdrop ? overlayRadius_ : 0.f;
        const float pageTop = backdrop ? (std::max)(box.top,overlayPageTop_) : box.top;
        // The page behind the pane goes down, which is what makes the pane read as being over it rather
        // than beside it. Drawn from the pane's edge to the page's own, and outside this control's
        // rectangle on purpose: a click on it lands on the page, which is one of the things that
        // Dismisses the pane.
        //
        // To the edge of the page the pane was added to, which is what a pane that covers is over.
        // Asked of the tree rather than of the window: `VisibleArea` is the box this widget is really
        // seen through, in the space it is drawn in -- so a pane inside something narrower than the
        // window dims that and not the window.
        //
        // **Drawn whenever there is any of it left**, rather than only while the pane is still past the
        // rail: the fade out is longer than the last few DIPs of a retraction, and a dim that vanished
        // in the frame the pane came back inside would be the one-frame switch it used to be, backwards.
        // The fade itself is the pane's state and its own clock -- see Tick.
        if (dim.value > 0.0f) {
            const float edge = VisibleArea().right;
            if (edge > box.right && pageTop < box.bottom) {
                const RectF area{box.right,pageTop,edge,box.bottom};
                const auto shade = Fade(Rgb(0x000000, 0.14f), dim.value);
                if (corner > 0) p.Panel(area,Corners(corner,0,0,0),shade);
                else p.Fill(area,shade);
            }
        }
        if (overlap > 0.f) {
            const float solid = (std::min)(1.0f, overlap / 24.0f);
            // A pane is a straight edge over the page, and what makes it read as a panel rather
            // than as a stripe of paint is the falloff beside it: the same stacked-rectangles
            // shadow the flyout has, on the one edge that needs it.
            constexpr int kShadowLayers = 8;
            constexpr float kShadowReach = 12.0f;
            for (int i = kShadowLayers; i >= 1; i--) {
                const float e = kShadowReach * (float)i / (float)kShadowLayers;
                const float top = pageTop + (backdrop ? corner + e : 0.f);
                if (top < box.bottom)
                    p.Fill({ box.right, top, box.right + e, box.bottom },
                           Fade(Rgb(0x000000, 0.012f), solid));
            }
            if (backdrop) {
                // Replace page pixels even during the first few DIPs of travel.
                // Blending transparent paint over them would leave them visible.
                p.PushClip(box);
                p.rt->Clear(surface()->Backdrop());
                p.PopClip();
            } else {
                p.Fill(box, Fade(c.flyoutBg, solid));
            }
        }
        // The button is outside the clip below: it is the one thing that is always whole.
        if (ShowsToggle()) PaintToggle(p);

        // Two clips and one loop: what scrolls is clipped to the band, and the pinned footer to
        // the pane below it, so a row the scroll is carrying past the footer -- or one the range
        // has not caught up with after the band has moved -- is not drawn over it. The button
        // above is painted before either clip, and the arrows live in the strips the band leaves
        // for them, so nothing that scrolls reaches a pinned part at all.
        p.rt->PushAxisAlignedClip({ rect.left, band.top, rect.left + w, band.bottom },
                                  D2D1_ANTIALIAS_MODE_ALIASED);
        const D2D1_RECT_F footerClip = { rect.left, band.bottom, rect.left + w, rect.bottom };
        bool footerClipped = false;
        const float iconX  = rect.left + (std::max)(12.0f, (RailW() - 20.0f) / 2);
        // Close to the icon, and not a second column: Windows' own panes put the label eight to
        // twelve DIPs past the icon and leave it there whether the pane is open or not.
        const float labelX = iconX + 32.0f;
        for (const Row &r : rows) {
            if (r.pinned && !footerClipped) {
                footerClipped = true;
                p.rt->PopAxisAlignedClip();
                p.rt->PushAxisAlignedClip(footerClip, D2D1_ANTIALIAS_MODE_ALIASED);
            }
            const float top = r.top;
            const D2D1_COLOR_F label = Fade(r.item->header ? c.textSecondary
                                                           : (enabled ? c.textPrimary
                                                                      : c.textDisabled),
                                            r.item->header ? frac : 1.0f);
            if (r.index < 0) {
                // The heading's own rectangle collapses with the pane, the way its place in the
                // layout does: a label left at full height would be lying across the rows that
                // have moved up into the room it gave back.
                p.Text(r.item->label, { rect.left + 12, top, box.right - 8, top + rowH * frac },
                       p.font->bodyStrong, label);
                continue;
            }
            // The pill grows out of the icon's box, and it is the pane's own width that is the
            // second number: the shape that is a square around the icon at rest is the whole
            // row once the pane has arrived, and every frame in between is the pane's arrival
            // itself. One number, and not a second animation to keep in step with it.
            const float hoverNow = r.index < (int)hot.size() ? hot[r.index] : 0.0f;
            const bool chosen = r.index == selected;
            const bool lit = hoverNow > 0.0f;
            const bool down = r.index == downRow;
            const float fill = (std::max)(chosen ? 1.0f : 0.0f, hoverNow);
            if (fill > 0.0f) {
                // **The pane fills with the subtle family, and its pressed state is the next step of
                // that same family.** WinUI's own table for a navigation item: secondary under the
                // pointer, tertiary while pressed, secondary for the chosen row, tertiary for the
                // chosen row under the pointer, and secondary again for a press on a row that is
                // already chosen. Reaching for `controlBgPressed` instead put a wash of white where a
                // wash of black had been, so over the light theme's own 0xF3F3F3 pane a pressed row
                // came out a shade *lighter* than what it was drawn over. See `Palette::subtlePressed`.
                const D2D1_COLOR_F back =
                    down ? (chosen ? c.subtleHover : c.subtlePressed)
                         : (lit && chosen ? c.subtlePressed : c.subtleHover);
                p.FillRound({ rect.left + 4, top + 2, box.right - 4, top + rowH - 2 },
                            metric::kRadiusControl, Fade(back, fill));
            }
            if (r.item->glyph) {
                // Centred in the icon's box by measuring, the way the button at the top of the
                // rail is. The icon format is left-aligned like every other text format here,
                // and the glyphs do not fill their advance, so drawn from the box's own edge
                // they sit a couple of DIPs to the left of the button above them -- which is
                // the one thing in a rail of icons there is to line up with.
                const float gw = r.item->glyph.Width(*p.font, p.font->icon);
                r.item->glyph.Paint(
                    p, { iconX + (20.0f - gw) / 2, top, iconX + (20.0f + gw) / 2, top + rowH },
                    label, p.font->icon);
            }
            p.Text(r.item->label,
                   { labelX, top - metric::kTextLift, box.right - 8,
                     top + rowH - metric::kTextLift },
                   p.font->body, Fade(label, frac));
            // The focus ring goes around the row the keyboard is on, which is the choice when
            // it follows the focus and the ring itself when it does not.
            if (ShowFocusRing() && r.index == (followsFocus ? selected : ringRow))
                p.StrokeRound({ rect.left + 4, top + 2, box.right - 4, top + rowH - 2 },
                              metric::kRadiusControl, c.textPrimary, 2.0f);
        }
        p.rt->PopAxisAlignedClip();
        // The bar and the lines are drawn outside both of those clips and inside the pane's own
        // band-to-bottom one: the bar belongs to a row that may be in either list, and a bar for
        // a row the scroll has carried out of the band has no business on the button above it.
        // The arrows come after that, out in the strips the band leaves for them, where nothing
        // else is drawn at all.
        p.rt->PushAxisAlignedClip({ rect.left, band.top, rect.left + w, rect.bottom },
                                  D2D1_ANTIALIAS_MODE_ALIASED);
        // The mark, under one clip for the whole pane while it travels: the band and the pinned
        // footer are two lists meeting at a line, and a mark crossing that line clipped to the
        // band would vanish into the footer's edge and come back out of it, which is a hole in
        // the middle of a move. At rest it goes under the clip of the list its row is in, and
        // then a mark for a row the scroll has carried out of the band is not drawn at all,
        // which is what it means for a row not to be there -- and why it is not drawn down into
        // the footer, where a pinned row of its own is what belongs.
        {
            // The mark is drawn under the clip of the list its row is in: an item row's mark is
            // clipped to the band and a pinned row's to the footer below it. A mark for an item
            // row the scroll has carried under the footer is therefore not drawn there -- a row
            // that is not on the screen has no mark on the screen, which is the whole point of
            // the clip. The one move that is not drawn that way is the one that *crosses* between
            // the two lists, a row in the list being followed by one in the footer or back: no
            // single one of those clips holds both, and cutting it at the line would tear a hole
            // in the middle of a move. For as long as that move takes, the whole pane is the clip.
            const bool item = (float)selected < (float)FooterAt();
            const D2D1_RECT_F mark = (barCross && bar.Wants(MarkY()))
                ? D2D1_RECT_F{ rect.left, band.top, rect.left + w, rect.bottom }
                : (item ? D2D1_RECT_F{ rect.left, band.top, rect.left + w, band.bottom }
                        : D2D1_RECT_F{ rect.left, band.bottom, rect.left + w, rect.bottom });
            p.rt->PushAxisAlignedClip(mark, D2D1_ANTIALIAS_MODE_ALIASED);
            PaintBar(p, c);
            p.rt->PopAxisAlignedClip();
        }
        const float cutTop = CutTop();
        const float cutBottom = CutBottom();
        const float fillF = (std::min)(1.0f, frac);
        if (fillF > 0.0f) {
            const float x0 = rect.left + 12.0f, x1 = box.right - 12.0f;
            if (cutTop > 0.5f)
                p.Fill({ x0, band.top, x1, band.top + 1.0f },
                       Fade(c.textSecondary, fillF * (std::min)(1.0f, cutTop / 4.0f) * 0.5f));
            if (cutBottom > 0.5f)
                p.Fill({ x0, band.bottom - 1.0f, x1, band.bottom },
                       Fade(c.textSecondary, fillF * (std::min)(1.0f, cutBottom / 4.0f) * 0.5f));
        }
        // The bar is not drawn here: it is a child, and the tree paints it over the rows -- which is
        // where this clip ends and what it is. Its fade is the pane's width; see NavLayout::Arrange.
        p.rt->PopAxisAlignedClip();
        const float arrowF = 1.0f - (std::min)(1.0f, frac);
        if (arrowF > 0.0f) {
            if (cutTop > 0.5f)    PaintArrow(p, true,  arrowF * (std::min)(1.0f, cutTop / 4.0f));
            if (cutBottom > 0.5f) PaintArrow(p, false, arrowF * (std::min)(1.0f, cutBottom / 4.0f));
        }
    }

private:
    friend struct NavigationView;
    // A dynamic caption reserves space above the rail. Only the overlay
    // extends into that space, leaving the toggle and rows in place.
    float overlayInset_ = 0.f;
    float overlayRadius_ = 0.f;
    float overlayPageTop_ = 0.f;
    float BackdropOverlap() const { return useWindowBackdrop ? OverlayWidth() : 0.f; }
    float OverlayTop() const { return rect.top - overlayInset_; }
    float OverlayWidth() const {
        const float overlap = Pushes() ? 0.f : Width() - Reserved();
        return overlap > 0.5f ? overlap : 0.f;
    }

    // Where the mark belongs: the top of the row that is chosen, where that row is drawn this
    // frame. The rows move under it, so this is a question for every frame and not a fact to keep.
    float MarkY() const { return TopOf((float)selected); }
    // The mark, on the row it is over and no wider than the row: the edges stretch across the gap
    // between rows while it travels, and `barGrow` is the part of the height it is showing.
    void PaintBar(const Painter &p, const Palette &c) const {
        if (Selectable() <= 0) return;
        const float mid = (bar.Lo() + bar.Hi()) / 2 + rowH / 2;
        const float half = (bar.Hi() - bar.Lo() + rowH) / 2 - 8.0f;
        const float bx = rect.left + 1.0f;
        p.FillRound({ bx, mid - half * barGrow, bx + 3.0f, mid + half * barGrow },
                    1.5f, Fade(c.accent, enabled ? 1.0f : 0.4f));
    }
    // The first row that is the footer's, as an index among the rows that can be chosen. The two
    // lists are drawn under two clips, so which one a mark's row is in is a question that has to
    // be answered before the mark is drawn.
    int FooterAt() const {
        Build();
        for (const Row &r : rows)
            if (r.pinned) return r.index;
        return Selectable();
    }
    // Whether the row a move is starting from is showing where the mark is, which is the one thing
    // such a move has to be told before it animates: a move that begins off the edge of the pane
    // has no beginning to watch. Each list is drawn in its own place -- an item row inside the
    // band, a pinned row in the strip below it, and nowhere else -- so which of the two the row
    // belongs to is what says which strip the mark has to be inside.
    bool RowShown(int i) const {
        Build();
        const D2D1_RECT_F band = Band();
        const float mid = bar.Lo() + rowH / 2;
        if ((float)i >= (float)FooterAt()) return mid > band.bottom && mid < rect.bottom;
        return mid > band.top && mid < band.bottom;
    }
    // One scroll, in DIPs, from wherever the wheel, an arrow or the bar asked to be. Clamped
    // here so that nothing has to remember the range.
    void ScrollBy(float d) {
        scrollTo = (std::min)((std::max)(scrollTo + d, 0.0f), ScrollMax());
        // A scroll is the one gesture an overlay bar is always shown for, whoever asked for it.
        WakeBar();
    }
    // The bar's own request, which is the only one that can come with no glide: a thumb being
    // dragged has to stay under the pointer, and the rows with it -- the same rule the drop-down's
    // list follows for its own bar. Clamped here like every other scroll.
    void BarScrolled(float to, bool glide) {
        scrollTo = (std::min)((std::max)(to, 0.0f), ScrollMax());
        if (!glide) scrolled = scrollTo;
    }

    // ---- a finger on the pane. --------------------------------------------------------------------
    // **The pane is its own scroller.** Its rows are not children -- forty rows is one control drawing
    // forty rows -- so there is nothing above it to hand a drag to, and nothing in the tree that could
    // scroll it: the bar, the wheel and the arrows went through this pane's own methods already, and
    // a finger has to arrive at the same place. What a finger gets that they do not is the rule the
    // thumb already follows -- it stays under the hand rather than gliding after it -- which is what
    // `BarScrolled(..., false)` is for.
    bool Pans() const override { return ScrollMax() > 0.0f; }
    void PanMove(float, float dy) override {
        flingFor = 0.0f;      // caught again: whatever it was coasting on is not this hand's
        BarScrolled(scrolled - dy, false);
    }
    void PanRelease(float, float vy) override {
        // **The hand moving down walks the rows back up**, so the two are each other's negative -- and a
        // throw is what the hand had, not what the pane gets. Under `fling::kSlowest` a nudge is not a
        // throw; over `kFastest` it is not a thumb.
        const float speed = -vy;
        if (std::fabs(speed) < fling::kSlowest) return;
        const float honest = std::clamp(std::fabs(speed), fling::kSlowest, fling::kFastest);
        flingFrom = scrolled;
        flingBy = std::copysign(fling::Distance(honest), speed);
        flingFor = fling::Duration(honest);
        flingSpent = 0.0f;
    }
    // Whether the point is over an arrow that exists. The arrows are the rail's, so a pane at
    // full width has none: there the line marks the cut and a click on it is a click on the row
    // behind it.
    bool AtArrow(float y, bool up) const {
        if (LabelsShown()) return false;
        if (up ? CutTop() <= 0.5f : CutBottom() <= 0.5f) return false;
        const D2D1_RECT_F b = ArrowBox(up);
        return y >= b.top && y < b.bottom;
    }
    // Where an arrow is: at the end of the band, over the rows. A row behind an arrow is not a
    // row the pointer can mean, so the arrows are asked before the rows are -- see OnClick.
    D2D1_RECT_F ArrowBox(bool up) const {
        const D2D1_RECT_F band = Band();
        return up ? D2D1_RECT_F{ band.left, band.top, band.right, band.top + 16.0f }
                  : D2D1_RECT_F{ band.left, band.bottom - 16.0f, band.right, band.bottom };
    }
    // A chevron, out of two lines. A path would be several Direct2D objects built per paint, and
    // the icon font's own chevron cannot be turned over: a glyph is drawn the way it is drawn.
    void PaintArrow(const Painter &p, bool up, float alpha) const {
        const D2D1_RECT_F b = ArrowBox(up);
        const float cx = (b.left + b.right) / 2;
        const float y  = (b.top + b.bottom) / 2;
        const float ay = up ? y - 2.5f : y + 2.5f;     // the apex
        const float ey = up ? y + 2.5f : y - 2.5f;     // the two ends
        const D2D1_COLOR_F col = Fade(p.pal->textSecondary, alpha);
        p.rt->DrawLine({ cx - 5.0f, ey }, { cx, ay }, p.Brush(col), 1.6f);
        p.rt->DrawLine({ cx, ay }, { cx + 5.0f, ey }, p.Brush(col), 1.6f);
    }
    void PaintToggle(const Painter &p) const {
        const Palette &c = *p.pal;
        const D2D1_RECT_F b = ToggleBox();
        const float f = (std::max)(toggleT, togglePressT);
        if (enabled && f > 0.0f)
            // The pane's toggle is a navigation item on the platform rather than a standard button:
            // pointer over is `SubtleFillColorSecondary` and the press is `Tertiary`, the same two
            // steps the rows below it take. See `Palette::subtlePressed`.
            p.FillRound(b, metric::kRadiusControl,
                        Fade(Mix(c.subtleHover, c.subtlePressed, togglePressT), f));
        // Centred by measuring, because the icon format is left-aligned like every other text
        // format here -- the same thing the caption's three buttons do.
        const float gw = p.MeasureWidth(glyph::kMenu, p.font->icon);
        p.Text(glyph::kMenu, { (b.left + b.right) / 2 - gw / 2, b.top, b.right, b.bottom },
               p.font->icon, enabled ? c.textPrimary : c.textDisabled);
    }
};

inline SideNav::SideNav() {
    // The pane's own layout: the bar, and what the pane asks a page for. See NavLayout.
    SetLayout(new NavLayout());
    // The bar is a child rather than something the pane draws, so the tree paints it, hit-tests it and
    // ticks it, and the layout is what keeps it told. Nothing to scroll yet, and a bar that has never
    // been arranged would otherwise flash at the pane's edge before the first arrangement -- `Poll`
    // puts one away, but it has to be run first, and the arrangement is what runs it.
    scrollBar = Add(new ScrollBar([this](float to, bool glide) { BarScrolled(to, glide); }));
    scrollBar->visible = false;
}

inline Want NavLayout::Measure(const Room &room) const {
    // The pane's own answer, and not its children's: how wide a pane is, is a question about the
    // pane's state -- the rail, the open width, and the room the button needs when a page has made
    // the rail narrower than it. A page's row of children asks this to find out what to leave.
    (void)room;
    return Want(Axis::Content(static_cast<SideNav *>(host_)->Reserved()), Axis::Fill());
}

inline void NavLayout::Arrange(const Room &room, const D2D1_RECT_F &box) {
    (void)room;
    // The pane's geometry is worked out from `rect`, which is the space it paints in; the bar is a
    // child, so it is arranged in the box instead -- the same geometry, in a space that starts at the
    // origin. The pane places it here for the first time and after any change of state, and again in
    // every Tick where the width or the scroll is what moved. See SideNav::PlaceBar.
    static_cast<SideNav *>(host_)->PlaceBar(box);
}

}  // namespace micula
