// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "HAL/Platform.h"

namespace UE::AssetProvenance
{
/**
 * How an ingredient of a manifest relates to the asset that manifest describes.
 *
 * **Read only, and that asymmetry is deliberate.** Recording an ingredient states no relationship: it follows from the
 * action naming it, so the two can never disagree. Reading a manifest somebody else wrote has no such action to fall
 * back on, and the relationship is the only thing separating what was placed into the content from what was merely fed
 * to a process - so a reader needs it back. Do not add it to what a caller fills in to record one.
 */
enum class EIngredientRelationship : uint8
{
	/**
	 * The asset is that ingredient, carried forward - the version this one was derived from.
	 *
	 * Never recorded by a caller: importing a file and signing a manifest are what produce it, and only one is allowed
	 * per manifest. Read back all the same, because it is what makes a manifest store a history.
	 */
	ParentOf,

	/** The asset is composed of the ingredient: the ingredient is present in the result. */
	ComponentOf,

	/** The ingredient went into producing the asset without ending up in it, such as a prompt handed to a model. */
	InputTo,

	/** The manifest states a relationship this build does not know, the vocabulary being the specification's. */
	Other,

	Count
};
}
