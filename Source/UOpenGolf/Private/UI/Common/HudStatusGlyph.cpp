// SPDX-License-Identifier: MIT
#include "UI/Common/HudStatusGlyph.h"

#include "Styling/StarshipCoreStyle.h"
#include "UI/Common/HudPen.h"

void SHudStatusGlyph::Construct(const FArguments& Args)
{
    Kind = Args._Kind;
    Color = Args._Color;
    Filled = Args._Filled;
}

FVector2D SHudStatusGlyph::ComputeDesiredSize(float) const
{
    return FVector2D(Size, Size);
}

int32 SHudStatusGlyph::OnPaint(const FPaintArgs&, const FGeometry& Geometry, const FSlateRect&, FSlateWindowElementList& OutDrawElements,
    int32 LayerId, const FWidgetStyle& WidgetStyle, bool bParentEnabled) const
{
    FLinearColor Tint = Color.Get(FLinearColor::White) * WidgetStyle.GetColorAndOpacityTint();
    Tint.A *= bParentEnabled ? 1.0f : DisabledAlpha;
    Paint(Kind.Get(EKind::Record), Geometry, OutDrawElements, LayerId, Tint, Filled.Get(false));
    return LayerId + 1;
}

void SHudStatusGlyph::Paint(EKind Kind, const FGeometry& Geometry, FSlateWindowElementList& Elements, int32 Layer,
    const FLinearColor& Tint, bool bFilled)
{
    const FHudPen Pen{Geometry, Elements, Layer, Tint};
    switch (Kind)
    {
    case EKind::Settings:
        Pen.Box(*FStarshipCoreStyle::GetCoreStyle().GetBrush("Icons.Settings"), 0, 0, Size, Size);
        break;
    case EKind::Club:
        Pen.Line({{13, 1.5f}, {8, 11}, {4, 11}, {2, 12.5f}, {2, 14}, {7.5f, 14}, {9, 12.5f}});
        break;
    case EKind::Flag:
        Pen.Line({{5, 13.5f}, {5, 2}, {13, 5}, {5, 8}});
        Pen.Line({{2, 14}, {9, 14}});
        break;
    case EKind::Tee:
        Pen.Arc({8, 5}, 3.5f, 0, 360);
        Pen.Line({{4, 10}, {8, 12}, {12, 10}});
        Pen.Line({{8, 12}, {8, 15}});
        break;
    case EKind::Close:
        Pen.Line({{3, 3}, {13, 13}});
        Pen.Line({{13, 3}, {3, 13}});
        break;
    case EKind::Expand:
        Pen.Line({{8, 2}, {14, 2}, {14, 8}});
        Pen.Line({{14, 2}, {2, 14}});
        Pen.Line({{2, 8}, {2, 14}, {8, 14}});
        break;
    case EKind::Shrink:
        Pen.Line({{9, 2}, {9, 7}, {14, 7}});
        Pen.Line({{14, 2}, {9, 7}});
        Pen.Line({{2, 9}, {7, 9}, {7, 14}});
        Pen.Line({{2, 14}, {7, 9}});
        break;
    case EKind::GreenGrid:
    {
        // A square grid seen lying on the ground: its outline narrows into the distance, one cross line, two lines
        // converging, and a dot running along the cross line.
        static const FSlateRoundedBoxBrush Dot{FLinearColor::White, 1.6f};
        Pen.Line({{4.5f, 3}, {11.5f, 3}, {14.5f, 13}, {1.5f, 13}, {4.5f, 3}});
        Pen.Line({{3, 8}, {13, 8}});
        Pen.Line({{6.8f, 3}, {5.8f, 13}});
        Pen.Line({{9.2f, 3}, {10.2f, 13}});
        Pen.Box(Dot, 9.8f, 6.4f, 3.2f, 3.2f);
        break;
    }
    case EKind::HeatMap:
    {
        // A green's outline with two contour loops inside it, rising to a filled top off its centre.
        static const FSlateRoundedBoxBrush Top{FLinearColor::White, 1.75f};
        Pen.Line({{8, 1.5f}, {12.5f, 2.5f}, {14.5f, 6.5f}, {13.5f, 11.5f}, {9, 14.5f}, {4, 13.5f}, {1.5f, 9.5f}, {2.5f, 4.5f}, {8, 1.5f}});
        Pen.Line({{8.5f, 4.5f}, {11.5f, 6}, {11, 10}, {7.5f, 11.5f}, {4.5f, 9.5f}, {5, 6}, {8.5f, 4.5f}});
        Pen.Box(Top, 7, 6.5f, 3.5f, 3.5f);
        break;
    }
    case EKind::Games:
        Pen.Arc({8, 8}, 6.5f, 0, 360);
        Pen.Arc({8, 8}, 3.f, 0, 360);
        break;
    case EKind::Exit:
        Pen.Line({{7, 2}, {2, 2}, {2, 14}, {7, 14}});
        Pen.Line({{6, 8}, {14, 8}, {10, 4}});
        Pen.Line({{14, 8}, {10, 12}});
        break;
    case EKind::Ball:
        Pen.Arc({8, 8}, 5.5f, 0, 360);
        Pen.Line({{6, 6}, {7, 6}});
        Pen.Line({{9, 8}, {10, 8}});
        Pen.Line({{6, 10}, {7, 10}});
        break;
    case EKind::Record:
        if (bFilled)
        {
            static const FSlateRoundedBoxBrush Dot{FLinearColor::White, 6.0f};
            Pen.Box(Dot, 2, 2, 12, 12);
        }
        else
            Pen.Arc({8, 8}, 5.5f, 0, 360);
        break;
    }
}
