// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

class FAssetRegistryTagsContext;
struct FProvenanceDataPayload;

namespace UE::AssetProvenance
{
class IDataProvenance;
}

/** How whether an asset's provenance records generative AI gets from its manifests into the asset registry. */
namespace UE::AssetProvenance::GenerativeAIAssetTagUtils
{
/** Stores on InPayload whether InProvenance records generative AI, so the asset registry tag can be added without reading it. */
void RecordOn(FProvenanceDataPayload& InPayload, const IDataProvenance& InProvenance);

/**
 * Adds the tag GenerativeAIAssetUtils::RecordsGenerativeAI reads to an object whose provenance records generative AI.
 * Bound to UObject::FAssetRegistryTag::OnGetExtraObjectTagsWithContext, so it may run off the game thread.
 */
void AddAssetRegistryTag(FAssetRegistryTagsContext InContext);
}
