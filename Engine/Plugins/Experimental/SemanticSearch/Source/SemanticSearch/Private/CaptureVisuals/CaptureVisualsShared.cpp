// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "CaptureVisualsShared.h"

#include "Components/DirectionalLightComponent.h"
#include "Components/ExponentialHeightFogComponent.h"
#include "Components/SkyAtmosphereComponent.h"
#include "Components/SkyLightComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/SkeletalMesh.h"
#include "Engine/StaticMesh.h"
#include "Engine/TextureCube.h"
#include "HAL/ConsoleManager.h"
#include "IImageWrapper.h"
#include "IImageWrapperModule.h"
#include "Editor.h"
#include "LevelEditorViewport.h"
#include "Materials/MaterialInterface.h"
#include "Modules/ModuleManager.h"

// ---------------------------------------------------------------------------
// Lighting CVars — let the orbit/anim preview scene be sweepable from the console
// without recompiles. Scales multiply each light's default intensity; 0 fully
// disables that component (the light is not even added to the scene).
// ---------------------------------------------------------------------------

static TAutoConsoleVariable<float> CVarSunScale(
	TEXT("SemanticSearch.CaptureVisuals.Lighting.SunScale"),
	1.0f,
	TEXT("Scale factor for the sun directional light intensity in the preview scene.\n")
	TEXT("Default 1.0 = baseline Intensity 4.0. Set 0 to disable the sun entirely."),
	ECVF_Default);

static TAutoConsoleVariable<float> CVarSkyLightScale(
	TEXT("SemanticSearch.CaptureVisuals.Lighting.SkyLightScale"),
	1.0f,
	TEXT("Scale factor for the SkyLight (cubemap-sourced) intensity.\n")
	TEXT("Default 1.0 = baseline Intensity 4.0. Set 0 to skip adding the SkyLight component."),
	ECVF_Default);

static TAutoConsoleVariable<float> CVarFillScale(
	TEXT("SemanticSearch.CaptureVisuals.Lighting.FillScale"),
	1.0f,
	TEXT("Scale factor for the four cross-fill directional lights.\n")
	TEXT("Default 1.0 = baseline Intensity 1.5 per fill. Set 0 to skip all fills."),
	ECVF_Default);

static TAutoConsoleVariable<float> CVarExposureBias(
	TEXT("SemanticSearch.CaptureVisuals.Capture.ExposureBias"),
	0.0f,
	TEXT("AutoExposureBias applied to the SceneCaptureComponent2D PostProcess.\n")
	TEXT("In histogram/auto mode: additive bias on top of the auto-computed exposure.\n")
	TEXT("In manual mode: the absolute exposure value (EV stops).\n")
	TEXT("Negative = darker, positive = brighter."),
	ECVF_Default);

static TAutoConsoleVariable<int32> CVarAutoExposureMethod(
	TEXT("SemanticSearch.CaptureVisuals.Capture.AutoExposureMethod"),
	0,  // AEM_Histogram — gives the best ASSET-RECOGNITION rendering. Manual mode
	    // looks "physically correct" but renders pure-metal assets (e.g. brass shells)
	    // as near-black silhouettes because their visible body relies on auto-exposure
	    // boost to lift the cubemap reflection out of shadow. Histogram is the
	    // empirically-better default for semantic-search captures.
	TEXT("Exposure method for the SceneCaptureComponent2D PostProcess.\n")
	TEXT("0 = Histogram (default): adapts to scene brightness — assets render bright\n")
	TEXT("    and recognizable; mixed-material assets may peg white on shiny surfaces.\n")
	TEXT("1 = Manual: ExposureBias is the absolute EV, predictable across assets but\n")
	TEXT("    pure-metal assets render dark. Pair with AutoExposureApplyPhysicalCameraExposure=0.\n")
	TEXT("2 = Basic: simple eye adaptation, no histogram."),
	ECVF_Default);

static TAutoConsoleVariable<int32> CVarSkySphereEnabled(
	TEXT("SemanticSearch.CaptureVisuals.Lighting.SkySphereEnabled"),
	0,
	TEXT("Whether to render a visible sky behind the asset (sphere mesh + SkyAtmosphere).\n")
	TEXT("0 (default) = near-black background, matches engine thumbnails and lets auto-\n")
	TEXT("exposure dedicate its budget to the mesh — best for asset-recognition captures.\n")
	TEXT("1 = enabled (blue sky + atmosphere), useful for scene-context previews."),
	ECVF_Default);

static TAutoConsoleVariable<float> CVarSunLightSourceAngle(
	TEXT("SemanticSearch.CaptureVisuals.Lighting.SunLightSourceAngle"),
	0.7357f,
	TEXT("LightSourceAngle (degrees) on the sun directional light. Default 0.7357\n")
	TEXT("matches a real solar disc — sharp specular point on polished metals.\n")
	TEXT("Increasing softens sun-driven highlights on shiny surfaces (e.g. gun barrels)."),
	ECVF_Default);

static TAutoConsoleVariable<float> CVarFillLightSourceAngle(
	TEXT("SemanticSearch.CaptureVisuals.Lighting.FillLightSourceAngle"),
	0.5f,
	TEXT("LightSourceAngle (degrees) on the four cross-fill directional lights.\n")
	TEXT("Larger values produce broader, softer specular highlights on shiny/metallic\n")
	TEXT("surfaces — the reflected hotspot spreads across the surface and reveals\n")
	TEXT("curvature instead of a chrome-like point reflection. Non-metals barely\n")
	TEXT("change (their specular is small and already broad). Default 0.5° matches\n")
	TEXT("a real solar disc; try 3–10 for noticeable softening."),
	ECVF_Default);

static TAutoConsoleVariable<float> CVarSpecularScale(
	TEXT("SemanticSearch.CaptureVisuals.Lighting.SpecularScale"),
	1.0f,
	TEXT("ULightComponent::SpecularScale applied to the sun and the four cross-fill\n")
	TEXT("directional lights. SkyLight cubemap reflections are unaffected (the API\n")
	TEXT("has no equivalent knob). Lower this when metallic materials show blown-out\n")
	TEXT("highlights from the direct lights that hide surface detail.\n")
	TEXT("Default 1.0 = baseline. 0.0 = no direct specular."),
	ECVF_Default);

// ---------------------------------------------------------------------------
// BitmapToPNG
// ---------------------------------------------------------------------------

bool BitmapToPNG(const TArray<FColor>& Pixels, FIntPoint Dimensions, TArray<uint8>& OutBytes)
{
	IImageWrapperModule& Module =
		FModuleManager::LoadModuleChecked<IImageWrapperModule>("ImageWrapper");
	TSharedPtr<IImageWrapper> Wrapper = Module.CreateImageWrapper(EImageFormat::PNG);
	if (Wrapper.IsValid() &&
		Wrapper->SetRaw(Pixels.GetData(), Pixels.Num() * sizeof(FColor),
			Dimensions.X, Dimensions.Y, ERGBFormat::BGRA, 8))
	{
		const TArray64<uint8>& Compressed = Wrapper->GetCompressed();
		OutBytes.Append(Compressed.GetData(), Compressed.Num());
		return true;
	}
	return false;
}

// ---------------------------------------------------------------------------
// FAssetPreviewScene
// ---------------------------------------------------------------------------

FAssetPreviewScene::FAssetPreviewScene(UStaticMesh* Mesh)
	: Scene(FPreviewScene::ConstructionValues()
		  .SetCreatePhysicsScene(false)
		  .SetTransactional(false))
{
	SetupLighting();
	UStaticMeshComponent* SMC = NewObject<UStaticMeshComponent>();
	SMC->SetStaticMesh(Mesh);
	// EditorPreview worlds lack Nanite's visibility-buffer infrastructure; force the regular
	// LOD rendering path so geometry normals and UVs are correct for SceneCapture2D.
	SMC->SetForceDisableNanite(true);
	Scene.AddComponent(SMC, FTransform::Identity);
	MeshComp = SMC;
}

FAssetPreviewScene::FAssetPreviewScene(USkeletalMesh* Mesh)
	: Scene(FPreviewScene::ConstructionValues()
		  .SetCreatePhysicsScene(false)
		  .SetTransactional(false))
{
	SetupLighting();
	USkeletalMeshComponent* SKC = NewObject<USkeletalMeshComponent>();
	SKC->SetSkeletalMesh(Mesh);
	Scene.AddComponent(SKC, FTransform::Identity);
	MeshComp = SKC;
}

void FAssetPreviewScene::UpdateForCamera(const FRotator& CamRot)
{
	if (SunLightComp)
		SunLightComp->SetWorldRotation(FRotator(-49.5f, CamRot.Yaw - 45.f, 0.f));
}

void FAssetPreviewScene::SetupLighting()
{
	// SkyDome: fixed sun + physically-derived sky ambient + sky sphere + height fog.
	// Disable the built-in FPreviewScene key light — the sun replaces it.
	Scene.SetLightBrightness(0.f);

	// Read lighting scales at scene-construction time (one read = consistent values for
	// all components added below). Each scale of 0 means "don't add this light at all".
	const float SunScale     = CVarSunScale.GetValueOnGameThread();
	const float SkyScale     = CVarSkyLightScale.GetValueOnGameThread();
	const float FillScale    = CVarFillScale.GetValueOnGameThread();
	const float SpecScale    = CVarSpecularScale.GetValueOnGameThread();
	const float FillAngle    = CVarFillLightSourceAngle.GetValueOnGameThread();
	const float SunAngle     = CVarSunLightSourceAngle.GetValueOnGameThread();

	// Sun — movable so UpdateForCamera can track camera yaw while keeping elevation fixed.
	if (SunScale > 0.f)
	{
		UDirectionalLightComponent* Sun = NewObject<UDirectionalLightComponent>();
		Sun->Intensity        = 4.0f * SunScale;
		Sun->bUseTemperature  = true;
		Sun->LightSourceAngle = SunAngle;
		Sun->SpecularScale    = SpecScale;
		Sun->Mobility         = EComponentMobility::Movable;
		Scene.AddComponent(Sun, FTransform(FRotator(-49.5f, -10.3f, 112.4f)));
		SunLightComp = Sun;
	}

	// Cross-fills — three shadowless directional lights at 90° yaw increments perpendicular
	// to the sun. The SkyLight's SH probe needs a game tick to bake the cubemap into ambient
	// coefficients, which never fires before SceneCapture2D shots, so faces turned away from
	// the sun would render near-black. These directional fills are deterministic, cheap, and
	// guarantee every face the orbit camera can see receives ambient regardless of viewing
	// angle. Cool tone mimics sky bounce.
	if (FillScale > 0.f)
	{
		auto AddFill = [&](float Pitch, float Yaw, float Intensity)
		{
			UDirectionalLightComponent* Fill = NewObject<UDirectionalLightComponent>();
			Fill->Intensity        = Intensity * FillScale;
			Fill->bUseTemperature  = false;
			Fill->LightColor       = FColor(220, 230, 255);
			Fill->CastShadows      = false;
			Fill->SpecularScale    = SpecScale;
			Fill->LightSourceAngle = FillAngle;
			Fill->Mobility         = EComponentMobility::Movable;
			Scene.AddComponent(Fill, FTransform(FRotator(Pitch, Yaw, 0.f)));
		};
		AddFill(-30.f,  80.f, 1.5f);
		AddFill(-30.f, 170.f, 1.5f);
		AddFill(-30.f, 260.f, 1.5f);
		AddFill( 60.f,   0.f, 1.5f); // Top-down fill so undersides also lift off pure black.
	}

	// Atmosphere — planet surface at component origin so sky colours match a ground-level
	// observation point rather than deep space. Gated on SkySphereEnabled because the
	// atmosphere itself paints the blue sky regardless of the sphere mesh; without this
	// gate, setting SkySphereEnabled=0 still leaves a bright atmospheric background.
	if (CVarSkySphereEnabled.GetValueOnGameThread() != 0)
	{
		USkyAtmosphereComponent* Atm = NewObject<USkyAtmosphereComponent>();
		Atm->TransformMode = ESkyAtmosphereTransformMode::PlanetTopAtComponentTransform;
		Scene.AddComponent(Atm, FTransform(FRotator::ZeroRotator, FVector(0.f, 0.f, -6000.f)));
	}

	// Sky light — uses a baked daylight cubemap as the ambient source instead of capturing
	// the live scene. SLS_CapturedScene requires the sky to be rendered at least once before
	// the cubemap is populated, but SceneCapture2D shots fire before any viewport render has
	// ticked the sky light, so an unprimed captured cubemap stays black and contributes no
	// ambient. SLS_SpecifiedCubemap with a fixed daylight HDR gives reliable, immediate
	// ambient fill on every capture frame — including faces turned away from the sun.
	if (SkyScale > 0.f)
	{
		USkyLightComponent* Sky = NewObject<USkyLightComponent>();
		Sky->bRealTimeCapture        = false;
		Sky->SourceType              = ESkyLightSourceType::SLS_SpecifiedCubemap;
		if (UTextureCube* AmbientCubemap = LoadObject<UTextureCube>(
				nullptr, TEXT("/Engine/MapTemplates/Sky/DaylightAmbientCubemap")))
		{
			Sky->Cubemap = AmbientCubemap;
		}
		else
		{
			UE_LOG(LogSemanticSearchCapture, Warning,
				TEXT("[CaptureVisuals] DaylightAmbientCubemap not found — SkyLight will contribute zero ambient."));
		}
		Sky->Intensity               = 4.0f * SkyScale;
		Sky->bLowerHemisphereIsBlack = false;
		Sky->Mobility                = EComponentMobility::Movable;
		Scene.AddComponent(Sky, FTransform(FRotator::ZeroRotator, FVector(0.f, 0.f, 600.f)));
		// Force the assigned cubemap to be processed into the SH probe immediately. Without this
		// the SkyLight reports zero/near-zero ambient because UE never gets a chance to bake the
		// cubemap (no game tick fires before our SceneCapture2D shots).
		Sky->SetCaptureIsDirty();
		Sky->RecaptureSky();
	}

	// Sky sphere — provides the visible sky background colour behind the asset.
	// Skipped when SkySphereEnabled=0 so the background is near-black and the camera's
	// auto-exposure gives its full budget to the mesh (matches the editor thumbnail look).
	// bRenderCustomDepth=false is required: the sky sphere must never enter the
	// PPM_FocusMask stencil pass used by shot scoring.
	if (CVarSkySphereEnabled.GetValueOnGameThread() != 0)
	{
		UStaticMeshComponent* SkySphere = NewObject<UStaticMeshComponent>();
		if (UStaticMesh* SkySM = LoadObject<UStaticMesh>(
				nullptr, TEXT("/Engine/EngineSky/SM_SkySphere")))
		{
			SkySphere->SetStaticMesh(SkySM);
		}
		else
		{
			UE_LOG(LogSemanticSearchCapture, Warning,
				TEXT("[CaptureVisuals] SM_SkySphere not found — sky dome will render without geometry."));
		}
		if (UMaterialInterface* SkyMat = LoadObject<UMaterialInterface>(
				nullptr, TEXT("/Engine/EngineSky/M_SimpleSkyDome")))
		{
			SkySphere->SetMaterial(0, SkyMat);
		}
		else
		{
			UE_LOG(LogSemanticSearchCapture, Warning,
				TEXT("[CaptureVisuals] M_SimpleSkyDome not found — sky dome will render without material."));
		}
		SkySphere->SetWorldScale3D(FVector(400.f));
		SkySphere->bVisibleInRayTracing = false;
		SkySphere->SetRenderCustomDepth(false);
		Scene.AddComponent(SkySphere, FTransform::Identity);
	}

	// Height fog — adds atmospheric depth haze to the background.
	UExponentialHeightFogComponent* Fog = NewObject<UExponentialHeightFogComponent>();
	Fog->FogDensity = 0.0436f;
	Scene.AddComponent(Fog, FTransform(FRotator::ZeroRotator, FVector(0.f, 0.f, -6850.f)));
}

// ---------------------------------------------------------------------------
// SpawnCaptureActor
// ---------------------------------------------------------------------------

FCaptureActorSetup SpawnCaptureActor(
	UWorld* World, int32 W, int32 H, float FOV, bool bDisableShadows, float /*ExposureBiasParam*/)
{
	// Always read the live CVar so the orbit/anim/POV paths share a single tunable.
	// The legacy parameter is kept for ABI but ignored.
	const float ExposureBias = CVarExposureBias.GetValueOnGameThread();

	FActorSpawnParameters SpawnP;
	SpawnP.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	ASceneCapture2D* Actor = World->SpawnActor<ASceneCapture2D>(
		ASceneCapture2D::StaticClass(), FTransform::Identity, SpawnP);
	if (!Actor) return {};
	Actor->SetIsTemporarilyHiddenInEditor(true);

	UTextureRenderTarget2D* RT = NewObject<UTextureRenderTarget2D>(Actor);
	RT->TargetGamma = 2.2f;
	RT->InitCustomFormat(W, H, PF_B8G8R8A8, false);
	RT->UpdateResourceImmediate();

	USceneCaptureComponent2D* Comp		= Actor->GetCaptureComponent2D();
	Comp->TextureTarget					= RT;
	Comp->FOVAngle						= FOV;
	Comp->CaptureSource					= ESceneCaptureSource::SCS_FinalColorLDR;
	Comp->bCaptureEveryFrame			= false;
	Comp->bCaptureOnMovement			= false;
	Comp->bAlwaysPersistRenderingState	= true;

	const UWorld* EditorWorld = GEditor ? GEditor->GetEditorWorldContext().World() : nullptr;
	if (GCurrentLevelEditingViewportClient && World == EditorWorld)
		Comp->ShowFlags = GCurrentLevelEditingViewportClient->EngineShowFlags;
	else
		Comp->ShowFlags = FEngineShowFlags(ESFIM_Game);
	Comp->ShowFlags.SetPathTracing(false);
	Comp->ShowFlags.SetEditor(false);
	Comp->ShowFlags.SetMotionBlur(false);
	Comp->ShowFlags.SetPostProcessing(true);
	Comp->ShowFlags.SetTonemapper(true);
	Comp->ShowFlags.SetToneCurve(true);
	if (bDisableShadows) Comp->ShowFlags.SetDynamicShadows(false);

	const IConsoleVariable* GIMethodCV =
		IConsoleManager::Get().FindConsoleVariable(TEXT("r.DynamicGlobalIlluminationMethod"));
	const IConsoleVariable* ReflMethodCV =
		IConsoleManager::Get().FindConsoleVariable(TEXT("r.ReflectionMethod"));
	if (GIMethodCV &&
		GIMethodCV->GetInt() == static_cast<int32>(EDynamicGlobalIlluminationMethod::Lumen))
	{
		Comp->PostProcessSettings.bOverride_DynamicGlobalIlluminationMethod = true;
		Comp->PostProcessSettings.DynamicGlobalIlluminationMethod =
			EDynamicGlobalIlluminationMethod::Lumen;
	}
	if (ReflMethodCV && ReflMethodCV->GetInt() == static_cast<int32>(EReflectionMethod::Lumen))
	{
		Comp->PostProcessSettings.bOverride_ReflectionMethod = true;
		Comp->PostProcessSettings.ReflectionMethod = EReflectionMethod::Lumen;
	}

	// Exposure: the new Manual default and the live ExposureBias / AutoExposureMethod
	// CVars apply ONLY to the asset-preview path (FAssetPreviewScene world). In-level
	// actor captures share this same SpawnCaptureActor function but need to adapt to
	// whatever lighting exists in the live level — they keep Histogram auto and the
	// previous "instant convergence + neutral bias" defaults.
	const bool bIsPreviewSceneWorld = (World != EditorWorld);
	Comp->PostProcessSettings.bOverride_AutoExposureMethod    = true;
	Comp->PostProcessSettings.bOverride_AutoExposureSpeedUp   = true;
	Comp->PostProcessSettings.AutoExposureSpeedUp             = 100.0f;
	Comp->PostProcessSettings.bOverride_AutoExposureSpeedDown = true;
	Comp->PostProcessSettings.AutoExposureSpeedDown           = 100.0f;
	Comp->PostProcessSettings.bOverride_AutoExposureBias      = true;
	if (bIsPreviewSceneWorld)
	{
		const int32 ExposureMethod = CVarAutoExposureMethod.GetValueOnGameThread();
		const EAutoExposureMethod MethodEnum =
			(ExposureMethod == 0) ? EAutoExposureMethod::AEM_Histogram :
			(ExposureMethod == 2) ? EAutoExposureMethod::AEM_Basic     :
			                        EAutoExposureMethod::AEM_Manual;
		Comp->PostProcessSettings.AutoExposureMethod = MethodEnum;
		Comp->PostProcessSettings.AutoExposureBias   = ExposureBias;
		// Disable physical camera exposure only for Manual mode, where the user
		// expects ExposureBias to be the authoritative absolute EV. Auto modes
		// (Histogram/Basic) keep the engine default so histogram-driven boost
		// behaves identically to the pre-Manual-CVar baseline.
		if (MethodEnum == EAutoExposureMethod::AEM_Manual)
		{
			Comp->PostProcessSettings.bOverride_AutoExposureApplyPhysicalCameraExposure = true;
			Comp->PostProcessSettings.AutoExposureApplyPhysicalCameraExposure = 0;
		}
	}
	else
	{
		// In-level actor path — preserve historical behavior so existing actor-capture
		// tools/tests aren't affected by the asset-preview tuning.
		Comp->PostProcessSettings.AutoExposureMethod = EAutoExposureMethod::AEM_Histogram;
		Comp->PostProcessSettings.AutoExposureBias   = 0.0f;
	}
	Comp->PostProcessBlendWeight = 1.0f;

	return { Actor, RT, Comp };
}

// ---------------------------------------------------------------------------
// ComputeCameraForBox
// Perspective-correct camera placement from a set of axis-aligned boxes.
// Shared between FOrbitCaptureState and FAnimCapturePreviewState.
// ---------------------------------------------------------------------------

FCamSettings ComputeCameraForBox(
	const TArray<FBox>& PrimBoxes,
	const FVector&      TargetPos,
	float               FovDeg,
	float               Padding,
	float               PitchDeg,
	float               YawDeg)
{
	const FRotator CamRot = FRotator(-PitchDeg, YawDeg, 0.f);
	const FRotationMatrix RotMat(CamRot);
	const FVector Forward = RotMat.GetScaledAxis(EAxis::X);
	const FVector Right   = RotMat.GetScaledAxis(EAxis::Y);
	const FVector Up      = RotMat.GetScaledAxis(EAxis::Z);

	float MinU = MAX_flt, MaxU = -MAX_flt;
	float MinV = MAX_flt, MaxV = -MAX_flt;
	for (const FBox& Box : PrimBoxes)
	{
		const FVector Corners[8] = {
			{Box.Min.X,Box.Min.Y,Box.Min.Z},{Box.Max.X,Box.Min.Y,Box.Min.Z},
			{Box.Min.X,Box.Max.Y,Box.Min.Z},{Box.Max.X,Box.Max.Y,Box.Min.Z},
			{Box.Min.X,Box.Min.Y,Box.Max.Z},{Box.Max.X,Box.Min.Y,Box.Max.Z},
			{Box.Min.X,Box.Max.Y,Box.Max.Z},{Box.Max.X,Box.Max.Y,Box.Max.Z},
		};
		for (const FVector& C : Corners)
		{
			const FVector Off = C - TargetPos;
			MinU = FMath::Min(MinU, FVector::DotProduct(Off, Right));
			MaxU = FMath::Max(MaxU, FVector::DotProduct(Off, Right));
			MinV = FMath::Min(MinV, FVector::DotProduct(Off, Up));
			MaxV = FMath::Max(MaxV, FVector::DotProduct(Off, Up));
		}
	}
	if (MinU > MaxU) { MinU = -50.f; MaxU = 50.f; MinV = -50.f; MaxV = 50.f; }

	const float UOffset      = (MinU + MaxU) * 0.5f;
	const float VOffset      = (MinV + MaxV) * 0.5f;
	const FVector ShotCenter = TargetPos + UOffset * Right + VOffset * Up;

	const float FovHalfRad = FMath::DegreesToRadians(FovDeg * 0.5f);
	const float TanHalf    = FMath::Tan(FovHalfRad);
	float MaxRequired = 1.f;
	for (const FBox& Box : PrimBoxes)
	{
		const FVector Corners[8] = {
			{Box.Min.X,Box.Min.Y,Box.Min.Z},{Box.Max.X,Box.Min.Y,Box.Min.Z},
			{Box.Min.X,Box.Max.Y,Box.Min.Z},{Box.Max.X,Box.Max.Y,Box.Min.Z},
			{Box.Min.X,Box.Min.Y,Box.Max.Z},{Box.Max.X,Box.Min.Y,Box.Max.Z},
			{Box.Min.X,Box.Max.Y,Box.Max.Z},{Box.Max.X,Box.Max.Y,Box.Max.Z},
		};
		for (const FVector& C : Corners)
		{
			const FVector Off = C - ShotCenter;
			const float Uc   = FMath::Abs(FVector::DotProduct(Off, Right));
			const float Vc   = FMath::Abs(FVector::DotProduct(Off, Up));
			const float Cf   = FVector::DotProduct(Off, Forward);
			MaxRequired = FMath::Max(MaxRequired, FMath::Max(Uc, Vc) / TanHalf - Cf);
		}
	}
	const float ShotDist = MaxRequired / (1.f - 2.f * Padding);

	return { ShotCenter - Forward * ShotDist, CamRot, ShotDist };
}

// ---------------------------------------------------------------------------
// FinishAssetReadyForPreview
// ---------------------------------------------------------------------------

void FinishAssetReadyForPreview(UObject* Asset)
{
	if (UStaticMesh* SM = Cast<UStaticMesh>(Asset))
		SM->WaitForPendingInitOrStreaming();
	else if (USkeletalMesh* SKM = Cast<USkeletalMesh>(Asset))
		SKM->WaitForPendingInitOrStreaming();
}
