#pragma once

// Public value types. On Windows these are aliases, so existing overrides and
// code using the Direct2D/DirectWrite spellings keep exactly the same signature.
#include <cstdint>
#include <chrono>
#include <string>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#undef DrawText
#include <d2d1.h>
#include <dwrite.h>
#include <uiautomationclient.h>
#endif

namespace micula {
enum class StrokePattern { Solid, Dash, Dot };

#ifdef _WIN32
using RectF = D2D1_RECT_F;
using PointF = D2D1_POINT_2F;
using SizeF = D2D1_SIZE_F;
using ColorF = D2D1_COLOR_F;
using TextFormat = IDWriteTextFormat;
using KeyCode = WPARAM;
#else
struct RectF { float left = 0, top = 0, right = 0, bottom = 0; };
struct PointF { float x = 0, y = 0; };
struct SizeF { float width = 0, height = 0; };
struct ColorF { float r = 0, g = 0, b = 0, a = 1; };
struct TextFormat {
    std::wstring family;
    std::wstring file;
    float size = 14;
    int weight = 400;
    bool italic = false;
};
using KeyCode = std::uintptr_t;

// Stable key values and semantic role IDs, independent of the native bridge.
// Retaining the established names keeps custom controls source-compatible.
inline constexpr KeyCode VK_BACK = 8, VK_TAB = 9, VK_RETURN = 13,
    VK_SHIFT = 16, VK_CONTROL = 17, VK_ESCAPE = 27, VK_SPACE = 32,
    VK_PRIOR = 33, VK_NEXT = 34, VK_END = 35, VK_HOME = 36,
    VK_LEFT = 37, VK_UP = 38, VK_RIGHT = 39, VK_DOWN = 40, VK_DELETE = 46;
inline constexpr int UIA_ButtonControlTypeId = 50000, UIA_CheckBoxControlTypeId = 50002,
    UIA_ComboBoxControlTypeId = 50003, UIA_EditControlTypeId = 50004,
    UIA_ListItemControlTypeId = 50007, UIA_ListControlTypeId = 50008,
    UIA_ProgressBarControlTypeId = 50012, UIA_RadioButtonControlTypeId = 50013, UIA_ScrollBarControlTypeId = 50014,
    UIA_SliderControlTypeId = 50015, UIA_TextControlTypeId = 50020,
    UIA_CustomControlTypeId = 50025, UIA_GroupControlTypeId = 50026,
    UIA_PaneControlTypeId = 50033;
#endif

inline PointF Point(float x, float y) { return {x, y}; }
inline SizeF Size(float w, float h) { return {w, h}; }
inline ColorF Rgba(float r, float g, float b, float a = 1) { return {r, g, b, a}; }
inline std::uint64_t TickMilliseconds() {
    return static_cast<std::uint64_t>(std::chrono::duration_cast<std::chrono::milliseconds>(
        std::chrono::steady_clock::now().time_since_epoch()).count());
}
#ifndef _WIN32
namespace platform {
// Scoped to the portable host's current input dispatch, never latched globally.
inline bool &InputShift() { static thread_local bool shift = false; return shift; }
}
#endif
inline bool KeyDown(KeyCode key) {
#ifdef _WIN32
    return (GetKeyState(static_cast<int>(key)) & 0x8000) != 0;
#else
    return key == VK_SHIFT && platform::InputShift();
#endif
}

#ifndef _WIN32
namespace platform {
// Filled by a host before building the first tree; Auto follows these values.
struct Settings {
    bool dark = false, animations = true, autoHideScrollBars = true;
    float wheelLines = 3;
    ColorF accent{0, 0.47f, 0.83f, 1};
};
inline Settings &SystemSettings() { static Settings s; return s; }
}
#endif
} // namespace micula
