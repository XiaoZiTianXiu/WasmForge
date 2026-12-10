// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "ConcertInsightsServer.h"

#define LOCTEXT_NAMESPACE "FConcertInsightsServerModule"

namespace UE::ConcertInsightsServer
{
	void FConcertInsightsServerModule::StartupModule()
	{
		TraceControls = ConcertInsightsCore::FTraceControls::Make<FServerTraceControls>();
	}

	void FConcertInsightsServerModule::ShutdownModule()
	{}
}


#undef LOCTEXT_NAMESPACE
    
IMPLEMENT_MODULE(UE::ConcertInsightsServer::FConcertInsightsServerModule, ConcertInsightsServer)