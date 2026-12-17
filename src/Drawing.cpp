#include "Viewer.h"
#include "Colors.h"

#include <algorithm>
#include <cmath>

using namespace D2D1;

void DrawMark(ID2D1RenderTarget* target, ID2D1SolidColorBrush* brush, const Mark& mark) {
    brush->SetColor(ColorF(mark.color));
    const auto& points = mark.points;
    const auto a = points.front(), b = points.back();
    const float w = mark.thickness;
    auto dot = [&](Point p) { target->FillEllipse(Ellipse(p, w / 2, w / 2), brush); };
    switch (mark.tool) {
    case Tool::Pen:
        dot(a);
        for (size_t i = 1; i < points.size(); ++i) {
            target->DrawLine(points[i-1], points[i], brush, w);
            dot(points[i]);
        }
        break;
    case Tool::Line: case Tool::Arrow: {
        target->DrawLine(a, b, brush, w);
        dot(a);
        dot(b);
        if (mark.tool == Tool::Line) break;
        const float dx = b.x - a.x, dy = b.y - a.y;
        const float length = std::hypot(dx, dy);
        if (!length) break;
        const float scale = std::min(.45f, (4 * w + 4) / length);
        for (float side : {-.55f, .55f}) {
            Point wing{b.x - scale * (dx + side * dy), b.y - scale * (dy - side * dx)};
            target->DrawLine(b, wing, brush, w);
            dot(wing);
        }
        break;
    }
    case Tool::Rectangle: {
        const auto rect = RectF(std::min(a.x, b.x), std::min(a.y, b.y),
                                std::max(a.x, b.x), std::max(a.y, b.y));
        if (mark.fill) {
            brush->SetColor(ColorF(*mark.fill));
            target->FillRectangle(rect, brush);
            brush->SetColor(ColorF(mark.color));
        }
        target->DrawRectangle(rect, brush, w);
        break;
    }
    case Tool::Ellipse: {
        const auto oval = Ellipse({(a.x+b.x)/2, (a.y+b.y)/2}, std::abs(a.x-b.x)/2, std::abs(a.y-b.y)/2);
        if (mark.fill) {
            brush->SetColor(ColorF(*mark.fill));
            target->FillEllipse(oval, brush);
            brush->SetColor(ColorF(mark.color));
        }
        target->DrawEllipse(oval, brush, w);
        break;
    }
    case Tool::Text: {
        if (!mark.label) break;
        // Text starts upright even on a rotated photo, then follows subsequent rotations.
        Matrix3x2F original;
        target->GetTransform(&original);
        target->SetTransform(Matrix3x2F::Rotation(-90.f * mark.textTurns, a) * original);
        target->DrawTextLayout(a, mark.label.Get(), brush, D2D1_DRAW_TEXT_OPTIONS_NO_SNAP);
        target->SetTransform(original);
        break;
    }
    }
}

// The same transform places the marks on screen and maps the pointer back to source pixels.
Matrix3x2F Viewer::MarkTransform() const {
    const auto bounds = view.Bounds();
    const auto& r = edit.crop;
    const float scale = view.zoom / dpi;
    return Matrix3x2F::Translation(-(r.left + r.right) / 2.f, -(r.top + r.bottom) / 2.f) *
           Matrix3x2F::Scale(scale, scale) * Matrix3x2F::Rotation(edit.turns * 90.f) *
           Matrix3x2F::Translation((bounds.left + bounds.right) / 2, (bounds.top + bounds.bottom) / 2);
}

void Viewer::AddPoint(Point p) {
    auto inverse = MarkTransform();
    inverse.Invert();
    p = inverse.TransformPoint(p);
    const auto& r = edit.crop;
    auto& points = stroke.points;
    if (points.empty() && (p.x < r.left || p.x > r.right || p.y < r.top || p.y > r.bottom)) return;
    p.x = std::clamp(p.x, float(r.left), float(r.right));
    p.y = std::clamp(p.y, float(r.top), float(r.bottom));
    if (!points.empty() && points.back().x == p.x && points.back().y == p.y) return;
    if (stroke.tool == Tool::Pen || points.size() < 2) points.push_back(p);
    else points.back() = p;
}

void Viewer::FinishMark() {
    const auto a = stroke.points.front(), b = stroke.points.back();
    if (stroke.tool != Tool::Pen && stroke.tool != Tool::Text && a.x == b.x && a.y == b.y) return;
    if ((stroke.tool == Tool::Rectangle || stroke.tool == Tool::Ellipse) && (a.x == b.x || a.y == b.y)) return;
    history.push_back({edit, photo.marks.size()});
    redo.clear();
    photo.marks.push_back(std::move(stroke));
    Refresh();
}

void Viewer::PickColor(Box box, bool fill) {
    POINT anchor{LONG((box.left + box.right) * dpi / 2), LONG((box.top - 4) * dpi)};
    ClientToScreen(window, &anchor);
    auto color = fill ? stroke.fill : std::optional<UINT32>(stroke.color);
    if (!PickDrawingColor(window, anchor, fill, color)) return;
    if (fill) stroke.fill = color;
    else stroke.color = *color;
}

void Viewer::ThicknessMenu(Box box) {
    POINT anchor{LONG(box.left * dpi), LONG((box.top - 4) * dpi)};
    ClientToScreen(window, &anchor);
    HMENU menu = CreatePopupMenu();
    const bool font = stroke.tool == Tool::Text;
    const std::initializer_list<int> fonts{8, 12, 16, 20, 24, 32, 48, 64, 96, 128, 192, 256};
    const std::initializer_list<int> widths{1, 2, 4, 8, 16, 32, 64};
    auto& size = font ? textSize : stroke.thickness;
    for (int px : font ? fonts : widths) {
        const auto label = std::to_wstring(px) + L" px";
        AppendMenuW(menu, MF_STRING | (size == px ? MF_CHECKED : 0), px, label.c_str());
    }
    UINT choice = TrackPopupMenu(menu, TPM_LEFTALIGN | TPM_BOTTOMALIGN | TPM_RETURNCMD,
                                 anchor.x, anchor.y, 0, window, nullptr);
    DestroyMenu(menu);
    if (choice) {
        size = float(choice);
        if (Typing()) UpdateText();
    }
}

void Viewer::UpdateText() {
    stroke.textTurns = edit.turns;
    const bool hadText = stroke.label != nullptr;
    stroke.label.Reset();
    if (hadText != !draft.empty()) Layout();
    if (draft.empty()) {
        Repaint();
        return;
    }
    ComPtr<IDWriteTextFormat> format;
    if (SUCCEEDED(text->CreateTextFormat(L"Segoe UI", nullptr, DWRITE_FONT_WEIGHT_SEMI_BOLD,
                                         DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL,
                                         textSize, L"", &format))) {
        format->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP);
        text->CreateTextLayout(draft.c_str(), UINT32(draft.size()), format.Get(), 100000, 1000, &stroke.label);
    }
    Repaint();
}

void Viewer::DrawCaret() {
    const auto origin = MarkTransform().TransformPoint(stroke.points.front());
    const float scale = view.zoom / dpi;
    float x = 0, y = 0;
    DWRITE_HIT_TEST_METRICS metrics{};
    if (stroke.label) stroke.label->HitTestTextPosition(UINT32(caret), FALSE, &x, &y, &metrics);
    const Point top{origin.x + x * scale, origin.y + y * scale};
    const Point bottom{top.x, top.y + std::max(8.f, scale * (metrics.height ? metrics.height : textSize))};
    target->DrawLine(top, bottom, Ink(0x000000), 3);
    target->DrawLine(top, bottom, Ink(0xFFFFFF), 1);
}

void Viewer::EndText(bool apply) {
    const bool commit = apply && !draft.empty() && stroke.label;
    draft.clear();
    caret = 0;
    if (commit) FinishMark();
    else {
        stroke.label.Reset();
        stroke.points.clear();
        Refresh();
    }
}

void Viewer::TextKey(UINT key) {
    if (key == VK_ESCAPE || key == VK_RETURN) {
        EndText(key == VK_RETURN);
        return;
    }
    if (GetKeyState(VK_CONTROL) < 0) {
        if (key == 'V' && OpenClipboard(window)) {
            HANDLE data = GetClipboardData(CF_UNICODETEXT);
            if (auto value = static_cast<const wchar_t*>(GlobalLock(data))) {
                const auto length = wcscspn(value, L"\r\n");
                draft.insert(caret, value, length);
                caret += length;
                GlobalUnlock(data);
                UpdateText();
            }
            CloseClipboard();
        } else if (key == 'C' || key == 'Z' || key == 'Y') {
            EndText(true);
            Key(key);
        }
        return;
    }
    // Keep both halves of a UTF-16 character together when moving or deleting.
    const size_t left = caret ? caret - (caret > 1 && IS_LOW_SURROGATE(draft[caret-1]) ? 2 : 1) : 0;
    const size_t right = caret == draft.size() ? caret :
        caret + (caret + 1 < draft.size() && IS_HIGH_SURROGATE(draft[caret]) ? 2 : 1);
    switch (key) {
    case VK_LEFT: caret = left; break;
    case VK_RIGHT: caret = right; break;
    case VK_HOME: caret = 0; break;
    case VK_END: caret = draft.size(); break;
    case VK_BACK: draft.erase(left, caret - left); caret = left; UpdateText(); break;
    case VK_DELETE: draft.erase(caret, right - caret); UpdateText(); break;
    default: return;
    }
    Repaint();
}
