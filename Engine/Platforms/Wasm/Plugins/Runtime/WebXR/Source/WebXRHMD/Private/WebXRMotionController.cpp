// Copyright Epic Games, Inc. All Rights Reserved.

#include "WebXRMotionController.h"
#include "WebXRHMD.h"
#include "WebXRBridge.h"
#include "Features/IModularFeatures.h"
#include "Framework/Application/SlateApplication.h"
#include "GenericPlatform/GenericPlatformInputDeviceMapper.h"
#include "InputCoreTypes.h"
#include "Misc/App.h"
#include "Misc/Parse.h"

namespace
{
	static constexpr double InitialRepeatDelaySeconds = 0.2;
	static constexpr double HeldRepeatDelaySeconds = 0.1;
	static constexpr float StickDigitalThreshold = 0.5f;
}

FWebXRMotionController::FWebXRMotionController(
	const TSharedRef<FGenericApplicationMessageHandler>& InMessageHandler,
	FWebXRHMD* InHMD)
	: MessageHandler(InMessageHandler)
	, HMD(InHMD)
{
}

FWebXRMotionController::~FWebXRMotionController()
{
	UnregisterController();
}

void FWebXRMotionController::RegisterController()
{
	if (!bRegisteredModularFeature)
	{
		IModularFeatures::Get().RegisterModularFeature(GetModularFeatureName(), this);
		bRegisteredModularFeature = true;
	}
}

void FWebXRMotionController::UnregisterController()
{
	if (bRegisteredModularFeature)
	{
		IModularFeatures::Get().UnregisterModularFeature(GetModularFeatureName(), this);
		bRegisteredModularFeature = false;
	}
}

FName FWebXRMotionController::GetMotionControllerDeviceTypeName() const
{
	static const FName DeviceTypeName(TEXT("WebXRMotionController"));
	return DeviceTypeName;
}

bool FWebXRMotionController::ResolveMotionSource(const FName MotionSource, int32& OutHandIndex, EXRControllerPoseType& OutPoseType)
{
	OutPoseType = EXRControllerPoseType::Grip;

	if (MotionSource == IMotionController::LeftHandSourceId || MotionSource == TEXT("Left") || MotionSource == TEXT("LeftGrip") || MotionSource == TEXT("EControllerHand::Left") || MotionSource == TEXT("AnyHand"))
	{
		OutHandIndex = 0;
		OutPoseType = EXRControllerPoseType::Grip;
		return true;
	}
	if (MotionSource == IMotionController::RightHandSourceId || MotionSource == TEXT("Right") || MotionSource == TEXT("RightGrip") || MotionSource == TEXT("EControllerHand::Right"))
	{
		OutHandIndex = 1;
		OutPoseType = EXRControllerPoseType::Grip;
		return true;
	}
	if (MotionSource == TEXT("LeftAim"))
	{
		OutHandIndex = 0;
		OutPoseType = EXRControllerPoseType::Aim;
		return true;
	}
	if (MotionSource == TEXT("RightAim"))
	{
		OutHandIndex = 1;
		OutPoseType = EXRControllerPoseType::Aim;
		return true;
	}
	if (MotionSource == TEXT("LeftPalm"))
	{
		OutHandIndex = 0;
		OutPoseType = EXRControllerPoseType::Palm;
		return true;
	}
	if (MotionSource == TEXT("RightPalm"))
	{
		OutHandIndex = 1;
		OutPoseType = EXRControllerPoseType::Palm;
		return true;
	}

	EControllerHand HandEnum = EControllerHand::Left;
	if (GetHandEnumForSourceName(MotionSource, HandEnum))
	{
		if (HandEnum == EControllerHand::Left || HandEnum == EControllerHand::AnyHand)
		{
			OutHandIndex = 0;
			return true;
		}
		if (HandEnum == EControllerHand::Right)
		{
			OutHandIndex = 1;
			return true;
		}
	}
	return false;
}

bool FWebXRMotionController::GetControllerOrientationAndPosition(
	const int32 ControllerIndex,
	const FName MotionSource,
	FRotator& OutOrientation,
	FVector& OutPosition,
	float WorldToMetersScale) const
{
	if (ControllerIndex != 0 || !HMD)
	{
		return false;
	}

	int32 HandIndex = 0;
	EXRControllerPoseType PoseType = EXRControllerPoseType::Grip;
	if (!ResolveMotionSource(MotionSource, HandIndex, PoseType))
	{
		return false;
	}

	if (MotionSource == TEXT("AnyHand"))
	{
		FQuat Quat = FQuat::Identity;
		if (HMD->GetControllerPose_TrackingSpace(0, PoseType, Quat, OutPosition, WorldToMetersScale))
		{
			OutOrientation = Quat.Rotator();
			return true;
		}
		if (HMD->GetControllerPose_TrackingSpace(1, PoseType, Quat, OutPosition, WorldToMetersScale))
		{
			OutOrientation = Quat.Rotator();
			return true;
		}
		return false;
	}

	FQuat Quat = FQuat::Identity;
	if (!HMD->GetControllerPose_TrackingSpace(HandIndex, PoseType, Quat, OutPosition, WorldToMetersScale))
	{
		return false;
	}
	OutOrientation = Quat.Rotator();
	return true;
}

ETrackingStatus FWebXRMotionController::GetControllerTrackingStatus(const int32 ControllerIndex, const FName MotionSource) const
{
	if (ControllerIndex != 0 || !HMD)
	{
		return ETrackingStatus::NotTracked;
	}

	int32 HandIndex = 0;
	EXRControllerPoseType PoseType = EXRControllerPoseType::Grip;
	if (!ResolveMotionSource(MotionSource, HandIndex, PoseType))
	{
		return ETrackingStatus::NotTracked;
	}

	FQuat DummyQuat;
	FVector DummyPos;
	if (MotionSource == TEXT("AnyHand"))
	{
		const bool bTracked =
			HMD->GetControllerPose_TrackingSpace(0, PoseType, DummyQuat, DummyPos, HMD->GetWorldToMetersScale()) ||
			HMD->GetControllerPose_TrackingSpace(1, PoseType, DummyQuat, DummyPos, HMD->GetWorldToMetersScale());
		return bTracked ? ETrackingStatus::Tracked : ETrackingStatus::NotTracked;
	}

	return HMD->GetControllerPose_TrackingSpace(HandIndex, PoseType, DummyQuat, DummyPos, HMD->GetWorldToMetersScale())
		? ETrackingStatus::Tracked
		: ETrackingStatus::NotTracked;
}

void FWebXRMotionController::EnumerateSources(TArray<FMotionControllerSource>& SourcesOut) const
{
	SourcesOut.Add(FMotionControllerSource(IMotionController::LeftHandSourceId));
	SourcesOut.Add(FMotionControllerSource(IMotionController::RightHandSourceId));
	SourcesOut.Add(FMotionControllerSource(TEXT("LeftGrip")));
	SourcesOut.Add(FMotionControllerSource(TEXT("RightGrip")));
	SourcesOut.Add(FMotionControllerSource(TEXT("LeftAim")));
	SourcesOut.Add(FMotionControllerSource(TEXT("RightAim")));
	SourcesOut.Add(FMotionControllerSource(TEXT("LeftPalm")));
	SourcesOut.Add(FMotionControllerSource(TEXT("RightPalm")));
	SourcesOut.Add(FMotionControllerSource(TEXT("AnyHand")));
}

float FWebXRMotionController::GetCustomParameterValue(const FName MotionSource, FName ParameterName, bool& bValueFound) const
{
	bValueFound = false;
	if (!HMD)
	{
		return 0.0f;
	}

	int32 HandIndex = 0;
	EXRControllerPoseType PoseType = EXRControllerPoseType::Grip;
	if (!ResolveMotionSource(MotionSource, HandIndex, PoseType))
	{
		return 0.0f;
	}

	FWebXRControllerSnapshot Snapshot;
	if (!HMD->GetControllerSnapshot_GameThread(HandIndex, Snapshot) || !Snapshot.Connected)
	{
		return 0.0f;
	}

	if (ParameterName == TEXT("Trigger") || ParameterName == TEXT("Pinch"))
	{
		bValueFound = true;
		return Snapshot.ButtonValues[0];
	}
	if (ParameterName == TEXT("Grip") || ParameterName == TEXT("Squeeze"))
	{
		bValueFound = true;
		return Snapshot.ButtonValues[1];
	}
	return 0.0f;
}

bool FWebXRMotionController::GetHandJointPosition(const FName MotionSource, int jointIndex, FVector& OutPosition) const
{
	if (!HMD || jointIndex < 0 || jointIndex >= EHandKeypointCount)
	{
		return false;
	}

	int32 HandIndex = 0;
	EXRControllerPoseType PoseType = EXRControllerPoseType::Grip;
	if (!ResolveMotionSource(MotionSource, HandIndex, PoseType))
	{
		return false;
	}

	FQuat JointRot = FQuat::Identity;
	float JointRadius = 0.0f;
	return HMD->GetHandKeypoint_TrackingSpace(HandIndex, static_cast<EHandKeypoint>(jointIndex), JointRot, OutPosition, JointRadius);
}

void FWebXRMotionController::Tick(float DeltaTime)
{
	CurrentDeltaTime = FMath::Max(DeltaTime, 1.0f / 240.0f);
}

void FWebXRMotionController::PumpFromHMDGameFrame(float DeltaTime)
{
	if (bDrivenByInputDeviceModule)
	{
		return;
	}
	if (FSlateApplication::IsInitialized())
	{
		const TSharedPtr<GenericApplication> PlatformApp = FSlateApplication::Get().GetPlatformApplication();
		if (PlatformApp.IsValid())
		{
			SetMessageHandler(PlatformApp->GetMessageHandler());
		}
	}
	Tick(DeltaTime);
	SendControllerEvents();
}

void FWebXRMotionController::SendControllerEvents()
{
	if (!HMD || LastDispatchedFrameCounter == GFrameCounter)
	{
		return;
	}
	LastDispatchedFrameCounter = GFrameCounter;

	IPlatformInputDeviceMapper& Mapper = IPlatformInputDeviceMapper::Get();
	FPlatformUserId UserId = Mapper.GetPrimaryPlatformUser();
	FInputDeviceId DeviceId = Mapper.GetDefaultInputDevice();
	Mapper.RemapControllerIdToPlatformUserAndDevice(0, UserId, DeviceId);

	const double Now = FPlatformTime::Seconds();
	const bool bSessionActive = HMD->IsWebXRSessionActive();

	for (int32 HandIndex = 0; HandIndex < static_cast<int32>(WebXRConstants::NumControllers); ++HandIndex)
	{
		FWebXRControllerSnapshot Snapshot;
		const bool bHasController = bSessionActive && HMD->GetControllerSnapshot_GameThread(HandIndex, Snapshot) && (Snapshot.Connected != 0u);
		DispatchHandEvents(HandIndex, bHasController ? &Snapshot : nullptr, UserId, DeviceId, Now);
	}
}

void FWebXRMotionController::DispatchHandEvents(
	int32 HandIndex,
	const FWebXRControllerSnapshot* Snapshot,
	FPlatformUserId UserId,
	FInputDeviceId DeviceId,
	double CurrentTime)
{
	FHandInputCache& Cache = HandCaches[HandIndex];
	const bool bIsRight = (HandIndex == 1);

	if (!Snapshot && !Cache.bWasConnected)
	{
		return;
	}
	Cache.bWasConnected = (Snapshot != nullptr);

	// Button mapping (xr-standard):
	//   [0] Trigger, [1] Squeeze/Grip, [2] Touchpad, [3] Thumbstick, [4] X/A, [5] Y/B, [6] Menu
	const FName ClickKeys[WebXRConstants::MaxControllerButtons] = {
		bIsRight ? EKeys::OculusTouch_Right_Trigger_Click.GetFName()    : EKeys::OculusTouch_Left_Trigger_Click.GetFName(),
		bIsRight ? EKeys::OculusTouch_Right_Grip_Click.GetFName()       : EKeys::OculusTouch_Left_Grip_Click.GetFName(),
		bIsRight ? EKeys::Vive_Right_Trackpad_Click.GetFName()          : EKeys::Vive_Left_Trackpad_Click.GetFName(),
		bIsRight ? EKeys::OculusTouch_Right_Thumbstick_Click.GetFName() : EKeys::OculusTouch_Left_Thumbstick_Click.GetFName(),
		bIsRight ? EKeys::OculusTouch_Right_A_Click.GetFName()          : EKeys::OculusTouch_Left_X_Click.GetFName(),
		bIsRight ? EKeys::OculusTouch_Right_B_Click.GetFName()          : EKeys::OculusTouch_Left_Y_Click.GetFName(),
		bIsRight ? EKeys::MixedReality_Right_Menu_Click.GetFName()      : EKeys::OculusTouch_Left_Menu_Click.GetFName(),
	};

	const FName TouchKeys[WebXRConstants::MaxControllerButtons] = {
		bIsRight ? EKeys::OculusTouch_Right_Trigger_Touch.GetFName()    : EKeys::OculusTouch_Left_Trigger_Touch.GetFName(),
		NAME_None,
		bIsRight ? EKeys::Vive_Right_Trackpad_Touch.GetFName()          : EKeys::Vive_Left_Trackpad_Touch.GetFName(),
		bIsRight ? EKeys::OculusTouch_Right_Thumbstick_Touch.GetFName() : EKeys::OculusTouch_Left_Thumbstick_Touch.GetFName(),
		bIsRight ? EKeys::OculusTouch_Right_A_Touch.GetFName()          : EKeys::OculusTouch_Left_X_Touch.GetFName(),
		bIsRight ? EKeys::OculusTouch_Right_B_Touch.GetFName()          : EKeys::OculusTouch_Left_Y_Touch.GetFName(),
		NAME_None,
	};

	for (uint32 Btn = 0; Btn < WebXRConstants::MaxControllerButtons; ++Btn)
	{
		const bool bPressed = Snapshot && ((Snapshot->ButtonPressedMask & (1u << Btn)) != 0u);
		const bool bTouched = Snapshot && ((Snapshot->ButtonTouchedMask & (1u << Btn)) != 0u);

		if (TouchKeys[Btn] != NAME_None && bTouched != Cache.bButtonTouched[Btn])
		{
			if (bTouched)
			{
				MessageHandler->OnControllerButtonPressed(TouchKeys[Btn], UserId, DeviceId, false);
			}
			else
			{
				MessageHandler->OnControllerButtonReleased(TouchKeys[Btn], UserId, DeviceId, false);
			}
			Cache.bButtonTouched[Btn] = bTouched;
		}

		if (bPressed != Cache.bButtonPressed[Btn])
		{
			if (bPressed)
			{
				MessageHandler->OnControllerButtonPressed(ClickKeys[Btn], UserId, DeviceId, false);
				Cache.ButtonRepeatTime[Btn] = CurrentTime + InitialRepeatDelaySeconds;
			}
			else
			{
				MessageHandler->OnControllerButtonReleased(ClickKeys[Btn], UserId, DeviceId, false);
			}
			Cache.bButtonPressed[Btn] = bPressed;
		}
		else if (bPressed && CurrentTime >= Cache.ButtonRepeatTime[Btn])
		{
			MessageHandler->OnControllerButtonPressed(ClickKeys[Btn], UserId, DeviceId, true);
			Cache.ButtonRepeatTime[Btn] = CurrentTime + HeldRepeatDelaySeconds;
		}
	}

	// Analog trigger, grip, thumbstick (inverted Y: WebXR -1 is forward/up, UE +1 is forward/up), and touchpad axes.
	const float NewTrigger = Snapshot ? FMath::Clamp(Snapshot->ButtonValues[0], 0.0f, 1.0f) : 0.0f;
	const float NewGrip = Snapshot ? FMath::Clamp(Snapshot->ButtonValues[1], 0.0f, 1.0f) : 0.0f;
	const float NewTouchpadX = Snapshot ? FMath::Clamp(Snapshot->Axes[0], -1.0f, 1.0f) : 0.0f;
	const float NewTouchpadY = Snapshot ? FMath::Clamp(-Snapshot->Axes[1], -1.0f, 1.0f) : 0.0f;
	const float NewStickX = Snapshot ? FMath::Clamp(Snapshot->Axes[2], -1.0f, 1.0f) : 0.0f;
	const float NewStickY = Snapshot ? FMath::Clamp(-Snapshot->Axes[3], -1.0f, 1.0f) : 0.0f;

	auto EmitAxis = [&](const FKey& Key, float NewValue, float& CachedValue)
	{
		if (NewValue != 0.0f || CachedValue != NewValue)
		{
			MessageHandler->OnControllerAnalog(Key.GetFName(), UserId, DeviceId, NewValue);
			CachedValue = NewValue;
		}
	};

	EmitAxis(bIsRight ? EKeys::OculusTouch_Right_Trigger_Axis : EKeys::OculusTouch_Left_Trigger_Axis, NewTrigger, Cache.TriggerAxis);
	EmitAxis(bIsRight ? EKeys::OculusTouch_Right_Grip_Axis : EKeys::OculusTouch_Left_Grip_Axis, NewGrip, Cache.GripAxis);
	EmitAxis(bIsRight ? EKeys::OculusTouch_Right_Thumbstick_X : EKeys::OculusTouch_Left_Thumbstick_X, NewStickX, Cache.ThumbstickX);
	EmitAxis(bIsRight ? EKeys::OculusTouch_Right_Thumbstick_Y : EKeys::OculusTouch_Left_Thumbstick_Y, NewStickY, Cache.ThumbstickY);
	EmitAxis(bIsRight ? EKeys::Vive_Right_Trackpad_X : EKeys::Vive_Left_Trackpad_X, NewTouchpadX, Cache.TouchpadX);
	EmitAxis(bIsRight ? EKeys::Vive_Right_Trackpad_Y : EKeys::Vive_Left_Trackpad_Y, NewTouchpadY, Cache.TouchpadY);

	const bool NewStickDirs[4] = {
		NewStickY > StickDigitalThreshold,
		NewStickY < -StickDigitalThreshold,
		NewStickX < -StickDigitalThreshold,
		NewStickX > StickDigitalThreshold,
	};
	const FName StickDirKeys[4] = {
		bIsRight ? EKeys::OculusTouch_Right_Thumbstick_Up.GetFName()    : EKeys::OculusTouch_Left_Thumbstick_Up.GetFName(),
		bIsRight ? EKeys::OculusTouch_Right_Thumbstick_Down.GetFName()  : EKeys::OculusTouch_Left_Thumbstick_Down.GetFName(),
		bIsRight ? EKeys::OculusTouch_Right_Thumbstick_Left.GetFName()  : EKeys::OculusTouch_Left_Thumbstick_Left.GetFName(),
		bIsRight ? EKeys::OculusTouch_Right_Thumbstick_Right.GetFName() : EKeys::OculusTouch_Left_Thumbstick_Right.GetFName(),
	};
	for (int32 Dir = 0; Dir < 4; ++Dir)
	{
		if (NewStickDirs[Dir] != Cache.bStickDir[Dir])
		{
			if (NewStickDirs[Dir])
			{
				MessageHandler->OnControllerButtonPressed(StickDirKeys[Dir], UserId, DeviceId, false);
			}
			else
			{
				MessageHandler->OnControllerButtonReleased(StickDirKeys[Dir], UserId, DeviceId, false);
			}
			Cache.bStickDir[Dir] = NewStickDirs[Dir];
		}
	}
}

void FWebXRMotionController::SetMessageHandler(const TSharedRef<FGenericApplicationMessageHandler>& InMessageHandler)
{
	MessageHandler = InMessageHandler;
}

bool FWebXRMotionController::Exec(UWorld* InWorld, const TCHAR* Cmd, FOutputDevice& Ar)
{
	if (FParse::Command(&Cmd, TEXT("webxr.HapticPulse")))
	{
		FString HandToken;
		FParse::Token(Cmd, HandToken, false);
		float Intensity = 0.75f;
		float DurationMs = 50.0f;
		FString IntToken, DurToken;
		if (FParse::Token(Cmd, IntToken, false)) { Intensity = FCString::Atof(*IntToken); }
		if (FParse::Token(Cmd, DurToken, false)) { DurationMs = FCString::Atof(*DurToken); }
		const int32 HandIndex = HandToken.Equals(TEXT("Right"), ESearchCase::IgnoreCase) ? 1 : 0;
		TriggerHapticPulse(HandIndex, Intensity, DurationMs);
		return true;
	}
	return false;
}

void FWebXRMotionController::SetChannelValue(int32 ControllerId, FForceFeedbackChannelType ChannelType, float Value)
{
	if (ControllerId != 0 || Value <= 0.0f)
	{
		return;
	}
	const int32 HandIndex = (ChannelType == FForceFeedbackChannelType::RIGHT_LARGE || ChannelType == FForceFeedbackChannelType::RIGHT_SMALL) ? 1 : 0;
	TriggerHapticPulse(HandIndex, FMath::Clamp(Value, 0.0f, 1.0f), FMath::Clamp(CurrentDeltaTime * 1000.0f * 1.5f, 16.0f, 250.0f));
}

void FWebXRMotionController::SetChannelValues(int32 ControllerId, const FForceFeedbackValues& Values)
{
	if (ControllerId != 0)
	{
		return;
	}
	const float LeftAmp = FMath::Max(Values.LeftLarge, Values.LeftSmall);
	const float RightAmp = FMath::Max(Values.RightLarge, Values.RightSmall);
	const float DurationMs = FMath::Clamp(CurrentDeltaTime * 1000.0f * 1.5f, 16.0f, 250.0f);
	if (LeftAmp > 0.0f)
	{
		TriggerHapticPulse(0, FMath::Clamp(LeftAmp, 0.0f, 1.0f), DurationMs);
	}
	if (RightAmp > 0.0f)
	{
		TriggerHapticPulse(1, FMath::Clamp(RightAmp, 0.0f, 1.0f), DurationMs);
	}
}

bool FWebXRMotionController::IsGamepadAttached() const
{
	if (!HMD || !HMD->IsWebXRSessionActive())
	{
		return false;
	}
	FWebXRControllerSnapshot Left, Right;
	return (HMD->GetControllerSnapshot_GameThread(0, Left) && Left.Connected != 0u) ||
		   (HMD->GetControllerSnapshot_GameThread(1, Right) && Right.Connected != 0u);
}

void FWebXRMotionController::SetHapticFeedbackValues(int32 ControllerId, int32 Hand, const FHapticFeedbackValues& Values)
{
	if (ControllerId != 0)
	{
		return;
	}
	const EControllerHand HandEnum = static_cast<EControllerHand>(Hand);
	const float Amplitude = FMath::Clamp(Values.Amplitude, 0.0f, 1.0f);
	if (Amplitude <= 0.0f)
	{
		return;
	}
	const float DurationMs = FMath::Clamp(CurrentDeltaTime * 1000.0f * 2.0f, 16.0f, 250.0f);
	if (HandEnum == EControllerHand::Left || HandEnum == EControllerHand::AnyHand)
	{
		TriggerHapticPulse(0, Amplitude, DurationMs);
	}
	if (HandEnum == EControllerHand::Right || HandEnum == EControllerHand::AnyHand)
	{
		TriggerHapticPulse(1, Amplitude, DurationMs);
	}
}

void FWebXRMotionController::GetHapticFrequencyRange(float& MinFrequency, float& MaxFrequency) const
{
	MinFrequency = 0.0f;
	MaxFrequency = 1.0f;
}

float FWebXRMotionController::GetHapticAmplitudeScale() const
{
	return 1.0f;
}

void FWebXRMotionController::TriggerHapticPulse(int32 HandIndex, float Amplitude, float DurationMs)
{
#if PLATFORM_WASM
	if (Amplitude > 0.0f && HMD && HMD->IsWebXRSessionActive())
	{
		UE::WebXR::Bridge::HapticPulseAsync(HandIndex == 1 ? 1 : 0, static_cast<double>(Amplitude), static_cast<double>(DurationMs));
	}
#else
	(void)HandIndex;
	(void)Amplitude;
	(void)DurationMs;
#endif
}
