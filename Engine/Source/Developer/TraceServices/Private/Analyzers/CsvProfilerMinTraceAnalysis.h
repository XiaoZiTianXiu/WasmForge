// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Trace/Analyzer.h"
#include "Model/TimingProfilerPrivate.h"

namespace TraceServices
{

class IAnalysisSession;
class IDefinitionProvider;
class IEditableTimingProfilerProvider;
class IEditableThreadProvider;

class FCsvProfilerMinTraceAnalyzer : public UE::Trace::IAnalyzer
{
private:
	enum : uint16
	{
		RouteId_BeginCapture,
		RouteId_EndCapture,
		RouteId_BeginFrame,
		RouteId_EndFrame,
		RouteId_RegisterCategory,
		RouteId_BeginScope,
		RouteId_BeginScopeFName,
		RouteId_EndScope,
		RouteId_EndScopeFName,
		RouteId_BeginExclusiveScope,
		RouteId_EndExclusiveScope,
		RouteId_CounterInt32,
		RouteId_CounterInt32FName,
		RouteId_CounterFloat,
		RouteId_CounterFloatFName,
		RouteId_Event,
	};

	struct FOpenScope
	{
		double Time;
		uint32 TimerId;
	};

	struct FThread
	{
		uint32 Id = 0;
		TArray<FOpenScope> ScopeStack;
		//IEditableTimeline<FTimingProfilerEvent>* Timeline = nullptr;
		//uint64 LastCycle = 0;
	};

public:
	FCsvProfilerMinTraceAnalyzer(IAnalysisSession& Session, IEditableTimingProfilerProvider& InEditableTimingProfilerProvider, IEditableThreadProvider& InEditableThreadProvider);
	virtual ~FCsvProfilerMinTraceAnalyzer();

	virtual void OnAnalysisBegin(const FOnAnalysisContext& Context) override;
	virtual void OnAnalysisEnd() override;
	virtual bool OnEvent(uint16 RouteId, EStyle Style, const FOnEventContext& Context) override;

private:
	bool TryReadString(const UE::Trace::IAnalyzer::FEventData& EventData, const ANSICHAR* FieldName, const TCHAR*& OutString) const;
	uint32 GetOrAddTimerId(const FString& Name);
	const TCHAR* GetTimerName(uint32 TimerId) const;
	FThread& GetOrAddThread(uint32 ThreadId);
	void BeginScope(FThread& Thread, double BeginScopeTime, uint32 BeginScopeTimerId);
	void EndScope(FThread& Thread, double EndScopeTime, uint32 EndScopeTimerId);
	void CloseOpenScopes(double Time);

private:
	IAnalysisSession& Session;
	IEditableTimingProfilerProvider& EditableTimingProfilerProvider;
	IEditableThreadProvider& EditableThreadProvider;
	const IDefinitionProvider* DefinitionProvider = nullptr;

	TMap<int32, const TCHAR*> CategoriesMap; // category index --> persistent category name
	TMap<FString, uint32> TimerNameToIdMap; // timer name --> timer id
	TMap<uint32, const TCHAR*> TimerIdToNameMap; // timer id --> persistent timer name
	TMap<uint32, FThread*> ThreadsMap; // thread id --> thread
};

} // namespace TraceServices
