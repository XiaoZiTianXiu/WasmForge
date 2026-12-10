// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Array.h"
#include "Containers/UnrealString.h"
#include "CoreTypes.h"
#include "GenericPlatform/GenericApplication.h"
#include "Internationalization/Text.h"
#include "Math/Vector2D.h"
#include "ToolsetRegistry/ToolsetImage.h"
#include "UObject/NameTypes.h"
#include "UObject/ObjectMacros.h"
#include "WETypes.generated.h"

/** Mouse button pressed by a pointer action. */
UENUM(meta = (PythonType))
enum class EWidgetExecutorMouseButton : uint8
{
	Left,
	Right,
	Middle,
	Thumb1,
	Thumb2,
};

/**
 * Modifier keys held during an action. They travel in the events sent, so a widget reading them from its event sees
 * them. A widget asking Slate for the global modifier state instead (FSlateApplication::GetModifierKeys) does not,
 * and acts as on a plain action while the result still reads Handled, eg: the Shift+click secondary sort of a list
 * header, or the selection modifiers of a graph node.
 */
USTRUCT(meta = (PythonType))
struct FWidgetExecutorModifierKeys
{
	GENERATED_BODY()

	/** Optional. Default false. */
	UPROPERTY(meta = (PythonReadWrite))
	bool bShift = false;

	/** Optional. Default false. */
	UPROPERTY(meta = (PythonReadWrite))
	bool bCtrl = false;

	/** Optional. Default false. */
	UPROPERTY(meta = (PythonReadWrite))
	bool bAlt = false;

	/** Optional. Default false. */
	UPROPERTY(meta = (PythonReadWrite))
	bool bCmd = false;

	FModifierKeysState ToModifierKeysState() const
	{
		// Left keys only, as a user pressing them. Both sides at once would read as AltGr for Ctrl+Alt.
		return FModifierKeysState(bShift, false, bCtrl, false, bAlt, false, bCmd, false, false);
	}
};

/**
 * A point inside a widget in normalized coordinates, where (0.5, 0.5) is the center. Both coordinates must be in
 * [0, 1], and values outside are refused rather than clamped. 0 and 1 aim just inside the edges, never at a neighbor.
 */
USTRUCT(meta = (PythonType))
struct FWidgetExecutorNormalizedPoint
{
	GENERATED_BODY()

	/** Optional. Default 0.5. 0 = left edge, 0.5 = center, 1 = right edge. */
	UPROPERTY(meta = (PythonReadWrite))
	float X = 0.5f;

	/** Optional. Default 0.5. 0 = top edge, 0.5 = center, 1 = bottom edge. */
	UPROPERTY(meta = (PythonReadWrite))
	float Y = 0.5f;
};

/** Whether a call that sends no input ran and, when it did not, why, so an agent can self-correct. */
USTRUCT(meta = (PythonType))
struct FWidgetExecutorResponseBase
{
	GENERATED_BODY()

	/** False when the call was refused or failed. See ErrorMessage. */
	UPROPERTY(meta = (PythonReadOnly))
	bool bSuccess = false;

	/** Why the call was refused (eg: the ref is stale). Empty on success. */
	UPROPERTY(meta = (PythonReadOnly))
	FText ErrorMessage;
};

/** What became of the input an action sent. */
UENUM(meta = (PythonType))
enum class EWidgetExecutorInputResult : uint8
{
	/** Nothing was sent, so nothing changed: the input would not reach the widget, or the request is invalid. */
	Refused,
	/** Input was sent and did not do what was asked: nothing consumed it, or the action could not finish. See ErrorMessage. */
	Unhandled,
	/** Something consumed the input. Still check that the UI changed as intended. */
	Handled,
};

/** What received an input event: the widget it was aimed at, or what consumed it. */
UENUM(meta = (PythonType))
enum class EWidgetExecutorInputRecipientType : uint8
{
	None,
	/** A widget, with its ref in Value. */
	Widget,
	/** An input preprocessor that consumed the event before any widget saw it (eg: CommonUI's action router). */
	Preprocessor,
	/** Slate itself, without routing to a widget (eg: Escape cancelling a drag-drop). */
	Application,
};

/** A Target (where an input event went) or a Handler (what consumed it). */
USTRUCT(meta = (PythonType))
struct FWidgetExecutorInputRecipient
{
	GENERATED_BODY()

	UPROPERTY(meta = (PythonReadOnly))
	EWidgetExecutorInputRecipientType Type = EWidgetExecutorInputRecipientType::None;

	/** The widget's ref, usable by every tool, or the preprocessor's debug name. */
	UPROPERTY(meta = (PythonReadOnly))
	FString Value;

	/** Readable identification, eg: the widget type and its text. */
	UPROPERTY(meta = (PythonReadOnly))
	FString Description;
};

/** One pass of an input event through Slate, as an action sent it. */
USTRUCT(meta = (PythonType))
struct FWidgetExecutorInputRoute
{
	GENERATED_BODY()

	/** The routing pass, eg: PreviewKeyDown (root to target, before the target sees it), then KeyDown (target to root). */
	UPROPERTY(meta = (PythonReadOnly))
	FString Event;

	/** The widget the pass was aimed at. */
	UPROPERTY(meta = (PythonReadOnly))
	FWidgetExecutorInputRecipient Target;

	/** What consumed it. Type None when nothing did. */
	UPROPERTY(meta = (PythonReadOnly))
	FWidgetExecutorInputRecipient Handler;
};

/** Outcome of an action that sends input, with where the input went and what consumed it. */
USTRUCT(meta = (PythonType))
struct FWidgetExecutorInputResponse
{
	GENERATED_BODY()

	UPROPERTY(meta = (PythonReadOnly))
	EWidgetExecutorInputResult Result = EWidgetExecutorInputResult::Refused;

	/** Why the input was refused, or where it went when nothing handled it and what to try instead. */
	UPROPERTY(meta = (PythonReadOnly))
	FText ErrorMessage;

	/**
	 * Where the action's main event went, eg: the widget under the pointer for a click, the focused widget for a key,
	 * the pressed widget for a drag.
	 */
	UPROPERTY(meta = (PythonReadOnly))
	FWidgetExecutorInputRecipient Target;

	/** What consumed the action's last handled event, eg: the button around the clicked image, the drop target of a drag. */
	UPROPERTY(meta = (PythonReadOnly))
	FWidgetExecutorInputRecipient Handler;

	/** Each pass the action's events made through Slate, in order. Unhandled pointer moves are left out. */
	UPROPERTY(meta = (PythonReadOnly))
	TArray<FWidgetExecutorInputRoute> Routes;

	/** True when Routes was cut short. */
	UPROPERTY(meta = (PythonReadOnly))
	bool bRoutesTruncated = false;

	/**
	 * Frames the call spanned, from the call to its completion, eg: 1 for a click released on the next frame. 0 for
	 * a call that completed at once, as the synchronous tools and a refusal do.
	 */
	UPROPERTY(meta = (PythonReadOnly))
	int32 ElapsedFrames = 0;

	bool WasRefused() const
	{
		return Result == EWidgetExecutorInputResult::Refused;
	}
};

/** Outcome of a pointer action, with where the pointer acted. */
USTRUCT(meta = (PythonType))
struct FWidgetExecutorPointerResponse : public FWidgetExecutorInputResponse
{
	GENERATED_BODY()

	/** Desktop pixels the pointer acted at (the drop point for a drag), for the tools that take a screen point. */
	UPROPERTY(meta = (PythonReadOnly))
	FVector2D ScreenPosition = FVector2D::ZeroVector;
};

/** Inputs to Click. */
USTRUCT(meta = (PythonType))
struct FWidgetExecutorClickRequest
{
	GENERATED_BODY()

	/** Required. Widget to click, from a Widget Finder query result. */
	UPROPERTY(meta = (PythonReadWrite))
	FName Ref;

	/** Optional. Default Left. */
	UPROPERTY(meta = (PythonReadWrite))
	EWidgetExecutorMouseButton Button = EWidgetExecutorMouseButton::Left;

	/** Optional. Default false. */
	UPROPERTY(meta = (PythonReadWrite))
	bool bDoubleClick = false;

	/** Optional. Default none. Held during the click. */
	UPROPERTY(meta = (PythonReadWrite))
	FWidgetExecutorModifierKeys Modifiers;

	/** Optional. Default the center. Where in the widget to click. */
	UPROPERTY(meta = (PythonReadWrite))
	FWidgetExecutorNormalizedPoint Position;

	/** Optional. Default false. Tap with a finger instead, for touch-only widgets. Button, bDoubleClick and Modifiers are then ignored. */
	UPROPERTY(meta = (PythonReadWrite))
	bool bTouch = false;

	/**
	 * Optional. Default 0, at most 60. Seconds to hold the button, or the finger, between the press and the release,
	 * eg: for a hold-to-confirm button. 0 releases on the frame after the press. A double-click holds its second press.
	 */
	UPROPERTY(meta = (PythonReadWrite))
	double DurationSeconds = 0.0;
};

/** Inputs to Hover. */
USTRUCT(meta = (PythonType))
struct FWidgetExecutorHoverRequest
{
	GENERATED_BODY()

	/** Required. Widget to hover. */
	UPROPERTY(meta = (PythonReadWrite))
	FName Ref;

	/** Optional. Default the center. Where in the widget to hover. */
	UPROPERTY(meta = (PythonReadWrite))
	FWidgetExecutorNormalizedPoint Position;
};

/** Inputs to Scroll. */
USTRUCT(meta = (PythonType))
struct FWidgetExecutorScrollRequest
{
	GENERATED_BODY()

	/** Required. Widget to scroll over. */
	UPROPERTY(meta = (PythonReadWrite))
	FName Ref;

	/**
	 * Optional. Default -3. Wheel notches: positive scrolls up or zooms in, negative down or out, clamped to 100 either
	 * way. 0 sends no wheel event, and is refused unless a gesture delta is set.
	 */
	UPROPERTY(meta = (PythonReadWrite))
	int32 Ticks = -3;

	/**
	 * Optional. Default (0, 0), which sends no gesture. Trackpad scroll in screen pixels, sent after the wheel notches:
	 * set Ticks to 0 for the gesture alone. Only widgets handling OnTouchGesture react. X is the only way to scroll
	 * horizontally, as Slate's wheel has no horizontal axis. Prefer Ticks for a vertical scroll.
	 */
	UPROPERTY(meta = (PythonReadWrite))
	FVector2D GestureDelta = FVector2D::ZeroVector;

	/** Optional. Default none. Held during the scroll (Ctrl+wheel zooms many panels). */
	UPROPERTY(meta = (PythonReadWrite))
	FWidgetExecutorModifierKeys Modifiers;

	/** Optional. Default the center. Where in the widget to scroll. */
	UPROPERTY(meta = (PythonReadWrite))
	FWidgetExecutorNormalizedPoint Position;
};

/** Inputs to Drag. */
USTRUCT(meta = (PythonType))
struct FWidgetExecutorDragRequest
{
	GENERATED_BODY()

	/** Required. Widget to press on. */
	UPROPERTY(meta = (PythonReadWrite))
	FName StartRef;

	/** Optional. Default None, which drags StartRef itself by MoveBy and Waypoints (eg: a splitter or slider). Widget to drop on. */
	UPROPERTY(meta = (PythonReadWrite))
	FName EndRef;

	/** Optional. Default Left. Held for the whole drag. Right or Middle pans many graph panels. */
	UPROPERTY(meta = (PythonReadWrite))
	EWidgetExecutorMouseButton Button = EWidgetExecutorMouseButton::Left;

	/** Optional. Default none. Held for the whole drag. */
	UPROPERTY(meta = (PythonReadWrite))
	FWidgetExecutorModifierKeys Modifiers;

	/** Optional. Default the center. Where in the source widget to press. */
	UPROPERTY(meta = (PythonReadWrite))
	FWidgetExecutorNormalizedPoint StartPosition;

	/** Optional. Default the center. Where in the target widget to drop (eg: Y = 0.1 against its top edge). Ignored when EndRef is None. */
	UPROPERTY(meta = (PythonReadWrite))
	FWidgetExecutorNormalizedPoint EndPosition;

	/** Optional. Default (0, 0). Screen pixels added to the drop point, positive X = right, positive Y = down. */
	UPROPERTY(meta = (PythonReadWrite))
	FVector2D MoveBy = FVector2D::ZeroVector;

	/**
	 * Optional. Default empty, at most 64. Screen-pixel offsets from the press point, visited in order before the drop
	 * point, for paths a straight line would not take (eg: around an obstacle). With EndRef None and no MoveBy, the
	 * drag releases at the last one.
	 */
	UPROPERTY(meta = (PythonReadWrite))
	TArray<FVector2D> Waypoints;

	/** Optional. Default false. Swipe with a finger instead of the mouse, for touch-only widgets. Button and Modifiers are then ignored. */
	UPROPERTY(meta = (PythonReadWrite))
	bool bTouch = false;

	/**
	 * Optional. Default 0, at most 60. Seconds to hold the press before the pointer starts moving, eg: for a list
	 * that only lets go of a row after a long press. 0 starts moving on the frame after the press.
	 */
	UPROPERTY(meta = (PythonReadWrite))
	double PressDurationSeconds = 0.0;

	/**
	 * Optional. Default 0, at most 60. Seconds the pointer takes from the press point to the drop point, through the
	 * waypoints. 0 moves one step of about 16 pixels per frame, so the time taken depends on the distance and the frame rate.
	 */
	UPROPERTY(meta = (PythonReadWrite))
	double TravelDurationSeconds = 0.0;

	/**
	 * Optional. Default 0, at most 60. Seconds to hold over the drop point before releasing, eg: for a target that
	 * opens or switches while a drag hovers it. 0 releases on the frame after the last move.
	 */
	UPROPERTY(meta = (PythonReadWrite))
	double ReleaseDurationSeconds = 0.0;
};

/** Inputs to Type. */
USTRUCT(meta = (PythonType))
struct FWidgetExecutorTypeRequest
{
	GENERATED_BODY()

	/** Required. Widget to type into, focused first unless it or a descendant already has the user's focus. */
	UPROPERTY(meta = (PythonReadWrite))
	FName Ref;

	/**
	 * Required unless bSubmit. At most 10000 characters, sent one character event per character, so text widgets apply
	 * their own filtering. A line break is not typed: send Enter with PressKey where one is wanted.
	 */
	UPROPERTY(meta = (PythonReadWrite))
	FString Text;

	/** Optional. Default false. Press Enter after the text, eg: to commit a single-line text box. */
	UPROPERTY(meta = (PythonReadWrite))
	bool bSubmit = false;

	/** Optional. Default 0, the keyboard and mouse user. Slate user that focuses and types, which must exist. */
	UPROPERTY(meta = (PythonReadWrite))
	int32 UserIndex = 0;
};

/** Inputs to PressKey. */
USTRUCT(meta = (PythonType))
struct FWidgetExecutorPressKeyRequest
{
	GENERATED_BODY()

	/**
	 * Required. Key name with optional modifier prefixes, eg: "Enter", "Ctrl+A", "Shift+Alt+F", "Gamepad_DPad_Down".
	 * Gamepad keys are routed as controller input, so focus-driven UIs (eg: CommonUI) treat them like hardware.
	 */
	UPROPERTY(meta = (PythonReadWrite))
	FString Key;

	/**
	 * Optional. Default None, which sends to whatever has the user's focus. Widget to focus first, so that it receives
	 * the key. Focus already inside it stays where it is. Refused when the widget does not take focus.
	 */
	UPROPERTY(meta = (PythonReadWrite))
	FName Ref;

	/**
	 * Optional. Default -1, which picks the keyboard's user, or for a gamepad key the default controller's. Slate user
	 * to send to. An explicit index must name an existing user.
	 */
	UPROPERTY(meta = (PythonReadWrite))
	int32 UserIndex = -1;

	/**
	 * Optional. Default 0, at most 60. Seconds to hold the key between the press and the release. 0 releases it on
	 * the frame after the press.
	 */
	UPROPERTY(meta = (PythonReadWrite))
	double DurationSeconds = 0.0;

	/**
	 * Optional. Default 0, at most 1000. Auto-repeat presses sent right after the press, as a keyboard sends while a
	 * key stays down (eg: 4 moves a list selection five rows with Down). Holding for DurationSeconds sends none.
	 */
	UPROPERTY(meta = (PythonReadWrite))
	int32 RepeatCount = 0;
};

/** Inputs to KeyDown and KeyUp. */
USTRUCT(meta = (PythonType))
struct FWidgetExecutorKeyRequest
{
	GENERATED_BODY()

	/** Required. Key name with optional modifier prefixes, as for PressKey. KeyUp must name a key KeyDown pressed, and is refused otherwise. */
	UPROPERTY(meta = (PythonReadWrite))
	FString Key;

	/** Optional. Default -1, which picks the keyboard's user, or for a gamepad key the default controller's. Slate user to send to. */
	UPROPERTY(meta = (PythonReadWrite))
	int32 UserIndex = -1;
};

/** Inputs to AnalogInput. */
USTRUCT(meta = (PythonType))
struct FWidgetExecutorAnalogInputRequest
{
	GENERATED_BODY()

	/** Required. A one-dimensional axis key, eg: "Gamepad_LeftX", "Gamepad_RightY", "Gamepad_LeftTriggerAxis". No modifier prefixes. */
	UPROPERTY(meta = (PythonReadWrite))
	FString Key;

	/** Optional. Default 0. Axis value, sent unclamped. Hardware reports sticks in -1..1 and triggers in 0..1. */
	UPROPERTY(meta = (PythonReadWrite))
	float Value = 0.0f;

	/**
	 * Optional. Default None, which sends to whatever has the user's focus. Widget to focus first, so that it receives
	 * the axis. Focus already inside it stays where it is. Refused when the widget does not take focus. The first value
	 * is then sent on the next frame.
	 */
	UPROPERTY(meta = (PythonReadWrite))
	FName Ref;

	/** Optional. Default -1, which picks the default controller's user. Slate user to send to. An explicit index must name an existing user. */
	UPROPERTY(meta = (PythonReadWrite))
	int32 UserIndex = -1;

	/**
	 * Optional. Default 0.25, at most 60. Seconds to hold Value, resent every frame as a held stick is, before sending
	 * 0. 0 sends Value once and leaves the axis there until a later AnalogInput sends 0 or ReleaseHeldInput runs.
	 */
	UPROPERTY(meta = (PythonReadWrite))
	double DurationSeconds = 0.25;
};

/** Inputs to MouseMove. */
USTRUCT(meta = (PythonType))
struct FWidgetExecutorMouseMoveRequest
{
	GENERATED_BODY()

	/** Optional. Default None, which moves to ScreenPosition instead. Widget to move over. */
	UPROPERTY(meta = (PythonReadWrite))
	FName Ref;

	/** Optional. Default the center. Where in Ref to move to. Ignored when Ref is None. */
	UPROPERTY(meta = (PythonReadWrite))
	FWidgetExecutorNormalizedPoint Position;

	/** Optional. Default (0, 0). Desktop-space point in screen pixels, used when Ref is None. */
	UPROPERTY(meta = (PythonReadWrite))
	FVector2D ScreenPosition = FVector2D::ZeroVector;

	/** Optional. Default none. Held during the move. */
	UPROPERTY(meta = (PythonReadWrite))
	FWidgetExecutorModifierKeys Modifiers;
};

/** Inputs to MouseDown. */
USTRUCT(meta = (PythonType))
struct FWidgetExecutorMouseDownRequest
{
	GENERATED_BODY()

	/** Optional. Default None, which presses at ScreenPosition instead, on whatever widget is there. Widget to press on. */
	UPROPERTY(meta = (PythonReadWrite))
	FName Ref;

	/** Optional. Default Left. */
	UPROPERTY(meta = (PythonReadWrite))
	EWidgetExecutorMouseButton Button = EWidgetExecutorMouseButton::Left;

	/** Optional. Default none. Held during the press. */
	UPROPERTY(meta = (PythonReadWrite))
	FWidgetExecutorModifierKeys Modifiers;

	/** Optional. Default the center. Where in Ref to press. Ignored when Ref is None. */
	UPROPERTY(meta = (PythonReadWrite))
	FWidgetExecutorNormalizedPoint Position;

	/** Optional. Default (0, 0). Desktop-space point in screen pixels, used when Ref is None. It must be on a window. */
	UPROPERTY(meta = (PythonReadWrite))
	FVector2D ScreenPosition = FVector2D::ZeroVector;
};

/** Inputs to MouseUp. */
USTRUCT(meta = (PythonType))
struct FWidgetExecutorMouseUpRequest
{
	GENERATED_BODY()

	/** Optional. Default Left. The button MouseDown pressed. */
	UPROPERTY(meta = (PythonReadWrite))
	EWidgetExecutorMouseButton Button = EWidgetExecutorMouseButton::Left;

	/** Optional. Default none. Held during the release. */
	UPROPERTY(meta = (PythonReadWrite))
	FWidgetExecutorModifierKeys Modifiers;
};

/** Inputs to TouchStart and TouchMove. */
USTRUCT(meta = (PythonType))
struct FWidgetExecutorTouchRequest
{
	GENERATED_BODY()

	/** Optional. Default None, which touches ScreenPosition instead. Widget to touch. */
	UPROPERTY(meta = (PythonReadWrite))
	FName Ref;

	/** Optional. Default the center. Where in Ref to touch. Ignored when Ref is None. */
	UPROPERTY(meta = (PythonReadWrite))
	FWidgetExecutorNormalizedPoint Position;

	/** Optional. Default (0, 0). Desktop-space point in screen pixels, used when Ref is None. */
	UPROPERTY(meta = (PythonReadWrite))
	FVector2D ScreenPosition = FVector2D::ZeroVector;

	/** Optional. Default 0. Finger 0..9. Several fingers can be down at once on different indices. */
	UPROPERTY(meta = (PythonReadWrite))
	int32 TouchIndex = 0;
};

/** Inputs to TouchEnd. */
USTRUCT(meta = (PythonType))
struct FWidgetExecutorTouchEndRequest
{
	GENERATED_BODY()

	/** Optional. Default 0. Finger to lift, matching its TouchStart. It lifts where it last was. */
	UPROPERTY(meta = (PythonReadWrite))
	int32 TouchIndex = 0;
};

/** Outcome of ReleaseHeldInput. */
USTRUCT(meta = (PythonType))
struct FWidgetExecutorReleaseHeldInputResponse : public FWidgetExecutorResponseBase
{
	GENERATED_BODY()

	/** Buttons, fingers, keys and axes released. */
	UPROPERTY(meta = (PythonReadOnly))
	int32 ReleasedCount = 0;
};

/** A mouse button that is down, as GetInputState reports it. */
USTRUCT(meta = (PythonType))
struct FWidgetExecutorHeldMouseButton
{
	GENERATED_BODY()

	UPROPERTY(meta = (PythonReadOnly))
	EWidgetExecutorMouseButton Button = EWidgetExecutorMouseButton::Left;

	/** True when MouseDown holds it, so MouseUp or ReleaseHeldInput lets it go. False when the user's hardware does, or a Drag still running. */
	UPROPERTY(meta = (PythonReadOnly))
	bool bHeldByMouseDown = false;
};

/** A finger TouchStart put down, as GetInputState reports it. */
USTRUCT(meta = (PythonType))
struct FWidgetExecutorHeldTouch
{
	GENERATED_BODY()

	/** The finger, as TouchMove and TouchEnd take it. */
	UPROPERTY(meta = (PythonReadOnly))
	int32 TouchIndex = 0;

	/** Slate user the finger belongs to. */
	UPROPERTY(meta = (PythonReadOnly))
	int32 UserIndex = 0;

	/** Desktop pixels where the finger is. */
	UPROPERTY(meta = (PythonReadOnly))
	FVector2D ScreenPosition = FVector2D::ZeroVector;
};

/** A keyboard or gamepad key KeyDown holds, as GetInputState reports it. */
USTRUCT(meta = (PythonType))
struct FWidgetExecutorHeldKey
{
	GENERATED_BODY()

	/** Key name, as KeyUp takes it, eg: "LeftShift" or "Gamepad_FaceButton_Bottom". */
	UPROPERTY(meta = (PythonReadOnly))
	FString Key;

	/** Slate user the key is held for. */
	UPROPERTY(meta = (PythonReadOnly))
	int32 UserIndex = 0;

	/** True for a gamepad key, false for a keyboard key. */
	UPROPERTY(meta = (PythonReadOnly))
	bool bGamepad = false;
};

/** A gamepad axis AnalogInput holds away from rest, as GetInputState reports it. */
USTRUCT(meta = (PythonType))
struct FWidgetExecutorHeldAxis
{
	GENERATED_BODY()

	/** Axis key name, eg: "Gamepad_LeftX". */
	UPROPERTY(meta = (PythonReadOnly))
	FString Key;

	/** Slate user the axis is held for. */
	UPROPERTY(meta = (PythonReadOnly))
	int32 UserIndex = 0;

	UPROPERTY(meta = (PythonReadOnly))
	float Value = 0.0f;

	/** Seconds before a timed hold returns the axis to 0. 0 when the axis stays there until AnalogInput sends 0 or ReleaseHeldInput runs. */
	UPROPERTY(meta = (PythonReadOnly))
	double SecondsRemaining = 0.0;
};

/** Where the keys of one Slate user go, as GetInputState reports it. */
USTRUCT(meta = (PythonType))
struct FWidgetExecutorUserFocus
{
	GENERATED_BODY()

	UPROPERTY(meta = (PythonReadOnly))
	int32 UserIndex = 0;

	/** The widget with the user's focus, which PressKey, KeyDown and AnalogInput for that user go to. Type None when nothing has it. */
	UPROPERTY(meta = (PythonReadOnly))
	FWidgetExecutorInputRecipient FocusedWidget;
};

/** Outcome of GetInputState: the input that is active right now, by device. */
USTRUCT(meta = (PythonType))
struct FWidgetExecutorInputStateResponse : public FWidgetExecutorResponseBase
{
	GENERATED_BODY()

	/** True when the tools hold a button, finger, key or axis, a timed AnalogInput included, which ReleaseHeldInput would release. */
	UPROPERTY(meta = (PythonReadOnly))
	bool bHoldsInput = false;

	/** Mouse: every button Slate reports down, whoever holds it. */
	UPROPERTY(meta = (PythonReadOnly))
	TArray<FWidgetExecutorHeldMouseButton> MouseButtons;

	/** Mouse: desktop pixels where Slate's pointer is. */
	UPROPERTY(meta = (PythonReadOnly))
	FVector2D CursorPosition = FVector2D::ZeroVector;

	/**
	 * Mouse: the widget holding the pointer, which gets every mouse event until it lets go (eg: a pressed button, a game viewport). Type None when
	 * none does.
	 */
	UPROPERTY(meta = (PythonReadOnly))
	FWidgetExecutorInputRecipient MouseCaptor;

	/** Touch: the fingers TouchStart put down. */
	UPROPERTY(meta = (PythonReadOnly))
	TArray<FWidgetExecutorHeldTouch> Touches;

	/** Keyboard and gamepad: the keys KeyDown holds, in press order. Held modifiers apply to every later key of their user. */
	UPROPERTY(meta = (PythonReadOnly))
	TArray<FWidgetExecutorHeldKey> Keys;

	/** Gamepad: the axes AnalogInput holds away from rest. */
	UPROPERTY(meta = (PythonReadOnly))
	TArray<FWidgetExecutorHeldAxis> Axes;

	/** Keyboard and gamepad: the focused widget of each Slate user. */
	UPROPERTY(meta = (PythonReadOnly))
	TArray<FWidgetExecutorUserFocus> Users;

	/** Drag, Type, AnalogInput and SelectOption calls that have not completed yet. */
	UPROPERTY(meta = (PythonReadOnly))
	int32 PendingActionCount = 0;

	/**
	 * Seconds before the watchdog releases what the tools hold, counted from the last held-input call. 0 when nothing
	 * is held or WidgetExecutor.HeldInputTimeoutSeconds is 0, which never releases.
	 */
	UPROPERTY(meta = (PythonReadOnly))
	double SecondsUntilAutoRelease = 0.0;
};

/** Inputs to Focus. */
USTRUCT(meta = (PythonType))
struct FWidgetExecutorFocusRequest
{
	GENERATED_BODY()

	/** Required. Widget to focus. */
	UPROPERTY(meta = (PythonReadWrite))
	FName Ref;

	/** Optional. Default 0, the keyboard and mouse user. Slate user to give focus to, which must exist. */
	UPROPERTY(meta = (PythonReadWrite))
	int32 UserIndex = 0;
};

/** Inputs to SelectOption. */
USTRUCT(meta = (PythonType))
struct FWidgetExecutorSelectOptionRequest
{
	GENERATED_BODY()

	/** Required. Combo box, or any widget that shows a list of options when clicked. */
	UPROPERTY(meta = (PythonReadWrite))
	FName Ref;

	/** Required. Text of the option to click among those the click reveals. */
	UPROPERTY(meta = (PythonReadWrite))
	FString Option;

	/** Optional. Default false. Match options containing Option (case-insensitive) instead of exactly equal to it. */
	UPROPERTY(meta = (PythonReadWrite))
	bool bMatchSubstring = false;

	/** Optional. Default 2, at most 60. Seconds to wait for the option to appear and become clickable. */
	UPROPERTY(meta = (PythonReadWrite))
	double TimeoutSeconds = 2.0;
};

/** Outcome of SelectOption. */
USTRUCT(meta = (PythonType))
struct FWidgetExecutorSelectOptionResponse : public FWidgetExecutorPointerResponse
{
	GENERATED_BODY()

	/** Full text of the option clicked, useful with bMatchSubstring. Empty when none was. */
	UPROPERTY(meta = (PythonReadOnly))
	FString SelectedOption;
};

/** Inputs to HitTest. */
USTRUCT(meta = (PythonType))
struct FWidgetExecutorHitTestRequest
{
	GENERATED_BODY()

	/** Required. Widget to test. */
	UPROPERTY(meta = (PythonReadWrite))
	FName Ref;

	/** Optional. Default the center. Point to test when Grid is 1. Ignored otherwise. */
	UPROPERTY(meta = (PythonReadWrite))
	FWidgetExecutorNormalizedPoint Position;

	/** Optional. Default 1, clamped to 1..16. Sample an N x N lattice across the widget instead of Position. */
	UPROPERTY(meta = (PythonReadWrite))
	int32 Grid = 1;
};

/** Outcome of HitTest. bSuccess means the test ran, bReached is its answer. */
USTRUCT(meta = (PythonType))
struct FWidgetExecutorHitTestResponse : public FWidgetExecutorResponseBase
{
	GENERATED_BODY()

	/** True when every sample would reach the widget. */
	UPROPERTY(meta = (PythonReadOnly))
	bool bReached = false;

	UPROPERTY(meta = (PythonReadOnly))
	int32 Samples = 0;

	UPROPERTY(meta = (PythonReadOnly))
	int32 ReachedSamples = 0;

	/** Desktop pixels tested: the first miss when not reached. */
	UPROPERTY(meta = (PythonReadOnly))
	FVector2D ScreenPosition = FVector2D::ZeroVector;

	/** What is in the way at the first miss. Empty when reached. */
	UPROPERTY(meta = (PythonReadOnly))
	FText MissReason;
};

/** Inputs to Screenshot. */
USTRUCT(meta = (PythonType))
struct FWidgetExecutorScreenshotRequest
{
	GENERATED_BODY()

	/** Optional. Default None, which captures the active window, else the first visible regular one. Widget or window to capture. */
	UPROPERTY(meta = (PythonReadWrite))
	FName Ref;
};

/** Inputs to the tools that take only a widget. */
USTRUCT(meta = (PythonType))
struct FWidgetExecutorRefRequest
{
	GENERATED_BODY()

	/** Required. A window, or any widget inside it. */
	UPROPERTY(meta = (PythonReadWrite))
	FName Ref;
};

/** Inputs to ResizeWindow. */
USTRUCT(meta = (PythonType))
struct FWidgetExecutorResizeWindowRequest
{
	GENERATED_BODY()

	/** Required. Window, or any widget inside it. */
	UPROPERTY(meta = (PythonReadWrite))
	FName Ref;

	/** Required unless bMaximize. New width in screen pixels, at least 1. */
	UPROPERTY(meta = (PythonReadWrite))
	int32 Width = 0;

	/** Required unless bMaximize. New height in screen pixels, at least 1. */
	UPROPERTY(meta = (PythonReadWrite))
	int32 Height = 0;

	/** Optional. Default false. Fill the primary display's work area. Works under -RenderOffScreen, unlike SWindow::Maximize. */
	UPROPERTY(meta = (PythonReadWrite))
	bool bMaximize = false;
};

/**
 * Outcome of ResizeWindow: the window rect applied, which the OS may have constrained. Where the OS reports a move
 * only later, as on Mac, X and Y are the position asked for.
 */
USTRUCT(meta = (PythonType))
struct FWidgetExecutorResizeWindowResponse : public FWidgetExecutorResponseBase
{
	GENERATED_BODY()

	UPROPERTY(meta = (PythonReadOnly))
	int32 X = 0;

	UPROPERTY(meta = (PythonReadOnly))
	int32 Y = 0;

	UPROPERTY(meta = (PythonReadOnly))
	int32 Width = 0;

	UPROPERTY(meta = (PythonReadOnly))
	int32 Height = 0;
};

/** Outcome of Screenshot. Image is delivered to MCP clients as an image, not as text. */
USTRUCT(meta = (PythonType))
struct FWidgetExecutorScreenshotResponse : public FWidgetExecutorResponseBase
{
	GENERATED_BODY()

	/** The capture, PNG-encoded. Empty unless bSuccess. */
	UPROPERTY(meta = (PythonReadOnly))
	FToolsetImage Image;

	UPROPERTY(meta = (PythonReadOnly))
	int32 Width = 0;

	UPROPERTY(meta = (PythonReadOnly))
	int32 Height = 0;
};
