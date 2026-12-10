// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "C2pa/KeyConstantsC2PA.h"
#include "Containers/Array.h"
#include "Containers/UnrealString.h"
#include "Provenance/Sensitive/ESensitiveItemKindC2PA.h"
#include "Sensitivity/Data/SensitiveURL.h"

namespace UE::ProvenanceC2PA
{
/** One sensitive value, as its external reference assertion describes it. */
struct FSensitiveReferenceC2PA
{
	/** Decides the data type the reference states. */
	ESensitiveItemKindC2PA Kind = ESensitiveItemKindC2PA::Prompt;

	/** The identifier the custom data was recorded under. Empty for a prompt. */
	FString CustomDataId;

	AssetProvenance::Sensitivity::FSensitiveURL Url;

	/** How Hash was made. Always SHA-256 when written; a manifest read back may state anything. */
	FString Algorithm = Keys::Standard::Assertions::Sha256Algorithm;

	/** The hash of the record's salt followed by the value. @see SensitiveHashUtils::Hash */
	TArray<uint8> Hash;
};
}
