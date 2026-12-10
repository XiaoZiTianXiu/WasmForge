// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/ArrayView.h"
#include "Containers/UnrealString.h"

class FProperty;
class UObject;
struct FAssetData;
struct FSoftObjectPath;
enum class EAssetReferenceFilterProperties : uint8;

namespace UE::IKRigEditor::Private
{
	/**
	 * Asks the editor's asset reference filter whether InReferencingAsset may reference InReferencedAsset, the check the editor's asset pickers
	 * make before they offer an asset. Setters that assign an asset reference from a script call this before they change anything.
	 * Everything is allowed when no filter is made (the filter delegate is unbound, as in the editor by default). The filter can only be made on
	 * the game thread: on another thread, while a filter is bound, the reference is refused with a reason that says so.
	 * @param InReferencingAsset the asset being edited
	 * @param InReferencedAsset the asset that would be assigned (an invalid asset data, for clearing the reference, is always allowed)
	 * @param InProperties the flags the pickers set for the property that holds the reference (see GetAssetReferenceFilterProperties)
	 * @param OutRefusal when refused, a sentence naming the asset and the filter's reason
	 * @return true if the reference is allowed */
	bool PassesAssetReferenceFilter(const UObject* InReferencingAsset, const FAssetData& InReferencedAsset, EAssetReferenceFilterProperties InProperties, FString& OutRefusal);

	/** As above, for a loaded asset. A null InReferencedAsset (clearing the reference) is always allowed. */
	bool PassesAssetReferenceFilter(const UObject* InReferencingAsset, const UObject* InReferencedAsset, EAssetReferenceFilterProperties InProperties, FString& OutRefusal);

	/**
	 * As above, for a soft reference, without loading anything: the asset data comes from the loaded object, else from the asset registry, else
	 * from the path itself (package name, package path and asset name), so a path with no asset behind it is still judged by its path.
	 * A null path (clearing the reference) is always allowed. */
	bool PassesAssetReferenceFilter(const UObject* InReferencingAsset, const FSoftObjectPath& InReferencedAsset, EAssetReferenceFilterProperties InProperties, FString& OutRefusal);

	/**
	 * The flags the editor's pickers give the filter for a property (FAssetReferenceFilterContext::AddReferencingAssetsFromPropertyHandle): Soft
	 * if the property that holds the reference is a soft object or soft class property, EditorOnly if it or any property that contains it is
	 * editor-only.
	 * @param InPropertyChain the property that holds the reference, preceded by the properties that contain it, outermost first (may be empty) */
	EAssetReferenceFilterProperties GetAssetReferenceFilterProperties(TConstArrayView<const FProperty*> InPropertyChain);

	/**
	 * The check UIKRetargetOpControllerBase::OnCheckAssetReference() is bound to: an asset in a folder the project's folder permissions hide is
	 * refused (see IsAssetVisible in IKRigAssetVisibility.h), and any other is judged by PassesAssetReferenceFilter for a soft path and the
	 * property chain. */
	bool PassesOpAssetReferenceCheck(const UObject* InReferencingAsset, const FSoftObjectPath& InReferencedAsset, TConstArrayView<const FProperty*> InPropertyChain, FString& OutRefusal);
}
