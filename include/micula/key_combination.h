#pragma once

#ifndef _WIN32
#error "Micula shortcut recording and global hotkeys are Windows-only; the Android backend does not support this header."
#else
#include <windows.h>
#include <string>
#include <cstdint>
#include <optional>
#include <vector>

namespace micula {

// Persist these two integers as (MOD_* flags, Windows virtual-key code).
struct KeyCombination {
    unsigned modifiers = 0;
    unsigned key = 0;

    static unsigned Modifier(unsigned vk) {
        switch (vk) {
        case VK_LWIN: case VK_RWIN: return MOD_WIN;
        case VK_CONTROL: case VK_LCONTROL: case VK_RCONTROL: return MOD_CONTROL;
        case VK_MENU: case VK_LMENU: case VK_RMENU: return MOD_ALT;
        case VK_SHIFT: case VK_LSHIFT: case VK_RSHIFT: return MOD_SHIFT;
        default: return 0;
        }
    }

    bool Valid() const {
        return !(modifiers & ~15u) && key > 0 && key < 255 && !Modifier(key);
    }

    // Low byte is the virtual key, next nibble contains the modifier flags.
    // Zero represents an unbound action.
    std::uint32_t Encode() const { return (modifiers << 8) | key; }
    static std::optional<KeyCombination> Decode(std::uint32_t code) {
        KeyCombination result{code >> 8, code & 255};
        if (code && !result.Valid()) return std::nullopt;
        return result;
    }

    std::vector<std::wstring> Labels() const {
        std::vector<std::wstring> labels;
        if (modifiers & MOD_WIN) labels.emplace_back(L"Win");
        if (modifiers & MOD_CONTROL) labels.emplace_back(L"Ctrl");
        if (modifiers & MOD_ALT) labels.emplace_back(L"Alt");
        if (modifiers & MOD_SHIFT) labels.emplace_back(L"Shift");
        if (key) {
            UINT scan = MapVirtualKeyW(key, MAPVK_VK_TO_VSC_EX);
            LONG bits = LONG(scan & 255) << 16;
            if ((scan >> 8) == 0xe0) bits |= 1 << 24;
            wchar_t name[96]{};
            if (GetKeyNameTextW(bits, name, 96)) labels.emplace_back(name);
            else labels.push_back(L"VK " + std::to_wstring(key));
        }
        return labels;
    }
};
}

#endif // _WIN32
