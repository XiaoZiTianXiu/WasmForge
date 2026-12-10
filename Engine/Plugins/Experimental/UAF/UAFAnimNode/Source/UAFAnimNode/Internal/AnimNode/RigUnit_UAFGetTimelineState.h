// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Graph/RigUnit_AnimNextBase.h"
#include "UAF/AnimNodes/IUAFAnimNodeTimeline.h"

#include "RigUnit_UAFGetTimelineState.generated.h"

#define UE_API UAFANIMNODE_API

/**
 * Reads the timeline state relative to the currently updating UAF node.
 * Only meaningful during update. If called elsewhere returns defaults & false for bValid.
 */
USTRUCT(meta=(DisplayName="Get Timeline State (Only Valid During Node Update)", Category="Anim Node", NodeColor="0, 1, 1", Keywords="Timeline,Time,Phase,Duration,Playback"))
struct FRigUnit_UAFGetTimelineState : public FRigUnit_AnimNextBase
{
	GENERATED_BODY()

	RIGVM_METHOD()
	UE_API void Execute();

	// Timeline state of the updating node, or defaults when none could be resolved
	UPROPERTY(EditAnywhere, DisplayName = "Timeline State", Category = "Timeline", meta = (Output))
	UE::UAF::FUAFAnimNodeTimelineState TimelineState;

	// Whether an updating node exposing a timeline was found
	UPROPERTY(EditAnywhere, DisplayName = "Valid", Category = "Timeline", meta = (Output))
	bool bValid = false;
};

#undef UE_API
