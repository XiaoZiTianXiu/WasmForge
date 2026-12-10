// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "CookOnTheFlyNetServer.h"
#include "Modules/ModuleManager.h"
#include "TCPServer.h"
#include "PlatformProtocolServer.h"

DEFINE_LOG_CATEGORY(LogCookOnTheFlyNetworkServer);

class FCookOnTheFlyNetworkServerModule final
	: public UE::Cook::ICookOnTheFlyNetworkServerModule
{
public:
	virtual TSharedPtr<UE::Cook::ICookOnTheFlyNetworkServer> CreateServer(const UE::Cook::FCookOnTheFlyNetworkServerOptions& Options) override
	{
		using namespace UE::Cook;

		switch (Options.Protocol)
		{
		case ECookOnTheFlyNetworkServerProtocol::Tcp:
			return MakeShared<FCookOnTheFlyServerTCP>(Options.Port, Options.TargetPlatforms);
		case ECookOnTheFlyNetworkServerProtocol::Platform:
			return MakeShared<FCookOnTheFlyServerPlatformProtocol>(Options.TargetPlatforms);
		default:
			UE_LOGF(LogCookOnTheFlyNetworkServer, Fatal, "Unsupported protocol: %d", int(Options.Protocol));
			return nullptr;
		}
	}
};

IMPLEMENT_MODULE(FCookOnTheFlyNetworkServerModule, CookOnTheFlyNetServer);
