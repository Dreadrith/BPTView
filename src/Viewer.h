#pragma once

#include "Imaging.h"
#include "Viewport.h"
#include <dwrite.h>
#include <future>
#include <memory>
#include <optional>
#include <thread>
#include <vector>

using Microsoft::WRL::ComPtr;
using Point = D2D1_POINT_2F;
using Box = D2D1_RECT_F;

enum class Action {
    None, Open, Previous, Next, Minus, Actual, Plus, Fit, Undo, Redo, Left, Right, Crop,
    Save, More, Reset, Ratio, Cancel, Apply, Playback, FrameBack, FrameForward, Timeline,
    Copy, Draw, Pen, Line, Arrow, Rectangle, Ellipse, Text, Color, Fill, Thickness, Done
};

constexpr Action toolActions[] = {Action::Pen, Action::Line, Action::Arrow, Action::Rectangle, Action::Ellipse, Action::Text};

struct Button {
    Action action;
    Box box;
    LPCWSTR hint;
    bool enabled;
};

class Viewer {
public:
    bool Create(HINSTANCE instance, int show);
    ~Viewer();

private:
    HWND window{}, tooltip{};
    float dpi = 1, width = 0, height = 0;
    static constexpr float bar = 60;
    bool fullscreen = false;
    WINDOWPLACEMENT placement{};
    bool Paused() const { return photo.gif && photo.frameCount > 1 && !playing; }
    bool ShowBar() const { return !fullscreen || view.cropping || drawing || Paused(); }
    float ImageHeight() const { return height - (ShowBar() ? bar : 0.f); }
    void ToggleFullscreen();
    static constexpr UINT fileReady = WM_APP + 1;
    static constexpr UINT folderReady = WM_APP + 2;
    static constexpr UINT rendererReady = WM_APP + 3;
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
    bool drawing = false, copied = false;
    static constexpr UINT_PTR copyTimer = 2;
    Mark stroke;
    D2D1::Matrix3x2F MarkTransform() const;
    void AddPoint(Point p);
    void FinishMark();
    void PickColor(Box box, bool fill);
    void ThicknessMenu(Box box);
    float textSize = 32;
    std::wstring draft;
    size_t caret = 0;
    bool Typing() const { return stroke.tool == Tool::Text && !stroke.points.empty(); }
    void UpdateText();
    void TextKey(UINT key);
    void EndText(bool apply);
    void DrawCaret();
    void Copy();

    Photo photo;
    bool playing = false;
    static constexpr UINT_PTR gifTimer = 1;
    ULONGLONG frameDue = 0;
    void ScheduleFrame();
    void NextFrame();
    void UploadFrame();
    Box timeline{};
    void SelectFrame(UINT number);
    void Scrub(float x);
    std::wstring path;
    std::vector<std::wstring> files;
    std::future<std::vector<std::wstring>> pendingFolder;
    void FinishFolder();
    size_t index = 0;
    Viewport view;
    Edit edit{}, saved{};
    struct Snapshot {
        Edit edit;
        size_t markCount;
    };
    struct RedoStep {
        Edit edit;
        std::optional<Mark> mark;
    };
    std::vector<Snapshot> history;
    std::vector<RedoStep> redo;
    size_t savedMarks = 0;
    bool Dirty() const;

    // One file operation at a time. The UI consumes the results only after join().
    std::thread worker;
    struct FileJob {
        std::wstring path;
        bool saving = false;
        HRESULT result = S_OK;
        Photo photo;
    };
    std::shared_ptr<FileJob> pending;
    std::optional<std::wstring> afterSave;
    std::wstring ChoosePath(bool save);
    void Open(std::wstring path);
    void Save(bool replace);
    void StartFile(std::wstring destination, bool save);
    void FinishFile();
    void ContinueTo(std::wstring destination);

    // Background work owns its inputs. Closing the window never waits for it.
    template<class F> auto Prepare(UINT message, F work) {
        std::packaged_task task(std::move(work));
        auto result = task.get_future();
        std::thread([hwnd = window, message, task = std::move(task)]() mutable {
            task();
            PostMessageW(hwnd, message, 0, 0);
        }).detach();
        return result;
    }

    std::vector<Button> buttons;
    Action hover{}, pressed{}, focus{};
    void Layout();
    Action Hit(Point p) const;
    void UpdateCursor(Point p);
    void Repaint() { InvalidateRect(window, nullptr, FALSE); }

    bool quickStart = false;
    std::future<ComPtr<ID2D1HwndRenderTarget>> pendingRenderer;
    void FinishRenderer();
    ComPtr<IDWriteFactory> text;
    ComPtr<IDWriteTextFormat> normal, strong;
    ComPtr<ID2D1HwndRenderTarget> target;
    ComPtr<ID2D1SolidColorBrush> brush;
    ComPtr<ID2D1Bitmap> bitmap;
    bool InitText();
    void Paint();
    void DrawPhoto();
    void DrawCrop();
    void DrawBar();
    void DrawButton(const Button& button);
    ID2D1Brush* Ink(UINT32 color, float opacity = 1);
    void Label(Box box, const std::wstring& value, UINT32 color, bool bold = false);
};
