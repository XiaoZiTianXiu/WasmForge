// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "StateTreeNodeRulesPrivate.h"

#include "Blueprint/StateTreeConditionBlueprintBase.h"
#include "Blueprint/StateTreeConsiderationBlueprintBase.h"
#include "Blueprint/StateTreeEvaluatorBlueprintBase.h"
#include "Blueprint/StateTreeTaskBlueprintBase.h"
#include "GameplayTagContainer.h"
#include "Kismet/KismetSystemLibrary.h"
#include "Misc/Guid.h"
#include "StateTree.h"
#include "StateTreeConditionBase.h"
#include "StateTreeConsiderationBase.h"
#include "StateTreeEditorData.h"
#include "StateTreeEditorModule.h"
#include "StateTreeEditorNode.h"
#include "StateTreeEditorSchema.h"
#include "StateTreeEvaluatorBase.h"
#include "StateTreePropertyBindings.h"
#include "StateTreeSchema.h"
#include "StateTreeState.h"
#include "StateTreeTaskBase.h"
#include "StateTreeTypes.h"
#include "StructUtils/InstancedStruct.h"
#include "UObject/Stack.h"
#include "UObject/UnrealType.h"

namespace UE::StateTree::Editor::Private
{

static const TCHAR* GetNodeKindName(const EStateTreeBindableStructSource InKind)
{
	switch (InKind)
	{
	case EStateTreeBindableStructSource::Condition:
		return TEXT("enter condition");
	case EStateTreeBindableStructSource::Consideration:
		return TEXT("consideration");
	case EStateTreeBindableStructSource::Task:
		return TEXT("task");
	case EStateTreeBindableStructSource::GlobalTask:
		return TEXT("global task");
	case EStateTreeBindableStructSource::Evaluator:
		return TEXT("evaluator");
	default:
		checkNoEntry();
		return TEXT("node");
	}
}

static const UScriptStruct* GetNodeKindBaseStruct(const EStateTreeBindableStructSource InKind)
{
	switch (InKind)
	{
	case EStateTreeBindableStructSource::Condition:
		return FStateTreeConditionBase::StaticStruct();
	case EStateTreeBindableStructSource::Consideration:
		return FStateTreeConsiderationBase::StaticStruct();
	case EStateTreeBindableStructSource::Task:
	case EStateTreeBindableStructSource::GlobalTask:
		return FStateTreeTaskBase::StaticStruct();
	case EStateTreeBindableStructSource::Evaluator:
		return FStateTreeEvaluatorBase::StaticStruct();
	default:
		checkNoEntry();
		return nullptr;
	}
}

/** A wrapper added as a struct has no Blueprint class, so it would be an empty node. */
static bool IsBlueprintNodeWrapper(const UScriptStruct& InNodeStruct)
{
	return InNodeStruct.IsChildOf(FStateTreeBlueprintConditionWrapper::StaticStruct())
		|| InNodeStruct.IsChildOf(FStateTreeBlueprintConsiderationWrapper::StaticStruct())
		|| InNodeStruct.IsChildOf(FStateTreeBlueprintEvaluatorWrapper::StaticStruct())
		|| InNodeStruct.IsChildOf(FStateTreeBlueprintTaskWrapper::StaticStruct());
}

/** Validation (e.g. on compile) clears a kind of node the schema does not allow, so it is refused when added. */
static bool RaiseScriptErrorIfKindRefused(const UStateTreeSchema& InSchema, const EStateTreeBindableStructSource InKind)
{
	const TCHAR* Refusal = nullptr;
	switch (InKind)
	{
	case EStateTreeBindableStructSource::Condition:
		Refusal = InSchema.AllowEnterConditions() ? nullptr : TEXT("does not allow enter conditions");
		break;
	case EStateTreeBindableStructSource::Consideration:
		Refusal = InSchema.AllowUtilityConsiderations() ? nullptr : TEXT("does not allow utility considerations");
		break;
	case EStateTreeBindableStructSource::Task:
		Refusal = InSchema.AllowMultipleTasks() ? nullptr : TEXT("gives each state a single task instead of a task list");
		break;
	case EStateTreeBindableStructSource::Evaluator:
		Refusal = InSchema.AllowEvaluators() ? nullptr : TEXT("does not allow evaluators");
		break;
	default:
		break;
	}

	if (Refusal)
	{
		UKismetSystemLibrary::RaiseScriptError(FString::Printf(TEXT("Schema '%s' %s."), *InSchema.GetClass()->GetName(), Refusal));
		return true;
	}
	return false;
}

static const TCHAR* const TransitionConditionKindName =TEXT("transition condition");

/** InSchemaKind is the kind whose schema switch must allow the node, or null when no switch governs it. */
static bool RaiseScriptErrorIfNodeStructRefused(const UStateTreeEditorData* InEditorData, const TCHAR* InKindName, const UScriptStruct* InBaseStruct,
	const EStateTreeBindableStructSource* InSchemaKind, const UScriptStruct* InNodeStruct)
{
	if (InNodeStruct == nullptr)
	{
		UKismetSystemLibrary::RaiseScriptError(FString::Printf(TEXT("Pass the %s struct to add; got None."), InKindName));
		return true;
	}

	if (!InNodeStruct->IsChildOf(InBaseStruct))
	{
		UKismetSystemLibrary::RaiseScriptError(FString::Printf(TEXT("'%s' is not a State Tree %s struct."), *InNodeStruct->GetName(), InKindName));
		return true;
	}

	if (IsBlueprintNodeWrapper(*InNodeStruct))
	{
		UKismetSystemLibrary::RaiseScriptError(FString::Printf(TEXT("'%s' wraps a Blueprint node; add the Blueprint class instead."), *InNodeStruct->GetName()));
		return true;
	}


	const UStateTreeSchema* Schema = InEditorData ? InEditorData->Schema.Get() : nullptr;
	if (Schema == nullptr)
	{
		return false;
	}

	if (InSchemaKind && RaiseScriptErrorIfKindRefused(*Schema, *InSchemaKind))
	{
		return true;
	}

	if (!Schema->IsStructAllowed(InNodeStruct))
	{
		UKismetSystemLibrary::RaiseScriptError(FString::Printf(TEXT("Schema '%s' does not allow %s '%s'."), *Schema->GetClass()->GetName(), InKindName, *InNodeStruct->GetName()));
		return true;
	}
	return false;
}

/** As RaiseScriptErrorIfNodeStructRefused, for a Blueprint node class. */
static bool RaiseScriptErrorIfNodeClassRefused(const UStateTreeEditorData* InEditorData, const TCHAR* InKindName, const EStateTreeBindableStructSource* InSchemaKind,
	const UClass* InNodeClass)
{
	if (InNodeClass == nullptr)
	{
		UKismetSystemLibrary::RaiseScriptError(FString::Printf(TEXT("Pass the Blueprint %s class to add; got None."), InKindName));
		return true;
	}

	// The node picker never offers an abstract class, and instancing one asserts.
	if (InNodeClass->HasAnyClassFlags(CLASS_Abstract))
	{
		UKismetSystemLibrary::RaiseScriptError(FString::Printf(TEXT("Blueprint %s class '%s' is abstract; pass a class derived from it."), InKindName, *InNodeClass->GetName()));
		return true;
	}

	const UStateTreeSchema* Schema = InEditorData ? InEditorData->Schema.Get() : nullptr;
	if (Schema == nullptr)
	{
		return false;
	}

	if (InSchemaKind && RaiseScriptErrorIfKindRefused(*Schema, *InSchemaKind))
	{
		return true;
	}

	if (!Schema->IsClassAllowed(InNodeClass))
	{
		UKismetSystemLibrary::RaiseScriptError(FString::Printf(TEXT("Schema '%s' does not allow Blueprint %s '%s'."), *Schema->GetClass()->GetName(), InKindName, *InNodeClass->GetName()));
		return true;
	}
	return false;
}

bool RaiseScriptErrorIfNodeRefused(const UStateTreeEditorData* InEditorData, const EStateTreeBindableStructSource InKind, const UScriptStruct* InNodeStruct)
{
	return RaiseScriptErrorIfNodeStructRefused(InEditorData, GetNodeKindName(InKind), GetNodeKindBaseStruct(InKind), &InKind, InNodeStruct);
}

bool RaiseScriptErrorIfBlueprintNodeRefused(const UStateTreeEditorData* InEditorData, const EStateTreeBindableStructSource InKind, const UClass* InNodeClass)
{
	return RaiseScriptErrorIfNodeClassRefused(InEditorData, GetNodeKindName(InKind), &InKind, InNodeClass);
}

bool RaiseScriptErrorIfTransitionConditionRefused(const UStateTreeEditorData* InEditorData, const UScriptStruct* InConditionStruct)
{
	// Base condition structs, the engine's and those of other modules, declare no instance data, and the compiler refuses a node
	// without it. Hidden does not mark a base: concrete conditions are hidden from the node picker too.
	if (InConditionStruct && InConditionStruct->IsChildOf(FStateTreeConditionBase::StaticStruct()) && !IsBlueprintNodeWrapper(*InConditionStruct))
	{
		FInstancedStruct Condition;
		Condition.InitializeAs(InConditionStruct);
		if (Condition.Get<const FStateTreeConditionBase>().GetInstanceDataType() == nullptr)
		{
			UKismetSystemLibrary::RaiseScriptError(FString::Printf(TEXT("'%s' is a base State Tree %s struct without instance data, which the compiler refuses; pass a struct derived from it."),
				*InConditionStruct->GetName(), TransitionConditionKindName));
			return true;
		}
	}

	return RaiseScriptErrorIfNodeStructRefused(InEditorData, TransitionConditionKindName, FStateTreeConditionBase::StaticStruct(), nullptr, InConditionStruct);
}

bool RaiseScriptErrorIfBlueprintTransitionConditionRefused(const UStateTreeEditorData* InEditorData, const UClass* InConditionClass)
{
	return RaiseScriptErrorIfNodeClassRefused(InEditorData, TransitionConditionKindName, nullptr, InConditionClass);
}

static bool IsTransitionTriggerOffered(const EStateTreeTransitionTrigger InTrigger)
{
	switch (InTrigger)
	{
	case EStateTreeTransitionTrigger::OnStateCompleted:
	case EStateTreeTransitionTrigger::OnStateSucceeded:
	case EStateTreeTransitionTrigger::OnStateFailed:
	case EStateTreeTransitionTrigger::OnTick:
	case EStateTreeTransitionTrigger::OnEvent:
	case EStateTreeTransitionTrigger::OnDelegate:
		return true;
	default:
		return false;
	}
}

static bool IsTransitionTypeOffered(const EStateTreeTransitionType InType)
{
	switch (InType)
	{
	case EStateTreeTransitionType::None:
	case EStateTreeTransitionType::Succeeded:
	case EStateTreeTransitionType::Failed:
	case EStateTreeTransitionType::GotoState:
	case EStateTreeTransitionType::Parent:
	case EStateTreeTransitionType::NextState:
	case EStateTreeTransitionType::NextSelectableState:
	case EStateTreeTransitionType::NextParent:
	case EStateTreeTransitionType::NextSelectableParent:
		return true;
	default:
		return false;
	}
}

static bool RaiseScriptErrorIfTriggerNotOffered(const EStateTreeTransitionTrigger InTrigger)
{
	if (!IsTransitionTriggerOffered(InTrigger))
	{
		UKismetSystemLibrary::RaiseScriptError(FString::Printf(TEXT("'%s' is not a transition trigger."), *UEnum::GetValueAsString(InTrigger)));
		return true;
	}
	return false;
}

static bool RaiseScriptErrorIfTypeNotOffered(const EStateTreeTransitionType InType)
{
	if (!IsTransitionTypeOffered(InType))
	{
		UKismetSystemLibrary::RaiseScriptError(FString::Printf(TEXT("'%s' is not a transition type."), *UEnum::GetValueAsString(InType)));
		return true;
	}
	return false;
}

static bool IsCompletionTrigger(const EStateTreeTransitionTrigger InTrigger)
{
	return EnumHasAnyFlags(InTrigger, EStateTreeTransitionTrigger::OnStateCompleted);
}

static bool RaiseScriptErrorIfCompletionGoesNowhere(const EStateTreeTransitionTrigger InTrigger, const EStateTreeTransitionType InType)
{
	if (InType == EStateTreeTransitionType::None && IsCompletionTrigger(InTrigger))
	{
		UKismetSystemLibrary::RaiseScriptError(FString::Printf(TEXT("A transition on '%s' must go somewhere; type 'EStateTreeTransitionType::None' is only for the other triggers."),
			*UEnum::GetValueAsString(InTrigger)));
		return true;
	}
	return false;
}

static bool RaiseScriptErrorIfTargetRefused(const UStateTreeState& InState, const EStateTreeTransitionType InType, const UStateTreeState* InTargetState)
{
	if (InType == EStateTreeTransitionType::GotoState)
	{
		if (InTargetState == nullptr)
		{
			UKismetSystemLibrary::RaiseScriptError(FString::Printf(TEXT("Pass the target state of the Go To State transition on %s; got None."), *GetScriptErrorName(InState)));
			return true;
		}

		// The editor lists only the states reachable from the subtrees of the tree being edited. A removed state keeps the editor
		// data as its outer, so the outer alone does not tell.
		const UStateTreeEditorData* EditorData = InState.GetTypedOuter<UStateTreeEditorData>();
		const auto IsInTree = [EditorData](const UStateTreeState& State)
			{
				const UStateTreeState* Root = State.GetRootState();
				return State.GetTypedOuter<UStateTreeEditorData>() == EditorData
					&& EditorData->SubTrees.ContainsByPredicate([Root](const TObjectPtr<UStateTreeState>& SubTree) { return SubTree == Root; });
			};

		if (EditorData == nullptr || !IsInTree(InState))
		{
			UKismetSystemLibrary::RaiseScriptError(FString::Printf(TEXT("A Go To State transition needs a state in a State Tree; %s is not in one."), *GetScriptErrorName(InState)));
			return true;
		}

		if (!IsInTree(*InTargetState))
		{
			UKismetSystemLibrary::RaiseScriptError(FString::Printf(TEXT("State '%s' is not in the State Tree of %s."), *InTargetState->GetPath(), *GetScriptErrorName(InState)));
			return true;
		}

		// The picker hides these states, and the compiler refuses a transition to them.
		if (InTargetState->SelectionBehavior == EStateTreeStateSelectionBehavior::None)
		{
			UKismetSystemLibrary::RaiseScriptError(FString::Printf(TEXT("State '%s' cannot be selected (its selection behavior is None), so a transition cannot go to it."),
				*InTargetState->GetPath()));
			return true;
		}
	}
	else if (InTargetState)
	{
		// A target would make the transition a Go To State and drop the type.
		UKismetSystemLibrary::RaiseScriptError(FString::Printf(TEXT("Only a Go To State transition takes a target state; got '%s' with state '%s'."),
			*UEnum::GetValueAsString(InType), *InTargetState->GetPath()));
		return true;
	}
	return false;
}

static bool RaiseScriptErrorIfEventOnOtherTrigger(const EStateTreeTransitionTrigger InTrigger, const FGameplayTag& InEventTag, const UScriptStruct* InEventPayload)
{
	if (InTrigger == EStateTreeTransitionTrigger::OnEvent)
	{
		return false;
	}

	if (InEventTag.IsValid())
	{
		UKismetSystemLibrary::RaiseScriptError(FString::Printf(TEXT("Only an On Event transition takes an event tag; got '%s' with tag '%s'."),
			*UEnum::GetValueAsString(InTrigger), *InEventTag.ToString()));
		return true;
	}

	if (InEventPayload)
	{
		UKismetSystemLibrary::RaiseScriptError(FString::Printf(TEXT("Only an On Event transition takes an event payload struct; got '%s' with struct '%s'."),
			*UEnum::GetValueAsString(InTrigger), *InEventPayload->GetName()));
		return true;
	}
	return false;
}

/** The compiler needs a tag or a payload struct on an On Event transition. */
static bool RaiseScriptErrorIfNoEvent(const UStateTreeState& InState, const FGameplayTag& InEventTag, const UScriptStruct* InEventPayload)
{
	if (!InEventTag.IsValid() && InEventPayload == nullptr)
	{
		UKismetSystemLibrary::RaiseScriptError(FString::Printf(TEXT("Pass the event tag or the payload struct of the On Event transition in %s; got neither."),
			*GetScriptErrorName(InState)));
		return true;
	}
	return false;
}

bool RaiseScriptErrorIfTransitionRefused(const UStateTreeState& InState, const EStateTreeTransitionTrigger InTrigger, const EStateTreeTransitionType InType,
	const UStateTreeState* InTargetState, const FGameplayTag& InEventTag)
{
	if (RaiseScriptErrorIfTriggerNotOffered(InTrigger)
		|| RaiseScriptErrorIfTypeNotOffered(InType)
		|| RaiseScriptErrorIfCompletionGoesNowhere(InTrigger, InType)
		|| RaiseScriptErrorIfTargetRefused(InState, InType, InTargetState)
		|| RaiseScriptErrorIfEventOnOtherTrigger(InTrigger, InEventTag, nullptr))
	{
		return true;
	}

	// The compiler needs a tag or a payload.
	if (!InEventTag.IsValid() && InTrigger == EStateTreeTransitionTrigger::OnEvent)
	{
		UKismetSystemLibrary::RaiseScriptError(FString::Printf(TEXT("Pass the event tag of the On Event transition on %s; got an empty tag."), *GetScriptErrorName(InState)));
		return true;
	}
	return false;
}

bool RaiseScriptErrorIfTransitionTriggerRefused(const UStateTreeState& InState, const FStateTreeTransition& InTransition, const EStateTreeTransitionTrigger InTrigger,
	const FGameplayTag& InEventTag, const UScriptStruct* InEventPayload)
{
	return RaiseScriptErrorIfTriggerNotOffered(InTrigger)
		|| RaiseScriptErrorIfCompletionGoesNowhere(InTrigger, InTransition.State.LinkType)
		|| RaiseScriptErrorIfEventOnOtherTrigger(InTrigger, InEventTag, InEventPayload)
		|| (InTrigger == EStateTreeTransitionTrigger::OnEvent && RaiseScriptErrorIfNoEvent(InState, InEventTag, InEventPayload));
}

bool RaiseScriptErrorIfTransitionTargetRefused(const UStateTreeState& InState, const FStateTreeTransition& InTransition, const EStateTreeTransitionType InType,
	const UStateTreeState* InTargetState)
{
	return RaiseScriptErrorIfTypeNotOffered(InType)
		|| RaiseScriptErrorIfCompletionGoesNowhere(InTransition.Trigger, InType)
		|| RaiseScriptErrorIfTargetRefused(InState, InType, InTargetState);
}

/** The details panel hides priority and delay for the triggers that complete the state. */
static bool RaiseScriptErrorIfCompletionTransition(const UStateTreeState& InState, const FStateTreeTransition& InTransition, const TCHAR* InSetting)
{
	if (IsCompletionTrigger(InTransition.Trigger))
	{
		UKismetSystemLibrary::RaiseScriptError(FString::Printf(TEXT("A transition on '%s' has no %s; set it on a transition with another trigger in %s."),
			*UEnum::GetValueAsString(InTransition.Trigger), InSetting, *GetScriptErrorName(InState)));
		return true;
	}
	return false;
}

bool RaiseScriptErrorIfTransitionPriorityRefused(const UStateTreeState& InState, const FStateTreeTransition& InTransition, const EStateTreeTransitionPriority InPriority)
{
	if (InPriority == EStateTreeTransitionPriority::None)
	{
		UKismetSystemLibrary::RaiseScriptError(FString::Printf(TEXT("'%s' is not a transition priority."), *UEnum::GetValueAsString(InPriority)));
		return true;
	}
	return RaiseScriptErrorIfCompletionTransition(InState, InTransition, TEXT("priority"));
}

bool RaiseScriptErrorIfTransitionDelayRefused(const UStateTreeState& InState, const FStateTreeTransition& InTransition, const float InDuration, const float InRandomVariance)
{
	if (RaiseScriptErrorIfCompletionTransition(InState, InTransition, TEXT("delay")))
	{
		return true;
	}

	// The range is the property's ClampMin/ClampMax metadata, which the details panel clamps to.
	const auto RaiseIfOutOfRange = [](const FName InPropertyName, const TCHAR* InName, const float InValue)
		{
			const FProperty* Property = FStateTreeTransition::StaticStruct()->FindPropertyByName(InPropertyName);
			const float Min = Property && Property->HasMetaData(TEXT("ClampMin")) ? Property->GetFloatMetaData(TEXT("ClampMin")) : TNumericLimits<float>::Lowest();
			const float Max = Property && Property->HasMetaData(TEXT("ClampMax")) ? Property->GetFloatMetaData(TEXT("ClampMax")) : TNumericLimits<float>::Max();
			if (!(InValue >= Min && InValue <= Max))
			{
				UKismetSystemLibrary::RaiseScriptError(FString::Printf(TEXT("The transition delay's %s must be %g to %g seconds; got %g."), InName, Min, Max, InValue));
				return true;
			}
			return false;
		};
	return RaiseIfOutOfRange(GET_MEMBER_NAME_CHECKED(FStateTreeTransition, DelayDuration), TEXT("duration"), InDuration)
		|| RaiseIfOutOfRange(GET_MEMBER_NAME_CHECKED(FStateTreeTransition, DelayRandomVariance), TEXT("random variance"), InRandomVariance);
}

bool RaiseScriptErrorIfTransitionRequiredEventRefused(const UStateTreeState& InState, const FStateTreeTransition& InTransition, const FGameplayTag& InTag,
	const UScriptStruct* InPayloadStruct)
{
	if (InTransition.Trigger != EStateTreeTransitionTrigger::OnEvent)
	{
		UKismetSystemLibrary::RaiseScriptError(FString::Printf(TEXT("Only an On Event transition takes a required event; this transition in %s is on '%s'."),
			*GetScriptErrorName(InState), *UEnum::GetValueAsString(InTransition.Trigger)));
		return true;
	}
	return RaiseScriptErrorIfNoEvent(InState, InTag, InPayloadStruct);
}

/** How script errors name where a transition goes: its target state by path, or its type. */
static FString DescribeTransitionTarget(const UStateTreeEditorData& InEditorData, const FStateTreeTransition& InTransition)
{
	if (InTransition.State.LinkType == EStateTreeTransitionType::GotoState)
	{
		const UStateTreeState* TargetState = InEditorData.GetStateByID(InTransition.State.ID);
		return FString::Printf(TEXT("state '%s'"), TargetState ? *TargetState->GetPath() : *InTransition.State.Name.ToString());
	}
	return FString::Printf(TEXT("'%s'"), *UEnum::GetValueAsString(InTransition.State.LinkType));
}

/**
 * The editor schema that validation leaves InEditorData with: its own when it is of the class the schema registers, else the default of
 * that class, which validation would create or convert it to. Without a schema, validation leaves the editor schema as it is.
 */
static const UStateTreeEditorSchema* FindEditorSchema(const UStateTreeEditorData& InEditorData)
{
	if (InEditorData.Schema == nullptr)
	{
		return InEditorData.EditorSchema;
	}
	UClass* EditorSchemaClass = FStateTreeEditorModule::GetModule().GetEditorSchemaClass(InEditorData.Schema->GetClass()).Get();
	if (InEditorData.EditorSchema && InEditorData.EditorSchema->IsA(EditorSchemaClass))
	{
		return InEditorData.EditorSchema;
	}
	return GetDefault<UStateTreeEditorSchema>(EditorSchemaClass);
}

bool RaiseScriptErrorIfTransitionReactivationRefused(UStateTreeState& InState, const FStateTreeTransition& InTransition)
{
	// The details panel shows the setting only when the editor schema allows it.
	UStateTreeEditorData* EditorData = InState.GetTypedOuter<UStateTreeEditorData>();
	const UStateTreeEditorSchema* EditorSchema = EditorData ? FindEditorSchema(*EditorData) : nullptr;
	const bool bAllowed = EditorSchema
		&& EnumHasAnyFlags(EditorSchema->GetTransitionEditingRules(EditorData), EStateTreeTransitionEditingRules::AllowReactivation);
	if (!bAllowed)
	{
		UKismetSystemLibrary::RaiseScriptError(FString::Printf(TEXT("The editor schema of %s does not allow transitions to set target-state reactivation."),
			EditorData ? *GetScriptErrorName(*EditorData) : *GetScriptErrorName(InState)));
		return true;
	}

	// The visit ensures that each linked state links to a state in the tree.
	TSet<FGuid> StateIDs;
	TArray<const UStateTreeState*> LinkedStates;
	EditorData->VisitHierarchy([&StateIDs, &LinkedStates](UStateTreeState& State, UStateTreeState*)
		{
			StateIDs.Add(State.ID);
			if (State.Type == EStateTreeStateType::Linked)
			{
				LinkedStates.Add(&State);
			}
			return EStateTreeVisitor::Continue;
		});
	for (const UStateTreeState* LinkedState : LinkedStates)
	{
		if (!StateIDs.Contains(LinkedState->LinkedSubtree.ID))
		{
			UKismetSystemLibrary::RaiseScriptError(FString::Printf(TEXT("Linked state '%s' links to no state in %s; link it or change its type before setting target-state reactivation."),
				*LinkedState->GetPath(), *GetScriptErrorName(*EditorData)));
			return true;
		}
	}

	// And lets it be edited only for a target in the nested hierarchy, matched by ID as there.
	bool bTargetIsNested = false;
	VisitNestedHierarchyIncludingLinks(EditorData, InState, [&InTransition, &bTargetIsNested](UStateTreeState& NestedState)
		{
			bTargetIsNested = InTransition.State.ID == NestedState.GetLinkToState().ID;
			return bTargetIsNested ? EStateTreeVisitor::Break : EStateTreeVisitor::Continue;
		});
	if (!bTargetIsNested)
	{
		UKismetSystemLibrary::RaiseScriptError(FString::Printf(TEXT("Target-state reactivation applies only to a transition to %s or to a state it is nested in; this transition goes to %s."),
			*GetScriptErrorName(InState), *DescribeTransitionTarget(*EditorData, InTransition)));
		return true;
	}
	return false;
}

bool RaiseScriptErrorIfStateTypeRefused(const UStateTreeEditorData* InEditorData, const EStateTreeStateType InStateType)
{
	// C++ callers may not check the returned state, so they keep it, and the compiler rejects the type.
	if (FFrame::GetThreadLocalTopStackFrame() == nullptr)
	{
		return false;
	}

	const UStateTreeSchema* Schema = InEditorData ? InEditorData->Schema.Get() : nullptr;
	if (Schema && !Schema->IsStateTypeAllowed(InStateType))
	{
		UKismetSystemLibrary::RaiseScriptError(FString::Printf(TEXT("Schema '%s' does not allow state type '%s'."), *Schema->GetClass()->GetName(), *UEnum::GetValueAsString(InStateType)));
		return true;
	}
	return false;
}

FString GetScriptErrorName(const UStateTreeState& InState)
{
	// The path, because state names need not be unique and a new state is unnamed.
	return FString::Printf(TEXT("state '%s'"), *InState.GetPath());
}

FString GetScriptErrorName(const UStateTreeEditorData& InEditorData)
{
	return FString::Printf(TEXT("State Tree '%s'"), *GetNameSafe(InEditorData.GetTypedOuter<UStateTree>()));
}

int32 FindStateIndexOrRaiseScriptError(const TConstArrayView<TObjectPtr<UStateTreeState>> InStates, const UStateTreeState* InState,
	const TCHAR* InRole, const TCHAR* InVerb, const FString& InOwnerName)
{
	if (InState == nullptr)
	{
		UKismetSystemLibrary::RaiseScriptError(FString::Printf(TEXT("Pass the %s to %s in %s; got None."), InRole, InVerb, *InOwnerName));
		return INDEX_NONE;
	}

	const int32 Index = InStates.IndexOfByKey(InState);
	if (Index == INDEX_NONE)
	{
		UKismetSystemLibrary::RaiseScriptError(FString::Printf(TEXT("State '%s' is not a %s of %s."), *InState->GetPath(), InRole, *InOwnerName));
	}
	return Index;
}

static int32 FindNamedNodeIndexOrRaiseScriptError(const TConstArrayView<FStateTreeEditorNode> InNodes, const FGuid& InNodeID, const TCHAR* InKindName, const FString& InOwnerName)
{
	const int32 Index = InNodes.IndexOfByPredicate([&InNodeID](const FStateTreeEditorNode& Node)
		{
			return Node.ID == InNodeID;
		});
	if (Index == INDEX_NONE)
	{
		UKismetSystemLibrary::RaiseScriptError(FString::Printf(TEXT("No %s with ID '%s' in %s."), InKindName, *InNodeID.ToString(), *InOwnerName));
	}
	return Index;
}

int32 FindNodeIndexOrRaiseScriptError(const TConstArrayView<FStateTreeEditorNode> InNodes, const FGuid& InNodeID,
	const EStateTreeBindableStructSource InKind, const FString& InOwnerName)
{
	return FindNamedNodeIndexOrRaiseScriptError(InNodes, InNodeID, GetNodeKindName(InKind), InOwnerName);
}

int32 FindTransitionConditionIndexOrRaiseScriptError(const TConstArrayView<FStateTreeEditorNode> InConditions, const FGuid& InConditionID, const FString& InOwnerName)
{
	return FindNamedNodeIndexOrRaiseScriptError(InConditions, InConditionID, TransitionConditionKindName, InOwnerName);
}

int32 FindTransitionIndexOrRaiseScriptError(const TConstArrayView<FStateTreeTransition> InTransitions, const FGuid& InTransitionID, const FString& InOwnerName)
{
	const int32 Index = InTransitions.IndexOfByPredicate([&InTransitionID](const FStateTreeTransition& Transition)
		{
			return Transition.ID == InTransitionID;
		});
	if (Index == INDEX_NONE)
	{
		UKismetSystemLibrary::RaiseScriptError(FString::Printf(TEXT("No transition with ID '%s' in %s."), *InTransitionID.ToString(), *InOwnerName));
	}
	return Index;
}

bool RaiseScriptErrorIfMoveIndexInvalid(const int32 InIndex, const int32 InCount, const TCHAR* InItems, const FString& InOwnerName)
{
	if (InIndex < 0 || InIndex >= InCount)
	{
		UKismetSystemLibrary::RaiseScriptError(FString::Printf(TEXT("Index %d is out of range for the %s of %s (count %d)."), InIndex, InItems, *InOwnerName, InCount));
		return true;
	}
	return false;
}

}
