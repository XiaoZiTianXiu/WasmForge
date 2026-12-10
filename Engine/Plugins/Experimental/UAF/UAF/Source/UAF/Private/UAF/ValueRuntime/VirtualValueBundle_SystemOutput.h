// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Graph/AnimNext_LODPose.h"
#include "Module/UAFWeakSystemReference.h"
#include "UAF/ValueRuntime/IVirtualValueBundle.h"
#include "UAF/ValueRuntime/ValueBundle.h"

#define UE_API UAF_API

namespace UE::UAF
{

struct FVirtualValueBundle_SystemOutput : public IVirtualValueBundle
{
	explicit FVirtualValueBundle_SystemOutput(const FUAFWeakSystemReference& InSystemReference)
		: SystemReference(InSystemReference)
	{}

private:
	// IVirtualValueBundle interface
	virtual const FAnimNextGraphLODPose* GetLODPose() const override;
	virtual const FPoseValueBundleSnapshot* GetValueBundleSnapshot() const override;

	// Read the output value bundle of the system
	void ReadSystemOutput() const;

	mutable FAnimNextGraphLODPose CachedPose;
	FUAFWeakSystemReference SystemReference;
	mutable uint32 SerialNumber = 0;
};

}

#undef UE_API