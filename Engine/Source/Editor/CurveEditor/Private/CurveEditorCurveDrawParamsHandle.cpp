// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "CurveEditorCurveDrawParamsHandle.h"

#include "CurveDrawInfo.h"
#include "CurveEditorCurveDrawParamsCache.h"

namespace UE::CurveEditor
{
	/** Constructs the handle from the index in curve draw params. */
	FCurveDrawParamsHandle::FCurveDrawParamsHandle(const TSharedRef<FCurveDrawParamsCache>& InDrawParamsCache, const int32 InIndex)
		: Index(InIndex)
		, WeakDrawParamsCache(InDrawParamsCache)
	{
		CurveModelID = InDrawParamsCache->CachedDrawParams[InIndex].GetID();
	}

	FCurveDrawParams* FCurveDrawParamsHandle::Get() const
	{
		if (!WeakDrawParamsCache.IsValid())
		{
			return nullptr;
		}
		FCurveDrawParamsCache& Cache = *WeakDrawParamsCache.Pin();

		if (Cache.CachedDrawParams.IsValidIndex(Index) &&
			Cache.CachedDrawParams[Index].GetID() == CurveModelID)
		{
			return &Cache.CachedDrawParams[Index];
		}
		else 
		{
			const TArray<FCurveDrawParams>& CurveDrawParams = Cache.CachedDrawParams;
			Index = WeakDrawParamsCache.Pin()->CachedDrawParams.IndexOfByPredicate(
				[this](const FCurveDrawParams& CurveDrawParams)
				{
					return CurveDrawParams.GetID() == CurveModelID;
				});

			return Index == INDEX_NONE ? nullptr : &Cache.CachedDrawParams[Index];
		}
	}
}
