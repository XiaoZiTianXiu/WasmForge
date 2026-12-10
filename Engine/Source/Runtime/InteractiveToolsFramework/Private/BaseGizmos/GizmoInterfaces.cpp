// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "BaseGizmos/GizmoInterfaces.h"
#include "BaseGizmos/GizmoMath.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(GizmoInterfaces)



void IGizmoAxisSource::GetAxisFrame(
	FVector& PlaneNormalOut, FVector& PlaneAxis1Out, FVector& PlaneAxis2Out) const
{
	PlaneNormalOut = GetDirection();
	if (HasTangentVectors())
	{
		GetTangentVectors(PlaneAxis1Out, PlaneAxis2Out);
	}
	else
	{
		GizmoMath::MakeNormalPlaneBasis(PlaneNormalOut, PlaneAxis1Out, PlaneAxis2Out);
	}
}

