#include "Artwork.h"

#include <initializer_list>
#include <wrl/client.h>

using namespace D2D1;
using Microsoft::WRL::ComPtr;

void DrawArtwork(ID2D1RenderTarget* target, D2D1_POINT_2F center)
{
    ComPtr<ID2D1SolidColorBrush> brush;
    if (FAILED(target->CreateSolidColorBrush(ColorF(0u), &brush))) return;
    auto ink = [&](UINT32 rgb, float alpha = 1.f) {
        brush->SetColor(ColorF(rgb, alpha));
        return brush.Get();
    };

    ComPtr<ID2D1Factory> factory;
    target->GetFactory(&factory);
    auto shape = [&](UINT32 rgb, std::initializer_list<D2D1_POINT_2F> points) {
        ComPtr<ID2D1PathGeometry> path;
        ComPtr<ID2D1GeometrySink> sink;
        if (FAILED(factory->CreatePathGeometry(&path)) || FAILED(path->Open(&sink))) return;
        sink->BeginFigure(*points.begin(), D2D1_FIGURE_BEGIN_FILLED);
        sink->AddLines(points.begin() + 1, static_cast<UINT32>(points.size() - 1));
        sink->EndFigure(D2D1_FIGURE_END_CLOSED);
        if (SUCCEEDED(sink->Close())) target->FillGeometry(path.Get(), ink(rgb));
    };

    // Local coordinates describe the 160 x 108 image inside each print.
    Matrix3x2F original;
    target->GetTransform(&original);
    auto print = [&](float angle, float x, float y, UINT32 paper) {
        target->SetTransform(Matrix3x2F::Rotation(angle, Point2F(80, 54))
            * Matrix3x2F::Translation(center.x + x - 80, center.y + y - 54) * original);
        for (float i = 6; i > 0; --i) {
            auto bounds = RectF(-4-i, -1-i, 164+i, 115+i);
            target->FillRoundedRectangle(RoundedRect(bounds, 8+i, 8+i), ink(0, .055f));
        }
        target->FillRoundedRectangle(RoundedRect(RectF(-4, -4, 164, 112), 8, 8), ink(paper));
    };

    print(9, 7, -5, 0x869BAD);
    target->FillRoundedRectangle(RoundedRect(RectF(0, 0, 160, 108), 4, 4), ink(0x435D76));
    print(-6, -6, 5, 0xEFF7F7);

    const D2D1_GRADIENT_STOP colors[] = {
        {0, ColorF(0x2385B4)}, {.6f, ColorF(0x7DE1DF)}, {1, ColorF(0xFFEAC1)}
    };
    ComPtr<ID2D1GradientStopCollection> stops;
    ComPtr<ID2D1LinearGradientBrush> sky;
    auto frame = RoundedRect(RectF(0, 0, 160, 108), 4, 4);
    if (SUCCEEDED(target->CreateGradientStopCollection(colors, 3, &stops)) &&
        SUCCEEDED(target->CreateLinearGradientBrush(LinearGradientBrushProperties(
            Point2F(80, 0), Point2F(80, 68)), stops.Get(), &sky)))
        target->FillRoundedRectangle(frame, sky.Get());
    else
        target->FillRoundedRectangle(frame, ink(0x7DE1DF));
    target->FillEllipse(Ellipse(Point2F(119, 29), 18, 18), ink(0xFFEDB0, .18f));
    target->FillEllipse(Ellipse(Point2F(119, 29), 14, 14), ink(0xFFE59A));

    // Distant peaks, then the snowcapped ridge and its shadow.
    shape(0x70B5BC, {{0,48},{20,34},{52,58},{93,42},{114,57},{147,34},{160,40},{160,84},{0,84}});
    shape(0x347E9A, {{0,63},{23,47},{36,53},{59,76},{101,47},{131,64},{160,44},{160,85},{0,85}});
    shape(0x178D99, {{0,83},{42,40},{48,39},{64,20},{84,44},{89,45},{123,83}});
    shape(0x175E7F, {{64,20},{84,44},{89,45},{123,83},{50,83},{68,51},{60,53},{68,38}});
    shape(0xF3FFFC, {{42,40},{48,39},{64,20},{84,44},{73,38},{69,42},{61,33},{54,43},{51,40},{39,48}});

    // The lake and two banks.
    target->FillRectangle(RectF(0, 81, 160, 107), ink(0x53D9C5));
    shape(0x1AAEA9, {{0,64},{21,57},{56,72},{90,81},{160,74},{160,91},{136,87},{0,83}});
    shape(0x10516D, {{160,57},{137,66},{121,75},{84,84},{124,87},{160,95}});
    shape(0x103955, {{0,61},{32,72},{50,84},{79,94},{106,108},{0,108}});
    shape(0x103955, {{87,108},{124,97},{160,81},{160,108}});
    target->FillRectangle(RectF(82, 89, 109, 90), ink(0xD4FFF0, .8f));
    target->FillRectangle(RectF(95, 93, 117, 94), ink(0xD4FFF0, .6f));
    target->DrawRoundedRectangle(RoundedRect(RectF(-1, -1, 161, 109), 5, 5), ink(0xEFF7F7), 4);
    target->SetTransform(original);
}
