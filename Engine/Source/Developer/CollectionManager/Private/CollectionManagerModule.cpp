// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "CollectionManagerModule.h"
#include "CollectionManager.h"
#include "CollectionManagerConsoleCommands.h"

IMPLEMENT_MODULE( FCollectionManagerModule, CollectionManager );
DEFINE_LOG_CATEGORY(LogCollectionManager);

void FCollectionManagerModule::StartupModule()
{
	CollectionManager = new FCollectionManager();
	ConsoleCommands = new FCollectionManagerConsoleCommands(*this);
}

void FCollectionManagerModule::ShutdownModule()
{
	if (CollectionManager != NULL)
	{
		delete CollectionManager;
		CollectionManager = NULL;
	}

	if (ConsoleCommands != NULL)
	{
		delete ConsoleCommands;
		ConsoleCommands = NULL;
	}
}

ICollectionManager& FCollectionManagerModule::Get() const
{
	check(CollectionManager);
	return *CollectionManager;
}
