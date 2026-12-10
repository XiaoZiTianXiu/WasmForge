// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#if UE_ENABLE_INCLUDE_ORDER_DEPRECATED_IN_5_8
#include "CoreMinimal.h"
#endif // UE_ENABLE_INCLUDE_ORDER_DEPRECATED_IN_5_8

#include "TraceServices/Containers/Timelines.h"
#include "TraceServices/Model/AnalysisSession.h"

#if UE_ENABLE_INCLUDE_ORDER_DEPRECATED_IN_5_8
#include "VisualLogger/VisualLoggerTypes.h"
#endif // UE_ENABLE_INCLUDE_ORDER_DEPRECATED_IN_5_8

struct FVisualLogEntry;

class IVisualLoggerProvider
	: public TraceServices::IProvider
	, public TraceServices::IEditableProvider
{
public:
	typedef TraceServices::ITimeline<FVisualLogEntry> VisualLogEntryTimeline;

	virtual bool ReadVisualLogEntryTimeline(uint64 InObjectId, TFunctionRef<void(const VisualLogEntryTimeline&)> Callback) const = 0;
	virtual void ReadVisualLogEntryTimelines(TFunctionRef<TraceServices::EEventEnumerate(const VisualLogEntryTimeline&)> Callback) const = 0;
	virtual void EnumerateCategories(TFunctionRef<void(const FName&)> Callback) const = 0;
};

