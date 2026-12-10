// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Input/WEPointer.h"
#include "Application/SlateApplicationBase.h"
#include "Framework/Application/SlateApplication.h"
#include "Framework/Application/SlateUser.h"
#include "GenericPlatform/GenericPlatformInputDeviceMapper.h"
#include "Input/Events.h"
#include "Input/WEInputCapture.h"
#include "Layout/WidgetPath.h"
#include "Query/WEReachability.h"
#include "WECommon.h"
#include "WETypes.h"
#include "Widgets/SWidget.h"
#include "Widgets/SWindow.h"

namespace UE::WidgetExecutor::Private
{
	void FillPointer(FWidgetExecutorPointerResponse& Response, const FVector2D& Point, const FInputCaptureLog& Log, EInputStep PrimaryStep)
	{
		Log.Fill(Response, PrimaryStep);
		Response.ScreenPosition = Point;
	}

	TValueOrError<FPointerAim, FString> AimAt(const TSharedRef<SWidget>& Widget, const FWidgetExecutorNormalizedPoint& Position,
		const TCHAR* PositionName)
	{
		FString Reason;
		if (!IsNormalizedPoint(Position, PositionName, Reason))
		{
			return MakeError(MoveTemp(Reason));
		}

		const TSharedPtr<SWindow> Window = FSlateApplication::Get().FindWidgetWindow(Widget);
		if (!Window.IsValid())
		{
			return MakeError(FString(TEXT("the widget is not in any window, so there is nothing to send the event to")));
		}

		return MakeValue(FPointerAim{ Widget, Window.ToSharedRef(), WidgetScreenPointAt(*Widget, Position) });
	}

	FKey ToKey(EWidgetExecutorMouseButton Button)
	{
		switch (Button)
		{
		case EWidgetExecutorMouseButton::Right:
			return EKeys::RightMouseButton;
		case EWidgetExecutorMouseButton::Middle:
			return EKeys::MiddleMouseButton;
		case EWidgetExecutorMouseButton::Thumb1:
			return EKeys::ThumbMouseButton;
		case EWidgetExecutorMouseButton::Thumb2:
			return EKeys::ThumbMouseButton2;
		default:
			return EKeys::LeftMouseButton;
		}
	}

	TOptional<FString> CheckMouseButtonFree(const FKey& Button)
	{
		if (!FSlateApplication::Get().GetPressedMouseButtons().Contains(Button))
		{
			return {};
		}
		return FString::Printf(
			TEXT("the %s is already held, so the press would go to the widget holding it; if MouseDown holds it (see GetInputState) call ")
			TEXT("MouseUp or ReleaseHeldInput first, else wait for the Click or Drag holding it to end"),
			*Button.GetDisplayName().ToString());
	}

	TOptional<FString> CheckPointerNotHeldElsewhere(const TSharedRef<SWidget>& Target)
	{
		FSlateApplication& SlateApp = FSlateApplication::Get();
		if (SlateApp.GetPressedMouseButtons().IsEmpty())
		{
			return {};
		}

		const TSharedPtr<FSlateUser> CursorUser = SlateApp.GetCursorUser();
		const TSharedPtr<SWidget> Captor = CursorUser.IsValid() ? CursorUser->GetCursorCaptor() : nullptr;
		if (!Captor.IsValid() || Captor == Target)
		{
			return {};
		}
		return FString::Printf(
			TEXT("%s holds the pointer while a mouse button is down, so the input would go to it; release that button first with MouseUp or ")
				TEXT("ReleaseHeldInput"),
			*DescribeWidget(*Captor));
	}

	bool SendMouseMoveWithHover(const FPointerEvent& MoveEvent)
	{
		FSlateApplication& SlateApp = FSlateApplication::Get();
		FScopedInputCapture Capture(EInputStep::Move);
		bool bHandled = SlateApp.ProcessMouseMoveEvent(MoveEvent);

		// Mid-press the move belongs to the captor, whose hover is not what the pointer is over.
		if (MoveEvent.GetPressedButtons().IsEmpty())
		{
			const FVector2D Position = MoveEvent.GetScreenSpacePosition();
			const FWidgetPath PathUnderPointer = SlateApp.LocateWindowUnderMouse(Position, SlateApp.GetInteractiveTopLevelWindows(),
				/*bIgnoreEnabledStatus*/ false, MoveEvent.GetUserIndex());
			if (PathUnderPointer.IsValid() && !PathUnderPointer.GetLastWidget()->IsHovered())
			{
				// Far outside any window, so Slate finds nothing under the pointer and tells every widget it left.
				const FVector2D Away(-100000.0, -100000.0);
				SlateApp.ProcessMouseMoveEvent(FPointerEvent(MoveEvent.GetUserIndex(), MoveEvent.GetPointerIndex(), Away, Position,
					MoveEvent.GetPressedButtons(), EKeys::Invalid, 0.0f, MoveEvent.GetModifierKeys()));
				bHandled = SlateApp.ProcessMouseMoveEvent(FPointerEvent(MoveEvent.GetUserIndex(), MoveEvent.GetPointerIndex(), Position, Away,
					MoveEvent.GetPressedButtons(), EKeys::Invalid, 0.0f, MoveEvent.GetModifierKeys()));
			}
		}

		Capture.SetProcessResult(bHandled);
		return bHandled;
	}

	FTouchUser GetTouchUser()
	{
		FTouchUser User;
		User.DeviceId = IPlatformInputDeviceMapper::Get().GetDefaultInputDevice();
		const TOptional<int32> MappedUserIndex = FSlateApplication::Get().GetUserIndexForInputDevice(User.DeviceId);
		User.SlateUserIndex = MappedUserIndex.IsSet() ? MappedUserIndex.GetValue() : FSlateApplication::Get().GetUserIndexForMouse();
		return User;
	}

	/** Every Widget Executor finger goes to the same touch user, so the index alone identifies it. */
	static TSet<int32> GFingersDown;

	void SetFingerDown(int32 TouchIndex, bool bDown)
	{
		if (bDown)
		{
			GFingersDown.Add(TouchIndex);
		}
		else
		{
			GFingersDown.Remove(TouchIndex);
		}
	}

	bool IsFingerInUse(int32 SlateUserIndex, int32 TouchIndex)
	{
		if (GFingersDown.Contains(TouchIndex))
		{
			return true;
		}
		// Slate does not expose which fingers are down without capture, so a physical one that nothing captured is not seen here.
		const TSharedPtr<const FSlateUser> User = FSlateApplication::Get().GetUser(SlateUserIndex);
		return User.IsValid() && User->HasCapture(TouchIndex);
	}

	int32 FindFreeTouchIndex(int32 SlateUserIndex)
	{
		for (int32 Index = 0; Index <= MaxTouchIndex; ++Index)
		{
			if (!IsFingerInUse(SlateUserIndex, Index))
			{
				return Index;
			}
		}
		return INDEX_NONE;
	}

	TValueOrError<TUniquePtr<FPointerSession>, FString> FPointerSession::Begin(const FPointerAim& Aim, const FModifierKeysState& Modifiers,
		EPointerCursorMode Mode, EPointerDevice Device)
	{
		FTouchUser TouchUser;
		int32 FreeTouchIndex = INDEX_NONE;
		if (Device == EPointerDevice::Touch)
		{
			TouchUser = GetTouchUser();
			FreeTouchIndex = FindFreeTouchIndex(TouchUser.SlateUserIndex);
			if (FreeTouchIndex == INDEX_NONE)
			{
				return MakeError(FString::Printf(TEXT("all %d fingers are already down; lift one with TouchEnd or ReleaseHeldInput"),
					MaxTouchIndex + 1));
			}
		}
		else if (TOptional<FString> HeldElsewhereReason = CheckPointerNotHeldElsewhere(Aim.Widget))
		{
			return MakeError(MoveTemp(HeldElsewhereReason.GetValue()));
		}

		MovePlatformCursorForPointerInput(Aim.ScreenPoint);

		FString MissReason;
		if (!PointReachesWidget(Aim.Widget, Aim.ScreenPoint, MissReason))
		{
			return MakeError(MoveTemp(MissReason));
		}

		/**
		 * Constructed only now. The session releases any foreign capture, which tells the captor it lost the pointer,
		 * and a refused action must not have done that. The hit test above does not depend on capture.
		 */
		TUniquePtr<FPointerSession> Session(new FPointerSession(Aim, Modifiers, Mode));
		if (Device == EPointerDevice::Touch)
		{
			Session->TouchIndex = FreeTouchIndex;
			Session->UserIndex = TouchUser.SlateUserIndex;
			Session->TouchDeviceId = TouchUser.DeviceId;
		}
		return MakeValue(MoveTemp(Session));
	}

	FPointerSession::FPointerSession(const FPointerAim& Aim, const FModifierKeysState& InModifiers, EPointerCursorMode InMode)
		: Window(Aim.Window)
		, Modifiers(InModifiers)
		, Mode(InMode)
		, UserIndex(FSlateApplication::Get().GetUserIndexForMouse())
		, Position(Aim.ScreenPoint)
		, InputRedirect(Aim.Widget)
	{
	}

	FPointerSession::~FPointerSession()
	{
		if (!FSlateApplication::IsInitialized())
		{
			return;
		}

		// Copied: Release removes from PressedButtons.
		const TSet<FKey> StillPressed = PressedButtons;
		for (const FKey& Button : StillPressed)
		{
			Release(Button);
		}
	}

	void FPointerSession::SetCursorPos(const FVector2D& NewPosition)
	{
		if (Mode == EPointerCursorMode::MoveOS)
		{
			FSlateApplication::Get().SetCursorPos(NewPosition);
			return;
		}

		// Detached only now, after every check, so a refused action never swaps the cursor.
		if (!DetachedCursor.IsValid())
		{
			DetachedCursor = MakeUnique<FScopedSlateDetachedCursor>();
		}
		DetachedCursor->SetCursorPos(NewPosition);
	}

	bool FPointerSession::MoveTo(const FVector2D& NewPosition)
	{
		// Set before the event, so handlers reading FSlateApplication::GetCursorPos see the same point.
		SetCursorPos(NewPosition);

		const FVector2D LastPosition = Position;
		Position = NewPosition;

		if (IsTouch())
		{
			// A finger only exists while down. Before the press there is nothing to move.
			if (PressedButtons.IsEmpty())
			{
				return false;
			}
			FScopedInputCapture Capture(EInputStep::Move);
			FSlateApplication::Get().ProcessTouchMovedEvent(FPointerEvent(TouchDeviceId, TouchIndex, NewPosition, LastPosition, /*InForce*/ 1.0f,
				/*bPressLeftMouseButton*/ true, /*bInIsForceChanged*/ false, /*bInIsFirstMove*/ false, FModifierKeysState(),
					TOptional<int32>(UserIndex)));
			return false;
		}

		return SendMouseMoveWithHover(FPointerEvent(UserIndex, FSlateApplicationBase::CursorPointerIndex, NewPosition, LastPosition, PressedButtons,
			EKeys::Invalid, 0.0f, Modifiers));
	}

	bool FPointerSession::Press(const FKey& Button, bool bDoubleClick)
	{
		if (IsTouch())
		{
			PressedButtons.Add(EKeys::LeftMouseButton);
			SetFingerDown(TouchIndex, /*bDown*/ true);
			// Slate's touch entry points do not report whether a widget handled the touch, but the capture does.
			FScopedInputCapture Capture(EInputStep::Press);
			FSlateApplication::Get().ProcessTouchStartedEvent(Window->GetNativeWindow(), FPointerEvent(TouchDeviceId, TouchIndex, Position, Position,
				/*InForce*/ 1.0f, /*bPressLeftMouseButton*/ true, /*bInIsForceChanged*/ false, /*bInIsFirstMove*/ false, FModifierKeysState(),
					TOptional<int32>(UserIndex)));
			return false;
		}

		PressedButtons.Add(Button);
		const FPointerEvent PressEvent(UserIndex, FSlateApplicationBase::CursorPointerIndex, Position, Position, PressedButtons, Button, 0.0f,
			Modifiers);

		/**
		 * A double-click event stands in for the second press, as the platform sends it. The result is not given to
		 * the capture: Slate answers true for a press whether or not a widget took it, so only the routing passes
		 * say what handled it.
		 */
		FScopedInputCapture Capture(EInputStep::Press);
		return bDoubleClick
			? FSlateApplication::Get().ProcessMouseButtonDoubleClickEvent(Window->GetNativeWindow(), PressEvent)
			: FSlateApplication::Get().ProcessMouseButtonDownEvent(Window->GetNativeWindow(), PressEvent);
	}

	bool FPointerSession::Release(const FKey& Button)
	{
		if (IsTouch())
		{
			if (PressedButtons.Remove(EKeys::LeftMouseButton) == 0)
			{
				return false;
			}
			// The finger stays taken until Slate has routed its end, so a handler cannot start another on the same index.
			{
				FScopedInputCapture Capture(EInputStep::Release);
				FSlateApplication::Get().ProcessTouchEndedEvent(FPointerEvent(TouchDeviceId, TouchIndex, Position, Position, /*InForce*/ 0.0f,
					/*bPressLeftMouseButton*/ true, /*bInIsForceChanged*/ false, /*bInIsFirstMove*/ false, FModifierKeysState(),
						TOptional<int32>(UserIndex)));
			}
			SetFingerDown(TouchIndex, /*bDown*/ false);
			return false;
		}

		PressedButtons.Remove(Button);
		const FPointerEvent ReleaseEvent(UserIndex, FSlateApplicationBase::CursorPointerIndex, Position, Position, PressedButtons, Button, 0.0f,
			Modifiers);
		FScopedInputCapture Capture(EInputStep::Release);
		const bool bHandled = FSlateApplication::Get().ProcessMouseButtonUpEvent(ReleaseEvent);
		Capture.SetProcessResult(bHandled);
		return bHandled;
	}

	bool FPointerSession::Wheel(float Delta)
	{
		// EKeys::Invalid as the effecting button, as FSlateApplication::OnMouseWheel sends hardware wheel events.
		const FPointerEvent WheelEvent(UserIndex, FSlateApplicationBase::CursorPointerIndex, Position, Position, PressedButtons, EKeys::Invalid,
			Delta, Modifiers);
		FScopedInputCapture Capture(EInputStep::Wheel);
		const bool bHandled = FSlateApplication::Get().ProcessMouseWheelOrGestureEvent(WheelEvent, /*InGestureEvent*/ nullptr);
		Capture.SetProcessResult(bHandled);
		return bHandled;
	}

	bool FPointerSession::ScrollGesture(const FVector2D& Delta)
	{
		/**
		 * Slate falls back from OnTouchGesture to OnMouseWheel only on a non-zero wheel delta, so a zero-delta carrier
		 * keeps the gesture from also scrolling as a wheel notch.
		 */
		const FPointerEvent Carrier(UserIndex, FSlateApplicationBase::CursorPointerIndex, Position, Position, PressedButtons, EKeys::Invalid, 0.0f,
			Modifiers);
		const FPointerEvent GestureEvent(IPlatformInputDeviceMapper::Get().GetDefaultInputDevice(), Position, Position, PressedButtons, Modifiers,
			EGestureEvent::Scroll, EGesturePhase::Update, Delta, /*bInIsDirectionInvertedFromDevice*/ false);
		FScopedInputCapture Capture(EInputStep::Wheel);
		const bool bHandled = FSlateApplication::Get().ProcessMouseWheelOrGestureEvent(Carrier, &GestureEvent);
		Capture.SetProcessResult(bHandled);
		return bHandled;
	}
}
