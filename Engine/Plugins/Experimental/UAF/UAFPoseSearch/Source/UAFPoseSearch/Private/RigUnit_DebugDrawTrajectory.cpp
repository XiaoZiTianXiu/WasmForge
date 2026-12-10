// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "RigUnit_DebugDrawTrajectory.h"

#include "Animation/TrajectoryTypes.h"
#include "Component/AnimNextComponent.h"
#include "PoseSearch/PoseSearchDefines.h"
#include "Module/AnimNextModuleInstance.h"

FRigUnit_DebugDrawTrajectory_Execute()
{
#if ENABLE_ANIM_DEBUG
	if (!Enabled)
		return;

	using namespace UE::UAF;

	const FUAFAssetContextData& ContextData = ExecuteContext.GetContextData<FUAFAssetContextData>();
	FAnimNextModuleInstance* ModuleInstance = ContextData.GetInstance().GetRootInstance();
	if (ModuleInstance == nullptr)
	{
		return;
	}

	// TODO: this is not thread safe at the moment. Once we get the 'weak semantics' CL checked in, we can move commonly-used debug info
	// into a module component that can be used to access GT data where needed. 
	UUAFComponent* Component = Cast<UUAFComponent>(ModuleInstance->GetObject());

	UTransformTrajectoryBlueprintLibrary::DebugDrawTrajectory(Trajectory, Component != nullptr ? Component : ModuleInstance->GetObject(), LogPoseSearch, ELogVerbosity::Display, DebugThickness, DebugOffset, DisplayVelocity);
#endif
}
