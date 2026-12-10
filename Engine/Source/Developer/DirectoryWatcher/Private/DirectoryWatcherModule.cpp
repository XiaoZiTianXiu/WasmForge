// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "DirectoryWatcherModule.h"
#include "DirectoryWatcherPrivate.h"
#include "DirectoryWatcherProxy.h"
#include "Modules/ModuleManager.h"

IMPLEMENT_MODULE( FDirectoryWatcherModule, DirectoryWatcher );
DEFINE_LOG_CATEGORY(LogDirectoryWatcher);

void FDirectoryWatcherModule::StartupModule()
{
	DirectoryWatcher = new FDirectoryWatcherProxy();
}


void FDirectoryWatcherModule::ShutdownModule()
{
	if (DirectoryWatcher != NULL)
	{
		delete DirectoryWatcher;
		DirectoryWatcher = NULL;
	}
}

IDirectoryWatcher* FDirectoryWatcherModule::Get()
{
	return DirectoryWatcher;
}

void FDirectoryWatcherModule::RegisterExternalChanges(TArrayView<const FFileChangeData> FileChanges) const
{
	DirectoryWatcher->RegisterExternalChanges(FileChanges);
}
