// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "PoseSearchTraceModule.h"
#include "PoseSearchTraceAnalyzer.h"
#include "PoseSearchTraceProvider.h"

namespace UE::PoseSearch
{

const FName FTraceModule::ModuleName("PoseSearchTrace");

void FTraceModule::GetModuleInfo(TraceServices::FModuleInfo& OutModuleInfo)
{
	OutModuleInfo.Name = ModuleName;
	OutModuleInfo.DisplayName = TEXT("PoseSearch");
}

void FTraceModule::OnAnalysisBegin(TraceServices::IAnalysisSession& InSession)
{
	// Add our provider and analyzer, starting our systems
	TSharedPtr<FTraceProvider> PoseSearchProvider = MakeShared<FTraceProvider>(InSession);
	InSession.AddProvider(FTraceProvider::ProviderName, PoseSearchProvider);
	InSession.AddAnalyzer(new FTraceAnalyzer(InSession, *PoseSearchProvider));
}

void FTraceModule::GetLoggers(TArray<const TCHAR*>& OutLoggers)
{
	OutLoggers.Add(TEXT("PoseSearch"));
}

void FTraceModule::GenerateReports(const TraceServices::IAnalysisSession& Session, const TCHAR* CmdLine, const TCHAR* OutputDirectory)
{
}

} // namespace UE::PoseSearch
