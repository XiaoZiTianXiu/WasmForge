// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "TedsOperationsModule.h"

#include "Modules/ModuleManager.h"

namespace UE::Editor::DataStorage::Operations
{

void FTedsOperationsModule::StartupModule()
{
	IModuleInterface::StartupModule();
}

void FTedsOperationsModule::ShutdownModule()
{
	IModuleInterface::ShutdownModule();
}

}

IMPLEMENT_MODULE(UE::Editor::DataStorage::Operations::FTedsOperationsModule, TedsOperations);
