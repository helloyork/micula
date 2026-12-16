#include <micula/side_nav.h>
#include <micula/drop_down.h>
#include <micula/text_box.h>
#include <cstdio>
#include <cstdlib>

using namespace micula;
static void Require(bool ok, const char *message) {
    if (!ok) { std::fprintf(stderr, "FAIL: %s\n", message); std::exit(1); }
}

static void TestFlyoutDismissal() {
    Animations(true);
    Surface host;
    auto *root = new View();
    host.content.reset(root);
    root->host = &host;
    root->rect = Rect(0, 0, 300, 240);
    const auto deactivate = [&] {
        host.DismissIn(root, Surface::DismissReason::WindowDeactivated);
    };
    const auto addFlyout = [&] {
        auto *flyout = root->Add(new Flyout(Rect(16, 8, 180, 14)));
        flyout->rect = root->rect;
        flyout->Add(new View())->rect = Rect(16, 32, 180, 150);
        return flyout;
    };

    auto *menu = addFlyout();
    deactivate();
    Require(menu->Leaving(), "a default flyout must dismiss on deactivation during entrance");
    root->Remove(menu);

    struct LegacyEditor : Flyout {
        LegacyEditor() : Flyout({}) {}
        void Dismiss() override {}
    };
    auto *legacy = root->Add(new LegacyEditor());
    deactivate();
    Require(!legacy->Leaving(), "an unset policy must preserve a custom Dismiss override");
    root->Remove(legacy);

    menu = addFlyout();
    menu->dismissOnDeactivate = true;
    menu->lightDismiss = false;
    menu->arrive.Set(1);
    menu->OnPress(4, 4);
    host.DismissOthers(nullptr, 4, 4);
    Require(!menu->Leaving(), "both outside press paths must respect disabled light-dismiss");
    deactivate();
    Require(menu->Leaving(), "explicit deactivation must work with light-dismiss off");
    root->Remove(menu);

    for (const bool revert : {false, true}) {
        const std::wstring original = L"Original";
        auto *editor = addFlyout();
        editor->dismissOnDeactivate = false;
        auto *input = editor->panel->Add(new TextBox());
        input->SetText(original);
        input->onChange = [&](const std::wstring &text) { editor->lightDismiss = text == original; };
        const auto pressBackdrop = [&] {
            host.PressAt(4, 4, Surface::Hand::Mouse);
            host.ReleaseAt(Surface::Hand::Mouse);
        };

        Require(!editor->BackdropReady(), "flyout must start with its entrance in progress");
        pressBackdrop();
        Require(!editor->Leaving(), "backdrop must ignore presses during entrance");
        editor->arrive.Set(1);
        auto *dropdown = editor->panel->Add(new DropDown({L"One", L"Two"}, 0, [](int) {}));
        dropdown->rect = Rect(4, 50, 120, 26);
        dropdown->SetOpen(true);
        Require(dropdown->open, "nested dropdown must be open before deactivation");
        deactivate();
        Require(!dropdown->open, "deactivation must close a dropdown inside a persistent flyout");
        Require(!editor->Leaving() && input->text == original,
                "clean editor must survive deactivation");

        input->AccessibleSetValue(L"Draft");
        deactivate();
        pressBackdrop();
        Require(!editor->Leaving() && input->text == L"Draft",
                "dirty editor must keep its draft through deactivation and backdrop presses");
        if (revert) {
            input->AccessibleSetValue(original);
            pressBackdrop();
            Require(editor->Leaving(), "restoring the original text must restore backdrop dismissal");
        } else {
            Require(editor->Escape() && editor->Leaving(), "Esc must still dismiss a dirty editor");
        }
        root->Remove(editor);
    }
}

// No HWND or graphics device: use the real dispatch and animation state.
int main() {
    TestFlyoutDismissal();
    {
        int changes=0;
        DropDown dd({L"One",L"Two",L"Three"},1,[&](int){++changes;});
        ScrollView scroll;
        scroll.rect=Rect(0,0,200,100);scroll.extent=1000;
        dd.scroll=&scroll;
        DropDownList list(&dd);
        Require(list.OnWheel(0,0,-1) && dd.selected==2 && changes==1,
                "Windows popup wheel must advance the choice exactly once");
        Require(scroll.scroll==0, "Windows wheel must not become an independent list scroll");
        Require(list.OnWheel(0,0,-1) && dd.selected==2 && changes==1,
                "Windows popup must consume wheel at the last choice without wrapping");
        Require(list.OnWheel(0,0,1) && dd.selected==1 && changes==2,
                "Windows reverse wheel must restore the preceding choice");
        dd.enabled=false;scroll.ScrollTo(0,false);
        Require(list.OnWheel(0,0,-1) && scroll.scroll==0 && dd.selected==1 && changes==2,
                "disabled popup must consume without scrolling or changing selection");
        dd.scroll=nullptr;
    }
    for (auto hand : {Surface::Hand::Finger, Surface::Hand::Pen, Surface::Hand::Mouse}) {
        Surface host;
        host.content = std::make_unique<View>();
        host.content->host = &host;
        host.content->rect = Rect(0, 0, 500, 400);
        auto *pane = host.content->Add(new SideNav());
        pane->rect = Rect(0, 0, 184, 400);
        pane->style = PaneStyle::Toggle;
        pane->items = {{glyph::kHome, L"First"}, {glyph::kSettings, L"Second"}};
        pane->Tick(.05f);
        Widget::Item item;
        Require(pane->AccessibleItem(1, item), "second navigation row must exist");
        const float x = (item.box.left + item.box.right) / 2;
        const float y = (item.box.top + item.box.bottom) / 2;
        host.PressAt(x, y, hand);
        pane->Tick(.05f);
        Require(pane->pressed && pane->selected == 0, "press must precede selection");
        Require(pane->HotRow() == 1 && pane->hot[1] > 0 && pane->hot[0] == 0,
                "a navigation row must show its press without prior hover");
        host.ReleaseAt(hand);
        Require(!pane->pressed && pane->selected == 1, "release must select the pressed row");
        pane->Tick(.05f);
        pane->Tick(.05f);
        Require(pane->HotRow() == -1, "release must not leave a touch hover behind");

        // Hover and exit use the same retained tree as pointer input.
        host.pointerX = x; host.pointerY = y;
        host.HoverTo(pane);
        host.SendMove(host.content.get(), x, y, pane);
        pane->Tick(.05f);
        Require(pane->hover && pane->HotRow() == 1, "hover must highlight the row under the pointer");
        host.HoverTo(nullptr);
        pane->Tick(.05f); pane->Tick(.05f);
        Require(!pane->hover && pane->HotRow() == -1 && pane->hot[1] == 0,
                "hover exit must clear the row highlight");
    }
    for (const bool blur : {false, true}) {
        struct Edit : View {
            bool Focusable() const override { return true; }
            void OnBlur() override { ++commits; }
            int commits{};
        };
        for (auto hand : {Surface::Hand::Mouse, Surface::Hand::Finger}) {
            Surface host;
            host.content = std::make_unique<View>();
            host.content->host = &host;
            host.content->rect = Rect(0, 0, 300, 240);
            auto* flyout = host.content->Add(new Flyout(Rect(16, 8, 180, 14)));
            flyout->rect = host.content->rect;
            flyout->arrive.Set(1);
            flyout->blurOnBlankPress = blur;
            auto* panel = flyout->Add(new View());
            panel->rect = Rect(16, 32, 180, 150);
            auto* edit = panel->Add(new Edit());
            edit->rect = Rect(4, 4, 120, 26);
            host.SetFocusTo(edit);
            // Hit the non-focusable panel below its editor.
            host.PressAt(40, 124, hand);
            host.ReleaseAt(hand);
            Require((host.focused == nullptr) == blur && edit->commits == (blur ? 1 : 0),
                    "a blank layer press must follow that layer's focus policy");
            Require(!flyout->Leaving(), "pressing inside a form must not dismiss it");
        }
    }
    std::puts("PASS: navigation press before selection and hover/exit tree state");
}
