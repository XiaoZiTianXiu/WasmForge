// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "GenericPlatform/GenericApplicationMessageHandler.h"
#include "Templates/SharedPointer.h"

/**
 * Proxy FGenericApplicationMessageHandler that fans input events out to every
 * FAsyncInputConsumer registered with FGenericPlatformInputPump, instead of dispatching them
 * directly to its inner handler (Slate).
 */
class FMultiThreadedInputMessageHandler : public FGenericApplicationMessageHandler
{
public:
	APPLICATIONCORE_API explicit FMultiThreadedInputMessageHandler(const TSharedRef<FGenericApplicationMessageHandler>& InInnerHandler);
	APPLICATIONCORE_API virtual ~FMultiThreadedInputMessageHandler() override;

	/**
	 * Returns the inner handler that non-input messages forward to. Also handed to
	 * FGameThreadInputEventConsumer so it can replay drained input events into Slate.
	 */
	const TSharedRef<FGenericApplicationMessageHandler>& GetInnerHandler() const { return InnerHandler; }

	// -- Input event overrides (captured into an FGenericPlatformInputEvent and handed to FGenericPlatformInputPump, which fans out to every registered handler) --

	APPLICATIONCORE_API virtual bool OnKeyChar(const TCHAR Character, const bool IsRepeat) override;
	APPLICATIONCORE_API virtual bool OnKeyDown(const int32 KeyCode, const uint32 CharacterCode, const bool IsRepeat) override;
	APPLICATIONCORE_API virtual bool OnKeyUp(const int32 KeyCode, const uint32 CharacterCode, const bool IsRepeat) override;
	APPLICATIONCORE_API virtual bool OnMouseDown(const TSharedPtr<FGenericWindow>& Window, const EMouseButtons::Type Button) override;
	APPLICATIONCORE_API virtual bool OnMouseDown(const TSharedPtr<FGenericWindow>& Window, const EMouseButtons::Type Button, const FVector2D CursorPos) override;
	APPLICATIONCORE_API virtual bool OnMouseUp(const EMouseButtons::Type Button) override;
	APPLICATIONCORE_API virtual bool OnMouseUp(const EMouseButtons::Type Button, const FVector2D CursorPos) override;
	APPLICATIONCORE_API virtual bool OnMouseDoubleClick(const TSharedPtr<FGenericWindow>& Window, const EMouseButtons::Type Button) override;
	APPLICATIONCORE_API virtual bool OnMouseDoubleClick(const TSharedPtr<FGenericWindow>& Window, const EMouseButtons::Type Button, const FVector2D CursorPos) override;
	APPLICATIONCORE_API virtual bool OnMouseWheel(const float Delta) override;
	APPLICATIONCORE_API virtual bool OnMouseWheel(const float Delta, const FVector2D CursorPos) override;
	APPLICATIONCORE_API virtual bool OnMouseMove() override;
	APPLICATIONCORE_API virtual bool OnRawMouseMove(const int32 X, const int32 Y) override;
	APPLICATIONCORE_API virtual bool OnCursorSet() override;
	APPLICATIONCORE_API virtual bool OnControllerAnalog(FGamepadKeyNames::Type KeyName, FPlatformUserId PlatformUserId, FInputDeviceId InputDeviceId, float AnalogValue) override;
	APPLICATIONCORE_API virtual bool OnControllerButtonPressed(FGamepadKeyNames::Type KeyName, FPlatformUserId PlatformUserId, FInputDeviceId InputDeviceId, bool IsRepeat) override;
	APPLICATIONCORE_API virtual bool OnControllerButtonReleased(FGamepadKeyNames::Type KeyName, FPlatformUserId PlatformUserId, FInputDeviceId InputDeviceId, bool IsRepeat) override;
	APPLICATIONCORE_API virtual void OnBeginGesture() override;
	APPLICATIONCORE_API virtual bool OnTouchGesture(EGestureEvent GestureType, const FVector2D& Delta, float WheelDelta, bool bIsDirectionInvertedFromDevice) override;
	APPLICATIONCORE_API virtual void OnEndGesture() override;
	APPLICATIONCORE_API virtual bool OnNativeGestureBegin(EGestureEvent GestureType, const FVector2D& Delta, float Value, bool bIsDirectionInvertedFromDevice, FPlatformUserId PlatformUserId, FInputDeviceId DeviceId) override;
	APPLICATIONCORE_API virtual bool OnNativeGestureUpdate(EGestureEvent GestureType, const FVector2D& Delta, float Value, bool bIsDirectionInvertedFromDevice, FPlatformUserId PlatformUserId, FInputDeviceId DeviceId) override;
	APPLICATIONCORE_API virtual bool OnNativeGestureEnd(EGestureEvent GestureType, const FVector2D& Delta, float Value, bool bIsDirectionInvertedFromDevice, FPlatformUserId PlatformUserId, FInputDeviceId DeviceId) override;
	APPLICATIONCORE_API virtual bool OnTouchStarted(const TSharedPtr<FGenericWindow>& Window, const FVector2D& Location, float Force, int32 TouchIndex, FPlatformUserId PlatformUserId, FInputDeviceId DeviceId) override;
	APPLICATIONCORE_API virtual bool OnTouchMoved(const FVector2D& Location, float Force, int32 TouchIndex, FPlatformUserId PlatformUserId, FInputDeviceId DeviceID) override;
	APPLICATIONCORE_API virtual bool OnTouchEnded(const FVector2D& Location, int32 TouchIndex, FPlatformUserId PlatformUserId, FInputDeviceId DeviceID) override;
	APPLICATIONCORE_API virtual bool OnTouchForceChanged(const FVector2D& Location, float Force, int32 TouchIndex, FPlatformUserId PlatformUserId, FInputDeviceId DeviceID) override;
	APPLICATIONCORE_API virtual bool OnTouchFirstMove(const FVector2D& Location, float Force, int32 TouchIndex, FPlatformUserId PlatformUserId, FInputDeviceId DeviceID) override;
	APPLICATIONCORE_API virtual bool OnMotionDetected(const FVector& Tilt, const FVector& RotationRate, const FVector& Gravity, const FVector& Acceleration, FPlatformUserId PlatformUserId, FInputDeviceId InputDeviceId) override;

	// -- Query / passthrough overrides --

	APPLICATIONCORE_API virtual bool ShouldProcessUserInputMessages(const TSharedPtr<FGenericWindow>& PlatformWindow) const override;
	APPLICATIONCORE_API virtual bool ShouldUsePlatformUserId() const override;
	APPLICATIONCORE_API virtual void ShouldSimulateGesture(EGestureEvent Gesture, bool bEnable) override;
	APPLICATIONCORE_API virtual void OnInputLanguageChanged() override;
	
	// -- Window / system overrides (synchronous forwarders to inner handler) --
	// Simple wrappers to call into the "real" inner message handler.
	// required right now for the editor + any window events to actually work.

	APPLICATIONCORE_API virtual bool OnSizeChanged(const TSharedRef<FGenericWindow>& Window, const int32 Width, const int32 Height, bool bWasMinimized = false) override;
	APPLICATIONCORE_API virtual void OnOSPaint(const TSharedRef<FGenericWindow>& Window) override;
	APPLICATIONCORE_API virtual FWindowSizeLimits GetSizeLimitsForWindow(const TSharedRef<FGenericWindow>& Window) const override;
	APPLICATIONCORE_API virtual void OnResizingWindow(const TSharedRef<FGenericWindow>& Window) override;
	APPLICATIONCORE_API virtual bool BeginReshapingWindow(const TSharedRef<FGenericWindow>& Window) override;
	APPLICATIONCORE_API virtual void FinishedReshapingWindow(const TSharedRef<FGenericWindow>& Window) override;
	APPLICATIONCORE_API virtual void HandleDPIScaleChanged(const TSharedRef<FGenericWindow>& Window) override;
	APPLICATIONCORE_API virtual void SignalSystemDPIChanged(const TSharedRef<FGenericWindow>& Window) override;
	APPLICATIONCORE_API virtual void OnRegularWindowMovedOrResized(const TSharedRef<FGenericWindow>& Window) override;
	APPLICATIONCORE_API virtual void OnMovedWindow(const TSharedRef<FGenericWindow>& Window, const int32 X, const int32 Y) override;
	APPLICATIONCORE_API virtual bool OnWindowActivationChanged(const TSharedRef<FGenericWindow>& Window, const EWindowActivation ActivationType) override;
	APPLICATIONCORE_API virtual bool OnApplicationActivationChanged(const bool IsActive) override;
	APPLICATIONCORE_API virtual bool OnConvertibleLaptopModeChanged() override;
	APPLICATIONCORE_API virtual EWindowZone::Type GetWindowZoneForPoint(const TSharedRef<FGenericWindow>& Window, const int32 X, const int32 Y) override;
	APPLICATIONCORE_API virtual void OnWindowClose(const TSharedRef<FGenericWindow>& Window) override;
	APPLICATIONCORE_API virtual EDropEffect::Type OnDragEnterText(const TSharedRef<FGenericWindow>& Window, const FString& Text) override;
	APPLICATIONCORE_API virtual EDropEffect::Type OnDragEnterFiles(const TSharedRef<FGenericWindow>& Window, const TArray<FString>& Files) override;
	APPLICATIONCORE_API virtual EDropEffect::Type OnDragEnterExternal(const TSharedRef<FGenericWindow>& Window, const FString& Text, const TArray<FString>& Files) override;
	APPLICATIONCORE_API virtual EDropEffect::Type OnDragOver(const TSharedPtr<FGenericWindow>& Window) override;
	APPLICATIONCORE_API virtual void OnDragLeave(const TSharedPtr<FGenericWindow>& Window) override;
	APPLICATIONCORE_API virtual EDropEffect::Type OnDragDrop(const TSharedPtr<FGenericWindow>& Window) override;
	APPLICATIONCORE_API virtual bool OnWindowAction(const TSharedRef<FGenericWindow>& Window, const EWindowAction::Type InActionType) override;
	APPLICATIONCORE_API virtual void SetCursorPos(const FVector2D& MouseCoordinate) override;

private:
	TSharedRef<FGenericApplicationMessageHandler> InnerHandler;
};
