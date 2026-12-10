// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/UnrealString.h"

/**
 * Credentials generated on this machine so that signing works without setup: a root certificate, and a signing certificate
 * issued by it. Content signed with them is trusted only where the root is configured as a trust anchor.
 */
namespace UE::ProvenanceC2PA::LocalCredentialUtils
{
/** Where the generated credentials are stored. All paths are absolute. */
struct FLocalCredentialPaths
{
	/** PEM holding the signing certificate, without its root. c2pa rejects a self-signed CA in the chain. */
	FString CertificateChain;

	/** PEM (PKCS#8) holding the private key of the signing certificate. */
	FString PrivateKey;

	/**
	 * PEM holding the root certificate that issued the signing certificate. Named after the time it is generated, so that
	 * the roots of earlier generations are kept and content they signed stays trusted.
	 */
	FString TrustAnchor;
};

/**
 * @return The absolute directory the credentials are generated into.
 * @see UProvenanceSettingsPerUserC2PA::GeneratedCredentialDirectory
 */
FString GetDirectory();

/** @return Where the credentials are stored in GetDirectory(). TrustAnchor is a new file name on every call. */
FLocalCredentialPaths MakePaths();

/**
 * Generates a root certificate, a signing certificate issued by it and the signing certificate's key, replacing any files at
 * InPaths. The root's key is not kept.
 *
 * Writes all three into a staging directory next to InPaths first, then moves them into place, so that a generation
 * stopped part way through leaves the files already there alone. Deletes staging directories left behind by such a
 * generation. If moving fails part way, deletes the files at InPaths rather than leave a mismatched set.
 *
 * @return Whether all three files were written. The log says why not.
 */
bool Generate(const FLocalCredentialPaths& InPaths);

/** @return Whether the signing certificate and key exist, and the certificate can be read and has not expired. */
bool AreUsable(const FLocalCredentialPaths& InPaths);
}
