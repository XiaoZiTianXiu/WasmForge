// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "IMessageContext.h"

class FMTFWireSession;

// Private transport payload for UMTF{Server,Client}OpHandler's proxy state. Kept out of
// the public handler header so test plugins don't inherit a Messaging dependency.

struct FMTFOpTransport
{
	FMTFWireSession* WireSession = nullptr;
	FMessageAddress WorkerAddress;

	FMTFOpTransport(FMTFWireSession* InSession, const FMessageAddress& InAddress)
		: WireSession(InSession)
		, WorkerAddress(InAddress)
	{
	}
};
