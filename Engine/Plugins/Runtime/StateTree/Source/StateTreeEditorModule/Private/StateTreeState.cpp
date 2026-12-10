// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "StateTreeState.h"
#include "StateTree.h"
#include "StateTreeEditingSubsystem.h"
#include "StateTreeEditorData.h"
#include "StateTreeConditionBase.h"
#include "StateTreeConsiderationBase.h"
#include "StateTreeTaskBase.h"
#include "StateTreeDelegates.h"
#include "StateTreeNodeRulesPrivate.h"
#include "StateTreePropertyBindings.h"
#include "StateTreePropertyHelpers.h"
#include "StateTreeViewModel.h"

#include "Blueprint/StateTreeConditionBlueprintBase.h"
#include "Blueprint/StateTreeConsiderationBlueprintBase.h"
#include "Blueprint/StateTreeTaskBlueprintBase.h"

#include "Customizations/StateTreeEditorNodeUtils.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(StateTreeState)

#define LOCTEXT_NAMESPACE "StateTreeState"

namespace UE::StateTree::Editor
{
	bool bCopyParameterBindingsOnTickByDefault = false;
	FAutoConsoleVariableRef CVarTickParameterBindingsByDefault(
		TEXT("StateTree.Editor.TickParameterBindingsByDefault"),
		bCopyParameterBindingsOnTickByDefault,
		TEXT("Default value for 'Tick Parameter Bindings' on newly created states.")
	);
}

//////////////////////////////////////////////////////////////////////////
// FStateTreeStateParameters

void FStateTreeStateParameters::RemoveUnusedOverrides()
{
	// Remove overrides that do not exists anymore
	if (!PropertyOverrides.IsEmpty())
	{
		if (const UPropertyBag* Bag = Parameters.GetPropertyBagStruct())
		{
			for (TArray<FGuid>::TIterator It = PropertyOverrides.CreateIterator(); It; ++It)
			{
				if (!Bag->FindPropertyDescByID(*It))
				{
					It.RemoveCurrentSwap();
				}
			}
		}
	}
}

//////////////////////////////////////////////////////////////////////////
// FStateTreeTransition

FStateTreeTransition::FStateTreeTransition(const EStateTreeTransitionTrigger InTrigger, const EStateTreeTransitionType InType, const UStateTreeState* InState)
	: Trigger(InTrigger)
{
	State = InState ? InState->GetLinkToState() : FStateTreeStateLink(InType);
}

FStateTreeTransition::FStateTreeTransition(const EStateTreeTransitionTrigger InTrigger, const FGameplayTag InEventTag, const EStateTreeTransitionType InType, const UStateTreeState* InState)
	: Trigger(InTrigger)
	, RequiredEvent{InEventTag}
{
	State = InState ? InState->GetLinkToState() : FStateTreeStateLink(InType);
}

void FStateTreeTransition::PostSerialize(const FArchive& Ar)
{
#if WITH_EDITORONLY_DATA
PRAGMA_DISABLE_DEPRECATION_WARNINGS
	if (EventTag_DEPRECATED.IsValid())
	{
		RequiredEvent.Tag = EventTag_DEPRECATED;
		EventTag_DEPRECATED = FGameplayTag();
	}
PRAGMA_ENABLE_DEPRECATION_WARNINGS
#endif // WITH_EDITORONLY_DATA
}

//////////////////////////////////////////////////////////////////////////
// UStateTreeState

UStateTreeState::UStateTreeState(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
	if(!IsTemplate())
	{
		ID = FGuid::NewGuid();
		Parameters.ID = FGuid::NewGuid();
		bCopyParameterBindingsOnTick = UE::StateTree::Editor::bCopyParameterBindingsOnTickByDefault;
	}
}

UStateTreeState::~UStateTreeState()
{
	UE::StateTree::Delegates::OnPostCompile.Remove(PostCompileHandle);
}

void UStateTreeState::PostInitProperties()
{
	Super::PostInitProperties();

	// Async load should not be registered; it should only be registered in PostLoad.
	//A newly created object in the editor should register now because it’s not loaded, and PostLoad won’t get called.
	if (!HasAnyFlags(RF_NeedPostLoad | RF_ClassDefaultObject))
	{
		PostCompileHandle = UE::StateTree::Delegates::OnPostCompile.AddUObject(this, &UStateTreeState::OnTreeCompiled);
	}
}

void UStateTreeState::OnTreeCompiled(const UStateTree& StateTree)
{
	if (&StateTree == LinkedAsset)
	{
		UpdateParametersFromLinkedSubtree();
	}
}

void UStateTreeState::PreEditChange(FEditPropertyChain& PropertyAboutToChange)
{
	Super::PreEditChange(PropertyAboutToChange);

	const FStateTreeEditPropertyPath PropertyChainPath(PropertyAboutToChange);

	static const FStateTreeEditPropertyPath StateTypePath(UStateTreeState::StaticClass(), TEXT("Type"));
	static const FStateTreeEditPropertyPath StateTransitionsPath(UStateTreeState::StaticClass(), TEXT("Transitions"));

	if (PropertyChainPath.IsPathExact(StateTypePath))
	{
		// If transitioning from linked state, reset the parameters
		if (Type == EStateTreeStateType::Linked
			|| Type == EStateTreeStateType::LinkedAsset)
		{
			Parameters.ResetParametersAndOverrides();
		}
	}

	if (PropertyChainPath.IsPathExact(StateTransitionsPath))
	{
		// Copy Transitions so we can do diff compares later
		PreEditTransitions = Transitions;
	}
}

void UStateTreeState::PostEditChangeChainProperty(FPropertyChangedChainEvent& PropertyChangedEvent)
{
	Super::PostEditChangeChainProperty(PropertyChangedEvent);

	const FStateTreeEditPropertyPath ChangePropertyPath(PropertyChangedEvent);

	static const FStateTreeEditPropertyPath StateNamePath(UStateTreeState::StaticClass(), TEXT("Name"));
	static const FStateTreeEditPropertyPath StateTypePath(UStateTreeState::StaticClass(), TEXT("Type"));
	static const FStateTreeEditPropertyPath SelectionBehaviorPath(UStateTreeState::StaticClass(), TEXT("SelectionBehavior"));
	static const FStateTreeEditPropertyPath StateLinkedSubtreePath(UStateTreeState::StaticClass(), TEXT("LinkedSubtree"));
	static const FStateTreeEditPropertyPath StateLinkedAssetPath(UStateTreeState::StaticClass(), TEXT("LinkedAsset"));
	static const FStateTreeEditPropertyPath StateParametersPath(UStateTreeState::StaticClass(), TEXT("Parameters"));
	static const FStateTreeEditPropertyPath StateTasksPath(UStateTreeState::StaticClass(), TEXT("Tasks"));
	static const FStateTreeEditPropertyPath StateEnterConditionsPath(UStateTreeState::StaticClass(), TEXT("EnterConditions"));
	static const FStateTreeEditPropertyPath StateConsiderationsPath(UStateTreeState::StaticClass(), TEXT("Considerations"));
	static const FStateTreeEditPropertyPath StateTransitionsPath(UStateTreeState::StaticClass(), TEXT("Transitions"));
	static const FStateTreeEditPropertyPath StateTransitionsConditionsPath(UStateTreeState::StaticClass(), TEXT("Transitions.Conditions"));
	static const FStateTreeEditPropertyPath StateTransitionsIDPath(UStateTreeState::StaticClass(), TEXT("Transitions.ID"));

	UStateTree* StateTree = GetTypedOuter<UStateTree>();
	ensure(StateTree);

	TSharedPtr<FStateTreeViewModel> StateTreeViewModel = nullptr;
	if (UStateTreeEditorData* TreeData = GetTypedOuter<UStateTreeEditorData>())
	{
		if (UStateTreeEditingSubsystem* StateTreeEditingSubsystem = TreeData ? GEditor->GetEditorSubsystem<UStateTreeEditingSubsystem>() : nullptr)
		{
			// Only find, don't create a view model if it doesn't exist
			StateTreeViewModel = StateTreeEditingSubsystem->FindViewModel(TreeData->GetOuterUStateTree());
		}
	}

	// Broadcast name changes so that the UI can update.
	if (ChangePropertyPath.IsPathExact(StateNamePath))
	{
		if (StateTree)
		{
			UE::StateTree::Delegates::OnIdentifierChanged.Broadcast(*StateTree);
		}
	}

	if (ChangePropertyPath.IsPathExact(SelectionBehaviorPath))
	{
		// Broadcast selection type changes so that the UI can update.
		if (StateTree)
		{
			UE::StateTree::Delegates::OnIdentifierChanged.Broadcast(*StateTree);
		}
	}
	
	if (ChangePropertyPath.IsPathExact(StateTypePath))
	{
		if (Type == EStateTreeStateType::Group)
		{
			// Group should not have tasks.
			Tasks.Reset();
		}

		const bool bHasPredefinedSelectionBehavior = Type == EStateTreeStateType::Linked || Type == EStateTreeStateType::LinkedAsset;
		if (bHasPredefinedSelectionBehavior)
		{
			// Reset Selection Behavior back to Try Enter State for group and linked types
			SelectionBehavior = EStateTreeStateSelectionBehavior::TryEnterState;
			// Remove any tasks when they are not used.
			Tasks.Reset();
		}

		// If transitioning from linked state, reset the linked state.
		if (Type != EStateTreeStateType::Linked)
		{
			LinkedSubtree = FStateTreeStateLink();
		}
		if (Type != EStateTreeStateType::LinkedAsset)
		{
			LinkedAsset = nullptr;
		}

		if (Type == EStateTreeStateType::Linked
			|| Type == EStateTreeStateType::LinkedAsset)
		{
			// Linked parameter layout is fixed, and copied from the linked target state.
			Parameters.bFixedLayout = true;
			UpdateParametersFromLinkedSubtree();
		}
		else
		{
			// Other layouts can be edited
			Parameters.bFixedLayout = false;
		}
	}

	// When switching to new state, update the parameters.
	if (ChangePropertyPath.IsPathExact(StateLinkedSubtreePath))
	{
		if (Type == EStateTreeStateType::Linked)
		{
			UpdateParametersFromLinkedSubtree();
		}
	}
	
	if (ChangePropertyPath.IsPathExact(StateLinkedAssetPath))
	{
		if (Type == EStateTreeStateType::LinkedAsset)
		{
			UpdateParametersFromLinkedSubtree();
		}
	}

	// Broadcast subtree parameter layout edits so that the linked states can adapt, and bindings can update.
	if (ChangePropertyPath.IsPathExact(StateParametersPath))
	{
		if (StateTree)
		{
			UE::StateTree::Delegates::OnStateParametersChanged.Broadcast(*StateTree, ID);
		}
	}

	if (ChangePropertyPath.ContainsPath(StateTransitionsPath))
	{
		const int32 TransitionsIndex = ChangePropertyPath.GetPropertyArrayIndex(StateTransitionsPath);
		if (Transitions.IsValidIndex(TransitionsIndex))
		{
			FStateTreeTransition& Transition = Transitions[TransitionsIndex];

			// Reset delay on completion transitions
			if (EnumHasAnyFlags(Transition.Trigger, EStateTreeTransitionTrigger::OnStateCompleted))
			{
				Transition.bDelayTransition = false;
			}

			// Let ViewModel know the transition was modified
			if (StateTreeViewModel)
			{
				StateTreeViewModel->GetTransitionViewModel().HandleOnTransitionModified(this, Transition.ID);
			}
		}
	}

	// Test exact path for array modifications
	if (ChangePropertyPath.IsPathExact(StateTransitionsPath))
	{
		if (PropertyChangedEvent.ChangeType == EPropertyChangeType::ArrayAdd)
		{
			const int32 TransitionsIndex = ChangePropertyPath.GetPropertyArrayIndex(StateTransitionsPath);
			if (Transitions.IsValidIndex(TransitionsIndex))
			{
				FStateTreeTransition& Transition = Transitions[TransitionsIndex];

				// Only reset Trigger and State to defaults if no explicit state was pre-set.
				if (!Transition.State.ID.IsValid())
				{
					ensureMsgf(Transition.Trigger == EStateTreeTransitionTrigger::OnStateCompleted
						, TEXT("Set transition trigger but did not set target state. Trigger will be overwritten."));

					Transition.Trigger = EStateTreeTransitionTrigger::OnStateCompleted;
					const UStateTreeState* RootState = GetRootState();
					Transition.State = RootState->GetLinkToState();
				}
				Transition.ID = FGuid::NewGuid();

				// Notify Transtions ViewModel of new transtion
				if (StateTreeViewModel)
				{
					StateTreeViewModel->GetTransitionViewModel().HandleOnTransitionsAdded(this, { Transition.ID });
				}
			}
		}
		else if (PropertyChangedEvent.ChangeType == EPropertyChangeType::ArrayRemove || PropertyChangedEvent.ChangeType == EPropertyChangeType::ArrayClear)
		{
			TSet<FGuid> RemovedTransitions;
			RemovedTransitions.Reserve(PreEditTransitions.Num());

			for (const FStateTreeTransition& PreEditTransition : PreEditTransitions)
			{
				if (!Transitions.Contains(PreEditTransition))
				{
					RemovedTransitions.Add(PreEditTransition.ID);
				}
			}

			// Notify Transtions ViewModel of removed transtions
			if (StateTreeViewModel)
			{
				StateTreeViewModel->GetTransitionViewModel().HandleOnTransitionsRemoved(this, RemovedTransitions);
			}
		}
		else if (PropertyChangedEvent.ChangeType == EPropertyChangeType::ArrayMove)
		{
			TSet<FGuid> MovedTransitions;
			MovedTransitions.Reserve(PreEditTransitions.Num());

			if (ensure(PreEditTransitions.Num() == Transitions.Num()))
			{
				for (int32 Index = 0; Index < PreEditTransitions.Num(); Index++)
				{
					if (PreEditTransitions[Index].ID != Transitions[Index].ID)
					{
						MovedTransitions.Add(PreEditTransitions[Index].ID);
					}
				}
			}

			// Notify Transtions ViewModel of removed transtions
			if (StateTreeViewModel)
			{
				StateTreeViewModel->GetTransitionViewModel().HandleOnTransitionsMoved(this, MovedTransitions);
			}
		}

		// Always reset temp captured old transitions
		PreEditTransitions.Reset();
	}

	if (StateTree)
	{
		UStateTreeEditingSubsystem::MarkAsModified(StateTree);
	}

	if (UStateTreeEditorData* TreeData = GetTypedOuter<UStateTreeEditorData>())
	{
		UE::StateTree::PropertyHelpers::DispatchPostEditToNodes(*this, PropertyChangedEvent, *TreeData);
	}
}

void UStateTreeState::PostLoad()
{
	Super::PostLoad();

	// Make sure state has transactional flags to make it work with undo (to fix a bug where root states were created without this flag).
	if (!HasAnyFlags(RF_Transactional))
	{
		SetFlags(RF_Transactional);
	}

	if (!PostCompileHandle.IsValid() && !HasAnyFlags(RF_ClassDefaultObject))
	{
		PostCompileHandle = UE::StateTree::Delegates::OnPostCompile.AddUObject(this, &UStateTreeState::OnTreeCompiled);
	}

#if WITH_EDITORONLY_DATA
PRAGMA_DISABLE_DEPRECATION_WARNINGS
	const int32 CurrentStateTreeCustomVersion = GetLinkerCustomVersion(FStateTreeCustomVersion::GUID);
	constexpr int32 AddedTransitionIdsVersion = FStateTreeCustomVersion::AddedTransitionIds;
	constexpr int32 OverridableStateParametersVersion = FStateTreeCustomVersion::OverridableStateParameters;
	constexpr int32 AddedCheckingParentsPrerequisitesVersion = FStateTreeCustomVersion::AddedCheckingParentsPrerequisites;
	constexpr int32 TickParameterBindingsVersion = FStateTreeCustomVersion::TickParameterBindings;
PRAGMA_ENABLE_DEPRECATION_WARNINGS

	if (CurrentStateTreeCustomVersion < AddedTransitionIdsVersion)
	{
		// Make guids for transitions. These need to be deterministic when upgrading because of cooking.
		for (int32 Index = 0; Index < Transitions.Num(); Index++)
		{
			FStateTreeTransition& Transition = Transitions[Index];
			Transition.ID = FGuid::NewDeterministicGuid(GetPathName(), Index);
		}
	}

	if (CurrentStateTreeCustomVersion < OverridableStateParametersVersion)
	{
		// In earlier versions, all parameters were overwritten.
		if (const UPropertyBag* Bag = Parameters.Parameters.GetPropertyBagStruct())
		{
			for (const FPropertyBagPropertyDesc& Desc : Bag->GetPropertyDescs())
			{
				Parameters.PropertyOverrides.Add(Desc.ID);
			}
		}
	}

	if (CurrentStateTreeCustomVersion < AddedCheckingParentsPrerequisitesVersion)
	{
		bCheckPrerequisitesWhenActivatingChildDirectly = false;
	}

	if (CurrentStateTreeCustomVersion < TickParameterBindingsVersion)
	{
		// For backward compatibility: Linked and LinkedAsset states always ticked parameter bindings before this option was added.
		bCopyParameterBindingsOnTick = (Type == EStateTreeStateType::Linked || Type == EStateTreeStateType::LinkedAsset);
	}

#endif // WITH_EDITORONLY_DATA

#if WITH_EDITOR
	for (FStateTreeEditorNode& EnterConditionEditorNode : EnterConditions)
	{
		if (FStateTreeNodeBase* ConditionNode = EnterConditionEditorNode.GetNode().GetPtr<FStateTreeNodeBase>())
		{
			UE::StateTreeEditor::EditorNodeUtils::ConditionalUpdateNodeInstanceData(EnterConditionEditorNode, *this);
			ConditionNode->PostLoad(EnterConditionEditorNode.GetInstance());
		}
	}

	for (FStateTreeEditorNode& ConsiderationEditorNode : Considerations)
	{
		if (FStateTreeNodeBase* ConsiderationNode = ConsiderationEditorNode.GetNode().GetPtr<FStateTreeNodeBase>())
		{
			UE::StateTreeEditor::EditorNodeUtils::ConditionalUpdateNodeInstanceData(ConsiderationEditorNode, *this);
			ConsiderationNode->PostLoad(ConsiderationEditorNode.GetInstance());
		}
	}

	for (FStateTreeEditorNode& TaskEditorNode : Tasks)
	{
		if (FStateTreeNodeBase* TaskNode = TaskEditorNode.GetNode().GetPtr<FStateTreeNodeBase>())
		{
			UE::StateTreeEditor::EditorNodeUtils::ConditionalUpdateNodeInstanceData(TaskEditorNode, *this);
			TaskNode->PostLoad(TaskEditorNode.GetInstance());
		}
	}

	if (FStateTreeNodeBase* SingleTaskNode = SingleTask.GetNode().GetPtr<FStateTreeNodeBase>())
	{
		UE::StateTreeEditor::EditorNodeUtils::ConditionalUpdateNodeInstanceData(SingleTask, *this);
		SingleTaskNode->PostLoad(SingleTask.GetInstance());
	}

	for (FStateTreeTransition& Transition : Transitions)
	{
		for (FStateTreeEditorNode& TransitionConditionEditorNode : Transition.Conditions)
		{
			if (FStateTreeNodeBase* ConditionNode = TransitionConditionEditorNode.GetNode().GetPtr<FStateTreeNodeBase>())
			{
				UE::StateTreeEditor::EditorNodeUtils::ConditionalUpdateNodeInstanceData(TransitionConditionEditorNode, *this);
				ConditionNode->PostLoad(TransitionConditionEditorNode.GetInstance());
			}
		}
	}
#endif // WITH_EDITOR
}

void UStateTreeState::UpdateParametersFromLinkedSubtree()
{
	if (const FInstancedPropertyBag* DefaultParameters = GetDefaultParameters())
	{
		Parameters.Parameters.MigrateToNewBagInstanceWithOverrides(*DefaultParameters, Parameters.PropertyOverrides);
		Parameters.RemoveUnusedOverrides();
	}
	else
	{
		Parameters.ResetParametersAndOverrides();
	}
}

void UStateTreeState::SetParametersPropertyOverridden(const FGuid PropertyID, const bool bIsOverridden)
{
	if (bIsOverridden)
	{
		Parameters.PropertyOverrides.AddUnique(PropertyID);
	}
	else
	{
		Parameters.PropertyOverrides.Remove(PropertyID);
		UpdateParametersFromLinkedSubtree();

		// Remove binding when override is removed.
		if (UStateTreeEditorData* EditorData = GetTypedOuter<UStateTreeEditorData>())
		{
			if (FStateTreeEditorPropertyBindings* Bindings = EditorData->GetPropertyEditorBindings())
			{
				if (const UPropertyBag* ParametersBag = Parameters.Parameters.GetPropertyBagStruct())
				{
					if (const FPropertyBagPropertyDesc* Desc = ParametersBag->FindPropertyDescByID(PropertyID))
					{
						check(Desc->CachedProperty);

						EditorData->Modify();

						FPropertyBindingPath Path(Parameters.ID, Desc->CachedProperty->GetFName());
						Bindings->RemoveBindings(Path);
					}
				}
			}
		}
	}
}

const FInstancedPropertyBag* UStateTreeState::GetDefaultParameters() const
{
	if (Type == EStateTreeStateType::Linked)
	{
		if (const UStateTreeEditorData* TreeData = GetTypedOuter<UStateTreeEditorData>())
		{
			if (const UStateTreeState* LinkTargetState = TreeData->GetStateByID(LinkedSubtree.ID))
			{
				return &LinkTargetState->Parameters.Parameters;
			}
		}
	}
	else if (Type == EStateTreeStateType::LinkedAsset)
	{
		if (LinkedAsset)
		{
			return &LinkedAsset->GetDefaultParameters();
		}
	}

	return nullptr;
}

const UStateTreeState* UStateTreeState::GetRootState() const
{
	const UStateTreeState* RootState = this;
	while (RootState->Parent != nullptr)
	{
		RootState = RootState->Parent;
	}
	return RootState;
}

UStateTreeState* UStateTreeState::GetNextSiblingState() const
{
	if (!Parent)
	{
		return nullptr;
	}
	for (int32 ChildIdx = 0; ChildIdx < Parent->Children.Num(); ChildIdx++)
	{
		if (Parent->Children[ChildIdx] == this)
		{
			const int NextIdx = ChildIdx + 1;

			// Select the next enabled sibling
			if (NextIdx < Parent->Children.Num() && Parent->Children[NextIdx]->bEnabled)
			{
				return Parent->Children[NextIdx];
			}
			break;
		}
	}
	return nullptr;
}

UStateTreeState* UStateTreeState::GetNextSelectableSiblingState() const
{
	if (!Parent)
	{
		return nullptr;
	}

	const int32 StartChildIndex = Parent->Children.IndexOfByKey(this);
	if (StartChildIndex == INDEX_NONE)
	{
		return nullptr;
	}
	
	for (int32 ChildIdx = StartChildIndex + 1; ChildIdx < Parent->Children.Num(); ChildIdx++)
	{
		// Select the next enabled and selectable sibling
		UStateTreeState* State = Parent->Children[ChildIdx];
		if (State->SelectionBehavior != EStateTreeStateSelectionBehavior::None
			&& State->bEnabled)
		{
			return State;
		}
	}
	
	return nullptr;
}

FString UStateTreeState::GetPath() const
{
	TArray<const UStateTreeState*, TInlineAllocator<8>> States;
	for (const UStateTreeState* CurrState = this; CurrState; CurrState = CurrState->Parent)
	{
		States.Add(CurrState);
	}
	Algo::Reverse(States);
	
	TStringBuilder<256> Result;
	for (const UStateTreeState* CurrState : States)
	{
		if (Result.Len() > 0)
		{
			Result.Append(TEXT("/"));
		}
		Result.Append(CurrState->Name.ToString());
	}

	return FString(Result);
}

FStateTreeStateLink UStateTreeState::GetLinkToState() const
{
	FStateTreeStateLink Link(EStateTreeTransitionType::GotoState);
	Link.Name = Name;
	Link.ID = ID;
	return Link;
}

TSubclassOf<UStateTreeSchema> UStateTreeState::GetSchema() const
{
	if (const UStateTreeEditorData* EditorData = GetTypedOuter<UStateTreeEditorData>())
	{
		if (EditorData->Schema)
		{
			return EditorData->Schema->GetClass();
		}
	}
	return nullptr;
}

void UStateTreeState::SetLinkedState(FStateTreeStateLink InStateLink)
{
	check(Type == EStateTreeStateType::Linked);
	LinkedSubtree = InStateLink;

	Tasks.Reset();
	LinkedAsset = nullptr;
	Parameters.bFixedLayout = true;
	UpdateParametersFromLinkedSubtree();
	SelectionBehavior = EStateTreeStateSelectionBehavior::TryEnterState;
}

void UStateTreeState::SetLinkedStateAsset(UStateTree* InLinkedAsset)
{
	check(Type == EStateTreeStateType::LinkedAsset);
	LinkedAsset = InLinkedAsset;

	Tasks.Reset();
	LinkedSubtree = FStateTreeStateLink();
	Parameters.bFixedLayout = true;
	UpdateParametersFromLinkedSubtree();
	SelectionBehavior = EStateTreeStateSelectionBehavior::TryEnterState;
}

UStateTreeState& UStateTreeState::AddChildState(const FName ChildName, const EStateTreeStateType StateType)
{
	UStateTreeEditorData* EditorData = GetTypedOuter<UStateTreeEditorData>();
	UObject* Outer = EditorData ? static_cast<UObject*>(EditorData) : static_cast<UObject*>(this);

	UStateTreeState* ChildState = NewObject<UStateTreeState>(Outer, FName(), RF_Transactional);
	check(ChildState);
	ChildState->Name = ChildName;
	ChildState->Parent = this;
	ChildState->Type = StateType;
	ChildState->ColorRef = ColorRef;
	Children.Add(ChildState);
	return *ChildState;
}

UStateTreeState* UStateTreeState::K2_AddChildState(FName ChildName, EStateTreeStateType StateType)
{
	if (UE::StateTree::Editor::Private::RaiseScriptErrorIfStateTypeRefused(GetTypedOuter<UStateTreeEditorData>(), StateType))
	{
		return nullptr;
	}

	Modify();
	return &AddChildState(ChildName, StateType);
}

bool UStateTreeState::K2_MoveChildState(UStateTreeState* ChildState, int32 Index)
{
	using namespace UE::StateTree::Editor::Private;
	const int32 CurrentIndex = FindStateIndexOrRaiseScriptError(Children, ChildState, TEXT("child state"), TEXT("move"), GetScriptErrorName(*this));
	if (CurrentIndex == INDEX_NONE
		|| RaiseScriptErrorIfMoveIndexInvalid(Index, Children.Num(), TEXT("child states"), GetScriptErrorName(*this))
		|| CurrentIndex == Index)
	{
		return false;
	}

	Modify();
	Children.RemoveAt(CurrentIndex);
	Children.Insert(ChildState, FMath::Clamp(Index, 0, Children.Num()));
	return true;
}

namespace UE::StateTree::Editor::Private
{
	/**
	 * As when the editor deletes a node: drops the bindings left without a source or target, recorded so an undo restores
	 * them with what was removed. Otherwise a later validation drops them outside the caller's transaction.
	 */
	static void RemoveBindingsIntoRemoved(const UStateTreeState& InState)
	{
		if (UStateTreeEditorData* EditorData = InState.GetTypedOuter<UStateTreeEditorData>())
		{
			EditorData->Modify();
			EditorData->RemoveInvalidBindings();
		}
	}

	static TSharedPtr<FStateTreeViewModel> FindViewModel(const UStateTreeState& InState)
	{
		const UStateTree* StateTree = InState.GetTypedOuter<UStateTree>();
		UStateTreeEditingSubsystem* EditingSubsystem = (StateTree && GEditor) ? GEditor->GetEditorSubsystem<UStateTreeEditingSubsystem>() : nullptr;
		return EditingSubsystem ? EditingSubsystem->FindViewModel(StateTree) : nullptr;
	}

	/**
	 * Runs InEdit on InState's transitions as the editor's own edits do: in a transaction, between PreEditChange and
	 * PostEditChangeChainProperty, so the asset is marked modified and an open editor's view models are notified.
	 * InArrayIndex is the edited transition, or INDEX_NONE when PostEditChange must not treat one transition as edited.
	 */
	static void EditTransitions(UStateTreeState& InState, const FText& InDescription, const int32 InArrayIndex, const EPropertyChangeType::Type InChangeType,
		TFunctionRef<void()> InEdit)
	{
		// PostEditChangeChainProperty reaches the editing subsystem through GEditor without checking it.
		UStateTreeEditorData* EditorData = InState.GetTypedOuter<UStateTreeEditorData>();
		if (EditorData == nullptr || GEditor == nullptr)
		{
			InState.Modify();
			InEdit();
			if (UStateTree* StateTree = InState.GetTypedOuter<UStateTree>())
			{
				UStateTreeEditingSubsystem::MarkAsModified(StateTree);
			}
			return;
		}

		UE::StateTree::PropertyHelpers::ModifyStateInPreAndPostEdit(InDescription, &InState, EditorData, TEXT("Transitions"),
			[&InEdit](TNotNull<UStateTreeState*> OwnerState, TNotNull<UStateTreeEditorData*>, const FStateTreeEditPropertyPath&)
			{
				OwnerState->Modify();
				InEdit();
			},
			InArrayIndex, InChangeType);

		// The state rows of the tree view, which summarize the transitions, refresh on the first, as after an edit in the details
		// panel. The editor mode rebuilds an open details panel on the second, as after the view model's own node edits.
		if (const TSharedPtr<FStateTreeViewModel> ViewModel = FindViewModel(InState))
		{
			const FPropertyChangedEvent ChangedEvent(FindFProperty<FProperty>(UStateTreeState::StaticClass(), GET_MEMBER_NAME_CHECKED(UStateTreeState, Transitions)), InChangeType);
			ViewModel->NotifyStatesChangedExternally({ &InState }, ChangedEvent);
			ViewModel->GetOnStateNodesChanged().Broadcast(&InState);
		}
	}

	/**
	 * Edits a setting of the transition with InTransitionID on InState with EditTransitions, unless the transition is missing, InIsRefused
	 * raises a script error, or the edit would change nothing, which then neither opens a transaction nor marks the tree modified.
	 */
	static void EditTransitionSetting(UStateTreeState& InState, const FGuid& InTransitionID, const FText& InDescription,
		TFunctionRef<bool(const FStateTreeTransition&)> InIsRefused, TFunctionRef<void(FStateTreeTransition&)> InEdit)
	{
		const int32 TransitionIndex = FindTransitionIndexOrRaiseScriptError(InState.Transitions, InTransitionID, GetScriptErrorName(InState));
		if (TransitionIndex == INDEX_NONE || InIsRefused(InState.Transitions[TransitionIndex]))
		{
			return;
		}

		FStateTreeTransition EditedCopy = InState.Transitions[TransitionIndex];
		InEdit(EditedCopy);
		if (FStateTreeTransition::StaticStruct()->CompareScriptStruct(&EditedCopy, &InState.Transitions[TransitionIndex], PPF_None))
		{
			return;
		}

		const UScriptStruct* PreviousPayloadStruct = InState.Transitions[TransitionIndex].RequiredEvent.PayloadStruct;
		EditTransitions(InState, InDescription, TransitionIndex, EPropertyChangeType::ValueSet,
			[&InState, TransitionIndex, &InEdit, PreviousPayloadStruct]()
			{
				FStateTreeTransition& EditedTransition = InState.Transitions[TransitionIndex];
				InEdit(EditedTransition);
				// Bindings from the replaced payload struct no longer resolve, and a later validation could drop them outside this transaction.
				if (EditedTransition.RequiredEvent.PayloadStruct != PreviousPayloadStruct)
				{
					RemoveBindingsIntoRemoved(InState);
				}
			});
	}
}

bool UStateTreeState::K2_RemoveChildState(UStateTreeState* ChildState)
{
	using namespace UE::StateTree::Editor::Private;
	const int32 Index = FindStateIndexOrRaiseScriptError(Children, ChildState, TEXT("child state"), TEXT("remove"), GetScriptErrorName(*this));
	if (Index == INDEX_NONE)
	{
		return false;
	}

	Modify();
	ChildState->Modify();
	Children.RemoveAt(Index);
	ChildState->Parent = nullptr;
	RemoveBindingsIntoRemoved(*this);
	return true;
}

FStateTreeTransition& UStateTreeState::AddTransition(const EStateTreeTransitionTrigger InTrigger, const EStateTreeTransitionType InType, const UStateTreeState* InState)
{
	FStateTreeTransition& Transition = Transitions.Emplace_GetRef(InTrigger, InType, InState);
	AddTransitionImpl(Transition);
	return Transition;
}

FStateTreeTransition& UStateTreeState::AddTransition(const EStateTreeTransitionTrigger InTrigger, const FGameplayTag InEventTag, const EStateTreeTransitionType InType, const UStateTreeState* InState)
{
	FStateTreeTransition& Transition = Transitions.Emplace_GetRef(InTrigger, InEventTag, InType, InState);
	AddTransitionImpl(Transition);
	return Transition;
}

void UStateTreeState::AddTransitionImpl(FStateTreeTransition& Transition)
{
	Transition.ID = FGuid::NewGuid();
}

FGuid UStateTreeState::K2_AddTransition(const EStateTreeTransitionTrigger Trigger, const EStateTreeTransitionType TransitionType, UStateTreeState* TargetState, const FGameplayTag EventTag)
{
	using namespace UE::StateTree::Editor::Private;
	if (RaiseScriptErrorIfTransitionRefused(*this, Trigger, TransitionType, TargetState, EventTag))
	{
		return FGuid();
	}

	// PostEditChange treats an added transition at a known index as the add button's default and rewrites a transition with
	// no target state to On State Completed. The index is withheld to keep what the caller asked for, so the add is
	// announced to the view model here instead.
	FGuid NewTransition;
	EditTransitions(*this, LOCTEXT("AddTransitionTransaction", "Add Transition"), INDEX_NONE, EPropertyChangeType::ArrayAdd,
		[this, Trigger, EventTag, TransitionType, TargetState, &NewTransition]()
		{
			NewTransition = AddTransition(Trigger, EventTag, TransitionType, TargetState).ID;
		});
	if (const TSharedPtr<FStateTreeViewModel> ViewModel = FindViewModel(*this))
	{
		ViewModel->GetTransitionViewModel().HandleOnTransitionsAdded(this, { NewTransition });
	}
	return NewTransition;
}

bool UStateTreeState::K2_MoveTransition(FGuid Transition, int32 Index)
{
	using namespace UE::StateTree::Editor::Private;
	const int32 CurrentIndex = FindTransitionIndexOrRaiseScriptError(Transitions, Transition, GetScriptErrorName(*this));
	if (CurrentIndex == INDEX_NONE
		|| RaiseScriptErrorIfMoveIndexInvalid(Index, Transitions.Num(), TEXT("transitions"), GetScriptErrorName(*this))
		|| CurrentIndex == Index)
	{
		return false;
	}

	EditTransitions(*this, LOCTEXT("MoveTransitionTransaction", "Move Transition"), INDEX_NONE, EPropertyChangeType::ArrayMove,
		[this, CurrentIndex, Index]()
		{
			FStateTreeTransition MovedTransition = MoveTemp(Transitions[CurrentIndex]);
			Transitions.RemoveAt(CurrentIndex);
			Transitions.Insert(MoveTemp(MovedTransition), FMath::Clamp(Index, 0, Transitions.Num()));
		});
	return true;
}

bool UStateTreeState::K2_RemoveTransition(FGuid Transition)
{
	using namespace UE::StateTree::Editor::Private;
	const int32 Index = FindTransitionIndexOrRaiseScriptError(Transitions, Transition, GetScriptErrorName(*this));
	if (Index == INDEX_NONE)
	{
		return false;
	}

	// No index: after the removal it would name the transition that took the removed one's place.
	EditTransitions(*this, LOCTEXT("RemoveTransitionTransaction", "Remove Transition"), INDEX_NONE, EPropertyChangeType::ArrayRemove,
		[this, Index]()
		{
			Transitions.RemoveAt(Index);
			RemoveBindingsIntoRemoved(*this);
		});
	return true;
}

FStateTreeTransition UStateTreeState::K2_GetTransition(FGuid Transition) const
{
	using namespace UE::StateTree::Editor::Private;
	const int32 Index = FindTransitionIndexOrRaiseScriptError(Transitions, Transition, GetScriptErrorName(*this));
	return Transitions.IsValidIndex(Index) ? Transitions[Index] : FStateTreeTransition();
}

void UStateTreeState::K2_SetTransitionTrigger(FGuid Transition, EStateTreeTransitionTrigger Trigger, FGameplayTag EventTag, const UScriptStruct* PayloadStruct)
{
	using namespace UE::StateTree::Editor::Private;
	EditTransitionSetting(*this, Transition, LOCTEXT("SetTransitionTriggerTransaction", "Set Transition Trigger"),
		[this, Trigger, &EventTag, PayloadStruct](const FStateTreeTransition& EditedTransition)
		{
			return RaiseScriptErrorIfTransitionTriggerRefused(*this, EditedTransition, Trigger, EventTag, PayloadStruct);
		},
		[Trigger, &EventTag, PayloadStruct](FStateTreeTransition& EditedTransition)
		{
			EditedTransition.Trigger = Trigger;
			if (Trigger == EStateTreeTransitionTrigger::OnEvent)
			{
				EditedTransition.RequiredEvent.Tag = EventTag;
				EditedTransition.RequiredEvent.PayloadStruct = PayloadStruct;
			}
			// PostEditChange does this too, but the edit skips it when there is no editor.
			if (EnumHasAnyFlags(Trigger, EStateTreeTransitionTrigger::OnStateCompleted))
			{
				EditedTransition.bDelayTransition = false;
			}
		});
}

void UStateTreeState::K2_SetTransitionTarget(FGuid Transition, EStateTreeTransitionType TransitionType, UStateTreeState* TargetState)
{
	using namespace UE::StateTree::Editor::Private;
	EditTransitionSetting(*this, Transition, LOCTEXT("SetTransitionTargetTransaction", "Set Transition Target"),
		[this, TransitionType, TargetState](const FStateTreeTransition& EditedTransition)
		{
			return RaiseScriptErrorIfTransitionTargetRefused(*this, EditedTransition, TransitionType, TargetState);
		},
		[TransitionType, TargetState](FStateTreeTransition& EditedTransition)
		{
			EditedTransition.State = TargetState ? TargetState->GetLinkToState() : FStateTreeStateLink(TransitionType);
		});
}

void UStateTreeState::K2_SetTransitionPriority(FGuid Transition, EStateTreeTransitionPriority Priority)
{
	using namespace UE::StateTree::Editor::Private;
	EditTransitionSetting(*this, Transition, LOCTEXT("SetTransitionPriorityTransaction", "Set Transition Priority"),
		[this, Priority](const FStateTreeTransition& EditedTransition)
		{
			return RaiseScriptErrorIfTransitionPriorityRefused(*this, EditedTransition, Priority);
		},
		[Priority](FStateTreeTransition& EditedTransition)
		{
			EditedTransition.Priority = Priority;
		});
}

void UStateTreeState::K2_SetTransitionDelay(FGuid Transition, bool bDelayTransition, float Duration, float RandomVariance)
{
	using namespace UE::StateTree::Editor::Private;
	EditTransitionSetting(*this, Transition, LOCTEXT("SetTransitionDelayTransaction", "Set Transition Delay"),
		[this, Duration, RandomVariance](const FStateTreeTransition& EditedTransition)
		{
			return RaiseScriptErrorIfTransitionDelayRefused(*this, EditedTransition, Duration, RandomVariance);
		},
		[bDelayTransition, Duration, RandomVariance](FStateTreeTransition& EditedTransition)
		{
			EditedTransition.bDelayTransition = bDelayTransition;
			EditedTransition.DelayDuration = Duration;
			EditedTransition.DelayRandomVariance = RandomVariance;
		});
}

void UStateTreeState::K2_SetTransitionRequiredEvent(FGuid Transition, FGameplayTag EventTag, const UScriptStruct* PayloadStruct, bool bConsumeEventOnSelect)
{
	using namespace UE::StateTree::Editor::Private;
	EditTransitionSetting(*this, Transition, LOCTEXT("SetTransitionRequiredEventTransaction", "Set Transition Required Event"),
		[this, &EventTag, PayloadStruct](const FStateTreeTransition& EditedTransition)
		{
			return RaiseScriptErrorIfTransitionRequiredEventRefused(*this, EditedTransition, EventTag, PayloadStruct);
		},
		[&EventTag, PayloadStruct, bConsumeEventOnSelect](FStateTreeTransition& EditedTransition)
		{
			EditedTransition.RequiredEvent.Tag = EventTag;
			EditedTransition.RequiredEvent.PayloadStruct = PayloadStruct;
			EditedTransition.RequiredEvent.bConsumeEventOnSelect = bConsumeEventOnSelect;
		});
}

void UStateTreeState::K2_SetTransitionReactivateTargetState(FGuid Transition, EStateTreeTransitionChangeTypeRules ReactivateTargetState)
{
	using namespace UE::StateTree::Editor::Private;
	EditTransitionSetting(*this, Transition, LOCTEXT("SetTransitionReactivateTargetStateTransaction", "Set Transition Reactivate Target State"),
		[this](const FStateTreeTransition& EditedTransition)
		{
			return RaiseScriptErrorIfTransitionReactivationRefused(*this, EditedTransition);
		},
		[ReactivateTargetState](FStateTreeTransition& EditedTransition)
		{
			EditedTransition.ReactivateTargetState = ReactivateTargetState;
		});
}

void UStateTreeState::K2_SetTransitionEnabled(FGuid Transition, bool bTransitionEnabled)
{
	using namespace UE::StateTree::Editor::Private;
	EditTransitionSetting(*this, Transition, LOCTEXT("SetTransitionEnabledTransaction", "Set Transition Enabled"),
		[](const FStateTreeTransition&)
		{
			return false;
		},
		[bTransitionEnabled](FStateTreeTransition& EditedTransition)
		{
			EditedTransition.bTransitionEnabled = bTransitionEnabled;
		});
}

FGuid UStateTreeState::K2_AddTransitionCondition(FGuid Transition, UScriptStruct* Condition)
{
	using namespace UE::StateTree::Editor::Private;
	const int32 TransitionIndex = FindTransitionIndexOrRaiseScriptError(Transitions, Transition, GetScriptErrorName(*this));
	if (TransitionIndex == INDEX_NONE
		|| RaiseScriptErrorIfTransitionConditionRefused(GetTypedOuter<UStateTreeEditorData>(), Condition))
	{
		return FGuid();
	}

	FGuid NewCondition;
	EditTransitions(*this, LOCTEXT("AddTransitionConditionTransaction", "Add Transition Condition"), TransitionIndex, EPropertyChangeType::ValueSet,
		[this, TransitionIndex, Condition, &NewCondition]()
		{
			FStateTreeEditorNode& CondNode = Transitions[TransitionIndex].Conditions.AddDefaulted_GetRef();
			CondNode.InitializeAs(this, Condition);
			NewCondition = CondNode.ID;
		});
	return NewCondition;
}

FGuid UStateTreeState::K2_AddBlueprintTransitionCondition(FGuid Transition, TSubclassOf<UStateTreeConditionBlueprintBase> Condition)
{
	using namespace UE::StateTree::Editor::Private;
	const int32 TransitionIndex = FindTransitionIndexOrRaiseScriptError(Transitions, Transition, GetScriptErrorName(*this));
	if (TransitionIndex == INDEX_NONE
		|| RaiseScriptErrorIfBlueprintTransitionConditionRefused(GetTypedOuter<UStateTreeEditorData>(), Condition))
	{
		return FGuid();
	}

	FGuid NewCondition;
	EditTransitions(*this, LOCTEXT("AddTransitionConditionTransaction", "Add Transition Condition"), TransitionIndex, EPropertyChangeType::ValueSet,
		[this, TransitionIndex, Condition, &NewCondition]()
		{
			FStateTreeEditorNode& EditorNode = Transitions[TransitionIndex].Conditions.AddDefaulted_GetRef();
			FStateTreeBlueprintConditionWrapper ConditionWrapper;
			ConditionWrapper.ConditionClass = Condition;
			EditorNode.InitializeAs<FStateTreeBlueprintConditionWrapper>(this, MoveTemp(ConditionWrapper));
			NewCondition = EditorNode.ID;
		});
	return NewCondition;
}

bool UStateTreeState::K2_MoveTransitionCondition(FGuid Transition, FGuid Condition, int32 Index)
{
	using namespace UE::StateTree::Editor::Private;
	const int32 TransitionIndex = FindTransitionIndexOrRaiseScriptError(Transitions, Transition, GetScriptErrorName(*this));
	if (TransitionIndex == INDEX_NONE)
	{
		return false;
	}

	TArray<FStateTreeEditorNode>& Conditions = Transitions[TransitionIndex].Conditions;
	const int32 CurrentIndex = FindTransitionConditionIndexOrRaiseScriptError(Conditions, Condition, GetScriptErrorName(*this));
	if (CurrentIndex == INDEX_NONE
		|| RaiseScriptErrorIfMoveIndexInvalid(Index, Conditions.Num(), TEXT("transition conditions"), GetScriptErrorName(*this))
		|| CurrentIndex == Index)
	{
		return false;
	}

	EditTransitions(*this, LOCTEXT("MoveTransitionConditionTransaction", "Move Transition Condition"), TransitionIndex, EPropertyChangeType::ValueSet,
		[this, TransitionIndex, CurrentIndex, Index]()
		{
			TArray<FStateTreeEditorNode>& EditedConditions = Transitions[TransitionIndex].Conditions;
			FStateTreeEditorNode CondNode = MoveTemp(EditedConditions[CurrentIndex]);
			EditedConditions.RemoveAt(CurrentIndex);
			EditedConditions.Insert(MoveTemp(CondNode), FMath::Clamp(Index, 0, EditedConditions.Num()));
		});
	return true;
}

bool UStateTreeState::K2_RemoveTransitionCondition(FGuid Transition, FGuid Condition)
{
	using namespace UE::StateTree::Editor::Private;
	const int32 TransitionIndex = FindTransitionIndexOrRaiseScriptError(Transitions, Transition, GetScriptErrorName(*this));
	if (TransitionIndex == INDEX_NONE)
	{
		return false;
	}

	TArray<FStateTreeEditorNode>& Conditions = Transitions[TransitionIndex].Conditions;
	const int32 Index = FindTransitionConditionIndexOrRaiseScriptError(Conditions, Condition, GetScriptErrorName(*this));
	if (Index == INDEX_NONE)
	{
		return false;
	}

	EditTransitions(*this, LOCTEXT("RemoveTransitionConditionTransaction", "Remove Transition Condition"), TransitionIndex, EPropertyChangeType::ValueSet,
		[this, TransitionIndex, Index]()
		{
			Transitions[TransitionIndex].Conditions.RemoveAt(Index);
			RemoveBindingsIntoRemoved(*this);
		});
	return true;
}

FGuid UStateTreeState::K2_AddEnterCondition(UScriptStruct* EnterCondition)
{
	if (UE::StateTree::Editor::Private::RaiseScriptErrorIfNodeRefused(GetTypedOuter<UStateTreeEditorData>(), EStateTreeBindableStructSource::Condition, EnterCondition))
	{
		return FGuid();
	}

	Modify();
	FStateTreeEditorNode& CondNode = EnterConditions.AddDefaulted_GetRef();
	CondNode.InitializeAs(this, EnterCondition);
	return CondNode.ID;
}

FGuid UStateTreeState::K2_AddBlueprintEnterCondition(TSubclassOf<UStateTreeConditionBlueprintBase> EnterCondition)
{
	if (UE::StateTree::Editor::Private::RaiseScriptErrorIfBlueprintNodeRefused(GetTypedOuter<UStateTreeEditorData>(), EStateTreeBindableStructSource::Condition, EnterCondition))
	{
		return FGuid();
	}

	Modify();
	FStateTreeEditorNode& EditorNode = EnterConditions.AddDefaulted_GetRef();
	FStateTreeBlueprintConditionWrapper ConditionWrapper;
	ConditionWrapper.ConditionClass = EnterCondition;
	EditorNode.InitializeAs<FStateTreeBlueprintConditionWrapper>(this, MoveTemp(ConditionWrapper));
	return EditorNode.ID;
}

bool UStateTreeState::K2_MoveEnterCondition(FGuid EnterCondition, int32 Index)
{
	using namespace UE::StateTree::Editor::Private;
	const int32 CurrentIndex = FindNodeIndexOrRaiseScriptError(EnterConditions, EnterCondition, EStateTreeBindableStructSource::Condition, GetScriptErrorName(*this));
	if (CurrentIndex == INDEX_NONE
		|| RaiseScriptErrorIfMoveIndexInvalid(Index, EnterConditions.Num(), TEXT("enter conditions"), GetScriptErrorName(*this))
		|| CurrentIndex == Index)
	{
		return false;
	}

	Modify();
	FStateTreeEditorNode CondNode = MoveTemp(EnterConditions[CurrentIndex]);
	EnterConditions.RemoveAt(CurrentIndex);
	EnterConditions.Insert(MoveTemp(CondNode), FMath::Clamp(Index, 0, EnterConditions.Num()));
	return true;
}

bool UStateTreeState::K2_RemoveEnterCondition(FGuid EnterCondition)
{
	using namespace UE::StateTree::Editor::Private;
	const int32 Index = FindNodeIndexOrRaiseScriptError(EnterConditions, EnterCondition, EStateTreeBindableStructSource::Condition, GetScriptErrorName(*this));
	if (Index == INDEX_NONE)
	{
		return false;
	}

	Modify();
	EnterConditions.RemoveAt(Index);
	RemoveBindingsIntoRemoved(*this);
	return true;
}

FGuid UStateTreeState::K2_AddTask(UScriptStruct* Task)
{
	if (UE::StateTree::Editor::Private::RaiseScriptErrorIfNodeRefused(GetTypedOuter<UStateTreeEditorData>(), EStateTreeBindableStructSource::Task, Task))
	{
		return FGuid();
	}

	Modify();
	FStateTreeEditorNode& TaskNode = Tasks.AddDefaulted_GetRef();
	TaskNode.InitializeAs(this, Task);
	return TaskNode.ID;
}

FGuid UStateTreeState::K2_AddBlueprintTask(TSubclassOf<UStateTreeTaskBlueprintBase> Task)
{
	if (UE::StateTree::Editor::Private::RaiseScriptErrorIfBlueprintNodeRefused(GetTypedOuter<UStateTreeEditorData>(), EStateTreeBindableStructSource::Task, Task))
	{
		return FGuid();
	}

	Modify();
	FStateTreeEditorNode& EditorNode = Tasks.AddDefaulted_GetRef();
	FStateTreeBlueprintTaskWrapper TaskWrapper;
	TaskWrapper.TaskClass = Task;
	EditorNode.InitializeAs<FStateTreeBlueprintTaskWrapper>(this, MoveTemp(TaskWrapper));
	return EditorNode.ID;
}

bool UStateTreeState::K2_MoveTask(FGuid Task, int32 Index)
{
	using namespace UE::StateTree::Editor::Private;
	const int32 CurrentIndex = FindNodeIndexOrRaiseScriptError(Tasks, Task, EStateTreeBindableStructSource::Task, GetScriptErrorName(*this));
	if (CurrentIndex == INDEX_NONE
		|| RaiseScriptErrorIfMoveIndexInvalid(Index, Tasks.Num(), TEXT("tasks"), GetScriptErrorName(*this))
		|| CurrentIndex == Index)
	{
		return false;
	}

	Modify();
	FStateTreeEditorNode TaskNode = MoveTemp(Tasks[CurrentIndex]);
	Tasks.RemoveAt(CurrentIndex);
	Tasks.Insert(MoveTemp(TaskNode), FMath::Clamp(Index, 0, Tasks.Num()));
	return true;
}

bool UStateTreeState::K2_RemoveTask(FGuid Task)
{
	using namespace UE::StateTree::Editor::Private;
	const int32 Index = FindNodeIndexOrRaiseScriptError(Tasks, Task, EStateTreeBindableStructSource::Task, GetScriptErrorName(*this));
	if (Index == INDEX_NONE)
	{
		return false;
	}

	Modify();
	Tasks.RemoveAt(Index);
	RemoveBindingsIntoRemoved(*this);
	return true;
}

FGuid UStateTreeState::K2_AddConsideration(UScriptStruct* Consideration)
{
	if (UE::StateTree::Editor::Private::RaiseScriptErrorIfNodeRefused(GetTypedOuter<UStateTreeEditorData>(), EStateTreeBindableStructSource::Consideration, Consideration))
	{
		return FGuid();
	}

	Modify();
	FStateTreeEditorNode& ConsiderationNode = Considerations.AddDefaulted_GetRef();
	ConsiderationNode.InitializeAs(this, Consideration);
	return ConsiderationNode.ID;
}

FGuid UStateTreeState::K2_AddBlueprintConsideration(TSubclassOf<UStateTreeConsiderationBlueprintBase> Consideration)
{
	if (UE::StateTree::Editor::Private::RaiseScriptErrorIfBlueprintNodeRefused(GetTypedOuter<UStateTreeEditorData>(), EStateTreeBindableStructSource::Consideration, Consideration))
	{
		return FGuid();
	}

	Modify();
	FStateTreeEditorNode& EditorNode = Considerations.AddDefaulted_GetRef();
	FStateTreeBlueprintConsiderationWrapper ConsiderationWrapper;
	ConsiderationWrapper.ConsiderationClass = Consideration;
	EditorNode.InitializeAs<FStateTreeBlueprintConsiderationWrapper>(this, MoveTemp(ConsiderationWrapper));
	return EditorNode.ID;
}

bool UStateTreeState::K2_MoveConsideration(FGuid Consideration, int32 Index)
{
	using namespace UE::StateTree::Editor::Private;
	const int32 CurrentIndex = FindNodeIndexOrRaiseScriptError(Considerations, Consideration, EStateTreeBindableStructSource::Consideration, GetScriptErrorName(*this));
	if (CurrentIndex == INDEX_NONE
		|| RaiseScriptErrorIfMoveIndexInvalid(Index, Considerations.Num(), TEXT("considerations"), GetScriptErrorName(*this))
		|| CurrentIndex == Index)
	{
		return false;
	}

	Modify();
	FStateTreeEditorNode ConsiderationNode = MoveTemp(Considerations[CurrentIndex]);
	Considerations.RemoveAt(CurrentIndex);
	Considerations.Insert(MoveTemp(ConsiderationNode), FMath::Clamp(Index, 0, Considerations.Num()));
	return true;
}

bool UStateTreeState::K2_RemoveConsideration(FGuid Consideration)
{
	using namespace UE::StateTree::Editor::Private;
	const int32 Index = FindNodeIndexOrRaiseScriptError(Considerations, Consideration, EStateTreeBindableStructSource::Consideration, GetScriptErrorName(*this));
	if (Index == INDEX_NONE)
	{
		return false;
	}

	Modify();
	Considerations.RemoveAt(Index);
	RemoveBindingsIntoRemoved(*this);
	return true;
}

#undef LOCTEXT_NAMESPACE
