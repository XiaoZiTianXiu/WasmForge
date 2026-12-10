// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "IndexedCacheStorageManager.h"

#include "Modules/ModuleManager.h"

namespace Experimental
{

void FIndexedCacheStorageModule::StartupModule()
{
	FIndexedCacheStorageManager::Get().Initialize();
}

void FIndexedCacheStorageModule::ShutdownModule()
{
}

}

IMPLEMENT_MODULE(Experimental::FIndexedCacheStorageModule, IndexedCacheStorage);

