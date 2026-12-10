// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MetaHumanCharacterGeneratedAssets.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(MetaHumanCharacterGeneratedAssets)

bool FMetaHumanCharacterGeneratedAssets::RemoveAssetMetadata(TNotNull<const UObject*> InAsset)
{
	const int NumRemoved = Metadata.RemoveAll(
		[InAsset](const FMetaHumanGeneratedAssetMetadata& Candidate)
		{
			return Candidate.Object == InAsset;
		}
	);
	return NumRemoved > 0;
}