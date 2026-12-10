// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "CountersModule.h"

#include "Analyzers/CountersTraceAnalysis.h"
#include "TraceServices/ModuleService.h"
#include "TraceServices/Model/AnalysisSession.h"
#include "TraceServices/Model/Counters.h"

namespace TraceServices
{

void FCountersModule::GetModuleInfo(FModuleInfo& OutModuleInfo)
{
	static const FName CountersModuleName("TraceModule_Counters");

	OutModuleInfo.Name = CountersModuleName;
	OutModuleInfo.DisplayName = TEXT("Counters");
}

void FCountersModule::OnAnalysisBegin(IAnalysisSession& Session)
{
	IEditableCounterProvider& EditableCounterProvider = EditCounterProvider(Session);
	Session.AddAnalyzer(new FCountersAnalyzer(Session, EditableCounterProvider));
}

void FCountersModule::GetLoggers(TArray<const TCHAR*>& OutLoggers)
{
	OutLoggers.Add(TEXT("Counters"));
}

} // namespace TraceServices
