// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Provenance/Signing/ESetUpDefaultSigningResult.h"

namespace UE::AssetProvenance
{
/**
 * Sets up signing for one provenance standard on this machine, and reports whether its signing works. Optional: register it
 * with the standard, in FProvenanceStandardRegistration::SigningSetup.
 *
 * Used by AssetProvenance right before signing. Implementations must not sign. Game thread only.
 */
class IProvenanceStandardSigningSetup
{
public:

	/**
	 * Configures signing with default credentials, e.g. by generating a local key and certificate and saving the per-user
	 * settings, unless anything is configured already.
	 *
	 * @return AlreadySetUp, without changing anything, if the user configured credentials, even ones that do not work:
	 * those are never replaced. Default credentials that stopped working may be replaced.
	 */
	virtual ESetUpDefaultSigningResult SetUpDefaultSigningIfNeeded() = 0;

	/** @return Whether signing can create its signer from the current settings. Logs why not. Never sets anything up. */
	virtual bool CanSign() const = 0;

	virtual ~IProvenanceStandardSigningSetup() = default;
};
}
