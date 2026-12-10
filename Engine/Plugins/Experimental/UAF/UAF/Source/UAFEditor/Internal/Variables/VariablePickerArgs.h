// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "AnimNextExports.h"
#include "Containers/Array.h"
#include "Containers/ArrayView.h"
#include "Delegates/Delegate.h"
#include "Param/ParamType.h"
#include "UObject/WeakObjectPtrTemplates.h"
#include "Variables/UAFVariableScope.h"

class UScriptStruct;
class UUAFRigVMAsset;
struct FAnimNextVariableReference;
struct FAnimNextSoftVariableReference;
struct FAssetData;

namespace UE::UAF::Editor
{

// Result of a filter operation via FOnFilterVariableType
enum class EFilterVariableResult : int32
{
	Include,
	Exclude
};

// Delegate called to filter variables by type for display to the user
using FOnFilterVariableType = TDelegate<EFilterVariableResult(const FAnimNextParamType& /*InType*/)>;

// Delegate called when a variable has been picked. Graph argument is invalid when an unbound variable is chosen.
using FOnVariablePicked = TDelegate<void(const FAnimNextSoftVariableReference& /*InSoftVariableReference*/, const FAnimNextParamType& /*InType*/)>;

// Delegate called to filter variables for display to the user
using FOnFilterVariable = TDelegate<EFilterVariableResult(const FAnimNextSoftVariableReference& /*InSoftVariableReference*/)>;

// Delegate called to determined context sensitivity
using FOnIsContextSensitive = TDelegate<bool()>;

// Delegate called when context sensitivity changes
using FOnContextSensitivityChanged = TDelegate<void(bool)>;

// Delegate called to get the inclusion/exclusion flags
using FOnGetIncludeExcludeFilter = TDelegate<void(EAnimNextExportedVariableFlags& OutFlagInclusionFilter, EAnimNextExportedVariableFlags& OutFlagExclusionFilter)>;

// Fired when the user picks a sub-property leaf from inside a struct variable.
// SubPropertyPath contains the chain of FNames from the top-level variable to the leaf.
using FOnSubPropertyVariablePicked = TDelegate<void(
	const FAnimNextSoftVariableReference& /*TopLevelVar*/,
	const TArray<FName>&                  /*SubPropertyPath*/,
	const FAnimNextParamType&             /*LeafType*/)>;

struct FVariablePickerArgs
{
	FVariablePickerArgs() = default;

	// Delegate used to signal whether selection has changed
	FSimpleDelegate OnSelectionChanged;

	// Delegate called when a single variable has been picked
	FOnVariablePicked OnVariablePicked;

	// Delegate called to filter variables for display to the user
	FOnFilterVariable OnFilterVariable;

	// Delegate called to filter variables by type for display to the user (RigVM registry checks, pin constraints, etc.)
	// Applied as an additional gate on top of CompatibleTypes when both are set.
	FOnFilterVariableType OnFilterVariableType;

	// If non-empty, the widget handles type-compat filtering and struct expansion internally.
	// A variable passes if its type is directly compatible with any entry, or (with struct expansion)
	// if it contains a compatible leaf. bAllowStructExpansion is auto-enabled when this is set.
	TArray<FAnimNextParamType> CompatibleTypes;
	
	// A list of variable scopes that should be filtered out.
	// An empty list excludes nothing.
	TArray<EUAFVariableScope> ExcludedScopes;

	// Output bindings copy the bindable value into the picked variable, reversing compatibility.
	bool bIsOutputBinding = false;

	// Shared by whole-variable selection and nested struct leaves.
	UAFEDITOR_API bool IsTypeCompatible(const FAnimNextParamType& InType) const;

	// True if InType is compatible and OnFilterVariableType accepts it.
	bool IsPickableType(const FAnimNextParamType& InType) const;

	// True if InStruct contains a pickable leaf at any depth.
	bool HasPickableStructMember(const UScriptStruct* InStruct) const;

	// True if bAllowStructExpansion is set or CompatibleTypes is not empty.
	bool AllowsStructExpansion() const
	{
		return bAllowStructExpansion || CompatibleTypes.Num() > 0;
	}

	// Delegate called to determined context sensitivity
	FOnIsContextSensitive OnIsContextSensitive;

	// Delegate called when context sensitivity changes
	FOnContextSensitivityChanged OnContextSensitivityChanged;

	// Delegate called to get the inclusion/exclusion flags
	FOnGetIncludeExcludeFilter OnGetIncludeExcludeFilter;

	// Default filter for AnimNext export flags to be used for variable list population (used if OnGetIncludeExcludeFilter is not overriden)
	EAnimNextExportedVariableFlags FlagInclusionFilter = EAnimNextExportedVariableFlags::Declared | EAnimNextExportedVariableFlags::Public;
	EAnimNextExportedVariableFlags FlagExclusionFilter = EAnimNextExportedVariableFlags::Referenced;

	// Whether the search box should be focused on widget creation
	bool bFocusSearchWidget = true;

	// Fired when the user selects a sub-property leaf from inside a struct variable.
	FOnSubPropertyVariablePicked OnSubPropertyVariablePicked;

	// If true, struct-type variables that contain at least one compatible sub-property
	// appear in the list as expandable nodes.
	bool bAllowStructExpansion = false;
	
	// ExcludeScope accepts any comma-separated combination of Input, Internal, Local and Output.
	// Input-reference types ignore this metadata; their inclusion filter requires Input.
	void SetExcludedScopesFromMetadata(const FString& InExcludeScopeString, bool bInputVariableReference = false);
	bool IsScopeAllowed(EAnimNextExportedVariableFlags InFlags) const;
	bool RequiresScopeFlags() const;
	bool RequiresOutputFlags() const;
};

// True if InReference belongs to one of InAssets or to a native shared variables struct one of them uses.
// A struct counts when an asset reaches it directly or through shared variables assets.
UAFEDITOR_API bool IsVariableOwnedByAssets(const FAnimNextSoftVariableReference& InReference, TConstArrayView<TWeakObjectPtr<const UUAFRigVMAsset>> InAssets);

// True if InReference belongs to one of InAssets or to a native shared variables struct a loaded one uses.
UAFEDITOR_API bool IsVariableOwnedByAssets(const FAnimNextSoftVariableReference& InReference, TConstArrayView<FAssetData> InAssets);

}
