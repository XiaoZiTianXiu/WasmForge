// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Graph/VirtualValueBundle_ValueBundle.h"

namespace UE::UAF
{

const FAnimNextGraphLODPose* FVirtualValueBundle_ValueBundle::GetLODPose() const
{
	return &Pose;
}

const FPoseValueBundleSnapshot* FVirtualValueBundle_ValueBundle::GetValueBundleSnapshot() const
{
	return ValueBundleSnapshot.IsSet() ? &ValueBundleSnapshot.GetValue() : nullptr;
}

}
