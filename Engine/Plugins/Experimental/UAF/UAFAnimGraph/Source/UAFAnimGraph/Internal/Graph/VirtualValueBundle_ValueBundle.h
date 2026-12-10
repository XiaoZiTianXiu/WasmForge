// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Graph/AnimNext_LODPose.h"
#include "UAF/ValueRuntime/IVirtualValueBundle.h"
#include "UAF/ValueRuntime/PoseValueBundleSnapshot.h"

#define UE_API UAFANIMGRAPH_API

namespace UE::UAF
{

struct FVirtualValueBundle_ValueBundle : public IVirtualValueBundle
{
	explicit FVirtualValueBundle_ValueBundle(const FAnimNextGraphLODPose& InPose)
		: Pose(InPose)
	{}

	explicit FVirtualValueBundle_ValueBundle(FAnimNextGraphLODPose&& InPose)
		: Pose(MoveTemp(InPose))
	{}

	
	explicit FVirtualValueBundle_ValueBundle(const FPoseValueBundle& InPose)
	{
		ValueBundleSnapshot.Emplace(InPose);
	}

	explicit FVirtualValueBundle_ValueBundle(FPoseValueBundleHeap&& InPose)
	{
		ValueBundleSnapshot.Emplace(MoveTemp(InPose));
	}

	explicit FVirtualValueBundle_ValueBundle(const FPoseValueBundleSnapshot& InSnapshot)
		: ValueBundleSnapshot(InSnapshot)
	{}

	explicit FVirtualValueBundle_ValueBundle(FPoseValueBundleSnapshot&& InSnapshot)
		: ValueBundleSnapshot(MoveTemp(InSnapshot))
	{}
	
	// IVirtualValueBundle interface
	UE_API virtual const FAnimNextGraphLODPose* GetLODPose() const override;
	UE_API virtual const FPoseValueBundleSnapshot* GetValueBundleSnapshot() const override;

private:
	FAnimNextGraphLODPose Pose;

	// Only set when constructed from a concrete value or snapshot, not a legacy LOD pose.
	TOptional<FPoseValueBundleSnapshot> ValueBundleSnapshot;
};

}

#undef UE_API
