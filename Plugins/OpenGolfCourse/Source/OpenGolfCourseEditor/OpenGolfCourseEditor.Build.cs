// SPDX-License-Identifier: MIT
using UnrealBuildTool;

public class OpenGolfCourseEditor : ModuleRules
{
    public OpenGolfCourseEditor(ReadOnlyTargetRules Target) : base(Target)
    {
        PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;
        // GeometryCore is public: OpenGolfTerrainTiles.h returns its triangle index type.
        PublicDependencyModuleNames.AddRange(new[] { "Core", "CoreUObject", "Engine", "GeometryCore", "OpenGolfCourse" });
        PrivateDependencyModuleNames.AddRange(new[] {
            "UnrealEd", "Landscape", "MeshDescription", "StaticMeshDescription",
            "AssetRegistry", "AssetTools", "PhysicsCore", "OpenFairwayPhysics", "PCG",
            // The boundary subsystem: editor events, its settings page and its notifications.
            "EditorSubsystem", "DeveloperSettings", "Slate", "SlateCore",
            // UOpenGolfNiagaraAuthoring: the engine's Niagara external-edit API for scripts that build systems.
            "Niagara", "NiagaraEditor",
            // UOpenGolf.Course.AssetNames reads the plugin's Scripts/naming_cases.json.
            "Json", "Projects"
        });
    }
}
