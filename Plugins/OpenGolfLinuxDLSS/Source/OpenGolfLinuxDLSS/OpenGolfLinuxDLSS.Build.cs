// SPDX-License-Identifier: MIT
using System;
using System.IO;
using Microsoft.Extensions.Logging;
using UnrealBuildTool;

public class OpenGolfLinuxDLSS : ModuleRules
{
    public OpenGolfLinuxDLSS(ReadOnlyTargetRules Target) : base(Target)
    {
        PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;
        PublicDependencyModuleNames.Add("Core");

        string Root = Environment.GetEnvironmentVariable("UOPENGOLF_DLSS_SDK") ?? "";
        const string Runtime = "libnvidia-ngx-dlss.so.310.9.16";
        string LinuxLibraries = Path.Combine(Root, "lib", "Linux_x86_64");
        bool HasSdk = !string.IsNullOrEmpty(Root)
            && Target.Architecture == UnrealArch.X64
            && File.Exists(Path.Combine(Root, "include", "nvsdk_ngx_helpers_vk.h"))
            && File.Exists(Path.Combine(LinuxLibraries, "libnvsdk_ngx.a"))
            && File.Exists(Path.Combine(LinuxLibraries, "rel", Runtime));
        PrivateDefinitions.Add("WITH_OPENGOLF_NGX=" + (HasSdk ? "1" : "0"));
        // A build without the SDK is TSR only; say so, since nothing else shows it.
        if (string.IsNullOrEmpty(Root))
            Logger.LogInformation("OpenGolfLinuxDLSS: UOPENGOLF_DLSS_SDK is not set; this build offers TSR only.");
        else if (!HasSdk)
            Logger.LogWarning("OpenGolfLinuxDLSS: NVIDIA DLSS SDK {Version} not found under {Root}; this build offers TSR only.", "310.9.16", Root);
        if (HasSdk)
        {
            PrivateDependencyModuleNames.AddRange(new[] { "CoreUObject", "Engine", "EngineSettings", "Projects", "RenderCore", "Renderer", "RHI", "VulkanRHI" });
            AddEngineThirdPartyPrivateStaticDependencies(Target, "Vulkan");
            PublicSystemIncludePaths.Add(Path.Combine(Root, "include"));
            PublicAdditionalLibraries.Add(Path.Combine(LinuxLibraries, "libnvsdk_ngx.a"));
            PublicSystemLibraries.Add("stdc++");
            string RuntimeOutput = Target.Type == TargetType.Editor ? "$(PluginDir)/Binaries/Linux" : "$(TargetOutputDir)";
            // Keep NVIDIA's file name: the version suffix is part of how the snippet is distributed.
            RuntimeDependencies.Add($"{RuntimeOutput}/{Runtime}", Path.Combine(LinuxLibraries, "rel", Runtime));
            RuntimeDependencies.Add($"{RuntimeOutput}/NVIDIA-DLSS-LICENSE.txt", Path.Combine(Root, "LICENSE.txt"));
        }
    }
}
