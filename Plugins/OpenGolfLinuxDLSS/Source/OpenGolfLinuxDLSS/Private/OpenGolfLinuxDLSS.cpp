// SPDX-License-Identifier: MIT
#include "OpenGolfLinuxDLSS.h"
#include "Modules/ModuleManager.h"

#if WITH_OPENGOLF_NGX
#include "Engine/Engine.h"
#include "Engine/GameViewportClient.h"
#include "GeneralProjectSettings.h"
#include "GlobalShader.h"
#include "HAL/FileManager.h"
#include "HAL/PreprocessorHelpers.h"
#include "Interfaces/IPluginManager.h"
#include "IVulkanDynamicRHI.h"
#include "LegacyScreenPercentageDriver.h"
#include "Misc/CoreDelegates.h"
#include "Misc/Paths.h"
#include "Runtime/Launch/Resources/Version.h"
#include "RenderGraphBuilder.h"
#include "RenderGraphUtils.h"
#include "SceneViewExtension.h"
#include "TemporalUpscaler.h"
#include "UnrealClient.h"

THIRD_PARTY_INCLUDES_START
#include "nvsdk_ngx_helpers.h"
#include "nvsdk_ngx_helpers_vk.h"
THIRD_PARTY_INCLUDES_END

namespace
{
using EMode = IOpenGolfLinuxDLSS::EMode;
using UE::Renderer::Private::ITemporalUpscaler;

class FPrepareDLSSVelocity : public FGlobalShader
{
    DECLARE_GLOBAL_SHADER(FPrepareDLSSVelocity);
    SHADER_USE_PARAMETER_STRUCT(FPrepareDLSSVelocity, FGlobalShader);

    BEGIN_SHADER_PARAMETER_STRUCT(FParameters, )
        SHADER_PARAMETER_STRUCT_REF(FViewUniformShaderParameters, View)
        SHADER_PARAMETER(FIntPoint, ViewMin)
        SHADER_PARAMETER(FIntPoint, ViewSize)
        SHADER_PARAMETER_RDG_TEXTURE(Texture2D, EncodedVelocity)
        SHADER_PARAMETER_RDG_TEXTURE(Texture2D, SceneDepth)
        SHADER_PARAMETER_RDG_TEXTURE_UAV(RWTexture2D<float2>, OutputVelocity)
    END_SHADER_PARAMETER_STRUCT()

    static bool ShouldCompilePermutation(const FGlobalShaderPermutationParameters& Parameters)
    {
        return IsFeatureLevelSupported(Parameters.Platform, ERHIFeatureLevel::SM6) && IsVulkanPlatform(Parameters.Platform);
    }
};

IMPLEMENT_GLOBAL_SHADER(FPrepareDLSSVelocity, "/OpenGolfLinuxDLSS/Private/OpenGolfDLSSVelocity.usf", "MainCS", SF_Compute);

BEGIN_SHADER_PARAMETER_STRUCT(FEvaluateDLSSParameters, )
    RDG_TEXTURE_ACCESS(Color, ERHIAccess::SRVCompute)
    RDG_TEXTURE_ACCESS(Depth, ERHIAccess::SRVCompute)
    RDG_TEXTURE_ACCESS(Velocity, ERHIAccess::SRVCompute)
    RDG_TEXTURE_ACCESS(Output, ERHIAccess::UAVCompute)
    RDG_TEXTURE_ACCESS(Fallback, ERHIAccess::CopySrc)
END_SHADER_PARAMETER_STRUCT()

struct FDLSSFrameTextures
{
    FTextureRHIRef Color, Depth, Velocity, Output, Fallback;
};

NVSDK_NGX_PerfQuality_Value Quality(EMode Mode)
{
    return Mode == EMode::DLAA ? NVSDK_NGX_PerfQuality_Value_DLAA : NVSDK_NGX_PerfQuality_Value_MaxQuality;
}

struct FDLSSFeature
{
    NVSDK_NGX_Handle* Handle = nullptr;
    FIntPoint Input = FIntPoint::ZeroValue;
    FIntPoint Output = FIntPoint::ZeroValue;
    EMode Mode = EMode::Off;
    FGPUFenceRHIRef LastUse;
};

class FDLSSContext
{
public:
    bool Initialize()
    {
        if (bInitialized) return true;
        if (bTriedInit || !GIsRHIInitialized || GUsingNullRHI || !GDynamicRHI ||
            GDynamicRHI->GetInterfaceType() != ERHIInterfaceType::Vulkan || !IsRHIDeviceNVIDIA()) return false;
        bTriedInit = true;

        RHI = GetIVulkanDynamicRHI();
        const FString LogDir = FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir() / TEXT("NGX"));
        IFileManager::Get().MakeDirectory(*LogDir, true);
        const FString ProjectId = GetDefault<UGeneralProjectSettings>()->ProjectID.ToString(EGuidFormats::DigitsWithHyphens);
#if WITH_EDITOR
        const FString RuntimeDir = FPaths::ConvertRelativePathToFull(
            IPluginManager::Get().FindPlugin(TEXT("OpenGolfLinuxDLSS"))->GetBaseDir() / TEXT("Binaries/Linux"));
#else
        const FString RuntimeDir = FPlatformProcess::BaseDir();
#endif
        auto WideDir = StringCast<wchar_t>(*RuntimeDir);
        auto WideLog = StringCast<wchar_t>(*LogDir);
        const wchar_t* RuntimePaths[] = { WideDir.Get() };
        NVSDK_NGX_FeatureCommonInfo Info{};
        Info.PathListInfo.Path = RuntimePaths;
        Info.PathListInfo.Length = UE_ARRAY_COUNT(RuntimePaths);
        const auto Result = NVSDK_NGX_VULKAN_Init_with_ProjectID(TCHAR_TO_UTF8(*ProjectId), NVSDK_NGX_ENGINE_TYPE_UNREAL,
            UE_STRINGIZE(ENGINE_MAJOR_VERSION) "." UE_STRINGIZE(ENGINE_MINOR_VERSION),
            WideLog.Get(), RHI->RHIGetVkInstance(), RHI->RHIGetVkPhysicalDevice(), RHI->RHIGetVkDevice(),
            reinterpret_cast<PFN_vkGetInstanceProcAddr>(RHI->RHIGetVkInstanceGlobalProcAddr("vkGetInstanceProcAddr")),
            reinterpret_cast<PFN_vkGetDeviceProcAddr>(RHI->RHIGetVkInstanceProcAddr("vkGetDeviceProcAddr")), &Info);
        if (NVSDK_NGX_FAILED(Result))
        {
            UE_LOG(LogTemp, Warning, TEXT("Native Linux DLSS initialization failed (0x%x). Using TSR."), uint32(Result));
            return false;
        }

        bSDKStarted = true;
        int Available = 0;
        bInitialized = NVSDK_NGX_SUCCEED(NVSDK_NGX_VULKAN_GetCapabilityParameters(&Parameters)) &&
            NVSDK_NGX_SUCCEED(Parameters->Get(NVSDK_NGX_Parameter_SuperSampling_Available, &Available)) && Available != 0;
        return bInitialized;
    }

    // Game thread. The answer depends only on the output size and mode, so NGX is asked once per change instead of
    // taking SDKLock, which Evaluate holds on the RHI thread, every frame.
    float GetFraction(FIntPoint OutputSize, EMode Mode)
    {
        if (Mode == EMode::DLAA) return 1.0f;
        if (OutputSize != Fraction.Size || Mode != Fraction.Mode)
            Fraction = {OutputSize, Mode, QueryFraction(OutputSize, Mode)};
        return Fraction.Value;
    }

    // Game thread. Evaluate frees replaced features, but it stops running once DLSS is off or has failed. This frees
    // the current and retired features after the GPU has finished with them, and repeats each frame until none remain.
    void ReleaseFeatures()
    {
        if (!bHoldsFeatures.Load()) return;
        ENQUEUE_RENDER_COMMAND(ReleaseOpenGolfDLSSFeatures)([this](FRHICommandListImmediate& Cmd)
        {
            // On the RHI thread, after any Evaluate already queued.
            Cmd.EnqueueLambda(TEXT("Release OpenGolf DLSS features"), [this](FRHICommandListBase&)
            {
                FScopeLock Lock(&SDKLock);
                if (Feature.Handle) Retired.Add(MoveTemp(Feature));
                Feature = {};
                ReleaseFinishedRetired();
                bHoldsFeatures.Store(!Retired.IsEmpty());
            });
        });
    }

    static NVSDK_NGX_Resource_VK Resource(IVulkanDynamicRHI& Vulkan, FRHITexture* Texture, bool bWrite = false)
    {
        const FVulkanRHIImageViewInfo Image = Vulkan.RHIGetImageViewInfo(Texture);
        VkImageSubresourceRange Range = Image.SubresourceRange;
        if (Range.aspectMask & VK_IMAGE_ASPECT_DEPTH_BIT) Range.aspectMask = VK_IMAGE_ASPECT_DEPTH_BIT;
        return NVSDK_NGX_Create_ImageView_Resource_VK(Image.ImageView, Image.Image, Range,
            Image.Format, Image.Width, Image.Height, bWrite);
    }

    bool Evaluate(FRHICommandListBase& Cmd, EMode Mode, const FIntRect& Input, const FIntRect& Output,
        FVector2f Jitter, float PreExposure, bool bReset, const FDLSSFrameTextures& Textures,
        const FGPUFenceRHIRef& Fence)
    {
        FScopeLock Lock(&SDKLock);
        ReleaseFinishedRetired();

        const VkCommandBuffer Buffer = RHI->RHIGetVkCommandBuffer(Cmd);
        if (!Feature.Handle || Feature.Input != Input.Size() || Feature.Output != Output.Size() || Feature.Mode != Mode)
        {
            if (Feature.Handle) Retired.Add(MoveTemp(Feature));
            Feature = {};
            bHoldsFeatures.Store(true);
            NVSDK_NGX_DLSS_Create_Params Create{};
            Create.Feature.InWidth = Input.Width();
            Create.Feature.InHeight = Input.Height();
            Create.Feature.InTargetWidth = Output.Width();
            Create.Feature.InTargetHeight = Output.Height();
            Create.Feature.InPerfQualityValue = Quality(Mode);
            Create.InFeatureCreateFlags = NVSDK_NGX_DLSS_Feature_Flags_IsHDR |
                NVSDK_NGX_DLSS_Feature_Flags_DepthInverted | NVSDK_NGX_DLSS_Feature_Flags_AutoExposure |
                NVSDK_NGX_DLSS_Feature_Flags_MVLowRes;
            const auto Result = NGX_VULKAN_CREATE_DLSS_EXT(Buffer, 1, 1, &Feature.Handle, Parameters, &Create);
            if (NVSDK_NGX_FAILED(Result))
            {
                RHI->RHIFinishExternalComputeWork(Buffer);
                Fail(Result);
                return false;
            }
            Feature.Input = Input.Size();
            Feature.Output = Output.Size();
            Feature.Mode = Mode;
            bReset = true;
        }

        auto Color = Resource(*RHI, Textures.Color);
        auto Depth = Resource(*RHI, Textures.Depth);
        auto Velocity = Resource(*RHI, Textures.Velocity);
        auto Target = Resource(*RHI, Textures.Output, true);
        NVSDK_NGX_VK_DLSS_Eval_Params Eval{};
        Eval.Feature.pInColor = &Color;
        Eval.Feature.pInOutput = &Target;
        Eval.pInDepth = &Depth;
        Eval.pInMotionVectors = &Velocity;
        Eval.InJitterOffsetX = Jitter.X;
        Eval.InJitterOffsetY = Jitter.Y;
        Eval.InPreExposure = PreExposure;
        Eval.InMVScaleX = Eval.InMVScaleY = 1.0f;
        Eval.InReset = bReset;
        Eval.InColorSubrectBase = Eval.InDepthSubrectBase = {uint32(Input.Min.X), uint32(Input.Min.Y)};
        Eval.InOutputSubrectBase = {uint32(Output.Min.X), uint32(Output.Min.Y)};
        Eval.InRenderSubrectDimensions = {uint32(Input.Width()), uint32(Input.Height())};
        const auto Result = NGX_VULKAN_EVALUATE_DLSS_EXT(Buffer, Feature.Handle, Parameters, &Eval);
        RHI->RHIFinishExternalComputeWork(Buffer);
        Feature.LastUse = Fence;
        if (NVSDK_NGX_FAILED(Result))
        {
            Fail(Result);
            return false;
        }
        return true;
    }

    void Shutdown()
    {
        if (!bSDKStarted) return;
        ENQUEUE_RENDER_COMMAND(ReleaseOpenGolfDLSS)([this](FRHICommandListImmediate& Cmd)
        {
            Cmd.SubmitAndBlockUntilGPUIdle();
            if (Feature.Handle) NVSDK_NGX_VULKAN_ReleaseFeature(Feature.Handle);
            for (const auto& Item : Retired) NVSDK_NGX_VULKAN_ReleaseFeature(Item.Handle);
            Retired.Empty();
            Feature = {};
            bHoldsFeatures.Store(false);
            if (Parameters) NVSDK_NGX_VULKAN_DestroyParameters(Parameters);
            NVSDK_NGX_VULKAN_Shutdown1(RHI->RHIGetVkDevice());
        });
        FlushRenderingCommands();
        bSDKStarted = bInitialized = false;
    }

    TAtomic<bool> bFailed{false};

private:
    void Fail(NVSDK_NGX_Result Result)
    {
        UE_LOG(LogTemp, Warning, TEXT("Native Linux DLSS rendering failed (0x%x). Using TSR."), uint32(Result));
        bFailed.Store(true);
    }

    float QueryFraction(FIntPoint OutputSize, EMode Mode)
    {
        FScopeLock Lock(&SDKLock);
        unsigned int Width = 0, Height = 0, MaxWidth = 0, MaxHeight = 0, MinWidth = 0, MinHeight = 0;
        float Sharpness = 0;
        const auto Result = NGX_DLSS_GET_OPTIMAL_SETTINGS(Parameters, OutputSize.X, OutputSize.Y, Quality(Mode),
            &Width, &Height, &MaxWidth, &MaxHeight, &MinWidth, &MinHeight, &Sharpness);
        if (NVSDK_NGX_FAILED(Result) || Width == 0 || Height == 0) return 0;
        return float(Width) / OutputSize.X;
    }

    // Needs SDKLock. Frees the retired features whose last frame the GPU has finished.
    void ReleaseFinishedRetired()
    {
        for (int32 Index = Retired.Num() - 1; Index >= 0; --Index)
        {
            if (!Retired[Index].LastUse.IsValid() || Retired[Index].LastUse->Poll())
            {
                NVSDK_NGX_VULKAN_ReleaseFeature(Retired[Index].Handle);
                Retired.RemoveAtSwap(Index, EAllowShrinking::No);
            }
        }
    }

    struct FFraction
    {
        FIntPoint Size = FIntPoint::ZeroValue;
        EMode Mode = EMode::Off;
        float Value = 0;
    };

    bool bTriedInit = false, bSDKStarted = false, bInitialized = false;
    FCriticalSection SDKLock;
    IVulkanDynamicRHI* RHI = nullptr;
    NVSDK_NGX_Parameter* Parameters = nullptr;
    FDLSSFeature Feature;
    TArray<FDLSSFeature> Retired;
    // Set when a feature is created or retired; cleared once ReleaseFeatures has freed them all.
    TAtomic<bool> bHoldsFeatures{false};
    // Game thread only.
    FFraction Fraction;
};

class FDLSSHistory : public ITemporalUpscaler::IHistory, public FRefCountedObject
{
public:
    static constexpr TCHAR Name[] = TEXT("OpenGolf Linux DLSS");
    const TCHAR* GetDebugName() const override { return Name; }
    uint64 GetGPUSizeBytes() const override { return 0; }
    void AddRef() const override { FRefCountedObject::AddRef(); }
    FReturnedRefCountValue Release() const override { return FRefCountedObject::Release(); }
    FReturnedRefCountValue GetRefCount() const override { return FRefCountedObject::GetRefCount(); }
};

class FDLSSUpscaler : public ITemporalUpscaler
{
public:
    FDLSSUpscaler(FDLSSContext& Context, EMode Mode) : Context(Context), Mode(Mode) {}
    const TCHAR* GetDebugName() const override { return FDLSSHistory::Name; }
    float GetMinUpsampleResolutionFraction() const override { return 0.5f; }
    float GetMaxUpsampleResolutionFraction() const override { return 1.0f; }
    ITemporalUpscaler* Fork_GameThread(const FSceneViewFamily&) const override { return new FDLSSUpscaler(Context, Mode); }

    FOutputs AddPasses(FRDGBuilder& Graph, const FSceneView& View, const FInputs& Inputs) const override
    {
        const FIntRect Input = Inputs.SceneColor.ViewRect;
        const FIntRect Output = Inputs.OutputViewRect;
        const FRDGTextureDesc OutputDesc = FRDGTextureDesc::Create2D(Output.Max, PF_FloatRGBA,
            FClearValueBinding::None, TexCreate_ShaderResource | TexCreate_UAV | TexCreate_RenderTargetable);
        // Keep an initialized frame if NGX rejects a submission. The next view family will use TSR.
        auto* Fallback = Graph.CreateTexture(OutputDesc, TEXT("OpenGolf.DLSS.Fallback"));
        AddDrawTexturePass(Graph, View, Inputs.SceneColor, FScreenPassTexture(Fallback, Output));
        if (Context.bFailed.Load() || !Inputs.SceneVelocity.IsValid() || !Inputs.SceneDepth.IsValid())
            return { FScreenPassTexture(Fallback, Output), new FDLSSHistory };

        auto* Result = Graph.CreateTexture(OutputDesc, TEXT("OpenGolf.DLSS.Output"));
        auto* Velocity = Graph.CreateTexture(FRDGTextureDesc::Create2D(Input.Size(), PF_G16R16F,
            FClearValueBinding::None, TexCreate_ShaderResource | TexCreate_UAV), TEXT("OpenGolf.DLSS.Velocity"));
        auto* Prepare = Graph.AllocParameters<FPrepareDLSSVelocity::FParameters>();
        Prepare->View = View.ViewUniformBuffer;
        Prepare->ViewMin = Input.Min;
        Prepare->ViewSize = Input.Size();
        Prepare->EncodedVelocity = Inputs.SceneVelocity.Texture;
        Prepare->SceneDepth = Inputs.SceneDepth.Texture;
        Prepare->OutputVelocity = Graph.CreateUAV(Velocity);
        TShaderMapRef<FPrepareDLSSVelocity> Shader(GetGlobalShaderMap(View.GetFeatureLevel()));
        FComputeShaderUtils::AddPass(Graph, RDG_EVENT_NAME("OpenGolf DLSS velocity"), Shader, Prepare,
            FComputeShaderUtils::GetGroupCount(Input.Size(), 8));

        auto* Evaluate = Graph.AllocParameters<FEvaluateDLSSParameters>();
        Evaluate->Color = Inputs.SceneColor.Texture;
        Evaluate->Depth = Inputs.SceneDepth.Texture;
        Evaluate->Velocity = Velocity;
        Evaluate->Output = Result;
        Evaluate->Fallback = Fallback;
        // The immediate command list keeps this pass off RDG's parallel contexts (r.RDG.ParallelExecute=1 on Linux).
        // RHIFinishExternalComputeWork accepts only the immediate context's command buffer.
        Graph.AddPass(RDG_EVENT_NAME("OpenGolf Linux DLSS"), Evaluate, ERDGPassFlags::Compute | ERDGPassFlags::Copy,
            [Context = &Context, Mode = Mode, Input, Output, Evaluate, Jitter = Inputs.TemporalJitterPixels,
                Exposure = Inputs.PreExposure, bReset = View.bCameraCut || !Inputs.PrevHistory](FRHICommandListImmediate& Cmd)
        {
            const FGPUFenceRHIRef Fence = RHICreateGPUFence(TEXT("OpenGolfDLSS"));
            const FDLSSFrameTextures Textures{Evaluate->Color->GetRHI(), Evaluate->Depth->GetRHI(),
                Evaluate->Velocity->GetRHI(), Evaluate->Output->GetRHI(), Evaluate->Fallback->GetRHI()};
            Cmd.EnqueueLambda(TEXT("Evaluate OpenGolf DLSS"), [=](FRHICommandList& Executing)
            {
                if (!Context->bFailed.Load() && Context->Evaluate(Executing, Mode, Input, Output, Jitter, Exposure, bReset, Textures, Fence)) return;
                Executing.Transition(FRHITransitionInfo(Textures.Output.GetReference(), ERHIAccess::UAVCompute, ERHIAccess::CopyDest));
                Executing.CopyTexture(Textures.Fallback, Textures.Output, {});
                Executing.Transition(FRHITransitionInfo(Textures.Output.GetReference(), ERHIAccess::CopyDest, ERHIAccess::UAVCompute));
            });
            Cmd.WriteGPUFence(Fence);
        });
        return { FScreenPassTexture(Result, Output), new FDLSSHistory };
    }

private:
    FDLSSContext& Context;
    EMode Mode;
};

class FDLSSViewExtension : public FSceneViewExtensionBase
{
public:
    FDLSSViewExtension(const FAutoRegister& Register, FDLSSContext& Context)
        : FSceneViewExtensionBase(Register), Context(Context) {}

    void BeginRenderViewFamily(FSceneViewFamily& Family) override
    {
        const UGameViewportClient* Viewport = GEngine ? GEngine->GameViewport : nullptr;
        if (!Viewport || Family.RenderTarget != Viewport->Viewport) return;
        if (Mode == EMode::Off || Context.bFailed.Load())
        {
            Context.ReleaseFeatures();
            return;
        }
        if (Family.Views.Num() != 1 || Family.Views[0]->bIsSceneCapture || Family.GetTemporalUpscalerInterface()) return;
        const FIntPoint Size = Family.Views[0]->UnscaledViewRect.Size();
        if (Size.X <= 0 || Size.Y <= 0) return;
        const float Fraction = Context.GetFraction(Size, Mode);
        if (Fraction <= 0) return;

        delete Family.GetScreenPercentageInterface();
        Family.EngineShowFlags.SetScreenPercentage(true);
        Family.SetScreenPercentageInterface_Unchecked(new FLegacyScreenPercentageDriver(Family, Fraction));
        Family.SetTemporalUpscalerInterface(new FDLSSUpscaler(Context, Mode));
    }

    EMode Mode = EMode::Off;

private:
    FDLSSContext& Context;
};
}
#endif

class FOpenGolfLinuxDLSSModule : public IOpenGolfLinuxDLSS
{
public:
    void StartupModule() override
    {
#if WITH_OPENGOLF_NGX
        const auto Plugin = IPluginManager::Get().FindPlugin(TEXT("OpenGolfLinuxDLSS"));
        AddShaderSourceDirectoryMapping(TEXT("/OpenGolfLinuxDLSS"), Plugin->GetBaseDir() / TEXT("Shaders"));
        unsigned int InstanceCount = 0, DeviceCount = 0;
        const char** Instance = nullptr;
        const char** Device = nullptr;
        if (NVSDK_NGX_SUCCEED(NVSDK_NGX_VULKAN_RequiredExtensions(&InstanceCount, &Instance, &DeviceCount, &Device)))
        {
            IVulkanDynamicRHI::AddEnabledInstanceExtensionsAndLayers(MakeArrayView(Instance, InstanceCount), {});
            IVulkanDynamicRHI::AddEnabledDeviceExtensionsAndLayers(MakeArrayView(Device, DeviceCount), {});
        }
        PreExit = FCoreDelegates::OnEnginePreExit.AddRaw(this, &FOpenGolfLinuxDLSSModule::ReleaseDLSS);
#endif
    }

    void ShutdownModule() override
    {
#if WITH_OPENGOLF_NGX
        FCoreDelegates::OnEnginePreExit.Remove(PreExit);
        ReleaseDLSS();
#endif
    }

    bool SupportsDLSS() override
    {
#if WITH_OPENGOLF_NGX
        return !Context.bFailed.Load() && Context.Initialize();
#else
        return false;
#endif
    }

    bool SetMode(EMode Mode) override
    {
#if WITH_OPENGOLF_NGX
        if (Mode != EMode::Off)
        {
            if (!SupportsDLSS()) return false;
            if (!Extension) Extension = FSceneViewExtensions::NewExtension<FDLSSViewExtension>(Context);
        }
        if (Extension) Extension->Mode = Mode;
        return true;
#else
        return Mode == EMode::Off;
#endif
    }

    EMode GetMode() const override
    {
#if WITH_OPENGOLF_NGX
        if (Extension && !Context.bFailed.Load()) return Extension->Mode;
#endif
        return EMode::Off;
    }

private:
#if WITH_OPENGOLF_NGX
    void ReleaseDLSS()
    {
        Extension.Reset();
        Context.Shutdown();
    }
    FDLSSContext Context;
    TSharedPtr<FDLSSViewExtension, ESPMode::ThreadSafe> Extension;
    FDelegateHandle PreExit;
#endif
};

IMPLEMENT_MODULE(FOpenGolfLinuxDLSSModule, OpenGolfLinuxDLSS)
