// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Passes/CompositePassDistortion.h"

#include "Camera/CameraActor.h"
#include "Camera/CameraComponent.h"
#include "CameraCalibrationSubsystem.h"
#include "CameraCalibrationTypes.h"
#include "CompositeActor.h"
#include "CompositeDistortionLUTCache.h"
#include "CompositeModule.h"
#include "LensDistortionSceneViewExtension.h"
#include "ScreenPass.h"
#include "SystemTextures.h"
#include "Passes/CompositeCorePassProxy.h"
#include "PixelShaderUtils.h"
#include "PostProcess/LensDistortion.h"
#include "PostProcess/PostProcessMaterialInputs.h"
#include "SceneView.h"

class FCompositePassDistortionShader : public FGlobalShader
{
	DECLARE_GLOBAL_SHADER(FCompositePassDistortionShader);
	SHADER_USE_PARAMETER_STRUCT(FCompositePassDistortionShader, FGlobalShader);

	BEGIN_SHADER_PARAMETER_STRUCT(FParameters, )
		SHADER_PARAMETER_STRUCT(FScreenPassTextureInput, Input)
		SHADER_PARAMETER_STRUCT(FScreenPassTextureViewportParameters, Output)
		SHADER_PARAMETER_RDG_TEXTURE(Texture2D, DistortingDisplacementTexture)
		SHADER_PARAMETER_SAMPLER(SamplerState, DistortingDisplacementSampler)
		SHADER_PARAMETER_RDG_TEXTURE(Texture2D, UndistortingDisplacementTexture)
		SHADER_PARAMETER_SAMPLER(SamplerState, UndistortingDisplacementSampler)
		SHADER_PARAMETER(uint32, DistortionUV)
		RENDER_TARGET_BINDING_SLOTS()
	END_SHADER_PARAMETER_STRUCT()
};
IMPLEMENT_GLOBAL_SHADER(FCompositePassDistortionShader, "/Plugin/Composite/Private/CompositeDistortion.usf", "MainPS", SF_Pixel);

DECLARE_GPU_STAT_NAMED(FCompositeDistortion, TEXT("Composite.Distortion"));

class FDistortionCompositePassProxy : public FCompositeCorePassProxy
{
public:
	IMPLEMENT_COMPOSITE_PASS(FDistortionCompositePassProxy);

	enum class EDistortionUV
	{
		None = 0,
		Distorted = 1,
		Undistorted = 2
	};

	FDistortionCompositePassProxy(UE::CompositeCore::FPassInputDeclArray InPassDeclaredInputs)
		: FCompositeCorePassProxy(MoveTemp(InPassDeclaredInputs))
	{

	}

	UE::CompositeCore::FPassTexture Add(FRDGBuilder& GraphBuilder, const FSceneView& InView, const UE::CompositeCore::FPassInputArray& Inputs, const UE::CompositeCore::FPassContext& PassContext) const override
	{
		RDG_EVENT_SCOPE_STAT(GraphBuilder, FCompositeDistortion, "Composite.Distortion");

		check(ValidateInputs(Inputs));

		UE::CompositeCore::FResourceMetadata Metadata = Inputs[0].Metadata;
		const FScreenPassTexture& Input = Inputs[0].Texture;
		FScreenPassRenderTarget Output = Inputs.OverrideOutput;

		// If the override output is provided, it means that this is the last pass in post processing.
		if (!Output.IsValid())
		{
			if (bDepthProcessing)
			{
				// The shared color helper forces scene-color format; depth must preserve its selected precision.
				const FIntRect OutputRect(FIntPoint::ZeroValue, PassContext.OutputViewRect.Size());
				const FRDGTextureDesc OutputDesc = FRDGTextureDesc::Create2D(OutputRect.Size(), DepthOutputFormat,
					FClearValueBinding::Black, TexCreate_RenderTargetable | TexCreate_ShaderResource);
				Output = FScreenPassRenderTarget(GraphBuilder.CreateTexture(OutputDesc, TEXT("DepthDistortionCompositePass")),
					OutputRect, ERenderTargetLoadAction::ENoAction);
			}
			else
			{
				Output = CreateOutputRenderTarget(GraphBuilder, InView, PassContext.OutputViewRect, Input.Texture->Desc, TEXT("DistortionCompositePass"));
			}
		}

		auto WarnIfNotTemporalSuperResolution = [](const TOptional<EDistortionRenderingMode>& RenderingMode)
		{
			if (RenderingMode.IsSet() && RenderingMode.GetValue() != EDistortionRenderingMode::TemporalSuperResolution)
			{
				UE_CALL_ONCE([]
				{
					UE_LOG(LogComposite, Warning, TEXT("Composite distortion pass requires the Lens Component's Distortion Rendering Mode to be TemporalSuperResolution."));
				});
			}
		};

		// Preprocessing runs once per frame on whichever view renders first, such as an nDisplay preview or another
		// editor viewport. A calibrated Composite camera must take precedence over that view's actor and LUT, or the
		// plate alternates between distorted and undistorted depending on render order.
		const TOptional<EDistortionRenderingMode> SourceRenderingMode = (bPreprocessing && SourceCameraActorId.IsSet() && LensDistortionSVE)
			? LensDistortionSVE->GetRenderingMode_AnyThread(SourceCameraActorId.GetValue()) : TOptional<EDistortionRenderingMode>();

		// The lens extension (higher scene view extension priority) has already set this LUT on the Composite camera's
		// own view by the time preprocessing runs there, so reuse it rather than rendering it again for each pass.
		auto GetSourceCameraLUT = [&](FLensDistortionLUT& OutLUT) -> bool
		{
			if (!SourceCameraActorId.IsSet() || !LensDistortionSVE)
			{
				return false;
			}

			if (InView.ViewActor.ActorUniqueId == SourceCameraActorId.GetValue())
			{
				OutLUT = LensDistortion::GetLUTUnsafe(InView);
				if (OutLUT.IsEnabled())
				{
					return true;
				}
			}

			// Another view may trigger preprocessing first. Generate this camera's LUT only once in the graph,
			// not once per distortion pass or depth mesh.
			auto& Cache = GraphBuilder.Blackboard.GetOrCreate<UE::Composite::Private::FDistortionLUTCache>();
			OutLUT = Cache.GetOrCreate(SourceCameraActorId.GetValue(), [&]
			{
				FLensDistortionLUT LUT;
				LensDistortionSVE->RenderViewDistortionLUT(GraphBuilder, SourceCameraActorId.GetValue(), LUT);
				return LUT;
			});
			return OutLUT.IsEnabled();
		};

		const bool bUseSourceCamera = bDepthProcessing || SourceRenderingMode.IsSet();
		FLensDistortionLUT ViewDistortionLUT = bUseSourceCamera ? FLensDistortionLUT{} : LensDistortion::GetLUTUnsafe(InView);
		bool bValidLensDistortion = ViewDistortionLUT.IsEnabled();

		if (bDepthProcessing)
		{
			// Source data belongs to the Composite camera, even when an unrelated editor viewport or capture
			// triggers preprocessing first. Missing calibration must never fall back to that view or Panini.
			bValidLensDistortion = GetSourceCameraLUT(ViewDistortionLUT);
		}
		else if (SourceRenderingMode.IsSet())
		{
			// Color preprocessing of a Composite camera with distortion state: same rule as depth, but warn on a
			// rendering mode the pass cannot use.
			WarnIfNotTemporalSuperResolution(SourceRenderingMode);

			bValidLensDistortion = GetSourceCameraLUT(ViewDistortionLUT);
		}
		else if (!bValidLensDistortion)
		{
			// Explicitely render view distortion LUT if existing view one doesn't yet exist, i.e. in a pre-processing context.
			if (InView.Family->EngineShowFlags.LensDistortion && FPaniniProjectionConfig::IsEnabledByCVars())
			{
				const FPaniniProjectionConfig PaniniProjection = FPaniniProjectionConfig::ReadCVars();

				checkSlow(InView.bIsViewInfo);
				ViewDistortionLUT = PaniniProjection.GenerateLUTPassesUnsafe(GraphBuilder, InView);
				bValidLensDistortion = ViewDistortionLUT.IsEnabled();
			}
			else if (LensDistortionSVE)
			{
				WarnIfNotTemporalSuperResolution(LensDistortionSVE->GetRenderingMode_AnyThread(InView.ViewActor.ActorUniqueId));

				bValidLensDistortion = LensDistortionSVE->RenderViewDistortionLUT(GraphBuilder, InView.ViewActor.ActorUniqueId, ViewDistortionLUT);
			}
		}

		if (bValidLensDistortion)
		{
			FGlobalShaderMap* GlobalShaderMap = GetGlobalShaderMap(InView.GetShaderPlatform());
			FScreenPassTextureViewport Viewport = FScreenPassTextureViewport(Output);

			FCompositePassDistortionShader::FParameters* PassParameters = GraphBuilder.AllocParameters<FCompositePassDistortionShader::FParameters>();
			// Color uses bilinear. Depth defaults to nearest to avoid inventing surfaces across discontinuities.
			PassParameters->Input = GetScreenPassTextureInput(Input, bDepthProcessing
				? Metadata.GetSamplerState() : TStaticSamplerState<SF_Bilinear>::GetRHI());
			PassParameters->Output = GetScreenPassTextureViewportParameters(FScreenPassTextureViewport(Output));
			if (ViewDistortionLUT.IsEnabled())
			{
				PassParameters->DistortingDisplacementTexture = ViewDistortionLUT.DistortingDisplacementTexture;
				PassParameters->UndistortingDisplacementTexture = ViewDistortionLUT.UndistortingDisplacementTexture;
			}
			else
			{
				PassParameters->UndistortingDisplacementTexture = GSystemTextures.GetBlackDummy(GraphBuilder);
				PassParameters->DistortingDisplacementTexture = GSystemTextures.GetBlackDummy(GraphBuilder);
			}
			PassParameters->UndistortingDisplacementSampler = TStaticSamplerState<SF_Bilinear>::GetRHI();
			PassParameters->DistortingDisplacementSampler = TStaticSamplerState<SF_Bilinear>::GetRHI();
			// Sample input UVs with the opposite of the desired output distortion
			switch (Distortion)
			{
			case ECompositeDistortion::Distort:
				PassParameters->DistortionUV = static_cast<uint32>(EDistortionUV::Undistorted);
				break;
			case ECompositeDistortion::Undistort:
				PassParameters->DistortionUV = static_cast<uint32>(EDistortionUV::Distorted);
				break;
			default:
				checkNoEntry();
				break;
			}

			PassParameters->RenderTargets[0] = Output.GetRenderTargetBinding();

			TShaderMapRef<FCompositePassDistortionShader> PixelShader(GlobalShaderMap);
			
			FPixelShaderUtils::AddFullscreenPass(
				GraphBuilder,
				GlobalShaderMap,
				RDG_EVENT_NAME("Composite.Distortion (%dx%d)", Viewport.Extent.X, Viewport.Extent.Y),
				PixelShader,
				PassParameters,
				Output.ViewRect
			);

			Metadata.bDistorted = (Distortion == ECompositeDistortion::Distort);
		}
		else
		{
			AddDrawTexturePass(GraphBuilder, InView, Input, Output);
		}

		return UE::CompositeCore::FPassTexture{ MoveTemp(Output), Metadata };
	}

	TSharedPtr<FLensDistortionSceneViewExtension, ESPMode::ThreadSafe> LensDistortionSVE;
	ECompositeDistortion Distortion;
	bool bPreprocessing = false;
	bool bDepthProcessing = false;
	EPixelFormat DepthOutputFormat = PF_FloatRGBA;
	TOptional<uint32> SourceCameraActorId;
};

UCompositePassDistortion::UCompositePassDistortion(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
	Distortion = ECompositeDistortion::Undistort;
}

UCompositePassDistortion::~UCompositePassDistortion() = default;

void UCompositePassDistortion::PostInitProperties()
{
	Super::PostInitProperties();

	UCameraCalibrationSubsystem* Subsystem = GEngine ? GEngine->GetEngineSubsystem<UCameraCalibrationSubsystem>() : nullptr;
	if (Subsystem)
	{
		LensDistortionSVE = Subsystem->GetSceneViewExtension();
	}
}

bool UCompositePassDistortion::GetIsActive() const
{
	bool bIsDistortionActive = false;

	if (Super::GetIsActive())
	{
		static IConsoleVariable* PaniniCVar = IConsoleManager::Get().FindConsoleVariable(TEXT("r.LensDistortion.Panini.D"));
		if (LensDistortionSVE && LensDistortionSVE->HasDistortionState_AnyThread())
		{
			bIsDistortionActive = true;
		}
		else if (PaniniCVar->GetFloat() > 0.01f)
		{
			bIsDistortionActive = true;
		}
	}

	return bIsDistortionActive;
}

bool UCompositePassDistortion::HasCalibrationForCamera(uint32 InCameraActorId) const
{
	const TOptional<EDistortionRenderingMode> RenderingMode = LensDistortionSVE
		? LensDistortionSVE->GetRenderingMode_AnyThread(InCameraActorId) : TOptional<EDistortionRenderingMode>();
	return RenderingMode.IsSet() && RenderingMode.GetValue() == EDistortionRenderingMode::TemporalSuperResolution;
}

FCompositeCorePassProxy* UCompositePassDistortion::GetProxy(const UE::CompositeCore::FPassInputDecl& InputDecl, FCompositeTraversalContext& InContext, FSceneRenderingBulkObjectAllocator& InFrameAllocator) const
{
	FDistortionCompositePassProxy* Proxy = InFrameAllocator.Create<FDistortionCompositePassProxy>(UE::CompositeCore::FPassInputDeclArray{ InputDecl });
	Proxy->Distortion = Distortion;
	Proxy->LensDistortionSVE = LensDistortionSVE;
	Proxy->bPreprocessing = InContext.bIsPreprocessing;
	Proxy->bDepthProcessing = InContext.bIsDepthProcessing;
	Proxy->DepthOutputFormat = InContext.DepthOutputFormat;
	Proxy->SourceCameraActorId = InContext.SourceCameraActorId;

	return Proxy;
}
