// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "SlateTraceModule.h"
#include "SlateProvider.h"
#include "SlateAnalyzer.h"

namespace UE
{
namespace SlateInsights
{
	
FName FSlateTraceModule::ModuleName("TraceModule_Slate");

void FSlateTraceModule::GetModuleInfo(TraceServices::FModuleInfo& OutModuleInfo)
{
	OutModuleInfo.Name = ModuleName;
	OutModuleInfo.DisplayName = TEXT("Slate");
}

void FSlateTraceModule::OnAnalysisBegin(TraceServices::IAnalysisSession& InSession)
{
	TSharedPtr<FSlateProvider> SlateProvider = MakeShared<FSlateProvider>(InSession);
	InSession.AddProvider(FSlateProvider::ProviderName, SlateProvider);

	InSession.AddAnalyzer(new FSlateAnalyzer(InSession, *SlateProvider));
}

void FSlateTraceModule::GetLoggers(TArray<const TCHAR *>& OutLoggers)
{
	OutLoggers.Add(TEXT("Slate"));
}

void FSlateTraceModule::GenerateReports(const TraceServices::IAnalysisSession& Session, const TCHAR* CmdLine, const TCHAR* OutputDirectory)
{

}

} //namespace SlateInsights
} //namespace UE
