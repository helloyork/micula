// Micula / theme.h
//
// The colours, the metrics and the font stack, resolved from the machine rather
// than chosen here.
//
// Micula draws its own controls -- see window.h for why -- and the moment you
// do that you own every decision Windows used to make for you. Getting one of them
// wrong is not a cosmetic problem: a hardcoded white background on a machine set to
// dark mode is the difference between "this looks like part of Windows" and "this
// looks like something that got in". So every value below is either read from the
// system or taken from Microsoft's own published Fluent tokens, and the ones that
// are guessed say so.
//
// Three things come from the machine:
//
//   the theme     HKCU ... \Themes\Personalize\AppsUseLightTheme. Not the *system*
//                 theme (SystemUsesLightTheme) -- that one is the taskbar and the
//                 Start menu; apps follow AppsUseLightTheme, and a machine with a
//                 light taskbar and dark apps is a combination people actually run.
//   the accent    HKCU ... \Explorer\Accent\AccentPalette, which is eight RGBA
//                 entries from light to dark. Windows does not use the same one in
//                 both themes: a light window uses a darker shade so text on it
//                 stays legible, a dark window a lighter one. Using the raw accent
//                 in both is the most common way a third-party window looks slightly
//                 wrong without anybody being able to say why.
//   the DPI       per-monitor, per-window, and it changes while the window is open.
//                 Everything here is in DIPs; window.h sets the render target's DPI
//                 so Direct2D does the scaling, which is the only way to keep layout
//                 code free of a scale factor multiplied in by hand in forty places.
//
// No dependency on uxtheme, none on WinRT, nothing outside the Windows SDK. A program
// built with /MT runs on a machine that has installed nothing yet.

#pragma once

#include "platform.h"

#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif

#include "glyphs.h"
#include "version.h"
#include <windows.h>

// Before <d2d1.h>, and that ordering is the whole of it.
//
// windows.h defines `DrawText` as a macro rewriting it to DrawTextA or DrawTextW, and
// d2d1.h declares `ID2D1RenderTarget::DrawText` with no guard against that. So the
// method's real name depends on whether UNICODE happened to be defined when d2d1.h
// was parsed -- an ANSI build gets `DrawTextA`, a Unicode one `DrawTextW`, and either
// way the error at the call site names a method that "is not a member", pointing at
// the wrong thing entirely.
//
// Undoing the macro here makes the method called DrawText in every configuration, so
// the call sites in window.h are correct rather than correct-by-coincidence. Nothing
// in Micula draws text with GDI; the Win32 function is still reachable by its real
// name, DrawTextW, which is what the macro existed to hide.
#undef DrawText

#include <d2d1.h>
#include <dwrite.h>
// Only `Font::FromFile` needs it -- a font set builder is how a file becomes a collection without the
// font being installed -- and the interfaces in it are asked for by name at runtime, so a machine
// without them answers an empty font rather than failing to start.
#include <dwrite_3.h>

#include <cmath>
#include <string>
#include <unordered_map>

#pragma comment(lib, "dwrite.lib")

namespace micula {

// ---------------------------------------------------------------- system state

// AppsUseLightTheme, defaulting to light.
//
// Absent means light: the value is written when somebody changes the setting, and a
// machine nobody has touched is light. Defaulting to dark on a missing value would
// give a fresh install of Windows a dark window, which is the wrong way round.
inline bool SystemUsesDarkTheme() {
    DWORD light = 1, size = sizeof(light);
    if (RegGetValueW(HKEY_CURRENT_USER,
                     L"Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize",
                     L"AppsUseLightTheme", RRF_RT_REG_DWORD, nullptr, &light, &size) != ERROR_SUCCESS)
        return false;
    return light == 0;
}

// Which theme a window paints in: the machine's answer, or this program's own. Three states for the
// same reason the animation switch has three, and the reason is not symmetry.
//
// `Surface::ReloadTheme` is called when Windows broadcasts `ImmersiveColorSet` -- which is exactly the
// moment somebody changes a colour setting -- and it rebuilds the palette. Without a mode there is
// nothing to tell "follow what the machine says" apart from "I have said dark, leave me alone", so
// a page whose only statement about its theme was `pal = MakePalette(true)` went light the first time
// a person opened the personalisation settings. The examples did exactly that until this existed.
enum class ThemeMode { Auto, Light, Dark };

namespace detail {
inline ThemeMode &ThemeSlot() {
    static ThemeMode mode = ThemeMode::Auto;
    return mode;
}
}  // namespace detail

// What the window should paint in, resolved. Cheap enough to ask wherever it is wanted --
// `ReloadTheme` is the only caller -- so unlike `Animations()` there is no cached answer to keep in
// step with anything, and asking it always tells the truth about the machine right now.
inline bool DarkTheme() {
    switch (detail::ThemeSlot()) {
    case ThemeMode::Light: return false;
    case ThemeMode::Dark:  return true;
    default:               return SystemUsesDarkTheme();
    }
}

// Say it. `Auto` follows the machine; the other two do not follow anything, including the machine.
//
// Set it before `Create` and the first palette the window builds is already this one -- which is
// what a command line argument wants. Set it while a window is up and call `ReloadTheme()` to put it
// into effect, which is what a settings page wants.
inline void Theme(ThemeMode mode) { detail::ThemeSlot() = mode; }
inline void ThemeAuto() { Theme(ThemeMode::Auto); }

// Which of the three it is in.
inline ThemeMode ThemeSetting() { return detail::ThemeSlot(); }

// The accent shade Windows itself would use on a surface of this theme.
//
// AccentPalette is 32 bytes: eight **RGBA** entries, [0] lightest through [7] darkest.
//
// RGBA is worth stating because the obvious guess is wrong. Everything else Windows
// stores a colour in around here is BGR -- COLORREF is, DWM\ColorizationColor is -- so
// this was read as BGRA, and the result was not a crash or a warning but a window whose
// every accented surface was the *red-blue mirror* of the machine's real accent. It
// looked deliberate. It was caught by sampling a screenshot: the title bar came out
// #9B4432 and the checkbox beside it #374699, which are the same three bytes in
// opposite orders. Cross-checked against the two values Windows keeps separately for
// the same colour -- Explorer\Accent\StartColorMenu and AccentColorMenu -- both of
// which decode to the palette entry when its bytes are read R, G, B.
// The system's own naming for them is AccentLight3, Light2, Light1, Accent, Dark1,
// Dark2, Dark3 and then a near-black. Windows 11's own controls use Dark1 (index 4)
// on a light surface and Light2 (index 1) on a dark one; taking index 3 in both --
// the "real" accent -- is what makes a hand-rolled window's buttons look one notch
// too saturated in dark mode and slightly too pale in light.
//
// Falls back to #0078D4, the Windows default accent, when the value is missing or
// the wrong size. Deliberately *not* to DwmGetColorizationColor: that returns the
// title-bar colour, which on a machine with "show accent on title bars" off is a
// neutral grey -- and a grey accent makes the primary button indistinguishable from
// the secondary one, which is the one distinction this window cannot afford to lose.
inline D2D1_COLOR_F SystemAccent(bool dark) {
    BYTE pal[32] = {};
    DWORD size = sizeof(pal);
    const int want = dark ? 1 : 4;
    if (RegGetValueW(HKEY_CURRENT_USER,
                     L"Software\\Microsoft\\Windows\\CurrentVersion\\Explorer\\Accent",
                     L"AccentPalette", RRF_RT_REG_BINARY, nullptr, pal, &size) == ERROR_SUCCESS &&
        size == sizeof(pal)) {
        const BYTE *e = pal + want * 4;   // RGBA
        return D2D1::ColorF(e[0] / 255.0f, e[1] / 255.0f, e[2] / 255.0f, 1.0f);
    }
    return D2D1::ColorF(0x0078D4);
}

// ---------------------------------------------------------------- the palette

// Fluent's own token names, because when one of these looks wrong the way to find out
// is to compare it against Microsoft's published table, and that table uses these
// names.
//
// **Most of these carry real alpha, and that is not decoration.** The window is drawn
// over Mica (see window.h), which is a material DWM samples from the wallpaper -- a
// card painted opaque white would punch a flat hole in it, which is exactly what a
// window looks like when somebody has bolted a Fluent palette onto an opaque surface.
// WinUI's own tokens are alpha over the backdrop and these are the same values:
// `CardBackgroundFillColorDefault` is white at 70% in light and white at 5.12% in
// dark, `ControlStrokeColorDefault` is black at 5.78% and white at 8.37%. Those
// percentages look arbitrary and are not -- they are Microsoft's, and matching them is
// the difference between "looks native" and "looks close".
//
// `windowBg` is the exception: it is opaque, and it is used only on a machine where
// the backdrop was refused (Windows 11 before 22H2). Everything else composites over
// whatever is behind it.
struct Palette {
    bool dark = false;

    D2D1_COLOR_F accent;
    D2D1_COLOR_F accentHover;
    D2D1_COLOR_F accentPressed;
    D2D1_COLOR_F accentText;      // what reads on top of `accent`
    // The same pair for a button that has been turned off. Windows keeps two tokens of its
    // own for it, and neither is the disabled *text* colour -- see where they are filled in.
    D2D1_COLOR_F accentDisabled;
    D2D1_COLOR_F accentTextDisabled;

    D2D1_COLOR_F windowBg;        // opaque fallback, used only when Mica was refused
    D2D1_COLOR_F layerBg;         // a large region of page over the backdrop
    D2D1_COLOR_F cardBg;          // a raised surface on the page
    D2D1_COLOR_F cardStroke;
    // A flyout is not a card. It is *over* the page rather than part of it, and Windows
    // gives it an opaque surface of its own -- acrylic, with a solid fallback -- plus a
    // heavier border. Painting one in the card's colour (white at 5% in dark, at 70% in
    // light) leaves it see-through, so the page's own text reads through the list of
    // options; that is what it looked like until somebody said so.
    D2D1_COLOR_F flyoutBg;
    D2D1_COLOR_F flyoutStroke;
    // A dialog's own contour, and heavier than a flyout's on purpose.
    //
    // Every elevation in Windows has a 1-DIP stroke -- see "Layering and elevation", where a dialog
    // is 128 and every rung of the table says stroke width 1 -- and Fluent's shadow system says why:
    // on Windows the *key* shadow, the sharp one that defines an object's edges, is replaced by a
    // stroke, and only the soft ambient part is left to the blur. So the contour is doing real work,
    // and the flyout's SurfaceStrokeColorFlyout at 5.78% is a line of 234 along a 249 panel: a
    // contour nobody can find. Sized here at Fluent's own secondary stroke, which is what a raised
    // surface's edge is allowed to be.
    D2D1_COLOR_F dialogStroke;
    D2D1_COLOR_F controlBg;       // button / input rest state
    D2D1_COLOR_F controlBgHover;
    D2D1_COLOR_F controlBgPressed;
    D2D1_COLOR_F controlBgInput;      // a text field with the caret in it
    D2D1_COLOR_F controlStroke;
    D2D1_COLOR_F controlStrokeBottom;  // the 1px darker bottom edge Fluent controls have
    D2D1_COLOR_F subtleHover;          // background a borderless button takes on hover
    // The step of the same family below it: what anything that hovers with `subtleHover` is filled
    // with while it is pressed -- a row of a list or a pane, a subtle button, a caption button. The
    // subtle fills are washes over the page rather than fills laid on another fill, which is why the
    // family matters: `controlBgPressed` is a wash of *white* in the light theme, and on a pane that
    // is nearly white it is nothing at all. See `MakePalette`.
    D2D1_COLOR_F subtlePressed;
    // A scroll bar's two colours, both named by WinUI's ScrollBar template: the thumb and
    // the arrows are ControlStrongFillColorDefault, and the track that comes up under
    // them is AcrylicInAppFillColorDefault. Acrylic is a composition effect this window
    // cannot draw, so that one is the brush's own FallbackColor -- what WinUI shows too
    // when transparency effects are off.
    D2D1_COLOR_F controlStrong;
    D2D1_COLOR_F acrylicInApp;

    D2D1_COLOR_F textPrimary;
    D2D1_COLOR_F textSecondary;
    D2D1_COLOR_F textDisabled;

    D2D1_COLOR_F ok;
    D2D1_COLOR_F warn;
    D2D1_COLOR_F bad;
    D2D1_COLOR_F okBg;
    D2D1_COLOR_F warnBg;
    D2D1_COLOR_F badBg;
};

inline D2D1_COLOR_F Rgb(UINT32 hex, float a = 1.0f) { return D2D1::ColorF(hex, a); }

// Nudge a colour towards white or black, for the hover and pressed states of the
// accent button. Windows generates those from the accent the same way rather than
// storing three separate values, and the palette only carries the one shade.
inline D2D1_COLOR_F Shade(const D2D1_COLOR_F &c, float towardsWhite) {
    const float t = towardsWhite;
    if (t >= 0)
        return D2D1::ColorF(c.r + (1.0f - c.r) * t, c.g + (1.0f - c.g) * t,
                            c.b + (1.0f - c.b) * t, c.a);
    return D2D1::ColorF(c.r * (1.0f + t), c.g * (1.0f + t), c.b * (1.0f + t), c.a);
}

// ---------------------------------------------------------------- animation

// Whether the library animates at all.
//
// Three states rather than a flag, because "the program decided" and "nobody decided" are
// different things and each has to survive the other: a command line that turns animations
// off must not be undone by Windows announcing a settings change, and the default has to be
// Windows' own answer rather than a constant.
//
// The system's answer is the one switch Windows has for this -- Settings > Accessibility >
// Visual effects > Animation effects, which is what WinRT reports as
// UISettings.AnimationsEnabled. There is no second setting for smooth scrolling: scrolling
// that is smooth *is* scrolling that is animated, and this is what it answers to. (The
// "smooth-scroll list boxes" checkbox in the same dialog is
// SPI_GETLISTBOXSMOOTHSCROLLING, the Win32 list box's own, and is not asked here.)
//
// Read once, and read again when Windows says a setting changed -- see Window::Proc.
enum class AnimationMode { Auto, On, Off };

namespace detail {
inline AnimationMode &ModeSlot() {
    static AnimationMode mode = AnimationMode::Auto;
    return mode;
}
inline bool SystemAnimates() {
    BOOL on = TRUE;
    SystemParametersInfoW(SPI_GETCLIENTAREAANIMATION, 0, &on, 0);
    return on != FALSE;
}
inline bool &ResolvedSlot() {
    static bool on = SystemAnimates();
    return on;
}
}  // namespace detail

// Does the library animate? What every follower in `motion` below asks, and what a page
// with an animation of its own should ask before starting it.
inline bool Animations() { return detail::ResolvedSlot(); }

// This program's answer, which the system setting does not override. Set it before the
// window is created: a value that is already half way somewhere is put on its target by the
// next frame rather than left where it stands.
inline void Animations(bool on) {
    detail::ModeSlot() = on ? AnimationMode::On : AnimationMode::Off;
    detail::ResolvedSlot() = on;
}

// Follow the system's setting, or say so explicitly.
inline void Animations(AnimationMode mode) {
    detail::ModeSlot() = mode;
    detail::ResolvedSlot() = mode == AnimationMode::On    ? true
                             : mode == AnimationMode::Off ? false
                                                          : detail::SystemAnimates();
}
inline void AnimationsAuto() { Animations(AnimationMode::Auto); }

// Which of the three it is in.
inline AnimationMode AnimationsSetting() { return detail::ModeSlot(); }

// Re-read the system's answer. Called by the window when the settings change, and harmless
// at any time; a program that has set its own answer is left alone.
inline void RefreshAnimations() {
    if (detail::ModeSlot() == AnimationMode::Auto)
        detail::ResolvedSlot() = detail::SystemAnimates();
}

// ---------------------------------------------------------------- motion

// Time, and what a control is allowed to do with it.
//
// **Everything here is Microsoft's published number, the same rule the palette above
// follows.** The first version of this was written from an impression of how Windows 11
// feels, and an impression is how a window ends up moving like something else: it
// cross-faded every state of every control, scaled buttons on press, and grew a text
// field's underline out of its centre -- which is Material Design's signature, not
// Fluent's. What WinUI actually does is narrower and is written down.
//
// Two mechanisms, because XAML has two and they behave differently:
//
//   **BrushTransition** -- a *linear* cross-fade of one brush into another over
//   ControlFasterAnimationDuration. This is what a Button's background does under the
//   pointer: `<ContentPresenter.BackgroundTransition><BrushTransition
//   Duration="0:0:0.083"/>`. Nothing else about the control moves -- the border and the
//   text are plain visual-state setters and change between two frames. `Ramp` below is
//   this, and the linearity is not an approximation: BrushTransition takes no easing.
//
//   **Storyboard** -- a duration and a KeySpline, for a control that is *going
//   somewhere*: the switch's knob, the expander's height, a flyout arriving, a page
//   arriving. `Track` below is this.
//
// Durations: WinUI's three published ThemeResources, in seconds.
// Easing: Fluent's own two curves, quoted as cubic-bezier from the design guidance --
// "Fast Out, Slow In" for anything entering or settling, "Slow Out, Fast In" for
// anything leaving. Both are extreme on purpose; that extremity is most of what makes
// Windows 11 feel quick rather than floaty.
//
// **Seconds, not frames**, and the clock is the compositor's -- see Window::Run. A
// per-tick increment (the toggle switch used to do `knob += 0.18f`) runs at whatever
// rate the message queue manages, which was measured at anything between 2 and 35 ms
// per frame.
namespace motion {

// WinUI: ControlFasterAnimationDuration, ControlFastAnimationDuration,
// ControlNormalAnimationDuration.
constexpr float kFaster = 0.083f;   // a pointer state crossing over
constexpr float kFast   = 0.167f;   // a control taking a new value
constexpr float kNormal = 0.250f;   // a page, a panel, a flyout

// cubic-bezier(0, 0, 0, 1) -- "Fast Out, Slow In", for anything arriving.
//
// Closed form rather than solved, because this particular curve has one: with both x
// control points at zero, x(s) = s^3, so s = cbrt(u), and y = 3s^2 - 2s^3 collapses to
// the line below. Half the duration covers 89% of the distance, which is what the
// guidance means by "extreme friction".
inline float Decel(float u) {
    if (u <= 0.0f) return 0.0f;
    if (u >= 1.0f) return 1.0f;
    const float s = std::cbrt(u);
    return s * s * (3.0f - 2.0f * s);
}

// cubic-bezier(1, 0, 1, 1) -- "Slow Out, Fast In", for anything leaving. The mirror of
// the above: x(s) = 3s - 3s^2 + s^3 has no useful inverse, and this identity is exact.
inline float Accel(float u) { return 1.0f - Decel(1.0f - u); }

// cubic-bezier(0.4, 0, 0.6, 1.0) -- "ease in and out", for something crossing from
// one end of its track to the other. It is the shape `KeySpline="0.4, 0.0, 0.6, 1.0"`
// draws in XAML, which is what WinUI's indeterminate progress bar travels on.
//
// Solved rather than closed-form, unlike the two above: with both control points
// live, x(s) = 0.4s^3 - 0.6s^2 + 1.2s is a cubic with no inverse worth writing down.
// Newton from a linear first guess, which is all this curve needs -- its slope is
// between 0.9 and 1.2 everywhere. The y(s) that falls out is smoothstep(s).
inline float InOut(float u) {
    if (u <= 0.0f) return 0.0f;
    if (u >= 1.0f) return 1.0f;
    float s = u;
    for (int i = 0; i < 3; i++)
        s -= (((0.4f * s - 0.6f) * s + 1.2f) * s - u) / ((1.2f * s - 1.2f) * s + 1.2f);
    return s * s * (3.0f - 2.0f * s);
}

// A brush crossing over: linear, at a fixed rate, reversible at any point.
//
// Returns true while it is still moving. Reversing mid-fade walks back at the same
// rate from wherever it got to, which is what BrushTransition does and is the reason
// this is a rate rather than a storyboard -- a pointer that crosses a control and
// leaves again has no "from" worth remembering.
//
// With animations off it is put on its target and answers false, which is how a control
// changes state between two frames.
inline bool Ramp(float *now, float want, float dt, float seconds) {
    if (!Animations()) { *now = want; return false; }
    if (*now == want) return false;
    const float step = dt / seconds;
    if (*now < want) *now = (*now + step > want) ? want : *now + step;
    else             *now = (*now - step < want) ? want : *now - step;
    return *now != want;
}

// A value that follows another one: exponential approach, no duration, retargetable while
// it runs.
//
// A follower rather than a curve each, for the same reason `Span` gives: the wheel and the
// scroll bar move their target several times inside one frame, and a curve restarted each
// time jumps to whichever target it was last pointed at, while a follower is continuous by
// construction.
//
// `lag` is the time constant and `snap` is how close counts as arrived -- a follower never
// quite arrives, and a window that animates for the rest of its life a thousandth of a DIP
// out is a window that never goes to sleep. Returns true while it is still moving. With
// animations off it is put on its target at once.
inline bool Follow(float &at, float to, float dt, float lag, float snap) {
    if (!Animations() || at == to) { at = to; return false; }
    at += (to - at) * (1.0f - std::exp(-dt / lag));
    if (std::fabs(to - at) < snap) at = to;
    return at != to;
}

// A value on its way somewhere: a start, a target, a duration and a curve. One
// Storyboard.
//
// Retargeting mid-flight restarts the curve from where the value actually is, which is
// what XAML does when a new Storyboard takes over a property -- and is why `from` is
// kept rather than assumed to be 0 or 1. Without it a switch flicked twice quickly
// jumps back to the far end before setting off.
struct Track {
    float value = 0.0f;          // what to draw
    float from = 0.0f, to = 0.0f;
    float t = 1.0f;              // progress through the duration, 0..1

    explicit Track(float at = 0.0f) : value(at), from(at), to(at) {}

    void To(float target) {
        if (target == to) return;
        from = value;
        to = target;
        t = 0.0f;
    }
    // Straight there, no animation. For a control being rebuilt with a new value by a
    // Layout() that is not the result of the person changing it -- a page being built
    // for the first time has nothing to animate from.
    void Set(float at) { value = from = to = at; t = 1.0f; }
    bool Moving() const { return t < 1.0f; }
    // Is there anything left to do to reach `target`? Either the storyboard is still
    // running, or **nobody has told it about this target yet** -- which is the state a
    // control is in between the click that changed it and the first frame after that,
    // and is exactly the moment the window is deciding whether to run frames at all.
    //
    // Asking only `Moving()` there is a deadlock with no symptom but a stuck control:
    // the loop sees nothing moving and goes to sleep, so `Tick` never runs, so `To` is
    // never called, so nothing ever moves. The drop-down closed with Escape stayed on
    // screen that way -- closed as far as every click was concerned, still drawn.
    bool Wants(float target) const { return t < 1.0f || to != target; }
    bool Step(float dt, float seconds, float (*ease)(float) = Decel) {
        // Animations off: the storyboard is not run, it is finished. A control that has just
        // been retargeted is already where it was going by the time it is painted.
        if (!Animations()) { t = 1.0f; value = to; return false; }
        if (t >= 1.0f) return false;
        t += dt / seconds;
        if (t >= 1.0f) { t = 1.0f; value = to; return false; }
        value = from + (to - from) * ease(t);
        return true;
    }
};

// A slot that a marker moves between, and the interval that stretches between where it has
// got to and where it is going.
//
// `lead` sets off and `trail` follows it, so `Lo()` and `Hi()` are the same slot at rest and
// a slot apart while it travels: whatever is drawn between them is one item wide when it
// lands and longer on the way. That is how Windows draws a selection moving between items --
// the segmented control's block, a navigation bar's accent, a list's indicator -- and it is
// what makes a step read as a move rather than as a jump between two frames.
//
// Two followers rather than a `Track`, and followers rather than a curve each: something
// aimed at a new slot several times inside one frame must not restart a curve every time,
// and a follower that is retargeted is continuous by construction. `slide` equal to `close`
// welds the two edges into one, which is what a marker that must not stretch wants.
struct Span {
    float lead = 0.0f, trail = 0.0f;   // in slots
    float to = 0.0f;                   // the slot both of them belong on
    float slide = 0.05f;               // seconds: time constant of the leading edge
    float close = 0.028f;              // and of the trailing edge, which follows it

    explicit Span(float at = 0.0f) : lead(at), trail(at), to(at) {}

    // The slot it belongs on. Aimed, not started: call it every frame, from `Tick`.
    void To(float at) { to = at; }
    // Straight there, no animation. For a control being built for the first time -- a
    // first layout has nothing to move from.
    void Set(float at) { lead = trail = to = at; }
    // Anything left to do to reach `at`? Either edge still moving, or nobody having told
    // it about this slot yet. Use this in `Animating()` and `AnimationWanted()`.
    bool Wants(float at) const { return lead != at || trail != lead; }
    bool Step(float dt) {
        // Animations off: both edges are put on the slot rather than sent to it.
        if (!Animations()) { lead = trail = to; return false; }
        if (!Wants(to)) return false;
        lead += (to - lead) * (1.0f - std::exp(-dt / slide));
        trail += (lead - trail) * (1.0f - std::exp(-dt / close));
        if (std::fabs(to - lead) < 0.002f) lead = to;
        if (std::fabs(lead - trail) < 0.002f) trail = lead;
        return true;
    }
    // The two edges, the lower one first.
    float Lo() const { return lead < trail ? lead : trail; }
    float Hi() const { return lead < trail ? trail : lead; }
};

}  // namespace motion

// Two colours mixed, for a control cross-fading between two of its states.
//
// Straight alpha, component by component, and here that is correct rather than
// approximate: every pair this is called with is one of Fluent's fill tokens and the
// next one up, which differ in *alpha over the same white or black*. Mixing them is
// mixing one colour's opacity, which is exactly what cross-fading it over the backdrop
// would have produced.
inline D2D1_COLOR_F Mix(const D2D1_COLOR_F &a, const D2D1_COLOR_F &b, float t) {
    if (t <= 0.0f) return a;
    if (t >= 1.0f) return b;
    return D2D1::ColorF(a.r + (b.r - a.r) * t, a.g + (b.g - a.g) * t,
                        a.b + (b.b - a.b) * t, a.a + (b.a - a.a) * t);
}

// The same colour, fainter. For fading one thing in or out where a layer would be the
// heavier answer -- a line of text, a badge, a knob.
inline D2D1_COLOR_F Fade(const D2D1_COLOR_F &c, float mul) {
    return D2D1::ColorF(c.r, c.g, c.b, c.a * mul);
}

// Two colours mixed across a *change of pigment*, for the one cross-fade in the platform
// whose two ends are not the same colour at two opacities.
//
// `Mix` is right when the pair differs only in alpha over the same white or black, and
// that is nearly every fill token. It is wrong when the two ends differ in RGB as well,
// because interpolating RGB and alpha independently puts saturated pigment under a low
// alpha halfway through, and the backdrop shows through it. Dark mode's field fill is
// exactly that pair: resting is white at 6% and focused is #1E1E1E at 70%. Straight
// interpolation gives #8F8F8F at 38% at t=0.5 -- a mid grey the page is 62% visible
// through, which composites *brighter* than either end and reads as a flash of white
// every time the field takes or loses the caret.
//
// So: weight each end by its own opacity, mix there, and divide the pigment back out by
// the alpha the blend ended up with. The result never leaves the range between the two
// ends, because it is what compositing both of them over one backdrop and then cross-
// fading *those* would have produced, without needing to know the backdrop.
inline D2D1_COLOR_F MixOver(const D2D1_COLOR_F &a, const D2D1_COLOR_F &b, float t) {
    if (t <= 0.0f) return a;
    if (t >= 1.0f) return b;

    const float wa = a.a * (1.0f - t);
    const float wb = b.a * t;
    const float sum = wa + wb;
    if (sum <= 0.0f) return D2D1::ColorF(0.0f, 0.0f, 0.0f, 0.0f);

    return D2D1::ColorF((a.r * wa + b.r * wb) / sum,
                        (a.g * wa + b.g * wb) / sum,
                        (a.b * wa + b.b * wb) / sum,
                        sum);
}

inline Palette MakePalette(bool dark) {
    Palette p;
    p.dark   = dark;
    p.accent = SystemAccent(dark);
    // Fluent moves the accent button *away* from the text colour on hover and back
    // towards it when pressed, which reads as lifting and then settling. In dark
    // mode the text on it is black, so the directions swap.
    p.accentHover   = Shade(p.accent, dark ? +0.08f : -0.10f);
    p.accentPressed = Shade(p.accent, dark ? -0.10f : -0.20f);
    // Black text on a dark-mode accent (which is a light shade), white on a
    // light-mode one (which is dark). This is what Windows does, and it is the whole
    // reason the two shades are picked apart above.
    p.accentText = dark ? Rgb(0x000000) : Rgb(0xFFFFFF);
    // **Off, the accent button is still the accent button.** It does not go to the standard
    // control's grey, which is what it did: Windows gives this pair its own two tokens, and
    // neither is the disabled text colour. The fill is the *page* turned inside out rather
    // than the accent -- 16% white in the dark theme, 22% black in the light -- and the label
    // is a shade of white on that, which the light theme leaves fully opaque. That is why a
    // disabled accent button reads as a flat grey box rather than as a washed-out one.
    p.accentDisabled     = dark ? Rgb(0xFFFFFF, 0.1569f)  // AccentFillColorDisabled, #28FFFFFF
                                : Rgb(0x000000, 0.2157f); // ... #37000000, the Light dictionary
    p.accentTextDisabled = dark ? Rgb(0xFFFFFF, 0.5294f)  // TextOnAccentFillColorDisabled, #87FFFFFF
                                : Rgb(0xFFFFFF, 1.0f);    // ... #FFFFFF, fully opaque in the light

    if (dark) {
        p.windowBg            = Rgb(0x202020);                 // SolidBackgroundFillColorBase
        p.layerBg             = Rgb(0x3A3A3A, 0.30f);          // LayerFillColorDefault
        p.cardBg              = Rgb(0xFFFFFF, 0.0512f);        // CardBackgroundFillColorDefault
        p.cardStroke          = Rgb(0x000000, 0.10f);          // CardStrokeColorDefault
        p.flyoutBg            = Rgb(0x2C2C2C);                 // SolidBackgroundFillColorTertiary
        p.flyoutStroke        = Rgb(0x000000, 0.20f);          // SurfaceStrokeColorFlyout
        p.dialogStroke        = Rgb(0x000000, 0.35f);          // ...Secondary, for a surface on a dim
        p.controlBg           = Rgb(0xFFFFFF, 0.0605f);        // ControlFillColorDefault
        p.controlBgHover      = Rgb(0xFFFFFF, 0.0837f);        // ...Secondary
        p.controlBgPressed    = Rgb(0xFFFFFF, 0.0326f);        // ...Tertiary
        p.controlBgInput      = Rgb(0x1E1E1E, 0.70f);          // ControlFillColorInputActive
        p.controlStroke       = Rgb(0xFFFFFF, 0.0837f);        // ControlStrokeColorDefault
        p.controlStrokeBottom = Rgb(0x000000, 0.14f);          // ...Secondary, the bottom edge
        p.subtleHover         = Rgb(0xFFFFFF, 0.0605f);        // SubtleFillColorSecondary
        p.subtlePressed       = Rgb(0xFFFFFF, 0.0403f);        // ...Tertiary, two thirds of it (#0A / #0F)
        p.controlStrong       = Rgb(0xFFFFFF, 0.5451f);        // ControlStrongFillColorDefault, #8B
        p.acrylicInApp        = Rgb(0x2C2C2C);                 // AcrylicInAppFillColorDefault's fallback
        p.textPrimary         = Rgb(0xFFFFFF);
        p.textSecondary       = Rgb(0xFFFFFF, 0.786f);         // TextFillColorSecondary
        p.textDisabled        = Rgb(0xFFFFFF, 0.3628f);        // TextFillColorDisabled
        p.ok                  = Rgb(0x6CCB5F);
        p.warn                = Rgb(0xFCE100);
        p.bad                 = Rgb(0xFF99A4);
        p.okBg                = Rgb(0x393D1B);
        p.warnBg              = Rgb(0x433519);
        p.badBg               = Rgb(0x442726);
    } else {
        p.windowBg            = Rgb(0xF3F3F3);
        p.layerBg             = Rgb(0xFFFFFF, 0.50f);
        p.cardBg              = Rgb(0xFFFFFF, 0.70f);
        p.cardStroke          = Rgb(0x000000, 0.0578f);
        p.flyoutBg            = Rgb(0xF9F9F9);                 // SolidBackgroundFillColorTertiary
        p.flyoutStroke        = Rgb(0x000000, 0.0578f);
        p.dialogStroke        = Rgb(0x000000, 0.16f);          // ControlStrokeColorSecondary
        p.controlBg           = Rgb(0xFFFFFF, 0.70f);
        p.controlBgHover      = Rgb(0xF9F9F9, 0.50f);
        p.controlBgPressed    = Rgb(0xF9F9F9, 0.30f);
        p.controlBgInput      = Rgb(0xFFFFFF, 1.00f);          // opaque, and Fluent's own
        p.controlStroke       = Rgb(0x000000, 0.0578f);
        p.controlStrokeBottom = Rgb(0x000000, 0.16f);
        p.subtleHover         = Rgb(0x000000, 0.0373f);
        p.subtlePressed       = Rgb(0x000000, 0.0249f);        // ...Tertiary, two thirds of it (#06 / #09)
        p.controlStrong       = Rgb(0x000000, 0.4471f);        // ControlStrongFillColorDefault, #72
        p.acrylicInApp        = Rgb(0xF9F9F9);                 // AcrylicInAppFillColorDefault's fallback
        p.textPrimary         = Rgb(0x000000, 0.8956f);        // TextFillColorPrimary
        p.textSecondary       = Rgb(0x000000, 0.6063f);
        p.textDisabled        = Rgb(0x000000, 0.3614f);
        p.ok                  = Rgb(0x0F7B0F);
        p.warn                = Rgb(0x9D5D00);
        p.bad                 = Rgb(0xC42B1C);
        p.okBg                = Rgb(0xDFF6DD);
        p.warnBg              = Rgb(0xFFF4CE);
        p.badBg               = Rgb(0xFDE7E9);
    }
    return p;
}

// ---------------------------------------------------------------- metrics

// Everything in DIPs. The render target is told the window's DPI, so these are the
// numbers that reach Direct2D unchanged and the scale factor appears exactly once,
// in window.h, rather than in every rectangle.
// ---- what the theme is, as opposed to what it is set to -----------------------------------------
//
// **The palette and the fonts are the process's, not a window's.** They used to be members of
// `Window`, which was right while a program had one window and is wrong now that a menu is a second
// one: a menu needs the same colours and the same text formats, and it must be able to have them
// without asking a window -- a menu can exist with no window to ask at all. What a *window* owns is
// its own surface, its own focus and its own client area; the look of it belongs to the program.
//
// Both are made once and shared from then on. `RefreshPalette` is what `Surface::ReloadTheme` calls
// after Windows says the colours changed -- the palette is a handful of colours and could be remade
// per call, but the *same* ones have to come back for every window, so there is one of them.
inline Palette &CurrentPalette() {
    static Palette pal = MakePalette(DarkTheme());
    return pal;
}
inline void RefreshPalette() { CurrentPalette() = MakePalette(DarkTheme()); }

namespace metric {
constexpr float kRadiusControl = 4.0f;
constexpr float kRadiusCard    = 8.0f;
// A label drawn beside an icon is raised by this much. `PARAGRAPH_ALIGNMENT_CENTER` centres a
// line of text by its line box, and a line box is not the ink: the ascender above the cap band
// is taller than the descender below the baseline, so the ink sits low in its own box -- by
// about 0.7 of a DIP at 14 DIP, and up to 1.7 for a label with a descender in it. An icon's
// ink is centred in its own em, so the two do not line up until the text is lifted. It is
// roughly (ascent - capHeight - descent) / 2 for the UI face, which is one DIP at every text
// size this library uses.
constexpr float kTextLift      = 1.0f;
constexpr float kControlH      = 32.0f;
constexpr float kButtonMinW    = 100.0f;
}  // namespace metric

// A panel's four corner radii in DIPs, in XAML's order: top-left, top-right, bottom-right,
// bottom-left. 0 is a square corner, any mixture is a shape, and the four may differ -- WinUI's
// content layer is one rounded corner and three square ones.
struct Corners {
    float r[4] = { 0.0f, 0.0f, 0.0f, 0.0f };
    constexpr Corners() = default;
    constexpr Corners(float tl, float tr, float br, float bl) : r{ tl, tr, br, bl } {}
};

// Which of a panel's four edges its border runs along. A corner is drawn when both of the edges
// meeting there are, so the common shape -- a border on the two sides a panel shows to the rest
// of the window and none on the two that are the window -- is still one unbroken line.
namespace edge {
constexpr unsigned kTop    = 1u;
constexpr unsigned kRight  = 2u;
constexpr unsigned kBottom = 4u;
constexpr unsigned kLeft   = 8u;
constexpr unsigned kAll    = 15u;
}  // namespace edge

// ---------------------------------------------------------------- typography

enum class TextAlign { Left, Center, Right };

// Segoe UI Variable is Windows 11's UI face and its two optical sizes are separate
// family names -- Display for anything large, Text for body copy. Asking for the
// wrong one is not fatal, it just looks slightly off at that size, which is the kind
// of thing nobody can name and everybody sees.
//
// The fallback is plain Segoe UI, for Windows 10, which has neither optical size. The
// check is made rather than assumed, because DirectWrite substitutes a missing family
// silently -- see HasFamily.
struct Fonts {
    IDWriteFactory *dw = nullptr;

    IDWriteTextFormat *title      = nullptr;   // 28 Display Semibold
    IDWriteTextFormat *subtitle   = nullptr;   // 20 Display Semibold
    IDWriteTextFormat *bodyStrong = nullptr;   // 14 Text Semibold
    IDWriteTextFormat *body       = nullptr;   // 14 Text
    IDWriteTextFormat *caption    = nullptr;   // 12 Text
    IDWriteTextFormat *mono       = nullptr;   // 12 Cascadia/Consolas -- paths, log lines
    IDWriteTextFormat *icon       = nullptr;   // 16 Segoe Fluent Icons
    IDWriteTextFormat *iconLarge  = nullptr;   // 28 of the same, for a page's one badge
    IDWriteTextFormat *iconSmall  = nullptr;   // 10, the size Windows draws a caption at
    IDWriteTextFormat *iconTiny   = nullptr;   // 8, a scroll bar's arrows (ScrollBarButtonArrowIconFontSize)

    // The width of a label, kept. A label does not get wider between one frame and the next, and
    // measuring one is a DirectWrite layout -- a heap block and a shaping pass over the string --
    // so a control that centres its label by measuring pays for the same answer every frame it is
    // drawn: a pane of forty rows asks forty times a frame, a page of buttons once per button.
    //
    // One map per format rather than one keyed by the format and the string together: that key
    // would be a `std::pair`, and a lookup that has to build one allocates the very thing this is
    // here to save. Ten small maps, and a string is only copied when an answer is added.
    //
    // Cleared by Create, which is where the formats are made again after the device was lost --
    // an answer in here belongs to the format object it was measured with, and that object is not
    // the same one afterwards. A DPI change does not come through here and does not need to: a
    // format's size is in DIPs and its width comes back in DIPs too.
    mutable std::unordered_map<std::wstring, float> widths[10];
    // How wide `s` wants to be in `fmt`, measured once per pair. A format that is not one of the
    // ten is measured and not kept: there is nowhere to keep it, and a page that makes its own is
    // better off paying per call than this header growing a general-purpose layout cache.
    float Measure(IDWriteTextFormat *fmt, const std::wstring &s) const;
    // How tall `s` would come out wrapped into `width`. `Measure` above answers a one-line layout,
    // which is the wrong question for a paragraph and the one a widget sizing itself before it has
    // been arranged has to ask instead. Not cached: a wrapping label is measured against a width
    // that changes with the window, so the answer is not a property of the string.
    float WrappedHeight(IDWriteTextFormat *fmt, const std::wstring &s, float width) const;

    // **Does the icon font on this machine actually draw this code point?** The one question no
    // list can answer: the font is not shipped with the program, so a glyph Fluent Icons added is
    // present on Windows 11 and absent on Windows 10 -- and absent from an older Fluent Icons too,
    // which is why this asks the font rather than the version.
    //
    // The icon font itself, not the fallback chain: an emoji answers false even though DirectWrite
    // would substitute Segoe UI Emoji for it in a run of text.
    //
    // Resolved on first use and kept, both the answer and the font it was asked of: the installed
    // font does not change while a window is open, and a page asking once per frame is the
    // ordinary case for a page that draws a connection indicator.
    bool HasGlyph(const Glyph &g) const;
    mutable IDWriteFont *iconFont = nullptr;
    mutable bool iconFontAsked = false;
    mutable std::unordered_map<UINT32, bool> glyphAnswers;

    bool Create(IDWriteFactory *factory);
    void Release();
};

inline IDWriteTextFormat *MakeFormat(IDWriteFactory *dw, const wchar_t *family,
                                     DWRITE_FONT_WEIGHT weight, float size,
                                     DWRITE_FONT_STYLE style = DWRITE_FONT_STYLE_NORMAL) {
    IDWriteTextFormat *f = nullptr;
    // The locale name is the empty string on purpose. DirectWrite uses it to pick
    // language-specific glyph forms, and a window may show Chinese or Japanese text on
    // a machine whose UI language is anything; asking for "en-us" here is how CJK text
    // gets the wrong regional variants of a handful of shared characters.
    if (FAILED(dw->CreateTextFormat(family, nullptr, weight, style,
                                    DWRITE_FONT_STRETCH_NORMAL, size, L"", &f)))
        return nullptr;
    f->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP);
    f->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
    return f;
}

// Does the machine actually have this family? CreateTextFormat succeeds for a name
// that does not exist -- DirectWrite substitutes at layout time and never says so --
// so the only way to know is to ask the system font collection.
inline bool HasFamily(IDWriteFactory *dw, const wchar_t *family) {
    IDWriteFontCollection *sys = nullptr;
    if (FAILED(dw->GetSystemFontCollection(&sys)) || !sys) return false;
    UINT32 index = 0; BOOL exists = FALSE;
    const HRESULT hr = sys->FindFamilyName(family, &index, &exists);
    sys->Release();
    return SUCCEEDED(hr) && exists;
}

inline bool Fonts::Create(IDWriteFactory *factory) {
    // The formats about to be replaced are what every width in here was measured with; see the
    // note over `widths`. Nothing measured against this factory is kept across a rebuild.
    for (auto &w : widths) w.clear();
    dw = factory;
    const wchar_t *display = HasFamily(dw, L"Segoe UI Variable Display")
                                 ? L"Segoe UI Variable Display" : L"Segoe UI";
    const wchar_t *text    = HasFamily(dw, L"Segoe UI Variable Text")
                                 ? L"Segoe UI Variable Text" : L"Segoe UI";
    const wchar_t *code    = HasFamily(dw, L"Cascadia Mono") ? L"Cascadia Mono" : L"Consolas";
    // Windows 11's icon font. Windows 10 has the older Segoe MDL2 Assets, and the
    // glyph *code points* Micula uses are in both -- the check is for the
    // machine that has neither, where a missing font would draw the private-use
    // code point as a box.
    const wchar_t *glyphs  = HasFamily(dw, L"Segoe Fluent Icons") ? L"Segoe Fluent Icons"
                           : HasFamily(dw, L"Segoe MDL2 Assets")  ? L"Segoe MDL2 Assets"
                                                                  : L"Segoe UI Symbol";

    title      = MakeFormat(dw, display, DWRITE_FONT_WEIGHT_SEMI_BOLD, 28.0f);
    subtitle   = MakeFormat(dw, display, DWRITE_FONT_WEIGHT_SEMI_BOLD, 20.0f);
    bodyStrong = MakeFormat(dw, text,    DWRITE_FONT_WEIGHT_SEMI_BOLD, 14.0f);
    body       = MakeFormat(dw, text,    DWRITE_FONT_WEIGHT_NORMAL,    14.0f);
    caption    = MakeFormat(dw, text,    DWRITE_FONT_WEIGHT_NORMAL,    12.0f);
    mono       = MakeFormat(dw, code,    DWRITE_FONT_WEIGHT_NORMAL,    12.0f);
    icon       = MakeFormat(dw, glyphs,  DWRITE_FONT_WEIGHT_NORMAL,    16.0f);
    // Separate from `title` rather than reused at a larger size: the icon glyphs live
    // in the private-use area, and a text face has nothing there. Drawing one with the
    // title format produces the substitution box instead of the icon.
    iconLarge  = MakeFormat(dw, glyphs,  DWRITE_FONT_WEIGHT_NORMAL,    28.0f);
    iconSmall  = MakeFormat(dw, glyphs,  DWRITE_FONT_WEIGHT_NORMAL,    10.0f);
    iconTiny   = MakeFormat(dw, glyphs,  DWRITE_FONT_WEIGHT_NORMAL,     8.0f);
    return title && subtitle && bodyStrong && body && caption && mono && icon &&
           iconLarge && iconSmall && iconTiny;
}

inline void Fonts::Release() {    IDWriteTextFormat *all[] = { title, subtitle, bodyStrong, body, caption, mono, icon,
                                 iconLarge, iconSmall, iconTiny };
    for (IDWriteTextFormat *f : all) if (f) f->Release();
    title = subtitle = bodyStrong = body = caption = mono = nullptr;
    icon = iconLarge = iconSmall = iconTiny = nullptr;
    if (iconFont) iconFont->Release();
    iconFont = nullptr;
    iconFontAsked = false;
    glyphAnswers.clear();
}

// Resolve the family the icon format asks for, once, and keep the font. A *format* is a request,
// and DirectWrite answers a request for a family that is not installed by substituting one without
// saying so -- so the font has to be looked up in the collection to be asked a real question.
//
// `HasCharacter` takes a code point, not a UTF-16 unit, so a glyph spelled as a surrogate pair is
// decoded first rather than truncated to its high half.
inline UINT32 GlyphCode(const Glyph &g) {
    if (g.empty()) return 0;
    const wchar_t *s = g.Code();
    UINT32 cp = static_cast<UINT32>(s[0]);
    if (cp >= 0xD800 && cp <= 0xDBFF && s[1] >= 0xDC00 && s[1] <= 0xDFFF)
        cp = 0x10000 + ((cp - 0xD800) << 10) + (static_cast<UINT32>(s[1]) - 0xDC00);
    return cp;
}

inline bool Fonts::HasGlyph(const Glyph &g) const {
    const UINT32 cp = GlyphCode(g);
    if (!cp) return false;
    const std::unordered_map<UINT32, bool>::const_iterator hit = glyphAnswers.find(cp);
    if (hit != glyphAnswers.end()) return hit->second;

    if (!iconFontAsked) {
        iconFontAsked = true;
        IDWriteFontCollection *sys = nullptr;
        if (icon && dw && SUCCEEDED(dw->GetSystemFontCollection(&sys)) && sys) {
            const UINT32 len = icon->GetFontFamilyNameLength();
            std::wstring family(len > 0 ? len + 1 : 0, L'\0');
            if (!family.empty() && SUCCEEDED(icon->GetFontFamilyName(&family[0], len + 1))) {
                UINT32 index = 0; BOOL exists = FALSE;
                if (SUCCEEDED(sys->FindFamilyName(family.c_str(), &index, &exists)) && exists) {
                    IDWriteFontFamily *found = nullptr;
                    if (SUCCEEDED(sys->GetFontFamily(index, &found)) && found) {
                        IDWriteFont *font = nullptr;
                        if (SUCCEEDED(found->GetFirstMatchingFont(DWRITE_FONT_WEIGHT_NORMAL,
                                                                  DWRITE_FONT_STRETCH_NORMAL,
                                                                  DWRITE_FONT_STYLE_NORMAL, &font)))
                            iconFont = font;   // owned from here, released by Release
                        found->Release();
                    }
                }
            }
            sys->Release();
        }
    }

    bool has = false;
    if (iconFont) {
        BOOL exists = FALSE;
        if (SUCCEEDED(iconFont->HasCharacter(cp, &exists))) has = exists != FALSE;
    }
    glyphAnswers[cp] = has;
    return has;
}

// **The fonts, made once for the life of the process.** A window closing does not release them: the
// next window -- or a menu, which may have no window at all -- would then have none. The DirectWrite
// factory they are made from lives here too, and is the same story.
//
// **Not tied to the device**, either. An `IDWriteTextFormat` is not a Direct2D object and does not
// depend on the D3D device or its swap chain, so the fonts outlive a device loss that the surface does
// not -- and they are deliberately not released by `Window::EndPump`, which is where a window hands
// back everything else it built.
inline Fonts &CurrentFonts() {
    static Fonts f;
    if (!f.dw) {
        IDWriteFactory *dw = nullptr;
        if (SUCCEEDED(DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED, __uuidof(IDWriteFactory),
                                          reinterpret_cast<IUnknown **>(&dw))))
            f.Create(dw);
    }
    return f;
}

// ---------------------------------------------------------------- what this machine can draw

// Whether the machine has the modern icon font at all. Windows 11 ships it; Windows 10 does not,
// unless somebody installed it from Microsoft's design resources -- and that machine draws these
// icons perfectly well, which is why the question is about the font and not about the version
// number.
inline bool HasFluentIcons() {
    const Fonts &f = CurrentFonts();
    return f.dw && HasFamily(f.dw, L"Segoe Fluent Icons");
}

// Whether the installed icon font draws this code point. This is the exact question, and the one
// `HasFluentIcons` only approximates: an older Fluent Icons is missing glyphs the newest release
// added, so a page that ships one of those still has to ask.
inline bool HasGlyph(Glyph g) { return CurrentFonts().HasGlyph(g); }

// **The macro a page writes its fallback with.** The font is not shipped with the program -- one
// built on Windows 11 runs on Windows 10, where the glyph is not there, and one built on Windows 10
// runs on Windows 11, where it is -- so this cannot be a preprocessor switch on the target OS. It
// is a call, spelled short so that the fallback reads as one line:
//
//     card->icon = MICULA_IS_WIN11 ? glyph::animated::Bars : glyph::kBug;
#define MICULA_IS_WIN11 (::micula::HasFluentIcons())

// ---------------------------------------------------------------- a font of your own

// **A text format you own a share of.** A page that wants a field, a run or a label in something other
// than the library's stack -- a monospace for a path, a face it ships with its own application -- makes
// one of these and hands it over, and what it handed over goes on living for as long as the thing that
// is drawing with it needs it. Two `Font`s naming the same format are two shares of it and the last one
// to go releases it, so copying one is ordinary copying rather than a transfer of ownership -- which is
// what makes a `std::vector<Run>` full of them safe to rebuild, and what lets a highlighter rebuild its
// formats when the theme changes without wondering who is still holding the old ones.
//
// **Empty is the library's own body font**, which is what everything uses when nobody said otherwise.
// Asking for the format to draw with therefore takes the font stack -- `TextFormat(fonts)` -- because a
// `Font` on its own cannot reach one: there is no global theme here, and a widget is drawn with the
// stack its window was built from.
struct Font {
    Font() = default;
    // An existing format, of which this takes a share. Not explicit on purpose: a share is what a
    // hand-made `IDWriteTextFormat` wants to become in the one place a page has one, and `Run` is
    // filled in by listing its parts.
    Font(IDWriteTextFormat *format) : format(format) { if (format) format->AddRef(); }
    Font(const Font &other) : format(other.format) { if (format) format->AddRef(); }
    Font(Font &&other) noexcept : format(other.format) { other.format = nullptr; }
    Font &operator=(const Font &other) {
        if (this != &other) {
            IDWriteTextFormat *incoming = other.format;
            if (incoming) incoming->AddRef();
            if (format) format->Release();
            format = incoming;
        }
        return *this;
    }
    Font &operator=(Font &&other) noexcept {
        if (this != &other) {
            if (format) format->Release();
            format = other.format;
            other.format = nullptr;
        }
        return *this;
    }
    ~Font() { if (format) format->Release(); }

    bool Empty() const { return format == nullptr; }
    IDWriteTextFormat *Get() const { return format; }
    // The one to draw with: this font, or the stack's own body font when this one is empty.
    IDWriteTextFormat *TextFormat(const Fonts &fonts) const { return format ? format : fonts.body; }

    // **A font by family name**, from the library's own DirectWrite factory. The size is in DIPs. A
    // family the machine has not got is not refused -- DirectWrite substitutes silently, which is what
    // `HasFamily` exists to see round -- and a family that has only one face answers with it, thickened
    // or slanted to whatever weight and slope were asked for. A font file of the application's own wants
    // `FromFile`: measured, a file registered with `AddFontResourceEx` is *not* visible to DirectWrite,
    // neither in the collection it made at startup nor in one rebuilt afterwards.
    static Font Make(const wchar_t *family, float size,
                     DWRITE_FONT_WEIGHT weight = DWRITE_FONT_WEIGHT_NORMAL, bool italic = false) {
        Fonts &fonts = CurrentFonts();
        if (!fonts.dw) return Font();
        return Owned(MakeFormat(fonts.dw, family, weight, size,
                                italic ? DWRITE_FONT_STYLE_ITALIC : DWRITE_FONT_STYLE_NORMAL));
    }

    // **A font out of a file, without installing it.** The file is opened, every face in it is put into
    // a font set, and the set becomes a collection that only this format knows about -- so a page may
    // ship a font with its application, or let somebody pick one, and the machine's own font list is not
    // touched. The family name that will find it again is read out of the file rather than asked for,
    // and the faces are matched by the weight and slope passed here.
    //
    // **Empty when it cannot be done**: a file that will not open, or a machine without DirectWrite 3
    // (Windows 10 15063), which is where a font set builder comes from -- the interfaces are asked for
    // by name, so this is a font that is missing rather than an application that will not start.
    static Font FromFile(const std::wstring &path, float size,
                         DWRITE_FONT_WEIGHT weight = DWRITE_FONT_WEIGHT_NORMAL, bool italic = false) {
        Fonts &fonts = CurrentFonts();
        if (!fonts.dw) return Font();
        IDWriteFactory *dw = fonts.dw;
        IDWriteFactory5 *five = nullptr;
        IDWriteFactory3 *three = nullptr;
        if (FAILED(dw->QueryInterface(__uuidof(IDWriteFactory5), reinterpret_cast<void **>(&five))) || !five)
            return Font();
        if (FAILED(five->QueryInterface(__uuidof(IDWriteFactory3), reinterpret_cast<void **>(&three))) ||
            !three) {
            five->Release();
            return Font();
        }
        IDWriteFontFile *file = nullptr;
        IDWriteFontSetBuilder *builder = nullptr;
        IDWriteFontSet *set = nullptr;
        IDWriteFontCollection1 *collection = nullptr;
        IDWriteTextFormat *format = nullptr;
        if (SUCCEEDED(dw->CreateFontFileReference(path.c_str(), nullptr, &file)) && file &&
            SUCCEEDED(three->CreateFontSetBuilder(&builder)) && builder) {
            // Every face in the file, not the first: one file may hold a regular, a bold and an italic,
            // and which of them answers is then the weight and slope asked for below.
            BOOL supported = FALSE;
            DWRITE_FONT_FILE_TYPE type = DWRITE_FONT_FILE_TYPE_UNKNOWN;
            DWRITE_FONT_FACE_TYPE faces = DWRITE_FONT_FACE_TYPE_UNKNOWN;
            UINT32 count = 0;
            if (SUCCEEDED(file->Analyze(&supported, &type, &faces, &count))) {
                for (UINT32 i = 0; i < count; i++) {
                    IDWriteFontFaceReference *face = nullptr;
                    // The path overload has the same name in both SDKs. MinGW calls the file
                    // overload CreateFontFaceReference_, unlike Microsoft's C++ header.
                    if (SUCCEEDED(three->CreateFontFaceReference(path.c_str(), nullptr, i,
                                                                 DWRITE_FONT_SIMULATIONS_NONE, &face)) &&
                        face) {
                        builder->AddFontFaceReference(face);
                        face->Release();
                    }
                }
            }
            if (SUCCEEDED(builder->CreateFontSet(&set)) && set)
                three->CreateFontCollectionFromFontSet(set, &collection);
        }
        if (collection) {
            std::wstring family;
            IDWriteFontFamily *first = nullptr;
            // Select the base overload explicitly; some SDKs hide it with the Family1 overload.
            if (SUCCEEDED(static_cast<IDWriteFontCollection *>(collection)->GetFontFamily(0, &first)) && first) {
                IDWriteLocalizedStrings *names = nullptr;
                if (SUCCEEDED(first->GetFamilyNames(&names)) && names) {
                    UINT32 index = 0;
                    BOOL exists = FALSE;
                    // The English name when the file carries one, and whatever it has when it does not:
                    // the name is handed back to DirectWrite to look the family up in this collection.
                    if (FAILED(names->FindLocaleName(L"en-us", &index, &exists)) || !exists) index = 0;
                    UINT32 len = 0;
                    if (SUCCEEDED(names->GetStringLength(index, &len)) && len) {
                        family.resize((size_t)len + 1, L'\0');
                        if (SUCCEEDED(names->GetString(index, &family[0], len + 1)))
                            family.resize(len);
                        else
                            family.clear();
                    }
                    names->Release();
                }
                first->Release();
            }
            if (!family.empty())
                dw->CreateTextFormat(family.c_str(), collection, weight,
                                     italic ? DWRITE_FONT_STYLE_ITALIC : DWRITE_FONT_STYLE_NORMAL,
                                     DWRITE_FONT_STRETCH_NORMAL, size, L"", &format);
        }
        // The format keeps the collection alive -- measured, a format made from one holds a reference to
        // it -- so the file, the set and the collection are all let go here and the font outlives them.
        if (format) {
            format->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP);
            format->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
        }
        if (collection) collection->Release();
        if (set) set->Release();
        if (builder) builder->Release();
        if (file) file->Release();
        three->Release();
        five->Release();
        return Owned(format);
    }

private:
    // Adopt a reference that is already ours -- what `CreateTextFormat` hands back.
    static Font Owned(IDWriteTextFormat *format) {
        Font f;
        f.format = format;
        return f;
    }
    IDWriteTextFormat *format = nullptr;
};

inline float Fonts::Measure(IDWriteTextFormat *fmt, const std::wstring &s) const {
    if (!dw || !fmt || s.empty()) return 0.0f;
    const IDWriteTextFormat *all[] = { title, subtitle, bodyStrong, body, caption, mono,
                                       icon, iconLarge, iconSmall, iconTiny };
    int slot = -1;
    for (int i = 0; i < 10; i++) if (all[i] == fmt) { slot = i; break; }
    if (slot >= 0) {
        const std::unordered_map<std::wstring, float>::const_iterator it = widths[slot].find(s);
        if (it != widths[slot].end()) return it->second;
    }
    IDWriteTextLayout *layout = nullptr;
    if (FAILED(dw->CreateTextLayout(s.c_str(), (UINT32)s.size(), fmt, 100000.0f, 100.0f,
                                    &layout)) || !layout)
        return 0.0f;
    DWRITE_TEXT_METRICS m = {};
    layout->GetMetrics(&m);
    layout->Release();
    if (slot < 0) return m.width;
    // A label that changes every frame -- a clock, a byte count, a path -- would add an entry
    // every time and look none of them up. There is no telling one of those from a label that has
    // merely not been seen yet, so the map is dropped whole when it gets silly: the next frame
    // measures its labels again, which is what it was doing anyway.
    if (widths[slot].size() > 256) widths[slot].clear();
    widths[slot].emplace(s, m.width);
    return m.width;
}

inline float Fonts::WrappedHeight(IDWriteTextFormat *fmt, const std::wstring &s,
                                  float width) const {
    if (!dw || !fmt || s.empty() || width <= 0.0f) return 0.0f;
    IDWriteTextLayout *layout = nullptr;
    if (FAILED(dw->CreateTextLayout(s.c_str(), (UINT32)s.size(), fmt, width, 100000.0f,
                                    &layout)) || !layout)
        return 0.0f;
    layout->SetWordWrapping(DWRITE_WORD_WRAPPING_WRAP);
    layout->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_NEAR);
    DWRITE_TEXT_METRICS m = {};
    layout->GetMetrics(&m);
    layout->Release();
    return m.height;
}

// Settings > Accessibility > Visual effects > "Always show scrollbars", which WinUI reads
// as UISettings.AutoHideScrollBars. HKCU\Control Panel\Accessibility\DynamicScrollbars:
// 0 is always show, 1 is hide. Absent means nobody changed it, which is hide.
inline bool SystemAutoHidesScrollBars() {
    DWORD v = 1, size = sizeof(v);
    if (RegGetValueW(HKEY_CURRENT_USER, L"Control Panel\\Accessibility", L"DynamicScrollbars",
                     RRF_RT_REG_DWORD, nullptr, &v, &size) != ERROR_SUCCESS)
        return true;
    return v != 0;
}

// How far one notch of the wheel moves something the user is scrolling. Windows calls the setting
// "lines", and a scroll bar in this library scrolls a *line* of its own: the wheel's own step is
// `SystemWheelLines() * rows` wherever a control has rows to count.
//
// Zero is the answer for WHEEL_PAGESCROLL, which is what a trackpad in a shell and a mouse with no
// wheel report: the setting means "a page at a time", and a page is a thing the caller knows the
// size of and this does not.
inline float SystemWheelLines() {
    UINT lines = 3;
    if (!SystemParametersInfoW(SPI_GETWHEELSCROLLLINES, 0, &lines, 0)) return 3.0f;
    if (lines == WHEEL_PAGESCROLL) return 0.0f;
    return (float)lines;
}

// The icon code points -- the ones the controls draw, and the ones a page wants -- are in
// glyphs.h, which is the one header of this library a page is expected to add to.

}  // namespace micula
