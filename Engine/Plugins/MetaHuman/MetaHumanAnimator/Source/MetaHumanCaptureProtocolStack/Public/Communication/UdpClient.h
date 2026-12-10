// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Utility/Error.h"

#include "Runtime/Sockets/Public/IPAddress.h"

#include "Common/UdpSocketReceiver.h"
#include "Common/UdpSocketSender.h"
#include "Common/UdpSocketBuilder.h"

#include "EngineLogs.h"
#include "Engine/EngineTypes.h"
#include "Engine/EngineBaseTypes.h"

#include "Containers/UnrealString.h"

#include "Templates/UniquePtr.h"

struct FUdpClientConfigure
{
    uint16 ListenPort;
    FString MulticastIpAddress = "";
};

#define CHECK_BOOL(Function)                                    \
if (bool Result = Function; !Result)                            \
{                                                               \
    PRAGMA_DISABLE_DEPRECATION_WARNINGS                         \
    return FCaptureProtocolError("Failed to execute function"); \
    PRAGMA_ENABLE_DEPRECATION_WARNINGS                          \
}

class FUdpClient final
{
public:

    static constexpr uint32 ThreadWaitTime = 500; // Milliseconds
    static constexpr uint32 BufferSize = 2 * 1024 * 1024;

    FUdpClient();
    ~FUdpClient();

    TProtocolResult<void> Init(FUdpClientConfigure InConfig, FOnSocketDataReceived InReceiveHandler);
	TProtocolResult<void> Start();
	TProtocolResult<void> Stop();

	TProtocolResult<int32> SendMessage(const TArray<uint8>& InPayload, const FString& InEndpoint);

private:

    TUniquePtr<FSocket> UdpSocket;

    TUniquePtr<FUdpSocketReceiver> UdpReceiver;

    bool bRunning;
};
