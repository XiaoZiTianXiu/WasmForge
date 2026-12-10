// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Array.h"
#include "Containers/Map.h"
#include "Containers/UnrealString.h"
#include "Math/Color.h"
#include "Misc/Guid.h"
#include "Misc/Optional.h"
#include "PropertyBindingPath.h"
#include "PropertyBindingTypes.h"
#include "StateTreeDelegate.h"
#include "StateTreeExecutionTypes.h"
#include "StateTreePropertyBindings.h"
#include "UObject/Class.h"
#include "UObject/ObjectPtr.h"
#include "StateTreeEditorTypes.generated.h"

class UStateTree;
class UStateTreeState;

/** A binding address and its owner. Plain identity fields expose the path's editor-only identity to script. */
USTRUCT(meta = (PythonType))
struct FStateTreeBindingEndpoint
{
	GENERATED_BODY()

	FStateTreeBindingEndpoint() = default;
	FStateTreeBindingEndpoint(const FGuid InOwnerID, const FString& InPath, const FStateTreeBindableStructDesc& InOwner)
		: OwnerID(InOwnerID), Path(InPath), Owner(InOwner)
	{
	}

	UPROPERTY(meta = (PythonReadOnly))
	FGuid OwnerID;

	/** Typed address to pass directly to binding queries and edits. */
	UPROPERTY(meta = (PythonReadOnly))
	FPropertyBindingPath BindingPath;

	/** Internal property names, with an empty path addressing the whole owner. */
	UPROPERTY(meta = (PythonReadOnly))
	FString Path;

	UPROPERTY(meta = (PythonReadOnly))
	FStateTreeBindableStructDesc Owner;

	UPROPERTY(meta = (PythonReadOnly))
	EStateTreePropertyUsage Usage = EStateTreePropertyUsage::Invalid;

	/** Evaluated only for an option or stored pairing; a standalone endpoint has no compatible pairing. */
	UPROPERTY(meta = (PythonReadOnly))
	EPropertyCompatibility Compatibility = EPropertyCompatibility::Incompatible;
};

/** A stored binding with addresses that Python can read and reuse. */
USTRUCT(meta = (PythonType))
struct FStateTreeBindingInfo
{
	GENERATED_BODY()

	UPROPERTY(meta = (PythonReadOnly))
	FStateTreePropertyPathBinding Binding;

	/** For output bindings, the source address is the destination of the copy. */
	UPROPERTY(meta = (PythonReadOnly))
	FStateTreeBindingEndpoint Source;

	UPROPERTY(meta = (PythonReadOnly))
	FStateTreeBindingEndpoint Target;

	/** Set only for a whole-task source bound to a delegate listener. */
	UPROPERTY(meta = (PythonReadOnly))
	TOptional<UE::StateTree::ETaskCompletionCondition> CompletionCondition;

	UPROPERTY(meta = (PythonReadOnly))
	FString Description;
};

/** What UStateTreeEditingSubsystem::RepairEditorData changed in a State Tree's editor data. */
USTRUCT(meta = (PythonType))
struct FStateTreeRepairReport
{
	GENERATED_BODY()

	/** Whether the editor data changed at all, including by fixes not listed below, such as a state link renamed to match its state. */
	UPROPERTY(meta = (PythonReadOnly))
	bool bModified = false;

	/** States whose parent or outer did not match the hierarchy and was corrected. */
	UPROPERTY(meta = (PythonReadOnly))
	TArray<TObjectPtr<UStateTreeState>> ReparentedStates;

	/** Nodes that shared their ID with another node and were given a new one. Their bindings were copied to the new ID. */
	UPROPERTY(meta = (PythonReadOnly))
	TMap<FGuid, FGuid> NewNodeIDToPreviousID;

	/**
	 * IDs of the nodes the pass removed, such as tasks or conditions the schema does not allow. Bindings into them are removed by the
	 * next repair or compile, so they are not in RemovedBindingCount.
	 */
	UPROPERTY(meta = (PythonReadOnly))
	TArray<FGuid> RemovedNodes;

	/** Bindings removed because their target no longer resolves, or because another binding already covers their target. */
	UPROPERTY(meta = (PythonReadOnly))
	int32 RemovedBindingCount = 0;
};

/** Estimated runtime memory of one part of a compiled State Tree, as the editor's Statistics panel lists it. Sizes are in bytes. */
USTRUCT(meta = (PythonType))
struct FStateTreeMemoryUsageInfo
{
	GENERATED_BODY()

	/** The part's name in the Statistics panel, such as "State Tree Max" for the largest estimate of one running instance, or "State <name>" for a subtree. */
	UPROPERTY(meta = (PythonReadOnly))
	FString Name;

	/**
	 * The root state of the subtree this part covers. None for the parts that cover the whole tree, and for a subtree whose root
	 * state has been removed since the last compile.
	 */
	UPROPERTY(meta = (PythonReadOnly))
	TObjectPtr<UStateTreeState> State;

	/** Nodes counted in this part's estimate. */
	UPROPERTY(meta = (PythonReadOnly))
	int32 NodeCount = 0;

	/** Estimated memory of this part. */
	UPROPERTY(meta = (PythonReadOnly))
	int32 EstimatedMemoryUsage = 0;

	/** Nodes in the largest subtree this part links to. */
	UPROPERTY(meta = (PythonReadOnly))
	int32 ChildNodeCount = 0;

	/** Estimated memory of the largest subtree this part links to. */
	UPROPERTY(meta = (PythonReadOnly))
	int32 EstimatedChildMemoryUsage = 0;
};

/** A task of an active state in a running State Tree, as UStateTreeEditingSubsystem::GetActiveStates reports it. */
USTRUCT(meta = (PythonType))
struct FStateTreeActiveTaskInfo
{
	GENERATED_BODY()

	/** The task's node ID in the editor data of the State Tree that holds it. */
	UPROPERTY(meta = (PythonReadOnly))
	FGuid ID;

	UPROPERTY(meta = (PythonReadOnly))
	FName Name;

	/** Running until the task finishes, then how it finished. */
	UPROPERTY(meta = (PythonReadOnly))
	EStateTreeRunStatus Status = EStateTreeRunStatus::Running;

	UPROPERTY(meta = (PythonReadOnly))
	bool bEnabled = true;

	/** Whether the task's status counts toward its state's completion. */
	UPROPERTY(meta = (PythonReadOnly))
	bool bConsideredForCompletion = true;
};

/** An active state of a running State Tree and its tasks, as UStateTreeEditingSubsystem::GetActiveStates reports it. */
USTRUCT(meta = (PythonType))
struct FStateTreeActiveStateInfo
{
	GENERATED_BODY()

	/** The State Tree that holds the state: the running tree, or the tree of a linked asset it entered. */
	UPROPERTY(meta = (PythonReadOnly))
	TObjectPtr<const UStateTree> StateTree;

	/** The state's ID in the editor data of StateTree. Invalid for the entry that holds a tree's global tasks. */
	UPROPERTY(meta = (PythonReadOnly))
	FGuid StateID;

	/** None for the entry that holds a tree's global tasks. */
	UPROPERTY(meta = (PythonReadOnly))
	FName StateName;

	/** Whether this entry holds a tree's global tasks rather than a state. */
	UPROPERTY(meta = (PythonReadOnly))
	bool bGlobalTasks = false;

	/** Running until the state's tasks complete it, then how it completed. */
	UPROPERTY(meta = (PythonReadOnly))
	EStateTreeRunStatus CompletionStatus = EStateTreeRunStatus::Running;

	UPROPERTY(meta = (PythonReadOnly))
	TArray<FStateTreeActiveTaskInfo> Tasks;
};

/** A property that matched a search, as UStateTreeEditingSubsystem::FindInStateTree reports it. */
USTRUCT(meta = (PythonType))
struct FStateTreeFindResult
{
	GENERATED_BODY()

	/** The State Tree that holds the property: the searched tree, or a linked asset it uses. */
	UPROPERTY(meta = (PythonReadOnly))
	TObjectPtr<const UStateTree> StateTree;

	/** The ID of the state that holds the property. Invalid for properties outside any state, such as global tasks and bindings. */
	UPROPERTY(meta = (PythonReadOnly))
	FGuid StateID;

	/** The ID of the node (task, condition, evaluator, consideration or property function) that holds the property, if any. */
	UPROPERTY(meta = (PythonReadOnly))
	FGuid NodeID;

	/** The property's path from StateTree's editor data, such as "SubTrees[0].Tasks[1].Node.Duration". */
	UPROPERTY(meta = (PythonReadOnly))
	FString PropertyPath;

	/** The property's value as text; for a node type match, the path of the node's struct or Blueprint class. */
	UPROPERTY(meta = (PythonReadOnly))
	FString Value;
};

/**
 * Id Struct to uniquely identify an FStateTreeEditorColor instance.
 * An existing FStateTreeEditorColor instance can be found via UStateTreeEditorData::FindColor
 */
USTRUCT()
struct FStateTreeEditorColorRef
{
	GENERATED_BODY()

	FStateTreeEditorColorRef() = default;

	explicit FStateTreeEditorColorRef(const FGuid& ID)
		: ID(ID)
	{
	}

	bool operator==(const FStateTreeEditorColorRef& Other) const
	{
		return ID == Other.ID;
	}

	friend uint32 GetTypeHash(const FStateTreeEditorColorRef& ColorRef)
	{
		return GetTypeHash(ColorRef.ID);
	}

	UPROPERTY(EditDefaultsOnly, Category = "Theme")
	FGuid ID;
};

/**
 * Struct describing a Color, its display name and a unique identifier to get an instance via UStateTreeEditorData::FindColor
 */
USTRUCT()
struct FStateTreeEditorColor
{
	GENERATED_BODY()

	FStateTreeEditorColor()
		: ColorRef(FGuid::NewGuid())
	{
	}

	explicit FStateTreeEditorColor(const FStateTreeEditorColorRef& ColorRef)
		: ColorRef(ColorRef)
	{
	}

	/**
	 * Export Text Item override where properties marked with meta-data "StructExportTransient" are excluded from the exported string
	 * This is so that copy/pasting State Tree Color entries don't have the effect of also copying over these properties into a new entry.
	 * Since it works with meta-data, it's editor-only.
	 * Side note: The existing "TextExportTransient" / "DuplicateTransient" specifiers apply for uclass properties only
	 */ 
	STATETREEEDITORMODULE_API bool ExportTextItem(FString& OutValueString, const FStateTreeEditorColor& DefaultValue, UObject* OwnerObject, int32 PortFlags, UObject* ExportRootScope) const;

	bool operator==(const FStateTreeEditorColor& Other) const
	{
		return ColorRef == Other.ColorRef;
	}

	friend uint32 GetTypeHash(const FStateTreeEditorColor& InColor)
	{
		return GetTypeHash(InColor.ColorRef);
	}

	/** ID unique per State Tree Color Entry. Marked as struct export transient so that copy-pasting this entry does not result in the same repeating ID */
	UPROPERTY(VisibleAnywhere, Category = "Theme", meta=(StructExportTransient))
	FStateTreeEditorColorRef ColorRef;

	UPROPERTY(EditDefaultsOnly, Category = "Theme")
	FString DisplayName;

	UPROPERTY(EditDefaultsOnly, Category = "Theme", meta=(HideAlphaChannel))
	FLinearColor Color = FLinearColor(0.4f, 0.4f, 0.4f);
};

template<>
struct TStructOpsTypeTraits<FStateTreeEditorColor> : TStructOpsTypeTraitsBase2<FStateTreeEditorColor>
{
	enum
	{
		WithExportTextItem = true,
	};
};

/**
 * Struct describing a compiled delegate dispatcher.
 * To help with delta cooking/compilation. We want the same generated ID every time the asset compiles.
 */
USTRUCT()
struct FStateTreeEditorDelegateDispatcherCompiledBinding
{
	GENERATED_BODY()

	UPROPERTY()
	FPropertyBindingPath DispatcherPath;

	UPROPERTY()
	FStateTreeDelegateDispatcher ID;
};
