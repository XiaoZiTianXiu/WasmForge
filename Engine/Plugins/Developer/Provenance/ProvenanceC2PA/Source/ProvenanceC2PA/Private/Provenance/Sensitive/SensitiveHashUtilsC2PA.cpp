// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Provenance/Sensitive/SensitiveHashUtilsC2PA.h"

#include "Containers/StringConv.h"
#include "Containers/StringView.h"
#include "IPlatformCrypto.h"
#include "LogProvenanceC2PA.h"
#include "PlatformCryptoTypes.h"
#include "Sensitivity/Data/Salt.h"

namespace UE::ProvenanceC2PA::SensitiveHashUtils
{
TArray<uint8> MakePayload(FStringView InText)
{
	const FTCHARToUTF8 Utf8(InText.GetData(), InText.Len());
	return TArray<uint8>(reinterpret_cast<const uint8*>(Utf8.Get()), Utf8.Length());
}

TUniquePtr<FEncryptionContext> CreateContext()
{
	TUniquePtr<FEncryptionContext> Context = IPlatformCrypto::Get().CreateContext();
	if (!Context)
	{
		UE_LOGF(LogProvenanceC2PA, Error, "Could not create a crypto context, so sensitive values could not be hashed.");
	}
	return Context;
}

TOptional<TArray<uint8>> Hash(FEncryptionContext& InContext, const AssetProvenance::Sensitivity::FSalt& InSalt, TConstArrayView<uint8> InPayload)
{
	// The salt has a fixed length, so salt and payload need no separator.
	FSHA256Hasher Hasher = InContext.CreateSHA256Hasher();
	TArray<uint8> Digest;
	Digest.SetNumZeroed(FSHA256Hasher::OutputByteLength);
	const bool bHashed = Hasher.Update(InSalt.GetBytes()) == EPlatformCryptoResult::Success
		&& Hasher.Update(InPayload) == EPlatformCryptoResult::Success
		&& Hasher.Finalize(MakeArrayView(Digest)) == EPlatformCryptoResult::Success;
	if (!bHashed)
	{
		UE_LOGF(LogProvenanceC2PA, Error, "Could not compute the SHA-256 hash of a sensitive value.");
		return {};
	}

	return Digest;
}
}
