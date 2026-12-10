// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "HAL/Platform.h"

struct FAssetData;

namespace UE::AssetProvenance
{
class IProvenanceReader;
}

/**
 * Whether an asset's provenance says a generative AI model was involved in making it, answered from the asset registry so
 * the asset does not have to be loaded.
 */
namespace UE::AssetProvenance::GenerativeAIAssetUtils
{
/**
 * @return Whether the provenance InAssetData was last saved with records a generative AI model doing some of the work, on
 * the asset or on anything it was made from. False for an asset with no provenance, and for one whose provenance was
 * attached before this was recorded and has not been written since.
 *
 * Read from what each recorded action states (@see IGenericManifestReader::IsActionByAI), never from which tool or
 * service produced the asset.
 */
ASSETPROVENANCE_API bool RecordsGenerativeAI(const FAssetData& InAssetData);

/**
 * @return Whether any action in any manifest InReader holds, ingredients' included, was done by a generative AI model.
 * The rule the asset registry tag above is recorded by, for a caller that already has the provenance data loaded.
 */
ASSETPROVENANCE_API bool RecordsGenerativeAI(const IProvenanceReader& InReader);
}
