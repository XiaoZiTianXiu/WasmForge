// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "CameraSpaceNudge.h"

#include "HAL/IConsoleManager.h"
#include "Math/UnrealMathUtility.h"
#include "SceneView.h"

namespace
{
	float GCameraSpaceNudgePixelStep = 1.0f;
	FAutoConsoleVariableRef CVarCameraSpaceNudgePixelStep(
		TEXT("Editor.CameraSpaceNudge.PixelStep"),
		GCameraSpaceNudgePixelStep,
		TEXT("Screen pixels each camera-space nudge moves."),
		ECVF_Default);
}

bool ComputeCameraSpaceNudgeDelta(const FSceneView& View, const FVector& GizmoLocation, double RotationWorldRadius, ECameraSpaceNudgeDirection Direction, bool bRotate, FVector& OutDrag, FRotator& OutRot)
{
	OutDrag = FVector::ZeroVector;
	OutRot = FRotator::ZeroRotator;

	const float PixelStep = GCameraSpaceNudgePixelStep;
	if (PixelStep == 0.0f)
	{
		return false;
	}

	// World units spanned by one screen pixel at the gizmo depth.
	const double ViewToClipXX = View.ViewMatrices.GetViewToClip().M[0][0];
	const int32 ViewWidth = View.UnscaledViewRect.Width();
	if (ViewToClipXX == 0.0 || ViewWidth <= 0)
	{
		return false;
	}

	const double GizmoDepth = FMath::Abs(View.WorldToScreen(GizmoLocation).W);
	const double WorldPerPixel = GizmoDepth * 2.0 / (static_cast<double>(ViewWidth) * ViewToClipXX);

	if (bRotate)
	{
		// Rotation only applies to the Left/Right directions.
		if (Direction != ECameraSpaceNudgeDirection::Left && Direction != ECameraSpaceNudgeDirection::Right)
		{
			return false;
		}

		if (RotationWorldRadius <= 0.0)
		{
			return false;
		}

		// Angle swept by dragging the gizmo ring PixelStep pixels.
		const double AngleRadians = (PixelStep * WorldPerPixel) / RotationWorldRadius;
		const double SignedAngle = (Direction == ECameraSpaceNudgeDirection::Left) ? -AngleRadians : AngleRadians;

		// Axis pointing back toward the camera.
		const FVector ScreenAxis = -View.GetViewDirection();

		OutRot = FQuat(ScreenAxis, SignedAngle).Rotator();

		return !OutRot.IsZero();
	}

	FVector ScreenDir = FVector::ZeroVector;
	switch (Direction)
	{
	case ECameraSpaceNudgeDirection::Up:
		ScreenDir = View.GetViewUp();
		break;
	case ECameraSpaceNudgeDirection::Down:
		ScreenDir = -View.GetViewUp();
		break;
	case ECameraSpaceNudgeDirection::Left:
		ScreenDir = -View.GetViewRight();
		break;
	case ECameraSpaceNudgeDirection::Right:
		ScreenDir = View.GetViewRight();
		break;
	case ECameraSpaceNudgeDirection::Forward:
		// Toward the camera (opposite the view direction).
		ScreenDir = -View.GetViewDirection();
		break;
	case ECameraSpaceNudgeDirection::Backward:
		ScreenDir = View.GetViewDirection();
		break;
	}

	OutDrag = ScreenDir * (WorldPerPixel * PixelStep);

	return !OutDrag.IsZero();
}
