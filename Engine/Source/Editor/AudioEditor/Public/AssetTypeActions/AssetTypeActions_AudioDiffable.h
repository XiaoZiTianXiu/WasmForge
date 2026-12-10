// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#pragma once

#include "AssetTypeActions_Base.h"

class FAssetTypeActions_AudioDiffable : public FAssetTypeActions_Base
{
public:
	//~ Begin FAssetTypeActions_Base interface
	AUDIOEDITOR_API virtual void PerformAssetDiff(UObject* OldAsset, UObject* NewAsset, const struct FRevisionInfo& OldRevision, const struct FRevisionInfo& NewRevision) const override;;
	//~ End FAssetTypeActions_Base interface
};
