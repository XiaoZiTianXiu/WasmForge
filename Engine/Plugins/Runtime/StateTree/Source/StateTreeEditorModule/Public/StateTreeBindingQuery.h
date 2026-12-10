// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "PropertyBindingTypes.h"
#include "PropertyBindingBindingCollection.h"
#include "StateTreeEditorResult.h"
#include "StateTreeEditorTypes.h"
#include "Misc/Optional.h"
#include "StateTreeBindingQuery.generated.h"

#define UE_API STATETREEEDITORMODULE_API

class FProperty;
class IPropertyBindingBindingCollectionOwner;
class IStateTreeEditorPropertyBindingsOwner;
class UStateTreeEditorData;
class UStateTreeState;
struct FPropertyBindingPath;

/** Compatibility grade and diagnostics for a StateTree property binding. */
USTRUCT(meta = (PythonType))
struct FStateTreeBindingCompatibilityResult : public FStateTreeEditorDiagnostics
{
	GENERATED_BODY()

	[[nodiscard]] static FStateTreeBindingCompatibilityResult MakeCompatible(EPropertyCompatibility InCompatibility = EPropertyCompatibility::Compatible)
	{
		checkf(InCompatibility == EPropertyCompatibility::Compatible || InCompatibility == EPropertyCompatibility::Promotable,
			TEXT("A compatible binding result must describe an exact match or a supported promotion."));
		FStateTreeBindingCompatibilityResult Result;
		Result.Compatibility = InCompatibility;
		return Result;
	}

	[[nodiscard]] static FStateTreeBindingCompatibilityResult MakeIncompatible(const FText& InMessage)
	{
		FStateTreeBindingCompatibilityResult Result;
		Result.Messages.Emplace(EMessageSeverity::Error, nullptr, FStateTreeBindableStructDesc(), InMessage);
		return Result;
	}

	/** Both exact matches and numeric promotions can be bound. */
	bool IsCompatible() const
	{
		return Compatibility != EPropertyCompatibility::Incompatible;
	}

	UPROPERTY(meta = (PythonReadOnly))
	EPropertyCompatibility Compatibility = EPropertyCompatibility::Incompatible;
};

/** StateTree property-binding compatibility and target eligibility. */
namespace UE::StateTree::Editor::Bindings
{
	/** Lists property addresses, descending into value structs, not objects, containers or node structs. Unset depth is unlimited; 1 is top-level only. */
	[[nodiscard]] UE_API TArray<FPropertyBindingPath> GetBindableProperties(
		const IStateTreeEditorPropertyBindingsOwner& InEditorData, FGuid InStructID, TOptional<int32> InMaxDepth = {});

	/** Lists compatible sources in scope, exact matches before promotions. Function options identify templates; whole-task listener options require an explicit completion condition before writing. */
	[[nodiscard]] UE_API TArray<FStateTreeBindingEndpoint> GetBindingOptions(
		const IStateTreeEditorPropertyBindingsOwner& InEditorData,
		const FPropertyBindingPath& InTargetPath,
		bool bInExactOnly = false,
		TOptional<int32> InMaxDepth = {});

	/**
	 * Validates before writing. Output direction follows target usage; task-completion bindings require an explicit condition.
	 * Reapplying a stored function binding rechecks copy compatibility; SetBinding preserves the existing graph on success or refusal.
	 */
	[[nodiscard]] UE_API FStateTreeEditorResult CanBind(const IStateTreeEditorPropertyBindingsOwner& InEditorData, const FStateTreePropertyPathBinding& InBinding);

	/** Checks selectable source scope and accessibility, allowing UI traversal into children. Existing function instances are not new sources. */
	[[nodiscard]] UE_API bool CanUseBindingSource(const IStateTreeEditorPropertyBindingsOwner& InEditorData, const FPropertyBindingPath& InSourcePath, const FPropertyBindingPath& InTargetPath);

	/** Finds an exact target binding. The pointer is invalidated when the collection changes. */
	[[nodiscard]] UE_API const FStateTreePropertyPathBinding* FindBinding(const IStateTreeEditorPropertyBindingsOwner& InEditorData, const FPropertyBindingPath& InTargetPath);

	/** Copies the asset's bindings, optionally restricted to targets in InState. */
	[[nodiscard]] UE_API TArray<FStateTreePropertyPathBinding> GetBindings(const UStateTreeEditorData& InEditorData, const UStateTreeState* InState = nullptr);

	/** Validates and replaces a target's binding, then notifies the owner. Caller owns the undo transaction. */
	[[nodiscard]] UE_API FStateTreeEditorResult SetBinding(IStateTreeEditorPropertyBindingsOwner& InEditorData, const FStateTreePropertyPathBinding& InBinding);

	/** Validates a finalized promotion descriptor using a temporary parameter value, without changing the owner. */
	[[nodiscard]] UE_API FStateTreeEditorResult CanBindToNewParameter(const IStateTreeEditorPropertyBindingsOwner& InEditorData, FGuid InParameterID, const UE::PropertyBinding::FPropertyCreationDescriptor& InProperty, const FPropertyBindingPath& InTargetPath);

	/**
	 * Creates a parameter from the target's type and current value in the parameter bag InParameterID, then binds the target to it,
	 * as the details panel's Promote to Parameter does: a property reference gets a parameter of its single referenced type, and types
	 * the parameter type picker cannot show or NoPromoteToParameter targets are refused. A None name uses the property's name; the
	 * created name is made unique. Validates before changing anything. Caller owns the undo transaction.
	 * @param OutParameterPath the created parameter's address on success, otherwise empty.
	 */
	[[nodiscard]] UE_API FStateTreeEditorResult PromoteToParameter(
		IStateTreeEditorPropertyBindingsOwner& InEditorData,
		const FPropertyBindingPath& InTargetPath,
		FGuid InParameterID,
		FName InParameterName,
		FPropertyBindingPath& OutParameterPath);

	/**
	 * Replaces a target with a processed clipboard graph, retaining function values and instance IDs. Caller owns the transaction.
	 * Validates the root binding only; dependency bindings are trusted to have been processed by the clipboard importer.
	 * Rejects function identities owned by another target; process the clipboard again before importing to a different target.
	 */
	[[nodiscard]] UE_API FStateTreeEditorResult ImportBindings(UStateTreeEditorData& InEditorData, TConstArrayView<FStateTreePropertyPathBinding> InBindings, const FPropertyBindingPath& InTargetPath);

	/**
	 * Removes bindings matching the target search mode and their owned function instances, then notifies the owner.
	 * Bindings targeting those function instances remain until RemoveInvalidBindings runs.
	 */
	[[nodiscard]] UE_API FStateTreeEditorResult ClearBinding(IStateTreeEditorPropertyBindingsOwner& InEditorData, const FPropertyBindingPath& InTargetPath, FPropertyBindingBindingCollection::ESearchMode InSearchMode = FPropertyBindingBindingCollection::ESearchMode::Includes);

	/** Tests whole-struct copies and task-completion sources for delegate listeners. */
	[[nodiscard]] UE_API bool AreStructAndPropertyCompatible(const UStruct* InSourceStruct, const FProperty& InTargetProperty);

	/** Output usage is inherited from the first property in the path, matching the details panel. */
	[[nodiscard]] UE_API bool IsOutputBindingTarget(const IStateTreeEditorPropertyBindingsOwner& InEditorData, const FPropertyBindingPath& InTargetPath);

	/** Uses internal names and array indices for FromString; instance-type metadata is not serialized. */
	[[nodiscard]] UE_API FString PathToScriptString(const FPropertyBindingPath& InPath);
	/** Describes an address using a script-readable owner ID and path. */
	[[nodiscard]] UE_API FStateTreeBindingEndpoint MakeEndpoint(const IStateTreeEditorPropertyBindingsOwner& InEditorData, const FPropertyBindingPath& InPath);
	/** Describes a stored binding, including its copy grade and editor display text. */
	[[nodiscard]] UE_API FStateTreeBindingInfo MakeBindingInfo(const IStateTreeEditorPropertyBindingsOwner& InEditorData, const FStateTreePropertyPathBinding& InBinding);

	/** Resolves the leaf's type. OutValue is cleared on failure and may be null for an unavailable object. */
	[[nodiscard]] UE_API const FProperty* ResolveLeafProperty(const IStateTreeEditorPropertyBindingsOwner& InEditorData, const FPropertyBindingPath& InPath, const void** OutValue = nullptr);

	/**
	 * @return whether InTargetPath can receive a binding, with a diagnostic on refusal.
	 * @note Node definitions only support property refs and delegate listeners.
	 * @note Usage is inherited from the first property in the path; Input and Context only bind at that level.
	 */
	[[nodiscard]] UE_API FStateTreeEditorResult CanBeBindingTarget(
		const IPropertyBindingBindingCollectionOwner& InBindingsOwner,
		const FPropertyBindingPath& InTargetPath);

	/** Returns the copy compatibility without constructing refusal diagnostics, for candidate filtering. */
	[[nodiscard]] UE_API EPropertyCompatibility GetPropertyCompatibility(
		const FProperty& InSourceProperty,
		const FProperty& InTargetProperty,
		const void* InSourceValue,
		const void* InTargetValue);

	/** Returns output-to-destination compatibility without constructing refusal diagnostics. */
	[[nodiscard]] UE_API EPropertyCompatibility GetOutputPropertyCompatibility(
		const FProperty& InOutputProperty,
		const FProperty& InDestinationProperty);

	/**
	 * @return compatibility of a source value copied into the target, with diagnostics when incompatible.
	 * @note AnyEnum and PropertyRef targets require InTargetValue; unavailable values are incompatible.
	 * @note For output bindings use AreOutputPropertiesCompatible.
	 */
	[[nodiscard]] UE_API FStateTreeBindingCompatibilityResult ArePropertiesCompatible(
		const FProperty& InSourceProperty,
		const FProperty& InTargetProperty,
		const void* InSourceValue,
		const void* InTargetValue);

	/**
	 * @param InOutputProperty the node's Output property, which the copy reads from.
	 * @param InDestinationProperty where the output is written, usually a tree or state parameter.
	 * @return compatibility of the output copied into its destination, with diagnostics when incompatible.
	 * @note Delegate and property-ref structs cannot participate in output bindings.
	 */
	[[nodiscard]] UE_API FStateTreeBindingCompatibilityResult AreOutputPropertiesCompatible(
		const FProperty& InOutputProperty,
		const FProperty& InDestinationProperty);

	/** Returns whether the property supplies a StateTree delegate event. Null properties return false. */
	[[nodiscard]] UE_API bool IsDelegateDispatcherProperty(const FProperty* InProperty);

	/** Returns whether the property listens for a StateTree delegate event. Null properties return false. */
	[[nodiscard]] UE_API bool IsDelegateListenerProperty(const FProperty* InProperty);
}

#undef UE_API
