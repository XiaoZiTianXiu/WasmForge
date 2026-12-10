// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "ClientPilotBlackboardManager.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(ClientPilotBlackboardManager)

UClientPilotBlackboardManager* UClientPilotBlackboardManager::ObjectInstance = nullptr;

UClientPilotBlackboardManager* UClientPilotBlackboardManager::GetInstance()
{
#if !UE_BUILD_SHIPPING
	if (ObjectInstance == nullptr)
	{
		ObjectInstance = NewObject<UClientPilotBlackboardManager>();
		ObjectInstance->AddToRoot();
	}
#endif
	return ObjectInstance;
}
