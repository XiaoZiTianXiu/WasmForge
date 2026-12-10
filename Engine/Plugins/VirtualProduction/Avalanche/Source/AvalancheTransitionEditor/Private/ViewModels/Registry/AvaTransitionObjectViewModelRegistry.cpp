// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AvaTransitionObjectViewModelRegistry.h"
#include "Extensions/IAvaTransitionObjectExtension.h"
#include "ViewModels/AvaTransitionViewModel.h"

bool TAvaTransitionViewModelRegistryKey<FObjectKey>::IsValid(const FObjectKey& InKey)
{
	return InKey != FObjectKey();
}

bool TAvaTransitionViewModelRegistryKey<FObjectKey>::TryGetKey(const TSharedRef<FAvaTransitionViewModel>& InViewModel, FObjectKey& OutKey)
{
	if (IAvaTransitionObjectExtension* ObjectExtension = InViewModel->CastTo<IAvaTransitionObjectExtension>())
	{
		if (UObject* Object = ObjectExtension->GetObject())
		{
			OutKey = Object;
			return true;
		}
	}
	return false;
}
