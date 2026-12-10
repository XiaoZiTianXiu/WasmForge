// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Notify/UAFNotifyHandler.h"
#include "UAFPlaySoundHandler.generated.h"

#define UE_API UAFDEFAULTNOTIFIES_API

/** Native handler for UUAFNotify_PlaySound. Similar to AnimNotify_PlaySound, spawns an audio component to play the given sound. */
UCLASS(MinimalAPI)
class UUAFPlaySoundHandler : public UUAFNotifyHandler
{
	GENERATED_BODY()

public:
	UE_API UUAFPlaySoundHandler(const FObjectInitializer& ObjectInitializer);

	virtual bool IsNativeNotifyHandler() const override { return true; }

	UE_API virtual void HandleNotify(UAnimNotify* Notify, const FUAFNotifyPayload& Payload) override;
};

#undef UE_API
