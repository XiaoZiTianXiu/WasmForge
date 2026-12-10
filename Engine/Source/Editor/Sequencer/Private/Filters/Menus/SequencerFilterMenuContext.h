// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Filters/SequencerTrackFilterBase.h"
#include "SequencerFilterBarContext.h"
#include "Templates/SharedPointer.h"
#include "SequencerFilterMenuContext.generated.h"

UCLASS()
class USequencerFilterMenuContext : public UObject
{
	GENERATED_BODY()

public:
	void Init(const TWeakPtr<FSequencerTrackFilter>& InFilter)
	{
		WeakFilter = InFilter;
	}

	TSharedPtr<FSequencerTrackFilter> GetFilter() const
	{
		return WeakFilter.Pin();
	}

	FOnPopulateFilterBarMenu OnPopulateFilterBarMenu;

protected:
	TWeakPtr<FSequencerTrackFilter> WeakFilter;
};
