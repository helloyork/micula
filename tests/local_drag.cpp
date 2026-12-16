#include <micula/micula.h>

#include <array>
#include <cstdio>
#include <cstdlib>
#include <cstring>

using namespace micula;
using Hand = Surface::Hand;

namespace {

void Check(bool condition, const char *message) {
    if (!condition) {
        std::fprintf(stderr, "%s\n", message);
        std::exit(1);
    }
}

struct GridState {
    std::array<int, 3> items{1, 0, 2};
    int commits{}, clicks{}, doubles{}, canceled{}, released{};
    bool locked{};
    bool removeOnQuery{};
    bool removeOnCommit{};
    TouchDrag touch = TouchDrag::Hold;
    double holdSeconds = 0;
    MouseButton alternate = MouseButton::None;
    MouseButton droppedWith = MouseButton::None;
};

struct Slot : View {
    GridState &model;
    std::size_t index;
    Widget *root;
    Slot(GridState &state, std::size_t slot, Widget *page) : model(state), index(slot), root(page) {}

    void OnClick() override { ++model.clicks; }
    void OnDoubleClick() override { ++model.doubles; }
    void OnPressCanceled() override { ++model.canceled; }
    void OnRelease() override { ++model.released; }
    bool AcceptsMouseButton(MouseButton button) const override {
        return button == model.alternate || Widget::AcceptsMouseButton(button);
    }
    void OnPress(float, float) override {
        if (!model.items[index]) return;
        LocalDrag drag;
        drag.id = model.items[index];
        drag.data = index;
        drag.touch = model.touch;
        drag.holdSeconds = model.holdSeconds;
        drag.lift = true;
        drag.valid = [this, id = model.items[index]] { return model.items[index] == id; };
        Check(ArmDrag(std::move(drag)), "source should arm");
    }

    std::optional<LocalDrop> QueryDrop(const LocalDrag &drag, const DragPosition &) override {
        const auto from = std::any_cast<std::size_t>(drag.data);
        auto *host = surface();
        auto *state = &model;
        const auto to = index;
        const auto box = host->DrawnBox(this);
        LocalDrop drop{100 + to, box, {box.left + 20, box.top + 20}, {}};
        if (!state->locked) drop.commit = [host, state, to, from, page = root, target = this](
            const LocalDrag &, const DragPosition &at) {
            Check(!host->DragState() && !host->capture, "commit should see a finished session");
            Check(at.target && at.target->accepted && at.target->id == 100 + to, "final target coordinates are available");
            ++state->commits;
            state->droppedWith = at.button;
            std::swap(state->items[from], state->items[to]);
            host->ReleaseAt(Hand::Mouse);
            if (state->removeOnCommit) {
                auto *grid = target->parent;
                grid->Remove(target);
                page->Remove(page->children.front().get());
            }
        };
        if (state->removeOnQuery) parent->Remove(this);
        return drop;
    }
};

struct Scene {
    GridState model;
    Surface host;
    Slot *first{}, *empty{}, *occupied{};

    Scene() {
        host.content = std::make_unique<View>();
        host.content->host = &host;
        host.content->rect = Rect(0, 0, 400, 300);
        auto *grid = host.content->Add(new View());
        grid->rect = Rect(0, 0, 80, 80);
        first = grid->Add(new Slot(model, 0, host.content.get()));
        first->rect = Rect(0, 0, 40, 40);
        auto *other = host.content->Add(new View());
        other->rect = Rect(100, 0, 100, 80);
        empty = other->Add(new Slot(model, 1, host.content.get()));
        empty->rect = Rect(0, 0, 40, 40);
        occupied = other->Add(new Slot(model, 2, host.content.get()));
        occupied->rect = Rect(50, 0, 40, 40);
    }
    void Press() { host.PressAt(10, 10, Hand::Mouse); }
    void Move(float x) { host.MoveTo(x, 12, Hand::Mouse, true); }
    void Release() { host.ReleaseAt(Hand::Mouse); }
};

struct TestRow : View {
    micula::Want Measure(const Room &) const override { return {Axis::Fill(), Axis::Fixed(30)}; }
    void OnPress(float, float) override { static_cast<SortableStack *>(parent)->BeginReorder(*this, *this); }
};

struct PanArea : View {
    bool Pans() const override { return true; }
};

void CheckDesktopGeometry() {
    DragPosition at;
    at.preview = Rect(180, 140, 80, 40);
    at.previewAnchor = {199, 147};
    const POINT origin{-600, -200};
    const auto scaled = detail::DragPreviewPixels(at, origin, 1.5f, 144);
    const auto normal = detail::DragPreviewPixels(at, origin, 1.5f, 96);
    Check(scaled.left == -330 && scaled.right - scaled.left == 120 &&
          normal.left == -320 && normal.right - normal.left == 80 &&
          normal.top == 14 && normal.bottom - normal.top == 40,
          "the preview changes DPI around the fixed drag anchor on a signed desktop");
}

struct OverlaySource : View {
    bool showFeedback = false;

    void OnPress(float, float) override {
        LocalDrag drag;
        drag.desktopOverlay = true;
        drag.previewOpacity = 0.6f;
        drag.lift = true;
        if (showFeedback) {
            const auto start = [](const DragPosition &at) {
                return Point(at.origin.left + Width(at.origin) / 2, at.origin.top + Height(at.origin) / 2);
            };
            const auto end = [](const DragPosition &at) {
                return Point(at.preview.left - 56, at.preview.top + 8);
            };
            drag.desktopFeedbackBounds = [start, end](const DragPosition &at) {
                const auto a = start(at), b = end(at);
                return RectF{(std::min)(a.x, b.x) - 8, (std::min)(a.y, b.y) - 8,
                             (std::max)(a.x, b.x) + 8, (std::max)(a.y, b.y) + 8};
            };
            drag.feedback = [start, end](const Painter &p, const DragPosition &at) {
                const auto a = start(at), b = end(at);
                p.Line(a.x, a.y, b.x, b.y, Rgb(0xFF0000), 4);
                p.Fill(Rect(b.x - 8, b.y - 8, 16, 16), Rgb(0xFF0000));
            };
        }
        Check(ArmDrag(std::move(drag)), "desktop source should arm");
    }
    void Paint(const Painter &p) override { p.FillRound(rect, 6, p.pal->accent); }
};

BOOL CALLBACK CollectMonitor(HMONITOR, HDC, LPRECT box, LPARAM data) {
    reinterpret_cast<std::vector<RECT> *>(data)->push_back(*box);
    return TRUE;
}

void CheckScreenColor(POINT point, COLORREF expected, const char *message) {
    HDC screen = GetDC(nullptr);
    HDC copy = CreateCompatibleDC(screen);
    HBITMAP bitmap = CreateCompatibleBitmap(screen, 1, 1);
    Check(screen && copy && bitmap, "prepare desktop pixel readback");
    const auto previous = SelectObject(copy, bitmap);
    bool matched = false;
    for (int frame = 0; frame < 12 && !matched; ++frame) {
        DwmFlush();
        if (BitBlt(copy, 0, 0, 1, 1, screen, point.x, point.y, SRCCOPY | CAPTUREBLT)) {
            const auto pixel = GetPixel(copy, 0, 0);
            const auto channelMatches = [](int a, int b) { return std::abs(a - b) <= 4; };
            matched = pixel != CLR_INVALID && channelMatches(GetRValue(pixel), GetRValue(expected)) &&
                channelMatches(GetGValue(pixel), GetGValue(expected)) &&
                channelMatches(GetBValue(pixel), GetBValue(expected));
        }
        if (!matched) Sleep(16);
    }
    SelectObject(copy, previous);
    DeleteObject(bitmap);
    DeleteDC(copy);
    ReleaseDC(nullptr, screen);
    Check(matched, message);
}

void CheckDesktopOverlay() {
    struct TestWindow : Window {
        const wchar_t *ClassName() const override { return L"MiculaDragOverlayTest"; }
        const wchar_t *Title() const override { return L"Micula drag overlay test"; }
    } window;
    window.showCommand = SW_HIDE;
    auto *source = window.EnsureContent()->Add(new OverlaySource());
    source->rect = Rect(10, 10, 80, 40);
    Check(window.Create(350, 300, false, nullptr), "create the drag source window");
    window.ArrangeTree();
    const auto box = window.DrawnBox(source);
    const auto foreground = GetForegroundWindow();
    window.PressAt(box.left + 10, box.top + 7, Hand::Mouse);
    Check(window.DragSource() != nullptr, "press should reach overlay source");
    POINT client{};
    Check(ClientToScreen(window.hwnd, &client), "read the source client origin");
    std::vector<RECT> monitors;
    EnumDisplayMonitors(nullptr, nullptr, CollectMonitor, reinterpret_cast<LPARAM>(&monitors));
    Check(!monitors.empty(), "enumerate monitors");
    HWND overlay = nullptr;
    const auto drawAt = [&](POINT screen, UINT expectedDpi) -> UINT {
        window.MoveTo((screen.x - client.x) / window.scale(), (screen.y - client.y) / window.scale(),
                      Hand::Mouse, true);
        window.Paint();
        const auto *at = window.DragState();
        Check(at && at->desktopPreview, "present the preview in the desktop window");
        overlay = GetWindow(window.hwnd, GW_HWNDFIRST);
        for (; overlay; overlay = GetWindow(overlay, GW_HWNDNEXT))
            if (GetWindow(overlay, GW_OWNER) == window.hwnd) break;
        RECT actual{};
        Check(overlay && IsWindowVisible(overlay) && GetWindowRect(overlay, &actual) &&
              EqualRect(&actual, &*at->desktopPreview), "the visible overlay uses the published screen bounds");
        const UINT dpi = expectedDpi ? expectedDpi : dpiapi::ForWindow(overlay);
        Check(actual.right - actual.left == MulDiv(80, dpi, 96) &&
              actual.bottom - actual.top == MulDiv(40, dpi, 96) &&
              std::abs(screen.x - actual.left - MulDiv(10, dpi, 96)) <= 1 &&
              std::abs(screen.y - actual.top - MulDiv(7, dpi, 96)) <= 1,
              "native preview size and grab offset follow the monitor DPI");
        Check(WindowFromPoint(screen) != overlay && GetForegroundWindow() == foreground,
              "the overlay stays out of hit testing and does not activate");
        return dpi;
    };
    std::vector<UINT> monitorDpis;
    for (const auto &monitor : monitors) {
        const LONG centerX = monitor.left + (monitor.right - monitor.left) / 2;
        const LONG centerY = monitor.top + (monitor.bottom - monitor.top) / 2;
        const UINT dpi = drawAt({centerX, centerY}, 0);
        drawAt({monitor.left, centerY}, dpi);
        drawAt({monitor.right - 1, centerY}, dpi);
        drawAt({centerX, monitor.top}, dpi);
        drawAt({centerX, monitor.bottom - 1}, dpi);
        monitorDpis.push_back(dpi);
        std::printf("Monitor (%ld, %ld) at %u DPI: %d x %d px, all four edges verified\n",
                    monitor.left, monitor.top, dpi, MulDiv(80, dpi, 96), MulDiv(40, dpi, 96));
    }
    for (std::size_t i = 0; i < monitors.size(); ++i) {
        for (std::size_t j = 0; j < monitors.size(); ++j) {
            const auto &a = monitors[i], &b = monitors[j];
            const LONG top = (std::max)(a.top, b.top), bottom = (std::min)(a.bottom, b.bottom);
            const LONG left = (std::max)(a.left, b.left), right = (std::min)(a.right, b.right);
            POINT before{}, after{};
            if (a.right == b.left && top < bottom) {
                const LONG y = top + (bottom - top) / 2;
                before = {a.right - 1, y};
                after = {b.left, y};
            } else if (a.bottom == b.top && left < right) {
                const LONG x = left + (right - left) / 2;
                before = {x, a.bottom - 1};
                after = {x, b.top};
            } else {
                continue;
            }
            drawAt(before, monitorDpis[i]);
            drawAt(after, monitorDpis[j]);
            drawAt(before, monitorDpis[i]);
            std::printf("Crossed the seam in both directions at %u / %u DPI\n", monitorDpis[i], monitorDpis[j]);
        }
    }
    window.CancelCapture();
    Check(!IsWindow(overlay), "cancellation destroys the desktop overlay immediately");

    const auto screen = monitors.back();
    const POINT sample{screen.left + 200, screen.top + 200};
    const UINT sampleDpi = dpiapi::ForPoint(sample);
    const RECT patch{sample.x - 8, sample.y - 8, sample.x + 8, sample.y + 8};
    Overlay background, foregroundPatch;
    const auto clearBlue = [](auto &context, auto &) { context.Clear(D2D1::ColorF(0, 0, 1)); };
    const auto clearRed = [](auto &context, auto &) { context.Clear(D2D1::ColorF(1, 0, 0)); };
    Check(background.Present(window.hwnd, patch, sampleDpi, 1, clearBlue),
          "paint the opacity test background");
    Check(foregroundPatch.Present(window.hwnd, patch, sampleDpi, 1, clearRed),
          "paint the opaque preview");
    CheckScreenColor(sample, RGB(255, 0, 0), "opaque overlay hides the background");
    Check(foregroundPatch.Present(window.hwnd, patch, sampleDpi, 0.5f, clearRed),
          "paint the translucent preview");
    CheckScreenColor(sample, RGB(128, 0, 127), "translucent overlay blends with the desktop beneath it");
    foregroundPatch.Close();
    background.Close();

    source->showFeedback = true;
    window.PressAt(box.left + 10, box.top + 7, Hand::Mouse);
    const PointF at{(sample.x - client.x) / window.scale(), (sample.y - client.y) / window.scale()};
    window.MoveTo(at.x, at.y, Hand::Mouse, true);
    window.Paint();
    Check(window.DragState() && window.DragState()->desktopPreview, "preview still presents with feedback");
    const auto preview = window.DragState()->preview;
    const POINT indicator{client.x + std::lround((preview.left - 56) * window.scale()),
                          client.y + std::lround((preview.top + 8) * window.scale())};
    Check(!PtInRect(&*window.DragState()->desktopPreview, indicator), "indicator is outside preview bounds");
    CheckScreenColor(indicator, RGB(255, 0, 0), "desktop feedback renders independently of preview opacity");
    const auto origin = window.DragState()->origin;
    const POINT from{client.x + std::lround((origin.left + Width(origin) / 2) * window.scale()),
                     client.y + std::lround((origin.top + Height(origin) / 2) * window.scale())};
    const POINT midpoint{from.x + (indicator.x - from.x) / 2, from.y + (indicator.y - from.y) / 2};
    if (MonitorFromPoint(midpoint, MONITOR_DEFAULTTONULL))
        CheckScreenColor(midpoint, RGB(255, 0, 0), "desktop feedback draws the line all the way to the source");
    window.CancelCapture();
    std::puts("Desktop opacity and independent feedback verified");
    DestroyWindow(window.hwnd);
}

void SortCheck(bool animate) {
    Animations(animate);
    Surface host;
    host.content = std::make_unique<View>();
    host.content->host = &host;
    host.content->rect = Rect(0, 0, 240, 240);
    auto *list = host.content->Add(new SortableStack());
    list->rect = Rect(10, 10, 180, 100);
    auto *first = list->Add(new TestRow());
    auto *second = list->Add(new TestRow());
    auto *third = list->Add(new TestRow());
    int moves = 0;
    list->on_move = [&](auto, auto) { ++moves; };
    auto arrange = [&] {
        auto &stack = list->Stack();
        Room room{};
        room.width = 180;
        room.height = 100;
        room.spec = &stack.spec;
        stack.Arrange(room, Rect(0, 0, 180, 100));
    };
    arrange();
    host.PressAt(30, 25, Hand::Finger);
    host.MoveTo(32, 90, Hand::Finger, true);
    arrange();
    Check(host.DragState() && host.DragState()->preview.left == 10, "sortable grip constrains the visual to the vertical axis");
    Check(list->children[0].get() == first && list->children[1].get() == second &&
          first->rect.top > third->rect.top && moves == 0, "preview slots preserve logical order");
    host.MoveTo(32, 290, Hand::Finger, true);
    arrange();
    Check(host.DragState()->preview.bottom == 108 && !host.DragState()->target &&
          first->rect.top == 68 && second->rect.top == 0 && third->rect.top == 34,
          "the last slot stays open when the pointer moves below the list");
    host.ReleaseAt(Hand::Finger);
    arrange();
    Check(first->rect.top == 0 && moves == 0, "releasing outside the list restores slots");
    host.PressAt(30, 25, Hand::Finger);
    host.MoveTo(30, 90, Hand::Finger, true);
    host.ReleaseAt(Hand::Finger);
    arrange();
    Check(list->children.back().get() == first && moves == 1, "drop commits sort");
    list->Move(2, 1);
    arrange();
    Check(list->children[1].get() == first && moves == 2, "arrow calls the same committed reorder");
    Check((list->FrontChild() == first) == animate, "raised row honors animations");
    host.PressAt(30, 90, Hand::Finger);
    host.MoveTo(30, -20, Hand::Finger, true);
    arrange();
    Check(host.DragState()->preview.top == 10 && third->rect.top == 0 && first->rect.top == 68,
          "the first slot stays open when the pointer moves above the list");
    host.CancelCapture();
}

void CheckMouseButtons() {
    Scene scene;
    const auto start = MAKELPARAM(10, 10), over = MAKELPARAM(120, 10);
    const auto x1 = MAKEWPARAM(0, XBUTTON1), x2 = MAKEWPARAM(0, XBUTTON2);
    const auto send = [&](UINT message, WPARAM keys, LPARAM at) {
        return scene.host.HandMessage(nullptr, message, keys, at);
    };
    Check(!send(WM_MBUTTONDOWN, 0, start) && !send(WM_XBUTTONDOWN, x1, start) &&
          !send(WM_RBUTTONDOWN, 0, start) && !scene.host.DragState(),
          "extra buttons require widget opt-in");
    scene.model.alternate = MouseButton::Middle;
    Check(send(WM_MBUTTONDOWN, MK_MBUTTON, start) &&
          scene.host.DragState()->button == MouseButton::Middle, "middle press arms with its own identity");
    send(WM_MOUSEMOVE, MK_MBUTTON, over);
    send(WM_LBUTTONDOWN, MK_MBUTTON | MK_LBUTTON, over);
    send(WM_LBUTTONUP, MK_MBUTTON, over);
    Check(scene.host.DragState() && scene.model.commits == 0, "left release cannot finish a middle drag");
    Check(send(WM_MBUTTONUP, 0, over) && !scene.host.DragState() &&
          scene.model.commits == 1 && scene.model.droppedWith == MouseButton::Middle,
          "matching middle release commits once");
    Check(send(WM_MBUTTONDOWN, MK_MBUTTON, over) && send(WM_MBUTTONUP, 0, over) &&
          scene.model.clicks == 0 && scene.model.released == 1,
          "middle short click does not invoke the legacy left-click action");

    scene.model.alternate = MouseButton::X1;
    Check(send(WM_XBUTTONDOWN, x1, over), "X1 starts an opted-in drag");
    send(WM_MOUSEMOVE, MK_XBUTTON1, start);
    Check(send(WM_XBUTTONUP, x2, start) && scene.host.DragState(),
          "X2 release cannot end an X1 drag");
    Check(send(WM_XBUTTONUP, x1, start) && scene.model.droppedWith == MouseButton::X1 &&
          scene.model.commits == 2, "matching X1 release commits");

    scene.model.alternate = MouseButton::Right;
    Check(send(WM_RBUTTONDOWN, MK_RBUTTON, start), "right press can explicitly claim capture");
    send(WM_MOUSEMOVE, MK_RBUTTON, over);
    scene.host.CancelCapture();
    Check(send(WM_RBUTTONUP, 0, over) && !scene.host.DragState() && scene.model.commits == 2,
          "right release after cancellation is consumed without committing");
    Check(send(WM_RBUTTONDOWN, MK_RBUTTON, start), "right button can start the next drag after cancellation");
    send(WM_MOUSEMOVE, MK_RBUTTON, over);
    Check(send(WM_RBUTTONUP, 0, over) && scene.model.droppedWith == MouseButton::Right &&
          scene.model.commits == 3, "matching right release commits");

    scene.model.alternate = MouseButton::X2;
    Check(send(WM_XBUTTONDOWN, x2, over), "X2 can start its own drag");
    send(WM_MOUSEMOVE, MK_XBUTTON2, start);
    Check(send(WM_XBUTTONUP, x2, start) && scene.model.droppedWith == MouseButton::X2 &&
          scene.model.commits == 4, "matching X2 release commits");
}

}  // namespace

int main(int argc, char **argv) {
    if (argc == 2 && std::strcmp(argv[1], "--desktop") == 0) {
        CheckDesktopOverlay();
        return 0;
    }
    CheckDesktopGeometry();
    CheckMouseButtons();
    {
        Scene scene;
        scene.Press();
        scene.Move(12);
        Check(scene.host.DragState()->phase == DragPhase::Prepared, "small move leaves click prepared");
        scene.Release();
        scene.Press();
        scene.Release();
        Check(scene.model.clicks == 1 && scene.model.doubles == 1 && scene.model.released == 2,
              "source keeps ordinary click and double-click");
        scene.Press();
        scene.Move(120);
        const auto *at = scene.host.DragState();
        Check(at && at->phase == DragPhase::Dragging && at->press.x == 10 && at->origin.left == 0 &&
              at->pointer.x == 120 && at->preview.left == 110 && at->target && at->target->anchor.x == 120,
              "cross-grid hover exposes raw, visual and snap positions");
        Check(scene.model.items[0] == 1 && scene.model.commits == 0, "hover does not mutate inventory");
        scene.Release();
        Check(scene.model.items[1] == 1 && scene.model.items[0] == 0 && scene.model.commits == 1 &&
              scene.model.released == 2 && scene.model.canceled == 1, "drop into empty slot exactly once");
        scene.host.PressAt(120, 10, Hand::Mouse);
        scene.Move(170);
        scene.Release();
        Check(scene.model.items[1] == 2 && scene.model.items[2] == 1, "occupied destination swaps items");
    }
    for (int test = 0; test < 6; ++test) {
        Scene scene;
        scene.Press();
        scene.Move(test == 0 ? 250 : 120);
        if (test == 1) scene.model.locked = true;  // changes after hover
        if (test == 2) scene.host.CancelCapture();
        if (test == 3) scene.empty->parent->Remove(scene.empty);
        if (test == 4) scene.model.removeOnQuery = true;
        if (test == 5) scene.first->parent->Remove(scene.first);
        scene.Release();
        Check(!scene.host.DragState() && scene.model.commits == 0 && scene.model.items[0] == 1,
              "invalid, rejected and interrupted drops cancel");
    }
    {
        Scene scene;
        scene.model.removeOnCommit = true;
        scene.Press();
        scene.Move(120);
        scene.Release();
        Check(scene.model.commits == 1 && scene.model.items[1] == 1, "commit can remove both participants");
    }
    {
        Scene scene;
        scene.Press();
        scene.Move(120);
        scene.host.HandMessage(nullptr, WM_LBUTTONUP, 0, MAKELPARAM(170, 12));
        Check(scene.model.commits == 1 && scene.model.items[1] == 0 && scene.model.items[2] == 1,
              "button-up uses its own coordinates even without a final move");
    }
    {
        Scene scene;
        scene.host.PressAt(10, 10, Hand::Finger);
        scene.host.Tick(0);
        Check(scene.host.DragState() && scene.host.DragState()->phase == DragPhase::Dragging,
              "stationary hold starts without a move event");
        scene.host.CancelCapture();
    }
    {
        Scene scene;
        scene.model.holdSeconds = 60;
        auto *area = scene.host.content->Add(new PanArea());
        area->rect = Rect(200, 100, 100, 100);
        auto *slot = area->Add(new Slot(scene.model, 0, scene.host.content.get()));
        slot->rect = Rect(0, 0, 40, 40);
        scene.host.PressAt(210, 112, Hand::Finger);
        scene.host.MoveTo(210, 128, Hand::Finger, true);
        Check(!scene.host.DragState() && scene.host.panning == area, "early finger motion belongs to scrolling");
        scene.host.ReleaseAt(Hand::Finger);
    }
    {
        Scene scene;
        scene.model.touch = TouchDrag::Handle;
        auto *area = scene.host.content->Add(new PanArea());
        area->rect = Rect(200, 100, 100, 100);
        auto *slot = area->Add(new Slot(scene.model, 0, scene.host.content.get()));
        slot->rect = Rect(0, 0, 40, 40);
        scene.host.PressAt(239, 112, Hand::Finger);
        scene.host.MoveTo(241, 112, Hand::Finger, true);
        Check(!scene.host.panning && scene.host.DragState()->phase == DragPhase::Prepared,
              "a dedicated grip keeps the press when early motion leaves its hit box");
        scene.host.MoveTo(246, 112, Hand::Finger, true);
        Check(scene.host.DragState()->phase == DragPhase::Dragging, "a dedicated grip starts at the threshold");
        scene.host.CancelCapture();
    }
    SortCheck(true);
    SortCheck(false);
}
