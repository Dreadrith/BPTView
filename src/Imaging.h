#pragma once

#include <windows.h>
#include <wincodec.h>
#include <wrl/client.h>
#include <memory>
#include <string>

struct Gif;

struct Photo {
    Microsoft::WRL::ComPtr<IWICBitmap> pixels;
    int turns = 0;
    UINT frameCount = 1;
    std::shared_ptr<Gif> gif;
    UINT frameNumber = 0, delayMs = 0;
};

HRESULT LoadGif(IWICImagingFactory* factory, const std::wstring& path, Photo& photo);
HRESULT AdvanceGif(Photo& photo);
HRESULT SeekGif(Photo& photo, UINT number);
bool IsPhotoPath(const std::wstring& path);
bool CanSavePhoto(const std::wstring& path);
HRESULT LoadPhoto(const std::wstring& path, Photo& photo);
HRESULT SavePhoto(IWICBitmap* pixels, RECT crop, int turns, const std::wstring& path);
