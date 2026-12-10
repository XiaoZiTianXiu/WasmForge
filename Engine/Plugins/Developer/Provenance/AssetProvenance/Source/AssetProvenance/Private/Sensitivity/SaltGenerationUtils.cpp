// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Sensitivity/SaltGenerationUtils.h"

#include "Containers/StaticArray.h"
#include "IPlatformCrypto.h"
#include "LogAssetProvenance.h"
#include "PlatformCryptoTypes.h"

namespace UE::AssetProvenance::Sensitivity::SaltGenerationUtils
{
TUniquePtr<FEncryptionContext> CreateContext()
{
	TUniquePtr<FEncryptionContext> Context = IPlatformCrypto::Get().CreateContext();
	if (!Context)
	{
		UE_LOGF(LogAssetProvenance, Error, "Could not create a crypto context, so no salt could be generated for sensitive provenance data.");
	}
	return Context;
}

TOptional<FSalt> Generate(FEncryptionContext& InContext)
{
	TStaticArray<uint8, FSalt::NumBytes> Bytes;
	// CreateRandomBytes rather than CreatePseudoRandomBytes: a predictable salt lets the hash in the manifest be guessed.
	if (InContext.CreateRandomBytes(MakeArrayView(Bytes.GetData(), FSalt::NumBytes)) != EPlatformCryptoResult::Success)
	{
		UE_LOGF(LogAssetProvenance, Error,
			"The platform could not produce secure random bytes, so no salt could be generated for sensitive provenance data."
			);
		return {};
	}

	return FSalt::FromBytes(MakeArrayView(Bytes.GetData(), FSalt::NumBytes));
}
}
