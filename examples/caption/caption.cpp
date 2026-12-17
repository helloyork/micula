#include <micula/card.h>
#include <micula/stack_layout.h>
#include <micula/toggle_switch.h>
#include <micula/window.h>

using namespace micula;

namespace {

struct CaptionDemo : Window {
    const wchar_t *ClassName() const override { return L"Micula.CaptionDemo"; }
    const wchar_t *Title() const override { return L"Micula - 标题栏演示"; }
    void MinSize(int *w, int *h) const override { *w = 460; *h = 235; }

    void Build() {
        auto buttons = DefaultCaptionButtons();
        buttons[1].visible = false;
        buttons.insert(buttons.begin(), {
            CaptionButtonRole::Custom, true, Glyph(L"\uE897"),
            [this] {
                MessageBoxW(hwnd,
                    L"问号按钮固定为 32 × 32 DIP，右侧留出 12 DIP 的可拖动间隙。"
                    L"其余按钮跟随「紧凑标题栏」开关。",
                    L"标题栏按钮", MB_OK);
            },
            false, CaptionButtonSize::Compact, 12.0f
        });
        buttons.insert(buttons.end() - 1, {
            { CaptionButtonRole::Custom, true, glyph::kPin, [this] { ToggleChecked(3); }, true },
            { CaptionButtonRole::Custom, true, glyph::kVolume, [this] { ToggleChecked(4); } },
        });
        SetCaptionButtons(std::move(buttons));

        SetLayout(new StackLayout());
        Add(new Card(L"点击标题栏中的图钉和扬声器",
                     L"两个按钮分别切换高亮，可以同时开启。"));
        Add(new Card(L"紧凑标题栏", L"切换按钮组宽度。左侧的问号始终是方形。"))
            ->Set(new ToggleSwitch(L"", CompactCaptionButtons(),
                                  [this](bool compact) { SetCompactCaptionButtons(compact); }));
        Add(new Card(L"动画"))->Set(new ToggleSwitch(L"", Animations(), [this](bool on) {
            Animations(on);
            Invalidate();
        }));
    }

    void ToggleChecked(size_t index) {
        auto buttons = CaptionButtons();
        buttons[index].checked = !buttons[index].checked;
        SetCaptionButtons(std::move(buttons));
    }
};

}  // namespace

int WINAPI wWinMain(HINSTANCE, HINSTANCE, wchar_t *, int) {
    CaptionDemo window;
    window.Build();
    return window.Create(540, 260, true, nullptr) ? window.Run() : 1;
}
