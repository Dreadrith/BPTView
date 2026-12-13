#pragma once

#include "Imaging.h"
#include "Viewport.h"
#include <dwrite.h>
#include <memory>
#include <optional>
#include <thread>
#include <vector>

using Microsoft::WRL::ComPtr;
using Point = D2D1_POINT_2F;
using Box = D2D1_RECT_F;

enum class Action {
    None, Open, Previous, Next, Minus, Actual, Plus, Fit, Undo, Left, Right, Crop,
    Save, More, Reset, Ratio, Cancel, Apply, Playback
};

struct Button {
    Action action;
    Box box;
    LPCWSTR hint;
    bool enabled;
};

class Viewer {
public:
    bool Create(HINSTANCE instance, int show);
    void Open(std::wstring path);
    ~Viewer();

private:
    HWND window{}, tooltip{};
    float dpi = 1, width = 0, height = 0;
    static constexpr float bar = 60;
    bool fullscreen = false;
    WINDOWPLACEMENT placement{};
    bool ShowBar() const { return !fullscreen || view.cropping; }
    float ImageHeight() const { return height - (ShowBar() ? bar : 0.f); }
    void ToggleFullscreen();
    static constexpr UINT fileReady = WM_APP + 1;
    static LRESULT CALLBACK WindowProc(HWND window, UINT message, WPARAM w, LPARAM l);
    LRESULT Handle(UINT message, WPARAM w, LPARAM l);
    void Key(UINT key);
    void Run(Action action);
    void Resize();
    void Refresh();
    void UpdateTitle();
    void Change(Edit edit);
    void SaveMenu();
    unsigned ratioIndex = 0;
    void RatioMenu(Box box);
    void ResetCrop();

    Photo photo;
    bool playing = false;
    static constexpr UINT_PTR gifTimer = 1;
    ULONGLONG frameDue = 0;
    void ScheduleFrame();
    void NextFrame();
    void UploadFrame();
    std::wstring path;
    std::vector<std::wstring> files;
    size_t index = 0;
    Viewport view;
    Edit edit{}, saved{};
    std::vector<Edit> history;
    bool Dirty() const;

    // One file operation at a time. The UI consumes the results only after join().
    std::thread worker;
    struct FileJob {
        std::wstring path;
        bool saving = false;
        HRESULT result = S_OK;
        Photo photo;
        std::vector<std::wstring> files;
    };
    std::shared_ptr<FileJob> pending;
    std::optional<std::wstring> afterSave;
    std::wstring ChoosePath(bool save);
    void Save(bool replace);
    void StartFile(std::wstring destination, bool save);
    void FinishFile();
    void ContinueTo(std::wstring destination);

    std::vector<Button> buttons;
    Action hover{}, pressed{}, focus{};
    void Layout();
    Action Hit(Point p) const;
    void UpdateCursor(Point p);
    void Repaint() { InvalidateRect(window, nullptr, FALSE); }

    ComPtr<ID2D1Factory> graphics;
    ComPtr<IDWriteFactory> text;
    ComPtr<IDWriteTextFormat> normal, strong;
    ComPtr<ID2D1HwndRenderTarget> target;
    ComPtr<ID2D1SolidColorBrush> brush;
    ComPtr<ID2D1Bitmap> bitmap;
    bool InitGraphics();
    void Paint();
    void DrawPhoto();
    void DrawCrop();
    void DrawBar();
    void DrawButton(const Button& button);
    ID2D1Brush* Ink(UINT32 color, float opacity = 1);
    void Label(Box box, const std::wstring& value, UINT32 color, bool bold = false);
};
