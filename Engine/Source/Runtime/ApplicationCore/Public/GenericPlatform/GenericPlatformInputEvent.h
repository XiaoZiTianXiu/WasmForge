// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "GenericPlatform/GenericApplicationMessageHandler.h"
#include "Math/Vector.h"
#include "Math/Vector2D.h"
#include "Misc/Optional.h"
#include "Misc/TVariant.h"
#include "Templates/SharedPointer.h"

class FGenericWindow;

/**
 * Which dispatch "lane" an input event belongs to. 
 *
 * Good defaults may depend on your device type. For gamepads, you probably want to stick with the "Game" channel.
 * For keyboard, mouse, and touch (which may interact with the actual platform/window of the application) you probably
 * want to use the "Platform" channel.
 */
enum class EInputEventChannel : uint8
{
	/**
	 * Platform: keyboard/mouse from the Win32 message pump, plus any IInputDevice emitting via SendPlatformInputEvents().
	 *   
	 * This is input that should reach Slate regardless of modal-window / focus / intra-frame-debug state.
	 */
	Platform,
	
	/**
	* This is for input from IInputDevice::SendControllerEvents(). Drained INSIDE the
	*  FSlateApplication::PollGameDeviceState guard (no modal && !GIntraFrameDebuggingGameThread &&
	*  (!Slate.RequireFocusForGamepadInput || IsActive())), so it is suppressed during modals / when
	*  unfocused / at a breakpoint.
	*/
	Game,
};

/**
 * Plain-data payload types for every input event that flows through
 * FMultiThreadedInputMessageHandler. Wrapped in a TVariant inside FGenericPlatformInputEvent.
 *
 * Most structs map 1:1 to a single FGenericApplicationMessageHandler method; a few collapse
 * several related methods using a phase/flag discriminator (e.g. FInputEventControllerButton::bPressed,
 * FInputEventNativeGesture::Phase, FInputEventTouch::Phase) or fold optional-argument overloads
 * into a TOptional field (the mouse CursorPos payloads). The wrapper event carries a timestamp
 * captured at enqueue time so consumers can reason about input latency on their own thread.
 */

struct FInputEventKeyChar
{
	TCHAR Character = 0;
	bool  bRepeat   = false;
};

struct FInputEventKeyDown
{
	int32  KeyCode       = 0;
	uint32 CharacterCode = 0;
	bool   bRepeat       = false;
};

struct FInputEventKeyUp
{
	int32  KeyCode       = 0;
	uint32 CharacterCode = 0;
	bool   bRepeat       = false;
};

struct FInputEventMouseDown
{
	TSharedPtr<FGenericWindow> Window;
	EMouseButtons::Type        Button = EMouseButtons::Invalid;
	TOptional<FVector2D>       CursorPos;
};

struct FInputEventMouseUp
{
	EMouseButtons::Type  Button = EMouseButtons::Invalid;
	TOptional<FVector2D> CursorPos;
};

struct FInputEventMouseDoubleClick
{
	TSharedPtr<FGenericWindow> Window;
	EMouseButtons::Type        Button = EMouseButtons::Invalid;
	TOptional<FVector2D>       CursorPos;
};

struct FInputEventMouseWheel
{
	float                Delta = 0.0f;
	TOptional<FVector2D> CursorPos;
};

struct FInputEventMouseMove
{
};

struct FInputEventRawMouseMove
{
	int32 X = 0;
	int32 Y = 0;
};

struct FInputEventCursorSet
{
};

struct FInputEventControllerAnalog
{
	FGamepadKeyNames::Type KeyName     = FGamepadKeyNames::Invalid;
	FPlatformUserId        PlatformUser;
	FInputDeviceId         InputDevice;
	float                  AnalogValue = 0.0f;
};

struct FInputEventControllerButton
{
	FGamepadKeyNames::Type KeyName    = FGamepadKeyNames::Invalid;
	FPlatformUserId        PlatformUser;
	FInputDeviceId         InputDevice;
	bool                   bRepeat    = false;
	bool                   bPressed   = false;   // true = pressed (OnControllerButtonPressed), false = released (OnControllerButtonReleased)
};

struct FInputEventBeginGesture
{
};

struct FInputEventEndGesture
{
};

struct FInputEventTouchGesture
{
	EGestureEvent GestureType                 = EGestureEvent::None;
	FVector2D     Delta                       = FVector2D::ZeroVector;
	float         WheelDelta                  = 0.0f;
	bool          bIsDirectionInvertedFromDevice = false;
};

enum class ENativeGesturePhase : uint8
{
	Begin,
	Update,
	End,
};

struct FInputEventNativeGesture
{
	ENativeGesturePhase Phase                       = ENativeGesturePhase::Begin;
	EGestureEvent       GestureType                 = EGestureEvent::None;
	FVector2D           Delta                       = FVector2D::ZeroVector;
	float               Value                       = 0.0f;
	bool                bIsDirectionInvertedFromDevice = false;
	FPlatformUserId     PlatformUser;
	FInputDeviceId      InputDevice;
};

enum class ETouchEventPhase : uint8
{
	Started,
	Moved,
	Ended,
	ForceChanged,
	FirstMove,
};

struct FInputEventTouch
{
	ETouchEventPhase           Phase        = ETouchEventPhase::Started;
	TSharedPtr<FGenericWindow> Window;        // set only for the Started phase; null for Moved/Ended/ForceChanged/FirstMove
	FVector2D                  Location     = FVector2D::ZeroVector;
	float                      Force        = 0.0f;
	int32                      TouchIndex   = 0;
	FPlatformUserId            PlatformUser;
	FInputDeviceId             InputDevice;
};

struct FInputEventMotion
{
	FVector         Tilt         = FVector::ZeroVector;
	FVector         RotationRate = FVector::ZeroVector;
	FVector         Gravity      = FVector::ZeroVector;
	FVector         Acceleration = FVector::ZeroVector;
	FPlatformUserId PlatformUser;
	FInputDeviceId  InputDevice;
};

/** Discriminated payload of any single input event the proxy intercepts. */
using FInputEventPayload = TVariant<
	FInputEventKeyChar,
	FInputEventKeyDown,
	FInputEventKeyUp,
	FInputEventMouseDown,
	FInputEventMouseUp,
	FInputEventMouseDoubleClick,
	FInputEventMouseWheel,
	FInputEventMouseMove,
	FInputEventRawMouseMove,
	FInputEventCursorSet,
	FInputEventControllerAnalog,
	FInputEventControllerButton,
	FInputEventBeginGesture,
	FInputEventEndGesture,
	FInputEventTouchGesture,
	FInputEventNativeGesture,
	FInputEventTouch,
	FInputEventMotion>;

/**
 * Wrapper passed between FMultiThreadedInputMessageHandler and FAsyncInputConsumer instances.
 *
 * EventTimestamp is captured at enqueue time on the producing thread (typically the game
 * thread for the existing Windows message pump, the input thread later) using
 * FPlatformTime::Cycles64(). Consumers can compare against another Cycles64() reading on
 * their own thread to measure input latency, or call FPlatformTime::ToSeconds64() to convert
 * to seconds for logging.
 *
 * Matches FInputKeyEventArgs::EventTimestamp (Engine/Public/InputKeyEventArgs.h) so events
 * captured here can be forwarded into the gameplay framework without conversion.
 *
 * A value of 0u means uninitialized.
 *
 * Thread-safety invariant for TSharedPtr<FGenericWindow> payloads (FInputEventMouseDown,
 * FInputEventTouch, etc.): the game-thread Slate owns the canonical strong ref to every
 * FGenericWindow. A consumer running off the game thread must NOT be the last holder of an
 * event containing a window pointer when it drops it — destroying FGenericWindow off the game
 * thread touches HWND state that is thread-affine to the game thread on Windows.
 *
 * This is NOT automatic in general: it holds today only because the sole registered consumer
 * (FGameThreadInputEventConsumer) drains on the game thread, where the canonical strong ref also
 * lives, so it is never the last off-thread holder. Any future consumer that drains off the
 * game thread must drain or forward window-carrying payloads promptly (and let the game thread
 * release them) rather than holding them long-term.
 */
struct FGenericPlatformInputEvent
{
	uint64             EventTimestamp = 0u;
	EInputEventChannel Channel        = EInputEventChannel::Platform;
	FInputEventPayload Payload;
};
