#include "Viewer.h"

#include <commctrl.h>
#include <algorithm>
#include <cmath>

using namespace D2D1;
using A = Action;

namespace {
constexpr UINT32 mint = 0x76E3C6;
constexpr UINT32 light = 0xE6E9EE;

struct Ratio {
    LPCWSTR name;
    SIZE size;
};
constexpr Ratio ratios[] = {
    {L"Freeform", {}}, {L"1:1", {1, 1}},
    {L"3:2", {3, 2}}, {L"4:3", {4, 3}}, {L"5:4", {5, 4}}, {L"7:5", {7, 5}},
    {L"16:9", {16, 9}}, {L"16:10", {8, 5}},
    {L"2:3", {2, 3}}, {L"3:4", {3, 4}}, {L"4:5", {4, 5}}, {L"5:7", {5, 7}},
    {L"9:16", {9, 16}}, {L"10:16", {5, 8}}
};

Box Centered(float x, float y, float w, float h) {
    return {x - w/2, y - h/2, x + w/2, y + h/2};
}
}

void Viewer::ResetCrop() {
    view.StartCrop();
    view.SetAspect(ratios[ratioIndex].size);
    Refresh();
}

void Viewer::RatioMenu(Box box) {
    POINT anchor{LONG(box.left * dpi), LONG((box.top - 4) * dpi)};
    ClientToScreen(window, &anchor);
    HMENU menu = CreatePopupMenu();
    for (unsigned i = 0; i < ARRAYSIZE(ratios); ++i) {
        if (i == 2 || i == 8) AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
        AppendMenuW(menu, MF_STRING | (ratioIndex == i ? MF_CHECKED : 0), i + 1, ratios[i].name);
    }
    UINT choice = TrackPopupMenu(menu, TPM_LEFTALIGN | TPM_BOTTOMALIGN | TPM_RETURNCMD,
                                 anchor.x, anchor.y, 0, window, nullptr);
    DestroyMenu(menu);
    if (choice && ratioIndex != choice - 1) {
        ratioIndex = choice - 1;
        view.SetAspect(ratios[ratioIndex].size);
        Refresh();
    }
}

void Viewer::Layout() {
    if (!tooltip) return;
    TOOLINFOW info{};
    info.cbSize = sizeof(info);
    info.hwnd = window;
    info.uFlags = TTF_SUBCLASS;
    for (const auto& b : buttons) {
        info.uId = UINT_PTR(b.action);
        SendMessageW(tooltip, TTM_DELTOOLW, 0, LPARAM(&info));
    }
    buttons.clear();
    auto add = [&](A action, float x, LPCWSTR hint, bool enabled = true, float w = 36.f) {
        const Box box = photo.pixels ? Centered(x, height - bar / 2, w, 36)
                                     : Centered(width / 2, height / 2 + 70, 172, 46);
        buttons.push_back({action, box, hint, enabled && !worker.joinable()});
        if (photo.pixels && !ShowBar()) return;
        info.uId = UINT_PTR(action);
        info.rect = {LONG(box.left * dpi), LONG(box.top * dpi), LONG(box.right * dpi), LONG(box.bottom * dpi)};
        info.lpszText = const_cast<LPWSTR>(hint);
        SendMessageW(tooltip, TTM_ADDTOOLW, 0, LPARAM(&info));
    };
    if (view.cropping) {
        add(A::Reset, 34, L"Reset selection");
        add(A::Ratio, 121, L"Aspect ratio  ·  Hold Alt in Freeform to keep proportions", true, 118);
        add(A::Copy, width - 230, L"Copy selection  (Ctrl+C)");
        add(A::Cancel, width - 166, fullscreen ? L"Cancel crop" : L"Cancel crop  (Esc)", true, 80);
        add(A::Apply, width - 68, L"Apply crop  (Enter)", true, 104);
        return;
    }
    if (drawing) {
        const bool shape = stroke.tool == Tool::Rectangle || stroke.tool == Tool::Ellipse;
        const bool font = stroke.tool == Tool::Text;
        const float doneWidth = width < 720 ? 40.f : 104.f;
        const float end = width - 16 - doneWidth;
        add(A::Pen, 34, L"Pen");
        add(A::Line, 74, L"Line");
        add(A::Arrow, 114, L"Arrow");
        add(A::Rectangle, 154, L"Rectangle");
        add(A::Ellipse, 194, L"Ellipse");
        add(A::Text, 234, L"Text  ·  Click to type, Enter to finish, Esc to cancel");
        add(A::Color, 288, shape ? L"Outline color" : font ? L"Text color" : L"Line color");
        if (shape) add(A::Fill, 328, L"Fill color or no fill");
        add(A::Thickness, shape ? 396.f : 356.f, font ? L"Text size" : L"Line thickness", true, 84);
        add(A::Undo, end - 112, L"Undo  (Ctrl+Z)", !history.empty() || !draft.empty());
        add(A::Redo, end - 72, L"Redo  (Ctrl+Y)", !redo.empty() && draft.empty());
        add(A::Copy, end - 32, L"Copy image  (Ctrl+C)");
        add(A::Done, end + doneWidth / 2, L"Finish drawing  (Enter)", true, doneWidth);
        return;
    }
    const bool narrow = width < 780;
    add(A::Open, narrow ? 26.f : 34.f, L"Open photo  (Ctrl+O)");
    if (!photo.pixels) return;
    add(A::Previous, narrow ? 70.f : 90.f, L"Previous photo  (←)", index > 0);
    add(A::Next, narrow ? 108.f : 202.f, L"Next photo  (→)", index + 1 < files.size());
    const bool compact = width < 880;
    const float saveWidth = compact ? 40.f : 128.f;
    const float saveLeft = width - 48 - saveWidth;
    const float spacing = width < 700 ? 32.f : 38.f;
    const float undoX = saveLeft - 24 - 6 * spacing;
    const float center = photo.gif ? (narrow ? 222.f : 320.f) : std::min(width / 2, undoX - 116);
    add(A::Minus, center - 72, L"Zoom out  (−)");
    add(A::Actual, center - 20, L"Actual size  (1)", true, 62);
    add(A::Plus, center + 32, L"Zoom in  (+)");
    add(A::Fit, center + 72, L"Fit to window  (0)");
    if (photo.gif) {
        const float playWidth = compact ? 40.f : 104.f;
        const float playLeft = width - 16 - (photo.frameCount > 1 ? playWidth : 0.f);
        if (Paused()) {
            const float start = center + 96;
            const float end = playLeft - 136;
            add(A::FrameBack, start + 18, L"Previous frame  (,)");
            add(A::Timeline, (start + end) / 2, L"Choose frame  (← / → when focused)", true, end - start - 72);
            timeline = buttons.back().box;
            add(A::FrameForward, end - 18, L"Next frame  (.)");
        }
        add(A::Copy, playLeft - 26, L"Copy current frame  (Ctrl+C)");
        if (photo.frameCount > 1)
            add(A::Playback, playLeft + playWidth / 2, playing ? L"Pause  (Space)" : L"Play  (Space)", true, playWidth);
        return;
    }
    const float size = std::min(36.f, spacing);
    add(A::Undo, undoX, L"Undo  (Ctrl+Z)", !history.empty(), size);
    add(A::Redo, undoX + spacing, L"Redo  (Ctrl+Y)", !redo.empty(), size);
    add(A::Left, undoX + 2 * spacing, L"Rotate left  (Shift+R)", true, size);
    add(A::Right, undoX + 3 * spacing, L"Rotate right  (R)", true, size);
    add(A::Crop, undoX + 4 * spacing, L"Crop  (C)", true, size);
    add(A::Draw, undoX + 5 * spacing, L"Draw  (D)", true, size);
    add(A::Copy, undoX + 6 * spacing, L"Copy image  (Ctrl+C)", true, size);
    add(A::Save, saveLeft + saveWidth / 2, L"Save a copy  (Ctrl+S)", Dirty(), saveWidth);
    add(A::More, width - 32, L"Save options", Dirty(), 32);
}

Action Viewer::Hit(Point p) const {
    if (photo.pixels && !ShowBar()) return A::None;
    for (const auto& b : buttons) {
        const auto& r = b.box;
        if (b.enabled && p.x >= r.left && p.y >= r.top && p.x < r.right && p.y < r.bottom)
            return b.action;
    }
    return A::None;
}

void Viewer::DrawBar() {
    const float y = height - bar / 2;
    target->FillRectangle(RectF(0, height - bar, width, height), Ink(0x202328));
    target->FillRectangle(RectF(0, height - bar, width, height - bar + 1), Ink(0x30343A));
    if (view.cropping) {
        const RECT& r = view.selection;
        Label(Centered(width / 2 - 30, y, 200, 36),
              std::to_wstring(r.right - r.left) + L" × " + std::to_wstring(r.bottom - r.top) + L" px", light);
    } else if (drawing) {
        target->FillRectangle(Centered(261, y, 1, 22), Ink(0x3C4048));
    } else {
        target->FillRectangle(Centered(width < 780 ? 48.f : 62.f, y, 1, 22), Ink(0x3C4048));
        if (width >= 780 && !files.empty())
            Label(Centered(146, y, 82, 36), std::to_wstring(index + 1) + L" / " + std::to_wstring(files.size()),
                  0xC1C7D1);
    }
    for (const auto& b : buttons) DrawButton(b);
}

void Viewer::DrawButton(const Button& button) {
    const A a = button.action;
    auto r = button.box;
    float x = (r.left + r.right) / 2, y = (r.top + r.bottom) / 2;
    const bool accent = !photo.pixels || a == A::Apply || a == A::Save || a == A::More || a == A::Playback ||
                        a == A::Done || a == toolActions[size_t(stroke.tool)];
    const bool over = hover == a, down = over && pressed == a;
    const UINT32 color = !button.enabled ? 0x747D88 : accent ? 0x102A26 : light;
    if (accent || over) {
        const UINT32 fill = !button.enabled ? 0x2D3239 :
            accent ? (down ? 0x52C5A9 : over ? 0x94EBD4 : mint) : (down ? 0x424952 : 0x343A42);
        target->FillRoundedRectangle(RoundedRect(r, 7, 7), Ink(fill));
        if (a == A::Save) target->FillRectangle(RectF(r.right - 7, r.top, r.right, r.bottom), brush.Get());
        if (a == A::More) {
            target->FillRectangle(RectF(r.left, r.top, r.left + 7, r.bottom), brush.Get());
            target->FillRectangle(RectF(r.left, r.top + 7, r.left + 1, r.bottom - 7), Ink(color, .3f));
        }
    }
    if (focus == a) {
        Box outline{r.left - 2, r.top - 2, r.right + 2, r.bottom + 2};
        target->DrawRoundedRectangle(RoundedRect(outline, 8, 8), Ink(0xFFFFFF), 1);
    }
    auto caption = [&](LPCWSTR value, float offset) {
        Label({r.left + offset, r.top - 1, r.right, r.bottom - 1}, value, color, true);
    };
    if (!photo.pixels) { caption(L"Open photo", 28); x -= 48; }
    if (a == A::Save && r.right - r.left > 60) { caption(L"Save a copy", 26); x -= 44; }
    if (a == A::Apply || (a == A::Done && r.right - r.left > 60)) {
        caption(a == A::Apply ? L"Apply" : L"Done", 26);
        x -= 25;
    }
    if (a == A::Playback) {
        if (r.right - r.left > 60) {
            caption(playing ? L"Pause" : L"Play", 24);
            x -= 24;
        }
        if (playing) {
            target->FillRectangle(Centered(x - 3, y, 3, 13), Ink(color));
            target->FillRectangle(Centered(x + 3, y, 3, 13), brush.Get());
        } else {
            for (int i = 0; i < 11; ++i)
                target->FillRectangle(Centered(x - 4 + i, y, 1, 13.f - i * 1.2f), Ink(color));
        }
        return;
    }
    if (a == A::Timeline) {
        const float thumb = r.left + 6 + (r.right - r.left - 12) * (photo.frameNumber - 1) / (photo.frameCount - 1);
        target->FillRectangle(RectF(r.left + 6, y - 2, r.right - 6, y + 2), Ink(0x616B79));
        target->FillRectangle(RectF(r.left + 6, y - 2, thumb, y + 2), Ink(mint));
        target->FillEllipse(Ellipse({thumb, y}, 6, 6), Ink(mint));
        Label(Centered(r.right + 82, y, 92, 36),
              std::to_wstring(photo.frameNumber) + L" / " + std::to_wstring(photo.frameCount), light);
        return;
    }
    if (a == A::Color) {
        target->FillEllipse(Ellipse({x, y}, 10, 10), Ink(stroke.color));
        target->DrawEllipse(Ellipse({x, y}, 10, 10), Ink(light), 1);
        if (stroke.tool == Tool::Rectangle || stroke.tool == Tool::Ellipse)
            target->FillEllipse(Ellipse({x, y}, 5, 5), Ink(0x202328));
        return;
    }
    if (a == A::Fill) {
        const auto swatch = RoundedRect(Centered(x, y, 18, 18), 3, 3);
        if (stroke.fill) target->FillRoundedRectangle(swatch, Ink(*stroke.fill));
        else target->DrawLine({x - 8, y + 8}, {x + 8, y - 8}, Ink(0xFF6565), 2);
        target->DrawRoundedRectangle(swatch, Ink(light), 1);
        return;
    }
    if (a == A::Ratio || a == A::Thickness) {
        target->DrawRoundedRectangle(RoundedRect(r, 7, 7), Ink(0x464C56));
        const int size = int(stroke.tool == Tool::Text ? textSize : stroke.thickness);
        Label({r.left, r.top - 1, r.right - 21, r.bottom - 1},
              a == A::Ratio ? ratios[ratioIndex].name : std::to_wstring(size) + L" px", color, true);
        x = r.right - 17;
    }
    if (a == A::Cancel) { caption(L"Cancel", 0); return; }
    if (a == A::Actual) {
        Label(r, std::to_wstring(std::lround(view.zoom * 100)) + L"%", color, true);
        return;
    }

    // Icons use a 20 DIP square centered on the button.
    auto pen = Ink(color);
    auto line = [&](float x1, float y1, float x2, float y2) {
        Point start{x + x1, y + y1}, end{x + x2, y + y2};
        target->DrawLine(start, end, pen, 1.7f);
        target->FillEllipse(Ellipse(start, .85f, .85f), pen);
        target->FillEllipse(Ellipse(end, .85f, .85f), pen);
    };
    switch (a) {
    case A::Open:
        line(-9, 6, -9, -7); line(-9, -7, -3, -7); line(-3, -7, -1, -5);
        line(-1, -5, 7, -5); line(7, -5, 7, -2); line(-9, 6, 6, 6);
        line(-9, 6, -6, -2); line(-6, -2, 9, -2); line(9, -2, 6, 6);
        break;
    case A::Next: case A::Previous: case A::FrameBack: case A::FrameForward: {
        float d = a == A::Next || a == A::FrameForward ? 3.f : -3.f;
        line(-d, -6, d, 0); line(d, 0, -d, 6);
        if (a == A::FrameBack || a == A::FrameForward) line(2*d, -6, 2*d, 6);
        break;
    }
    case A::Minus: case A::Plus:
        line(-6, 0, 6, 0);
        if (a == A::Plus) line(0, -6, 0, 6);
        break;
    case A::Fit:
        for (float i : {-1.f, 1.f}) for (float j : {-1.f, 1.f}) {
            line(8*i, 3*j, 8*i, 7*j); line(8*i, 7*j, 4*i, 7*j);
        }
        break;
    case A::Undo: case A::Redo: case A::Reset: case A::Left: case A::Right: {
        const bool undo = a == A::Undo || a == A::Redo;
        const float d = a == A::Right || a == A::Redo ? -1.f : 1.f;
        const float radius = undo ? 5.f : 7.f;
        const float cx = undo ? 2.f : 0.f;
        const float tip = undo ? -8.f : -4.f;
        line(tip*d, 1-radius, (tip+3.5f)*d, -2.5f-radius);
        line(tip*d, 1-radius, (tip+3.5f)*d, 4.5f-radius);
        line(tip*d, 1-radius, cx*d, 1-radius);
        const float end = undo ? 90.f : 180.f;
        for (float i = -90; i < end; i += 15) {
            const float angle = i * .017453293f, next = (i + 15) * .017453293f;
            line((cx + std::cos(angle)*radius)*d, 1 + std::sin(angle)*radius,
                 (cx + std::cos(next)*radius)*d, 1 + std::sin(next)*radius);
        }
        if (undo) line(2*d, 6, -5*d, 6);
        break;
    }
    case A::Crop:
        line(-5, -9, -5, 5); line(-5, 5, 9, 5);
        line(-9, -5, 5, -5); line(5, -5, 5, 9);
        break;
    case A::Draw: case A::Pen:
        line(-8, 8, -7, 3); line(-7, 3, 4, -8); line(4, -8, 8, -4);
        line(8, -4, -3, 7); line(-3, 7, -8, 8); line(1, -5, 5, -1);
        break;
    case A::Line: case A::Arrow:
        line(-7, 7, 7, -7);
        if (a == A::Arrow) { line(-1, -7, 7, -7); line(7, -7, 7, 1); }
        break;
    case A::Rectangle: target->DrawRectangle(Centered(x, y, 16, 12), pen, 1.7f); break;
    case A::Ellipse: target->DrawEllipse(Ellipse({x, y}, 8, 6), pen, 1.7f); break;
    case A::Text:
        line(-7, -5, -7, -8); line(-7, -8, 7, -8); line(7, -8, 7, -5);
        line(0, -8, 0, 8); line(-4, 8, 4, 8);
        break;
    case A::Copy:
        if (copied) { Ink(mint); line(-6, 0, -2, 4); line(-2, 4, 6, -5); }
        else {
            target->DrawRoundedRectangle(RoundedRect(Centered(x + 2, y + 2, 11, 13), 2, 2), pen, 1.7f);
            line(-8, 4, -8, -8); line(-8, -8, 3, -8);
        }
        break;
    case A::Save:
        line(-7, -7, 3, -7); line(3, -7, 7, -3); line(7, -3, 7, 7);
        line(7, 7, -7, 7); line(-7, 7, -7, -7); line(-3, -7, -3, -2);
        line(-3, -2, 2, -2); line(2, -2, 2, -7);
        line(-3, 7, -3, 2); line(-3, 2, 3, 2); line(3, 2, 3, 7);
        break;
    case A::More: case A::Ratio: case A::Thickness: line(-4, -2, 0, 2); line(0, 2, 4, -2); break;
    case A::Apply: case A::Done: line(-6, 0, -2, 4); line(-2, 4, 6, -5); break;
    default: break;
    }
}
