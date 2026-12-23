// SPDX-License-Identifier: MIT
using UnrealBuildTool;
using System.IO;

public class UOpenGolf : ModuleRules
{
    public UOpenGolf(ReadOnlyTargetRules Target) : base(Target)
    {
        PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;
        PublicDependencyModuleNames.AddRange(new[] { "Core", "CoreUObject", "Engine", "UMG", "OpenLaunchMonitor", "OpenFairwayPhysics", "OpenGolfCourse", "OpenGolfEnvironment" });
        PrivateDependencyModuleNames.AddRange(new[] { "Projects", "HTTP", "InputCore", "EnhancedInput", "Json", "Slate", "SlateCore", "RenderCore", "RHI", "ProceduralMeshComponent", "OpenGolfOnline", "OpenGameUpdate", "OpenHash",
            // UGameMapsSettings: leaving a round travels to the game's default map.
            "EngineSettings",
            // The course loading screen, drawn on its own thread while the level loads.
            "MoviePlayer" });
        // The native folder picker in Settings › Data & system: the shell dialog on Windows, SDL's chooser on Linux.
        bool HasDLSS = Target.Platform == UnrealTargetPlatform.Win64 &&
            File.Exists(Path.Combine(PluginInstallDirectory(), "DLSS", "DLSS.uplugin")) &&
            File.Exists(Path.Combine(PluginInstallDirectory(), "StreamlineNGXCommon", "StreamlineNGXCommon.uplugin"));
        PrivateDefinitions.Add("WITH_OPENGOLF_WIN_DLSS=" + (HasDLSS ? "1" : "0"));
        if (Target.Platform == UnrealTargetPlatform.Win64)
        {
            PublicSystemLibraries.AddRange(new[] { "Ole32.lib", "Shell32.lib" });
            if (HasDLSS)
            {
                PrivateDependencyModuleNames.Add("DLSSBlueprint");
                RuntimeDependencies.Add("$(TargetOutputDir)/NVIDIA-DLSS-LICENSE.txt",
                    Path.Combine(PluginInstallDirectory(), "DLSS", "Source", "ThirdParty", "NGX", "LICENSE.txt"));
            }
        }
        if (Target.IsInPlatformGroup(UnrealPlatformGroup.Linux))
        {
            AddEngineThirdPartyPrivateStaticDependencies(Target, "SDL3");
            PrivateDependencyModuleNames.Add("OpenGolfLinuxDLSS");
        }

        // For the tests only: the game's editor tools are in the UOpenGolfEditor module. The tests open and save maps
        // (UnrealEd), compare blades placed while playing with the editor's bake (OpenGolfCourseEditor), query the
        // asset registry, and inspect the Water plugin's zone and ocean a course map is built with.
        if (Target.bBuildEditor)
            PrivateDependencyModuleNames.AddRange(new[] { "UnrealEd", "OpenGolfCourseEditor", "AssetRegistry", "Water" });
    }

    private string PluginInstallDirectory() => Path.GetFullPath(Path.Combine(ModuleDirectory, "..", "..", "Plugins", "NVIDIA"));
}
