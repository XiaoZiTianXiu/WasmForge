// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Engine/EngineBaseTypes.h"
#include "HAL/Runnable.h"

#define UE_API MEDIAIOCORE_API

/**
* Implementation of WaitSyncThread
*/

class IMediaIOCoreHardwareSync;

class FMediaIOCoreWaitVSyncThread : public FRunnable
{
public:
	UE_API FMediaIOCoreWaitVSyncThread(TSharedPtr<IMediaIOCoreHardwareSync> InHardwareSync);

	UE_API virtual bool Init() override;
	UE_API virtual uint32 Run() override;

	UE_API virtual void Stop() override;
	UE_API virtual void Exit() override;

public:
	UE_API bool Wait_GameOrRenderThread();

protected:
	TSharedPtr<IMediaIOCoreHardwareSync> HardwareSync;
	FEvent* WaitVSync;
	TAtomic<bool> bWaitingForSignal;
	TAtomic<bool> bAlive;
};

#undef UE_API
