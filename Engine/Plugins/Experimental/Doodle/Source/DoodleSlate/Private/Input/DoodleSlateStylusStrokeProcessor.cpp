// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Input/DoodleSlateStylusStrokeProcessor.h"
#include "DoodleSceneFunctions.h"
#include "DoodleView.h"
#include "Framework/Application/SlateApplication.h"
#include "HAL/PlatformTime.h"
#include "InputCoreTypes.h"
#include "Layout/Geometry.h"
#include "SDoodleSlateCanvasImpl.h"
#include "Tools/DoodleSlateToolContext.h"
#include "Widgets/SWindow.h"

namespace UE::Doodle
{

FStylusStrokeProcessor::FStylusStrokeProcessor(TNotNull<SSlateCanvasImpl*> InCanvas)
	: Canvas(InCanvas)
{
}

bool FStylusStrokeProcessor::EnsureRegistered()
{
	if (!FSlateApplication::IsInitialized())
	{
		return false;
	}

	const TSharedPtr<SWindow> Window = FSlateApplication::Get().FindWidgetWindow(Canvas->AsShared());
	if (!Window.IsValid())
	{
		return false;
	}

	const TSharedPtr<SWindow> PreviousWindow = EventHandler.GetWindow();

	EventHandler.Register(Window.ToSharedRef());

	if (PreviousWindow != EventHandler.GetWindow())
	{
		ResetStroke();
	}
	return true;
}

void FStylusStrokeProcessor::Poll()
{
	ProcessPackets();

	if (bStrokeActive && !StrokePoints.IsEmpty())
	{
		Canvas->CurrentTool.Update(MakeToolContext());
	}
}

bool FStylusStrokeProcessor::MatchMousePress()
{
	constexpr double StylusMousePressDelaySeconds = 0.5;

	const double CurrentTime = FPlatformTime::Seconds();
	PenPressTimes.RemoveAll(
		[CurrentTime](double InPenPressTime)
		{
			return CurrentTime - InPenPressTime > StylusMousePressDelaySeconds;
		});

	bool bPenPress = bStrokeActive;
	if (!PenPressTimes.IsEmpty())
	{
		PenPressTimes.RemoveAt(0);
		bPenPress = true;
	}
	return bPenPress;
}

void FStylusStrokeProcessor::ProcessPackets()
{
	const TSharedPtr<SWindow> Window = EventHandler.GetWindow();
	if (!EventHandler.IsRegistered() || !Window.IsValid())
	{
		return;
	}

	const FGeometry PaintGeometry = Canvas->GetPaintSpaceGeometry();
	const FVector2f WindowOrigin = FVector2f(Window->GetPaintSpaceGeometry().GetAbsolutePosition());

	auto ToLocalPosition = [&PaintGeometry, &WindowOrigin](const FVector2f& InWindowPosition)
		{
			return FVector2f(PaintGeometry.AbsoluteToLocal(FVector2d(WindowOrigin + InWindowPosition)));
		};

	// Time lifts out from the poll's start, as later packets wait for the next poll
	const double PollTime = FPlatformTime::Seconds();

	// Longer than a bounce, shorter than lifting to draw again
	constexpr double LiftDebounceSeconds = 0.04;

	EventHandler.ProcessPackets(
		[this, &ToLocalPosition](const FStylusPacket& InPacket)
		{
			if (PendingLift.IsSet() && InPacket.Time - PendingLift->Time > LiftDebounceSeconds)
			{
				EndLiftedStroke(ToLocalPosition(PendingLift->WindowPositions[0]));
			}

			const bool bTouching = InPacket.bTouchingSurface;
			const bool bPrevTouching = bTouchingSurface;

			bTouchingSurface = bTouching;

			if (!bTouching)
			{
				if (PendingLift.IsSet())
				{
					PendingLift->WindowPositions.Add(InPacket.Position);
				}
				else if (bPrevTouching && bStrokeActive)
				{
					PendingLift = FPendingLift
						{
							.WindowPositions = { InPacket.Position },
							.Pressure = LastContactPressure,
							.Time = InPacket.Time,
						};
				}
				return;
			}

			// Touching down before the lift times out continues the stroke
			const bool bBeganStroke = !bPrevTouching && !PendingLift.IsSet();
			const bool bResumedStroke = PendingLift.IsSet();
			if (bResumedStroke)
			{
				for (const FVector2f& WindowPosition : PendingLift->WindowPositions)
				{
					StrokePoints.Add(FStrokePoint
						{
							.Position = ToLocalPosition(WindowPosition),
							.Pressure = PendingLift->Pressure,
						});
				}
				PendingLift.Reset();
			}

			if (bBeganStroke)
			{
				StrokePoints.Reset();
				LastContactPressure.Reset();
			}

			// A packet reporting no pressure keeps the last pressure reported
			if (InPacket.Pressure.IsSet())
			{
				LastContactPressure = InPacket.Pressure;
			}

			const FStrokePoint Point
				{
					.Position = ToLocalPosition(InPacket.Position),
					.Pressure = LastContactPressure,
				};

			Canvas->CursorPosition = Point.Position;

			if (bBeganStroke)
			{
				// Only take the stroke if under the canvas, as the packets cover the entire window, not only the canvas.
				// A touch with the pen's side button held does not draw. It is usually a right click.
				if (Canvas->IsHovered() && !InPacket.bBarrelButtonPressed)
				{
					BeginStroke(Point);
				}
				return;
			}

			if (bStrokeActive)
			{
				StrokePoints.Add(Point);
			}

			// Touching back down makes the platform press the button again if it let it up for the lift.
			// Slate lets go of the button before OnMouseButtonUp, which polls the packets too.
			if (bResumedStroke && !FSlateApplication::Get().GetPressedMouseButtons().Contains(EKeys::LeftMouseButton))
			{
				PenPressTimes.Add(FPlatformTime::Seconds());
			}
		});

	// Out of range, packets stop, so the lift times out here
	if (PendingLift.IsSet() && PollTime - PendingLift->Time > LiftDebounceSeconds)
	{
		EndLiftedStroke(ToLocalPosition(PendingLift->WindowPositions[0]));
	}
}

void FStylusStrokeProcessor::BeginStroke(const FStrokePoint& InPoint)
{
	// A mouse driven tool means this pen's mouse press already arrived
	const bool bMousePressArrived = Canvas->CurrentTool.IsActive() && !bStrokeActive;

	if (Canvas->CurrentTool.IsActive())
	{
		if (bStrokeActive)
		{
			EndStroke();
		}
		else
		{
			Canvas->ResetPreviewScene();
			Canvas->CurrentTool.End(Canvas->MakeToolContext());
		}
	}

	ResetPrimitives(Canvas->PreviewScene);

	FSlateToolContext Context = Canvas->MakeToolContext();
	Context.Point = Canvas->MakeViewTransform(Canvas->GetPaintSpaceGeometry()).InverseTransformPoint(InPoint.Position);
	Context.CanvasPoint = InPoint.Position;
	Context.Pressure = InPoint.Pressure;
	Canvas->CurrentTool.Start(Context);

	// The first update measures movement from the start
	LastToolPoint = Context.Point;
	bStrokeActive = true;
	StrokeBeginTime = FPlatformTime::Seconds();
	if (!bMousePressArrived)
	{
		PenPressTimes.Add(StrokeBeginTime);
	}

	Canvas->Invalidate(EInvalidateWidgetReason::Paint);
}

void FStylusStrokeProcessor::EndLiftedStroke(const FVector2f& InLocalPosition)
{
	StrokePoints.Add(FStrokePoint
		{
			.Position = InLocalPosition,
			.Pressure = PendingLift->Pressure,
		});
	PendingLift.Reset();
	bStrokeActive = false;

	EndStroke();
}

void FStylusStrokeProcessor::EndStroke()
{
	if (Canvas->CurrentTool.IsActive())
	{
		Canvas->FinishStroke(MakeToolContext());
	}

	StrokePoints.Reset();
	LastToolPoint.Reset();

	// A still pen holds back its mouse press until it lifts, so restart the wait for this stroke's presses
	const double CurrentTime = FPlatformTime::Seconds();
	for (double& PenPressTime : PenPressTimes)
	{
		if (PenPressTime >= StrokeBeginTime)
		{
			PenPressTime = CurrentTime;
		}
	}
}

void FStylusStrokeProcessor::ResetStroke()
{
	StrokePoints.Reset();
	LastContactPressure.Reset();
	PendingLift.Reset();
	bTouchingSurface = false;
	bStrokeActive = false;
}

FSlateToolContext FStylusStrokeProcessor::MakeToolContext()
{
	FSlateToolContext Context = Canvas->MakeToolContext();

	const FViewTransform ViewTransform = Canvas->MakeViewTransform(Canvas->GetPaintSpaceGeometry());

	TArray<FStrokePoint> Points = MoveTemp(StrokePoints);
	if (!Points.IsEmpty())
	{
		for (FStrokePoint& Point : Points)
		{
			Point.Position = ViewTransform.InverseTransformPoint(Point.Position);
		}

		const FStrokePoint LastPoint = Points.Pop(EAllowShrinking::No);

		Context.Point = LastPoint.Position;
		Context.CanvasPoint = ViewTransform.TransformPoint(LastPoint.Position);
		Context.Pressure = LastPoint.Pressure;

		Context.IntermediatePoints.Reserve(Points.Num());
		for (const FStrokePoint& Point : Points)
		{
			Context.IntermediatePoints.Add(Point.Position);
		}

		if (LastPoint.Pressure.IsSet())
		{
			// Points before the first reported pressure take that pressure
			float FirstReportedPressure = *LastPoint.Pressure;
			for (const FStrokePoint& Point : Points)
			{
				if (Point.Pressure.IsSet())
				{
					FirstReportedPressure = *Point.Pressure;
					break;
				}
			}

			Context.IntermediatePressures.Reserve(Points.Num());
			for (const FStrokePoint& Point : Points)
			{
				Context.IntermediatePressures.Add(Point.Pressure.Get(FirstReportedPressure));
			}
		}

		Context.Delta = LastToolPoint.IsSet() ? LastPoint.Position - *LastToolPoint : FVector2f::ZeroVector;
		LastToolPoint = LastPoint.Position;
	}

	return Context;
}

} // UE::Doodle
