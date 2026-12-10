// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Notify/UAFNotifyHandler.h"
#include "UAFSpawnModifierNotifyHandler.generated.h"

#define UE_API UAFANIMNODE_API

/** Immediate notify handler for UUAFSpawnModifierNotifyState. Begin spawns a UAF node, end terminates it. */
UCLASS(MinimalAPI)
class UUAFSpawnModifierNotifyHandler : public UUAFNotifyHandler
{
	GENERATED_BODY()

public:
	UE_API UUAFSpawnModifierNotifyHandler(const FObjectInitializer& ObjectInitializer);

	virtual bool IsNativeNotifyHandler() const override { return true; }

	// Spawn bookkeeping must land inline on the worker thread, within module execution.
	virtual bool RunNativeHandlerOnGameThread() const override { return false; }

	UE_API virtual void HandleNotifyBegin(UAnimNotifyState* NotifyState, const FUAFNotifyPayload& Payload) override;
	UE_API virtual void HandleNotifyEnd(UAnimNotifyState* NotifyState, const FUAFNotifyPayload& Payload) override;
};

#undef UE_API
