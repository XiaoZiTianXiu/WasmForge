// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Delegates/Delegate.h"
#include "UObject/SoftObjectPath.h"

namespace UE::AssetProvenance
{
/** An asset-level signing call failed because the asset holds sensitive data and no storage service is configured or registered. */
struct FUnrealAssetSigningFailure
{
	/** The asset whose provenance was not signed. */
	FSoftObjectPath Asset;
};

/** Broadcast on the game thread for every FUnrealAssetSigningFailure. @see FUnrealAssetProvenanceManager::OnSigningFailed() */
using FOnUnrealAssetSigningFailed = TMulticastDelegate<void(const FUnrealAssetSigningFailure&)>;
}
