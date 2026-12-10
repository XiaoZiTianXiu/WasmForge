// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Render/Features/Bloom/DisplayClusterBloom.h"
#include "Render/PostProcess/DisplayClusterBloomMap.h"

#include "Render/Viewport/DisplayClusterViewport.h"
#include "Render/Viewport/DisplayClusterViewportManager.h"
#include "Render/Viewport/DisplayClusterViewportManagerProxy.h"
#include "Render/Viewport/Configuration/DisplayClusterViewportConfiguration.h"
#include "Render/Viewport/Containers/DisplayClusterViewport_Context.h"
#include "Render/Viewport/IDisplayClusterViewportManager.h"
#include "Components/DisplayClusterCameraComponent.h"
#include "Components/DisplayClusterICVFXCameraComponent.h"
#include "DisplayClusterConfigurationTypes.h"
#include "DisplayClusterConfigurationTypes_ICVFX.h"
#include "DisplayClusterEnums.h"
#include "DisplayClusterRootActor.h"
#include "IDisplayCluster.h"
#include "Misc/DisplayClusterLog.h"

#include "IDisplayClusterShaders.h"
#include "ShaderParameters/DisplayClusterShaderParameters_Bloom.h"

#include "ActorLayerUtilities.h"
#include "Camera/CameraTypes.h"
#include "CineCameraComponent.h"
#include "Components/SceneCaptureComponentCube.h"
#include "Engine/Scene.h"
#include "Engine/SceneCaptureCube.h"
#include "Engine/TextureRenderTargetCube.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/Actor.h"
#include "HAL/IConsoleManager.h"
#include "HAL/PlatformTime.h"
#include "Math/QuatRotationTranslationMatrix.h"
#include "Misc/ScopeLock.h"
#include "PostProcess/PostProcessMaterialInputs.h"
#include "RenderGraphBuilder.h"
#include "RenderGraphUtils.h"
#include "RenderingThread.h"
#include "SceneView.h"
#include "ScreenPass.h"
#include "TextureResource.h"

namespace UE::DisplayCluster::Bloom::Private
{
	// Frames this node's own map is kept after the last view that read it, so a preview that renders its viewports a few
	// at a time does not respawn the capture. A camera's map is forgotten as long after its inner frustum last rendered.
	static constexpr uint64 LocalMapIdleFramesBeforeRelease = 300;

	// How long a node set to receive a map waits for one before it logs that none has arrived.
	static constexpr double MissingMapSecondsBeforeWarning = 5.0;

	// How far, in cm, a viewport may render from its map's eye and still get this bloom, and how far a camera's eye may be
	// from the ViewPoint's for its inner frustum to read the ViewPoint's map.
	static constexpr double MaxEyeDistance = 1.0;

	/** Whether post-process settings keep every lighting component of the path tracer, as the maps' captures do. */
	static bool IncludesAllPathTracingLightingComponents(const FPostProcessSettings& InSettings)
	{
		return InSettings.PathTracingIncludeEmissive && InSettings.PathTracingIncludeDiffuse && InSettings.PathTracingIncludeIndirectDiffuse
			&& InSettings.PathTracingIncludeSpecular && InSettings.PathTracingIncludeIndirectSpecular
			&& InSettings.PathTracingIncludeVolume && InSettings.PathTracingIncludeIndirectVolume;
	}

	/** Radical inverse of the index in the base: a low-discrepancy sequence in [0, 1). */
	static float Halton(uint32 Index, const uint32 Base)
	{
		float Result = 0.f;
		float Fraction = 1.f / static_cast<float>(Base);
		while (Index > 0)
		{
			Result += static_cast<float>(Index % Base) * Fraction;
			Index /= Base;
			Fraction /= static_cast<float>(Base);
		}
		return Result;
	}

	static ASceneCaptureCube* SpawnCapture(UWorld& InWorld, ULevel* InLevel)
	{
		FActorSpawnParameters SpawnParameters;
		SpawnParameters.ObjectFlags = RF_Transient;
		SpawnParameters.OverrideLevel = InLevel;
#if WITH_EDITOR
		SpawnParameters.bHideFromSceneOutliner = true;
		SpawnParameters.bCreateActorPackage = false;
#endif
		ASceneCaptureCube* Capture = InWorld.SpawnActor<ASceneCaptureCube>(FVector::ZeroVector, FRotator::ZeroRotator, SpawnParameters);
		if (!Capture)
		{
			return nullptr;
		}

		USceneCaptureComponentCube* Component = Capture->GetCaptureComponentCube();
		Component->TextureTarget = NewObject<UTextureRenderTargetCube>(Capture);
		Component->CaptureSource = SCS_SceneColorHDR;
		Component->bCaptureEveryFrame = false;
		Component->bCaptureOnMovement = false;

		// The faces follow the actor's rotation, which carries the anti-aliasing jitter.
		Component->bCaptureRotation = true;

		// Lumen keeps its history in the capture's rendering state from one capture to the next, and traces with hardware
		// ray tracing when the project has it, as in the views.
		Component->bAlwaysPersistRenderingState = true;
		Component->bUseRayTracingIfEnabled = true;

		return Capture;
	}

	/**
	 * Lights the capture as the views that read the map are lit by default: with Lumen global illumination and reflections
	 * when the project uses them, which a scene capture otherwise turns off. Screen-space methods stay off, as they do not
	 * cross the cube's faces. A post-process volume that changes the methods changes them for the views only.
	 */
	static void UpdateLightingMethods(USceneCaptureComponentCube& InOutComponent)
	{
		static const TConsoleVariableData<int32>* const DynamicGlobalIlluminationMethod = IConsoleManager::Get().FindTConsoleVariableDataInt(TEXT("r.DynamicGlobalIlluminationMethod"));
		static const TConsoleVariableData<int32>* const ReflectionMethod = IConsoleManager::Get().FindTConsoleVariableDataInt(TEXT("r.ReflectionMethod"));

		const bool bLumenGlobalIllumination = DynamicGlobalIlluminationMethod
			&& DynamicGlobalIlluminationMethod->GetValueOnGameThread() == static_cast<int32>(EDynamicGlobalIlluminationMethod::Lumen);
		const bool bLumenReflections = ReflectionMethod
			&& ReflectionMethod->GetValueOnGameThread() == static_cast<int32>(EReflectionMethod::Lumen);

		FPostProcessSettings& Settings = InOutComponent.PostProcessSettings;
		Settings.bOverride_DynamicGlobalIlluminationMethod = true;
		Settings.DynamicGlobalIlluminationMethod = bLumenGlobalIllumination ? EDynamicGlobalIlluminationMethod::Lumen : EDynamicGlobalIlluminationMethod::None;
		Settings.bOverride_ReflectionMethod = true;
		Settings.ReflectionMethod = bLumenReflections ? EReflectionMethod::Lumen : EReflectionMethod::None;
	}

	/** Adds the actors of a visibility list that are in the world: its actor references and the actors on its layers. */
	static void AddVisibilityListActors(UWorld& InWorld, const FDisplayClusterConfigurationICVFX_VisibilityList& InList, TArray<TObjectPtr<AActor>>& InOutActors)
	{
		for (const TArray<TSoftObjectPtr<AActor>>* ActorRefs : { &InList.Actors, &InList.AutoAddedActors })
		{
			for (const TSoftObjectPtr<AActor>& ActorRef : *ActorRefs)
			{
				AActor* Actor = ActorRef.Get();
				if (Actor && Actor->GetWorld() == &InWorld)
				{
					InOutActors.Add(Actor);
				}
			}
		}

		if (InList.ActorLayers.IsEmpty())
		{
			return;
		}

		for (AActor* Actor : FActorRange(&InWorld))
		{
			const bool bOnLayer = Actor && InList.ActorLayers.ContainsByPredicate([Actor](const FActorLayer& Layer)
				{
					return !Layer.Name.IsNone() && Actor->Layers.Contains(Layer.Name);
				});
			if (bOnLayer)
			{
				InOutActors.Add(Actor);
			}
		}
	}

	/** Whether a visibility list may name an actor: an actor reference that resolves, or a layer, which is not looked through. */
	static bool MayListActors(const FDisplayClusterConfigurationICVFX_VisibilityList& InList)
	{
		const auto IsResolved = [](const TSoftObjectPtr<AActor>& ActorRef) { return ActorRef.Get() != nullptr; };
		return InList.Actors.ContainsByPredicate(IsResolved) || InList.AutoAddedActors.ContainsByPredicate(IsResolved)
			|| InList.ActorLayers.ContainsByPredicate([](const FActorLayer& Layer) { return !Layer.Name.IsNone(); });
	}

	/**
	 * Hides from the capture what the views reading the map do not render, as nDisplay's hide lists do: every nDisplay
	 * root actor (the walls show last frame's tonemapped output), the Stage Settings Hide List, light cards and chromakey
	 * cards, then the Outer Viewport Hide List for the ViewPoint's map or the camera's hide list for a camera's map.
	 * Refreshed every capture, so root actors and list entries added later are hidden too.
	 */
	static void UpdateHiddenActors(UWorld& InWorld, const ADisplayClusterRootActor& InRootActor, const UDisplayClusterICVFXCameraComponent* InCamera, USceneCaptureComponentCube& InOutComponent)
	{
		TArray<TObjectPtr<AActor>>& HiddenActors = InOutComponent.HiddenActors;
		HiddenActors.Reset();
		for (TActorIterator<ADisplayClusterRootActor> It(&InWorld); It; ++It)
		{
			HiddenActors.Add(*It);
		}

		const UDisplayClusterConfigurationData* ConfigData = InRootActor.GetConfigData();
		if (!ConfigData)
		{
			return;
		}

		const FDisplayClusterConfigurationICVFX_StageSettings& StageSettings = ConfigData->StageSettings;
		AddVisibilityListActors(InWorld, StageSettings.HideList, HiddenActors);
		AddVisibilityListActors(InWorld, StageSettings.Lightcard.ShowOnlyList, HiddenActors);
		AddVisibilityListActors(InWorld, InCamera ? InCamera->GetCameraSettingsICVFX().CameraHideList : StageSettings.OuterViewportHideList, HiddenActors);

		TInlineComponentArray<UDisplayClusterICVFXCameraComponent*> Cameras(&InRootActor);
		for (const UDisplayClusterICVFXCameraComponent* Camera : Cameras)
		{
			if (const FDisplayClusterConfigurationICVFX_ChromakeyRenderSettings* ChromakeyRenderSettings = Camera ? Camera->GetCameraSettingsICVFX().Chromakey.GetChromakeyRenderSettings(StageSettings) : nullptr)
			{
				AddVisibilityListActors(InWorld, ChromakeyRenderSettings->ShowOnlyList, HiddenActors);
			}
		}
	}
}

UDisplayClusterCameraComponent* UE::DisplayCluster::Bloom::FindMapViewPoint(const ADisplayClusterRootActor& InRootActor, const FString& InViewPointId)
{
	return InViewPointId.IsEmpty() ? InRootActor.GetDefaultCamera() : InRootActor.GetComponentByName<UDisplayClusterCameraComponent>(InViewPointId);
}

void UE::DisplayCluster::Bloom::GetMapView(const ADisplayClusterRootActor& InRootActor, const UDisplayClusterCameraComponent& InViewPoint, FMinimalViewInfo& OutViewInfo)
{
	OutViewInfo = FMinimalViewInfo();
	if (const IDisplayClusterViewportManager* ViewportManager = InRootActor.GetViewportManager())
	{
		InViewPoint.GetDesiredView(ViewportManager->GetConfiguration(), OutViewInfo);
	}
	else
	{
		OutViewInfo.Location = InViewPoint.GetComponentLocation();
		OutViewInfo.Rotation = InViewPoint.GetComponentRotation();
	}

	// As in FDisplayClusterViewport::SetupViewPoint: nDisplay uses its own overscan.
	OutViewInfo.ClearOverscan();
}

bool UE::DisplayCluster::Bloom::GetCameraMapView(UDisplayClusterICVFXCameraComponent& InCamera, FMinimalViewInfo& OutViewInfo)
{
	OutViewInfo = FMinimalViewInfo();
	UCineCameraComponent* CineCamera = InCamera.GetActualCineCameraComponent();
	if (!CineCamera)
	{
		return false;
	}

	CineCamera->GetCameraView(0.f, OutViewInfo);
	OutViewInfo.ClearOverscan();

	// As the inner frustum's camera projection does.
	OutViewInfo.Location += InCamera.GetCameraSettingsICVFX().FrustumOffset;
	return true;
}

bool UE::DisplayCluster::Bloom::NeedsCameraMap(const ADisplayClusterRootActor& InRootActor, UDisplayClusterICVFXCameraComponent& InCamera)
{
	using namespace UE::DisplayCluster::Bloom::Private;

	const UDisplayClusterConfigurationData* ConfigData = InRootActor.GetConfigData();
	const UDisplayClusterCameraComponent* ViewPoint = ConfigData ? FindMapViewPoint(InRootActor, ConfigData->StageSettings.BloomSettings.ViewPoint) : nullptr;
	if (!ViewPoint)
	{
		return true;
	}

	// The two maps hide the same actors only when neither the outer viewports nor the camera hide any of their own.
	if (MayListActors(ConfigData->StageSettings.OuterViewportHideList) || MayListActors(InCamera.GetCameraSettingsICVFX().CameraHideList))
	{
		return true;
	}

	FMinimalViewInfo ViewPointView;
	GetMapView(InRootActor, *ViewPoint, ViewPointView);
	FMinimalViewInfo CameraView;
	return !GetCameraMapView(InCamera, CameraView) || FVector::Dist(CameraView.Location, ViewPointView.Location) > MaxEyeDistance;
}

bool UE::DisplayCluster::Bloom::IsCameraMapSent(const ADisplayClusterRootActor& InRootActor, UDisplayClusterICVFXCameraComponent& InCamera)
{
	const UDisplayClusterConfigurationData* ConfigData = InRootActor.GetConfigData();
	if (!ConfigData || !ConfigData->StageSettings.BloomSettings.bEnabled || !ConfigData->StageSettings.BloomSettings.bInnerFrustum)
	{
		return false;
	}

	return InCamera.GetCameraSettingsICVFX().bEnable && InRootActor.IsInnerFrustumEnabled(InCamera.GetCameraUniqueId()) && NeedsCameraMap(InRootActor, InCamera);
}

bool UE::DisplayCluster::Bloom::FMapRenderer::RenderCapture_GameThread(ADisplayClusterRootActor& InRootActor, const FString& InViewPointId, int32 InCaptureSize, int32 InTemporalFrames, FMapCaptureFrame& OutFrame)
{
	if (LastFrame.FrameNumber == GFrameCounter && LastFrame.CaptureResource && Capture.IsValid())
	{
		OutFrame = LastFrame;
		return true;
	}

	UDisplayClusterCameraComponent* ViewPoint = FindMapViewPoint(InRootActor, InViewPointId);
	if (!ViewPoint)
	{
		return false;
	}

	FMinimalViewInfo MapView;
	GetMapView(InRootActor, *ViewPoint, MapView);
	return RenderCaptureAt_GameThread(InRootActor, InViewPointId, MapView.Location, nullptr, InCaptureSize, InTemporalFrames, OutFrame);
}

bool UE::DisplayCluster::Bloom::FMapRenderer::RenderCameraCapture_GameThread(ADisplayClusterRootActor& InRootActor, UDisplayClusterICVFXCameraComponent& InCamera, int32 InCaptureSize, int32 InTemporalFrames, FMapCaptureFrame& OutFrame)
{
	if (LastFrame.FrameNumber == GFrameCounter && LastFrame.CaptureResource && Capture.IsValid())
	{
		OutFrame = LastFrame;
		return true;
	}

	FMinimalViewInfo CameraView;
	if (!GetCameraMapView(InCamera, CameraView))
	{
		return false;
	}

	return RenderCaptureAt_GameThread(InRootActor, InCamera.GetCameraUniqueId(), CameraView.Location, &InCamera, InCaptureSize, InTemporalFrames, OutFrame);
}

bool UE::DisplayCluster::Bloom::FMapRenderer::RenderCaptureAt_GameThread(ADisplayClusterRootActor& InRootActor, const FString& InEyeId, const FVector& InEyeLocation, const UDisplayClusterICVFXCameraComponent* InCamera, int32 InCaptureSize, int32 InTemporalFrames, FMapCaptureFrame& OutFrame)
{
	using namespace UE::DisplayCluster::Bloom::Private;

	UWorld* World = InRootActor.GetWorld();
	if (!World || !World->Scene)
	{
		return false;
	}

	ASceneCaptureCube* CaptureActor = Capture.Get();
	if (CaptureActor && CaptureActor->GetWorld() != World)
	{
		Release_GameThread();
		CaptureActor = nullptr;
	}

	// A new capture, another eye, or a capture resuming after more frames than it averages, as when its viewport stopped
	// rendering, must not be averaged with the captures before it.
	const int32 NumFrames = FMath::Max(InTemporalFrames, 1);
	bool bResetHistory = LastEyeId != InEyeId || GFrameCounter > LastFrame.FrameNumber + static_cast<uint64>(NumFrames);
	LastEyeId = InEyeId;

	if (!CaptureActor)
	{
		CaptureActor = SpawnCapture(*World, InRootActor.GetLevel());
		if (!CaptureActor)
		{
			return false;
		}
		Capture = CaptureActor;
		bResetHistory = true;
	}

	USceneCaptureComponentCube* Component = CaptureActor->GetCaptureComponentCube();
	UpdateHiddenActors(*World, InRootActor, InCamera, *Component);
	UpdateLightingMethods(*Component);
	UTextureRenderTargetCube* Target = Component->TextureTarget;
	if (Target->SizeX != InCaptureSize || Target->OverrideFormat != PF_FloatRGBA)
	{
		Target->Init(InCaptureSize, PF_FloatRGBA);
	}

	// Each of the averaged frames turns the cube by its own fraction of a capture texel about each axis. On a cluster, where
	// every node renders its views each frame, the turn follows the frame counter, which advances in step on every node
	// (frame-locked media relies on it), so the nodes that render the same map turn it the same way each frame, whenever
	// each started. Elsewhere it follows the captures, as an editor preview may render the map only every few frames.
	const uint64 SampleCounter = IDisplayCluster::Get().GetOperationMode() == EDisplayClusterOperationMode::Cluster ? GFrameCounter : RenderedFrames;
	++RenderedFrames;
	FQuat Rotation = FQuat::Identity;
	if (NumFrames > 1)
	{
		const uint32 SampleIndex = static_cast<uint32>(SampleCounter % static_cast<uint64>(NumFrames)) + 1;
		const float TexelDegrees = FMath::RadiansToDegrees(2.f / static_cast<float>(InCaptureSize));
		Rotation = FQuat(FRotator(
			(Halton(SampleIndex, 3) - 0.5f) * TexelDegrees,
			(Halton(SampleIndex, 2) - 0.5f) * TexelDegrees,
			(Halton(SampleIndex, 5) - 0.5f) * TexelDegrees));
	}

	CaptureActor->SetActorLocationAndRotation(InEyeLocation, Rotation);

	// Renders now rather than with a view family, so a map node needs no view.
	Component->CaptureScene();

	FTextureRenderTargetResource* CaptureResource = Target->GameThread_GetRenderTargetResource();
	if (!CaptureResource)
	{
		return false;
	}

	LastFrame.CaptureResource = CaptureResource;
	LastFrame.Rotation = Rotation;
	LastFrame.NumFrames = NumFrames;
	LastFrame.FrameNumber = GFrameCounter;
	LastFrame.bResetHistory = bResetHistory;
	OutFrame = LastFrame;
	return true;
}

FRDGTexture* UE::DisplayCluster::Bloom::FMapRenderer::AddToHistory_RenderThread(FRDGBuilder& GraphBuilder, const FMapCaptureFrame& InFrame, int32 InMapSize, int32& OutNumFrames)
{
	OutNumFrames = 0;
	FRHITexture* CaptureTexture = InFrame.CaptureResource ? InFrame.CaptureResource->GetTextureRHI().GetReference() : nullptr;
	if (!CaptureTexture)
	{
		return nullptr;
	}

	const int32 NumSlices = 6 * InFrame.NumFrames;
	const bool bHistoryFits = History.IsValid() && History->GetDesc().ArraySize == NumSlices && History->GetDesc().Extent.X == InMapSize;

	// A later user of the same frame's capture reads the history as it is.
	if (bHistoryFits && InFrame.FrameNumber == HistoryFrameNumber)
	{
		OutNumFrames = static_cast<int32>(FMath::Min(HistoryFrames, static_cast<uint32>(InFrame.NumFrames)));
		return GraphBuilder.RegisterExternalTexture(History);
	}
	HistoryFrameNumber = InFrame.FrameNumber;

	FRDGTextureRef CaptureCube = RegisterExternalTexture(GraphBuilder, CaptureTexture, TEXT("nDisplay.Bloom.MapCapture"));

	FRDGTextureRef HistoryTexture = nullptr;
	if (bHistoryFits)
	{
		HistoryTexture = GraphBuilder.RegisterExternalTexture(History);
		if (InFrame.bResetHistory)
		{
			HistoryFrames = 0;
		}
	}
	else
	{
		HistoryTexture = GraphBuilder.CreateTexture(
			FRDGTextureDesc::Create2DArray(FIntPoint(InMapSize, InMapSize), PF_FloatRGBA, FClearValueBinding::Black, TexCreate_ShaderResource | TexCreate_UAV, NumSlices),
			TEXT("nDisplay.Bloom.MapHistory"));
		HistoryFrames = 0;
	}

	// The capture's faces follow its rotation, so a world direction is looked up through the inverse.
	const FMatrix44f WorldToCapture(FQuatRotationMatrix(InFrame.Rotation.Inverse()));
	const int32 Slot = static_cast<int32>(HistoryFrames % static_cast<uint32>(InFrame.NumFrames));
	IDisplayClusterShaders::Get().AddBloomMapHistoryPass(GraphBuilder, CaptureCube, WorldToCapture, HistoryTexture, Slot);
	++HistoryFrames;

	GraphBuilder.QueueTextureExtraction(HistoryTexture, &History);

	OutNumFrames = static_cast<int32>(FMath::Min(HistoryFrames, static_cast<uint32>(InFrame.NumFrames)));
	return HistoryTexture;
}

void UE::DisplayCluster::Bloom::FMapRenderer::Release_GameThread()
{
	if (ASceneCaptureCube* CaptureActor = Capture.Get())
	{
		CaptureActor->Destroy();
	}
	Capture.Reset();
	LastFrame = FMapCaptureFrame();
}

void UE::DisplayCluster::Bloom::SetReceivedMap_RenderThread(IDisplayClusterViewportManagerProxy& InViewportManagerProxy, const TRefCountPtr<IPooledRenderTarget>& InMap)
{
	check(IsInRenderingThread());
	static_cast<FDisplayClusterViewportManagerProxy&>(InViewportManagerProxy).Bloom->SetMap_RenderThread(NAME_None, InMap);
}

void UE::DisplayCluster::Bloom::SetReceivedCameraMap_RenderThread(IDisplayClusterViewportManagerProxy& InViewportManagerProxy, const FString& InCameraId, const TRefCountPtr<IPooledRenderTarget>& InMap)
{
	check(IsInRenderingThread());
	if (!InCameraId.IsEmpty())
	{
		static_cast<FDisplayClusterViewportManagerProxy&>(InViewportManagerProxy).Bloom->SetMap_RenderThread(FName(*InCameraId), InMap);
	}
}

TSharedRef<IDisplayClusterBloom, ESPMode::ThreadSafe> IDisplayClusterBloom::Create()
{
	return MakeShared<FDisplayClusterBloom, ESPMode::ThreadSafe>();
}

FDisplayClusterBloom::FDisplayClusterBloom() = default;

FDisplayClusterBloom::~FDisplayClusterBloom() = default;

void FDisplayClusterBloom::UpdateContext(const FDisplayClusterViewport& InViewport, FDisplayClusterViewport_Context& InOutContext)
{
	using namespace UE::DisplayCluster::Bloom;

	InOutContext.BloomLensProjectionM00 = 0.f;
	InOutContext.BloomMapName = NAME_None;

	// A viewport that doesn't render this frame needs no map: one fed by media, overridden by another viewport, skipped or
	// frozen. Its view is still set up and then dropped, which would otherwise render a map for nothing.
	if (InOutContext.bDisableRender)
	{
		return;
	}

	const FDisplayClusterViewportConfiguration& Configuration = InViewport.Configuration.Get();
	const FDisplayClusterConfigurationICVFX_StageSettings* StageSettings = Configuration.GetStageSettings();
	const ADisplayClusterRootActor* RootActor = Configuration.GetRootActor(EDisplayClusterRootActorType::Scene);
	if (!StageSettings || !RootActor || !StageSettings->BloomSettings.bEnabled || !Configuration.GetRenderFeatures().bEnableSeamlessBloom)
	{
		return;
	}

	const FDisplayClusterConfiguration_BloomSettings& BloomSettings = StageSettings->BloomSettings;
	FName MapName = NAME_None;
	FVector MapEyeLocation = FVector::ZeroVector;
	float LensProjectionM00 = 0.f;
	if (UDisplayClusterICVFXCameraComponent* Camera = FindInnerFrustumCamera(*RootActor, InViewport))
	{
		const FMap* CameraMap = BloomSettings.bInnerFrustum ? UpdateCameraMapView(*RootActor, *Camera) : nullptr;
		if (!CameraMap)
		{
			return;
		}

		// Sized against the camera's lens, whichever map it reads.
		LensProjectionM00 = CameraMap->LensProjectionM00;
		if (CameraMap->bReadsViewPointMap && UpdateViewPointMapView(*RootActor, BloomSettings.ViewPoint))
		{
			MapEyeLocation = ViewPointMap.EyeLocation;
		}
		else
		{
			MapName = FName(*Camera->GetCameraUniqueId());
			MapEyeLocation = CameraMap->EyeLocation;
		}
	}
	else
	{
		// The other ICVFX viewports keep the engine's bloom.
		if (EnumHasAnyFlags(InViewport.GetRenderSettingsICVFX().RuntimeFlags, EDisplayClusterViewportRuntimeICVFXFlags::InternalResource))
		{
			return;
		}

		// A viewport of another ViewPoint would read the map from the wrong place.
		const UDisplayClusterCameraComponent* MapViewPoint = FindMapViewPoint(*RootActor, BloomSettings.ViewPoint);
		if (!MapViewPoint || InViewport.GetViewPointCameraComponent(EDisplayClusterRootActorType::Scene) != MapViewPoint || !UpdateViewPointMapView(*RootActor, BloomSettings.ViewPoint))
		{
			return;
		}

		// Every viewport of the ViewPoint is sized against the ViewPoint's own frame, whatever its projection policy does to
		// its view.
		LensProjectionM00 = ViewPointMap.LensProjectionM00;
		MapEyeLocation = ViewPointMap.EyeLocation;
	}

	// The maps and their blurs are made on the first GPU only. A movie render does not use the viewports' GPUs.
	if (InOutContext.GPUIndex > 0 && !Configuration.IsMoviePipelineRendering())
	{
		if (!bOtherGPULogged)
		{
			bOtherGPULogged = true;
			UE_LOGF(LogDisplayClusterViewport, Warning, "Seamless bloom is on, but viewport '%ls' renders on GPU %d, so it keeps the engine's bloom. Seamless bloom runs on the first GPU only.", *InViewport.GetId(), InOutContext.GPUIndex);
		}
		return;
	}

	// A viewport that renders from elsewhere, such as an outer viewport with a camera projection or following a camera,
	// would see the map's glow from the wrong place. A stereo eye's small offset is kept.
	const double EyeDistance = FVector::Dist(InOutContext.ViewData.RenderCameraLocation, MapEyeLocation);
	if (EyeDistance > Private::MaxEyeDistance)
	{
		if (!bOtherEyeLogged)
		{
			bOtherEyeLogged = true;
			UE_LOGF(LogDisplayClusterViewport, Warning, "Seamless bloom is on, but viewport '%ls' renders from %.1f cm away from the eye its bloom map is made at, so it keeps the engine's bloom.", *InViewport.GetId(), EyeDistance);
		}
		return;
	}

	InOutContext.BloomLensProjectionM00 = FMath::Max(LensProjectionM00, 0.f);
	InOutContext.BloomMapName = MapName;
}

void FDisplayClusterBloom::SetupSceneView(const FDisplayClusterViewport& InViewport, const FDisplayClusterViewport_Context& InContext, FSceneView& InOutView)
{
	FFinalPostProcessSettings& Settings = InOutView.FinalPostProcessSettings;
	if (!IsEnabled(InContext) || InContext.bDisableRender)
	{
		return;
	}

	const bool bConvolution = Settings.BloomMethod == EBloomMethod::BM_FFT;
	if (!bConvolution && Settings.BloomMethod != EBloomMethod::BM_SOG)
	{
		return;
	}

	// Without bloom there is nothing to hand over, and no map to render. A view already handed over carries its
	// Convolution Intensity negated, so it is left as it is. A Convolution Size of zero keeps the engine's kernel of a pixel.
	const float MethodIntensity = bConvolution ? Settings.BloomConvolutionIntensity : Settings.BloomGaussianIntensity;
	if (Settings.BloomIntensity <= 0.f || (bConvolution && (MethodIntensity <= 0.f || Settings.BloomConvolutionSize <= 0.f)))
	{
		return;
	}

	// The maps' captures keep every lighting component, so a path-traced view that leaves one out keeps the engine's bloom.
	if (InOutView.Family && InOutView.Family->EngineShowFlags.PathTracing && !UE::DisplayCluster::Bloom::Private::IncludesAllPathTracingLightingComponents(Settings))
	{
		return;
	}

	const FName MapName = InContext.BloomMapName;
	FMap* Map = FindMap(MapName);
	if (!Map)
	{
		return;
	}

	const FDisplayClusterViewportConfiguration& Configuration = InViewport.Configuration.Get();
	const bool bRendersLocalMap = ShouldRenderLocalMap(Configuration, MapName, *Map);
	const bool bMapQueued = bRendersLocalMap && UpdateLocalMap(Configuration, MapName, *Map);

	// Until a map arrives the view keeps the engine's bloom, so a render node whose map node is missing still has bloom.
	// This node's own map is queued ahead of the views that read it, so they get it from the first frame, which a movie
	// render writes to disk.
	if (!bMapQueued && !HasMap(MapName) && MethodIntensity > 0.f)
	{
		if (!bRendersLocalMap)
		{
			LogMissingMap(Configuration, MapName, *Map);
		}
		return;
	}

	// A map that stops for a frame or two, as when a camera's map is sent again, is not a missing one.
	Map->MissingMapSinceSeconds = -1.0;

	// The engine's convolution bloom runs only while BloomConvolutionIntensity is above zero. Negated, it keeps its value
	// for nDisplay's convolution pass and marks the view as handed over. The renderer falls back to its Gaussian bloom
	// when it cannot convolve, as before the kernel texture loads, so that is turned off too.
	if (bConvolution)
	{
		Settings.BloomConvolutionIntensity = -MethodIntensity;
		Settings.BloomGaussianIntensity = 0.f;
		return;
	}

	// The engine's Gaussian bloom runs only while BloomGaussianIntensity is above zero. Its scale moves into the stage
	// tints, which only the Gaussian bloom reads.
	const float GaussianIntensity = Settings.BloomGaussianIntensity;
	Settings.Bloom1Tint *= GaussianIntensity;
	Settings.Bloom2Tint *= GaussianIntensity;
	Settings.Bloom3Tint *= GaussianIntensity;
	Settings.Bloom4Tint *= GaussianIntensity;
	Settings.Bloom5Tint *= GaussianIntensity;
	Settings.Bloom6Tint *= GaussianIntensity;
	Settings.BloomGaussianIntensity = 0.f;
}

bool FDisplayClusterBloom::IsEnabled(const FDisplayClusterViewport_Context& InContext)
{
	return InContext.BloomLensProjectionM00 > 0.f;
}

bool FDisplayClusterBloom::ShouldAddPass(const FDisplayClusterViewport_Context& InContext, const FSceneView& InView)
{
	// SetupSceneView zeroes the Gaussian intensity, or negates the Convolution intensity, of a view it hands over; a view it
	// leaves alone keeps the engine's bloom.
	const FFinalPostProcessSettings& Settings = InView.FinalPostProcessSettings;
	if (!IsEnabled(InContext) || Settings.BloomIntensity <= 0.f)
	{
		return false;
	}
	if (Settings.BloomMethod == EBloomMethod::BM_FFT)
	{
		return Settings.BloomConvolutionIntensity < 0.f;
	}
	return Settings.BloomMethod == EBloomMethod::BM_SOG && Settings.BloomGaussianIntensity <= 0.f;
}

FScreenPassTexture FDisplayClusterBloom::AddPass_RenderThread(FRDGBuilder& GraphBuilder, const FSceneView& View, const FPostProcessMaterialInputs& Inputs, const FDisplayClusterViewport_Context& InContext)
{
	FMapRenderThread* Map = &ViewPointMap_RenderThread;
	if (!InContext.BloomMapName.IsNone())
	{
		const TUniquePtr<FMapRenderThread>* CameraMap = CameraMaps_RenderThread.Find(InContext.BloomMapName);
		Map = CameraMap ? CameraMap->Get() : nullptr;
	}

	if (!ShouldAddPass(InContext, View) || !Map || !Map->Map.IsValid())
	{
		return Inputs.ReturnUntouchedSceneColorForPostProcessing(GraphBuilder);
	}

	FDisplayClusterShaderParameters_Bloom Parameters;
	Parameters.State = &Map->State;
	Parameters.MapCube = Map->Map->GetRHI();
	Parameters.LensProjectionM00 = InContext.BloomLensProjectionM00;

	return IDisplayClusterShaders::Get().AddBloomPass_RenderThread(GraphBuilder, View, Inputs, Parameters);
}

void FDisplayClusterBloom::SetMap_RenderThread(const FName InMapName, const TRefCountPtr<IPooledRenderTarget>& InMap)
{
	check(IsInRenderingThread());

	if (InMapName.IsNone())
	{
		ViewPointMap_RenderThread.Map = InMap;
		bHasMap.store(InMap.IsValid(), std::memory_order_relaxed);
		return;
	}

	if (InMap.IsValid())
	{
		TUniquePtr<FMapRenderThread>& CameraMap = CameraMaps_RenderThread.FindOrAdd(InMapName);
		if (!CameraMap.IsValid())
		{
			CameraMap = MakeUnique<FMapRenderThread>();
		}
		CameraMap->Map = InMap;
	}
	else
	{
		CameraMaps_RenderThread.Remove(InMapName);
	}

	FScopeLock Lock(&CamerasWithMapLock);
	if (InMap.IsValid())
	{
		CamerasWithMap.Add(InMapName);
	}
	else
	{
		CamerasWithMap.Remove(InMapName);
	}
}

void FDisplayClusterBloom::FinalizeNewFrame(const FDisplayClusterViewportConfiguration& InConfiguration)
{
	using namespace UE::DisplayCluster::Bloom::Private;

	if (ViewPointMap.LocalRenderer.IsValid() && (!ShouldRenderLocalMap(InConfiguration, NAME_None, ViewPointMap) || GFrameCounter > ViewPointMap.LastLocalFrame + LocalMapIdleFramesBeforeRelease))
	{
		ReleaseLocalMap(NAME_None, ViewPointMap);
	}

	TArray<FName> GoneCameraMaps;
	for (TPair<FName, FMap>& CameraMapIt : CameraMaps)
	{
		FMap& CameraMap = CameraMapIt.Value;
		if (CameraMap.LocalRenderer.IsValid() && (!ShouldRenderLocalMap(InConfiguration, CameraMapIt.Key, CameraMap) || GFrameCounter > CameraMap.LastLocalFrame + LocalMapIdleFramesBeforeRelease))
		{
			ReleaseLocalMap(CameraMapIt.Key, CameraMap);
		}

		if (GFrameCounter > CameraMap.ViewFrame + LocalMapIdleFramesBeforeRelease)
		{
			GoneCameraMaps.Add(CameraMapIt.Key);
		}
	}

	// A camera whose inner frustum has not rendered for a while is forgotten, with the map it last had.
	for (const FName MapName : GoneCameraMaps)
	{
		if (FMap* CameraMap = CameraMaps.Find(MapName))
		{
			ReleaseLocalMap(MapName, *CameraMap);
		}
		CameraMaps.Remove(MapName);

		ENQUEUE_RENDER_COMMAND(DisplayClusterBloomForgetCameraMap)([This = AsShared(), MapName](FRHICommandListImmediate&)
			{
				This->SetMap_RenderThread(MapName, nullptr);
			});
	}
}

void FDisplayClusterBloom::Release()
{
	check(IsInGameThread());

	ReleaseLocalMap(NAME_None, ViewPointMap);
	for (TPair<FName, FMap>& CameraMapIt : CameraMaps)
	{
		ReleaseLocalMap(CameraMapIt.Key, CameraMapIt.Value);
	}
	CameraMaps.Reset();

	ENQUEUE_RENDER_COMMAND(DisplayClusterBloomRelease)([This = AsShared()](FRHICommandListImmediate&)
		{
			This->SetMap_RenderThread(NAME_None, nullptr);
			This->ViewPointMap_RenderThread.State = FDisplayClusterShadersBloomState();

			TArray<FName> CameraMapNames;
			This->CameraMaps_RenderThread.GetKeys(CameraMapNames);
			for (const FName MapName : CameraMapNames)
			{
				This->SetMap_RenderThread(MapName, nullptr);
			}
		});
}

UDisplayClusterICVFXCameraComponent* FDisplayClusterBloom::FindInnerFrustumCamera(const ADisplayClusterRootActor& InRootActor, const FDisplayClusterViewport& InViewport) const
{
	// A tile carries only its source viewport's id.
	const FDisplayClusterViewport* InnerFrustumViewport = &InViewport;
	const FDisplayClusterViewport_TileSettings& TileSettings = InViewport.GetRenderSettings().TileSettings;
	if (TileSettings.GetType() == EDisplayClusterViewportTileType::Tile)
	{
		const FDisplayClusterViewportManager* ViewportManager = InViewport.Configuration->GetViewportManagerImpl();
		InnerFrustumViewport = ViewportManager ? static_cast<const FDisplayClusterViewport*>(ViewportManager->FindViewport(TileSettings.GetSourceViewportId())) : nullptr;
	}

	if (!InnerFrustumViewport || !EnumHasAnyFlags(InnerFrustumViewport->GetRenderSettingsICVFX().RuntimeFlags, EDisplayClusterViewportRuntimeICVFXFlags::InCamera))
	{
		return nullptr;
	}

	// An inner frustum viewport's base id is its camera's name.
	return InRootActor.GetComponentByName<UDisplayClusterICVFXCameraComponent>(InnerFrustumViewport->GetBaseId());
}

bool FDisplayClusterBloom::UpdateViewPointMapView(const ADisplayClusterRootActor& InRootActor, const FString& InViewPointId)
{
	if (ViewPointMap.ViewFrame != GFrameCounter)
	{
		ViewPointMap.ViewFrame = GFrameCounter;
		ViewPointMap.LensProjectionM00 = 0.f;
		if (const UDisplayClusterCameraComponent* ViewPoint = UE::DisplayCluster::Bloom::FindMapViewPoint(InRootActor, InViewPointId))
		{
			FMinimalViewInfo MapView;
			UE::DisplayCluster::Bloom::GetMapView(InRootActor, *ViewPoint, MapView);
			ViewPointMap.EyeLocation = MapView.Location;
			ViewPointMap.LensProjectionM00 = static_cast<float>(MapView.CalculateProjectionMatrix().M[0][0]);
		}
	}

	return ViewPointMap.LensProjectionM00 > 0.f;
}

FDisplayClusterBloom::FMap* FDisplayClusterBloom::UpdateCameraMapView(const ADisplayClusterRootActor& InRootActor, UDisplayClusterICVFXCameraComponent& InCamera)
{
	FMap& CameraMap = CameraMaps.FindOrAdd(FName(*InCamera.GetCameraUniqueId()));
	if (CameraMap.ViewFrame != GFrameCounter)
	{
		CameraMap.ViewFrame = GFrameCounter;
		CameraMap.Camera = &InCamera;
		CameraMap.LensProjectionM00 = 0.f;

		FMinimalViewInfo CameraView;
		if (UE::DisplayCluster::Bloom::GetCameraMapView(InCamera, CameraView))
		{
			CameraMap.EyeLocation = CameraView.Location;
			CameraMap.LensProjectionM00 = static_cast<float>(CameraView.CalculateProjectionMatrix().M[0][0]);
		}

		CameraMap.bReadsViewPointMap = !UE::DisplayCluster::Bloom::NeedsCameraMap(InRootActor, InCamera);
	}

	return CameraMap.LensProjectionM00 > 0.f ? &CameraMap : nullptr;
}

FDisplayClusterBloom::FMap* FDisplayClusterBloom::FindMap(const FName InMapName)
{
	return InMapName.IsNone() ? &ViewPointMap : CameraMaps.Find(InMapName);
}

bool FDisplayClusterBloom::ShouldRenderLocalMap(const FDisplayClusterViewportConfiguration& InConfiguration, const FName InMapName, const FMap& InMap) const
{
	const FDisplayClusterConfigurationICVFX_StageSettings* StageSettings = InConfiguration.GetStageSettings();
	if (!StageSettings || !StageSettings->BloomSettings.bEnabled)
	{
		return false;
	}

	// A cluster node with a map input waits for the map node's; the editor preview, a movie render and other nodes make
	// their own.
	const bool bClusterRendering = InConfiguration.IsClusterRendering();
	if (InMapName.IsNone())
	{
		return !bClusterRendering || StageSettings->BloomSettings.GetMapMediaSource(InConfiguration.GetClusterNodeId()) == nullptr;
	}

	const UDisplayClusterICVFXCameraComponent* Camera = InMap.Camera.Get();
	if (!StageSettings->BloomSettings.bInnerFrustum || !Camera)
	{
		return false;
	}

	return !bClusterRendering || Camera->GetCameraSettingsICVFX().RenderSettings.BloomMap.GetMapMediaSource(InConfiguration.GetClusterNodeId()) == nullptr;
}

bool FDisplayClusterBloom::HasMap(const FName InMapName) const
{
	if (InMapName.IsNone())
	{
		return bHasMap.load(std::memory_order_relaxed);
	}

	FScopeLock Lock(&CamerasWithMapLock);
	return CamerasWithMap.Contains(InMapName);
}

void FDisplayClusterBloom::LogMissingMap(const FDisplayClusterViewportConfiguration& InConfiguration, const FName InMapName, FMap& InOutMap)
{
	using namespace UE::DisplayCluster::Bloom::Private;

	if (InOutMap.bMissingMapLogged)
	{
		return;
	}

	const double Now = FPlatformTime::Seconds();
	if (InOutMap.MissingMapSinceSeconds < 0.0)
	{
		InOutMap.MissingMapSinceSeconds = Now;
	}
	else if (Now - InOutMap.MissingMapSinceSeconds >= MissingMapSecondsBeforeWarning)
	{
		InOutMap.bMissingMapLogged = true;
		if (InMapName.IsNone())
		{
			UE_LOGF(LogDisplayClusterViewport, Warning, "Seamless bloom is on, but cluster node '%ls' is set to receive the bloom map and has received none for %g seconds, so its outer viewports keep the engine's bloom. Check that its map node runs and that their media match.",
				*InConfiguration.GetClusterNodeId(), MissingMapSecondsBeforeWarning);
		}
		else
		{
			UE_LOGF(LogDisplayClusterViewport, Warning, "Seamless bloom is on, but cluster node '%ls' is set to receive the bloom map of camera '%ls' and has received none for %g seconds, so its inner frustum keeps the engine's bloom. Check that its map node runs and that their media match.",
				*InConfiguration.GetClusterNodeId(), *InMapName.ToString(), MissingMapSecondsBeforeWarning);
		}
	}
}

bool FDisplayClusterBloom::UpdateLocalMap(const FDisplayClusterViewportConfiguration& InConfiguration, const FName InMapName, FMap& InOutMap)
{
	using namespace UE::DisplayCluster::Bloom;

	if (InOutMap.LastLocalFrame == GFrameCounter)
	{
		return InOutMap.bLocalQueued;
	}
	InOutMap.LastLocalFrame = GFrameCounter;
	InOutMap.bLocalQueued = false;

	ADisplayClusterRootActor* RootActor = InConfiguration.GetRootActor(EDisplayClusterRootActorType::Scene);
	const FDisplayClusterConfigurationICVFX_StageSettings* StageSettings = InConfiguration.GetStageSettings();
	UDisplayClusterICVFXCameraComponent* Camera = InOutMap.Camera.Get();
	if (!RootActor || !StageSettings || (!InMapName.IsNone() && !Camera))
	{
		return false;
	}

	const TObjectKey<ADisplayClusterRootActor> RootActorKey(RootActor);
	if (InOutMap.LocalRenderer.IsValid() && InOutMap.LocalRootActor != RootActorKey)
	{
		InOutMap.LocalRenderer->Release_GameThread();
		InOutMap.LocalRenderer.Reset();
	}

	if (!InOutMap.LocalRenderer.IsValid())
	{
		InOutMap.LocalRenderer = MakeShared<FMapRenderer, ESPMode::ThreadSafe>();
		InOutMap.LocalRootActor = RootActorKey;
	}

	// Each cluster node that renders a camera's map pays for a cube capture every frame, which a map node would render
	// once for all of them.
	if (Camera && InConfiguration.IsClusterRendering() && !InOutMap.bLocalMapLogged)
	{
		InOutMap.bLocalMapLogged = true;
		UE_LOGF(LogDisplayClusterViewport, Log, "Seamless bloom: cluster node '%ls' renders the bloom map of camera '%ls' itself, a cube capture every frame, as it is set to receive none. Set up the camera's Bloom Map media to have a map node send it.",
			*InConfiguration.GetClusterNodeId(), *InMapName.ToString());
	}

	const FDisplayClusterConfiguration_BloomSettings& BloomSettings = StageSettings->BloomSettings;
	FMapCaptureFrame Frame;
	const bool bCaptured = Camera
		? InOutMap.LocalRenderer->RenderCameraCapture_GameThread(*RootActor, *Camera, BloomSettings.GetCaptureSize(), BloomSettings.GetTemporalFrames(), Frame)
		: InOutMap.LocalRenderer->RenderCapture_GameThread(*RootActor, BloomSettings.ViewPoint, BloomSettings.GetCaptureSize(), BloomSettings.GetTemporalFrames(), Frame);
	if (!bCaptured)
	{
		return false;
	}

	// The capture renders before this frame's views, so they read this frame's map.
	ENQUEUE_RENDER_COMMAND(DisplayClusterBloomLocalMap)(
		[This = AsShared(), Renderer = InOutMap.LocalRenderer.ToSharedRef(), Frame, MapSize = BloomSettings.GetMapSize(), InMapName](FRHICommandListImmediate& RHICmdList)
		{
			FRDGBuilder GraphBuilder(RHICmdList, RDG_EVENT_NAME("nDisplay.Bloom.LocalMap"));

			int32 NumFrames = 0;
			FRDGTextureRef History = Renderer->AddToHistory_RenderThread(GraphBuilder, Frame, MapSize, NumFrames);
			TRefCountPtr<IPooledRenderTarget> PooledMap;
			if (History)
			{
				FRDGTextureRef Map = GraphBuilder.CreateTexture(
					FRDGTextureDesc::CreateCube(MapSize, PF_FloatRGBA, FClearValueBinding::Black, TexCreate_ShaderResource | TexCreate_UAV),
					TEXT("nDisplay.Bloom.LocalMap"));
				IDisplayClusterShaders::Get().AddBloomMapAveragePass(GraphBuilder, History, NumFrames, Map);
				GraphBuilder.QueueTextureExtraction(Map, &PooledMap);
			}
			GraphBuilder.Execute();

			if (PooledMap.IsValid())
			{
				This->SetMap_RenderThread(InMapName, PooledMap);
			}
		});

	InOutMap.bLocalQueued = true;
	return true;
}

void FDisplayClusterBloom::ReleaseLocalMap(const FName InMapName, FMap& InOutMap)
{
	if (!InOutMap.LocalRenderer.IsValid())
	{
		return;
	}

	InOutMap.LocalRenderer->Release_GameThread();
	InOutMap.LocalRenderer.Reset();
	InOutMap.LastLocalFrame = TNumericLimits<uint64>::Max();
	InOutMap.bLocalQueued = false;

	ENQUEUE_RENDER_COMMAND(DisplayClusterBloomReleaseLocalMap)([This = AsShared(), InMapName](FRHICommandListImmediate&)
		{
			This->SetMap_RenderThread(InMapName, nullptr);
		});
}
