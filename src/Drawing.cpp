#include "Viewer.h"

#include <commdlg.h>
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
    case Tool::Rectangle:
        target->DrawRectangle(RectF(std::min(a.x,b.x), std::min(a.y,b.y),
                                    std::max(a.x,b.x), std::max(a.y,b.y)), brush, w);
        break;
    case Tool::Ellipse:
        target->DrawEllipse(Ellipse({(a.x+b.x)/2, (a.y+b.y)/2},
                                    std::abs(a.x-b.x)/2, std::abs(a.y-b.y)/2), brush, w);
        break;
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
    if (stroke.tool != Tool::Pen && a.x == b.x && a.y == b.y) return;
    if ((stroke.tool == Tool::Rectangle || stroke.tool == Tool::Ellipse) && (a.x == b.x || a.y == b.y)) return;
    history.push_back({edit, photo.marks.size()});
    redo.clear();
    photo.marks.push_back(std::move(stroke));
    Refresh();
}

void Viewer::PickColor() {
    static COLORREF custom[16]{};
    CHOOSECOLORW chooser{};
    chooser.lStructSize = sizeof(chooser);
    chooser.hwndOwner = window;
    chooser.lpCustColors = custom;
    chooser.rgbResult = RGB(stroke.color >> 16, stroke.color >> 8, stroke.color);
    chooser.Flags = CC_RGBINIT | CC_FULLOPEN;
    if (ChooseColorW(&chooser))
        stroke.color = RGB(GetBValue(chooser.rgbResult), GetGValue(chooser.rgbResult), GetRValue(chooser.rgbResult));
}

void Viewer::ThicknessMenu(Box box) {
    POINT anchor{LONG(box.left * dpi), LONG((box.top - 4) * dpi)};
    ClientToScreen(window, &anchor);
    HMENU menu = CreatePopupMenu();
    for (int px : {1, 2, 4, 8, 16, 32, 64}) {
        const auto label = std::to_wstring(px) + L" px";
        AppendMenuW(menu, MF_STRING | (stroke.thickness == px ? MF_CHECKED : 0), px, label.c_str());
    }
    UINT choice = TrackPopupMenu(menu, TPM_LEFTALIGN | TPM_BOTTOMALIGN | TPM_RETURNCMD,
                                 anchor.x, anchor.y, 0, window, nullptr);
    DestroyMenu(menu);
    if (choice) stroke.thickness = float(choice);
}
