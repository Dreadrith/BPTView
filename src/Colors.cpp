#include "Colors.h"

#include <windowsx.h>
#include <algorithm>
#include <cmath>
#include <cwchar>
#include <cwctype>
#include <vector>

namespace {
constexpr UINT32 palette[] = {
    0x000000, 0xFFFFFF, 0xF54040, 0xFF892E, 0xFFDA19, 0x34C759, 0x20D8CB, 0x2887FF, 0x9751EB, 0xFF4896,
    0x525861, 0xB9C0CA, 0xFFAAAB, 0xFFCB99, 0xFFF68D, 0xA3EE9A, 0x91F3E8, 0x94CEFF, 0xCCABFF, 0xFFB2D9
};
std::vector<UINT32> recent;
constexpr COLORREF background = RGB(32, 35, 40), light = RGB(230, 233, 238), mint = RGB(118, 227, 198);

// Use the dialog's font and DPI scale for both drawing and hit testing.
RECT Box(HWND dlg, int x, int y, int w, int h) {
    RECT r{x, y, x+w, y+h};
    MapDialogRect(dlg, &r);
    return r;
}

RECT Chip(HWND dlg, int i) {
    if (i >= 20) return Box(dlg, 40 + 15*(i-20), 120, 11, 11);
    return Box(dlg, 9 + 15*(i%10), 86 + 16*(i/10), 11, 11);
}

UINT32 Swatch(int i) { return i < 20 ? palette[i] : recent[i-20]; }

// The whole saturation/brightness field shares the same three hue coefficients.
struct Hue {
    float red, green, blue;

    explicit Hue(float h) {
        auto channel = [h](float offset) {
            const float k = std::fmod(h + offset, 6.f);
            return std::clamp(std::min(k, 4-k), 0.f, 1.f);
        };
        red = channel(5);
        green = channel(3);
        blue = channel(1);
    }

    UINT32 Color(float saturation, float value) const {
        auto channel = [&](float k) { return UINT(255 * value * (1 - saturation * k) + .5f); };
        return (channel(red) << 16) | (channel(green) << 8) | channel(blue);
    }
};

struct Gradient {
    std::vector<UINT32> pixels;
    int width = 0, height = 0;
    std::optional<float> hue;

    void Draw(HDC dc, RECT area, std::optional<float> selectedHue = {}) {
        const int w = area.right - area.left, h = area.bottom - area.top;
        if (w != width || h != height || hue != selectedHue) {
            width = w;
            height = h;
            hue = selectedHue;
            pixels.resize(w * h);
            const Hue field(hue.value_or(0));
            for (int y = 0; y < h; ++y) {
                const float t = float(y) / (h - 1);
                auto row = pixels.data() + y * w;
                if (hue) {
                    for (int x = 0; x < w; ++x) row[x] = field.Color(float(x) / (w - 1), 1 - t);
                } else {
                    std::fill_n(row, w, Hue(6 * t).Color(1, 1));
                }
            }
        }
        BITMAPINFO info{};
        info.bmiHeader = {sizeof(BITMAPINFOHEADER), w, -h, 1, 32, BI_RGB};
        SetDIBitsToDevice(dc, area.left, area.top, w, h, 0, 0, 0, h, pixels.data(), &info, DIB_RGB_COLORS);
    }
};

struct Picker {
    POINT anchor;
    bool allowNone;
    UINT32 color = 0;
    float hue = 0, saturation = 0, value = 0;
    RECT field{}, strip{};
    Gradient spectrum, rainbow;
    bool draggingHue = false, updatingHex = false;

    void Layout(HWND dlg) {
        field = Box(dlg, 8, 8, 130, 71);
        strip = Box(dlg, 145, 8, 11, 71);
    }

    void Select(UINT32 rgb) {
        color = rgb;
        const float r = float(rgb >> 16), g = float((rgb >> 8) & 255), b = float(rgb & 255);
        const float high = std::max({r,g,b}), range = high - std::min({r,g,b});
        value = high / 255;
        saturation = high ? range / high : 0;
        if (!range) return;
        hue = high == r ? (g-b)/range : high == g ? 2 + (b-r)/range : 4 + (r-g)/range;
        if (hue < 0) hue += 6;
    }

    void Preview(HWND dlg) {
        wchar_t hex[8];
        swprintf_s(hex, L"#%06X", color);
        updatingHex = true;
        SetDlgItemTextW(dlg, IDC_HEX, hex);
        updatingHex = false;
        EnableWindow(GetDlgItem(dlg, IDOK), TRUE);
        InvalidateRect(dlg, nullptr, FALSE);
    }

    void Drag(HWND dlg, POINT p) {
        auto fraction = [](LONG x, LONG a, LONG b) { return std::clamp(float(x-a)/(b-a-1), 0.f, 1.f); };
        if (draggingHue) hue = 6 * fraction(p.y, strip.top, strip.bottom);
        else {
            saturation = fraction(p.x, field.left, field.right);
            value = 1 - fraction(p.y, field.top, field.bottom);
        }
        const auto rgb = Hue(hue).Color(saturation, value);
        if (rgb != color || !IsWindowEnabled(GetDlgItem(dlg, IDOK))) {
            color = rgb;
            Preview(dlg);
        } else {
            // Black and gray can keep the same hex value while the selector moves.
            InvalidateRect(dlg, nullptr, FALSE);
        }
    }

    void Paint(HWND dlg, HDC window) {
        RECT bounds;
        GetClientRect(dlg, &bounds);
        // Present the background, gradients and selection markers together.
        HDC dc = CreateCompatibleDC(window);
        HBITMAP buffer = CreateCompatibleBitmap(window, bounds.right, bounds.bottom);
        auto previous = SelectObject(dc, buffer);
        auto brush = static_cast<HBRUSH>(GetStockObject(DC_BRUSH));
        SetDCBrushColor(dc, background);
        FillRect(dc, &bounds, brush);
        spectrum.Draw(dc, field, hue);
        rainbow.Draw(dc, strip);
        auto frame = [&](RECT r) {
            InflateRect(&r, 2, 2);
            FrameRect(dc, &r, static_cast<HBRUSH>(GetStockObject(BLACK_BRUSH)));
            InflateRect(&r, -1, -1);
            FrameRect(dc, &r, static_cast<HBRUSH>(GetStockObject(WHITE_BRUSH)));
        };
        const LONG x = field.left + std::lround(saturation * (field.right-field.left-1));
        const LONG y = field.top + std::lround((1-value) * (field.bottom-field.top-1));
        const LONG bar = strip.top + std::lround(hue/6 * (strip.bottom-strip.top-1));
        const LONG radius = (strip.right-strip.left)/4;
        frame({x-radius, y-radius, x+radius, y+radius});
        frame({strip.left-1, bar-1, strip.right+1, bar+2});
        auto sample = [&](RECT r, UINT32 rgb) {
            SetDCBrushColor(dc, RGB(rgb >> 16, rgb >> 8, rgb));
            FillRect(dc, &r, brush);
            if (color == rgb) frame(r);
        };
        for (int i = 0; i < 20 + int(recent.size()); ++i) sample(Chip(dlg, i), Swatch(i));
        sample(Box(dlg, 9, 139, 15, 12), color);
        BitBlt(window, 0, 0, bounds.right, bounds.bottom, dc, 0, 0, SRCCOPY);
        SelectObject(dc, previous);
        DeleteObject(buffer);
        DeleteDC(dc);
    }
};

INT_PTR CALLBACK ColorDialog(HWND dlg, UINT msg, WPARAM w, LPARAM l) {
    auto picker = reinterpret_cast<Picker*>(GetWindowLongPtrW(dlg, DWLP_USER));
    if (msg == WM_INITDIALOG) {
        picker = reinterpret_cast<Picker*>(l);
        SetWindowLongPtrW(dlg, DWLP_USER, l);
        RECT r;
        GetWindowRect(dlg, &r);
        MONITORINFO monitor{sizeof(monitor)};
        GetMonitorInfoW(MonitorFromPoint(picker->anchor, MONITOR_DEFAULTTONEAREST), &monitor);
        const auto& area = monitor.rcWork;
        const LONG width = r.right-r.left, height = r.bottom-r.top;
        SetWindowPos(dlg, nullptr, std::clamp(picker->anchor.x-width/2, area.left, area.right-width),
                     std::max(area.top, picker->anchor.y-height), 0, 0, SWP_NOSIZE | SWP_NOZORDER);
        picker->Layout(dlg);
        if (!picker->allowNone) ShowWindow(GetDlgItem(dlg, IDC_NOFILL), SW_HIDE);
        SendDlgItemMessageW(dlg, IDC_HEX, EM_SETLIMITTEXT, 7, 0);
        picker->Preview(dlg);
        return TRUE;
    }
    if (!picker) return FALSE;
    const POINT p{GET_X_LPARAM(l), GET_Y_LPARAM(l)};
    switch (msg) {
    case WM_SIZE:
        picker->Layout(dlg);
        return FALSE;
    case WM_COMMAND:
        if (LOWORD(w) == IDC_HEX && HIWORD(w) == EN_CHANGE) {
            if (picker->updatingHex) return TRUE;
            wchar_t input[8];
            GetDlgItemTextW(dlg, IDC_HEX, input, ARRAYSIZE(input));
            const auto hex = input + (input[0] == L'#');
            const bool valid = wcslen(hex) == 6 && std::all_of(hex, hex+6, [](wchar_t c) { return iswxdigit(c); });
            EnableWindow(GetDlgItem(dlg, IDOK), valid);
            if (valid) {
                const auto rgb = UINT32(wcstoul(hex, nullptr, 16));
                if (rgb != picker->color) picker->Select(rgb);
                InvalidateRect(dlg, nullptr, FALSE);
            }
        } else if (LOWORD(w) == IDCANCEL || LOWORD(w) == IDC_NOFILL ||
                   (LOWORD(w) == IDOK && IsWindowEnabled(GetDlgItem(dlg, IDOK))))
            EndDialog(dlg, LOWORD(w));
        return TRUE;
    case WM_LBUTTONDOWN:
        picker->draggingHue = PtInRect(&picker->strip, p);
        if (picker->draggingHue || PtInRect(&picker->field, p)) {
            SetCapture(dlg);
            picker->Drag(dlg, p);
        } else for (int i = 0; i < 20 + int(recent.size()); ++i) {
            const auto r = Chip(dlg, i);
            if (PtInRect(&r, p)) {
                picker->Select(Swatch(i));
                picker->Preview(dlg);
                break;
            }
        }
        return TRUE;
    case WM_MOUSEMOVE: if (GetCapture() == dlg) picker->Drag(dlg, p); return TRUE;
    case WM_LBUTTONUP: if (GetCapture() == dlg) ReleaseCapture(); return TRUE;
    case WM_ERASEBKGND: return TRUE;
    case WM_PAINT: {
        PAINTSTRUCT paint;
        picker->Paint(dlg, BeginPaint(dlg, &paint));
        EndPaint(dlg, &paint);
        return TRUE;
    }
    case WM_CTLCOLORSTATIC: case WM_CTLCOLOREDIT: {
        auto dc = reinterpret_cast<HDC>(w);
        const auto fill = msg == WM_CTLCOLORSTATIC ? background : RGB(51, 57, 65);
        SetTextColor(dc, light);
        SetBkColor(dc, fill);
        SetDCBrushColor(dc, fill);
        return INT_PTR(GetStockObject(DC_BRUSH));
    }
    case WM_DRAWITEM: {
        const auto& item = *reinterpret_cast<DRAWITEMSTRUCT*>(l);
        const bool accent = item.CtlID == IDOK && !(item.itemState & ODS_DISABLED);
        auto dc = item.hDC;
        SetDCBrushColor(dc, accent ? mint : RGB(55, 61, 70));
        RECT r = item.rcItem;
        FillRect(dc, &r, static_cast<HBRUSH>(GetStockObject(DC_BRUSH)));
        SetTextColor(dc, accent ? background : item.itemState & ODS_DISABLED ? RGB(116,125,136) : light);
        SetBkMode(dc, TRANSPARENT);
        wchar_t label[16];
        GetWindowTextW(item.hwndItem, label, ARRAYSIZE(label));
        DrawTextW(dc, label, -1, &r, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
        if (item.itemState & ODS_FOCUS) DrawFocusRect(dc, &r);
        return TRUE;
    }
    }
    return FALSE;
}
}

bool PickDrawingColor(HWND owner, POINT anchor, bool allowNone, std::optional<UINT32>& value) {
    Picker picker{anchor, allowNone};
    picker.Select(value.value_or(0xFFFFFF));
    const auto result = DialogBoxParamW(GetModuleHandleW(nullptr), MAKEINTRESOURCEW(IDD_COLORS),
                                        owner, ColorDialog, LPARAM(&picker));
    if (result == IDC_NOFILL) value.reset();
    else if (result == IDOK) {
        value = picker.color;
        recent.erase(std::remove(recent.begin(), recent.end(), picker.color), recent.end());
        recent.insert(recent.begin(), picker.color);
        if (recent.size() > 8) recent.pop_back();
    } else return false;
    return true;
}
