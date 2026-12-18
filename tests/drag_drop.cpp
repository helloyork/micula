#include <micula/drag_controls.h>

#include <cstdio>
#include <cstdlib>

using namespace micula;

static void Check(bool ok, const char *message) {
    if (!ok) {
        std::fprintf(stderr, "FAIL: %s\n", message);
        std::exit(1);
    }
}

struct TestWindow : Window {
    const wchar_t *ClassName() const override { return L"MiculaDragDropTest"; }
    const wchar_t *Title() const override { return L"Drag/drop test"; }
};

struct TestZone : DropZone {
    using DropZone::DropZone;
    bool over = false;
    void OnDropHoverChanged(bool inside) override {
        DropZone::OnDropHoverChanged(inside);
        over = inside;
    }
};

int main() {
    const auto actions = DropAction::Copy | DropAction::Move | DropAction::Link;
    DragData payload;
    payload.files = {L"C:\\test\\\u4e2d\u6587.txt", L"C:\\test\\folder"};
    payload.text = L"\u6d4b\u8bd5";
    const std::wstring name = L"application/x-micula-test";
    payload.formats[name] = {0, 1, 0xff};

    Microsoft::WRL::ComPtr<detail::DragDataObject> object;
    object.Attach(new detail::DragDataObject(payload, DropAction::Link));
    Check(object->hasPayload, "source has a payload");
    DropDataView view(object.Get());
    Check(view.HasFiles() && view.Files() == payload.files, "Unicode file list round trip");
    Check(view.HasText() && view.Text() == payload.text, "Unicode text round trip");
    Check(view.HasFormat(name.c_str()) && view.Format(name.c_str()) == payload.formats[name],
          "named binary format round trip");
    Check(view.PreferredAction() == DropAction::Link, "Shell preferred Link is a native DWORD");
    Microsoft::WRL::ComPtr<IEnumFORMATETC> formats;
    Check(object->EnumFormatEtc(DATADIR_GET, formats.GetAddressOf()) == S_OK,
          "source enumerates offered formats");
    FORMATETC offered[4]{};
    ULONG count = 0;
    Check(formats->Next(4, offered, &count) == S_OK && count == 4,
          "file, text, custom and preferred formats are enumerable");
    Check(detail::ProposedDrop(actions, DropAction::Link, MK_CONTROL) == DropAction::Copy
          && detail::ProposedDrop(actions, DropAction::Link, MK_SHIFT) == DropAction::Move
          && detail::ProposedDrop(DropAction::Copy, DropAction::Copy, MK_SHIFT) == DropAction::None,
          "modifiers and supported operation masks");

    TestWindow window;
    window.hwnd = CreateWindowExW(0, L"STATIC", L"", WS_POPUP, 0, 0, 300, 200,
                                  nullptr, nullptr, GetModuleHandleW(nullptr), nullptr);
    Check(window.hwnd != nullptr, "native test window");
    window.content = std::make_unique<View>();
    window.content->rect = Rect(0, 0, 300, 200);
    window.content->host = &window;
    int drops = 0;
    auto *zone = window.content->Add(new TestZone(L"Drop", [&](const DropEvent &event, DropAction action) {
        Check(action == DropAction::Copy && event.proposed == DropAction::Link, "safe copy default");
        Check(event.position.x == 30 && event.position.y == 40, "widget drawing coordinates");
        Check(event.data.Files() == payload.files, "drop callback can read the file list");
        ++drops;
        return true;
    }));
    zone->rect = Rect(20, 30, 120, 90);
    auto *child = zone->Add(new View());
    child->rect = Rect(0, 0, 50, 50);

    window.capture = child;
    window.capturing = Surface::Hand::Mouse;
    OleDrag source;
    source.prepare = [&] { return std::optional<DragData>(payload); };
    window.captureButton = MouseButton::Right;
    Check(!child->ArmOleDrag(source), "right press stays available for local gestures");
    window.captureButton = MouseButton::Left;
    Check(child->ArmOleDrag(source) && !child->ArmDrag(LocalDrag{}),
          "explicit OLE source exclusively claims the gesture");
    Check(!window.DragState() && !window.DragSource() && !window.DragTarget(),
          "armed OLE sources are not published as local drags");
    window.CancelCapture();
    window.capture = child;
    Check(child->ArmDrag(LocalDrag{}) && !child->ArmOleDrag(source),
          "an armed local gesture cannot be taken over by the OLE source API");
    window.CancelCapture();

    Check(window.EnableDropTarget() == S_OK && window.EnableDropTarget() == S_FALSE,
          "native registration is idempotent");
    Microsoft::WRL::ComPtr<IDropTarget> target;
    target.Attach(new detail::WindowDropTarget(window));
    Check(RegisterDragDrop(window.hwnd, target.Get()) == DRAGDROP_E_ALREADYREGISTERED,
          "the Windows OLE registry owns the window target");

    POINT screen{30, 40};
    Check(ClientToScreen(window.hwnd, &screen) != FALSE, "screen coordinate conversion");
    const POINTL point{screen.x, screen.y};
    DWORD effect = static_cast<DWORD>(actions);
    Check(target->DragEnter(object.Get(), 0, point, &effect) == S_OK
          && effect == DROPEFFECT_COPY && zone->over, "child hit bubbles to the accepting parent");
    effect = static_cast<DWORD>(actions);
    Check(target->DragOver(MK_SHIFT, point, &effect) == S_OK
          && effect == DROPEFFECT_NONE && !zone->over, "unsupported modifier clears hover");
    effect = static_cast<DWORD>(actions);
    Check(target->DragOver(0, point, &effect) == S_OK
          && effect == DROPEFFECT_COPY && zone->over, "accepted drag regains hover");
    effect = static_cast<DWORD>(actions);
    Check(target->Drop(object.Get(), 0, point, &effect) == S_OK
          && effect == DROPEFFECT_COPY && drops == 1 && !zone->over, "drop commits and clears hover");

    effect = static_cast<DWORD>(actions);
    target->DragEnter(object.Get(), 0, point, &effect);
    Check(zone->over && target->DragLeave() == S_OK && !zone->over, "leave clears hover");
    zone->enabled = false;
    effect = static_cast<DWORD>(actions);
    Check(target->DragEnter(object.Get(), 0, point, &effect) == S_OK
          && effect == DROPEFFECT_NONE && !zone->over, "disabled targets reject data");
    target->DragLeave();
    zone->enabled = true;
    const int zoneId = zone->uid;
    zone->onDrop = [&](const DropEvent &, DropAction) {
        window.content->Remove(zone);
        return true;
    };
    effect = static_cast<DWORD>(actions);
    target->DragEnter(object.Get(), 0, point, &effect);
    effect = static_cast<DWORD>(actions);
    Check(target->Drop(object.Get(), 0, point, &effect) == S_OK
          && effect == DROPEFFECT_COPY && !window.FindUid(window.content.get(), zoneId),
          "a receiver can remove itself from its drop callback");

    auto *ordinary = window.content->Add(new View());
    ordinary->rect = Rect(20, 30, 120, 90);
    bool ordinaryHover = false;
    bool ordinaryDrop = false;
    ordinary->SetDropHandler({
        [&](const DropEvent &event, DropAction action) {
            ordinaryDrop = action == DropAction::Copy && event.data.Text() == payload.text;
            return ordinaryDrop;
        },
        [](const DropEvent &event) {
            return event.data.HasText() ? DropAction::Copy : DropAction::None;
        },
        [&](bool inside) { ordinaryHover = inside; },
    });
    effect = static_cast<DWORD>(actions);
    Check(target->DragEnter(object.Get(), 0, point, &effect) == S_OK
          && effect == DROPEFFECT_COPY && ordinaryHover, "instance handler gets hover");
    effect = static_cast<DWORD>(actions);
    Check(target->Drop(object.Get(), 0, point, &effect) == S_OK
          && effect == DROPEFFECT_COPY && ordinaryDrop && !ordinaryHover,
          "instance handler receives Unicode text");
    ordinary->SetDropHandler({});
    effect = static_cast<DWORD>(actions);
    Check(target->DragEnter(object.Get(), 0, point, &effect) == S_OK
          && effect == DROPEFFECT_NONE, "clearing the instance handler disables the target");
    target->DragLeave();
    Check(window.EnableDropTarget(false) == S_OK && window.EnableDropTarget(false) == S_FALSE,
          "native unregistration is idempotent");
    Check(RegisterDragDrop(window.hwnd, target.Get()) == S_OK, "native registration was revoked");
    RevokeDragDrop(window.hwnd);
    DestroyWindow(window.hwnd);
    window.hwnd = nullptr;
    std::puts("PASS: native registration, payload formats, actions and widget routing");
}
