// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "StateTreeSchema.h"
#include "StateTreeExecutionTypes.h"
#include "StateTreeTypes.h"
#include "Blueprint/StateTreeNodeBlueprintBase.h"
#if WITH_EDITOR
#include "Kismet/KismetSystemLibrary.h"
#endif // WITH_EDITOR

#include UE_INLINE_GENERATED_CPP_BY_NAME(StateTreeSchema)

namespace UE::StateTree::Private
{
	bool bCompletedTransitionStatesCreateNewStates = true;
	FAutoConsoleVariableRef CVarCompletedTransitionStatesCreateNewStates(
		TEXT("StateTree.SelectState.CompletedTransitionStatesCreateNewStates"),
		bCompletedTransitionStatesCreateNewStates,
		TEXT("Activate the EStateTreeStateSelectionRules::CompletedTransitionStatesCreateNewStates rule.")
	);

	bool bCompletedStateBeforeTransitionSourceFailsTransition = true;
	FAutoConsoleVariableRef CVarCompletedStateBeforeTransitionSourceFailsTransition(
		TEXT("StateTree.SelectState.CompletedStateBeforeTransitionSourceFailsTransition"),
		bCompletedStateBeforeTransitionSourceFailsTransition,
		TEXT("Activate the EStateTreeStateSelectionRules::CompletedStateBeforeTransitionSourceFailsTransition rule.")
	);

#if WITH_EDITOR
	static bool RaiseScriptErrorIfNull(const UStruct* InType, const UStateTreeSchema& InSchema)
	{
		if (InType == nullptr)
		{
			UKismetSystemLibrary::RaiseScriptError(FString::Printf(TEXT("Schema '%s' was asked about None."), *InSchema.GetClass()->GetName()));
			return true;
		}
		return false;
	}
#endif // WITH_EDITOR
}


bool UStateTreeSchema::IsChildOfBlueprintBase(const UClass* InClass)
{
	return InClass->IsChildOf<UStateTreeNodeBlueprintBase>();
}

EStateTreeParameterDataType UStateTreeSchema::GetGlobalParameterDataType() const
{
	return EStateTreeParameterDataType::GlobalParameterData;
}

EStateTreeStateSelectionRules UStateTreeSchema::GetStateSelectionRules() const
{
	EStateTreeStateSelectionRules Result = EStateTreeStateSelectionRules::None;
	if (UE::StateTree::Private::bCompletedTransitionStatesCreateNewStates)
	{
		Result |= EStateTreeStateSelectionRules::CompletedTransitionStatesCreateNewStates;
	}

	if (UE::StateTree::Private::bCompletedStateBeforeTransitionSourceFailsTransition)
	{
		Result |= EStateTreeStateSelectionRules::CompletedStateBeforeTransitionSourceFailsTransition;
	}

	return Result;
}

#if WITH_EDITOR
bool UStateTreeSchema::IsNodeStructAllowed(const UScriptStruct* NodeStruct) const
{
	return !UE::StateTree::Private::RaiseScriptErrorIfNull(NodeStruct, *this) && IsStructAllowed(NodeStruct);
}

bool UStateTreeSchema::IsNodeClassAllowed(const UClass* NodeClass) const
{
	return !UE::StateTree::Private::RaiseScriptErrorIfNull(NodeClass, *this) && IsClassAllowed(NodeClass);
}

bool UStateTreeSchema::IsExternalDataTypeAllowed(const UStruct* DataType) const
{
	return !UE::StateTree::Private::RaiseScriptErrorIfNull(DataType, *this) && IsExternalItemAllowed(*DataType);
}

TArray<FStateTreeExternalDataDesc> UStateTreeSchema::GetContextDataDescriptors() const
{
	return TArray<FStateTreeExternalDataDesc>(GetContextDataDescs());
}
#endif // WITH_EDITOR
