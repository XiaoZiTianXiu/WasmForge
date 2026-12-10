// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Engine/SkinnedAssetAsyncCompileUtils.h"
#include "Engine/SkinnedAsset.h"

#if WITH_EDITOR

/*-----------------------------------------------------------------------------
	FSkinnedAssetAsyncBuildScope
-----------------------------------------------------------------------------*/
thread_local const USkinnedAsset* FSkinnedAssetAsyncBuildScope::SkinnedAssetBeingAsyncCompiled = nullptr;

FSkinnedAssetAsyncBuildScope::FSkinnedAssetAsyncBuildScope(const USkinnedAsset* SkinnedAsset)
{
	PreviousScope = SkinnedAssetBeingAsyncCompiled;
	SkinnedAssetBeingAsyncCompiled = SkinnedAsset;
}

FSkinnedAssetAsyncBuildScope::~FSkinnedAssetAsyncBuildScope()
{
	check(SkinnedAssetBeingAsyncCompiled);
	SkinnedAssetBeingAsyncCompiled = PreviousScope;
}

bool FSkinnedAssetAsyncBuildScope::ShouldWaitOnLockedProperties(const USkinnedAsset* SkinnedAsset)
{
	return SkinnedAssetBeingAsyncCompiled != SkinnedAsset;
}


/*-----------------------------------------------------------------------------
	FSkinnedAssetAsyncBuildWorker
-----------------------------------------------------------------------------*/
void FSkinnedAssetAsyncBuildWorker::DoWork()
{
	if (PostLoadContext.IsSet())
	{
		SkinnedAsset->ExecutePostLoadInternal(*PostLoadContext);
	}

	if (BuildContext.IsSet())
	{
		SkinnedAsset->ExecuteBuildInternal(*BuildContext);
	}

	if (AsyncTaskContext.IsSet())
	{
		SkinnedAsset->ExecuteAsyncTaskInternal(*AsyncTaskContext);
	}
}

#endif //WITH_EDITOR
