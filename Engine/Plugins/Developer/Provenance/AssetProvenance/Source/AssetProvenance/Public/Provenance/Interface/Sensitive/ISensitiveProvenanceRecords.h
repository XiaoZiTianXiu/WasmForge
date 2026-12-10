// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Misc/Optional.h"
#include "Provenance/Data/Sensitive/SensitiveDataHandle.h"
#include "Provenance/Data/Sensitive/SensitiveManifestReference.h"

namespace UE::AssetProvenance
{
/** Where each collected value was stored. Asked by the signing functions. */
class ISensitiveProvenanceRecords
{
public:

	/** @return Unset if the value was not stored. The signature fails then, and when the URL is empty or another value's. */
	virtual TOptional<FSensitiveManifestReference> GetReference(FSensitiveDataHandle InHandle) const = 0;

	virtual ~ISensitiveProvenanceRecords() = default;
};
}
