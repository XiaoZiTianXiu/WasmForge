// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "App/UnstorableSensitiveDataNotifier.h"
#include "Templates/UnrealTemplate.h"

namespace UE::AssetProvenance { class IUnrealAssetProvenanceManager; }

namespace UE::AssetProvenanceUI
{
/** The editor workflows built on asset provenance. */
class FUnrealAssetProvenanceApp : public FNoncopyable
{
public:

	/** @param InManager The provenance the workflows watch. */
	explicit FUnrealAssetProvenanceApp(AssetProvenance::IUnrealAssetProvenanceManager& InManager UE_LIFETIMEBOUND);

private:

	FUnstorableSensitiveDataNotifier UnstorableSensitiveDataNotifier;
};
}
