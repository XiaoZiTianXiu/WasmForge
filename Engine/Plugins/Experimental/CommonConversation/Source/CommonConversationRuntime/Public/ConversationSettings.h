// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Engine/DeveloperSettings.h"
#include "ConversationInstance.h"

#include "ConversationSettings.generated.h"

#define UE_API COMMONCONVERSATIONRUNTIME_API

/**
 * Conversation settings.
 */
UCLASS(MinimalAPI, Config = Game, DefaultConfig, meta = (DisplayName = "Conversation"))
class UConversationSettings : public UDeveloperSettings
{
	GENERATED_BODY()

public:

	UE_API UConversationSettings();

	UClass* GetConversationInstanceClass() const { return ConversationInstanceClass.LoadSynchronous(); }

protected:

	UPROPERTY(config, EditAnywhere, Category=Conversation)
	TSoftClassPtr<UConversationInstance> ConversationInstanceClass;
};

#undef UE_API
