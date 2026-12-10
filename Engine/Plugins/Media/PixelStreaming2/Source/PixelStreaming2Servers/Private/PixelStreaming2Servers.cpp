// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "PixelStreaming2Servers.h"
#include "SignallingServer.h"

namespace UE::PixelStreaming2Servers
{
	TSharedPtr<IServer> MakeSignallingServer()
	{
		return MakeShared<FSignallingServer>();
	}

	TSharedPtr<FMonitoredProcess> DownloadPixelStreaming2Servers(bool bSkipIfPresent)
	{
		return Utils::DownloadPixelStreaming2Servers(bSkipIfPresent);
	}
} // namespace UE::PixelStreaming2Servers
