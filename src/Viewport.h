#pragma once

#include <d2d1.h>

struct Edit {
    RECT crop{};
    int turns = 0;
};

class Viewport {
public:
    float zoom = 1;
    RECT selection{};
    bool cropping = false;

    void Resize(float width, float height, float dpiScale, bool full);
    void SetEdit(Edit edit);
    void Fit();
    void ZoomTo(float scale, D2D1_POINT_2F anchor);
    D2D1_RECT_F Bounds() const;

    void StartCrop();
    void SetAspect(SIZE ratio);
    D2D1_RECT_F SelectionBounds() const;
    Edit Cropped() const;

    LPCWSTR CursorAt(D2D1_POINT_2F p) const;
    void BeginDrag(D2D1_POINT_2F p, bool zoomDrag = false);
    bool Zooming() const { return action == Zoom; }
    void Drag(D2D1_POINT_2F p, bool alt);
    void EndDrag();

private:
    Edit current{};
    SIZE pixels{}; // After applying the existing crop and rotation.
    float width = 0, height = 0, dpi = 1;
    bool fitted = true, fullscreen = false;
    D2D1_POINT_2F pan{};

    enum { Idle = 0, Left = 1, Right = 2, Top = 4, Bottom = 8, Pan = 16, Move = 32, Draw = 64, Zoom = 128 };
    int action = Idle;
    float startZoom = 1;
    D2D1_POINT_2F start{}, startPan{}, last{};
    RECT startSelection{};
    SIZE aspect{};
    double locked = 0;

    float FitScale() const;
    void ClampPan();
    int Hit(D2D1_POINT_2F p) const;
    void Constrain(int edges);
};
