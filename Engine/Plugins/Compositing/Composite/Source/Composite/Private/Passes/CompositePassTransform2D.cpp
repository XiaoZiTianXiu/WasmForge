// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Passes/CompositePassTransform2D.h"

#include "Camera/CameraComponent.h"
#include "CompositeActor.h"
#include "Engine/TextureRenderTarget2D.h"
#include "Engine/Texture2D.h"
#include "Engine/Texture2DDynamic.h"
#include "GenerateMips.h"
#include "Layers/CompositeLayerPlate.h"
#include "MediaTexture.h"
#include "Passes/CompositeCorePassProxy.h"
#include "PixelShaderUtils.h"
#include "RenderGraphUtils.h"
#include "ScreenPass.h"
#include "SceneView.h"

DECLARE_GPU_STAT_NAMED(FCompositeTransform2D, TEXT("Composite.Transform2D"));

class FCompositePassTransform2DShader : public FGlobalShader
{
	DECLARE_GLOBAL_SHADER(FCompositePassTransform2DShader);
	SHADER_USE_PARAMETER_STRUCT(FCompositePassTransform2DShader, FGlobalShader);

	BEGIN_SHADER_PARAMETER_STRUCT(FParameters, )
		SHADER_PARAMETER_STRUCT(FScreenPassTextureInput, Input)
		SHADER_PARAMETER(FScreenTransform, SvPositionToOutputViewportUV)
		SHADER_PARAMETER(FScreenTransform, OutputViewportUVToInputTextureUV)
		SHADER_PARAMETER(FVector2f, Pivot)
		SHADER_PARAMETER(FVector2f, ScaleUV)
		SHADER_PARAMETER(float, RotationRadians)
		SHADER_PARAMETER(FVector2f, Translation)
		SHADER_PARAMETER(float, AspectRatio)
		SHADER_PARAMETER(uint32, bCropToFrame)
		SHADER_PARAMETER(uint32, bInvertedAlpha)
		SHADER_PARAMETER(FVector4f, CropInsets)
		SHADER_PARAMETER(FVector4f, CropSoftnessPerSide)
		SHADER_PARAMETER(uint32, CropFalloff)
		SHADER_PARAMETER(FVector4f, InputUVBilinearBounds)
		RENDER_TARGET_BINDING_SLOTS()
	END_SHADER_PARAMETER_STRUCT()
};
IMPLEMENT_GLOBAL_SHADER(FCompositePassTransform2DShader, "/Plugin/Composite/Private/CompositeTransform2D.usf", "MainPS", SF_Pixel);


namespace UE::Composite::Private
{
	using namespace CompositeCore;

	FPassTexture FTransform2DPassProxy::Add(FRDGBuilder& GraphBuilder, const FSceneView& InView, const FPassInputArray& Inputs, const FPassContext& PassContext) const
	{
		RDG_EVENT_SCOPE_STAT(GraphBuilder, FCompositeTransform2D, "Composite.Transform2D");

		check(ValidateInputs(Inputs));

		const UE::CompositeCore::FResourceMetadata& Metadata = Inputs[0].Metadata;
		const FScreenPassTexture& Input = Inputs[0].Texture;
		FScreenPassRenderTarget Output = Inputs.OverrideOutput;

		// No override output: create an intermediate render target.
		if (!Output.IsValid())
		{
			Output = CreateOutputRenderTarget(GraphBuilder, InView, PassContext.OutputViewRect, Input.Texture->Desc, TEXT("Transform2DCompositePass"));
		}

		// Minification AA: the input has no mip chain, so a single bilinear tap undersamples when the
		// transform shrinks the image (ScaleUV > 1) and detail shimmers. Copy into a mipped texture and
		// sample anisotropically; the shader's UVs have valid derivatives so the hardware picks the mip.
		FScreenPassTexture SampledInput = Input;
		FRHISamplerState* InputSampler = Metadata.GetSamplerState();

		// GenerateMips needs a render-targetable, mip-capable format; block-compressed plates (PF_DXT1/BC*)
		// aren't, and attempting the copy makes the RHI fatal on texture allocation. Gate on capabilities and
		// otherwise fall back to the plain bilinear sample (no minification AA, but safe).
		const EPixelFormat InputFormat = Input.Texture->Desc.Format;
		const bool bFormatSupportsMipChain = RHIPixelFormatHasCapabilities(
			InputFormat, EPixelFormatCapabilities::RenderTarget | EPixelFormatCapabilities::TextureMipmaps);
		// A zero-area ViewRect makes the mip texture 0-sized and FloorLog2(0) ill-defined (the same RHI fatal
		// this path guards against), so require a real rect before taking it.
		const FIntPoint ViewSize = Input.ViewRect.Size();
		const bool bMinifying = bMipFilter
			&& bFormatSupportsMipChain
			&& ViewSize.X > 0 && ViewSize.Y > 0
			&& (FMath::Abs(Transform.ScaleUV.X) > 1.0f + UE_KINDA_SMALL_NUMBER || FMath::Abs(Transform.ScaleUV.Y) > 1.0f + UE_KINDA_SMALL_NUMBER);
		if (bMinifying)
		{
			// Build mips over the ViewRect only: the input is usually a sub-rect of a larger pooled texture whose
			// surrounding texels are stale garbage, and mipping the full extent folds that into coarse mips and
			// bleeds it along the frame edge. Copy the ViewRect into a tight texture (mip 0 at origin) instead.
			const uint8 NumMips = static_cast<uint8>(FMath::FloorLog2(static_cast<uint32>(FMath::Max(ViewSize.X, ViewSize.Y))) + 1);
			// No TexCreate_UAV: FGenerateMips picks the raster path, which any renderable format supports
			// (BGRA8 lacks typed-UAV support on some RHIs).
			const FRDGTextureDesc MipChainDesc = FRDGTextureDesc::Create2D(
				ViewSize, Input.Texture->Desc.Format, FClearValueBinding::Black,
				TexCreate_ShaderResource | TexCreate_RenderTargetable, NumMips);
			FRDGTextureRef MipChain = GraphBuilder.CreateTexture(MipChainDesc, TEXT("Composite.Transform2D.MipChain"));

			FRHICopyTextureInfo CopyInfo;
			CopyInfo.Size = FIntVector(ViewSize.X, ViewSize.Y, 1);
			CopyInfo.SourcePosition = FIntVector(Input.ViewRect.Min.X, Input.ViewRect.Min.Y, 0);
			AddCopyTexturePass(GraphBuilder, Input.Texture, MipChain, CopyInfo);
			FGenerateMips::Execute(GraphBuilder, InView.GetFeatureLevel(), MipChain, FGenerateMipsParams{ SF_Bilinear, AM_Clamp, AM_Clamp, AM_Clamp });

			// Content fills the tight texture from the origin, so the sampled ViewRect is the whole texture.
			SampledInput = FScreenPassTexture(MipChain, FIntRect(FIntPoint::ZeroValue, ViewSize));
			InputSampler = TStaticSamplerState<SF_AnisotropicLinear, AM_Clamp, AM_Clamp, AM_Clamp>::GetRHI();
		}

		FGlobalShaderMap* GlobalShaderMap = GetGlobalShaderMap(InView.GetShaderPlatform());
		FCompositePassTransform2DShader::FParameters* Parameters = GraphBuilder.AllocParameters<FCompositePassTransform2DShader::FParameters>();
		Parameters->Input = GetScreenPassTextureInput(SampledInput, InputSampler);
		Parameters->SvPositionToOutputViewportUV = FScreenTransform::ChangeTextureBasisFromTo(
			FScreenPassTextureViewport(Output),
			FScreenTransform::ETextureBasis::TexelPosition,
			FScreenTransform::ETextureBasis::ViewportUV);
		// Map from the sampled texture, not the original input: the mip path copies the ViewRect into a tight
		// texture at the origin, so its ViewRect/Extent differ. Non-mip path aliases Input, so it's unchanged.
		Parameters->OutputViewportUVToInputTextureUV = FScreenTransform::ChangeTextureBasisFromTo(
			FScreenPassTextureViewport(SampledInput),
			FScreenTransform::ETextureBasis::ViewportUV,
			FScreenTransform::ETextureBasis::TextureUV);
		Parameters->ScaleUV = Transform.ScaleUV;
		Parameters->Translation = Transform.Translation;
		Parameters->RotationRadians = Transform.RotationRadians;
		Parameters->Pivot = Transform.Pivot;
		Parameters->AspectRatio = Transform.AspectRatio;
		Parameters->bCropToFrame = bCropToFrame ? 1u : 0u;
		Parameters->bInvertedAlpha = Metadata.bInvertedAlpha ? 1u : 0u;
		Parameters->CropInsets = CropInsets;
		Parameters->CropSoftnessPerSide = CropSoftnessPerSide;
		Parameters->CropFalloff = static_cast<uint32>(CropFalloff);

		// Bilinear-safe UV bounds (half-texel inset of the sampled ViewRect). The input is usually a sub-rect of
		// a pooled texture; the shader clamps to this so the edge tap can't bleed neighbouring texels (a 1px rim).
		const FScreenPassTextureViewportParameters InputViewportParams =
			GetScreenPassTextureViewportParameters(FScreenPassTextureViewport(SampledInput));
		Parameters->InputUVBilinearBounds = FVector4f(
			InputViewportParams.UVViewportBilinearMin.X, InputViewportParams.UVViewportBilinearMin.Y,
			InputViewportParams.UVViewportBilinearMax.X, InputViewportParams.UVViewportBilinearMax.Y);

		Parameters->RenderTargets[0] = Output.GetRenderTargetBinding();

		TShaderMapRef<FCompositePassTransform2DShader> PixelShader(GlobalShaderMap);
		FPixelShaderUtils::AddFullscreenPass(
			GraphBuilder,
			GlobalShaderMap,
			RDG_EVENT_NAME("Composite.Transform2D (%dx%d)", Output.ViewRect.Width(), Output.ViewRect.Height()),
			PixelShader,
			Parameters,
			Output.ViewRect
		);

		return UE::CompositeCore::FPassTexture{ MoveTemp(Output), Metadata };
	}
}

UCompositePassTransform2D::UCompositePassTransform2D(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
	, Translation(FVector2f::ZeroVector)
	, RotationAngle(0.0f)
	, ScaleMode(ECompositePassScaleMode::Automatic)
	, ContainerAspectRatio(16.0f, 9.0f)
	, ContentAspectRatio(16.0f, 9.0f)
	, bScaleSingleAxis(true)
	, UnpadPixels(FIntPoint::ZeroValue)
	, bEnableUniformManualScale(true)
	, UniformManualScale(1.0f)
	, ManualScale(1.0f, 1.0f)
	, bRemoveOverscan(false)
	, Pivot(0.5f, 0.5f)
	, bCropToFrame(true)
	, CropInsets(0.0f, 0.0f, 0.0f, 0.0f)
	, CropSoftnessPerSide(0.0f, 0.0f, 0.0f, 0.0f)
	, CropFalloff(ECompositeCropFalloff::Gaussian)
	, bMipFilter(true)
{
}

namespace
{
	// Clamp a manual scale's magnitude to [MinManualScale, MaxManualScale], preserving sign (negative = flip).
	// Shared by setters and scale calculation so direct property writes cannot collapse an axis to 0.
	float ClampSignedManualScale(float InValue)
	{
		const float Sign = (InValue < 0.0f) ? -1.0f : 1.0f;
		return Sign * FMath::Clamp(FMath::Abs(InValue),
			UCompositePassTransform2D::MinManualScale, UCompositePassTransform2D::MaxManualScale);
	}
}

void UCompositePassTransform2D::SetEnableUniformManualScale(bool InValue)
{
	bEnableUniformManualScale = InValue;
	UniformManualScale = GetUniformManualScale();
}

void UCompositePassTransform2D::SetUniformManualScale(float InValue)
{
	// Uniform editing controls magnitude; signs belong to the per-axis scale/flip controls. Normalize
	// direct writes first so zero axes cannot make the proxy uneditable or destabilize the ratio.
	SetManualScale(ManualScale);
	const float TargetMagnitude = FMath::Clamp(FMath::Abs(InValue), MinManualScale, MaxManualScale);
	const float Ratio = TargetMagnitude / GetUniformManualScale();
	SetManualScale(ManualScale * Ratio);
}

void UCompositePassTransform2D::SetManualScale(FVector2f InValue)
{
	ManualScale.X = ClampSignedManualScale(InValue.X);
	ManualScale.Y = ClampSignedManualScale(InValue.Y);
	UniformManualScale = GetUniformManualScale();
}

#if WITH_EDITOR
void UCompositePassTransform2D::PostEditChangeProperty(FPropertyChangedEvent& PropertyChangedEvent)
{
	// Use the member name so edits to ManualScale.X/Y also reach the shared setter.
	const FName PropertyName = PropertyChangedEvent.GetMemberPropertyName();
	if (PropertyName == GET_MEMBER_NAME_CHECKED(ThisClass, bEnableUniformManualScale))
	{
		SetEnableUniformManualScale(bEnableUniformManualScale);
	}
	else if (PropertyName == GET_MEMBER_NAME_CHECKED(ThisClass, UniformManualScale))
	{
		SetUniformManualScale(UniformManualScale);
	}
	else if (PropertyName == GET_MEMBER_NAME_CHECKED(ThisClass, ManualScale))
	{
		SetManualScale(ManualScale);
	}

	Super::PostEditChangeProperty(PropertyChangedEvent);
}
#endif

UCompositePassTransform2D::~UCompositePassTransform2D() = default;

UE::Composite::FTransform2D UCompositePassTransform2D::GetTransform() const
{
	return { Pivot, CalculateScale(), -FMath::DegreesToRadians(RotationAngle), Translation, CalculatePlateAspectRatio() };
}

FCompositeCorePassProxy* UCompositePassTransform2D::GetProxy(const UE::CompositeCore::FPassInputDecl& InputDecl, FCompositeTraversalContext& InContext, FSceneRenderingBulkObjectAllocator& InFrameAllocator) const
{
	using namespace UE::Composite::Private;

	FTransform2DPassProxy* Proxy = InFrameAllocator.Create<FTransform2DPassProxy>(FPassInputDeclArray{ InputDecl });
	Proxy->Transform = GetTransform();
	Proxy->bCropToFrame = bCropToFrame;
	Proxy->CropInsets = CropInsets;
	Proxy->CropSoftnessPerSide = CropSoftnessPerSide;
	Proxy->CropFalloff = CropFalloff;
	Proxy->bMipFilter = bMipFilter;

	return Proxy;
}

bool UCompositePassTransform2D::GetIsActive() const
{
	const bool bHasScale = !CalculateScale().Equals(FVector2f::One(), UE_SMALL_NUMBER);
	const bool bHasRotation = !FMath::IsNearlyZero(RotationAngle, UE_SMALL_NUMBER);
	const bool bHasTranslation = !Translation.IsNearlyZero(UE_SMALL_NUMBER);
	// Crop insets and feather are visible even with an identity transform (letterbox / soft vignette).
	const float MaxCropValue = FMath::Max(
		FMath::Max(FMath::Max(CropInsets.X, CropInsets.Y), FMath::Max(CropInsets.Z, CropInsets.W)),
		FMath::Max(FMath::Max(CropSoftnessPerSide.X, CropSoftnessPerSide.Y), FMath::Max(CropSoftnessPerSide.Z, CropSoftnessPerSide.W)));
	const bool bHasCropEffect = bCropToFrame && MaxCropValue > UE_SMALL_NUMBER;

	return GetIsEnabled()
		&& (ScaleMode != ECompositePassScaleMode::None || bRemoveOverscan || bHasRotation || bHasTranslation || bHasCropEffect)
		&& (bHasScale || bHasRotation || bHasTranslation || bHasCropEffect);
}

FVector2f UCompositePassTransform2D::CalculateScale() const
{
	ACompositeActor* CompositeActor = GetTypedOuter<ACompositeActor>();
	UCameraComponent* CameraComponent = nullptr;

	if (CompositeActor)
	{
		CameraComponent = CompositeActor->GetCameraComponent();
	}

	FVector2f ScaleUV = FVector2f::One();

	auto ApplyAspectRatioScaleFn = [this, &ScaleUV](float ContainerAR, float ContentAR)
		{
			if (ContainerAR > ContentAR)
			{
				const float Factor = (ContainerAR != 0.0f) ? ContentAR / ContainerAR : 0.0f;

				ScaleUV *= FVector2f(Factor, bScaleSingleAxis ? 1.0f : Factor);
			}
			else if (ContainerAR < ContentAR)
			{
				const float Factor = (ContentAR != 0.0f) ? ContainerAR / ContentAR : 0.0f;

				ScaleUV *= FVector2f(bScaleSingleAxis ? 1.0f : Factor, Factor);
			}
		};

	// Fetch plate texture dimensions (used by Automatic and Unpad modes).
	const FIntVector2 TextureSize = (ScaleMode == ECompositePassScaleMode::Automatic || ScaleMode == ECompositePassScaleMode::Unpad)
		? GetPlateTextureSize()
		: FIntVector2::ZeroValue;

	switch (ScaleMode)
	{
	case ECompositePassScaleMode::None:
		break;
	case ECompositePassScaleMode::Automatic:
	{
		if (TextureSize.X > 0 && TextureSize.Y > 0)
		{
			const float ContainerAR = FMath::SafeDivide(TextureSize.X, static_cast<float>(TextureSize.Y));
			const float ContentAR = CameraComponent ? CameraComponent->AspectRatio : ContainerAR;

			ApplyAspectRatioScaleFn(ContainerAR, ContentAR);
		}
	}
	break;
	case ECompositePassScaleMode::AspectRatio:
	{
		const float ContainerAR = FMath::SafeDivide(ContainerAspectRatio.X, ContainerAspectRatio.Y);
		const float ContentAR = FMath::SafeDivide(ContentAspectRatio.X, ContentAspectRatio.Y);

		ApplyAspectRatioScaleFn(ContainerAR, ContentAR);
	}
	break;
	case ECompositePassScaleMode::Unpad:
	{
		if (TextureSize.X > 2 * UnpadPixels.X && TextureSize.X > 0)
		{
			ScaleUV.X *= static_cast<float>(TextureSize.X - 2 * UnpadPixels.X) / TextureSize.X;
		}
		if (TextureSize.Y > 2 * UnpadPixels.Y && TextureSize.Y > 0)
		{
			ScaleUV.Y *= static_cast<float>(TextureSize.Y - 2 * UnpadPixels.Y) / TextureSize.Y;
		}
	}
	break;
	case ECompositePassScaleMode::Manual:
	{
		// ManualScale (per-axis) is the source of truth. bEnableUniformManualScale only governs how edits
		// are applied (uniformly vs per-axis); it never collapses the stored aspect to a square.
		// Guard direct property writes as well as setter-driven edits, without modifying animated values.
		ScaleUV.X /= ClampSignedManualScale(ManualScale.X);
		ScaleUV.Y /= ClampSignedManualScale(ManualScale.Y);
	}
	break;

	default:
		checkNoEntry();
		break;
	};

	if (bRemoveOverscan && CameraComponent && CameraComponent->bCropOverscan)
	{
		ScaleUV *= 1.0f + CameraComponent->Overscan;
	}

	return ScaleUV;
}

void UCompositePassTransform2D::EnsureManualScaleMode()
{
	if (ScaleMode == ECompositePassScaleMode::Manual)
	{
		return;
	}

	// Capture the current effective UV scale, switch to Manual at identity to read the residual
	// multiplier (e.g. overscan), then back out the ManualScale that reproduces the same on-screen
	// scale — so converting to Manual doesn't visibly change anything. Mirrors the gizmo's conversion.
	const FVector2f CurrentScaleUV = CalculateScale();
	ScaleMode = ECompositePassScaleMode::Manual;
	UniformManualScale = 1.0f;
	ManualScale = FVector2f::One();
	const FVector2f ResidualScaleUV = CalculateScale();

	ManualScale = FVector2f(
		FMath::Clamp(FMath::SafeDivide(ResidualScaleUV.X, CurrentScaleUV.X), MinManualScale, MaxManualScale),
		FMath::Clamp(FMath::SafeDivide(ResidualScaleUV.Y, CurrentScaleUV.Y), MinManualScale, MaxManualScale));
	UniformManualScale = GetUniformManualScale();
}

void UCompositePassTransform2D::FlipHorizontal()
{
	EnsureManualScaleMode();
	SetManualScale(FVector2f(-ManualScale.X, ManualScale.Y));
	// Uniform stays valid only while both axes share a sign; a single-axis flip usually breaks that.
	bEnableUniformManualScale = bEnableUniformManualScale && ((ManualScale.X < 0.0f) == (ManualScale.Y < 0.0f));
}

void UCompositePassTransform2D::FlipVertical()
{
	EnsureManualScaleMode();
	SetManualScale(FVector2f(ManualScale.X, -ManualScale.Y));
	// Uniform stays valid only while both axes share a sign; a single-axis flip usually breaks that.
	bEnableUniformManualScale = bEnableUniformManualScale && ((ManualScale.X < 0.0f) == (ManualScale.Y < 0.0f));
}

float UCompositePassTransform2D::CalculatePlateAspectRatio() const
{
	// Prefer the camera's display aspect, which already folds in the filmback sensor aspect and the
	// anamorphic squeeze (UCameraComponent::AspectRatio == SensorAspectRatio * SqueezeFactor). The raw
	// plate texture pixels don't account for non-square sensors or desqueeze, so using them would skew
	// the rotation correction — making the gizmo overlay and the cropped image diverge under rotation.
	if (const ACompositeActor* CompositeActor = GetTypedOuter<ACompositeActor>())
	{
		if (const UCameraComponent* CameraComponent = CompositeActor->GetCameraComponent())
		{
			if (CameraComponent->AspectRatio > 0.0f)
			{
				return CameraComponent->AspectRatio;
			}
		}
	}

	// Fallback: no camera available, use the plate texture's pixel aspect.
	const FIntVector2 TextureSize = GetPlateTextureSize();
	return (TextureSize.X > 0 && TextureSize.Y > 0)
		? static_cast<float>(TextureSize.X) / TextureSize.Y
		: 1.0f;
}

FIntVector2 UCompositePassTransform2D::GetPlateTextureSize() const
{
	if (const UCompositeLayerPlate* PlateLayer = GetTypedOuter<UCompositeLayerPlate>())
	{
		if (IsValid(PlateLayer->Texture))
		{
			if (const UMediaTexture* MediaTexture = Cast<UMediaTexture>(PlateLayer->Texture))
			{
				return FIntVector2(MediaTexture->GetWidth(), MediaTexture->GetHeight());
			}
			else if (const UTexture2D* Texture2D = Cast<UTexture2D>(PlateLayer->Texture))
			{
				return FIntVector2(Texture2D->GetSizeX(), Texture2D->GetSizeY());
			}
			else if (const UTexture2DDynamic* Texture2DDynamic = Cast<UTexture2DDynamic>(PlateLayer->Texture))
			{
				return FIntVector2(Texture2DDynamic->SizeX, Texture2DDynamic->SizeY);
			}
			else if (const UTextureRenderTarget2D* RenderTarget2D = Cast<UTextureRenderTarget2D>(PlateLayer->Texture))
			{
				return FIntVector2(RenderTarget2D->SizeX, RenderTarget2D->SizeY);
			}
		}
	}

	return FIntVector2::ZeroValue;
}
