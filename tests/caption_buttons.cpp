#include <micula/window.h>

#include <cstdio>
#include <cstdlib>

using namespace micula;

static void Require(bool ok, const char *message) {
    if (!ok) {
        std::fprintf(stderr, "FAIL: %s\n", message);
        std::exit(1);
    }
}

struct TestWindow : Window {
    const wchar_t *ClassName() const override { return L"Micula.CaptionButtonsTest"; }
    const wchar_t *Title() const override { return L"Caption buttons"; }
};

int main() {
    TestWindow window;
    window.showCommand = SW_HIDE;
    Require(window.Create(400, 200, true, nullptr), "create hidden window");
    const HWND hwnd = window.hwnd;
    const auto slot = [&](int fromRight, float width = kCaptionBtnW) {
        return POINT{ static_cast<LONG>((window.ClientW() - (fromRight + 0.5f) * width)
                                        * window.scale()),
                      static_cast<LONG>(kCaptionH / 2 * window.scale()) };
    };
    const auto screenParam = [&](POINT pt) {
        ClientToScreen(hwnd, &pt);
        return MAKELPARAM(pt.x, pt.y);
    };
    const auto hit = [&](int fromRight, float width = kCaptionBtnW) {
        return SendMessageW(hwnd, WM_NCHITTEST, 0, screenParam(slot(fromRight, width)));
    };
    const auto press = [&](int fromRight) {
        SendMessageW(hwnd, WM_NCLBUTTONDOWN, hit(fromRight), screenParam(slot(fromRight)));
    };
    const auto release = [&](int fromRight) {
        const POINT pt = slot(fromRight);
        SendMessageW(hwnd, WM_LBUTTONUP, 0, MAKELPARAM(pt.x, pt.y));
    };

    Require(hit(0) == HTCLOSE && hit(1) == HTMAXBUTTON && hit(2) == HTMINBUTTON,
            "default buttons keep their system hit targets");
    Require(!window.CompactCaptionButtons(), "standard caption width is the default");
    window.SetCompactCaptionButtons(true);
    Require(window.CompactCaptionButtons() &&
            hit(0, kCaptionH) == HTCLOSE && hit(1, kCaptionH) == HTMAXBUTTON &&
            hit(2, kCaptionH) == HTMINBUTTON && hit(2) == HTCAPTION,
            "compact buttons use contiguous square slots and free the former left edge");
    window.SetCompactCaptionButtons(false);
    Require(hit(2) == HTMINBUTTON, "standard button width can be restored at run time");
    auto spaced = Window::DefaultCaptionButtons();
    spaced.back().size = CaptionButtonSize::Standard;
    spaced.back().gapAfter = 12.0f;
    CaptionButton help;
    help.size = CaptionButtonSize::Compact;
    help.gapAfter = 12.0f;
    CaptionButton hidden;
    hidden.visible = false;
    hidden.gapAfter = 50.0f;
    spaced.insert(spaced.begin(), {help, hidden});
    window.SetCaptionButtons(spaced);
    const auto hitFromRight = [&](float offset) { return hit(0, 2 * offset); };
    Require(hitFromRight(10) == HTCLOSE && hitFromRight(130) == HTMINBUTTON &&
            hitFromRight(144) == HTCAPTION && hitFromRight(166) == HTBORDER &&
            hitFromRight(190) == HTCAPTION,
            "mixed widths and spacing skip hidden entries and leave the gap draggable");
    window.SetCompactCaptionButtons(true);
    Require(hitFromRight(40) == HTCLOSE && hitFromRight(100) == HTMINBUTTON &&
            hitFromRight(116) == HTCAPTION && hitFromRight(137) == HTBORDER &&
            hitFromRight(160) == HTCAPTION,
            "fixed widths survive switching the window default");
    window.SetCompactCaptionButtons(false);
    window.SetCaptionButtons(Window::DefaultCaptionButtons());

    for (const auto &button : window.CaptionButtons())
        Require(!button.checked, "default buttons start unchecked");

    auto buttons = window.CaptionButtons();
    buttons[1].visible = false;
    int customClicks = 0;
    int closeClicks = 0;
    buttons[2].icon = glyph::kCancel;
    buttons[2].onClick = [&, clicks = 0]() mutable { closeClicks = ++clicks; };
    buttons.push_back({ CaptionButtonRole::Custom, true, glyph::kSettings, [&] {
        ++customClicks;
        window.SetCaptionButtons({});
    } });
    window.SetCaptionButtons(buttons);
    Require(hit(0) == HTBORDER && hit(1) == HTCLOSE && hit(2) == HTMINBUTTON,
            "hidden entries take no space and custom order sets hit targets");
    Require(hit(3) == HTCAPTION, "unused caption space remains draggable");

    press(0);
    release(1);
    Require(customClicks == 0 && closeClicks == 0, "release over another button cancels the click");

    window.onInput = [](UINT message, WPARAM, LPARAM) { return message == WM_LBUTTONUP; };
    press(1);
    release(1);
    press(1);
    release(1);
    window.onInput = {};
    Require(closeClicks == 2 && IsWindow(hwnd), "standard role accepts a stateful action override");

    press(0);
    window.SetCaptionButtons(buttons);
    release(0);
    Require(customClicks == 0, "replacing a pressed button list cancels the gesture");

    press(0);
    release(0);
    Require(customClicks == 1 && hit(0) == HTCAPTION, "custom action may replace its own list");
    Require((GetWindowLongPtrW(hwnd, GWL_STYLE) & (WS_THICKFRAME | WS_MAXIMIZEBOX)) ==
            (WS_THICKFRAME | WS_MAXIMIZEBOX), "button visibility does not change Win32 styles");

    window.SetCaptionButtons({{ CaptionButtonRole::Custom, true, glyph::kSettings, [&] {
        auto current = window.CaptionButtons();
        current.front().checked = !current.front().checked;
        window.SetCaptionButtons(std::move(current));
    } }});
    press(0);
    release(0);
    Require(window.CaptionButtons().front().checked && hit(0) == HTBORDER,
            "a callback can enable checked styling without moving the hit target");
    press(0);
    release(0);
    Require(!window.CaptionButtons().front().checked,
            "a callback can turn the same checked button off again");
    press(0);
    window.SetCompactCaptionButtons(true);
    release(0);
    Require(!window.CaptionButtons().front().checked,
            "resizing the button row cancels an in-flight click");

    window.SetCompactCaptionButtons(false);
    window.SetCaptionButtons(Window::DefaultCaptionButtons());
    const auto style = GetWindowLongPtrW(hwnd, GWL_STYLE);
    // Exercise visible-window transitions with manual ticks and without showing a window.
    SetWindowLongPtrW(hwnd, GWL_STYLE, style | WS_VISIBLE);
    Animations(true);
    window.SetCompactCaptionButtons(true);
    Require(window.Animating() && hit(0, 80) == HTCLOSE,
            "compact transition begins at the current hit geometry");
    window.Tick(motion::kFaster / 4);
    Require(hit(0, 80) == HTMAXBUTTON && hit(0, 68) == HTCLOSE,
            "caption hit targets follow the early movement of the deceleration curve");
    window.SetCompactCaptionButtons(false);
    Require(hit(0, 80) == HTMAXBUTTON, "reversing a transition keeps its current width");
    window.Tick(motion::kFaster);
    Require(hit(0, 80) == HTCLOSE, "reversed transition reaches the standard width");

    window.SetCaptionButtons({{ CaptionButtonRole::Custom, true, glyph::kSettings, {} }});
    auto checked = window.CaptionButtons();
    checked.front().checked = true;
    window.SetCaptionButtons(checked);
    Require(window.Animating(), "checking an existing caption button requests animation frames");
    window.Tick(motion::kFaster / 2);
    Require(window.Animating(), "checked transition is still moving halfway through");
    checked.front().checked = false;
    window.SetCaptionButtons(checked);
    window.Tick(motion::kFaster);
    Require(!window.Animating(), "reversing the checked transition settles at the new state");

    Animations(false);
    window.SetCaptionButtons(Window::DefaultCaptionButtons());
    window.SetCompactCaptionButtons(true);
    Require(hit(0, 80) == HTMAXBUTTON && !window.Animating(),
            "reduced motion applies the final hit geometry immediately");
    SetWindowLongPtrW(hwnd, GWL_STYLE, style);
    DestroyWindow(hwnd);
}
