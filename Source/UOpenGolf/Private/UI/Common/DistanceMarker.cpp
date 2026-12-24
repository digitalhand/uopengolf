// SPDX-License-Identifier: MIT
#include "UI/Common/DistanceMarker.h"
#include "Rendering/DrawElements.h"
#include "Styling/WidgetStyle.h"
#include "UI/Common/HudPen.h"
#include "UI/Common/HudStyle.h"
#include "UI/Common/HudText.h"

namespace DistanceMarkerDetail
{
    constexpr float Radius = 6.0f;
    constexpr float PaddingX = 10.0f;
    constexpr float PaddingY = 4.0f;
    /** The box never gets narrower, so short labels keep the callout's shape. */
    constexpr float MinWidth = 60.0f;
    /** Above and below the line. */
    constexpr float LineGap = 3.0f;
    constexpr float LineWidth = 1.0f;
    constexpr float LineOpacity = 0.45f;
    const FVector2f Chevron(8.0f, 4.0f);
    constexpr float ChevronGap = 5.0f;
    constexpr float ChevronStroke = 1.5f;
    const FVector2f Pointer(12.0f, 6.0f);

    FSlateFontInfo DistanceFont() { return HudStyle::Font("Bold", 15); }
    FSlateFontInfo ElevationFont() { return HudStyle::Font("Bold", 11); }
    FLinearColor EdgeColor() { return HudStyle::AccentColor().CopyWithNewOpacity(0.45f); }

    float ChevronWidth(const DistanceMarker::FLabel& Label) { return Label.Direction == 0 ? 0.0f : Chevron.X + ChevronGap; }

    /** A filled triangle: Slate has no element for one. Solid, unlike the outline, so it reads on sky and sand. */
    void DrawPointer(FSlateWindowElementList& Out, const FGeometry& Geometry, int32 Layer, FVector2f Tip)
    {
        const FSlateRenderTransform Transform = Geometry.ToPaintGeometry().GetAccumulatedRenderTransform();
        const FColor Color = HudStyle::AccentColor().ToFColorSRGB();
        TArray<FSlateVertex> Vertices;
        for (const FVector2f& Point : {Tip + FVector2f(-Pointer.X * 0.5f, -Pointer.Y), Tip + FVector2f(Pointer.X * 0.5f, -Pointer.Y), Tip})
            Vertices.Add(FSlateVertex::Make<ESlateVertexRounding::Disabled>(Transform, Point, FVector2f::ZeroVector, Color));
        const FSlateResourceHandle White = FSlateApplication::Get().GetRenderer()->GetResourceHandle(*FCoreStyle::Get().GetBrush("WhiteBrush"));
        FSlateDrawElement::MakeCustomVerts(Out, Layer, White, Vertices, {0, 1, 2}, nullptr, 0, 0);
    }
} // namespace DistanceMarkerDetail

FSlateRoundedBoxBrush DistanceMarker::MakeBrush()
{
    return FSlateRoundedBoxBrush(HudStyle::TileColor(), DistanceMarkerDetail::Radius, DistanceMarkerDetail::EdgeColor(), 1.0f);
}

DistanceMarker::FLayout DistanceMarker::LayOut(const FLabel& Label)
{
    using namespace DistanceMarkerDetail;
    FLayout Layout;
    Layout.DistanceSize = HudText::Measure(Label.Distance, DistanceFont());
    Layout.ElevationSize = HudText::Measure(Label.Elevation, ElevationFont());
    const float TextWidth = FMath::Max(Layout.DistanceSize.X, ChevronWidth(Label) + Layout.ElevationSize.X);
    const float Under = Label.Elevation.IsEmpty() ? 0.0f : 2 * LineGap + LineWidth + Layout.ElevationSize.Y;
    Layout.Size = FVector2f(FMath::Max(MinWidth, TextWidth + 2 * PaddingX), Layout.DistanceSize.Y + Under + 2 * PaddingY + Pointer.Y);
    return Layout;
}

void DistanceMarker::Draw(FSlateWindowElementList& Out, const FGeometry& Geometry, int32 Layer, const FSlateBrush& Brush, FVector2f Tip,
    const FLabel& Label, const FLayout& Layout)
{
    using namespace DistanceMarkerDetail;
    const FVector2f TopLeft = Tip - FVector2f(Layout.Size.X * 0.5f, Layout.Size.Y);
    // A rounded box's fill is its tint, which MakeBox does not apply by itself.
    FSlateDrawElement::MakeBox(Out, Layer, Geometry.ToPaintGeometry(Layout.Size - FVector2f(0, Pointer.Y), FSlateLayoutTransform(TopLeft)), &Brush,
        ESlateDrawEffect::None, Brush.GetTint(FWidgetStyle()));
    DrawPointer(Out, Geometry, Layer, Tip);

    const auto Text = [&](float X, float Y, const FVector2f& Size, const FString& Value, const FSlateFontInfo& Font, const FLinearColor& Color)
    {
        FSlateDrawElement::MakeText(Out, Layer + 1, Geometry.ToPaintGeometry(Size, FSlateLayoutTransform(FVector2f(X, Y))), Value, Font,
            ESlateDrawEffect::None, Color);
    };
    float Y = TopLeft.Y + PaddingY;
    Text(Tip.X - Layout.DistanceSize.X * 0.5f, Y, Layout.DistanceSize, Label.Distance, DistanceFont(), HudStyle::TextColor());
    if (Label.Elevation.IsEmpty())
        return;

    const FLinearColor Muted = HudStyle::LabelColor();
    const FHudPen Pen{Geometry, Out, Layer + 1};
    Y += Layout.DistanceSize.Y + LineGap + LineWidth * 0.5f;
    Pen.Line({FVector2f(TopLeft.X + PaddingX, Y), FVector2f(TopLeft.X + Layout.Size.X - PaddingX, Y)}, Muted.CopyWithNewOpacity(LineOpacity), LineWidth);
    Y += LineWidth * 0.5f + LineGap;
    const float Left = Tip.X - (ChevronWidth(Label) + Layout.ElevationSize.X) * 0.5f;
    if (Label.Direction != 0)
    {
        const float Middle = Y + Layout.ElevationSize.Y * 0.5f;
        // Half the chevron's height, towards its point.
        const float Rise = (Label.Direction > 0 ? -0.5f : 0.5f) * Chevron.Y;
        Pen.Line({FVector2f(Left, Middle - Rise), FVector2f(Left + Chevron.X * 0.5f, Middle + Rise), FVector2f(Left + Chevron.X, Middle - Rise)}, Muted,
            ChevronStroke);
    }
    Text(Left + ChevronWidth(Label), Y, Layout.ElevationSize, Label.Elevation, ElevationFont(), Muted);
}
