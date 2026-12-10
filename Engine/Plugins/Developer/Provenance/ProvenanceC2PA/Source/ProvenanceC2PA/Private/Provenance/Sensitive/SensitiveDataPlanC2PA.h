// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Array.h"
#include "Containers/Map.h"
#include "Misc/Guid.h"
#include "Provenance/Data/History/ActionIndexC2PA.h"
#include "Provenance/Data/History/IngredientIndexC2PA.h"
#include "Provenance/Sensitive/SensitiveOwnerPlanC2PA.h"
#include "Provenance/Sensitive/SensitiveReferenceC2PA.h"
#include "StructUtils/InstancedStruct.h"

namespace UE::ProvenanceC2PA
{
/**
 * What a manifest built from a working History says in place of its sensitive values. Empty when nothing is sensitive.
 * @see SensitiveDataPlanning::MakePlan
 */
struct FSensitiveDataPlanC2PA
{
	/**
	 * The external reference assertions, in the order they are written. An entry's index is its instance number; owner
	 * plans name it by FSensitiveReferenceIndexC2PA. @see SensitiveReferenceJsonUtils::MakeReferenceLabel
	 */
	TArray<FSensitiveReferenceC2PA> References;

	/** Only actions with sensitive values have an entry. */
	TMap<FActionIndexC2PA, FSensitiveOwnerPlanC2PA> Actions;

	/** Only ingredients with sensitive values have an entry. */
	TMap<FIngredientIndexC2PA, FSensitiveOwnerPlanC2PA> Ingredients;

	/** Written into the sensitive data assertion, which exists only when References is not empty. Opaque. */
	FInstancedStruct ContextData;

	/** The version of the History the plan was made from. ManifestFromHistory::BuildManifest refuses a plan made from another. */
	FGuid HistoryVersion;
};
}
