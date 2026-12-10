// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Array.h"
#include "HAL/Platform.h"
#include "UObject/ObjectMacros.h"

#include "ProvenanceDataPayload.generated.h"

/**
 * What one standard wrote through IDataProvenance::Save.
 *
 * A struct rather than a bare TArray because the reflection system does not support a container inside a container,
 * and these are stored per standard in a map.
 */
USTRUCT()
struct FProvenanceDataPayload
{
	GENERATED_BODY()

	/** Opaque here on purpose: only the standard that produced these bytes knows how to read them. */
	UPROPERTY()
	TArray<uint8> Bytes;

	/**
	 * Whether the provenance last written to Bytes records a generative AI model doing some of the work, on the asset or
	 * on anything it was made from. @see UE::AssetProvenance::GenerativeAIAssetUtils::RecordsGenerativeAI
	 *
	 * Kept beside the bytes rather than read from them on demand, because the asset registry tag that publishes it is
	 * gathered where reading them is not possible: off the game thread, and during a sign into the .uasset, when Bytes
	 * is only a placeholder for the bytes about to be patched in. Per standard, so that writing one standard's
	 * provenance cannot clear what another's records.
	 */
	UPROPERTY()
	bool bRecordsGenerativeAI = false;
};
