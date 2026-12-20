// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "GenericPlatform/IInputInterface.h"
#include "HeadMountedDisplayTypes.h"
#include "IHapticDevice.h"
#include "IInputDevice.h"
#include "XRMotionControllerBase.h"
#include "WebXRSharedState.h"

class FWebXRHMD;

/**
 * WebXR 6DoF motion controller, 25-joint articulated hand tracker, and haptic feedback device.
 *
 * Registers the "MotionController" modular feature and implements IInputDevice + IHapticDevice.
 * Dispatches standard UE5 XR controller FKeys (OculusTouch_*, Vive_*_Trackpad_*, MixedReality_Right_Menu_Click)
 * so existing UE5 EnhancedInput InputMappingContexts (IMC_Default / IMC_Hands) work out of the box on Wasm.
 */
class FWebXRMotionController final
	: public FXRMotionControllerBase
	, public IInputDevice
	, public IHapticDevice
	, public TSharedFromThis<FWebXRMotionController, ESPMode::ThreadSafe>
{
public:
	FWebXRMotionController(
		const TSharedRef<FGenericApplicationMessageHandler>& InMessageHandler,
		FWebXRHMD* InHMD);
	virtual ~FWebXRMotionController() override;

	void RegisterController();
	void UnregisterController();
	void SetHMD(FWebXRHMD* InHMD) { HMD = InHMD; }
	void MarkDrivenByInputDeviceModule() { bDrivenByInputDeviceModule = true; }
	bool IsDrivenByInputDeviceModule() const { return bDrivenByInputDeviceModule; }

	/** Called by FWebXRHMD::OnStartGameFrame on platforms (like FWasmApplication) that do not pump external IInputDeviceModules directly. */
	void PumpFromHMDGameFrame(float DeltaTime);

	// IMotionController / FXRMotionControllerBase interface
	using FXRMotionControllerBase::GetControllerOrientationAndPosition;
	virtual FName GetMotionControllerDeviceTypeName() const override;
	virtual bool GetControllerOrientationAndPosition(const int32 ControllerIndex, const FName MotionSource, FRotator& OutOrientation, FVector& OutPosition, float WorldToMetersScale) const override;
	virtual ETrackingStatus GetControllerTrackingStatus(const int32 ControllerIndex, const FName MotionSource) const override;
	virtual void EnumerateSources(TArray<FMotionControllerSource>& SourcesOut) const override;
	virtual float GetCustomParameterValue(const FName MotionSource, FName ParameterName, bool& bValueFound) const override;
	virtual bool GetHandJointPosition(const FName MotionSource, int jointIndex, FVector& OutPosition) const override;

	// IInputDevice interface
	virtual void Tick(float DeltaTime) override;
	virtual void SendControllerEvents() override;
	virtual void SetMessageHandler(const TSharedRef<FGenericApplicationMessageHandler>& InMessageHandler) override;
	virtual bool Exec(UWorld* InWorld, const TCHAR* Cmd, FOutputDevice& Ar) override;
	virtual void SetChannelValue(int32 ControllerId, FForceFeedbackChannelType ChannelType, float Value) override;
	virtual void SetChannelValues(int32 ControllerId, const FForceFeedbackValues& Values) override;
	virtual bool SupportsForceFeedback(int32 ControllerId) override { return true; }
	virtual IHapticDevice* GetHapticDevice() override { return this; }
	virtual bool IsGamepadAttached() const override;

	// IHapticDevice interface
	virtual void SetHapticFeedbackValues(int32 ControllerId, int32 Hand, const FHapticFeedbackValues& Values) override;
	virtual void GetHapticFrequencyRange(float& MinFrequency, float& MaxFrequency) const override;
	virtual float GetHapticAmplitudeScale() const override;

private:
	struct FHandInputCache
	{
		bool bWasConnected = false;
		bool bButtonPressed[WebXRConstants::MaxControllerButtons] = {};
		bool bButtonTouched[WebXRConstants::MaxControllerButtons] = {};
		bool bStickDir[4] = {}; // Up, Down, Left, Right
		float TriggerAxis = 0.0f;
		float GripAxis = 0.0f;
		float ThumbstickX = 0.0f;
		float ThumbstickY = 0.0f;
		float TouchpadX = 0.0f;
		float TouchpadY = 0.0f;
		double ButtonRepeatTime[WebXRConstants::MaxControllerButtons] = {};
	};

	static bool ResolveMotionSource(const FName MotionSource, int32& OutHandIndex, EXRControllerPoseType& OutPoseType);
	void DispatchHandEvents(int32 HandIndex, const FWebXRControllerSnapshot* Snapshot, FPlatformUserId UserId, FInputDeviceId DeviceId, double CurrentTime);
	void TriggerHapticPulse(int32 HandIndex, float Amplitude, float DurationMs);

	TSharedRef<FGenericApplicationMessageHandler> MessageHandler;
	FWebXRHMD* HMD = nullptr;
	FHandInputCache HandCaches[WebXRConstants::NumControllers];
	float CurrentDeltaTime = 1.0f / 60.0f;
	uint64 LastDispatchedFrameCounter = MAX_uint64;
	bool bRegisteredModularFeature = false;
	bool bDrivenByInputDeviceModule = false;
};
