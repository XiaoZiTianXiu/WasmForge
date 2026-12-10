// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MuCO/MutableStreamableManager.h"


void FMutableStreamableManager::Tick(bool bBlocking)
{
	if (bBlocking)
	{
		for (const TSharedRef<FMutableStreamableHandle>& MutableStreamableHandle : StreamableHandles)
		{
			if (!MutableStreamableHandle->bCompleted)
			{
				TArray<FSoftObjectPath> RequestedAssets;
				MutableStreamableHandle->Handle->GetRequestedAssets(RequestedAssets);

				FCookLoadScope CookLoadScope(ECookLoadType::EditorOnly);
				StreamableManager.RequestSyncLoad(RequestedAssets);

				MutableStreamableHandle->Delegate.ExecuteIfBound();
				MutableStreamableHandle->Handle->CancelHandle();
			}			
		}

		StreamableHandles.Empty();
	}
}


void FMutableStreamableManager::Shutdown()
{
	check(IsInGameThread());
	check(IsEngineExitRequested());

	const TArray<TSharedRef<FMutableStreamableHandle>> PendingHandles = MoveTemp(StreamableHandles);
	for (const TSharedRef<FMutableStreamableHandle>& MutableStreamableHandle : PendingHandles)
	{
		// Completed loads remove their handle in the completion delegate.
		check(!MutableStreamableHandle->bCompleted);

		// The handle is not cancelled, its cancel delegate would also complete the request.
		if (!MutableStreamableHandle->Handle->WasCanceled())
		{
			MutableStreamableHandle->Delegate.ExecuteIfBound();
			MutableStreamableHandle->Delegate.Unbind();
		}
	}
}


int32 FMutableStreamableManager::GetRemainingWork() const
{
	return StreamableHandles.Num();
}
