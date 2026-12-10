// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Array.h"
#include "Containers/ArrayView.h"
#include "Templates/SharedPointer.h"

class FJsonObject;

namespace UE::ProvenanceC2PA
{
/**
 * A manifest's actions, flattened once from its action-assertion sections and indexable from then on.
 *
 * The standard lets a manifest hold more than one record of actions and says nothing about what the split means,
 * so this presents them as a single indexable list. Flattening rather than reading the first record cannot
 * silently lose an action the way picking one of them could.
 */
class FActionCache
{
public:

	explicit FActionCache(const FJsonObject& InManifest);

	TConstArrayView<TSharedPtr<FJsonObject>> GetActions() const;

	/** @return The action at InIndex, or null if there is no such index. */
	TSharedPtr<FJsonObject> FindAction(int32 InIndex) const;

	/**
	 * @return The action at InIndex, but only if it is the one InActionName says, and null otherwise.
	 *
	 * What separates the source-type vocabularies from each other. Several of them state the same IRI - a
	 * generative edit and a generative placement both say compositeWithTrainedAlgorithmicMedia - so the IRI alone
	 * cannot say which vocabulary a value belongs to, and the action is the only thing that can.
	 */
	TSharedPtr<FJsonObject> FindActionOfType(int32 InIndex, const TCHAR* InActionName) const;

private:

	TArray<TSharedPtr<FJsonObject>> Actions;
};
}
