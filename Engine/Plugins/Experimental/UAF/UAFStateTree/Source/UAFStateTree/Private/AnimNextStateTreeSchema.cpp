// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AnimNextStateTreeSchema.h"

#include "AnimNextStateTreeTypes.h"
#include "StateTreeConditionBase.h"
#include "StateTreeConsiderationBase.h"
#include "StateTreeEvaluatorBase.h"
#include "StateTreePropertyFunctionBase.h"
#include "StateTreeTaskBase.h"
#include "Components/ActorComponent.h"
#include "Subsystems/WorldSubsystem.h"
#include "GameFramework/Actor.h"
#include "UAFStateTreeContext.h"
#include "AnimNode/UAFConditions/UAFVariableConditionBase.h"
#include "Conditions/AnimNextStateTreeRigVMConditionBase.h"
#include "Tasks/AnimNextStateTreeGraphInstanceTask.h"
#include "Tasks/AnimNextStateTreeRigVMTaskBase.h"
#include "HAL/IConsoleManager.h"

#if WITH_EDITOR
namespace UE::UAF::StateTree::Private
{
	// Editor-only: schema filtering only affects the node picker and paste, existing nodes still compile and run
	TAutoConsoleVariable<bool> CVarHideUnsupportedNodes(TEXT("a.UAF.StateTree.HideUnsupportedNodes"), true, TEXT("Hide tasks and conditions not supported by UAF (trait based tasks, conditions outside the Animation category) when adding nodes to a UAF StateTree"));

	static bool IsUnsupportedNode(const UScriptStruct* InScriptStruct)
	{
		if (InScriptStruct->IsChildOf(FAnimNextStateTreeGraphInstanceTask::StaticStruct())
			|| InScriptStruct->IsChildOf(FAnimNextStateTreeRigVMTaskBase::StaticStruct()))
		{
			return true;
		}

		// Conditions relying on StateTree property bindings don't work in UAF, only those in the Animation category are supported
		if (InScriptStruct->IsChildOf(FStateTreeConditionBase::StaticStruct()))
		{
			const FString& Category = InScriptStruct->GetMetaData(TEXT("Category"));
			FString TopLevelCategory;
			if (!Category.Split(TEXT("|"), &TopLevelCategory, nullptr))
			{
				TopLevelCategory = Category;
			}
			return !TopLevelCategory.TrimStartAndEnd().Equals(TEXT("Animation"));
		}

		return false;
	}
}
#endif // WITH_EDITOR

const FName UStateTreeAnimNextSchema::AnimStateTreeExecutionContextName("ExecutionContext");

UStateTreeAnimNextSchema::UStateTreeAnimNextSchema() : ContextDataDescs(
	{{ AnimStateTreeExecutionContextName, FUAFStateTreeContext::StaticStruct(), FGuid(0xDFB93B7F, 0xEDBE4906, 0x851C66B2, 0x7585FA21) }})
{
}

bool UStateTreeAnimNextSchema::IsStructAllowed(const UScriptStruct* InScriptStruct) const
{
#if WITH_EDITOR
	if (UE::UAF::StateTree::Private::CVarHideUnsupportedNodes.GetValueOnAnyThread() && UE::UAF::StateTree::Private::IsUnsupportedNode(InScriptStruct))
	{
		return false;
	}
#endif // WITH_EDITOR

	return InScriptStruct->IsChildOf(FStateTreeConditionCommonBase::StaticStruct())
	|| InScriptStruct->IsChildOf(FStateTreeEvaluatorCommonBase::StaticStruct())
	|| InScriptStruct->IsChildOf(FStateTreeTaskCommonBase::StaticStruct())
	|| InScriptStruct->IsChildOf(FStateTreeConsiderationCommonBase::StaticStruct())
	|| InScriptStruct->IsChildOf(FAnimNextStateTreeRigVMConditionBase::StaticStruct())
	|| InScriptStruct->IsChildOf(UE::UAF::StateTree::FUAFVariableConditionBase::StaticStruct())
	|| InScriptStruct->IsChildOf(FStateTreePropertyFunctionCommonBase::StaticStruct())
	|| InScriptStruct->IsChildOf(FAnimNextStateTreeEvaluatorBase::StaticStruct())
	|| InScriptStruct->IsChildOf(FAnimNextStateTreeTaskBase::StaticStruct());
}

bool UStateTreeAnimNextSchema::IsClassAllowed(const UClass* InClass) const
{
	return false;
}

bool UStateTreeAnimNextSchema::IsExternalItemAllowed(const UStruct& InStruct) const
{
	return InStruct.IsChildOf<FUAFStateTreeContext>();
}

EStateTreeParameterDataType UStateTreeAnimNextSchema::GetGlobalParameterDataType() const
{
	return EStateTreeParameterDataType::ExternalGlobalParameterData;
}