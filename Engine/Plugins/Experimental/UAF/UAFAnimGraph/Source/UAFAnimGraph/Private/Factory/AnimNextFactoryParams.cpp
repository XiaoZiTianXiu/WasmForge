// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Factory/AnimNextFactoryParams.h"
#include "Graph/AnimNextGraphInstance.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(AnimNextFactoryParams)

void FAnimNextFactoryParams::InitializeInstance(FUAFAssetInstance& InInstance) const
{
	for (const FAnimNextSimpleAnimGraphBuilderTraitStackDesc& StackDesc : Builder.Stacks)
	{
		for (const FAnimNextSimpleAnimGraphBuilderTraitDesc& InitializePayload : StackDesc.TraitDescs)
		{
			InInstance.AccessVariablesStruct(InitializePayload.TraitData.GetScriptStruct(), [&InitializePayload](FStructView InStructView)
			{
				check(InitializePayload.TraitData.GetScriptStruct() == InStructView.GetScriptStruct());
				InStructView.GetScriptStruct()->CopyScriptStruct(InStructView.GetMemory(), InitializePayload.TraitData.GetMemory());
			});
		}
	}

	const UE::UAF::FInstanceTaskContext TaskContext(InInstance);
	for (const UE::UAF::FInstanceTask& InitializeTask : InitializeTasks)
	{
		InitializeTask(TaskContext);
	}
}

void FAnimNextFactoryParams::Reset()
{
	Builder.Reset();
	InitializeTasks.Empty();
}
