// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Containers/ArrayView.h"
#include "Misc/Optional.h"
#include "Templates/Function.h"
#include "HAL/Platform.h"
#include "UObject/NameTypes.h"
#include "Variables/AnimNextVariableReference.h"
#include "StructUtils/InstancedStruct.h"
#include "Misc/NotNull.h"
#include "WorkspaceNavigation.h"

#define UE_API UAFUNCOOKEDONLY_API

class UAbstractSkeletonLabelCollection;
class UObject;
class UStruct;
class UScriptStruct;
class FProperty;
struct FAnimNextFunctionReference;
struct FAnimNextParamType;
struct FBindableValueBase;
struct FBindableOutputBase;
struct FUAFOutputPropertyBinding;
struct FRigVMGraphFunctionArgument;
struct FRigVMGraphFunctionHeader;
struct FUAFFunctionArgument;
struct FUAFFunctionCall;
struct FUAFLabelReference;
struct FUAFPropertyBinding;
struct FInstancedStruct;
enum class EUAFBindingSourceType : uint8;
enum class EAnimNextExportedVariableFlags : uint32;
namespace EMessageSeverity { enum Type : int; }

// Type-driven editor traversal of an asset's binding properties.
namespace UE::UAF::UncookedOnly
{
	enum class EBindingValidationResult : uint8
	{
		Valid,
		FunctionNotFound,
		FunctionIncompatible,
		FunctionArgumentsInvalid,
		FunctionNestingTooDeep,
		FunctionNotCallableCrossAsset,
		VariableNotFound,
		VariableIncompatible,
		VariableNotVisibleCrossAsset,
		SubPropertyNotFound,
		VariableNotWritable,
		MissingSharedVariableDependency,
		CircularSharedVariableDependency,
	};

	// Context for a visited binding property
	struct FUAFBindingSite
	{
		// The reported bindable and its concrete type, or null when the reported value is not a bindable.
		// Visit bindables and read their binding to find which bindable a binding belongs to.
		UAFUNCOOKEDONLY_API const FBindableValueBase* GetOwningBindable() const;
		const UScriptStruct* GetBindableType() const { return BindableType; }

		// How the reported bindable sources its value.
		// Unset when the reported value is not a bindable or has no binding.
		UAFUNCOOKEDONLY_API TOptional<EUAFBindingSourceType> GetBindingType() const;

		// Owning object for this bindable-instance (root object provided to visitor pattern)
		const UObject* GetOwningObject() const { return OwningObject; }

		// "OwnerName.Property.Path" for diagnostics; the owner name alone when there is no sub-path.
		UAFUNCOOKEDONLY_API FString GetBindablePath() const;

		const FProperty* GetProperty() const { return Property; }

		const FBindableValueBase* OwningBindable = nullptr;
		const FBindableOutputBase* OwningOutput = nullptr;
		const UScriptStruct* BindableType = nullptr;
		const UObject* OwningObject = nullptr;

		// Property path from OwningObject down to the reported value
		FString PropertyPath;

		// FProperty holding the reported value, nullptr for a pin-struct root.
		const FProperty* Property = nullptr;

		// Optional: if unset it will fall back to FWorkspaceNavigationRequest::MakeForDetails
		TFunction<TInstancedStruct<FWorkspaceNavigationRequest>()> BuildNavigationRequest;
	};

	using FBindableVisitor = TFunctionRef<void(const void* NodeMemory, const FUAFBindingSite& Site)>;

	// Description of a specific variable reference its location (Site)
	struct FUAFVariableReferenceSite
	{
		// The current variable reference value at this location.
		FAnimNextVariableReference Reference;

		// The owning object that holds this reference (URigVMVariableNode for a node ref, the pin-hosting node or live UObject for a binding ref).
		const UObject* OwningObject = nullptr;

		// Location within OwningObject: a property path for binding refs, a value-pin path for variable-node refs.
		FString ReferencePath;

		// The specific bindable instance a binding ref is held by.
		const FBindableValueBase* OwningBindable = nullptr;
		const FBindableOutputBase* OwningOutput = nullptr;

		// How the reference is used (Read/Write), for export.
		EAnimNextExportedVariableFlags Flags = {};
	};

	using FVariableReferenceVisitor = TFunctionRef<void(const FUAFVariableReferenceSite&)>;

	struct BindingPropertyUtils
	{
		// Walk an object/struct's properties, reporting each binding property whose (sub)type is InMatchType.
		static UAFUNCOOKEDONLY_API void Visit(const UObject& InObject, const UStruct* InMatchType, FBindableVisitor InVisitor, const UObject* InOwningObject = nullptr);
		static UAFUNCOOKEDONLY_API void Visit(const FInstancedStruct& InInstancedStruct, const UStruct* InMatchType, FBindableVisitor InVisitor, const UObject* InOwningObject = nullptr);

		// Conservative static test: could a value of InStructType, walked the way Visit walks it, ever
		// reach InMatchType? Over-approximates (never false-negative) so callers can skip the expensive
		// ImportText+Visit for pins that provably can't hold a match. Answer depends only on struct
		// layout, so callers should cache it per struct.
		static UAFUNCOOKEDONLY_API bool CanContainMatchType(const UScriptStruct* InStructType, const UStruct* InMatchType);

		// Exports the value of InProperty at InValue as text for a RigVM pin default.
		// A value that can hold a bindable is exported against itself, so an empty binding is still written and clears the pin's binding.
		static UAFUNCOOKEDONLY_API FString ExportPinDefaultText(TNotNull<const FProperty*> InProperty, TNotNull<const uint8*> InValue);

		// Resolves InPropertyPath to the bindable it points at, or null if the path doesn't end at one.
		static UAFUNCOOKEDONLY_API FBindableValueBase* ResolvePathToBindable(void* InContainerMemory, const UStruct* InContainerStruct, const FString& InPropertyPath);
		static UAFUNCOOKEDONLY_API FBindableOutputBase* ResolvePathToOutputBindable(
			void* InContainerMemory,
			const UStruct* InContainerStruct,
			const FString& InPropertyPath);

		// Re-stamps every function reference (standalone or inside a binding) still holding a legacy variant Guid
		// onto the function's identity Guid, and re-aims a reference whose Guid names none of its loaded owner's functions
		// onto the owner's same-named function (FUtils::RepairFunctionReferenceByNameOnOwner). Includes SkipBindingTraversal
		// properties such as baked anim node descs. Returns the number of references changed.
		static UAFUNCOOKEDONLY_API int32 ReStampStaleFunctionReferences(UObject& InObject);
		static UAFUNCOOKEDONLY_API int32 ReStampStaleFunctionReferences(const UStruct* InStructType, void* InStructMemory);

		// Copied label collections keyed to the collections they were duplicated from
		using FLabelCollectionSources = TMap<const UAbstractSkeletonLabelCollection*, const UAbstractSkeletonLabelCollection*>;

		// Re-points a label reference that names a copied collection but still carries the source collection's label Guid onto the
		// copy's Guid for the same-named label: a duplicate keeps every label's name and PostDuplicate regenerates the Guids.
		// False when the reference names no copied collection or its Guid is not one of the source's.
		static UAFUNCOOKEDONLY_API bool TranslateLabelReferenceFromDuplicateSource(FUAFLabelReference& InOutReference, const FLabelCollectionSources& InSources);

		// The same for every label reference inside a struct, SkipBindingTraversal properties (baked anim node descs) included.
		// Returns the number of references changed.
		static UAFUNCOOKEDONLY_API int32 RemapLabelReferencesToDuplicatedCollections(const UStruct* InStructType, void* InStructMemory, const FLabelCollectionSources& InSources);

#if WITH_EDITOR
		// The same for the copied label binding assets of an Advanced Copy, given its source -> copy object map (one per package):
		// reference consolidation re-pointed their bindings to the copied collections while the Guids stayed the source's.
		// Returns the number of bindings changed.
		static UAFUNCOOKEDONLY_API int32 RemapLabelBindingsToDuplicatedCollections(const TArray<TMap<TSoftObjectPtr<UObject>, TSoftObjectPtr<UObject>>>& InDuplicatedObjects);
#endif

		// Rebuilds InOutCall's arguments to match its function's inputs, in declaration order.
		// An input keeps the old argument with its name.
		// An input with no such argument keeps the old argument at its position, if no input has that argument's name.
		// A kept argument must still have the input's type, otherwise the input gets its pin default.
		// A call with no function loses its arguments, and a call whose function can't be found keeps them.
		// Returns whether the arguments changed.
		static UAFUNCOOKEDONLY_API bool RegenerateFunctionArguments(FUAFFunctionCall& InOutCall);

		// Whether the caller has to supply a value for InArgument, as opposed to an output, an execute context pin, or a variable the function reads for itself.
		// This decides which inputs get an FUAFFunctionArgument, so anything that shows a function's arguments must use it too.
		static UAFUNCOOKEDONLY_API bool IsCallerSuppliedInput(const FRigVMGraphFunctionArgument& InArgument);

		// The value a new argument for InInput starts with, which is InInput's pin default in a bindable of InInput's type.
		// Empty when InInput's type has no bindable.
		static UAFUNCOOKEDONLY_API TInstancedStruct<FBindableValueBase> MakeDefaultArgumentValue(const FRigVMGraphFunctionArgument& InInput);

		/**
		 * Re-aims every function reference in the object onto the duplicate's function identities (the duplicate-path counterpart
		 * of ReStampStaleFunctionReferences). Returns the number rewritten.
		 */
		static UAFUNCOOKEDONLY_API int32 RemapDuplicatedFunctionReferenceGuids(UObject& InObject, const TMap<FGuid, FGuid>& InFunctionGuidOldToNew, const TMap<FGuid, FRigVMGraphFunctionHeader>& InPublishedHeaders, const UUAFRigVMAsset* InPreferredAsset = nullptr);
		static UAFUNCOOKEDONLY_API int32 RemapDuplicatedFunctionReferenceGuids(const UStruct* InStructType, void* InStructMemory, const TMap<FGuid, FGuid>& InFunctionGuidOldToNew, const TMap<FGuid, FRigVMGraphFunctionHeader>& InPublishedHeaders, const UUAFRigVMAsset* InPreferredAsset = nullptr);

		struct Validation
		{
			// Validates whether the function exists and is valid to call from InUsingObject,
			static UE_API EBindingValidationResult ValidateFunctionReference(const FAnimNextFunctionReference& InFunction, const UObject* InUsingAsset, FName* OutResolvedFunctionName = nullptr);

			// Validates whether InCall's function exists, its arguments match its inputs and don't nest too deeply, and it is valid to call from InUsingAsset.
			// The function's outputs are not checked, so this suits calls that discard them.
			static UE_API EBindingValidationResult ValidateFunctionCall(const FUAFFunctionCall& InCall, const UObject* InUsingAsset, FName* OutResolvedFunctionName = nullptr);

			// Validates whether the function has a single output signature, the output matches the required target-type, InCall's arguments match its inputs and don't nest too deeply, and it is valid to call from InUsingAsset. Sets OutSourceType to resolved source value type (the function return type)
			static UE_API EBindingValidationResult ValidateFunctionBinding(const FUAFFunctionCall& InCall, const FAnimNextParamType& InTargetType, const UObject* InUsingAsset, FName* OutResolvedFunctionName = nullptr, FAnimNextParamType* OutSourceType = nullptr);

			// Validates whether a property binding (variable / sub-property / function source) is resolvable from within InUsingAsset. Sets OutSourceType to resolved source value type (binding type return type).
			static UE_API EBindingValidationResult ValidatePropertyBinding(const FUAFPropertyBinding& InBinding, const FAnimNextParamType& InTargetType, const UObject* InUsingAsset, FName* OutResolvedFunctionName = nullptr, FAnimNextParamType* OutSourceType = nullptr);

			// Whether the function has a single output signature and return type matches (or coerces to) InTargetType.
			static UE_API bool CanFunctionBindToType(const FRigVMGraphFunctionHeader& InHeader, const FAnimNextParamType& InTargetType);

			// Whether InArguments has exactly one argument for each of the function's inputs, matched by name and exact value type, and no other arguments.
			static UE_API bool AreFunctionArgumentsValid(const FRigVMGraphFunctionHeader& InHeader, TConstArrayView<FUAFFunctionArgument> InArguments);

			// Returns the underlying value type a bindable function provides (currently type of its single output value)
			static UE_API FAnimNextParamType GetFunctionReturnType(const FRigVMGraphFunctionHeader& InHeader);

			// Returns the underlying binding its value type variable type / sub-property leaf / function return)
			static UE_API FAnimNextParamType GetBindingValueType(const FUAFPropertyBinding& InBinding);

			// Returns the live editor type of an Output destination, including restricted struct paths.
			static UE_API FAnimNextParamType GetBindingValueType(const FUAFOutputPropertyBinding& InBinding);

			static UE_API FText ResultToText(EBindingValidationResult InResult);

			// How InResult is reported when the asset compiles. An error stops the asset compiling.
			static UE_API EMessageSeverity::Type GetSeverity(EBindingValidationResult InResult);

			static UE_API EBindingValidationResult ValidateOutputPropertyBinding(
				const FUAFOutputPropertyBinding& InBinding,
				const FAnimNextParamType& InValueType,
				const UObject* InUsingAsset);

		private:
			static EBindingValidationResult ValidateVariableReference(
				const FAnimNextVariableReference& InVariable,
				const UObject* InUsingAsset,
				FAnimNextParamType& OutVariableType);

			// Reads and writes require the same explicit provider imports. References
			// to this asset need none; non-UAF/unknown owning contexts defer this check.
			static EBindingValidationResult ValidateVariableDependency(const FAnimNextVariableReference& InVariable, const UObject* InUsingAsset);

			// Validates whether the function is valid to call from InUsingObject
			static EBindingValidationResult ValidateFunctionAccessibility(const FAnimNextFunctionReference& InFunction, const FRigVMGraphFunctionHeader& InHeader, const UObject* InUsingAsset);
		};

	private:
		static void VisitStruct(const UStruct* InStructType, const void* InStructMemory, const UStruct* InMatchType, const FBindableVisitor& InVisit, const FUAFBindingSite& InSite, bool bInVisitSkippedProperties);
		static void HandleBindingProperty(const UStruct* InStructType, const void* InStructMemory, const UStruct* InMatchType, const FBindableVisitor& InVisit, const FUAFBindingSite& InSite, bool bInVisitSkippedProperties);
	};
}

#undef UE_API
