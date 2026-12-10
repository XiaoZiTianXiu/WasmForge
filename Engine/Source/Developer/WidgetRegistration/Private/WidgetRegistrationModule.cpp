// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "WidgetRegistrationModule.h"
#include "ToolkitStyle.h"
#include "Inputs/BuilderInputManager.h"
#include "Persistence/BuilderPersistenceManager.h"

IMPLEMENT_MODULE(FWidgetRegistrationModule, WidgetRegistration);

void FWidgetRegistrationModule::StartupModule()
{
	FToolkitStyle::Initialize();
	UBuilderPersistenceManager::Initialize();
	FBuilderInputManager::Initialize();
}
	
void FWidgetRegistrationModule::ShutdownModule()
{
	FToolkitStyle::Shutdown();
	UBuilderPersistenceManager::ShutDown();
	FBuilderInputManager::Shutdown();
}


