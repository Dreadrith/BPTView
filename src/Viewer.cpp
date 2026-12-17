#include "Viewer.h"

#include <windowsx.h>
#include <commctrl.h>
#include <dwmapi.h>
#include <shellapi.h>
#include <shlwapi.h>
#include <algorithm>
#include <cmath>

static bool SameEdit(Edit a, Edit b) {
    return EqualRect(&a.crop, &b.crop) && a.turns == b.turns;
}

bool Viewer::Dirty() const {
    return !SameEdit(edit, saved) || savedMarks != photo.marks.size();
}

void Viewer::UpdateTitle() {
    std::wstring title;
    if (worker.joinable()) title = pending->saving ? L"Saving…   " : L"Opening…   ";
    if (photo.pixels) {
        LONG w = edit.crop.right - edit.crop.left, h = edit.crop.bottom - edit.crop.top;
        if (edit.turns % 2) std::swap(w, h);
        title += PathFindFileNameW(path.c_str());
        if (Dirty()) title += L" *";
        title += L"    " + std::to_wstring(w) + L" × " + std::to_wstring(h) + L"    —    ";
    }
    title += L"BPTView";
    SetWindowTextW(window, title.c_str());
}

void Viewer::Refresh() {
    hover = pressed = focus = Action::None;
    view.Resize(width, ImageHeight(), dpi, fullscreen);
    ScheduleFrame();
    UpdateTitle();
    Layout();
    Repaint();
}

void Viewer::ScheduleFrame() {
    if (!playing || worker.joinable() || IsIconic(window) || !IsWindowEnabled(window)) {
        if (frameDue) KillTimer(window, gifTimer);
        frameDue = 0;
        return;
    }
    const auto now = GetTickCount64();
    if (!frameDue) frameDue = now + photo.delayMs;
    SetTimer(window, gifTimer, frameDue > now ? UINT(frameDue - now) : USER_TIMER_MINIMUM, nullptr);
}

void Viewer::NextFrame() {
    if (!frameDue) return;
    if (GetTickCount64() >= frameDue) {
        if (AdvanceGif(photo) != S_OK) {
            playing = false;
            Refresh();
            return;
        }
        UploadFrame();
        // Schedule from the previous deadline to avoid accumulating timer jitter.
        frameDue += photo.delayMs;
        if (frameDue < GetTickCount64()) frameDue = 0;
        Repaint();
    }
    ScheduleFrame();
}

void Viewer::SelectFrame(UINT number) {
    if (number == photo.frameNumber) return;
    const HRESULT result = SeekGif(photo, number);
    UploadFrame();
    Repaint();
    if (FAILED(result))
        MessageBoxW(window, L"Couldn’t display that GIF frame.", L"BPTView", MB_ICONERROR);
}

void Viewer::Scrub(float x) {
    const float t = std::clamp((x - timeline.left - 6) / (timeline.right - timeline.left - 12), 0.f, 1.f);
    SelectFrame(1 + UINT(std::round(t * (photo.frameCount - 1))));
}

void Viewer::ToggleFullscreen() {
    const LONG_PTR style = GetWindowLongPtrW(window, GWL_STYLE);
    if (!fullscreen) {
        MONITORINFO monitor{};
        monitor.cbSize = sizeof(monitor);
        placement.length = sizeof(placement);
        if (!GetWindowPlacement(window, &placement) ||
            !GetMonitorInfoW(MonitorFromWindow(window, MONITOR_DEFAULTTONEAREST), &monitor)) return;
        fullscreen = true;
        view.Fit();
        SetWindowLongPtrW(window, GWL_STYLE, style & ~LONG_PTR(WS_OVERLAPPEDWINDOW));
        const RECT& r = monitor.rcMonitor;
        SetWindowPos(window, HWND_TOP, r.left, r.top, r.right - r.left, r.bottom - r.top,
                     SWP_NOOWNERZORDER | SWP_FRAMECHANGED);
    } else {
        fullscreen = false;
        SetWindowLongPtrW(window, GWL_STYLE, style | WS_OVERLAPPEDWINDOW);
        SetWindowPlacement(window, &placement);
        SetWindowPos(window, nullptr, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE |
                     SWP_NOZORDER | SWP_NOOWNERZORDER | SWP_FRAMECHANGED);
    }
    Refresh();
}

void Viewer::Change(Edit value) {
    if (!SameEdit(edit, value)) {
        history.push_back({edit, photo.marks.size()});
        redo.clear();
    }
    edit = value;
    view.SetEdit(edit);
    Refresh();
}

void Viewer::Copy() {
    const Edit image = view.Cropped();
    copied = SUCCEEDED(CopyPhoto(window, photo, image.crop, image.turns));
    if (copied) SetTimer(window, copyTimer, 1200, nullptr);
    else MessageBoxW(window, L"Couldn’t copy the image. Try again.", L"BPTView", MB_ICONERROR);
}

void Viewer::SaveMenu() {
    const auto& box = buttons.back().box;
    POINT anchor{LONG(box.right * dpi), LONG((box.top - 4) * dpi)};
    ClientToScreen(window, &anchor);
    HMENU menu = CreatePopupMenu();
    AppendMenuW(menu, MF_STRING, 1, L"Save a copy…\tCtrl+S");
    if (photo.frameCount == 1 && CanSavePhoto(path))
        AppendMenuW(menu, MF_STRING, 2, L"Replace original…");
    UINT choice = TrackPopupMenu(menu, TPM_RIGHTALIGN | TPM_BOTTOMALIGN | TPM_RETURNCMD,
                                 anchor.x, anchor.y, 0, window, nullptr);
    DestroyMenu(menu);
    if (choice) Save(choice == 2);
}

void Viewer::Run(Action action) {
    if (worker.joinable()) return;
    if (Typing() && action != Action::Color && action != Action::Thickness) EndText(true);
    auto button = std::find_if(buttons.begin(), buttons.end(), [action](const Button& b) {
        return b.action == action && b.enabled;
    });
    if (button == buttons.end()) return;
    const Point center{width / 2, ImageHeight() / 2};
    switch (action) {
    case Action::Open:
        if (auto file = ChoosePath(false); !file.empty()) Open(std::move(file));
        break;
    case Action::Previous: Open(files[index - 1]); break;
    case Action::Next: Open(files[index + 1]); break;
    case Action::Minus: view.ZoomTo(view.zoom / 1.25f, center); break;
    case Action::Plus: view.ZoomTo(view.zoom * 1.25f, center); break;
    case Action::Actual: view.ZoomTo(1, center); break;
    case Action::Fit: view.Fit(); break;
    case Action::Playback:
        if (!playing && photo.frameNumber == photo.frameCount) SelectFrame(1);
        playing = !playing;
        Refresh();
        break;
    case Action::FrameBack:
        SelectFrame(photo.frameNumber == 1 ? photo.frameCount : photo.frameNumber - 1);
        break;
    case Action::FrameForward:
        SelectFrame(photo.frameNumber == photo.frameCount ? 1 : photo.frameNumber + 1);
        break;
    case Action::Left: Change({edit.crop, (edit.turns + 3) % 4}); break;
    case Action::Right: Change({edit.crop, (edit.turns + 1) % 4}); break;
    case Action::Undo: {
        const auto previous = history.back();
        history.pop_back();
        redo.push_back({edit, std::nullopt});
        if (photo.marks.size() > previous.markCount) {
            redo.back().mark = std::move(photo.marks.back());
            photo.marks.pop_back();
        } else {
            edit = previous.edit;
            view.SetEdit(edit);
        }
        Refresh();
        break;
    }
    case Action::Redo: {
        history.push_back({edit, photo.marks.size()});
        auto& next = redo.back();
        if (next.mark) photo.marks.push_back(std::move(*next.mark));
        else {
            edit = next.edit;
            view.SetEdit(edit);
        }
        redo.pop_back();
        Refresh();
        break;
    }
    case Action::Copy: Copy(); break;
    case Action::Draw: drawing = true; Refresh(); break;
    case Action::Done: drawing = false; Refresh(); break;
    case Action::Color: case Action::Fill: PickColor(button->box, action == Action::Fill); break;
    case Action::Thickness: ThicknessMenu(button->box); break;
    case Action::Crop: ratioIndex = 0; ResetCrop(); break;
    case Action::Reset: ResetCrop(); break;
    case Action::Ratio: RatioMenu(button->box); break;
    case Action::Cancel: view.SetEdit(edit); Refresh(); break;
    case Action::Apply: Change(view.Cropped()); break;
    case Action::Save: Save(false); break;
    case Action::More: SaveMenu(); break;
    default:
        for (size_t i = 0; i < ARRAYSIZE(toolActions); ++i) {
            if (action != toolActions[i]) continue;
            stroke.tool = Tool(i);
            Layout();
            break;
        }
        break;
    }
    Repaint();
}

void Viewer::Key(UINT key) {
    if (Typing()) {
        TextKey(key);
        return;
    }
    const bool control = GetKeyState(VK_CONTROL) < 0, shift = GetKeyState(VK_SHIFT) < 0;
    if ((key == 'F' && !control) || (key == VK_ESCAPE && fullscreen)) {
        ToggleFullscreen();
        return;
    }
    if (key == VK_TAB) {
        if (photo.pixels && !ShowBar()) return;
        const int count = int(buttons.size());
        int i = 0;
        while (i < count && buttons[i].action != focus) i++;
        if (i == count && !shift) i = -1;
        for (int n = 0; n < count; n++) {
            i = (i + count + (shift ? -1 : 1)) % count;
            if (buttons[i].enabled) {
                focus = buttons[i].action;
                Repaint();
                break;
            }
        }
        return;
    }
    if (key == VK_RETURN || key == VK_SPACE) {
        if (key == VK_SPACE && photo.gif) Run(Action::Playback);
        else if (focus != Action::None) Run(focus);
        else if (view.cropping) Run(Action::Apply);
        else if (drawing) Run(Action::Done);
        else if (!photo.pixels) Run(Action::Open);
        return;
    }
    if (control && key == 'C') {
        Run(Action::Copy);
        return;
    }
    if (view.cropping) {
        if (key == VK_ESCAPE) Run(Action::Cancel);
        return;
    }
    switch (key) {
    case 'O': if (control) Run(Action::Open); break;
    case 'S': if (control) Run(Action::Save); break;
    case 'Z': if (control) Run(shift ? Action::Redo : Action::Undo); break;
    case 'Y': if (control) Run(Action::Redo); break;
    case VK_LEFT: Run(focus == Action::Timeline ? Action::FrameBack : Action::Previous); break;
    case VK_RIGHT: Run(focus == Action::Timeline ? Action::FrameForward : Action::Next); break;
    case VK_OEM_COMMA: Run(Action::FrameBack); break;
    case VK_OEM_PERIOD: Run(Action::FrameForward); break;
    case VK_ADD: case VK_OEM_PLUS: Run(Action::Plus); break;
    case VK_SUBTRACT: case VK_OEM_MINUS: Run(Action::Minus); break;
    case '1': case VK_NUMPAD1: Run(Action::Actual); break;
    case '0': case VK_NUMPAD0: Run(Action::Fit); break;
    case 'R': Run(shift ? Action::Left : Action::Right); break;
    case 'C': Run(Action::Crop); break;
    case 'D': if (!control) Run(drawing ? Action::Done : Action::Draw); break;
    case VK_ESCAPE:
        if (drawing) Run(Action::Done);
        else { focus = Action::None; Repaint(); }
        break;
    }
}

void Viewer::Resize() {
    RECT area;
    GetClientRect(window, &area);
    width = area.right / dpi;
    height = area.bottom / dpi;
    if (target) {
        target->SetDpi(dpi * 96, dpi * 96);
        target->Resize(D2D1::SizeU(area.right, area.bottom));
    }
    view.Resize(width, ImageHeight(), dpi, fullscreen);
    Layout();
    Repaint();
}

void Viewer::UpdateCursor(Point p) {
    LPCWSTR id = IDC_ARROW;
    if (worker.joinable()) id = IDC_APPSTARTING;
    else if (Hit(p) != Action::None) id = IDC_HAND;
    else if (photo.pixels && p.y < ImageHeight())
        id = !drawing ? view.CursorAt(p) : stroke.tool == Tool::Text ? IDC_IBEAM : IDC_CROSS;
    SetCursor(LoadCursorW(nullptr, id));
}

LRESULT Viewer::Handle(UINT message, WPARAM w, LPARAM l) {
    const Point p{GET_X_LPARAM(l) / dpi, GET_Y_LPARAM(l) / dpi};
    switch (message) {
    case WM_GETMINMAXINFO:
        reinterpret_cast<MINMAXINFO*>(l)->ptMinTrackSize = {LONG(656 * dpi), LONG(396 * dpi)};
        return 0;
    case WM_DPICHANGED: {
        dpi = HIWORD(w) / 96.f;
        auto r = reinterpret_cast<RECT*>(l);
        SetWindowPos(window, nullptr, r->left, r->top, r->right - r->left, r->bottom - r->top,
                     SWP_NOACTIVATE | SWP_NOZORDER);
        return 0;
    }
    case WM_SIZE:
        if (w != SIZE_MINIMIZED) Resize();
        ScheduleFrame();
        return 0;
    case WM_ENABLE:
        ScheduleFrame();
        return 0;
    case WM_TIMER:
        if (w == gifTimer) NextFrame();
        if (w == copyTimer) {
            KillTimer(window, copyTimer);
            copied = false;
            Repaint();
        }
        return 0;
    case WM_MOVING:
        if (frameDue && GetTickCount64() >= frameDue) NextFrame();
        break;
    case WM_PAINT: {
        // Drag repaints take priority over WM_TIMER in the Windows message queue.
        if (frameDue && GetTickCount64() >= frameDue) NextFrame();
        PAINTSTRUCT paint;
        BeginPaint(window, &paint);
        Paint();
        EndPaint(window, &paint);
        return 0;
    }
    case WM_ERASEBKGND: return 1;
    case WM_SETCURSOR:
        if (LOWORD(l) == HTCLIENT) {
            POINT pt;
            GetCursorPos(&pt);
            ScreenToClient(window, &pt);
            UpdateCursor({pt.x / dpi, pt.y / dpi});
            return TRUE;
        }
        break;
    case WM_MOUSEMOVE:
        if (pressed == Action::Timeline) {
            Scrub(p.x);
        } else if (GetCapture() == window && pressed == Action::None) {
            if (!stroke.points.empty() && !Typing()) AddPoint(p);
            else view.Drag(p, GetKeyState(VK_MENU) < 0);
            Repaint();
            if (frameDue && GetTickCount64() >= frameDue) UpdateWindow(window);
        } else if (auto hit = Hit(p); hover != hit) {
            hover = hit;
            TRACKMOUSEEVENT tracking{sizeof(tracking), TME_LEAVE, window, 0};
            TrackMouseEvent(&tracking);
            Repaint();
        }
        return 0;
    case WM_MOUSELEAVE: hover = Action::None; Repaint(); return 0;
    case WM_RBUTTONDOWN: case WM_RBUTTONDBLCLK:
        if (photo.pixels && !view.cropping && !drawing && !worker.joinable() &&
            p.y < ImageHeight() && GetCapture() != window) {
            focus = Action::None;
            SetCapture(window);
            view.BeginDrag(p, true);
            UpdateCursor(p);
            Repaint();
        }
        return 0;
    case WM_RBUTTONUP:
        if (GetCapture() == window && view.Zooming()) {
            ReleaseCapture();
            UpdateCursor(p);
        }
        return 0;
    case WM_LBUTTONDBLCLK:
        if (view.Zooming()) return 0;
        if (photo.pixels && !view.cropping && !drawing && p.y < ImageHeight() && !worker.joinable()) {
            if (view.zoom == 1) view.Fit();
            else view.ZoomTo(1, p);
            Repaint();
            return 0;
        }
        [[fallthrough]];
    case WM_LBUTTONDOWN:
        if (!worker.joinable() && !view.Zooming()) {
            focus = Action::None;
            pressed = Hit(p);
            if (drawing && stroke.tool == Tool::Text && p.y < ImageHeight()) {
                if (Typing()) EndText(true);
                AddPoint(p);
                if (Typing()) UpdateText();
                return 0;
            }
            SetCapture(window);
            if (pressed == Action::Timeline) Scrub(p.x);
            if (pressed == Action::None && p.y < ImageHeight()) {
                if (drawing) AddPoint(p);
                else view.BeginDrag(p);
            }
            UpdateCursor(p);
            Repaint();
        }
        return 0;
    case WM_LBUTTONUP:
        if (GetCapture() == window && !view.Zooming()) {
            const Action action = pressed;
            if (!stroke.points.empty() && !Typing()) {
                AddPoint(p);
                FinishMark();
            }
            ReleaseCapture();
            if (action == Action::Timeline) Scrub(p.x);
            else if (action != Action::None && action == Hit(p)) Run(action);
            UpdateCursor(p);
        }
        return 0;
    case WM_CAPTURECHANGED:
        pressed = Action::None;
        if (!Typing()) stroke.points.clear();
        view.EndDrag();
        Repaint();
        return 0;
    case WM_MOUSEWHEEL:
        if (photo.pixels && !worker.joinable() && !view.cropping && !view.Zooming() && stroke.points.empty()) {
            POINT pt{GET_X_LPARAM(l), GET_Y_LPARAM(l)};
            ScreenToClient(window, &pt);
            const float factor = std::pow(1.2f, GET_WHEEL_DELTA_WPARAM(w) / float(WHEEL_DELTA));
            view.ZoomTo(view.zoom * factor, {pt.x / dpi, pt.y / dpi});
            Repaint();
        }
        return 0;
    case WM_SYSKEYDOWN: case WM_SYSKEYUP:
        if (view.cropping && w == VK_MENU) return 0;
        break;
    case WM_KEYDOWN:
        if ((w == 'F' || w == VK_ESCAPE || w == VK_SPACE || w == VK_RETURN || w == 'D') && (l & (1L << 30))) return 0;
        if (!worker.joinable() && GetCapture() != window) Key(UINT(w));
        return 0;
    case WM_CHAR:
        if (Typing() && w >= 32 && w != 127) {
            draft.insert(caret++, 1, wchar_t(w));
            UpdateText();
        }
        return 0;
    case WM_DROPFILES: {
        auto drop = reinterpret_cast<HDROP>(w);
        wchar_t name[MAX_PATH]{};
        DragQueryFileW(drop, 0, name, ARRAYSIZE(name));
        DragFinish(drop);
        if (name[0] && !view.cropping) {
            if (Typing()) EndText(true);
            Open(name);
        }
        return 0;
    }
    case fileReady: FinishFile(); return 0;
    case folderReady: FinishFolder(); return 0;
    case rendererReady: FinishRenderer(); return 0;
    case WM_CLOSE:
        if (Typing()) EndText(true);
        if (worker.joinable()) {
            if (pending->saving) afterSave = L"";
            else DestroyWindow(window);
        } else Open({});
        return 0;
    case WM_DESTROY:
        if (frameDue) KillTimer(window, gifTimer);
        PostQuitMessage(0);
        return 0;
    }
    return DefWindowProcW(window, message, w, l);
}

LRESULT CALLBACK Viewer::WindowProc(HWND hwnd, UINT message, WPARAM w, LPARAM l) {
    auto app = reinterpret_cast<Viewer*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    if (message == WM_NCCREATE) {
        app = static_cast<Viewer*>(reinterpret_cast<CREATESTRUCTW*>(l)->lpCreateParams);
        app->window = hwnd;
        app->dpi = GetDpiForWindow(hwnd) / 96.f;
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(app));
    }
    return app ? app->Handle(message, w, l) : DefWindowProcW(hwnd, message, w, l);
}

bool Viewer::Create(HINSTANCE instance, int show) {
    WNDCLASSW wc{};
    wc.style = CS_DBLCLKS;
    wc.lpfnWndProc = WindowProc;
    wc.hInstance = instance;
    wc.hIcon = LoadIconW(instance, MAKEINTRESOURCEW(1));
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wc.lpszClassName = L"BPTView";
    if (!RegisterClassW(&wc)) return false;
    RECT area{};
    SystemParametersInfoW(SPI_GETWORKAREA, 0, &area, 0);
    int w = area.right - area.left, h = area.bottom - area.top;
    const auto scale = GetDpiForSystem() / 96.f;
    int cx = std::min(int(1120 * scale), w * 9 / 10), cy = std::min(int(760 * scale), h * 9 / 10);
    if (!CreateWindowExW(WS_EX_ACCEPTFILES, wc.lpszClassName, L"BPTView", WS_OVERLAPPEDWINDOW,
                         area.left + (w - cx) / 2, area.top + (h - cy) / 2,
                         cx, cy, nullptr, nullptr, instance, this)) return false;

    // Decode the launch photo while the UI thread prepares the renderer and controls.
    int argc = 0;
    auto argv = CommandLineToArgvW(GetCommandLineW(), &argc);
    if (argc > 1) {
        wchar_t file[MAX_PATH];
        DWORD length = GetFullPathNameW(argv[1], ARRAYSIZE(file), file, nullptr);
        if (length && length < ARRAYSIZE(file)) Open(file);
    }
    LocalFree(argv);
    quickStart = worker.joinable();
    if (!InitText()) return false;
    INITCOMMONCONTROLSEX controls{sizeof(controls), ICC_WIN95_CLASSES};
    InitCommonControlsEx(&controls);
    BOOL dark = TRUE;
    DwmSetWindowAttribute(window, 20, &dark, sizeof(dark));
    tooltip = CreateWindowExW(WS_EX_TOPMOST, TOOLTIPS_CLASSW, nullptr,
                               WS_POPUP | TTS_ALWAYSTIP | TTS_NOPREFIX,
                               0, 0, 0, 0, window, nullptr, instance, nullptr);
    Resize();
    ShowWindow(window, show);
    return true;
}

int WINAPI wWinMain(HINSTANCE instance, HINSTANCE, PWSTR, int show) {
    if (FAILED(CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED))) return 1;
    {
        Viewer viewer;
        if (!viewer.Create(instance, show)) {
            MessageBoxW(nullptr, L"Couldn’t start the photo viewer.", L"BPTView", MB_ICONERROR);
            return 1;
        }
        MSG msg;
        while (GetMessageW(&msg, nullptr, 0, 0) > 0) {
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
    }
    CoUninitialize();
    return 0;
}
