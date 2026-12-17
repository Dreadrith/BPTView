#include "Viewport.h"

#include <algorithm>
#include <cmath>

void Viewport::Resize(float w, float h, float dpiScale, bool full) {
    if (dpiScale <= 0) return;
    width = w;
    height = h;
    fullscreen = full;
    pan.x *= dpi / dpiScale;
    pan.y *= dpi / dpiScale;
    dpi = dpiScale;
    if (fitted) Fit();
    else ClampPan();
}

void Viewport::SetEdit(Edit edit) {
    current = edit;
    pixels = {edit.crop.right - edit.crop.left, edit.crop.bottom - edit.crop.top};
    if (edit.turns % 2) std::swap(pixels.cx, pixels.cy);
    selection = {0, 0, pixels.cx, pixels.cy};
    cropping = false;
    Fit();
}

float Viewport::FitScale() const {
    if (!pixels.cx || !pixels.cy) return 1;
    const float margin = fullscreen && !cropping ? 0.f : 24.f;
    const float x = std::max(1.f, width - margin) / pixels.cx;
    const float y = std::max(1.f, height - margin) / pixels.cy;
    return std::min(cropping || fullscreen ? 64.f : 1.f, dpi * std::min(x, y));
}

void Viewport::Fit() {
    EndDrag();
    fitted = true;
    zoom = FitScale();
    pan = {};
}

void Viewport::ClampPan() {
    const float dx = std::max(0.f, (pixels.cx * zoom / dpi - width) / 2);
    const float dy = std::max(0.f, (pixels.cy * zoom / dpi - height) / 2);
    pan.x = std::clamp(pan.x, -dx, dx);
    pan.y = std::clamp(pan.y, -dy, dy);
}

void Viewport::ZoomTo(float scale, D2D1_POINT_2F anchor) {
    if (cropping || !pixels.cx || !pixels.cy) return;
    scale = std::clamp(scale, std::min(.05f, FitScale()), 64.f);
    const float ratio = scale / zoom;
    pan.x += (anchor.x - width / 2 - pan.x) * (1 - ratio);
    pan.y += (anchor.y - height / 2 - pan.y) * (1 - ratio);
    zoom = scale;
    fitted = false;
    ClampPan();
}

D2D1_RECT_F Viewport::Bounds() const {
    const float w = pixels.cx * zoom, h = pixels.cy * zoom;
    // Align the image origin to a physical pixel to keep 100% sharp.
    const float x = std::round((width / 2 + pan.x) * dpi - w / 2) / dpi;
    const float y = std::round((height / 2 + pan.y) * dpi - h / 2) / dpi;
    return {x, y, x + w / dpi, y + h / dpi};
}

void Viewport::StartCrop() {
    if (!pixels.cx || !pixels.cy) return;
    cropping = true;
    aspect = {};
    selection = {0, 0, pixels.cx, pixels.cy};
    Fit();
}

void Viewport::SetAspect(SIZE ratio) {
    aspect = ratio;
    if (!aspect.cx) return; // Freeform keeps the current selection.
    selection = {0, 0, pixels.cx, pixels.cy};
    Constrain(0);
}

void Viewport::Constrain(int edges) {
    if (!aspect.cx && !locked) return;
    RECT& r = selection;
    const double ratio = aspect.cx ? double(aspect.cx) / aspect.cy : locked;
    const bool horizontal = (edges & (Left | Right)) != 0;
    const bool vertical = (edges & (Top | Bottom)) != 0;

    // Keep the opposite corner fixed. A single edge grows both sides of the other axis.
    const LONG cx2 = r.left + r.right, cy2 = r.top + r.bottom;
    const LONG maxW = edges & Left ? r.right : edges & Right ? pixels.cx - r.left :
                      std::min(cx2, pixels.cx * 2 - cx2);
    const LONG maxH = edges & Top ? r.bottom : edges & Bottom ? pixels.cy - r.top :
                      std::min(cy2, pixels.cy * 2 - cy2);
    const double w = r.right - r.left, h = r.bottom - r.top;
    double desired = horizontal ? w : h * ratio;
    if (horizontal && vertical) desired = (w * ratio + h) * ratio / (ratio * ratio + 1);
    desired = std::min({desired, double(maxW), maxH * ratio});

    LONG newW, newH;
    if (aspect.cx && maxW >= aspect.cx && maxH >= aspect.cy) {
        // Whole multiples keep preset dimensions exact, including on the saved file.
        LONG units = std::clamp(std::lround(desired / aspect.cx), 1L,
                                std::min(maxW / aspect.cx, maxH / aspect.cy));
        newW = units * aspect.cx;
        newH = units * aspect.cy;
    } else {
        newW = std::max(1L, std::lround(desired));
        newH = std::max(1L, std::lround(desired / ratio));
    }
    const LONG x = edges & Left ? r.right - newW : edges & Right ? r.left : (cx2 - newW) / 2;
    const LONG y = edges & Top ? r.bottom - newH : edges & Bottom ? r.top : (cy2 - newH) / 2;
    r = {x, y, x + newW, y + newH};
}

D2D1_RECT_F Viewport::SelectionBounds() const {
    const auto image = Bounds();
    const float scale = zoom / dpi;
    return {image.left + selection.left * scale, image.top + selection.top * scale,
            image.left + selection.right * scale, image.top + selection.bottom * scale};
}

Edit Viewport::Cropped() const {
    if (!cropping) return current;
    RECT rect = selection;
    auto size = pixels;
    // Undo the quarter turns to recover the original source pixel coordinates.
    for (int i = 0; i < current.turns; ++i) {
        rect = {rect.top, size.cx - rect.right, rect.bottom, size.cx - rect.left};
        std::swap(size.cx, size.cy);
    }
    OffsetRect(&rect, current.crop.left, current.crop.top);
    return {rect, current.turns};
}

int Viewport::Hit(D2D1_POINT_2F p) const {
    if (!pixels.cx || !pixels.cy) return Idle;
    const auto image = Bounds();
    const bool inside = p.x >= image.left && p.x <= image.right &&
                        p.y >= image.top && p.y <= image.bottom;
    if (!cropping)
        return inside && (pixels.cx * zoom > width * dpi || pixels.cy * zoom > height * dpi)
            ? Pan : Idle;

    const auto r = SelectionBounds();
    constexpr float grip = 8;
    if (p.x < r.left - grip || p.x > r.right + grip || p.y < r.top - grip || p.y > r.bottom + grip)
        return inside ? Draw : Idle;

    const float dx = std::min(grip, (r.right - r.left) / 4);
    const float dy = std::min(grip, (r.bottom - r.top) / 4);
    int edge = p.x <= r.left + dx ? Left : p.x >= r.right - dx ? Right : Idle;
    edge |= p.y <= r.top + dy ? Top : p.y >= r.bottom - dy ? Bottom : Idle;
    if (edge) return edge;
    return selection.right - selection.left < pixels.cx || selection.bottom - selection.top < pixels.cy
        ? Move : Draw;
}

LPCWSTR Viewport::CursorAt(D2D1_POINT_2F p) const {
    switch (action == Idle ? Hit(p) : action) {
    case Zoom: return IDC_SIZENS;
    case Pan: return action == Pan ? IDC_SIZEALL : IDC_HAND;
    case Draw: return IDC_CROSS;
    case Move: return IDC_SIZEALL;
    case Left: case Right: return IDC_SIZEWE;
    case Top: case Bottom: return IDC_SIZENS;
    case Left | Top: case Right | Bottom: return IDC_SIZENWSE;
    case Right | Top: case Left | Bottom: return IDC_SIZENESW;
    default: return IDC_ARROW;
    }
}

void Viewport::BeginDrag(D2D1_POINT_2F p, bool zoomDrag) {
    action = zoomDrag ? Zoom : Hit(p);
    startZoom = zoom;
    last = start = p;
    startPan = pan;
    startSelection = selection;
}

void Viewport::Drag(D2D1_POINT_2F p, bool alt) {
    if (action == Idle) return;
    if (action == Zoom) {
        // Use the original view so reversing the drag retraces the same zoom and pan.
        pan = startPan;
        zoom = startZoom;
        ZoomTo(startZoom * std::exp2((start.y - p.y) / 160.f), start);
        return;
    }
    if (action == Pan) {
        pan = {startPan.x + p.x - start.x, startPan.y + p.y - start.y};
        ClampPan();
        return;
    }

    if (!aspect.cx && action != Move && alt != (locked != 0)) {
        locked = alt ? double(selection.right - selection.left) / (selection.bottom - selection.top) : 0;
        if (action != Draw) {
            startSelection = selection;
            start = last;
        }
    }
    last = p;
    const float toPixel = dpi / zoom;
    selection = startSelection;
    if (action == Draw) {
        const auto image = Bounds();
        auto point = [&](D2D1_POINT_2F q) -> POINT {
            return {std::clamp(std::lround((q.x - image.left) * toPixel), 0L, pixels.cx),
                    std::clamp(std::lround((q.y - image.top) * toPixel), 0L, pixels.cy)};
        };
        const POINT a = point(start), b = point(p);
        if (a.x != b.x && a.y != b.y) {
            selection = {std::min(a.x, b.x), std::min(a.y, b.y), std::max(a.x, b.x), std::max(a.y, b.y)};
            Constrain((a.x > b.x ? Left : Right) | (a.y > b.y ? Top : Bottom));
        }
        return;
    }

    const LONG dx = std::lround((p.x - start.x) * toPixel);
    const LONG dy = std::lround((p.y - start.y) * toPixel);
    RECT& r = selection;
    if (action == Move) {
        OffsetRect(&r, std::clamp(dx, -r.left, pixels.cx - r.right),
                      std::clamp(dy, -r.top, pixels.cy - r.bottom));
        return;
    }
    if (action & Left)   r.left = std::clamp(r.left + dx, 0L, r.right - 1);
    if (action & Right)  r.right = std::clamp(r.right + dx, r.left + 1, pixels.cx);
    if (action & Top)    r.top = std::clamp(r.top + dy, 0L, r.bottom - 1);
    if (action & Bottom) r.bottom = std::clamp(r.bottom + dy, r.top + 1, pixels.cy);
    Constrain(action);
}

void Viewport::EndDrag() {
    action = Idle;
    locked = 0;
}
