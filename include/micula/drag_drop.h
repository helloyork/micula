// Micula / drag_drop.h
#pragma once

#include "theme.h"

#include <ole2.h>
#include <shellapi.h>
#include <shlobj.h>
#include <wrl/client.h>

#include <atomic>
#include <algorithm>
#include <cstring>
#include <functional>
#include <map>
#include <new>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#if defined(_MSC_VER)
#pragma comment(lib, "ole32.lib")
#pragma comment(lib, "shell32.lib")
#endif

namespace micula {

enum class DropAction : DWORD {
    None = DROPEFFECT_NONE,
    Copy = DROPEFFECT_COPY,
    Move = DROPEFFECT_MOVE,
    Link = DROPEFFECT_LINK,
};

constexpr DropAction operator|(DropAction a, DropAction b) {
    return static_cast<DropAction>(static_cast<DWORD>(a) | static_cast<DWORD>(b));
}

constexpr bool AllowsDrop(DropAction actions, DropAction action) {
    return (action == DropAction::Copy || action == DropAction::Move || action == DropAction::Link)
        && (static_cast<DWORD>(actions) & static_cast<DWORD>(action)) != 0;
}

struct DragData {
    std::vector<std::wstring> files;
    std::optional<std::wstring> text;
    // Registered Windows format names, for example L"application/x-symlink-source".
    std::map<std::wstring, std::vector<unsigned char>> formats;
};

struct DragResult {
    DropAction action = DropAction::None;
    HRESULT status = DRAGDROP_S_CANCEL;
    // Shell targets may report an optimized move separately from the logical result.
    std::optional<DropAction> performedAction;
};

struct OleDrag {
    std::function<std::optional<DragData>()> prepare;
    std::function<void(const DragResult &)> onFinished;
    DropAction allowed = DropAction::Copy;
    DropAction preferred = DropAction::None;
    float threshold = 6.0f; // DIPs
};

namespace detail {

inline FORMATETC DragFormat(CLIPFORMAT id) {
    return { id, nullptr, DVASPECT_CONTENT, -1, TYMED_HGLOBAL };
}

inline CLIPFORMAT NamedDragFormat(const wchar_t *name) {
    return static_cast<CLIPFORMAT>(RegisterClipboardFormatW(name));
}

struct DragMedium {
    STGMEDIUM value = {};
    ~DragMedium() { ReleaseStgMedium(&value); }
};

struct DragMemoryLock {
    HGLOBAL handle;
    const void *bytes = GlobalLock(handle);
    ~DragMemoryLock() { if (bytes) GlobalUnlock(handle); }
};

template <class Interface>
struct DragComObject : Interface {
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID iid, void **out) override {
        if (!out) return E_POINTER;
        *out = nullptr;
        if (iid != __uuidof(IUnknown) && iid != __uuidof(Interface)) return E_NOINTERFACE;
        *out = static_cast<Interface *>(this);
        AddRef();
        return S_OK;
    }
    ULONG STDMETHODCALLTYPE AddRef() override { return ++refs; }
    ULONG STDMETHODCALLTYPE Release() override {
        const ULONG left = --refs;
        if (!left) delete this;
        return left;
    }
protected:
    virtual ~DragComObject() = default;
private:
    std::atomic<ULONG> refs{1};
};

inline HRESULT EnsureOleForDrag() {
    struct Apartment {
        HRESULT status = OleInitialize(nullptr);
        ~Apartment() { if (SUCCEEDED(status)) OleUninitialize(); }
    };
    thread_local Apartment apartment;
    return apartment.status;
}

}  // namespace detail

// A borrowed view valid during the event callback. Copy out any data needed later.
class DropDataView {
public:
    explicit DropDataView(IDataObject *object) : object_(object) {}

    bool HasFiles() const { return Has(CF_HDROP); }
    bool HasText() const { return Has(CF_UNICODETEXT); }
    bool HasFormat(const wchar_t *name) const { return Has(detail::NamedDragFormat(name)); }

    std::vector<std::wstring> Files() const {
        detail::DragMedium medium;
        if (!Get(CF_HDROP, medium)) return {};
        {
            // Check the packed list before passing it to the Shell parser.
            detail::DragMemoryLock lock{medium.value.hGlobal};
            const size_t size = GlobalSize(lock.handle);
            if (!lock.bytes || size < sizeof(DROPFILES)) return {};
            const auto &header = *static_cast<const DROPFILES *>(lock.bytes);
            if (header.pFiles < sizeof(DROPFILES) || header.pFiles >= size) return {};
            const auto *bytes = static_cast<const unsigned char *>(lock.bytes) + header.pFiles;
            const size_t remaining = size - header.pFiles;
            if (header.fWide) {
                if (header.pFiles % alignof(wchar_t)) return {};
                const auto *first = reinterpret_cast<const wchar_t *>(bytes);
                const auto *last = first + remaining / sizeof(wchar_t);
                if (std::adjacent_find(first, last, BothZero<wchar_t>) == last) return {};
            } else if (std::adjacent_find(bytes, bytes + remaining, BothZero<unsigned char>)
                       == bytes + remaining) return {};
        }
        const auto drop = reinterpret_cast<HDROP>(medium.value.hGlobal);
        const UINT count = DragQueryFileW(drop, 0xffffffffu, nullptr, 0);
        std::vector<std::wstring> paths;
        for (UINT i = 0; i < count; ++i) {
            const UINT len = DragQueryFileW(drop, i, nullptr, 0);
            if (!len) continue;
            std::wstring path(static_cast<size_t>(len) + 1, L'\0');
            if (DragQueryFileW(drop, i, path.data(), len + 1) != len) continue;
            path.resize(len);
            paths.push_back(std::move(path));
        }
        return paths;
    }

    std::optional<std::wstring> Text() const {
        detail::DragMedium medium;
        if (!Get(CF_UNICODETEXT, medium)) return {};
        detail::DragMemoryLock lock{medium.value.hGlobal};
        if (!lock.bytes) return {};
        const auto *text = static_cast<const wchar_t *>(lock.bytes);
        const size_t size = GlobalSize(lock.handle) / sizeof(wchar_t);
        const auto *end = std::find(text, text + size, L'\0');
        if (end == text + size) return {};
        return std::wstring(text, end);
    }

    std::optional<std::vector<unsigned char>> Format(const wchar_t *name) const {
        detail::DragMedium medium;
        if (!Get(detail::NamedDragFormat(name), medium)) return {};
        detail::DragMemoryLock lock{medium.value.hGlobal};
        if (!lock.bytes) return {};
        const auto *bytes = static_cast<const unsigned char *>(lock.bytes);
        return std::vector<unsigned char>(bytes, bytes + GlobalSize(lock.handle));
    }

    DropAction PreferredAction() const {
        detail::DragMedium medium;
        if (!Get(detail::NamedDragFormat(L"Preferred DropEffect"), medium)
            || GlobalSize(medium.value.hGlobal) < sizeof(DWORD)) return DropAction::None;
        detail::DragMemoryLock lock{medium.value.hGlobal};
        return lock.bytes ? static_cast<DropAction>(*static_cast<const DWORD *>(lock.bytes))
                          : DropAction::None;
    }
private:
    template<class Char>
    static bool BothZero(Char a, Char b) { return a == 0 && b == 0; }

    bool Has(CLIPFORMAT id) const {
        auto format = detail::DragFormat(id);
        return id && object_ && object_->QueryGetData(&format) == S_OK;
    }
    bool Get(CLIPFORMAT id, detail::DragMedium &medium) const {
        auto format = detail::DragFormat(id);
        return id && object_ && SUCCEEDED(object_->GetData(&format, &medium.value))
            && medium.value.tymed == TYMED_HGLOBAL && medium.value.hGlobal;
    }
    IDataObject *object_;
};

struct DropEvent {
    const DropDataView &data;
    // DIPs in the recipient's drawing space, the same convention as OnDrag.
    D2D1_POINT_2F position;
    DropAction allowed;
    DropAction proposed;
    DWORD keyState; // Win32 MK_* flags
};

struct DropHandler {
    std::function<bool(const DropEvent &, DropAction)> drop;
    std::function<DropAction(const DropEvent &)> chooseAction;
    std::function<void(bool)> hoverChanged;
};

namespace detail {

inline constexpr DropAction kDropActions = DropAction::Copy | DropAction::Move | DropAction::Link;

inline DropAction ProposedDrop(DropAction allowed, DropAction preferred, DWORD keys) {
    const bool ctrl = (keys & MK_CONTROL) != 0;
    const bool shift = (keys & MK_SHIFT) != 0;
    const auto requested = ctrl && shift ? DropAction::Link
        : ctrl ? DropAction::Copy : shift ? DropAction::Move : preferred;
    if (AllowsDrop(allowed, requested)) return requested;
    if (!ctrl && !shift)
        for (auto action : {DropAction::Copy, DropAction::Move, DropAction::Link})
            if (AllowsDrop(allowed, action)) return action;
    return DropAction::None;
}

class DragDataObject final : public DragComObject<IDataObject> {
public:
    DragDataObject(const DragData &data, DropAction preferred) {
        for (const auto &entry : data.formats) {
            const auto id = NamedDragFormat(entry.first.c_str());
            if (id && !entry.second.empty()) formats_[id] = entry.second;
        }
        if (data.text) {
            const auto &text = *data.text;
            Store(CF_UNICODETEXT, text.c_str(), (text.size() + 1) * sizeof(wchar_t));
        }
        std::wstring paths;
        for (const auto &file : data.files) {
            if (file.empty() || file.find(L'\0') != std::wstring::npos) continue;
            paths.append(file);
            paths.push_back(L'\0');
        }
        if (!paths.empty()) {
            const DROPFILES header{sizeof(DROPFILES), {}, FALSE, TRUE};
            auto &bytes = formats_[CF_HDROP];
            bytes.resize(sizeof(header) + (paths.size() + 1) * sizeof(wchar_t));
            std::memcpy(bytes.data(), &header, sizeof(header));
            std::memcpy(bytes.data() + sizeof(header), paths.c_str(),
                        (paths.size() + 1) * sizeof(wchar_t));
        }
        hasPayload = !formats_.empty();
        if (preferred != DropAction::None) {
            const DWORD effect = static_cast<DWORD>(preferred);
            Store(NamedDragFormat(L"Preferred DropEffect"), &effect, sizeof(effect));
        }
    }

    bool hasPayload = false;
    std::optional<DropAction> performed;
    std::optional<DropAction> logical;

    HRESULT STDMETHODCALLTYPE QueryGetData(FORMATETC *format) override {
        if (!format) return E_POINTER;
        if (format->dwAspect != DVASPECT_CONTENT) return DV_E_DVASPECT;
        if (format->lindex != -1) return DV_E_LINDEX;
        if (!(format->tymed & TYMED_HGLOBAL)) return DV_E_TYMED;
        return formats_.count(format->cfFormat) ? S_OK : DV_E_FORMATETC;
    }
    HRESULT STDMETHODCALLTYPE GetData(FORMATETC *format, STGMEDIUM *medium) override {
        if (!medium) return E_POINTER;
        *medium = {};
        const HRESULT status = QueryGetData(format);
        if (FAILED(status)) return status;
        const auto &bytes = formats_.at(format->cfFormat);
        HGLOBAL handle = GlobalAlloc(GMEM_MOVEABLE | GMEM_ZEROINIT, bytes.size());
        if (!handle) return E_OUTOFMEMORY;
        void *target = GlobalLock(handle);
        if (!target) { GlobalFree(handle); return E_OUTOFMEMORY; }
        std::memcpy(target, bytes.data(), bytes.size());
        GlobalUnlock(handle);
        medium->tymed = TYMED_HGLOBAL;
        medium->hGlobal = handle;
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE EnumFormatEtc(DWORD direction, IEnumFORMATETC **out) override {
        if (!out) return E_POINTER;
        *out = nullptr;
        if (direction != DATADIR_GET) return E_NOTIMPL;
        try {
            std::vector<FORMATETC> formats;
            for (const auto &entry : formats_) formats.push_back(DragFormat(entry.first));
            return SHCreateStdEnumFmtEtc(static_cast<UINT>(formats.size()), formats.data(), out);
        } catch (const std::bad_alloc &) {
            return E_OUTOFMEMORY;
        }
    }
    HRESULT STDMETHODCALLTYPE SetData(FORMATETC *format, STGMEDIUM *medium, BOOL release) override {
        if (!format || !medium) return E_POINTER;
        if (format->dwAspect != DVASPECT_CONTENT) return DV_E_DVASPECT;
        if (format->lindex != -1) return DV_E_LINDEX;
        if (!(format->tymed & TYMED_HGLOBAL) || medium->tymed != TYMED_HGLOBAL) return DV_E_TYMED;
        auto *effect = format->cfFormat == NamedDragFormat(L"Performed DropEffect") ? &performed
            : format->cfFormat == NamedDragFormat(L"Logical Performed DropEffect") ? &logical : nullptr;
        if (!effect || GlobalSize(medium->hGlobal) < sizeof(DWORD)) return DV_E_FORMATETC;
        {
            DragMemoryLock lock{medium->hGlobal};
            if (!lock.bytes) return DV_E_STGMEDIUM;
            *effect = static_cast<DropAction>(*static_cast<const DWORD *>(lock.bytes));
        }
        if (release) ReleaseStgMedium(medium);
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE GetDataHere(FORMATETC *, STGMEDIUM *) override { return E_NOTIMPL; }
    HRESULT STDMETHODCALLTYPE GetCanonicalFormatEtc(FORMATETC *, FORMATETC *out) override {
        if (!out) return E_POINTER;
        out->ptd = nullptr;
        return DATA_S_SAMEFORMATETC;
    }
    HRESULT STDMETHODCALLTYPE DAdvise(FORMATETC *, DWORD, IAdviseSink *, DWORD *) override {
        return OLE_E_ADVISENOTSUPPORTED;
    }
    HRESULT STDMETHODCALLTYPE DUnadvise(DWORD) override { return OLE_E_ADVISENOTSUPPORTED; }
    HRESULT STDMETHODCALLTYPE EnumDAdvise(IEnumSTATDATA **) override { return OLE_E_ADVISENOTSUPPORTED; }

private:
    void Store(CLIPFORMAT id, const void *data, size_t size) {
        if (!id) return;
        const auto *bytes = static_cast<const unsigned char *>(data);
        formats_[id].assign(bytes, bytes + size);
    }
    std::map<CLIPFORMAT, std::vector<unsigned char>> formats_;
};

class DragSource final : public DragComObject<IDropSource> {
public:
    HRESULT STDMETHODCALLTYPE QueryContinueDrag(BOOL escape, DWORD keys) override {
        if (escape) return DRAGDROP_S_CANCEL;
        return (keys & MK_LBUTTON) ? S_OK : DRAGDROP_S_DROP;
    }
    HRESULT STDMETHODCALLTYPE GiveFeedback(DWORD) override { return DRAGDROP_S_USEDEFAULTCURSORS; }
};

}  // namespace detail

// Start on the UI thread while the left mouse button is down. OLE runs a nested message loop.
inline DragResult StartDrag(const DragData &data, DropAction allowed = DropAction::Copy,
                            DropAction preferred = DropAction::None) {
    const DWORD mask = static_cast<DWORD>(allowed) & static_cast<DWORD>(detail::kDropActions);
    if (!mask || (preferred != DropAction::None && !AllowsDrop(allowed, preferred)))
        return {DropAction::None, E_INVALIDARG, {}};
    if (!(GetKeyState(VK_LBUTTON) & 0x8000)) return {};
    static thread_local bool dragging = false;
    if (dragging) return {DropAction::None, E_UNEXPECTED, {}};
    const HRESULT ole = detail::EnsureOleForDrag();
    if (FAILED(ole)) return {DropAction::None, ole, {}};

    try {
        Microsoft::WRL::ComPtr<detail::DragDataObject> object;
        object.Attach(new detail::DragDataObject(data, preferred));
        if (!object->hasPayload) return {DropAction::None, E_INVALIDARG, {}};
        Microsoft::WRL::ComPtr<IDropSource> source;
        source.Attach(new detail::DragSource);
        DWORD effect = DROPEFFECT_NONE;
        struct DragScope {
            bool &active;
            explicit DragScope(bool &flag) : active(flag) { active = true; }
            ~DragScope() { active = false; }
        } scope(dragging);
        const HRESULT status = DoDragDrop(object.Get(), source.Get(), mask, &effect);
        auto action = object->logical.value_or(static_cast<DropAction>(effect & mask));
        if (status != DRAGDROP_S_DROP || !AllowsDrop(allowed, action)) action = DropAction::None;
        return {action, status, object->performed};
    } catch (const std::bad_alloc &) {
        return {DropAction::None, E_OUTOFMEMORY, {}};
    }
}

}  // namespace micula
