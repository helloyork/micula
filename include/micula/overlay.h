#pragma once

#include "platform.h"
#include "graphics.h"

#include <wrl/client.h>
#include <algorithm>
#include <cmath>

namespace micula {

// A transparent desktop layer owned by a window. Use on the owner's UI thread.
// The destination uses screen pixels; the draw callback uses overlay-local DIPs.
class Overlay {
public:
    Overlay() = default;
    Overlay(const Overlay &) = delete;
    Overlay &operator=(const Overlay &) = delete;
    ~Overlay() { Close(); }

    void Close() {
        if (hwnd_) DestroyWindow(hwnd_);
        hwnd_ = nullptr;
        brush_.Reset();
        interop_.Reset();
        if (context_) context_->SetTarget(nullptr);
        bitmap_.Reset();
        context_.Reset();
    }

    template<class Draw>
    bool Present(HWND owner, RECT destination, UINT dpi, float opacity, Draw &&draw) {
        SIZE size{destination.right - destination.left, destination.bottom - destination.top};
        if (!owner || size.cx <= 0 || size.cy <= 0 || !dpi || !std::isfinite(opacity)) {
            Close();
            return false;
        }
        if (hwnd_ && GetWindow(hwnd_, GW_OWNER) != owner) Close();
        if (!Prepare(owner, size, dpi)) {
            Close();
            return false;
        }
        context_->BeginDraw();
        context_->SetTransform(D2D1::Matrix3x2F::Identity());
        context_->Clear(D2D1::ColorF(0, 0, 0, 0));
        draw(*context_.Get(), *brush_.Get());
        HDC pixels = nullptr;
        BOOL updated = FALSE;
        if (SUCCEEDED(interop_->GetDC(D2D1_DC_INITIALIZE_MODE_COPY, &pixels))) {
            POINT location{destination.left, destination.top}, origin{};
            const auto alpha = static_cast<BYTE>(std::lround(255.0f * std::clamp(opacity, 0.0f, 1.0f)));
            BLENDFUNCTION blend{AC_SRC_OVER, 0, alpha, AC_SRC_ALPHA};
            updated = UpdateLayeredWindow(hwnd_, nullptr, &location, &size, pixels, &origin, 0, &blend, ULW_ALPHA);
            const RECT unchanged{};
            interop_->ReleaseDC(&unchanged);
        }
        if (FAILED(context_->EndDraw()) || !updated) {
            Close();
            return false;
        }
        if (!IsWindowVisible(hwnd_)) ShowWindow(hwnd_, SW_SHOWNOACTIVATE);
        return true;
    }

private:
    static LRESULT CALLBACK Proc(HWND window, UINT message, WPARAM wparam, LPARAM lparam) {
        if (message == WM_NCCREATE) {
            const auto *create = reinterpret_cast<const CREATESTRUCTW *>(lparam);
            SetWindowLongPtrW(window, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(create->lpCreateParams));
        }
        if (message == WM_NCDESTROY) {
            auto *self = reinterpret_cast<Overlay *>(GetWindowLongPtrW(window, GWLP_USERDATA));
            if (self) self->hwnd_ = nullptr;
        }
        if (message == WM_NCHITTEST) return HTTRANSPARENT;
        if (message == WM_MOUSEACTIVATE) return MA_NOACTIVATE;
        if (message == WM_DPICHANGED) return 0; // Present controls its pixel bounds and target DPI.
        return DefWindowProcW(window, message, wparam, lparam);
    }

    bool Prepare(HWND owner, SIZE size, UINT dpi) {
        if (!hwnd_) {
            constexpr auto name = L"MiculaDesktopOverlay";
            const auto module = GetModuleHandleW(nullptr);
            WNDCLASSW wc{};
            wc.hInstance = module;
            wc.lpfnWndProc = Proc;
            wc.lpszClassName = name;
            if (!RegisterClassW(&wc) && GetLastError() != ERROR_CLASS_ALREADY_EXISTS) return false;
            hwnd_ = CreateWindowExW(WS_EX_LAYERED | WS_EX_TRANSPARENT | WS_EX_NOACTIVATE |
                                    WS_EX_TOOLWINDOW | WS_EX_TOPMOST, name, L"", WS_POPUP,
                                    0, 0, 0, 0, owner, nullptr, module, this);
            if (!hwnd_) return false;
        }
        if (!context_) {
            const auto &graphics = Device();
            if (!graphics.Ready() ||
                FAILED(graphics.d2dDevice->CreateDeviceContext(D2D1_DEVICE_CONTEXT_OPTIONS_NONE, &context_)) ||
                FAILED(context_.As(&interop_)) ||
                FAILED(context_->CreateSolidColorBrush(D2D1::ColorF(0, 0, 0), &brush_))) return false;
            context_->SetTextAntialiasMode(D2D1_TEXT_ANTIALIAS_MODE_GRAYSCALE);
        }
        if (!bitmap_ || size.cx != size_.cx || size.cy != size_.cy || dpi != dpi_) {
            context_->SetTarget(nullptr);
            bitmap_.Reset();
            const auto properties = D2D1::BitmapProperties1(
                D2D1_BITMAP_OPTIONS_TARGET | D2D1_BITMAP_OPTIONS_GDI_COMPATIBLE,
                D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED),
                static_cast<float>(dpi), static_cast<float>(dpi));
            if (FAILED(context_->CreateBitmap(D2D1::SizeU(size.cx, size.cy), nullptr, 0, properties, &bitmap_)))
                return false;
            context_->SetTarget(bitmap_.Get());
            context_->SetDpi(static_cast<float>(dpi), static_cast<float>(dpi));
            size_ = size;
            dpi_ = dpi;
        }
        return true;
    }

    HWND hwnd_{};
    SIZE size_{};
    UINT dpi_{};
    Microsoft::WRL::ComPtr<ID2D1DeviceContext> context_;
    Microsoft::WRL::ComPtr<ID2D1GdiInteropRenderTarget> interop_;
    Microsoft::WRL::ComPtr<ID2D1SolidColorBrush> brush_;
    Microsoft::WRL::ComPtr<ID2D1Bitmap1> bitmap_;
};

} // namespace micula
