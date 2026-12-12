#pragma once

#include <windows.h>
#include <wincodec.h>
#include <wrl/client.h>
#include <string>

struct Photo {
    Microsoft::WRL::ComPtr<IWICBitmap> pixels;
    int turns = 0;
    bool multipleFrames = false;
};

bool IsPhotoPath(const std::wstring& path);
bool CanSavePhoto(const std::wstring& path);
HRESULT LoadPhoto(const std::wstring& path, Photo& photo);
HRESULT SavePhoto(IWICBitmap* pixels, RECT crop, int turns, const std::wstring& path);
