// Shared by the Windows and Android hosts, inside namespace micula.

inline void Widget::InvalidateLayout() {
    if (Surface *w = surface()) w->layoutDirty = true;
}

inline void Widget::Invalidate() {
    if (Surface *w = surface()) w->Invalidate();
}

inline void Widget::Remove(Widget *child) {
    // A tree on its way down takes every node with it, and this is the one moment a removal is not a
    // removal: the parent's vector of children is what is running this, and erasing from it is a write
    // into memory it no longer owns. See Surface::tearingDown.
    if (Surface *w = surface()) {
        if (w->tearingDown) return;
    }
    for (size_t i = 0; i < children.size(); i++) {
        if (children[i].get() != child) continue;
        // **What the surface was holding on this subtree goes with it**, and it goes first, while the
        // subtree is still there to be asked: the field the keyboard was in, the control the pointer has
        // hold of, the row the pointer is over. Each of those is a pointer the surface keeps past this
        // call, and the next frame reads it -- the caret, the drag, the tip that follows the pointer --
        // so a subtree taken out with one of them still set is one the frame reads after it is gone. A
        // layer that leaves does the same for the same reason: see DropGoneIn.
        Surface *w = surface();
        if (w) {
            if (w->focused && child->Holds(w->focused)) w->SetFocusTo(nullptr);
            if (w->capture && child->Holds(w->capture)) w->capture = nullptr;
            if (w->hovered && child->Holds(w->hovered)) w->hovered = nullptr;
        }
        // Deferred while a message is being dispatched, and that is the whole of it: a control is
        // allowed to take itself out from inside its own callback, and the closure running that
        // callback lives in the block this would free. See Surface::retired.
        if (w && w->dispatchDepth > 0) {
            w->retired.emplace_back(std::move(children[i]));
            children.erase(children.begin() + i);
            return;
        }
        children.erase(children.begin() + i);
        return;
    }
}

inline PointF Widget::Cursor() const {
    Surface *w = surface();
    if (!w) return Point(0.0f, 0.0f);
    // The surface's own memory of the pointer rather than the cursor's position: see `Surface::pointerX`.
    const PointF o = w->OriginOf(this);
    return Point(w->pointerX - o.x, w->pointerY - o.y);
}

inline RectF Widget::VisibleArea(bool includeOwnClip) const {
    Surface *w = surface();
    if (!w || !w->content) return RectF{ 0, 0, 0, 0 };
    // **Every container above it that is a window onto its children, intersected**, with the page's own
    // box as the one it starts from. The nearest of them alone is a box that something above it may
    // already have cut: a control inside a list inside a panel being uncovered is inside all three, and
    // the room it really has is the smallest of them. A control in a scrolling container that asked the
    // page instead would be told it has room it does not have.
    //
    // In this widget's own space, which is the space its `rect` is written in: `OriginOf` is where a
    // widget's rectangle is measured *from* in the client, so the difference between the two origins is
    // what carries one space's rectangle into another.
    const PointF mine = w->OriginOf(this);
    const Widget *root = w->content.get();
    const PointF at = w->OriginOf(root);
    RectF out = { root->rect.left + at.x - mine.x, root->rect.top + at.y - mine.y,
                        root->rect.right + at.x - mine.x, root->rect.bottom + at.y - mine.y };
    for (const Widget *box = includeOwnClip ? this : parent; box; box = box->parent) {
        if (!box->Clips()) continue;
        // The box is the one the window *shows*, which for a container that is showing only a part of
        // itself is that part -- a control in a panel that is still arriving is told the room it can be
        // reached in. See Widget::ClipBox.
        const PointF there = w->OriginOf(box);
        const RectF r = box->ClipBox();
        // ClipBox is in arranged space; PaintTree applies the widget's own glide translation too.
        const auto &shown = box->placed ? box->drawn : box->rect;
        const float dx = there.x - mine.x + shown.left - box->rect.left;
        const float dy = there.y - mine.y + shown.top - box->rect.top;
        const RectF in = { r.left + dx, r.top + dy, r.right + dx, r.bottom + dy };
        out.left = (std::max)(out.left, in.left);
        out.top = (std::max)(out.top, in.top);
        out.right = (std::max)(out.left, (std::min)(out.right, in.right));
        out.bottom = (std::max)(out.top, (std::min)(out.bottom, in.bottom));
    }
    return out;
}

inline bool Widget::Seen(bool includeOwnClip) const {
    // Nowhere to be unseen: a tree with no surface runs no frames at all, and a widget that is still
    // being built would otherwise be quiet about its own animation.
    if (!surface()) return true;
    const RectF seen = VisibleArea(includeOwnClip);
    const RectF box = placed ? drawn : rect;
    return (std::max)(box.left, seen.left) < (std::min)(box.right, seen.right) &&
           (std::max)(box.top, seen.top) < (std::min)(box.bottom, seen.bottom);
}

inline bool Widget::ShowFocusRing() const {
    Surface *w = surface();
    return focus && w && w->showFocusRing;
}

inline Widget *Surface::HitTest(float x, float y) {
    // One fade's worth of "no": while a layer is on its way out, nothing answers the pointer. What
    // is being dismissed is not a place to be pressed again, the controls on it are on their way to
    // being gone, and the page under it was not clickable a moment ago either.
    if (LeavingLayer()) return nullptr;
    return content ? HitTestIn(content.get(), x, y) : nullptr;
}

// Walk in reverse paint order. Coordinates arrive in the space of w's rect;
// subtracting its visual origin brings them into its children's space.
inline Widget *Surface::HitTestIn(Widget *w, float x, float y, bool for_hover) {
    const RectF self = w->placed ? w->drawn : w->rect;
    x -= self.left;
    y -= self.top;
    for (auto it = w->children.rbegin(); it != w->children.rend(); ++it) {
        Widget *child = it->get();
        if (!child->visible || (!child->enabled && (!for_hover || child->tips.empty()))) continue;
        // The point in the child's arranged space, and then in its own space. A widget on its way
        // somewhere is reached where it *looks*: the same difference between where it was arranged
        // and where it is drawn that painting puts on is taken off here.
        const RectF where = child->placed ? child->drawn : child->rect;
        if (!child->Covers(x - (where.left - child->rect.left), y - (where.top - child->rect.top)))
            continue;
        // **A container answers for itself where the point is outside its window, and for nothing under
        // it.** What is not shown is not the reader's: a row a container is not showing -- one that is
        // still under the reveal of a panel arriving here -- is not a row a click can choose. A layer is
        // the other way round and the reason this returns the container rather than ignoring it: a flyout
        // covers the page, so a click outside the panel it is holding is a click the flyout has to hear,
        // and light dismissing is what it hears it as. See Widget::Clips.
        if (child->Clips() &&
            !Inside(child->ClipBox(), x - (where.left - child->rect.left),
                    y - (where.top - child->rect.top)))
            return child;
        if (child->enabled)
            if (Widget *deep = HitTestIn(child, x, y, for_hover)) return deep;
        return child;
    }
    return nullptr;
}

// Accumulate the ancestors' origins; the widget's own rect is relative to this.
inline PointF Surface::OriginOf(const Widget *w) const {
    float x = 0.0f, y = 0.0f;
    for (const Widget *at = w ? w->parent : nullptr; at; at = at->parent) {
        const RectF r = at->placed ? at->drawn : at->rect;
        x += r.left;
        y += r.top;
    }
    return Point(x, y);
}

inline Layer *Surface::LeavingLayer() { return LeavingIn(content.get()); }

inline Layer *Surface::LeavingIn(Widget *w) {
    if (!w) return nullptr;
    if (Layer *l = w->AsLayer()) {
        if (l->Leaving()) return l;
    }
    for (const auto &child : w->children)
        if (Layer *l = LeavingIn(child.get())) return l;
    return nullptr;
}

inline void Surface::DropGoneLayers() {
    layerCleanupPending = false;
    if (content) DropGoneIn(content.get());
}

inline void Surface::DropGoneIn(Widget *w) {
    for (size_t i = 0; i < w->children.size(); ) {
        Widget *child = w->children[i].get();
        Layer *l = child->AsLayer();
        if (!l || !l->HasLeft()) {
            DropGoneIn(child);
            i++;
            continue;
        }
        // A layer that has finished leaving takes its whole subtree with it: what came out with a
        // layer is its children now, so there is nothing to mark and nothing to hunt for. One at a
        // time, so that a second layer still fading is not taken with it.
        if (focused && child->Holds(focused)) focused = nullptr;
        if (capture && child->Holds(capture)) capture = nullptr;
        if (hovered && child->Holds(hovered)) hovered = nullptr;
        // Retired rather than deleted while a message is being dispatched: the page was told inside
        // a callback of its own, and a page that kept a pointer to the layer has a live object to
        // read until that message returns. See Surface::retired.
        if (dispatchDepth > 0) retired.emplace_back(std::move(w->children[i]));
        w->children.erase(w->children.begin() + (ptrdiff_t)i);
    }
}

inline void Surface::DismissIn(Widget *w) {
    for (const auto &child : w->children) {
        child->Dismiss();
        child->hover = false;
        DismissIn(child.get());
    }
}

inline void Surface::CollectTab(Widget *w, std::vector<Widget *> &out) {
    for (const auto &child : w->children) {
        if (!child->visible || !child->enabled) continue;
        if (Layer *l = child->AsLayer()) {
            if (l->Leaving()) continue;
        }
        if (child->Focusable()) out.push_back(child.get());
        CollectTab(child.get(), out);
    }
}

inline void Layer::Close() {
    if (leaving) return;
    leaving = true;
    // The focus goes before the page is told, so that whatever the page does about it wins and no
    // caret is left in a control that is on its way out. Everything else the layer owns is its own
    // subtree, which fades with it and is dropped with it -- what used to be marked with
    // `leavingWith` and hunted for in a flat list.
    if (Surface *w = surface()) {
        if (w->focused && Holds(w->focused)) w->SetFocusTo(nullptr);
    }
    if (Animations()) {
        arrive.To(0.0f);
    } else {
        // Nothing to watch: gone now. `visible` false rather than a fade of no frames, so that
        // nothing waits for a fade that is never going to run.
        arrive.Set(0.0f);
        visible = false;
    }
    if (Surface *w = surface()) {
        if (HasLeft()) w->layerCleanupPending = true;
        w->Invalidate();
    }
    if (onDismiss) onDismiss();
}
