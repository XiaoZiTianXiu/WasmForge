// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Map.h"
#include "Provenance/Interface/Sensitive/ISensitiveManifestDataExchange.h"
#include "Provenance/Sensitive/SensitiveReferenceC2PA.h"
#include "Sensitivity/Data/SensitiveURL.h"
#include "StructUtils/InstancedStruct.h"

class FJsonObject;

namespace UE::ProvenanceC2PA
{
/** Checks values retrieved from a storage service against the external references one C2PA manifest recorded. */
class FSensitiveManifestDataExchangeC2PA : public AssetProvenance::ISensitiveManifestDataExchange
{
public:

	/** An exchange for a manifest that references no sensitive data, such as the working manifest. */
	FSensitiveManifestDataExchangeC2PA() = default;

	/** Reads the external references and the context data InManifest recorded. Keeps nothing of InManifest itself. */
	explicit FSensitiveManifestDataExchangeC2PA(const FJsonObject& InManifest);

	//~ Begin ISensitiveManifestDataExchange Interface
	virtual bool HasSensitiveData() const override;
	virtual FInstancedStruct GetSensitiveContextData() const override;
	virtual AssetProvenance::ESensitiveDataValidationCode ValidatePrompt(const AssetProvenance::Sensitivity::FSensitiveURL& InUrl, const AssetProvenance::FPrompt& InPrompt, const AssetProvenance::Sensitivity::FSalt& InSalt) const override;
	virtual AssetProvenance::ESensitiveDataValidationCode ValidateCustomData(const AssetProvenance::Sensitivity::FSensitiveURL& InUrl, const AssetProvenance::FRawInstancedStruct& InData, const AssetProvenance::Sensitivity::FSalt& InSalt) const override;
	virtual FInstancedStruct ParseCustomData(const AssetProvenance::Sensitivity::FSensitiveURL& InUrl, const AssetProvenance::FRawInstancedStruct& InData) const override;
	//~ End ISensitiveManifestDataExchange Interface

private:

	TMap<AssetProvenance::Sensitivity::FSensitiveURL, FSensitiveReferenceC2PA> References;

	/** @see AssetProvenance::FSensitivitySignArgs::ContextData */
	FInstancedStruct ContextData;
};
}
