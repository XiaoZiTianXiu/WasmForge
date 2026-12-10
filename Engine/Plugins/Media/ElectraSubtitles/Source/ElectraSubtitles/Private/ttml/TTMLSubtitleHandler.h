// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "PlayerTime.h"

struct FScriptContainerElement;

namespace ElectraTTMLParser
{

class ITTMLSubtitleHandler
{
public:
	virtual ~ITTMLSubtitleHandler() = default;

	struct FActiveSubtitle
	{
		FString Text;
		Electra::FTimeRange TimeRange;
		bool bIsEmptyGap = false;
	};


	// Resets the current active range on a time discontinuity (eg. seeking).
	virtual void ClearActiveRange() = 0;

	// Updates the active subtitle range. Returns true if changed, false if not changed.
	virtual bool UpdateActiveRange(const Electra::FTimeRange& InRange) = 0;

	// Returns the active subtitle.
	virtual void GetActiveSubtitles(TArray<FActiveSubtitle>& OutSubtitles) const = 0;
};


}
