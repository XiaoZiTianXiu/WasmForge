// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Provenance/Interface/IProvenanceStandardSigningSetup.h"
#include "Templates/UnrealTemplate.h"

namespace UE::ProvenanceC2PA
{
/**
 * Sets up C2PA signing with credentials generated on this machine, and adds their root to the configured trust anchors.
 * Also reports whether the configured credentials can sign. Reads UProvenanceSettingsPerUserC2PA, and writes and saves it
 * when setting up.
 *
 * @see LocalCredentialUtils
 */
class FStandardSigningSetupC2PA : public AssetProvenance::IProvenanceStandardSigningSetup, public FNoncopyable
{
public:

	//~ Begin IProvenanceStandardSigningSetup Interface
	virtual AssetProvenance::ESetUpDefaultSigningResult SetUpDefaultSigningIfNeeded() override;
	virtual bool CanSign() const override;
	//~ End IProvenanceStandardSigningSetup Interface
};
}
