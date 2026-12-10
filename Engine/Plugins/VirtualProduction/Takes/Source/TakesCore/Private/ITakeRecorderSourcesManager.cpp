// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "ITakeRecorderSourcesManager.h"
#include "TakeRecorderSourcesManagerImpl.h"
#include "Engine/Engine.h"

ITakeRecorderSourcesManager* ITakeRecorderSourcesManager::Get()
{
	return GEngine->GetEngineSubsystem<UTakeRecorderSourcesManagerImpl>();
}

ITakeRecorderSourcesManager& ITakeRecorderSourcesManager::GetChecked()
{
	ITakeRecorderSourcesManager* Ptr = Get();
	check(Ptr);
	return *Ptr;
}
