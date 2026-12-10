// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#if WITH_C2PA

#include "C2pa/C2paFFI.h"
#include "C2pa/Format/ESigningAlgorithmC2PA.h"
#include "Containers/StringFwd.h"

class IFileHandle;
struct FSigningSettingsC2PA;

namespace UE::ProvenanceC2PA::SigningUtils
{
/** @return The name C2paSignerInfo::alg expects, e.g. "es256", or null if the algorithm has none. */
const char* GetSigningAlgorithmName(ESigningAlgorithmC2PA InAlgorithm);

/**
 * Builds a signer from the credentials the user configured.
 *
 * Built per export rather than kept around, so that changing the settings takes effect without restarting and so that
 * the private key is not held in memory for longer than a signature needs it.
 *
 * @return The signer, or null if the settings were incomplete or a credential file could not be read, with the reason
 * already logged. Free it with c2pa_free.
 */
C2paFFI::FC2paSigner* CreateSigner(const FSigningSettingsC2PA& InSettings);

/**
 * Writes InSourceFile's content to InDestinationFile with InBuilder's manifest, signed, embedded in it.
 *
 * @param InFormat MIME type or file extension of the content. The library detects nothing about what it writes, so an
 * empty value fails.
 * @param InSourceFile Read from its current position.
 * @param InDestinationFile Must be readable, writable and seekable: the library seeks back over what it has written to
 * splice the manifest in.
 * @return Whether InDestinationFile received the signed content. The reason for a failure is already logged.
 */
bool SignAndEmbed(
	C2paFFI::FC2paBuilder& InBuilder,
	C2paFFI::FC2paSigner& InSigner,
	FStringView InFormat,
	IFileHandle& InSourceFile,
	IFileHandle& InDestinationFile
	);
}

#endif // WITH_C2PA
