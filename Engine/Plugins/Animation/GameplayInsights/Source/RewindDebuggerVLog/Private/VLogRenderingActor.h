// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Delegates/IDelegateInstance.h"
#include "UObject/ObjectMacros.h"
#include "VisualLoggerRenderingActorBase.h"
#include "VLogRenderingActor.generated.h"

/**
*	Transient actor used to draw visual logger data on level
*/

UCLASS(config = Engine, NotBlueprintable, Transient, notplaceable, AdvancedClassDisplay)
class AVLogRenderingActor : public AVisualLoggerRenderingActorBase
{
public:
	GENERATED_UCLASS_BODY()
	virtual ~AVLogRenderingActor();
	void AddLogEntry(const FVisualLogEntry& LogEntry);

	virtual void IterateDebugShapes(TFunction<void(const FTimelineDebugShapes&) > Callback) override;
	virtual bool MatchCategoryFilters(const FName& CategoryName, ELogVerbosity::Type Verbosity) const override;

private:
	/** Reset DebugShapes at frame end so every per-frame UDebugDrawService::Draw consumer ("VisLog" across multiple viewports) walks the same snapshot before it is cleared. */
	void OnEndFrame();

	FTimelineDebugShapes DebugShapes;
	FDelegateHandle EndFrameHandle;
};
