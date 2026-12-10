// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/UnrealString.h"
#include "EIngredientRelationship.h"

namespace UE::AssetProvenance
{
/**
 * What any manifest records about one of its ingredients, whoever wrote it.
 *
 * The specification's own fields and nothing else, so this reads the same off a manifest from any tool. Note it shares
 * no base with FUnrealIngredientData on purpose: that one is what a caller fills in to *record* an ingredient and must
 * not carry a relationship, where this one is read-only and would be far less useful without one.
 */
struct FGenericIngredientData
{
	/** How the ingredient relates to the asset, which is what separates what was placed from what was fed in. */
	EIngredientRelationship Relationship = EIngredientRelationship::Other;

	/**
	 * What the manifest calls the ingredient, for a person to read.
	 *
	 * Free text that identifies nothing: nothing guarantees it is unique or that it names anything that exists.
	 */
	FString Label;

	/** Says more about the ingredient than its name does, for a person to read. Often empty. */
	FString Description;
};
}
