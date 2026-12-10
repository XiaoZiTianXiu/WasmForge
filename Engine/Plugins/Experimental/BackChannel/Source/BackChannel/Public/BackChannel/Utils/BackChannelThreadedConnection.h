// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Delegates/Delegate.h"
#include "HAL/Runnable.h"
#include "HAL/ThreadSafeBool.h"

#define UE_API BACKCHANNEL_API

class IBackChannelSocketConnection;

class FSocket;

DECLARE_DELEGATE_RetVal_OneParam(bool, FBackChannelListenerDelegate, TSharedRef<IBackChannelSocketConnection>);

/**
 * BackChannelClient implementation.
 */
class FBackChannelThreadedListener : public FRunnable, public TSharedFromThis<FBackChannelThreadedListener>
{
public:

	UE_API FBackChannelThreadedListener();
	UE_API ~FBackChannelThreadedListener();

	UE_API void Start(TSharedRef<IBackChannelSocketConnection> InConnection, FBackChannelListenerDelegate InDelegate);

	UE_API virtual void Stop() override;

	UE_API bool IsRunning() const;

protected:

	UE_API virtual uint32 Run() override;

private:

	TSharedPtr<IBackChannelSocketConnection>		Connection;
	FBackChannelListenerDelegate			Delegate;
	
	FThreadSafeBool							bExitRequested;
	FThreadSafeBool							bIsRunning;
	FCriticalSection						RunningCS;
};

#undef UE_API
