// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Templates/SharedPointer.h"
#include "SequencerFilterBarContext.generated.h"

class FSequencerFilterBar;
class UToolMenu;

DECLARE_DELEGATE_OneParam(FOnPopulateFilterBarMenu, UToolMenu*);

UCLASS()
class USequencerFilterBarContext : public UObject
{
	GENERATED_BODY()

public:
	void Init(const TWeakPtr<FSequencerFilterBar>& InFilterBarWeak)
	{
		WeakFilterBar = InFilterBarWeak;
	}

	TSharedPtr<FSequencerFilterBar> GetFilterBar() const
	{
		return WeakFilterBar.IsValid() ? WeakFilterBar.Pin() : nullptr;
	}

	FOnPopulateFilterBarMenu OnPopulateFilterBarMenu;

protected:
	TWeakPtr<FSequencerFilterBar> WeakFilterBar;
};
