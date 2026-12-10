// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Provenance/Data/Sensitive/ESensitiveDataValidationCode.h"
#include "StructUtils/InstancedStruct.h"

namespace UE::AssetProvenance::Sensitivity
{
struct FSalt;
struct FSensitiveURL;
}

namespace UE::AssetProvenance
{
struct FPrompt;
struct FRawInstancedStruct;

/**
 * Checks values retrieved from a storage service against the hashes one signed manifest recorded, so a value modified
 * after it was stored externally is detected. Implemented by the provenance standard; owned by the manifest's
 * IUnrealManifestReader. Do not keep a reference past the reader's lifetime.
 */
class ISensitiveManifestDataExchange
{
public:

	/** @return False for the working manifest and for manifests that reference no sensitive data. */
	virtual bool HasSensitiveData() const = 0;

	/** @return FSensitivitySignArgs::ContextData as it was signed. Invalid if HasSensitiveData is false. */
	virtual FInstancedStruct GetSensitiveContextData() const = 0;

	virtual ESensitiveDataValidationCode ValidatePrompt(
		const Sensitivity::FSensitiveURL& InUrl, const FPrompt& InPrompt, const Sensitivity::FSalt& InSalt
		) const = 0;

	virtual ESensitiveDataValidationCode ValidateCustomData(
		const Sensitivity::FSensitiveURL& InUrl, const FRawInstancedStruct& InData, const Sensitivity::FSalt& InSalt
		) const = 0;

	/** @return Invalid if the text names a struct this build does not have. Call only after ValidateCustomData succeeded. */
	virtual FInstancedStruct ParseCustomData(const Sensitivity::FSensitiveURL& InUrl, const FRawInstancedStruct& InData) const = 0;

	virtual ~ISensitiveManifestDataExchange() = default;
};
}
