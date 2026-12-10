// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "RemapPoseData.h"
#include "Graph/AnimNext_LODPose.h"
#include "Module/UAFWeakSystemReference.h"
#include "UAF/ValueRuntime/IVirtualValueBundle.h"
#include "UAF/ValueRuntime/ValueBundle.h"

class USkeletalMeshComponent;

#define UE_API UAF_API

namespace UE::UAF
{

struct FVirtualValueBundle_ComponentOutput : public IVirtualValueBundle
{
	explicit FVirtualValueBundle_ComponentOutput(TWeakObjectPtr<USkeletalMeshComponent> InWeakSMC)
		: WeakSMC(InWeakSMC)
	{}

private:
	// IVirtualValueBundle interface
	virtual const FAnimNextGraphLODPose* GetLODPose() const override;
	virtual const FPoseValueBundleSnapshot* GetValueBundleSnapshot() const override;

	mutable FAnimNextGraphLODPose CachedPose;
	TWeakObjectPtr<USkeletalMeshComponent> WeakSMC;
};

}

#undef UE_API
