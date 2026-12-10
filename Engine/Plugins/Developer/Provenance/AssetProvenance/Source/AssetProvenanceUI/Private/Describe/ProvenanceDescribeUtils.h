// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Array.h"
#include "Containers/UnrealString.h"
#include "HAL/Platform.h"
#include "Provenance/Data/Generic/EProvenanceActionType.h"

namespace UE::AssetProvenance
{
class IGenericManifestReader;
class IUnrealManifestReader;
}

/** Turns what a manifest records into readable text, shared by the output log entries and the provenance viewer. */
namespace UE::AssetProvenanceUI::ProvenanceDescribeUtils
{
/** How much of what a manifest records to describe. */
enum class EActionDetail : uint8
{
	/** What was done, and what each action says about itself. */
	Actions,

	/** The same, plus the prompt and the ingredients each action names, each on a line of its own. */
	ActionsAndIngredients
};

/** One action, ready to be shown. */
struct FActionText
{
	/** What kind of action it is, for a caller that names it in its own words. */
	AssetProvenance::EProvenanceActionType ActionType = AssetProvenance::EProvenanceActionType::Created;

	/** The action type's name, such as "Created" or "AssetPathChanged", as the output log writes it. */
	FString Kind;

	/** The clauses describing it, on one line. May be empty. */
	FString Summary;

	/** Lines that go under it. Empty unless EActionDetail::ActionsAndIngredients was asked for. */
	TArray<FString> Detail;
};

/** Describes an action of a manifest Unreal wrote, knowing what Unreal meant by it. */
FActionText DescribeUnrealAction(const AssetProvenance::IUnrealManifestReader& InReader, int32 InIndex, EActionDetail InDetail);

/** Describes an action from what the standard alone defines, so it reads the same whoever wrote the manifest. */
FActionText DescribeGenericAction(const AssetProvenance::IGenericManifestReader& InReader, int32 InIndex, EActionDetail InDetail);

/**
 * @return One "Discloses ..." line per AI usage disclosure the manifest makes. Listed apart from the actions because a
 * generic read cannot tie a disclosure to the action that used it.
 */
TArray<FString> DescribeDisclosures(const AssetProvenance::IGenericManifestReader& InReader);

/** @return What to call the manifest in a listing, which is its own title where it has one. */
FString GetManifestDisplayName(const AssetProvenance::IGenericManifestReader& InReader);
}
