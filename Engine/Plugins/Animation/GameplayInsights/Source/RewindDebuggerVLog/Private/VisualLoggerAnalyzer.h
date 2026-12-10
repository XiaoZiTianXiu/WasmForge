// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Trace/Analyzer.h"

class FVisualLoggerProvider;
namespace TraceServices { class IAnalysisSession; }

class FVisualLoggerAnalyzer : public UE::Trace::IAnalyzer
{
public:
	FVisualLoggerAnalyzer(TraceServices::IAnalysisSession& InSession, FVisualLoggerProvider& InProvider);

	virtual void OnAnalysisBegin(const FOnAnalysisContext& Context) override;
	virtual void OnAnalysisEnd() override {}
	virtual bool OnEvent(uint16 RouteId, EStyle Style, const FOnEventContext& Context) override;

private:
	enum : uint16
	{
		RouteId_VisualLogEntry UE_DEPRECATED(5.8, "Used only to read old recordings; now using header + chunk to handle large events"),
		RouteId_VisualLogEntryHeader,
		RouteId_VisualLogEntryChunk,
		RouteId_VisualLogEntrySmall,
	};

	TraceServices::IAnalysisSession& Session;
	FVisualLoggerProvider& Provider;
};
