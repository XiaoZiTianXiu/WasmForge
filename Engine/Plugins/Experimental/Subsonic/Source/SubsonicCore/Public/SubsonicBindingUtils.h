// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#pragma once

#include "Containers/ArrayView.h"
#include "Containers/Map.h"
#include "Delegates/Delegate.h"
#include "Delegates/DelegateBase.h"
#include "Delegates/DelegateCombinations.h"
#include "SubsonicHandles.h"
#include "Templates/Casts.h"
#include "Templates/IsTObjectPtr.h"
#include "UObject/Class.h"
#include "UObject/UnrealType.h"

#include <type_traits>


#define UE_API SUBSONICCORE_API

namespace UE::Subsonic::Core
{
	namespace BindingUtils
	{
		// Returns true when a value typed as FromBag can be assigned into ToAction. Accepts:
		//   * exact-type match (FProperty::SameType),
		//   * FObjectPropertyBase widening (BagObj->PropertyClass IsChildOf ActionObj->PropertyClass),
		//   * FFloatProperty <-> FDoubleProperty in either direction (a real-valued conversion happens
		//     at copy time; see CopyCompatibleValue).
		// Does not currently handle inner-type variance for container properties (TArray, etc.).
		// Callers must use CopyCompatibleValue (not raw FProperty::CopyCompleteValue) when types may
		// differ, since CopyCompleteValue is a strict, size-based memcpy.
		UE_INTERNAL UE_API bool ArePropertiesBindingCompatible(const FProperty* FromBag, const FProperty* ToAction);

		// Copies the value at FromAddr (typed as FromProp) into ToAddr (typed as ToProp), applying
		// a narrowing/widening conversion when the types differ but binding compatibility allows it.
		// Supported pairs match ArePropertiesBindingCompatible:
		//   * exact-type match  -> ToProp->CopyCompleteValue(ToAddr, FromAddr),
		//   * FObjectPropertyBase widening -> CopyCompleteValue (pointer copy is type-stable),
		//   * FFloatProperty <-> FDoubleProperty -> read via the source's typed getter, cast, write
		//     via the destination's typed setter.
		// Returns false if the property pair isn't supported. Centralises the conversion semantics so
		// the runtime overlay and the editor's bind-time seed apply identical rules.
		UE_INTERNAL UE_API bool CopyCompatibleValue(const FProperty* FromProp, const void* FromAddr, const FProperty* ToProp, void* ToAddr);

		// Compile-time type compatibility check used by FSubsonicEventActionBase::GetParameter to verify
		// a runtime FProperty matches a requested template DataType. Mirrors the SetValue dispatch in
		// FSubsonicParameterStore plus the object-subclass fallback from ArePropertiesBindingCompatible:
		//   * fundamental types (bool/uint8/int32/int64/float/double/FName/FString) match exactly,
		//   * TObjectPtr<T> / T* match an FObjectProperty whose PropertyClass IsChildOf T,
		//   * USTRUCT T matches an FStructProperty whose Struct == T::StaticStruct(),
		//   * unsupported DataTypes fail at compile time via static_assert.
		// This check is the gate for GetParameter's direct pointer return -- by contract a `const T*`
		// must point into actual T-typed memory. Cross-width matches (e.g. FFloatProperty against
		// DataType=double) are intentionally rejected; callers needing cross-width should go through
		// FSubsonicEventActionBase::ResolveParameter, which copies and converts via CopyCompatibleValue.
		template <typename DataType>
		bool IsPropertyCompatibleWithType(const FProperty* Property)
		{
			if (!Property)
			{
				return false;
			}

			if constexpr (std::is_same_v<DataType, bool>)
			{
				return CastField<FBoolProperty>(Property) != nullptr;
			}
			else if constexpr (std::is_same_v<DataType, uint8>)
			{
				return CastField<FByteProperty>(Property) != nullptr;
			}
			else if constexpr (std::is_same_v<DataType, int32>)
			{
				return CastField<FIntProperty>(Property) != nullptr;
			}
			else if constexpr (std::is_same_v<DataType, int64>)
			{
				return CastField<FInt64Property>(Property) != nullptr;
			}
			else if constexpr (std::is_same_v<DataType, float>)
			{
				return CastField<FFloatProperty>(Property) != nullptr;
			}
			else if constexpr (std::is_same_v<DataType, double>)
			{
				return CastField<FDoubleProperty>(Property) != nullptr;
			}
			else if constexpr (std::is_same_v<DataType, FName>)
			{
				return CastField<FNameProperty>(Property) != nullptr;
			}
			else if constexpr (std::is_same_v<DataType, FString>)
			{
				return CastField<FStrProperty>(Property) != nullptr;
			}
			else if constexpr (TIsTObjectPtr<DataType>::Value)
			{
				using ElementType = typename DataType::ElementType;
				const FObjectProperty* ObjectProp = CastField<FObjectProperty>(Property);
				return ObjectProp != nullptr
					&& ObjectProp->PropertyClass != nullptr
					&& ObjectProp->PropertyClass->IsChildOf(ElementType::StaticClass());
			}
			else if constexpr (std::is_pointer_v<DataType>
				&& std::is_base_of_v<UObject, std::remove_pointer_t<DataType>>)
			{
				using ElementType = std::remove_pointer_t<DataType>;
				const FObjectProperty* ObjectProp = CastField<FObjectProperty>(Property);
				return ObjectProp != nullptr
					&& ObjectProp->PropertyClass != nullptr
					&& ObjectProp->PropertyClass->IsChildOf(ElementType::StaticClass());
			}
			else if constexpr (requires { DataType::StaticStruct(); })
			{
				const FStructProperty* StructProp = CastField<FStructProperty>(Property);
				return StructProp != nullptr && StructProp->Struct == DataType::StaticStruct();
			}
			else
			{
				static_assert(sizeof(DataType) == 0,
					"IsPropertyCompatibleWithType: unsupported DataType. Supported: bool, uint8, int32, int64, "
					"float, double, FName, FString, TObjectPtr<T>, T* (T derived from UObject), and USTRUCT types.");
				return false;
			}
		}

		// Result of resolving a property name against a reflected container. Property is the
		// FProperty whose type determines compatibility; ValueAddress is the field's memory
		// (already at the value offset). Both fields are null when no match was found.
		struct FResolvedActionProperty
		{
			const FProperty* Property = nullptr;
			const void* ValueAddress = nullptr;
		};

		// Joins the given FName segments with '.' separators into a single FName suitable
		// for ResolvePropertyByPath / FSubsonicEventActionBase::GetParameter. Empty input
		// returns NAME_None; a single segment is returned unchanged.
		// Intended use: cache the result in a callsite-local static so the joined name is
		// interned once and subsequent lookups are direct.
		UE_INTERNAL UE_API FName MakePathName(TConstArrayView<FName> Segments);

		// Resolves a property by an explicit, dot-qualified path against an arbitrary reflected
		// container. Each segment names a UPROPERTY at the current container; non-final segments
		// must be FStructProperty, into which the walk descends. When a non-final segment lands
		// on an FInstancedPropertyBag, the next segment is looked up as a bag entry; if that
		// entry is itself a FStructProperty and more path segments follow, the walk continues
		// into the entry's struct value memory.
		// Examples:
		//   "Volume"                          -> direct UPROPERTY on the owning struct.
		//   "Context.Sound"                   -> Sound UPROPERTY on the FGeneratorSourceContext field.
		//   "Context.SourceParameters.Volume" -> Volume bag entry inside the SourceParameters bag.
		//   "Bag.Velocity.X"                  -> X field of a struct-typed (FVector) bag entry "Velocity".
		// Used by FSubsonicEventActionBase::GetParameter so the runtime fallback is unambiguous --
		// names without dots are looked up only on the top-level owning struct (no DFS, no bag
		// descent), and dot-qualified paths reach exactly one specific location.
		UE_INTERNAL UE_API FResolvedActionProperty ResolvePropertyByPath(const void* ContainerPtr, const UScriptStruct* OwningStruct, FName PropertyName);

#if WITH_EDITOR
		// Response returned by OnStaleBindingsDetected to indicate whether to remove all stale
		// bindings (proceeding with the parameter structural change), revert the change, or rebind
		// stale bindings to a renamed parameter (where applicable).
		enum class EStaleBindingResponse : uint8
		{
			RemoveBindings,
			Revert,
			Rebind
		};

		// Represents minimal information required to locate a stale binding entry.
		struct FStalePropertyHandle
		{
			// Action containing stale binding.
			FActionHandle Action;

			// Name of property on action that is stale
			FName Property;
		};

		// Map of stale parameter name to action pointing to stale property
		using FStaleBindingsMap = TMap<FName, TArray<FStalePropertyHandle>>;

		// Fired when a structural parameter change (type or name change) creates stale editor bindings.
		DECLARE_MULTICAST_DELEGATE_TwoParams(FOnStaleBindingsDetected, const FStaleBindingsMap&, EStaleBindingResponse&);

		// Resolves a bound property (at action level or underlying referenced bag/struct, value, etc.) name to its
		// FProperty + writable address on a specific action instance. Searches the action struct's direct UPROPERTYs
		// first, then descends into nested USTRUCT fields (e.g. FGeneratorSourceParameterStore wrappers) to find any
		// FInstancedPropertyBag whose runtime bag exposes a property of the given name. Returns the first match;
		// bag entries are reported with the bag's runtime FProperty.
		UE_INTERNAL UE_API FResolvedActionProperty ResolveProperty(const void* ContainerPtr, const UScriptStruct* OwningStruct, FName PropertyName);

		// For a stale parameter name, finds a likely rename candidate in the current bags: a parameter
		// with a compatible type that is not already referenced by any existing binding on the affected
		// actions. Returns NAME_None if no unique candidate is found.
		UE_INTERNAL UE_API FName FindRenameCandidate(const FSubsonicEventCollectionDefinition& Definition, FName OldParamName, const TArray<FStalePropertyHandle>& StaleEntries);

		// Returns map of parameter names to stale binding entries for bindings that are no longer valid
		// (parameter removed or type no longer matches). Checks event-level bags first, then collection-level.
		UE_INTERNAL UE_API TMap<FName, TArray<FStalePropertyHandle>> FindStaleBindings(const FSubsonicEventCollectionDefinition& Definition, const FCollectionHandle& ParentHandle);

		// Prompts the user to handle stale bindings caused by a parameter rename or removal.
		// Detects rename candidates and shows either a 3-option (rename/remove/revert) or 2-option
		// (remove/revert) dialog. Sets OutResponse accordingly.
		UE_INTERNAL UE_API void PromptForStaleBindings(const FSubsonicEventCollectionDefinition& Definition, const FStaleBindingsMap& StaleBindings, EStaleBindingResponse& OutResponse);
#endif // WITH_EDITOR
	} // namespace BindingUtils
} // namespace UE::Subsonic::Core

#undef UE_API // SUBSONICCORE_API
