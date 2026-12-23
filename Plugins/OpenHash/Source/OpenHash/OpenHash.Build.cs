// SPDX-License-Identifier: MIT
using UnrealBuildTool;

public class OpenHash : ModuleRules
{
    public OpenHash(ReadOnlyTargetRules Target) : base(Target)
    {
        PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;
        PublicDependencyModuleNames.AddRange(new[] { "Core" });
    }
}
