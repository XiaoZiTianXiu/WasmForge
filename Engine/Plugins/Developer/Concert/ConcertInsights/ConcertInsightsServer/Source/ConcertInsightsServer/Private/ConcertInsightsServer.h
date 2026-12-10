// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "IConcertInsightsServerModule.h"
#include "ServerTraceControls.h"
#include "Templates/UniquePtr.h"

namespace UE::ConcertInsightsServer
{
	class FConcertInsightsServerModule : public IConcertInsightsServerModule
	{
	public:
		
		//~ Begin IModuleInterface Interface
		virtual void StartupModule() override;
		virtual void ShutdownModule() override;
		//~ End IModuleInterface Interface

		FServerTraceControls& GetTraceControls() { return *TraceControls; }

	private:

		/** The local state of synchronized tracing. */
		TUniquePtr<FServerTraceControls> TraceControls;
	};
}


