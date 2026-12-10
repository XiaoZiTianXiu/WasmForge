// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UAFAnimNodeTraceModule.h"
#include "UAFAnimNodeProvider.h"
#include "UAFAnimNodeAnalyzer.h"

FName FUAFAnimNodeTraceModule::ModuleName("UAFAnimNode");

void FUAFAnimNodeTraceModule::GetModuleInfo(TraceServices::FModuleInfo& OutModuleInfo)
{
	OutModuleInfo.Name = ModuleName;
	OutModuleInfo.DisplayName = TEXT("UAFAnimNode");
}

void FUAFAnimNodeTraceModule::OnAnalysisBegin(TraceServices::IAnalysisSession& InSession)
{
	TSharedPtr<FUAFAnimNodeProvider> Provider = MakeShared<FUAFAnimNodeProvider>(InSession);
	InSession.AddProvider(FUAFAnimNodeProvider::ProviderName, Provider);

	InSession.AddAnalyzer(new FUAFAnimNodeAnalyzer(InSession, *Provider));
}

void FUAFAnimNodeTraceModule::GetLoggers(TArray<const TCHAR *>& OutLoggers)
{
	OutLoggers.Add(TEXT("UAFAnimNode"));
}

void FUAFAnimNodeTraceModule::GenerateReports(const TraceServices::IAnalysisSession& Session, const TCHAR* CmdLine, const TCHAR* OutputDirectory)
{

}

