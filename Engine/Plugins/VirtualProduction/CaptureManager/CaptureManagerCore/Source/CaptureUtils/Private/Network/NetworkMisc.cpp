// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Network/NetworkMisc.h"
#include "SocketSubsystem.h"
#include "Misc/OutputDeviceRedirector.h"

namespace UE::CaptureManager
{

TOptional<FString> GetLocalIpAddress()
{
	TOptional<FString> LocalHostIPAddress;

	if (ISocketSubsystem* SocketSubsystem = ISocketSubsystem::Get(PLATFORM_SOCKETSUBSYSTEM))
	{
		bool bCanBindAll;
		TSharedPtr<FInternetAddr> LocalHostAddr = SocketSubsystem->GetLocalHostAddr(*GLog, bCanBindAll);

		if (LocalHostAddr->IsValid())
		{
			constexpr bool bAppendPort = false;
			LocalHostIPAddress = LocalHostAddr->ToString(bAppendPort);
		}
	}

	return LocalHostIPAddress;
}

TOptional<FString> GetLocalHostName()
{
	if (ISocketSubsystem* SocketSubsystem = ISocketSubsystem::Get(PLATFORM_SOCKETSUBSYSTEM))
	{
		FString HostName;
		bool bSuccess = SocketSubsystem->GetHostName(HostName);

		if (bSuccess)
		{
			return HostName;
		}
	}

	return {};
}

CAPTUREUTILS_API FString GetLocalHostNameChecked()
{
	TOptional<FString> LocalHostNameOpt = GetLocalHostName();

	if (LocalHostNameOpt.IsSet())
	{
		return *LocalHostNameOpt;
	}

	check(false);
	return TEXT("Unknown host");
}

}