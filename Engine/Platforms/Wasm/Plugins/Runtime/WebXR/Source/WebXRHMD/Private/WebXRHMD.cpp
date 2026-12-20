// Copyright Epic Games, Inc. All Rights Reserved.

#include "WebXRHMD.h"
#include "WebXRBridge.h"
#include "WebXRMotionController.h"
#include "WebXRRenderBridge.h"

#include "CoreGlobals.h"
#include "DefaultSpectatorScreenController.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "Framework/Application/SlateApplication.h"
#include "GameFramework/WorldSettings.h"
#include "HAL/IConsoleManager.h"
#include "Misc/App.h"
#include "RHICommandList.h"
#include "RenderGraphBuilder.h"
#include "RenderUtils.h"
#include "SceneUtils.h"
#include "SceneView.h"
#include "UnrealClient.h"
#include "Widgets/SWindow.h"

DEFINE_LOG_CATEGORY(LogWebXRHMD);

namespace
{
	static TAutoConsoleVariable<int32> CVarWebXRUseNativeGPUBinding(
		TEXT("r.WebXR.UseNativeGPUBinding"),
		0,
		TEXT("0 (default): Universal XRWebGLLayer + GPU-resident OffscreenCanvas ImageBitmap bridge (works across Quest Browser, VisionOS Safari, Desktop Chrome/Edge).\n")
		TEXT("1: Opt-in native XRGPUBinding direct WebGPU projection layer when globalThis.XRGPUBinding is available."),
		ECVF_RenderThreadSafe);

	static TAutoConsoleVariable<int32> CVarWebXRSpectatorMirror(
		TEXT("r.WebXR.SpectatorMirror"),
		0,
		TEXT("0 (default): Skip 2D #canvas spectator mirror blit during an active immersive WebXR session for maximum headset FPS.\n")
		TEXT("1: Render undistorted single-eye spectator preview onto the 2D browser #canvas while XR is active."),
		ECVF_RenderThreadSafe);

	static TAutoConsoleVariable<int32> CVarWebXRShowEnterButton(
		TEXT("r.WebXR.ShowEnterButton"),
		1,
		TEXT("1 (default): Automatically arm a non-intrusive DOM 'Enter VR' user-gesture launcher button when WebXR is enabled and immersive-vr/ar is supported.\n")
		TEXT("0: Only arm/request sessions when EnableStereo(true) or webxr.EnterVR / webxr.EnterAR is invoked."),
		ECVF_Default);

	static TAutoConsoleVariable<float> CVarWebXRFramebufferScale(
		TEXT("r.WebXR.FramebufferScale"),
		1.0f,
		TEXT("Multiplier applied to WebXR native framebuffer scale factor (clamped to [0.25, 2.0], default 1.0)."),
		ECVF_Default);

	static TAutoConsoleVariable<int32> CVarWebXRMaxEyeDimension(
		TEXT("r.WebXR.MaxEyeDimension"),
		2560,
		TEXT("Maximum per-eye render target width or height in pixels on Wasm WebGPU (default 2560; stereo target max width = 2 * MaxEyeDimension)."),
		ECVF_RenderThreadSafe);
}

FWebXRHMD::FWebXRHMD(
	const FAutoRegister& AutoRegister,
	FWebXRSharedState* InSharedState,
	TRefCountPtr<FWebXRRenderBridge> InRenderBridge)
	: FHeadMountedDisplayBase(nullptr)
	, FHMDSceneViewExtension(AutoRegister)
	, SharedState(InSharedState)
	, RenderBridge(MoveTemp(InRenderBridge))
	, CmdEnterVR(
		TEXT("webxr.EnterVR"),
		TEXT("Request or arm an immersive-vr WebXR session."),
		FConsoleCommandDelegate::CreateLambda([this]() { RequestWebXRSession(false); }))
	, CmdEnterAR(
		TEXT("webxr.EnterAR"),
		TEXT("Request or arm an immersive-ar WebXR session."),
		FConsoleCommandDelegate::CreateLambda([this]() { RequestWebXRSession(true); }))
	, CmdExitXR(
		TEXT("webxr.ExitXR"),
		TEXT("End the active WebXR session and return to 2D canvas rendering."),
		FConsoleCommandDelegate::CreateLambda([this]() { ExitWebXRSession(); }))
	, CmdStatus(
		TEXT("webxr.Status"),
		TEXT("Log current WebXR capability, session, eye resolution, and submission mode status."),
		FConsoleCommandDelegate::CreateLambda([this]()
		{
			const uint32 Caps = SharedState ? SharedState->CapabilityFlags.load(std::memory_order_acquire) : 0u;
			const uint32 SessState = SharedState ? SharedState->SessionState.load(std::memory_order_acquire) : 0u;
			const uint32 Active = SharedState ? SharedState->SessionActive.load(std::memory_order_acquire) : 0u;
			const uint32 SubMode = SharedState ? SharedState->SubmissionMode.load(std::memory_order_acquire) : 0u;
			const FIntPoint IdealSize = GetIdealRenderTargetSize();
			UE_LOG(LogWebXRHMD, Log,
				TEXT("WebXR Status: Caps=0x%x (VR=%d AR=%d XRGPUBinding=%d Hand=%d), SessionState=%u, Active=%u, Stereo=%d, IdealStereoRT=%dx%d, PixelDensity=%.2f, Submission=%s"),
				Caps,
				(Caps & EWebXRCapabilityFlags::VRSupported) ? 1 : 0,
				(Caps & EWebXRCapabilityFlags::ARSupported) ? 1 : 0,
				(Caps & EWebXRCapabilityFlags::XRGPUBindingAvailable) ? 1 : 0,
				(Caps & EWebXRCapabilityFlags::HandTrackingActive) ? 1 : 0,
				SessState,
				Active,
				bStereoEnabled.load(std::memory_order_acquire) ? 1 : 0,
				IdealSize.X,
				IdealSize.Y,
				PixelDensity,
				SubMode == 1u ? TEXT("Native-XRGPUBinding") : TEXT("Universal-XRWebGLLayer-ImageBitmap"));
		}))
{
	if (RenderBridge.IsValid())
	{
		RenderBridge->SetHMD(this);
	}

	SpectatorScreenController = MakeUnique<FDefaultSpectatorScreenController>(this);
	if (SpectatorScreenController.IsValid())
	{
		SpectatorScreenController->SetSpectatorScreenMode(
			CVarWebXRSpectatorMirror.GetValueOnAnyThread() != 0
				? ESpectatorScreenMode::SingleEyeCroppedToFill
				: ESpectatorScreenMode::Disabled);
	}

	TSharedRef<FGenericApplicationMessageHandler> InitialHandler =
		(FSlateApplication::IsInitialized() && FSlateApplication::Get().GetPlatformApplication().IsValid())
			? FSlateApplication::Get().GetPlatformApplication()->GetMessageHandler()
			: MakeShared<FGenericApplicationMessageHandler>();

	MotionController = MakeShared<FWebXRMotionController, ESPMode::ThreadSafe>(InitialHandler, this);
	MotionController->RegisterController();

	PipelinedStateGame.Payload.EyeWidth = WebXRConstants::DefaultEyeWidth;
	PipelinedStateGame.Payload.EyeHeight = WebXRConstants::DefaultEyeHeight;
	PipelinedStateGame.Payload.ViewCount = WebXRConstants::NumEyes;
	for (uint32 Eye = 0; Eye < WebXRConstants::NumEyes; ++Eye)
	{
		PipelinedStateGame.Payload.Eyes[Eye].FovTan[0] = -1.0f;
		PipelinedStateGame.Payload.Eyes[Eye].FovTan[1] = 1.0f;
		PipelinedStateGame.Payload.Eyes[Eye].FovTan[2] = 1.0f;
		PipelinedStateGame.Payload.Eyes[Eye].FovTan[3] = -1.0f;
		PipelinedStateGame.Payload.Eyes[Eye].Pose.Orientation[3] = 1.0f;
	}
	PipelinedStateGame.Payload.ViewerPose.Orientation[3] = 1.0f;
	PipelinedStateRender = PipelinedStateGame;

	EnsureSlatePresentHookRegistered();
}

FWebXRHMD::~FWebXRHMD()
{
	ExitWebXRSession();

	if (MotionController.IsValid())
	{
		MotionController->SetHMD(nullptr);
		MotionController->UnregisterController();
		MotionController.Reset();
	}

	if (RenderBridge.IsValid())
	{
		RenderBridge->SetHMD(nullptr);
	}

	if (bSlatePresentHookRegistered && FSlateApplication::IsInitialized() && FSlateApplication::Get().GetRenderer())
	{
		FSlateApplication::Get().GetRenderer()->OnBackBufferReadyToPresent().RemoveAll(this);
		bSlatePresentHookRegistered = false;
	}
}

void FWebXRHMD::EnsureSlatePresentHookRegistered()
{
	if (!bSlatePresentHookRegistered && FSlateApplication::IsInitialized() && FSlateApplication::Get().GetRenderer())
	{
		FSlateApplication::Get().GetRenderer()->OnBackBufferReadyToPresent().AddRaw(this, &FWebXRHMD::OnBackBufferReadyToPresent);
		bSlatePresentHookRegistered = true;
	}
}

void FWebXRHMD::OnBackBufferReadyToPresent(SWindow& Window, ISlateViewportProvider& ViewportProvider)
{
	if (IsStereoEnabled() && RenderBridge.IsValid() && Window.GetViewport().IsValid() && Window.GetViewport()->IsStereoscopic3D())
	{
		ViewportProvider.SetCustomPresent(RenderBridge);
	}
	else
	{
		ViewportProvider.SetCustomPresent(nullptr);
	}
}

bool FWebXRHMD::IsWebXRSessionActive() const
{
	return SharedState && SharedState->SessionActive.load(std::memory_order_acquire) != 0u;
}

int32 FWebXRHMD::BuildFeatureRequestMask() const
{
	int32 Flags = EWebXRFeatureRequestFlags::LocalFloor | EWebXRFeatureRequestFlags::HandTracking | EWebXRFeatureRequestFlags::Layers;
	if (TrackingOrigin == EHMDTrackingOrigin::Stage)
	{
		Flags |= EWebXRFeatureRequestFlags::BoundedFloor;
	}
	if (CVarWebXRUseNativeGPUBinding.GetValueOnAnyThread() != 0)
	{
		Flags |= EWebXRFeatureRequestFlags::WebGPU;
	}
	return Flags;
}

bool FWebXRHMD::RequestWebXRSession(bool bInAR)
{
	if (!bHMDEnabled.load(std::memory_order_acquire) || !SharedState)
	{
		return false;
	}

	bRequestedARMode = bInAR;
	bPendingSessionRequest = true;

#if PLATFORM_WASM
	const int32 Mode = bInAR ? 1 : 0;
	const int32 FeatureFlags = BuildFeatureRequestMask();
	const double Scale = static_cast<double>(FMath::Clamp(CVarWebXRFramebufferScale.GetValueOnAnyThread(), 0.25f, 2.0f));
	return UE::WebXR::Bridge::RequestSessionOnMainThread(Mode, FeatureFlags, Scale) != 0;
#else
	return false;
#endif
}

void FWebXRHMD::ExitWebXRSession()
{
	bPendingSessionRequest = false;
	bStereoEnabled.store(false, std::memory_order_release);
#if PLATFORM_WASM
	if (SharedState && SharedState->SessionActive.load(std::memory_order_acquire) != 0u)
	{
		UE::WebXR::Bridge::EndSessionAsync();
	}
#endif
}

void FWebXRHMD::OnFinishRendering_RHIThread()
{
}

FName FWebXRHMD::GetSystemName() const
{
	static const FName SystemName(TEXT("WebXR"));
	return SystemName;
}

FName FWebXRHMD::GetHMDName() const
{
	static const FName HMDName(TEXT("WebXRHMD"));
	return HMDName;
}

int32 FWebXRHMD::GetXRSystemFlags() const
{
	int32 Flags = EXRSystemFlags::IsHeadMounted;
	if (SharedState)
	{
		if (SharedState->IsAR.load(std::memory_order_relaxed) != 0u)
		{
			Flags |= EXRSystemFlags::IsAR;
		}
		if ((SharedState->CapabilityFlags.load(std::memory_order_relaxed) & EWebXRCapabilityFlags::HandTrackingActive) != 0u)
		{
			Flags |= EXRSystemFlags::SupportsHandTracking;
		}
	}
	return Flags;
}

FString FWebXRHMD::GetVersionString() const
{
	return FString(TEXT("WebXR 1.0 (Wasm WebGPU Stereo)"));
}

bool FWebXRHMD::HasValidTrackingPosition()
{
	const FPipelinedFrameState State = CopyStateForCurrentThread();
	return State.bSessionActive && State.bHasValidPayload &&
		((State.Payload.ViewerPose.ValidFlags & EWebXRPoseFlags::PositionValid) != 0u);
}

bool FWebXRHMD::EnumerateTrackedDevices(TArray<int32>& OutDevices, EXRTrackedDeviceType Type)
{
	if (Type == EXRTrackedDeviceType::Any || Type == EXRTrackedDeviceType::HeadMountedDisplay)
	{
		OutDevices.Add(IXRTrackingSystem::HMDDeviceId);
	}
	if (Type == EXRTrackedDeviceType::Any || Type == EXRTrackedDeviceType::Controller)
	{
		const FPipelinedFrameState State = CopyStateForCurrentThread();
		if (State.bSessionActive && State.bHasValidPayload)
		{
			if (State.Payload.Controllers[0].Connected != 0u)
			{
				OutDevices.Add(LeftControllerDeviceId);
			}
			if (State.Payload.Controllers[1].Connected != 0u)
			{
				OutDevices.Add(RightControllerDeviceId);
			}
		}
	}
	return OutDevices.Num() > 0;
}

EXRTrackedDeviceType FWebXRHMD::GetTrackedDeviceType(int32 DeviceId) const
{
	if (DeviceId == IXRTrackingSystem::HMDDeviceId)
	{
		return EXRTrackedDeviceType::HeadMountedDisplay;
	}
	if (DeviceId == LeftControllerDeviceId || DeviceId == RightControllerDeviceId)
	{
		return EXRTrackedDeviceType::Controller;
	}
	return EXRTrackedDeviceType::Invalid;
}

bool FWebXRHMD::IsTracking(int32 DeviceId)
{
	FQuat DummyOrientation;
	FVector DummyPosition;
	return GetCurrentPose(DeviceId, DummyOrientation, DummyPosition);
}

FTransform FWebXRHMD::ApplyBaseTransform(const FTransform& RawTrackingTransform, const FQuat& InBaseOrientation, const FVector& InBasePosition, float ScaleRatio)
{
	const FQuat InvBase = InBaseOrientation.Inverse();
	const FQuat FinalRot = (InvBase * RawTrackingTransform.GetRotation()).GetNormalized();
	const FVector ScaledBasePos = InBasePosition * static_cast<double>(ScaleRatio);
	const FVector FinalPos = InvBase.RotateVector(RawTrackingTransform.GetTranslation() - ScaledBasePos);
	return FTransform(FinalRot, FinalPos, FVector::OneVector);
}

bool FWebXRHMD::GetCurrentPose(int32 DeviceId, FQuat& CurrentOrientation, FVector& CurrentPosition)
{
	CurrentOrientation = FQuat::Identity;
	CurrentPosition = FVector::ZeroVector;

	const FPipelinedFrameState State = CopyStateForCurrentThread();
	if (!State.bSessionActive || !State.bHasValidPayload)
	{
		return false;
	}

	const FWebXRPosef* SrcPose = nullptr;
	if (DeviceId == IXRTrackingSystem::HMDDeviceId)
	{
		if ((State.Payload.Flags & EWebXRFrameFlags::ViewerPoseValid) == 0u)
		{
			return false;
		}
		SrcPose = &State.Payload.ViewerPose;
	}
	else if (DeviceId == LeftControllerDeviceId || DeviceId == RightControllerDeviceId)
	{
		const int32 HandIndex = (DeviceId == RightControllerDeviceId) ? 1 : 0;
		const FWebXRControllerSnapshot& Ctrl = State.Payload.Controllers[HandIndex];
		if (!Ctrl.Connected)
		{
			return false;
		}
		SrcPose = (Ctrl.GripPose.ValidFlags != 0u) ? &Ctrl.GripPose : &Ctrl.AimPose;
	}
	else
	{
		return false;
	}

	if (!SrcPose || (SrcPose->ValidFlags & EWebXRPoseFlags::OrientationValid) == 0u)
	{
		return false;
	}

	const FTransform RawTransform = WebXRMath::ToUETransform(*SrcPose, State.WorldToMetersScale);
	const FTransform TrackingTransform = ApplyBaseTransform(RawTransform, State.BaseOrientation, State.BasePosition);
	CurrentOrientation = TrackingTransform.GetRotation();
	CurrentPosition = TrackingTransform.GetTranslation();
	return true;
}

bool FWebXRHMD::GetRelativeEyePose(int32 DeviceId, int32 ViewIndex, FQuat& OutOrientation, FVector& OutPosition)
{
	OutOrientation = FQuat::Identity;
	OutPosition = FVector::ZeroVector;

	if (DeviceId != IXRTrackingSystem::HMDDeviceId || (ViewIndex != eSSE_LEFT_EYE && ViewIndex != eSSE_RIGHT_EYE))
	{
		return false;
	}

	const FPipelinedFrameState State = CopyStateForCurrentThread();
	if (State.bSessionActive && State.bHasValidPayload &&
		(State.Payload.Flags & EWebXRFrameFlags::ViewsValid) != 0u &&
		(State.Payload.Flags & EWebXRFrameFlags::ViewerPoseValid) != 0u)
	{
		const FTransform ViewerTransform = WebXRMath::ToUETransform(State.Payload.ViewerPose, State.WorldToMetersScale);
		const FTransform EyeTransform = WebXRMath::ToUETransform(State.Payload.Eyes[ViewIndex].Pose, State.WorldToMetersScale);
		// WebXR reports both viewerPose and view.transform in referenceSpace; compute head-relative eye offset for FDefaultXRCamera.
		const FTransform RelativeEye = EyeTransform.GetRelativeTransform(ViewerTransform);
		OutOrientation = RelativeEye.GetRotation().GetNormalized();
		OutPosition = RelativeEye.GetTranslation();
		return true;
	}

	const float HalfIPDCm = 0.5f * InterpupillaryDistanceMeters * State.WorldToMetersScale;
	OutPosition = FVector(0.0, (ViewIndex == eSSE_LEFT_EYE) ? -HalfIPDCm : HalfIPDCm, 0.0);
	return true;
}

void FWebXRHMD::SetTrackingOrigin(EHMDTrackingOrigin::Type NewOrigin)
{
	if (NewOrigin == EHMDTrackingOrigin::View)
	{
		return;
	}
	if (TrackingOrigin != NewOrigin)
	{
		TrackingOrigin = NewOrigin;
		OnTrackingOriginChanged();
	}
}

EHMDTrackingOrigin::Type FWebXRHMD::GetTrackingOrigin() const
{
	const FPipelinedFrameState State = CopyStateForCurrentThread();
	if (State.bSessionActive && State.bHasValidPayload)
	{
		if (State.Payload.TrackingSpaceType == static_cast<uint32>(EWebXRTrackingSpace::BoundedFloor))
		{
			return EHMDTrackingOrigin::Stage;
		}
		if (State.Payload.TrackingSpaceType == static_cast<uint32>(EWebXRTrackingSpace::LocalFloor))
		{
			return EHMDTrackingOrigin::LocalFloor;
		}
		return EHMDTrackingOrigin::Local;
	}
	return TrackingOrigin;
}

bool FWebXRHMD::GetFloorToEyeTrackingTransform(FTransform& OutFloorToEye) const
{
	OutFloorToEye = FTransform::Identity;
	const FPipelinedFrameState State = CopyStateForCurrentThread();
	if (State.bSessionActive && State.bHasValidPayload && (State.Payload.Flags & EWebXRFrameFlags::HasFloorOrigin) != 0u)
	{
		const FVector EyePos = WebXRMath::ToUEPosition(State.Payload.ViewerPose.Position, State.WorldToMetersScale);
		OutFloorToEye.SetTranslation(FVector(0.0, 0.0, -EyePos.Z));
		return true;
	}
	return false;
}

FVector2D FWebXRHMD::GetPlayAreaBounds(EHMDTrackingOrigin::Type Origin) const
{
	if (Origin == EHMDTrackingOrigin::Stage || Origin == EHMDTrackingOrigin::LocalFloor)
	{
		const FPipelinedFrameState State = CopyStateForCurrentThread();
		if (State.bSessionActive && State.bHasValidPayload && (State.Payload.Flags & EWebXRFrameFlags::BoundsValid) != 0u)
		{
			// WebXR boundsExtent[0] = X width (UE Y right), boundsExtent[1] = Z depth (UE X forward), reported in meters.
			return FVector2D(State.Payload.BoundsExtent[1] * State.WorldToMetersScale, State.Payload.BoundsExtent[0] * State.WorldToMetersScale);
		}
	}
	return FVector2D::ZeroVector;
}

bool FWebXRHMD::GetPlayAreaRect(FTransform& OutTransform, FVector2D& OutRect) const
{
	const FVector2D Bounds = GetPlayAreaBounds(EHMDTrackingOrigin::Stage);
	if (Bounds.X > 0.0 && Bounds.Y > 0.0)
	{
		OutTransform = FTransform(BaseOrientation.Inverse(), -BaseOrientation.UnrotateVector(BasePosition));
		OutRect = Bounds;
		return true;
	}
	return false;
}

float FWebXRHMD::GetWorldToMetersScale() const
{
	const FPipelinedFrameState State = CopyStateForCurrentThread();
	return State.WorldToMetersScale > 0.0f ? State.WorldToMetersScale : 100.0f;
}

void FWebXRHMD::ResetOrientationAndPosition(float Yaw)
{
	Recenter(EOrientPositionSelector::OrientationAndPosition, Yaw);
}

void FWebXRHMD::ResetOrientation(float Yaw)
{
	Recenter(EOrientPositionSelector::Orientation, Yaw);
}

void FWebXRHMD::ResetPosition()
{
	Recenter(EOrientPositionSelector::Position, 0.0f);
}

void FWebXRHMD::Recenter(EOrientPositionSelector::Type Selector, float Yaw)
{
	const FPipelinedFrameState State = CopyStateForCurrentThread();
	if (!State.bSessionActive || !State.bHasValidPayload || (State.Payload.Flags & EWebXRFrameFlags::ViewerPoseValid) == 0u)
	{
		return;
	}

	const FQuat CurrentOrientation = WebXRMath::ToUEQuat(State.Payload.ViewerPose.Orientation);
	const FVector CurrentPosition = WebXRMath::ToUEPosition(State.Payload.ViewerPose.Position, State.WorldToMetersScale);

	if (Selector == EOrientPositionSelector::Position || Selector == EOrientPositionSelector::OrientationAndPosition)
	{
		FVector NewBasePos(CurrentPosition.X, CurrentPosition.Y, 0.0);
		if ((State.Payload.Flags & EWebXRFrameFlags::HasFloorOrigin) == 0u)
		{
			NewBasePos.Z = CurrentPosition.Z;
		}
		SetBasePosition(NewBasePos);
	}

	if (Selector == EOrientPositionSelector::Orientation || Selector == EOrientPositionSelector::OrientationAndPosition)
	{
		const FRotator YawOnly(0.0, CurrentOrientation.Rotator().Yaw - Yaw, 0.0);
		SetBaseOrientation(YawOnly.Quaternion());
	}

	OnTrackingOriginChanged();
}

void FWebXRHMD::SetBaseRotation(const FRotator& InBaseRotation)
{
	SetBaseOrientation(InBaseRotation.Quaternion());
}

FRotator FWebXRHMD::GetBaseRotation() const
{
	return BaseOrientation.Rotator();
}

void FWebXRHMD::SetBaseOrientation(const FQuat& InBaseOrientation)
{
	BaseOrientation = InBaseOrientation.GetNormalized();
	FWriteScopeLock Lock(GameStateLock);
	PipelinedStateGame.BaseOrientation = BaseOrientation;
}

FQuat FWebXRHMD::GetBaseOrientation() const
{
	return BaseOrientation;
}

void FWebXRHMD::SetBasePosition(const FVector& InBasePosition)
{
	BasePosition = InBasePosition;
	FWriteScopeLock Lock(GameStateLock);
	PipelinedStateGame.BasePosition = BasePosition;
}

FVector FWebXRHMD::GetBasePosition() const
{
	return BasePosition;
}

void FWebXRHMD::OnBeginPlay(FWorldContext& InWorldContext)
{
	EnsureSlatePresentHookRegistered();
}

void FWebXRHMD::OnEndPlay(FWorldContext& InWorldContext)
{
}

void FWebXRHMD::LatchSharedStateInto(FPipelinedFrameState& TargetState, float InWorldToMetersScale)
{
	TargetState.WorldToMetersScale = InWorldToMetersScale > 0.0f ? InWorldToMetersScale : 100.0f;
	TargetState.BaseOrientation = BaseOrientation;
	TargetState.BasePosition = BasePosition;
	TargetState.PixelDensity = PixelDensity;

	if (!SharedState)
	{
		TargetState.bSessionActive = false;
		return;
	}

	TargetState.bSessionActive = SharedState->SessionActive.load(std::memory_order_acquire) != 0u;
	FWebXRFramePayload NewPayload;
	if (SharedState->TryReadLatestFrame(NewPayload))
	{
		TargetState.Payload = NewPayload;
		TargetState.bHasValidPayload = true;
	}

	const uint32 MaxEyeDim = static_cast<uint32>(FMath::Clamp(CVarWebXRMaxEyeDimension.GetValueOnAnyThread(), 256, 4096));
	uint32 RawEyeW = TargetState.bHasValidPayload && TargetState.Payload.EyeWidth > 0u
		? TargetState.Payload.EyeWidth
		: SharedState->RecommendedEyeWidth.load(std::memory_order_relaxed);
	uint32 RawEyeH = TargetState.bHasValidPayload && TargetState.Payload.EyeHeight > 0u
		? TargetState.Payload.EyeHeight
		: SharedState->RecommendedEyeHeight.load(std::memory_order_relaxed);

	if (RawEyeW == 0u) { RawEyeW = WebXRConstants::DefaultEyeWidth; }
	if (RawEyeH == 0u) { RawEyeH = WebXRConstants::DefaultEyeHeight; }

	const uint32 ScaledEyeW = FMath::Clamp<uint32>(FMath::CeilToInt(static_cast<float>(RawEyeW) * PixelDensity), 64u, MaxEyeDim);
	const uint32 ScaledEyeH = FMath::Clamp<uint32>(FMath::CeilToInt(static_cast<float>(RawEyeH) * PixelDensity), 64u, MaxEyeDim);
	TargetState.EyeRenderWidth = Align(ScaledEyeW, 2u);
	TargetState.EyeRenderHeight = Align(ScaledEyeH, 2u);
}

FWebXRHMD::FPipelinedFrameState FWebXRHMD::CopyStateForCurrentThread() const
{
	if (IsInRenderingThread() || IsInRHIThread())
	{
		FReadScopeLock Lock(RenderStateLock);
		return PipelinedStateRender;
	}
	FReadScopeLock Lock(GameStateLock);
	return PipelinedStateGame;
}

bool FWebXRHMD::OnStartGameFrame(FWorldContext& WorldContext)
{
	EnsureSlatePresentHookRegistered();

	if (WorldContext.World() && WorldContext.World()->GetWorldSettings())
	{
		CachedWorldToMetersScale = WorldContext.World()->GetWorldSettings()->WorldToMeters;
		if (CachedWorldToMetersScale <= 0.0f)
		{
			CachedWorldToMetersScale = 100.0f;
		}
	}

#if PLATFORM_WASM
	if (!bAutoArmedLauncherButton && SharedState && CVarWebXRShowEnterButton.GetValueOnGameThread() != 0)
	{
		const uint32 Caps = SharedState->CapabilityFlags.load(std::memory_order_acquire);
		if ((Caps & (EWebXRCapabilityFlags::VRSupported | EWebXRCapabilityFlags::ARSupported)) != 0u)
		{
			const int32 DefaultMode = (Caps & EWebXRCapabilityFlags::VRSupported) != 0u ? 0 : 1;
			const double Scale = static_cast<double>(FMath::Clamp(CVarWebXRFramebufferScale.GetValueOnGameThread(), 0.25f, 2.0f));
			UE::WebXR::Bridge::ArmButtonAsync(DefaultMode, BuildFeatureRequestMask(), Scale);
			bAutoArmedLauncherButton = true;
		}
	}
#endif

	const bool bSessionNowActive = IsWebXRSessionActive();
	const bool bWasStereo = bStereoEnabled.load(std::memory_order_acquire);
	if (bSessionNowActive && !bWasStereo && bHMDEnabled.load(std::memory_order_acquire))
	{
		bStereoEnabled.store(true, std::memory_order_release);
		bPendingSessionRequest = false;
		UE_LOG(LogWebXRHMD, Log, TEXT("WebXR immersive session became active; enabling Dual-View Split-Viewport Stereo."));
	}
	else if (!bSessionNowActive && bWasStereo)
	{
		bStereoEnabled.store(false, std::memory_order_release);
		UE_LOG(LogWebXRHMD, Log, TEXT("WebXR immersive session ended; restoring 2D browser canvas rendering."));
	}

	{
		FWriteScopeLock Lock(GameStateLock);
		LatchSharedStateInto(PipelinedStateGame, CachedWorldToMetersScale);
	}

	const bool bMirrorSpectator = CVarWebXRSpectatorMirror.GetValueOnGameThread() != 0;
	if (SpectatorScreenController.IsValid())
	{
		const ESpectatorScreenMode TargetMode = bMirrorSpectator ? ESpectatorScreenMode::SingleEyeCroppedToFill : ESpectatorScreenMode::Disabled;
		if (SpectatorScreenController->GetSpectatorScreenMode() != TargetMode)
		{
			SpectatorScreenController->SetSpectatorScreenMode(TargetMode);
		}
	}

	RefreshTrackingToWorldTransform(WorldContext);

	if (MotionController.IsValid())
	{
		MotionController->PumpFromHMDGameFrame(FApp::GetDeltaTime());
	}

	return true;
}

bool FWebXRHMD::OnEndGameFrame(FWorldContext& WorldContext)
{
	return true;
}

void FWebXRHMD::OnBeginRendering_GameThread(FSceneViewFamily& InViewFamily)
{
	FPipelinedFrameState GameSnapshot;
	{
		FReadScopeLock Lock(GameStateLock);
		GameSnapshot = PipelinedStateGame;
	}

	const bool bNativeGpuBinding = CVarWebXRUseNativeGPUBinding.GetValueOnGameThread() != 0;
	const bool bMirrorSpectator = CVarWebXRSpectatorMirror.GetValueOnGameThread() != 0;

	ENQUEUE_RENDER_COMMAND(WebXRPropagateFrameState)([this, GameSnapshot, bNativeGpuBinding, bMirrorSpectator](FRHICommandListImmediate&)
	{
		{
			FWriteScopeLock Lock(RenderStateLock);
			PipelinedStateRender = GameSnapshot;
		}
		if (RenderBridge.IsValid())
		{
			RenderBridge->SetUseNativeGPUBinding_RenderThread(bNativeGpuBinding);
			RenderBridge->SetSpectatorMirrorEnabled_RenderThread(bMirrorSpectator);
		}
	});
}

void FWebXRHMD::OnBeginRendering_RenderThread(FRDGBuilder& GraphBuilder, FSceneViewFamily& ViewFamily)
{
	// Late-update: re-sample the lock-free Wasm shared ring right before view rendering so head & eye poses reflect the latest XR rAF tick.
	{
		FWriteScopeLock Lock(RenderStateLock);
		const float Scale = PipelinedStateRender.WorldToMetersScale;
		LatchSharedStateInto(PipelinedStateRender, Scale);
	}
	FHeadMountedDisplayBase::OnBeginRendering_RenderThread(GraphBuilder, ViewFamily);
}

bool FWebXRHMD::GetControllerSnapshot_GameThread(int32 HandIndex, FWebXRControllerSnapshot& OutSnapshot) const
{
	if (HandIndex < 0 || HandIndex >= static_cast<int32>(WebXRConstants::NumControllers))
	{
		return false;
	}
	FReadScopeLock Lock(GameStateLock);
	if (!PipelinedStateGame.bSessionActive || !PipelinedStateGame.bHasValidPayload)
	{
		return false;
	}
	OutSnapshot = PipelinedStateGame.Payload.Controllers[HandIndex];
	return true;
}

bool FWebXRHMD::GetControllerPose_TrackingSpace(
	int32 HandIndex,
	EXRControllerPoseType PoseType,
	FQuat& OutOrientation,
	FVector& OutPosition,
	float InWorldToMetersScale) const
{
	OutOrientation = FQuat::Identity;
	OutPosition = FVector::ZeroVector;
	if (HandIndex < 0 || HandIndex >= static_cast<int32>(WebXRConstants::NumControllers))
	{
		return false;
	}

	const FPipelinedFrameState State = CopyStateForCurrentThread();
	if (!State.bSessionActive || !State.bHasValidPayload)
	{
		return false;
	}

	const FWebXRControllerSnapshot& Ctrl = State.Payload.Controllers[HandIndex];
	if (!Ctrl.Connected)
	{
		return false;
	}

	const float EffectiveScale = InWorldToMetersScale > 0.0f ? InWorldToMetersScale : State.WorldToMetersScale;
	const float BaseScaleRatio = State.WorldToMetersScale > 0.0f ? (EffectiveScale / State.WorldToMetersScale) : 1.0f;

	if (PoseType == EXRControllerPoseType::Palm)
	{
		FQuat PalmRot;
		FVector PalmPos;
		float PalmRadius = 0.0f;
		if (GetHandKeypoint_TrackingSpace(HandIndex, EHandKeypoint::Palm, PalmRot, PalmPos, PalmRadius))
		{
			OutOrientation = PalmRot;
			OutPosition = PalmPos * BaseScaleRatio;
			return true;
		}
	}

	const FWebXRPosef& PrimaryPose = (PoseType == EXRControllerPoseType::Aim) ? Ctrl.AimPose : Ctrl.GripPose;
	const FWebXRPosef& FallbackPose = (PoseType == EXRControllerPoseType::Aim) ? Ctrl.GripPose : Ctrl.AimPose;
	const FWebXRPosef& Chosen = (PrimaryPose.ValidFlags & EWebXRPoseFlags::OrientationValid) ? PrimaryPose : FallbackPose;
	if ((Chosen.ValidFlags & EWebXRPoseFlags::OrientationValid) == 0u)
	{
		return false;
	}

	const FTransform RawTransform = WebXRMath::ToUETransform(Chosen, EffectiveScale);
	const FTransform TrackingTransform = ApplyBaseTransform(RawTransform, State.BaseOrientation, State.BasePosition, BaseScaleRatio);
	OutOrientation = TrackingTransform.GetRotation();
	OutPosition = TrackingTransform.GetTranslation();
	return true;
}

bool FWebXRHMD::GetHandKeypoint_TrackingSpace(
	int32 HandIndex,
	EHandKeypoint Keypoint,
	FQuat& OutOrientation,
	FVector& OutPosition,
	float& OutRadiusCm) const
{
	OutOrientation = FQuat::Identity;
	OutPosition = FVector::ZeroVector;
	OutRadiusCm = 0.0f;

	if (HandIndex < 0 || HandIndex >= static_cast<int32>(WebXRConstants::NumControllers))
	{
		return false;
	}

	const int32 KeypointIdx = static_cast<int32>(Keypoint);
	if (KeypointIdx < 0 || KeypointIdx >= EHandKeypointCount)
	{
		return false;
	}

	const FPipelinedFrameState State = CopyStateForCurrentThread();
	if (!State.bSessionActive || !State.bHasValidPayload)
	{
		return false;
	}

	const FWebXRHandSnapshot& Hand = State.Payload.Hands[HandIndex];
	if (!Hand.Active)
	{
		return false;
	}

	FTransform RawJointTransform = FTransform::Identity;
	float RawRadiusMeters = 0.01f;

	if (Keypoint == EHandKeypoint::Palm)
	{
		// WebXR Hand Input exposes 25 joints (0=wrist .. 24=pinky-tip); synthesize EHandKeypoint::Palm (index 0)
		// from middle-finger-metacarpal (10) and middle-finger-phalanx-proximal (11).
		constexpr uint32 MidMeta = 10u;
		constexpr uint32 MidProx = 11u;
		if ((Hand.JointValidMask & (1u << MidMeta)) == 0u)
		{
			return false;
		}
		const FWebXRJointPosef& JMeta = Hand.Joints[MidMeta];
		FVector PosCm = WebXRMath::ToUEPosition(JMeta.Position, State.WorldToMetersScale);
		if ((Hand.JointValidMask & (1u << MidProx)) != 0u)
		{
			const FVector ProxCm = WebXRMath::ToUEPosition(Hand.Joints[MidProx].Position, State.WorldToMetersScale);
			PosCm = 0.5 * (PosCm + ProxCm);
		}
		RawJointTransform = FTransform(WebXRMath::ToUEQuat(JMeta.Orientation), PosCm, FVector::OneVector);
		RawRadiusMeters = JMeta.Radius;
	}
	else
	{
		// EHandKeypoint 1..25 (Wrist..LittleTip) map 1:1 to WebXR joints 0..24.
		const uint32 WebXRJointIndex = static_cast<uint32>(KeypointIdx - 1);
		if (WebXRJointIndex >= WebXRConstants::NumHandJoints || (Hand.JointValidMask & (1u << WebXRJointIndex)) == 0u)
		{
			return false;
		}
		const FWebXRJointPosef& Joint = Hand.Joints[WebXRJointIndex];
		RawJointTransform = FTransform(
			WebXRMath::ToUEQuat(Joint.Orientation),
			WebXRMath::ToUEPosition(Joint.Position, State.WorldToMetersScale),
			FVector::OneVector);
		RawRadiusMeters = Joint.Radius;
	}

	const FTransform TrackingJoint = ApplyBaseTransform(RawJointTransform, State.BaseOrientation, State.BasePosition);
	OutOrientation = TrackingJoint.GetRotation();
	OutPosition = TrackingJoint.GetTranslation();
	OutRadiusCm = FMath::Max(RawRadiusMeters * State.WorldToMetersScale, 0.1f);
	return true;
}

void FWebXRHMD::GetMotionControllerState(
	UObject* WorldContext,
	const EXRSpaceType XRSpaceType,
	const EControllerHand Hand,
	const EXRControllerPoseType XRControllerPoseType,
	FXRMotionControllerState& MotionControllerState)
{
	MotionControllerState = FXRMotionControllerState();
	MotionControllerState.DeviceName = GetHMDName();
	MotionControllerState.ApplicationInstanceID = FApp::GetInstanceId();
	MotionControllerState.XRSpaceType = XRSpaceType;
	MotionControllerState.Hand = Hand;
	MotionControllerState.XRControllerPoseType = XRControllerPoseType;

	if (Hand != EControllerHand::Left && Hand != EControllerHand::Right)
	{
		return;
	}
	const int32 HandIndex = (Hand == EControllerHand::Right) ? 1 : 0;

	FQuat PoseQuat = FQuat::Identity;
	FVector PoseLoc = FVector::ZeroVector;
	const float Scale = GetWorldToMetersScale();
	if (!GetControllerPose_TrackingSpace(HandIndex, XRControllerPoseType, PoseQuat, PoseLoc, Scale))
	{
		return;
	}

	FQuat GripQuat = PoseQuat;
	FVector GripLoc = PoseLoc;
	if (XRControllerPoseType != EXRControllerPoseType::Grip)
	{
		GetControllerPose_TrackingSpace(HandIndex, EXRControllerPoseType::Grip, GripQuat, GripLoc, Scale);
	}

	const FTransform TrackingToWorld = GetTrackingToWorldTransform();
	MotionControllerState.bValid = true;
	MotionControllerState.TrackingStatus = ETrackingStatus::Tracked;
	MotionControllerState.GripUnrealSpaceLocation = TrackingToWorld.TransformPosition(GripLoc);
	MotionControllerState.GripUnrealSpaceRotation = TrackingToWorld.TransformRotation(GripQuat);

	if (XRSpaceType == EXRSpaceType::UnrealWorldSpace)
	{
		MotionControllerState.ControllerLocation = TrackingToWorld.TransformPosition(PoseLoc);
		MotionControllerState.ControllerRotation = TrackingToWorld.TransformRotation(PoseQuat);
	}
	else
	{
		MotionControllerState.ControllerLocation = PoseLoc;
		MotionControllerState.ControllerRotation = PoseQuat;
	}
}

void FWebXRHMD::GetHandTrackingState(
	UObject* WorldContext,
	const EXRSpaceType XRSpaceType,
	const EControllerHand Hand,
	FXRHandTrackingState& HandTrackingState)
{
	HandTrackingState = FXRHandTrackingState();
	HandTrackingState.DeviceName = GetHMDName();
	HandTrackingState.ApplicationInstanceID = FApp::GetInstanceId();
	HandTrackingState.XRSpaceType = XRSpaceType;
	HandTrackingState.Hand = Hand;

	if (Hand != EControllerHand::Left && Hand != EControllerHand::Right)
	{
		return;
	}

	const int32 HandIndex = (Hand == EControllerHand::Right) ? 1 : 0;
	HandTrackingState.HandKeyLocations.SetNumZeroed(EHandKeypointCount);
	HandTrackingState.HandKeyRotations.Init(FQuat::Identity, EHandKeypointCount);
	HandTrackingState.HandKeyRadii.SetNumZeroed(EHandKeypointCount);

	const FTransform TrackingToWorld = GetTrackingToWorldTransform();
	int32 ValidCount = 0;
	for (int32 KeyIdx = 0; KeyIdx < EHandKeypointCount; ++KeyIdx)
	{
		FQuat Rot;
		FVector Loc;
		float RadiusCm = 0.0f;
		if (GetHandKeypoint_TrackingSpace(HandIndex, static_cast<EHandKeypoint>(KeyIdx), Rot, Loc, RadiusCm))
		{
			if (XRSpaceType == EXRSpaceType::UnrealWorldSpace)
			{
				HandTrackingState.HandKeyLocations[KeyIdx] = TrackingToWorld.TransformPosition(Loc);
				HandTrackingState.HandKeyRotations[KeyIdx] = TrackingToWorld.TransformRotation(Rot);
			}
			else
			{
				HandTrackingState.HandKeyLocations[KeyIdx] = Loc;
				HandTrackingState.HandKeyRotations[KeyIdx] = Rot;
			}
			HandTrackingState.HandKeyRadii[KeyIdx] = RadiusCm;
			++ValidCount;
		}
	}

	if (ValidCount > 0)
	{
		HandTrackingState.bValid = true;
		HandTrackingState.TrackingStatus = ETrackingStatus::Tracked;
	}
}

bool FWebXRHMD::GetCurrentInteractionProfile(const EControllerHand Hand, FString& InteractionProfile)
{
	const FPipelinedFrameState State = CopyStateForCurrentThread();
	if (!State.bSessionActive || !State.bHasValidPayload)
	{
		return false;
	}
	uint32 ProfileId = State.Payload.InteractionProfileId;
	if (Hand == EControllerHand::Left && State.Payload.Controllers[0].Connected)
	{
		ProfileId = State.Payload.Controllers[0].ProfileId;
	}
	else if (Hand == EControllerHand::Right && State.Payload.Controllers[1].Connected)
	{
		ProfileId = State.Payload.Controllers[1].ProfileId;
	}

	switch (static_cast<EWebXRInteractionProfile>(ProfileId))
	{
	case EWebXRInteractionProfile::OculusTouch:
		InteractionProfile = TEXT("/interaction_profiles/oculus/touch_controller");
		break;
	case EWebXRInteractionProfile::ValveIndex:
		InteractionProfile = TEXT("/interaction_profiles/valve/index_controller");
		break;
	case EWebXRInteractionProfile::HTCVive:
		InteractionProfile = TEXT("/interaction_profiles/htc/vive_controller");
		break;
	case EWebXRInteractionProfile::MixedReality:
		InteractionProfile = TEXT("/interaction_profiles/microsoft/motion_controller");
		break;
	case EWebXRInteractionProfile::HandPinch:
		InteractionProfile = TEXT("/interaction_profiles/ext/hand_interaction_ext");
		break;
	default:
		InteractionProfile = TEXT("/interaction_profiles/khr/simple_controller");
		break;
	}
	return true;
}

bool FWebXRHMD::IsHMDConnected()
{
	if (!SharedState)
	{
		return false;
	}
	const uint32 Caps = SharedState->CapabilityFlags.load(std::memory_order_acquire);
	const bool bProbesFinished = (Caps & EWebXRCapabilityFlags::VRProbeComplete) != 0u &&
								 (Caps & EWebXRCapabilityFlags::ARProbeComplete) != 0u;
	if (!bProbesFinished)
	{
		// While async navigator.xr.isSessionSupported() promises are still in flight at startup,
		// report connected if navigator.xr exists so UEngine::InitializeHMDDevice binds WebXRHMD.
		return (Caps & EWebXRCapabilityFlags::NavigatorXRPresent) != 0u;
	}
	return (Caps & (EWebXRCapabilityFlags::VRSupported | EWebXRCapabilityFlags::ARSupported)) != 0u;
}

bool FWebXRHMD::IsHMDEnabled() const
{
	return bHMDEnabled.load(std::memory_order_acquire);
}

EHMDWornState::Type FWebXRHMD::GetHMDWornState()
{
	if (!SharedState || SharedState->SessionActive.load(std::memory_order_acquire) == 0u)
	{
		return EHMDWornState::NotWorn;
	}
	const EWebXRSessionState SessState = static_cast<EWebXRSessionState>(SharedState->SessionState.load(std::memory_order_acquire));
	return (SessState == EWebXRSessionState::Visible || SessState == EWebXRSessionState::VisibleBlurred)
		? EHMDWornState::Worn
		: EHMDWornState::NotWorn;
}

void FWebXRHMD::EnableHMD(bool bEnable)
{
	bHMDEnabled.store(bEnable, std::memory_order_release);
	if (!bEnable)
	{
		EnableStereo(false);
	}
}

bool FWebXRHMD::GetHMDMonitorInfo(MonitorInfo& MonitorDesc)
{
	const FIntPoint IdealSize = GetIdealRenderTargetSize();
	MonitorDesc.MonitorName = TEXT("WebXRHMD");
	MonitorDesc.MonitorId = 0;
	MonitorDesc.DesktopX = 0;
	MonitorDesc.DesktopY = 0;
	MonitorDesc.ResolutionX = IdealSize.X;
	MonitorDesc.ResolutionY = IdealSize.Y;
	MonitorDesc.WindowSizeX = IdealSize.X;
	MonitorDesc.WindowSizeY = IdealSize.Y;
	MonitorDesc.bShouldTestResolution = false;
	return true;
}

void FWebXRHMD::GetFieldOfView(float& InOutHFOVInDegrees, float& InOutVFOVInDegrees) const
{
	const FPipelinedFrameState State = CopyStateForCurrentThread();
	if (State.bSessionActive && State.bHasValidPayload && (State.Payload.Flags & EWebXRFrameFlags::ViewsValid) != 0u)
	{
		const float TanLeft = FMath::Min(State.Payload.Eyes[0].FovTan[0], State.Payload.Eyes[1].FovTan[0]);
		const float TanRight = FMath::Max(State.Payload.Eyes[0].FovTan[1], State.Payload.Eyes[1].FovTan[1]);
		const float TanUp = FMath::Max(State.Payload.Eyes[0].FovTan[2], State.Payload.Eyes[1].FovTan[2]);
		const float TanDown = FMath::Min(State.Payload.Eyes[0].FovTan[3], State.Payload.Eyes[1].FovTan[3]);
		InOutHFOVInDegrees = FMath::RadiansToDegrees(FMath::Atan(TanRight) - FMath::Atan(TanLeft));
		InOutVFOVInDegrees = FMath::RadiansToDegrees(FMath::Atan(TanUp) - FMath::Atan(TanDown));
		return;
	}
	InOutHFOVInDegrees = 90.0f;
	InOutVFOVInDegrees = 90.0f;
}

void FWebXRHMD::SetClippingPlanes(float NCP, float FCP)
{
	if (NCP > 0.0f)
	{
		NearClippingPlaneCm = NCP;
	}
}

void FWebXRHMD::SetInterpupillaryDistance(float NewInterpupillaryDistance)
{
	InterpupillaryDistanceMeters = FMath::Clamp(NewInterpupillaryDistance, 0.040f, 0.085f);
}

float FWebXRHMD::GetInterpupillaryDistance() const
{
	const FPipelinedFrameState State = CopyStateForCurrentThread();
	if (State.bSessionActive && State.bHasValidPayload && (State.Payload.Flags & EWebXRFrameFlags::ViewsValid) != 0u)
	{
		const FVector LeftMeters = WebXRMath::ToUEPosition(State.Payload.Eyes[0].Pose.Position, 1.0f);
		const FVector RightMeters = WebXRMath::ToUEPosition(State.Payload.Eyes[1].Pose.Position, 1.0f);
		const float Measured = static_cast<float>(FVector::Dist(LeftMeters, RightMeters));
		if (Measured >= 0.03f && Measured <= 0.10f)
		{
			return Measured;
		}
	}
	return InterpupillaryDistanceMeters;
}

float FWebXRHMD::GetPixelDenity() const
{
	return PixelDensity;
}

void FWebXRHMD::SetPixelDensity(const float NewDensity)
{
	PixelDensity = FMath::Clamp(NewDensity, PixelDensityMin, PixelDensityMax);
}

FIntPoint FWebXRHMD::GetIdealRenderTargetSize() const
{
	const uint32 MaxEyeDim = static_cast<uint32>(FMath::Clamp(CVarWebXRMaxEyeDimension.GetValueOnAnyThread(), 256, 4096));
	uint32 EyeW = WebXRConstants::DefaultEyeWidth;
	uint32 EyeH = WebXRConstants::DefaultEyeHeight;
	if (SharedState)
	{
		const uint32 RecW = SharedState->RecommendedEyeWidth.load(std::memory_order_relaxed);
		const uint32 RecH = SharedState->RecommendedEyeHeight.load(std::memory_order_relaxed);
		if (RecW > 0u && RecH > 0u)
		{
			EyeW = FMath::Clamp(RecW, 64u, MaxEyeDim);
			EyeH = FMath::Clamp(RecH, 64u, MaxEyeDim);
		}
	}
	EyeW = Align(EyeW, 2u);
	EyeH = Align(EyeH, 2u);
	return FIntPoint(static_cast<int32>(EyeW * 2u), static_cast<int32>(EyeH));
}

FIntRect FWebXRHMD::GetFullFlatEyeRect_RenderThread(const FRHITextureDesc& EyeTexture) const
{
	// Left eye occupies the left half [0, 0, Width / 2, Height] of our Dual-View Split-Viewport 2*EyeW x EyeH target.
	return FIntRect(0, 0, FMath::Max(1, EyeTexture.Extent.X / 2), FMath::Max(1, EyeTexture.Extent.Y));
}

bool FWebXRHMD::IsStereoEnabled() const
{
	return bStereoEnabled.load(std::memory_order_acquire) && bHMDEnabled.load(std::memory_order_acquire);
}

bool FWebXRHMD::IsStereoEnabledOnNextFrame() const
{
	return IsWebXRSessionActive() && bHMDEnabled.load(std::memory_order_acquire);
}

bool FWebXRHMD::EnableStereo(bool bStereo)
{
	if (!bStereo)
	{
		ExitWebXRSession();
#if PLATFORM_WASM
		if (CVarWebXRShowEnterButton.GetValueOnAnyThread() == 0)
		{
			UE::WebXR::Bridge::DisarmButtonAsync();
		}
#endif
		return false;
	}

	if (!bHMDEnabled.load(std::memory_order_acquire))
	{
		return false;
	}

	if (IsWebXRSessionActive())
	{
		bStereoEnabled.store(true, std::memory_order_release);
		return true;
	}

	// WebXR requires transient user activation for navigator.xr.requestSession().
	// Launch immediately if user activation is active, or arm the DOM user-gesture launcher while keeping 2D mono rendering alive until session starts.
	RequestWebXRSession(bRequestedARMode);
	return IsStereoEnabled();
}

int32 FWebXRHMD::GetDesiredNumberOfViews(bool bStereoRequested) const
{
	return bStereoRequested ? 2 : 1;
}

EStereoscopicPass FWebXRHMD::GetViewPassForIndex(bool bStereoRequested, int32 ViewIndex) const
{
	if (!bStereoRequested)
	{
		return EStereoscopicPass::eSSP_FULL;
	}
	return (ViewIndex == eSSE_LEFT_EYE) ? EStereoscopicPass::eSSP_PRIMARY : EStereoscopicPass::eSSP_SECONDARY;
}

void FWebXRHMD::AdjustViewRect(int32 ViewIndex, int32& X, int32& Y, uint32& SizeX, uint32& SizeY) const
{
	if (!IsStereoEnabled())
	{
		return;
	}

	const FPipelinedFrameState State = CopyStateForCurrentThread();
	const uint32 EyeW = FMath::Max(64u, State.EyeRenderWidth);
	const uint32 EyeH = FMath::Max(64u, State.EyeRenderHeight);

	X = (ViewIndex == eSSE_RIGHT_EYE) ? static_cast<int32>(EyeW) : 0;
	Y = 0;
	SizeX = EyeW;
	SizeY = EyeH;
}

void FWebXRHMD::SetFinalViewRect(FRHICommandListImmediate& RHICmdList, const int32 ViewIndex, const FIntRect& FinalViewRect)
{
}

FMatrix FWebXRHMD::GetStereoProjectionMatrix(const int32 ViewIndex) const
{
	const FPipelinedFrameState State = CopyStateForCurrentThread();
	const float ZNear = FMath::Max(GNearClippingPlane_RenderThread > 0.0f ? GNearClippingPlane_RenderThread : NearClippingPlaneCm, 0.1f);

	if (State.bSessionActive && State.bHasValidPayload && (State.Payload.Flags & EWebXRFrameFlags::ViewsValid) != 0u)
	{
		if (ViewIndex == eSSE_MONOSCOPIC)
		{
			const float TanLeft = FMath::Min(State.Payload.Eyes[0].FovTan[0], State.Payload.Eyes[1].FovTan[0]);
			const float TanRight = FMath::Max(State.Payload.Eyes[0].FovTan[1], State.Payload.Eyes[1].FovTan[1]);
			const float TanUp = FMath::Max(State.Payload.Eyes[0].FovTan[2], State.Payload.Eyes[1].FovTan[2]);
			const float TanDown = FMath::Min(State.Payload.Eyes[0].FovTan[3], State.Payload.Eyes[1].FovTan[3]);
			return WebXRMath::BuildReverseZProjectionMatrix(TanLeft, TanRight, TanUp, TanDown, ZNear);
		}

		const int32 ClampedIndex = (ViewIndex == eSSE_RIGHT_EYE) ? 1 : 0;
		const float* FovTan = State.Payload.Eyes[ClampedIndex].FovTan;
		return WebXRMath::BuildReverseZProjectionMatrix(FovTan[0], FovTan[1], FovTan[2], FovTan[3], ZNear);
	}

	return WebXRMath::BuildReverseZProjectionMatrix(-1.0f, 1.0f, 1.0f, -1.0f, ZNear);
}

void FWebXRHMD::GetEyeRenderParams_RenderThread(
	const FHeadMountedDisplayPassContext& Context,
	FVector2D& EyeToSrcUVScaleValue,
	FVector2D& EyeToSrcUVOffsetValue) const
{
	if (Context.View.StereoViewIndex == eSSE_LEFT_EYE)
	{
		EyeToSrcUVScaleValue = FVector2D(0.5, 1.0);
		EyeToSrcUVOffsetValue = FVector2D(0.0, 0.0);
	}
	else
	{
		EyeToSrcUVScaleValue = FVector2D(0.5, 1.0);
		EyeToSrcUVOffsetValue = FVector2D(0.5, 0.0);
	}
}

void FWebXRHMD::RenderTexture_RenderThread(
	FRDGBuilder& GraphBuilder,
	FRDGTextureRef BackBuffer,
	FRDGTextureRef SrcTexture,
	FVector2f WindowSize) const
{
	if (CVarWebXRSpectatorMirror.GetValueOnRenderThread() == 0)
	{
		return;
	}
	if (SpectatorScreenController.IsValid())
	{
		SpectatorScreenController->RenderSpectatorScreen_RenderThread(GraphBuilder, BackBuffer, SrcTexture, nullptr, WindowSize);
	}
}

bool FWebXRHMD::ShouldUseSeparateRenderTarget() const
{
	return IsStereoEnabled() && RenderBridge.IsValid();
}

void FWebXRHMD::CalculateRenderTargetSize(const FViewport& Viewport, uint32& InOutSizeX, uint32& InOutSizeY)
{
	if (!ShouldUseSeparateRenderTarget())
	{
		return;
	}

	const FPipelinedFrameState State = CopyStateForCurrentThread();
	const uint32 EyeW = FMath::Max(64u, Align(State.EyeRenderWidth, 2u));
	const uint32 EyeH = FMath::Max(64u, Align(State.EyeRenderHeight, 2u));
	InOutSizeX = EyeW * 2u;
	InOutSizeY = EyeH;
}

bool FWebXRHMD::NeedReAllocateViewportRenderTarget(const FViewport& Viewport)
{
	check(IsInGameThread());
	if (!ShouldUseSeparateRenderTarget())
	{
		return false;
	}

	uint32 DesiredX = 0;
	uint32 DesiredY = 0;
	CalculateRenderTargetSize(Viewport, DesiredX, DesiredY);
	const FIntPoint CurrentRTSize = Viewport.GetRenderTargetTextureSizeXY();
	return (CurrentRTSize.X != static_cast<int32>(DesiredX)) ||
		   (CurrentRTSize.Y != static_cast<int32>(DesiredY)) ||
		   (AllocatedSwapchainSize != FIntPoint(static_cast<int32>(DesiredX), static_cast<int32>(DesiredY)));
}

bool FWebXRHMD::AllocateRenderTargetTextures(
	FRHICommandListBase& RHICmdList,
	uint32 SizeX,
	uint32 SizeY,
	uint8 Format,
	uint32 NumLayers,
	ETextureCreateFlags Flags,
	ETextureCreateFlags TargetableTextureFlags,
	TArray<FTextureRHIRef>& OutTargetableTextures,
	TArray<FTextureRHIRef>& OutShaderResourceTextures,
	uint32 NumSamples)
{
	check(IsInRenderingThread());

	if (!ShouldUseSeparateRenderTarget() || SizeX == 0u || SizeY == 0u)
	{
		return false;
	}

	// WebXR projection layers expect 8-bit sRGB-encoded color targets; fall back from 10-bit/float scene targets to PF_B8G8R8A8.
	EPixelFormat SwapchainFormat = static_cast<EPixelFormat>(Format);
	if (SwapchainFormat != PF_B8G8R8A8 && SwapchainFormat != PF_R8G8B8A8)
	{
		SwapchainFormat = PF_B8G8R8A8;
	}

	ETextureCreateFlags UnifiedFlags =
		Flags |
		TargetableTextureFlags |
		ETextureCreateFlags::RenderTargetable |
		ETextureCreateFlags::ShaderResource |
		ETextureCreateFlags::ResolveTargetable |
		ETextureCreateFlags::Dynamic;

	// Desktop SM5 tonemapper outputs display-encoded sRGB directly; mobile ES3_1 without Mobile HDR uses hardware sRGB encode.
	if (IsMobileColorsRGB() && IsMobilePlatform(GMaxRHIShaderPlatform))
	{
		UnifiedFlags |= ETextureCreateFlags::SRGB;
	}

	TArray<FTextureRHIRef> SwapchainTextures;
	SwapchainTextures.Reserve(SwapchainBufferCount);
	for (uint32 BufferIdx = 0u; BufferIdx < SwapchainBufferCount; ++BufferIdx)
	{
		const FRHITextureCreateDesc Desc =
			FRHITextureCreateDesc::Create2D(TEXT("WebXRColorSwapchain"), static_cast<int32>(SizeX), static_cast<int32>(SizeY), SwapchainFormat)
			.SetNumMips(1)
			.SetNumSamples(1)
			.SetFlags(UnifiedFlags)
			.SetClearValue(FClearValueBinding::Transparent)
			.SetInitialState(ERHIAccess::SRVMask);

		FTextureRHIRef Tex = RHICmdList.CreateTexture(Desc);
		if (!Tex.IsValid())
		{
			UE_LOG(LogWebXRHMD, Error, TEXT("Failed to allocate WebXR stereo swapchain texture %u (%ux%u, format=%d)."), BufferIdx, SizeX, SizeY, static_cast<int32>(SwapchainFormat));
			return false;
		}
		SwapchainTextures.Add(MoveTemp(Tex));
	}

	FTextureRHIRef InitialTexture = SwapchainTextures[0];
	OutTargetableTextures = SwapchainTextures;
	OutShaderResourceTextures = SwapchainTextures;

	ColorSwapchain = CreateXRSwapChain(MoveTemp(SwapchainTextures), InitialTexture);
	ActualColorSwapchainFormat = SwapchainFormat;
	AllocatedSwapchainSize = FIntPoint(static_cast<int32>(SizeX), static_cast<int32>(SizeY));

	{
		FWriteScopeLock Lock(GameStateLock);
		CachedSwapchainTextures_GT = OutTargetableTextures;
		CurrentSwapchainIndex_GT = 0;
	}

	if (RenderBridge.IsValid())
	{
		RenderBridge->SetActiveColorTexture_RenderThread(InitialTexture);
	}

	UE_LOG(LogWebXRHMD, Log, TEXT("Allocated %u-buffer WebXR stereo swapchain (%ux%u, %s)."),
		SwapchainBufferCount, SizeX, SizeY, GPixelFormats[SwapchainFormat].Name);
	return true;
}

int32 FWebXRHMD::AcquireColorTexture()
{
	check(IsInGameThread());
	FTextureRHIRef PickedTexture;
	int32 PickedIndex = 0;
	{
		FWriteScopeLock Lock(GameStateLock);
		const int32 NumTextures = CachedSwapchainTextures_GT.Num();
		if (NumTextures <= 0)
		{
			return 0;
		}
		CurrentSwapchainIndex_GT = (CurrentSwapchainIndex_GT + 1) % NumTextures;
		PickedIndex = CurrentSwapchainIndex_GT;
		PickedTexture = CachedSwapchainTextures_GT[PickedIndex];
	}

	if (PickedTexture.IsValid() && RenderBridge.IsValid())
	{
		ENQUEUE_RENDER_COMMAND(WebXRAcquireColorTexture)([Bridge = RenderBridge, PickedTexture](FRHICommandListImmediate&)
		{
			Bridge->SetActiveColorTexture_RenderThread(PickedTexture);
		});
	}
	return PickedIndex;
}

void FWebXRHMD::SetupViewFamily(FSceneViewFamily& InViewFamily)
{
	InViewFamily.EngineShowFlags.MotionBlur = 0;
	InViewFamily.EngineShowFlags.HMDDistortion = false;
	InViewFamily.EngineShowFlags.StereoRendering = IsStereoEnabled();
}

void FWebXRHMD::SetupView(FSceneViewFamily& InViewFamily, FSceneView& InView)
{
}

void FWebXRHMD::BeginRenderViewFamily(FSceneViewFamily& InViewFamily)
{
}

void FWebXRHMD::PreRenderView_RenderThread(FRDGBuilder& GraphBuilder, FSceneView& InView)
{
}

void FWebXRHMD::PreRenderViewFamily_RenderThread(FRDGBuilder& GraphBuilder, FSceneViewFamily& InViewFamily)
{
}

bool FWebXRHMD::IsActiveThisFrame_Internal(const FSceneViewExtensionContext& Context) const
{
	return FHMDSceneViewExtension::IsActiveThisFrame_Internal(Context) && IsStereoEnabled();
}
