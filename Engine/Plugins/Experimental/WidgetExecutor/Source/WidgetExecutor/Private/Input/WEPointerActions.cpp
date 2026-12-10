// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Async/WEPostSlateTickRunner.h"
#include "Containers/Array.h"
#include "Framework/Application/SlateApplication.h"
#include "HAL/PlatformTime.h"
#include "Input/WEInputCapture.h"
#include "Input/WEInputScope.h"
#include "Input/WEPointer.h"
#include "InputCoreTypes.h"
#include "Internationalization/Text.h"
#include "Math/UnrealMathUtility.h"
#include "Misc/Optional.h"
#include "Query/WEReachability.h"
#include "Templates/SharedPointer.h"
#include "Templates/UniquePtr.h"
#include "Templates/ValueOrError.h"
#include "WECommon.h"
#include "WESubsystem.h"
#include "Widgets/SWidget.h"

namespace UE::WidgetExecutor::Private
{
	TValueOrError<TUniquePtr<FHeldClick>, FString> FHeldClick::Press(const TSharedRef<SWidget>& Widget, const FHeldClickOptions& Options)
	{
		if (TOptional<FString> HeldReason = CheckMouseButtonFree(Options.Button))
		{
			return MakeError(MoveTemp(HeldReason.GetValue()));
		}

		TValueOrError<FPointerAim, FString> Aim = AimAt(Widget, Options.Position, TEXT("Position"));
		if (Aim.HasError())
		{
			return MakeError(Aim.StealError());
		}

		TValueOrError<TUniquePtr<FPointerSession>, FString> Session = FPointerSession::Begin(Aim.GetValue(), Options.Modifiers,
			EPointerCursorMode::Detached, Options.Device);
		if (Session.HasError())
		{
			return MakeError(Session.StealError());
		}

		TUniquePtr<FHeldClick> Click(new FHeldClick());
		Click->Pointer = Session.StealValue();
		Click->Button = Options.Button;

		/**
		 * The press goes out with the call, so nothing can change between the checks above and it. The move first
		 * updates hover tracking and the cached widget path, as a real pointer would.
		 */
		FScopedInputCaptureLog LogScope(Click->Log);
		Click->Pointer->MoveTo(Aim.GetValue().ScreenPoint);
		Click->Pointer->Press(Click->Button);
		Click->bDown = true;
		return MakeValue(MoveTemp(Click));
	}

	void FHeldClick::Lift()
	{
		FScopedInputCaptureLog LogScope(Log);
		Pointer->Release(Button);
		bDown = false;
	}

	void FHeldClick::PressAgain()
	{
		FScopedInputCaptureLog LogScope(Log);
		Pointer->Press(Button, /*bDoubleClick*/ true);
		bDown = true;
	}

	FWidgetExecutorPointerResponse FHeldClick::Release()
	{
		if (bDown)
		{
			Lift();
		}

		FWidgetExecutorPointerResponse Response;
		FillPointer(Response, Pointer->GetPosition(), Log, EInputStep::Press);

		// Ends the session now, restoring the cursor and any captor before the caller hears back.
		Pointer.Reset();
		return Response;
	}

	/** A Click call in flight: the press went out with the call, and each later step takes a frame. */
	struct FClickState
	{
		/** Destroying it, on cancel or shutdown, lets go of the button. */
		TUniquePtr<FHeldClick> Click;
		double DurationSeconds = 0.0;

		/** When the press now down may be released. */
		double ReleaseTime = 0.0;

		/** A double-click still owes its second press, which is the one sent as a double-click and the one held. */
		bool bSecondPressPending = false;
	};

	struct FDragState
	{
		TUniquePtr<FPointerSession> Pointer;
		FKey Button;
		FVector2D StartPoint = FVector2D::ZeroVector;

		/** Every pointer position after the press, the drop point last. One per frame unless the travel is timed. */
		TArray<FVector2D> Steps;
		int32 NextStep = 0;

		double PressDurationSeconds = 0.0;
		double TravelDurationSeconds = 0.0;
		double ReleaseDurationSeconds = 0.0;
		double PressTime = 0.0;
		double TravelStartTime = 0.0;
		double ArrivalTime = 0.0;
		bool bTravelStarted = false;
		/** What the drag's input did, collected over the frames it spans. */
		FInputCaptureLog Log;
	};
}

int32 UWidgetExecutorSubsystem::StartClick(const FWidgetExecutorClickRequest& Request, FOnPointerResolved OnResolved)
{
	using namespace UE::WidgetExecutor::Private;

	constexpr const TCHAR* Tool = TEXT("Click");
	OnResolved = CountElapsedFrames<FOnPointerResolved, FWidgetExecutorPointerResponse>(MoveTemp(OnResolved), PostSlateTickRunner);
	auto RefuseNow = [&Request, &OnResolved](const FString& Reason)
	{
		OnResolved.ExecuteIfBound(Refuse<FWidgetExecutorPointerResponse>(Tool, Request.Ref, Reason));
		return INDEX_NONE;
	};

	FString Reason;
	const TSharedPtr<SWidget> Widget = IsSlateRunning(Reason) ? ResolveRef(Request.Ref, Reason) : nullptr;
	if (!Widget.IsValid())
	{
		return RefuseNow(Reason);
	}
	if (!PostSlateTickRunner.IsValid())
	{
		return RefuseNow(TEXT("the Widget Executor subsystem is not running"));
	}

	if (const TOptional<FString> DurationReason = CheckSecondsInRange(TEXT("DurationSeconds"), Request.DurationSeconds))
	{
		return RefuseNow(DurationReason.GetValue());
	}

	// A finger presses as the left button, and lifting it would end a held MouseDown behind the caller's back.
	FHeldClickOptions Options;
	Options.Button = Request.bTouch ? EKeys::LeftMouseButton : ToKey(Request.Button);
	Options.Modifiers = Request.bTouch ? FModifierKeysState() : Request.Modifiers.ToModifierKeysState();
	Options.Position = Request.Position;
	Options.Device = Request.bTouch ? EPointerDevice::Touch : EPointerDevice::Mouse;

	/**
	 * The press goes out with the call. The release waits for the next frame, as on hardware: the pressed state
	 * shows, and whatever polls the button once a frame sees it down.
	 */
	TValueOrError<TUniquePtr<FHeldClick>, FString> Press = FHeldClick::Press(Widget.ToSharedRef(), Options);
	if (Press.HasError())
	{
		return RefuseNow(Press.GetError());
	}

	const TSharedRef<FClickState> State = MakeShared<FClickState>();
	State->Click = Press.StealValue();
	State->DurationSeconds = Request.DurationSeconds;
	State->bSecondPressPending = Request.bDoubleClick && !Request.bTouch;
	State->ReleaseTime = FPlatformTime::Seconds() + (State->bSecondPressPending ? 0.0 : State->DurationSeconds);

	return PostSlateTickRunner->Add([State, OnResolved = MoveTemp(OnResolved)]
	{
		if (!FSlateApplication::IsInitialized())
		{
			// The press was sent, so this is no refusal.
			FWidgetExecutorPointerResponse Interrupted;
			Interrupted.Result = EWidgetExecutorInputResult::Unhandled;
			Interrupted.ErrorMessage = FText::AsCultureInvariant(TEXT("Slate shut down during the click"));
			OnResolved.ExecuteIfBound(Interrupted);
			return true;
		}

		if (!State->Click->IsDown())
		{
			// A double-click follows a first press and release, as on hardware, which widgets that select on press rely on.
			State->bSecondPressPending = false;
			State->Click->PressAgain();
			State->ReleaseTime = FPlatformTime::Seconds() + State->DurationSeconds;
			return false;
		}

		if (FPlatformTime::Seconds() < State->ReleaseTime)
		{
			return false;
		}

		if (State->bSecondPressPending)
		{
			State->Click->Lift();
			return false;
		}

		// Ends the session too, restoring the cursor and any captor before the caller hears back.
		OnResolved.ExecuteIfBound(State->Click->Release());
		return true;
	});
}

FWidgetExecutorPointerResponse UWidgetExecutorSubsystem::Hover(const FWidgetExecutorHoverRequest& Request)
{
	using namespace UE::WidgetExecutor::Private;

	constexpr const TCHAR* Tool = TEXT("Hover");
	FString Reason;
	const TSharedPtr<SWidget> Widget = IsSlateRunning(Reason) ? ResolveRef(Request.Ref, Reason) : nullptr;
	if (!Widget.IsValid())
	{
		return Refuse<FWidgetExecutorPointerResponse>(Tool, Request.Ref, Reason);
	}

	TValueOrError<FPointerAim, FString> Aim = AimAt(Widget.ToSharedRef(), Request.Position, TEXT("Position"));
	if (Aim.HasError())
	{
		return Refuse<FWidgetExecutorPointerResponse>(Tool, Request.Ref, Aim.GetError());
	}

	TValueOrError<TUniquePtr<FPointerSession>, FString> Session = FPointerSession::Begin(Aim.GetValue(), FModifierKeysState(),
		EPointerCursorMode::MoveOS);
	if (Session.HasError())
	{
		return Refuse<FWidgetExecutorPointerResponse>(Tool, Request.Ref, Session.GetError());
	}

	// SetCursorPos alone does not update hover tracking. The move gives the widget OnMouseEnter.
	FInputCaptureLog Log;
	FScopedInputCaptureLog LogScope(Log);
	FPointerSession& Pointer = *Session.GetValue();
	Pointer.MoveTo(Aim.GetValue().ScreenPoint);

	FWidgetExecutorPointerResponse Response;
	FillPointer(Response, Pointer.GetPosition(), Log, EInputStep::Move);
	return Response;
}

FWidgetExecutorPointerResponse UWidgetExecutorSubsystem::Scroll(const FWidgetExecutorScrollRequest& Request)
{
	using namespace UE::WidgetExecutor::Private;

	constexpr const TCHAR* Tool = TEXT("Scroll");
	FString Reason;
	const TSharedPtr<SWidget> Widget = IsSlateRunning(Reason) ? ResolveRef(Request.Ref, Reason) : nullptr;
	if (!Widget.IsValid())
	{
		return Refuse<FWidgetExecutorPointerResponse>(Tool, Request.Ref, Reason);
	}

	const FVector2D GestureDelta = Request.GestureDelta;
	if (!FMath::IsFinite(GestureDelta.X) || !FMath::IsFinite(GestureDelta.Y))
	{
		return Refuse<FWidgetExecutorPointerResponse>(Tool, Request.Ref, TEXT("GestureDelta must be finite numbers"));
	}
	if (Request.Ticks == 0 && GestureDelta.IsZero())
	{
		return Refuse<FWidgetExecutorPointerResponse>(Tool, Request.Ref,
			TEXT("Ticks and the gesture deltas are all 0, so there is nothing to scroll"));
	}

	TValueOrError<FPointerAim, FString> Aim = AimAt(Widget.ToSharedRef(), Request.Position, TEXT("Position"));
	if (Aim.HasError())
	{
		return Refuse<FWidgetExecutorPointerResponse>(Tool, Request.Ref, Aim.GetError());
	}

	TValueOrError<TUniquePtr<FPointerSession>, FString> Session = FPointerSession::Begin(
		Aim.GetValue(), Request.Modifiers.ToModifierKeysState(), EPointerCursorMode::Detached);
	if (Session.HasError())
	{
		return Refuse<FWidgetExecutorPointerResponse>(Tool, Request.Ref, Session.GetError());
	}

	// The move updates the widget path under the pointer before the wheel is routed.
	FInputCaptureLog Log;
	FScopedInputCaptureLog LogScope(Log);
	FPointerSession& Pointer = *Session.GetValue();
	Pointer.MoveTo(Aim.GetValue().ScreenPoint);

	// Clamped so a runaway value cannot stall the game thread.
	constexpr int32 MaxScrollTicks = 100;
	const int32 Notches = FMath::Abs(FMath::Clamp(Request.Ticks, -MaxScrollTicks, MaxScrollTicks));
	const float Direction = Request.Ticks < 0 ? -1.0f : 1.0f;
	for (int32 Notch = 0; Notch < Notches; ++Notch)
	{
		Pointer.Wheel(Direction);
	}

	if (!GestureDelta.IsZero())
	{
		Pointer.ScrollGesture(GestureDelta);
	}

	FWidgetExecutorPointerResponse Response;
	FillPointer(Response, Pointer.GetPosition(), Log, EInputStep::Wheel);
	return Response;
}

int32 UWidgetExecutorSubsystem::StartDrag(const FWidgetExecutorDragRequest& Request, FOnPointerResolved OnResolved)
{
	using namespace UE::WidgetExecutor::Private;

	constexpr const TCHAR* Tool = TEXT("Drag");
	OnResolved = CountElapsedFrames<FOnPointerResolved, FWidgetExecutorPointerResponse>(MoveTemp(OnResolved), PostSlateTickRunner);
	auto RefuseNow = [&OnResolved](FName Target, const FString& Reason)
	{
		OnResolved.ExecuteIfBound(Refuse<FWidgetExecutorPointerResponse>(Tool, Target, Reason));
		return INDEX_NONE;
	};

	FString Reason;
	const TSharedPtr<SWidget> StartWidget = IsSlateRunning(Reason) ? ResolveRef(Request.StartRef, Reason) : nullptr;
	if (!StartWidget.IsValid())
	{
		return RefuseNow(Request.StartRef, Reason);
	}

	if (!PostSlateTickRunner.IsValid())
	{
		return RefuseNow(Request.StartRef, TEXT("the Widget Executor subsystem is not running"));
	}

	// A finger presses as the left button, so a swipe needs it free too.
	const FKey Button = Request.bTouch ? EKeys::LeftMouseButton : ToKey(Request.Button);
	if (const TOptional<FString> HeldReason = CheckMouseButtonFree(Button))
	{
		return RefuseNow(Request.StartRef, HeldReason.GetValue());
	}

	// Each leg takes up to a few dozen frames, so a runaway list would hold the button for minutes.
	constexpr int32 MaxWaypoints = 64;
	if (Request.Waypoints.Num() > MaxWaypoints)
	{
		return RefuseNow(Request.StartRef, FString::Printf(TEXT("%d waypoints is more than the %d allowed"), Request.Waypoints.Num(), MaxWaypoints));
	}

	TOptional<FString> DurationReason = CheckSecondsInRange(TEXT("PressDurationSeconds"), Request.PressDurationSeconds);
	if (!DurationReason.IsSet())
	{
		DurationReason = CheckSecondsInRange(TEXT("TravelDurationSeconds"), Request.TravelDurationSeconds);
	}
	if (!DurationReason.IsSet())
	{
		DurationReason = CheckSecondsInRange(TEXT("ReleaseDurationSeconds"), Request.ReleaseDurationSeconds);
	}
	if (DurationReason.IsSet())
	{
		return RefuseNow(Request.StartRef, DurationReason.GetValue());
	}

	const bool bDragBySelf = Request.EndRef.IsNone();
	const FVector2D MoveBy = Request.MoveBy;
	const bool bWaypointsAreFinite = !Request.Waypoints.ContainsByPredicate([](const FVector2D& Waypoint)
	{
		return !FMath::IsFinite(Waypoint.X) || !FMath::IsFinite(Waypoint.Y);
	});
	const bool bOffsetsAreFinite = FMath::IsFinite(MoveBy.X) && FMath::IsFinite(MoveBy.Y) && bWaypointsAreFinite;
	if (!bOffsetsAreFinite)
	{
		return RefuseNow(Request.StartRef, TEXT("MoveBy and every waypoint must be finite numbers"));
	}

	TValueOrError<FPointerAim, FString> StartAim = AimAt(StartWidget.ToSharedRef(), Request.StartPosition, TEXT("StartPosition"));
	if (StartAim.HasError())
	{
		return RefuseNow(Request.StartRef, StartAim.GetError());
	}

	TSharedPtr<SWidget> EndWidget;
	FVector2D EndPoint = StartAim.GetValue().ScreenPoint + MoveBy;
	if (!bDragBySelf)
	{
		EndWidget = ResolveRef(Request.EndRef, Reason);
		if (!EndWidget.IsValid())
		{
			return RefuseNow(Request.EndRef, Reason);
		}

		TValueOrError<FPointerAim, FString> EndAim = AimAt(EndWidget.ToSharedRef(), Request.EndPosition, TEXT("EndPosition"));
		if (EndAim.HasError())
		{
			return RefuseNow(Request.EndRef, EndAim.GetError());
		}
		EndPoint = EndAim.GetValue().ScreenPoint + MoveBy;
	}

	/**
	 * Waypoints are offsets from the press point. Without a target or a MoveBy the drop point is the press point,
	 * so appending it would walk the drag back. The drag releases at the last waypoint instead.
	 */
	const FVector2D StartPoint = StartAim.GetValue().ScreenPoint;
	TArray<FVector2D> PathPoints;
	PathPoints.Reserve(Request.Waypoints.Num() + 1);
	for (const FVector2D& Waypoint : Request.Waypoints)
	{
		PathPoints.Add(StartPoint + Waypoint);
	}
	if (!bDragBySelf || !MoveBy.IsZero() || PathPoints.IsEmpty())
	{
		PathPoints.Add(EndPoint);
	}
	EndPoint = PathPoints.Last();

	if (!PathPoints.ContainsByPredicate([&StartPoint](const FVector2D& Point) { return Point != StartPoint; }))
	{
		return RefuseNow(Request.StartRef,
			TEXT("the drag never leaves its start point, which would be a click; pass EndRef, a non-zero MoveBy, or a waypoint away from it"));
	}

	/**
	 * A drop target must be reached at the drop point. A drag by self only needs a window there, since the
	 * captured drag routes to its captor. Checked before the session starts, which releases any foreign capture:
	 * a refused drag must not have done that.
	 */
	if (!bDragBySelf)
	{
		MovePlatformCursorForPointerInput(EndPoint);
		if (!PointReachesWidget(EndWidget.ToSharedRef(), EndPoint, Reason))
		{
			return RefuseNow(Request.EndRef, FString::Printf(TEXT("target unreachable: %s"), *Reason));
		}
	}
	else if (!IsPointOnAnyWindow(EndPoint))
	{
		return RefuseNow(Request.StartRef, FString::Printf(
			TEXT("destination (%g, %g) is not on any window; the waypoints or MoveBy took the pointer off-screen"), EndPoint.X, EndPoint.Y));
	}

	// The source is checked before pressing, so nothing is picked up from the wrong widget.
	TValueOrError<TUniquePtr<FPointerSession>, FString> Session = FPointerSession::Begin(StartAim.GetValue(), Request.Modifiers.ToModifierKeysState(),
		EPointerCursorMode::Detached, Request.bTouch ? EPointerDevice::Touch : EPointerDevice::Mouse);
	if (Session.HasError())
	{
		return RefuseNow(Request.StartRef, FString::Printf(TEXT("source unreachable: %s"), *Session.GetError()));
	}

	/**
	 * Stepped along each leg rather than jumping, so Slate detects the drag partway, the target gets OnDragOver
	 * before the drop, and delta-driven handlers such as splitters and sliders see a continuous sequence.
	 */
	constexpr double DragStepPixels = 16.0;
	constexpr int32 MinDragSteps = 2;
	constexpr int32 MaxDragSteps = 24;

	const TSharedRef<FDragState> State = MakeShared<FDragState>();
	State->Pointer = Session.StealValue();
	State->Button = Button;
	State->StartPoint = StartPoint;
	State->PressDurationSeconds = Request.PressDurationSeconds;
	State->TravelDurationSeconds = Request.TravelDurationSeconds;
	State->ReleaseDurationSeconds = Request.ReleaseDurationSeconds;
	FVector2D LegStart = StartPoint;
	for (const FVector2D& LegEnd : PathPoints)
	{
		const int32 StepCount = FMath::Clamp(FMath::CeilToInt32(FVector2D::Distance(LegStart, LegEnd) / DragStepPixels), MinDragSteps, MaxDragSteps);
		for (int32 Step = 1; Step <= StepCount; ++Step)
		{
			// Each leg's last step lands exactly on its end, so OnDragOver sees every requested point.
			State->Steps.Add(Step == StepCount ? LegEnd : FMath::Lerp(LegStart, LegEnd, static_cast<double>(Step) / StepCount));
		}
		LegStart = LegEnd;
	}

	{
		FScopedInputCaptureLog LogScope(State->Log);
		State->Pointer->MoveTo(StartPoint);
		State->Pointer->Press(State->Button);
	}
	State->PressTime = FPlatformTime::Seconds();

	// Destroying State, on cancel or shutdown, releases the button through the session.
	return PostSlateTickRunner->Add([State, OnResolved = MoveTemp(OnResolved)]
	{
		if (!FSlateApplication::IsInitialized())
		{
			// The press was sent, so this is no refusal.
			FWidgetExecutorPointerResponse Interrupted;
			Interrupted.Result = EWidgetExecutorInputResult::Unhandled;
			Interrupted.ErrorMessage = FText::AsCultureInvariant(TEXT("Slate shut down during the drag"));
			OnResolved.ExecuteIfBound(Interrupted);
			return true;
		}

		FScopedInputCaptureLog LogScope(State->Log);
		const double Now = FPlatformTime::Seconds();
		if (!State->bTravelStarted)
		{
			if (Now < State->PressTime + State->PressDurationSeconds)
			{
				return false;
			}
			State->bTravelStarted = true;
			State->TravelStartTime = Now;
		}

		const int32 NumSteps = State->Steps.Num();
		if (State->NextStep < NumSteps)
		{
			if (State->TravelDurationSeconds <= 0.0)
			{
				State->Pointer->MoveTo(State->Steps[State->NextStep++]);
			}
			else
			{
				/**
				 * Timed travel moves by the clock rather than one step per frame. Every step the clock passed is
				 * still sent, so each waypoint is visited whatever the frame rate, then the point reached between
				 * two steps.
				 */
				const double Progress = FMath::Min((Now - State->TravelStartTime) / State->TravelDurationSeconds, 1.0) * NumSteps;
				const int32 ReachedStep = FMath::Min(FMath::FloorToInt32(Progress), NumSteps);
				while (State->NextStep < ReachedStep)
				{
					State->Pointer->MoveTo(State->Steps[State->NextStep++]);
				}

				const double PartOfNextStep = Progress - ReachedStep;
				if (State->NextStep < NumSteps && PartOfNextStep > 0.0)
				{
					const FVector2D From = State->NextStep == 0 ? State->StartPoint : State->Steps[State->NextStep - 1];
					State->Pointer->MoveTo(FMath::Lerp(From, State->Steps[State->NextStep], PartOfNextStep));
				}
			}

			if (State->NextStep == NumSteps)
			{
				State->ArrivalTime = Now;
			}
			return false;
		}

		// Released a frame after the last move at the earliest, so the target has painted the drag over it before the drop.
		if (Now < State->ArrivalTime + State->ReleaseDurationSeconds)
		{
			return false;
		}
		State->Pointer->Release(State->Button);

		FWidgetExecutorPointerResponse Response;
		FillPointer(Response, State->Pointer->GetPosition(), State->Log, EInputStep::Press);

		// Ends the session now, restoring the cursor and any captor before the caller hears back.
		State->Pointer.Reset();
		OnResolved.ExecuteIfBound(Response);
		return true;
	});
}
