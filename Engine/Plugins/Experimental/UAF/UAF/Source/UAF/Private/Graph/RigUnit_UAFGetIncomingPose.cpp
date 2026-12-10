// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "RigUnit_UAFGetIncomingPose.h"

#include "Graph/UAFIncomingPoseComponent.h"
#include "Module/AnimNextModuleInstance.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(RigUnit_UAFGetIncomingPose)

FRigUnit_UAFGetIncomingPose_Execute()
{
	using namespace UE::UAF;

	const FAnimNextModuleContextData& ModuleContextData = ExecuteContext.GetContextData<FAnimNextModuleContextData>();
	FAnimNextModuleInstance& ModuleInstance = ModuleContextData.GetModuleInstance();
	const FUAFIncomingPoseComponent& IncomingPoseComponent = ModuleInstance.GetOrAddComponent<FUAFIncomingPoseComponent>();
	Value = IncomingPoseComponent.GetIncomingPose();
}
