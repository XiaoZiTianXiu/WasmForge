// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Notify/UAFNotifyHandler.h"
#include "UAFSetVariableNotifyHandler.generated.h"

#define UE_API UAFDEFAULTNOTIFIES_API

/** Immediate handler for UUAFSetVariableNotifyState. Begin writes value, End restores the asset default. */
UCLASS(MinimalAPI)
class UUAFSetVariableNotifyHandler : public UUAFNotifyHandler
{
	GENERATED_BODY()

public:
	UE_API UUAFSetVariableNotifyHandler(const FObjectInitializer& ObjectInitializer);

	virtual bool IsNativeNotifyHandler() const override { return true; }

	// Writes must land inline on the worker thread to be observable this frame.
	virtual bool RunNativeHandlerOnGameThread() const override { return false; }

	UE_API virtual void HandleNotifyBegin(UAnimNotifyState* NotifyState, const FUAFNotifyPayload& Payload) override;
	UE_API virtual void HandleNotifyEnd(UAnimNotifyState* NotifyState, const FUAFNotifyPayload& Payload) override;
};

#undef UE_API
