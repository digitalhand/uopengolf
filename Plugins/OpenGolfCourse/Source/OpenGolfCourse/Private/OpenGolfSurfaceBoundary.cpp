// SPDX-License-Identifier: MIT
#include "OpenGolfSurfaceBoundary.h"
#include "OpenGolfWaterBody.h"
#include "OpenGolfTerrain.h"
#include "OpenGolfOutline.h"
#include "Components/SplineComponent.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "Misc/Paths.h"
#include "Misc/SecureHash.h"

const FName AOpenGolfSurfaceBoundary::RoughTag(TEXT("rough"));
#if WITH_EDITOR
AOpenGolfSurfaceBoundary::FOnBoundaryEdited AOpenGolfSurfaceBoundary::OnBoundaryEdited;
#endif

namespace
{
    FString Hash(const FString& Text)
    {
        return FSHA1::HashBuffer(*Text, Text.Len() * sizeof(TCHAR)).ToString().Left(16);
    }

    void Append(FString& Text, const FVector& V)
    {
        Text += FString::Printf(TEXT("%.3f,%.3f,%.3f;"), V.X, V.Y, V.Z);
    }
}

AOpenGolfSurfaceBoundary::AOpenGolfSurfaceBoundary()
{
    Outline = CreateDefaultSubobject<USplineComponent>(TEXT("Outline"));
    SetRootComponent(Outline);
    Outline->SetClosedLoop(true);
#if WITH_EDITORONLY_DATA
    bIsEditorOnlyActor = true;
#endif
}

FName AOpenGolfSurfaceBoundary::KindTag(EOpenGolfBoundaryKind Kind)
{
    switch (Kind)
    {
    case EOpenGolfBoundaryKind::Fairway: return TEXT("fairway");
    case EOpenGolfBoundaryKind::Green: return TEXT("green");
    case EOpenGolfBoundaryKind::FairwayBunker: return TEXT("bunker_fairway");
    case EOpenGolfBoundaryKind::Bunker: return TEXT("bunker");
    case EOpenGolfBoundaryKind::Collar: return TEXT("collar");
    case EOpenGolfBoundaryKind::FirstCut: return TEXT("first_cut");
    case EOpenGolfBoundaryKind::TeeBox: return TEXT("teebox");
    }
    return NAME_None;
}

bool AOpenGolfSurfaceBoundary::IsDerivedKind(EOpenGolfBoundaryKind Kind)
{
    return Kind == EOpenGolfBoundaryKind::Collar || Kind == EOpenGolfBoundaryKind::FirstCut;
}

void AOpenGolfSurfaceBoundary::SyncKindTag()
{
    // One kind tag, kept in step with SurfaceKind.
    static const EOpenGolfBoundaryKind Kinds[] = {EOpenGolfBoundaryKind::Fairway, EOpenGolfBoundaryKind::Green,
        EOpenGolfBoundaryKind::FairwayBunker, EOpenGolfBoundaryKind::Bunker, EOpenGolfBoundaryKind::Collar, EOpenGolfBoundaryKind::FirstCut,
        EOpenGolfBoundaryKind::TeeBox};
    for (const EOpenGolfBoundaryKind Kind : Kinds)
        Tags.Remove(KindTag(Kind));
    Tags.Add(KindTag(SurfaceKind));
}

void AOpenGolfSurfaceBoundary::OnConstruction(const FTransform& Transform)
{
    Super::OnConstruction(Transform);
    SyncKindTag();
}

void AOpenGolfSurfaceBoundary::SeedOutline(AOpenGolfTerrainArea* Area, const TArray<FVector2D>& PointsM)
{
    if (!Area || !Area->Definition || PointsM.Num() < 3)
        return;
    FVector2D Center = FVector2D::ZeroVector;
    for (const auto& Point : PointsM)
        Center += Point;
    Center /= PointsM.Num();
    const FVector Pivot(Center, Area->Definition->HeightAt(Center));
    SetActorLocation(Area->GetActorTransform().TransformPosition(Pivot * 100));
    Outline->ClearSplinePoints(false);
    for (const auto& Point : PointsM)
    {
        const FVector Local(Point, Area->Definition->HeightAt(Point) + 0.04);
        Outline->AddSplinePoint(Area->GetActorTransform().TransformPosition(Local * 100), ESplineCoordinateSpace::World, false);
    }
    Outline->SetClosedLoop(true);
    SyncKindTag();
}

FString AOpenGolfSurfaceBoundary::OutlineFingerprint() const
{
    FString Text;
    const FTransform Transform = GetActorTransform();
    Append(Text, Transform.GetTranslation());
    Append(Text, Transform.GetRotation().Euler());
    Append(Text, Transform.GetScale3D());
    Text += Outline->IsClosedLoop() ? TEXT("closed;") : TEXT("open;");
    for (int32 I = 0; I < Outline->GetNumberOfSplinePoints(); ++I)
    {
        Append(Text, Outline->GetLocationAtSplinePoint(I, ESplineCoordinateSpace::Local));
        Append(Text, Outline->GetArriveTangentAtSplinePoint(I, ESplineCoordinateSpace::Local));
        Append(Text, Outline->GetLeaveTangentAtSplinePoint(I, ESplineCoordinateSpace::Local));
        Text += FString::Printf(TEXT("%d;"), static_cast<int32>(Outline->GetSplinePointType(I)));
    }
    return Hash(Text);
}

FString AOpenGolfSurfaceBoundary::StateFingerprint(const UObject* WorldContext)
{
    const UWorld* World = GEngine ? GEngine->GetWorldFromContextObject(WorldContext, EGetWorldErrorMode::ReturnNull) : nullptr;
    if (!World)
        return FString();
    TArray<FString> Entries;
    for (TActorIterator<AOpenGolfSurfaceBoundary> It(const_cast<UWorld*>(World)); It; ++It)
        if (IsValid(*It) && !It->IsActorBeingDestroyed())
            Entries.Add(FString::Printf(TEXT("%s|%s|%d|%s"), *It->GetFName().ToString(), *KindTag(It->SurfaceKind).ToString(),
                It->FollowsStandard() ? 1 : 0, *It->OutlineFingerprint()));
    // The ground under the turf carves the water bodies' beds, so their edits redraw it too.
    for (TActorIterator<AOpenGolfWaterBody> It(const_cast<UWorld*>(World)); It; ++It)
        if (IsValid(*It) && !It->IsActorBeingDestroyed())
            Entries.Add(TEXT("Water|") + It->BedFingerprint());
    Entries.Sort();
    return Entries.IsEmpty() ? FString() : Hash(FString::Join(Entries, TEXT("\n")));
}

bool AOpenGolfSurfaceBoundary::FollowsStandard() const
{
    return IsDerivedKind(SurfaceKind) && bFollowStandard && (DerivedFingerprint.IsEmpty() || DerivedFingerprint == OutlineFingerprint());
}

void AOpenGolfSurfaceBoundary::MarkDrawnFromStandard()
{
    if (!IsDerivedKind(SurfaceKind))
        return;
    Modify();
    DerivedFingerprint = OutlineFingerprint();
}

void AOpenGolfSurfaceBoundary::RebuildTrainingSurfaces()
{
#if WITH_EDITOR
    const FString Script = FPaths::ConvertRelativePathToFull(FPaths::ProjectPluginsDir() / TEXT("OpenGolfSavanna/Scripts/TrainingSplines.py"));
    if (GEngine && GetWorld() && !GetWorld()->IsGameWorld())
        GEngine->Exec(GetWorld(), *FString::Printf(TEXT("py \"%s\""), *Script));
#endif
}

void AOpenGolfSurfaceBoundary::ResetToStandard()
{
#if WITH_EDITOR
    if (!IsDerivedKind(SurfaceKind))
        return;
    const bool bTransaction = GEngine && GEngine->BeginTransaction(TEXT("OpenGolfBoundary"), NSLOCTEXT("OpenGolf", "ResetToStandard", "Reset Boundary To Standard"), this) != INDEX_NONE;
    Modify();
    bFollowStandard = true;
    DerivedFingerprint = OutlineFingerprint();
    if (bTransaction)
        GEngine->EndTransaction();
    OnBoundaryEdited.Broadcast(this);
#endif
}

void AOpenGolfSurfaceBoundary::GrowOutline()
{
    OffsetOutline(GrowByM);
}

void AOpenGolfSurfaceBoundary::ShrinkOutline()
{
    OffsetOutline(-GrowByM);
}

void AOpenGolfSurfaceBoundary::OffsetOutline(float OffsetM)
{
    const int32 Count = Outline->GetNumberOfSplinePoints();
    if (Count < 3 || !FMath::IsFinite(OffsetM) || FMath::IsNearlyZero(OffsetM))
        return;
#if WITH_EDITOR
    const bool bTransaction = GEngine && GEngine->BeginTransaction(TEXT("OpenGolfBoundary"),
        OffsetM > 0 ? NSLOCTEXT("OpenGolf", "GrowOutline", "Grow Boundary") : NSLOCTEXT("OpenGolf", "ShrinkOutline", "Shrink Boundary"), this) != INDEX_NONE;
#endif
    Modify();
    Outline->Modify();
    TArray<FVector> Points;
    TArray<FVector2D> Plan;
    for (int32 I = 0; I < Count; ++I)
    {
        Points.Add(Outline->GetLocationAtSplinePoint(I, ESplineCoordinateSpace::World));
        Plan.Add(FVector2D(Points.Last()));
    }
    // Anticlockwise in plan, the inside is left of the direction of travel, so outward is to the right.
    const double Outward = OpenGolfOutline::SignedArea(Plan) >= 0 ? 1 : -1;
    TArray<FVector> Moved;
    for (int32 I = 0; I < Count; ++I)
    {
        const FVector Tangent = Outline->GetTangentAtSplinePoint(I, ESplineCoordinateSpace::World).GetSafeNormal2D();
        Moved.Add(Points[I] + FVector(Tangent.Y, -Tangent.X, 0) * Outward * OffsetM * 100);
    }
    for (int32 I = 0; I < Count; ++I)
    {
        const int32 Before = (I + Count - 1) % Count, After = (I + 1) % Count;
        const double Old = (Points[I] - Points[Before]).Size2D() + (Points[After] - Points[I]).Size2D();
        const double New = (Moved[I] - Moved[Before]).Size2D() + (Moved[After] - Moved[I]).Size2D();
        const double Scale = Old > UE_KINDA_SMALL_NUMBER ? New / Old : 1;
        const FVector Arrive = Outline->GetArriveTangentAtSplinePoint(I, ESplineCoordinateSpace::World) * Scale;
        const FVector Leave = Outline->GetLeaveTangentAtSplinePoint(I, ESplineCoordinateSpace::World) * Scale;
        Outline->SetLocationAtSplinePoint(I, Moved[I], ESplineCoordinateSpace::World, false);
        Outline->SetTangentsAtSplinePoint(I, Arrive, Leave, ESplineCoordinateSpace::World, false);
    }
    Outline->UpdateSpline();
#if WITH_EDITOR
    if (bTransaction)
        GEngine->EndTransaction();
    OnBoundaryEdited.Broadcast(this);
#endif
}

#if WITH_EDITOR
void AOpenGolfSurfaceBoundary::PostEditMove(bool bFinished)
{
    Super::PostEditMove(bFinished);
    // The spline editor ends every point, tangent, insert and delete edit here too.
    if (bFinished)
        OnBoundaryEdited.Broadcast(this);
}

void AOpenGolfSurfaceBoundary::PostEditChangeProperty(FPropertyChangedEvent& Event)
{
    Super::PostEditChangeProperty(Event);
    if (Event.ChangeType != EPropertyChangeType::Interactive)
        OnBoundaryEdited.Broadcast(this);
}
#endif
