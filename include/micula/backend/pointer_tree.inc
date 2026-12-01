// Included inside namespace micula after Surface, for both graphics hosts.
inline bool Surface::SetHover(Widget *w, Widget *over) {
    bool changed = false;
    for (const auto &child : w->children) {
        const bool now = child.get() == over;
        if (child->hover != now) { child->hover = now; changed = true; }
        if (SetHover(child.get(), over)) changed = true;
    }
    return changed;
}

// Move callbacks use the same visual origins and clipping as the hit test. A
// scrollbar can also watch its page through ExternalRegion().
inline bool Surface::SendMove(Widget *w, float x, float y, Widget *over) {
    const RectF self = w->placed ? w->drawn : w->rect;
    x -= self.left; y -= self.top;
    bool tracks = false;
    for (const auto &child : w->children) {
        Widget *c = child.get();
        if (!c->visible || !c->enabled) continue;
        const RectF where = c->placed ? c->drawn : c->rect;
        const float px = x - (where.left - c->rect.left);
        const float py = y - (where.top - c->rect.top);
        const bool shown = !c->Clips() || Inside(c->ClipBox(), px, py);
        if ((c == over && shown) || (shown && Inside(c->ExternalRegion(), px, py))) {
            c->OnPointerMove(px, py);
            if (c->TracksPointer()) tracks = true;
        }
        if (shown && SendMove(c, x, y, over)) tracks = true;
    }
    return tracks;
}
