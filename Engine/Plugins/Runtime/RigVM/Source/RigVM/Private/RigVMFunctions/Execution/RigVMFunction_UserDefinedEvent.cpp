// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "RigVMFunctions/Execution/RigVMFunction_UserDefinedEvent.h"
#include "RigVMCore/RigVM.h"
#include "RigVMCore/RigVMTrait.h"
#include "RigVMCore/RigVMTraitScope.h"
#include "RigVMFunctions/RigVMFunctionDefines.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(RigVMFunction_UserDefinedEvent)

FString FRigVMFunction_UserDefinedEvent::GetUnitLabel() const
{
	if(EventName.IsNone())
	{
		static const FString InvalidEvent = TEXT("Invalid Event");
		return InvalidEvent;
	}
	return *EventName.ToString();
}

// The trait list on the context only belongs to this event if the instruction right before the Execute is its SetupTraits
static bool AreTraitsSetUpForCurrentInstruction(const FRigVMExecuteContext& InContext)
{
	FRigVMExtendedExecuteContext* ExtendedContext = const_cast<FRigVMExecuteContext&>(InContext).GetExtendedExecuteContext();
	URigVM* VM = ExtendedContext != nullptr ? ExtendedContext->GetVM() : nullptr;
	const int32 PreviousIndex = InContext.GetInstructionIndex() - 1;
	if(VM == nullptr || PreviousIndex < 0)
	{
		return false;
	}

	const FRigVMInstructionArray& Instructions = VM->GetInstructions();
	return Instructions.IsValidIndex(PreviousIndex) && Instructions[PreviousIndex].OpCode == ERigVMOpCode::SetupTraits;
}

FRigVMFunction_UserDefinedEvent_Execute()
{
	if(EventName.IsNone())
	{
		ExecuteContext.SetEventName(EventName);
	}
	if(EventName.IsNone())
	{
		UE_RIGVMSTRUCT_REPORT_ERROR(TEXT("Unable to run event - EventName is None."));
	}

	if(AreTraitsSetUpForCurrentInstruction(ExecuteContext))
	{
		for(const FRigVMTraitScope& TraitScope : ExecuteContext.GetTraits())
		{
			if(const FRigVMTrait* Trait = TraitScope.GetTrait<FRigVMTrait>())
			{
				// call OnEventExecute ONLY if traits are setup
				Trait->OnEventExecute(ExecuteContext, TraitScope);
			}
		}
	}
}

