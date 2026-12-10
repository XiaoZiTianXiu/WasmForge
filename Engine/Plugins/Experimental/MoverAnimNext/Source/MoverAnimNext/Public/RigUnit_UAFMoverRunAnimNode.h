// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "AnimNode/RigUnit_RunAnimNode_v2.h"
#include "StructUtils/InstancedStruct.h"
#include "UAF/AnimNodeCore/UAFAnimNodeDesc.h"
#include "UAFMoverTypes.h"

#include "RigUnit_UAFMoverRunAnimNode.generated.h"

#define UE_API MOVERANIMNEXT_API

/**
 * Runs an anim node inside a Mover step event. Restores the anim node tree from the step snapshot before the update
 * and captures it back after. Wire the event Context parameter into the Context pin.
 * Outside a Mover step the node still updates but Success is false.
 */
USTRUCT(meta=(DisplayName="Run Anim Node With Mover Snapshot", Category="Mover", NodeColor="0, 1, 1", Keywords="Animation,Node,Graph,AnimNode,Mover,Snapshot,Capture,Restore,State,Rollback"))
struct FRigUnit_UAFMoverRunAnimNode : public FRigUnit_RunAnimNode_v2
{
	GENERATED_BODY()

	RIGVM_METHOD()
	UE_API virtual void Execute() override;

	// The Context parameter of the event this unit runs in
	UPROPERTY(EditAnywhere, Category = "Mover", meta = (Input))
	FUAFMoverStepContext Context;

	// False outside a Mover step or when the restore or capture failed; the anim node updates either way
	UPROPERTY(EditAnywhere, Category = "Snapshot", meta = (Output))
	bool bSuccess = false;

	// Descriptors from the last successful restore. Kept alive while the restored tree runs, since the tree points into them.
	UPROPERTY(transient)
	TArray<TInstancedStruct<UE::UAF::FUAFAnimNodeDesc>> RestoredDescs;

	// Server frame of the last capture inside a Mover step, and the CRC of the bytes that capture wrote.
	// INDEX_NONE and 0 when no capture has occurred or the last run was outside a step.
	// A snapshot with the same frame and CRC is already the tree's state and skips the restore.
	UPROPERTY(transient)
	int32 LastCapturedFrame = INDEX_NONE;

	UPROPERTY(transient)
	uint32 LastCapturedCrc = 0;
};

#undef UE_API
