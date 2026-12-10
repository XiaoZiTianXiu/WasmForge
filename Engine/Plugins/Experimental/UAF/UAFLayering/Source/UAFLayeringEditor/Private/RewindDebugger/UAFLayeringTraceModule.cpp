// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.


#include "UAFLayeringTraceModule.h"

#if UAF_TRACE_ENABLED

#include "UAFLayeringAnalyzer.h"
#include "UAFLayeringProvider.h"

FName FUAFLayeringTraceModule::ModuleName("UAFLayering");

void FUAFLayeringTraceModule::GetModuleInfo(TraceServices::FModuleInfo& OutModuleInfo)
{
	OutModuleInfo.Name = ModuleName;
	OutModuleInfo.DisplayName = TEXT("UAF Layering");
}

void FUAFLayeringTraceModule::OnAnalysisBegin(TraceServices::IAnalysisSession& InSession)
{
	TSharedPtr<FUAFLayeringProvider> UAFLayeringProvider = MakeShared<FUAFLayeringProvider>(InSession);
	InSession.AddProvider(FUAFLayeringProvider::ProviderName, UAFLayeringProvider);

	InSession.AddAnalyzer(new FUAFLayeringAnalyzer(InSession, *UAFLayeringProvider));
}

void FUAFLayeringTraceModule::GetLoggers(TArray<const TCHAR *>& OutLoggers)
{
	OutLoggers.Add(TEXT("UAFLayering"));
}

void FUAFLayeringTraceModule::GenerateReports(const TraceServices::IAnalysisSession& Session, const TCHAR* CmdLine, const TCHAR* OutputDirectory)
{

}
#endif //UAF_TRACE_ENABLED
