// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"

/**
 * Frame maths for a video transport: which frame a time shows, and where to seek to show a frame.
 *
 * The same rules as the web player's frameTime.ts, so a frame number means the same thing in both:
 * the frame at a time is the one the decoder presents (floor), with a millisecond of slack for
 * timestamps that land a hair before a boundary; a step seeks to the middle of the target frame, so
 * the decoder's rounding cannot land on its neighbour.
 */
namespace UnrealCanvasFrameTime
{
	inline bool IsUsableFps(double Fps)
	{
		return FMath::IsFinite(Fps) && Fps > 0.0;
	}

	/** The frame a time shows. */
	inline int32 TimeToFrame(double Seconds, double Fps)
	{
		if (!FMath::IsFinite(Seconds) || !IsUsableFps(Fps))
		{
			return 0;
		}
		const double Slack = FMath::Min(0.25, 0.001 * Fps) + 1e-6;
		return FMath::Max(0, FMath::FloorToInt(Seconds * Fps + Slack));
	}

	/** Where to seek to show a frame: its middle. */
	inline double FrameToTime(int32 Frame, double Fps)
	{
		return IsUsableFps(Fps) ? (FMath::Max(0, Frame) + 0.5) / Fps : 0.0;
	}

	/** How many frames a clip has, from its length. */
	inline int32 FrameCountFor(double DurationSeconds, double Fps)
	{
		return (IsUsableFps(Fps) && FMath::IsFinite(DurationSeconds) && DurationSeconds > 0.0)
			? FMath::RoundToInt(DurationSeconds * Fps) : 0;
	}

	/** A frame kept inside the clip; no upper bound when the count is unknown. */
	inline int32 ClampFrame(int32 Frame, int32 FrameCount)
	{
		return FMath::Clamp(Frame, 0, FrameCount > 0 ? FrameCount - 1 : TNumericLimits<int32>::Max());
	}
}
