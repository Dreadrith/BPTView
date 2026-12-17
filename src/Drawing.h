#pragma once

#include <d2d1.h>
#include <dwrite.h>
#include <wrl/client.h>
#include <optional>
#include <vector>

enum class Tool { Pen, Line, Arrow, Rectangle, Ellipse, Text };

struct Mark {
    Tool tool = Tool::Pen;
    UINT32 color = 0xF54040;
    std::optional<UINT32> fill;
    float thickness = 4;
    std::vector<D2D1_POINT_2F> points; // Original image coordinates, before cropping or rotation.
    Microsoft::WRL::ComPtr<IDWriteTextLayout> label;
    int textTurns = 0;
};

void DrawMark(ID2D1RenderTarget* target, ID2D1SolidColorBrush* brush, const Mark& mark);
