// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "UAF/AnimNodeCore/UAFAnimNode.h"
#include "UAF/AnimOps/UAFLoadPoseAnimOp.h"
#include "UAF/ValueRuntime/PoseValueBundleSnapshot.h"

#define UE_API UAFANIMNODE_API

namespace UE::UAF
{
	// Anim node that reads a pose snapshot and pushes it onto the eval stack.
	// The node keeps its own copy of the snapshot, so the source can change or go away after construction.
	// A snapshot captured against a different schema pushes an empty pose.
	// Created in code only, it has no desc.
	class FUAFReadPoseFromSnapshotNode : public FUAFAnimNode
	{
	public:
		UE_API FUAFReadPoseFromSnapshotNode(FUAFAnimGraphUpdateContext& Context, const FPoseValueBundleSnapshot& InPoseSnapshot);

#if UAF_TRACE_ENABLED
		UE_API virtual FString GetDebugName() const override;
		UE_API virtual UStruct* GetDebugStruct() const override;
#endif

	private:
		FPoseValueBundleSnapshot PoseSnapshot;
		FUAFLoadPoseAnimOp ReadPoseAnimOp;
	};
}

#undef UE_API
