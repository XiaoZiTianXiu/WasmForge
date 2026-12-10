// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "RemoteConsoleServer.h"

/**
 * Platforms that use the generic UE Sockets-based TCP transport for the remote console.
 * Console platforms provide their own transports (see Engine/Platforms/<Platform>/Source/Runtime/Launch).
 */
#ifndef WITH_TCP_REMOTE_CONSOLE
#define WITH_TCP_REMOTE_CONSOLE (WITH_REMOTE_CONSOLE_SERVER && (PLATFORM_WINDOWS || PLATFORM_ANDROID))
#endif

#if WITH_TCP_REMOTE_CONSOLE

#include "CoreMinimal.h"

class FSocket;

/**
 * TCP transport adapter for FRemoteConsoleServer.
 *
 * Wraps a connected FSocket.
 */
class FTcpRemoteConsoleTransport : public FRemoteConsoleServer::ITransport
{
public:

	explicit FTcpRemoteConsoleTransport(FSocket* InSocket);

	/** Push back already-received data so HandleConnection can parse it. */
	void PushBack(const char* Buffer, int32 BufferSize);

	virtual bool Send(const char* Buffer, int32 BufferSize) override;
	virtual int32 Recv(char* Buffer, int32 BufferSize, int32 TimeoutMs = -1) override;

private:

	bool IsValid() const { return Socket != nullptr; }

	FSocket* Socket = nullptr;
	TArray<char> PushBackData;
};

#endif // WITH_TCP_REMOTE_CONSOLE
