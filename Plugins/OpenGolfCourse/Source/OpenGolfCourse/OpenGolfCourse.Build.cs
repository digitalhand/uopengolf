// SPDX-License-Identifier: MIT
using UnrealBuildTool;

public class OpenGolfCourse : ModuleRules
{
    public OpenGolfCourse(ReadOnlyTargetRules Target) : base(Target)
    {
        PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;
        // The flagstick draws its cloth flag with a procedural mesh.
        PublicDependencyModuleNames.AddRange(new[] { "Core", "CoreUObject", "Engine", "ProceduralMeshComponent", "OpenFairwayPhysics" });
        // Surface assets carry OpenFairway physical materials; the asset tests check them. Turf blades stand on the
        // ground squares' collision triangles (OpenGolfCourseTurf::FGroundMesh), which Chaos holds.
        PrivateDependencyModuleNames.AddRange(new[] { "PhysicsCore", "Chaos" });
        // Ponds are drawn by the engine's Water plugin (lakes, a water zone, waves and the underwater view); splashes
        // and rings are Niagara.
        PublicDependencyModuleNames.AddRange(new[] { "Water", "Niagara" });
    }
}
