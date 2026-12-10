// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "HolePunch/UnrealCanvasPunchFraming.h"

#include "HAL/IConsoleManager.h"
#include "Settings/LevelEditorViewportSettings.h"

/** Perspective FOV for the punched viewport. The editor default (90) reads
 *  fisheye up close; lower values give a longer lens. */
static TAutoConsoleVariable<float> CVarUnrealCanvasHolePunchFOV(
	TEXT("UnrealCanvas.HolePunch.FOV"),
	60.0f,
	TEXT("Horizontal FOV (degrees, 20-120) for the hole-punch viewport. Lower = longer lens, less fisheye up close. Applied within ~0.5s."));

namespace UE::UnrealCanvas::PunchFraming
{
	/** A view under this many pixels wide or tall is mid layout and frames as square. */
	static constexpr int32 MinFitViewSize = 16;
	/** No aspect counts past this: a strip of a few pixels would put the camera hundreds of radii away. */
	static constexpr float MaxFitAspect = 4.0f;

	float GetConfiguredFOV()
	{
		return CVarUnrealCanvasHolePunchFOV.GetValueOnGameThread();
	}

	float GetFOV()
	{
		return FMath::Clamp(GetConfiguredFOV(), 20.0f, 120.0f);
	}

	float ViewFit(const FIntPoint& Size, float AspectRatio)
	{
		if (Size.X < MinFitViewSize || Size.Y < MinFitViewSize)
		{
			return 1.0f;
		}
		const float Wide = float(Size.X) / float(Size.Y);
		// The axis FEditorViewportClient::CalcSceneView keeps the FOV on.
		const EAspectRatioAxisConstraint Axis = GetDefault<ULevelEditorViewportSettings>()->AspectRatioAxisConstraint;
		if (Axis == AspectRatio_MaintainXFOV || (Axis == AspectRatio_MajorAxisFOV && Size.X > Size.Y))
		{
			return FMath::Clamp(Wide, 1.0f, MaxFitAspect);
		}
		const float KeptVerticalNarrowing = AspectRatio > 0.0f ? AspectRatio : 1.0f;
		return KeptVerticalNarrowing * FMath::Clamp(1.0f / Wide, 1.0f, MaxFitAspect);
	}
}
