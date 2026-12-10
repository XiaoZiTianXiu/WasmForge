// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UdpMessagingTraceModule.h"
#include "UdpMessagingTraceAnalyzer.h"
#include "UdpMessagingTraceProvider.h"

namespace UE::MessagingInsights
{

FName FUdpMessagingTraceModule::ModuleName("TraceModule_UdpMessaging");

void FUdpMessagingTraceModule::GetModuleInfo(TraceServices::FModuleInfo& OutModuleInfo)
{
	OutModuleInfo.Name = ModuleName;
	OutModuleInfo.DisplayName = TEXT("UdpMessaging");
}

void FUdpMessagingTraceModule::OnAnalysisBegin(TraceServices::IAnalysisSession& InSession)
{
	TSharedRef<FUdpMessagingProvider> Provider = MakeShared<FUdpMessagingProvider>(InSession);
	InSession.AddProvider(FUdpMessagingProvider::ProviderName, Provider);
	InSession.AddAnalyzer(new FUdpMessagingAnalyzer(InSession, *Provider));
}

} // namespace UE::MessagingInsights
