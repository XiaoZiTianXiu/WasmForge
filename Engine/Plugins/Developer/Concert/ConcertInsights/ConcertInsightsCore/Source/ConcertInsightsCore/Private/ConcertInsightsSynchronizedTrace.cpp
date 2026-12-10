// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "ConcertInsightsSynchronizedTrace.h"

#define LOCTEXT_NAMESPACE "FConcertInsightsSynchronizedTraceModule"

namespace UE::ConcertInsightsSyncTrace
{
	void FConcertInsightsSyncTraceModule::StartupModule()
	{
    
	}

	void FConcertInsightsSyncTraceModule::ShutdownModule()
	{
    
	}
}


#undef LOCTEXT_NAMESPACE
    
IMPLEMENT_MODULE(UE::ConcertInsightsSyncTrace::FConcertInsightsSyncTraceModule, ConcertInsightsCore)