// SPDX-License-Identifier: MIT
#include "GreenGrid/GreenGrid.h"
#include "GreenGrid/GreenGround.h"

#include "Camera/PlayerCameraManager.h"
#include "Engine/World.h"
#include "HAL/PlatformTime.h"
#include "Kismet/GameplayStatics.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Materials/MaterialInterface.h"
#include "OpenGolfSharedAssets.h"
#include "OpenGolfTerrain.h"
#include "UOpenGolfAssetPaths.h"

DEFINE_LOG_CATEGORY_STATIC(LogUOpenGolfGreenGrid, Log, All);

namespace GreenGridDetail
{
    double MillisecondsSince(double Start) { return (FPlatformTime::Seconds() - Start) * 1000.0; }

    /** The grid's direction in degrees, folded into [0, 90): a square grid looks the same every quarter turn. */
    double GridAngleDeg(FVector2D Axis)
    {
        const double Degrees = FMath::RadiansToDegrees(FMath::Atan2(Axis.Y, Axis.X));
        return FMath::Fmod(FMath::Fmod(Degrees, 90.0) + 90.0, 90.0);
    }

    /** Across a glow's edge, unit, in XY: the edge runs from Path[0] to its last point. */
    FVector2D GlowAcross(const GreenGrid::FFlow& Flow)
    {
        const FVector2D Along = FVector2D(Flow.Path.Last() - Flow.Path[0]).GetSafeNormal();
        return FVector2D(-Along.Y, Along.X);
    }

    /** A line's height colour blended GreenGridLook::LinePaleness of the way to white, in sRGB as HeightColor blends. */
    FLinearColor PaleLineColor(const FLinearColor& Height)
    {
        const FColor Srgb = Height.ToFColorSRGB();
        const auto Channel = [](uint8 Value)
        {
            const double Pale = FMath::Lerp(double(Value), 255.0, double(GreenGridLook::LinePaleness));
            return uint8(FMath::Clamp(FMath::RoundToInt32(Pale), 0, 255));
        };
        return FLinearColor::FromSRGBColor(FColor(Channel(Srgb.R), Channel(Srgb.G), Channel(Srgb.B)));
    }

    /** The layout as mesh sections relative to Origin: a two-row ribbon per strip, a GlowRows-row ribbon per glow. */
    FGreenGridBuilt MakeMeshes(GreenGrid::FLayout& Layout, const FVector& Origin)
    {
        using namespace GreenGridLook;
        FGreenGridBuilt Built;
        Built.Origin = Origin;
        Built.Nodes = Layout.Nodes;
        Built.bCapped = Layout.bCapped;
        // M_TargetRingLine's vertex shader reads UV1 (0 or 1 across the band, its width) and UV2 (across, in XY), as
        // GroundBands writes them; it grows the band to MinPixels along the ground normal's side. Its colour is the
        // material's Color times the vertex colour: the height colour, paled.
        const double Half = LineWidthCm * 0.5;
        FGreenGridSection& Section = Built.Lines;
        for (const GreenGrid::FStrip& Strip : Layout.Strips)
        {
            const FVector2D Across(-Strip.Direction.Y, Strip.Direction.X);
            const FVector Offset(Across * Half, 0);
            for (int32 Index = 0; Index < Strip.Points.Num(); ++Index)
            {
                const int32 Left = Section.Vertices.Num();
                const FVector Point = Strip.Points[Index] - Origin;
                const FColor Color = PaleLineColor(Strip.Colors[Index]).QuantizeRound();
                Section.Vertices.Append({Point - Offset, Point + Offset});
                Section.Normals.Append({Strip.Normals[Index], Strip.Normals[Index]});
                Section.UV0.Append({FVector2D(0.5, 0.5), FVector2D(0.5, 0.5)});
                Section.UV1.Append({FVector2D(0.0, double(LineWidthCm)), FVector2D(1.0, double(LineWidthCm))});
                Section.UV2.Append({Across, Across});
                Section.Colors.Append({Color, Color});
                if (Index > 0)
                    Section.Triangles.Append({Left - 2, Left, Left - 1, Left - 1, Left, Left + 1});
            }
        }
        // A glow is laid out as a line is, a band across its edge, so the material keeps it GlowMinPixels wide. Its rows
        // run from tail to head; their vertex alpha, which the material multiplies into its opacity, is a sin² bell:
        // nothing at either end, full only in the middle, so it has no flat stretch. Its sides fade through the
        // material's Softness. Greens are near level, so the normal is up.
        FGreenGridSection& Glows = Built.Glows;
        TArray<FColor, TInlineAllocator<16>> RowColors;
        for (int32 Row = 0; Row < GlowRows; ++Row)
        {
            const double Fade = FMath::Square(FMath::Sin(UE_DOUBLE_PI * Row / FMath::Max(GlowRows - 1, 1)));
            RowColors.Emplace(255, 255, 255, uint8(FMath::Clamp(FMath::RoundToInt32(255.0 * Fade), 0, 255)));
        }
        for (GreenGrid::FFlow& Flow : Layout.Flows)
        {
            for (FVector& Point : Flow.Path)
                Point -= Origin;
            const FVector2D Across = GlowAcross(Flow);
            for (int32 Row = 0; Row < GlowRows; ++Row)
            {
                const int32 Left = Glows.Vertices.Num();
                Glows.Vertices.Append({Flow.Path[0], Flow.Path[0]});
                Glows.Normals.Append({FVector::UpVector, FVector::UpVector});
                Glows.UV0.Append({FVector2D(0.5, 0.5), FVector2D(0.5, 0.5)});
                Glows.UV1.Append({FVector2D(0.0, double(GlowWidthCm)), FVector2D(1.0, double(GlowWidthCm))});
                Glows.UV2.Append({Across, Across});
                Glows.Colors.Append({RowColors[Row], RowColors[Row]});
                if (Row > 0)
                    Glows.Triangles.Append({Left - 2, Left, Left - 1, Left - 1, Left, Left + 1});
            }
        }
        Built.Flows = MoveTemp(Layout.Flows);
        return Built;
    }
} // namespace GreenGridDetail

bool AGreenGrid::FKey::SameGreen(const FKey& Other) const
{
    return Terrain == Other.Terrain && TerrainTransform.Equals(Other.TerrainTransform, 0.1) && Cup.Equals(Other.Cup, 1.0);
}

bool AGreenGrid::FKey::SameAxis(const FKey& Other) const
{
    const double Turn = FMath::Abs(GreenGridDetail::GridAngleDeg(Axis) - GreenGridDetail::GridAngleDeg(Other.Axis));
    return FMath::Min(Turn, 90.0 - Turn) <= RealignDeg;
}

AGreenGrid::AGreenGrid()
{
    PrimaryActorTick.bCanEverTick = true;
    // After the camera has moved this frame, so the fade measures where it stands now.
    PrimaryActorTick.TickGroup = TG_PostUpdateWork;
    SetCanBeDamaged(false);
    RootComponent = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
    const auto MakeMesh = [this](const TCHAR* Name)
    {
        auto* Mesh = CreateDefaultSubobject<UGreenGridMesh>(Name);
        Mesh->SetupAttachment(RootComponent);
        Mesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
        Mesh->SetGenerateOverlapEvents(false);
        Mesh->SetCanEverAffectNavigation(false);
        Mesh->SetCastShadow(false);
        // The hole map is a scene capture of the course; the grid belongs to the game view only.
        Mesh->SetHiddenInSceneCapture(true);
        Mesh->SetVisibility(false);
        return Mesh;
    };
    Lines = MakeMesh(TEXT("Lines"));
    Glows = MakeMesh(TEXT("Glows"));
    // The glows run along the lines in the same material and pass, and draw over them.
    Glows->TranslucencySortPriority = 1;
}

void AGreenGrid::BeginPlay()
{
    Super::BeginPlay();
    // Loaded in play, as the target rings load it: a constructor's FObjectFinder would root it in every editor session,
    // and UpdateTrainingRings.py could then never rebuild it. The game instance keeps it across travel.
    LineMaterial = UOpenGolfSharedAssets::Get<UMaterialInterface>(this, FSoftObjectPath(UOpenGolfAssetPaths::TargetRingLineMaterial));
}

void AGreenGrid::Update(AOpenGolfTerrainArea* Terrain, const FVector& Cup, const FVector& Tee, const TOptional<FVector>& Address, bool bInShown)
{
    FKey Next;
    Next.Terrain = Terrain;
    Next.TerrainTransform = Terrain ? Terrain->GetActorTransform() : FTransform::Identity;
    Next.Cup = Cup;
    Next.bSet = true;
    const bool bSameGreen = Desired.bSet && Desired.SameGreen(Next);
    if (Address && FVector::Dist2D(*Address, Cup) > MinAlignDistanceCm)
        Next.Axis = FVector2D(Cup - *Address).GetSafeNormal();
    else if (bSameGreen)
        Next.Axis = Desired.Axis;
    else
        Next.Axis = FVector::Dist2D(Tee, Cup) > MinAlignDistanceCm ? FVector2D(Cup - Tee).GetSafeNormal() : FVector2D(1, 0);
    // A small turn keeps the lines already asked for, so the grid holds still from one lie to the next, and across the
    // cup too. The colours are the green's heights, which no lie changes.
    if (bSameGreen && Desired.SameAxis(Next))
        Next.Axis = Desired.Axis;
    Desired = Next;
    AddressAt = Address;
    // Lines on another green come off at once, rather than wait for the new layout.
    if (Published.bSet && !Published.SameGreen(Desired))
        Clear();
    SetShown(bInShown);
    if (bShown && !Building.IsValid() && !Requested.Matches(Desired))
        StartBuild();
}

void AGreenGrid::SetShown(bool bInShown)
{
    bShown = bInShown;
    ApplyVisibility();
}

void AGreenGrid::StartBuild()
{
    using namespace GreenGridDetail;
    Requested = Desired;
    const AOpenGolfTerrainArea* Terrain = Desired.Terrain.Get();
    const UOpenGolfTerrainDefinition* Definition = Terrain ? Terrain->Definition.Get() : nullptr;
    if (!Definition)
    {
        // A course of Landscape alone has no outlines to find its green by.
        Clear();
        return;
    }
    BuildStartedAt = FPlatformTime::Seconds();
    const FTransform ToWorld = Desired.TerrainTransform;
    const FVector Scale = ToWorld.GetScale3D().GetAbs();
    const double ReachM = (GreenGridLook::MaxReachCm + GreenGridLook::SpacingCm + 2 * GreenGridLook::GradeStepCm) / 100.0
        / FMath::Max(FMath::Min(Scale.X, Scale.Y), UE_KINDA_SMALL_NUMBER);
    const FVector2D CupM = GreenGrid::ToTerrainM(ToWorld, FVector2D(Desired.Cup));
    // Only the outlines near the cup, so the worker's surface tests scan a handful rather than the whole course.
    Window = Definition->MakeWindow(FBox2D(CupM - FVector2D(ReachM), CupM + FVector2D(ReachM)), 1.0, this);
    const GreenGrid::FTerrainGround Ground{Window.Get(), ToWorld};
    GreenGrid::FParams Params;
    Params.Cup = FVector2D(Desired.Cup);
    Params.Axis = Desired.Axis;
    const FVector Origin = Desired.Cup;
    const uint32 BuildGeneration = ++Generation;
    // The worker reads the window, which this actor keeps until the worker is done, and copies only.
    Building = UE::Tasks::Launch(UE_SOURCE_LOCATION, [Ground, Params, Origin, BuildGeneration]
    {
        const double Start = FPlatformTime::Seconds();
        GreenGrid::FLayout Layout = GreenGrid::Build(Params,
            [&Ground](FVector2D World) { return Ground.IsGreen(World); },
            [&Ground](FVector2D World) { return Ground.HeightCm(World); });
        FGreenGridBuilt Built = MakeMeshes(Layout, Origin);
        Built.Generation = BuildGeneration;
        Built.WorkerMs = MillisecondsSince(Start);
        return Built;
    });
    BuildGameThreadMs = MillisecondsSince(BuildStartedAt);
}

void AGreenGrid::Tick(float DeltaSeconds)
{
    Super::Tick(DeltaSeconds);
    if (Building.IsValid() && Building.IsCompleted())
    {
        FGreenGridBuilt Built = MoveTemp(Building.GetResult());
        Building = UE::Tasks::TTask<FGreenGridBuilt>();
        Window = nullptr;
        // A layout for an older request is dropped; the next Update asks again.
        if (Built.Generation == Generation && Requested.Matches(Desired))
            Publish(Built);
        else
            UE_LOG(LogUOpenGolfGreenGrid, Log, TEXT("Green grid dropped: its green or line changed while it was laid out."));
    }
    if (LineVertexCount > 0)
    {
        // Measured even while switched off, so switching on far from the cup never shows the grid for a frame.
        if (const APlayerCameraManager* Camera = UGameplayStatics::GetPlayerCameraManager(this, 0))
        {
            const FVector Eye = Camera->GetCameraLocation();
            UpdateNearness(Eye);
            if (bShown && bNear)
                UpdateGlows(Eye);
        }
    }
}

void AGreenGrid::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
    // The worker reads Window; it finishes before the window can go.
    if (Building.IsValid())
        Building.Wait();
    Building = UE::Tasks::TTask<FGreenGridBuilt>();
    Window = nullptr;
    Super::EndPlay(EndPlayReason);
}

void AGreenGrid::Publish(FGreenGridBuilt& Built)
{
    using namespace GreenGridDetail;
    const double Start = FPlatformTime::Seconds();
    // Vertices are relative to the cup, so they keep their precision far from the world origin.
    SetActorLocation(Built.Origin);
    Lines->ClearAllMeshSections();
    Glows->ClearAllMeshSections();
    const FGreenGridSection& Section = Built.Lines;
    Lines->CreateMeshSection(0, Section.Vertices, Section.Triangles, Section.Normals, Section.UV0, Section.UV1, Section.UV2,
        TArray<FVector2D>(), Section.Colors, TArray<FProcMeshTangent>(), false);
    // The vertex colours carry the heights; the material's own colour leaves them as they are.
    Tint(*Lines, 0, FLinearColor::White, GreenGridLook::LineOpacity * NearScale);
    LineVertexCount = Section.Vertices.Num();
    Flows = MoveTemp(Built.Flows);
    GlowVertices = MoveTemp(Built.Glows.Vertices);
    bGlowsPlaced = false;
    if (!Flows.IsEmpty())
    {
        const FGreenGridSection& GlowSection = Built.Glows;
        // The vertex alphas fade each glow's ends; ticks move only the vertices.
        Glows->CreateMeshSection(0, GlowVertices, GlowSection.Triangles, GlowSection.Normals, GlowSection.UV0, GlowSection.UV1,
            GlowSection.UV2, TArray<FVector2D>(), GlowSection.Colors, TArray<FProcMeshTangent>(), false);
        if (UMaterialInstanceDynamic* Instance = Tint(*Glows, 0, GreenGridLook::GlowColor(), GreenGridLook::GlowOpacity * NearScale))
        {
            Instance->SetScalarParameterValue(TEXT("MinPixels"), GreenGridLook::GlowMinPixels);
            Instance->SetScalarParameterValue(TEXT("Softness"), GreenGridLook::GlowSoftness);
        }
    }
    Published = Requested;
    ++PublishCount;
    ApplyVisibility();
    UE_LOG(LogUOpenGolfGreenGrid, Log, TEXT("Green grid published %.0f ms after it started: %d grid points%s, %d line vertices, %d glows. "
        "Worker %.1f ms; game thread %.2f ms (terrain window), %.2f ms (meshes)."),
        MillisecondsSince(BuildStartedAt), Built.Nodes, Built.bCapped ? TEXT(" (capped)") : TEXT(""), LineVertexCount, Flows.Num(),
        Built.WorkerMs, BuildGameThreadMs, MillisecondsSince(Start));
}

void AGreenGrid::Clear()
{
    Lines->ClearAllMeshSections();
    Glows->ClearAllMeshSections();
    Flows.Reset();
    GlowVertices.Reset();
    LineVertexCount = 0;
    bGlowsPlaced = false;
    Published = FKey();
    // The next green stays hidden until the camera's distance to its cup is measured.
    bNear = false;
    NearScale = 0.0f;
    ApplyVisibility();
}

void AGreenGrid::ApplyVisibility()
{
    Lines->SetVisibility(bShown && bNear && LineVertexCount > 0);
    Glows->SetVisibility(bShown && bNear && !Flows.IsEmpty());
}

UMaterialInstanceDynamic* AGreenGrid::Tint(UProceduralMeshComponent& Mesh, int32 Section, const FLinearColor& Color, float Opacity)
{
    if (!LineMaterial)
        return nullptr;
    auto* Instance = Cast<UMaterialInstanceDynamic>(Mesh.GetMaterial(Section));
    if (!Instance || Instance->Parent != LineMaterial)
        Instance = Mesh.CreateDynamicMaterialInstance(Section, LineMaterial);
    Instance->SetVectorParameterValue(TEXT("Color"), Color);
    Instance->SetScalarParameterValue(TEXT("Opacity"), Opacity);
    return Instance;
}

void AGreenGrid::UpdateNearness(const FVector& Eye)
{
    using namespace GreenGridLook;
    // The actor sits on the cup the grid was laid out for. A ball waiting at address counts as well as the camera, which
    // stands back from it: a ball 100 ft out shows the grid.
    const FVector Cup = GetActorLocation();
    double Distance = FVector::Dist(Eye, Cup);
    if (AddressAt)
        Distance = FMath::Min(Distance, FVector::Dist(*AddressAt, Cup));
    const float Scale = 1.0f - float(FMath::SmoothStep(ShowWithinCm, ShowWithinCm + ShowFadeCm, Distance));
    // Small steps wait, but the ends of the fade are always reached.
    if (FMath::Abs(Scale - NearScale) >= 0.01f || (Scale == 0.0f) != (NearScale == 0.0f) || (Scale == 1.0f) != (NearScale == 1.0f))
    {
        NearScale = Scale;
        ApplyOpacity();
    }
    if ((Scale > 0.0f) != bNear)
    {
        bNear = Scale > 0.0f;
        ApplyVisibility();
    }
}

void AGreenGrid::ApplyOpacity()
{
    using namespace GreenGridLook;
    if (auto* Instance = Cast<UMaterialInstanceDynamic>(Lines->GetMaterial(0)))
        Instance->SetScalarParameterValue(TEXT("Opacity"), LineOpacity * NearScale);
    if (auto* Instance = Cast<UMaterialInstanceDynamic>(Glows->GetMaterial(0)))
        Instance->SetScalarParameterValue(TEXT("Opacity"), GlowOpacity * NearScale);
}

void AGreenGrid::UpdateGlows(const FVector& Eye)
{
    using namespace GreenGridLook;
    // Off screen the glows stand still; they are placed at least once so their bounds cover the green.
    if (Flows.IsEmpty() || (bGlowsPlaced && !Glows->WasRecentlyRendered(0.5f)))
        return;
    // A pass slides the whole glow in at the edge's high end and out at its low end, so it covers the edge and the glow's
    // own length; at Flow.SpeedCmPerS along the ground. A stretched glow keeps the pass's time, so it runs a little faster.
    const double PassCm = SpacingCm + GlowLengthCm;
    const double Half = GlowWidthCm * 0.5;
    // Real time, so fast-forward's time dilation leaves the glows at their reading pace.
    const double Seconds = FPlatformTime::Seconds();
    // The paths are relative to the actor, which sits on the cup.
    const FVector LocalEye = Eye - GetActorLocation();
    for (int32 Glow = 0; Glow < Flows.Num(); ++Glow)
    {
        const GreenGrid::FFlow& Flow = Flows[Glow];
        const int32 Last = Flow.Path.Num() - 1;
        const FVector Offset(GreenGridDetail::GlowAcross(Flow) * Half, 0);
        // Measured at the edge's middle, so a glow keeps one length through its pass.
        const FVector Along = Flow.Path.Last() - Flow.Path[0];
        const double Length = GlowLengthCm * GreenGrid::GlowStretch(Along, Flow.Path[0] + Along * 0.5 - LocalEye);
        const FVector2D Span = GreenGrid::GlowSpan(FMath::Frac(Flow.Phase + Seconds * Flow.SpeedCmPerS / PassCm), SpacingCm, Length);
        FVector* Ribbon = &GlowVertices[Glow * GlowRows * 2];
        for (int32 Row = 0; Row < GlowRows; ++Row)
        {
            // The path's samples are evenly spaced along the edge, so a distance along it maps straight to a sample.
            const double Sample = FMath::Lerp(Span.X, Span.Y, double(Row) / FMath::Max(GlowRows - 1, 1)) / SpacingCm * Last;
            const int32 Index = FMath::Clamp(FMath::FloorToInt32(Sample), 0, Last - 1);
            const FVector Point = FMath::Lerp(Flow.Path[Index], Flow.Path[Index + 1], Sample - Index);
            Ribbon[Row * 2] = Point - Offset;
            Ribbon[Row * 2 + 1] = Point + Offset;
        }
    }
    Glows->UpdateMeshSection(0, GlowVertices, TArray<FVector>(), TArray<FVector2D>(), TArray<FColor>(), TArray<FProcMeshTangent>());
    bGlowsPlaced = true;
}
