// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Map.h"
#include "Misc/CoreMiscDefines.h"
#include "Misc/Optional.h"
#include "Provenance/Data/Generic/AI/Prompt.h"
#include "Provenance/Errors/SensitiveProvenanceRetrievalError.h"
#include "Sensitivity/Data/SensitiveURL.h"
#include "StructUtils/InstancedStruct.h"
#include "Templates/Function.h"
#include "Templates/SharedPointer.h"
#include "Templates/UniquePtr.h"

namespace UE::AssetProvenance::Sensitivity { class ISensitiveDataReader; }

namespace UE::AssetProvenance
{
class IProvenanceReader;

/**
 * Finds the reader of the provenance a retriever reads from, on the game thread.
 * @return Null once the manifest the retriever was created for was replaced or is gone.
 */
using FFindProvenanceReader = TFunction<const IProvenanceReader*()>;

/**
 * What an FSensitiveDataRetriever shares with its pending requests. A request holds it until the backend answered, so the
 * reader outlives the request, and only weakly after that, so one that finishes after the retriever is gone reports
 * ManifestExpired.
 */
struct FSensitiveDataRetrieverState
{
	FFindProvenanceReader FindReader;

	/** The manifest of FindReader's reader whose values are retrieved. */
	int32 ManifestIndex = INDEX_NONE;

	/** Set once the reader was opened, successfully or not. */
	bool bIsSetUp = false;

	/** Why no value can be retrieved, found while setting up. Returned by every request. */
	TOptional<FSensitiveProvenanceRetrievalError> SetupError;

	/** Null when the manifest references no sensitive data. */
	TUniquePtr<Sensitivity::ISensitiveDataReader> Reader;

	/** Prompts already retrieved and validated. Zeroed on destruction. */
	TMap<Sensitivity::FSensitiveURL, FPrompt> CachedPrompts;

	/** Custom data already retrieved, validated and parsed. */
	TMap<Sensitivity::FSensitiveURL, FInstancedStruct> CachedCustomData;
};
}
