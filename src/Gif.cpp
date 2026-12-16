#include "Imaging.h"

#include <shlwapi.h>
#include <algorithm>
#include <vector>

using Microsoft::WRL::ComPtr;

#define RETURN_IF_FAILED(call) do { const HRESULT hr_ = (call); if (FAILED(hr_)) return hr_; } while (false)

struct Gif {
    ComPtr<IWICBitmapDecoder> decoder;
    UINT width = 0, height = 0;
    UINT repeats = 0, completed = 0;
    UINT disposal = 0, background = 0, clearColor = 0;
    WICRect previous{};
    std::vector<UINT32> frame, backup;
};

namespace {
UINT Number(IWICMetadataQueryReader* reader, LPCWSTR name) {
    PROPVARIANT value{};
    if (FAILED(reader->GetMetadataByName(name, &value))) return 0;
    const UINT number = value.vt == VT_UI2 ? value.uiVal : value.vt == VT_UI1 ? value.bVal :
                        value.vt == VT_BOOL && value.boolVal != VARIANT_FALSE;
    PropVariantClear(&value);
    return number;
}

UINT RepeatCount(IWICMetadataQueryReader* reader) {
    PROPVARIANT id{}, data{};
    UINT repeats = 0;
    if (SUCCEEDED(reader->GetMetadataByName(L"/appext/application", &id)) &&
        id.vt == (VT_VECTOR | VT_UI1) && id.caub.cElems == 11 &&
        (!memcmp(id.caub.pElems, "NETSCAPE2.0", 11) || !memcmp(id.caub.pElems, "ANIMEXTS1.0", 11)) &&
        SUCCEEDED(reader->GetMetadataByName(L"/appext/data", &data)) &&
        data.vt == (VT_VECTOR | VT_UI1) && data.caub.cElems >= 4) {
        const auto bytes = data.caub.pElems;
        if (bytes[0] == 3 && bytes[1] == 1) {
            repeats = bytes[2] | (bytes[3] << 8);
            if (repeats == 0) repeats = UINT_MAX;
        }
    }
    PropVariantClear(&data);
    PropVariantClear(&id);
    return repeats;
}
}

HRESULT LoadGif(IWICImagingFactory* factory, const std::wstring& path, Photo& photo) {
    // Keep compressed data in memory so playback doesn't hold the source file open.
    ComPtr<IStream> file, stream;
    RETURN_IF_FAILED(SHCreateStreamOnFileEx(path.c_str(), STGM_READ | STGM_SHARE_DENY_NONE,
                                            FILE_ATTRIBUTE_NORMAL, FALSE, nullptr, &file));
    STATSTG stat{};
    RETURN_IF_FAILED(file->Stat(&stat, STATFLAG_NONAME));
    stream.Attach(SHCreateMemStream(nullptr, 0));
    if (!stream) return E_OUTOFMEMORY;
    RETURN_IF_FAILED(file->CopyTo(stream.Get(), stat.cbSize, nullptr, nullptr));
    RETURN_IF_FAILED(stream->Seek({}, STREAM_SEEK_SET, nullptr));

    photo.gif = std::make_shared<Gif>();
    auto& gif = *photo.gif;
    RETURN_IF_FAILED(factory->CreateDecoderFromStream(stream.Get(), nullptr,
                                                      WICDecodeMetadataCacheOnDemand, &gif.decoder));
    RETURN_IF_FAILED(gif.decoder->GetFrameCount(&photo.frameCount));
    ComPtr<IWICMetadataQueryReader> metadata;
    RETURN_IF_FAILED(gif.decoder->GetMetadataQueryReader(&metadata));
    gif.width = Number(metadata.Get(), L"/logscrdesc/Width");
    gif.height = Number(metadata.Get(), L"/logscrdesc/Height");
    if (!photo.frameCount || !gif.width || !gif.height || gif.width > UINT_MAX / 4 / gif.height)
        return WINCODEC_ERR_BADIMAGE;
    gif.repeats = RepeatCount(metadata.Get());
    ComPtr<IWICPalette> palette;
    WICColor colors[256];
    UINT count;
    const UINT index = Number(metadata.Get(), L"/logscrdesc/BackgroundColorIndex");
    if (Number(metadata.Get(), L"/logscrdesc/GlobalColorTableFlag") &&
        SUCCEEDED(factory->CreatePalette(&palette)) && SUCCEEDED(gif.decoder->CopyPalette(palette.Get())) &&
        SUCCEEDED(palette->GetColors(ARRAYSIZE(colors), colors, &count)) && index < count)
        gif.background = colors[index] | 0xFF000000;
    RETURN_IF_FAILED(factory->CreateBitmap(gif.width, gif.height, GUID_WICPixelFormat32bppPBGRA,
                                          WICBitmapCacheOnLoad, &photo.pixels));
    RETURN_IF_FAILED(AdvanceGif(photo));
    if (photo.frameCount == 1) gif = {};
    return S_OK;
}

static HRESULT RenderFrame(Photo& photo, UINT index) {
    auto& gif = *photo.gif;
    ComPtr<IWICBitmapFrameDecode> frame;
    RETURN_IF_FAILED(gif.decoder->GetFrame(index, &frame));
    ComPtr<IWICMetadataQueryReader> metadata;
    RETURN_IF_FAILED(frame->GetMetadataQueryReader(&metadata));
    const UINT left = Number(metadata.Get(), L"/imgdesc/Left");
    const UINT top = Number(metadata.Get(), L"/imgdesc/Top");
    UINT w, h;
    RETURN_IF_FAILED(frame->GetSize(&w, &h));
    if (!w || !h || left + w > gif.width || top + h > gif.height) return WINCODEC_ERR_BADIMAGE;
    ComPtr<IWICBitmapSource> source;
    RETURN_IF_FAILED(WICConvertBitmapSource(GUID_WICPixelFormat32bppPBGRA, frame.Get(), &source));
    gif.frame.resize(w * h);
    RETURN_IF_FAILED(source->CopyPixels(nullptr, w * 4, w * h * 4, reinterpret_cast<BYTE*>(gif.frame.data())));

    ComPtr<IWICBitmapLock> lock;
    RETURN_IF_FAILED(photo.pixels->Lock(nullptr, WICBitmapLockRead | WICBitmapLockWrite, &lock));
    UINT bytes, stride;
    BYTE* pixels;
    RETURN_IF_FAILED(lock->GetStride(&stride));
    RETURN_IF_FAILED(lock->GetDataPointer(&bytes, &pixels));
    auto row = [&](UINT y) { return reinterpret_cast<UINT32*>(pixels + y * stride); };
    const UINT background = Number(metadata.Get(), L"/grctlext/TransparencyFlag") ? 0 : gif.background;

    // GIF frames can be patches. Dispose of the previous patch before compositing this one.
    const auto& r = gif.previous;
    if (index == 0) {
        for (UINT y = 0; y < gif.height; ++y) std::fill_n(row(y), gif.width, background);
    } else if (gif.disposal == 2 || gif.disposal == 3) {
        for (int y = 0; y < r.Height; ++y) {
            auto dst = row(r.Y + y) + r.X;
            if (gif.disposal == 2) std::fill_n(dst, r.Width, gif.clearColor);
            else std::copy_n(gif.backup.data() + y * r.Width, r.Width, dst);
        }
    }

    gif.disposal = Number(metadata.Get(), L"/grctlext/Disposal");
    gif.clearColor = background;
    gif.previous = {INT(left), INT(top), INT(w), INT(h)};
    if (gif.disposal == 3) gif.backup.resize(w * h);
    for (UINT y = 0; y < h; ++y) {
        auto dst = row(top + y) + left;
        const auto src = gif.frame.data() + y * w;
        if (gif.disposal == 3) std::copy_n(dst, w, gif.backup.data() + y * w);
        for (UINT x = 0; x < w; ++x)
            if (src[x] >> 24) dst[x] = src[x];
    }
    const UINT delay = Number(metadata.Get(), L"/grctlext/Delay");
    photo.delayMs = delay < 2 ? 100 : delay * 10;
    photo.frameNumber = index + 1;
    return S_OK;
}

HRESULT AdvanceGif(Photo& photo) {
    if (photo.frameNumber < photo.frameCount) return RenderFrame(photo, photo.frameNumber);
    auto& gif = *photo.gif;
    if (gif.completed == gif.repeats) return S_FALSE;
    ++gif.completed;
    return RenderFrame(photo, 0);
}

HRESULT SeekGif(Photo& photo, UINT number) {
    // Earlier frames depend on the patches and disposals leading up to them.
    photo.gif->completed = 0;
    if (number < photo.frameNumber) RETURN_IF_FAILED(RenderFrame(photo, 0));
    while (photo.frameNumber < number) RETURN_IF_FAILED(RenderFrame(photo, photo.frameNumber));
    return S_OK;
}
