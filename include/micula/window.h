// Micula / window.h
//
// A Windows 11 window: Mica behind it, Direct2D on top of DirectComposition, and no
// child controls at all.
//
// Why the composition path rather than an HWND render target
// ----------------------------------------------------------
// Because of Mica, and Mica is not a colour -- it is a *material DWM draws behind the
// window*, sampled from the desktop wallpaper. For any of it to be visible the window
// has to hand DWM pixels with alpha in them, and an `ID2D1HwndRenderTarget` cannot:
// HWND render targets are documented as supporting `D2D1_ALPHA_MODE_IGNORE` only, so
// every pixel it produces is opaque and the material is covered by whatever the page
// painted. The first version of this file used one, painted an opaque `#F3F3F3`, and
// looked like a themed dialog rather than like a Windows 11 application.
//
// So the window is composed instead, the same way WinUI 3 composes its own:
//
//   WS_EX_NOREDIRECTIONBITMAP    no redirection surface, so nothing opaque is
//                                allocated for the window at all
//   swap chain for composition   B8G8R8A8 with DXGI_ALPHA_MODE_PREMULTIPLIED
//   DirectComposition visual     the swap chain's content, targeted at the HWND
//   DWMWA_SYSTEMBACKDROP_TYPE    DWMSBT_MAINWINDOW -- Mica
//
// The cost, and it is not small: **`WS_EX_NOREDIRECTIONBITMAP` means child HWNDs do
// not render.** There is no redirection surface for USER32 to draw them into. So the
// text field that used to be a real EDIT control is gone, and widgets.h has a drawn
// one in its place with its own caret, clipboard and IME handling. That is a real
// regression in exactly one control and it is the price of the whole window looking
// native rather than nearly native.
//
// What happens on a machine without Mica
// --------------------------------------
// `DWMWA_SYSTEMBACKDROP_TYPE` arrived in Windows 11 22H2 (22621). On anything older
// DwmSetWindowAttribute returns an error, `micaActive` stays false, and the page
// paints an opaque background instead -- the window still composes, it just has a flat
// colour where the material would be. Checked rather than assumed, because Windows 10
// and the first Windows 11 release are machines this window still has to appear on.
//
// The title bar is drawn too, and it has to be
// --------------------------------------------
// The first version of this file left the caption to DWM, on the reasoning that DWM
// draws a good one and a hand-drawn caption is where snap layouts and the window menu
// go to die. That reasoning was sound and the result was wrong: on a machine with
// "show accent colour on title bars" switched on -- which is a default on many
// installs -- DWM paints the caption a flat accent colour, and **the backdrop stops at
// the bottom of it**. The window body showed Mica and had a solid brick-red bar across
// the top. Half a Mica window looks worse than none.
//
// So the caption is ours: `WM_NCCALCSIZE` gives the whole window to the client area,
// the material then covers every pixel, and the title, the icon and the three buttons
// are painted in the same pass as the page. What that costs is spelled out at each
// handler below, and the two things worth not losing are kept rather than
// reimplemented -- `WM_NCHITTEST` still answers `HTMAXBUTTON` over the maximise
// button, so Windows 11's snap-layout flyout appears on hover, and `HTCAPTION`
// everywhere else, so dragging, double-click-to-maximise and the right-click window
// menu are still DefWindowProc's job.
//
// No accessibility. Every control is drawn and none publishes a UI Automation
// provider, so a screen reader sees one window and nothing in it. This is the largest
// known gap in Micula and it is stated here rather than papered over: a program that
// must be usable without sight should offer the same operations another way -- a
// command line, a config file -- until this is closed.

#pragma once

#include "theme.h"
#include "glyphs.h"                  // `Glyph`, the code point the painter's icon overloads take
#include "view.h"                   // the root widget a page builds into, and what a card puts a control in
#include "widget.h"                 // the tree: Widget, Layout, Spec -- see docs/layout.md
#include "drag_drop.h"

#include <d2d1_1.h>

#include "graphics.h"
#include "overlay.h"
#include <d3d11.h>
#include <dxgi1_2.h>
#include <dcomp.h>
#include <dwrite.h>
#include <dwmapi.h>
#include <imm.h>
#include <oleauto.h>                        // SysAllocString, SafeArray, the VARIANTs UIA is answered in
#include <uiautomationclient.h>             // the UIA_* property, pattern and control-type ids
#include <uiautomationcore.h>
#include <uiautomationcoreapi.h>
#include <wincodec.h>
#include <windowsx.h>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <functional>
#include <map>
#include "key_combination.h"
#include <memory>
#include <optional>
#include <string>
#include <vector>
#include <tuple>
#include <utility>
#include <limits>
#include <wrl/client.h>

#pragma comment(lib, "d2d1.lib")
#pragma comment(lib, "d3d11.lib")
#pragma comment(lib, "dxgi.lib")
#pragma comment(lib, "dcomp.lib")
#pragma comment(lib, "dwrite.lib")
#pragma comment(lib, "dwmapi.lib")
#pragma comment(lib, "imm32.lib")
// UIAutomationCore is not here on purpose: its four functions are looked up at run time, which is
// what keeps this file from adding a load-time dependency to every program that includes it. See
// the uiaapi namespace below.
#pragma comment(lib, "oleaut32.lib")      // SysAllocString, for the strings UIA is handed
#pragma comment(lib, "windowscodecs.lib")
// And the four a Visual Studio project links by default and a bare `cl` does not.
#pragma comment(lib, "user32.lib")
#pragma comment(lib, "gdi32.lib")
#pragma comment(lib, "ole32.lib")
#pragma comment(lib, "advapi32.lib")

namespace micula {

// ------------------------------------------------------------------ the DPI calls
//
// **Resolved at run time, and the reason is the same one frameclock::Resolve gives.**
//
// These three live in user32 and none of them has always been there:
//
//     GetDpiForWindow           Windows 10 1607 (14393)
//     GetSystemMetricsForDpi    Windows 10 1607
//     SetProcessDpiAwarenessContext  Windows 10 1703 (15063)
//
// Called directly they are bound by the loader, so a machine without one of them does
// not run a program that names it -- it ends the process with STATUS_ENTRYPOINT_NOT_FOUND
// before `wWinMain`, with no window and no message. A header library cannot know which
// Windows its host program promises to support, so it must not quietly raise that
// floor for it. The compositor clock in Window::Run is resolved the same way, for the
// same reason.
//
// The fallbacks are the pre-1607 answers, not stubs: system DPI for the window, the
// plain metrics call, and the process-wide awareness Windows 8.1 and Vista offer. A
// machine old enough to take them is a machine on which per-monitor DPI did not exist,
// so nothing is being taken away from it.
namespace dpiapi {

inline HMODULE User32() {
    static const HMODULE m = GetModuleHandleW(L"user32.dll");
    return m;
}

// Pixels per layout unit for the monitor this window is on; 96 when nothing can say.
inline UINT ForWindow(HWND hwnd) {
    using Fn = UINT(WINAPI *)(HWND);
    static const Fn fn = User32() ? (Fn)GetProcAddress(User32(), "GetDpiForWindow") : nullptr;
    if (fn) return fn(hwnd);
    // The system DPI, which is what every window had before per-monitor existed.
    HDC dc = GetDC(nullptr);
    const UINT d = dc ? (UINT)GetDeviceCaps(dc, LOGPIXELSX) : 96;
    if (dc) ReleaseDC(nullptr, dc);
    return d ? d : 96;
}

inline int SystemMetric(int index, UINT dpi) {
    using Fn = int(WINAPI *)(int, UINT);
    static const Fn fn =
        User32() ? (Fn)GetProcAddress(User32(), "GetSystemMetricsForDpi") : nullptr;
    if (fn) return fn(index, dpi);
    return GetSystemMetrics(index);
}

// Pixels per layout unit for the monitor a point is on, which is what something that has no window yet
// needs: a popup is asked for in the DIPs of the monitor it is going to land on, and the point it is
// being opened at is on that monitor. It has to be asked of the monitor rather than of a window --
// asking a window means making one first, in the wrong pixels.
//
// Shcore's `GetDpiForMonitor` is the only call that answers for a monitor, and it is loaded rather than
// linked for the same reason the awareness calls above are.
inline UINT ForPoint(POINT screen) {
    using Fn = HRESULT(WINAPI *)(HMONITOR, int, UINT *, UINT *);
    static const auto get = []() -> Fn {
        const auto module = LoadLibraryW(L"shcore.dll");
        return module ? reinterpret_cast<Fn>(GetProcAddress(module, "GetDpiForMonitor")) : nullptr;
    }();
    UINT x = 96, y = 96;   // 0 is MDT_EFFECTIVE_DPI
    if (get && SUCCEEDED(get(MonitorFromPoint(screen, MONITOR_DEFAULTTONEAREST), 0, &x, &y)) && x)
        return x;
    // Nothing can say: a machine before 8.1, where per-monitor DPI does not exist and every monitor is
    // the system's.
    HDC dc = GetDC(nullptr);
    const UINT d = dc ? (UINT)GetDeviceCaps(dc, LOGPIXELSX) : 96;
    if (dc) ReleaseDC(nullptr, dc);
    return d ? d : 96;
}

// Whether anything has said what this process's DPI awareness is yet: a manifest, a call by the
// program, or a previous window. Only an unaware process leaves it to Create to say, which is what
// happens on a launch with no manifest at all; anything else is an answer somebody meant, and a
// library that overrode a System-aware manifest would be the third party nobody asked for. A
// machine that cannot answer says yes, which leaves it exactly where it is -- and it is also a
// machine where per-monitor v2 does not exist to be set.
//
// Two ways of asking, because there is no one call for this. The process's own answer is shcore's
// GetProcessDpiAwareness, which arrived with Windows 8.1 and is loaded rather than linked here for
// the same reason EnablePerMonitorV2 loads it. The thread's answer is the user32 pair, and a
// thread's awareness is its process's until something overrides it -- which is true here by
// construction, because this runs before the window it is called from exists.
//
// (There is no GetProcessDpiAwarenessContext. This asked user32 for that name first, and asking is
// how it was found out: the process question and the thread question are different calls.)
inline bool AwarenessSettled() {
    // PROCESS_DPI_AWARENESS, spelled out because shellscalingapi.h is not otherwise wanted here:
    // 0 unaware, 1 system-aware, 2 per-monitor.
    using ProcessFn = HRESULT(WINAPI *)(HANDLE, int *);
    if (HMODULE sh = LoadLibraryW(L"shcore.dll"))
        if (auto get = (ProcessFn)GetProcAddress(sh, "GetProcessDpiAwareness")) {
            int aware = 0;
            if (SUCCEEDED(get(GetCurrentProcess(), &aware))) return aware != 0;
        }
    using CtxFn = DPI_AWARENESS_CONTEXT(WINAPI *)(void);
    using FromFn = DPI_AWARENESS(WINAPI *)(DPI_AWARENESS_CONTEXT);
    static const CtxFn context =
        User32() ? (CtxFn)GetProcAddress(User32(), "GetThreadDpiAwarenessContext") : nullptr;
    static const FromFn from = User32()
        ? (FromFn)GetProcAddress(User32(), "GetAwarenessFromDpiAwarenessContext") : nullptr;
    if (context && from) {
        const DPI_AWARENESS_CONTEXT c = context();
        if (c) return from(c) != DPI_AWARENESS_UNAWARE;
    }
    return true;
}

// Per-monitor v2 where it exists, and the best available awareness where it does not.
// Returns what it managed, for nobody in particular: the caller cannot do anything
// with the answer, and the manifest is what takes effect on a normal launch anyway.
inline void EnablePerMonitorV2() {
    using CtxFn = BOOL(WINAPI *)(DPI_AWARENESS_CONTEXT);
    if (User32())
        if (auto set = (CtxFn)GetProcAddress(User32(), "SetProcessDpiAwarenessContext"))
            if (set(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2)) return;
    // Windows 8.1: per-monitor v1, through shcore. Loaded rather than linked, so this
    // does not add a library to a build that would otherwise not need one.
    using AwareFn = HRESULT(WINAPI *)(int);
    if (HMODULE sh = LoadLibraryW(L"shcore.dll"))
        if (auto set = (AwareFn)GetProcAddress(sh, "SetProcessDpiAwareness"))
            if (SUCCEEDED(set(2))) return;             // PROCESS_PER_MONITOR_DPI_AWARE
    SetProcessDPIAware();
}

}  // namespace dpiapi

// The COM apartment, for the thread that makes a window.
//
// WIC needs it -- the caption icon and Window::Image go through it -- UI Automation needs it, and
// the OleInitialize that drag and drop will need requires this same apartment-threaded kind. It is
// what a program used to have to do by hand in wWinMain, and what it now only has to do if it
// wants to: a thread that is already in an apartment gets S_FALSE, which is the program's own
// initialisation, and this then owns nothing and uninitialises nothing.
//
// **Why here and not in App.** The first window is made before the App exists -- `Window w;
// w.Create(...); App app; app.Add(w);` is the shape every example has, and Window::Run is the same
// order in three lines -- so anything App did in its constructor would be a step too late.
//
// **Why not a global object.** Static initialisation order is not this library's to decide, a
// `static` inside an inline function is one per module in a header-only library, and an apartment
// belongs to a thread: a process-wide object owning a thread-affine resource is the wrong shape,
// which is the same reason App is not a singleton.
namespace detail {

struct ComApartment {
    ComApartment() {
        // S_OK is this thread's apartment being made now, and only that one is this object's to
        // take down again. S_FALSE is "already in one", which belongs to whoever put it there.
        const HRESULT hr = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
        owned = (hr == S_OK);
    }
    ~ComApartment() { if (owned) CoUninitialize(); }
    bool owned;
};

inline bool EnsureCom() {
    // One per thread, made on first use and destroyed as the thread ends -- which is exactly how
    // long an apartment lasts.
    thread_local ComApartment apartment;
    return apartment.owned;
}

}  // namespace detail

// DWM attributes that are not in every SDK header. Spelled out so this builds against
// whatever the machine has, and every call is checked -- an older Windows returns
// E_INVALIDARG for an attribute it does not know, which is the signal, not a failure.
constexpr DWORD kDwmImmersiveDarkMode = 20;
constexpr DWORD kDwmCornerPreference  = 33;
constexpr DWORD kDwmSystemBackdrop    = 38;
constexpr DWORD kDwmCornerRound       = 2;
// DWMWA_SYSTEMBACKDROP_TYPE's values, which the SDK this builds against may not name.
constexpr DWORD kDwmBackdropAuto       = 0;   // DWMSBT_AUTO: let DWM choose
constexpr DWORD kDwmBackdropNone       = 1;   // DWMSBT_NONE
constexpr DWORD kDwmBackdropMainWindow = 2;   // DWMSBT_MAINWINDOW == Mica
constexpr DWORD kDwmBackdropAcrylic    = 3;   // DWMSBT_TRANSIENTWINDOW
constexpr DWORD kDwmBackdropTabbed     = 4;   // DWMSBT_TABBEDWINDOW == Mica Alt

// The three system cursors, as wide resource ids. IDC_ARROW and its siblings are
// MAKEINTRESOURCE, which follows UNICODE -- in a program built without it they are
// narrow strings, and LoadCursorW refuses them. Micula calls the W functions
// throughout and must not depend on which way the program sets that macro.
inline const LPCWSTR kCursorArrow = MAKEINTRESOURCEW(32512);   // IDC_ARROW
inline const LPCWSTR kCursorIBeam = MAKEINTRESOURCEW(32513);   // IDC_IBEAM
inline const LPCWSTR kCursorHand  = MAKEINTRESOURCEW(32649);   // IDC_HAND

// The caption, in DIPs. 32 tall and 46 wide per button are Windows 11's own numbers --
// measured off its own windows rather than derived from SM_CYCAPTION, which still
// answers with the Windows 7 caption height plus a frame.
constexpr float kCaptionH    = 32.0f;
constexpr float kCaptionBtnW = 46.0f;
// How close to an edge counts as a resize grip. The frame is gone as far as the client
// area is concerned, so this is synthesised in WM_NCHITTEST.
constexpr float kResizeGrip  = 6.0f;
// How far a finger may wander and still be a tap, in DIPs: about what a fingertip is worth of error,
// and less than any gesture the window will recognize later. A mouse has no such number -- it is a
// machine pointing at a pixel -- and a pen has a small one, but this is not it.
constexpr float kTouchSlop   = 8.0f;

// ---- the system's own gesture recognition ---------------------------------------------------------
//
// A finger is not a mouse, and how far one may wander and still be a tap is not a number the library
// should be inventing: it, how fast a fling starts, how it dies and where it stops are all things
// Windows already decides -- in `InteractionContext`, the recognizer under the shell and under WinUI.
// Feed it a pointer's frames and it answers with the three things that would otherwise be guesses:
// `TAP` when a hand meant a click, `DRAG` when it meant a drag, and a manipulation whose delta is the
// movement -- with `INTERACTION_FLAG_INERTIA` set once the hand is gone and the system is coasting.
//
// Declared here rather than included, for the same reason UIAutomationCore is looked up rather than
// linked: MinGW-w64 ships no `interactioncontext.h` and no import library for these, so a static call
// would not build on that toolchain at all. What is below is copied from the SDK header, which is the
// only way to be sure of it -- a structure the system validates is not one to write from memory.
namespace icapi {
using Handle = void *;

// INTERACTION_ID
enum { kManipulation = 1, kTap = 2, kDrag = 5 };
// INTERACTION_FLAGS
enum { kBegin = 0x1, kEnd = 0x2, kCancel = 0x4, kInertia = 0x8 };
// INTERACTION_CONFIGURATION_FLAGS -- the low bits are reused per interaction, and **bit 0 of each is
// what enables that interaction at all**: the SDK's own `INTERACTION_CONTEXT_CONFIGURATION_DEFAULT`
// carries it next to every flag it sets, and a configuration without it recognizes nothing.
enum {
    kEnable = 0x1,
    kManipTranslationX = 0x2,
    kManipTranslationY = 0x4,
    kManipTranslationInertia = 0x20,
};

struct Config {
    UINT32 interaction;
    UINT32 enable;
};
struct Transform {
    float translationX, translationY, scale, expansion, rotation;
};
struct Velocity {
    float velocityX, velocityY, velocityExpansion, velocityAngular;
};
struct Manipulation {
    Transform delta;
    Transform cumulative;
    Velocity velocity;
    UINT32 railsState;
};
struct Tap {
    UINT32 count;
};
struct CrossSlide {
    UINT32 flags;
};
struct Output {
    UINT32 interactionId;
    UINT32 interactionFlags;
    UINT32 inputType;
    float x, y;
    union {
        Manipulation manipulation;
        Tap tap;
        CrossSlide crossSlide;
    } arguments;
};

using OutputCallback = void (WINAPI *)(void *clientData, const Output *output);

// `NInput.dll`, and not any of the modules a first guess would reach for: the symbols are in the SDK's
// `ninput.lib`, whose import table names that one module, and neither `user32.dll` nor `OneCoreUAP.dll`
// exports a single one of them. Loaded rather than linked for the same reason as above: MinGW-w64 has
// no import library for it either.
inline FARPROC Lookup(const char *name) {
    static HMODULE module = LoadLibraryW(L"NInput.dll");
    return module ? GetProcAddress(module, name) : nullptr;
}

struct Api {
    HRESULT(WINAPI *Create)(Handle *out);
    HRESULT(WINAPI *Destroy)(Handle context);
    HRESULT(WINAPI *Configure)(Handle context, UINT32 count, const Config *config);
    HRESULT(WINAPI *Callback)(Handle context, OutputCallback callback, void *clientData);
    HRESULT(WINAPI *AddPointer)(Handle context, UINT32 pointerId);
    HRESULT(WINAPI *RemovePointer)(Handle context, UINT32 pointerId);
    HRESULT(WINAPI *Process)(Handle context, UINT32 entries, UINT32 pointers,
                             const POINTER_INFO *frames);
    HRESULT(WINAPI *Reset)(Handle context);

    Api()
        : Create((decltype(Create))Lookup("CreateInteractionContext")),
          Destroy((decltype(Destroy))Lookup("DestroyInteractionContext")),
          Configure((decltype(Configure))Lookup("SetInteractionConfigurationInteractionContext")),
          Callback((decltype(Callback))Lookup("RegisterOutputCallbackInteractionContext")),
          AddPointer((decltype(AddPointer))Lookup("AddPointerInteractionContext")),
          RemovePointer((decltype(RemovePointer))Lookup("RemovePointerInteractionContext")),
          Process((decltype(Process))Lookup("ProcessPointerFramesInteractionContext")),
          Reset((decltype(Reset))Lookup("ResetInteractionContext")) {}

    bool Ready() const {
        return Create && Destroy && Configure && Callback && AddPointer && RemovePointer && Process &&
               Reset;
    }
};

inline const Api &Get() {
    static const Api api;
    return api;
}
}  // namespace icapi

// Defined beside the frame clock further down, and declared here because the input path is written
// before it: a fling is a speed, and a speed is a distance over a time.
inline double MonotonicSeconds();

// ---------------------------------------------------------------- Painter

// Everything drawn goes through one of these. It holds the device context, the fonts
// and the palette, plus a single reusable solid-colour brush.
//
// One brush, recoloured per call, rather than a brush per colour. Creating a brush is
// cheap in Direct2D and the alternative -- a cache keyed by colour -- is a table that
// has to be invalidated on every theme change and on every device loss, which is two
// more places to get wrong for no measurable gain in a window that repaints when
// somebody moves the mouse.
struct Painter {
    ID2D1DeviceContext   *rt = nullptr;
    ID2D1SolidColorBrush *br = nullptr;
    const Fonts   *font = nullptr;
    const Palette *pal  = nullptr;

    D2D1::Matrix3x2F Save() const { D2D1::Matrix3x2F m; rt->GetTransform(&m); return m; }
    void Restore(const D2D1_MATRIX_3X2_F &m) const { rt->SetTransform(m); }
    void PushClip(const RectF &r) const { rt->PushAxisAlignedClip(r, D2D1_ANTIALIAS_MODE_ALIASED); }
    void PopClip() const { rt->PopAxisAlignedClip(); }
    void FillEllipse(float x, float y, float rx, float ry, const ColorF &color) const {
        rt->FillEllipse(D2D1::Ellipse(Point(x, y), rx, ry), Brush(color));
    }

    ID2D1Brush *Brush(const D2D1_COLOR_F &c) const { br->SetColor(c); return br; }

    void Fill(const D2D1_RECT_F &r, const D2D1_COLOR_F &c) const {
        rt->FillRectangle(r, Brush(c));
    }
    void FillRound(const D2D1_RECT_F &r, float radius, const D2D1_COLOR_F &c) const {
        rt->FillRoundedRectangle(D2D1::RoundedRect(r, radius, radius), Brush(c));
    }
    // Stroked on the *inside* of the rectangle, and the corner comes in with it.
    //
    // Two things this gets right that a plain DrawRoundedRectangle does not. A 1-DIP stroke
    // centred on the edge straddles the pixel boundary and comes out as two half-covered rows of
    // pixels, which at 100% scaling reads as a blurry grey line instead of a crisp one -- so the
    // rectangle is inset by half of it. And the radius has to be reduced by the same half, or the
    // four curves stop being concentric with the shape they follow: the edge of an 8-DIP corner,
    // inset by 0.5, is a 7.5-DIP corner. That arithmetic -- outer radius minus the margin between
    // the two shapes is the inner radius -- is the same one `Panel` does for its border, and
    // anything else shows as a corner that is not quite round where the stroke meets it.
    void StrokeRound(const D2D1_RECT_F &r, float radius, const D2D1_COLOR_F &c,
                     float width = 1.0f) const {
        StrokeRound(r, radius, c, width, StrokePattern::Solid);
    }
    void StrokeRound(const RectF &r, float radius, const ColorF &c,
                     float width, StrokePattern pattern) const {
        const D2D1_RECT_F in = { r.left + width / 2, r.top + width / 2,
                                 r.right - width / 2, r.bottom - width / 2 };
        const float rad = radius > width / 2 ? radius - width / 2 : 0.0f;
        const auto style = MakeStrokeStyle(pattern);
        rt->DrawRoundedRectangle(D2D1::RoundedRect(in, rad, rad), Brush(c), width, style.Get());
    }
    void Line(float x0, float y0, float x1, float y1, const D2D1_COLOR_F &c,
              float width = 1.0f) const {
        Line(x0, y0, x1, y1, c, width, StrokePattern::Solid);
    }
    void Line(float x0, float y0, float x1, float y1, const ColorF &c,
              float width, StrokePattern pattern) const {
        const auto style = MakeStrokeStyle(pattern);
        rt->DrawLine(Point(x0, y0), Point(x1, y1), Brush(c), width, style.Get());
    }

private:
    Microsoft::WRL::ComPtr<ID2D1StrokeStyle> MakeStrokeStyle(StrokePattern pattern) const {
        if (pattern == StrokePattern::Solid) return {};
        const bool dotted = pattern == StrokePattern::Dot;
        auto properties = D2D1::StrokeStyleProperties();
        properties.dashStyle = dotted ? D2D1_DASH_STYLE_DOT : D2D1_DASH_STYLE_DASH;
        properties.dashCap = dotted ? D2D1_CAP_STYLE_ROUND : D2D1_CAP_STYLE_FLAT;
        Microsoft::WRL::ComPtr<ID2D1Factory> factory;
        rt->GetFactory(factory.GetAddressOf());
        Microsoft::WRL::ComPtr<ID2D1StrokeStyle> style;
        factory->CreateStrokeStyle(properties, nullptr, 0, style.GetAddressOf());
        return style;
    }

public:
    // The shadow a surface over the page casts: a flyout, a dialog, a menu, a pane arriving.
    //
    // Fluent's is a blur, and there is no cheap real blur in Direct2D without an effect and a layer
    // per frame -- so this is a stack of rounded rectangles at a fraction of a per cent each, the
    // largest and faintest outermost, which read as one falloff. It has to be a stack: five at four
    // per cent was a black band with an edge on it, and the outermost step has to be faint enough to
    // disappear rather than to end.
    //
    // `reach` is how far it spreads and `drop` how far it sits below the surface, so that the light
    // reads as being above. **What reads as height is the spread rather than the darkness**: over a
    // dim, a merely darker shadow has nowhere left to be darker *than*.
    //
    // `strength` is how much darkness has piled up where the shadow meets the surface. Fluent's own
    // numbers are the reference: its ambient shadow is a blur of 8 with no offset at 20 per cent,
    // and on Windows the sharp half of the pair -- `blur 64, y 32` at the high end -- is replaced by
    // the 1-DIP stroke every elevation in Windows 11 has. So a dialog over a dim wants a *tighter*
    // shadow than it looks like it should, plus a contour somebody can see; a flyout wants a narrow
    // one and no stroke, because the page it hangs off is already the contrast.
    //
    // `opacity` fades the whole thing with whatever the caller is already animating. A surface that
    // fades while its shadow stays is the one thing that gives a fade away.
    void Shadow(const D2D1_RECT_F &r, float radius, float opacity = 1.0f, float reach = 14.0f,
                float drop = 4.0f, int layers = 12, float strength = 0.11f) const {
        for (int i = layers; i >= 1; i--) {
            const float e = reach * (float)i / (float)layers;
            // Quadratic, not one alpha for every layer. A flat stack has an outermost layer as dark
            // as its innermost, so a long shadow *ends* on a step rather than fading into the
            // surface -- the one edge that gives a fake blur away, and the reason the weights square
            // as they go out. They sum to about a third of the layers, which is where the divisor
            // comes from: what lands on the surface is `strength`, whatever `layers` is.
            const float w = (float)(layers - i + 1) / (float)layers;
            FillRound({ r.left - e, r.top - e + drop, r.right + e, r.bottom + e + drop },
                      radius + e, Rgb(0x000000, strength * opacity * w * w * 3.0f / (float)layers));
        }
    }
    // A panel whose four corners are chosen one by one, and whose border runs along any
    // combination of its edges -- WinUI's content layer is one rounded corner, three square ones,
    // a border along the two edges that face the rest of the window, and none along the two that
    // are the window.
    //
    // The shape is a path because it has to be: `FillRoundedRectangle` takes one radius for all
    // four corners, and a page's layer has exactly one of them rounded. Drawing it as a rounded
    // rectangle with the square corners patched on over the top is the same picture for an opaque
    // colour -- and a band of a lighter colour down every edge it passes for a translucent one,
    // which is what a layer colour is: two coats in one place and one everywhere else. Over Mica
    // that is a hint; over Acrylic it is a band you can measure.
    //
    // The path is built per call rather than cached, which is what a page with a handful of
    // panels can afford. A page that draws hundreds of them wants its own cache.
    // Shared by panel painting and a container's rounded clip. The caller owns the geometry.
    ID2D1PathGeometry *PanelPath(const D2D1_RECT_F &box, const Corners &k,
                               unsigned on = edge::kAll) const {
        ID2D1Factory *factory = nullptr;
        rt->GetFactory(&factory);
        if (!factory) return nullptr;
        float tl = k.r[0], tr = k.r[1], bottomRight = k.r[2], bl = k.r[3];
        // No two radii on one side may overlap, or the curve crosses itself and the fill comes
        // out inside out. XAML scales the pair down the same way.
        const float w = box.right - box.left, h = box.bottom - box.top;
        if (tl + tr > 0.0f) { const float s = (std::min)(1.0f, w / (tl + tr)); tl *= s; tr *= s; }
        if (bl + bottomRight > 0.0f) { const float s = (std::min)(1.0f, w / (bl + bottomRight)); bl *= s; bottomRight *= s; }
        if (tl + bl > 0.0f) { const float s = (std::min)(1.0f, h / (tl + bl)); tl *= s; bl *= s; }
        if (tr + bottomRight > 0.0f) { const float s = (std::min)(1.0f, h / (tr + bottomRight)); tr *= s; bottomRight *= s; }
        const D2D1_POINT_2F pt[9] = {
            D2D1::Point2F(box.left + tl, box.top),     D2D1::Point2F(box.right - tr, box.top),
            D2D1::Point2F(box.right, box.top + tr),    D2D1::Point2F(box.right, box.bottom - bottomRight),
            D2D1::Point2F(box.right - bottomRight, box.bottom), D2D1::Point2F(box.left + bl, box.bottom),
            D2D1::Point2F(box.left, box.bottom - bl),  D2D1::Point2F(box.left, box.top + tl),
            D2D1::Point2F(box.left + tl, box.top),
        };
        const float rad[8] = { 0.0f, tr, 0.0f, bottomRight, 0.0f, bl, 0.0f, tl };
        const bool lit[8] = {
            (on & edge::kTop) != 0,
            (on & edge::kTop) != 0 && (on & edge::kRight) != 0,
            (on & edge::kRight) != 0,
            (on & edge::kRight) != 0 && (on & edge::kBottom) != 0,
            (on & edge::kBottom) != 0,
            (on & edge::kBottom) != 0 && (on & edge::kLeft) != 0,
            (on & edge::kLeft) != 0,
            (on & edge::kLeft) != 0 && (on & edge::kTop) != 0,
        };
        ID2D1PathGeometry *path = nullptr;
        if (FAILED(factory->CreatePathGeometry(&path)) || !path) { factory->Release(); return nullptr; }
        ID2D1GeometrySink *sink = nullptr;
        if (FAILED(path->Open(&sink)) || !sink) { path->Release(); factory->Release(); return nullptr; }
        for (int i = 0; i < 8;) {
            if (!lit[i]) { i++; continue; }
            int j = i;
            while (j < 8 && lit[j]) j++;
            sink->BeginFigure(pt[i], D2D1_FIGURE_BEGIN_FILLED);
            for (int p = i; p < j; p++) {
                if (rad[p] > 0.0f)
                    sink->AddArc(D2D1::ArcSegment(pt[p + 1], D2D1::SizeF(rad[p], rad[p]), 0.0f,
                                                  D2D1_SWEEP_DIRECTION_CLOCKWISE,
                                                  D2D1_ARC_SIZE_SMALL));
                else
                    sink->AddLine(pt[p + 1]);
            }
            sink->EndFigure(D2D1_FIGURE_END_OPEN);
            i = j;
        }
        sink->Close();
        sink->Release();
        factory->Release();
        return path;
    }

    void Panel(const D2D1_RECT_F &r, const Corners &c, const D2D1_COLOR_F &fill,
               const D2D1_COLOR_F &border = D2D1::ColorF(0, 0.0f),
               unsigned edges = edge::kAll, float width = 1.0f) const {
        // The fill is the whole shape whatever the border covers, and an open figure is filled as
        // if it were closed, which is what makes the two share one builder.
        if (ID2D1PathGeometry *p = PanelPath(r, c)) {
            rt->FillGeometry(p, Brush(fill));
            p->Release();
        }
        if (border.a > 0.0f && width > 0.0f && edges != 0) {
            // Inset by the stroke and drawn on that edge, which is what StrokeRound does with a
            // rectangle: a stroke centred on the edge is two half-covered rows of pixels.
            const D2D1_RECT_F in = { r.left + width / 2, r.top + width / 2,
                                     r.right - width / 2, r.bottom - width / 2 };
            Corners k = c;
            for (float &rad : k.r) rad = rad > width / 2 ? rad - width / 2 : 0.0f;
            if (ID2D1PathGeometry *p = PanelPath(in, k, edges)) {
                rt->DrawGeometry(p, Brush(border), width);
                p->Release();
            }
        }
    }

    // One line, vertically centred in `r`, clipped. CLIP is on because a string that
    // overflows its box should be cut, not painted over the control next to it -- an
    // overflowing label that silently draws across its neighbour is the hardest kind
    // of layout fault to see in a screenshot.
    void Text(const std::wstring &s, const D2D1_RECT_F &r, IDWriteTextFormat *fmt,
              const D2D1_COLOR_F &c) const {
        if (s.empty()) return;
        rt->DrawText(s.c_str(), (UINT32)s.size(), fmt, r, Brush(c),
                     D2D1_DRAW_TEXT_OPTIONS_CLIP);
    }

    // A glyph: the same drawing, cut to one code point. **This overload is where the type turns
    // back into the drawing it stands for** -- `Glyph` is what keeps a code point out of the slots
    // that want words, and a control that draws a constant of its own no longer has to say
    // anything about strings to do it. One unit fits a small string, so nothing is allocated.
    void Text(const Glyph &g, const D2D1_RECT_F &r, IDWriteTextFormat *fmt,
              const D2D1_COLOR_F &c) const {
        if (g.empty()) return;
        Text(std::wstring(g.Code()), r, fmt, c);
    }

    // A laid-out paragraph: wraps, and reports how tall it came out so the caller can
    // put the next thing under it.
    //
    // `clip` matters more than it looks. A text layout is drawn from its origin and
    // pays no attention to the height of the rectangle it was measured against, so a
    // two-line string in a one-line box draws its second line over whatever is below.
    float TextWrapped(const std::wstring &s, const D2D1_RECT_F &r, IDWriteTextFormat *fmt,
                      const D2D1_COLOR_F &c, bool measureOnly = false,
                      bool clip = false) const {
        if (s.empty()) return 0.0f;
        IDWriteTextLayout *layout = nullptr;
        if (FAILED(font->dw->CreateTextLayout(s.c_str(), (UINT32)s.size(), fmt,
                                              r.right - r.left, 100000.0f, &layout)) || !layout)
            return 0.0f;
        layout->SetWordWrapping(DWRITE_WORD_WRAPPING_WRAP);
        layout->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_NEAR);
        DWRITE_TEXT_METRICS m = {};
        layout->GetMetrics(&m);
        if (!measureOnly) {
            if (clip) rt->PushAxisAlignedClip(r, D2D1_ANTIALIAS_MODE_ALIASED);
            rt->DrawTextLayout(D2D1::Point2F(r.left, r.top), layout, Brush(c),
                               D2D1_DRAW_TEXT_OPTIONS_NONE);
            if (clip) rt->PopAxisAlignedClip();
        }
        layout->Release();
        return m.height;
    }

    // The same paragraph, centred: line by line in the box, and as a block in it. What an empty
    // panel has to say is one line of grey in the middle of a lot of nothing, and the wrapped
    // one above cannot say it -- the alignment of the lines belongs to the text format, which is
    // shared, so centring here means a layout of its own.
    //
    // Clipped, because a paragraph that does not fit is a layout fault and drawing it outside the
    // panel it belongs to hides the fault on somebody else's control.
    float TextWrappedCentred(const std::wstring &s, const D2D1_RECT_F &r, IDWriteTextFormat *fmt,
                             const D2D1_COLOR_F &c) const {
        if (s.empty()) return 0.0f;
        const float w = r.right - r.left;
        if (w <= 0.0f || r.bottom <= r.top) return 0.0f;
        IDWriteTextLayout *layout = nullptr;
        if (FAILED(font->dw->CreateTextLayout(s.c_str(), (UINT32)s.size(), fmt, w, 100000.0f,
                                              &layout)) || !layout)
            return 0.0f;
        layout->SetWordWrapping(DWRITE_WORD_WRAPPING_WRAP);
        layout->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_NEAR);
        layout->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_CENTER);
        DWRITE_TEXT_METRICS m = {};
        layout->GetMetrics(&m);
        // Centred as a block by hand: a layout is drawn from its origin downwards and takes no
        // notice of the height it was measured against, and the height it reports is the one its
        // own lines came to.
        const float top = r.top + ((r.bottom - r.top) - m.height) * 0.5f;
        rt->PushAxisAlignedClip(r, D2D1_ANTIALIAS_MODE_ALIASED);
        rt->DrawTextLayout(D2D1::Point2F(r.left, top), layout, Brush(c), D2D1_DRAW_TEXT_OPTIONS_NONE);
        rt->PopAxisAlignedClip();
        layout->Release();
        return m.height;
    }

    // How wide a single line wants to be. Buttons size themselves from this rather
    // than from a guess, which is what keeps a Chinese label and an English one both
    // fitting without a magic constant per string.
    //
    // Measured once per string and format and kept there -- see Fonts::Measure. Every
    // caller here is either laying a control out or drawing one, and both of those ask
    // again next frame with the same string: a label's width is not a per-frame
    // question, and answering it is a DirectWrite layout and a shaping pass.
    float MeasureWidth(const std::wstring &s, IDWriteTextFormat *fmt) const {
        return font->Measure(fmt, s);
    }

    // Keep the leading text visible when even the unshifted title needs clipping.
    void AlignTitle(RectF &box, TextAlign align, const std::wstring &title,
                    IDWriteTextFormat *format, float iconSpace = 0) const {
        if (align == TextAlign::Left) return;
        const float slack = (std::max)(0.f, Width(box) - iconSpace - MeasureWidth(title,format));
        box.left += align == TextAlign::Center ? slack * 0.5f : slack;
    }

    // The same question for a glyph, which is what a control that centres an icon asks -- a
    // glyph does not fill its advance, so where it goes in its box is a measurement.
    float MeasureWidth(const Glyph &g, IDWriteTextFormat *fmt) const {
        if (g.empty()) return 0.0f;
        return font->Measure(fmt, std::wstring(g.Code()));
    }
};

// ---------------------------------------------------------------- Layer

struct Window;
struct App;
// A control that floats over the page. Forward-declared for Widget::AsLayer(), and defined here,
// after the painter it draws its dim with.
struct Layer;

// A control that floats over the page: a dialog, a flyout, a menu, a tip.
//
// Under the tree this is a small class, because most of what it used to do is what a child *is*.
// It used to live in a flat list, where the controls that came out with it were somewhere else in
// that list and had to be marked with `leavingWith`, and where it had to be added *before* them
// with a lower `z` so that the paint order and the hit-test order agreed about what was on top.
// A layer's contents are its children now, and that one fact replaces all of it: the fade takes the
// subtree, the window drops the subtree when the fade is over, the hit test reaches it first
// because it is later in the order, and a screen reader reads those controls as the layer's
// children -- which is the thing a flat list could never say.
//
// What is left is the part that is not structure:
//
//   - `modal` takes the input *under* it. The rectangle of a page-level layer is the page, so a
//     click that is not on something the layer put there lands on the layer and stops there.
//   - `lightDismiss` closes it when a click misses it. `dismissOnDeactivate` can set a separate
//     policy for loss of window activation. An unset policy preserves the layer's existing
//     `Dismiss()` behavior.
//
//     **It is off by default, and having it as a switch at all is the point.** A click that misses
//     a flyout closing it is what a flyout is; a question that has to be answered -- *this file has
//     unsaved changes* -- is not answered by a stray click on the dim, and Windows draws the same
//     line: `Popup` carries `IsLightDismissEnabled`, which a flyout turns on, while `ContentDialog`
//     has no property of the kind and can only be answered with a button.
//   - `smoke` dims what is behind it, and it arrives by fading in -- itself, its dim and the
//     controls on it, as one group -- rather than appearing whole on the next frame.
//
// The rectangle stops at the caption bar, and that now needs no arithmetic: a layer is added to the
// widget it covers, and that widget starts below the caption. Dragging the window, double-clicking
// the caption and the Windows 11 snap-layout flyout therefore all keep working with a modal open.
struct Layer : Widget {
    bool modal = true;
    bool lightDismiss = false;
    std::optional<bool> dismissOnDeactivate;
    bool smoke = false;
    // Keep picker focus by default. Form layers can commit an edit on blank presses.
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
    virtual D2D1_RECT_F Body() const { return rect; }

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

    // A dismissal request outside the layer follows its light-dismiss policy.
    void Dismiss() override {
        if (lightDismiss && onDismiss) Close();
    }

    void OnWindowDeactivated() override {
        if (!dismissOnDeactivate.has_value()) {
            Dismiss();
        } else if (*dismissOnDeactivate && onDismiss) {
            Close();
        }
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
    virtual bool ShortcutInput(UINT, WPARAM, LPARAM) { return false; }
    virtual Widget *DefaultButton() { return nullptr; }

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

// Tightly packed rows of premultiplied BGRA8 pixels.
struct ImagePixels {
    UINT width = 0;
    UINT height = 0;
    std::vector<BYTE> bytes;
};

// Requires COM on the calling thread. No window or graphics device is needed.
inline std::shared_ptr<const ImagePixels> DecodeImage(
    const std::wstring &path, UINT maxW = 0, UINT maxH = 0);
// The encoded bytes must remain valid and unchanged until this call returns.
inline std::shared_ptr<const ImagePixels> DecodeImageFromMemory(
    const void *data, std::size_t size, UINT maxW = 0, UINT maxH = 0);
// Reads an RCDATA resource by numeric ID. A null module means the current EXE.
inline std::shared_ptr<const ImagePixels> DecodeImageResource(
    HMODULE module, UINT resourceId, UINT maxW = 0, UINT maxH = 0);

// The window used to walk its *widgets* instead and ask each one `OnTimer(id)`, which required
// any owner to be in that list: a scroll bar inside a drop-down is not, so its timers arrived
// nowhere at all -- silently -- and the drop-down carried a forwarder to work around it.
//
// **A timer belongs to a surface**, and it is the surface that owns the id and keeps the list: a menu
// has as much right to a repeating callback as a window does. See `Surface::TakeTimerId`.
struct Surface;
class Timer {
public:
    Timer() = default;
    Timer(const Timer &) = delete;
    Timer &operator=(const Timer &) = delete;
    ~Timer();
    // Starts it, or moves it: `fn` runs `ms` from now, and again every `ms` -- a Windows timer
    // repeats until it is stopped. Called on the surface's thread, like everything else here.
    void Start(Surface *s, UINT ms, std::function<void()> fn);
    // Ends it, and gives the id back. Safe to call from inside the callback.
    void Stop();
    bool Running() const { return host != nullptr; }
    // One `WM_TIMER`: true when the id was this timer's.
    bool Handle(UINT_PTR which);
private:
    Surface *host = nullptr;
    UINT_PTR id = 0;
    std::function<void()> tick;
};

// ---------------------------------------------------------------- Surface
//
// **A top-level thing that draws.** A window is one, and so is a menu or a tip, and what they have in
// common is all that is here: a window handle, a composition surface to draw into, a tree of widgets
// painted onto it, and the clock that decides when a frame runs. Everything that is *only* a window's
// -- its caption, the furniture in its client area, the automation tree it publishes -- stays in
// `Window`.
//
// The split exists because the application loop has to turn frames for more than one of them. A menu
// opens over a window without stopping it, so a menu cannot be a modal loop of its own: it is another
// surface, and `App` frames it the same way it frames the window underneath. See `App::Run`.
//
// **The device is not here, and neither is the look.** Direct3D, Direct2D and the composition device
// belong to the process (`graphics.h`), and so do the palette and the fonts, which a surface reaches
// through `pal` and `fonts`. What is per surface is the swap chain and the few objects that draw into
// it -- which is all a second window costs.
struct Surface {
    HWND hwnd = nullptr;
    UINT dpi  = 96;
    // **Whether the caller is the thread that owns this surface** -- the one that made the window and
    // pumps its frames, which is the only thread the tree and the widgets in it belong to. Asked by the
    // accessibility tree, which UIAutomationCore calls from a thread of its own: see `InvokeSync`, and
    // `UiaElement::OnFrame`, which is what puts a call back where it belongs.
    //
    // **A surface with no window has no other thread either**, and says so: a provider is asked directly
    // by a check that never made a window (see the examples' `--check`), on the thread that would have
    // owned it. There is nothing to marshal to there, and answering "not available" to every question
    // would be a lie about the tree rather than a fact about a thread.
    bool OnUiThread() const {
        if (!hwnd) return true;
        return GetWindowThreadProcessId(hwnd, nullptr) == GetCurrentThreadId();
    }
    // **A call brought to this surface's own thread, and waited for.** See the note where it is defined,
    // and `UiaElement::OnFrame`, which is its only caller. False when the call could not be made at all.
    bool InvokeSync(std::function<void()> fn);
    // The palette and the fonts are the process's, and these are references into them: a menu has the
    // same colours and the same text formats as the window it opens over, without asking that window
    // for them -- it may have no window to ask.
    Palette &pal = CurrentPalette();
    Fonts   &fonts = CurrentFonts();
    // The app this surface is registered with, or null: the loop that turns its frames. Set by
    // `App::Add`, cleared by `App::Remove` and by the App's own destructor -- which is what makes the
    // order the two of them die in not matter. A surface with no app runs its own frames, see `Run`.
    App *app = nullptr;

    // **The surface, which is this one's own half of the stack**, torn down in the reverse of the
    // order it is built in.
    ID2D1DeviceContext   *dc    = nullptr;
    IDXGISwapChain1      *swap  = nullptr;
    ID2D1Bitmap1         *target = nullptr;
    IDCompositionTarget  *compTarget = nullptr;
    IDCompositionVisual  *compVisual = nullptr;
    ID2D1SolidColorBrush *brush = nullptr;
    // Borrowed until eviction, invalidation, or device release. AddRef to retain it.
    ID2D1Bitmap1 *Image(const std::wstring &path, UINT maxW);
    ID2D1Bitmap1 *Image(const std::wstring &path, UINT maxW, UINT maxH);
    ID2D1Bitmap1 *Image(const std::shared_ptr<const ImagePixels> &pixels);
    // UI thread, after Create(). Initializes the drawing context if needed.
    ID2D1Bitmap1 *PrepareImage(const std::wstring &path, UINT maxW = 0, UINT maxH = 0);
    HRESULT LastImageResult() const { return lastImageResult; }
    void SetImageCacheLimit(std::size_t entries);
    void InvalidateImage(const std::wstring &path);

    using ImageKey = std::tuple<std::wstring, UINT, UINT, std::shared_ptr<const ImagePixels>>;
    struct ImageEntry {
        Microsoft::WRL::ComPtr<ID2D1Bitmap1> bitmap;
        std::uint64_t lastUsed;
    };
    std::map<ImageKey, ImageEntry> images;
    std::size_t imageCacheLimit = 128;
    std::uint64_t imageCacheClock = 0;
    void TrimImageCache(std::size_t limit);
    HRESULT lastImageResult = S_OK;
    ID2D1Bitmap1 *CachedImage(ImageKey key);
    ID2D1Bitmap1 *iconBitmap = nullptr;

    // The tree, and the one widget a page builds into: the client area, which is WinUI's
    // `Window::Content`. Everything a page adds is under it.
    std::unique_ptr<Widget> content;
    // The tree owes an arrangement: set by Widget::InvalidateLayout and by anything that changes a
    // widget's size or a layout's spec, cleared by the arrange pass. One flag for the whole tree,
    // because an arrangement is one walk from the root -- a widget whose parent has not been arranged
    // has no rectangle whose subtree could be arranged on its own.
    bool layoutDirty = true;
    bool layerCleanupPending = false;

    // **How many times this surface's device-tied resources have been thrown away.** A widget that keeps
    // something made from the device -- a bitmap, a colour brush a text layout draws a run with -- has no
    // other way to hear that it is gone: the tree has no device-lost walk, and rebuilding per paint would
    // be paying per frame for something that changes maybe once a session. So it records this number
    // beside what it cached and rebuilds when it has moved. See `ReleaseDevice`, which is the one place
    // it changes, and `TextBox`, which is the first thing to need it.
    unsigned deviceGen = 0;

    // The animation clock, and it is QueryPerformanceCounter rather than GetTickCount64 for a measured
    // reason: GetTickCount64's resolution is the system tick, 15.6 ms, so every dt it can report is 0,
    // 15.6 or 31.2 -- the quantisation is the same size as the frame, and the motion inherits it as a
    // stutter. Measured before this changed: frame gaps of 2 to 35 ms, median 24.
    LARGE_INTEGER qpcFreq = {};
    LARGE_INTEGER qpcLast = {};
    // True while the frame loop is the thing running, rather than GetMessage. Read by a page that needs
    // to know whether a value it was handed should animate or land when it lays itself out.
    bool animOn = false;
    bool alive = true;

    float scale() const { return dpi / 96.0f; }
    float ClientW() const { RECT r; GetClientRect(hwnd, &r); return r.right / scale(); }
    float ClientH() const { RECT r; GetClientRect(hwnd, &r); return r.bottom / scale(); }

    // Whether any of this surface is on a screen at all: shown, not minimised, and not cloaked -- which
    // is what the system reports for a window on another virtual desktop, or one a shell has put away.
    // The frame loop asks this before it runs a frame; see `App::Run`, where the reason is.
    //
    // **Occlusion is not asked about and cannot be.** No query answers "is another window over this
    // one", and the guesses are worse than the waste: sampling points with WindowFromPoint is wrong for
    // a window that is partly covered, wrong for a layered one, and wrong for every window in a session
    // that is not the foreground one.
    bool Visible() const {
        if (!hwnd || !IsWindowVisible(hwnd) || IsIconic(hwnd)) return false;
        DWORD cloaked = 0;
        return FAILED(DwmGetWindowAttribute(hwnd, DWMWA_CLOAKED, &cloaked, sizeof(cloaked))) ||
               cloaked == 0;
    }

    // **Does this surface want a frame?** An arrangement it owes, a control on its way somewhere and a
    // page that asked for the timer are all the same answer to a loop, and this is where that answer
    // is written down once: `App::Moving` turns frames with it, `App::WantsFrame` answers a loop that
    // is not `Run` with it, and `Invalidate` follows it to decide whether to set an update region at
    // all. A surface nobody can see wants none -- which is why an animation in a minimised window
    // costs nothing, and why scrolling a control out of the viewport stops the frames it was using.
    bool WantsFrame() const {
        return Visible() && (layoutDirty || layerCleanupPending || Animating() || AnimationWanted());
    }

    // ---- input ------------------------------------------------------------------------------------
    // Three hands and one path. What a press, a move and a release *do* -- which widget is under them,
    // whether it takes the focus, what the widget's own callbacks are -- is written once and reached
    // from both message handlers, because a control that answers a mouse and not a finger is a control
    // with two behaviours to get wrong. What differs is only what a hand really differs in: a finger
    // has no hover, it has to stay put to be a click, and a second finger takes the first one's click
    // away. See `PressAt`, `MoveTo` and `ReleaseAt`.
    enum class Hand { Mouse, Finger, Pen };
    // **A gesture belongs to the hand that made it.** A mouse that moves while a finger is down must not
    // un-press what the finger pressed, nor drag what the finger is dragging -- and the two are usually
    // both on the machine, with the mouse resting somewhere else on the screen entirely.
    Hand capturing = Hand::Mouse;
    MouseButton captureButton = MouseButton::None;
    unsigned handledMouseButtons = 0;
    struct DragSession {
        LocalDrag source;
        std::optional<OleDrag> ole;
        DragPosition position;
        std::unique_ptr<Overlay> overlay;
        std::unique_ptr<Overlay> feedbackOverlay;
        Widget *target = nullptr;
        double started{};
        bool finishing{};
    };
    std::shared_ptr<DragSession> localDrag;
    UINT32 localDragPointer = 0;
    Widget *lastClickWidget = nullptr;
    std::uint64_t lastClickUid{};
    PointF lastClickPoint{};
    double lastClickTime{};
    const DragPosition *DragState() const { return localDrag && !localDrag->ole ? &localDrag->position : nullptr; }
    const LocalDrag *DragSource() const { return localDrag && !localDrag->ole ? &localDrag->source : nullptr; }
    const Widget *DragTarget() const {
        return localDrag && localDrag->position.target ? localDrag->target : nullptr;
    }
    RectF DrawnBox(const Widget *widget) const;
    bool UpdateLocalDrag(float x, float y, bool allowStart);
    std::optional<LocalDrop> ResolveLocalDrop(float x, float y);
    void EndLocalDrag();
    void DragRemoving(Widget *subtree);
    bool DragWidgetAttached(const Widget *widget) const;
    Widget *LiftedWidget() const;
    bool PresentDragOverlay(DragSession &session, Widget *lifted, float opacity);
    bool PresentDragFeedback(DragSession &session);

    Widget *capture = nullptr;    // the widget the pointer went down on
    Widget *focused = nullptr;
    // The IME's context for this window while it is put aside: zero when the focus is somewhere that can
    // be typed into, which is the state of every window until it is not. See `ParkIme`.
    HIMC imeParked = nullptr;
    // The touch pointer being followed, or 0. A pen is one pointer by definition and needs no such
    // thing; a finger does, because a second one is another pointer entirely.
    UINT32 finger = 0;
    // Where a press landed, in client DIPs: what a tap is measured against.
    float pressX = 0.0f, pressY = 0.0f;
    // **Where the pointer last was, whoever moved it.** Every coordinate the input path is handed is
    // kept here as it arrives, because a control that asks the pointer -- an open list's hovered row, a
    // pane's -- has to be answered with the last thing that happened, and under a finger that is not the
    // mouse: a touch does not move the mouse, so `GetCursorPos` answers with a place nobody is pointing
    // at. See `Widget::Cursor`.
    float pointerX = 0.0f, pointerY = 0.0f;
    // **And which hand put it there.** The position outlives the hand -- a finger that has lifted is
    // still the last thing that happened -- but "something is over this control" is a question only a
    // mouse answers. Set wherever `pointerX` is set. See `RefreshHover`.
    Hand pointerHand = Hand::Mouse;
    // **A drag no control has taken belongs to whatever above it scrolls.** See `Widget::Pans`. The
    // widget is decided once, when the movement says it is not a tap, and it keeps the gesture until the
    // hand lifts -- so a page that scrolled cannot leave the rest of the same movement to the container
    // above it.
    Widget *panning = nullptr;
    float panLastX = 0.0f, panLastY = 0.0f;
    double panLastT = 0.0;
    float panSpeedX = 0.0f, panSpeedY = 0.0f;

    // ---- what the system's recognizer says --------------------------------------------------------
    // The recognizer for the hand that is down, or null. One per gesture rather than one per surface: a
    // hand that has been recognised is over, and a fresh context has no state to inherit from it.
    icapi::Handle gesture = nullptr;
    UINT32 gestureId = 0;
    // The last frame that went in, handed back while the page coasts: the recognizer answers only while
    // frames keep arriving, and after the hand is gone those frames are this one, over and over.
    POINTER_INFO gestureFrame = {};
    // What it has said since the last time anyone acted on it. The callback runs inside `Process`, where
    // the tree must not be touched, so it records and the frame that carried it acts. See `GestureApply`.
    float gestureDx = 0.0f, gestureDy = 0.0f;
    bool gestureTap = false;      // the hand meant a click
    bool gestureDragging = false; // and it is a drag from here on, which no longer counts as a press
    bool gestureDone = false;     // the system has said CANCEL: nothing more is coming at all
    bool gestureLooked = false;   // the container above has been asked once, and asked only once
    int gestureIdle = 0;          // frames fed to the system in a row that came back with nothing

    // The recognizer and the three things done with it: one is opened as a hand goes down, given every
    // frame that hand produces and every frame of the coast after it, and destroyed once it has stopped
    // answering. All of it is the surface's, because a menu is touched as much as a window is.
    static void WINAPI Output(void *clientData, const icapi::Output *out);
    void GestureSay(const icapi::Output *out);
    bool GestureApply();
    void GestureBegin(UINT32 pointerId, const POINTER_INFO &info);
    bool GestureFeed(const POINTER_INFO &info);
    void GestureFinish();

    // Set when the keyboard was used to move focus. Windows only paints focus rings after somebody has
    // pressed Tab, and copying that is the difference between a window that looks calm on arrival and
    // one covered in rectangles.
    bool showFocusRing = false;
    bool caretOn = true;

    // ---- the surface --------------------------------------------------------------------------------
    // The device is the process's (see `graphics.h`); what is built here is what is this surface's own:
    // the context that draws, the brush everything is drawn with, and the target that puts it on screen.
    bool CreateDevice();
    bool CreateSizedResources();
    void ReleaseSizedResources();
    void ReleaseDevice();
    void ReleaseImages();
    void Resize();

    // ---- timers -----------------------------------------------------------------------------------
    // The timers this surface is running, and the ids they took -- see Timer, which is where both the
    // ids and the dispatch come from. Declared before the tree because a control's timer takes itself
    // out of this list as it stops, which happens while the controls are being destroyed.
    std::vector<Timer *> timers;
    std::vector<UINT_PTR> timerIds;
    UINT_PTR TakeTimerId();
    void GiveTimerId(UINT_PTR id);
    // **The caret's blink, and it is the surface's rather than a window's**: a caret belongs to the
    // focused widget, and the focus is the surface's, so a field in a menu blinks the same as a field
    // in a window. Started in `BeginPump`.
    Timer caretTimer;

    // ---- hit testing, and where a widget's space begins -------------------------------------------
    // These were the window's and were always about a tree rather than about a window: what is under a
    // point, where a widget's own space starts, and whether a layer is on its way out.
    //
    // A layer that is on its way out, if there is one. The surface takes no clicks while there is:
    // what is being dismissed is not a place to be pressed again, the controls on it are on their way
    // to being gone, and the tree under it was not clickable a moment ago either.
    Layer *LeavingLayer();
    Layer *LeavingIn(Widget *w);
    // The last child that covers the point, depth first -- the reverse of the order it is painted in, so
    // whatever is drawn on top is whatever the click reaches.
    Widget *HitTest(float x, float y);
    Widget *HitTestIn(Widget *w, float x, float y, bool for_hover = false, const Widget *skip = nullptr);
    Widget *HoverTarget(float x, float y) {
        if (capture) return capture;
        return content && !LeavingLayer() ? HitTestIn(content.get(), x, y, true) : nullptr;
    }
    // Where a widget's own space begins, in the surface's coordinates: the accumulated origins of its
    // ancestors. `LocalPoint` is a point taken into that space.
    D2D1_POINT_2F OriginOf(const Widget *w) const;
    // **Where a widget is on the screen, in pixels**: its box where it is *drawn* -- a placement in flight
    // is where the widget is -- carried into the client area by the origin of the space its rectangle is
    // measured in, and then out to the screen. The two steps every hit test in the library is made of, in
    // one place because two things ask it and the two must not be able to disagree: where a tip goes, and
    // where a menu goes.
    RECT ScreenBox(const Widget *w) const;
    // And a box *inside* it, for a tip that is about one row of a widget that draws a set of them: `local`
    // is in the same space the widget's own `rect` is -- the space a pointer hook is handed -- and travels
    // with the widget, including a placement that is still gliding. See `Widget::TipAt`.
    RECT ScreenBox(const Widget *w, const D2D1_RECT_F &local) const;
    D2D1_POINT_2F LocalPoint(const Widget *w, float x, float y) const {
        const D2D1_POINT_2F o = OriginOf(w);
        const PointF offset = w && w->parent ? w->parent->ChildVisualOffset(*w) : PointF{};
        return D2D1::Point2F(x - o.x - offset.x, y - o.y - offset.y);
    }

    // ---- the pointer, and what it does ------------------------------------------------------------
    // The whole input path, shared: a press finds the control under it and remembers it, a move drives
    // whatever that control is doing, a release decides whether it was a click. A menu needs all three,
    // so none of it is a window's business in particular.
    bool PressAt(float x, float y, Hand hand, MouseButton button = MouseButton::Left);
    bool MoveTo(float x, float y, Hand hand, bool contact);
    void ReleaseAt(Hand hand, MouseButton button = MouseButton::Left);
    Widget *PanTargetFor(Widget *w);
    // One widget is hovered and every other one is not. A walk rather than a loop over a list, and the
    // point of doing it from the frame rather than from a mouse message is that the widget which is *not*
    // under the pointer has to be told so whether or not it ever heard about a move: the tree can change
    // shape under a pointer that has not moved at all.
    bool RefreshHover();
    bool SetHover(Widget *w, Widget *over);
    // **Who the pointer is over**, and what anything outside the tree that follows from it hears. A
    // widget is told by its own `hover` flag -- that is what `SetHover` above writes -- and a tip is
    // told here, because a tip is a window of its own and nothing in the tree can tell it anything.
    // Kept rather than worked out on demand: the answer is wanted long after the move that produced it,
    // and the hit test needs a point to ask again with.
    Widget *hovered = nullptr;
    // Called when that changes, with the widget the pointer left and the one it arrived at. Either may
    // be null: a pointer that left the surface, or one that arrived where there is nothing to hover.
    // One callback rather than a list of them, because a surface has one tip at most and the tip is
    // the page's -- see `Tips` in tip.h, which is what sets it.
    std::function<void(Widget *was, Widget *now)> onHoverMoved;
    // **The tip's subject changed without the hover changing.** A widget that draws a set of things is one
    // widget whose tip depends on *where* in it the pointer is -- the row of a rail -- so the question a tip
    // asks is about the row rather than about the widget, and the row changing is not a hover change. Saying
    // so is what this is for: the widget that knows says it, and whoever is listening asks again. Not once
    // per move: a widget says it when the *answer* changes, which is the rule Windows' own hover tracking
    // uses -- a pointer that has not left the row it was hovering has not asked a new question.
    void TipChanged() { if (onHoverMoved) onHoverMoved(hovered, hovered); }
    // **The one way the hover changes**, so that the tree, the record of it and whoever is listening
    // cannot come to disagree. Returns whether anything needs repainting, like `SetHover` below.
    bool HoverTo(Widget *over);
    // **What a right-click asks for.** The surface is what hears the hand, so it is the surface that
    // asks; the answer is a widget's `contextMenu` filled and shown, which is `Menus` in menu.h. `w` is
    // the widget the hand was over, and `at` is where it was, in screen pixels -- the two things the menu
    // is placed by. True when one was opened.
    std::function<bool(Widget *w, POINT at)> onContextMenu;
    // The menu of `w`, or of the nearest widget above it that has one, opened at `at` in screen pixels.
    // False when nothing in that walk has a menu to show.
    bool ContextMenu(Widget *w, POINT at) { return w && onContextMenu && onContextMenu(w, at); }
    // **The input this surface is sent, before it looks at any of it.** A popup that is over this window
    // can take its input while it is up, which is exactly what a menu is: the menu is a window of its own --
    // it has to be able to leave this window's rectangle, and to exist with no window behind it at all --
    // and it must not take the *activation*, because that is what would dim the caption of the window it
    // hangs off while somebody is merely using it. So the clicks, the keys and the wheel it needs are the
    // ones this window would have been sent, and this is the door they come through. True means the message
    // was taken; false -- for a paint, a size, the activation -- leaves it to the window, which may still be
    // told about it either way. See `Menu::TakeInput` in menu.h.
    std::function<bool(UINT m, WPARAM wp, LPARAM lp)> onInput;
    // **Two tags that decide when the program is over**, which is Qt's `WA_QuitOnClose` split into the two questions
    // it really is.
    //
    // `popup_surface` says this is a thing *over* something rather than a thing in its own right -- a menu, a tip.
    // `Popup` sets it, and a popup never ends an app by going away, however it is closed.
    //
    // `main_window` says this is *the* window of the program, and closing it is the program being closed. A
    // program may open functional windows beside it -- a log, a picker, a preview -- and none of those should take
    // the program with them when they go, so **only the first window to join the loop is the main one**, and a
    // later window is beside it unless it says otherwise.
    //
    // A program with no main window at all -- `set_main_window(false)` on the first one -- is over when the last
    // surface that is not a popup goes. All three are public, because the page that opens the windows is the only
    // side that knows which of them somebody would call "the program".
    bool popup_surface = false;
    bool main_window = false;
    // **Whether the page has said which of the two this window is.** A window that has said nothing becomes the
    // program's if it is the first to join the loop -- and one that has said `false` is *not* the main window
    // however early it was added, which is how a program with no main window says so. Without this the first
    // window added would be claimed as the main one whatever the page had just said about it.
    bool main_set = false;
    // Say that this window is the program's, or that it is not it. See `main_window`.
    void set_main_window(bool on) {
        main_window = on;
        main_set = true;
    }
    bool is_main_window() const { return main_window; }
    // The pointer moved: the widget under it hears about it, and so does any widget whose watched region
    // outside itself contains it (see Widget::ExternalRegion). Returns true when something under the
    // pointer wants a repaint per move.
    bool SendMove(Widget *w, float x, float y, Widget *over);
    // Everything puts away what it is showing -- an open list, a peeked pane. A walk rather than a
    // broadcast to a list, and a broadcast because a control cannot see a click it did not get.
    enum class DismissReason { General, WindowDeactivated };
    void DismissIn(Widget *w, DismissReason reason = DismissReason::General);

    // The keyboard focus, and the one thing a surface cannot answer for itself: what the automation tree
    // is told about it. `Window` overrides `FocusMoved` to raise the focus event; a surface that
    // publishes no automation tree has nothing to say and does not override it.
    void SetFocusTo(Widget *w);
    // Give the IME to the focused control, or take it away from one that cannot be typed into: "can this
    // be typed into" is `AccessibleWritable`, which is the same question a client asks. See `SetFocusTo`.
    void ParkIme(bool park);
    // **Starting the caret's period over, showing.** `Timer::Start` moves a running timer, so this turns
    // the caret on *and* puts its period back to zero -- which is what Windows' own edit control does on
    // every keystroke and every click that moves the caret, and what makes typing feel solid instead of
    // the caret going out from under a hand that is still on the keys. Called from `SetFocusTo`, from the
    // press and the release, and from the keyboard and the IME in `Window::Proc`.
    void WakeCaret();
    // One period of the blink, and the two halves `WakeCaret` is made of.
    void BlinkCaret();
    void StartCaretBlink();
    // **Whether the caret is somewhere other than it was.** A key a control *takes* is not a key that moved
    // anything: a read-only field takes every typing key and refuses it, deliberately, so that the window
    // cannot use it as a mnemonic -- and a caret that started over for those would blink to the rhythm of a
    // hand on keys that change nothing. The widget answers where its caret is (`CaretPoint`), which is the
    // one question about a caret that every control with one can answer.
    bool CaretMoved(const D2D1_POINT_2F &before) const;
    // **Whether the window this surface belongs to has the keyboard.** A window somebody alt-tabbed away
    // from still has a focused field, and that field is still where the keyboard would go -- but the
    // keyboard is not there, so nothing about it is lit: no accent along the bottom edge, no blinking
    // caret. A surface with no window of its own (a menu, a flyout) is always its own to be active in.
    virtual bool Active() const { return true; }
    virtual void FocusMoved() {}

    // The layer calls the keyboard goes through first -- the last visible one in the tree, which is the
    // same one the hit test reaches -- and the walk that puts everything away except one. Both are the
    // tree's rather than a window's: a menu needs the second to dismiss itself.
    Layer *TopLayer();
    Layer *TopLayerIn(Widget *w);
    void CollectTab(Widget *w, std::vector<Widget *> &out);
    void CollectLayers(Widget *w, std::vector<Layer *> &out);
    void DismissOthers(Widget *except, float x, float y);

    // **The gesture that was in progress cannot finish**: the capture went to another window, the
    // system took it back for a modal state of its own, or this surface lost the activation. Nothing
    // else here notices. WM_LBUTTONUP is delivered to whoever holds the capture, and from that moment
    // on that is no longer this surface, so the release is synthesised rather than waited for.
    //
    // Without it a drag has no end at all: a scroll bar with a repeat timer running keeps scrolling,
    // a slider keeps its knob grabbed, and a button that was held down stays looking held. The capture
    // is dropped before OnRelease runs, because a widget is free to lay the page out again there and
    // this must not re-enter on the way.
    void CancelCapture();

    // ---- a message, and the three things a hand does -------------------------------------------------
    //
    // **The input path, whole, and the reason it is a message handler rather than a set of calls.** A
    // window and a menu answer a press the same way -- which widget is under it, whether the hand
    // meant a click, what a drag belongs to -- and the coordinates have to be converted on the way in,
    // because a touch arrives in screen pixels and a mouse in client pixels, and a pen comes through
    // the door a finger does. Written once here rather than twice in two message procedures.
    //
    // Returns true when the message was this surface's to answer. The mouse and the finger cases are
    // answered rather than handed on, and that is the whole of how the promotion is stopped: Windows
    // delivers a touch as a pointer message first and only turns it into a mouse button if the window
    // *ignores* the pointer.
    bool HandMessage(HWND h, UINT m, WPARAM wp, LPARAM lp);

    // ---- the cursor ------------------------------------------------------------------------------
    //
    // **The cursor is asked for rather than pushed.** A control says which of the three it wants --
    // `Widget::TextCursor`, `Widget::HandCursor` -- and the surface answers, but the pointer moving is
    // only one of the two ways it is asked. Windows puts a cursor on the screen of its own accord and
    // asks first -- on the press, on a capture changing hands, on the window being activated -- and a
    // surface that only answered the other way had this one answered by `DefWindowProc`, whose answer
    // is the window class's arrow. See the `WM_SETCURSOR` case.
    Widget *PointerOver(float x, float y);
    void ApplyCursor(Widget *over);

    // **Ask Windows to say when the pointer leaves**, which nothing hears by itself: a window is told
    // WM_MOUSELEAVE only after it has asked, and the asking lasts until the pointer leaves -- or until
    // *any* window appears or disappears under it, which is what a tip or a menu does. So a surface that
    // puts a window over itself while the pointer is resting on it has to ask again, and one that asks
    // after the pointer has already gone is answered at once rather than never. See `Tips` in tip.h.
    void TrackLeave();

    // ---- UI Automation ------------------------------------------------------------------------
    // **A popup's business as much as a window's.** A menu is a `Popup` with a widget tree of its own, and the
    // rows it draws are answers a client asks for exactly like any other control's -- so the element, the uid it
    // resolves and the event it raises are this class's, and a window and a menu ask the same question. Everything
    // the provider needs (the tree, the focus, the hover, the scale, the widget a uid names) is this class's too,
    // and a uid is handed out by the widget tree itself -- see `Widget::NextUid` -- so a popup's widgets have
    // names for a client without either kind of surface doing anything about it. See the UIA section near the end
    // of this header, and `UiaElement`, which holds one of these.
    friend struct UiaElement;
    IRawElementProviderSimple *UiaRoot();
    Widget *UiaFind(int uid) const;
    // The same question asked from a widget down, because a uid belongs to the widget `Add` gave it to and an
    // element resolves it against the whole tree.
    Widget *FindUid(Widget *w, int uid) const;
    // Told to a client that is listening that the keyboard focus moved. Called from `SetFocusTo`.
    void UiaFocusChanged();
    // **What a client is told this surface *is*.** A window has a title; a menu has none, and what names it is the
    // rows it holds -- which the panel inside it answers for, one item at a time.
    virtual const wchar_t *Title() const { return L""; }

    // Mark the whole surface for a repaint. The frame loop paints outside `WM_PAINT` while something is
    // moving, so a request for a frame is not a request to Windows for one -- see `Frame`. And while it
    // *is* animating, invalidating as well buys nothing and costs a frame: the region it sets is handed
    // back by the next PeekMessage as a WM_PAINT, which draws the surface a second time in the same
    // frame, from the state before the tick. See `Paint` and the WM_PAINT case.
    void Invalidate() { if (hwnd && !animOn) InvalidateRect(hwnd, nullptr, FALSE); }

    // ---- the tree -----------------------------------------------------------------------------------
    //
    // The geometry convention, stated once because three passes depend on it: **a widget's `rect` is in
    // its parent's space, and it draws in that space** -- so a control keeps drawing against its own
    // rectangle, exactly as it did when a page placed it by hand. Descending into a widget's children
    // moves the origin to that widget's top left, which is where their rectangles are measured from: a
    // subtree that moves is a translation, and nothing inside it has to know.
    //
    // **Where the tree starts is the one thing the two surfaces answer differently.** A window's client
    // area begins under a caption it draws itself; a menu's begins at its own edge. So the box is the
    // subclass's answer and the walk is the same walk -- one arrangement, from the root down, with the
    // walk itself in `ArrangeSubtree`.
    virtual D2D1_RECT_F RootBox() const { return { 0.0f, 0.0f, ClientW(), ClientH() }; }
    // Client space above the content overlays, for a surface whose root also draws the caption.
    virtual float PopupTopInset() const { return 0.0f; }
    void ArrangeTree() {
        layoutDirty = false;
        if (!content) return;
        const D2D1_RECT_F box = RootBox();
        // **A surface that changed size is not a layout change worth animating.** The border is under
        // the pointer, every frame of the drag is the new size, and a tree gliding toward a box that
        // keeps moving trails it by however fast the pointer is going. So the arrangement that follows a
        // resize *places* what it arranged, and every other arrangement glides as usual.
        const bool resized = !SameRect(box, content->rect);
        content->rect = box;
        // Placed, and drawn where it is, every time. The root is not a child of any layout, so nothing
        // glides it -- and a drawn rectangle left behind by the old size would say "something is
        // moving" for the rest of the surface's life, with the frame loop turning frames for a tree that
        // is standing still.
        content->drawn = content->rect;
        content->placed = true;
        micula::ArrangeSubtree(content.get(), fonts);
        if (resized) micula::PlaceSubtree(content.get());
    }

    // ---- a frame ----------------------------------------------------------------------------------
    //
    // **One frame, whatever the surface is.** Called from the loop in `App::Run` while anything wants
    // one: arrange what owes an arrangement, settle the hover, tick the tree, and drop the layers that
    // have finished leaving. What a surface does *around* that is its own -- a window fades its caption
    // buttons and weighs them when the loop asks whether anything is moving -- which is what the
    // virtuals below are for, and all they are for.
    void Frame() {
        LARGE_INTEGER now;
        QueryPerformanceCounter(&now);
        float dt = (float)((double)(now.QuadPart - qpcLast.QuadPart) /
                           (double)qpcFreq.QuadPart);
        qpcLast = now;
        // Clamped only at the top, and generously: a frame that took 100 ms is a frame
        // the machine really did take that long over, and the animation should be 100 ms
        // further along rather than pretending otherwise. What must not happen is a
        // whole animation in one step after the surface was behind a modal dialog.
        if (dt < 0.0f) dt = 0.0f;
        if (dt > 0.1f) dt = 0.1f;
        // Arrange first, because everything after this reads rectangles: this is where a change made
        // by the message just handled becomes geometry, and the tick below is what glides the tree
        // toward it. Nothing else arranges -- a child added, a layout replaced and a widget hidden
        // all set the one flag, and it is cleared here.
        if (layoutDirty) ArrangeTree();
        // Then hover, from where the cursor is rather than from the last mouse message: a
        // rearrangement can have moved something under a pointer that has not moved at all.
        RefreshHover();
        Tick(dt);
        // And the page's own frame, which is a hook rather than part of `Tick`: a control's animation
        // is the tree's business and a page's is the page's.
        OnTick(dt);
        // A layer that has finished leaving is dropped here rather than from inside its own Tick:
        // the callback that told the page has long returned, the tick loop above is done walking the
        // list, and nothing is left that can be looking at it.
        DropGoneLayers();
    }

    // Everything the surface animates on its own account: every control's pointer states, and a fling
    // the recognizer left behind. A window adds its caption buttons -- see `Window::Animating`.
    //
    // A widget a container has carried out of its window does not count, and the tree decides that as
    // the walk goes down (`Widget::Seen`): a page scrolled past a control that animates for ever -- an
    // indeterminate progress bar being the one that does -- is a page whose frames stop. The
    // animation is not lost, only paused: scrolling back brings it into the window again and this
    // answers yes, and it carries on from where it was rather than jumping.
    virtual bool Animating() const {
        // A fling keeps the loop turning on its own account: the recognizer has nothing left to say
        // until somebody asks it again, and the page is still moving until it does.
        if (localDrag && (localDrag->position.phase == DragPhase::Dragging ||
            (capturing == Hand::Finger && localDrag->source.touch == TouchDrag::Hold))) return true;
        if (gesture && !finger) return true;
        return content && content->Animating();
    }
    // Does the *page* want the timer kept alive -- a progress bar, a spinner, a page arriving? The
    // controls' own animations are `Animating` above and are not this question; a subclass overriding
    // this does not have to know about them. The loop runs while either of the two says so.
    virtual bool AnimationWanted() const { return false; }
    // ~16 ms while anything is moving. `dt` is real elapsed seconds, clamped; a page that animates
    // something of its own advances it by that rather than by a constant.
    virtual void OnTick(float /*dt*/) {}

    virtual void Tick(float dt) {
        if (localDrag) UpdateLocalDrag(pointerX, pointerY, capturing == Hand::Finger);
        if (content) content->Tick(dt);
        // **And this is what carries a fling.** The hand is gone, so no message is coming to hand the
        // recognizer a frame -- and it has nothing to say until it is given one. The last frame goes
        // back in, over and over, and what comes out of it is the coast: the same deltas `PanMove` was
        // being given while the finger was still down, made by the system instead of by a hand.
        if (gesture && !finger) {
            const bool moving = GestureFeed(gestureFrame);
            // **The recognizer goes quiet before it is finished.** A fling does not answer on the frame
            // the hand left it -- it answers once it has started to coast, a frame or two later -- so
            // silence is only the end of the gesture after it has gone on for a while.
            if (gestureDone) GestureFinish();
            else if (moving) gestureIdle = 0;
            else if (++gestureIdle > 8) GestureFinish();
        }
    }

    // ---- what a subclass adds to a frame ------------------------------------------------------------
    //
    // **One paint, whatever is drawn in it.** The device, the arrangement it may owe, the walk that
    // draws the tree and the present at the end are the same for every surface; what is not is the
    // background it clears to, anything of its own that has to happen before the drawing, and whatever
    // it paints over the tree -- a window's caption, and nothing at all for a menu.
    virtual D2D1_COLOR_F Backdrop() const { return D2D1::ColorF(0, 0, 0, 0); }
    virtual void BeforeDraw() {}
    virtual void PaintFurniture(const Painter &) {}
    virtual void Paint();

    // A surface's own two. The surface itself is built by whoever shows it -- `Window::Create` for a
    // window -- and the device goes with the last frame it was going to draw. See `EndPump`.
    virtual void BeginPump();
    virtual void EndPump();
    // Run this surface, and only this one. The shorthand for a program with one thing to draw, which
    // is what most programs have -- and what a menu opened by a program with no window of its own
    // needs. See App for the rest.
    int Run();

    // The theme changed: the palette is the process's, so a page says so once and every surface paints
    // again. A window puts its frame right as well. See `Window::ReloadTheme`.
    virtual void ReloadTheme() { RefreshPalette(); Invalidate(); }
    // The window this is, when it is one. A widget inside a menu has a surface and no window, and only
    // the few things that are a window's -- its backdrop, its automation tree -- need to ask.
    virtual Window *AsWindow() { return nullptr; }

    // The layers that have finished leaving: one that has left is dropped whole, subtree and all.
    // Called from `Frame`, after the tick, so that the tree is not taken apart while it is walked.
    void DropGoneLayers();
    void DropGoneIn(Widget *w);

    // ---- a message, and whatever it does ----------------------------------------------------------
    // Widgets a callback took out of the tree but which are not freed until the message they were
    // removed inside has returned: the page was told while this message was being handled, and a page
    // that kept a pointer to what it removed has a live object to read until the callback ends.
    // Outside dispatch nothing is held: there is no closure running to protect.
    std::vector<std::unique_ptr<Widget>> retired;
    int dispatchDepth = 0;
    // True while the surface is taking its tree down, which is the one time a removal must not happen:
    // a control that owns a layer outside its own subtree would be unlinking a sibling from a vector
    // that is being destroyed.
    bool tearingDown = false;

    // One message, and any nested ones -- a modal dialog, a drop-down running its own loop -- that
    // happen inside it. Only the outermost frees, because the closure being protected belongs to the
    // outermost.
    struct Dispatch {
        Surface *host;
        explicit Dispatch(Surface *s) : host(s) { host->dispatchDepth++; }
        ~Dispatch();
        Dispatch(const Dispatch &) = delete;
        Dispatch &operator=(const Dispatch &) = delete;
    };
};

// ---------------------------------------------------------------- Window

enum class CaptionButtonRole { Minimize, Maximize, Close, Custom };
enum class CaptionButtonSize { FollowWindow, Standard, Compact };

struct CaptionButton {
    CaptionButtonRole role = CaptionButtonRole::Custom;
    bool visible = true;
    Glyph icon;  // Empty uses the role's default icon.
    std::function<void()> onClick;  // Empty uses the role's default action.
    bool checked = false;  // Set by the application for a toggle that is on.
    CaptionButtonSize size = CaptionButtonSize::FollowWindow;
    float gapAfter = 0.0f;  // DIPs between this button and the next visible button.
};

namespace detail { class WindowDropTarget; }

struct Window : Surface {
    HRESULT EnableDropTarget(bool enable = true);
private:
    friend class detail::WindowDropTarget;
    Microsoft::WRL::ComPtr<IDropTarget> dropTarget;
    bool oleDragOver = false;
public:
    // False on Windows 11 before 22H2, and on anything that refuses the attribute.
    // The page paints an opaque background instead of letting the material through.
    bool micaActive = false;
    // Which system backdrop to ask DWM for: one of the kDwmBackdrop* values, Mica unless a page
    // says otherwise -- `kDwmBackdropAcrylic` is the translucent one, `kDwmBackdropTabbed` Mica
    // Alt, `kDwmBackdropNone` a flat window. Set it before `Create`; a page that switches
    // material at run time sets it and calls `ApplyThemeToFrame()`.
    // UI thread. The application owns IDs in [0, 0xbfff].
    bool RegisterShortcut(int id, KeyCombination chord, std::function<void()> callback) {
        if (!hwnd || id < 0 || id > 0xbfff || !callback || !chord.Valid() || shortcuts.count(id))
            return false;
        if (!RegisterHotKey(hwnd, id, chord.modifiers | MOD_NOREPEAT, chord.key)) return false;
        shortcuts.emplace(id, std::move(callback));
        return true;
    }
    bool RemoveShortcut(int id) {
        if (!shortcuts.count(id) || !UnregisterHotKey(hwnd, id)) return false;
        shortcuts.erase(id);
        return true;
    }
private:
    std::map<int, std::function<void()>> shortcuts;
public:
    DWORD backdrop = kDwmBackdropMainWindow;
    bool resizable = false;
    // How Create shows the window. SW_HIDE leaves it hidden for the program to show
    // later: after restoring a saved position, say, or without taking the foreground
    // (SetWindowPos with SWP_SHOWWINDOW | SWP_NOACTIVATE). SW_SHOW activates, and the
    // window that had the foreground loses it even when the activation is refused.
    int showCommand = SW_SHOW;
    // How much of the window is not client area, in pixels: the resize border on the
    // left, right and bottom. Read from the window rather than computed, because the
    // caption is client area here and no system metric describes that frame.
    SIZE frameExtra = {};
    // Put a theme or a backdrop the program has asked for into effect. Both are read when the window
    // is made -- `Theme(...)` says which, and `backdrop` above is the material -- so a page that
    // changes either while the window is up is a page that has changed nothing until one of these
    // runs. This is what a settings page does with a theme switch on it.
    void ReloadTheme() override;
    void ApplyThemeToFrame();
    void MeasureFrame() {
        if (!hwnd || IsIconic(hwnd) || IsZoomed(hwnd)) return;
        RECT wr, cr;
        GetWindowRect(hwnd, &wr);
        GetClientRect(hwnd, &cr);
        frameExtra = { (wr.right - wr.left) - cr.right, (wr.bottom - wr.top) - cr.bottom };
    }

    HICON         appIcon = nullptr;
    static std::vector<CaptionButton> DefaultCaptionButtons() {
        return {
            { CaptionButtonRole::Minimize, true, {}, {} },
            { CaptionButtonRole::Maximize, true, {}, {} },
            { CaptionButtonRole::Close, true, {}, {} },
        };
    }
    const std::vector<CaptionButton> &CaptionButtons() const { return *captionButtons; }
    void SetCaptionButtons(std::vector<CaptionButton> buttons);
    bool CompactCaptionButtons() const { return compactCaptionButtons; }
    void SetCompactCaptionButtons(bool compact);

private:
    std::shared_ptr<const std::vector<CaptionButton>> captionButtons =
        std::make_shared<const std::vector<CaptionButton>>(DefaultCaptionButtons());
    struct CaptionButtonMotion {
        float hover = 0.0f;
        float checked = 0.0f;
    };
    std::vector<CaptionButtonMotion> captionMotion =
        std::vector<CaptionButtonMotion>(captionButtons->size());
    bool compactCaptionButtons = false;
    motion::Track captionWidth{kCaptionBtnW};
    int  captionHot = -1;
    int  captionDown = -1;
    float CaptionButtonsLeft() const;
    float CaptionButtonWidth(const CaptionButton &button) const;
    static float CaptionButtonGap(const CaptionButton &button) {
        const float gap = button.gapAfter;
        return std::isfinite(gap) && gap > 0.0f ? gap : 0.0f;
    }
    D2D1_RECT_F CaptionButtonRect(const CaptionButton &button, float &left) const;
    static float CaptionChecked(const CaptionButton &button) {
        return button.visible && button.checked && button.role != CaptionButtonRole::Close ? 1.0f : 0.0f;
    }
    void SetCaptionHot(int index);
    void TrackCaptionHover(int index);
    void CancelCaptionPress();
    void ClickCaptionButton(int index);

public:
    bool active = true;
    // What the controls ask: `Surface::Active`. Nothing else in this header answers it, so a window that
    // forgets to say would leave every field in it looking focused.
    bool Active() const override { return active; }

    // The window's own: the stand-in for the frame loop while Windows runs a modal size or move loop
    // of its own. See `Surface::BeginPump` for the clocks and the caret.
    Timer frameTimer;

    // True while Windows is running a modal loop of its own for a drag of the border or the
    // caption, during which the frame loop cannot run and WM_PAINT is the only painting
    // there is. See WM_ENTERSIZEMOVE.
    bool inSizeMove = false;

    virtual ~Window();

    // --- to implement -----------------------------------------------------------
    virtual const wchar_t *ClassName() const = 0;
    const wchar_t *Title() const override = 0;
    // The page no longer has a `Layout()` to override: what places a page's controls is the layout
    // of the widget they were added to (see docs/layout.md). `PaintPage` is gone the same way --
    // what a page used to draw there is widgets now, a `Heading` and a `Card` among them.
    virtual void OnDefaultAction() {}              // Enter
    // Esc, once the layers above the page have declined it (`Layer::escape`). **Nothing by
    // default**: a window that vanishes because somebody pressed Esc in the middle of typing is
    // not what a desktop program does, and most pages want Esc to mean something of their own --
    // put a search field back, step out of a selection -- or nothing at all. A page that *is* one
    // of the few where Esc means "go away" says so, and `Close()` is the whole of what it says:
    //
    //     void OnCancel() override { Close(); }
    virtual void OnCancel() {}
    virtual bool OnAppMessage(UINT, WPARAM, LPARAM) { return false; }
    // The smallest the window may be dragged to, in DIPs. Zero means no limit.
    //
    // A resizable window without one is a window somebody can drag to nothing, and a
    // layout that computes its columns by dividing the width it is given goes negative
    // at a small enough size, with the controls coming out inside out. Scrolling answers
    // "too short"; this answers "too narrow".
    virtual void MinSize(int *w, int *h) const { *w = 0; *h = 0; }

    // --- lifetime ---------------------------------------------------------------
    bool Create(int dipW, int dipH, bool canResize, HICON icon);

    // **Asks the window to close**, which is exactly what the caption's x does: `WM_CLOSE` is
    // posted rather than sent, so the close happens after the message being handled right now has
    // returned -- a control's own callback can end the window without its handler dying under it.
    // The close is a question, not a verdict: a page that has to ask first answers `WM_CLOSE` in
    // `OnAppMessage` and returns true.
    void Close();

    // The window has been destroyed, and this is the last thing it does about it. For a page that
    // made a window of its own and has to drop it: deleting a window inside its own message is not
    // something to do, so the usual answer is to `Post` to the window that made it.
    virtual void OnClosed() {}

    // What a window adds to the loop's other end: the frame timer that stands in for the loop while
    // Windows runs a modal size or move loop of its own. See `Surface::EndPump` for the rest.
    void EndPump() override;

    // ---- UI Automation ------------------------------------------------------------------------
    // A window's half of it is nothing the base does not already have: the element, the uid it resolves and the
    // focus event are `Surface`'s, because a menu needs them quite as much as a window does -- and a menu is a
    // `Popup`, whose window never went through this class's own message handling at all. What is left here is
    // what a client is told about *this* window: `Title()` below, and `UiaAnnounce`.
    // Told to a client that is listening what has changed since the frame before. Called from Paint,
    // which is the one moment every change has to pass through. See the UIA section of this header.
    void UiaAnnounce();
    // **What a client is told about, and what the frame before said.** A comparison rather than a
    // promise, because there is nowhere in a widget that knows it changed: a page changes a control
    // through the control's own path or by writing a field, and either way the window finds out by
    // looking. The handful below is the whole of what a change is -- a client can ask for the rest.
    struct UiaSeen {
        bool hasValue = false;
        std::wstring value;
        bool hasRange = false;
        float range = 0.0f;
        int expanded = -1;
        bool hasScroll = false;
        float scroll = 0.0f;        // 0 to 100, which is what a client is told in
        std::vector<char> chosen;    // one per item, and whether it is the chosen one
        // **And the shape of the tree, which is the half a property cannot carry.** Who this is a
        // child of, which children it has and in what order, and how many item elements it says it is
        // made of -- enough to tell a client that what it is holding is still there, and to say which
        // of them it is not.
        int parent = 0;              // the uid of the widget this is a child of, and 0 for the page
        std::vector<int> kids;       // the uids of its visible children, in the order they are in
        int items = 0;               // how many rows or cells the widget is made of
    };
    std::unordered_map<int, UiaSeen> uiaSeen, uiaNow;
    // **The frame the table was first filled on tells nobody anything.** Everything in it is new to a
    // client that has never been told, so the first pass is a seeding rather than a change -- and so is
    // the arrival of each element in it, which is what the per-widget test below is for. This one is
    // about the *tree*: nothing was added to a window whose whole tree was just written down.
    bool uiaSeeded = false;
    // The provider reads the widget list, the focus, the hovered control and the page's own
    // transform, and calls a control's action: it is the window's own business said from outside,
    // and it is not worth twenty accessors.
    friend struct UiaElement;
    int uidNext = 0;

    bool Animating() const override {
        if (captionWidth.Moving() || captionHeight_.Moving()) return true;
        for (int i = 0; i < static_cast<int>(captionMotion.size()); i++) {
            if (captionMotion[i].hover != (captionHot == i ? 1.0f : 0.0f) ||
                captionMotion[i].checked != CaptionChecked(CaptionButtons()[i])) return true;
        }
        return Surface::Animating();
    }
    void Tick(float dt) override {
        if (captionWidth.Moving() || captionHeight_.Moving()) {
            const bool movingHeight = captionHeight_.Moving();
            captionWidth.Step(dt, motion::kFaster, motion::Decel);
            captionHeight_.Step(dt, motion::kFaster, motion::Decel);
            // The frame's regular layout pass precedes Tick. Move hit targets with this frame.
            if (movingHeight || captionBody_) {
                ArrangeTree();
                RefreshHover();
            }
            POINT pt;
            int button = -1;
            if (GetCursorPos(&pt) && (GetCapture() == hwnd || WindowFromPoint(pt) == hwnd))
                CaptionHitTest(pt, &button);
            if (captionDown >= 0) SetCaptionHot(button);
            else TrackCaptionHover(button);
        }
        for (int i = 0; i < static_cast<int>(captionMotion.size()); i++) {
            motion::Ramp(&captionMotion[i].hover, captionHot == i ? 1.0f : 0.0f, dt, motion::kFaster);
            motion::Ramp(&captionMotion[i].checked, CaptionChecked(CaptionButtons()[i]), dt, motion::kFaster);
        }
        Surface::Tick(dt);
    }

    // The root widget, made on first use. A page adds to the window, so this is what it is adding
    // to; `Add` here is the same call it has always been.
    View *EnsureContent() {
        if (captionBody_) return captionBody_;
        if (!content) {
            content.reset(new View());
            content->host = this;
        }
        return static_cast<View *>(content.get());
    }
    template <typename T> T *Add(T *w) { return EnsureContent()->Add(w); }
    // What arranges the page: one call, on the widget a page builds into.
    void SetLayout(Layout *l) { EnsureContent()->SetLayout(l); }
    // --- what a running callback is still standing on -----------------------------
    //
    // `Layout()` is routinely called from inside a widget's own callback, because "go
    // to the next page" is a button that replaces the page the button is on. Clearing
    // the list there frees the `std::function` whose body is currently executing --
    // and MSVC reloads a lambda's captures out of that closure after every call the
    // body makes, so the `Invalidate()` such a handler ends with reads `this` back out
    // of freed memory.
    //
    // It is a crash exactly when that block has been reused in between, which is why
    // it reads as "the program usually dies on its busiest page" rather than as a fault
    // in any one page: the busiest page is the one whose layout allocates enough to take
    // the block back. Seen in the field as an access violation at `mov rax,[rbx+8]` --
    // the captured `this`, reloaded from the closure -- on the instruction after the
    // call to `Layout`.
    //
    // The comment over `OnClick` in `Proc` had half of this already: it stopped the
    // *window* touching a widget that a click had replaced. This is the other half,
    // which is the widget touching itself. So a widget replaced while a message is
    // being dispatched is moved here rather than deleted, and this list is emptied
    // when that message has returned. Outside dispatch nothing is held: there is no
    // closure running to protect. See `Surface::retired`.

    // --- internals --------------------------------------------------------------
    float CaptionHeight() const { return Animations() ? captionHeight_.value : captionHeight_.to; }
    TextAlign CaptionTitleAlign() const { return captionTitleAlign_; }
    void SetCaptionTitleAlign(TextAlign align) {
        captionTitleAlign_ = align;
        Invalidate();
    }
    void SetCaptionHeight(float height) {
        if (!std::isfinite(height)) return;
        height = (std::max)(kCaptionH, height);
        if (Animations() && Visible()) captionHeight_.To(height);
        else {
            captionHeight_.Set(height);
            layoutDirty = true;
        }
        Invalidate();
    }
    // Owns the supplied widget. The original page keeps its layout, children and local origin.
    void SetCaptionContent(Widget *widget, float left = 0, float dragSpace = 32);
    // A separate row keeps the ordinary title and uses the full client width.
    // The host layout reserves that row above its page, leaving the pane independent.
    void SetCaptionContentBelow(bool below) {
        if (captionBelow_ == below) return;
        captionBelow_ = below;
        layoutDirty = true;
        Invalidate();
    }
    bool CaptionContentBelow() const { return captionBelow_; }
    Widget *CaptionContent() const {
        if (captionUid_ && content)
            for (const auto &child : content->children)
                if (child->uid == captionUid_) return child.get();
        return nullptr;
    }
    D2D1_RECT_F RootBox() const override {
        return { 0.0f, captionBody_ ? 0.f : CaptionHeight(), ClientW(), ClientH() };
    }
    float PopupTopInset() const override { return (std::max)(0.0f, CaptionHeight() - RootBox().top); }
private:
    View *captionBody_ = nullptr;
    int captionUid_ = 0;
    bool captionBelow_ = false;
    motion::Track captionHeight_{kCaptionH};
    TextAlign captionTitleAlign_ = TextAlign::Left;
    float captionLeft_ = 0, captionDragSpace_ = 32;
    struct CaptionLayout : Layout {
        Window &win;
        explicit CaptionLayout(Window &window) : win(window) {}
        void Arrange(const Room &room, const RectF &box) override {
            const float bottom = win.CaptionHeight();
            auto *body = win.captionBody_;
            body->drawn = body->rect = { 0, bottom, box.right, (std::max)(bottom, box.bottom) };
            if (auto *bar = win.CaptionContent()) {
                const float left = win.captionLeft_;
                const bool below = win.captionBelow_;
                const float right = (std::max)(left, below ? box.right :
                                                win.CaptionButtonsLeft() - win.captionDragSpace_);
                Room offer = room;
                offer.width = right - left;
                offer.height = below ? (std::max)(0.f,box.bottom-bottom) : bottom;
                const auto h = bar->Measure(offer).h;
                const float height = std::clamp(h.how == Sizing::Fill ? bottom : h.size,0.f,offer.height);
                const float top = below ? bottom : bottom-height;
                bar->drawn = bar->rect = { left, top, right, top+height };
            }
        }
    };
public:
    // A window's half of `Surface::Paint`: the material the surface clears to, what a client is told
    // about the tree, and the caption over it.
    D2D1_COLOR_F Backdrop() const override {
        // Transparent when the material is there, opaque when it is not. This one call is the
        // difference between a Mica window and a grey one.
        return micaActive ? D2D1::ColorF(0, 0, 0, 0) : pal.windowBg;
    }
    void BeforeDraw() override { UiaAnnounce(); }
    void PaintFurniture(const Painter &p) override;
    void PaintCaption(const Painter &p);
    Window *AsWindow() override { return this; }

    // ---- the tree (see `Surface::ArrangeTree`) ----------------------------------------------------

    // Paint the tree. `ox, oy` is where the space `w->rect` is measured in sits in the client area:
    // the accumulated offsets of its ancestors. The walk below is called under that translation, which
    // is what lets a control go on drawing at `rect` -- and why a widget that is gliding takes its
    // children with it, the origin they are handed being the position it is drawn at rather than the
    // one it was arranged into. **A free function rather than the window's**, because what it needs is
    // a tree and a `Painter` and nothing else: a surface that is not this window -- a menu, a tip --
    // draws its own tree exactly this way. See `PaintTree` below.
#if MICULA_DEBUG_LAYOUT
    // The boxes a layout worked out, drawn on top of the page: red for where a widget is, magenta
    // for where it was arranged while it is on its way there, orange for the box its own layout
    // places children in, and blue -- drawn once at the top -- for the page's own clip. Unclipped
    // on purpose: a box that overflows what it should be inside is the thing worth seeing. See
    // layout.h for the contract this draws against.
    void PaintGuides(const Painter &p, Widget *w, float ox, float oy) {
        if (!w->visible) return;
        p.rt->SetTransform(D2D1::Matrix3x2F::Translation(ox, oy));
        const D2D1_RECT_F where = w->VisualBounds();
        p.StrokeRound(where, 0.0f, Rgb(0xFF3B30, 0.85f));
        if (w->placed && !SameRect(w->drawn, w->rect))
            p.StrokeRound(w->rect, 0.0f, Rgb(0xBF5AF2, 0.85f));
        if (w->layout) {
            const D2D1_RECT_F in = w->layout->ContentBox(w->rect);
            if (in.right > in.left && in.bottom > in.top)
                p.StrokeRound(in, 0.0f, Rgb(0xFF9500, 0.85f));
        }
        const float cx = ox + where.left, cy = oy + where.top;
        for (const auto &child : w->children) PaintGuides(p, child.get(), cx, cy);
        p.rt->SetTransform(D2D1::Matrix3x2F::Identity());
    }
#endif
    void EnsureIconBitmap();
    LRESULT CaptionHitTest(POINT screen, int *button = nullptr) const;
    // The pointer moved: the widget under it hears about it, and so does any widget whose watched
    // region outside itself contains it (see Widget::ExternalRegion). Returns true when something
    // under the pointer wants a repaint per move.
    bool SendMove(Widget *w, float x, float y, Widget *over);
    // Everything but `except` puts away what it is showing -- an open list, a peeked pane. From
    // a copy of the list, because a dismissal is allowed to lay the page out again and the list
    // itself may not survive that. See `retired`.
    // A click on nothing, or on something raised: everything the click was not over is told, so
    // that a drop-down left open closes. The point is in window DIPs, the space a layer's own
    // rectangle is in.
    // The last raised control that is a layer, which is where Esc, Enter and the Tab ring go
    // first. See Widget::AsLayer.
    void MoveFocus(int delta);
    // **The one part of the focus that is a window's**: what a screen reader is told. `Surface` moves the
    // focus and calls this; a surface with no automation tree of its own leaves it empty.
    void FocusMoved() override { UiaFocusChanged(); }
    void PlaceImeAtCaret();
    // Where the caret is, in the form a TSF input method asks for it. See `IMR_QUERYCHARPOSITION`.
    bool ImeCharPosition(IMECHARPOSITION *at);
    // The line both of those answers are built from, in client pixels. See the note on the definition.
    bool ImeLineRect(LONG *x, LONG *top, LONG *height);

    static LRESULT CALLBACK Proc(HWND h, UINT m, WPARAM w, LPARAM l);
};

inline UINT_PTR Surface::TakeTimerId() {
    // From the bottom up, and 1 is left out: `SetTimer` refuses 0, and a program that sets a timer
    // of its own is likelier to have picked 1 than 2. Timers are few, so a scan is a scan.
    for (UINT_PTR id = 2;; id++) {
        bool taken = false;
        for (UINT_PTR used : timerIds) if (used == id) { taken = true; break; }
        if (!taken) { timerIds.push_back(id); return id; }
    }
}

inline void Surface::GiveTimerId(UINT_PTR id) {
    for (size_t i = 0; i < timerIds.size(); i++)
        if (timerIds[i] == id) { timerIds.erase(timerIds.begin() + i); return; }
}

inline void Timer::Start(Surface *s, UINT ms, std::function<void()> fn) {
    if (!s || !s->hwnd) return;
    if (host && host != s) Stop();   // a timer belongs to one surface at a time
    if (!host) {
        host = s;
        id = s->TakeTimerId();
        s->timers.push_back(this);
    }
    this->tick = std::move(fn);
    SetTimer(s->hwnd, id, ms, nullptr);   // an id that is already set is simply re-armed
}

inline void Timer::Stop() {
    if (!host) return;
    if (host->hwnd) KillTimer(host->hwnd, id);
    for (size_t i = 0; i < host->timers.size(); i++)
        if (host->timers[i] == this) { host->timers.erase(host->timers.begin() + i); break; }
    host->GiveTimerId(id);
    host = nullptr;
    id = 0;
    tick = nullptr;
}

inline Timer::~Timer() { Stop(); }

inline bool Timer::Handle(UINT_PTR which) {
    if (which != id) return false;
    // Copied, because the callback may stop this timer -- the scroll bar's state timer does --
    // and stopping clears `tick` out from under the call that is running it.
    const std::function<void()> f = tick;
    if (f) f();
    return true;
}

inline void ApplyBackdrop(HWND hwnd, bool dark, bool *micaOut,
                          DWORD backdrop = kDwmBackdropMainWindow) {
    const BOOL d = dark ? TRUE : FALSE;
    DwmSetWindowAttribute(hwnd, kDwmImmersiveDarkMode, &d, sizeof(d));
    const DWORD round = kDwmCornerRound;
    DwmSetWindowAttribute(hwnd, kDwmCornerPreference, &round, sizeof(round));
    // The one that matters, and the one that can fail. The system backdrops are Windows 11
    // 22H2 and later; before that this returns E_INVALIDARG and the caller paints an opaque
    // background instead.
    const HRESULT hr = DwmSetWindowAttribute(hwnd, kDwmSystemBackdrop, &backdrop,
                                             sizeof(backdrop));
    if (micaOut) *micaOut = SUCCEEDED(hr);
}

inline void Window::ApplyThemeToFrame() {
    ApplyBackdrop(hwnd, pal.dark, &micaActive, backdrop);
}

inline void Window::ReloadTheme() {
    // `DarkTheme()`, not `SystemUsesDarkTheme()`: a program that has said Light or Dark keeps it
    // through a system theme change, which is the whole point of there being a mode. This is the one
    // caller of it, and it is called from WM_SETTINGCHANGE when Windows says the colours changed --
    // so a page whose only statement about its theme was to set `pal` was a page that lost it the
    // moment somebody opened the personalisation settings.
    //
    // **The palette is the process's**, so this is a refresh rather than an assignment: every window
    // reads the same one, and each of them hears this message for itself. That half is the surface's
    // -- a menu has to repaint as well -- and what a window adds is its frame.
    Surface::ReloadTheme();
    ApplyThemeToFrame();
}

// ---------------------------------------------------------------- device

inline bool Surface::CreateDevice() {
    if (dc) return true;

    // **The device is the process's, not this window's** -- see `graphics.h` for why. All that is left
    // to do here is the surface: the context that draws into it, the brush everything is drawn with, and
    // the target that puts it on screen.
    const Graphics &g = Device();
    if (!g.Ready()) return false;

    if (FAILED(g.d2dDevice->CreateDeviceContext(D2D1_DEVICE_CONTEXT_OPTIONS_NONE, &dc)))
        return false;

    // Grayscale, not ClearType. Subpixel antialiasing needs to know the opaque colour
    // behind the glyph, and on a composed surface with real alpha there is not one --
    // ClearType on a transparent target either fails or fringes. WinUI draws its text
    // this way for the same reason.
    dc->SetTextAntialiasMode(D2D1_TEXT_ANTIALIAS_MODE_GRAYSCALE);
    if (FAILED(dc->CreateSolidColorBrush(D2D1::ColorF(0, 0, 0), &brush))) return false;

    RECT rc; GetClientRect(hwnd, &rc);
    DXGI_SWAP_CHAIN_DESC1 desc = {};
    desc.Width  = (UINT)(rc.right  > 0 ? rc.right  : 1);
    desc.Height = (UINT)(rc.bottom > 0 ? rc.bottom : 1);
    desc.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
    desc.SampleDesc.Count = 1;
    desc.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
    desc.BufferCount = 2;
    desc.SwapEffect  = DXGI_SWAP_EFFECT_FLIP_SEQUENTIAL;
    // The line the whole file exists for. Without premultiplied alpha the swap chain
    // is opaque and Mica is behind a solid rectangle.
    desc.AlphaMode   = DXGI_ALPHA_MODE_PREMULTIPLIED;
    const HRESULT shr = g.factory->CreateSwapChainForComposition(g.d3d, &desc, nullptr, &swap);
    if (FAILED(shr) || !swap) return false;

    if (FAILED(g.comp->CreateTargetForHwnd(hwnd, TRUE, &compTarget))) return false;
    if (FAILED(g.comp->CreateVisual(&compVisual))) return false;
    compVisual->SetContent(swap);
    compTarget->SetRoot(compVisual);
    g.comp->Commit();

    return CreateSizedResources();
}

inline bool Surface::CreateSizedResources() {
    if (!swap || !dc) return false;
    IDXGISurface *surface = nullptr;
    if (FAILED(swap->GetBuffer(0, __uuidof(IDXGISurface), (void **)&surface)) || !surface)
        return false;
    // The DPI goes on the bitmap, so every coordinate a page or a control uses is a DIP
    // and the scale factor is applied once, by Direct2D, rather than being multiplied
    // into forty rectangles by hand.
    const D2D1_BITMAP_PROPERTIES1 props = D2D1::BitmapProperties1(
        D2D1_BITMAP_OPTIONS_TARGET | D2D1_BITMAP_OPTIONS_CANNOT_DRAW,
        D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED),
        (float)dpi, (float)dpi);
    const HRESULT hr = dc->CreateBitmapFromDxgiSurface(surface, &props, &target);
    surface->Release();
    if (FAILED(hr)) return false;
    dc->SetTarget(target);
    dc->SetDpi((float)dpi, (float)dpi);
    return true;
}

inline void Surface::ReleaseSizedResources() {
    if (dc) dc->SetTarget(nullptr);
    if (target) { target->Release(); target = nullptr; }
}

// The icon bitmap belongs to the device context, so it goes when that does.

inline void Surface::Resize() {
    if (!swap) return;
    RECT rc; GetClientRect(hwnd, &rc);
    if (rc.right <= 0 || rc.bottom <= 0) return;
    ReleaseSizedResources();
    swap->ResizeBuffers(0, (UINT)rc.right, (UINT)rc.bottom, DXGI_FORMAT_UNKNOWN, 0);
    CreateSizedResources();
}

inline void Surface::ReleaseImages() {
    images.clear();
}

inline void Surface::ReleaseDevice() {
    // Before anything is released: whatever is holding a device resource has to see the new number and
    // the next frame rebuild what it needs. See the field's own note.
    deviceGen++;
    if (localDrag) {
        localDrag->overlay.reset();
        localDrag->feedbackOverlay.reset();
    }
    ReleaseSizedResources();
    ReleaseImages();
    if (iconBitmap) { iconBitmap->Release(); iconBitmap = nullptr; }
    if (brush)      { brush->Release();      brush = nullptr; }
    if (compVisual) { compVisual->Release(); compVisual = nullptr; }
    if (compTarget) { compTarget->Release(); compTarget = nullptr; }
    if (swap)       { swap->Release();       swap = nullptr; }
    if (dc)         { dc->Release();         dc = nullptr; }
    // **And nothing below this.** The device -- Direct3D's, the DXGI device, both factories and the
    // composition device -- is the process's rather than this window's, and releasing it here would take
    // it away from whatever was made next. See `graphics.h`.
}

// The paint walk, whole. See the note where it used to live, in `Window`: it needs a tree and a
// `Painter`, and a surface that is not this window draws its own tree through the same one.
//
// `ox, oy` is where the space `w->rect` is measured in sits on the target, which is the accumulated
// offsets of the widget's ancestors. Everything below is called under that translation, which is what
// lets a control go on drawing at `rect` regardless of where the subtree it is in has ended up.
inline bool MovingChild(const Widget &child) {
    return child.placed && !SameRect(child.drawn, child.rect);
}

inline RectF ChildPaintBox(const Widget &child) {
    const auto box = child.VisualBounds();
    return Rect(box.left, box.top, Width(child.rect), Height(child.rect));
}

inline RectF ChildRevealBox(Widget &host, Widget &child) {
    auto bounds = ChildPaintBox(child);
    if (!host.layout || !host.layout->IsEnteringChild(child)) return bounds;
    const Widget *before = nullptr;
    bool afterChild = false;
    for (const auto &entry : host.children) {
        auto &sibling = *entry;
        if (&sibling == &child) { afterChild = true; continue; }
        if (!sibling.visible || sibling.AsLayer() || host.layout->IsEnteringChild(sibling)) continue;
        if (afterChild) {
            const float gap = std::clamp(sibling.rect.top - child.rect.bottom, 0.0f,
                                         (std::max)(0.0f, host.layout->occlusionGap));
            bounds.bottom = (std::min)(bounds.bottom, ChildPaintBox(sibling).top - gap);
            break;
        }
        before = &sibling;
    }
    if (before) {
        const float gap = std::clamp(child.rect.top - before->rect.bottom, 0.0f,
                                     (std::max)(0.0f, host.layout->occlusionGap));
        bounds.top = (std::max)(bounds.top, ChildPaintBox(*before).bottom + gap);
    }
    return bounds;
}

template <typename Visit>
inline void VisitOccludingSiblings(Widget &host, Widget &child, Visit visit) {
    if (!host.layout || !host.layout->occludeMovingChildren || child.AsLayer() ||
        (!MovingChild(child) && !host.layout->IsEnteringChild(child))) return;
    const bool entering = host.layout->IsEnteringChild(child);
    bool later = false;
    for (const auto &entry : host.children) {
        auto &sibling = *entry;
        if (&sibling == &child) { later = true; continue; }
        if (!sibling.visible || sibling.opacity <= 0 || sibling.AsLayer()) continue;
        if (host.layout->IsEnteringChild(sibling) && !entering) continue;
        if (later || (entering && !host.layout->IsEnteringChild(sibling)))
            visit(ChildPaintBox(sibling));
    }
}

inline void SubtractChildRect(std::vector<RectF> &regions, const RectF &cover) {
    for (size_t i = regions.size(); i > 0; --i) {
        const RectF box = regions[i - 1];
        const RectF inside = { (std::max)(box.left, cover.left), (std::max)(box.top, cover.top),
                               (std::min)(box.right, cover.right), (std::min)(box.bottom, cover.bottom) };
        if (Width(inside) <= 0 || Height(inside) <= 0) continue;
        regions.erase(regions.begin() + (i - 1));
        if (box.top < inside.top) regions.push_back({ box.left, box.top, box.right, inside.top });
        if (inside.bottom < box.bottom) regions.push_back({ box.left, inside.bottom, box.right, box.bottom });
        if (box.left < inside.left) regions.push_back({ box.left, inside.top, inside.left, inside.bottom });
        if (inside.right < box.right) regions.push_back({ inside.right, inside.top, box.right, inside.bottom });
    }
}

inline ID2D1PathGeometry *ChildRegionMask(const Painter &p, const std::vector<RectF> &regions) {
    ID2D1Factory *factory = nullptr;
    p.rt->GetFactory(&factory);
    ID2D1PathGeometry *path = nullptr;
    if (!factory) return nullptr;
    factory->CreatePathGeometry(&path);
    factory->Release();
    if (!path) return nullptr;
    ID2D1GeometrySink *sink = nullptr;
    if (FAILED(path->Open(&sink))) { path->Release(); return nullptr; }
    for (const auto &r : regions) {
        sink->BeginFigure(Point(r.left, r.top), D2D1_FIGURE_BEGIN_FILLED);
        sink->AddLine(Point(r.right, r.top));
        sink->AddLine(Point(r.right, r.bottom));
        sink->AddLine(Point(r.left, r.bottom));
        sink->EndFigure(D2D1_FIGURE_END_CLOSED);
    }
    const auto result = sink->Close();
    sink->Release();
    if (FAILED(result)) { path->Release(); return nullptr; }
    return path;
}

inline void PaintTree(const Painter &p, Widget *w, float ox, float oy, const Widget *skip = nullptr,
                      bool paintHiddenRoot = false, float rootOpacity = 1.0f) {
    if ((!w->visible && !paintHiddenRoot) || w == skip) return;
    const D2D1_RECT_F where = w->VisualBounds();
    // A widget that is not where it was arranged is drawn where it is: the difference between the two
    // goes on as a translation for this widget alone.
    const float mx = where.left - w->rect.left, my = where.top - w->rect.top;
    p.rt->SetTransform(D2D1::Matrix3x2F::Translation(ox + mx, oy + my));
    // A subtree being faded is drawn as one group at one opacity, rather than each of its widgets at
    // that opacity: fading them one by one shows the page through the gaps between them, and comes out
    // darker where two of them overlap. Two things answer with one -- a layer arriving or leaving, and
    // any widget whose own `opacity` is below 1, which is how a page arrives. See `Layer::Arrival` and
    // `NavigationView::transition`. Nothing is pushed at 1, which is every widget for all but a few
    // frames.
    Layer *layer = w->AsLayer();
    const float op = rootOpacity * w->PaintOpacity() * (layer ? layer->Arrival() : 1.0f);
    const bool fading = op < 1.0f;
    if (fading) {
        p.rt->PushLayer(D2D1::LayerParameters(D2D1::InfiniteRect(), nullptr,
                                              D2D1_ANTIALIAS_MODE_PER_PRIMITIVE,
                                              D2D1::IdentityMatrix(), op), nullptr);
    }
    // **The widget's own drawing is not clipped by its own window.** `Clips` is a window onto a
    // widget's *children* -- that is the sentence it is documented with -- and the two are only the
    // same box while nothing is arriving: a flyout draws the panel's surface *and its shadow*, and a
    // shadow cut off square at the reveal that is growing over it is the one edge in the picture that
    // nothing else explains. So the clip goes on here, after this widget has drawn, and comes off
    // before the children are done.
    w->Paint(p);
    // A widget that is a window onto its children clips them to itself -- or to the part of itself it
    // is showing, which is what a panel arriving is. The clip is pushed *after* the transform, so its
    // rectangle is read in the space that transform is in -- and that space is the parent's with this
    // widget's own glide taken *out* of it, because the transform being `ox + (drawn - rect)` is
    // exactly what carries a widget painting at `rect` to `drawn`. The rectangle that means "where this
    // widget is drawn" in here is therefore `rect` -- which is what `ClipBox` answers by default -- and
    // pushing `where` would put the box a whole glide further along than the thing it clips: a row of a
    // sliding list drawn past the panel's edge, and the row at the other edge cut off. See
    // Widget::Clips.
    const bool clips = w->Clips();
    ID2D1PathGeometry *mask = nullptr;
    if (clips) {
        const Corners radii = w->ClipCorners();
        if (radii.r[0] || radii.r[1] || radii.r[2] || radii.r[3])
            mask = p.PanelPath(w->ClipBox(), radii);
        if (mask)
            p.rt->PushLayer(D2D1::LayerParameters(D2D1::InfiniteRect(), mask,
                D2D1_ANTIALIAS_MODE_PER_PRIMITIVE, D2D1::IdentityMatrix(), 1.0f), nullptr);
        else
            p.rt->PushAxisAlignedClip(w->ClipBox(), D2D1_ANTIALIAS_MODE_ALIASED);
    }
    const float cx = ox + where.left, cy = oy + where.top;
    Widget *front = w->FrontChild();
    for (const auto &child : w->children) {
        if (child.get() == front || child.get() == skip) continue;
        const RectF bounds = ChildRevealBox(*w, *child);
        if (Width(bounds) <= 0 || Height(bounds) <= 0) {
            if (w->layout && w->layout->IsEnteringChild(*child)) continue;
        }
        std::vector<RectF> regions;
        bool covered = !SameRect(bounds, ChildPaintBox(*child));
        if (covered) regions.push_back(bounds);
        if (child->visible) VisitOccludingSiblings(*w, *child, [&](const RectF &sibling) {
            if (sibling.right <= bounds.left || sibling.left >= bounds.right ||
                sibling.bottom <= bounds.top || sibling.top >= bounds.bottom) return;
            if (!covered) { regions.push_back(bounds); covered = true; }
            SubtractChildRect(regions, sibling);
        });
        if (!covered) { PaintTree(p, child.get(), cx, cy, skip); continue; }
        if (regions.empty()) continue;

        // The mask clips the whole child subtree, while the parent's background stays visible
        // underneath the sibling that owns the intersection.
        p.rt->SetTransform(D2D1::Matrix3x2F::Translation(cx, cy));
        if (regions.size() == 1) {
            p.PushClip(regions.front());
            PaintTree(p, child.get(), cx, cy, skip);
            p.PopClip();
        } else if (auto *region = ChildRegionMask(p, regions)) {
            p.rt->PushLayer(D2D1::LayerParameters(D2D1::InfiniteRect(), region,
                D2D1_ANTIALIAS_MODE_ALIASED, D2D1::IdentityMatrix()), nullptr);
            PaintTree(p, child.get(), cx, cy, skip);
            p.rt->PopLayer();
            region->Release();
        } else PaintTree(p, child.get(), cx, cy, skip);
    }
    if (front) PaintTree(p, front, cx, cy, skip);
    if (clips) {
        if (mask) { p.rt->PopLayer(); mask->Release(); }
        else p.rt->PopAxisAlignedClip();
    }
    if (fading) p.rt->PopLayer();
    p.rt->SetTransform(D2D1::Matrix3x2F::Identity());
}

namespace detail {

inline RECT DragPreviewPixels(const DragPosition &at, POINT sourceOrigin, float sourceScale, UINT overlayDpi) {
    const float overlayScale = overlayDpi / 96.0f;
    const LONG left = sourceOrigin.x + std::lround(at.previewAnchor.x * sourceScale +
        (at.preview.left - at.previewAnchor.x) * overlayScale);
    const LONG top = sourceOrigin.y + std::lround(at.previewAnchor.y * sourceScale +
        (at.preview.top - at.previewAnchor.y) * overlayScale);
    return {left, top, left + static_cast<LONG>(std::ceil(Width(at.preview) * overlayScale)),
                       top + static_cast<LONG>(std::ceil(Height(at.preview) * overlayScale))};
}

inline void PaintDragPreview(const Painter &p, const LocalDrag &source, const DragPosition &at,
                             Widget *lifted, float offsetX, float offsetY) {
    if (lifted) {
        const auto where = lifted->VisualBounds();
        PaintTree(p, lifted, at.preview.left - where.left + offsetX, at.preview.top - where.top + offsetY);
    }
    if (source.paint) {
        p.rt->SetTransform(D2D1::Matrix3x2F::Translation(offsetX, offsetY));
        source.paint(p, at);
        p.rt->SetTransform(D2D1::Matrix3x2F::Identity());
    }
}

} // namespace detail

inline bool Surface::PresentDragOverlay(DragSession &session, Widget *lifted, float opacity) {
    auto &at = session.position;
    at.desktopPreview.reset();
    if (!hwnd || !session.source.desktopOverlay || (!lifted && !session.source.paint) || opacity <= 0) {
        session.overlay.reset();
        return false;
    }
    POINT origin{};
    if (!ClientToScreen(hwnd, &origin)) {
        session.overlay.reset();
        return false;
    }
    const float sourceScale = scale();
    const POINT anchor{origin.x + std::lround(at.previewAnchor.x * sourceScale),
                       origin.y + std::lround(at.previewAnchor.y * sourceScale)};
    const UINT overlayDpi = dpiapi::ForPoint(anchor);
    const auto bounds = detail::DragPreviewPixels(at, origin, sourceScale, overlayDpi);
    if (!session.overlay) session.overlay = std::make_unique<Overlay>();
    if (!session.overlay->Present(hwnd, bounds, overlayDpi, opacity, [&](auto &context, auto &overlayBrush) {
        Painter painter{&context, &overlayBrush, &fonts, &pal};
        detail::PaintDragPreview(painter, session.source, at, lifted, -at.preview.left, -at.preview.top);
    })) return false;
    at.desktopPreview = bounds;
    return true;
}

inline bool Surface::PresentDragFeedback(DragSession &session) {
    const auto &source = session.source;
    POINT origin{};
    if (!source.desktopOverlay || !source.feedback || !source.desktopFeedbackBounds ||
        !hwnd || !ClientToScreen(hwnd, &origin)) {
        session.feedbackOverlay.reset();
        return false;
    }
    const auto box = source.desktopFeedbackBounds(session.position);
    if (Width(box) <= 0 || Height(box) <= 0) {
        session.feedbackOverlay.reset();
        return true;
    }
    const float s = scale();
    const RECT bounds{origin.x + static_cast<LONG>(std::floor(box.left * s)),
                      origin.y + static_cast<LONG>(std::floor(box.top * s)),
                      origin.x + static_cast<LONG>(std::ceil(box.right * s)),
                      origin.y + static_cast<LONG>(std::ceil(box.bottom * s))};
    const LONG left = GetSystemMetrics(SM_XVIRTUALSCREEN), top = GetSystemMetrics(SM_YVIRTUALSCREEN);
    const RECT desktop{left, top, left + GetSystemMetrics(SM_CXVIRTUALSCREEN),
                                 top + GetSystemMetrics(SM_CYVIRTUALSCREEN)};
    RECT visible{};
    if (!IntersectRect(&visible, &bounds, &desktop)) {
        session.feedbackOverlay.reset();
        return true;
    }
    if (!session.feedbackOverlay) session.feedbackOverlay = std::make_unique<Overlay>();
    // Keep the arrow in source DIPs across the entire desktop. The preview can resize
    // independently at the grab point's monitor, and the feedback receives its new screen bounds.
    return session.feedbackOverlay->Present(hwnd, visible, dpi, 1.0f, [&](auto &context, auto &overlayBrush) {
        context.SetTransform(D2D1::Matrix3x2F::Translation((origin.x - visible.left) / s,
                                                            (origin.y - visible.top) / s));
        const Painter painter{&context, &overlayBrush, &fonts, &pal};
        source.feedback(painter, session.position);
    });
}

// **One paint, and the device is made here if it is not there.** Called from the loop in `App::Run`
// while something is moving, and from a subclass's WM_PAINT when nothing is -- which is why the
// arrangement is asked for again here: the loop is what normally arranges, and in that case there is
// no loop. Idempotent either way: a paint that follows a frame finds the flag already clear.
inline void Surface::Paint() {
    if (!CreateDevice() || !target) return;
    if (layoutDirty) ArrangeTree();
    // After the tree is the tree that is about to be drawn, and before anything is: a window tells a
    // client what changed here, because this is the one moment every change has to pass through. See
    // `Window::UiaAnnounce`.
    BeforeDraw();
    Painter p;
    p.rt = dc; p.br = brush; p.font = &fonts; p.pal = &pal;
    auto *lifted = LiftedWidget();
    const auto drag = DragState() && localDrag->position.phase == DragPhase::Dragging ? localDrag : nullptr;
    const float opacity = drag && std::isfinite(drag->source.previewOpacity)
        ? std::clamp(drag->source.previewOpacity, 0.0f, 1.0f) : 1.0f;
    const bool onDesktop = drag && PresentDragOverlay(*drag, lifted, opacity);
    const bool feedbackOnDesktop = drag && PresentDragFeedback(*drag);

    dc->BeginDraw();
    // Transparent when the material is there, opaque when it is not. This one call is the difference
    // between a Mica window and a grey one. See `Backdrop`.
    dc->Clear(Backdrop());
    // The page is the tree now: one walk from the root, which is the client area below the caption.
    // What the flat-list passes here used to carry is now where it belongs -- furniture before the
    // page is child order, the page-wide clip is a container's own clip, and the arrival opacity is
    // what a `Layer` is drawn through. See docs/layout.md.
    PaintTree(p, content.get(), 0.0f, 0.0f, lifted);
    if (drag) {
        if (!onDesktop && opacity > 0) {
            if (opacity < 1) dc->PushLayer(D2D1::LayerParameters(D2D1::InfiniteRect(), nullptr,
                D2D1_ANTIALIAS_MODE_PER_PRIMITIVE, D2D1::IdentityMatrix(), opacity), nullptr);
            detail::PaintDragPreview(p, drag->source, drag->position, lifted, 0, 0);
            if (opacity < 1) dc->PopLayer();
        }
        if (!feedbackOnDesktop && drag->source.feedback) drag->source.feedback(p, drag->position);
    }
    PaintFurniture(p);
    const HRESULT hr = dc->EndDraw();
    if (SUCCEEDED(hr)) {
        swap->Present(1, 0);
    } else if (hr != D2DERR_RECREATE_TARGET) {
        // Nothing to do, and the comment is the point: Direct2D batches, so an illegal
        // call is reported *here* rather than where it was made, and the entire frame
        // is discarded. That reads as "the window drew nothing", which sends you
        // looking at the layout. It has happened once already -- a FillOpacityMask in
        // the wrong antialias mode, returning D2DERR_WRONG_STATE (0x88990001) -- and
        // the way it was found was a temporary log of this HRESULT. Put one back here
        // before looking anywhere else.
    }

    // The GPU went away -- a driver update, a remote session, a virtual display driver
    // being removed. Everything device-bound is thrown away and rebuilt on the next
    // paint.
    if (hr == D2DERR_RECREATE_TARGET) {
        ReleaseDevice();
        Invalidate();
    }
}

// **What a window paints over the tree**: the caption, and the boxes the debug build draws so that a
// layout can be looked at. Called from `Surface::Paint` with the device context open and the tree
// already drawn.
inline void Window::PaintFurniture(const Painter &p) {
#if MICULA_DEBUG_LAYOUT
    if (debug::layout && content) {
        // Blue: the page's own clip, which is what a container's overflow will narrow when there is
        // one. Drawn from the client area, before the walk that draws the rest.
        p.rt->SetTransform(D2D1::Matrix3x2F::Identity());
        p.StrokeRound({ 0.0f, CaptionHeight(), ClientW(), ClientH() }, 0.0f, Rgb(0x0A84FF, 0.85f));
        PaintGuides(p, content.get(), 0.0f, 0.0f);
    }
#endif
    // Last, so a page that draws to the top of its own area cannot run under the
    // caption -- which is now client area like any other, and has nothing but paint
    // order protecting it.
    PaintCaption(p);
}

// The app icon, as an **opacity mask** rather than as a picture. Converted once, kept.
//
// Two decisions, and the second is the one worth reading.
//
// Through WIC rather than DrawIconEx: there is no GDI device context in this window at
// all -- the surface belongs to DirectComposition -- so the icon has to arrive as a
// bitmap. `CreateBitmapFromHICON` does the AND-mask-to-alpha work that makes an icon
// with soft edges composite correctly.
//
// And converted to A8, so the caption draws it in the caption's own text colour. A
// monochrome mark -- white throughout, with the shape carried entirely in the alpha
// channel -- is fine while DWM paints the caption a dark accent colour and invisible
// the moment the caption is Mica over a light wallpaper. Drawing the alpha as a mask is
// what a monochrome mark is for, and it keeps the icon legible in both themes without
// either of them being special-cased.
//
// The cost is that a *colour* icon is drawn as its silhouette. Give the window a
// monochrome mark, or no icon at all -- the title then moves up to the left edge.
inline void Window::EnsureIconBitmap() {
    if (iconBitmap || !appIcon || !dc) return;
    IWICImagingFactory *wic = nullptr;
    if (FAILED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER,
                                IID_PPV_ARGS(&wic))) || !wic)
        return;
    IWICBitmap *src = nullptr;
    IWICFormatConverter *conv = nullptr;
    if (SUCCEEDED(wic->CreateBitmapFromHICON(appIcon, &src)) && src &&
        SUCCEEDED(wic->CreateFormatConverter(&conv)) && conv &&
        SUCCEEDED(conv->Initialize(src, GUID_WICPixelFormat8bppAlpha,
                                   WICBitmapDitherTypeNone, nullptr, 0.0,
                                   WICBitmapPaletteTypeMedianCut))) {
        const D2D1_BITMAP_PROPERTIES1 props = D2D1::BitmapProperties1(
            D2D1_BITMAP_OPTIONS_NONE,
            D2D1::PixelFormat(DXGI_FORMAT_A8_UNORM, D2D1_ALPHA_MODE_STRAIGHT));
        dc->CreateBitmapFromWicBitmap(conv, &props, &iconBitmap);
    }
    if (conv) conv->Release();
    if (src) src->Release();
    wic->Release();
}

namespace detail {

inline HRESULT CreateImageFactory(IWICImagingFactory **factory) {
    return CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER,
                            IID_PPV_ARGS(factory));
}

inline std::shared_ptr<const ImagePixels> DecodeImageFrame(
    IWICImagingFactory *factory, IWICBitmapDecoder *decoder, UINT maxW, UINT maxH) {
    using Microsoft::WRL::ComPtr;
    ComPtr<IWICBitmapFrameDecode> frame;
    ComPtr<IWICBitmapScaler> scaler;
    ComPtr<IWICFormatConverter> converter;
    UINT width = 0, height = 0;
    if (FAILED(decoder->GetFrame(0, &frame)) ||
        FAILED(frame->GetSize(&width, &height)) || !width || !height)
        return {};

    UINT w = maxW ? std::min(width, maxW) : width;
    UINT h = maxH ? std::min(height, maxH) : height;
    if (std::uint64_t(w) * height <= std::uint64_t(h) * width)
        h = std::max(1u, UINT(std::uint64_t(height) * w / width));
    else
        w = std::max(1u, UINT(std::uint64_t(width) * h / height));

    constexpr UINT maxBytes = (std::numeric_limits<UINT>::max)();
    if (w > maxBytes / 4 || h > maxBytes / (w * 4)) return {};
    IWICBitmapSource *source = frame.Get();
    if (w != width || h != height) {
        if (FAILED(factory->CreateBitmapScaler(&scaler)) ||
            FAILED(scaler->Initialize(source, w, h, WICBitmapInterpolationModeFant)))
            return {};
        source = scaler.Get();
    }
    if (FAILED(factory->CreateFormatConverter(&converter)) ||
        FAILED(converter->Initialize(source, GUID_WICPixelFormat32bppPBGRA,
                                     WICBitmapDitherTypeNone, nullptr, 0.0,
                                     WICBitmapPaletteTypeCustom)))
        return {};

    auto pixels = std::make_shared<ImagePixels>();
    pixels->width = w;
    pixels->height = h;
    const UINT stride = w * 4;
    pixels->bytes.resize(stride * h);
    if (FAILED(converter->CopyPixels(nullptr, stride, stride * h, pixels->bytes.data())))
        return {};
    return pixels;
}

}  // namespace detail

inline std::shared_ptr<const ImagePixels> DecodeImage(
    const std::wstring &path, UINT maxW, UINT maxH) {
    using Microsoft::WRL::ComPtr;
    ComPtr<IWICImagingFactory> factory;
    ComPtr<IWICBitmapDecoder> decoder;
    if (path.empty() || FAILED(detail::CreateImageFactory(factory.GetAddressOf())) ||
        FAILED(factory->CreateDecoderFromFilename(path.c_str(), nullptr, GENERIC_READ,
                                                   WICDecodeMetadataCacheOnDemand, &decoder)))
        return {};
    return detail::DecodeImageFrame(factory.Get(), decoder.Get(), maxW, maxH);
}

inline std::shared_ptr<const ImagePixels> DecodeImageFromMemory(
    const void *data, std::size_t size, UINT maxW, UINT maxH) {
    if (!data || !size || size > (std::numeric_limits<DWORD>::max)()) return {};
    using Microsoft::WRL::ComPtr;
    ComPtr<IWICImagingFactory> factory;
    ComPtr<IWICStream> stream;
    ComPtr<IWICBitmapDecoder> decoder;
    // WIC takes a mutable pointer for its stream API. The decoder reads the buffer.
    auto *bytes = const_cast<BYTE *>(static_cast<const BYTE *>(data));
    if (FAILED(detail::CreateImageFactory(factory.GetAddressOf())) ||
        FAILED(factory->CreateStream(&stream)) ||
        FAILED(stream->InitializeFromMemory(bytes, static_cast<DWORD>(size))) ||
        FAILED(factory->CreateDecoderFromStream(stream.Get(), nullptr,
                                                WICDecodeMetadataCacheOnDemand, &decoder)))
        return {};
    return detail::DecodeImageFrame(factory.Get(), decoder.Get(), maxW, maxH);
}

inline std::shared_ptr<const ImagePixels> DecodeImageResource(
    HMODULE module, UINT resourceId, UINT maxW, UINT maxH) {
    if (!resourceId || resourceId > 0xffff) return {};
    const HRSRC resource = FindResourceW(module, MAKEINTRESOURCEW(resourceId),
                                         RT_RCDATA);
    if (!resource) return {};
    const DWORD size = SizeofResource(module, resource);
    const HGLOBAL loaded = LoadResource(module, resource);
    return loaded ? DecodeImageFromMemory(LockResource(loaded), size, maxW, maxH) : nullptr;
}

inline void Surface::TrimImageCache(std::size_t limit) {
    while (images.size() > limit) {
        auto oldest = std::min_element(images.begin(), images.end(), [](const auto &a, const auto &b) {
            return a.second.lastUsed < b.second.lastUsed;
        });
        images.erase(oldest);
    }
}

inline void Surface::SetImageCacheLimit(std::size_t entries) {
    imageCacheLimit = std::max(std::size_t(1), entries);
    TrimImageCache(imageCacheLimit);
}

inline void Surface::InvalidateImage(const std::wstring &path) {
    if (path.empty()) return;
    auto entry = images.lower_bound({path, 0, 0, {}});
    while (entry != images.end() && std::get<0>(entry->first) == path)
        entry = images.erase(entry);
    if (hwnd) InvalidateRect(hwnd, nullptr, FALSE);
}

inline ID2D1Bitmap1 *Surface::Image(const std::wstring &path, UINT maxW) {
    return Image(path, maxW, 0);
}

inline ID2D1Bitmap1 *Surface::Image(const std::wstring &path, UINT maxW, UINT maxH) {
    return CachedImage({path, maxW, maxH, {}});
}

inline ID2D1Bitmap1 *Surface::Image(const std::shared_ptr<const ImagePixels> &pixels) {
    return CachedImage({{}, 0, 0, pixels});
}

inline ID2D1Bitmap1 *Surface::PrepareImage(const std::wstring &path, UINT maxW, UINT maxH) {
    if (!dc) {
        lastImageResult = E_PENDING;
        if (!hwnd) return nullptr;
        if (!CreateDevice()) {
            ReleaseDevice();
            lastImageResult = E_FAIL;
            return nullptr;
        }
    }
    return Image(path, maxW, maxH);
}

inline ID2D1Bitmap1 *Surface::CachedImage(ImageKey key) {
    const auto &[path, maxW, maxH, supplied] = key;
    lastImageResult = E_INVALIDARG;
    if (path.empty() && !supplied) return nullptr;
    lastImageResult = E_PENDING;
    if (!dc) return nullptr;
    auto hit = images.find(key);
    if (hit != images.end()) {
        hit->second.lastUsed = ++imageCacheClock;
        lastImageResult = hit->second.bitmap ? S_OK : WINCODEC_ERR_BADIMAGE;
        return hit->second.bitmap.Get();
    }

    const UINT limit = dc->GetMaximumBitmapSize();
    const auto pixels = supplied ? supplied :
        DecodeImage(path, maxW ? std::min(maxW, limit) : limit,
                          maxH ? std::min(maxH, limit) : limit);
    Microsoft::WRL::ComPtr<ID2D1Bitmap1> bitmap;
    lastImageResult = WINCODEC_ERR_BADIMAGE;
    if (pixels) {
        lastImageResult = E_INVALIDARG;
        if (!pixels->width || !pixels->height ||
            pixels->width > limit || pixels->height > limit ||
            pixels->width > (std::numeric_limits<UINT>::max)() / 4 ||
            pixels->bytes.size() / (std::uint64_t(pixels->width) * 4) < pixels->height)
            return nullptr;

        const auto props = D2D1::BitmapProperties1(D2D1_BITMAP_OPTIONS_NONE,
            D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED),
            96.0f, 96.0f);
        lastImageResult = dc->CreateBitmap(D2D1::SizeU(pixels->width, pixels->height),
                                           pixels->bytes.data(), pixels->width * 4, &props, &bitmap);
        if (FAILED(lastImageResult)) return nullptr;
    }
    TrimImageCache(imageCacheLimit - 1);
    auto entry = images.emplace(std::move(key), ImageEntry{std::move(bitmap), ++imageCacheClock});
    return entry.first->second.bitmap.Get();
}

inline void Window::SetCaptionButtons(std::vector<CaptionButton> buttons) {
    const auto &previous = CaptionButtons();
    const bool sameSlots = std::equal(buttons.begin(), buttons.end(), previous.begin(), previous.end(),
        [](const CaptionButton &a, const CaptionButton &b) {
            return a.role == b.role && a.visible == b.visible && a.size == b.size &&
                   CaptionButtonGap(a) == CaptionButtonGap(b);
        });
    const bool animate = sameSlots && Animations() && Visible();
    auto fades = sameSlots ? captionMotion : std::vector<CaptionButtonMotion>(buttons.size());
    if (!animate) {
        for (size_t i = 0; i < buttons.size(); ++i)
            fades[i].checked = CaptionChecked(buttons[i]);
    }
    auto next = std::make_shared<const std::vector<CaptionButton>>(std::move(buttons));
    CancelCaptionPress();
    captionButtons = std::move(next);
    captionMotion = std::move(fades);
    if (!sameSlots) captionHot = -1;
    if (captionBody_) layoutDirty = true;
    Invalidate();
}

inline void Window::SetCompactCaptionButtons(bool compact) {
    if (compactCaptionButtons == compact) return;
    CancelCaptionPress();
    compactCaptionButtons = compact;
    if (captionBody_) layoutDirty = true;
    const float width = compact ? kCaptionH : kCaptionBtnW;
    if (Animations() && Visible()) captionWidth.To(width);
    else {
        captionWidth.Set(width);
        captionHot = -1;
    }
    Invalidate();
}

inline float Window::CaptionButtonsLeft() const {
    float left = ClientW();
    float gap = 0.0f;
    for (const auto &button : CaptionButtons()) {
        if (!button.visible) continue;
        left -= gap + CaptionButtonWidth(button);
        gap = CaptionButtonGap(button);
    }
    return left;
}

inline float Window::CaptionButtonWidth(const CaptionButton &button) const {
    if (button.size == CaptionButtonSize::Standard) return kCaptionBtnW;
    if (button.size == CaptionButtonSize::Compact) return kCaptionH;
    return Animations() ? captionWidth.value : captionWidth.to;
}

inline D2D1_RECT_F Window::CaptionButtonRect(const CaptionButton &button, float &left) const {
    const D2D1_RECT_F rect = { left, 0, left + CaptionButtonWidth(button), kCaptionH };
    left = rect.right + CaptionButtonGap(button);
    return rect;
}

inline void Window::SetCaptionHot(int index) {
    if (captionHot == index) return;
    captionHot = index;
    Invalidate();
}

inline void Window::TrackCaptionHover(int index) {
    SetCaptionHot(index);
    if (index >= 0) {
        TRACKMOUSEEVENT tme = { sizeof(tme), TME_LEAVE | TME_NONCLIENT, hwnd, 0 };
        TrackMouseEvent(&tme);
    }
}

inline void Window::CancelCaptionPress() {
    if (captionDown < 0) return;
    captionDown = -1;
    SetCaptionHot(-1);
    if (hwnd && GetCapture() == hwnd) ReleaseCapture();
    Invalidate();
}

inline void Window::ClickCaptionButton(int index) {
    // Hold the list alive in case the callback replaces it.
    const auto buttons = captionButtons;
    const auto &button = (*buttons)[index];
    if (button.onClick) {
        button.onClick();
        return;
    }
    switch (button.role) {
    case CaptionButtonRole::Minimize: ShowWindow(hwnd, SW_MINIMIZE); break;
    case CaptionButtonRole::Maximize: ShowWindow(hwnd, IsZoomed(hwnd) ? SW_RESTORE : SW_MAXIMIZE); break;
    case CaptionButtonRole::Close: Close(); break;
    case CaptionButtonRole::Custom: break;
    }
}

inline void Window::SetCaptionContent(Widget *widget, float left, float dragSpace) {
    if (!captionBody_) {
        if (!widget) return;
        captionBody_ = EnsureContent();
        auto frame = std::make_unique<View>();
        frame->host = this;
        frame->SetLayout(new CaptionLayout(*this));
        frame->Add(content.release());
        content = std::move(frame);
    }
    captionLeft_ = (std::max)(0.f, left);
    captionDragSpace_ = (std::max)(0.f, dragSpace);
    auto *old = CaptionContent();
    if (old != widget) {
        captionBelow_ = false;
        if (old) content->Remove(old);
        captionUid_ = widget ? content->Add(widget)->uid : 0;
    }
    layoutDirty = true;
    Invalidate();
}

inline void Window::PaintCaption(const Painter &p) {
    float left = CaptionButtonsLeft();
    const Palette &c = *p.pal;
    // Dimmed when the window is not the active one, which is the one caption cue people
    // read without knowing they are reading it.
    const D2D1_COLOR_F fg = active ? c.textPrimary : c.textDisabled;

    const auto *bar = CaptionContent();
    const bool showTitle = !bar || !bar->visible || captionBelow_;
    if (showTitle) EnsureIconBitmap();
    if (showTitle && iconBitmap && left >= 36.0f) {
        // The four-argument overload, which belongs to ID2D1DeviceContext. The
        // five-argument one with the D2D1_OPACITY_MASK_CONTENT enum is
        // ID2D1RenderTarget's, and it is only legal while the antialias mode is
        // ALIASED -- called otherwise it does not fail at the call, it fails at
        // EndDraw, which throws the *entire frame* away. The window came up as a sheet
        // of bare Mica with nothing on it, and nothing in the code had moved except
        // this line.
        const D2D1_SIZE_F sz = iconBitmap->GetSize();
        const float mid = CaptionHeight() * 0.5f;
        const D2D1_RECT_F dst = D2D1::RectF(12, mid-8, 28, mid+8);
        const D2D1_RECT_F src = D2D1::RectF(0, 0, sz.width, sz.height);
        // ALIASED for the duration, and it is not optional: FillOpacityMask refuses in
        // per-primitive antialiasing mode and returns D2DERR_WRONG_STATE -- which
        // Direct2D reports at EndDraw, not at the call, so the whole frame vanishes and
        // the window comes up as bare Mica with nothing on it.
        //
        // Nothing is lost by it. The mode governs *geometry* edges, and there is no
        // geometry here: the mask is an A8 bitmap whose own edges are already
        // antialiased, and it is sampled, not rasterised.
        dc->SetAntialiasMode(D2D1_ANTIALIAS_MODE_ALIASED);
        dc->FillOpacityMask(iconBitmap, p.Brush(fg), &dst, &src);
        dc->SetAntialiasMode(D2D1_ANTIALIAS_MODE_PER_PRIMITIVE);
    }

    // Beside the icon when there is one, and at the icon's own inset when there is not.
    const float titleLeft = iconBitmap ? 36.0f : 12.0f;
    if (showTitle && left - 8 > titleLeft) {
        RectF box{titleLeft, 0, left - 8, CaptionHeight()};
        const std::wstring title = Title();
        p.AlignTitle(box, CaptionTitleAlign(), title, p.font->caption);
        p.Text(title, box, p.font->caption, fg);
    }

    const auto &buttons = CaptionButtons();
    for (int i = 0; i < static_cast<int>(buttons.size()); i++) {
        const auto &button = buttons[i];
        if (!button.visible) continue;
        const auto r = CaptionButtonRect(button, left);
        Glyph icon = button.icon;
        if (!icon) {
            switch (button.role) {
            case CaptionButtonRole::Minimize: icon = Glyph(L"\uE921"); break;
            case CaptionButtonRole::Maximize: icon = Glyph(IsZoomed(hwnd) ? L"\uE923" : L"\uE922"); break;
            case CaptionButtonRole::Close: icon = glyph::kClose; break;
            case CaptionButtonRole::Custom: break;
            }
        }
        D2D1_COLOR_F glyphColour = fg;
        const float t = captionMotion[i].hover;
        const float checked = Animations() ? captionMotion[i].checked : CaptionChecked(button);
        const bool pressed = captionDown == i && captionHot == i;
        if (button.role == CaptionButtonRole::Close) {
            if (t > 0.0f) {
                p.Fill(r, Fade(pressed ? Rgb(0xC42B1C, 0.9f) : Rgb(0xC42B1C), t));
                glyphColour = Mix(fg, Rgb(0xFFFFFF), t);
            }
        } else if (t > 0.0f && checked < 1.0f) {
            p.Fill(r, Fade(pressed ? c.subtlePressed : c.subtleHover, t * (1.0f - checked)));
        }
        if (checked > 0.0f) {
            const D2D1_RECT_F background = { r.left + 2, r.top + 3, r.right - 2, r.bottom - 3 };
            const auto accent = pressed ? c.accentPressed : Mix(c.accent, c.accentHover, t);
            p.FillRound(background, 5.0f, Fade(accent, checked));
            glyphColour = Mix(fg, c.accentText, checked);
        }
        if (icon) {
            const float gw = p.MeasureWidth(icon, p.font->iconSmall);
            p.Text(icon, { (r.left + r.right) / 2 - gw / 2, 0, r.right, kCaptionH },
                   p.font->iconSmall, glyphColour);
        }
    }
}

// Which part of the window a point is over, in the codes Windows expects back from
// WM_NCHITTEST.
//
// Two of these answers are load-bearing beyond hit-testing. `HTMAXBUTTON` is what makes
// Windows 11 offer its snap-layout flyout when the pointer rests on the maximise
// button -- a custom caption that returns HTCLIENT there silently loses a feature
// people use. `HTCAPTION` is what makes dragging, double-click-to-maximise and the
// right-click window menu keep working without any of them being reimplemented.
inline LRESULT Window::CaptionHitTest(POINT screen, int *button) const {
    if (button) *button = -1;
    RECT wr;
    GetWindowRect(hwnd, &wr);
    const float s = dpi / 96.0f;
    const float x = (screen.x - wr.left) / s;
    const float y = (screen.y - wr.top) / s;
    const float w = (wr.right - wr.left) / s;
    const float h = (wr.bottom - wr.top) / s;

    // The frame is gone from the client area, so the grips are synthesised. Corners
    // first, or a corner would answer as whichever edge was tested first.
    if (resizable && !IsZoomed(hwnd)) {
        const bool l = x < kResizeGrip, r = x >= w - kResizeGrip;
        const bool t = y < kResizeGrip, b = y >= h - kResizeGrip;
        if (t && l) return HTTOPLEFT;
        if (t && r) return HTTOPRIGHT;
        if (b && l) return HTBOTTOMLEFT;
        if (b && r) return HTBOTTOMRIGHT;
        if (t) return HTTOP;
        if (b) return HTBOTTOM;
        if (l) return HTLEFT;
        if (r) return HTRIGHT;
    }
    POINT client = screen;
    ScreenToClient(hwnd, &client);
    const float cx = client.x / s;
    const float cy = client.y / s;
    if (cy >= 0 && cy < CaptionHeight() && cx >= 0 && cx < ClientW()) {
        float left = CaptionButtonsLeft();
        const auto &buttons = CaptionButtons();
        for (int i = 0; i < static_cast<int>(buttons.size()); i++) {
            const auto &entry = buttons[i];
            if (!entry.visible) continue;
            const auto rect = CaptionButtonRect(entry, left);
            if (cx >= rect.left && cx < rect.right && cy < rect.bottom) {
                if (button) *button = i;
                switch (entry.role) {
                case CaptionButtonRole::Minimize: return HTMINBUTTON;
                case CaptionButtonRole::Maximize: return HTMAXBUTTON;
                case CaptionButtonRole::Close: return HTCLOSE;
                case CaptionButtonRole::Custom: return HTBORDER;
                }
            }
        }
        if (auto *bar = CaptionContent())
            if (bar->visible && bar->enabled && bar->Covers(cx, cy)) return HTCLIENT;
        return HTCAPTION;
    }
    return HTCLIENT;
}

inline Layer *Surface::LeavingLayer() { return LeavingIn(content.get()); }

inline Layer *Surface::LeavingIn(Widget *w) {
    if (!w || !w->visible) return nullptr;
    if (Layer *l = w->AsLayer()) {
        if (l->Leaving()) return l;
    }
    for (const auto &child : w->children)
        if (Layer *l = LeavingIn(child.get())) return l;
    return nullptr;
}

inline Widget *Surface::HitTest(float x, float y) {
    // One fade's worth of "no": while a layer is on its way out, nothing answers the pointer. What
    // is being dismissed is not a place to be pressed again, the controls on it are on their way to
    // being gone, and the page under it was not clickable a moment ago either.
    if (LeavingLayer()) return nullptr;
    return content ? HitTestIn(content.get(), x, y) : nullptr;
}

// The last child that covers the point, depth first: the reverse of the order it is painted in, so
// whatever is drawn on top is whatever the click reaches. A modul layer covers the page by
// construction, so a click that misses its contents finds the layer itself and stops there -- there
// is no "under it" to reach, which is the whole of what modal means here.
//
// `x, y` arrive in the space `w`'s *rect* is measured in, and the first thing this does is take the
// point into `w`'s own space -- the space its children's rectangles are in -- by our own origin.
// Painting does the same thing from the other end, adding each widget's origin as it goes down, and
// the two walks agreeing about it is the whole of what makes a click land on what is under the
// pointer. Leaving it out is what made every click read as thirty-two DIPs below where it was made:
// the page's own origin is the caption bar, and nothing was taking it off.
inline Widget *Surface::HitTestIn(Widget *w, float x, float y, bool for_hover, const Widget *skip) {
    const D2D1_RECT_F self = w->VisualBounds();
    x -= self.left;
    y -= self.top;
    for (auto it = w->children.rbegin(); it != w->children.rend(); ++it) {
        Widget *child = it->get();
        if (child == skip || !child->visible || (!child->enabled && (!for_hover || child->tips.empty()))) continue;
        // The point in the child's arranged space, and then in its own space. A widget on its way
        // somewhere is reached where it *looks*: the same difference between where it was arranged
        // and where it is drawn that painting puts on is taken off here.
        const D2D1_RECT_F where = child->VisualBounds();
        if (!child->Covers(x - (where.left - child->rect.left), y - (where.top - child->rect.top)))
            continue;
        bool covered = w->layout && w->layout->IsEnteringChild(*child) &&
            !Inside(ChildRevealBox(*w, *child), x, y);
        VisitOccludingSiblings(*w, *child, [&](const RectF &sibling) {
            covered = covered || Inside(sibling, x, y);
        });
        if (covered) continue;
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
            if (Widget *deep = HitTestIn(child, x, y, for_hover, skip)) return deep;
        return child;
    }
    return nullptr;
}

// Where a widget's own space begins in the client area: the accumulated origins of the widgets
// above it. The root's rectangle is in client coordinates -- that is what the arrange pass gives it
// -- so the walk starts at the widget's parent.
inline D2D1_POINT_2F Surface::OriginOf(const Widget *w) const {
    float x = 0.0f, y = 0.0f;
    for (const Widget *at = w ? w->parent : nullptr; at; at = at->parent) {
        const D2D1_RECT_F r = at->VisualBounds();
        x += r.left;
        y += r.top;
    }
    return D2D1::Point2F(x, y);
}

inline RECT Surface::ScreenBox(const Widget *w) const {
    return ScreenBox(w, w ? w->rect : D2D1_RECT_F{});
}

inline RECT Surface::ScreenBox(const Widget *w, const D2D1_RECT_F &local) const {
    RECT r = {};
    if (!w || !hwnd) return r;
    const D2D1_RECT_F b = w->VisualBounds();
    const D2D1_POINT_2F o = OriginOf(w);
    POINT origin = { 0, 0 };
    ClientToScreen(hwnd, &origin);
    const float s = scale();
    // The box is in the space the widget's `rect` is measured in, and the widget is *drawn* where its own
    // placement has taken it: the difference travels, so a tip about a row of something still gliding goes
    // with the row.
    const float x = o.x + b.left - w->rect.left, y = o.y + b.top - w->rect.top;
    r.left = origin.x + (LONG)std::lround((x + local.left) * s);
    r.top = origin.y + (LONG)std::lround((y + local.top) * s);
    r.right = origin.x + (LONG)std::lround((x + local.right) * s);
    r.bottom = origin.y + (LONG)std::lround((y + local.bottom) * s);
    return r;
}

inline void Surface::DismissOthers(Widget *except, float x, float y) {
    std::vector<Layer *> layers;
    CollectLayers(content.get(), layers);
    // Three things survive a click. What the click was over, and the widgets above it. What is
    // *above* it -- a layer over a layer keeps its place while the lower one is being used, and
    // "above" in a tree is "later in the order", which is where the walk found it. And any layer
    // whose own body holds the click, wherever the click was aimed: a dialog sits below the button
    // on it, so an order alone would read a click on that button as a click outside the dialog.
    size_t stop = layers.size();
    if (except) {
        for (size_t i = 0; i < layers.size(); i++) {
            if (!layers[i]->Holds(except)) continue;
            stop = i;
            break;
        }
    }
    for (size_t i = 0; i < stop; i++) {
        Layer *l = layers[i];
        if (l->Holds(except) || !l->BackdropReady()) continue;
        const D2D1_POINT_2F o = OriginOf(l);
        if (Inside(l->Body(), x - o.x, y - o.y)) continue;
        l->Dismiss();
    }
}

inline void Surface::CollectLayers(Widget *w, std::vector<Layer *> &out) {
    if (!w) return;
    for (const auto &child : w->children) {
        if (!child->visible) continue;
        if (Layer *l = child->AsLayer()) out.push_back(l);
        CollectLayers(child.get(), out);
    }
}

// The layer the window's keyboard goes to first: the last of the raised controls that is one,
// which is the same one the pointer would reach -- the hit test walks the list this way round.
inline Layer *Surface::TopLayer() {
    return content ? TopLayerIn(content.get()) : nullptr;
}

inline Layer *Surface::TopLayerIn(Widget *w) {
    for (auto it = w->children.rbegin(); it != w->children.rend(); ++it) {
        Widget *child = it->get();
        if (!child->visible) continue;
        // Depth first, and the deepest wins: a dialog with a flyout open over it has the flyout on
        // top, and the flyout's own contents are above the flyout.
        if (Layer *l = TopLayerIn(child)) return l;
        if (Layer *l = child->AsLayer()) return l;
    }
    return nullptr;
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
        DragRemoving(child);
        if (capture && child->Holds(capture)) capture = nullptr;
        if (hovered && child->Holds(hovered)) hovered = nullptr;
        // Retired rather than deleted while a message is being dispatched: the page was told inside
        // a callback of its own, and a page that kept a pointer to the layer has a live object to
        // read until that message returns. See Surface::retired.
        if (dispatchDepth > 0) retired.emplace_back(std::move(w->children[i]));
        w->children.erase(w->children.begin() + (ptrdiff_t)i);
    }
}

inline bool Surface::RefreshHover() {
    POINT pt = {};
    if (!GetCursorPos(&pt)) return false;
    // Nothing changes state while a layer is on its way out. The pointer cannot reach anything (see
    // HitTest), so the answer is the same as last frame's -- and a highlight going out under the
    // cursor as a panel began to fade would be the one thing in the picture moving that is not the
    // fade.
    if (LeavingLayer()) return false;
    // **A finger is not hovering anything**, and the mouse's position is not where the finger is: while
    // one is down the pointer is the finger, and what is under it is what it is holding. See `MoveTo`.
    if (finger) return HoverTo(nullptr);
    // **And a finger that has lifted takes its hover with it.** The cursor is not where a finger was,
    // and on a touchscreen it may be nowhere near it -- the same reason `pointerX` exists at all. Asking
    // `GetCursorPos` after a finger lets go is asking about a place nobody is pointing at, and lighting
    // a row under a cursor that never moved there. Until a mouse really arrives, the last hand that
    // touched this window is all this window knows, and a finger does not hover.
    if (pointerHand == Hand::Finger) return HoverTo(nullptr);
    // Whose window the pointer is actually over. A cursor resting on something else
    // must not leave a control lit: this is called from the tick, not from a mouse
    // message, so there is no WM_MOUSELEAVE to lean on.
    const bool mine = WindowFromPoint(pt) == hwnd;
    ScreenToClient(hwnd, &pt);
    const float s = scale();
    Widget *over = (capture || mine) ? HoverTarget(pt.x / s, pt.y / s) : nullptr;
    return HoverTo(over);
}

// One widget is hovered and every other one is not. A walk rather than a loop over a list, and the
// point of doing it from the tick is that the widget which is *not* under the pointer has to be told
// so whether or not it ever heard about a move: a page can change shape under a pointer that has not
// moved at all.
inline bool Surface::SetHover(Widget *w, Widget *over) {
    bool changed = false;
    for (const auto &child : w->children) {
        const bool now = (child.get() == over);
        if (child->hover != now) {
            child->hover = now;
            changed = true;
        }
        if (SetHover(child.get(), over)) changed = true;
    }
    return changed;
}

// The pointer is over `over`, or over nothing when that is null. The tree is told by `SetHover`, the
// surface remembers it, and whatever asked to hear about it hears about it -- in that order, because
// the thing being told is usually about to ask the tree what it just did.
//
// **Called from the move as well as from the frame.** The frame is where the *correction* is made (a
// page that changed shape under a stationary pointer), and the move is where the hover really happens:
// the frame loop only runs while something is animating, so a window sitting still under a still
// pointer has no frames to notice anything in. See `MoveTo` and `RefreshHover`.
inline bool Surface::HoverTo(Widget *over) {
    Widget *was = hovered;
    hovered = over;
    const bool changed = content ? SetHover(content.get(), over && over->enabled ? over : nullptr) : false;
    if (was != over && onHoverMoved) onHoverMoved(was, over);
    return changed;
}

// The pointer moved, in client DIPs. The widget under the pointer hears about it, and so does any
// widget whose watched region outside itself contains it -- a scroll bar showing itself when the
// pointer crosses the page it scrolls is what that exists for. Nobody else hears about it: being
// told about every move in the window is not the same offer, it is a coordinate space each control
// would then have to correct by hand.
//
// The same walk as HitTestIn, and it has to be: what a control is offered a point *by* has to be
// what the hit test would have chosen at that point, or a control is told about moves that are not
// over it. `x, y` are in the space `w`'s rect is measured in; the point goes into `w`'s own space
// here, once, and the children are then handed points in theirs.
inline bool Surface::SendMove(Widget *w, float x, float y, Widget *over) {
    const D2D1_RECT_F self = w->VisualBounds();
    x -= self.left;
    y -= self.top;
    bool tracks = false;
    for (const auto &child : w->children) {
        Widget *c = child.get();
        if (!c->visible || !c->enabled) continue;
        const D2D1_RECT_F where = c->VisualBounds();
        const float px = x - (where.left - c->rect.left);
        const float py = y - (where.top - c->rect.top);
        // The same walk the hit test makes, and it has to be: a container that is not showing the point
        // is not offered it, or a row under a reveal would light up before there is anything to light.
        // The container itself is still offered it, which is what a scroll bar at the edge of a page
        // hears the pointer through.
        const bool shown = !c->Clips() || Inside(c->ClipBox(), px, py);
        if ((c == over && shown) || (shown && Inside(c->ExternalRegion(), px, py))) {
            c->OnPointerMove(px, py);
            if (c->TracksPointer()) tracks = true;
        }
        if (shown && SendMove(c, x, y, over)) tracks = true;
    }
    return tracks;
}

// Everything puts away what it is showing -- an open list, a peeked pane. A walk rather than a
// broadcast to a list, and the reason it is a broadcast at all is that a control cannot see a click
// or a deactivation it did not get.
inline void Surface::DismissIn(Widget *w, DismissReason reason) {
    for (const auto &child : w->children) {
        if (reason == DismissReason::WindowDeactivated) child->OnWindowDeactivated();
        else child->Dismiss();
        child->hover = false;
        DismissIn(child.get(), reason);
    }
}

// The gesture that was in progress cannot finish: see `Surface::CancelCapture`.
inline bool Surface::DragWidgetAttached(const Widget *widget) const {
    // Search by address before reading the widget. A query may have replaced the tree.
    const auto find = [&](const auto &self, const Widget *node) -> bool {
        if (!node || !node->visible || !node->enabled) return false;
        if (node == widget) return true;
        for (const auto &child : node->children)
            if (self(self, child.get())) return true;
        return false;
    };
    return widget && find(find, content.get());
}

inline RectF Surface::DrawnBox(const Widget *widget) const {
    const auto origin = OriginOf(widget);
    const auto box = widget->VisualBounds();
    return Rect(origin.x + box.left, origin.y + box.top, Width(box), Height(box));
}

inline bool Post(Window *w, std::function<void()> fn);

inline void Widget::SetDropHandler(DropHandler handler) {
    dropHandler_ = handler.drop ? std::make_shared<DropHandler>(std::move(handler)) : nullptr;
}

inline bool Widget::AcceptsDrops() const { return static_cast<bool>(dropHandler_); }

inline DropAction Widget::OnDropOver(const DropEvent &event) {
    const auto handler = dropHandler_;
    if (handler && handler->chooseAction) return handler->chooseAction(event);
    if (!handler) return event.proposed;
    return !(event.keyState & MK_SHIFT) && AllowsDrop(event.allowed, DropAction::Copy)
        ? DropAction::Copy : DropAction::None;
}

inline void Widget::OnDropHoverChanged(bool inside) {
    const auto handler = dropHandler_;
    if (handler && handler->hoverChanged) handler->hoverChanged(inside);
}

inline bool Widget::OnDrop(const DropEvent &event, DropAction action) {
    const auto handler = dropHandler_;
    return handler && handler->drop(event, action);
}

inline bool Widget::ArmOleDrag(OleDrag drag) {
    auto *owner = surface();
    if (!owner || !owner->AsWindow() || !drag.prepare || owner->capturing != Surface::Hand::Mouse
        || owner->captureButton != MouseButton::Left) return false;
    LocalDrag gesture;
    gesture.threshold = drag.threshold;
    if (!ArmDrag(std::move(gesture))) return false;
    owner->localDrag->ole = std::move(drag);
    return true;
}

inline bool Widget::ArmDrag(LocalDrag drag) {
    auto *w = surface();
    if (!w || w->capture != this || w->localDrag ||
        (w->capturing == Surface::Hand::Finger && drag.touch == TouchDrag::Disabled)) return false;
    if (!drag.visual) drag.visual = this;
    if (!w->DragWidgetAttached(drag.visual)) return false;
    auto session = std::make_shared<Surface::DragSession>();
    session->position.press = session->position.pointer = {w->pressX, w->pressY};
    session->position.origin = session->position.preview = w->DrawnBox(drag.visual);
    session->position.previewAnchor = session->position.press;
    session->position.button = w->captureButton;
    session->started = MonotonicSeconds();
    session->source = std::move(drag);
    w->localDrag = std::move(session);
    return true;
}

inline Widget *Surface::LiftedWidget() const {
    if (!localDrag || !localDrag->source.lift ||
        localDrag->position.phase != DragPhase::Dragging) return nullptr;
    auto *visual = localDrag->source.visual;
    return DragWidgetAttached(visual) ? visual : nullptr;
}

inline void Surface::EndLocalDrag() {
    if (!localDrag) return;
    localDrag->feedbackOverlay.reset();
    localDrag->overlay.reset();
    if (localDrag->position.phase == DragPhase::Dragging) {
        if (localDrag->source.relayout) layoutDirty = true;
        lastClickWidget = nullptr;
        Invalidate();
    }
    localDrag.reset();
    localDragPointer = 0;
}

inline void Surface::DragRemoving(Widget *subtree) {
    if (!localDrag || (!subtree->Holds(capture) && !subtree->Holds(localDrag->source.visual) &&
                       !subtree->Holds(localDrag->target))) return;
    EndLocalDrag();
    if (capture) capture->pressed = false;
    capture = panning = nullptr;
    if (hwnd && GetCapture() == hwnd) ReleaseCapture();
}

inline std::optional<LocalDrop> Surface::ResolveLocalDrop(float x, float y) {
    const auto session = localDrag;
    auto &position = session->position;
    const auto &source = session->source;
    const auto valid = [&] {
        return localDrag == session && DragWidgetAttached(capture) &&
            DragWidgetAttached(source.visual) && (!session->target || DragWidgetAttached(session->target));
    };
    if (!valid() || (source.valid && !source.valid()) || !valid()) {
        if (localDrag == session) CancelCapture();
        return {};
    }
    position.pointer = {x, y};
    const auto &origin = position.origin;
    float left = origin.left + (source.axis == DragAxis::Vertical ? 0 : x - position.press.x);
    float top = origin.top + (source.axis == DragAxis::Horizontal ? 0 : y - position.press.y);
    if (source.bounds) {
        const auto &bounds = *source.bounds;
        left = std::clamp(left, bounds.left, (std::max)(bounds.left, bounds.right - Width(origin)));
        top = std::clamp(top, bounds.top, (std::max)(bounds.top, bounds.bottom - Height(origin)));
    }
    position.preview = Rect(left, top, Width(origin), Height(origin));
    position.previewAnchor = {position.press.x + left - origin.left, position.press.y + top - origin.top};
    position.target.reset();
    session->target = nullptr;
    if (!content || LeavingLayer() || !Inside(DrawnBox(content.get()), x, y)) return {};
    for (auto *target = HitTestIn(content.get(), x, y, false, LiftedWidget()); target; target = target->parent) {
        const auto uid = target->uid;
        session->target = target;
        auto offer = target->QueryDrop(source, position);
        if (!valid() || target->uid != uid) {
            if (localDrag == session) CancelCapture();
            return {};
        }
        if (offer) {
            if (session->finishing && offer->commit && source.valid && (!source.valid() || !valid())) {
                if (localDrag == session) CancelCapture();
                return {};
            }
            position.target = DragPosition::Target{offer->id, offer->bounds, offer->anchor, bool(offer->commit)};
            return offer;
        }
    }
    session->target = nullptr;
    return {};
}

inline bool Surface::UpdateLocalDrag(float x, float y, bool allowStart) {
    const auto session = localDrag;
    if (!DragWidgetAttached(capture) || !DragWidgetAttached(session->source.visual)) {
        if (!DragWidgetAttached(capture)) capture = nullptr;
        CancelCapture();
        return true;
    }
    auto &position = session->position;
    const auto previousPointer = position.pointer;
    bool started = false;
    if (position.phase == DragPhase::Prepared) {
        position.pointer = {x, y};
        const float distance = std::hypot(x - position.press.x, y - position.press.y);
        const bool hold = capturing == Hand::Finger && session->source.touch == TouchDrag::Hold;
        if (hold && (distance >= kTouchSlop || panning)) {
            EndLocalDrag();
            return false;
        }
        if (!allowStart || (hold ? MonotonicSeconds() - session->started < session->source.holdSeconds
                                 : distance < session->source.threshold)) return false;
        position.phase = DragPhase::Dragging;
        started = true;
        capture->pressed = false;
        panning = nullptr;
        capture->OnPressCanceled();
        if (localDrag != session) return true;
        if (session->ole) {
            // OLE pumps messages. Finish the current pointer dispatch before entering it.
            auto *window = AsWindow();
            auto *widget = capture;
            const auto uid = widget->uid;
            if (!Post(window, [window, session, widget, uid] {
                if (window->localDrag != session) return;
                if (!window->DragWidgetAttached(widget)) {
                    window->CancelCapture();
                    return;
                }
                const auto &drag = *session->ole;
                auto data = (GetKeyState(VK_LBUTTON) & 0x8000) ? drag.prepare() : std::nullopt;
                if (window->localDrag != session) return;
                window->CancelCapture();
                if (!data || !window->alive || !window->DragWidgetAttached(widget)
                    || widget->uid != uid) return;
                const auto result = StartDrag(*data, drag.allowed, drag.preferred);
                if (drag.onFinished && window->alive && window->DragWidgetAttached(widget)
                    && widget->uid == uid) drag.onFinished(result);
            })) CancelCapture();
            Invalidate();
            return true;
        }
    }
    if (session->ole) return true;
    const auto previous = position.target;
    const auto preview = position.preview;
    ResolveLocalDrop(x, y);
    if (localDrag == session) {
        const auto &target = position.target;
        const bool changed = bool(previous) != bool(target) ||
            (previous && target && (previous->id != target->id || previous->accepted != target->accepted));
        const bool previewMoved = !SameRect(preview, position.preview);
        if (session->source.relayout && (started || changed || previewMoved)) layoutDirty = true;
        if (started || changed || previewMoved ||
            previousPointer.x != x || previousPointer.y != y ||
            (previous && target && (!SameRect(previous->bounds, target->bounds) ||
             previous->anchor.x != target->anchor.x || previous->anchor.y != target->anchor.y))) Invalidate();
    }
    return true;
}

inline void Surface::CancelCapture() {
    Widget *w = capture;
    const auto button = captureButton;
    const bool armed = bool(localDrag);
    const bool drag = armed && localDrag->position.phase == DragPhase::Dragging;
    if (armed && !DragWidgetAttached(w)) w = nullptr;
    EndLocalDrag();
    if (w) lastClickWidget = nullptr;
    finger = 0;
    // The gesture is abandoned rather than finished, so nothing carries on from it: a page left to
    // coast into its own end would be an animation nobody asked for, from a hand that is not there.
    panning = nullptr;
    capture = nullptr;
    if (armed && hwnd && GetCapture() == hwnd) ReleaseCapture();
    if (!w) return;
    w->pressed = false;
    if (!drag && w->enabled) {
        if (armed) w->OnPressCanceled();
        else w->OnRelease(button);
    }
    Invalidate();
}

inline void Surface::TrackLeave() {
    if (!hwnd) return;
    TRACKMOUSEEVENT tme = { sizeof(tme), TME_LEAVE, hwnd, 0 };
    TrackMouseEvent(&tme);
}

// The input path, whole. See the note on the declaration for what this is and why it is one function.
inline bool Surface::HandMessage(HWND h, UINT m, WPARAM wp, LPARAM lp) {
    const float s = scale();
    const float mx = (float)GET_X_LPARAM(lp) / s;
    const float my = (float)GET_Y_LPARAM(lp) / s;
    const auto extraButton = [&] {
        if (m == WM_MBUTTONDOWN || m == WM_MBUTTONUP) return MouseButton::Middle;
        return GET_XBUTTON_WPARAM(wp) == XBUTTON1 ? MouseButton::X1 : MouseButton::X2;
    };
    const auto release = [&](MouseButton button) {
        const unsigned bit = 1u << static_cast<unsigned>(button);
        const bool handled = (handledMouseButtons & bit) != 0;
        handledMouseButtons &= ~bit;
        if (!capture || capturing != Hand::Mouse || captureButton != button) return handled || capture;
        pointerX = mx;
        pointerY = my;
        ReleaseAt(Hand::Mouse, button);
        return true;
    };
    const auto pressAlternate = [&](MouseButton button) {
        const unsigned bit = 1u << static_cast<unsigned>(button);
        handledMouseButtons &= ~bit;
        if (!capture && !PressAt(mx, my, Hand::Mouse, button)) return false;
        handledMouseButtons |= bit;
        return true;
    };
    switch (m) {
    case WM_MOUSEMOVE:
        TrackLeave();
        if (MoveTo(mx, my, Hand::Mouse, true)) Invalidate();
        return true;
    case WM_MOUSELEAVE:
        HoverTo(nullptr);
        Invalidate();
        return true;
    case WM_LBUTTONDOWN:
        PressAt(mx, my, Hand::Mouse);
        return true;
    case WM_LBUTTONUP:
        release(MouseButton::Left);
        return true;
    case WM_MBUTTONDOWN:
    case WM_XBUTTONDOWN:
        return pressAlternate(extraButton());
    case WM_MBUTTONUP:
    case WM_XBUTTONUP:
        return release(extraButton());
    case WM_RBUTTONDOWN:
        return pressAlternate(MouseButton::Right);
    case WM_RBUTTONUP: {
        if (release(MouseButton::Right)) return true;
        // Unclaimed right clicks open the context menu on release.
        POINT at = { GET_X_LPARAM(lp), GET_Y_LPARAM(lp) };
        ClientToScreen(h, &at);
        return ContextMenu(HitTest(mx, my), at);
    }
    // ---- the cursor, which Windows asks for by itself ---------------------------------------------
    //
    // **Asked again rather than only set.** `MoveTo` sets the cursor as the mouse moves; this is the
    // other half of it -- Windows putting one on the screen and asking first, which is what a press
    // does. Answered here because a window and a menu both pass through this one function, the
    // wheel's reason as well.
    //
    // Returning true is what makes it stick: `DefWindowProc`'s answer to HTCLIENT is the window
    // class's cursor, and a class cursor is set once for a whole window -- it cannot be the arrow for
    // the page and the I-beam for the field. A field's own answer therefore lasted exactly until
    // Windows asked again, so an I-beam lasted as long as the pointer was moving and the class's
    // arrow stood in for it the moment it was not.
    case WM_SETCURSOR: {
        // The caption, the frame, an edge: Windows' own answers, and it has more of them than this
        // does. The hit test code is what says which -- only the client area is the tree's. That code
        // is the *low* word and the mouse message number is the high one: **this message carries no
        // point**, unlike the wheel, so a coordinate read out of `lp` is the hit code written into
        // both halves and the hit test lands nowhere. The cursor's own position is where the point is.
        if (LOWORD(lp) != HTCLIENT) break;
        POINT pt = {};
        if (!GetCursorPos(&pt)) break;
        ScreenToClient(h, &pt);
        ApplyCursor(PointerOver(pt.x / s, pt.y / s));
        return true;
    }
    // ---- the wheel, which a window and a popup both arrive here for -------------------------------------
    case WM_MOUSEHWHEEL:
    case WM_MOUSEWHEEL: {
        // **The wheel, in the one place a window and a popup both pass through.** It used to live only in the
        // window's own handler -- and a menu is a `Popup`, whose window never goes through that one, so a wheel
        // over an open menu did nothing at all while the same wheel over the window behind it scrolled the menu
        // through `Menus`' own hook. Which is not what a hand hovering a menu is doing. Arrives in *screen*
        // pixels, unlike every other mouse message -- the scale is the one worked out above.
        POINT pt = { GET_X_LPARAM(lp), GET_Y_LPARAM(lp) };
        ScreenToClient(h, &pt);
        const float x = pt.x / s, y = pt.y / s;
        const float notches = (float)GET_WHEEL_DELTA_WPARAM(wp) / (float)WHEEL_DELTA;
        // The widget under the pointer first, and then each of the things it is inside of, in its own space: the
        // innermost thing that wants the notch takes it, and a control that has no use for one is not in the way
        // of the thing around it. See `Widget::OnWheel`.
        for (Widget *w = HitTest(x, y); w; w = w->parent) {
            const D2D1_POINT_2F at = LocalPoint(w, x, y);
            if (m == WM_MOUSEHWHEEL ? w->OnHorizontalWheel(at.x, at.y, notches)
                                    : w->OnWheel(at.x, at.y, notches)) {
                Invalidate();
                return true;
            }
        }
        // Then the layer on top, which is offered the notch whether or not the pointer was over it: a flyout that
        // is up is what a wheel over it is for, and the page under it is not the thing being turned.
        if (Layer *top = TopLayer()) {
            const D2D1_POINT_2F at = LocalPoint(top, x, y);
            if (m == WM_MOUSEHWHEEL ? top->OnHorizontalWheel(at.x, at.y, notches)
                                    : top->OnWheel(at.x, at.y, notches)) {
                Invalidate();
                return true;
            }
        }
        // **Nothing here took it, and this door has no page to offer it to.** A `Window`'s own handler has already
        // dealt with its own wheel by the time this runs -- it has a page, and hands it the notch in client pixels
        // -- so what arrives down here is a popup's, and a popup has nobody to pass it up to. Windows gets it back.
        return false;
    }
    // ---- a finger, and a pen ----------------------------------------------------------------------
    //
    // The coordinates are the pointer's own: screen pixels, physical, which is a different space from
    // the one the mouse messages arrive in -- converted here rather than trusted, because a touch
    // that landed a few pixels off would be a gesture that grabbed the wrong sub-region of a control.
    case WM_POINTERDOWN:
    case WM_POINTERUPDATE:
    case WM_POINTERUP: {
        const UINT32 id = GET_POINTERID_WPARAM(wp);
        POINTER_INFO info;
        if (!GetPointerInfo(id, &info)) return true;
        const bool touching = info.pointerType == PT_TOUCH;
        if (!touching && info.pointerType != PT_PEN) return true;
        POINT p = { info.ptPixelLocation.x, info.ptPixelLocation.y };
        ScreenToClient(h, &p);
        const float x = (float)p.x / s, y = (float)p.y / s;
        const bool contact = (info.pointerFlags & POINTER_FLAG_INCONTACT) != 0;
        const Hand hand = touching ? Hand::Finger : Hand::Pen;
        if (info.pointerFlags & POINTER_FLAG_CANCELED) {
            if (localDragPointer == id) CancelCapture();
            return true;
        }
        if (m == WM_POINTERDOWN) {
            GestureBegin(id, info);
            if (!touching) {
                PressAt(x, y, hand);
            } else if (finger == 0) {
                finger = id;
                PressAt(x, y, hand);
            } else if (localDrag) {
                CancelCapture();
            } else if (capture) {
                // **A second finger takes the first one's click away**, and leaves the gesture: what
                // one finger would have been a click on is not what the hand is doing any more, but
                // the page is still being held by it.
                capture->pressed = false;
            }
            if (localDrag && capturing == hand && !localDragPointer) localDragPointer = id;
        } else if (m == WM_POINTERUPDATE) {
            GestureFeed(info);
            if (!touching || finger == id) MoveTo(x, y, hand, contact);
        } else if (!touching) {
            if (localDragPointer == id) { pointerX = x; pointerY = y; }
            GestureFeed(info);
            ReleaseAt(hand);
        } else if (finger == id) {
            if (localDragPointer == id) { pointerX = x; pointerY = y; }
            GestureFeed(info);
            finger = 0;
            ReleaseAt(hand);
            // **The gesture outlives the hand here.** A fling's remaining frames come after this one,
            // and `Tick` is what keeps asking for them; `GestureFinish` is decided there, not here.
        }
        return true;
    }
    // The system can move pointer capture while setting a touch up. Only cancel an enrolled
    // drag when the pointer it owns loses capture to another window (or to no window).
    case WM_POINTERCAPTURECHANGED:
        if (localDrag && localDragPointer == GET_POINTERID_WPARAM(wp) &&
            reinterpret_cast<HWND>(lp) != h) CancelCapture();
        return true;
    // The capture went away without a button-up: alt-tab, a system modal, another
    // application taking the mouse. Windows revokes it and no WM_LBUTTONUP is ever
    // coming, so a gesture left running here is one that never ends. The button stays
    // dark under a window that is not even active any more -- and worse, `capture` still
    // points at the control, so the next time the pointer crosses this window the move
    // goes straight to OnDrag and the slider follows it with no button held.
    case WM_CAPTURECHANGED:
        CancelCapture();
        return true;
    case WM_CANCELMODE:
        // The same thing, announced before the capture is taken rather than after.
        // Released here so that the two handlers cannot disagree about who holds it.
        if (capture) ReleaseCapture();
        CancelCapture();
        return true;
    }
    return false;
}

// ---- the three things a pointer does, whichever hand it is -----------------------------------------
//
// The messages differ and the meaning does not: a mouse, a finger and a pen all say "down here",
// "moved to here" and "up", and a control that answers one of them should be answering all three. So
// the window's own part of that -- which widget is under the pointer, whether it takes the focus, what
// the widget's callbacks are, what a click means -- is written here once and reached from two message
// handlers, and the hand decides only what a hand really decides. See `Hand`, and the two handlers in
// `Proc`.
inline bool Surface::PressAt(float x, float y, Hand hand, MouseButton button) {
    if (capture || localDrag) return false;
    if (hand != Hand::Mouse) button = MouseButton::None;
    const bool alternate = button != MouseButton::None && button != MouseButton::Left;
    Widget *w = HitTest(x, y);
    if (alternate && (!w || !w->AcceptsMouseButton(button))) return false;
    // **A press is an operation on the caret**, whether or not it turns out to move it: it is where the
    // caret goes next, and Windows' own edit control puts the caret back on screen for it. See `WakeCaret`.
    WakeCaret();
    pressX = x;
    pressY = y;
    pointerX = x;
    pointerY = y;
    pointerHand = hand;    capturing = hand;
    captureButton = button;
    panning = nullptr;
    // Everything else puts away whatever it was showing. This is what closes an open
    // drop-down when the click lands somewhere else -- including on nothing, which is
    // the case the control itself can never see.
    DismissOthers(w, x, y);
    // Those dismissals can lay the page out again -- a pane that closes tells the page, and
    // a page that lays itself out is a different list of widgets. What the pointer was over
    // is then a control that has been retired, freed when this message returns, and a press
    // taken on it would leave the capture pointing at memory that is going: the mouse-up
    // after it is the crash. So the hit test is made again, on the page that is there now.
    w = HitTest(x, y);
    if (alternate && (!w || !w->AcceptsMouseButton(button))) return false;
    // Clicking anywhere takes the focus ring away again: it is a keyboard
    // affordance, and a mouse user who has just clicked a button does not want the
    // rectangle left behind on it.
    showFocusRing = false;
    if (w) {
        SetCapture(hwnd);
        capture = w;
        w->pressed = true;
        // **A click either lands the focus or puts it away.** A control that can be operated from
        // the keyboard takes it; anything else on the page -- the page itself, a card, a line of
        // text -- is the blank part of the page, and a field that kept the focus while somebody
        // clicked there would eat the next keystroke. This is what commits a field whose text was
        // edited and left. In the flat list the page was not a widget, so "not focusable" and
        // "nothing" were one answer and one line of code served both; every box on a page is a
        // widget now, and the hit test has something to say about all of them.
        //
        // **A layer is the exception**, and it is why this is not simply the `else` branch: it
        // covers the page, so a click inside one -- a question's dim, the row of a list a drop-down
        // opened -- belongs to the layer, and what is on a layer has its own focus. A click between
        // its rows must not take the ring off whatever the page put there. A form
        // layer may instead commit the edit that currently holds its focus.
        Layer *const top = TopLayer();
        if (w->Focusable()) SetFocusTo(w);
        else if (!top || !top->Holds(w) || (top->blurOnBlankPress && top->Holds(focused)))
            SetFocusTo(nullptr);
        // From the message rather than from GetCursorPos, and the difference is not
        // theoretical: the pointer can have moved between the click being queued and
        // this running, and a press position that disagrees with the hit test by a
        // pixel is a gesture that grabbed the wrong sub-region of its own control. In the
        // widget's own space, which is the space its `rect` is in.
        if (capture != w) return true;
        const D2D1_POINT_2F at = LocalPoint(w, x, y);
        w->OnPress(at.x, at.y, button);
    } else if (!LeavingLayer()) {
        // Nothing at all, and no layer on its way out to have swallowed the click -- and a layer
        // that is leaving *is* what swallows it: the hit test answers with nothing while one is
        // going, which is what stops the click that dismissed a flyout from also landing on the
        // page it was over. That click is the layer's; this one is the blank page's.
        lastClickWidget = nullptr;
        SetFocusTo(nullptr);
    }
    Invalidate();
    return true;
}

// What the pointer is over: the capture while one is held, and the hit test otherwise. The one
// question the cursor is answered from, asked by the pointer moving and by Windows asking.
inline Widget *Surface::PointerOver(float x, float y) {
    return capture ? capture : HitTest(x, y);
}

// The cursor for that widget, and the whole of what a control has to say about it. Three of them and
// no more: the I-beam of a text field, the hand of something that is a link, and the arrow everything
// else gets -- which is also what nothing under the pointer gets.
inline void Surface::ApplyCursor(Widget *over) {
    SetCursor(LoadCursorW(nullptr, !over             ? kCursorArrow
                                 : over->TextCursor() ? kCursorIBeam
                                 : over->HandCursor() ? kCursorHand
                                                      : kCursorArrow));
}

// Returns whether anything about what the pointer is over changed, which is the window's reason to
// draw a frame -- the same contract the two walks it drives already have.
inline bool Surface::MoveTo(float x, float y, Hand hand, bool contact) {
    // **A mouse is not where a finger is.** While one is down, the pointer a page can ask about is the
    // finger -- see `Widget::Cursor` -- so a mouse that happens to be somewhere else on the screen does
    // not move it. This is not a corner case: it is the usual one, and a control reading the last thing
    // that moved would be pointed at whatever the mouse was resting on.
    if (!(finger && hand == Hand::Mouse)) {
        pointerX = x;
        pointerY = y;
        pointerHand = hand;
    }
    if (localDrag && hand == capturing && contact && UpdateLocalDrag(x, y, true))
        return true;
    // **A finger has no hover.** Nothing is "over" a control that a hand is touching, and a control
    // that lit up as the hand went by would be lighting up for nothing, so a touch clears whatever was
    // hovering rather than putting something new there. A mouse always hovers and a pen hovers while it
    // is in the air, which is what `contact` is for.
    const bool hovering = hand != Hand::Finger;
    Widget *over = capture ? capture : HitTest(x, y);
    const bool changed = HoverTo(hovering ? HoverTarget(x, y) : nullptr);

    // Only the hand that made the press drives what it is doing. See `capturing`.
    if (capture && hand == capturing) {
        // In the capture's own space, so a control dragged while something above it is still
        // moving does not un-press itself -- and from the message, so the point that decides
        // whether it is still pressed is the point it is being dragged with.
        const D2D1_POINT_2F at = LocalPoint(capture, x, y);
        bool down = contact && Inside(capture->rect, at.x, at.y);
        if (gesture) {
            // The recognizer is the judge where there is one: a drag it has called takes the press
            // away, and how far a finger may wander before that happens is its business and not a
            // constant of ours.
            if (gestureDragging) down = false;
            capture->pressed = down;
            capture->OnDrag(at.x, at.y);
        } else {
            // **A finger that has wandered is not holding a click any more**, even while it is still over
            // the control: eight DIPs of travel is what separates a tap from a drag, and without this a
            // page scrolled with a finger would end as a click on the row it started on. The drag itself
            // goes on regardless -- a slider is dragged exactly this way, and it is the control's own
            // answer about tracking the pointer that says whether it wants to be.
            if (down && hand == Hand::Finger &&
                (std::fabs(x - pressX) > kTouchSlop || std::fabs(y - pressY) > kTouchSlop))
                down = false;
            // **And a drag that no control is using is the container's.** The control has just said it is
            // not a click, so the question is who the gesture belongs to. A container that pans takes it
            // itself; a control that is moving its own value keeps it, and one that only wants the pointer
            // so its own highlight can follow -- a list's rows -- does not, because a list's rows following
            // a finger and the list scrolling under it are the same gesture. Failing both, it is the first
            // thing above that scrolls, found once and kept for the rest of the gesture.
            if (hand == Hand::Finger && contact && !panning && !down &&
                !(localDrag && localDrag->source.touch == TouchDrag::Handle)) {
                if (capture->Pans()) panning = capture;
                else if (!capture->Dragging()) panning = PanTargetFor(capture);
                panLastX = x;
                panLastY = y;
                panLastT = MonotonicSeconds();
                panSpeedX = panSpeedY = 0.0f;
            }
            capture->pressed = down;
            if (panning) {
                const double now = MonotonicSeconds();
                const float dt = (float)(now - panLastT);
                panLastT = now;
                // Smoothed rather than taken whole: one jittery frame at the end of a fling would be the
                // whole of what the fling is worth.
                if (dt > 0.001f) {
                    panSpeedX = panSpeedX * 0.6f + ((x - panLastX) / dt) * 0.4f;
                    panSpeedY = panSpeedY * 0.6f + ((y - panLastY) / dt) * 0.4f;
                }
                panning->PanMove(x - panLastX, y - panLastY);
                panLastX = x;
                panLastY = y;
            } else {
                capture->OnDrag(at.x, at.y);
            }
        }
    }

    const bool tracks = content ? SendMove(content.get(), x, y, over) : false;
    // A cursor is a mouse's business: a finger has none, and one that appeared under a finger would
    // be a lie about where the pointer is.
    if (hand == Hand::Mouse) ApplyCursor(over);
    return changed || tracks;
}

inline void Surface::ReleaseAt(Hand hand, MouseButton button) {
    if (hand != capturing || (hand == Hand::Mouse && button != captureButton)) return;
    button = captureButton;
    // The hand is off: whatever the press and any drag did to the caret is finished with, and the caret
    // starts its period over, showing. See `WakeCaret`.
    WakeCaret();
    Widget *w = capture;
    Widget *pan = panning;
    const float speed = panSpeedY;
    const float speedX = MonotonicSeconds() - panLastT < 0.1 ? panSpeedX : 0.f;
    if (localDrag && localDrag->position.phase == DragPhase::Dragging) {
        if (localDrag->finishing) return;
        if (layoutDirty && hwnd) ArrangeTree();
        if (!localDrag) return;
        const auto session = localDrag;
        session->finishing = true;
        auto drop = session->ole ? std::optional<LocalDrop>{} : ResolveLocalDrop(pointerX, pointerY);
        if (localDrag != session) return;
        const bool commit = drop && drop->commit;
        EndLocalDrag();
        capture = nullptr;
        panning = nullptr;
        if (GetCapture() == hwnd && hwnd) ReleaseCapture();
        if (commit) drop->commit(session->source, session->position);
        else if (!drop && !session->ole && session->source.onUnhandledDrop)
            session->source.onUnhandledDrop(session->position);
        return;
    }
    EndLocalDrag();
    capture = nullptr;
    panning = nullptr;
    ReleaseCapture();
    // A gesture that scrolled a page was over the moment it stopped being a tap: whatever it started on
    // gets its own state put back, and the container is told how fast the hand was going, which is what
    // the fling is made of. Nothing here is a click.
    if (pan) {
        if (w) w->pressed = false;
        pan->PanRelease(speedX, speed);
        Invalidate();
        return;
    }
    if (w) {
        // A release that is a click: the pointer is still on the control, and the
        // control was not being dragged. `pressed` alone used to say both, and stops
        // saying the second the moment a widget keeps it through a drag that has left
        // its rectangle -- a slider let go three rows away is not a click on whatever
        // it was let go over.
        const bool click = gesture ? gestureTap : w->pressed;
        w->pressed = false;
        Invalidate();
        const auto uid = w->uid;
        const bool primaryClick = click && button == MouseButton::Left;
        const bool doubleClick = primaryClick && lastClickWidget == w &&
            lastClickUid == uid && (MonotonicSeconds() - lastClickTime) * 1000 <= GetDoubleClickTime() &&
            std::fabs(pointerX - lastClickPoint.x) * scale() <= GetSystemMetrics(SM_CXDOUBLECLK) * 0.5f &&
            std::fabs(pointerY - lastClickPoint.y) * scale() <= GetSystemMetrics(SM_CYDOUBLECLK) * 0.5f;
        lastClickWidget = primaryClick && !doubleClick ? w : nullptr;
        lastClickUid = uid;
        lastClickTime = MonotonicSeconds();
        lastClickPoint = {pointerX, pointerY};
        if (w->enabled) w->OnRelease(button);
        // OnClick last, and after the state is already tidy: a click can replace
        // the entire widget list (that is what "next page" is), and touching `w`
        // after that is a use-after-free. OnRelease goes before it for the same
        // reason -- by the time OnClick has returned, `w` may not exist.
        if (click && DragWidgetAttached(w) && w->uid == uid) {
            if (doubleClick) w->OnDoubleClick();
            else w->OnClick(button);
        }
    }
}

// The first thing above `w` that scrolls, or null. `w` itself is not asked: a press that landed on it
// has just said, by not tracking the pointer, that it does not want the drag.
inline Widget *Surface::PanTargetFor(Widget *w) {
    for (Widget *up = w->parent; up; up = up->parent)
        if (up->Pans()) return up;
    return nullptr;
}

// ---- the gesture the system is asked to recognise ---------------------------------------------------
//
// Three interactions and no more: a tap, a drag, and a manipulation whose translation is what we scroll
// by. Nothing here decides anything -- the answers are recorded by the callback, which runs inside
// `Process` where the tree is not to be touched, and acted on by the frame that carried them.
inline void WINAPI Surface::Output(void *clientData, const icapi::Output *out) {
    static_cast<Surface *>(clientData)->GestureSay(out);
}

inline void Surface::GestureSay(const icapi::Output *out) {
    if (out->interactionId == icapi::kManipulation) {
        // Screen pixels in, client DIPs out: the frames this was fed were the pointer's own, and the
        // page is measured in the space every other point handed to a control is in.
        const float s = scale();
        gestureDx += out->arguments.manipulation.delta.translationX / s;
        gestureDy += out->arguments.manipulation.delta.translationY / s;
    } else if (out->interactionId == icapi::kTap) {
        gestureTap = true;
    } else if (out->interactionId == icapi::kDrag) {
        gestureDragging = true;
    }
    if (out->interactionFlags & icapi::kCancel) gestureDone = true;
}

// What the answers amount to. Called right after a frame goes in, and again on every frame of a fling.
// Says whether anything came back at all -- a recognizer that answers nothing is one that is finished.
inline bool Surface::GestureApply() {
    bool moved = false;
    // **The first movement is what makes it a drag**, and that is the whole of what is needed: whether
    // the hand meant a click is not decided here at all -- `gestureTap` is the recognizer's answer at
    // the end of the gesture, and everything that moved was not it. So this only has to stop the press
    // looking pressed and find out who the movement belongs to. A control dragging its own value keeps
    // it -- a slider -- and anything else offers it to a container above it, once.
    const bool traveling = gestureDx != 0.0f || gestureDy != 0.0f;
    const bool ownsDrag = localDrag && (capturing != Hand::Finger ||
        localDrag->position.phase == DragPhase::Dragging || localDrag->source.touch == TouchDrag::Handle);
    if (!ownsDrag && !gestureLooked && capture && (gestureDragging || traveling)) {
        gestureLooked = true;
        // **The control is asked first, and that is not the same as asking its parent.** The press
        // landed on it, so a control that pans is the one the drag belongs to -- a pane that draws its
        // own rows is exactly this case, and looking only above it left that pane impossible to drag
        // while its own bar and its arrows still worked. A control that is dragging its own value has
        // already been ruled out by `Dragging`, which is what separates the two questions.
        if (!capture->Dragging()) panning = capture->Pans() ? capture : PanTargetFor(capture);
        if (panning) {
            capture->pressed = false;
            // A new gesture starts from nothing: the speed the last one ended with is not this hand's.
            panLastT = MonotonicSeconds();
            panSpeedX = panSpeedY = 0.0f;
            Invalidate();
            moved = true;
        }
    }
    if (traveling) {
        if (panning) {
            // **What the hand was worth, frame by frame, and the only place it can be read.** The
            // recognizer answers with a distance and not a speed, and it stops answering the moment the
            // hand is gone -- so what is left here when the hand lifts is all a fling is thrown with.
            // Smoothed for the same reason the mouse path smooths it: a single jittery frame at the end
            // would otherwise be the whole of it.
            const double now = MonotonicSeconds();
            const float dt = (float)(now - panLastT);
            panLastT = now;
            if (dt > 0.001f) {
                panSpeedX = panSpeedX * 0.6f + (gestureDx / dt) * 0.4f;
                panSpeedY = panSpeedY * 0.6f + (gestureDy / dt) * 0.4f;
            }
            panning->PanMove(gestureDx, gestureDy);
        }
        gestureDx = gestureDy = 0.0f;
        moved = true;
    }
    return moved;
}

inline void Surface::GestureBegin(UINT32 pointerId, const POINTER_INFO &info) {
    const icapi::Api &ic = icapi::Get();
    if (!ic.Ready() || gesture) return;
    if (FAILED(ic.Create(&gesture)) || !gesture) { gesture = nullptr; return; }
    const icapi::Config config[3] = {
        { icapi::kManipulation, icapi::kEnable | icapi::kManipTranslationX |
                                icapi::kManipTranslationY | icapi::kManipTranslationInertia },
        { icapi::kTap, icapi::kEnable },
        { icapi::kDrag, icapi::kEnable },
    };
    ic.Configure(gesture, 3, config);
    ic.Callback(gesture, &Surface::Output, this);
    ic.AddPointer(gesture, pointerId);
    gestureId = pointerId;
    gestureLooked = false;
    gestureIdle = 0;
    GestureFeed(info);
}

inline bool Surface::GestureFeed(const POINTER_INFO &info) {
    if (!gesture) return false;
    gestureFrame = info;
    // **A frame is not a moment, and a speed cannot be read off one point.** What decides whether a
    // hand threw the page is how fast it was going when it let go, and the system keeps the samples
    // that led up to the newest one: `GetPointerInfo` answers with the last of them and says how many
    // are behind it, in order. Feeding the newest alone is feeding it no speed at all, and a fling is
    // exactly what never happens -- which is invisible while the hand is down, because the movement is
    // still arriving frame by frame.
    POINTER_INFO frames[16] = {};
    frames[0] = info;
    UINT32 count = 1;
    UINT32 have = 0;
    if (GetPointerInfoHistory(info.pointerId, &have, nullptr) && have > 1) {
        if (have > 16) have = 16;
        if (GetPointerInfoHistory(info.pointerId, &have, frames)) count = have;
    }
    icapi::Get().Process(gesture, count, 1, frames);
    return GestureApply();
}

// **What ends a gesture.** Not the hand leaving -- that is `END`, and a fling's frames all come after
// it, which is the whole point of one. Not the recognizer answering, either: it answers the same
// frame the same way for as long as it is feeding an inertia, and answers nothing once it has stopped.
// So a gesture ends when the system says `CANCEL`, or when feeding it has stopped producing anything.
// Destroying the context at the release would throw the fling away with the finger.
inline void Surface::GestureFinish() {
    if (!gesture) return;
    if (panning) panning->PanRelease(0.0f, 0.0f);
    panning = nullptr;
    icapi::Get().Destroy(gesture);
    gesture = nullptr;
    gestureDx = gestureDy = 0.0f;
    gestureTap = gestureDragging = gestureDone = gestureLooked = false;
    gestureIdle = 0;
}

// ---- the three calls that belong to the window, which is what widget.h has only declared --------
//
// A node knows how to ask for things and the window knows what to do about them: an arrangement is
// one walk of the whole tree, and there is no per-widget dirty flag to keep honest.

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
            w->DragRemoving(child);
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

inline D2D1_POINT_2F Widget::Cursor() const {
    Surface *w = surface();
    if (!w) return D2D1::Point2F(0.0f, 0.0f);
    // The surface's own memory of the pointer rather than the cursor's position: see `Surface::pointerX`.
    return w->LocalPoint(this, w->pointerX, w->pointerY);
}

inline D2D1_RECT_F Widget::VisibleArea(bool includeOwnClip) const {
    Surface *w = surface();
    if (!w || !w->content) return D2D1_RECT_F{ 0, 0, 0, 0 };
    // **Every container above it that is a window onto its children, intersected**, with the page's own
    // box as the one it starts from. The nearest of them alone is a box that something above it may
    // already have cut: a control inside a list inside a panel being uncovered is inside all three, and
    // the room it really has is the smallest of them. A control in a scrolling container that asked the
    // page instead would be told it has room it does not have.
    //
    // In this widget's own space, which is the space its `rect` is written in: `OriginOf` is where a
    // widget's rectangle is measured *from* in the client, so the difference between the two origins is
    // what carries one space's rectangle into another.
    const D2D1_POINT_2F mine = w->OriginOf(this);
    const Widget *root = w->content.get();
    const D2D1_POINT_2F at = w->OriginOf(root);
    D2D1_RECT_F out = { root->rect.left + at.x - mine.x, root->rect.top + at.y - mine.y,
                        root->rect.right + at.x - mine.x, root->rect.bottom + at.y - mine.y };
    for (const Widget *box = includeOwnClip ? this : parent; box; box = box->parent) {
        if (!box->Clips()) continue;
        // The box is the one the window *shows*, which for a container that is showing only a part of
        // itself is that part -- a control in a panel that is still arriving is told the room it can be
        // reached in. See Widget::ClipBox.
        const D2D1_POINT_2F there = w->OriginOf(box);
        const D2D1_RECT_F r = box->ClipBox();
        // ClipBox is in arranged space; PaintTree applies the widget's own glide translation too.
        const auto shown = box->VisualBounds();
        const float dx = there.x - mine.x + shown.left - box->rect.left;
        const float dy = there.y - mine.y + shown.top - box->rect.top;
        const D2D1_RECT_F in = { r.left + dx, r.top + dy, r.right + dx, r.bottom + dy };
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
    const D2D1_RECT_F seen = VisibleArea(includeOwnClip);
    const D2D1_RECT_F box = VisualBounds();
    return (std::max)(box.left, seen.left) < (std::min)(box.right, seen.right) &&
           (std::max)(box.top, seen.top) < (std::min)(box.bottom, seen.bottom);
}

inline bool Widget::ShowFocusRing() const {
    Surface *w = surface();
    return focus && w && w->showFocusRing;
}

inline RectF Widget::FocusRingBox(const RectF &bounds, float outsetX, float outsetY) const {
    const RectF outer = { bounds.left - outsetX, bounds.top - outsetY,
                          bounds.right + outsetX, bounds.bottom + outsetY };
    if (!surface()) return outer;
    const RectF clip = VisibleArea(false);
    const RectF shown = VisualBounds();
    const float dx = shown.left - rect.left;
    const float dy = shown.top - rect.top;
    return outer.left + dx >= clip.left && outer.top + dy >= clip.top &&
           outer.right + dx <= clip.right && outer.bottom + dy <= clip.bottom
        ? outer : bounds;
}

inline void Surface::SetFocusTo(Widget *w) {
    if (focused == w) return;
    if (focused) { focused->focus = false; focused->OnBlur(); }
    focused = w;
    if (focused) { focused->focus = true; focused->OnFocus(); }
    // **The IME follows the focus, and a control that cannot be typed into does not get it.** Windows
    // starts a composition from the keys the *window* receives, whatever the control under the caret
    // thinks, so a read-only field would still open an IME over itself and a PageUp would be taken by a
    // composition instead of by the control. Taking the input context away for as long as such a control
    // has the focus is what stops it; it is handed straight back when one that takes text gets the focus.
    // See `ParkIme`.
    ParkIme(!focused || !focused->AccessibleWritable());
    WakeCaret();
    FocusMoved();
}

// **The IME's context for this window, put aside while nobody can type into it.** `ImmAssociateContext`
// hands back what was there, which is what is kept here until a control that takes text wants it again
// -- and it takes any composition in progress with it, which is the other half of what this is for: a
// field that goes read-only under somebody's hands should not go on composing.
inline void Surface::ParkIme(bool park) {
    if (!hwnd) return;
    if (park) {
        if (!imeParked) imeParked = ImmAssociateContext(hwnd, nullptr);
        return;
    }
    if (imeParked) {
        ImmAssociateContext(hwnd, imeParked);
        imeParked = nullptr;
    }
}

inline void Window::MoveFocus(int delta) {
    std::vector<Widget *> tab;
    // A layer that names a ring takes the whole of Tab. It is what makes a modal dialog modal to
    // the keyboard as well as to the pointer, and it is how a flyout keeps the focus inside
    // itself. An empty ring leaves the page's own order alone. A layer on its way out names nothing:
    // its ring is on its way to being gone, and Tab in the middle of a dismissal belongs to the page
    // that is about to be the only thing there.
    if (Layer *top = TopLayer()) {
        if (!top->Leaving()) tab = top->FocusRing();
    }
    if (tab.empty() && content) CollectTab(content.get(), tab);
    if (tab.empty()) return;
    int at = -1;
    for (size_t i = 0; i < tab.size(); i++) if (tab[i] == focused) at = (int)i;
    at = (at < 0) ? (delta > 0 ? 0 : (int)tab.size() - 1)
                  : (int)(((size_t)at + tab.size() + delta) % tab.size());
    showFocusRing = true;
    SetFocusTo(tab[at]);
}

// Tab order is document order, which is the order a screen reader reads and the order the controls
// were added -- a page no longer has to keep anything in step. A layer that is on its way out is not
// in it: its ring is on its way to being gone, and Tab in the middle of a dismissal belongs to the
// page that is about to be the only thing there.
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

// A composition string out of the context, as the wide characters it is made of. Both of the strings an
// input method hands over are read this way, and neither can be read anywhere but here: the context belongs
// to this window, this process and this thread.
inline std::wstring ImeString(HIMC imc, DWORD which) {
    const LONG bytes = ImmGetCompositionStringW(imc, which, nullptr, 0);
    if (bytes <= 0) return std::wstring();
    std::wstring text((size_t)bytes / sizeof(wchar_t), L'\0');
    ImmGetCompositionStringW(imc, which, &text[0], bytes);
    return text;
}

// **What GDI says about the font an input method is told about.** The composition is drawn by this library
// now, so nothing of ours depends on it -- but an input method that is not TSF still draws windows of its
// own with GDI, from the font it was given, and the ascent of that font is what turns a baseline back into
// the top of a line: the same `LOGFONT` that produces a sensible glyph size produces GDI's own ascent, and
// that number is not DirectWrite's. Its own memory DC, so that asking costs nothing and belongs to nobody.
inline bool ImeFontMetrics(const LOGFONTW &lf, TEXTMETRICW *out) {
    if (!out) return false;
    HFONT font = CreateFontIndirectW(&lf);
    if (!font) return false;
    HDC dc = CreateCompatibleDC(nullptr);
    HGDIOBJ was = dc ? SelectObject(dc, font) : nullptr;
    const BOOL ok = dc ? GetTextMetricsW(dc, out) : FALSE;
    if (dc) {
        SelectObject(dc, was);
        DeleteDC(dc);
    }
    DeleteObject(font);
    return ok != FALSE;
}

// **A `LOGFONT` for a text format.** An input method's own drawing is GDI's, and whatever it draws for
// itself it takes the face and the size from the input context -- which nothing had ever set, so a window
// of its own came out in the stock face at the stock size while the field it belonged to was 14 DIP Segoe
// UI Variable. This library draws the composition now, so the only reader left is an input method that is
// not TSF: Microsoft Pinyin never was one, a TSF input method taking its font from the text service.
// Everything here is DIPs, so the surface, which is what knows the scale, is the one that builds this.
//
// `lfHeight` is negative, which is how GDI is told a *character* height rather than a cell height, and
// the weight needs no translation: `DWRITE_FONT_WEIGHT` and `LOGFONT::lfWeight` are the same numbers.
inline bool ImeLogFont(IDWriteTextFormat *format, float scale, LOGFONTW *out) {
    if (!out || !format || scale <= 0.0f) return false;
    const UINT32 room = format->GetFontFamilyNameLength();
    if (room == 0 || room >= LF_FACESIZE) return false;
    if (FAILED(format->GetFontFamilyName(out->lfFaceName, LF_FACESIZE))) return false;
    const float em = format->GetFontSize();
    if (em <= 0.0f) return false;
    out->lfHeight = -(LONG)(em * scale + 0.5f);
    out->lfWeight = (LONG)format->GetFontWeight();
    out->lfItalic = format->GetFontStyle() == DWRITE_FONT_STYLE_ITALIC ? TRUE : FALSE;
    out->lfCharSet = DEFAULT_CHARSET;
    out->lfQuality = CLEARTYPE_QUALITY;
    return true;
}

// **Where a widget's own coordinates start, in the window's.** A widget places itself in its parent's
// space -- `rect` is the parent's coordinates -- so every point a widget answers about, its caret
// included, is in that space, and the window is where that space ends. Walking up is what the library
// does wherever else it needs the same answer, and it reaches the window's own `RootBox` on the way: the
// tree's root is what a window places under its caption, so the caption is in this sum already and must
// not be added again by the caller. (It was, for one measurement: everything the IME was told sat one
// caption -- 32 DIP -- below where it belonged, which is why the composition looked like a box attached
// to the top of the field rather than to its text.)
inline D2D1_POINT_2F ParentOrigin(const Widget *w) {
    D2D1_POINT_2F at = {};
    for (const Widget *up = w ? w->parent : nullptr; up; up = up->parent) {
        at.x += up->rect.left;
        at.y += up->rect.top;
    }
    return at;
}

// **The line the caret is on, in client pixels.** Every question an input method asks about position is
// answered from here -- the windows it puts up itself and `IMR_QUERYCHARPOSITION` both -- so that the two
// cannot drift apart, and in pixels because GDI's numbers already are.
//
// **The top is worked back from the baseline, which is the one number both paths agree on.** A box is what
// an input method wants -- the top edge of a line and its height -- and the baseline is what the widget
// states: where the text sits on the line, the same for every line of a field whose spacing is uniform.
// The ascent that turns it back into a top is GDI's, because an input method's own drawing is GDI's.
// Measured off the screen with a 22 DIP Cascadia Mono, the two rendering paths did not agree about it: the
// composition sat five pixels below the text at a point where both line heights matched to a tenth of a
// pixel. Measured again in a four-line field, the two tops are within one pixel of each other: a line that
// begins at 283 px goes out as 282.
inline bool Window::ImeLineRect(LONG *x, LONG *top, LONG *height) {
    D2D1_POINT_2F pt = {};
    if (!focused || !focused->CaretPoint(&pt)) return false;
    const float scale = this->scale();
    const D2D1_POINT_2F from = ParentOrigin(focused);
    Widget::CaretLine line;
    const bool styled = focused->CaretStyle(&line);
    LOGFONTW lf = {};
    const bool haveFont = styled && ImeLogFont(line.format, scale, &lf);
    TEXTMETRICW tm = {};
    const bool haveMetrics = haveFont && ImeFontMetrics(lf, &tm);
    if (x) *x = (LONG)((pt.x + from.x) * scale);
    if (top)
        *top = styled ? ((LONG)((line.baseline + from.y) * scale) - (haveMetrics ? tm.tmAscent : 0))
                      : (LONG)((pt.y + from.y) * scale);
    if (height) *height = haveMetrics ? tm.tmHeight : (styled ? (LONG)(line.height * scale) : 0);
    return true;
}

// Put the IME's candidate and composition windows at the caret rather than at the
// top-left corner of the window, which is where they land by default. On a machine
// with a Chinese IME that default is the difference between a usable field and one
// that types into a box floating over the title bar.
//
// **Two mechanisms, because there are two kinds of input method.** The `ImmSetCompositionWindow` below
// is IMM32's and the older IMEs use it; a TSF one -- Microsoft Pinyin -- ignores it and asks for the
// caret through `IMR_QUERYCHARPOSITION` instead. Both are kept: they cost a line each, and which one is
// installed is the machine's business rather than this library's. See `ImeCharPosition`.
inline void Window::PlaceImeAtCaret() {
    D2D1_POINT_2F pt;
    if (!focused || !focused->CaretPoint(&pt)) return;
    const float scale = this->scale();
    // **The caret arrives in the widget's own space and the IME wants the window's.** Without this the
    // whole tree is one caption higher than its coordinates suggest -- the tree starts under the caption
    // the window draws for itself -- and every candidate and composition window opened 32 DIP above the
    // field it belonged to, which is what "it is drawn up at the top" was. See `ParentOrigin`.
    const D2D1_POINT_2F from = ParentOrigin(focused);
    // **The bottom of the caret's cell, which is where both of these windows belong.** A candidate window
    // opens under the line and an IMM32 composition window is drawn downwards from its point, so the two
    // want the same end of the same cell. `CaretPoint` already answers with the bottom for the fields it
    // knows; one that can name its line answers from that instead. See `Widget::CaretStyle`.
    Widget::CaretLine line;
    const bool styled = focused->CaretStyle(&line);
    const float top = styled ? line.top : pt.y;
    const float bottom = styled ? (line.top + line.height) : pt.y;
    HIMC imc = ImmGetContext(hwnd);
    if (!imc) return;
    const POINT at = { (LONG)((pt.x + from.x) * scale), (LONG)((bottom + from.y) * scale) };
    // **The composition window goes at the top of the line, and the IME is left to adjust it.**
    // `CFS_POINT` is documented as "subject to adjustment by the IME" and `CFS_FORCE_POSITION` as not,
    // and the adjustment is not a nicety: forced, the IME puts its own text half a line below the point
    // (measured -- 20 px at a 22 DIP font, against a line of 28 DIP), and allowed to adjust, the same
    // point lands the composition on the line. It is the flag that decides, not the value: two builds
    // with different values and the same flag were out by the same half line. The candidate list is a
    // different answer: it opens under the line, so it takes the bottom of the cell, which is what `at`
    // is, and `CFS_CANDIDATEPOS` is the flag that says so.
    const POINT topLeft = { at.x, (LONG)((top + from.y) * scale) };
    COMPOSITIONFORM cf = {};
    cf.dwStyle = CFS_POINT;
    cf.ptCurrentPos = topLeft;
    ImmSetCompositionWindow(imc, &cf);
    CANDIDATEFORM caf = {};
    caf.dwStyle = CFS_CANDIDATEPOS;
    caf.ptCurrentPos = at;
    ImmSetCandidateWindow(imc, &caf);
    // **And the face it is told about**, which is what an input method that draws for itself has to go on:
    // left unset it uses the stock face at the stock size. This library draws the composition, so nothing
    // here depends on it; an IMM32 input method's own windows still do, and Microsoft Pinyin never did.
    // See `ImeLogFont`.
    if (styled) {
        LOGFONTW lf = {};
        if (ImeLogFont(line.format, scale, &lf)) ImmSetCompositionFontW(imc, &lf);
    }
    ImmReleaseContext(hwnd, imc);
}

// **Where the caret is, in the form a TSF input method asks for it.** `IMR_QUERYCHARPOSITION` is a
// request rather than a notification: the IME hands over an `IMECHARPOSITION` and the application fills
// it in -- screen pixels, the height of the line, and the document's rectangle -- and answers TRUE. It
// asks about the line the caret is on, not about the pre-edit: the composition is drawn by this library
// (see `TextBox::OnComposition`), and what is placed from this answer is the input method's own candidate
// list, one line-height below the top of this line. Left unanswered, Pinyin has nothing to go on and puts
// its list in the corner of the screen.
//
// `dwCharPos` is left as it arrived: every character the field can be asked about is on the line the
// caret is on, and that line is the one answer this has.
inline bool Window::ImeCharPosition(IMECHARPOSITION *at) {
    if (!at || at->dwSize < sizeof(IMECHARPOSITION)) return false;
    LONG x = 0, top = 0, height = 0;
    if (!ImeLineRect(&x, &top, &height)) return false;
    POINT screen = { x, top };
    if (!ClientToScreen(hwnd, &screen)) return false;
    at->pt = screen;
    if (height > 0) at->cLineHeight = (UINT)height;
    // **The field is the document, and this rectangle is what an input method keeps its own windows
    // inside.** Given the window's client rectangle instead, a long composition was wrapped at the edge of
    // the window and carried onto a second line, in a field that has one. An edit control reports its own
    // box here for the same reason: what outgrows its field then stays inside the field.
    const float scale = this->scale();
    const D2D1_POINT_2F from = ParentOrigin(focused);
    const auto box = focused->rect;
    POINT corners[2] = {
        { (LONG)((box.left + from.x) * scale), (LONG)((box.top + from.y) * scale) },
        { (LONG)((box.right + from.x) * scale), (LONG)((box.bottom + from.y) * scale) },
    };
    if (ClientToScreen(hwnd, &corners[0]) && ClientToScreen(hwnd, &corners[1])) {
        at->rcDocument.left = corners[0].x;
        at->rcDocument.top = corners[0].y;
        at->rcDocument.right = corners[1].x;
        at->rcDocument.bottom = corners[1].y;
    }
    return true;
}

inline void Window::Close() {
    if (hwnd) PostMessageW(hwnd, WM_CLOSE, 0, 0);
}

inline bool Window::Create(int dipW, int dipH, bool canResize, HICON icon) {
    // COM, and per-monitor v2 if nobody has said otherwise, before anything below needs either:
    // WIC and UI Automation are COM and the caption icon goes through WIC, and this window is about
    // to be sized in the DPI of the monitor it lands on. See detail::ComApartment for why this is
    // here rather than in App, and dpiapi::AwarenessSettled for what "if nobody has said otherwise"
    // means: a program with its own manifest keeps what its manifest says.
    detail::EnsureCom();
    if (!dpiapi::AwarenessSettled()) dpiapi::EnablePerMonitorV2();
    // The palette and the fonts are the process's and are made on first use; this only makes sure they
    // exist before the first frame, since `pal` and `fonts` are references into them. The program's own
    // answer about the theme if it has one, and the machine's otherwise -- see ThemeMode.
    CurrentFonts();
    RefreshPalette();

    WNDCLASSEXW wc = { sizeof(wc) };
    wc.lpfnWndProc   = Proc;
    wc.hInstance     = GetModuleHandleW(nullptr);
    wc.lpszClassName = ClassName();
    wc.hCursor       = LoadCursorW(nullptr, kCursorArrow);
    wc.hIcon         = icon;
    wc.hIconSm       = icon;
    // No background brush. Every pixel comes from the composition surface, and letting
    // USER32 erase first is a flash of grey on every resize.
    wc.hbrBackground = nullptr;
    RegisterClassExW(&wc);

    // The window is created at the DPI of the monitor it lands on, which is not known
    // until it exists. So: create it small, ask what DPI it got, then size it.
    // Creating it at 96-DPI pixels and letting WM_DPICHANGED fix it up produces a
    // visible resize on every high-DPI machine, which is most of them.
    // The style bits stay exactly as they were, caption included. They are what DWM
    // reads to decide that this is an ordinary top-level window -- shadow, rounded
    // corners, snap, Alt+Tab. What changes is only where the client area starts, and
    // that is WM_NCCALCSIZE's business, not the style's.
    resizable = canResize;
    appIcon = icon;
    DWORD style = WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX;
    if (resizable) style |= WS_THICKFRAME | WS_MAXIMIZEBOX;
    hwnd = CreateWindowExW(WS_EX_NOREDIRECTIONBITMAP, ClassName(), Title(), style,
                           CW_USEDEFAULT, CW_USEDEFAULT, 100, 100,
                           nullptr, nullptr, wc.hInstance, this);
    if (!hwnd) return false;

    // dipW x dipH is the client area. The frame around it is not the one
    // AdjustWindowRectEx computes for this style -- WM_NCCALCSIZE hands the caption and
    // the top border to the client -- so it is measured from the window instead: size it
    // once, read how much of it is not client, and size it again.
    dpi = dpiapi::ForWindow(hwnd);
    const int cw = MulDiv(dipW, dpi, 96), ch = MulDiv(dipH, dpi, 96);
    SetWindowPos(hwnd, nullptr, 0, 0, cw, ch, SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
    MeasureFrame();
    const int w = cw + frameExtra.cx, h = ch + frameExtra.cy;
    // Centred on the monitor the window landed on, not on the primary. On a laptop
    // docked to a second screen those are different, and a window that opens on the
    // screen the pointer is not on is a small daily annoyance this can avoid.
    MONITORINFO mi = { sizeof(mi) };
    GetMonitorInfoW(MonitorFromWindow(hwnd, MONITOR_DEFAULTTONEAREST), &mi);
    const int x = mi.rcWork.left + (mi.rcWork.right - mi.rcWork.left - w) / 2;
    const int y = mi.rcWork.top + (mi.rcWork.bottom - mi.rcWork.top - h) / 2;
    SetWindowPos(hwnd, nullptr, x, y, w, h, SWP_NOZORDER);

    ApplyThemeToFrame();
    // A page has already built its tree by the time it gets here -- Add forwards to the root widget
    // -- so there is nothing to lay out yet: the first arrangement happens on the way to the first
    // paint.
    EnsureContent();
    layoutDirty = true;
    if (showCommand != SW_HIDE) {
        ShowWindow(hwnd, showCommand);
        UpdateWindow(hwnd);
    }
    return true;
}

// Two loops in one, and which of them is running is the whole of this window's
// relationship with the clock.
//
// **Idle**: block in GetMessage, exactly as before. A settings window with nothing
// moving costs nothing, which is the state it is in for all but a few seconds of its
// life.
//
// **Animating**: drain the queue, draw one frame, and wait for the compositor's own
// clock. `DCompositionWaitForCompositorClock` returns when DWM is about to compose the
// next frame -- it is the same clock the window's visual is being composed against, so
// frames land one refresh apart by construction.
//
// What this replaces is a 16 ms WM_TIMER, and the replacement is not a preference.
// WM_TIMER is generated only when the queue is empty, is quantised to the system tick,
// and competes with the WM_PAINT it posts; measured over a page change and a scroll it
// produced gaps of 2 to 35 ms with a median of 24, which reads as stutter. Present()
// does not pace anything here either -- it was measured at 0.1 ms, because a flip-model
// composition swap chain with two buffers queues the frame and returns.
//
// The timeout is a backstop, not a cadence: if DWM ever stops ticking -- which it does
// not, here or on any machine this has been measured on -- the loop keeps turning slowly
// rather than hanging with an animation half-finished.
//
// **Windows 10 has no compositor clock.** The function is build 22000 and later, and a
// static call binds it by ordinal (#1104) through the SDK's dcomp.lib; Windows 10's
// dcomp.dll has nothing in that slot, so the loader stops the process with
// STATUS_ORDINAL_NOT_FOUND (0xC0000138) before wWinMain -- no window, no message, not
// even the program's own "this needs Windows 11" if it has one. So it is resolved at
// run time. Without it the loop waits out the rest of one display refresh on a
// high-resolution waitable timer. Not Sleep(1): Present() returns in 0.1 ms here, so a
// 1 ms yield paces nothing and the window draws as fast as the GPU will queue frames.
namespace frameclock {
using Fn = DWORD(WINAPI *)(UINT, const HANDLE *, DWORD);
inline Fn Resolve() {
    static const Fn fn = [] {
        HMODULE m = GetModuleHandleW(L"dcomp.dll");
        if (!m) m = LoadLibraryW(L"dcomp.dll");
        return m ? (Fn)GetProcAddress(m, "DCompositionWaitForCompositorClock") : nullptr;
    }();
    return fn;
}
// One refresh of the monitor the window is on, in 100 ns; 60 Hz when the display
// reports 0 or 1, which both mean "the hardware default".
inline LONGLONG RefreshPeriod(HWND hwnd) {
    MONITORINFOEXW mi = {};
    mi.cbSize = sizeof(mi);
    DEVMODEW dm = {};
    dm.dmSize = sizeof(dm);
    if (GetMonitorInfoW(MonitorFromWindow(hwnd, MONITOR_DEFAULTTONEAREST), &mi) &&
        EnumDisplaySettingsW(mi.szDevice, ENUM_CURRENT_SETTINGS, &dm) &&
        dm.dmDisplayFrequency > 1)
        return 10000000LL / dm.dmDisplayFrequency;
    return 10000000LL / 60;
}
}  // namespace frameclock

// Seconds since the process started, monotonic, off the same performance counter the frame
// loop times its frames with. QPC's frequency is fixed for the life of the process, so it
// is read once.
//
// For a control whose animation is periodic and holds nothing else. Asking the clock where
// in its cycle *now* is gives the same answer to a control that has just been built as to
// the one it replaced, and a control is rebuilt for all sorts of reasons -- a resize, a save
// that changes the shape of the page, a page that lays itself out in response to a scroll.
// A phase counted per frame starts over from the beginning every time. See ProgressBar.
inline double MonotonicSeconds() {
    static const LARGE_INTEGER freq = [] {
        LARGE_INTEGER f = {};
        QueryPerformanceFrequency(&f);
        return f;
    }();
    LARGE_INTEGER now = {};
    QueryPerformanceCounter(&now);
    return freq.QuadPart ? (double)now.QuadPart / (double)freq.QuadPart : 0.0;
}

// ---------------------------------------------------------------- App

// The application: a message loop, and the surfaces it pumps.
//
// An ordinary object, local to wWinMain, rather than the singleton a framework usually has -- and
// the reason is not tidiness. `inline` functions with a `static` in them are one per *module*, so a
// header-only library whose program is split across DLLs would have one "the application" for each
// of them and no way to say which. A local object has one per thread that wants one, which is what
// Qt's event loop is too: the loop belongs to the thread, and a thread pumps its own windows.
//
// ```cpp
// int WINAPI wWinMain(HINSTANCE, HINSTANCE, wchar_t *, int) {
//     App app;
//     MainWindow main;
//     if (!main.Create(1040, 700, true, nullptr)) return 1;
//     app.Add(main);
//     return app.Run();
// }
// ```
//
// A window has to have been created on this thread. It does *not* have to outlive the App -- a
// window that dies takes itself out of the list, and the App's destructor clears the back-pointer of
// anything still in it -- and it does not have to be added before the loop starts, which is what a
// windowed popup will want.
//
// **What it pumps is a `Surface`**, so a menu or a tip is pumped the same way a window is: that is
// the whole reason the two share a base class. A menu opening over a window therefore does not stop
// it -- the loop turns frames for both, and the window's animations go on running underneath.
//
// `Run` returns when the last window in the list is gone, or when something posts WM_QUIT.
struct App {
    App() = default;
    App(const App &) = delete;
    App &operator=(const App &) = delete;
    ~App();

    // The surfaces this loop pumps, in the order they were added.
    std::vector<Surface *> surfaces;

    // Add a surface. It joins the loop at the next message that is asked for.
    void Add(Surface &w);
    // Take one out. The loop stops when the last one goes, which is what closing the last window of
    // an application looks like from here.
    void Remove(Surface &w);
    // Run until there is nothing left to run.
    int  Run();
    // End the loop where it stands, with that exit code, whatever is still open.
    void Quit(int code = 0);
    bool Running() const { return running; }

    // ---- turning the loop from somewhere else ----------------------------------------------------
    //
    // `Run` is these in a loop. A program whose loop belongs to something else -- an event subsystem
    // with handles of its own to wait on, which is what SCL2EventSubsystem is -- turns them itself:
    //
    //     bool drew = false;
    //     while (app.Step(false, &drew)) {          // never waits
    //         if (drew) {
    //             app.WaitFrame();                  // paced: one refresh after the frame
    //         } else {
    //             // Idle. A loop with handles of its own folds them into this one wait, and takes
    //             // the compositor clock into it as well when a frame is due (see WaitFrame).
    //             MsgWaitForMultipleObjectsEx(0, nullptr, app.WantsFrame() ? 16 : INFINITE,
    //                                         QS_ALLINPUT, MWMO_INPUTAVAILABLE);
    //         }
    //     }
    //     app.Finish();
    //     return app.ExitCode();
    //
    // **`Step(false)` does not wait**, which is the whole reason the loop is split: a turn that
    // blocked in `GetMessage` here would never let the caller wait on anything else. `Step(true)` is
    // what `Run` asks for, and it waits there while nothing wants a frame -- the state a settings
    // window is in for all but a few seconds of its life.
    //
    // `drew` reports whether the turn painted, and that is the only thing that says the next wait of
    // your own has to end one display refresh later. Passing null is fine.
    bool Step(bool wait, bool *drew = nullptr);
    // Whether a frame is due: asked before deciding how long a wait of your own may be.
    bool WantsFrame() const;
    // Waits out the rest of one display refresh, paced from the compositor's clock where there is
    // one. `Step` starts that clock and does not wait on it; a caller that already waits on handles
    // should fold `DCompositionWaitForCompositorClock` into that wait instead of calling this.
    void WaitFrame();
    // Every surface's pump ends and the loop's own resources go. `Run` does this on the way out; a
    // caller that turns `Step` does it when it stops, before the surfaces go.
    void Finish();
    // What `Run` would return: the code the `WM_QUIT` carried.
    int ExitCode() const { return exitCode; }

private:
    // Surface is the other half of this: the loop is written in terms of what a surface knows about
    // itself -- the clocks, the `animOn` flag, the dispatch guard -- and none of that is worth a
    // public API.
    friend struct Surface;

    bool running = false;
    // Whether the surfaces have been brought up to the loop -- clocks, caret timers, IME put aside.
    // Kept apart from `running`, which `Quit` clears at once: a quit that is still queued must not
    // make the next turn start the pumps over.
    bool prepared = false;
    int  exitCode = 0;

    // The pacing state, which used to be locals of `Run`. See `Step` and `WaitFrame`.
    HANDLE pace = nullptr;
    LARGE_INTEGER paceMark = {};
    LONGLONG period = 0;
    bool paced = false;

    // Any surface that wants frames, with each one's own `animOn` kept in step: it is what
    // Invalidate() asks before deciding whether to set an update region. See Surface::Invalidate.
    bool Moving();
    // Every message that is queued, each in the guard of the surface it is for. False when a WM_QUIT
    // was among them, which is how a loop ends.
    bool Drain();
    // One message, inside the guard of the window it is for -- found from this list rather than from
    // the window's user data, which is not this library's to read: see the note on the definition.
    void PumpMessage(MSG *msg);
};

inline App::~App() {
    // The App is usually a local in wWinMain and the windows are usually locals after it, so it is
    // the App that goes first. Nothing else would notice that a pointer it kept had died.
    for (Surface *w : surfaces) w->app = nullptr;
    // A driver that stopped without `Finish` still gets the waitable timer back.
    if (pace) CloseHandle(pace);
}

inline void App::Add(Surface &w) {
    if (w.app == this) return;
    w.app = this;
    // **The first window to join is the program's main one**, and every window after it is a window beside it:
    // closing one of those does not end the program, which is what a page with a log window or a picker open beside
    // its main window wants. A `Popup` is never the main window, so a menu that happened to be opened first does
    // not become one. See `Surface::main_window`.
    bool anyMain = false;
    for (const Surface *s : surfaces) anyMain = anyMain || s->main_window;
    if (!anyMain && !w.popup_surface && !w.main_set) w.main_window = true;
    surfaces.push_back(&w);
    // A surface that joins a loop that is already running needs everything App::Run sets up for the
    // ones that were there when it started, and it is not the clock that is the subtle half: the
    // frequency is asked for there and nowhere else, so a surface added later divides every frame by
    // zero -- an infinite dt that the clamp turns into a tenth of a second, on *every* frame, which
    // is most of an 83 ms transition gone before the first repaint. The caret's timer is the other
    // half, and it is the one that would have been noticed eventually.
    if (running) w.BeginPump();
}

inline void App::Remove(Surface &w) {
    for (size_t i = 0; i < surfaces.size(); i++) {
        if (surfaces[i] != &w) continue;
        surfaces.erase(surfaces.begin() + i);
        break;
    }
    w.app = nullptr;
    // **An app ends when the program's own window goes** -- or, if it never had one, when the last surface that is
    // not a popup goes. Not when the list is empty: a menu and a tip are `Popup`s, and one that has ever been shown
    // stays in this loop for as long as the page does, so an app that waited for an empty list waited forever after
    // the first menu anybody opened -- the window closes, the screen is empty, and the process runs on with nothing
    // to do. See `Surface::main_window`.
    const bool wasMain = w.main_window;
    bool anyMain = false, anyWindow = false;
    for (const Surface *s : surfaces) {
        anyMain = anyMain || s->main_window;
        anyWindow = anyWindow || !s->popup_surface;
    }
    if (running && (wasMain || (!anyMain && !anyWindow))) PostQuitMessage(0);
}

inline void App::Quit(int code) {
    running = false;
    PostQuitMessage(code);
}

inline bool App::Moving() {
    bool any = false;
    for (Surface *w : surfaces) {
        // **A tree that owes an arrangement is a surface with a frame to run.** The frame is where a
        // change made by the message just handled becomes geometry and then paint -- "a child added, a
        // layout replaced and a widget hidden all set the one flag, and it is cleared here", as
        // `Surface::Frame` puts it -- so a surface that owes one and is not animating has to be one
        // the loop turns for, or the change waits for whatever else happens to paint. Which can be two
        // seconds: a dragged scroll bar leaves the view where it was, because a bar that is already out
        // is not animating, and the scroll is applied when the bar's auto-hide timer next comes up.
        //
        // The question itself lives on the surface (see `Surface::WantsFrame`), because a loop that is
        // not this one asks it too -- `App::WantsFrame` is the same answer without the side effects
        // below.
        const bool on = w->WantsFrame();
        // A surface that is *starting* to move picks its clock up here, which is where the one-window
        // loop did it for its window and only its window. Without it, that surface's first frame
        // carries however long it spent sitting still while another one kept the loop awake -- and
        // Frame() clamps that to a tenth of a second, which is most of an animation: the pane the
        // person just opened is nearly there before the second frame. The re-base in Run covers the
        // first animation of the whole loop, which is exactly why every one after it was wrong.
        if (on && !w->animOn) QueryPerformanceCounter(&w->qpcLast);
        // A surface that is not moving still has to keep its own flag honest: false means its
        // Invalidate() sets an update region and its WM_PAINT does the drawing, which is how a
        // surface that is not animating is meant to be repainted.
        w->animOn = on;
        if (on) any = true;
    }
    return any;
}

// The same question without the side effects: `Moving` also keeps every surface's `animOn` in step,
// which is what `Invalidate` reads, and a loop that only wants to know how long it may wait must not
// change that.
inline bool App::WantsFrame() const {
    for (const Surface *w : surfaces)
        if (w->WantsFrame()) return true;
    return false;
}

// One message, inside the guard of the window it is for.
//
// **The handle is looked up in this app's own list, because `GWLP_USERDATA` cannot answer it.** That slot
// says nothing about who wrote it. The IME's own windows -- its composition window, its candidate list,
// the `Default IME` window -- are created in *this* process and on this thread, so their messages come out
// of this same queue, and the value in that slot is the IME's business. Read as a `Surface *` it is a wild
// one, and the guard then does `--target->dispatchDepth` on whatever it points at and clears a `retired`
// vector that was never there: a Pinyin composition started in the caret demo faulted in `~Dispatch` with
// `retired.size()` of 18446744073171763200 and a widget at 0x100700000.
//
// The list answers the case the handle was chosen for just as well: a message for a window that is in no
// app -- which is every one of the IME's -- is dispatched and otherwise left alone. The scan costs a few
// pointer compares against the handful of windows a loop has.
inline void App::PumpMessage(MSG *msg) {
    Surface *target = nullptr;
    for (Surface *s : surfaces) {
        if (s->hwnd == msg->hwnd) {
            target = s;
            break;
        }
    }
    if (!target) { DispatchMessageW(msg); return; }
    // The guard is the *target's*, and that is the whole point of looking it up: a page on the
    // second surface that lays itself out in a callback would otherwise free the widgets its own
    // callback is standing on, which is the crash Surface::retired exists to prevent.
    Surface::Dispatch frame(target);
    DispatchMessageW(msg);
}

// Every message that is queued, each in its own surface's guard. False when a WM_QUIT was among
// them -- the code it carries is the program's, and that is how a loop ends.
inline bool App::Drain() {
    MSG msg = {};
    while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) {
        if (msg.message == WM_QUIT) {
            exitCode = (int)msg.wParam;
            running = false;
            return false;
        }
        TranslateMessage(&msg);
        PumpMessage(&msg);
    }
    return true;
}

namespace detail {

class WindowDropTarget final : public DragComObject<IDropTarget> {
public:
    explicit WindowDropTarget(Window &window) : window_(&window) {}

    void Detach(bool notify = true) {
        if (notify) DetachData();
        window_ = nullptr;
        data_.Reset();
    }

    HRESULT STDMETHODCALLTYPE DragEnter(IDataObject *object, DWORD keys, POINTL point,
                                         DWORD *effect) override {
        if (!effect) return E_POINTER;
        return Dispatch(effect, [&] {
            Leave();
            data_ = object;
            preferred_ = DropDataView(object).PreferredAction();
            Route(keys, point, *effect, false);
        });
    }
    HRESULT STDMETHODCALLTYPE DragOver(DWORD keys, POINTL point, DWORD *effect) override {
        if (!effect) return E_POINTER;
        return Dispatch(effect, [&] { Route(keys, point, *effect, false); });
    }
    HRESULT STDMETHODCALLTYPE DragLeave() override {
        return Dispatch(nullptr, [&] { DetachData(); });
    }
    HRESULT STDMETHODCALLTYPE Drop(IDataObject *object, DWORD keys, POINTL point,
                                    DWORD *effect) override {
        if (!effect) return E_POINTER;
        return Dispatch(effect, [&] {
            data_ = object;
            Route(keys, point, *effect, true);
            DetachData();
        });
    }

private:
    Window *window_;
    Microsoft::WRL::ComPtr<IDataObject> data_;
    DropAction preferred_ = DropAction::None;
    std::optional<int> hovered_;

    template<class Callback>
    HRESULT Dispatch(DWORD *effect, Callback callback) {
        Microsoft::WRL::ComPtr<IDropTarget> keepAlive(this);
        if (!window_) {
            if (effect) *effect = DROPEFFECT_NONE;
            return S_OK;
        }
        Surface::Dispatch frame(window_);
        try {
            callback();
            return S_OK;
        } catch (...) {
            if (effect) *effect = DROPEFFECT_NONE;
            DetachData();
            return E_FAIL;
        }
    }

    void Leave() noexcept {
        if (!window_) return;
        auto uid = std::exchange(hovered_, std::nullopt);
        if (!uid) return;
        if (auto *widget = window_->FindUid(window_->content.get(), *uid)) {
            try { widget->OnDropHoverChanged(false); }
            catch (...) {} // Cleanup also runs on the COM error and window destruction paths.
        }
    }

    void DetachData() {
        Leave();
        if (window_) {
            window_->oleDragOver = false;
            if (window_->hwnd) InvalidateRect(window_->hwnd, nullptr, FALSE);
        }
        data_.Reset();
        preferred_ = DropAction::None;
    }

    void Route(DWORD keys, POINTL screen, DWORD &effect, bool dropping) {
        const auto allowed = static_cast<DropAction>(std::exchange(effect, DROPEFFECT_NONE));
        Window *window = window_;
        Microsoft::WRL::ComPtr<IDataObject> object = data_;
        if (!window || !object) return;
        POINT point{screen.x, screen.y};
        if (!ScreenToClient(window->hwnd, &point)) return;
        RECT client{};
        if (!GetClientRect(window->hwnd, &client) || !PtInRect(&client, point)) {
            Leave();
            if (window_ == window) Repaint();
            return;
        }
        const float x = static_cast<float>(point.x) / window->scale();
        const float y = static_cast<float>(point.y) / window->scale();
        const bool insideContent = window->content && Inside(window->DrawnBox(window->content.get()), x, y);
        Widget *widget = insideContent ? window->HitTest(x, y) : nullptr;
        Layer *modal = window->TopLayer();
        if (!widget && insideContent && !modal && !window->LeavingLayer())
            widget = window->content.get();
        const DropDataView data(object.Get());
        const auto proposed = ProposedDrop(allowed, preferred_, keys);
        for (; widget && (!modal || modal->Holds(widget)); widget = widget->parent) {
            if (!window->DragWidgetAttached(widget) || !widget->AcceptsDrops()) continue;
            const int uid = widget->uid;
            auto event = DropEvent{data, window->LocalPoint(widget, x, y), allowed, proposed, keys};
            const auto action = widget->OnDropOver(event);
            if (window_ != window) return;
            if (window->FindUid(window->content.get(), uid) != widget) break;
            if (!AllowsDrop(allowed, action)) continue;
            if (hovered_ != uid) {
                Leave();
                if (window_ != window || window->FindUid(window->content.get(), uid) != widget)
                    return;
                if (!dropping) {
                    hovered_ = uid;
                    widget->OnDropHoverChanged(true);
                }
            }
            if (window_ != window) return;
            if (dropping) {
                Leave();
                if (window_ != window || window->FindUid(window->content.get(), uid) != widget)
                    return;
                if (widget->OnDrop(event, action)) effect = static_cast<DWORD>(action);
            } else if (window->FindUid(window->content.get(), uid) == widget) {
                effect = static_cast<DWORD>(action);
            }
            if (window_ == window) Repaint();
            return;
        }
        Leave();
        if (window_ == window) Repaint();
    }

    void Repaint() {
        window_->oleDragOver = true;
        if (window_->hwnd) InvalidateRect(window_->hwnd, nullptr, FALSE);
    }
};

}  // namespace detail

inline HRESULT Window::EnableDropTarget(bool enable) {
    if (enable) {
        if (dropTarget) return S_FALSE;
        if (!alive || !hwnd || !IsWindow(hwnd)) return DRAGDROP_E_INVALIDHWND;
        if (!OnUiThread()) return RPC_E_WRONG_THREAD;
        const HRESULT ole = detail::EnsureOleForDrag();
        if (FAILED(ole)) return ole;
        auto *receiver = new (std::nothrow) detail::WindowDropTarget(*this);
        if (!receiver) return E_OUTOFMEMORY;
        Microsoft::WRL::ComPtr<IDropTarget> owner;
        owner.Attach(receiver);
        const HRESULT status = RegisterDragDrop(hwnd, receiver);
        if (SUCCEEDED(status)) dropTarget = std::move(owner);
        return status;
    }
    if (!dropTarget) return S_FALSE;
    if (!OnUiThread()) return RPC_E_WRONG_THREAD;
    Surface::Dispatch frame(this);
    auto receiver = std::move(dropTarget);
    const HRESULT status = RevokeDragDrop(hwnd);
    static_cast<detail::WindowDropTarget *>(receiver.Get())->Detach();
    return status;
}

inline Window::~Window() {
    if (dropTarget) {
        static_cast<detail::WindowDropTarget *>(dropTarget.Get())->Detach(false);
        RevokeDragDrop(hwnd);
        dropTarget.Reset();
    }
    // A window that dies while it is still in an app takes itself out of it: the app holds bare
    // pointers, and this may be the last thing that happens to either of them.
    if (app) app->Remove(*this);
    // **The tree comes down now, and it has to be allowed to.** A control may own a layer that is not
    // in its own subtree -- a drop-down's list is added where it covers the page -- and unlinking that
    // from its parent's vector of children while that vector is being destroyed is not a removal, it
    // is a write into memory the vector no longer owns. Everything under `content` dies either way, so
    // the removal is dropped rather than performed. See Widget::Remove.
    tearingDown = true;
}

// What used to be the first and the last thing the one window's loop did, now per window because
// there can be more than one.
inline void Surface::BeginPump() {
    // The frequency is the process's and is asked for once per surface, which costs a call and keeps
    // this readable: every frame divides by it.
    QueryPerformanceFrequency(&qpcFreq);
    QueryPerformanceCounter(&qpcLast);
    // The caret's timer, at the system's own blink period: see `StartCaretBlink`. The surface owns this
    // timer the way a control owns its own; see Timer, and see `WakeCaret` for the other half of it.
    StartCaretBlink();
    // **An input method is for a control that takes text.** A surface that starts with the focus on nothing
    // -- which is every window until a page or a person puts it somewhere -- has nothing to type into, and
    // an input method left associated with it still starts a composition from a key the *window* received,
    // in a window where no field can draw it: the pre-edit appears in its own little window at the corner
    // of the screen. Parking it here is the other half of what `SetFocusTo` does on every change of focus.
    // See `ParkIme`.
    ParkIme(!focused || !focused->AccessibleWritable());
}

// **One period of the caret's blink**, and nothing at all when there is no caret to blink: a surface that
// invalidates twice a second forever is a surface that keeps a laptop's GPU awake.
inline void Surface::BlinkCaret() {
    if (!Active() || !focused || !focused->CaretPoint(nullptr)) return;
    caretOn = !caretOn;
    Invalidate();
}

inline bool Surface::CaretMoved(const D2D1_POINT_2F &before) const {
    D2D1_POINT_2F after = {};
    if (!focused || !focused->CaretPoint(&after)) return false;
    return after.x != before.x || after.y != before.y;
}

inline void Surface::StartCaretBlink() {
    // **The period is the system's, asked for every operation rather than remembered.** It is what somebody
    // changes in Settings -- including to "no blinking at all", which this answers as `INFINITE` and which
    // means the caret simply stays showing -- so asking here means a change lands on the next keystroke
    // instead of on the next launch. It was a hardcoded 530, which is the default this machine answers
    // anyway, so nothing about the blinking ever looked wrong: it was the setting that was ignored. A call
    // that fails answers zero, and 530 is the documented default it would have answered.
    //
    // **The timer is moved, not replaced.** `Timer::Start` is documented as starting a timer *or moving
    // one*, so restarting the period needs no `Stop` in front of it -- and one fewer `KillTimer`/`SetTimer`
    // pair per operation is one fewer thing happening between a message and the IME's own processing of it.
    const UINT ms = GetCaretBlinkTime();
    if (ms == 0xFFFFFFFFu) {
        if (caretTimer.Running()) caretTimer.Stop();   // "no blinking": nothing to move, so end it
        return;
    }
    caretTimer.Start(this, ms ? ms : 530u, [this] { BlinkCaret(); });
}

// **The caret starts over, showing, whenever somebody does something to it.** Windows' own edit control
// does this: every keystroke, every click that moves the caret and every composition puts the caret back on
// screen and starts its two periods from the beginning. micula turned the caret on and left the timer where
// it was, so an operation landing late in a period showed the caret for the few milliseconds left of it --
// measured, a keystroke 422 ms into the off half showed it for 109 ms, against the 531 the period is.
// `caretOn` on its own is the half that does not work; moving the timer is the rest.
inline void Surface::WakeCaret() {
    caretOn = true;
    StartCaretBlink();
    Invalidate();
}

// Nothing is left to fire at, and the surface is about to go back to whoever showed it: the caret's
// and the frame loop's timers are stopped here rather than in their destructors, which run with no
// hwnd left. The *device* goes with them, so that something that comes back through Run() builds its
// surface again rather than keeping a swap chain nobody can see.
//
// **The palette and the fonts do not.** They are the process's rather than this surface's, and are the
// one thing here that survives -- a window closing is not a reason to take the theme away from the
// menu that is still open, or from the window that is still running.
inline void Surface::EndPump() {
    EndLocalDrag();
    caretTimer.Stop();
    ReleaseDevice();
}

inline void Window::EndPump() {
    frameTimer.Stop();
    Surface::EndPump();
}

inline int Surface::Run() {
    // The one-surface application this shorthand is: see App for the rest. `solo` rather than `app`
    // because the surface has a member of that name, which is where it goes when this returns.
    App solo;
    solo.Add(*this);
    return solo.Run();
}

// **One turn of the loop**, which is the loop it always was with three things changed: the frame
// decision is made for every surface rather than for one, so a surface that did not start the loop
// animates anyway; a message is dispatched inside *its own* surface's guard; and the loop ends when
// the last surface in the list is gone rather than when WM_DESTROY arrives from any of them.
//
// What a caller can own is taken out of it: the loop's own setup on the first turn, and the wait for
// the next refresh (`WaitFrame`). What is left here is one turn -- drain, arrange, paint -- which is
// the same turn whether `Run` is turning it or somebody else's loop is. See the note on `Step`.
inline bool App::Step(bool wait, bool *drew) {
    if (drew) *drew = false;
    // A loop whose last surface went is over, even if nobody posted WM_QUIT for it.
    if (surfaces.empty()) {
        running = false;
        return false;
    }
    // **The first turn is where `Run` used to set the loop up.** Every surface that was here before
    // the loop started needs its clocks, its caret timer and its IME put aside; one that joins later
    // gets the same from `Add`, which keys off `running`.
    if (!prepared) {
        prepared = true;
        running = true;
        for (Surface *w : surfaces) w->BeginPump();
    }
    // A surface nobody can see runs no frames. Something animating in it -- an indeterminate
    // progress bar is the one that never stops -- would otherwise paint the whole frame at the
    // display's rate into a surface nobody is looking at, and a minimised window is where that is
    // pure waste: there is not even a "later" for it, the frames are simply thrown away.
    //
    // Nothing is lost when it does run again: animOn is cleared here and the clock is picked up when
    // it comes back on, so an animation resumes where it was rather than jumping forward by however
    // long the surface spent out of sight. See Visible.
    const bool moving = Moving();
    if (!moving) {
        if (wait) {
            // One message, and it does not matter which: a repaint of a surface that is not
            // animating, a timer coming due, a keystroke. This is where an idle window blocks.
            MSG msg = {};
            if (GetMessageW(&msg, nullptr, 0, 0) <= 0) {
                exitCode = (int)msg.wParam;
                running = false;
                return false;
            }
            TranslateMessage(&msg);
            PumpMessage(&msg);
        } else if (!Drain()) {
            // A quit was among what was queued: the loop is over here, and the caller can stop.
            return false;
        }
        // **The clocks are picked up again here and nowhere else**: a surface that sat idle for a
        // minute must not hand the first frame a minute's worth of dt. Every one of them, because any
        // can be the next to start moving -- and the stretch of animation the pacing belonged to is
        // over, so the next one asks the monitor for its rate again.
        for (Surface *w : surfaces) QueryPerformanceCounter(&w->qpcLast);
        paced = false;
        return true;
    }
    // Moving: take everything that is queued before drawing, because a frame is about to be drawn
    // either way and a message that arrives during it belongs to the next turn.
    if (!Drain()) return false;
    // A stretch of animation begins here, and its pace is set from where it begins rather than from
    // where the first frame ends: the frame's own time is part of the refresh it is drawn in.
    if (!paced) {
        paced = true;
        QueryPerformanceCounter(&paceMark);
        // Asked once per stretch of animation rather than per frame: a surface dragged to a monitor
        // with a different rate mid-animation is paced at the old rate for the rest of a transition
        // that lasts a fraction of a second. The slowest rate of the surfaces that are moving is the
        // one taken, because the wait below is one wait for all of them -- one on a faster display
        // simply gets a couple of frames it did not need.
        if (!frameclock::Resolve()) {
            period = 0;
            for (Surface *w : surfaces) {
                if (!w->animOn) continue;
                const LONGLONG rate = frameclock::RefreshPeriod(w->hwnd);
                period = period == 0 ? rate : (std::min)(period, rate);
            }
        }
    }
    // **A frame for each surface, one after another**, each painted outside WM_PAINT -- so the
    // update region has to be cleared by hand or the next PeekMessage hands back a WM_PAINT for a
    // surface that was just drawn. By index rather than by iterator: a frame runs the page's own
    // `OnTick`, and a page is allowed to add a window from one.
    bool painted = false;
    for (size_t i = 0; i < surfaces.size(); i++) {
        Surface *w = surfaces[i];
        if (!w->animOn) continue;
        { Surface::Dispatch frame(w); w->Frame(); }
        w->Paint();
        ValidateRect(w->hwnd, nullptr);
        painted = true;
    }
    if (drew) *drew = painted;
    return true;
}

// The rest of one display refresh, which is what makes frames land one refresh apart.
//
// `DCompositionWaitForCompositorClock` is the same clock the window's visual is being composed
// against. Windows 10 has no such function -- see `frameclock` -- so there the remainder is waited
// out on a high-resolution waitable timer. Not Sleep(1): Present() returns in 0.1 ms, so a 1 ms
// yield paces nothing and the window draws as fast as the GPU will queue frames.
inline void App::WaitFrame() {
    // Called without a turn that drew: nothing is being paced, and waiting here would be a sleep in
    // the middle of somebody else's loop.
    if (!paced) return;
    if (const frameclock::Fn clock = frameclock::Resolve()) {
        clock(0, nullptr, 32);   // the timeout is a backstop, not a cadence
        return;
    }
    if (!pace) {
        // Null on a pre-1803 build, where the wait falls back to Sleep for the same remainder.
        pace = CreateWaitableTimerExW(nullptr, nullptr, CREATE_WAITABLE_TIMER_HIGH_RESOLUTION,
                                      TIMER_ALL_ACCESS);
    }
    LARGE_INTEGER freq = {};
    LARGE_INTEGER now = {};
    QueryPerformanceFrequency(&freq);
    QueryPerformanceCounter(&now);
    const LONGLONG spent = (now.QuadPart - paceMark.QuadPart) * 10000000LL / freq.QuadPart;
    const LONGLONG left = period - spent;
    if (left > 0) {
        LARGE_INTEGER due;
        due.QuadPart = -left;                 // relative, 100 ns
        if (pace && SetWaitableTimer(pace, &due, 0, nullptr, nullptr, FALSE))
            WaitForSingleObject(pace, 32);    // the same backstop as the clock's
        else
            Sleep((DWORD)((left + 9999) / 10000));
    }
    QueryPerformanceCounter(&paceMark);
}

// The tail of the loop. Called by `Run`; a caller that turns `Step` calls it when it stops, while the
// surfaces are still there.
inline void App::Finish() {
    // Usually the loop ends because the last window went, before the WM_QUIT that was posted for it
    // has been read -- and then the message being dispatched was whatever was last, an Alt+F4
    // keystroke for one. The exit code is the quit message's, so take it from the queue.
    MSG quit = {};
    if (PeekMessageW(&quit, nullptr, WM_QUIT, WM_QUIT, PM_REMOVE)) exitCode = (int)quit.wParam;
    // Whatever is left is going back to a page that is about to be its owner again, so it tidies up
    // after itself -- see EndPump. The waitable timer is the loop's own and goes here.
    for (Surface *w : surfaces) w->EndPump();
    if (pace) {
        CloseHandle(pace);
        pace = nullptr;
    }
    paceMark = {};
    period = 0;
    paced = false;
    prepared = false;
    running = false;
}

// `Run` is one turn, the wait for the refresh it drew, and the tidy-up -- which is all it ever was,
// now in pieces a loop that is not this one can call in the same order. See `Step`.
inline int App::Run() {
    if (surfaces.empty()) return 0;
    for (;;) {
        bool drew = false;
        if (!Step(true, &drew)) break;
        if (drew) WaitFrame();
    }
    Finish();
    return exitCode;
}

// ============================================================================================
// UI Automation
//
// Windows' accessibility API, and the reason a hand-drawn control is not automatically an
// invisible one. Nothing here runs for a program whose user is not running a screen reader: the
// window answers WM_GETOBJECT with a provider only while UiaClientsAreListening() says somebody
// is, and every call after that is a call that was asked for.
//
// **One element, whatever it is an element for.** `UiaElement` implements the fragment interfaces
// and the patterns a control can answer, and dispatches all of them to the `Widget` -- or to the
// `Window`, when the element is the root. There is no class per control, and that is not a
// shortcut: what a control *is* comes from six questions (`AccessibleName`, `AccessibleType`,
// `AccessibleToggle`, `AccessibleValue`, `AccessibleRange`, `AccessibleExpanded`) and what it
// *does* comes from `OnActivate`, which is Space. A control wired up for the keyboard is wired up
// for a screen reader by the same code.
//
// **A widget pointer is not an element.** Layout() rebuilds the page for all sorts of reasons, so
// by the time a client asks its next question the widget an element was made for is usually gone.
// An element therefore holds the window, a `uid` -- the number Window::Add gave that widget -- and
// which of that widget's items it is, and resolves them on every call. A widget that has been
// thrown away answers "no such widget", which is the truth, where a stale pointer would answer
// with whatever the page built in its place, which is a lie and a crash waiting to be one.
//
// **A thing a widget draws is not a widget, and is still a child.** The rows of a list, the cells
// of a segmented control and the items of a pane are drawn by one widget each -- forty options are
// not forty widgets, which is the whole reason a list is one control with its own layout -- and a
// client has to be able to read them one at a time: what a row says, which one is chosen, where it
// is. So a widget answers `AccessibleItems` and what one of them is, and the children of its
// element are those items rather than its child widgets. That is what WinUI's own list reports --
// one element per `ListViewItem` -- without the widgets under it.
//
// **Reading and writing, and the writing goes the way the page does.** A client can read what every
// control says, where everything is, and what is chosen -- and can change the ones that say they can
// be changed: a slider's value, a field's text, the choice in a list or a pane, whether a drop-down is
// open, where a page is scrolled to. Every write lands on the control's own path (`onChange`,
// `onSelect`, `Select`, `SetOpen`), so a page cannot tell a screen reader from a hand -- which is the
// whole of what makes it safe to have. What a control cannot do, it refuses: `IsReadOnly` answers for
// the control rather than for the pattern, and a write that was never going to be taken is answered
// rather than dropped.
//
// **A change is a comparison, not a notification.** Nothing in a widget knows it changed: a page
// changes a control through the control's own path or by writing a field, and the window finds out by
// looking once per frame it draws. The events a screen reader needs are raised out of that bookkeeping
// -- see `Window::UiaAnnounce` -- rather than out of anything a widget has to remember to call, which
// is the same reason the reading half asks the control instead of being pushed at.
// ============================================================================================

// The functions this needs out of UIAutomationCore.dll, looked up rather than linked -- and
// here that is not only a matter of taste, which is why it is done rather than argued about:
// MinGW-w64 ships no import library for UIAutomationCore at all, so a static call does not link
// on that toolchain, and the SDK's own library binds these by ordinal in an import table, which is
// a load-time promise about the exports of the DLL on the machine that runs the program. A
// library that can stop a process before wWinMain over an API it uses to describe itself to a
// screen reader has the wrong priorities -- the same reasoning as frameclock::Resolve, and here
// the cost of being wrong is that the window has no UIA at all and answers WM_GETOBJECT the way
// DefWindowProc would.
//
// By name first and by ordinal second. The DLL has both (62/80/94/95/102 as this was written), and
// the names are what the documentation is written in; the ordinal is there because an import
// library that went by ordinal rather than by name is exactly how this was first noticed.
namespace uiaapi {
inline FARPROC Lookup(const char *name, WORD ordinal) {
    static HMODULE module = LoadLibraryW(L"UIAutomationCore.dll");
    if (!module) return nullptr;
    FARPROC fn = GetProcAddress(module, name);
    return fn ? fn : GetProcAddress(module, (LPCSTR)(ULONG_PTR)ordinal);
}

struct Api {
    HRESULT(WINAPI *ReturnRawElementProvider)(HWND, WPARAM, LPARAM, IRawElementProviderSimple *);
    HRESULT(WINAPI *HostProviderFromHwnd)(HWND, IRawElementProviderSimple **);
    HRESULT(WINAPI *RaiseAutomationEvent)(IRawElementProviderSimple *, EVENTID);
    HRESULT(WINAPI *ClientsAreListening)();
    // A change, said rather than drawn, and a fifth function rather than part of `Ready()`: a machine
    // whose UIA can build this tree and hand it over can be read, which is worth having even if
    // nothing arrives when what was read changes. Every use of this one checks it first.
    HRESULT(WINAPI *RaisePropertyChanged)(IRawElementProviderSimple *, PROPERTYID, VARIANT, VARIANT);
    // **And the sixth, which is not a property of anything.** A client does not hold values, it holds
    // *elements* -- and a page that swapped its contents, a list whose options were replaced and a
    // control added to a card all leave it holding ones that no longer mean what they did. None of
    // them is a value that changed, so nothing above this can carry them. Not part of `Ready()` either,
    // for the same reason as the fifth: a tree that can be handed over can be read.
    HRESULT(WINAPI *RaiseStructureChanged)(IRawElementProviderSimple *, StructureChangeType, int *, int);

    Api()
        : ReturnRawElementProvider((decltype(ReturnRawElementProvider))
              Lookup("UiaReturnRawElementProvider", 0x66)),
          HostProviderFromHwnd((decltype(HostProviderFromHwnd))
              Lookup("UiaHostProviderFromHwnd", 0x50)),
          RaiseAutomationEvent((decltype(RaiseAutomationEvent))
              Lookup("UiaRaiseAutomationEvent", 0x5E)),
          ClientsAreListening((decltype(ClientsAreListening))
              Lookup("UiaClientsAreListening", 0x3E)),
          RaisePropertyChanged((decltype(RaisePropertyChanged))
              Lookup("UiaRaiseAutomationPropertyChangedEvent", 0x5F)),
          RaiseStructureChanged((decltype(RaiseStructureChanged))
              Lookup("UiaRaiseStructureChangedEvent", 0x62)) {}

    // All four or none: a provider tree that can be built but not handed over is not worth the
    // three that did resolve.
    bool Ready() const {
        return ReturnRawElementProvider && HostProviderFromHwnd &&
               RaiseAutomationEvent && ClientsAreListening;
    }
};

inline const Api &Get() {
    static const Api api;
    return api;
}
}  // namespace uiaapi

// The number UIA wants for a direction a container does not scroll in: -1, which the managed API calls
// `ScrollPattern.NoScroll` and which the native headers have no name for at all. Not zero, which is "at
// the top of it": a client reading that would think the page was as far up as it goes.
constexpr double kUiaNoScroll = -1.0;

// One VARIANT per kind of value an announcement carries. `UiaVarNone` -- empty -- is the old value
// where there is nothing to compare against, which is what UIA documents for it.
inline VARIANT UiaVarNone() {
    VARIANT v;
    VariantInit(&v);
    return v;
}
inline VARIANT UiaVarText(const std::wstring &s) {
    VARIANT v;
    VariantInit(&v);
    v.vt = VT_BSTR;
    v.bstrVal = SysAllocString(s.c_str());
    return v;
}
inline VARIANT UiaVarReal(double d) {
    VARIANT v;
    VariantInit(&v);
    v.vt = VT_R8;
    v.dblVal = d;
    return v;
}
inline VARIANT UiaVarInt(int i) {
    VARIANT v;
    VariantInit(&v);
    v.vt = VT_I4;
    v.lVal = i;
    return v;
}
inline VARIANT UiaVarBool(bool b) {
    VARIANT v;
    VariantInit(&v);
    v.vt = VT_BOOL;
    v.boolVal = b ? VARIANT_TRUE : VARIANT_FALSE;
    return v;
}

struct UiaElement : IRawElementProviderSimple,
                    IRawElementProviderFragment,
                    IRawElementProviderFragmentRoot,
                    IInvokeProvider,
                    IToggleProvider,
                    IValueProvider,
                    IRangeValueProvider,
                    IExpandCollapseProvider,
                    IScrollProvider,
                    ISelectionProvider,
                    ISelectionItemProvider {
    // `uid` 0 is the window itself, which is the root of the tree; `item` is which of that widget's
    // items this element is, or -1 for the widget itself. See `Widget::AccessibleItems`.
    UiaElement(Surface *w, int uid, int item = -1) : win(w), widget(uid), item(item) {}

    // ---- IUnknown -------------------------------------------------------------------------
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID iid, void **out) override {
        if (!out) return E_INVALIDARG;
        *out = nullptr;
        if (iid == __uuidof(IUnknown) || iid == __uuidof(IRawElementProviderSimple))
            *out = static_cast<IRawElementProviderSimple *>(this);
        else if (iid == __uuidof(IRawElementProviderFragment))
            *out = static_cast<IRawElementProviderFragment *>(this);
        else if (iid == __uuidof(IRawElementProviderFragmentRoot))
            *out = static_cast<IRawElementProviderFragmentRoot *>(this);
        else if (iid == __uuidof(IInvokeProvider))
            *out = static_cast<IInvokeProvider *>(this);
        else if (iid == __uuidof(IToggleProvider))
            *out = static_cast<IToggleProvider *>(this);
        else if (iid == __uuidof(IValueProvider))
            *out = static_cast<IValueProvider *>(this);
        else if (iid == __uuidof(IRangeValueProvider))
            *out = static_cast<IRangeValueProvider *>(this);
        else if (iid == __uuidof(IExpandCollapseProvider))
            *out = static_cast<IExpandCollapseProvider *>(this);
        else if (iid == __uuidof(IScrollProvider))
            *out = static_cast<IScrollProvider *>(this);
        else if (iid == __uuidof(ISelectionProvider))
            *out = static_cast<ISelectionProvider *>(this);
        else if (iid == __uuidof(ISelectionItemProvider))
            *out = static_cast<ISelectionItemProvider *>(this);
        else
            return E_NOINTERFACE;
        AddRef();
        return S_OK;
    }
    ULONG STDMETHODCALLTYPE AddRef() override { return (ULONG)InterlockedIncrement(&refs); }
    ULONG STDMETHODCALLTYPE Release() override {
        const LONG left = InterlockedDecrement(&refs);
        if (left == 0) delete this;
        return (ULONG)left;
    }

    // ---- IRawElementProviderSimple ----------------------------------------------------------
    // ServerSideProvider, and *not* UseComThreading. That flag is a promise that the provider may
    // be called from any thread, and this one may not: it walks the widget list and calls a
    // control's action, and a control belongs to the thread that made its window.
    //
    // **And the calls are not marshalled for us either**, which is the part that took measuring: the
    // enumeration says an apartment-threaded provider is called back "on their own STA thread", and
    // what actually happens is that UIAutomationCore runs `Navigate` and the property reads on a thread
    // it made itself, while only what a *client* asks for -- a pattern's Invoke, a focus request -- comes
    // back on the window's thread. So every method below that touches the tree or a widget brings itself
    // home first: see `OnFrame`, at the bottom of this class.
    HRESULT STDMETHODCALLTYPE get_ProviderOptions(ProviderOptions *out) override {
        if (!out) return E_INVALIDARG;
        *out = ProviderOptions_ServerSideProvider;
        return S_OK;
    }

    HRESULT STDMETHODCALLTYPE GetPatternProvider(PATTERNID id, IUnknown **out) override {
        if (win && !win->OnUiThread()) return OnFrame([&] { return GetPatternProvider(id, out); });
        if (!out) return E_INVALIDARG;
        *out = nullptr;
        Widget *w = Target();
        if (!w) return S_OK;
        if (IsItem()) {
            // An item is a row of something: the one pattern it can have is being the chosen one.
            if (id == UIA_SelectionItemPatternId && SelectableItem())
                *out = static_cast<ISelectionItemProvider *>(this);
        } else if (id == UIA_InvokePatternId && w->AccessibleActionable()) {
            *out = static_cast<IInvokeProvider *>(this);
        } else if (id == UIA_TogglePatternId && w->AccessibleToggle() >= 0) {
            *out = static_cast<IToggleProvider *>(this);
        } else if (id == UIA_ValuePatternId && HasText(*w)) {
            *out = static_cast<IValueProvider *>(this);
        } else if (id == UIA_RangeValuePatternId && HasRange(*w)) {
            *out = static_cast<IRangeValueProvider *>(this);
        } else if (id == UIA_ExpandCollapsePatternId && w->AccessibleExpanded() >= 0) {
            *out = static_cast<IExpandCollapseProvider *>(this);
        } else if (id == UIA_ScrollPatternId && CanScroll(*w)) {
            *out = static_cast<IScrollProvider *>(this);
        } else if (id == UIA_SelectionPatternId && w->AccessibleItems() > 0) {
            *out = static_cast<ISelectionProvider *>(this);
        }
        if (*out) AddRef();
        return S_OK;
    }

    HRESULT STDMETHODCALLTYPE GetPropertyValue(PROPERTYID id, VARIANT *out) override {
        if (win && !win->OnUiThread()) return OnFrame([&] { return GetPropertyValue(id, out); });
        if (!out) return E_INVALIDARG;
        VariantInit(out);
        UiaRect box = {};
        get_BoundingRectangle(&box);
        Widget *w = Target();
        if (!w) {
            // The window itself: enough to place the tree inside a screen, and no more than that.
            switch (id) {
            case UIA_ControlTypePropertyId:   return SmallInt(out, UIA_WindowControlTypeId);
            case UIA_NamePropertyId:          return Text(out, win->Title());
            case UIA_IsEnabledPropertyId:     return Flag(out, true);
            case UIA_FrameworkIdPropertyId:   return Text(out, L"Micula");
            case UIA_BoundingRectanglePropertyId: return BoxOf(out, box);
            case UIA_NativeWindowHandlePropertyId:
                return SmallInt(out, (int)(INT_PTR)win->hwnd);
            }
            return S_OK;
        }
        Widget::Item it;
        const bool isItem = Item(&it);
        switch (id) {
        case UIA_ControlTypePropertyId:
            return SmallInt(out, isItem ? it.type : w->AccessibleType());
        case UIA_NamePropertyId:
            return Text(out, isItem ? it.name : w->AccessibleLabel());
        case UIA_HelpTextPropertyId:                 return Text(out, w->tips.c_str());
        case UIA_IsEnabledPropertyId:                return Flag(out, w->enabled);
        // **A control nothing can show is off screen**, and so is an item a list has carried out of its
        // panel: what is not drawn is not there as far as a client is concerned, and a screen reader
        // that read out the rows a scroll had taken away from the panel would be reading the wrong list.
        // See `VisibleArea`.
        case UIA_IsOffscreenPropertyId:
            return Flag(out, !w->visible || (isItem ? !it.onscreen : BoxIsEmpty(VisibleBox(*w))));
        // A control that is switched off is not one the focus can be put on: the tab order and the
        // hit test both pass it by, and a client asking this is told the same thing they are.
        case UIA_IsKeyboardFocusablePropertyId:
            return Flag(out, !isItem && w->enabled && w->Focusable());
        case UIA_HasKeyboardFocusPropertyId:         return Flag(out, !isItem && win->focused == w);
        case UIA_IsControlElementPropertyId:
        case UIA_IsContentElementPropertyId:         return Flag(out, w->AccessibleControlElement());
        case UIA_FrameworkIdPropertyId:              return Text(out, L"Micula");
        case UIA_BoundingRectanglePropertyId:        return BoxOf(out, box);
        // Where an item sits in the set it belongs to, which is what a screen reader says "3 of 40"
        // with. The place, not the page's own index: an item is usually the only one that has both.
        case UIA_PositionInSetPropertyId:            return isItem ? SmallInt(out, item + 1) : S_OK;
        case UIA_SizeOfSetPropertyId:
            return isItem ? SmallInt(out, w->AccessibleItems()) : S_OK;
        case UIA_IsInvokePatternAvailablePropertyId: return Flag(out, !isItem && w->AccessibleActionable());
        case UIA_IsTogglePatternAvailablePropertyId:
            return Flag(out, !isItem && w->AccessibleToggle() >= 0);
        case UIA_IsValuePatternAvailablePropertyId:  return Flag(out, !isItem && HasText(*w));
        case UIA_IsRangeValuePatternAvailablePropertyId:
            return Flag(out, !isItem && HasRange(*w));
        case UIA_IsScrollPatternAvailablePropertyId: return Flag(out, !isItem && CanScroll(*w));
        case UIA_IsExpandCollapsePatternAvailablePropertyId:
            return Flag(out, !isItem && w->AccessibleExpanded() >= 0);
        case UIA_IsSelectionPatternAvailablePropertyId:
            return Flag(out, !isItem && w->AccessibleItems() > 0);
        case UIA_IsSelectionItemPatternAvailablePropertyId:
            return Flag(out, isItem && it.index >= 0);
        case UIA_SelectionItemIsSelectedPropertyId:  return Flag(out, isItem && it.selected);
        case UIA_ExpandCollapseExpandCollapseStatePropertyId:
            return SmallInt(out, w->AccessibleExpanded() == 1 ? ExpandCollapseState_Expanded
                                                              : ExpandCollapseState_Collapsed);
        // The property and the pattern's own `get_IsReadOnly` are one answer: a client that asks
        // whether it may write gets the same word either way. An item has no value to write.
        case UIA_ValueIsReadOnlyPropertyId:          return Flag(out, isItem || !w->AccessibleWritable());
        case UIA_ValueValuePropertyId: {
            std::wstring v;
            return HasText(*w) && w->AccessibleValue(v) ? Text(out, v.c_str()) : S_OK;
        }
        default:
            break;
        }
        return S_OK;   // VT_EMPTY: a property this control has no answer for
    }

    HRESULT STDMETHODCALLTYPE get_HostRawElementProvider(IRawElementProviderSimple **out) override {
        if (!out) return E_INVALIDARG;
        *out = nullptr;
        // Only the root has a host: the HWND's own provider, which is what this process's window
        // class would otherwise have answered with. It is how a client gets from this tree to the
        // native window's own properties.
        if (widget) return S_OK;
        const uiaapi::Api &uia = uiaapi::Get();
        if (!uia.Ready()) return S_OK;
        return uia.HostProviderFromHwnd(win->hwnd, out);
    }

    // ---- IRawElementProviderFragment --------------------------------------------------------
    HRESULT STDMETHODCALLTYPE Navigate(NavigateDirection dir,
                                       IRawElementProviderFragment **out) override {
        if (win && !win->OnUiThread()) return OnFrame([&] { return Navigate(dir, out); });
        if (!out) return E_INVALIDARG;
        *out = nullptr;
        // An item: the widget it is an item of is its parent, and the items beside it are its siblings.
        // It has no children of its own -- an item is one thing to read, and the widget that draws it
        // is what a client asks about what is inside it.
        if (item >= 0) {
            Widget *w = Target();
            if (!w) return S_OK;
            const int n = w->AccessibleItems();
            if (dir == NavigateDirection_Parent) *out = new UiaElement(win, widget, -1);
            else if (dir == NavigateDirection_NextSibling && item + 1 < n)
                *out = new UiaElement(win, widget, item + 1);
            else if (dir == NavigateDirection_PreviousSibling && item > 0)
                *out = new UiaElement(win, widget, item - 1);
            return S_OK;
        }
        // First and last child, from any element: what the children *are* is the host's business --
        // items for a widget that draws a set of them, child widgets for one that does not.
        Widget *host = Host();
        const int count = VisibleChildren(host);
        if (dir == NavigateDirection_FirstChild && count > 0) {
            *out = ChildAt(host, 0);
            return S_OK;
        }
        if (dir == NavigateDirection_LastChild && count > 0) {
            *out = ChildAt(host, count - 1);
            return S_OK;
        }
        // No parent above the window: the HWND is the root's host, not its parent.
        if (!widget) return S_OK;
        if (dir == NavigateDirection_Parent) {
            // The parent widget, and the window for one whose parent is the root widget -- which is not
            // an element of its own, because the window already is one.
            Widget *p = Target();
            Widget *up = p ? p->parent : nullptr;
            *out = new UiaElement(win, (up && up != win->content.get()) ? up->uid : 0);
            return S_OK;
        }
        // A sibling is one of the *parent's* children, so the set to count and walk is the parent's.
        Widget *p = Target();
        Widget *parent = p ? p->parent : nullptr;
        const int at = SiblingIndex(p);
        const int among = VisibleChildren(parent ? parent : win->content.get());
        if (at < 0) return S_OK;
        if (dir == NavigateDirection_NextSibling && at + 1 < among)
            *out = ChildAt(parent ? parent : win->content.get(), at + 1);
        else if (dir == NavigateDirection_PreviousSibling && at > 0)
            *out = ChildAt(parent ? parent : win->content.get(), at - 1);
        return S_OK;
    }

    HRESULT STDMETHODCALLTYPE GetRuntimeId(SAFEARRAY **out) override {
        if (win && !win->OnUiThread()) return OnFrame([&] { return GetRuntimeId(out); });
        if (!out) return E_INVALIDARG;
        *out = nullptr;
        // Two numbers and no pointer. A runtime id has to be unique within the window, which the
        // uid Add handed out already is, and a pointer would change identity every time the page
        // was laid out again -- which is the one thing UIA uses the id to notice.
        //
        // **Three for an item.** To a client a list's rows are elements of their own -- it reads
        // "30 days, 4 of 6, selected" and may hold that row across frames -- so a row cannot share an
        // id with the control that draws it. Two elements under one id is exactly the confusion the id
        // exists to prevent, and it made every per-row event read as an event about the whole list.
        SAFEARRAY *a = SafeArrayCreateVector(VT_I4, 0, item >= 0 ? 3 : 2);
        if (!a) return E_OUTOFMEMORY;
        LONG i = 0;
        // 3, which the documentation calls UIA_AppendRuntimeId. It has a name in the UIA
        // programmer's guide and not in a header, so it is a comment here instead of a constant.
        int v = 3;
        SafeArrayPutElement(a, &i, &v);
        i = 1;
        v = widget;
        SafeArrayPutElement(a, &i, &v);
        if (item >= 0) {
            i = 2;
            v = item;
            SafeArrayPutElement(a, &i, &v);
        }
        *out = a;
        return S_OK;
    }

    HRESULT STDMETHODCALLTYPE get_BoundingRectangle(UiaRect *out) override {
        if (win && !win->OnUiThread()) return OnFrame([&] { return get_BoundingRectangle(out); });
        if (!out) return E_INVALIDARG;
        *out = {};
        const double s = win->scale();
        POINT origin = { 0, 0 };
        ClientToScreen(win->hwnd, &origin);
        if (!widget) {
            *out = { (double)origin.x, (double)origin.y,
                     (double)win->ClientW() * s, (double)win->ClientH() * s };
            return S_OK;
        }
        Widget *w = Target();
        if (!w) return S_OK;
        // Where the widget is *drawn*, in the client area, and what is left of it: the accumulated
        // origins of its ancestors plus its own drawn rectangle, cut by every container above it that
        // clips. A widget on its way somewhere is reported where it looks, and one a scroll has taken
        // out of the container showing it is reported with the sliver that is still there -- which is
        // nothing, which is an empty rectangle, which is what `IsOffscreen` says about it too.
        Widget::Item it;
        const D2D1_RECT_F r = Item(&it) ? (it.onscreen ? Clipped(*w, it.box) : D2D1_RECT_F{ 0, 0, 0, 0 })
                                        : VisibleBox(*w);
        *out = { origin.x + (double)r.left * s, origin.y + (double)r.top * s,
                 (double)(r.right - r.left) * s, (double)(r.bottom - r.top) * s };
        return S_OK;
    }

    HRESULT STDMETHODCALLTYPE GetEmbeddedFragmentRoots(SAFEARRAY **out) override {
        if (out) *out = nullptr;
        return S_OK;
    }

    HRESULT STDMETHODCALLTYPE SetFocus() override {
        if (win && !win->OnUiThread()) return OnFrame([&] { return SetFocus(); });
        Widget *w = Target();
        if (!w || !w->Focusable()) return S_OK;
        win->showFocusRing = true;
        win->SetFocusTo(w);              // the one place the focus event is raised from
        win->Invalidate();
        return S_OK;
    }

    HRESULT STDMETHODCALLTYPE get_FragmentRoot(IRawElementProviderFragmentRoot **out) override {
        if (!out) return E_INVALIDARG;
        *out = static_cast<IRawElementProviderFragmentRoot *>(new UiaElement(win, 0));
        return S_OK;
    }

    // ---- IRawElementProviderFragmentRoot ----------------------------------------------------
    HRESULT STDMETHODCALLTYPE ElementProviderFromPoint(double x, double y,
                                                       IRawElementProviderFragment **out) override {
        if (win && !win->OnUiThread()) return OnFrame([&] { return ElementProviderFromPoint(x, y, out); });
        if (!out) return E_INVALIDARG;
        *out = nullptr;
        // What makes "hover and identify" work, and it asks the window's own hit test rather than
        // forming a second opinion about where a control is: the point is in screen pixels and the
        // page is in DIPs, and the rest is the question a click asks.
        const double s = win->scale();
        POINT origin = { 0, 0 };
        ClientToScreen(win->hwnd, &origin);
        Widget *w = win->HitTest((float)((x - origin.x) / s), (float)((y - origin.y) / s));
        if (w) *out = new UiaElement(win, w->uid);
        return S_OK;
    }

    HRESULT STDMETHODCALLTYPE GetFocus(IRawElementProviderFragment **out) override {
        if (win && !win->OnUiThread()) return OnFrame([&] { return GetFocus(out); });
        if (!out) return E_INVALIDARG;
        *out = nullptr;
        if (win->focused) *out = new UiaElement(win, win->focused->uid);
        return S_OK;
    }

    // ---- what a client can ask a control to do ----------------------------------------------
    // Both are the keyboard's own action: `OnActivate` is Space, which presses a button and
    // switches a switch. A disabled control still answers and says it cannot, which is what a
    // client draws a greyed item from -- silence would look like a control without the pattern.
    HRESULT STDMETHODCALLTYPE Invoke() override {
        if (win && !win->OnUiThread()) return OnFrame([&] { return Invoke(); });
        Widget *w = Target();
        if (!w || !w->AccessibleActionable()) return UIA_E_ELEMENTNOTAVAILABLE;
        if (!w->enabled) return UIA_E_ELEMENTNOTENABLED;
        w->OnActivate();
        win->Invalidate();
        return S_OK;
    }

    HRESULT STDMETHODCALLTYPE Toggle() override {
        if (win && !win->OnUiThread()) return OnFrame([&] { return Toggle(); });
        Widget *w = Target();
        if (!w || w->AccessibleToggle() < 0) return UIA_E_ELEMENTNOTAVAILABLE;
        if (!w->enabled) return UIA_E_ELEMENTNOTENABLED;
        // And a control that may not be changed says so -- the same refusal `SetValue` gives --
        // rather than answering that it toggled something and leaving the state where it was.
        if (!w->AccessibleWritable()) return UIA_E_INVALIDOPERATION;
        w->OnActivate();
        win->Invalidate();
        return S_OK;
    }

    HRESULT STDMETHODCALLTYPE get_ToggleState(ToggleState *out) override {
        if (win && !win->OnUiThread()) return OnFrame([&] { return get_ToggleState(out); });
        if (!out) return E_INVALIDARG;
        Widget *w = Target();
        const int state = w ? w->AccessibleToggle() : -1;
        if (state < 0) return UIA_E_ELEMENTNOTAVAILABLE;
        *out = state == 1 ? ToggleState_On
             : state == 2 ? ToggleState_Indeterminate
                          : ToggleState_Off;
        return S_OK;
    }

    // ---- writing a control's value -----------------------------------------------------------
    // **Each of these is the page's own path and not a way around it**: the value goes in through the
    // same callback a gesture would have run, so a page cannot tell a screen reader from a hand. That
    // is the whole of what makes writing safe -- there is no second kind of change to get wrong -- and
    // it is why the refusals are refusals rather than silence: a client that is told no can offer the
    // control as read-only, and one that is told nothing can only guess.
    HRESULT STDMETHODCALLTYPE SetValue(LPCWSTR value) override {
        if (win && !win->OnUiThread()) return OnFrame([&] { return SetValue(value); });
        if (!value) return E_INVALIDARG;
        Widget *w = Target();
        if (!w || IsItem()) return UIA_E_ELEMENTNOTAVAILABLE;
        if (!w->enabled) return UIA_E_ELEMENTNOTENABLED;
        if (!w->AccessibleWritable()) return UIA_E_NOTSUPPORTED;
        if (!w->AccessibleSetValue(value)) return UIA_E_INVALIDOPERATION;
        win->Invalidate();
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE get_Value(BSTR *out) override {
        if (win && !win->OnUiThread()) return OnFrame([&] { return get_Value(out); });
        if (!out) return E_INVALIDARG;
        *out = nullptr;
        Widget *w = Target();
        std::wstring v;
        if (!w) return UIA_E_ELEMENTNOTAVAILABLE;
        if (!w->AccessibleValue(v)) return S_OK;
        *out = SysAllocString(v.c_str());
        return *out ? S_OK : E_OUTOFMEMORY;
    }
    // **Read-only is the control's answer and not the pattern's**: a value that only a pointer can move
    // is a value a client reads and does not write, and a slider is the other thing. False here means
    // the write above it will be taken, which is what a client decides what to offer from.
    HRESULT STDMETHODCALLTYPE get_IsReadOnly(BOOL *out) override {
        if (win && !win->OnUiThread()) return OnFrame([&] { return get_IsReadOnly(out); });
        if (!out) return E_INVALIDARG;
        Widget *w = Target();
        *out = (w && w->AccessibleWritable()) ? FALSE : TRUE;
        return S_OK;
    }

    HRESULT STDMETHODCALLTYPE SetValue(double value) override {
        if (win && !win->OnUiThread()) return OnFrame([&] { return SetValue(value); });
        Widget *w = Target();
        if (!w || IsItem()) return UIA_E_ELEMENTNOTAVAILABLE;
        if (!w->enabled) return UIA_E_ELEMENTNOTENABLED;
        if (!w->AccessibleWritable()) return UIA_E_NOTSUPPORTED;
        if (!w->AccessibleSetRange((float)value)) return UIA_E_INVALIDOPERATION;
        win->Invalidate();
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE get_Value(double *out) override {
        if (win && !win->OnUiThread()) return OnFrame([&] { return get_Value(out); });
        if (!out) return E_INVALIDARG;
        float v = 0.0f, lo = 0.0f, hi = 0.0f, step = 0.0f;
        Widget *w = Target();
        if (!w || !w->AccessibleRange(v, lo, hi, step)) return UIA_E_ELEMENTNOTAVAILABLE;
        *out = (double)v;
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE get_Minimum(double *out) override {
        if (win && !win->OnUiThread()) return OnFrame([&] { return get_Minimum(out); });
        if (!out) return E_INVALIDARG;
        float v = 0.0f, lo = 0.0f, hi = 0.0f, step = 0.0f;
        Widget *w = Target();
        if (!w || !w->AccessibleRange(v, lo, hi, step)) return UIA_E_ELEMENTNOTAVAILABLE;
        *out = (double)lo;
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE get_Maximum(double *out) override {
        if (win && !win->OnUiThread()) return OnFrame([&] { return get_Maximum(out); });
        if (!out) return E_INVALIDARG;
        float v = 0.0f, lo = 0.0f, hi = 0.0f, step = 0.0f;
        Widget *w = Target();
        if (!w || !w->AccessibleRange(v, lo, hi, step)) return UIA_E_ELEMENTNOTAVAILABLE;
        *out = (double)hi;
        return S_OK;
    }
    // A small change is one step of the control's own -- a slider's arrow key -- and a large one is
    // what a page of the same control would move, which for a slider with a step is five of them.
    HRESULT STDMETHODCALLTYPE get_SmallChange(double *out) override {
        if (win && !win->OnUiThread()) return OnFrame([&] { return get_SmallChange(out); });
        if (!out) return E_INVALIDARG;
        float v = 0.0f, lo = 0.0f, hi = 0.0f, step = 0.0f;
        Widget *w = Target();
        if (!w || !w->AccessibleRange(v, lo, hi, step)) return UIA_E_ELEMENTNOTAVAILABLE;
        *out = (double)step;
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE get_LargeChange(double *out) override {
        if (win && !win->OnUiThread()) return OnFrame([&] { return get_LargeChange(out); });
        if (!out) return E_INVALIDARG;
        float v = 0.0f, lo = 0.0f, hi = 0.0f, step = 0.0f;
        Widget *w = Target();
        if (!w || !w->AccessibleRange(v, lo, hi, step)) return UIA_E_ELEMENTNOTAVAILABLE;
        *out = (double)(step * 5.0f);
        return S_OK;
    }

    // ---- a control that opens and closes ------------------------------------------------------
    // A drop-down's list and a navigation pane are the two: what a client reads is whether it is open,
    // which is what says whether the rows inside it are the page or a thing that has to be opened.
    HRESULT STDMETHODCALLTYPE Expand() override { return SetExpanded(true); }
    HRESULT STDMETHODCALLTYPE Collapse() override { return SetExpanded(false); }
    HRESULT STDMETHODCALLTYPE get_ExpandCollapseState(ExpandCollapseState *out) override {
        if (win && !win->OnUiThread()) return OnFrame([&] { return get_ExpandCollapseState(out); });
        if (!out) return E_INVALIDARG;
        Widget *w = Target();
        const int state = w ? w->AccessibleExpanded() : -1;
        if (state < 0) return UIA_E_ELEMENTNOTAVAILABLE;
        *out = state == 1 ? ExpandCollapseState_Expanded : ExpandCollapseState_Collapsed;
        return S_OK;
    }

    // ---- a container that scrolls -------------------------------------------------------------
    // Read-out of where the view is and how much of the content it is showing: a screen reader says
    // "half way down" from the percent and decides whether there is more to say at all from the view
    // size. A page scrolls one way, so the horizontal numbers are the "no scrolling" ones.
    HRESULT STDMETHODCALLTYPE Scroll(ScrollAmount horizontal, ScrollAmount vertical) override {
        if (win && !win->OnUiThread()) return OnFrame([&] { return Scroll(horizontal, vertical); });
        Widget *w = Target();
        if (!w || IsItem() || !w->AccessibleWritable()) return UIA_E_ELEMENTNOTAVAILABLE;
        if (!w->enabled) return UIA_E_ELEMENTNOTENABLED;
        // One way only, which is the axis a page has: a client that asks to move sideways is asking
        // for something this container does not do.
        if (horizontal != ScrollAmount_NoAmount) return UIA_E_NOTSUPPORTED;
        float at = 0.0f, view = 1.0f;
        bool can = false;
        if (!w->AccessibleScroll(at, view, can) || !can) return UIA_E_NOTSUPPORTED;
        // A large amount is a page of the same size as the one being read, and a small one is a
        // couple of lines of it -- which is what a wheel notch is, near enough, and fine enough.
        const float page = std::clamp(view, 0.05f, 1.0f);
        float delta = 0.0f;
        switch (vertical) {
        case ScrollAmount_SmallIncrement: delta = 0.05f; break;
        case ScrollAmount_LargeIncrement: delta = page; break;
        case ScrollAmount_NoAmount:       delta = 0.0f; break;
        case ScrollAmount_LargeDecrement: delta = -page; break;
        case ScrollAmount_SmallDecrement: delta = -0.05f; break;
        default: return E_INVALIDARG;
        }
        if (!w->AccessibleSetScroll(std::clamp(at + delta, 0.0f, 1.0f))) return UIA_E_NOTSUPPORTED;
        win->Invalidate();
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE SetScrollPercent(double horizontal, double vertical) override {
        if (win && !win->OnUiThread()) return OnFrame([&] { return SetScrollPercent(horizontal, vertical); });
        Widget *w = Target();
        if (!w || IsItem() || !w->AccessibleWritable()) return UIA_E_ELEMENTNOTAVAILABLE;
        if (!w->enabled) return UIA_E_ELEMENTNOTENABLED;
        // The axis this container does not scroll in: a client passes -1 for it, or 100 for "leave
        // that one where it is", and either is an answer rather than an error.
        if (horizontal != kUiaNoScroll && horizontal != 100.0) return UIA_E_NOTSUPPORTED;
        if (vertical == kUiaNoScroll) return S_OK;
        if (vertical < 0.0 || vertical > 100.0) return E_INVALIDARG;
        if (!w->AccessibleSetScroll((float)(vertical / 100.0))) return UIA_E_NOTSUPPORTED;
        win->Invalidate();
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE get_HorizontalScrollPercent(double *out) override {
        if (!out) return E_INVALIDARG;
        *out = kUiaNoScroll;
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE get_VerticalScrollPercent(double *out) override {
        if (win && !win->OnUiThread()) return OnFrame([&] { return get_VerticalScrollPercent(out); });
        if (!out) return E_INVALIDARG;
        float at = 0.0f, view = 1.0f;
        bool can = false;
        Widget *w = Target();
        if (!w || !w->AccessibleScroll(at, view, can) || !can) {
            *out = kUiaNoScroll;
            return S_OK;
        }
        *out = (double)at * 100.0;
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE get_HorizontalViewSize(double *out) override {
        if (!out) return E_INVALIDARG;
        *out = 100.0;                       // all of it: nothing is off to the side
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE get_VerticalViewSize(double *out) override {
        if (win && !win->OnUiThread()) return OnFrame([&] { return get_VerticalViewSize(out); });
        if (!out) return E_INVALIDARG;
        *out = 100.0;
        float at = 0.0f, view = 1.0f;
        bool can = false;
        Widget *w = Target();
        if (w && w->AccessibleScroll(at, view, can)) *out = (double)view * 100.0;
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE get_HorizontallyScrollable(BOOL *out) override {
        if (!out) return E_INVALIDARG;
        *out = FALSE;
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE get_VerticallyScrollable(BOOL *out) override {
        if (win && !win->OnUiThread()) return OnFrame([&] { return get_VerticallyScrollable(out); });
        if (!out) return E_INVALIDARG;
        *out = FALSE;
        float at = 0.0f, view = 1.0f;
        bool can = false;
        Widget *w = Target();
        if (w && w->AccessibleScroll(at, view, can) && can) *out = TRUE;
        return S_OK;
    }

    // ---- which of a set is chosen -------------------------------------------------------------
    // The set is the widget and the chosen thing is one of its items: one choice out of the rows of a
    // list, the cells of a segmented control, the items of a pane. Choosing is `Select`, which goes
    // through the control's own path, and `RemoveFromSelection` has nothing to do -- see below.
    HRESULT STDMETHODCALLTYPE GetSelection(SAFEARRAY **out) override {
        if (win && !win->OnUiThread()) return OnFrame([&] { return GetSelection(out); });
        if (!out) return E_INVALIDARG;
        *out = nullptr;
        Widget *w = Target();
        if (!w) return UIA_E_ELEMENTNOTAVAILABLE;
        std::vector<int> chosen;
        Widget::Item it;
        for (int i = 0; i < w->AccessibleItems(); i++)
            if (w->AccessibleItem(i, it) && it.selected) chosen.push_back(i);
        SAFEARRAY *a = SafeArrayCreateVector(VT_UNKNOWN, 0, (ULONG)chosen.size());
        if (!a) return E_OUTOFMEMORY;
        for (size_t k = 0; k < chosen.size(); k++) {
            IRawElementProviderSimple *p = new UiaElement(win, widget, chosen[k]);
            LONG at = (LONG)k;
            if (FAILED(SafeArrayPutElement(a, &at, p))) {   // the array holds its own reference
                p->Release();
                SafeArrayDestroy(a);
                return E_UNEXPECTED;
            }
            p->Release();
        }
        *out = a;
        return S_OK;
    }
    // One choice, and the set is never empty: a drop-down always names something and a pane is always
    // on something. A client that offers a "clear" would be offering a state the control cannot be in.
    HRESULT STDMETHODCALLTYPE get_CanSelectMultiple(BOOL *out) override {
        if (!out) return E_INVALIDARG;
        *out = FALSE;
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE get_IsSelectionRequired(BOOL *out) override {
        if (!out) return E_INVALIDARG;
        *out = TRUE;
        return S_OK;
    }

    // **Choosing a row from outside**, through the control's own path: the index is the page's own and
    // not the item's place in the sequence, which is what `Item::index` carries for exactly this.
    HRESULT STDMETHODCALLTYPE Select() override {
        if (win && !win->OnUiThread()) return OnFrame([&] { return Select(); });
        Widget *w = Target();
        Widget::Item it;
        if (!w || !Item(&it)) return UIA_E_ELEMENTNOTAVAILABLE;
        if (!w->enabled) return UIA_E_ELEMENTNOTENABLED;
        if (it.index < 0) return UIA_E_NOTSUPPORTED;   // an item that is not a place a choice can be
        if (!w->AccessibleSelect(it.index)) return UIA_E_NOTSUPPORTED;
        win->Invalidate();
        return S_OK;
    }
    // The same thing here, because there is one of them: this control's set always has a choice in it
    // and cannot have two. See `get_CanSelectMultiple`.
    HRESULT STDMETHODCALLTYPE AddToSelection() override { return Select(); }
    // **Nothing can be taken out of the set.** `IsSelectionRequired` is true, so a client asking for
    // the choice to be cleared is asking for a state this control cannot be in -- which is answered
    // rather than ignored, because a client that gets an answer can stop offering it.
    HRESULT STDMETHODCALLTYPE RemoveFromSelection() override { return UIA_E_NOTSUPPORTED; }
    HRESULT STDMETHODCALLTYPE get_IsSelected(BOOL *out) override {
        if (win && !win->OnUiThread()) return OnFrame([&] { return get_IsSelected(out); });
        if (!out) return E_INVALIDARG;
        Widget::Item it;
        if (!Item(&it)) return UIA_E_ELEMENTNOTAVAILABLE;
        *out = it.selected ? TRUE : FALSE;
        return S_OK;
    }
    // The widget the item belongs to, which is what a client asks when it wants to know what the
    // choice is one of.
    HRESULT STDMETHODCALLTYPE get_SelectionContainer(IRawElementProviderSimple **out) override {
        if (win && !win->OnUiThread()) return OnFrame([&] { return get_SelectionContainer(out); });
        if (!out) return E_INVALIDARG;
        *out = nullptr;
        if (!Target()) return UIA_E_ELEMENTNOTAVAILABLE;
        *out = static_cast<IRawElementProviderSimple *>(new UiaElement(win, widget, -1));
        return S_OK;
    }

private:
    // **A call put back on the thread that owns the window, and answered there.** The one line at the
    // top of every provider method above is this: on the frame thread it is a comparison and the call
    // runs where it already is; off it, the same method is called again from where it belongs.
    //
    // It is here because the platform does not do it for us -- see the note on `get_ProviderOptions`.
    // A walk of the widget list from the thread UIAutomationCore made is a walk through a `children`
    // vector the page may be reallocating, and a read of a widget there is a read of a string or a
    // cached row table the frame is writing. Both are the same bug wearing two hats.
    //
    // **Waiting, not posting.** The caller is asking a question and wants the answer, so a marshal that
    // returned before the call ran would be one that returned nothing. `Surface::InvokeSync` is the
    // other half, and a window that goes away under it is a call that comes back rather than one that
    // blocks a thread forever.
    template <class F>
    HRESULT OnFrame(F &&fn) const {
        if (!win) return UIA_E_ELEMENTNOTAVAILABLE;
        if (win->OnUiThread()) return fn();
        HRESULT out = UIA_E_ELEMENTNOTAVAILABLE;
        if (!win->InvokeSync([&] { out = fn(); })) return UIA_E_ELEMENTNOTAVAILABLE;
        return out;
    }
    // The widget this element is for, resolved now: null for the root, and null for a widget the
    // page has since laid out again -- which every caller has to expect and answer for.
    Widget *Target() const { return widget ? win->UiaFind(widget) : nullptr; }
    // This element's item, when it is one. False for the widget's own element, and false for an item
    // the list no longer has -- which is the same "no such element" the widget case gets out of
    // `Target`, and is why every caller has to ask rather than hold.
    bool Item(Widget::Item *out = nullptr) const {
        Widget *w = Target();
        if (!w || item < 0 || item >= w->AccessibleItems()) return false;
        Widget::Item it;
        if (!w->AccessibleItem(item, it)) return false;
        if (out) *out = it;
        return true;
    }
    bool IsItem() const {
        Widget::Item it;
        return Item(&it);
    }
    // An item a client can *be on* rather than only read: a pane's headings are items too, and are not
    // somewhere a choice can be. The widget says which by giving one an index and the other none.
    bool SelectableItem() const {
        Widget::Item it;
        return Item(&it) && it.index >= 0;
    }
    static bool HasText(const Widget &w) {
        std::wstring v;
        return w.AccessibleValue(v);
    }
    static bool HasRange(const Widget &w) {
        float v = 0.0f, lo = 0.0f, hi = 0.0f, step = 0.0f;
        return w.AccessibleRange(v, lo, hi, step);
    }
    static bool CanScroll(const Widget &w) {
        float at = 0.0f, view = 0.0f;
        bool can = false;
        return w.AccessibleScroll(at, view, can) && can;
    }
    static bool BoxIsEmpty(const D2D1_RECT_F &r) { return r.right <= r.left || r.bottom <= r.top; }
    // Both of a control that opens and closes, which is one write with two names.
    HRESULT SetExpanded(bool open) {
        if (win && !win->OnUiThread()) return OnFrame([&] { return SetExpanded(open); });
        Widget *w = Target();
        if (!w || IsItem() || w->AccessibleExpanded() < 0) return UIA_E_ELEMENTNOTAVAILABLE;
        if (!w->enabled) return UIA_E_ELEMENTNOTENABLED;
        if (!w->AccessibleSetExpanded(open)) return UIA_E_NOTSUPPORTED;
        win->Invalidate();
        return S_OK;
    }
    // **What is really on screen, in the client area and in DIPs**: where the widget is drawn, cut by
    // the containers above it that clip. A widget a scroll has taken out of the container showing it
    // comes back empty, which is what `IsOffscreen` is, and what keeps a client from drawing a
    // highlight around a row nobody can see. `VisibleArea` answers with all of them together.
    D2D1_RECT_F VisibleBox(const Widget &w) const {
        return Cut(win->OriginOf(&w), w.VisibleArea(), w.VisualBounds());
    }
    // The same for a box inside the widget -- an item's row -- which is written in the space the
    // widget's `rect` is in, and is a whole item only for as long as the container shows all of it.
    D2D1_RECT_F Clipped(const Widget &w, const D2D1_RECT_F &box) const {
        return Cut(win->OriginOf(&w), w.VisibleArea(), box);
    }
    static D2D1_RECT_F Cut(const D2D1_POINT_2F &origin, const D2D1_RECT_F &seen,
                           const D2D1_RECT_F &box) {
        const float l = (std::max)(box.left, seen.left), t = (std::max)(box.top, seen.top);
        const float r = (std::max)(l, (std::min)(box.right, seen.right));
        const float b = (std::max)(t, (std::min)(box.bottom, seen.bottom));
        return { origin.x + l, origin.y + t, origin.x + r, origin.y + b };
    }
    // The widget whose children this element reports: the widget the uid names, and for the window
    // itself the root widget -- whose box is the client area, and which is not an element of its own
    // because the window already is one.
    Widget *Host() const { return widget ? Target() : win->content.get(); }
    // How many children the host has: the items for a widget that is made of them, and the visible
    // child widgets for one that is not. An element that *is* an item has none either way: an item is
    // one thing to read, and what is inside it is the widget's business.
    int VisibleChildren(const Widget *host) const {
        if (!host) return 0;
        const int items = host->AccessibleItems();
        if (items > 0) return items;
        if (host == Target() && item >= 0) return 0;
        int n = 0;
        for (const auto &child : host->children)
            if (child->AccessibleVisible()) n++;
        return n;
    }
    UiaElement *ChildAt(const Widget *host, int index) const {
        if (!host || index < 0) return nullptr;
        const int items = host->AccessibleItems();
        if (items > 0) return index < items ? new UiaElement(win, host->uid, index) : nullptr;
        if (host == Target() && item >= 0) return nullptr;
        for (const auto &child : host->children)
            if (child->AccessibleVisible() && index-- == 0) return new UiaElement(win, child->uid);
        return nullptr;
    }
    // Where a widget sits among the children its parent reports, which is the order a client visits
    // them in -- and what is not drawn is not there as far as a client is concerned, so an invisible
    // child is not counted. -1 for a widget that is not among them: the child widgets of a parent that
    // is made of items are not in the tree at all.
    static int SiblingIndex(const Widget *w) {
        if (!w || !w->parent || w->parent->AccessibleItems() > 0) return -1;
        int n = 0;
        for (const auto &child : w->parent->children) {
            if (!child->AccessibleVisible()) continue;
            if (child.get() == w) return n;
            n++;
        }
        return -1;
    }

    // A property, four ways, into a VARIANT the caller has already initialised. One that is not
    // answered stays VT_EMPTY, which is UIA's own way of saying "no value here".
    static HRESULT Text(VARIANT *out, const wchar_t *s) {
        if (!s || !*s) return S_OK;
        out->vt = VT_BSTR;
        out->bstrVal = SysAllocString(s);
        return out->bstrVal ? S_OK : E_OUTOFMEMORY;
    }
    static HRESULT SmallInt(VARIANT *out, int v) {
        out->vt = VT_I4;
        out->lVal = v;
        return S_OK;
    }
    static HRESULT Flag(VARIANT *out, bool v) {
        out->vt = VT_BOOL;
        out->boolVal = v ? VARIANT_TRUE : VARIANT_FALSE;
        return S_OK;
    }
    static HRESULT BoxOf(VARIANT *out, const UiaRect &r) {
        SAFEARRAY *a = SafeArrayCreateVector(VT_R8, 0, 4);
        if (!a) return E_OUTOFMEMORY;
        const double v[4] = { r.left, r.top, r.width, r.height };
        for (LONG i = 0; i < 4; i++)
            if (FAILED(SafeArrayPutElement(a, &i, (void *)&v[i]))) {
                SafeArrayDestroy(a);
                return E_UNEXPECTED;
            }
        out->vt = VT_ARRAY | VT_R8;
        out->parray = a;
        return S_OK;
    }

    // **A `Surface`, not a `Window`**: a menu is a `Popup` with a widget tree of its own, and the rows it draws
    // are elements a client asks about like any other control's. Everything used through this pointer -- the
    // tree, the focus, the hover, the scale, the uid lookup -- is the base class's, and a uid is handed out by
    // the widget tree rather than by either kind of surface. See `Surface::UiaRoot`.
    Surface *win;
    int widget;          // 0 for the window itself; otherwise a Widget::uid
    int item = -1;       // which of that widget's items, or -1 for the widget itself
    LONG refs = 1;
};

inline IRawElementProviderSimple *Surface::UiaRoot() { return new UiaElement(this, 0); }

// The widget behind an element's uid, or null. A linear scan of a list that is a page's worth of
// controls, on a call that only happens when somebody is running a screen reader.
inline Widget *Surface::UiaFind(int uid) const {
    if (!uid) return nullptr;
    Widget *w = FindUid(content.get(), uid);
    for (Widget *at = w; at; at = at->parent)
        if (!at->AccessibleVisible()) return nullptr;
    return w;
}

inline Widget *Surface::FindUid(Widget *w, int uid) const {
    if (!w) return nullptr;
    if (w->uid == uid) return w;
    for (const auto &child : w->children)
        if (Widget *hit = FindUid(child.get(), uid)) return hit;
    return nullptr;
}

// Told to a client that is listening that the keyboard focus moved: the one event a screen reader
// cannot work without, because it is how it follows the Tab key.
inline void Surface::UiaFocusChanged() {
    const uiaapi::Api &uia = uiaapi::Get();
    if (!uia.Ready() || !uia.ClientsAreListening()) return;
    UiaElement *e = new UiaElement(this, focused ? focused->uid : 0);
    uia.RaiseAutomationEvent(e, UIA_AutomationFocusChangedEventId);
    e->Release();
}

// **Everything else a client has to be told, told by comparison.** A screen reader that has just read
// a row needs to hear about the next one, and there is nowhere in a widget that knows it changed: a
// page changes a control through the control's own path or by writing a field, and either way this is
// the only place that can see both sides of it. So the window looks -- at the handful of things a
// change *is* rather than at everything a client can ask for, since everything else it can ask the
// control itself -- once per frame it draws. The table it compares against is the frame before, which
// makes this a report of what happened rather than a promise about what will.
//
// **The table is kept whether or not anybody is listening**, which is the whole of why this works: a
// client attaches between two frames, and if the table were built on the frame after that, the change
// that made the client attach in the first place would be the one thing it never heard about -- the
// table would have been filled with the answer instead of the question. Keeping it always costs a walk
// of one page's controls on the frames a window is moving anyway, and buys the two things that matter:
// nothing is said when a client arrives (what it can see has not changed since it looked), and a
// change made while nobody was connected is answered by the state rather than by silence.
inline void Window::UiaAnnounce() {
    const uiaapi::Api &uia = uiaapi::Get();
    if (!uia.Ready() || !content) return;

    // One pass, and the only pass: what a control says is asked of the control, so there is nothing
    // kept in step and nothing a page can forget to tell.
    uiaNow.clear();
    std::function<void(Widget *, int)> look = [&](Widget *w, int parentUid) {
        UiaSeen &s = uiaNow[w->uid];
        s.parent = parentUid;
        std::wstring text;
        if (w->AccessibleValue(text)) {
            s.hasValue = true;
            s.value = std::move(text);
        } else {
            s.hasValue = false;
            s.value.clear();
        }
        float lo = 0.0f, hi = 0.0f, step = 0.0f;
        s.hasRange = w->AccessibleRange(s.range, lo, hi, step);
        s.expanded = w->AccessibleExpanded();
        float view = 0.0f;
        bool can = false;
        s.hasScroll = w->AccessibleScroll(s.scroll, view, can);
        s.scroll *= 100.0f;
        const int items = w->AccessibleItems();
        s.chosen.resize((size_t)items);
        for (int i = 0; i < items; i++) {
            Widget::Item it;
            s.chosen[(size_t)i] = (w->AccessibleItem(i, it) && it.selected) ? 1 : 0;
        }
        s.items = items;
        s.kids.clear();
        for (const auto &child : w->children) {
            if (!child->AccessibleVisible()) continue;
            s.kids.push_back(child->uid);
            look(child.get(), w->uid);
        }
    };
    look(content.get(), 0);

    // The old value and the new one are handed over as they are made, and cleared here: a VARIANT
    // passed by value is the same string, so exactly one side of each of these frees it.
    const bool listening = uia.ClientsAreListening();
    auto tell = [&](int uid, int item, PROPERTYID id, VARIANT was, VARIANT now) {
        if (!listening || !uia.RaisePropertyChanged) return;
        UiaElement *e = new UiaElement(this, uid, item);
        uia.RaisePropertyChanged(e, id, was, now);
        e->Release();
    };
    auto shout = [&](int uid, int item, EVENTID id) {
        if (!listening) return;
        UiaElement *e = new UiaElement(this, uid, item);
        uia.RaiseAutomationEvent(e, id);
        e->Release();
    };
    // **A change to the tree, from the parent's side.** The provider handed over is the one the change
    // happened *in*, and the runtime ids are the ones it happened *to* -- the same two numbers
    // `GetRuntimeId` hands out, because an id a client is told about has to be one it can have seen.
    // Without them a client is told that something changed and not what, which is worth very little.
    auto raise = [&](int parentUid, StructureChangeType kind, const std::vector<int> &who) {
        if (!listening || !uia.RaiseStructureChanged) return;
        UiaElement *e = new UiaElement(this, parentUid, -1);
        std::vector<int> ids;
        for (int one : who) {
            ids.push_back(3);      // UIA_AppendRuntimeId, as in `GetRuntimeId`
            ids.push_back(one);
        }
        uia.RaiseStructureChanged(e, kind, ids.empty() ? nullptr : ids.data(), (int)ids.size());
        e->Release();
    };

    // **The first pass writes the table down and says nothing.** Everything in it is new to a client
    // that has never been told -- and so is every element in it, which the per-widget test below has
    // always handled. This one is about the tree: nothing was added to a window whose whole tree has
    // just been written down for the first time.
    const bool seeded = uiaSeeded;
    uiaSeeded = true;

    for (const auto &kv : uiaNow) {
        auto before = uiaSeen.find(kv.first);
        if (before == uiaSeen.end()) continue;      // nobody has been told this one exists yet
        const UiaSeen &a = before->second, &b = kv.second;
        const int uid = kv.first;
        // **The tree, before the values.** A client holds elements, not values: what it needs to know
        // first is whether the page still has the ones it is holding. No property can say that -- an
        // element that arrived, one that left, and the same ones in another order are not about a
        // control at all -- which is why they are a second kind of event rather than more of the first.
        if (seeded && a.kids != b.kids) {
            std::vector<int> came, gone;
            for (int k : b.kids)
                if (std::find(a.kids.begin(), a.kids.end(), k) == a.kids.end()) came.push_back(k);
            for (int k : a.kids)
                if (std::find(b.kids.begin(), b.kids.end(), k) == b.kids.end()) gone.push_back(k);
            if (came.empty() && gone.empty()) {
                // Nothing arrived and nothing left, so the same children are in another order -- the
                // whole of what a reordered list changes, and worth saying rather than leaving to be
                // worked out from positions that were never asked for.
                raise(uid, StructureChangeType_ChildrenReordered, b.kids);
            } else {
                // **Out first and in second**, so a client following along never has two elements
                // claiming the same place: what left is gone before what arrived is there.
                if (!gone.empty()) raise(uid, StructureChangeType_ChildRemoved, gone);
                if (!came.empty()) raise(uid, StructureChangeType_ChildAdded, came);
            }
        }
        if (seeded && a.items != b.items) {
            // A list whose options were replaced is not a list with one option changed: every element
            // the client holds for it is the wrong one now, and there is no id that names a set that
            // replaced another. This is the event that says exactly that, and the only one that can.
            raise(uid, StructureChangeType_ChildrenInvalidated, {});
        }
        if (a.hasValue != b.hasValue || a.value != b.value) {
            VARIANT was = a.hasValue ? UiaVarText(a.value) : UiaVarNone();
            VARIANT now = b.hasValue ? UiaVarText(b.value) : UiaVarNone();
            tell(uid, -1, UIA_ValueValuePropertyId, was, now);
            VariantClear(&was);
            VariantClear(&now);
        }
        if (a.hasRange && b.hasRange && a.range != b.range) {
            VARIANT was = UiaVarReal(a.range);
            VARIANT now = UiaVarReal(b.range);
            tell(uid, -1, UIA_RangeValueValuePropertyId, was, now);
            VariantClear(&was);
            VariantClear(&now);
        }
        if (a.expanded >= 0 && b.expanded >= 0 && a.expanded != b.expanded) {
            VARIANT was = UiaVarInt(a.expanded ? ExpandCollapseState_Expanded
                                               : ExpandCollapseState_Collapsed);
            VARIANT now = UiaVarInt(b.expanded ? ExpandCollapseState_Expanded
                                               : ExpandCollapseState_Collapsed);
            tell(uid, -1, UIA_ExpandCollapseExpandCollapseStatePropertyId, was, now);
            VariantClear(&was);
            VariantClear(&now);
        }
        // A page being scrolled moves every frame, and a client that heard about each of those would
        // hear about nothing else: half a percent is less than a scroll bar can show.
        if (a.hasScroll && b.hasScroll && std::fabs(a.scroll - b.scroll) >= 0.5f) {
            VARIANT was = UiaVarReal(a.scroll);
            VARIANT now = UiaVarReal(b.scroll);
            tell(uid, -1, UIA_ScrollVerticalScrollPercentPropertyId, was, now);
            VariantClear(&was);
            VariantClear(&now);
        }
        const size_t count = a.chosen.size() < b.chosen.size() ? a.chosen.size() : b.chosen.size();
        bool moved = false;
        for (size_t i = 0; i < count; i++) {
            if (a.chosen[i] == b.chosen[i]) continue;
            VARIANT was = UiaVarBool(a.chosen[i] != 0);
            VARIANT now = UiaVarBool(b.chosen[i] != 0);
            tell(uid, (int)i, UIA_SelectionItemIsSelectedPropertyId, was, now);
            VariantClear(&was);
            VariantClear(&now);
            // The event for the arriving half of it: a client that reads "4 of 6, selected" off the
            // item's own properties wants to be told which item, and this is the one that says it.
            if (b.chosen[i]) shout(uid, (int)i, UIA_SelectionItem_ElementSelectedEventId);
            moved = true;
        }
        // And once for the set: which of them is chosen is not what it was, which is a sentence
        // about the container and not about either row.
        if (moved) shout(uid, -1, UIA_Selection_InvalidatedEventId);
    }
    uiaSeen.swap(uiaNow);
}

// Both are defined at the end of this header beside Post, and both are wanted here: the
// message a deferred call arrives on, and the call that takes back the ones that never did.
inline UINT InvokeMessage();
inline void DrainInvokes(HWND hwnd);

inline LRESULT CALLBACK Window::Proc(HWND h, UINT m, WPARAM wp, LPARAM lp) {
    Window *self = reinterpret_cast<Window *>(GetWindowLongPtrW(h, GWLP_USERDATA));
    if (m == WM_NCCREATE) {
        self = reinterpret_cast<Window *>(reinterpret_cast<CREATESTRUCTW *>(lp)->lpCreateParams);
        SetWindowLongPtrW(h, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
        self->hwnd = h;
    }
    if (!self) return DefWindowProcW(h, m, wp, lp);

    // Nothing a widget callback replaces is really freed until this message returns.
    // See `Surface::retired`.
    Surface::Dispatch frame(self);

    // The scale, for the two messages that convert their own coordinates: the wheel arrives in screen
    // pixels. Everything else uses `Surface::HandMessage`, which converts its own.
    const float s = self->scale();

    // A deferred call, from Post below. Compared rather than given a case label: a registered
    // message id is not a constant. Inside the dispatch opened above, so a callback that lays
    // the page out again is doing what a widget callback does.
    if (m == InvokeMessage()) {
        std::function<void()> *call = reinterpret_cast<std::function<void()> *>(wp);
        (*call)();
        delete call;
        return 0;
    }

    // **And what a popup over this window has taken.** Asked before anything below sees the message: what
    // it takes is the menu's, and what it only reads -- an activation, which it reacts to by closing -- is
    // left for this window to go on handling. See `Surface::onInput`.
    // Capture turns caption moves and releases into client messages. They still belong
    // to the caption even when a popup filters client input from the owner.
    const bool captionTracking = self->captionDown >= 0 &&
                                 (m == WM_MOUSEMOVE || m == WM_LBUTTONUP);
    if (!captionTracking && self->onInput && self->onInput(m, wp, lp)) return 0;

    if ((m >= WM_KEYFIRST && m <= WM_KEYLAST) || m == WM_HOTKEY) {
        if (Layer *layer = self->TopLayer()) {
            if (layer->ShortcutInput(m, wp, lp)) {
                self->Invalidate();
                return 0;
            }
        }
    }
    if (m == WM_HOTKEY) {
        auto found = self->shortcuts.find(static_cast<int>(wp));
        if (found != self->shortcuts.end()) {
            auto callback = found->second;
            callback();
            return 0;
        }
    }
    switch (m) {
    case WM_NCCALCSIZE: {
        // The whole window becomes client area, which is what lets the backdrop reach
        // the top of it. DefWindowProc is still asked first: it computes the left,
        // right and bottom insets, which have to stay or a maximised window hangs off
        // the screen and the resize borders stop working. Only the top is put back.
        if (!wp) break;
        NCCALCSIZE_PARAMS *ncc = reinterpret_cast<NCCALCSIZE_PARAMS *>(lp);
        const LONG top = ncc->rgrc[0].top;
        const LRESULT r = DefWindowProcW(h, m, wp, lp);
        if (r != 0) return r;
        ncc->rgrc[0].top = top;
        // Except when maximised: a maximised window's frame really does extend past
        // the work area by the border width, and keeping the top would put the caption
        // buttons under the edge of the screen.
        if (IsZoomed(h)) {
            const UINT d = dpiapi::ForWindow(h);
            ncc->rgrc[0].top += dpiapi::SystemMetric(SM_CYSIZEFRAME, d) +
                                dpiapi::SystemMetric(SM_CXPADDEDBORDER, d);
        }
        return 0;
    }
    case WM_NCHITTEST: {
        const POINT pt = { GET_X_LPARAM(lp), GET_Y_LPARAM(lp) };
        return self->CaptionHitTest(pt);
    }
    case WM_NCMOUSEMOVE: {
        int button;
        self->CaptionHitTest({ GET_X_LPARAM(lp), GET_Y_LPARAM(lp) }, &button);
        self->TrackCaptionHover(button);
        break;   // and on to DefWindowProc, which owns the caption's own behaviour
    }
    case WM_NCMOUSELEAVE:
        self->SetCaptionHot(-1);
        break;
    case WM_NCLBUTTONDBLCLK:
    case WM_NCLBUTTONDOWN: {
        int button;
        self->CaptionHitTest({ GET_X_LPARAM(lp), GET_Y_LPARAM(lp) }, &button);
        if (button < 0) break;
        // Track the release even when the pointer leaves the caption or the window.
        // DefWindowProc's own button loop would draw into the old non-client frame.
        self->SetCaptionHot(button);
        self->captionDown = button;
        SetCapture(h);
        self->Invalidate();
        return 0;
    }
    case WM_MOUSEMOVE:
        if (self->captionDown >= 0) {
            POINT pt = { GET_X_LPARAM(lp), GET_Y_LPARAM(lp) };
            ClientToScreen(h, &pt);
            int button;
            self->CaptionHitTest(pt, &button);
            self->SetCaptionHot(button);
            return 0;
        }
        self->SetCaptionHot(-1);
        self->HandMessage(h, m, wp, lp);
        return 0;
    case WM_LBUTTONUP:
    case WM_NCLBUTTONUP: {
        if (self->captionDown >= 0) {
            POINT pt = { GET_X_LPARAM(lp), GET_Y_LPARAM(lp) };
            if (m == WM_LBUTTONUP) ClientToScreen(h, &pt);
            int button;
            self->CaptionHitTest(pt, &button);
            const bool clicked = button == self->captionDown;
            const auto buttons = self->captionButtons;
            const bool compact = self->compactCaptionButtons;
            self->captionDown = -1;
            if (GetCapture() == h) ReleaseCapture();
            if (buttons != self->captionButtons || compact != self->compactCaptionButtons) return 0;
            self->TrackCaptionHover(button);
            self->Invalidate();
            if (clicked) self->ClickCaptionButton(button);
            return 0;
        }
        if (m == WM_LBUTTONUP) {
            self->HandMessage(h, m, wp, lp);
            return 0;
        }
        break;
    }
    case WM_ACTIVATE:
        self->active = LOWORD(wp) != WA_INACTIVE;
        // **And the caret goes with it.** A window that has just been activated takes its caret back, on
        // screen and at the start of a period; one that has lost the keyboard draws none at all -- which
        // its controls work out from `Active()` rather than being told. See `Surface::BlinkCaret`.
        if (self->active) self->WakeCaret();
        self->Invalidate();
        // Apply the deactivation policy to every control, including those inside a layer
        // that stays open. Alt+Tab moves no mouse, so clear hover here as well.
        //
        // The gesture in progress ends here too. Losing the capture has its own message
        // and usually arrives first, which is why CancelCapture is written to be harmless
        // a second time -- but a window can be deactivated while it still holds the
        // capture, and the button that was down then comes up over whatever took the
        // activation. See WM_CAPTURECHANGED.
        if (!self->active) {
            self->CancelCaptionPress();
            self->CancelCapture();
            if (self->content) self->DismissIn(self->content.get(), DismissReason::WindowDeactivated);
        }
        self->Invalidate();
        break;
    case WM_PAINT: {
        // The frame loop paints outside WM_PAINT while it is animating (see Window::Run),
        // directly after the Tick that moved everything. A paint here would be the second
        // one in the same frame, drawing the state from before that Tick -- and every mouse
        // message this window handles invalidates, so during a drag it is every frame, at
        // twice the drawing cost and half the frame rate.
        //
        // Unless Windows has the loop's turn in its own hands -- a drag of the border or the
        // caption -- in which case this is the only paint there is going to be, and it has
        // to happen or the window shows the size it had when the drag started.
        PAINTSTRUCT ps;
        BeginPaint(h, &ps);
        if (!self->animOn || self->inSizeMove || self->oleDragOver) self->Paint();
        EndPaint(h, &ps);
        return 0;
    }
    case WM_ENTERSIZEMOVE:
        // Windows is about to run a modal loop of its own for a drag of the border or of the
        // caption. This window's frame loop -- and the compositor clock it paces itself
        // with -- gets no turn again until that loop ends, so everything the loop does has
        // to happen from a message instead, and the only message that keeps arriving is a
        // timer. Without one the window repainted only when the mouse happened to move, the
        // controls caught up with the new size only when the drag was let go, and whatever
        // was animating -- an indeterminate bar, a page's glide -- stood still until then.
        self->inSizeMove = true;
        // A frame of the loop that cannot run, in the loop's own order: tick, then paint. No
        // Dispatch of its own -- the one at the top of Proc covers the whole message, which is
        // what a tick needs to be able to lay the page out.
        self->frameTimer.Start(self, 16, [self] {
            if (!self->inSizeMove) { self->frameTimer.Stop(); return; }
            self->Frame();
            self->Paint();
            ValidateRect(self->hwnd, nullptr);
        });
        return 0;
    case WM_EXITSIZEMOVE:
        self->inSizeMove = false;
        self->frameTimer.Stop();
        // And the clock is picked up again here, or the frame loop's first frame after the
        // drag carries the whole drag's worth of `dt` -- which the loop clamps to a tenth of
        // a second, but a tenth of a second of an animation in one step is a jump.
        QueryPerformanceCounter(&self->qpcLast);
        return 0;
    case WM_SIZE:
        if (wp == SIZE_RESTORED) self->MeasureFrame();
        self->Resize();
        self->layoutDirty = true;
        self->Invalidate();
        return 0;
    case WM_DPICHANGED: {
        self->dpi = HIWORD(wp);
        const RECT *r = reinterpret_cast<const RECT *>(lp);
        SetWindowPos(h, nullptr, r->left, r->top, r->right - r->left, r->bottom - r->top,
                     SWP_NOZORDER | SWP_NOACTIVATE);
        // After the move, because Resize reads the new client size and the bitmap
        // carries the DPI.
        self->Resize();
        self->layoutDirty = true;
        self->Invalidate();
        return 0;
    }
    case WM_SETTINGCHANGE:
        // The machine switched between light and dark while the window was open.
        // Windows announces it as a generic settings change with this string, which is
        // the only signal there is short of WinRT.
        if (lp && _wcsicmp(reinterpret_cast<const wchar_t *>(lp), L"ImmersiveColorSet") == 0)
            self->ReloadTheme();
        // And the animation switch, which arrives as its own action code with no string at
        // all -- so it is re-read whatever this message was for. Whatever was half way
        // somewhere is put on its target by the next frame, which is already running.
        RefreshAnimations();
        return 0;
    case WM_SETCURSOR:
        // **The cursor, answered by the tree for the client area and by Windows for the rest.** The
        // caption, the frame and the edges a drag resizes from are not the tree's, and Windows has the
        // cursors to go with them -- so this is the one message here whose answer is *asked* for rather
        // than taken, and `DefWindowProc` is what gets it when the tree has nothing to say. See the
        // `WM_SETCURSOR` case in `Surface::HandMessage`.
        if (self->HandMessage(h, m, wp, lp)) return 0;
        break;
    case WM_MBUTTONDOWN:
    case WM_MBUTTONUP:
    case WM_XBUTTONDOWN:
    case WM_XBUTTONUP:
        if (self->HandMessage(h, m, wp, lp))
            return (m == WM_XBUTTONDOWN || m == WM_XBUTTONUP) ? TRUE : 0;
        break;
    case WM_MOUSELEAVE:
    case WM_LBUTTONDOWN:
    case WM_RBUTTONDOWN:
    case WM_RBUTTONUP:
    // ---- a finger, and a pen ----------------------------------------------------------------------
    //
    // Handled rather than handed on, and that is the whole of how the promotion is stopped: Windows
    // delivers a touch as a pointer message first and only turns it into a mouse button if the window
    // *ignores* the pointer -- passes it to DefWindowProc. Answering 0 here is what makes one finger
    // one press instead of two. A pen never had a promotion to lose, and comes through the same door
    // because it is the same three things. See `Surface::HandMessage`, where all of it lives: a menu
    // answers a press exactly as this does.
    case WM_POINTERDOWN:
    case WM_POINTERUPDATE:
    case WM_POINTERUP:
    // **Not the end of a gesture**, whichever surface it arrives at: the system moves a pointer's
    // capture on its own account as soon as one is down, so answering it is what keeps a press alive.
    case WM_POINTERCAPTURECHANGED:
        self->HandMessage(h, m, wp, lp);
        return 0;
    case WM_CAPTURECHANGED:
    case WM_CANCELMODE:
        self->CancelCaptionPress();
        self->HandMessage(h, m, wp, lp);
        return 0;
    case WM_GETMINMAXINFO: {
        int mw = 0, mh = 0;
        self->MinSize(&mw, &mh);
        if (mw <= 0 && mh <= 0) break;
        // The minimum is a *window* size and MinSize speaks in client DIPs. The
        // difference is the frame this window keeps, as measured -- see MeasureFrame.
        MINMAXINFO *mmi = (MINMAXINFO *)lp;
        if (mw > 0) mmi->ptMinTrackSize.x = (LONG)(mw * self->scale()) + self->frameExtra.cx;
        if (mh > 0) mmi->ptMinTrackSize.y = (LONG)(mh * self->scale()) + self->frameExtra.cy;
        return 0;
    }
    case WM_MOUSEHWHEEL:
        if (self->HandMessage(h, m, wp, lp)) return 0;
        break;
    case WM_MOUSEWHEEL: {
        // Delivered in screen coordinates, unlike every other mouse message.
        POINT pt = { GET_X_LPARAM(lp), GET_Y_LPARAM(lp) };
        ScreenToClient(h, &pt);
        const float x = pt.x / s, y = pt.y / s;
        const float notches = (float)GET_WHEEL_DELTA_WPARAM(wp) / (float)WHEEL_DELTA;
        // The widget under the pointer first, and then each of the things it is inside of, in its
        // own space -- see Widget::OnWheel. The walk up is what lets a control in a scrolling
        // container turn the container: the innermost thing that wants the notch takes it, and a
        // control that has no use for one is not in the way of the thing around it.
        for (Widget *w = self->HitTest(x, y); w; w = w->parent) {
            const D2D1_POINT_2F at = self->LocalPoint(w, x, y);
            if (w->OnWheel(at.x, at.y, notches)) {
                self->Invalidate();
                return 0;
            }
        }
        // Then the layer on top, which is offered the notch whether or not the pointer was over it:
        // a flyout that is up is what a wheel over it is for, and the page under it is not the thing
        // being turned.
        if (Layer *top = self->TopLayer()) {
            const D2D1_POINT_2F at = self->LocalPoint(top, x, y);
            if (top->OnWheel(at.x, at.y, notches)) {
                self->Invalidate();
                return 0;
            }
        }
        return self->OnAppMessage(m, wp, MAKELPARAM(pt.x, pt.y)) ? 0 : DefWindowProcW(h, m, wp, lp);
    }
    case WM_GETDLGCODE:
        return DLGC_WANTALLKEYS | DLGC_WANTCHARS;
    case WM_CHAR:
    case WM_IME_CHAR: {
        // Both, because they arrive by different routes and a field that handles only
        // one is a field that works in English and not in Chinese. WM_CHAR carries
        // keyboard input and, on most IMEs, the committed result as well; WM_IME_CHAR
        // is what some of them send instead.
        const wchar_t ch = (wchar_t)wp;
        // **Where the caret was before the key.** A read-only field takes every typing key and refuses it,
        // so "the field took it" and "the caret moved" are two different questions -- and this is the one
        // the blink is about. See `CaretMoved`.
        D2D1_POINT_2F before = {};
        const bool hadCaret = self->focused && self->focused->CaretPoint(&before);
        if (self->focused && ch >= 0x20 && ch != 0x7F && self->focused->OnChar(ch)) {
            if (!hadCaret || self->CaretMoved(before)) self->WakeCaret();
            else self->Invalidate();
            return 0;
        }
        return 0;
    }
    case WM_IME_SETCONTEXT:
        // **The composition is drawn by this library rather than by the input method.** This bit is what
        // makes an IME show its own composition window: a box beside the caret, in the IME's font, with the
        // IME's own caret in it, placed by the IME's metrics rather than by this field's. With the bit gone
        // the IME still asks where the caret is and still shows its candidate list; what it stops doing is
        // drawing the pre-edit. See `TextBox::OnComposition` for the drawing and `WM_IME_COMPOSITION` for
        // where the string comes from.
        return DefWindowProcW(h, m, wp, lp & ~(LPARAM)ISC_SHOWUICOMPOSITIONWINDOW);
    case WM_IME_COMPOSITION: {
        // **An input method's text, read where alone it can be read.** The composition and the committed
        // string both arrive here, and the context they come out of belongs to this window's process and
        // thread.
        if (!self->focused) return DefWindowProcW(h, m, wp, lp);
        HIMC imc = ImmGetContext(h);
        if (!imc) return DefWindowProcW(h, m, wp, lp);
        bool moved = false;
        if (lp & GCS_COMPSTR) {
            // The whole pre-edit each time rather than what changed in it, which is what the IME answers
            // with: a field has nothing to reconcile.
            const int at = (int)ImmGetCompositionStringW(imc, GCS_CURSORPOS, nullptr, 0);
            self->focused->OnComposition(ImeString(imc, GCS_COMPSTR), at);
            moved = true;
        }
        if (lp & GCS_RESULTSTR) {
            // The committed text, fed to the field a character at a time through the same door a keystroke
            // uses, so that everything the field does with one -- the filter, a refusal, the length rules,
            // the undo step -- happens to a composition exactly as it happens to typing.
            const std::wstring taken = ImeString(imc, GCS_RESULTSTR);
            for (wchar_t ch : taken)
                if (ch >= 0x20 || ch == L'\t') self->focused->OnChar(ch);
            moved = true;
        }
        ImmReleaseContext(h, imc);
        if (moved) self->WakeCaret(); else self->Invalidate();
        return 0;
    }
    case WM_IME_ENDCOMPOSITION:
        // Nothing to commit and nothing to keep: the composition is over, whatever happened to it.
        if (self->focused) self->focused->OnComposition(std::wstring(), 0);
        return DefWindowProcW(h, m, wp, lp);
    case WM_IME_REQUEST:
        // **The IME asking where the caret is, which is how a TSF input method places its composition
        // window.** `IMR_QUERYCHARPOSITION` hands over an `IMECHARPOSITION` to fill in and wants TRUE
        // back; the other three ask the application to move the windows itself or to set the font that
        // will be drawn in, which is the same `ImmSet*` work `PlaceImeAtCaret` already does. The
        // reconversion requests are left unanswered -- a field that does not offer its text back for
        // reconversion is a field that says so by refusing, and returning FALSE is how it says it.
        switch (wp) {
        case IMR_QUERYCHARPOSITION:
            if (self->ImeCharPosition(reinterpret_cast<IMECHARPOSITION *>(lp))) return TRUE;
            break;
        case IMR_COMPOSITIONWINDOW:
        case IMR_CANDIDATEWINDOW:
        case IMR_COMPOSITIONFONT:
            self->PlaceImeAtCaret();
            return TRUE;
        default:
            break;
        }
        return DefWindowProcW(h, m, wp, lp);
    case WM_IME_STARTCOMPOSITION:
        // **Nothing here touches the caret.** The composition is drawn by this library rather than by the
        // input method -- see `WM_IME_SETCONTEXT` for the bit that stops the input method drawing its own,
        // and `TextBox::OnComposition` for the drawing -- and its committed text arrives as
        // `WM_IME_COMPOSITION`'s result string, which wakes the caret there. Waking the caret *here* --
        // which this did, briefly -- adds a call into the timer machinery in the middle of the IME's own
        // message, and buys a caret that is visible for a moment rather than blinking, which is not worth
        // it.
        self->PlaceImeAtCaret();
        return DefWindowProcW(h, m, wp, lp);
    case WM_KEYDOWN: {
        if (wp == VK_ESCAPE && self->localDrag) {
            self->CancelCapture();
            if (GetCapture() == h) ReleaseCapture();
            return 0;
        }
        // The same question as `WM_CHAR`'s: an arrow pressed against the end of the text is taken and moves
        // nothing, and a caret that restarted for it would be a caret that blinks to the keyboard rather
        // than to what the text did.
        D2D1_POINT_2F before = {};
        const bool hadCaret = self->focused && self->focused->CaretPoint(&before);
        if (self->focused && self->focused->OnKey(wp)) {
            if (!hadCaret || self->CaretMoved(before)) self->WakeCaret();
            else self->Invalidate();
            return 0;
        }
    }
        switch (wp) {
        case VK_TAB:
            self->MoveFocus((GetKeyState(VK_SHIFT) & 0x8000) ? -1 : 1);
            return 0;
        case VK_APPS:
        case VK_F10: {
            // **The keyboard's right-click**, under the control the keyboard is on: the Menu key, and
            // Shift+F10 which is the older half of the same pair. F10 on its own belongs to a menu bar,
            // and this library has none -- so it is left to whatever else wants it.
            if (wp == VK_F10 && !(GetKeyState(VK_SHIFT) & 0x8000)) break;
            Widget *menu = self->focused ? self->focused->MenuTarget() : nullptr;
            if (!menu) break;
            const RECT box = self->ScreenBox(menu);
            if (self->ContextMenu(menu, { box.left, box.bottom })) return 0;
            break;
        }
        case VK_SPACE:
            if (self->focused) { self->focused->OnActivate(); self->Invalidate(); }
            return 0;
        case VK_RETURN: {
            // Enter operates the focused control if it is one that can be operated,
            // and otherwise the page's default action. Without the first half, tabbing
            // to "Browse" and pressing Enter would press the page's default button. A
            // layer in between gets the turn before the page does: a dialog's default
            // button is the page's default action for as long as the dialog is up.
            Widget *operate = self->focused;
            if (!operate) {
                Layer *top = self->TopLayer();
                // Not if it is on its way out: Enter pressed again in the middle of a dismissal
                // would press a button that is already gone.
                operate = (top && !top->Leaving()) ? top->DefaultButton() : nullptr;
            }
            if (operate) operate->OnActivate();
            else         self->OnDefaultAction();
            self->Invalidate();
            return 0;
        }
        case VK_ESCAPE:
            // A layer first: Esc is how a dialog and a flyout are closed, and those say so with
            // `Layer::escape`. Below them there is only the page's own `OnCancel`, which does
            // nothing unless the page wrote something -- Esc is not a quit in this library, and a
            // page that wants it to be one writes `void OnCancel() override { Close(); }`.
            if (Layer *top = self->TopLayer()) {
                if (top->Escape()) {
                    self->Invalidate();
                    return 0;
                }
            }
            self->OnCancel();
            return 0;
        }
        return 0;
    case WM_GETOBJECT: {
        // UI Automation, and only while a client is actually listening: a screen reader is absent
        // in almost every run of a program built on this, and a provider tree built to answer
        // nobody is work on the UI thread for nothing. Anything else falls through to
        // DefWindowProc, which is where the MSAA half of the world's answer has always come from.
        const uiaapi::Api &uia = uiaapi::Get();
        if ((LONG)lp == UiaRootObjectId && uia.Ready() && uia.ClientsAreListening())
            return uia.ReturnRawElementProvider(h, wp, lp, self->UiaRoot());
        break;
    }
    case WM_TIMER:
        // A timer this window is running: see Timer, where the window's own and every control's
        // come from, and which knows whose id this is. By index, with the size asked again
        // each turn, because a callback can stop the timer it is running on.
        for (size_t i = 0; i < self->timers.size(); i++)
            if (self->timers[i]->Handle(wp)) return 0;
        // Anything else is a timer a page set for itself, which falls through to OnAppMessage,
        // which is where a page's messages are answered.
        break;
    case WM_ERASEBKGND:
        return 1;   // every pixel comes from the composition surface
    case WM_DESTROY:
        self->alive = false;
        self->EnableDropTarget(false);
        // Before it stops being a window: the deferred calls that never arrived are freed
        // here. See DrainInvokes.
        for (const auto &entry : self->shortcuts) UnregisterHotKey(h, entry.first);
        self->shortcuts.clear();
        DrainInvokes(h);
        // The device, the fonts and the Write factory are this window's own and go with it. The
        // tail of Run() does this for the windows that are still there when the loop ends, and that
        // is the *other* way out: a window closed while the app carries on is destroyed here and
        // nowhere else. Without this line every window a page opens and closes takes a D3D device,
        // a swap chain, a composition target and a font set with it, which is a window a page is
        // meant to be able to open and close all day.
        self->EndPump();
        self->OnClosed();
        // The app posts WM_QUIT itself, when the window that has just gone was the last one in
        // it. A window that is in no app is the whole program, as it was before there was one.
        if (self->app) self->app->Remove(*self);
        else           PostQuitMessage(0);
        return 0;
    }
    if (self->OnAppMessage(m, wp, lp)) return 0;
    return DefWindowProcW(h, m, wp, lp);
}

// Run `fn` on the thread that owns `w`, once the message being handled now is finished.
// Safe to call from any thread, which is the whole point of it.
//
// The envelope is a `std::function` on the heap, and who frees it is settled by the same
// thing that settles whether it runs: if the post fails -- the window is already gone -- the
// caller frees it and gets false back, and otherwise the window does, either when it runs it
// or, if it is destroyed first, in the drain. Windows discards a posted message when its
// window goes away, and the envelope would go with it.
//
// The `Window` has to outlive the call. A window made in `wWinMain` does: it is destroyed
// before `Run` returns, not after.
inline bool Post(Window *w, std::function<void()> fn) {
    if (!w || !w->hwnd) return false;
    auto *envelope = new std::function<void()>(std::move(fn));
    if (PostMessageW(w->hwnd, InvokeMessage(), reinterpret_cast<WPARAM>(envelope), 0))
        return true;
    delete envelope;
    return false;
}

namespace detail {
// **A call waiting to be run on a thread that is not the one it came in on.** Two owners -- the caller
// that is waiting, and the envelope the window will run -- and whoever lets go last frees it. The event
// goes with it, which is why neither side may touch the handle after its own `Release`.
struct Marshalled {
    std::function<void()> fn;
    HANDLE done = nullptr;
    std::atomic<int> owners{ 2 };
    void Release() {
        if (owners.fetch_sub(1, std::memory_order_acq_rel) == 1) {
            if (done) CloseHandle(done);
            delete this;
        }
    }
};
}  // namespace detail

// **A call brought to the thread that owns the surface, and waited for.**
//
// A UI Automation provider is not called on the thread that made the window: UIAutomationCore runs
// `Navigate` and the property reads on a thread it made itself, and only what a *client* asks for comes
// back marshalled. That is written down where it was measured -- see `get_ProviderOptions` and
// `UiaElement::OnFrame` -- and this is what that note does about it: the call runs on the frame thread
// and the caller waits for the answer, which is the behaviour the enumeration describes for an
// apartment-threaded provider and does not give to one handed over as a plain pointer.
//
// **What it must not become is a deadlock.** The envelope is an ordinary posted message, so a frame
// thread inside a modal loop of its own -- a dialog, a menu -- still runs it, because that loop pumps.
// A window destroyed instead of pumping drains its envelopes (see `DrainInvokes`), and that drain is
// what lets a waiting caller go rather than wait for a window that is no longer there. The timeout is
// the last line of that: an answer that never comes is dropped, not waited on forever.
inline bool Surface::InvokeSync(std::function<void()> fn) {
    if (OnUiThread()) { fn(); return true; }
    if (!hwnd) return false;
    auto *call = new detail::Marshalled{ std::move(fn), CreateEventW(nullptr, TRUE, FALSE, nullptr) };
    if (!call->done) { delete call; return false; }
    // The envelope holds one reference to the call and the caller holds the other. The envelope's own
    // destruction is what signals: after the call ran, or in the drain, whichever comes first.
    struct Signal {
        detail::Marshalled *call = nullptr;
        explicit Signal(detail::Marshalled *c) : call(c) {}
        Signal(const Signal &) = delete;
        Signal &operator=(const Signal &) = delete;
        ~Signal() {
            SetEvent(call->done);
            call->Release();
        }
    };
    // **The envelope owns the only reference to the signal**, and that is the whole of how this
    // returns: the message handler deletes the envelope once the call has run, its death is what sets
    // the event, and a `DrainInvokes` that deletes it instead sets the same event without a call. A
    // second copy held here would outlive the call and hold the event unsignalled until the timeout --
    // which is five seconds per provider call, and a client that gives up on the tree long before.
    auto *envelope = new std::function<void()>(
        [guard = std::make_shared<Signal>(call), call] { call->fn(); });
    if (!PostMessageW(hwnd, InvokeMessage(), reinterpret_cast<WPARAM>(envelope), 0)) {
        delete envelope;   // signals, and lets go of the envelope's half
        call->Release();   // and of the caller's
        return false;
    }
    const DWORD waited = WaitForSingleObject(call->done, 5000);
    call->Release();
    return waited == WAIT_OBJECT_0;
}

// A place to post from, one turn at a time.
//
// A worker with a hundred updates a second has one thing to tell the window -- that there is
// something new -- and asking it a hundred times is asking once and then doing nothing
// ninety-nine times. `pending` answers that question, and it belongs to the caller, so the
// coalescing costs no lock and the library stays as single-threaded as it was.
//
// What `fn` may therefore not do is *carry* a change: a call that is dropped is a change that
// is never reported. It reads the latest state instead, which is the shape a page wants
// anyway -- the state lives on the worker's side of the boundary and the page can only ever
// see a snapshot of it.
//
// The slot has to outlive everything posted through it.
struct PostSlot {
    std::atomic<bool> pending{ false };

    bool Post(Window *w, std::function<void()> fn) {
        bool expected = false;
        if (!pending.compare_exchange_strong(expected, true, std::memory_order_acq_rel))
            return false;
        const bool posted = micula::Post(w, [this, fn = std::move(fn)] {
            // Cleared before it runs, so a call made from inside one is not dropped.
            pending.store(false, std::memory_order_release);
            fn();
        });
        if (!posted) pending.store(false, std::memory_order_release);
        return posted;
    }
};

// The deferred calls that never arrived, freed as the window is destroyed -- while it is
// still a window, because that is when PeekMessage can still find what is queued for it.
// A `WM_NCDESTROY` drain would come too late: by then Windows has taken the messages away.
inline void DrainInvokes(HWND hwnd) {
    if (!hwnd) return;
    const UINT id = InvokeMessage();
    MSG msg;
    while (PeekMessageW(&msg, hwnd, id, id, PM_REMOVE))
        delete reinterpret_cast<std::function<void()> *>(msg.wParam);
}

// The message a deferred call arrives on.
//
// Registered rather than taken from the `WM_APP` range, which a page is free to use for its
// own messages: this id is unique for the whole system, so the two cannot collide, and there
// is no range for a page to remember to keep clear.
//
// Cached, because it is read on every poke at the message queue and registering is a call
// into the kernel. 0 -- the only way it fails -- is not a message anything can be posted as,
// so Post answers false rather than queueing something nothing will ever deliver.
inline UINT InvokeMessage() {
    static const UINT id = RegisterWindowMessageW(L"micula::Invoke");
    return id;
}

// Kept for its callers, and now it only has to wake the loop.
//
// There is nothing left to start: Run() asks `Animating() || AnimationWanted()` at the
// top of every turn, so a state change made anywhere is picked up by the next one. What
// it does still have to do is get the loop *to* its next turn -- if the loop is
// blocked in GetMessage, invalidating is what returns from it.
inline void StartAnimation(Surface *w) {
    if (w) w->Invalidate();
}

// The end of one window message. Nothing a widget callback was standing on is really
// freed until here; see `Surface::retired`.
inline Surface::Dispatch::~Dispatch() {
    if (--host->dispatchDepth == 0) host->retired.clear();
}

// Per-monitor v2, set from code as well as from the manifest.
//
// The manifest is what actually takes effect for a normally-launched program, and it
// is where this belongs. This call is the belt to those braces: it is what makes the
// window behave when the exe is started by something that supplies its own activation
// context -- an elevated launch through a shell extension, for one.
inline void EnablePerMonitorDpi() {
    dpiapi::EnablePerMonitorV2();
}

// ---------------------------------------------------------------- clipboard

// Both directions, for the one field that takes text. Small enough to live here and
// not worth a file: the alternative is every caller opening the clipboard by hand and
// one of them forgetting to close it, which locks it for every other program on the
// machine.
inline std::wstring ClipboardText(HWND owner) {
    if (!IsClipboardFormatAvailable(CF_UNICODETEXT) || !OpenClipboard(owner)) return L"";
    std::wstring out;
    if (HANDLE h = GetClipboardData(CF_UNICODETEXT)) {
        if (const wchar_t *p = (const wchar_t *)GlobalLock(h)) {
            out = p;
            GlobalUnlock(h);
        }
    }
    CloseClipboard();
    // Exactly what is there. What a *field* should keep of it is the field's decision --
    // see TextBox::Pasted.
    return out;
}

inline void SetClipboardText(HWND owner, const std::wstring &s) {
    if (!OpenClipboard(owner)) return;
    EmptyClipboard();
    const size_t bytes = (s.size() + 1) * sizeof(wchar_t);
    if (HGLOBAL h = GlobalAlloc(GMEM_MOVEABLE, bytes)) {
        if (void *p = GlobalLock(h)) {
            memcpy(p, s.c_str(), bytes);
            GlobalUnlock(h);
            SetClipboardData(CF_UNICODETEXT, h);
        }
    }
    CloseClipboard();
}

}  // namespace micula
