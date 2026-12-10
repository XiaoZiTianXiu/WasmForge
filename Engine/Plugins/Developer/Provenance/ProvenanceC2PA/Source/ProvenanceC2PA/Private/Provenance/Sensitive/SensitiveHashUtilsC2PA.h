// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Array.h"
#include "Containers/ArrayView.h"
#include "Containers/StringFwd.h"
#include "Misc/Optional.h"
#include "PlatformCryptoContextIncludes.h"
#include "Templates/UniquePtr.h"

namespace UE::AssetProvenance::Sensitivity { struct FSalt; }

/** How a sensitive value is turned into the hash its external reference records. */
namespace UE::ProvenanceC2PA::SensitiveHashUtils
{
/** @return InText as UTF-8: how a prompt or a custom data's recorded text is stored and hashed. */
TArray<uint8> MakePayload(FStringView InText);

/** @return A context to pass to each Hash of one signature, or null with the reason logged. */
TUniquePtr<FEncryptionContext> CreateContext();

/** @return SHA-256 of InSalt followed by InPayload, or unset with the reason logged. */
TOptional<TArray<uint8>> Hash(FEncryptionContext& InContext, const AssetProvenance::Sensitivity::FSalt& InSalt, TConstArrayView<uint8> InPayload);
}
