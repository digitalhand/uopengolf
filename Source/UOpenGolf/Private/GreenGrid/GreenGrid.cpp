// SPDX-License-Identifier: MIT
#include "GreenGrid/GreenGrid.h"
#include "GreenGrid/GreenGround.h"

#include "Camera/PlayerCameraManager.h"
#include "Engine/GameViewportClient.h"
#include "Engine/World.h"
#include "HAL/PlatformTime.h"
#include "Kismet/GameplayStatics.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Materials/MaterialInterface.h"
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

    /**
     * The dots share the lines' material, so they draw in the same pass and can sort above them. A band this wide is
     * never grown or faded as too thin; the profile across UV1.x (0.5 at the centre, 0 on the rim) still draws a smooth
     * round edge.
     */
    constexpr double DotBandWidthCm = 1.0e4;

    /** The layout as mesh sections relative to Origin: a two-row ribbon per strip, a fan per dot. */
    FGreenGridBuilt MakeMeshes(GreenGrid::FLayout& Layout, const FVector& Origin)
    {
        using namespace GreenGridLook;
        FGreenGridBuilt Built;
        Built.Origin = Origin;
        Built.Nodes = Layout.Nodes;
        Built.bCapped = Layout.bCapped;
        // M_TargetRingLine's vertex shader reads UV1 (0 or 1 across the band, its width) and UV2 (across, in XY), as
        // GroundBands writes them; it grows the band to MinPixels along the ground normal's side. Its colour is the
        // material's Color times the vertex colour.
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
                const FColor Color = Strip.Colors[Index].QuantizeRound();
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
        FGreenGridSection& Dots = Built.Dots;
        for (GreenGrid::FFlow& Flow : Layout.Flows)
        {
            for (FVector& Point : Flow.Path)
                Point -= Origin;
            const int32 Center = Dots.Vertices.Num();
            for (int32 Corner = 0; Corner <= DotSegments; ++Corner)
            {
                Dots.Vertices.Add(Flow.Path[0]);
                Dots.Normals.Add(FVector::UpVector);
                Dots.UV0.Emplace(0.5, 0.5);
                Dots.UV1.Emplace(Corner == 0 ? 0.5 : 0.0, DotBandWidthCm);
                Dots.UV2.Emplace(1.0, 0.0);
            }
            for (int32 Corner = 0; Corner < DotSegments; ++Corner)
                Dots.Triangles.Append({Center, Center + 1 + Corner, Center + 1 + (Corner + 1) % DotSegments});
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
    // After the camera has moved this frame, so the dots face where it looks now.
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
    Dots = MakeMesh(TEXT("Dots"));
    // The dots run along the lines and draw over them.
    Dots->TranslucencySortPriority = 1;
}

void AGreenGrid::BeginPlay()
{
    Super::BeginPlay();
    // Loaded in play, as the target rings load it: a constructor's FObjectFinder would root it in every editor session,
    // and UpdateTrainingRings.py could then never rebuild it.
    LineMaterial = LoadObject<UMaterialInterface>(nullptr, UOpenGolfAssetPaths::TargetRingLineMaterial);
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
                UpdateDots(*Camera, Eye);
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
    Dots->ClearAllMeshSections();
    const FGreenGridSection& Section = Built.Lines;
    Lines->CreateMeshSection(0, Section.Vertices, Section.Triangles, Section.Normals, Section.UV0, Section.UV1, Section.UV2,
        TArray<FVector2D>(), Section.Colors, TArray<FProcMeshTangent>(), false);
    // The vertex colours carry the heights; the material's own colour leaves them as they are.
    Tint(*Lines, 0, FLinearColor::White, GreenGridLook::LineOpacity * NearScale);
    LineVertexCount = Section.Vertices.Num();
    Flows = MoveTemp(Built.Flows);
    DotVertices = MoveTemp(Built.Dots.Vertices);
    bDotsPlaced = false;
    if (!Flows.IsEmpty())
    {
        Dots->CreateMeshSection(0, DotVertices, Built.Dots.Triangles, Built.Dots.Normals, Built.Dots.UV0, Built.Dots.UV1, Built.Dots.UV2,
            TArray<FVector2D>(), TArray<FColor>(), TArray<FProcMeshTangent>(), false);
        Tint(*Dots, 0, GreenGridLook::DotColor(), GreenGridLook::DotOpacity * NearScale);
    }
    Published = Requested;
    ++PublishCount;
    ApplyVisibility();
    UE_LOG(LogUOpenGolfGreenGrid, Log, TEXT("Green grid published %.0f ms after it started: %d grid points%s, %d line vertices, %d dots. "
        "Worker %.1f ms; game thread %.2f ms (terrain window), %.2f ms (meshes)."),
        MillisecondsSince(BuildStartedAt), Built.Nodes, Built.bCapped ? TEXT(" (capped)") : TEXT(""), LineVertexCount, Flows.Num(),
        Built.WorkerMs, BuildGameThreadMs, MillisecondsSince(Start));
}

void AGreenGrid::Clear()
{
    Lines->ClearAllMeshSections();
    Dots->ClearAllMeshSections();
    Flows.Reset();
    DotVertices.Reset();
    LineVertexCount = 0;
    bDotsPlaced = false;
    Published = FKey();
    // The next green stays hidden until the camera's distance to its cup is measured.
    bNear = false;
    NearScale = 0.0f;
    ApplyVisibility();
}

void AGreenGrid::ApplyVisibility()
{
    Lines->SetVisibility(bShown && bNear && LineVertexCount > 0);
    Dots->SetVisibility(bShown && bNear && !Flows.IsEmpty());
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
    if (auto* Instance = Cast<UMaterialInstanceDynamic>(Dots->GetMaterial(0)))
        Instance->SetScalarParameterValue(TEXT("Opacity"), DotOpacity * NearScale);
}

void AGreenGrid::UpdateDots(const APlayerCameraManager& Camera, const FVector& Eye)
{
    using namespace GreenGridLook;
    // Off screen the dots stand still; they are placed at least once so their bounds cover the green.
    if (Flows.IsEmpty() || (bDotsPlaced && !Dots->WasRecentlyRendered(0.5f)))
        return;
    const FVector EyeLocal = Eye - GetActorLocation();
    const FRotationMatrix View(Camera.GetCameraRotation());
    const FVector Right = View.GetScaledAxis(EAxis::Y), Up = View.GetScaledAxis(EAxis::Z);
    FVector2D ViewSize(1920, 1080);
    if (const UGameViewportClient* Viewport = GetWorld()->GetGameViewport())
        Viewport->GetViewportSize(ViewSize);
    // One pixel's width at a distance of 1 cm, from the horizontal field of view.
    const double PixelPerCm = 2.0 * FMath::Tan(FMath::DegreesToRadians(Camera.GetFOVAngle() * 0.5)) / FMath::Max(ViewSize.X, 1.0);
    FVector Rim[DotSegments];
    for (int32 Corner = 0; Corner < DotSegments; ++Corner)
    {
        const double Angle = 2.0 * UE_DOUBLE_PI * Corner / DotSegments;
        Rim[Corner] = Right * FMath::Cos(Angle) + Up * FMath::Sin(Angle);
    }
    // Real time, so fast-forward's time dilation leaves the dots at their reading pace.
    const double Seconds = FPlatformTime::Seconds();
    for (int32 Dot = 0; Dot < Flows.Num(); ++Dot)
    {
        const GreenGrid::FFlow& Flow = Flows[Dot];
        const double Run = FMath::Frac(Flow.Phase + Seconds * Flow.SpeedCmPerS / SpacingCm);
        const double Along = Run * (Flow.Path.Num() - 1);
        const int32 Index = FMath::Clamp(FMath::FloorToInt32(Along), 0, Flow.Path.Num() - 2);
        const FVector Point = FMath::Lerp(Flow.Path[Index], Flow.Path[Index + 1], Along - Index);
        const double Distance = FVector::Dist(EyeLocal, Point);
        const double Grow = FMath::SmoothStep(0.0, DotWrapFade, Run) * FMath::SmoothStep(0.0, DotWrapFade, 1.0 - Run);
        const double Radius = FMath::Max(double(DotRadiusCm), DotMinRadiusPx * Distance * PixelPerCm) * Grow;
        // Facing the camera, the dot's lower half would dip into the turf; it sits on its line instead.
        const FVector Center = Point + FVector(0, 0, Radius * FMath::Abs(Up.Z));
        FVector* Fan = &DotVertices[Dot * (DotSegments + 1)];
        Fan[0] = Center;
        for (int32 Corner = 0; Corner < DotSegments; ++Corner)
            Fan[1 + Corner] = Center + Rim[Corner] * Radius;
    }
    Dots->UpdateMeshSection(0, DotVertices, TArray<FVector>(), TArray<FVector2D>(), TArray<FColor>(), TArray<FProcMeshTangent>());
    bDotsPlaced = true;
}
