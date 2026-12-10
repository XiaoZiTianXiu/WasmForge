// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "AnimNextExecuteContext.h"
#include "Graph/RigUnit_AnimNextBase.h"
#include "UAF/ValueRuntime/ValueBundle.h"

#include "RigUnit_UAFGetIncomingPose.generated.h"

/**
 * Gets a system's incoming pose (the pose from the entry beneath it in the modifier stack, or the ref pose). Pure
 * (no exec pin): the modifier stack publishes the incoming pose each frame and this just reads it, so it can be wired
 * anywhere in the system graph. Distinct from a system's general variable inputs (which arrive as UAF variables).
 */
USTRUCT(meta=(DisplayName="Get Incoming Pose", Category="Animation Graph", NodeColor="0, 1, 1", Keywords="Incoming,Pose,Input,Port", RequiredComponents="UAFIncomingPoseComponent"))
struct FRigUnit_UAFGetIncomingPose : public FRigUnit_AnimNextBase
{
	GENERATED_BODY()

	RIGVM_METHOD()
	void Execute();

	// The incoming pose: the pose from the entry beneath this one, or the ref pose for the base entry.
	UPROPERTY(EditAnywhere, Category = "Graph", meta = (Output))
	FUAFValueBundle Value;
};
