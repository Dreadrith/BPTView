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

    void Resize(float width, float height, float dpiScale);
    void SetEdit(Edit edit);
    void Fit();
    void ZoomTo(float scale, D2D1_POINT_2F anchor);
    D2D1_RECT_F Bounds() const;

    void StartCrop();
    D2D1_RECT_F SelectionBounds() const;
    Edit Cropped() const;

    LPCWSTR CursorAt(D2D1_POINT_2F p) const;
    void BeginDrag(D2D1_POINT_2F p);
    void Drag(D2D1_POINT_2F p);
    void EndDrag();

private:
    Edit current{};
    SIZE pixels{}; // After applying the existing crop and rotation.
    float width = 0, height = 0, dpi = 1;
    bool fitted = true;
    D2D1_POINT_2F pan{};

    enum { Idle = 0, Left = 1, Right = 2, Top = 4, Bottom = 8, Pan = 16, Move = 32, Draw = 64 };
    int action = Idle;
    D2D1_POINT_2F start{}, startPan{};
    RECT startSelection{};

    float FitScale() const;
    void ClampPan();
    int Hit(D2D1_POINT_2F p) const;
};
