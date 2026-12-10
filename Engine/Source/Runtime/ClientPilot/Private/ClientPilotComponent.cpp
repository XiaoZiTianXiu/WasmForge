// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "ClientPilotComponent.h"
#include "Modules/ModuleManager.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(ClientPilotComponent)


UClientPilotComponent::UClientPilotComponent()
{
}

UClientPilotBlackboard* UClientPilotComponent::GetBlackboardInstance()
{
	return UClientPilotBlackboardManager::GetInstance() ? UClientPilotBlackboardManager::GetInstance()->PilotBlackboard : nullptr;
}

void UClientPilotComponent::ThinkAndAct() 
{
}

IMPLEMENT_MODULE(FDefaultModuleImpl, ClientPilot);
