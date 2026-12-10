// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#include "CryptoKeysProjectBuildMutatorFeature.h"
#include "CryptoKeysSettings.h"

#define LOCTEXT_NAMESPACE "CryptoKeys"

bool FCryptoKeysProjectBuildMutatorFeature ::RequiresProjectBuild(const FName& InPlatformInfoName, FText& OutReason) const
{
	UCryptoKeysSettings* Settings = GetMutableDefault<UCryptoKeysSettings>();
	if (Settings->IsEncryptionEnabled() || Settings->IsSigningEnabled())
	{
		OutReason = LOCTEXT("BuildMutator_BuildRequired", "encryption/signing enabled");
		return true;
	}
	return false;
}

#undef LOCTEXT_NAMESPACE
