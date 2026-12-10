// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "ChooserTraceModule.h"
#include "ChooserProvider.h"
#include "ChooserAnalyzer.h"

FName FChooserTraceModule::ModuleName("Chooser");

void FChooserTraceModule::GetModuleInfo(TraceServices::FModuleInfo& OutModuleInfo)
{
	OutModuleInfo.Name = ModuleName;
	OutModuleInfo.DisplayName = TEXT("Chooser");
}

void FChooserTraceModule::OnAnalysisBegin(TraceServices::IAnalysisSession& InSession)
{
	TSharedPtr<FChooserProvider> ChooserProvider = MakeShared<FChooserProvider>(InSession);
	InSession.AddProvider(FChooserProvider::ProviderName, ChooserProvider);

	InSession.AddAnalyzer(new FChooserAnalyzer(InSession, *ChooserProvider));
}

void FChooserTraceModule::GetLoggers(TArray<const TCHAR *>& OutLoggers)
{
	OutLoggers.Add(TEXT("Chooser"));
}

void FChooserTraceModule::GenerateReports(const TraceServices::IAnalysisSession& Session, const TCHAR* CmdLine, const TCHAR* OutputDirectory)
{

}

