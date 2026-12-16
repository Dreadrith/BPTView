#include "Imaging.h"

using Microsoft::WRL::ComPtr;

#define RETURN_IF_FAILED(call) do { const HRESULT hr_ = (call); if (FAILED(hr_)) return hr_; } while (false)

namespace {
const GUID* SaveFormat(const wchar_t* ext) {
    if (!_wcsicmp(ext, L".png")) return &GUID_ContainerFormatPng;
    if (!_wcsicmp(ext, L".jpg") || !_wcsicmp(ext, L".jpeg") ||
        !_wcsicmp(ext, L".jpe") || !_wcsicmp(ext, L".jfif")) return &GUID_ContainerFormatJpeg;
    if (!_wcsicmp(ext, L".bmp")) return &GUID_ContainerFormatBmp;
    if (!_wcsicmp(ext, L".tif") || !_wcsicmp(ext, L".tiff")) return &GUID_ContainerFormatTiff;
    return nullptr;
}

const wchar_t* Extension(const std::wstring& path) {
    const wchar_t* ext = wcsrchr(path.c_str(), L'.');
    return ext ? ext : L"";
}

UINT Orientation(IWICBitmapFrameDecode* frame) {
    ComPtr<IWICMetadataQueryReader> reader;
    if (FAILED(frame->GetMetadataQueryReader(&reader))) return 1;
    PROPVARIANT value{};
    if (FAILED(reader->GetMetadataByName(L"/app1/ifd/{ushort=274}", &value)))
        reader->GetMetadataByName(L"/ifd/{ushort=274}", &value);
    const UINT orientation = value.vt == VT_UI2 ? value.uiVal : 1;
    PropVariantClear(&value);
    return orientation;
}

HRESULT Transform(IWICImagingFactory* factory, ComPtr<IWICBitmapSource>& source,
                  WICBitmapTransformOptions transform) {
    if (transform == WICBitmapTransformRotate0) return S_OK;
    ComPtr<IWICBitmapFlipRotator> rotator;
    RETURN_IF_FAILED(factory->CreateBitmapFlipRotator(&rotator));
    RETURN_IF_FAILED(rotator->Initialize(source.Get(), transform));
    source = rotator;
    return S_OK;
}

HRESULT EditedImage(IWICImagingFactory* factory, const Photo& photo, RECT crop, int turns,
                    ComPtr<IWICBitmapSource>& source) {
    ComPtr<IWICBitmapClipper> clipper;
    RETURN_IF_FAILED(factory->CreateBitmapClipper(&clipper));
    const WICRect area{crop.left, crop.top, crop.right - crop.left, crop.bottom - crop.top};
    RETURN_IF_FAILED(clipper->Initialize(photo.pixels.Get(), &area));
    source = clipper;
    if (!photo.marks.empty()) {
        // Paint into a private full-resolution copy. The original must remain available for undo.
        ComPtr<IWICBitmap> canvas;
        RETURN_IF_FAILED(factory->CreateBitmapFromSource(source.Get(), WICBitmapCacheOnLoad, &canvas));
        ComPtr<ID2D1Factory> d2d;
        RETURN_IF_FAILED(D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED, d2d.GetAddressOf()));
        ComPtr<ID2D1RenderTarget> target;
        const auto properties = D2D1::RenderTargetProperties(D2D1_RENDER_TARGET_TYPE_SOFTWARE,
            D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED), 96, 96);
        RETURN_IF_FAILED(d2d->CreateWicBitmapRenderTarget(canvas.Get(), properties, &target));
        ComPtr<ID2D1SolidColorBrush> brush;
        RETURN_IF_FAILED(target->CreateSolidColorBrush(D2D1::ColorF(0u), &brush));
        target->BeginDraw();
        target->SetTransform(D2D1::Matrix3x2F::Translation(-float(crop.left), -float(crop.top)));
        for (const auto& mark : photo.marks) DrawMark(target.Get(), brush.Get(), mark);
        RETURN_IF_FAILED(target->EndDraw());
        source = canvas;
    }
    return Transform(factory, source, static_cast<WICBitmapTransformOptions>(turns));
}

HRESULT Encode(IWICImagingFactory* factory, IWICBitmapSource* source, const GUID& format,
               const wchar_t* file) {
    ComPtr<IWICStream> stream;
    RETURN_IF_FAILED(factory->CreateStream(&stream));
    RETURN_IF_FAILED(stream->InitializeFromFilename(file, GENERIC_WRITE));
    ComPtr<IWICBitmapEncoder> encoder;
    RETURN_IF_FAILED(factory->CreateEncoder(format, nullptr, &encoder));
    RETURN_IF_FAILED(encoder->Initialize(stream.Get(), WICBitmapEncoderNoCache));

    ComPtr<IWICBitmapFrameEncode> frame;
    ComPtr<IPropertyBag2> options;
    RETURN_IF_FAILED(encoder->CreateNewFrame(&frame, &options));
    if (format == GUID_ContainerFormatJpeg || format == GUID_ContainerFormatBmp) {
        PROPBAG2 property{};
        VARIANT value{};
        if (format == GUID_ContainerFormatJpeg) {
            property.pstrName = const_cast<wchar_t*>(L"ImageQuality");
            value.vt = VT_R4;
            value.fltVal = 0.95f;
        } else {
            property.pstrName = const_cast<wchar_t*>(L"EnableV5Header32bppBGRA");
            value.vt = VT_BOOL;
            value.boolVal = VARIANT_TRUE;
        }
        RETURN_IF_FAILED(options->Write(1, &property, &value));
    }
    RETURN_IF_FAILED(frame->Initialize(options.Get()));
    UINT width, height;
    RETURN_IF_FAILED(source->GetSize(&width, &height));
    RETURN_IF_FAILED(frame->SetSize(width, height));
    auto pixelFormat = format == GUID_ContainerFormatJpeg ? GUID_WICPixelFormat24bppBGR
                                                         : GUID_WICPixelFormat32bppBGRA;
    RETURN_IF_FAILED(frame->SetPixelFormat(&pixelFormat));
    ComPtr<IWICBitmapSource> converted;
    RETURN_IF_FAILED(WICConvertBitmapSource(pixelFormat, source, &converted));
    RETURN_IF_FAILED(frame->WriteSource(converted.Get(), nullptr));
    RETURN_IF_FAILED(frame->Commit());
    return encoder->Commit();
}
}

bool IsPhotoPath(const std::wstring& path) {
    const wchar_t* ext = Extension(path);
    return SaveFormat(ext) || !_wcsicmp(ext, L".gif") || !_wcsicmp(ext, L".webp") ||
           !_wcsicmp(ext, L".heic") || !_wcsicmp(ext, L".heif") || !_wcsicmp(ext, L".avif");
}

bool CanSavePhoto(const std::wstring& path) {
    return SaveFormat(Extension(path)) != nullptr;
}

HRESULT LoadPhoto(const std::wstring& path, Photo& photo) {
    ComPtr<IWICImagingFactory> factory;
    RETURN_IF_FAILED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER,
                                      IID_PPV_ARGS(&factory)));
    ComPtr<IWICBitmapDecoder> decoder;
    RETURN_IF_FAILED(factory->CreateDecoderFromFilename(path.c_str(), nullptr, GENERIC_READ,
                                                       WICDecodeMetadataCacheOnDemand, &decoder));
    GUID format;
    RETURN_IF_FAILED(decoder->GetContainerFormat(&format));
    if (format == GUID_ContainerFormatGif) return LoadGif(factory.Get(), path, photo);
    RETURN_IF_FAILED(decoder->GetFrameCount(&photo.frameCount));
    ComPtr<IWICBitmapFrameDecode> frame;
    RETURN_IF_FAILED(decoder->GetFrame(0, &frame));

    ComPtr<IWICBitmapSource> source = frame;
    const UINT orientation = Orientation(frame.Get());
    // Rotating a compressed JPEG makes WIC decode the same rows repeatedly.
    // Keep scanline order and let the viewer apply the camera's quarter turns.
    static constexpr int turns[] = {0, 0, 2, 2, 3, 1, 1, 3};
    photo.turns = orientation >= 1 && orientation <= 8 ? turns[orientation - 1] : 0;
    if (orientation == 2 || orientation == 4 || orientation == 5 || orientation == 7)
        RETURN_IF_FAILED(Transform(factory.Get(), source, WICBitmapTransformFlipHorizontal));

    ComPtr<IWICBitmapSource> converted;
    RETURN_IF_FAILED(WICConvertBitmapSource(GUID_WICPixelFormat32bppPBGRA, source.Get(), &converted));
    // Materialize once so the decoder and its file handle can be released before editing.
    ComPtr<IWICBitmap> pixels;
    RETURN_IF_FAILED(factory->CreateBitmapFromSource(converted.Get(), WICBitmapCacheOnLoad, &pixels));
    RETURN_IF_FAILED(pixels->SetResolution(96, 96));
    photo.pixels = std::move(pixels);
    return S_OK;
}

HRESULT CopyPhoto(HWND window, const Photo& photo, RECT crop, int turns) {
    ComPtr<IWICImagingFactory> factory;
    RETURN_IF_FAILED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER,
                                      IID_PPV_ARGS(&factory)));
    ComPtr<IWICBitmapSource> source, bgra;
    RETURN_IF_FAILED(EditedImage(factory.Get(), photo, crop, turns, source));
    RETURN_IF_FAILED(WICConvertBitmapSource(GUID_WICPixelFormat32bppBGRA, source.Get(), &bgra));
    UINT w, h;
    RETURN_IF_FAILED(bgra->GetSize(&w, &h));
    if (!h || w > UINT_MAX / 4 / h) return E_OUTOFMEMORY;
    const UINT bytes = w * h * 4;
    HGLOBAL data = GlobalAlloc(GMEM_MOVEABLE | GMEM_ZEROINIT, sizeof(BITMAPV5HEADER) + bytes);
    if (!data) return E_OUTOFMEMORY;
    auto header = static_cast<BITMAPV5HEADER*>(GlobalLock(data));
    if (!header) {
        GlobalFree(data);
        return E_OUTOFMEMORY;
    }
    header->bV5Size = sizeof(*header);
    header->bV5Width = LONG(w);
    header->bV5Height = -LONG(h); // WIC rows run top to bottom.
    header->bV5Planes = 1;
    header->bV5BitCount = 32;
    header->bV5Compression = BI_BITFIELDS;
    header->bV5SizeImage = bytes;
    header->bV5RedMask = 0x00FF0000;
    header->bV5GreenMask = 0x0000FF00;
    header->bV5BlueMask = 0x000000FF;
    header->bV5AlphaMask = 0xFF000000;
    header->bV5CSType = LCS_sRGB;
    HRESULT hr = bgra->CopyPixels(nullptr, w * 4, bytes, reinterpret_cast<BYTE*>(header + 1));
    GlobalUnlock(data);
    if (SUCCEEDED(hr)) {
        hr = E_FAIL;
        if (OpenClipboard(window)) {
            if (EmptyClipboard() && SetClipboardData(CF_DIBV5, data)) hr = S_OK;
            CloseClipboard();
        }
    }
    if (FAILED(hr)) GlobalFree(data); // On success Windows owns the buffer.
    return hr;
}

HRESULT SavePhoto(const Photo& photo, RECT crop, int turns, const std::wstring& path) {
    const GUID* format = SaveFormat(Extension(path));
    if (!format) return WINCODEC_ERR_UNSUPPORTEDOPERATION;
    ComPtr<IWICImagingFactory> factory;
    RETURN_IF_FAILED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER,
                                      IID_PPV_ARGS(&factory)));
    ComPtr<IWICBitmapSource> source;
    RETURN_IF_FAILED(EditedImage(factory.Get(), photo, crop, turns, source));

    // Keep the original intact until encoding succeeds and the stream has closed.
    const auto directory = path.substr(0, path.find_last_of(L"/\\") + 1);
    wchar_t temp[MAX_PATH];
    if (!GetTempFileNameW(directory.empty() ? L"." : directory.c_str(), L"bpt", 0, temp))
        return HRESULT_FROM_WIN32(GetLastError());
    HRESULT hr = Encode(factory.Get(), source.Get(), *format, temp);
    if (SUCCEEDED(hr) && !MoveFileExW(temp, path.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH))
        hr = HRESULT_FROM_WIN32(GetLastError());
    if (FAILED(hr)) DeleteFileW(temp);
    return hr;
}
