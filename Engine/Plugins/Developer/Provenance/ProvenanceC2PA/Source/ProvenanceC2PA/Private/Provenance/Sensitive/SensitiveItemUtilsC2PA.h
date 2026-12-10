// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Provenance/Data/History/ManifestHistory.h"
#include "Provenance/Data/Sensitive/SensitiveDataCollection.h"
#include "Provenance/Sensitive/SensitiveItemsC2PA.h"
#include "Provenance/Settings/SensitiveDataSettings.h"

namespace UE::AssetProvenance
{
class ISensitiveDataCollector;
class ISensitivityAnalyzer;
}

/** Finds the values of a working History that may be sensitive, for collecting them and for signing. */
namespace UE::ProvenanceC2PA::SensitiveItemUtils
{
/**
 * @return Every prompt and custom data value of InHistory. Handles are numbered in a fixed order: each action's prompt,
 * then its custom data in key order, then each ingredient's custom data in key order. The History must not change
 * between collecting and signing, so that a handle names the same value both times.
 */
FSensitiveItemsC2PA Walk(const FManifestHistory& InHistory, const AssetProvenance::FSensitiveDataSettings& InSettings);

/**
 * Calls InVisitor with each item of InItems: every prompt, then every action custom data entry, then every ingredient
 * custom data entry. Visit items through this, so a new kind of item cannot be missed in one place.
 * @param InVisitor Takes each item type and returns whether to go on.
 * @return False if InVisitor stopped early.
 */
template<typename VisitorType>
bool ForEachItem(const FSensitiveItemsC2PA& InItems, VisitorType&& InVisitor)
{
	const auto VisitAll = [&InVisitor](const auto& InArray)
	{
		for (const auto& Item : InArray)
		{
			if (!InVisitor(Item))
			{
				return false;
			}
		}
		return true;
	};
	return VisitAll(InItems.Prompts) && VisitAll(InItems.ActionCustomData) && VisitAll(InItems.IngredientCustomData);
}

/** @return Whether InHistory holds a value that is marked sensitive or that InSettings make sensitive. */
bool HasSensitive(const FManifestHistory& InHistory, const AssetProvenance::FSensitiveDataSettings& InSettings);

/** Hands every sensitive value of InHistory to InCollector. @see AssetProvenance::IDataProvenance::CollectSensitiveInfo */
AssetProvenance::FSensitiveDataCollection Collect(
	const FManifestHistory& InHistory,
	const AssetProvenance::FSensitiveDataSettings& InSettings,
	AssetProvenance::ISensitiveDataCollector& InCollector,
	const AssetProvenance::ISensitivityAnalyzer* InAnalyzer
	);
}
