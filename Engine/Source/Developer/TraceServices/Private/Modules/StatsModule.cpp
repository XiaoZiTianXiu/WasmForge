// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "StatsModule.h"

#include "Analyzers/StatsTraceAnalysis.h"
#include "TraceServices/Model/Counters.h"

namespace TraceServices
{

void FStatsModule::GetModuleInfo(FModuleInfo& OutModuleInfo)
{
	static const FName StatsModuleName("TraceModule_Stats");

	OutModuleInfo.Name = StatsModuleName;
	OutModuleInfo.DisplayName = TEXT("Stats");
}

void FStatsModule::OnAnalysisBegin(IAnalysisSession& Session)
{
	IEditableCounterProvider& EditableCounterProvider = EditCounterProvider(Session);
	Session.AddAnalyzer(new FStatsAnalyzer(Session, EditableCounterProvider));
}

} // namespace TraceServices
