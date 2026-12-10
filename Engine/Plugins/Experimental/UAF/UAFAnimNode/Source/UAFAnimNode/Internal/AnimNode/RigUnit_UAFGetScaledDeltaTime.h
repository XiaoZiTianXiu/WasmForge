// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Graph/RigUnit_AnimNextBase.h"

#include "RigUnit_UAFGetScaledDeltaTime.generated.h"

#define UE_API UAFANIMNODE_API

/**
 * Reads the delta time of the currently updating UAF node, scaled by every play rate applied above it in the graph.
 * Only meaningful during update. If called elsewhere returns 0 & false for bValid.
 */
USTRUCT(meta=(DisplayName="Get Scaled Delta Time (Only Valid During Node Update)", Category="Anim Node", NodeColor="0, 1, 1", Varying,
	Keywords="Delta,Time,DeltaTime,PlayRate,Scaled"))
struct FRigUnit_UAFGetScaledDeltaTime : public FRigUnit_AnimNextBase
{
	GENERATED_BODY()

	RIGVM_METHOD()
	UE_API virtual void Execute() override;

	// Delta time of the updating node with play rate scaling applied, or 0 when no update is running
	UPROPERTY(EditAnywhere, DisplayName = "Scaled Delta Time", Category = "Time", meta = (Output))
	float ScaledDeltaTime = 0.0f;

	// Whether an anim node update was running
	UPROPERTY(EditAnywhere, DisplayName = "Valid", Category = "Time", meta = (Output))
	bool bValid = false;
};

#undef UE_API
