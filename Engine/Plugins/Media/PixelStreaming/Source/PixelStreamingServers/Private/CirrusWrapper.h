// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "PixelStreamingServers.h"
#include "WebSocketProbe.h"
#include "MonitoredServerBase.h"

namespace UE::PixelStreamingServers
{
	/* The NodeJS Cirrus signalling server launched as a child process. */
	class FCirrusWrapper : public FMonitoredServerBase
	{
	public:
		FCirrusWrapper() = default;
		virtual ~FCirrusWrapper() = default;

	private:
		TUniquePtr<FWebSocketProbe> Probe;

	protected:
		/* Begin FMonitoredServerBase interface */
		void Stop() override;
		TSharedPtr<FMonitoredProcess> LaunchServerProcess(FLaunchArgs& InLaunchArgs, FString ServerAbsPath, TMap<EEndpoint, FURL>& OutEndPoints) override;
		bool TestConnection() override;
		FString GetServerResourceDirectory() override;
		/* End FMonitoredServerBase interface */
	};

} // UE::PixelStreamingServers
		