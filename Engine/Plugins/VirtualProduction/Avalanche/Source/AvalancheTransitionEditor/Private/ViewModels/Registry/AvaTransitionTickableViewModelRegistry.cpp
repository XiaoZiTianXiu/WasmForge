// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AvaTransitionTickableViewModelRegistry.h"
#include "AvaTypeSharedPointer.h"
#include "Extensions/IAvaTransitionTickableExtension.h"
#include "ViewModels/AvaTransitionViewModel.h"

void FAvaTransitionTickableViewModelRegistry::RegisterViewModel(const TSharedRef<FAvaTransitionViewModel>& InViewModel)
{
	if (TSharedPtr<IAvaTransitionTickableExtension> Tickable = UE::AvaCore::CastSharedPtr<IAvaTransitionTickableExtension>(InViewModel))
	{
		TickablesWeak.Add(Tickable);
	}
}

void FAvaTransitionTickableViewModelRegistry::Refresh()
{
	TickablesWeak.RemoveAll(
		[](const TWeakPtr<IAvaTransitionTickableExtension>& InTickable)
		{
			return !InTickable.IsValid();	
		});
}

TStatId FAvaTransitionTickableViewModelRegistry::GetStatId() const
{
	RETURN_QUICK_DECLARE_CYCLE_STAT(FAvaTransitionTickableViewModelRegistry, STATGROUP_Tickables);
}

void FAvaTransitionTickableViewModelRegistry::Tick(float InDeltaTime)
{
	for (const TWeakPtr<IAvaTransitionTickableExtension>& TickableWeak : TickablesWeak)
	{
		if (TSharedPtr<IAvaTransitionTickableExtension> Tickable = TickableWeak.Pin())
		{
			Tickable->Tick(InDeltaTime);
		}
	}
}
