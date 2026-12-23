// SPDX-License-Identifier: MIT
using UnrealBuildTool;

/** The game's editor tools: the Course Designer (Tools › Golf) and uopengolf.CreateWindIndicatorAsset. Editor builds only. */
public class UOpenGolfEditor : ModuleRules
{
    public UOpenGolfEditor(ReadOnlyTargetRules Target) : base(Target)
    {
        PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;
        PrivateDependencyModuleNames.AddRange(new[] { "Core", "CoreUObject", "Engine", "InputCore", "Slate", "SlateCore", "UMG",
            "Projects", "UnrealEd", "ToolMenus", "DesktopPlatform", "PythonScriptPlugin", "UMGEditor", "AssetRegistry",
            "UOpenGolf", "OpenGolfCourse", "OpenGolfCourseEditor", "OpenFairwayPhysics" });
    }
}
