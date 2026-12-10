// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AnimNode/RigUnit_UAFGetNotifyValueBundle.h"

#include "Graph/AnimNext_LODPose.h"
#include "Graph/VirtualValueBundle_ValueBundle.h"
#include "Module/AnimNextModuleInstance.h"
#include "Module/AnimNextModuleContextData.h"
#include "Module/UAFNotifyDispatcherComponent.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(RigUnit_UAFGetNotifyValueBundle)

FRigUnit_UAFGetNotifyValueBundle_Execute()
{
	using namespace UE::UAF;

	const FAnimNextModuleContextData& ModuleContextData = ExecuteContext.GetContextData<FAnimNextModuleContextData>();
	FAnimNextModuleInstance& ModuleInstance = ModuleContextData.GetModuleInstance();
	const FUAFNotifyDispatcherComponent& Dispatcher = ModuleInstance.GetOrAddComponent<FUAFNotifyDispatcherComponent>();

	// The dispatcher exposes the live evaluated pose only during anim node update. Nullptr elsewhere.
	if (FAnimNextGraphLODPose* Pose = Dispatcher.CurrentEvaluationContext.Pose)
	{
		Value.SetAs<FVirtualValueBundle_ValueBundle>(*Pose);
	}
	else
	{
		Value.SetAsRefPose();
	}
}
