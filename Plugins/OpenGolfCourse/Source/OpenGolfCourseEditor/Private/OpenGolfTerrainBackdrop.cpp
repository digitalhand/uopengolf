// SPDX-License-Identifier: MIT
#include "OpenGolfTerrainBuilder.h"
#include "OpenGolfTerrainBuilderShared.h"
#include "OpenGolfTerrainTiles.h"
#include "OpenGolfTerrain.h"
#include "OpenGolfOcean.h"
#include "OpenGolfWaterBody.h"
#include "OpenFairwayPhysicalMaterial.h"
#include "CompGeom/Delaunay2.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/StaticMeshActor.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "MeshDescription.h"
#include "Misc/PackageName.h"
#include "PhysicsEngine/BodySetup.h"
#include "StaticMeshAttributes.h"
#include "StaticMeshCompiler.h"
#include "UObject/Package.h"

/**
 * The backdrop: the land and seabed around a course's squares, out to the horizon.
 *
 * One constrained Delaunay triangulation holds four kinds of point:
 * - the squares' own outer edge vertices (every OpenGolfTerrainTiles::EdgeSpacingM), so the backdrop meets the squares
 *   vertex for vertex, with the definition's heights and normals there;
 * - "near" points on lattices aligned with the squares, inside the course's elevation grid, coarser away from them;
 * - "far" points on the backdrop grid's nodes, coarser with distance from the course;
 * - "skirt" points past the grid, out to the horizon, at the heights of the grid's edge: land runs on to the horizon
 *   instead of stopping where the ocean's far sea (which reaches far past the grid) would show beyond it.
 * Its triangles are split into chunks: near chunks have collision (a ball can leave the squares), far ones none.
 */
namespace OpenGolfTerrainBackdrop
{
    using UE::Geometry::FIndex2i;
    using UE::Geometry::FIndex3i;

    struct FNearBand { double SpacingM; double ReachM; };
    /** Lattice spacing by distance from the squares: 4 m within 128 m, 8 m to 512 m, 16 m beyond. */
    constexpr FNearBand NearBands[] = {{4.0, 128.0}, {8.0, 512.0}, {16.0, TNumericLimits<double>::Max()}};
    struct FFarBand { int32 Stride; double ReachM; };
    /** Backdrop grid nodes kept by distance from the course's centre: every node within 3 km, every second to 8 km. */
    constexpr FFarBand FarBands[] = {{1, 3000.0}, {2, 8000.0}, {4, TNumericLimits<double>::Max()}};
    constexpr double NearChunkM = 512.0;
    constexpr double FarChunkM = 4096.0;
    /** Near points closer than this to the squares would crowd their edge vertices. */
    constexpr double NearGapM = 1.0;
    /**
     * The skirt reaches at least this far from the course's centre: past an ocean's far sea, which reaches its
     * FarExtentCm (50 km) past a zone a few kilometres from the course. Its points are this far apart along its edge.
     */
    constexpr double SkirtReachM = 60000.0;
    constexpr double SkirtSpacingM = 2000.0;
    /** The skirt's few long triangles go in chunks this big, not the far ground's 4 km ones. */
    constexpr double SkirtChunkM = 40000.0;
    /**
     * Distance field resolution of a near chunk: about 5 m voxels on 512 m. Far chunks get none: the far ground lies
     * beyond the distance fields' reach and would only cost memory.
     */
    constexpr float NearDistanceFieldScale = 0.01f;

    /** How far P lies outside Box, along the farther axis; 0 inside. */
    double Outside(const FBox2D& Box, FVector2D P)
    {
        const double X = FMath::Max3(Box.Min.X - P.X, 0.0, P.X - Box.Max.X);
        const double Y = FMath::Max3(Box.Min.Y - P.Y, 0.0, P.Y - Box.Max.Y);
        return FMath::Max(X, Y);
    }

    bool Multiple(int32 Value, int32 Stride)
    {
        return ((Value % Stride) + Stride) % Stride == 0;
    }

    /**
     * The squares' vertices along the outer edge of Course, in order round it: only vertices a triangle uses, so the
     * backdrop adds no vertex where a square has none.
     */
    bool EdgeLoop(const UOpenGolfTerrainDefinition& D, FIntPoint MinTile, FIntPoint MaxTile, const FBox2D& Course,
        TArray<FVector2D>& Loop, FString& Error)
    {
        constexpr double Tolerance = 1e-6;
        auto OnEdge = [&](FVector2D P)
        {
            return FMath::IsNearlyEqual(P.X, Course.Min.X, Tolerance) || FMath::IsNearlyEqual(P.X, Course.Max.X, Tolerance) ||
                FMath::IsNearlyEqual(P.Y, Course.Min.Y, Tolerance) || FMath::IsNearlyEqual(P.Y, Course.Max.Y, Tolerance);
        };
        TMap<FIntPoint, FVector2D> Found;
        for (int32 Y = MinTile.Y; Y < MaxTile.Y; ++Y)
            for (int32 X = MinTile.X; X < MaxTile.X; ++X)
            {
                if (X != MinTile.X && X != MaxTile.X - 1 && Y != MinTile.Y && Y != MaxTile.Y - 1)
                    continue;
                OpenGolfTerrainTiles::FTile Tile;
                if (!OpenGolfTerrainTiles::Triangulate(D, FIntPoint(X, Y), Tile, Error))
                    return false;
                for (const FIndex3i& T : Tile.Triangles)
                    for (int32 Index : {T.A, T.B, T.C})
                        if (const FVector2D P = Tile.Points[Index]; OnEdge(P))
                            Found.Add(FIntPoint(FMath::RoundToInt(P.X * 1000), FMath::RoundToInt(P.Y * 1000)), P);
            }
        const double W = Course.GetSize().X, H = Course.GetSize().Y;
        auto Along = [&](FVector2D P)
        {
            if (FMath::IsNearlyEqual(P.Y, Course.Min.Y, Tolerance))
                return P.X - Course.Min.X;
            if (FMath::IsNearlyEqual(P.X, Course.Max.X, Tolerance))
                return W + P.Y - Course.Min.Y;
            if (FMath::IsNearlyEqual(P.Y, Course.Max.Y, Tolerance))
                return W + H + Course.Max.X - P.X;
            return 2 * W + H + Course.Max.Y - P.Y;
        };
        Found.GenerateValueArray(Loop);
        Loop.Sort([&](FVector2D A, FVector2D B) { return Along(A) < Along(B); });
        if (Loop.Num() < 4)
        {
            Error = TEXT("The course squares have no outer edge to join the backdrop to.");
            return false;
        }
        return true;
    }

    UStaticMesh* MakeChunkMesh(const TArray<FVector2D>& Points, const TArray<double>& Heights, const TArray<FVector3f>& Normals,
        const TArray<FIndex3i>& Triangles, const TArray<int32>& Chunk, UOpenGolfSurfacePreset* Preset, const FString& PackageName,
        bool bNear)
    {
        FMeshDescription Description;
        FStaticMeshAttributes Attributes(Description);
        Attributes.Register();
        auto Positions = Attributes.GetVertexPositions();
        auto VertexNormals = Attributes.GetVertexInstanceNormals();
        auto Tangents = Attributes.GetVertexInstanceTangents();
        auto Signs = Attributes.GetVertexInstanceBinormalSigns();
        auto UVs = Attributes.GetVertexInstanceUVs();
        UVs.SetNumChannels(1);
        const FPolygonGroupID Group = Description.CreatePolygonGroup();
        Attributes.GetPolygonGroupMaterialSlotNames()[Group] = TEXT("Surface");
        Description.ReserveNewTriangles(Chunk.Num());
        Description.ReserveNewVertexInstances(Chunk.Num() * 3);
        TMap<int32, FVertexID> Vertices;
        for (int32 TriangleIndex : Chunk)
        {
            const FIndex3i& T = Triangles[TriangleIndex];
            TArray<FVertexInstanceID, TInlineAllocator<3>> Corners;
            for (int32 Index : {T.A, T.B, T.C})
            {
                FVertexID ID;
                if (const FVertexID* Found = Vertices.Find(Index))
                    ID = *Found;
                else
                {
                    ID = Description.CreateVertex();
                    Vertices.Add(Index, ID);
                    Positions[ID] = FVector3f(Points[Index].X * 100, Points[Index].Y * 100, Heights[Index] * 100);
                }
                const FVertexInstanceID Instance = Description.CreateVertexInstance(ID);
                const FVector3f N = Normals[Index];
                VertexNormals[Instance] = N;
                Tangents[Instance] = (FVector3f::ForwardVector - N * N.X).GetSafeNormal();
                Signs[Instance] = 1;
                UVs.Set(Instance, 0, FVector2f(Points[Index]));
                Corners.Add(Instance);
            }
            Description.CreatePolygon(Group, Corners);
        }
        UPackage* Package = CreatePackage(*PackageName);
        auto* Mesh = NewObject<UStaticMesh>(Package, *FPackageName::GetLongPackageAssetName(PackageName), RF_Public | RF_Standalone);
        Mesh->GetStaticMaterials().Add(FStaticMaterial(Preset->Material, TEXT("Surface")));
        // As the course squares: the normals are the whole backdrop's, so chunks agree where they meet.
        FMeshBuildSettings& Settings = Mesh->AddSourceModel().BuildSettings;
        Settings.bRecomputeNormals = false;
        Settings.bRecomputeTangents = false;
        Settings.bGenerateLightmapUVs = false;
        Settings.DistanceFieldResolutionScale = bNear ? NearDistanceFieldScale : 0.0f;
        // Far ground is Nanite: its clusters simplify and cull with distance, where a plain mesh draws every triangle of
        // a 4 km chunk. Near ground stays a plain mesh, so its complex collision is exactly the triangles drawn.
        FMeshNaniteSettings Nanite = Mesh->GetNaniteSettings();
        Nanite.bEnabled = !bNear;
        Mesh->SetNaniteSettings(Nanite);
        UStaticMesh::FBuildMeshDescriptionsParams Params;
        Params.bBuildSimpleCollision = false;
        Params.bFastBuild = false;
        Mesh->BuildFromMeshDescriptions({&Description}, Params);
        FStaticMeshCompilingManager::Get().FinishCompilation({Mesh});
        Mesh->CreateBodySetup();
        UBodySetup* Body = Mesh->GetBodySetup();
        // Near ground collides as the squares do; far ground keeps no collision data at all.
        Body->CollisionTraceFlag = bNear ? CTF_UseComplexAsSimple : CTF_UseSimpleAsComplex;
        Body->PhysMaterial = bNear ? OpenGolfTerrainBuild::Physical(Preset) : nullptr;
        Body->InvalidatePhysicsData();
        if (bNear)
            Body->CreatePhysicsMeshes();
        return OpenGolfTerrainBuild::SaveAsset(Mesh) ? Mesh : nullptr;
    }
}

bool UOpenGolfTerrainBuilder::BuildBackdrop(AOpenGolfTerrainArea* Area, FIntPoint MinTile, FIntPoint MaxTile, const FString& BackdropFile,
    const FString& OutputFolder, FString& Error)
{
    using namespace OpenGolfTerrainBackdrop;
    using namespace OpenGolfTerrainBuild;
    if (!IsValid(Area) || !Area->Definition || !Area->GetWorld() || Area->GetWorld()->IsGameWorld() ||
        !FPackageName::IsValidLongPackageName(OutputFolder) || MaxTile.X <= MinTile.X || MaxTile.Y <= MinTile.Y)
    {
        Error = TEXT("Select an editor terrain area with a definition, its built squares and a valid content folder.");
        return false;
    }
    const UOpenGolfTerrainDefinition& D = *Area->Definition;
    UOpenGolfSurfacePreset* Preset = D.DefaultSurface;
    if (!Preset || !Preset->Material || !Physical(Preset))
    {
        Error = TEXT("The definition's default surface needs a material and an existing OpenFairway physical material.");
        return false;
    }
    if (D.ElevationSize.X < 2 || D.ElevationSize.Y < 2 || int64(D.ElevationSize.X) * D.ElevationSize.Y != D.ElevationM.Num())
    {
        Error = TEXT("Import the course elevation before building its backdrop.");
        return false;
    }
    FOpenGolfElevationGrid Far;
    if (!ReadElevationGrid(BackdropFile, 512ll * 1024 * 1024, Far, Error))
        return false;
    const FBox2D Course(FVector2D(MinTile.X, MinTile.Y) * OpenGolfTerrainTiles::TileM, FVector2D(MaxTile.X, MaxTile.Y) * OpenGolfTerrainTiles::TileM);
    const FBox2D Survey(D.ElevationOriginM, D.ElevationOriginM + FVector2D(D.ElevationSize.X - 1, D.ElevationSize.Y - 1) * D.ElevationSpacingM);
    if (!Survey.IsInside(Course.Min) || !Survey.IsInside(Course.Max))
    {
        Error = TEXT("The course squares reach past the course elevation grid.");
        return false;
    }

    TArray<FVector2D> Points;
    TArray<double> Heights;
    if (!EdgeLoop(D, MinTile, MaxTile, Course, Points, Error))
        return false;
    const int32 LoopCount = Points.Num();
    TArray<FIndex2i> Edges;
    for (int32 I = 0; I < LoopCount; ++I)
    {
        Edges.Emplace(I, (I + 1) % LoopCount);
        Heights.Add(D.HeightAt(Points[I]));
    }
    // Near points: lattices aligned with the squares' corner, inside the course's own grid.
    const FBox2D Inner(Survey.Min + FVector2D(NearGapM), Survey.Max - FVector2D(NearGapM));
    double From = NearGapM;
    for (const FNearBand& Band : NearBands)
    {
        const double S = Band.SpacingM;
        const int32 I0 = FMath::CeilToInt((Inner.Min.X - Course.Min.X) / S), I1 = FMath::FloorToInt((Inner.Max.X - Course.Min.X) / S);
        const int32 J0 = FMath::CeilToInt((Inner.Min.Y - Course.Min.Y) / S), J1 = FMath::FloorToInt((Inner.Max.Y - Course.Min.Y) / S);
        for (int32 J = J0; J <= J1; ++J)
            for (int32 I = I0; I <= I1; ++I)
            {
                const FVector2D P = Course.Min + FVector2D(I, J) * S;
                const double Distance = Outside(Course, P);
                if (Distance >= From && Distance < Band.ReachM)
                {
                    Points.Add(P);
                    Heights.Add(D.HeightAt(P));
                }
            }
        From = Band.ReachM;
    }
    const int32 NearEnd = Points.Num();
    // Far points: the backdrop grid's nodes beyond the course's grid, thinned with distance; its outer edge is kept.
    const FBox2D Excluded = Survey.ExpandBy(Far.SpacingM * 0.5);
    const FVector2D Centre = Course.GetCenter();
    const int32 CI = FMath::RoundToInt((Centre.X - Far.OriginM.X) / Far.SpacingM);
    const int32 CJ = FMath::RoundToInt((Centre.Y - Far.OriginM.Y) / Far.SpacingM);
    for (int32 J = 0; J < Far.Size.Y; ++J)
        for (int32 I = 0; I < Far.Size.X; ++I)
        {
            const FVector2D P = Far.OriginM + FVector2D(I, J) * Far.SpacingM;
            if (Excluded.IsInside(P))
                continue;
            const double Distance = FMath::Max(FMath::Abs(P.X - Centre.X), FMath::Abs(P.Y - Centre.Y));
            int32 Stride = FarBands[UE_ARRAY_COUNT(FarBands) - 1].Stride;
            for (const FFarBand& Band : FarBands)
                if (Distance < Band.ReachM)
                {
                    Stride = Band.Stride;
                    break;
                }
            const bool bEdgeI = I == 0 || I == Far.Size.X - 1, bEdgeJ = J == 0 || J == Far.Size.Y - 1;
            if ((Multiple(I - CI, Stride) || bEdgeI) && (Multiple(J - CJ, Stride) || bEdgeJ))
            {
                Points.Add(P);
                Heights.Add(Far.Sample(I, J));
            }
        }
    const int32 FarEnd = Points.Num();
    // Skirt points: round a square about the course's centre past the grid and the ocean's far sea, each at the
    // height of the grid's edge nearest it (HeightAt clamps to the grid). Seaward it is seabed under the far sea.
    double Reach = SkirtReachM;
    for (TActorIterator<AOpenGolfOcean> Ocean(Area->GetWorld()); Ocean; ++Ocean)
        if (Ocean->ZoneCm.bIsValid)
        {
            const FBox2D ZoneM(Ocean->ZoneCm.Min / 100.0, Ocean->ZoneCm.Max / 100.0);
            Reach = FMath::Max(Reach, Outside(FBox2D(Centre, Centre), ZoneM.Min) + Ocean->FarExtentCm / 100.0);
            Reach = FMath::Max(Reach, Outside(FBox2D(Centre, Centre), ZoneM.Max) + Ocean->FarExtentCm / 100.0);
        }
    const FBox2D Grid = Far.BoundsM();
    if (Outside(FBox2D(Centre, Centre), Grid.Min) < Reach && Outside(FBox2D(Centre, Centre), Grid.Max) < Reach)
    {
        const int32 Steps = FMath::CeilToInt(2.0 * Reach / SkirtSpacingM);
        for (int32 Side = 0; Side < 4; ++Side)
            for (int32 Step = 0; Step < Steps; ++Step)
            {
                // Round the square from its south-west corner, each side from its first corner to before the next.
                const double T = -Reach + 2.0 * Reach * Step / Steps;
                const FVector2D Offsets[] = {{T, -Reach}, {Reach, T}, {-T, Reach}, {-Reach, -T}};
                const FVector2D P = Centre + Offsets[Side];
                Points.Add(P);
                Heights.Add(Far.HeightAt(P));
            }
    }

    UE::Geometry::FDelaunay2 Delaunay;
    Delaunay.bAutomaticallyFixEdgesToDuplicateVertices = true;
    if (!Delaunay.Triangulate(Points, Edges))
    {
        Error = TEXT("Could not triangulate the backdrop.");
        return false;
    }
    // Keep what lies outside the squares, wound as the squares' meshes are, with area-weighted vertex normals.
    TArray<FIndex3i> Triangles;
    TArray<FVector3f> Normals;
    Normals.Init(FVector3f::ZeroVector, Points.Num());
    for (FIndex3i T : Delaunay.GetTriangles())
    {
        if (Course.IsInside((Points[T.A] + Points[T.B] + Points[T.C]) / 3))
            continue;
        const FVector2D AB = Points[T.B] - Points[T.A], AC = Points[T.C] - Points[T.A];
        if (AB.X * AC.Y - AB.Y * AC.X < 0)
            Swap(T.B, T.C);
        auto At = [&](int32 Index) { return FVector(Points[Index].X, Points[Index].Y, Heights[Index]); };
        const FVector3f Face(FVector::CrossProduct(At(T.B) - At(T.A), At(T.C) - At(T.A)));
        for (int32 Index : {T.A, T.B, T.C})
            Normals[Index] += Face;
        Triangles.Emplace(T.A, T.C, T.B);
    }
    for (int32 I = 0; I < Points.Num(); ++I)
        Normals[I] = I < LoopCount ? FVector3f(D.NormalAt(Points[I])) : Normals[I].GetSafeNormal(UE_SMALL_NUMBER, FVector3f::UpVector);

    // Chunks: near ones on a 512 m grid from the squares' corner, far ones on a 4 km grid from the course's centre,
    // the skirt's on a 40 km one.
    enum EChunk : int32 { FarChunk = 0, NearChunk = 1, SkirtChunk = 2 };
    TMap<FIntVector, TArray<int32>> Chunks;
    for (int32 I = 0; I < Triangles.Num(); ++I)
    {
        const FIndex3i& T = Triangles[I];
        const FVector2D C = (Points[T.A] + Points[T.B] + Points[T.C]) / 3;
        const EChunk Kind = Survey.IsInside(C) ? NearChunk : Grid.IsInside(C) ? FarChunk : SkirtChunk;
        const FVector2D Cell = Kind == NearChunk ? (C - Course.Min) / NearChunkM : (C - Centre) / (Kind == FarChunk ? FarChunkM : SkirtChunkM);
        Chunks.FindOrAdd(FIntVector(FMath::FloorToInt(Cell.X), FMath::FloorToInt(Cell.Y), Kind)).Add(I);
    }
    const FString Folder = OutputFolder / (TEXT("Backdrop_") + FGuid::NewGuid().ToString(EGuidFormats::Digits));
    TArray<TPair<UStaticMesh*, bool>> Built;
    for (const auto& [Key, Chunk] : Chunks)
    {
        const bool bNear = Key.Z == NearChunk;
        const TCHAR* KindName = bNear ? TEXT("Near") : Key.Z == FarChunk ? TEXT("Far") : TEXT("Skirt");
        const FString Name = FString::Printf(TEXT("SM_Backdrop_%s_%d_%d"), KindName, Key.X, Key.Y);
        UStaticMesh* Mesh = MakeChunkMesh(Points, Heights, Normals, Triangles, Chunk, Preset, Folder / Name, bNear);
        if (!Mesh)
        {
            Error = TEXT("Could not save the backdrop meshes.");
            return false;
        }
        Built.Emplace(Mesh, bNear);
    }
    Area->Modify();
    RemoveTagged(Area, AOpenGolfTerrainArea::BackdropTag);
    for (const auto& [Mesh, bNear] : Built)
    {
        AStaticMeshActor* Actor = SpawnGround(Area, Mesh, Preset, AOpenGolfTerrainArea::BackdropTag, bNear, TEXT("Terrain/Backdrop"));
        // Far ground is lit, not shadowed: its shadows would fall kilometres from play and cost every frame.
        if (!bNear)
            Actor->GetStaticMeshComponent()->SetCastShadow(false);
    }
    Area->MarkPackageDirty();
    AOpenGolfWaterBody::EnsureWaterZone(Area->GetWorld());
    UE_LOG(LogTemp, Display, TEXT("OPEN_GOLF_BACKDROP_BUILT points=%d (edge %d, near %d, far %d, skirt %d) triangles=%d chunks=%d"),
        Points.Num(), LoopCount, NearEnd - LoopCount, FarEnd - NearEnd, Points.Num() - FarEnd, Triangles.Num(), Built.Num());
    return true;
}
