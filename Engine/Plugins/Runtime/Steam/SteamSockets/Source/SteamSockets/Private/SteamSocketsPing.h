// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "OnlinePingInterfaceSteam.h"

/**
 * Steam Sockets ping interface implementation. See OnlinePingInterfaceSteam.h for information
 */
class FSteamSocketsPing : public FOnlinePingInterfaceSteam
{
public:
	FSteamSocketsPing(class FSteamSocketsSubsystem* InSocketSub, class FOnlineSubsystemSteam* InOnlineSub) :
		FOnlinePingInterfaceSteam(InOnlineSub),
		SocketSub(InSocketSub)
	{
	}
	
	virtual bool IsUsingP2PRelays() const override;
	virtual FString GetHostPingData() const override;
	virtual int32 GetPingFromHostData(const FString& HostPingStr) const override;
	virtual bool IsRecalculatingPing() const override;
	
protected:
	class FSteamSocketsSubsystem* SocketSub;
};
