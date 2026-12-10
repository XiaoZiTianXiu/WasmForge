// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Input/WEHeldInput.h"
#include "Application/SlateApplicationBase.h"
#include "Async/WEPostSlateTickRunner.h"
#include "Async/WESelectOption.h"
#include "Framework/Application/SlateApplication.h"
#include "Framework/Application/SlateUser.h"
#include "HAL/IConsoleManager.h"
#include "HAL/PlatformTime.h"
#include "Input/Events.h"
#include "Input/WEInputCapture.h"
#include "Input/WEInputScope.h"
#include "Input/WEKeyboard.h"
#include "Input/WEPointer.h"
#include "Layout/WidgetPath.h"
#include "Math/UnrealMathUtility.h"
#include "Misc/Optional.h"
#include "Query/WEReachability.h"
#include "Templates/UniquePtr.h"
#include "Templates/ValueOrError.h"
#include "WECommon.h"
#include "WELog.h"
#include "WESubsystem.h"
#include "Widgets/SWidget.h"
#include "Widgets/SWindow.h"

namespace UE::WidgetExecutor::Private
{
	static float GHeldInputTimeoutSeconds = 100.0f;
	static FAutoConsoleVariableRef CVarHeldInputTimeoutSeconds(
		TEXT("WidgetExecutor.HeldInputTimeoutSeconds"),
		GHeldInputTimeoutSeconds,
		TEXT("Seconds input held by MouseDown, TouchStart, KeyDown or AnalogInput may go without another held-input tool call before it is ")
			TEXT("released. 0 never releases."),
		ECVF_Default);

	/** Moves Slate's pointer and the OS cursor together, then routes the move with the buttons Slate reports held. */
	static bool SendMouseMove(const FVector2D& Position, const FVector2D& LastPosition, const FModifierKeysState& Modifiers)
	{
		FSlateApplication& SlateApp = FSlateApplication::Get();

		// Moving the cursor first lets Slate drop the OS echo as a zero-delta move and keeps GetCursorPos in step.
		SlateApp.SetCursorPos(Position);
		return SendMouseMoveWithHover(FPointerEvent(SlateApp.GetUserIndexForMouse(), FSlateApplicationBase::CursorPointerIndex, Position,
			LastPosition, SlateApp.GetPressedMouseButtons(), EKeys::Invalid, 0.0f, Modifiers));
	}

	/** Routes a press or release. Like the platform path, the event reports the button set as it is after the change. */
	static bool SendMouseButton(const TSharedPtr<SWindow>& Window, const FVector2D& Position, const FKey& Button, bool bDown,
		const FModifierKeysState& Modifiers)
	{
		FSlateApplication& SlateApp = FSlateApplication::Get();

		TSet<FKey> PressedButtons = SlateApp.GetPressedMouseButtons();
		if (bDown)
		{
			PressedButtons.Add(Button);
		}
		else
		{
			PressedButtons.Remove(Button);
		}

		const FPointerEvent Event(SlateApp.GetUserIndexForMouse(), FSlateApplicationBase::CursorPointerIndex, Position, Position, PressedButtons,
			Button, 0.0f, Modifiers);
		if (!bDown)
		{
			bool bHandled = false;
			{
				FScopedInputCapture Capture(EInputStep::Release);
				bHandled = SlateApp.ProcessMouseButtonUpEvent(Event);
				Capture.SetProcessResult(bHandled);
			}

			// A redirect that ended mid-press parked its captor, so this release could hit-test normally.
			if (SlateApp.GetPressedMouseButtons().IsEmpty())
			{
				FScopedSlateInputRedirect::RestoreDeferredCapture();
			}
			return bHandled;
		}
		// The result is not given to the capture: Slate answers true for a press whether or not a widget took it.
		FScopedInputCapture Capture(EInputStep::Press);
		return SlateApp.ProcessMouseButtonDownEvent(Window.IsValid() ? Window->GetNativeWindow() : nullptr, Event);
	}

	enum class ETouchPhase : uint8
	{
		Start,
		Move,
		End,
	};

	/** Routes one touch event as the platform touch path does. Slate's touch entry points do not report handling, the capture does. */
	static void SendTouch(ETouchPhase Phase, int32 TouchIndex, const FHeldTouch& Touch, const FVector2D& LastPosition,
		const TSharedPtr<SWindow>& Window = nullptr)
	{
		FSlateApplication& SlateApp = FSlateApplication::Get();

		// Slate finds the window for a touch move or an uncaptured release under the OS cursor, so the cursor follows the finger.
		SlateApp.SetCursorPos(Touch.Position);

		const FPointerEvent Event(Touch.DeviceId, TouchIndex, Touch.Position, LastPosition, Phase == ETouchPhase::End ? 0.0f : 1.0f,
			/*bPressLeftMouseButton*/ true, /*bInIsForceChanged*/ false, /*bInIsFirstMove*/ false, FModifierKeysState(),
				TOptional<int32>(Touch.SlateUserIndex));
		EInputStep Step = EInputStep::Release;
		if (Phase == ETouchPhase::Start)
		{
			Step = EInputStep::Press;
		}
		else if (Phase == ETouchPhase::Move)
		{
			Step = EInputStep::Move;
		}
		FScopedInputCapture Capture(Step);
		switch (Phase)
		{
		case ETouchPhase::Start:
			SetFingerDown(TouchIndex, /*bDown*/ true);
			SlateApp.ProcessTouchStartedEvent(Window.IsValid() ? Window->GetNativeWindow() : nullptr, Event);
			break;
		case ETouchPhase::Move:
			SlateApp.ProcessTouchMovedEvent(Event);
			break;
		case ETouchPhase::End:
			// The finger stays taken until Slate has routed its end, so a handler cannot start another on the same index.
			SlateApp.ProcessTouchEndedEvent(Event);
			SetFingerDown(TouchIndex, /*bDown*/ false);
			if (SlateApp.GetPressedMouseButtons().IsEmpty())
			{
				FScopedSlateInputRedirect::RestoreDeferredCapture();
			}
			break;
		}
	}

	bool SendAnalog(const FResolvedKey& Axis, float Value)
	{
		FScopedInputCapture Capture(EInputStep::Analog);
		const bool bHandled = FSlateApplication::Get().ProcessAnalogInputEvent(
			FAnalogInputEvent(Axis.Key, Axis.Modifiers, Axis.DeviceId, /*bInIsRepeat*/ false, 0, 0, Value, Axis.SlateUserIndex));
		Capture.SetProcessResult(bHandled);
		return bHandled;
	}

	struct FTimedAxisHold
	{
		FResolvedKey Axis;
		float Value = 0.0f;
		double DurationSeconds = 0.0;
		double EndTime = 0.0;

		/** The widget the call named, which must still have focus when the first value is sent a frame later. */
		FFocusedInputTarget Target;

		/** What the hold's input did, collected over the frames it spans. */
		FInputCaptureLog Log;

		/** Set once the first value is sent. Before that there is nothing to return to rest. */
		bool bStarted = false;

		/** Set once the axis is back at 0, by the hold ending or by ReleaseHeldInput, or once it is left at its value. */
		bool bReleased = false;

		/** Returns the axis to rest once. */
		void Release()
		{
			// Marked first, so a handler of the zero that starts this axis again does not release it a second time.
			const bool bSendZero = bStarted && !bReleased && FSlateApplication::IsInitialized();
			bReleased = true;
			if (bSendZero)
			{
				FScopedInputCaptureLog LogScope(Log);
				SendAnalog(Axis, 0.0f);
			}
		}

		/** Cancelling or shutting down drops the hold mid-way, which must still return the axis to rest. */
		~FTimedAxisHold()
		{
			Release();
		}
	};

	/** Sends the hold's first value. Returns true when that is all there is to it: a value left on the axis, or 0. */
	static bool BeginAxisHold(const TSharedRef<FTimedAxisHold>& Hold, FHeldInput& Held)
	{
		Hold->bStarted = true;
		const FResolvedKey Axis = Hold->Axis;

		// A timed hold still running on this axis would resend its own value next frame, so it ends here. Copied: releasing sends input.
		for (const TWeakPtr<FTimedAxisHold>& WeakHold : TArray<TWeakPtr<FTimedAxisHold>>(Held.TimedAxes))
		{
			const TSharedPtr<FTimedAxisHold> Running = WeakHold.Pin();
			if (Running.IsValid() && Running->Axis.Key == Axis.Key && Running->Axis.SlateUserIndex == Axis.SlateUserIndex)
			{
				Running->Release();
			}
		}

		{
			FScopedInputCaptureLog LogScope(Hold->Log);
			SendAnalog(Axis, Hold->Value);
		}

		// A timed hold supersedes any value left on the axis, and ends at 0 itself.
		Held.Axes.RemoveAll([&Axis](const FHeldAxis& Other)
		{
			return Other.Axis.Key == Axis.Key && Other.Axis.SlateUserIndex == Axis.SlateUserIndex;
		});

		if (Hold->DurationSeconds == 0.0 || Hold->Value == 0.0f)
		{
			if (Hold->Value != 0.0f)
			{
				Held.Axes.Add(FHeldAxis{ Axis, Hold->Value });
			}

			// Nothing left for the hold to return to rest: the value stays on the axis, or is 0 already.
			Hold->bReleased = true;
			Held.NoteActivity();
			return true;
		}

		Hold->EndTime = FPlatformTime::Seconds() + Hold->DurationSeconds;

		// Tracked so ReleaseHeldInput, the end of PIE and the teardown of the subsystem end the hold early.
		Held.TimedAxes.RemoveAll([](const TWeakPtr<FTimedAxisHold>& Other) { return !Other.IsValid(); });
		Held.TimedAxes.Add(Hold);
		Held.NoteActivity();
		return false;
	}

	/**
	 * The point a held pointer tool aims at: inside Ref at Position, or ScreenPosition when Ref is None. OutWidget
	 * is the resolved widget, null for a screen point.
	 */
	static TValueOrError<FVector2D, FString> ResolveTargetPoint(FName Ref, const FWidgetExecutorNormalizedPoint& Position,
		const FVector2D& ScreenPosition, TSharedPtr<SWidget>& OutWidget)
	{
		OutWidget.Reset();
		if (Ref.IsNone())
		{
			if (!FMath::IsFinite(ScreenPosition.X) || !FMath::IsFinite(ScreenPosition.Y))
			{
				return MakeError(FString(TEXT("ScreenPosition must be finite numbers")));
			}
			return MakeValue(ScreenPosition);
		}

		FString Reason;
		OutWidget = ResolveRef(Ref, Reason);
		if (!OutWidget.IsValid())
		{
			return MakeError(MoveTemp(Reason));
		}
		if (!IsNormalizedPoint(Position, TEXT("Position"), Reason) || !HasArrangedSize(*OutWidget, Reason))
		{
			return MakeError(MoveTemp(Reason));
		}
		return MakeValue(WidgetScreenPointAt(*OutWidget, Position));
	}

	/** The widget path under a desktop point. The lookup consults the window under the OS cursor first, so the cursor moves there. */
	static FWidgetPath LocatePathAt(const FVector2D& Point)
	{
		FSlateApplication& SlateApp = FSlateApplication::Get();
		SlateApp.SetCursorPos(Point);
		MovePlatformCursorForPointerInput(Point);
		return SlateApp.LocateWindowUnderMouse(Point, SlateApp.GetInteractiveTopLevelWindows());
	}

	static TOptional<FString> CheckTouchIndex(int32 TouchIndex)
	{
		if (TouchIndex < 0 || TouchIndex > MaxTouchIndex)
		{
			return FString::Printf(TEXT("TouchIndex %d is out of range; it must be 0..%d"), TouchIndex, MaxTouchIndex);
		}
		return {};
	}

	/** True when Slate is running and the subsystem holds its trackers, else false with OutReason filled. */
	static bool IsReady(const TSharedPtr<FHeldInput>& HeldInput, FString& OutReason)
	{
		if (!HeldInput.IsValid())
		{
			OutReason = TEXT("the Widget Executor subsystem is not running");
			return false;
		}
		return IsSlateRunning(OutReason);
	}

	FHeldInput::~FHeldInput()
	{
		ReleaseAll();
	}

	void FHeldInput::NoteActivity()
	{
		LastActivityTime = FPlatformTime::Seconds();

		if (MouseButtons.IsEmpty() && Touches.IsEmpty())
		{
			InactiveAppInput.Reset();
		}
		else if (!InactiveAppInput.IsValid())
		{
			InactiveAppInput = MakeUnique<FScopedInactiveAppInput>();
		}

		// The watchdog unregisters itself once nothing is held, so it only needs starting when a hold begins.
		if (IsHoldingAnything() && !WatchdogHandle.IsValid())
		{
			WatchdogHandle = FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateRaw(this, &FHeldInput::TickWatchdog));
		}
	}

	int32 FHeldInput::ReleaseAll()
	{
		if (WatchdogHandle.IsValid())
		{
			FTSTicker::RemoveTicker(WatchdogHandle);
			WatchdogHandle.Reset();
		}

		if (!FSlateApplication::IsInitialized())
		{
			MouseButtons.Empty();
			Touches.Empty();
			Keys.Empty();
			Axes.Empty();
			TimedAxes.Empty();
			InactiveAppInput.Reset();
			return 0;
		}

		FSlateApplication& SlateApp = FSlateApplication::Get();
		int32 ReleasedCount = 0;

		/**
		 * Each list is moved out before its releases are sent, and not cleared after: a handler of a release may hold
		 * something new, which must stay tracked.
		 *
		 * Buttons before fingers: a touch end also drops the left button from Slate's pressed set, which would hide a
		 * held MouseDown from this sweep.
		 */
		for (const FKey& Button : TSet<FKey>(MoveTemp(MouseButtons)))
		{
			// Skipped when the user's hardware already released it, since Slate has then routed the release.
			if (SlateApp.GetPressedMouseButtons().Contains(Button))
			{
				SendMouseButton(nullptr, SlateApp.GetCursorPos(), Button, /*bDown*/ false, FModifierKeysState());
				++ReleasedCount;
			}
		}

		for (const TPair<int32, FHeldTouch>& Finger : TMap<int32, FHeldTouch>(MoveTemp(Touches)))
		{
			SendTouch(ETouchPhase::End, Finger.Key, Finger.Value, Finger.Value.Position);
			++ReleasedCount;
		}

		// Latest first, so each release carries the modifiers pressed before it, as letting go of a keyboard does.
		while (!Keys.IsEmpty())
		{
			const FResolvedKey Key = Keys.Pop();
			SendKey(WithHeldModifiers(Key), /*bDown*/ false);
			++ReleasedCount;
		}

		for (const FHeldAxis& Held : TArray<FHeldAxis>(MoveTemp(Axes)))
		{
			SendAnalog(Held.Axis, 0.0f);
			++ReleasedCount;
		}

		// The hold's own step then finds it released and resolves on the next frame.
		for (const TWeakPtr<FTimedAxisHold>& WeakHold : TArray<TWeakPtr<FTimedAxisHold>>(MoveTemp(TimedAxes)))
		{
			const TSharedPtr<FTimedAxisHold> Hold = WeakHold.Pin();
			if (Hold.IsValid() && !Hold->bReleased)
			{
				Hold->Release();
				++ReleasedCount;
			}
		}
		TimedAxes.Empty();

		// Unconditionally: a press the hardware ended for us leaves parked capture nothing else would restore.
		FScopedSlateInputRedirect::RestoreDeferredCapture();
		if (MouseButtons.IsEmpty() && Touches.IsEmpty())
		{
			InactiveAppInput.Reset();
		}
		return ReleasedCount;
	}

	int32 FHeldInput::FindKey(const TArray<FResolvedKey>& Items, const FResolvedKey& Key)
	{
		return Items.IndexOfByPredicate([&Key](const FResolvedKey& Item)
		{
			return Item.Key == Key.Key && Item.SlateUserIndex == Key.SlateUserIndex;
		});
	}

	FResolvedKey FHeldInput::WithHeldModifiers(const FResolvedKey& Key) const
	{
		const auto IsHeld = [this, &Key](const FKey& Modifier)
		{
			return Keys.ContainsByPredicate([&Key, &Modifier](const FResolvedKey& Held)
			{
				return Held.Key == Modifier && Held.SlateUserIndex == Key.SlateUserIndex;
			});
		};

		const FModifierKeysState& Own = Key.Modifiers;
		FResolvedKey Merged = Key;
		Merged.Modifiers = FModifierKeysState(
			Own.IsLeftShiftDown() || IsHeld(EKeys::LeftShift),
			Own.IsRightShiftDown() || IsHeld(EKeys::RightShift),
			Own.IsLeftControlDown() || IsHeld(EKeys::LeftControl),
			Own.IsRightControlDown() || IsHeld(EKeys::RightControl),
			Own.IsLeftAltDown() || IsHeld(EKeys::LeftAlt),
			Own.IsRightAltDown() || IsHeld(EKeys::RightAlt),
			Own.IsLeftCommandDown() || IsHeld(EKeys::LeftCommand),
			Own.IsRightCommandDown() || IsHeld(EKeys::RightCommand),
			Own.AreCapsLocked());
		return Merged;
	}

	bool FHeldInput::ForgetKey(const FResolvedKey& Key)
	{
		// RemoveAt rather than RemoveAtSwap keeps press order, which ReleaseAll unwinds.
		const int32 HeldIndex = FindKey(Keys, Key);
		if (HeldIndex == INDEX_NONE)
		{
			return false;
		}
		Keys.RemoveAt(HeldIndex);
		return true;
	}

	bool FHeldInput::IsHoldingAnything() const
	{
		return !MouseButtons.IsEmpty() || !Touches.IsEmpty() || !Keys.IsEmpty() || !Axes.IsEmpty();
	}

	double FHeldInput::GetSecondsUntilAutoRelease() const
	{
		if (!IsHoldingAnything() || GHeldInputTimeoutSeconds <= 0.0f)
		{
			return 0.0;
		}
		return FMath::Max(0.0, GHeldInputTimeoutSeconds - (FPlatformTime::Seconds() - LastActivityTime));
	}

	bool FHeldInput::TickWatchdog(float /*DeltaTime*/)
	{
		if (!IsHoldingAnything())
		{
			WatchdogHandle.Reset();
			return false;
		}

		if (GHeldInputTimeoutSeconds <= 0.0f || FPlatformTime::Seconds() - LastActivityTime < GHeldInputTimeoutSeconds)
		{
			return true;
		}

		UE_LOGF(LogWidgetExecutor, Display,
			"%d button(s), %d finger(s), %d key(s) and %d axis(es) held for over %gs without a tool call, releasing them",
			MouseButtons.Num(), Touches.Num(), Keys.Num(), Axes.Num(), GHeldInputTimeoutSeconds);

		// Reset first: ReleaseAll would otherwise remove the ticker that is running.
		WatchdogHandle.Reset();
		ReleaseAll();
		return false;
	}
}

FWidgetExecutorPointerResponse UWidgetExecutorSubsystem::MouseMove(const FWidgetExecutorMouseMoveRequest& Request)
{
	using namespace UE::WidgetExecutor::Private;

	constexpr const TCHAR* Tool = TEXT("MouseMove");
	FString Reason;
	if (!IsReady(HeldInput, Reason))
	{
		return Refuse<FWidgetExecutorPointerResponse>(Tool, Request.Ref, Reason);
	}

	TSharedPtr<SWidget> Widget;
	TValueOrError<FVector2D, FString> Point = ResolveTargetPoint(Request.Ref, Request.Position, Request.ScreenPosition, Widget);
	if (Point.HasError())
	{
		return Refuse<FWidgetExecutorPointerResponse>(Tool, Request.Ref, Point.GetError());
	}

	FSlateApplication& SlateApp = FSlateApplication::Get();
	const FVector2D LastPosition = SlateApp.GetCursorPos();

	// A screen point names no widget, so the one under it is the target for releasing foreign capture.
	if (!Widget.IsValid())
	{
		const FWidgetPath PathUnderPoint = LocatePathAt(Point.GetValue());
		if (PathUnderPoint.IsValid())
		{
			Widget = PathUnderPoint.GetLastWidget();
		}
	}

	// Releases foreign capture only while no button is held, so a held drag keeps going to its captor.
	TUniquePtr<FScopedSlateInputRedirect> InputRedirect;
	if (Widget.IsValid())
	{
		InputRedirect = MakeUnique<FScopedSlateInputRedirect>(Widget.ToSharedRef());
	}

	FInputCaptureLog Log;
	{
		FScopedInputCaptureLog LogScope(Log);
		SendMouseMove(Point.GetValue(), LastPosition, Request.Modifiers.ToModifierKeysState());
	}
	HeldInput->NoteActivity();

	FWidgetExecutorPointerResponse Response;
	FillPointer(Response, Point.GetValue(), Log, EInputStep::Move);
	return Response;
}

FWidgetExecutorPointerResponse UWidgetExecutorSubsystem::MouseDown(const FWidgetExecutorMouseDownRequest& Request)
{
	using namespace UE::WidgetExecutor::Private;

	constexpr const TCHAR* Tool = TEXT("MouseDown");
	FString Reason;
	if (!IsReady(HeldInput, Reason))
	{
		return Refuse<FWidgetExecutorPointerResponse>(Tool, Request.Ref, Reason);
	}

	FSlateApplication& SlateApp = FSlateApplication::Get();
	const FKey Button = ToKey(Request.Button);

	// Ref names the widget pressed. Without one it is whatever lies under ScreenPosition, and looking that up moves the cursor.
	const bool bScreenPoint = Request.Ref.IsNone();
	const FVector2D CursorBefore = SlateApp.GetCursorPos();
	TSharedPtr<SWidget> Widget;
	TSharedPtr<SWindow> Window;
	FVector2D Point = Request.ScreenPosition;
	if (bScreenPoint)
	{
		if (!FMath::IsFinite(Point.X) || !FMath::IsFinite(Point.Y))
		{
			return Refuse<FWidgetExecutorPointerResponse>(Tool, Request.Ref, TEXT("ScreenPosition must be finite numbers"));
		}

		const FWidgetPath PathUnderPoint = LocatePathAt(Point);
		if (!PathUnderPoint.IsValid())
		{
			SlateApp.SetCursorPos(CursorBefore);
			return Refuse<FWidgetExecutorPointerResponse>(Tool, Request.Ref, FString::Printf(
				TEXT("(%g, %g) is not on any window"), Point.X, Point.Y));
		}
		Widget = PathUnderPoint.GetLastWidget();
		Window = PathUnderPoint.GetWindow();
	}
	else
	{
		Widget = ResolveRef(Request.Ref, Reason);
		if (!Widget.IsValid())
		{
			return Refuse<FWidgetExecutorPointerResponse>(Tool, Request.Ref, Reason);
		}
	}

	// A refusal sends nothing, so it also puts back the cursor the lookup of a screen point moved.
	const auto RefuseHeld = [&SlateApp, &Request, &CursorBefore, bScreenPoint](const FString& Why)
	{
		if (bScreenPoint)
		{
			SlateApp.SetCursorPos(CursorBefore);
		}
		return Refuse<FWidgetExecutorPointerResponse>(TEXT("MouseDown"), Request.Ref, Why);
	};

	/**
	 * A repeat press would drop the captor's capture and un-press an SButton, so it is a no-op for the widget
	 * already holding the button and refused for any other.
	 */
	if (const TOptional<FString> HeldReason = CheckMouseButtonFree(Button))
	{
		const TSharedPtr<FSlateUser> CursorUser = SlateApp.GetCursorUser();
		if (CursorUser.IsValid() && CursorUser->GetCursorCaptor() == Widget)
		{
			FWidgetExecutorPointerResponse Response = RefuseHeld(
				TEXT("the widget already holds this button from an earlier MouseDown, so nothing was sent; MouseUp releases it"));
			Response.ScreenPosition = SlateApp.GetCursorPos();
			return Response;
		}
		return RefuseHeld(HeldReason.GetValue());
	}
	if (const TOptional<FString> HeldElsewhereReason = CheckPointerNotHeldElsewhere(Widget.ToSharedRef()))
	{
		return RefuseHeld(HeldElsewhereReason.GetValue());
	}

	// The widget under a screen point is reached by definition. A named one is aimed at, then hit-tested.
	if (!bScreenPoint)
	{
		TValueOrError<FPointerAim, FString> Aim = AimAt(Widget.ToSharedRef(), Request.Position, TEXT("Position"));
		if (Aim.HasError())
		{
			return Refuse<FWidgetExecutorPointerResponse>(Tool, Request.Ref, Aim.GetError());
		}

		Point = Aim.GetValue().ScreenPoint;
		Window = Aim.GetValue().Window;
		MovePlatformCursorForPointerInput(Point);
		if (!PointReachesWidget(Widget.ToSharedRef(), Point, Reason))
		{
			return Refuse<FWidgetExecutorPointerResponse>(Tool, Request.Ref, Reason);
		}
	}

	/**
	 * Releases foreign capture so the press is routed here, once nothing can refuse it any more. The scope ends
	 * with the button down, so it parks the captor until the release and the rest of the gesture hit-tests too.
	 */
	FScopedSlateInputRedirect InputRedirect(Widget.ToSharedRef());

	const FModifierKeysState Modifiers = Request.Modifiers.ToModifierKeysState();

	// Recorded before routing, so a handler calling back into these tools sees the state Slate is about to have.
	HeldInput->MouseButtons.Add(Button);

	// The move refreshes hover and the widget path the press is routed along, as Click does.
	FInputCaptureLog Log;
	{
		FScopedInputCaptureLog LogScope(Log);
		SendMouseMove(Point, SlateApp.GetCursorPos(), Modifiers);
		SendMouseButton(Window.ToSharedRef(), Point, Button, /*bDown*/ true, Modifiers);
	}
	HeldInput->NoteActivity();

	FWidgetExecutorPointerResponse Response;
	FillPointer(Response, Point, Log, EInputStep::Press);
	return Response;
}

FWidgetExecutorPointerResponse UWidgetExecutorSubsystem::MouseUp(const FWidgetExecutorMouseUpRequest& Request)
{
	using namespace UE::WidgetExecutor::Private;

	constexpr const TCHAR* Tool = TEXT("MouseUp");
	FString Reason;
	if (!IsReady(HeldInput, Reason))
	{
		return Refuse<FWidgetExecutorPointerResponse>(Tool, NAME_None, Reason);
	}

	/**
	 * A release nothing pairs with would still reach widgets, and a hovered button that clicks on release, as menu
	 * entries do, would run. MouseDown's hold can be gone already, ended by ReleaseHeldInput or the hold watchdog.
	 */
	const FKey Button = ToKey(Request.Button);
	if (!HeldInput->MouseButtons.Contains(Button))
	{
		const bool bHeldByAnotherCall = FSlateApplication::Get().GetPressedMouseButtons().Contains(Button);
		return Refuse<FWidgetExecutorPointerResponse>(Tool, NAME_None, FString::Printf(
			TEXT("the %s is not held by MouseDown, so nothing was sent; %s"), *Button.GetDisplayName().ToString(), bHeldByAnotherCall
				? TEXT("a Click or Drag still running holds it and releases it itself")
				: TEXT("ReleaseHeldInput or the hold watchdog may have released it (see GetInputState)")));
	}

	// Slate routes the release to the captor, or hit-tests under the pointer when nothing holds capture.
	const FVector2D Point = FSlateApplication::Get().GetCursorPos();
	FInputCaptureLog Log;
	{
		FScopedInputCaptureLog LogScope(Log);
		SendMouseButton(nullptr, Point, Button, /*bDown*/ false, Request.Modifiers.ToModifierKeysState());
	}
	HeldInput->MouseButtons.Remove(Button);
	HeldInput->NoteActivity();

	FWidgetExecutorPointerResponse Response;
	FillPointer(Response, Point, Log, EInputStep::Release);
	return Response;
}

FWidgetExecutorPointerResponse UWidgetExecutorSubsystem::TouchStart(const FWidgetExecutorTouchRequest& Request)
{
	using namespace UE::WidgetExecutor::Private;

	constexpr const TCHAR* Tool = TEXT("TouchStart");
	FString Reason;
	if (!IsReady(HeldInput, Reason))
	{
		return Refuse<FWidgetExecutorPointerResponse>(Tool, Request.Ref, Reason);
	}

	if (const TOptional<FString> IndexReason = CheckTouchIndex(Request.TouchIndex))
	{
		return Refuse<FWidgetExecutorPointerResponse>(Tool, Request.Ref, IndexReason.GetValue());
	}

	// A finger presses the left button too, so ending it would also lift a held MouseDown.
	if (HeldInput->MouseButtons.Contains(EKeys::LeftMouseButton))
	{
		return Refuse<FWidgetExecutorPointerResponse>(Tool, Request.Ref,
			TEXT("MouseDown holds the left button, which a finger shares; call MouseUp first"));
	}

	// The same goes for a left button something else holds, eg: a Drag still running. A finger already down explains it.
	if (HeldInput->Touches.IsEmpty())
	{
		if (const TOptional<FString> HeldReason = CheckMouseButtonFree(EKeys::LeftMouseButton))
		{
			return Refuse<FWidgetExecutorPointerResponse>(Tool, Request.Ref, HeldReason.GetValue());
		}
	}

	FHeldTouch Touch;
	const FTouchUser TouchUser = GetTouchUser();
	Touch.DeviceId = TouchUser.DeviceId;
	Touch.SlateUserIndex = TouchUser.SlateUserIndex;

	// Slate logs an error when a finger it tracks starts again.
	if (HeldInput->Touches.Contains(Request.TouchIndex) || IsFingerInUse(Touch.SlateUserIndex, Request.TouchIndex))
	{
		return Refuse<FWidgetExecutorPointerResponse>(Tool, Request.Ref, FString::Printf(
			TEXT("finger %d is already down; call TouchEnd first, or use another TouchIndex"), Request.TouchIndex));
	}

	TSharedPtr<SWidget> Widget;
	TValueOrError<FVector2D, FString> Point = ResolveTargetPoint(Request.Ref, Request.Position, Request.ScreenPosition, Widget);
	if (Point.HasError())
	{
		return Refuse<FWidgetExecutorPointerResponse>(Tool, Request.Ref, Point.GetError());
	}
	Touch.Position = Point.GetValue();

	/**
	 * A touch down is hit-tested inside the window it names. The finger captures on its own index, so restoring
	 * cursor capture afterwards leaves it intact.
	 */
	TSharedPtr<SWindow> Window;
	TUniquePtr<FScopedSlateInputRedirect> InputRedirect;
	if (Widget.IsValid())
	{
		Window = FSlateApplication::Get().FindWidgetWindow(Widget.ToSharedRef());
		if (!Window.IsValid())
		{
			return Refuse<FWidgetExecutorPointerResponse>(Tool, Request.Ref,
				TEXT("the widget is not in any window, so there is nothing to send the touch to"));
		}

		MovePlatformCursorForPointerInput(Touch.Position);
		if (!PointReachesWidget(Widget.ToSharedRef(), Touch.Position, Reason))
		{
			return Refuse<FWidgetExecutorPointerResponse>(Tool, Request.Ref, Reason);
		}
		InputRedirect = MakeUnique<FScopedSlateInputRedirect>(Widget.ToSharedRef());
	}
	else
	{
		// The lookup moves the cursor, so a refusal puts it back.
		const FVector2D CursorBefore = FSlateApplication::Get().GetCursorPos();
		const FWidgetPath PathUnderPoint = LocatePathAt(Touch.Position);
		if (!PathUnderPoint.IsValid())
		{
			FSlateApplication::Get().SetCursorPos(CursorBefore);
			return Refuse<FWidgetExecutorPointerResponse>(Tool, Request.Ref, FString::Printf(
				TEXT("(%g, %g) is not on any window"), Touch.Position.X, Touch.Position.Y));
		}
		Window = PathUnderPoint.GetWindow();
	}

	// Recorded before routing, so a handler calling back into these tools sees the state Slate is about to have.
	HeldInput->Touches.Add(Request.TouchIndex, Touch);
	FInputCaptureLog Log;
	{
		FScopedInputCaptureLog LogScope(Log);
		SendTouch(ETouchPhase::Start, Request.TouchIndex, Touch, Touch.Position, Window);
	}
	HeldInput->NoteActivity();

	FWidgetExecutorPointerResponse Response;
	FillPointer(Response, Touch.Position, Log, EInputStep::Press);
	return Response;
}

FWidgetExecutorPointerResponse UWidgetExecutorSubsystem::TouchMove(const FWidgetExecutorTouchRequest& Request)
{
	using namespace UE::WidgetExecutor::Private;

	constexpr const TCHAR* Tool = TEXT("TouchMove");
	FString Reason;
	if (!IsReady(HeldInput, Reason))
	{
		return Refuse<FWidgetExecutorPointerResponse>(Tool, Request.Ref, Reason);
	}

	FHeldTouch* Touch = HeldInput->Touches.Find(Request.TouchIndex);
	if (Touch == nullptr)
	{
		return Refuse<FWidgetExecutorPointerResponse>(Tool, Request.Ref, FString::Printf(
			TEXT("finger %d is not down; call TouchStart first"), Request.TouchIndex));
	}

	TSharedPtr<SWidget> Widget;
	TValueOrError<FVector2D, FString> Point = ResolveTargetPoint(Request.Ref, Request.Position, Request.ScreenPosition, Widget);
	if (Point.HasError())
	{
		return Refuse<FWidgetExecutorPointerResponse>(Tool, Request.Ref, Point.GetError());
	}

	const FVector2D LastPosition = Touch->Position;
	Touch->Position = Point.GetValue();
	FInputCaptureLog Log;
	{
		FScopedInputCaptureLog LogScope(Log);
		SendTouch(ETouchPhase::Move, Request.TouchIndex, *Touch, LastPosition);
	}
	HeldInput->NoteActivity();

	FWidgetExecutorPointerResponse Response;
	FillPointer(Response, Point.GetValue(), Log, EInputStep::Move);
	return Response;
}

FWidgetExecutorPointerResponse UWidgetExecutorSubsystem::TouchEnd(const FWidgetExecutorTouchEndRequest& Request)
{
	using namespace UE::WidgetExecutor::Private;

	constexpr const TCHAR* Tool = TEXT("TouchEnd");
	FString Reason;
	if (!IsReady(HeldInput, Reason))
	{
		return Refuse<FWidgetExecutorPointerResponse>(Tool, NAME_None, Reason);
	}

	// An unpaired end would still lift the left button, ending any held MouseDown.
	FHeldTouch Touch;
	if (!HeldInput->Touches.RemoveAndCopyValue(Request.TouchIndex, Touch))
	{
		return Refuse<FWidgetExecutorPointerResponse>(Tool, NAME_None, FString::Printf(
			TEXT("finger %d is not down; call TouchStart first"), Request.TouchIndex));
	}

	FInputCaptureLog Log;
	{
		FScopedInputCaptureLog LogScope(Log);
		SendTouch(ETouchPhase::End, Request.TouchIndex, Touch, Touch.Position);
	}
	HeldInput->NoteActivity();

	FWidgetExecutorPointerResponse Response;
	FillPointer(Response, Touch.Position, Log, EInputStep::Release);
	return Response;
}

FWidgetExecutorInputResponse UWidgetExecutorSubsystem::KeyDown(const FWidgetExecutorKeyRequest& Request)
{
	using namespace UE::WidgetExecutor::Private;

	constexpr const TCHAR* Tool = TEXT("KeyDown");
	FString Reason;
	if (!IsReady(HeldInput, Reason))
	{
		return Refuse<FWidgetExecutorInputResponse>(Tool, NAME_None, Reason);
	}

	TValueOrError<FResolvedKey, FString> Key = ResolveKey(Request.Key, Request.UserIndex);
	if (Key.HasError())
	{
		return Refuse<FWidgetExecutorInputResponse>(Tool, NAME_None, Key.GetError());
	}

	/**
	 * Pressing a key already held is what the OS auto-repeat does. Recorded before routing, so a modifier's own
	 * press reports it down, as a keyboard's does.
	 */
	const bool bRepeat = FHeldInput::FindKey(HeldInput->Keys, Key.GetValue()) != INDEX_NONE;
	if (!bRepeat)
	{
		HeldInput->Keys.Add(Key.GetValue());
	}

	FInputCaptureLog Log;
	{
		FScopedInputCaptureLog LogScope(Log);
		SendKey(HeldInput->WithHeldModifiers(Key.GetValue()), /*bDown*/ true, bRepeat);
	}
	FWidgetExecutorInputResponse Response;
	Log.Fill(Response, EInputStep::Key);
	HeldInput->NoteActivity();
	return Response;
}

FWidgetExecutorInputResponse UWidgetExecutorSubsystem::KeyUp(const FWidgetExecutorKeyRequest& Request)
{
	using namespace UE::WidgetExecutor::Private;

	constexpr const TCHAR* Tool = TEXT("KeyUp");
	FString Reason;
	if (!IsReady(HeldInput, Reason))
	{
		return Refuse<FWidgetExecutorInputResponse>(Tool, NAME_None, Reason);
	}

	TValueOrError<FResolvedKey, FString> Key = ResolveKey(Request.Key, Request.UserIndex);
	if (Key.HasError())
	{
		return Refuse<FWidgetExecutorInputResponse>(Tool, NAME_None, Key.GetError());
	}

	// Forgotten before routing, so a modifier's own release reports it up. A release nothing pairs with is not sent.
	if (!HeldInput->ForgetKey(Key.GetValue()))
	{
		return Refuse<FWidgetExecutorInputResponse>(Tool, NAME_None, FString::Printf(
			TEXT("'%s' is not held by KeyDown or PressKey for this user, so nothing was sent; ReleaseHeldInput or the hold watchdog ")
			TEXT("may have released it (see GetInputState)"), *Request.Key));
	}

	FInputCaptureLog Log;
	{
		FScopedInputCaptureLog LogScope(Log);
		SendKey(HeldInput->WithHeldModifiers(Key.GetValue()), /*bDown*/ false);
	}
	FWidgetExecutorInputResponse Response;
	Log.Fill(Response, EInputStep::KeyUp);
	HeldInput->NoteActivity();
	return Response;
}

int32 UWidgetExecutorSubsystem::StartAnalogInput(const FWidgetExecutorAnalogInputRequest& Request, FOnInputResolved OnResolved)
{
	using namespace UE::WidgetExecutor::Private;

	constexpr const TCHAR* Tool = TEXT("AnalogInput");
	OnResolved = CountElapsedFrames<FOnInputResolved, FWidgetExecutorInputResponse>(MoveTemp(OnResolved), PostSlateTickRunner);
	auto RefuseNow = [&Request, &OnResolved](const FString& Reason)
	{
		OnResolved.ExecuteIfBound(Refuse<FWidgetExecutorInputResponse>(Tool, Request.Ref, Reason));
		return INDEX_NONE;
	};

	FString Reason;
	if (!IsSlateRunning(Reason))
	{
		return RefuseNow(Reason);
	}
	if (!HeldInput.IsValid() || !PostSlateTickRunner.IsValid())
	{
		return RefuseNow(TEXT("the Widget Executor subsystem is not running"));
	}

	if (const TOptional<FString> DurationReason = CheckSecondsInRange(TEXT("DurationSeconds"), Request.DurationSeconds))
	{
		return RefuseNow(DurationReason.GetValue());
	}
	if (!FMath::IsFinite(Request.Value))
	{
		return RefuseNow(TEXT("Value must be a finite number"));
	}

	TValueOrError<FResolvedKey, FString> ResolvedAxis = ResolveKey(Request.Key, Request.UserIndex);
	if (ResolvedAxis.HasError())
	{
		return RefuseNow(ResolvedAxis.GetError());
	}

	const FResolvedKey& Axis = ResolvedAxis.GetValue();

	// A single value only describes a one-dimensional axis. Paired keys such as Gamepad_Left2D are driven through their X and Y keys.
	if (!Axis.Key.IsAxis1D())
	{
		return RefuseNow(FString::Printf(TEXT("'%s' is not a 1D axis; use an axis key such as Gamepad_LeftX"), *Request.Key));
	}
	if (Axis.HasModifiers())
	{
		return RefuseNow(FString::Printf(TEXT("modifier prefixes are not supported for an axis ('%s')"), *Request.Key));
	}

	// Before anything is sent, the 0 ending a hold still running included.
	TValueOrError<FFocusedInputTarget, FString> Target = FocusInputTarget(Request.Ref, Axis.SlateUserIndex);
	if (Target.HasError())
	{
		return RefuseNow(Target.GetError());
	}

	const TSharedRef<FTimedAxisHold> Hold = MakeShared<FTimedAxisHold>();
	Hold->Axis = Axis;
	Hold->Value = Request.Value;
	Hold->DurationSeconds = Request.DurationSeconds;
	Hold->Target = Target.GetValue();

	/**
	 * Without Ref the first value goes out now. With one it waits for the next frame, as Type does, so a widget that
	 * finishes taking focus on a later frame gets it.
	 */
	if (!Hold->Target.Widget.IsSet() && BeginAxisHold(Hold, *HeldInput))
	{
		FWidgetExecutorInputResponse Response;
		Hold->Log.Fill(Response, EInputStep::Analog);
		OnResolved.ExecuteIfBound(Response);
		return INDEX_NONE;
	}

	// Resent every frame, as a held stick is, since analog navigation repeats off the stream of events.
	return PostSlateTickRunner->Add([Hold, WeakHeldInput = HeldInput.ToWeakPtr(), Ref = Request.Ref, OnResolved = MoveTemp(OnResolved)]
	{
		const TSharedPtr<FHeldInput> Held = WeakHeldInput.Pin();
		if (!Held.IsValid() || !FSlateApplication::IsInitialized())
		{
			if (!Hold->bStarted)
			{
				OnResolved.ExecuteIfBound(Refuse<FWidgetExecutorInputResponse>(Tool, Ref, TEXT("Slate shut down before the axis value was sent")));
				return true;
			}

			// The value was sent, so this is no refusal.
			Hold->bReleased = true;
			FWidgetExecutorInputResponse Interrupted;
			Interrupted.Result = EWidgetExecutorInputResult::Unhandled;
			Interrupted.ErrorMessage = FText::AsCultureInvariant(TEXT("Slate shut down during the hold"));
			OnResolved.ExecuteIfBound(Interrupted);
			return true;
		}

		if (!Hold->bStarted)
		{
			if (const TOptional<FString> LostReason = Hold->Target.CheckStillFocused())
			{
				OnResolved.ExecuteIfBound(Refuse<FWidgetExecutorInputResponse>(Tool, Ref, LostReason.GetValue()));
				return true;
			}
			if (!BeginAxisHold(Hold, *Held))
			{
				return false;
			}

			FWidgetExecutorInputResponse Response;
			Hold->Log.Fill(Response, EInputStep::Analog);
			OnResolved.ExecuteIfBound(Response);
			return true;
		}

		if (!Hold->bReleased && FPlatformTime::Seconds() < Hold->EndTime)
		{
			FScopedInputCaptureLog LogScope(Hold->Log);
			SendAnalog(Hold->Axis, Hold->Value);
			return false;
		}

		Hold->Release();

		FWidgetExecutorInputResponse Response;
		Hold->Log.Fill(Response, EInputStep::Analog);
		OnResolved.ExecuteIfBound(Response);
		return true;
	});
}

FWidgetExecutorInputStateResponse UWidgetExecutorSubsystem::GetInputState() const
{
	using namespace UE::WidgetExecutor::Private;

	FWidgetExecutorInputStateResponse Response;
	FString Reason;
	if (!IsReady(HeldInput, Reason))
	{
		Response.ErrorMessage = FText::AsCultureInvariant(Reason);
		return Response;
	}

	FSlateApplication& SlateApp = FSlateApplication::Get();
	Response.bSuccess = true;
	Response.bHoldsInput = HeldInput->IsHoldingAnything();
	Response.SecondsUntilAutoRelease = HeldInput->GetSecondsUntilAutoRelease();
	Response.CursorPosition = SlateApp.GetCursorPos();

	// From Slate rather than the tracker, so a button the user or a running Drag holds shows up too.
	const TSet<FKey>& PressedButtons = SlateApp.GetPressedMouseButtons();
	for (const EWidgetExecutorMouseButton Button : { EWidgetExecutorMouseButton::Left, EWidgetExecutorMouseButton::Right,
		EWidgetExecutorMouseButton::Middle, EWidgetExecutorMouseButton::Thumb1, EWidgetExecutorMouseButton::Thumb2 })
	{
		const FKey ButtonKey = ToKey(Button);
		if (PressedButtons.Contains(ButtonKey))
		{
			FWidgetExecutorHeldMouseButton& Held = Response.MouseButtons.AddDefaulted_GetRef();
			Held.Button = Button;
			Held.bHeldByMouseDown = HeldInput->MouseButtons.Contains(ButtonKey);
		}
	}

	if (const TSharedPtr<FSlateUser> CursorUser = SlateApp.GetCursorUser())
	{
		Response.MouseCaptor = MakeWidgetRecipient(CursorUser->GetCursorCaptor());
	}

	Response.Touches.Reserve(HeldInput->Touches.Num());
	for (const TPair<int32, FHeldTouch>& Finger : HeldInput->Touches)
	{
		FWidgetExecutorHeldTouch& Held = Response.Touches.AddDefaulted_GetRef();
		Held.TouchIndex = Finger.Key;
		Held.UserIndex = Finger.Value.SlateUserIndex;
		Held.ScreenPosition = Finger.Value.Position;
	}

	Response.Keys.Reserve(HeldInput->Keys.Num());
	for (const FResolvedKey& Key : HeldInput->Keys)
	{
		FWidgetExecutorHeldKey& Held = Response.Keys.AddDefaulted_GetRef();
		Held.Key = Key.Key.ToString();
		Held.UserIndex = Key.SlateUserIndex;
		Held.bGamepad = Key.Key.IsGamepadKey();
	}

	for (const FHeldAxis& Axis : HeldInput->Axes)
	{
		FWidgetExecutorHeldAxis& Held = Response.Axes.AddDefaulted_GetRef();
		Held.Key = Axis.Axis.Key.ToString();
		Held.UserIndex = Axis.Axis.SlateUserIndex;
		Held.Value = Axis.Value;
	}

	const double Now = FPlatformTime::Seconds();
	for (const TWeakPtr<FTimedAxisHold>& WeakHold : HeldInput->TimedAxes)
	{
		const TSharedPtr<FTimedAxisHold> Hold = WeakHold.Pin();
		if (Hold.IsValid() && !Hold->bReleased)
		{
			FWidgetExecutorHeldAxis& Held = Response.Axes.AddDefaulted_GetRef();
			Held.Key = Hold->Axis.Key.ToString();
			Held.UserIndex = Hold->Axis.SlateUserIndex;
			Held.Value = Hold->Value;
			Held.SecondsRemaining = FMath::Max(0.0, Hold->EndTime - Now);
			Response.bHoldsInput = true;
		}
	}

	SlateApp.ForEachUser([&Response](FSlateUser& User)
	{
		FWidgetExecutorUserFocus& Focus = Response.Users.AddDefaulted_GetRef();
		Focus.UserIndex = User.GetUserIndex();
		Focus.FocusedWidget = MakeWidgetRecipient(User.GetFocusedWidget());
	});

	Response.PendingActionCount = (PostSlateTickRunner.IsValid() ? PostSlateTickRunner->NumPending() : 0)
		+ (SelectOptionRunner.IsValid() ? SelectOptionRunner->NumPending() : 0);
	return Response;
}

FWidgetExecutorReleaseHeldInputResponse UWidgetExecutorSubsystem::ReleaseHeldInput()
{
	FWidgetExecutorReleaseHeldInputResponse Response;
	if (!HeldInput.IsValid())
	{
		Response.ErrorMessage = FText::AsCultureInvariant(TEXT("the Widget Executor subsystem is not running"));
		return Response;
	}

	Response.bSuccess = true;
	Response.ReleasedCount = HeldInput->ReleaseAll();
	return Response;
}
