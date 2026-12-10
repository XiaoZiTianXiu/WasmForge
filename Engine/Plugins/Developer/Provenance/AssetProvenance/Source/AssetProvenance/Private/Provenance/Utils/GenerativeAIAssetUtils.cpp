// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Provenance/Utils/GenerativeAIAssetUtils.h"

#include "AssetRegistry/AssetData.h"
#include "Provenance/AssetUserData/ProvenanceAssetUserData.h"
#include "Provenance/AssetUserData/ProvenanceDataPayload.h"
#include "Provenance/Interface/IDataProvenance.h"
#include "Provenance/Interface/Read/IGenericManifestReader.h"
#include "Provenance/Interface/Read/IProvenanceReader.h"
#include "Provenance/ProvenanceUserDataUtils.h"
#include "Provenance/Utils/GenerativeAIAssetTagUtils.h"
#include "UObject/AssetRegistryTagsContext.h"
#include "UObject/NameTypes.h"
#include "UObject/Object.h"

namespace UE::AssetProvenance::GenerativeAIAssetDetail
{
/** Present only on an asset whose provenance records generative AI, so assets without it cost the registry nothing. */
static FName GetTagName()
{
	static const FName TagName("ProvenanceRecordsGenerativeAI");
	return TagName;
}
}

namespace UE::AssetProvenance::GenerativeAIAssetUtils
{
bool RecordsGenerativeAI(const FAssetData& InAssetData)
{
	return InAssetData.FindTag(GenerativeAIAssetDetail::GetTagName());
}

bool RecordsGenerativeAI(const IProvenanceReader& InReader)
{
	// Every manifest rather than the active one alone: an asset made from a generated image is still made with generative
	// AI when the step that made it was not, and that is recorded only in the ingredient's own manifest.
	for (int32 ManifestIndex = 0; ManifestIndex < InReader.NumManifests(); ++ManifestIndex)
	{
		const IGenericManifestReader* const Manifest = InReader.GetGenericManifestReader(ManifestIndex);
		if (!Manifest)
		{
			continue;
		}

		for (int32 ActionIndex = 0; ActionIndex < Manifest->NumActions(); ++ActionIndex)
		{
			if (Manifest->IsActionByAI(ActionIndex))
			{
				return true;
			}
		}
	}

	return false;
}
}

namespace UE::AssetProvenance::GenerativeAIAssetTagUtils
{
void RecordOn(FProvenanceDataPayload& InPayload, const IDataProvenance& InProvenance)
{
	InPayload.bRecordsGenerativeAI = GenerativeAIAssetUtils::RecordsGenerativeAI(InProvenance.Read());
}

void AddAssetRegistryTag(FAssetRegistryTagsContext InContext)
{
	// The user data is editor only and stripped from cooked packages, so a cooked registry would carry the tag for nothing.
	const UObject* const Object = InContext.GetObject();
	if (!Object || InContext.IsCooking())
	{
		return;
	}

	// The lookup only reads, but IInterface_AssetUserData has no const one that every asset type implements:
	// UMaterialInterface leaves GetAssetUserDataArray returning null.
	const UProvenanceAssetUserData* const UserData = ProvenanceUserDataUtils::FindProvenanceUserData(const_cast<UObject&>(*Object));
	if (!UserData)
	{
		return;
	}

	for (const TPair<FName, FProvenanceDataPayload>& StandardAndPayload : UserData->ProvenanceDataByStandard)
	{
		if (StandardAndPayload.Value.bRecordsGenerativeAI)
		{
			InContext.AddTag(UObject::FAssetRegistryTag(GenerativeAIAssetDetail::GetTagName(), TEXT("True"), UObject::FAssetRegistryTag::TT_Hidden));
			return;
		}
	}
}
}
