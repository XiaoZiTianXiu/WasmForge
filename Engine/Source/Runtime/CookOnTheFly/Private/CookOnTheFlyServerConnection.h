// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CookOnTheFly.h"

class FArrayReader;

class ICookOnTheFlyServerTransport
{
public:
	ICookOnTheFlyServerTransport() {};
	virtual ~ICookOnTheFlyServerTransport() = default;

	virtual bool Initialize(const TCHAR*) = 0;
	virtual void Disconnect() = 0;
	virtual bool SendPayload(const TArray<uint8>& Payload) = 0;
	virtual bool HasPendingPayload() = 0;
	virtual bool ReceivePayload(FArrayReader& Payload) = 0;
};

UE::Cook::ICookOnTheFlyServerConnection* MakeCookOnTheFlyServerConnection(TUniquePtr<ICookOnTheFlyServerTransport> InTransport, const FString& InHost);
