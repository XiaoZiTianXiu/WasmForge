// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Async/Future.h"
#include "Provenance/Data/Generic/AI/Prompt.h"
#include "Provenance/Errors/SensitiveProvenanceRetrievalError.h"
#include "StructUtils/InstancedStruct.h"
#include "Templates/ValueOrError.h"

namespace UE::AssetProvenance::Sensitivity { struct FSensitiveURL; }

namespace UE::AssetProvenance
{
/**
 * Retrieves the sensitive values of one signed manifest from its storage service, and validates that each value has not
 * been modified since it was recorded. Caches what it retrieved, and zeroes the cache when destroyed.
 * Call on the game thread. Futures are fulfilled on the game thread, so never wait on one from it.
 */
class ISensitiveDataRetriever
{
public:

	/** @param InUrl From FCreationByAIActionData or FEditByAIActionData::SensitivePromptUrl of the same manifest. */
	virtual TFuture<TValueOrError<FPrompt, FSensitiveProvenanceRetrievalError>> GetPrompt(const Sensitivity::FSensitiveURL& InUrl) = 0;

	/** @param InUrl From SensitiveCustomDataUrls of an action or ingredient of the same manifest. */
	virtual TFuture<TValueOrError<FInstancedStruct, FSensitiveProvenanceRetrievalError>> GetCustomData(const Sensitivity::FSensitiveURL& InUrl) = 0;

	virtual ~ISensitiveDataRetriever() = default;
};
}
