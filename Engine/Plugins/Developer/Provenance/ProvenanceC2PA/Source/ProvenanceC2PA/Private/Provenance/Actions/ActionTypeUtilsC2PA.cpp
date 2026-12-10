// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Provenance/Actions/ActionTypeUtilsC2PA.h"

#if WITH_C2PA

#include "C2pa/KeyConstantsC2PA.h"
#include "Containers/StringView.h"
#include "Misc/CString.h"

namespace UE::ProvenanceC2PA::ActionTypeUtils
{
AssetProvenance::EProvenanceActionType FromActionName(FStringView InActionName)
{
	static_assert(static_cast<int32>(AssetProvenance::EProvenanceActionType::Count) == 8,
		"EProvenanceActionType gained a value; give it a name to match against below, or leave it deliberately unmatched.");

	// Compared case sensitively and explicitly so, because FStringView's operator== is not: it compares ignoring case,
	// which would read a manifest's malformed C2PA.Edited as the real thing.
	const auto NamesAction = [InActionName](const TCHAR* InCandidate)
	{
		return InActionName.Equals(InCandidate, ESearchCase::CaseSensitive);
	};

	if (NamesAction(Keys::Standard::Actions::CreatedActionName))
	{
		return AssetProvenance::EProvenanceActionType::Created;
	}
	if (NamesAction(Keys::Standard::Actions::OpenedActionName))
	{
		return AssetProvenance::EProvenanceActionType::Opened;
	}
	if (NamesAction(Keys::Standard::Actions::PlacedActionName))
	{
		return AssetProvenance::EProvenanceActionType::Placed;
	}
	if (NamesAction(Keys::Standard::Actions::EditedActionName))
	{
		return AssetProvenance::EProvenanceActionType::Edited;
	}
	if (NamesAction(Keys::Standard::Actions::ConvertedActionName))
	{
		return AssetProvenance::EProvenanceActionType::Converted;
	}
	if (NamesAction(Keys::Unreal::Actions::AssetPathChangedActionName))
	{
		return AssetProvenance::EProvenanceActionType::AssetPathChanged;
	}
	if (NamesAction(Keys::Unreal::Actions::EngineVersionChangedActionName))
	{
		return AssetProvenance::EProvenanceActionType::EngineVersionChanged;
	}

	// Everything the specification defines that Unreal does not record, and anything another entity invented. Reported
	// rather than refused, so that a manifest another tool wrote still lists.
	return AssetProvenance::EProvenanceActionType::Unknown;
}
}

#endif // WITH_C2PA
