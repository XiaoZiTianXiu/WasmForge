// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "NetProfilerModule.h"

#include "AnalysisServicePrivate.h"
#include "Analyzers/NetTraceAnalyzer.h"
#include "Model/NetProfilerProvider.h"

namespace TraceServices
{

void FNetProfilerModule::GetModuleInfo(FModuleInfo& OutModuleInfo)
{
	static const FName ModuleName("TraceModule_NetProfiler");

	OutModuleInfo.Name = ModuleName;
	OutModuleInfo.DisplayName = TEXT("NetProfiler");
}

void FNetProfilerModule::OnAnalysisBegin(IAnalysisSession& Session)
{
	TSharedPtr<FNetProfilerProvider> NetProfilerProvider = MakeShared<FNetProfilerProvider>(Session);
	Session.AddProvider(GetNetProfilerProviderName(), NetProfilerProvider);

	Session.AddAnalyzer(new FNetTraceAnalyzer(Session, *NetProfilerProvider));
}

} // namespace TraceServices
