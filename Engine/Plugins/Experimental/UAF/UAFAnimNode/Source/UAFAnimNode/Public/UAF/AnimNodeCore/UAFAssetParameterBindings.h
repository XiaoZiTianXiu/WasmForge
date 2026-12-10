// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "BindableValue/UAFBindableUtils.h"
#include "Containers/Array.h"
#include "Containers/ArrayView.h"
#include "StructUtils/PropertyBag.h"
#include "UObject/NameTypes.h"
#include "UObject/ObjectMacros.h"
#include "UObject/WeakObjectPtrTemplates.h"

#include "UAFAssetParameterBindings.generated.h"

#define UE_API UAFANIMNODE_API

class UUAFRigVMAsset;
struct FUAFAssetInstance;

/**
 * Bindable inputs for the Parameter-scope variables of an asset that an anim node instances, such as an Anim Tree.
 * The bag holds one bindable (FBindableFloat, FBindableEnum etc.) per Parameter variable, named after the variable.
 * An entry's constant is a copy of the variable's default, taken when Refresh creates the entry or the variable changes type.
 * Later edits to the variable's default do not reach the entry, and every instance applies the entry's constant over the default.
 */
USTRUCT()
struct FUAFAssetParameterBindings
{
	GENERATED_BODY()

#if WITH_EDITOR
	/**
	 * Rebuilds the bag to match InAsset's Parameter variables, in the asset's order.
	 * Entries whose variable still exists with the same type keep their binding and constant.
	 * New entries take the variable's default as their constant.
	 * Entries whose variable changed to another enum, struct or object class also take the variable's default, and lose their binding.
	 * @param	InAsset				The asset whose Parameter variables to mirror. Null clears the bag.
	 * @param	OutDroppedBindings	If set, receives the names of the entries that had a binding and lost it.
	 * @return true if the bag changed.
	 */
	UE_API bool Refresh(const UUAFRigVMAsset* InAsset, TArray<FName>* OutDroppedBindings = nullptr);
#endif

	/** The details customization shows these entries directly under the owning property's row. */
	UPROPERTY(EditAnywhere, Category = Parameters, meta = (FixedLayout))
	FInstancedPropertyBag Bindings;
};

namespace UE::UAF
{
	/** Applies FUAFAssetParameterBindings to the instance created from the asset they mirror. */
	struct FAssetParameterBindingsInstance
	{
		/**
		 * Writes every binding into InTarget once, constants included.
		 * Skips entries whose variable is missing, no longer Parameter-scoped, or of a different type, so bindings saved against an older version of the asset are safe to apply.
		 * Applies nothing when InTarget has no asset or the bag is empty.
		 * @param	InBindings			The bindings to apply. Must outlive this object.
		 * @param	InTarget			The instance that receives the values, created from the asset the bindings mirror.
		 * @param	InSource			The instance that bindings resolve against, the variables owner that encloses InTarget. May be null, in which case each entry applies its constant.
		 */
		UE_API void Initialize(const FUAFAssetParameterBindings& InBindings, FUAFAssetInstance& InTarget, FUAFAssetInstance* InSource);

		/**
		 * Re-evaluates the bound (non-constant) entries into InTarget.
		 * Does nothing after an editor refresh changes the bag layout, until Initialize runs again.
		 * @param	InTarget			The instance that receives the values.
		 * @param	InSource			The instance that bindings resolve against. May be null.
		 */
		UE_API void Update(FUAFAssetInstance& InTarget, FUAFAssetInstance* InSource) const;

	private:
		struct FBoundEntry
		{
			// The bindable's property in the bindings bag.
			const FProperty* BindableProperty = nullptr;

			// The evaluator for the bindable's struct type.
			BindableValue::FEvaluateBindableFn Evaluator = nullptr;
		};

		// Evaluates each of InEntries into the variable at the same position in InVariableIndices.
		static void Apply(const uint8* InBindingsMemory, TConstArrayView<FBoundEntry> InEntries, TConstArrayView<int32> InVariableIndices, FUAFAssetInstance& InTarget,
			FUAFAssetInstance* InSource);

		const FInstancedPropertyBag* Bindings = nullptr;

		// The bag layout that BoundEntries was built against.
		// Weak, because a collected bag's address can be reused by a bag with another layout.
		TWeakObjectPtr<const UPropertyBag> BindingsStruct;

		TArray<FBoundEntry> BoundEntries;

		// The index of each bound entry's variable in the asset's variable layout, in BoundEntries order.
		TArray<int32> BoundVariableIndices;
	};
}

#undef UE_API
