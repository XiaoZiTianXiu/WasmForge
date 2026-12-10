// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "QuicQueues.h"


void FQuicQueues::ConsumeMessages()
{
	const double CurrentTime = FPlatformTime::Seconds();

	if (CurrentTime < (LastConsumed + ConsumeInterval.GetTotalSeconds()))
	{
		return;
	}

	ConsumeInboundMessages();
	ProcessInboundBuffers();
	ConsumeOutboundMessages();

	LastConsumed = FPlatformTime::Seconds();
}
