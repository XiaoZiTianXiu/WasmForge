// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "ConcertTraceInsightsModule.h"

#include "LogConcertInsights.h"
#include "Trace/Analysis/ProtocolEndpointAnalyzer.h"
#include "Trace/ProtocolMultiEndpointProvider.h"

namespace UE::ConcertInsightsVisualizer
{
	void FConcertTraceInsightsModule::GetModuleInfo(TraceServices::FModuleInfo& OutModuleInfo)
	{
		OutModuleInfo.Name = TEXT("ConcertTrace");
		OutModuleInfo.DisplayName = TEXT("Concert");
	}

	void FConcertTraceInsightsModule::OnAnalysisBegin(TraceServices::IAnalysisSession& Session)
	{
		UE_LOGF(LogConcertInsights, Log, "FConcertTraceInsightsModule::OnAnalysisBegin");

		const TSharedRef<FProtocolMultiEndpointProvider> Provider = MakeShared<FProtocolMultiEndpointProvider>(Session);
		Session.AddProvider(FProtocolMultiEndpointProvider::ProviderName, Provider);

		// Insights takes ownership and will call delete 
		Session.AddAnalyzer(new FProtocolEndpointAnalyzer(Session, *Provider));
	}
}
