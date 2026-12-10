// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "EditorSubsystem.h"
#include "PropertyBindingPath.h"
#include "SmartObjectsEditorSubsystem.generated.h"

#define UE_API SMARTOBJECTSEDITORMODULE_API

class USmartObjectDefinition;
class UWorld;

/** One end of a Smart Object definition property binding: a property in the definition, a slot, a slot's data or the parameters. */
USTRUCT(meta = (PythonType))
struct FSmartObjectBindingEndpoint
{
	GENERATED_BODY()

	/** ID of the struct the path starts in: the definition, a slot, a slot's data entry, or the parameters. */
	UPROPERTY(meta = (PythonReadOnly))
	FGuid OwnerID;

	/** Name of that struct, as the binding menu shows it. */
	UPROPERTY(meta = (PythonReadOnly))
	FName OwnerName;

	/** Internal property names from the owner, e.g. "Offset.X" or "SelectionPreconditions.EditableConditions[0].Condition.TagQuery". */
	UPROPERTY(meta = (PythonReadOnly))
	FString Path;

	/** The address to pass to SetBinding, ClearBinding and PromoteToParameter. */
	UPROPERTY(meta = (PythonReadOnly))
	FPropertyBindingPath BindingPath;

	/** C++ type of the property, e.g. "float" or "FVector". */
	UPROPERTY(meta = (PythonReadOnly))
	FString Type;
};

/** A binding stored on a Smart Object definition: the target's value is copied from the source parameter. */
USTRUCT(meta = (PythonType))
struct FSmartObjectBindingInfo
{
	GENERATED_BODY()

	UPROPERTY(meta = (PythonReadOnly))
	FSmartObjectBindingEndpoint Source;

	UPROPERTY(meta = (PythonReadOnly))
	FSmartObjectBindingEndpoint Target;
};

/** Editor operations on Smart Objects for scripts. */
UCLASS(MinimalAPI)
class USmartObjectsEditorSubsystem : public UEditorSubsystem
{
	GENERATED_BODY()

public:
	/**
	 * Builds the Smart Object collections of a World Partition world, as Build > Build Smart Object Collections does: an external
	 * commandlet loads every cell, stores the Smart Object components in the world's persistent collections and saves them (through
	 * source control), then the map is reloaded. Blocks until the build finishes. Only components with bCanBePartOfCollection set
	 * are collected, and a definition that fails validation keeps its components out.
	 * World must be the map open in the editor, saved at least once, with no play session running and no unsaved map changes.
	 * For a level without World Partition, use ASmartObjectPersistentCollection.RebuildCollection on its collection actor.
	 */
	UFUNCTION(Category = "Smart Objects", meta = (PythonCallable, ScriptName = "BuildWorldPartitionCollections"))
	UE_API void BuildWorldPartitionCollections(UWorld* World) const;

	/**
	 * Lists the properties of a definition that can be bound to a parameter, as the details panel offers them: editable properties of the
	 * definition itself, of each slot (including the properties of the slot's selection precondition conditions) and of each slot's data,
	 * except NoBinding, hidden and editor-only ones. Slot and slot data properties are addressed from the slot or data entry, not from the
	 * definition. A precondition's conditions are listed only up to the first empty or schema-disallowed condition, since the definition
	 * binds conditions by their compiled index. Properties inside objects, including instanced behavior definitions, are not offered.
	 */
	UFUNCTION(Category = "Smart Objects|Bindings", meta = (PythonCallable, ScriptName = "GetBindableTargets"))
	UE_API TArray<FSmartObjectBindingEndpoint> GetBindableTargets(USmartObjectDefinition* Definition) const;

	/** Lists the definition's parameters that can be bound to Target, exact type matches before the ones that need a conversion. */
	UFUNCTION(Category = "Smart Objects|Bindings", meta = (PythonCallable, ScriptName = "GetBindingSources"))
	UE_API TArray<FSmartObjectBindingEndpoint> GetBindingSources(USmartObjectDefinition* Definition, const FPropertyBindingPath& Target) const;

	/** @return the owner ID of the definition's parameters, for ResolveBindingPath. */
	UFUNCTION(Category = "Smart Objects|Bindings", meta = (PythonCallable, ScriptName = "GetParametersBindingID"))
	UE_API FGuid GetParametersBindingID(USmartObjectDefinition* Definition) const;

	/**
	 * Makes the address of a property from its owner's ID (the definition's parameters, a slot or slot data entry ID, or an endpoint's
	 * OwnerID) and a path of internal property names, e.g. "Offset.X" or "Items[2].Value".
	 */
	UFUNCTION(Category = "Smart Objects|Bindings", meta = (PythonCallable, ScriptName = "ResolveBindingPath"))
	UE_API FPropertyBindingPath ResolveBindingPath(USmartObjectDefinition* Definition, FGuid OwnerID, const FString& Path) const;

	/** Lists the definition's bindings. */
	UFUNCTION(Category = "Smart Objects|Bindings", meta = (PythonCallable, ScriptName = "GetBindings"))
	UE_API TArray<FSmartObjectBindingInfo> GetBindings(USmartObjectDefinition* Definition) const;

	/**
	 * Binds Target to the parameter at Source, replacing any binding Target had, with the checks the binding menu applies: Target must be
	 * a property GetBindableTargets lists, and the parameter's type must be copyable into it. The parameter's value is applied at once.
	 * Caller owns the undo transaction.
	 */
	UFUNCTION(Category = "Smart Objects|Bindings", meta = (PythonCallable, ScriptName = "SetBinding"))
	UE_API void SetBinding(USmartObjectDefinition* Definition, const FPropertyBindingPath& Target, const FPropertyBindingPath& Source) const;

	/** Removes the bindings at or below Target. Caller owns the undo transaction. */
	UFUNCTION(Category = "Smart Objects|Bindings", meta = (PythonCallable, ScriptName = "ClearBinding"))
	UE_API void ClearBinding(USmartObjectDefinition* Definition, const FPropertyBindingPath& Target) const;

	/**
	 * Creates a parameter from Target's type and current value and binds Target to it, as Promote to Parameter in the binding menu does.
	 * A None ParameterName uses the property's name; the created name is made unique. Caller owns the undo transaction.
	 * @return the created parameter's address.
	 */
	UFUNCTION(Category = "Smart Objects|Bindings", meta = (PythonCallable, ScriptName = "PromoteToParameter"))
	UE_API FPropertyBindingPath PromoteToParameter(USmartObjectDefinition* Definition, const FPropertyBindingPath& Target, FName ParameterName) const;
};

#undef UE_API
