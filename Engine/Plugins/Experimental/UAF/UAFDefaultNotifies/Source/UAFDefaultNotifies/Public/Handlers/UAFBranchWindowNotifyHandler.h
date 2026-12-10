// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Notify/UAFNotifyHandler.h"
#include "UAFBranchWindowNotifyHandler.generated.h"

#define UE_API UAFDEFAULTNOTIFIES_API

// Native no-op handler for UUAFBranchWindowNotifyState. 
UCLASS(MinimalAPI)
class UUAFBranchWindowNotifyHandler : public UUAFNotifyHandler
{
	GENERATED_BODY()

public:
	UE_API UUAFBranchWindowNotifyHandler(const FObjectInitializer& ObjectInitializer);

	virtual bool IsNativeNotifyHandler() const override { return true; }

	// No game-thread task needed - every Handle Event is a no-op, so run inline on the worker thread.
	virtual bool RunNativeHandlerOnGameThread() const override { return false; }
};

#undef UE_API
