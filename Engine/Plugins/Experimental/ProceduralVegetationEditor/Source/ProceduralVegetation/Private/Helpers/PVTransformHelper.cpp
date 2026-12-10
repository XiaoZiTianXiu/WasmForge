// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Helpers/PVTransformHelper.h"

void PV::Transform::TransformPoint(
	const FTransformPointAttributeCollection& Attributes,
	int32 BranchIndex,
	int32 PointIndex,
	const FVector3f& Translation,
	const FQuat4f& Rotation
)
{
	if (Attributes.PointPosition.IsValid() && Attributes.PointPosition.IsValidIndex(PointIndex))
	{
		Attributes.PointPosition[PointIndex] += Translation;
	}

	if (Attributes.BudDirection.IsValid() && Attributes.BudDirection.IsValidIndex(PointIndex))
	{
		PV::FBudDirectionView BudDirections = Attributes.BudDirection[PointIndex];
		BudDirections.Apical = Rotation.RotateVector(BudDirections.Apical);
		BudDirections.Axillary = Rotation.RotateVector(BudDirections.Axillary);
		BudDirections.GuideCurve = Rotation.RotateVector(BudDirections.GuideCurve);
		BudDirections.UpVector = Rotation.RotateVector(BudDirections.UpVector);
	}
}
