// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Set.h"
#include "Containers/UnrealString.h"
#include "CoreTypes.h"
#include "GenericPlatform/GenericApplication.h"
#include "Input/WEInputCapture.h"
#include "Input/WEInputScope.h"
#include "InputCoreTypes.h"
#include "Math/Vector2D.h"
#include "Misc/CoreMiscDefines.h"
#include "Misc/Optional.h"
#include "Templates/SharedPointer.h"
#include "Templates/UniquePtr.h"
#include "Templates/ValueOrError.h"
#include "UObject/NameTypes.h"
#include "WETypes.h"

class SWidget;
class SWindow;
struct FPointerEvent;

namespace UE::WidgetExecutor::Private
{
	/** Fills a pointer response from what the action's input did, with the point it acted at. */
	void FillPointer(FWidgetExecutorPointerResponse& Response, const FVector2D& Point, const FInputCaptureLog& Log, EInputStep PrimaryStep);

	/** Where a pointer action aims: the widget, its window, and the desktop-space point inside it. */
	struct FPointerAim
	{
		TSharedRef<SWidget> Widget;
		TSharedRef<SWindow> Window;
		FVector2D ScreenPoint;
	};

	/** Validates Position and finds Widget's window and the point to aim at. No side effects. */
	TValueOrError<FPointerAim, FString> AimAt(const TSharedRef<SWidget>& Widget, const FWidgetExecutorNormalizedPoint& Position,
		const TCHAR* PositionName);

	FKey ToKey(EWidgetExecutorMouseButton Button);

	/**
	 * Refusal reason when Slate already reports Button as held (by MouseDown, or by the user), since a press would
	 * then route to the captor rather than the widget under the pointer. Unset when the button is free.
	 */
	TOptional<FString> CheckMouseButtonFree(const FKey& Button);

	/**
	 * Refusal reason when a mouse button is down and a widget other than Target holds the pointer: Slate routes every
	 * mouse event to that captor until the button is up, whatever is under the pointer. Unset otherwise.
	 */
	TOptional<FString> CheckPointerNotHeldElsewhere(const TSharedRef<SWidget>& Target);

	/**
	 * Routes a mouse move and makes sure the widget under it ends up hovered. Returns whether a widget handled it.
	 *
	 * A widget has one hovered flag for every pointer, and Slate only tells it the cursor entered when the cursor was
	 * not over it before. A finger lifting from the widget clears the flag while the cursor still rests there, so a
	 * later move to that same widget would leave it unhovered, and a button that is not hovered does not click. With
	 * no button down, the cursor is then moved away and back, which Slate reports as a leave and an enter.
	 */
	bool SendMouseMoveWithHover(const FPointerEvent& MoveEvent);

	/** The device and Slate user every event of a finger carries. */
	struct FTouchUser
	{
		FInputDeviceId DeviceId;
		int32 SlateUserIndex = INDEX_NONE;
	};

	/**
	 * The default input device and its Slate user, falling back to the cursor's user, which exists in every session
	 * and tracks fingers too.
	 */
	FTouchUser GetTouchUser();

	/** Fingers are indices below the cursor's pointer index. */
	constexpr int32 MaxTouchIndex = ETouchIndex::CursorPointerIndex - 1;

	/** Records a finger Widget Executor put down or lifted, since Slate's own record of active fingers is not public. */
	void SetFingerDown(int32 TouchIndex, bool bDown);

	/** True when Widget Executor holds the finger down, or a widget holds capture on it for the user. */
	bool IsFingerInUse(int32 SlateUserIndex, int32 TouchIndex);

	/** The lowest finger index not in use for the user, or INDEX_NONE when all are. */
	int32 FindFreeTouchIndex(int32 SlateUserIndex);

	enum class EPointerCursorMode : uint8
	{
		/** Move Slate's pointer only, restoring it afterwards. The OS cursor stays put (except on Mac). */
		Detached,
		/** Move the real cursor and leave it, so hover state outlives the call. */
		MoveOS,
	};

	enum class EPointerDevice : uint8
	{
		Mouse,
		/** A finger on the lowest free touch index. It presses and releases as the left button does. */
		Touch,
	};

	/**
	 * One synthetic pointer gesture, the shared pipeline behind every one-shot pointer action: hit-tests the aim,
	 * releases foreign capture, then sends events at the user and pointer index hardware would use. Begin refuses
	 * before any event is sent, and before any capture is released, when the point would not reach the widget.
	 * In Detached mode the cursor detaches on the first event, so callers can run further checks between Begin and
	 * acting.
	 */
	class FPointerSession
	{
	public:
		static TValueOrError<TUniquePtr<FPointerSession>, FString> Begin(const FPointerAim& Aim, const FModifierKeysState& Modifiers,
			EPointerCursorMode Mode, EPointerDevice Device = EPointerDevice::Mouse);

		/** Releases any button still held, so a gesture abandoned mid-way (eg: a cancelled drag) never leaves one stuck down. */
		~FPointerSession();

		FPointerSession(const FPointerSession&) = delete;
		FPointerSession& operator=(const FPointerSession&) = delete;

		/** Moves the pointer, with any held buttons, and sends the move. Returns whether a widget handled it. */
		bool MoveTo(const FVector2D& Position);

		/** Presses Button at the current position, in the aimed window. A finger always presses as the left button. */
		bool Press(const FKey& Button, bool bDoubleClick = false);

		bool Release(const FKey& Button);

		/** One wheel notch per call. Panels apply one step per event regardless of the delta. */
		bool Wheel(float Delta);

		/** One trackpad scroll gesture, which only widgets handling OnTouchGesture receive. */
		bool ScrollGesture(const FVector2D& Delta);

		FVector2D GetPosition() const
		{
			return Position;
		}

	private:
		FPointerSession(const FPointerAim& Aim, const FModifierKeysState& InModifiers, EPointerCursorMode InMode);

		void SetCursorPos(const FVector2D& NewPosition);

		bool IsTouch() const
		{
			return TouchIndex != INDEX_NONE;
		}

		TSharedRef<SWindow> Window;
		FModifierKeysState Modifiers;
		EPointerCursorMode Mode;
		uint32 UserIndex = 0;
		FInputDeviceId TouchDeviceId;
		int32 TouchIndex = INDEX_NONE;
		FVector2D Position;
		TSet<FKey> PressedButtons;
		FScopedSlateInputRedirect InputRedirect;
		TUniquePtr<FScopedSlateDetachedCursor> DetachedCursor;

		/** For the whole gesture, so a drag spanning frames keeps its hover with the application in the background. */
		FScopedInactiveAppInput InactiveAppInput;
	};

	/** How FHeldClick presses. The defaults are a left mouse click on the center of the widget, with no modifier. */
	struct FHeldClickOptions
	{
		/** A finger always presses as the left button. */
		FKey Button = EKeys::LeftMouseButton;
		FModifierKeysState Modifiers;
		FWidgetExecutorNormalizedPoint Position;
		EPointerDevice Device = EPointerDevice::Mouse;
	};

	/**
	 * A click whose press is in and whose release is still owed. The Click tool and the two clicks of SelectOption
	 * are made with it, so each presses on one frame and releases on a later one. Destroying it without Release lets
	 * go of the button through its session.
	 */
	class FHeldClick
	{
	public:
		/** Moves into Widget and presses, once the click is known to reach it. The error is why nothing was sent. */
		static TValueOrError<TUniquePtr<FHeldClick>, FString> Press(const TSharedRef<SWidget>& Widget,
			const FHeldClickOptions& Options = FHeldClickOptions());

		/** Lets go of the button and keeps the pointer where it is, for the second press of a double-click. */
		void Lift();

		/** Presses again in place, as the second press of a double-click. */
		void PressAgain();

		/** Lets go of the button if it is down, ends the session and returns what the whole click did. Call once. */
		FWidgetExecutorPointerResponse Release();

		bool IsDown() const
		{
			return bDown;
		}

	private:
		FHeldClick() = default;

		TUniquePtr<FPointerSession> Pointer;
		FKey Button;
		bool bDown = false;

		/** What the presses and the releases did, collected over the frames they span. */
		FInputCaptureLog Log;
	};
}
