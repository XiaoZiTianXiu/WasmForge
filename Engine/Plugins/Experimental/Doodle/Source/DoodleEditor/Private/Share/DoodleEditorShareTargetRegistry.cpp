// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Share/DoodleEditorShareTargetRegistry.h"
#include "Algo/IndexOf.h"
#include "Misc/LazySingleton.h"

namespace UE::Doodle
{

FShareTargetRegistry& FShareTargetRegistry::Get()
{
	return TLazySingleton<FShareTargetRegistry>::Get();
}

FShareTargetRegistry* FShareTargetRegistry::TryGet()
{
	return TLazySingleton<FShareTargetRegistry>::TryGet();
}

void FShareTargetRegistry::TearDown()
{
	return TLazySingleton<FShareTargetRegistry>::TearDown();
}

void FShareTargetRegistry::UnregisterShareTarget(FShareTargetHandle InHandle)
{
	if (!InHandle.IsValid())
	{
		return;
	}

	const int32 Index = Algo::IndexOfBy(Handles, InHandle.Id, &FShareTargetHandle::Id);
	if (Index != INDEX_NONE && ensure(ShareTargets.IsValidIndex(Index)))
	{
		ShareTargets.RemoveAt(Index);
		Handles.RemoveAt(Index);
	}
}

TConstArrayView<TSharedRef<IShareTarget>> FShareTargetRegistry::GetShareTargets() const
{
	return ShareTargets;
}

FShareTargetHandle FShareTargetRegistry::RegisterShareTargetImpl(TSharedRef<IShareTarget> InShareTarget)
{
	FShareTargetHandle Handle;
	Handle.Id = NextId++;
	checkf(Handle.Id != 0, TEXT("Maximum number of share targets registered! Cannot generate a new id."));

	ShareTargets.Add(MoveTemp(InShareTarget));
	Handles.Add(Handle);

	return Handle;
}

} // UE::Doodle
