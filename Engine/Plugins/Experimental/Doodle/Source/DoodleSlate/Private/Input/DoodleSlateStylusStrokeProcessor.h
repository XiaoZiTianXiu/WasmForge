// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Array.h"
#include "Input/DoodleSlateStylusInputEventHandler.h"
#include "Math/Vector2D.h"
#include "Misc/NotNull.h"
#include "Misc/Optional.h"

namespace UE::Doodle
{

class SSlateCanvasImpl;
struct FSlateToolContext;

/** Turns stylus packets into strokes that drive a canvas' tool, and tells which mouse presses came from the pen */
class FStylusStrokeProcessor
{
public:
	explicit FStylusStrokeProcessor(TNotNull<SSlateCanvasImpl*> InCanvas);

	/**
	 * Registers the window the canvas lives in, releasing the window registered before it.
	 * Returns true when registration was tried.
	 * NOTE: Drawing across a change of window is not supported.
	 */
	bool EnsureRegistered();

	/** Drives the tool from the packets queued since the last poll */
	void Poll();

	/** Returns whether a mouse press came from the pen, pairing it with that pen press */
	bool MatchMousePress();

	bool IsStrokeActive() const
	{
		return bStrokeActive;
	}

private:
	/** A point the pen passed through, in the canvas' local space */
	struct FStrokePoint
	{
		FVector2f Position = FVector2f::ZeroVector;

		/** Pressure (0 to 1) of the point. Unset until the tablet reports pressure. */
		TOptional<float> Pressure;
	};

	/** Where and when the pen left the surface, before the stroke is closed for it */
	struct FPendingLift
	{
		/**
		 * Window positions the pen passed off the surface, from where it lifted.
		 * Mapped into the canvas only when used, as the canvas can move.
		 */
		TArray<FVector2f> WindowPositions;

		TOptional<float> Pressure;
		double Time = 0.0;
	};

	/** Handles the queued packets */
	void ProcessPackets();

	/** Begins a stroke at the packet where the pen touched the surface */
	void BeginStroke(const FStrokePoint& InPoint);

	/** Ends the stroke where the pen left the surface */
	void EndLiftedStroke(const FVector2f& InLocalPosition);

	/** Finishes the stroke in progress */
	void EndStroke();

	/** Drops the stroke in progress */
	void ResetStroke();

	/** Makes the context for the tool from the collected points */
	FSlateToolContext MakeToolContext();

	/** Canvas whose tool the pen drives */
	TNotNull<SSlateCanvasImpl*> Canvas;

	/** Event handler that receives the packets */
	FStylusInputEventHandler EventHandler;

	/** Points the pen passed through since the tool last took them */
	TArray<FStrokePoint> StrokePoints;

	/** Pressure of the last packet on the surface, as the lift packet reads none */
	TOptional<float> LastContactPressure;

	/** Set while the pen is off the surface but the stroke stays open, in case it touches back down */
	TOptional<FPendingLift> PendingLift;

	/** Last point handed to the tool */
	TOptional<FVector2f> LastToolPoint;

	/**
	 * When each pen press began waiting for its mouse press, oldest first, in FPlatformTime::Seconds.
	 * Known limitation: nothing orders packets against mouse messages, so a press or release still queued can be misread.
	 */
	TArray<double> PenPressTimes;

	/** When the stroke in progress began, in FPlatformTime::Seconds */
	double StrokeBeginTime = 0.0;

	/** Whether the last packet had the pen on the surface */
	bool bTouchingSurface = false;

	/** Whether a stroke is in progress */
	bool bStrokeActive = false;
};

} // UE::Doodle
