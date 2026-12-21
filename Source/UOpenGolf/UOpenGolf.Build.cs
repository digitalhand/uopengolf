// SPDX-License-Identifier: MIT
using UnrealBuildTool;
using System.IO;

public class UOpenGolf : ModuleRules
{
    public UOpenGolf(ReadOnlyTargetRules Target) : base(Target)
    {
        PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;
        PublicDependencyModuleNames.AddRange(new[] { "Core", "CoreUObject", "Engine", "UMG", "OpenLaunchMonitor", "OpenFairwayPhysics", "OpenGolfCourse", "OpenGolfEnvironment" });
        PrivateDependencyModuleNames.AddRange(new[] { "Projects", "HTTP", "InputCore", "EnhancedInput", "Json", "Slate", "SlateCore", "RenderCore", "RHI", "ProceduralMeshComponent", "OpenGolfOnline", "OpenGameUpdate",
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

        RuntimeDependencies.Add("$(ProjectDir)/Content/UI/Clubs/*.png", StagedFileType.NonUFS);

        if (Target.bBuildEditor)
        {
            PrivateDependencyModuleNames.AddRange(new[] { "DesktopPlatform", "PythonScriptPlugin", "ToolMenus", "OpenGolfCourseEditor", "UnrealEd", "UMGEditor", "AssetRegistry", "AssetTools" });
            // Course tests inspect the Water plugin's zone and ocean a course map is built with.
            PrivateDependencyModuleNames.Add("Water");
        }
    }

    private string PluginInstallDirectory() => Path.GetFullPath(Path.Combine(ModuleDirectory, "..", "..", "Plugins", "NVIDIA"));
}
