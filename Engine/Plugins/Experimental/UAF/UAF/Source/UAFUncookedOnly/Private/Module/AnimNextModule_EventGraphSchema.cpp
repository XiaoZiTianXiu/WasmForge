// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Module/AnimNextEventGraphSchema.h"
#include "AnimNextExecuteContext.h"

bool UAnimNextEventGraphSchema::SupportsUnitFunction_NoLock(URigVMController* InController, const FRigVMFunction* InUnitFunction, FRigVMRegistryHandle& InRegistry) const
{
	if(const UScriptStruct* FunctionExecuteContextStruct = InUnitFunction->GetExecuteContextStruct())
	{
		if(FunctionExecuteContextStruct == FAnimNextExecuteContext::StaticStruct())
		{
			// Disallow trait stacks in event graphs
			// TODO: This should probably be using the regular ExecuteContext filtering (i.e. trait stacks should use a different execute context)
			static const UScriptStruct* TraitStackStruct = FindObjectChecked<UScriptStruct>(nullptr, TEXT("/Script/UAFAnimGraph.RigUnit_AnimNextTraitStack"));
			if(InUnitFunction->Struct && InUnitFunction->Struct->IsChildOf(TraitStackStruct))
			{
				return false;
			}
		}
	}

	return Super::SupportsUnitFunction_NoLock(InController, InUnitFunction, InRegistry);
}
