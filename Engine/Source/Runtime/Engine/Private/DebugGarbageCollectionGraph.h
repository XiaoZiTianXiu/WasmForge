// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Engine/Canvas.h"
#include <vector>

#include "DebugGarbageCollectionGraph.generated.h"

UCLASS()
class UDebugGarbageCollectionGraph : public UObject
{
	GENERATED_BODY()

public:
	void StartDrawing();
	void StopDrawing();

	static int32 SafeDurationThreshold;

private:
	void Draw(UCanvas* Canvas, class APlayerController* PC);

	struct HistoryItem
	{
		double Time;
		double Duration;
	};
	std::vector<HistoryItem> History = {
		{0, 0}
    };

	FDelegateHandle DrawHandle;
};
