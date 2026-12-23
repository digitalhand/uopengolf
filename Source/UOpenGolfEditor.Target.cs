// SPDX-License-Identifier: MIT
using UnrealBuildTool;
using System.Collections.Generic;

public class UOpenGolfEditorTarget : TargetRules
{
    public UOpenGolfEditorTarget(TargetInfo Target) : base(Target)
    {
        Type = TargetType.Editor;
        DefaultBuildSettings = BuildSettingsVersion.V8;
        IncludeOrderVersion = EngineIncludeOrderVersion.Unreal5_9;
        ExtraModuleNames.Add("UOpenGolf");
        ExtraModuleNames.Add("UOpenGolfEditor");
    }
}
