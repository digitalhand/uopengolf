// SPDX-License-Identifier: MIT
#include "Training/TrainingGolfBag.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/CollisionProfile.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "OpenGolfCourse.h"
#include "OpenGolfTerrain.h"
#include "UOpenGolfBall.h"
#include "UOpenGolfGameMode.h"
#include "UOpenGolfRange.h"

DEFINE_LOG_CATEGORY_STATIC(LogTrainingGolfBag, Log, All);

ATrainingGolfBag::ATrainingGolfBag()
{
    PrimaryActorTick.bCanEverTick = false;
    SetCanBeDamaged(false);
    Bag = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("Bag"));
    SetRootComponent(Bag);
    Bag->SetMobility(EComponentMobility::Movable);
    Bag->SetCollisionProfileName(UCollisionProfile::NoCollision_ProfileName);
    Bag->SetGenerateOverlapEvents(false);
    Bag->SetCanEverAffectNavigation(false);
    Bag->SetHiddenInSceneCapture(true);
}

void ATrainingGolfBag::OnConstruction(const FTransform& Transform)
{
    Super::OnConstruction(Transform);
    // Placing one in the editor gives it the mesh, which the map then keeps.
    LoadMesh();
}

void ATrainingGolfBag::BeginPlay()
{
    Super::BeginPlay();
    LoadMesh();
    // Training's own prop, though it stands in the range's map, which a course round can share. Whichever begins play
    // first, the session (it shows every bag) or the bag, Training shows it.
    const AUOpenGolfGameMode* Mode = GetWorld()->GetAuthGameMode<AUOpenGolfGameMode>();
    SetActorHiddenInGame(!(Mode && Mode->GetTrainingSession()));
}

void ATrainingGolfBag::LoadMesh()
{
    if (Bag->GetStaticMesh())
        return;
    // Loaded here, not by a constructor finder, which would root the builder-made materials.
    if (UStaticMesh* Mesh = LoadObject<UStaticMesh>(nullptr, OpenGolfCourse::GolfBagMeshPath))
        Bag->SetStaticMesh(Mesh);
    else
        UE_LOG(LogTrainingGolfBag, Warning, TEXT("No golf bag mesh at %s; %s shows none."), OpenGolfCourse::GolfBagMeshPath, *GetName());
}

void ATrainingGolfBag::StandBesideTee()
{
    TActorIterator<AUOpenGolfRange> Range(GetWorld());
    if (!Range)
    {
        UE_LOG(LogTrainingGolfBag, Warning, TEXT("%s stands beside a range's tee, and this map has no range."), *GetName());
        return;
    }
    StandBeside(**Range);
}

bool ATrainingGolfBag::StandBeside(const AUOpenGolfRange& Range)
{
    LoadMesh();
    const UStaticMesh* Mesh = Bag->GetStaticMesh();
    if (!Mesh)
        return false;
    const FVector Tee = Range.GetTeeLocation();
    const AOpenGolfTerrainArea* Terrain = Range.Terrain.Get();
    // The ground the ball lands on, as the tee itself is found (AUOpenGolfRange::GetTeeLocation).
    const auto GroundZ = [Terrain, &Tee](const FVector2D& XY) -> TOptional<double>
    {
        FVector Ground, Normal;
        if (IsValid(Terrain) && Terrain->GroundAt(FVector(XY, Tee.Z), Ground, Normal, AUOpenGolfBall::ContactChannel))
            return Ground.Z;
        return {};
    };
    using namespace TrainingGolfBag;
    Modify();
    Bag->Modify();
    SetActorTransform(StandOnGround(Stand(Tee, Range.GetActorRotation().Yaw), BackAxis(Mesh->GetBoundingBox()), GroundZ, Tee.Z));
    return true;
}

namespace TrainingGolfBag
{
    FStand Stand(const FVector& Tee, double AimYawDeg)
    {
        // Unreal's frame: yaw turns X toward Y, so the right of the target line is the aim turned a quarter clockwise.
        const FVector2D Forward(FMath::Cos(FMath::DegreesToRadians(AimYawDeg)), FMath::Sin(FMath::DegreesToRadians(AimYawDeg)));
        const FVector2D Right(-Forward.Y, Forward.X);
        const FVector2D TeeXY(Tee);
        FStand Result;
        Result.Base = TeeXY + Forward * ForwardCm + Right * RightCm;
        const FVector2D ToCamera = TeeXY - Forward * CameraBackCm - Result.Base;
        Result.FacingYawDeg = FMath::RadiansToDegrees(FMath::Atan2(ToCamera.Y, ToCamera.X)) + ExtraYawDeg;
        return Result;
    }

    FVector2D BackAxis(const FBox& LocalBounds)
    {
        // The legs reach far further back than the pockets reach forward or the body to either side.
        const TPair<FVector2D, double> Reach[] = {
            {FVector2D(1, 0), LocalBounds.Max.X}, {FVector2D(-1, 0), -LocalBounds.Min.X},
            {FVector2D(0, 1), LocalBounds.Max.Y}, {FVector2D(0, -1), -LocalBounds.Min.Y}};
        const TPair<FVector2D, double>* Best = &Reach[0];
        for (const auto& Side : Reach)
            if (Side.Value > Best->Value)
                Best = &Side;
        return Best->Key;
    }

    double MeshYawDeg(const FStand& Stand, const FVector2D& LocalBack)
    {
        return Stand.FacingYawDeg - FMath::RadiansToDegrees(FMath::Atan2(-LocalBack.Y, -LocalBack.X));
    }

    TStaticArray<FVector2D, 2> Feet(const FStand& Stand, const FVector2D& LocalBack)
    {
        const double Yaw = FMath::DegreesToRadians(MeshYawDeg(Stand, LocalBack));
        const double C = FMath::Cos(Yaw), S = FMath::Sin(Yaw);
        const FVector2D Side(-LocalBack.Y, LocalBack.X);
        TStaticArray<FVector2D, 2> Result;
        for (int32 Index = 0; Index < 2; ++Index)
        {
            const FVector2D Local = LocalBack * FootBackCm + Side * (Index == 0 ? -FootSideCm : FootSideCm);
            Result[Index] = Stand.Base + FVector2D(Local.X * C - Local.Y * S, Local.X * S + Local.Y * C);
        }
        return Result;
    }

    FTransform StandOnGround(const FStand& Stand, const FVector2D& LocalBack,
        TFunctionRef<TOptional<double>(const FVector2D&)> GroundZ, double FallbackZ)
    {
        const double BaseZ = GroundZ(Stand.Base).Get(FallbackZ);
        const FVector Base(Stand.Base, BaseZ);
        const TStaticArray<FVector2D, 2> FeetXY = Feet(Stand, LocalBack);
        const FVector A(FeetXY[0], GroundZ(FeetXY[0]).Get(BaseZ));
        const FVector B(FeetXY[1], GroundZ(FeetXY[1]).Get(BaseZ));
        FVector Up = FVector::CrossProduct(A - Base, B - Base).GetSafeNormal();
        if (Up.IsNearlyZero())
            Up = FVector::UpVector;
        else if (Up.Z < 0)
            Up = -Up;
        const double Yaw = FMath::DegreesToRadians(MeshYawDeg(Stand, LocalBack));
        const FVector Forward(FMath::Cos(Yaw), FMath::Sin(Yaw), 0);
        return FTransform(FRotationMatrix::MakeFromZX(Up, Forward).Rotator(), Base);
    }

    void ShowAll(const UWorld& World, bool bShown)
    {
        for (TActorIterator<ATrainingGolfBag> It(&World); It; ++It)
            It->SetActorHiddenInGame(!bShown);
    }
} // namespace TrainingGolfBag
