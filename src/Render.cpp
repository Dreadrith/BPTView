#include "Viewer.h"
#include "Artwork.h"

#include <algorithm>
#include <cmath>
#include <d2d1_1.h>

using namespace D2D1;

static ComPtr<ID2D1HwndRenderTarget> MakeTarget(HWND window, D2D1_SIZE_U size, D2D1_RENDER_TARGET_TYPE type) {
    ComPtr<ID2D1Factory> factory;
    ComPtr<ID2D1HwndRenderTarget> target;
    if (SUCCEEDED(D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED, factory.GetAddressOf())))
        factory->CreateHwndRenderTarget(RenderTargetProperties(type),
                                        HwndRenderTargetProperties(window, size), &target);
    return target;
}

void Viewer::FinishRenderer() {
    quickStart = false;
    if (auto next = pendingRenderer.get()) {
        bitmap.Reset();
        brush.Reset();
        target = std::move(next);
        Resize();
    } else Repaint();
}

bool Viewer::InitText() {
    if (FAILED(DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED, __uuidof(IDWriteFactory),
                                   reinterpret_cast<IUnknown**>(text.GetAddressOf())))) return false;
    auto font = [this](ComPtr<IDWriteTextFormat>& format, DWRITE_FONT_WEIGHT weight, float size) {
        if (FAILED(text->CreateTextFormat(L"Segoe UI", nullptr, weight, DWRITE_FONT_STYLE_NORMAL,
                                          DWRITE_FONT_STRETCH_NORMAL, size, L"", &format))) return false;
        format->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_CENTER);
        format->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
        format->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP);
        return true;
    };
    return font(normal, DWRITE_FONT_WEIGHT_NORMAL, 14) && font(strong, DWRITE_FONT_WEIGHT_SEMI_BOLD, 14);
}

ID2D1Brush* Viewer::Ink(UINT32 color, float opacity) {
    brush->SetColor(ColorF(color, opacity));
    return brush.Get();
}

void Viewer::Label(Box box, const std::wstring& value, UINT32 color, bool bold) {
    target->DrawText(value.c_str(), UINT32(value.size()), bold ? strong.Get() : normal.Get(),
                     box, Ink(color), D2D1_DRAW_TEXT_OPTIONS_CLIP);
}

void Viewer::Paint() {
    if (!target) {
        auto size = SizeU(UINT32(std::round(width * dpi)), UINT32(std::round(height * dpi)));
        target = MakeTarget(window, size, quickStart ? D2D1_RENDER_TARGET_TYPE_SOFTWARE
                                                   : D2D1_RENDER_TARGET_TYPE_DEFAULT);
        if (!target) return;
        target->SetDpi(dpi * 96, dpi * 96);
    }
    if (!brush && FAILED(target->CreateSolidColorBrush(ColorF(0u), &brush))) {
        target.Reset();
        return;
    }
    // Decoding may have finished during target creation. Skip a stale loading screen.
    MSG message;
    if (!photo.pixels && PeekMessageW(&message, window, fileReady, fileReady, PM_NOREMOVE)) return;
    target->BeginDraw();
    target->Clear(ColorF(0x14161A));
    if (photo.pixels) {
        target->PushAxisAlignedClip(RectF(0, 0, width, ImageHeight()), D2D1_ANTIALIAS_MODE_ALIASED);
        DrawPhoto();
        if (view.cropping) DrawCrop();
        target->PopAxisAlignedClip();
        if (ShowBar()) DrawBar();
    } else if (worker.joinable()) {
        Label({0, height / 2 - 20, width, height / 2 + 20}, L"Opening photo…", 0xB6BEC9);
    } else {
        const float y = height / 2;
        DrawArtwork(target.Get(), {width / 2, y - 60});
        DrawButton(buttons.front());
        Label({0, y + 104, width, y + 134}, L"or drop a photo here", 0xA5ACB7);
    }
    if (FAILED(target->EndDraw())) {
        bitmap.Reset();
        brush.Reset();
        target.Reset();
        Repaint();
    }
    // Prepare hardware acceleration only after the first photo is on screen.
    if (quickStart && photo.pixels && target && !pendingRenderer.valid()) {
        pendingRenderer = Prepare(rendererReady, [hwnd = window, size = target->GetPixelSize()] {
            return MakeTarget(hwnd, size, D2D1_RENDER_TARGET_TYPE_DEFAULT);
        });
    }
}

void Viewer::UploadFrame() {
    if (!bitmap) return;
    const auto size = bitmap->GetPixelSize();
    UINT widthPx, heightPx, bytes, stride;
    photo.pixels->GetSize(&widthPx, &heightPx);
    ComPtr<IWICBitmapLock> lock;
    BYTE* data;
    if (size.width != widthPx || size.height != heightPx ||
        FAILED(photo.pixels->Lock(nullptr, WICBitmapLockRead, &lock)) ||
        FAILED(lock->GetStride(&stride)) || FAILED(lock->GetDataPointer(&bytes, &data)) ||
        FAILED(bitmap->CopyFromMemory(nullptr, data, stride))) bitmap.Reset();
}

void Viewer::DrawPhoto() {
    UINT w, h;
    photo.pixels->GetSize(&w, &h);
    if (!bitmap) {
        ComPtr<IWICBitmapSource> source = photo.pixels;
        const UINT limit = target->GetMaximumBitmapSize();
        if (std::max(w, h) > limit) {
            // The display texture has a hardware limit. Keep the source intact for saving.
            const float ratio = float(limit) / std::max(w, h);
            ComPtr<IWICImagingFactory> factory;
            ComPtr<IWICBitmapScaler> scaler;
            if (SUCCEEDED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER,
                                           IID_PPV_ARGS(&factory))) &&
                SUCCEEDED(factory->CreateBitmapScaler(&scaler)) &&
                SUCCEEDED(scaler->Initialize(source.Get(), std::max(1u, UINT(w * ratio)),
                                             std::max(1u, UINT(h * ratio)), WICBitmapInterpolationModeFant)))
                source = scaler;
        }
        const auto properties = BitmapProperties(PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM,
                                                  D2D1_ALPHA_MODE_PREMULTIPLIED), 96, 96);
        // Static photos can share the decoder's read-only pixels with the software target.
        if (quickStart && !photo.gif && std::max(w, h) <= limit) {
            ComPtr<IWICBitmapLock> lock;
            if (SUCCEEDED(photo.pixels->Lock(nullptr, WICBitmapLockRead, &lock)))
                target->CreateSharedBitmap(__uuidof(IWICBitmapLock), lock.Get(), &properties, &bitmap);
        }
        if (!bitmap && FAILED(target->CreateBitmapFromWicBitmap(source.Get(), &properties, &bitmap))) {
            Label({0, 0, width, ImageHeight()}, L"Couldn’t display this photo.", 0xDBDFE5);
            return;
        }
    }
    const auto size = bitmap->GetSize();
    const RECT& r = edit.crop;
    const Box source{r.left * size.width / w, r.top * size.height / h,
                     r.right * size.width / w, r.bottom * size.height / h};
    const auto bounds = view.Bounds();
    const Point center{(bounds.left + bounds.right) / 2, (bounds.top + bounds.bottom) / 2};
    const float halfW = (r.right - r.left) * view.zoom / (2 * dpi);
    const float halfH = (r.bottom - r.top) * view.zoom / (2 * dpi);
    const Box dest{center.x - halfW, center.y - halfH, center.x + halfW, center.y + halfH};
    target->SetTransform(Matrix3x2F::Rotation(edit.turns * 90.f, center));
    ComPtr<ID2D1DeviceContext> context;
    if (view.zoom < .75f && !quickStart && SUCCEEDED(target.As(&context)))
        context->DrawBitmap(bitmap.Get(), &dest, 1, D2D1_INTERPOLATION_MODE_HIGH_QUALITY_CUBIC, &source);
    else
        target->DrawBitmap(bitmap.Get(), dest, 1, view.zoom >= 4 ? D2D1_BITMAP_INTERPOLATION_MODE_NEAREST_NEIGHBOR
                                                                 : D2D1_BITMAP_INTERPOLATION_MODE_LINEAR, source);
    target->SetTransform(Matrix3x2F::Identity());
    if (!photo.marks.empty() || !stroke.points.empty()) {
        target->PushAxisAlignedClip(bounds, D2D1_ANTIALIAS_MODE_ALIASED);
        target->SetTransform(MarkTransform());
        for (const auto& mark : photo.marks) DrawMark(target.Get(), brush.Get(), mark);
        if (!stroke.points.empty()) DrawMark(target.Get(), brush.Get(), stroke);
        target->SetTransform(Matrix3x2F::Identity());
        if (Typing()) DrawCaret();
        target->PopAxisAlignedClip();
    }
}

void Viewer::DrawCrop() {
    const auto image = view.Bounds();
    auto [l, t, r, b] = view.SelectionBounds();
    auto dim = Ink(0x05070C, .66f);
    target->FillRectangle(RectF(image.left, image.top, image.right, t), dim);
    target->FillRectangle(RectF(image.left, b, image.right, image.bottom), dim);
    target->FillRectangle(RectF(image.left, t, l, b), dim);
    target->FillRectangle(RectF(r, t, image.right, b), dim);
    const auto rect = RectF(l, t, r, b);
    target->DrawRectangle(rect, Ink(0x070A0E, .65f), 3);
    target->DrawRectangle(rect, Ink(0xFFFFFF), 1);
    if (r - l > 42 && b - t > 42) {
        for (int i : {1, 2}) {
            float x = l + i * (r - l) / 3, y = t + i * (b - t) / 3;
            target->DrawLine({x, t}, {x, b}, Ink(0xFFFFFF, .55f));
            target->DrawLine({l, y}, {r, y}, brush.Get());
        }
    }
    for (float x : {l, r}) {
        for (float y : {t, b}) {
            const float dx = std::min(15.f, (r - l) / 3) * (x == l ? 1 : -1);
            const float dy = std::min(15.f, (b - t) / 3) * (y == t ? 1 : -1);
            target->DrawLine({x - (x == l ? 2 : -2), y}, {x + dx, y}, Ink(0xFFFFFF), 4);
            target->DrawLine({x, y}, {x, y + dy}, brush.Get(), 4);
        }
    }
}
