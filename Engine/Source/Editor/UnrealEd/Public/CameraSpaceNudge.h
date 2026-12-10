// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreTypes.h"
#include "Math/MathFwd.h"

class FSceneView;

/** Camera-relative direction of a gizmo nudge. Up/Down/Left/Right move in the screen plane; Forward/Backward move along the view depth axis. */
enum class ECameraSpaceNudgeDirection : uint8
{
	Up,
	Down,
	Left,
	Right,
	Forward,
	Backward,
};

/**
 * Computes a world-space delta for nudging the gizmo one step in camera space.
 * The step scales with camera distance so a nudge covers a constant on-screen amount.
 *
 * @param View                 View providing the screen basis and world-per-pixel scale.
 * @param GizmoLocation        World location the nudge is measured at.
 * @param RotationWorldRadius  Gizmo rotate-ring radius in world units, used as the rotation lever arm (ignored when translating).
 * @param Direction            Screen-relative direction to nudge.
 * @param bRotate              True to produce a rotation delta, false for a translation delta.
 * @param OutDrag              Receives the translation delta (zero when rotating).
 * @param OutRot               Receives the rotation delta (zero when translating).
 * @return True if a non-zero delta was produced.
 */
UNREALED_API bool ComputeCameraSpaceNudgeDelta(const FSceneView& View, const FVector& GizmoLocation, double RotationWorldRadius, ECameraSpaceNudgeDirection Direction, bool bRotate, FVector& OutDrag, FRotator& OutRot);
