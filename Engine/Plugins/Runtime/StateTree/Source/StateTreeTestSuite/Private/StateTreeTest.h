// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Components/ActorComponent.h"
#include "StateTreeExecutionTypes.h"
#include "StateTreeInstanceData.h"
#include "StateTreeReference.h"
#include "StateTreeSchema.h"
#include "StateTreeTypes.h"
#include "StateTreeEditorData.h"
#include "StateTreeEditorSchema.h"
#include "StateTreeTest.generated.h"

UCLASS(HideDropdown)
class UStateTreeTestSchema : public UStateTreeSchema
{
	GENERATED_BODY()

public:
	virtual bool IsStructAllowed(const UScriptStruct* InScriptStruct) const override
	{
		return true;
	}
	virtual bool IsExternalItemAllowed(const UStruct& InStruct) const override
	{
		return true;
	}
	virtual bool IsScheduledTickAllowed() const
	{
		return true;
	}
	virtual EStateTreeStateSelectionRules GetStateSelectionRules() const
	{
		return DefaultRules;
	}
	void SetStateSelectionRules(EStateTreeStateSelectionRules Rules)
	{
		DefaultRules = Rules;
	}

private:
	UPROPERTY()
	EStateTreeStateSelectionRules DefaultRules = EStateTreeStateSelectionRules::Default;
};

UCLASS(HideDropdown)
class UStateTreeTestSchema2 : public UStateTreeSchema
{
	GENERATED_BODY()
};

/** Allows only the listed node structs and Blueprint classes, and can forbid kinds of node, to test that schema rules are enforced. */
UCLASS(HideDropdown)
class UStateTreeTestRestrictiveSchema : public UStateTreeSchema
{
	GENERATED_BODY()

public:
	virtual bool IsStructAllowed(const UScriptStruct* InScriptStruct) const override
	{
		return AllowedStructs.Contains(InScriptStruct);
	}
	virtual bool IsClassAllowed(const UClass* InClass) const override
	{
		return AllowedClasses.Contains(InClass);
	}
	virtual bool IsExternalItemAllowed(const UStruct& InStruct) const override
	{
		return InStruct.IsA<UClass>();
	}
	virtual bool IsScheduledTickAllowed() const override
	{
		return bAllowScheduledTick;
	}
	virtual bool IsStateTypeAllowed(EStateTreeStateType InStateType) const override
	{
		return InStateType != EStateTreeStateType::Linked;
	}
	virtual bool IsStateSelectionAllowed(EStateTreeStateSelectionBehavior InBehavior) const override
	{
		return InBehavior != EStateTreeStateSelectionBehavior::TrySelectChildrenAtRandom;
	}
	virtual TConstArrayView<FStateTreeExternalDataDesc> GetContextDataDescs() const override
	{
		return ContextDataDescs;
	}
#if WITH_EDITOR
	virtual bool AllowEnterConditions() const override
	{
		return bAllowOptionalFeatures;
	}
	virtual bool AllowUtilityConsiderations() const override
	{
		return bAllowOptionalFeatures;
	}
	virtual bool AllowEvaluators() const override
	{
		return bAllowOptionalFeatures;
	}
	virtual bool AllowMultipleTasks() const override
	{
		return bAllowMultipleTasks;
	}
	virtual bool AllowGlobalParameters() const override
	{
		return bAllowOptionalFeatures;
	}
	virtual bool AllowTasksCompletion() const override
	{
		return bAllowOptionalFeatures;
	}
#endif // WITH_EDITOR

	UPROPERTY()
	TArray<TObjectPtr<const UScriptStruct>> AllowedStructs;

	UPROPERTY()
	TArray<TObjectPtr<const UClass>> AllowedClasses;

	UPROPERTY()
	TArray<FStateTreeExternalDataDesc> ContextDataDescs;

	/** Enter conditions, utility considerations, evaluators, global parameters and task completion. */
	UPROPERTY()
	bool bAllowOptionalFeatures = true;

	UPROPERTY()
	bool bAllowScheduledTick = false;

	UPROPERTY()
	bool bAllowMultipleTasks = true;
};

/** Lets transitions set target-state reactivation, which the default editor schema does not. */
UCLASS(HideDropdown)
class UStateTreeTestReactivationEditorSchema : public UStateTreeEditorSchema
{
	GENERATED_BODY()

public:
	virtual EStateTreeTransitionEditingRules GetTransitionEditingRules(TNotNull<UStateTreeEditorData*> StateTree) const override
	{
		return EStateTreeTransitionEditingRules::AllowReactivation;
	}
};

/** Holds a State Tree reference and its instance data as a State Tree component does, to test the queries on a running tree. */
UCLASS(HideDropdown)
class UStateTreeTestRunningTreeOwner : public UObject
{
	GENERATED_BODY()

public:
	UPROPERTY()
	FStateTreeReference StateTreeRef;

	UPROPERTY(Transient)
	FStateTreeInstanceData InstanceData;
};

/** Holds a State Tree reference and its instance data on an actor, as a State Tree component does, whose tree runs with the actor as owner. */
UCLASS(HideDropdown)
class UStateTreeTestRunningTreeComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	UPROPERTY()
	FStateTreeReference StateTreeRef;

	UPROPERTY(Transient)
	FStateTreeInstanceData InstanceData;
};

// Custom editor data class for testing ValidateStateTree with custom types
UCLASS()
class UTestCustomEditorData : public UStateTreeEditorData
{
	GENERATED_BODY()

public:
	// Marker to confirm this custom class was used
	bool bCustomClassCreated = false;

	virtual void PostInitProperties() override
	{
		Super::PostInitProperties();
		bCustomClassCreated = true;
	}
};

#define IMPLEMENT_STATE_TREE_INSTANT_TEST(TestClass, PrettyName) \
	IMPLEMENT_AI_INSTANT_TEST_WITH_FLAGS(TestClass, PrettyName, EAutomationTestFlags::ClientContext | EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter | EAutomationTestFlags::SupportsAutoRTFM)
