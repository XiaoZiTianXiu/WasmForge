// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "HAL/CriticalSection.h"
#include "HeadMountedDisplayBase.h"
#include "Misc/ScopeRWLock.h"
#include "SceneViewExtension.h"
#include "Slate/SlateViewportProvider.h"
#include "XRRenderTargetManager.h"
#include "XRSwapChain.h"
#include "WebXRSharedState.h"

class FSceneView;
class FSceneViewFamily;
class FWebXRMotionController;
class FWebXRRenderBridge;
class SWindow;

DECLARE_LOG_CATEGORY_EXTERN(LogWebXRHMD, Log, All);

/**
 * Wasm WebXR Head-Mounted Display & Dual-View Split-Viewport Stereo implementation.
 *
 * Renders View 0 (eSSE_LEFT_EYE, eSSP_PRIMARY) to [0, 0, EyeW, EyeH] and View 1 (eSSE_RIGHT_EYE, eSSP_SECONDARY)
 * to [EyeW, 0, EyeW, EyeH] of a 3-buffered 2*EyeW x EyeH FXRSwapChain across WebGPU shader platforms
 * without requiring WGSL multi-viewport or vertex-shader layer extensions.
 */
class FWebXRHMD final
	: public FHeadMountedDisplayBase
	, public FXRRenderTargetManager
	, public FHMDSceneViewExtension
{
public:
	static constexpr int32 LeftControllerDeviceId = 1;
	static constexpr int32 RightControllerDeviceId = 2;
	static constexpr uint32 SwapchainBufferCount = 3u;

	struct FPipelinedFrameState
	{
		FWebXRFramePayload Payload = {};
		FQuat BaseOrientation = FQuat::Identity;
		FVector BasePosition = FVector::ZeroVector;
		float WorldToMetersScale = 100.0f;
		float PixelDensity = 1.0f;
		uint32 EyeRenderWidth = WebXRConstants::DefaultEyeWidth;
		uint32 EyeRenderHeight = WebXRConstants::DefaultEyeHeight;
		bool bSessionActive = false;
		bool bHasValidPayload = false;
	};

	FWebXRHMD(const FAutoRegister& AutoRegister, FWebXRSharedState* InSharedState, TRefCountPtr<FWebXRRenderBridge> InRenderBridge);
	virtual ~FWebXRHMD() override;

	bool IsInitialized() const { return SharedState != nullptr && RenderBridge.IsValid(); }
	bool IsWebXRSessionActive() const;
	TSharedPtr<FWebXRMotionController, ESPMode::ThreadSafe> GetMotionController() const { return MotionController; }

	bool RequestWebXRSession(bool bInAR);
	void ExitWebXRSession();
	void OnFinishRendering_RHIThread();

	/** Queries used by FWebXRMotionController on GameThread. */
	bool GetControllerSnapshot_GameThread(int32 HandIndex, FWebXRControllerSnapshot& OutSnapshot) const;
	bool GetControllerPose_TrackingSpace(int32 HandIndex, EXRControllerPoseType PoseType, FQuat& OutOrientation, FVector& OutPosition, float InWorldToMetersScale) const;
	bool GetHandKeypoint_TrackingSpace(int32 HandIndex, EHandKeypoint Keypoint, FQuat& OutOrientation, FVector& OutPosition, float& OutRadiusCm) const;

	// IXRTrackingSystem interface
	virtual FName GetSystemName() const override;
	virtual int32 GetXRSystemFlags() const override;
	virtual FString GetVersionString() const override;
	virtual bool DoesSupportPositionalTracking() const override { return true; }
	virtual bool DoesSupportLateUpdate() const override { return true; }
	virtual bool DoesSupportLateProjectionUpdate() const override { return true; }
	virtual bool HasValidTrackingPosition() override;
	virtual bool EnumerateTrackedDevices(TArray<int32>& OutDevices, EXRTrackedDeviceType Type = EXRTrackedDeviceType::Any) override;
	virtual EXRTrackedDeviceType GetTrackedDeviceType(int32 DeviceId) const override;
	virtual bool IsTracking(int32 DeviceId) override;
	virtual bool GetCurrentPose(int32 DeviceId, FQuat& CurrentOrientation, FVector& CurrentPosition) override;
	virtual bool GetRelativeEyePose(int32 DeviceId, int32 ViewIndex, FQuat& OutOrientation, FVector& OutPosition) override;
	virtual void SetTrackingOrigin(EHMDTrackingOrigin::Type NewOrigin) override;
	virtual EHMDTrackingOrigin::Type GetTrackingOrigin() const override;
	virtual bool GetFloorToEyeTrackingTransform(FTransform& OutFloorToEye) const override;
	virtual FVector2D GetPlayAreaBounds(EHMDTrackingOrigin::Type Origin) const override;
	virtual bool GetPlayAreaRect(FTransform& OutTransform, FVector2D& OutRect) const override;
	virtual float GetWorldToMetersScale() const override;
	virtual void ResetOrientationAndPosition(float Yaw = 0.0f) override;
	virtual void ResetOrientation(float Yaw = 0.0f) override;
	virtual void ResetPosition() override;
	virtual void SetBaseRotation(const FRotator& InBaseRotation) override;
	virtual FRotator GetBaseRotation() const override;
	virtual void SetBaseOrientation(const FQuat& InBaseOrientation) override;
	virtual FQuat GetBaseOrientation() const override;
	virtual void SetBasePosition(const FVector& InBasePosition) override;
	virtual FVector GetBasePosition() const override;
	virtual IHeadMountedDisplay* GetHMDDevice() override { return this; }
	virtual TSharedPtr<IStereoRendering, ESPMode::ThreadSafe> GetStereoRenderingDevice() override { return SharedThis(this); }
	virtual void OnBeginPlay(FWorldContext& InWorldContext) override;
	virtual void OnEndPlay(FWorldContext& InWorldContext) override;
	virtual bool OnStartGameFrame(FWorldContext& WorldContext) override;
	virtual bool OnEndGameFrame(FWorldContext& WorldContext) override;
	virtual void OnBeginRendering_GameThread(FSceneViewFamily& InViewFamily) override;
	virtual void OnBeginRendering_RenderThread(FRDGBuilder& GraphBuilder, FSceneViewFamily& ViewFamily) override;
	virtual void GetMotionControllerState(UObject* WorldContext, const EXRSpaceType XRSpaceType, const EControllerHand Hand, const EXRControllerPoseType XRControllerPoseType, FXRMotionControllerState& MotionControllerState) override;
	virtual void GetHandTrackingState(UObject* WorldContext, const EXRSpaceType XRSpaceType, const EControllerHand Hand, FXRHandTrackingState& HandTrackingState) override;
	virtual bool GetCurrentInteractionProfile(const EControllerHand Hand, FString& InteractionProfile) override;

	// IHeadMountedDisplay interface
	virtual bool IsHMDConnected() override;
	virtual bool IsHMDEnabled() const override;
	virtual EHMDWornState::Type GetHMDWornState() override;
	virtual void EnableHMD(bool bEnable = true) override;
	virtual FName GetHMDName() const override;
	virtual bool GetHMDMonitorInfo(MonitorInfo& MonitorDesc) override;
	virtual void GetFieldOfView(float& InOutHFOVInDegrees, float& InOutVFOVInDegrees) const override;
	virtual void SetClippingPlanes(float NCP, float FCP) override;
	virtual void SetInterpupillaryDistance(float NewInterpupillaryDistance) override;
	virtual float GetInterpupillaryDistance() const override;
	virtual bool GetHMDDistortionEnabled(EShadingPath ShadingPath) const override { return false; }
	virtual bool IsChromaAbCorrectionEnabled() const override { return false; }
	virtual float GetPixelDenity() const override;
	virtual void SetPixelDensity(const float NewDensity) override;
	virtual FIntPoint GetIdealRenderTargetSize() const override;
	virtual FIntRect GetFullFlatEyeRect_RenderThread(const FRHITextureDesc& EyeTexture) const override;

	// IStereoRendering interface
	virtual bool IsStereoEnabled() const override;
	virtual bool IsStereoEnabledOnNextFrame() const override;
	virtual bool EnableStereo(bool bStereo = true) override;
	virtual int32 GetDesiredNumberOfViews(bool bStereoRequested) const override;
	virtual EStereoscopicPass GetViewPassForIndex(bool bStereoRequested, int32 ViewIndex) const override;
	virtual uint32 GetLODViewIndex() const override { return 0u; }
	virtual void AdjustViewRect(int32 ViewIndex, int32& X, int32& Y, uint32& SizeX, uint32& SizeY) const override;
	virtual void SetFinalViewRect(FRHICommandListImmediate& RHICmdList, const int32 ViewIndex, const FIntRect& FinalViewRect) override;
	virtual FMatrix GetStereoProjectionMatrix(const int32 ViewIndex) const override;
	virtual void GetEyeRenderParams_RenderThread(const FHeadMountedDisplayPassContext& Context, FVector2D& EyeToSrcUVScaleValue, FVector2D& EyeToSrcUVOffsetValue) const override;
	virtual IStereoRenderTargetManager* GetRenderTargetManager() override { return this; }
	virtual void RenderTexture_RenderThread(FRDGBuilder& GraphBuilder, FRDGTextureRef BackBuffer, FRDGTextureRef SrcTexture, FVector2f WindowSize) const override;

	// IStereoRenderTargetManager / FXRRenderTargetManager interface
	virtual bool ShouldUseSeparateRenderTarget() const override;
	virtual void CalculateRenderTargetSize(const FViewport& Viewport, uint32& InOutSizeX, uint32& InOutSizeY) override;
	virtual bool NeedReAllocateViewportRenderTarget(const FViewport& Viewport) override;
	virtual bool AllocateRenderTargetTextures(FRHICommandListBase& RHICmdList, uint32 SizeX, uint32 SizeY, uint8 Format, uint32 NumLayers, ETextureCreateFlags Flags, ETextureCreateFlags TargetableTextureFlags, TArray<FTextureRHIRef>& OutTargetableTextures, TArray<FTextureRHIRef>& OutShaderResourceTextures, uint32 NumSamples = 1) override;
	virtual int32 AcquireColorTexture() override;
	virtual EPixelFormat GetActualColorSwapchainFormat() const override { return ActualColorSwapchainFormat; }

	// ISceneViewExtension / FHMDSceneViewExtension interface
	virtual void SetupViewFamily(FSceneViewFamily& InViewFamily) override;
	virtual void SetupView(FSceneViewFamily& InViewFamily, FSceneView& InView) override;
	virtual void BeginRenderViewFamily(FSceneViewFamily& InViewFamily) override;
	virtual void PreRenderView_RenderThread(FRDGBuilder& GraphBuilder, FSceneView& InView) override;
	virtual void PreRenderViewFamily_RenderThread(FRDGBuilder& GraphBuilder, FSceneViewFamily& InViewFamily) override;
	virtual bool IsActiveThisFrame_Internal(const FSceneViewExtensionContext& Context) const override;

protected:
	virtual bool PopulateAnalyticsAttributes(TArray<struct FAnalyticsEventAttribute>& EventAttributes) override { return false; }

private:
	void EnsureSlatePresentHookRegistered();
	void OnBackBufferReadyToPresent(SWindow& Window, ISlateViewportProvider& ViewportProvider);
	void Recenter(EOrientPositionSelector::Type Selector, float Yaw);
	void LatchSharedStateInto(FPipelinedFrameState& TargetState, float InWorldToMetersScale);
	FPipelinedFrameState CopyStateForCurrentThread() const;
	static FTransform ApplyBaseTransform(const FTransform& RawTrackingTransform, const FQuat& InBaseOrientation, const FVector& InBasePosition, float ScaleRatio = 1.0f);
	int32 BuildFeatureRequestMask() const;

	FWebXRSharedState* SharedState = nullptr;
	TRefCountPtr<FWebXRRenderBridge> RenderBridge;
	TSharedPtr<FWebXRMotionController, ESPMode::ThreadSafe> MotionController;

	mutable FRWLock GameStateLock;
	mutable FRWLock RenderStateLock;
	FPipelinedFrameState PipelinedStateGame;
	FPipelinedFrameState PipelinedStateRender;

	FXRSwapChainPtr ColorSwapchain;
	TArray<FTextureRHIRef> CachedSwapchainTextures_GT;
	int32 CurrentSwapchainIndex_GT = -1;
	FIntPoint AllocatedSwapchainSize = FIntPoint::ZeroValue;
	EPixelFormat ActualColorSwapchainFormat = PF_B8G8R8A8;

	FQuat BaseOrientation = FQuat::Identity;
	FVector BasePosition = FVector::ZeroVector;
	EHMDTrackingOrigin::Type TrackingOrigin = EHMDTrackingOrigin::LocalFloor;
	float CachedWorldToMetersScale = 100.0f;
	float PixelDensity = 1.0f;
	float InterpupillaryDistanceMeters = 0.064f;
	float NearClippingPlaneCm = 10.0f;

	std::atomic<bool> bHMDEnabled { true };
	std::atomic<bool> bStereoEnabled { false };
	bool bPendingSessionRequest = false;
	bool bRequestedARMode = false;
	bool bSlatePresentHookRegistered = false;
	bool bAutoArmedLauncherButton = false;

	FAutoConsoleCommand CmdEnterVR;
	FAutoConsoleCommand CmdEnterAR;
	FAutoConsoleCommand CmdExitXR;
	FAutoConsoleCommand CmdStatus;
};
