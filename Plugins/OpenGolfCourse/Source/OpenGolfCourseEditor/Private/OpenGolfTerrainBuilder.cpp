// SPDX-License-Identifier: MIT
#include "OpenGolfTerrainBuilder.h"
#include "OpenGolfTerrainBuilderShared.h"
#include "OpenGolfTerrainTiles.h"
#include "OpenGolfTerrainBoundaries.h"
#include "OpenGolfBoundaryIndex.h"
#include "OpenFairwayBall.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Misc/FileHelper.h"
#include "Serialization/MemoryReader.h"
#include "ScopedTransaction.h"
#include "OpenGolfTerrain.h"
#include "OpenGolfAssetNames.h"
#include "OpenGolfWaterBody.h"
#include "OpenGolfCourse.h"
#include "OpenFairwayPhysicalMaterial.h"
#include "AssetRegistry/AssetRegistryModule.h"
#include "CompGeom/Delaunay2.h"
#include "Components/StaticMeshComponent.h"
#include "Editor.h"
#include "Editor/UnrealEdTypes.h"
#include "LevelEditorViewport.h"
#include "Settings/LevelEditorViewportSettings.h"
#include "Engine/StaticMesh.h"
#include "Engine/StaticMeshActor.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "Landscape.h"
#include "LandscapeComponent.h"
#include "LandscapeInfo.h"
#include "Materials/MaterialInterface.h"
#include "MeshDescription.h"
#include "Misc/PackageName.h"
#include "Modules/ModuleManager.h"
#include "PhysicsEngine/BodySetup.h"
#include "StaticMeshAttributes.h"
#include "StaticMeshCompiler.h"
#include "Misc/SecureHash.h"
#include "UObject/SavePackage.h"

IMPLEMENT_MODULE(FDefaultModuleImpl, OpenGolfCourseEditor)

namespace OpenGolfTerrainBuild
{
    bool SaveAsset(UObject* Asset)
    {
        UPackage* Package = Asset->GetOutermost();
        FAssetRegistryModule::AssetCreated(Asset);
        Package->MarkPackageDirty();
        FSavePackageArgs Args;
        Args.TopLevelFlags = RF_Public | RF_Standalone;
        return UPackage::SavePackage(Package, Asset,
            *FPackageName::LongPackageNameToFilename(Package->GetName(), FPackageName::GetAssetPackageExtension()), Args);
    }

    /** The preset's OpenFairway surface by name, such as "Rough": names its ground meshes, actors and physical material. */
    FString SurfaceName(const UOpenGolfSurfacePreset* Surface)
    {
        return StaticEnum<EOpenFairwaySurface>()->GetNameStringByValue(static_cast<int64>(Surface->Surface));
    }

    UOpenFairwayPhysicalMaterial* Physical(const UOpenGolfSurfacePreset* Surface)
    {
        return LoadObject<UOpenFairwayPhysicalMaterial>(nullptr, *OpenGolfCourse::SurfacePhysicalMaterialPath(SurfaceName(Surface)));
    }

    /** Owns, tags, labels and files a generated actor (Docs/ContentNaming.md#actors). */
    void OwnActor(AActor* Actor, AOpenGolfTerrainArea* Area, const FString& Label, const FString& Folder)
    {
        Actor->SetOwner(Area);
        Actor->Tags.AddUnique(AOpenGolfTerrainArea::GeneratedTag);
        Actor->SetActorLabel(Label);
        Actor->SetFolderPath(FName(*Folder));
    }

    /** Destroys the area's generated actors tagged Tag, which a rebuild replaces, and forgets any already gone. */
    void RemoveTagged(AOpenGolfTerrainArea* Area, FName Tag)
    {
        Area->GeneratedActors.RemoveAll([Area, Tag](AActor* Actor)
        {
            if (!IsValid(Actor)) return true;
            if (Actor->GetOwner() != Area || !Actor->ActorHasTag(Tag)) return false;
            Area->GetWorld()->DestroyActor(Actor);
            return true;
        });
    }

    /** A ground actor showing Mesh, labelled with the mesh's name and keyed for rebuilds by Tag. */
    AStaticMeshActor* SpawnGround(AOpenGolfTerrainArea* Area, UStaticMesh* Mesh, UOpenGolfSurfacePreset* Preset, FName Tag, bool bCollision, const FString& Folder)
    {
        auto* Actor = Area->GetWorld()->SpawnActor<AStaticMeshActor>();
        OwnActor(Actor, Area, Mesh->GetName(), Folder);
        Actor->Tags.Add(Tag);
        Actor->SetActorTransform(Area->GetActorTransform());
        auto* Component = Actor->GetStaticMeshComponent();
        Component->SetStaticMesh(Mesh);
        Component->SetCollisionProfileName(bCollision ? TEXT("BlockAll") : TEXT("NoCollision"));
        Component->SetCanEverAffectNavigation(false);
        if (Preset)
            Component->SetPhysMaterialOverride(Physical(Preset));
        else
            Component->SetCastShadow(false);
        Area->GeneratedActors.Add(Actor);
        return Actor;
    }

    bool ReadElevationGrid(const FString& Filename, int64 MaxBytes, FOpenGolfElevationGrid& Out, FString& Error)
    {
        TArray<uint8> Bytes;
        if (IFileManager::Get().FileSize(*Filename) > MaxBytes || !FFileHelper::LoadFileToArray(Bytes, *Filename) ||
            Bytes.Num() < 36 || FMemory::Memcmp(Bytes.GetData(), "OGE1", 4))
        {
            Error = TEXT("Select a prepared course elevation file.");
            return false;
        }
        FMemoryReader Reader(Bytes);
        Reader.Seek(4);
        double X, Y;
        Reader << Out.Size.X << Out.Size.Y << X << Y << Out.SpacingM;
        if (Out.Size.X < 2 || Out.Size.Y < 2 || int64(Out.Size.X) * Out.Size.Y != (Bytes.Num() - 36) / 4 || (Bytes.Num() - 36) % 4 ||
            !(Out.SpacingM > 0))
        {
            Error = TEXT("The elevation grid has the wrong size.");
            return false;
        }
        Out.OriginM = FVector2D(X, Y);
        Out.HeightsM.SetNumUninitialized(Out.Size.X * Out.Size.Y);
        Reader.Serialize(Out.HeightsM.GetData(), Bytes.Num() - 36);
        return true;
    }
}
using namespace OpenGolfTerrainBuild;

double FOpenGolfElevationGrid::HeightAt(FVector2D PointM) const
{
    const FVector2D Grid = (PointM - OriginM) / SpacingM;
    const double X = FMath::Clamp(Grid.X, 0.0, double(Size.X - 1));
    const double Y = FMath::Clamp(Grid.Y, 0.0, double(Size.Y - 1));
    const int32 Col = FMath::Min(FMath::FloorToInt(X), Size.X - 2);
    const int32 Row = FMath::Min(FMath::FloorToInt(Y), Size.Y - 2);
    const int32 A = Row * Size.X + Col, B = A + Size.X;
    return FMath::Lerp(FMath::Lerp(HeightsM[A], HeightsM[A + 1], X - Col), FMath::Lerp(HeightsM[B], HeightsM[B + 1], X - Col), Y - Row);
}

FBox2D FOpenGolfElevationGrid::BoundsM() const
{
    return FBox2D(OriginM, OriginM + FVector2D(Size.X - 1, Size.Y - 1) * SpacingM);
}

namespace
{
    using UE::Geometry::FIndex2i;
    using UE::Geometry::FIndex3i;
    const FName GeneratedTag = AOpenGolfTerrainArea::GeneratedTag;
    /**
     * Distance field resolution of a ground square. At the default density a 64 m square asks for 1,280 voxels a side
     * and hits the 126 cap: about 2 MB and seconds of "Preparing Mesh Cards" per mesh, for ground only Lumen reads
     * (off unless a player turns it on). 0.05 gives 63 voxels, about 1 m, for an eighth of the time and memory.
     */
    constexpr float TileDistanceFieldResolutionScale = 0.05f;

    uint16 EncodeHeight(double HeightM)
    {
        return static_cast<uint16>(FMath::Clamp(FMath::RoundToInt(32768 + HeightM * 128), 0, 65535));
    }

    ALandscape* MakeLandscape(AOpenGolfTerrainArea* Area, FVector2D Minimum, FVector2D Maximum, const FString& Label)
    {
        const auto& D = *Area->Definition;
        const int32 NX = FMath::RoundToInt((Maximum.X - Minimum.X) / D.LandscapeSpacingM);
        const int32 NY = FMath::RoundToInt((Maximum.Y - Minimum.Y) / D.LandscapeSpacingM);
        TMap<FGuid, TArray<uint16>> HeightData;
        auto& Heights = HeightData.Add(FGuid());
        Heights.SetNumUninitialized((NX + 1) * (NY + 1));
        for (int32 Y = 0; Y <= NY; ++Y)
            for (int32 X = 0; X <= NX; ++X)
                Heights[Y * (NX + 1) + X] = EncodeHeight(D.HeightAt(Minimum + FVector2D(X, Y) * D.LandscapeSpacingM));
        FActorSpawnParameters Params;
        Params.ObjectFlags |= RF_Transactional;
        ALandscape* Land = Area->GetWorld()->SpawnActor<ALandscape>(Params);
        OwnActor(Land, Area, Label, TEXT("Terrain/Landscape"));
        Land->SetActorLocation(Area->GetActorTransform().TransformPosition(FVector(Minimum.X * 100, Minimum.Y * 100, 0)));
        Land->SetActorRotation(Area->GetActorRotation());
        Land->SetActorScale3D(FVector(D.LandscapeSpacingM * 100, D.LandscapeSpacingM * 100, 100));
        Land->LandscapeMaterial = D.DefaultSurface->Material;
        Land->DefaultPhysMaterial = Physical(D.DefaultSurface);
        Land->CollisionMipLevel = 0;
        Land->SimpleCollisionMipLevel = 0;
        TMap<FGuid, TArray<FLandscapeImportLayerInfo>> Layers;
        Layers.Add(FGuid());
        Land->Import(FGuid::NewGuid(), 0, 0, NX, NY, 1, 63, HeightData, nullptr, Layers, ELandscapeImportAlphamapType::Additive, {});
        Land->CreateLandscapeInfo();
        Land->RegisterAllComponents();
        Land->UpdateAllComponentMaterialInstances();
        Land->MarkPackageDirty();
        return Land;
    }

    bool Triangulate(const UOpenGolfTerrainDefinition& D, TArray<FVector2D>& Points, TArray<FIndex3i>& Triangles, FString& Error)
    {
        TArray<FIndex2i> Edges;
        auto AddLoop = [&](const TArray<FVector2D>& Outline, double Spacing)
        {
            const int32 Start = Points.Num();
            for (int32 I = 0; I < Outline.Num(); ++I)
            {
                const FVector2D A = Outline[I], B = Outline[(I + 1) % Outline.Num()];
                const int32 Steps = FMath::Max(1, FMath::CeilToInt((B - A).Size() / Spacing));
                for (int32 S = 0; S < Steps; ++S)
                    Points.Add(FMath::Lerp(A, B, static_cast<double>(S) / Steps));
            }
            for (int32 I = Start; I < Points.Num(); ++I)
                Edges.Emplace(I, I + 1 == Points.Num() ? Start : I + 1);
        };
        const FVector2D Min = D.DetailMinimumM, Max = D.DetailMaximumM;
        const TArray<FVector2D> Boundary = {Min, FVector2D(Max.X, Min.Y), Max, FVector2D(Min.X, Max.Y)};
        AddLoop(Boundary, D.LandscapeSpacingM);
        for (const auto& R : D.Regions)
            AddLoop(R.OutlineM, R.SpacingM);
        auto NearEdge = [&](FVector2D P)
        {
            for (const auto& R : D.Regions)
                if (D.DistanceToOutline(R.OutlineM, P) < 0.05)
                    return true;
            return false;
        };
        for (double Y = Min.Y + D.DetailSpacingM * 0.5; Y < Max.Y; Y += D.DetailSpacingM)
            for (double X = Min.X + D.DetailSpacingM * 0.5; X < Max.X; X += D.DetailSpacingM)
            {
                const FVector2D P(X, Y);
                bool Fine = false;
                for (const auto& R : D.Regions)
                    Fine |= R.SpacingM < D.DetailSpacingM && D.Contains(R.OutlineM, P);
                if (!Fine && !NearEdge(P))
                    Points.Add(P);
            }
        for (int32 RI = 0; RI < D.Regions.Num(); ++RI)
        {
            const auto& R = D.Regions[RI];
            if (R.SpacingM >= D.DetailSpacingM)
                continue;
            FBox2D Box(R.OutlineM);
            for (double Y = Box.Min.Y + R.SpacingM * 0.5; Y < Box.Max.Y; Y += R.SpacingM)
                for (double X = Box.Min.X + R.SpacingM * 0.5; X < Box.Max.X; X += R.SpacingM)
                {
                    const FVector2D P(X, Y);
                    if (!D.Contains(R.OutlineM, P) || NearEdge(P))
                        continue;
                    bool Finer = false;
                    for (int32 Other = 0; Other < D.Regions.Num(); ++Other)
                        if (Other != RI && (D.Regions[Other].SpacingM < R.SpacingM || (D.Regions[Other].SpacingM == R.SpacingM && Other > RI)))
                            Finer |= D.Contains(D.Regions[Other].OutlineM, P);
                    if (!Finer)
                        Points.Add(P);
                    if (Points.Num() > 200000)
                    {
                        Error = TEXT("Detailed terrain exceeds 200,000 vertices; increase sample spacing.");
                        return false;
                    }
                }
        }
        UE::Geometry::FDelaunay2 DT;
        DT.bAutomaticallyFixEdgesToDuplicateVertices = true;
        if (!DT.Triangulate(Points, Edges))
        {
            Error = TEXT("Could not triangulate terrain. Check touching or crossing region outlines.");
            return false;
        }
        Triangles = DT.GetTriangles();
        return !Triangles.IsEmpty();
    }

    template <typename T>
    void HashValue(FMD5& Hash, const T& Value)
    {
        Hash.Update(reinterpret_cast<const uint8*>(&Value), sizeof(T));
    }

    /** Text into a content key, with its length, so that "ab" then "c" differs from "a" then "bc". */
    void HashText(FMD5& Hash, const FString& Text)
    {
        const FTCHARToUTF8 Utf8(*Text);
        Hash.Update(reinterpret_cast<const uint8*>(Utf8.Get()), Utf8.Length());
        HashValue(Hash, Utf8.Length());
    }

    /**
     * The description of a ground mesh for Preset, false when it has no triangles. The detail area keeps only
     * triangles on Preset (all of them when bPresorted) and matches the Landscape's height steps at its border; a course
     * square (bTile) passes triangles already sorted by surface and has no Landscape beside it. Hash, when given, takes
     * every vertex and corner.
     */
    bool DescribeMesh(const UOpenGolfTerrainDefinition& D, UOpenGolfSurfacePreset* Preset, const TArray<FVector2D>& Points,
        const TArray<FIndex3i>& Triangles, FMeshDescription& Description, bool bTile, bool bPresorted, FMD5* Hash = nullptr)
    {
        FStaticMeshAttributes Attributes(Description);
        Attributes.Register();
        auto Positions = Attributes.GetVertexPositions();
        auto Normals = Attributes.GetVertexInstanceNormals();
        auto Tangents = Attributes.GetVertexInstanceTangents();
        auto Signs = Attributes.GetVertexInstanceBinormalSigns();
        auto UVs = Attributes.GetVertexInstanceUVs();
        UVs.SetNumChannels(1);
        const FPolygonGroupID Group = Description.CreatePolygonGroup();
        Attributes.GetPolygonGroupMaterialSlotNames()[Group] = TEXT("Surface");
        TMap<int32, FVertexID> Vertices;
        for (auto T : Triangles)
        {
            const FVector2D P = (Points[T.A] + Points[T.B] + Points[T.C]) / 3;
            if (!bTile && !bPresorted && D.SurfaceAt(P) != Preset)
                continue;
            const FVector2D AB = Points[T.B] - Points[T.A], AC = Points[T.C] - Points[T.A];
            if (AB.X * AC.Y - AB.Y * AC.X > 0)
                Swap(T.B, T.C);
            TArray<FVertexInstanceID> Corners;
            for (int32 Index : {T.A, T.B, T.C})
            {
                const FVector2D V = Points[Index];
                FVertexID* Found = Vertices.Find(Index);
                FVertexID ID;
                if (Found)
                    ID = *Found;
                else
                {
                    ID = Description.CreateVertex();
                    Vertices.Add(Index, ID);
                    double Z = D.HeightAt(V);
                    if (!bTile && (FMath::IsNearlyEqual(V.X, D.DetailMinimumM.X) || FMath::IsNearlyEqual(V.X, D.DetailMaximumM.X) ||
                        FMath::IsNearlyEqual(V.Y, D.DetailMinimumM.Y) || FMath::IsNearlyEqual(V.Y, D.DetailMaximumM.Y)))
                        Z = (static_cast<int32>(EncodeHeight(Z)) - 32768) / 128.0;
                    Positions[ID] = FVector3f(V.X * 100, V.Y * 100, Z * 100);
                }
                const FVertexInstanceID VI = Description.CreateVertexInstance(ID);
                const FVector N = D.NormalAt(V);
                Normals[VI] = FVector3f(N);
                Tangents[VI] = FVector3f((FVector::ForwardVector - N * N.X).GetSafeNormal());
                Signs[VI] = 1;
                UVs.Set(VI, 0, FVector2f(V));
                Corners.Add(VI);
                if (Hash)
                {
                    HashValue(*Hash, ID.GetValue());
                    HashValue(*Hash, Positions[ID]);
                    HashValue(*Hash, Normals[VI]);
                    HashValue(*Hash, Tangents[VI]);
                    HashValue(*Hash, UVs.Get(VI, 0));
                }
            }
            Description.CreatePolygon(Group, Corners);
        }
        return Description.Triangles().Num() > 0;
    }

    /** Saves Description as a ground mesh for Preset at PackageName; a course square (bTile) keeps its own normals. */
    UStaticMesh* SaveMesh(FMeshDescription& Description, UOpenGolfSurfacePreset* Preset, const FString& PackageName, bool bTile)
    {
        UPackage* Package = CreatePackage(*PackageName);
        auto* Mesh = NewObject<UStaticMesh>(Package, *FPackageName::GetLongPackageAssetName(PackageName), RF_Public | RF_Standalone);
        Mesh->GetStaticMaterials().Add(FStaticMaterial(Preset->Material, TEXT("Surface")));
        if (bTile)
        {
            // Keep the elevation grid's normals, which agree along every square and surface edge; recomputed normals
            // would only see one side. Course lighting is dynamic, so no lightmap UVs either.
            FMeshBuildSettings& Settings = Mesh->AddSourceModel().BuildSettings;
            Settings.bRecomputeNormals = false;
            Settings.bRecomputeTangents = false;
            Settings.bGenerateLightmapUVs = false;
            Settings.DistanceFieldResolutionScale = TileDistanceFieldResolutionScale;
        }
        UStaticMesh::FBuildMeshDescriptionsParams Params;
        Params.bBuildSimpleCollision = false;
        Params.bFastBuild = false;
        Mesh->BuildFromMeshDescriptions({&Description}, Params);
        FStaticMeshCompilingManager::Get().FinishCompilation({Mesh});
        Mesh->CreateBodySetup();
        Mesh->GetBodySetup()->CollisionTraceFlag = CTF_UseComplexAsSimple;
        Mesh->GetBodySetup()->PhysMaterial = Physical(Preset);
        Mesh->GetBodySetup()->InvalidatePhysicsData();
        Mesh->GetBodySetup()->CreatePhysicsMeshes();
        return SaveAsset(Mesh) ? Mesh : nullptr;
    }

    UStaticMesh* MakeMesh(const UOpenGolfTerrainDefinition& D, UOpenGolfSurfacePreset* Preset, const TArray<FVector2D>& Points,
        const TArray<FIndex3i>& Triangles, const FString& PackageName, bool bTile = false, bool bPresorted = false)
    {
        FMeshDescription Description;
        return DescribeMesh(D, Preset, Points, Triangles, Description, bTile, bPresorted) ? SaveMesh(Description, Preset, PackageName, bTile) : nullptr;
    }

    /** One mesh of a course square: its asset name, its surface and its description. */
    struct FTileMesh
    {
        FString Name;
        UOpenGolfSurfacePreset* Preset = nullptr;
        FMeshDescription Description;
    };

    /** Raise it when a square's meshes are built differently from the same content, so that every square gets a new folder. */
    constexpr int32 TileMeshVersion = 1;

    /** A course square's meshes, one per surface preset, and their content key (UOpenGolfTerrainBuilder::CourseTileKey). */
    bool DescribeTile(const UOpenGolfTerrainDefinition& D, FIntPoint Tile, TArray<FTileMesh>& Meshes, FString& Key, FString& Error)
    {
        OpenGolfTerrainTiles::FTile Ground;
        if (!OpenGolfTerrainTiles::Triangulate(D, Tile, Ground, Error))
            return false;
        TMap<UOpenGolfSurfacePreset*, TArray<FIndex3i>> Groups;
        for (int32 I = 0; I < Ground.Triangles.Num(); ++I)
            Groups.FindOrAdd(Ground.Surfaces[I]).Add(Ground.Triangles[I]);
        FMD5 Hash;
        HashValue(Hash, TileMeshVersion);
        HashValue(Hash, TileDistanceFieldResolutionScale);
        TSet<FString> Names;
        for (const auto& [Preset, Triangles] : Groups)
        {
            const UOpenFairwayPhysicalMaterial* Physics = Preset ? Physical(Preset) : nullptr;
            if (!Preset || !Preset->Material || !Physics)
            {
                Error = TEXT("A tile surface is missing its visual or physical material.");
                return false;
            }
            // Two presets of one surface in a square (a tee and a fairway, say) get variants: SM_Fairway_Tile_0_0_02.
            FString Name = OpenGolfAssetNames::TileMesh(SurfaceName(Preset), Tile);
            for (int32 Number = 2; Names.Contains(Name); ++Number)
                Name = OpenGolfAssetNames::TileMesh(SurfaceName(Preset), Tile) + TEXT("_") + OpenGolfAssetNames::Variant(Number);
            Names.Add(Name);
            FTileMesh& Mesh = Meshes.AddDefaulted_GetRef();
            Mesh.Name = Name;
            Mesh.Preset = Preset;
            HashText(Hash, Name);
            HashText(Hash, Preset->Material->GetPathName());
            HashText(Hash, Physics->GetPathName());
            if (!DescribeMesh(D, Preset, Ground.Points, Triangles, Mesh.Description, true, false, &Hash))
            {
                Error = TEXT("A tile surface has no triangles.");
                return false;
            }
        }
        uint8 Digest[16];
        Hash.Final(Digest);
        Key = BytesToHex(Digest, UE_ARRAY_COUNT(Digest));
        return true;
    }
}

bool UOpenGolfTerrainBuilder::BuildTerrain(AOpenGolfTerrainArea* Area, const FString& OutputFolder, bool ReplaceGenerated, FString& Error)
{
    Error.Reset();
    if (!IsValid(Area) || !Area->Definition || !Area->GetWorld() || Area->GetWorld()->IsGameWorld())
    {
        Error = TEXT("Select a terrain area with a definition in an editor world.");
        return false;
    }
    if (!Area->Definition->Validate(Error))
        return false;
    if (!FPackageName::IsValidLongPackageName(OutputFolder) || !Area->GetActorScale3D().Equals(FVector::OneVector) ||
        !FMath::IsNearlyZero(Area->GetActorRotation().Pitch) || !FMath::IsNearlyZero(Area->GetActorRotation().Roll))
    {
        Error = TEXT("Use a valid content folder, unit scale, and yaw-only terrain rotation.");
        return false;
    }
    if (!Area->GeneratedActors.IsEmpty() && !ReplaceGenerated)
    {
        Error = TEXT("This area already has generated actors. Explicitly select replacement to rebuild it.");
        return false;
    }
    for (const AActor* Actor : Area->GeneratedActors)
        if (IsValid(Actor) && (Actor->GetOwner() != Area || !Actor->ActorHasTag(GeneratedTag)))
        {
            Error = TEXT("A generated actor has changed ownership. Existing content was preserved.");
            return false;
        }
    TArray<UOpenGolfSurfacePreset*> Surfaces = {Area->Definition->DefaultSurface};
    for (const auto& R : Area->Definition->Regions)
        Surfaces.AddUnique(R.Surface);
    for (const auto* Surface : Surfaces)
        if (!Surface || !Surface->Material || !Physical(Surface))
        {
            Error = TEXT("All surface presets need a material and an existing OpenFairway physical material.");
            return false;
        }
    TArray<FVector2D> Points;
    TArray<FIndex3i> Triangles;
    if (!Triangulate(*Area->Definition, Points, Triangles, Error))
        return false;
    const FGuid NewId = FGuid::NewGuid();
    const FString Folder = OutputFolder / (TEXT("Build_") + NewId.ToString(EGuidFormats::Digits));
    TArray<TPair<UOpenGolfSurfacePreset*, UStaticMesh*>> Meshes;
    for (int32 I = 0; I < Surfaces.Num(); ++I)
    {
        auto* Mesh = MakeMesh(*Area->Definition, Surfaces[I], Points, Triangles, Folder / OpenGolfAssetNames::SurfaceMesh(I));
        if (!Mesh)
        {
            Error = TEXT("A surface mesh could not be built or saved. The existing terrain was preserved.");
            return false;
        }
        Meshes.Emplace(Surfaces[I], Mesh);
    }
    TArray<TObjectPtr<AActor>> Created;
    for (auto [Preset, Mesh] : Meshes)
    {
        auto* Actor = Area->GetWorld()->SpawnActor<AStaticMeshActor>();
        OwnActor(Actor, Area, OpenGolfAssetNames::GroundLabel(SurfaceName(Preset)), OpenGolfAssetNames::SurfaceFolder(SurfaceName(Preset)));
        Actor->SetActorTransform(Area->GetActorTransform());
        auto* Component = Actor->GetStaticMeshComponent();
        Component->SetStaticMesh(Mesh);
        Component->SetCollisionProfileName(TEXT("BlockAll"));
        Component->SetPhysMaterialOverride(Physical(Preset));
        Component->SetCanEverAffectNavigation(false);
        Created.Add(Actor);
    }
    const auto& D = *Area->Definition;
    Created.Add(MakeLandscape(Area, D.MinimumM, FVector2D(D.DetailMinimumM.X, D.MaximumM.Y), OpenGolfAssetNames::KindLabel(TEXT("Landscape"), TEXT("West"))));
    Created.Add(MakeLandscape(Area, FVector2D(D.DetailMaximumM.X, D.MinimumM.Y), D.MaximumM, OpenGolfAssetNames::KindLabel(TEXT("Landscape"), TEXT("East"))));
    Created.Add(MakeLandscape(Area, FVector2D(D.DetailMinimumM.X, D.MinimumM.Y), FVector2D(D.DetailMaximumM.X, D.DetailMinimumM.Y), OpenGolfAssetNames::KindLabel(TEXT("Landscape"), TEXT("South"))));
    Created.Add(MakeLandscape(Area, FVector2D(D.DetailMinimumM.X, D.DetailMaximumM.Y), FVector2D(D.DetailMaximumM.X, D.MaximumM.Y), OpenGolfAssetNames::KindLabel(TEXT("Landscape"), TEXT("North"))));
    Area->Modify();
    for (AActor* Actor : Area->GeneratedActors)
        if (IsValid(Actor))
            Area->GetWorld()->DestroyActor(Actor);
    Area->GeneratedActors = MoveTemp(Created);
    Area->GenerationId = NewId;
    Area->MarkPackageDirty();
    UE_LOG(LogTemp, Display, TEXT("OpenGolf terrain built: %d vertices, %d triangles, %d actors. Save the level to keep the result."), Points.Num(), Triangles.Num(), Area->GeneratedActors.Num());
    // New ground meshes are the water's ground too.
    AOpenGolfWaterBody::EnsureWaterZone(Area->GetWorld());
    return true;
}

bool UOpenGolfTerrainBuilder::BuildBoundarySurfaces(AOpenGolfTerrainArea* Area, const FString& OutputFolder, FString& Error)
{
    Error.Reset();
    auto Fail = [&Error]()
    {
        UE_LOG(LogTemp, Error, TEXT("OpenGolf boundary ground failed; the existing ground was kept: %s"), *Error);
        return false;
    };
    if (!IsValid(Area) || !Area->Definition || !Area->GetWorld() || Area->GetWorld()->IsGameWorld() ||
        !FPackageName::IsValidLongPackageName(OutputFolder))
    {
        Error = TEXT("Select a terrain area with a definition in an editor world, and a valid content folder.");
        return Fail();
    }
    const auto& D = *Area->Definition;
    if (!D.Validate(Error))
        return Fail();
    OpenGolfTerrainBoundaries::FGround Ground;
    if (!OpenGolfTerrainBoundaries::Triangulate(D, Ground, Error))
        return Fail();
    TArray<FName> Kinds;
    TMap<FName, TArray<FIndex3i>> Triangles;
    TMap<FName, UOpenGolfSurfacePreset*> Surfaces;
    for (int32 I = 0; I < Ground.Triangles.Num(); ++I)
    {
        const FOpenGolfBoundaryFace& Face = D.BoundaryFaces[Ground.Faces[I]];
        if (!Triangles.Contains(Face.Kind))
        {
            Kinds.Add(Face.Kind);
            Surfaces.Add(Face.Kind, Face.Surface);
        }
        Triangles.FindOrAdd(Face.Kind).Add(Ground.Triangles[I]);
    }
    for (const FName Kind : Kinds)
        if (!Physical(Surfaces[Kind]))
        {
            Error = FString::Printf(TEXT("The '%s' surface has no OpenFairway physical material."), *Kind.ToString());
            return Fail();
        }
    const FString Folder = OutputFolder / (TEXT("Build_") + FGuid::NewGuid().ToString(EGuidFormats::Digits));
    TArray<UStaticMesh*> Meshes;
    for (const FName Kind : Kinds)
    {
        UStaticMesh* Mesh = MakeMesh(D, Surfaces[Kind], Ground.Points, Triangles[Kind], Folder / OpenGolfAssetNames::BoundaryMesh(Kind), false, true);
        if (!Mesh)
        {
            Error = FString::Printf(TEXT("The '%s' ground mesh could not be built or saved."), *Kind.ToString());
            return Fail();
        }
        Meshes.Add(Mesh);
    }
    Area->Modify();
    for (int32 I = Area->GeneratedActors.Num() - 1; I >= 0; --I)
    {
        AActor* Actor = Area->GeneratedActors[I];
        if (IsValid(Actor) && Actor->GetOwner() == Area &&
            (SurfaceMeshIndex(*Actor) != INDEX_NONE || Actor->ActorHasTag(AOpenGolfTerrainArea::BoundarySurfaceTag)))
        {
            Area->GetWorld()->DestroyActor(Actor);
            Area->GeneratedActors.RemoveAt(I);
        }
    }
    for (int32 I = 0; I < Kinds.Num(); ++I)
    {
        const FName Kind = Kinds[I];
        UOpenGolfSurfacePreset* Preset = Surfaces[Kind];
        const FName SurfaceTag = AOpenFairwayBall::GetSurfaceTag(Preset->Surface);
        auto* Actor = Area->GetWorld()->SpawnActor<AStaticMeshActor>();
        OwnActor(Actor, Area, OpenGolfAssetNames::BoundaryMesh(Kind), OpenGolfAssetNames::SurfaceFolder(OpenGolfAssetNames::BoundaryKind(Kind)));
        Actor->Tags.Append({AOpenGolfTerrainArea::BoundarySurfaceTag, Kind, SurfaceTag});
        Actor->SetActorTransform(Area->GetActorTransform());
        auto* Component = Actor->GetStaticMeshComponent();
        Component->SetStaticMesh(Meshes[I]);
        Component->SetCollisionProfileName(TEXT("BlockAll"));
        Component->SetPhysMaterialOverride(Physical(Preset));
        Component->SetCanEverAffectNavigation(false);
        Component->ComponentTags.Append({Kind, SurfaceTag});
        // The ground material draws this kind's cut alone; its edges are the mesh's.
        Component->SetDefaultCustomPrimitiveDataFloat(0, OpenGolfTerrainBoundaries::GroundCut(Kind));
        Area->GeneratedActors.Add(Actor);
        TSet<int32> Vertices;
        for (const FIndex3i& T : Triangles[Kind])
            Vertices.Append({T.A, T.B, T.C});
        UE_LOG(LogTemp, Display, TEXT("OpenGolf boundary ground %s: %d vertices, %d triangles, %s."), *Kind.ToString(), Vertices.Num(),
            Triangles[Kind].Num(), *SurfaceTag.ToString());
    }
    Area->MarkPackageDirty();
    UE_LOG(LogTemp, Display, TEXT("OpenGolf boundary ground built in %s: %d kinds, %d vertices. Save the level to keep the result."),
        *Folder, Kinds.Num(), Ground.Points.Num());
    // New ground meshes are the water's ground too.
    AOpenGolfWaterBody::EnsureWaterZone(Area->GetWorld());
    return true;
}

bool UOpenGolfTerrainBuilder::ApplyBoundaryGrassEdges(AOpenGolfTerrainArea* Area, float RiseM, int32& Count, FString& Error)
{
    Count = 0;
    Error.Reset();
    if (!IsValid(Area) || !Area->Definition || Area->Definition->BoundaryFaces.IsEmpty() || !FMath::IsFinite(RiseM) || RiseM < 0)
    {
        Error = TEXT("Boundary grass edges need a terrain area with boundary faces and a rise of zero or more.");
        UE_LOG(LogTemp, Error, TEXT("%s"), *Error);
        return false;
    }
    const FOpenGolfBoundaryIndex Index(Area->Definition->BoundaryFaces);
    const FTransform Terrain = Area->GetActorTransform();
    int32 Removed = 0;
    TArray<float> Data;
    for (AActor* Actor : Area->GeneratedActors)
    {
        const FName Kind = IsValid(Actor) ? AOpenGolfTerrainArea::BoundaryGrassKind(*Actor) : NAME_None;
        if (Kind.IsNone())
            continue;
        TArray<UInstancedStaticMeshComponent*> Components;
        Actor->GetComponents(Components);
        for (UInstancedStaticMeshComponent* Component : Components)
        {
            const UStaticMesh* Mesh = Component->GetStaticMesh();
            if (!Mesh)
                continue;
            // The farthest a blade roots from the tile's pivot: the tile's half diagonal for a centred tile.
            const double HalfDiagonalM = OpenGolfTerrainBoundaries::PivotReachM(Mesh->GetBoundingBox());
            Component->Modify();
            Component->SetNumCustomDataFloats(OpenGolfTerrainBoundaries::EdgeDataFloats);
            // The blades take their kind's colour alone, like the ground mesh under them, so the tone changes on the line.
            Component->SetDefaultCustomPrimitiveDataFloat(0, OpenGolfTerrainBoundaries::GroundCut(Kind));
            TArray<int32> Remove;
            for (int32 I = 0; I < Component->GetInstanceCount(); ++I)
            {
                FTransform Instance;
                Component->GetInstanceTransform(I, Instance, true);
                const FVector Local = Terrain.InverseTransformPosition(Instance.GetLocation()) / 100;
                const FVector Scale = Instance.GetScale3D();
                const double Reach = HalfDiagonalM * FMath::Max(FMath::Abs(Scale.X), FMath::Abs(Scale.Y));
                if (!OpenGolfTerrainBoundaries::TileEdgeData(Index, Kind, FVector2D(Local.X, Local.Y), Reach, RiseM, Data))
                {
                    Remove.Add(I);
                    continue;
                }
                Component->SetCustomData(I, Data, false);
                ++Count;
            }
            // Custom data travels with its instance if removal reorders them.
            if (!Remove.IsEmpty())
                Component->RemoveInstances(Remove);
            Removed += Remove.Num();
            Component->MarkRenderStateDirty();
        }
    }
    Area->MarkPackageDirty();
    UE_LOG(LogTemp, Display, TEXT("OpenGolf boundary grass edges: %d tiles lined, %d off their kind removed."), Count, Removed);
    return true;
}

int32 UOpenGolfTerrainBuilder::SurfaceMeshIndex(const AActor& Actor)
{
    const auto* Ground = Cast<AStaticMeshActor>(&Actor);
    if (!Ground || !Actor.ActorHasTag(GeneratedTag) || Actor.ActorHasTag(AOpenGolfTerrainArea::VegetationTag))
        return INDEX_NONE;
    const UStaticMesh* Mesh = Ground->GetStaticMeshComponent()->GetStaticMesh();
    const FString Prefix = TEXT("SM_Surface_");
    const FString Name = Mesh ? Mesh->GetName() : FString();
    const FString Digits = Name.RightChop(Prefix.Len());
    if (!Name.StartsWith(Prefix) || Digits.IsEmpty() || !Digits.IsNumeric() || Digits.Contains(TEXT(".")))
        return INDEX_NONE;
    return FCString::Atoi(*Digits);
}

/** One generated ground actor per surface index, or false when the ground no longer matches the surfaces. */
static bool FindGroundActors(const AOpenGolfTerrainArea& Area, int32 Count, TArray<AStaticMeshActor*>& Grounds, FString& Error)
{
    Grounds.Init(nullptr, Count);
    for (AActor* Actor : Area.GeneratedActors)
    {
        const int32 Index = IsValid(Actor) && Actor->GetOwner() == &Area ? UOpenGolfTerrainBuilder::SurfaceMeshIndex(*Actor) : INDEX_NONE;
        if (Index == INDEX_NONE)
            continue;
        if (!Grounds.IsValidIndex(Index) || Grounds[Index])
        {
            Error = TEXT("The generated ground no longer matches the definition's surfaces. Rebuild the whole terrain instead.");
            return false;
        }
        Grounds[Index] = Cast<AStaticMeshActor>(Actor);
    }
    if (Grounds.Contains(nullptr))
    {
        Error = TEXT("A surface has no generated ground actor. Rebuild the whole terrain instead.");
        return false;
    }
    return true;
}

static bool ReplaceSurfaceMeshes(AOpenGolfTerrainArea* Area, const FString& OutputFolder, FString& Error)
{
    if (!IsValid(Area) || !Area->Definition || !Area->GetWorld() || Area->GetWorld()->IsGameWorld())
    {
        Error = TEXT("Select a terrain area with a definition in an editor world.");
        return false;
    }
    if (!Area->Definition->Validate(Error))
        return false;
    if (!FPackageName::IsValidLongPackageName(OutputFolder))
    {
        Error = TEXT("Use a valid content folder.");
        return false;
    }
    // Same order as BuildTerrain, which named each mesh after its index here.
    TArray<UOpenGolfSurfacePreset*> Surfaces = {Area->Definition->DefaultSurface};
    for (const auto& R : Area->Definition->Regions)
        Surfaces.AddUnique(R.Surface);
    for (const auto* Surface : Surfaces)
        if (!Surface || !Surface->Material || !Physical(Surface))
        {
            Error = TEXT("All surface presets need a material and an existing OpenFairway physical material.");
            return false;
        }
    TArray<AStaticMeshActor*> Grounds;
    if (!FindGroundActors(*Area, Surfaces.Num(), Grounds, Error))
        return false;
    TArray<FVector2D> Points;
    TArray<FIndex3i> Triangles;
    if (!Triangulate(*Area->Definition, Points, Triangles, Error))
        return false;
    const FString Folder = OutputFolder / (TEXT("Build_") + FGuid::NewGuid().ToString(EGuidFormats::Digits));
    TArray<UStaticMesh*> Meshes;
    for (int32 I = 0; I < Surfaces.Num(); ++I)
    {
        UStaticMesh* Mesh = MakeMesh(*Area->Definition, Surfaces[I], Points, Triangles, Folder / OpenGolfAssetNames::SurfaceMesh(I));
        if (!Mesh)
        {
            Error = TEXT("A surface mesh could not be built or saved. The existing ground was preserved.");
            return false;
        }
        Meshes.Add(Mesh);
    }
    for (int32 I = 0; I < Surfaces.Num(); ++I)
    {
        auto* Component = Grounds[I]->GetStaticMeshComponent();
        Component->Modify();
        Component->SetStaticMesh(Meshes[I]);
        Component->SetPhysMaterialOverride(Physical(Surfaces[I]));
    }
    Area->MarkPackageDirty();
    UE_LOG(LogTemp, Display, TEXT("OpenGolf surfaces rebuilt in %s: %d vertices, %d triangles. Save the level to keep the result."), *Folder, Points.Num(), Triangles.Num());
    return true;
}

bool UOpenGolfTerrainBuilder::RebuildSurfaceMeshes(AOpenGolfTerrainArea* Area, const FString& OutputFolder, FString& Error)
{
    Error.Reset();
    if (ReplaceSurfaceMeshes(Area, OutputFolder, Error))
        return true;
    UE_LOG(LogTemp, Error, TEXT("OpenGolf surface rebuild failed; the existing ground was kept: %s"), *Error);
    return false;
}

bool UOpenGolfTerrainBuilder::ImportElevation(UOpenGolfTerrainDefinition* Definition, const FString& Filename, FString& Error)
{
    FOpenGolfElevationGrid Grid;
    if (!Definition || !ReadElevationGrid(Filename, 64000036, Grid, Error))
    {
        Error = TEXT("Select a terrain definition and a prepared course elevation file.");
        return false;
    }
    auto* Candidate = DuplicateObject<UOpenGolfTerrainDefinition>(Definition, GetTransientPackage());
    Candidate->ElevationSize = Grid.Size;
    Candidate->ElevationOriginM = Grid.OriginM;
    Candidate->ElevationSpacingM = Grid.SpacingM;
    Candidate->ElevationM = MoveTemp(Grid.HeightsM);
    if (!Candidate->ValidateElevation(Error))
        return false;
    FScopedTransaction Transaction(NSLOCTEXT("OpenGolfCourse", "ImportElevation", "Import course elevation"));
    Definition->Modify();
    Definition->ElevationSize = Candidate->ElevationSize;
    Definition->ElevationOriginM = Candidate->ElevationOriginM;
    Definition->ElevationSpacingM = Candidate->ElevationSpacingM;
    Definition->ElevationM = MoveTemp(Candidate->ElevationM);
    Definition->PostEditChange();
    return true;
}


bool UOpenGolfTerrainBuilder::CourseTileKey(const UOpenGolfTerrainDefinition& Definition, FIntPoint Tile, FString& Key, FString& Error)
{
    TArray<FTileMesh> Meshes;
    return DescribeTile(Definition, Tile, Meshes, Key, Error);
}

bool UOpenGolfTerrainBuilder::UpdateWaterZone(AOpenGolfTerrainArea* Area)
{
    if (!IsValid(Area) || !Area->GetWorld() || Area->GetWorld()->IsGameWorld())
        return false;
    AOpenGolfWaterBody::EnsureWaterZone(Area->GetWorld());
    return true;
}

bool UOpenGolfTerrainBuilder::BuildCourseTile(AOpenGolfTerrainArea* Area, FIntPoint Tile, const FString& OutputFolder, FString& Error,
    bool bUpdateWaterZone)
{
    if (!IsValid(Area) || !Area->Definition || !Area->GetWorld() || Area->GetWorld()->IsGameWorld() ||
        !FPackageName::IsValidLongPackageName(OutputFolder))
    {
        Error = TEXT("Select an editor terrain area with a definition and a valid content folder.");
        return false;
    }
    TArray<FTileMesh> Meshes;
    FString Key;
    if (!DescribeTile(*Area->Definition, Tile, Meshes, Key, Error))
    {
        // Python gets only None from a call that fails, so the reason goes to the log too.
        UE_LOG(LogTemp, Error, TEXT("OpenGolf course ground: %s"), *Error);
        return false;
    }
    const FName Tag(*OpenGolfAssetNames::TileTag(Tile));
    // Named by content: an unchanged square uses the meshes its last build saved, and a changed one gets a new folder, so
    // the previous meshes stay intact until the map stops using them.
    const FString Folder = OutputFolder / OpenGolfAssetNames::TileFolder(Tile, Key);
    TArray<TPair<UOpenGolfSurfacePreset*, UStaticMesh*>> Built;
    for (FTileMesh& Part : Meshes)
    {
        const FString Package = Folder / Part.Name;
        const FString Path = Package + TEXT(".") + Part.Name;
        // A mesh deleted with its folder may linger until garbage collection: never reuse that one.
        UStaticMesh* Mesh = FindObject<UStaticMesh>(nullptr, *Path);
        if (!IsValid(Mesh))
            Mesh = nullptr;
        if (!Mesh && FPackageName::DoesPackageExist(Package))
            Mesh = LoadObject<UStaticMesh>(nullptr, *Path, nullptr, LOAD_NoWarn);
        if (!Mesh)
            Mesh = SaveMesh(Part.Description, Part.Preset, Package, true);
        if (!Mesh)
        {
            Error = TEXT("Could not save the new tile meshes.");
            return false;
        }
        Built.Emplace(Part.Preset, Mesh);
    }
    Area->Modify();
    RemoveTagged(Area, Tag);
    for (const auto& [Preset, Mesh] : Built)
        SpawnGround(Area, Mesh, Preset, Tag, true, OpenGolfAssetNames::SurfaceFolder(SurfaceName(Preset)));
    Area->MarkPackageDirty();
    // New ground meshes are the water's ground too.
    if (bUpdateWaterZone)
        AOpenGolfWaterBody::EnsureWaterZone(Area->GetWorld());
    return true;
}

bool UOpenGolfTerrainBuilder::SetStartView(AOpenGolfTerrainArea* Area, FVector Tee, FVector Aim, FString& Error)
{
    UWorld* World = IsValid(Area) ? Area->GetWorld() : nullptr;
    if (!World || !Area->Definition)
    {
        Error = TEXT("Select a terrain area with a definition in a map.");
        return false;
    }
    const FTransform Frame = Area->GetActorTransform();
    const UOpenGolfTerrainDefinition& D = *Area->Definition;
    auto OnGround = [&](const FVector& WorldCm)
    {
        const FVector LocalCm = Frame.InverseTransformPosition(WorldCm);
        return Frame.TransformPosition(FVector(LocalCm.X, LocalCm.Y, D.HeightAt(FVector2D(LocalCm.X, LocalCm.Y) / 100) * 100));
    };
    const FVector TeeCm = OnGround(Tee), AimCm = OnGround(Aim);
    const FVector Along = (AimCm - TeeCm).GetSafeNormal2D();
    if (Along.IsNearlyZero())
    {
        Error = TEXT("The aim point must lie away from the tee.");
        return false;
    }
    // Above the tee and the ground under the eye, so a bank behind the tee neither hides the hole nor holds the camera.
    FVector Eye = TeeCm - Along * StartViewBackM * 100;
    Eye.Z = FMath::Max(TeeCm.Z, OnGround(Eye).Z) + StartViewRiseM * 100;
    const FRotator Look = (AimCm - Eye).Rotation();
    if (World->EditorViews.Num() < LVT_MAX)
        World->EditorViews.SetNum(LVT_MAX);
    World->EditorViews[LVT_Perspective] = FLevelViewportInfo(Eye, Look, World->EditorViews[LVT_Perspective].CamOrthoZoom);
    World->MarkPackageDirty();
    ULevelEditorViewportSettings* Settings = GetMutableDefault<ULevelEditorViewportSettings>();
    if (FLevelEditorViewporEditorViews* Saved = Settings->EditorViews.Find(World))
    {
        Saved->LevelViewportsInfo = World->EditorViews;
        Settings->SaveConfig();
    }
    // An open viewport writes its own camera into the map when the map is saved.
    if (GEditor)
        for (FLevelEditorViewportClient* Client : GEditor->GetLevelViewportClients())
            if (Client && Client->IsPerspective() && Client->GetWorld() == World)
            {
                Client->SetViewLocation(Eye);
                Client->SetViewRotation(Look);
                Client->Invalidate();
            }
    return true;
}

bool UOpenGolfTerrainBuilder::SyncWaterBeds(AOpenGolfTerrainArea* Area)
{
    if (!Area || !Area->Definition)
        return false;
    const TArray<FOpenGolfWaterBed> Beds = AOpenGolfWaterBody::CollectBeds(*Area);
    auto Same = [](const FOpenGolfWaterBed& A, const FOpenGolfWaterBed& B)
    {
        if (A.OutlineM.Num() != B.OutlineM.Num() || !FMath::IsNearlyEqual(A.LevelM, B.LevelM, 1e-4) ||
            !FMath::IsNearlyEqual(A.DepthM, B.DepthM, 1e-4) || !FMath::IsNearlyEqual(A.BankWidthM, B.BankWidthM, 1e-4) ||
            A.bNaturalBank != B.bNaturalBank || !FMath::IsNearlyEqual(A.LipWidthM, B.LipWidthM, 1e-4) ||
            !FMath::IsNearlyEqual(A.BankSlopeWidthM, B.BankSlopeWidthM, 1e-4) || !FMath::IsNearlyEqual(A.BankHeightM, B.BankHeightM, 1e-4) ||
            !FMath::IsNearlyEqual(A.EdgeHeightMinM, B.EdgeHeightMinM, 1e-4) || !FMath::IsNearlyEqual(A.EdgeHeightMaxM, B.EdgeHeightMaxM, 1e-4) ||
            !FMath::IsNearlyEqual(A.ShoreMinWidthM, B.ShoreMinWidthM, 1e-4) || !FMath::IsNearlyEqual(A.ShoreMaxWidthM, B.ShoreMaxWidthM, 1e-4) ||
            !FMath::IsNearlyEqual(A.GradeReachM, B.GradeReachM, 1e-4))
            return false;
        for (int32 I = 0; I < A.OutlineM.Num(); ++I)
            if (!A.OutlineM[I].Equals(B.OutlineM[I], 1e-4))
                return false;
        return true;
    };
    const TArray<FOpenGolfWaterBed>& Current = Area->Definition->WaterBeds;
    bool bChanged = Current.Num() != Beds.Num();
    for (int32 I = 0; !bChanged && I < Beds.Num(); ++I)
        bChanged = !Same(Current[I], Beds[I]);
    if (bChanged)
    {
        Area->Definition->Modify();
        Area->Definition->WaterBeds = Beds;
        UE_LOG(LogTemp, Display, TEXT("%s: %d water bed(s) carved into the terrain."), *Area->GetActorNameOrLabel(), Beds.Num());
    }
    // The water fills the ground as now carved.
    if (UWorld* World = Area->GetWorld())
    {
        for (TActorIterator<AOpenGolfWaterBody> It(World); It; ++It)
        {
            if (!IsValid(*It) || It->IsActorBeingDestroyed())
                continue;
            It->Modify();
            It->RebuildWater();
        }
    }
    return bChanged;
}
