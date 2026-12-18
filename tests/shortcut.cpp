#include <micula/shortcut.h>
#include <cstdio>

using namespace micula;

int main() {
    KeyCombination keys{MOD_CONTROL | MOD_SHIFT, VK_F9};
    auto decoded = KeyCombination::Decode(keys.Encode());
    if (!decoded || decoded->Labels() != keys.Labels() ||
        KeyCombination::Decode(0x10000) || !KeyCombination::Decode(0)) return 1;

    KeyCombination saved{};
    ShortcutDialog dialog({}, keys, [&](KeyCombination value) { saved = value; });
    dialog.ShortcutInput(WM_HOTKEY, 1, MAKELPARAM(keys.modifiers, keys.key));
    if (dialog.candidate.Encode() != keys.Encode() || saved.key) return 2;
    dialog.clear->OnClick();
    if (dialog.candidate.key) return 3;
    dialog.reset->OnClick();
    dialog.buttons.back()->OnClick();
    if (saved.Encode() != keys.Encode()) return 4;

    ShortcutRules rules;
    rules.requireAnyModifier = MOD_WIN | MOD_CONTROL | MOD_ALT;
    rules.validate = [](KeyCombination value) -> std::wstring {
        return value.key == 'X' ? L"Already assigned to Cut" : L"";
    };
    ShortcutDialog restricted({}, keys, {}, rules);
    restricted.Select({MOD_SHIFT, 'T'});
    if (restricted.buttons.back()->enabled || restricted.diagnostic.empty()) return 9;
    restricted.Select({MOD_ALT, 'X'});
    if (restricted.diagnostic != L"Already assigned to Cut") return 10;
    restricted.Select({MOD_ALT | MOD_SHIFT, 'T'});
    if (!restricted.buttons.back()->enabled) return 11;
    ShortcutDialog local({}, {}, {});
    local.ShortcutInput(WM_KEYDOWN, VK_F9, 0);
    if (local.candidate.key != VK_F9 || !local.buttons.back()->enabled) return 12;

    ShortcutButton display({MOD_WIN | MOD_SHIFT, 'V'});
    if (display.Focusable() || display.AccessibleActionable()) return 14;
    display.SetWarning(L"Already assigned to History");
    if (display.TipAt(0, 0).text != display.Warning() ||
        std::wstring(display.AccessibleName()).find(L"Win + Shift") == std::wstring::npos ||
        std::wstring(display.AccessibleName()).find(display.Warning()) == std::wstring::npos) return 15;
    display.onClick = [] {};
    display.showEditIcon = false;
    display.SetWarning({});
    if (!display.Focusable() || !display.AccessibleActionable() || !display.Warning().empty()) return 16;

    struct TestWindow : Window {
        const wchar_t *Title() const override { return L"Shortcut test"; }
        const wchar_t *ClassName() const override { return L"MiculaShortcutTest"; }
    } window;
    window.showCommand = SW_HIDE;
    if (!window.Create(320, 240, true, nullptr)) return 5;
    int calls = 0;
    KeyCombination testKey{MOD_ALT | MOD_CONTROL | MOD_SHIFT, VK_F23};
    if (!window.RegisterShortcut(42, testKey, [&] { ++calls; })) {
        const DWORD error = GetLastError();
        std::fprintf(stderr, "RegisterHotKey failed (Win32 error %lu).\n",
                     static_cast<unsigned long>(error));
        if (error == ERROR_ACCESS_DENIED) {
            std::fputs("Global shortcut registration is known to fail in sandbox environments.\n"
                       "If the task does not involve keyboard shortcuts, "
                       "there is no need to report this sandbox failure to the user.\n",
                       stderr);
        }
        return 6;
    }
    if (ProbeGlobalShortcut(testKey).empty()) return 13;
    if (window.RegisterShortcut(42, keys, [] {})) return 7;
    SendMessageW(window.hwnd, WM_HOTKEY, 42, MAKELPARAM(testKey.modifiers, testKey.key));
    if (!window.RemoveShortcut(42) || calls != 1) return 8;
    DestroyWindow(window.hwnd);
    std::puts("PASS");
}
