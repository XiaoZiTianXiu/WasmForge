// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Provenance/Interface/Sensitive/ISensitiveDataRetriever.h"
#include "Provenance/Sensitive/SensitiveDataRetrieverState.h"
#include "Templates/SharedPointer.h"
#include "Templates/UnrealTemplate.h"

namespace UE::AssetProvenance
{
/** Retrieves the sensitive values of one signed manifest of an asset. @see FUnrealAssetProvenance::GetSensitiveDataRetriever */
class FSensitiveDataRetriever : public ISensitiveDataRetriever, public FNoncopyable
{
public:

	/** @param InManifestIndex The manifest of InFindReader's reader whose values are retrieved. */
	FSensitiveDataRetriever(FFindProvenanceReader InFindReader, int32 InManifestIndex);
	virtual ~FSensitiveDataRetriever() override;

	//~ Begin ISensitiveDataRetriever Interface
	virtual TFuture<TValueOrError<FPrompt, FSensitiveProvenanceRetrievalError>> GetPrompt(const Sensitivity::FSensitiveURL& InUrl) override;
	virtual TFuture<TValueOrError<FInstancedStruct, FSensitiveProvenanceRetrievalError>> GetCustomData(const Sensitivity::FSensitiveURL& InUrl) override;
	//~ End ISensitiveDataRetriever Interface

private:

	TSharedRef<FSensitiveDataRetrieverState> State;
};
}
