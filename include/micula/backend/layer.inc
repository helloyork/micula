struct Layer : Widget {
    bool modal = true;
    bool lightDismiss = false;
    bool smoke = false;
    bool blurOnBlankPress = false;
    // Esc closes it: the window offers Esc to the top layer before the page's cancel. A layer that
    // must not be closed this way -- a dialog with a job still running -- says so.
    bool escape = true;
    // The dim's own alpha, over black. A dialog that wants to be the only thing on screen turns it
    // up; a suggestion can turn it down.
    float smokeAlpha = 0.14f;

    std::function<void()> onDismiss;

    // A layer arrives rather than appearing, and leaves the same way: the whole of it fades up over
    // `motion::kFast` and back down over the same, the dim with it. `kFast` rather than `kNormal`,
    // which is what a page and a flyout take: those are watched, and this is *read* -- the panel is
    // legible well before the fade is over.
    //
    // The fade is the *window's* work: it paints everything a layer is, as one group, through one
    // opacity layer, which is what a group needs -- fading each widget on its own would show the
    // page through the gaps between them and come out darker where two overlap.
    //
    // The track starts on its target, and `Arrival()` answers 1 for as long as the animation switch
    // is off -- so with animations off the layer is drawn whole on the first frame that asks for
    // it, with no invisible frame in between.
    float Arrival() const { return Animations() ? arrive.value : (leaving ? 0.0f : 1.0f); }
    bool leaving = false;
    motion::Track arrive{};
    Layer() { arrive.To(1.0f); }

    bool Leaving() const { return leaving; }
    bool HasLeft() const { return leaving && !arrive.Wants(arrive.to); }
    bool BackdropReady() const { return !leaving && Arrival() >= 1.0f; }

    bool Animating() const override { return Widget::Animating() || arrive.Wants(arrive.to); }
    void Tick(float dt) override {
        Widget::Tick(dt);
        arrive.Step(dt, motion::kFast);
    }

    // The part of the layer that is the layer's own content. A click in `rect` that is not in this
    // is a click on the dim, which is what light-dismissing is. The default is the whole rectangle
    // -- a layer with no dim, and so nothing to miss.
    virtual RectF Body() const { return rect; }

    // Ask it to go away. `onDismiss` fires at once rather than at the end of the fade, and that is
    // the point of the fence: what the page keeps is the page's own state, and a page that has been
    // told can put the focus somewhere sensible while the layer is still on its way out. The fade
    // runs on, and the window drops the subtree when it is over.
    void Close();

    // A click that missed. This is where light-dismissing actually happens, and it has to be here:
    // a layer *covers* the page, so a click that misses its content lands on the layer itself
    // rather than on a control beside it.
    void OnPress(float x, float y) override {
        if (!lightDismiss || !onDismiss || !BackdropReady()) return;
        if (!Inside(Body(), x, y)) Close();
    }

    // The click missed what the layer put on screen, or the window was deactivated: for a layer
    // that light-dismisses, that is a dismissal.
    void Dismiss() override {
        if (lightDismiss && onDismiss) Close();
    }

    void Paint(const Painter &p) override {
        if (smoke) p.Fill(rect, Rgb(0x000000, smokeAlpha));
    }

    // Where this layer goes is `Widget::Cover`, which the tree asks of every child that answered
    // `AsLayer` here: the default is the whole of the widget it was added to, and a layer that is a
    // box of its own rather than a cover -- a tip -- overrides it. Nothing in between: a layer takes
    // no place in its host's layout, so nothing else arranges one.

    // What Tab walks while this is open, in order. Empty leaves the page's own order alone, which
    // is right for a layer that is only a picture.
    virtual std::vector<Widget *> FocusRing() { return {}; }
    // Enter, when nothing in the layer holds the focus. The page's `OnDefaultAction()` is what is
    // left after this.
    virtual Widget *DefaultButton() { return nullptr; }
#ifdef _WIN32
    virtual bool ShortcutInput(UINT, WPARAM, LPARAM) { return false; }
#endif

    // Esc, offered by the window to the top layer first. True means it was taken.
    bool Escape() {
        // On its way out already: Esc is answered rather than passed on, or the page's cancel --
        // usually "close the window" -- would get it from a dialog that is visibly already gone.
        if (leaving) return true;
        if (!escape || !onDismiss) return false;
        Close();
        return true;
    }

    Layer *AsLayer() override { return this; }
};
