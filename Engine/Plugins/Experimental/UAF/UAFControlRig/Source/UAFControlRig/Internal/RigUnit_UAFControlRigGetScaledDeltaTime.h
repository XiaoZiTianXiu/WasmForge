// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Units/RigUnit.h"

#include "RigUnit_UAFControlRigGetScaledDeltaTime.generated.h"

/**
 * Reads the delta time of the UAF Control Rig anim node that runs this rig, scaled by the play rates above that node in the anim graph.
 * The rig's own Delta Time is the unscaled clock delta time, unless a.UAF.ControlRig.UseScaledDeltaTime is set.
 * Returns 0 and false when the rig is not run by a Control Rig anim node, or the node is inside a rig module.
 */
USTRUCT(meta = (DisplayName = "Get Scaled Delta Time", Category = "UAF", NodeColor = "0, 1, 1", Varying,
	Keywords = "UAF,Delta,Time,DeltaTime,PlayRate,Scaled"))
struct FRigUnit_UAFControlRigGetScaledDeltaTime : public FRigUnit
{
	GENERATED_BODY()

	RIGVM_METHOD()
	virtual void Execute() override;

	// Delta time of the Control Rig node with the play rates above it applied, or 0 when UAF does not run the rig
	UPROPERTY(meta = (Output))
	float ScaledDeltaTime = 0.0f;

	// Whether UAF runs the rig and supplied the scaled delta time
	UPROPERTY(meta = (Output))
	bool bValid = false;
};
