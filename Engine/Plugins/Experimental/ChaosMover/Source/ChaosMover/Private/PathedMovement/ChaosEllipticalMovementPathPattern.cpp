// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "ChaosMover/PathedMovement/ChaosEllipticalMovementPathPattern.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(ChaosEllipticalMovementPathPattern)

void UChaosEllipticalMovementPathPattern::InitializePattern(UChaosMoverSimulation* InSimulation)
{
	Super::InitializePattern(InSimulation);
}

FTransform UChaosEllipticalMovementPathPattern::CalcUnmaskedTargetTransform(float PatternProgress, const FTransform& BasisTransform) const
{
	// Calc the ellipse point
	const float Angle = PatternProgress * FMath::DegreesToRadians(UsableArcAngle);
	FVector2f TargetLocationXY(RadiusX * FMath::Cos(Angle), RadiusY * FMath::Sin(Angle));

	// Scooch the center over so 0 progress means no movement
	TargetLocationXY.X -= RadiusX;

	// Spin about the path origin as desired
	TargetLocationXY = TargetLocationXY.GetRotated(OriginAngle);

	// Rotate the ellipse from the XY plane to whatever 3D plane is desired
	const FVector TargetLocation = EllipsePlaneRotation.RotateVector(FVector(TargetLocationXY.X, TargetLocationXY.Y, 0.f));

	return FTransform(BasisTransform.GetRotation(), BasisTransform.TransformPositionNoScale(TargetLocation), BasisTransform.GetScale3D());
}
