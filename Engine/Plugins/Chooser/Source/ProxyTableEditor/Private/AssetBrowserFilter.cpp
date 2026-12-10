// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AssetBrowserFilter.h"

#include "Animation/AnimationAsset.h"
#include "Animation/Skeleton.h"
#include "Chooser.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(AssetBrowserFilter)

bool FAnimSkeletonAssetBrowserFilter::ShouldFilterAsset(const FAssetData& InAssetData) const
{
	if (!Skeleton)
	{
		return false;
	}

	// Only apply skeleton compatibility filtering to animation assets. Non-animation assets
	// (e.g. ChooserTables) don't carry a Skeleton tag, so USkeleton::ShouldFilterAsset would
	// incorrectly filter them out. Let them pass through unfiltered.
	if (!InAssetData.IsInstanceOf(UAnimationAsset::StaticClass()))
	{
		return false;
	}

	return Skeleton->ShouldFilterAsset(InAssetData);
}

void FAnimSkeletonAssetBrowserFilter::GetAllowedClassPaths(TArray<FTopLevelAssetPath>& OutClassPaths) const
{
	OutClassPaths.Add(UAnimationAsset::StaticClass()->GetClassPathName());
	OutClassPaths.Add(UChooserTable::StaticClass()->GetClassPathName());
}
