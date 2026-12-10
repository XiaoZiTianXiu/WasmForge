// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AssetDefinition_Actor.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(AssetDefinition_Actor)

#define LOCTEXT_NAMESPACE "AssetTypeActions"

EAssetCommandResult UAssetDefinition_Actor::OpenAssets(const FAssetOpenArgs& OpenArgs) const
{
	for (const FAssetData& Asset : OpenArgs.Assets)
	{
		if (AActor* Actor = Cast<AActor>(Asset.GetAsset()))
		{
			if (Actor->OpenAssetEditor())
			{
				return EAssetCommandResult::Handled;
			}
		}
	}

	return EAssetCommandResult::Handled;
}

#undef LOCTEXT_NAMESPACE
