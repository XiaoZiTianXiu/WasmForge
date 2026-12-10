// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Array.h"
#include "Containers/Map.h"
#include "Containers/UnrealString.h"
#include "Sensitivity/Data/SensitiveURL.h"
#include "StructUtils/InstancedStruct.h"
#include "Templates/UnrealTemplate.h"
#include "UObject/NameTypes.h"

namespace UE::AssetProvenance
{
/**
 * What Unreal records about one ingredient of an asset. @see IActionBuilder::AddIngredient
 *
 * Both what a caller fills in to record one and what IUnrealManifestReader hands back, because the two are the same
 * set of facts. @see FGenericIngredientData for what any manifest carries, which is a smaller and different set.
 *
 * How the ingredient relates to the asset is deliberately not here. It follows from the action naming the ingredient,
 * which is the only thing that makes the relationship meaningful, and stating it separately would let the two disagree.
 */
struct FUnrealIngredientData
{
	/**
	 * Names the ingredient within this manifest, so that an action can point at it afterwards.
	 *
	 * Not shown to anybody. It is how IActionBuilder::AddExistingIngredient finds the ingredient again, and standards
	 * resolve it into a reference of their own when the manifest is signed. **This is not the name a person sees** -
	 * that is Label, below.
	 *
	 * Optional when recording a one-off: left empty, the ingredient is named for you with something unique, and nothing
	 * hands that name back. Give one when a later action has to name the same ingredient again. Reading an ingredient
	 * back always reports one, generated or chosen. Where a name is given it has to read as one or more names separated
	 * by periods, each starting with a letter and made up of letters, digits, underscores and dashes.
	 */
	FString ID;

	/**
	 * What to call the ingredient when it is shown to a person validating the asset, e.g. in a provenance viewer.
	 *
	 * Optional, and free text: nothing guarantees it is unique or that it names anything that exists. **This is not how
	 * the ingredient is referred to in the API** - that is ID, above.
	 */
	FString Label;

	/** Says more about the ingredient than its name does, for a person to read. Optional. */
	FString Description;

	/**
	 * Unreal defined tags for this ingredient.
	 * It has no direct meaning to the provenance protocol and used only by Unreal.
	 */
	TArray<FName> Tags;

	/**
	 * Unreal defined custom data attached to the ingredient.
	 * It has no direct meaning to the provenance protocol and used only by Unreal.
	 * You can use this to describe what your tool did with the ingredient.
	 *
	 * Keys are matched without regard to case, so two identifiers differing only in case are one entry.
	 */
	TMap<FString, FInstancedStruct> CustomData;

	/**
	 * Custom data a signed manifest withheld because it is sensitive; absent from CustomData.
	 * Key: the key the data had in CustomData when recording. Value: pass to ISensitiveDataRetriever::GetCustomData.
	 * Read side only. @see FIngredientArgs::SensitiveCustomData
	 */
	TMap<FString, Sensitivity::FSensitiveURL> SensitiveCustomDataUrls;

	/** An ingredient nothing has to name again, which is what leaving the identifier to us means. */
	FUnrealIngredientData() = default;

	/** The identifier a later action will name this ingredient by. Everything else is optional and assigned afterwards. */
	explicit FUnrealIngredientData(FString InID)
		: ID(MoveTemp(InID))
	{}
};
}
