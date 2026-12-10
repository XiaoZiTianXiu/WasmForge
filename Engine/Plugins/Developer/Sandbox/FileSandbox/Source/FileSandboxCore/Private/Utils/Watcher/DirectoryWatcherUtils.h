// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#if UE_SANDBOX_WITH_DIRECTORY_WATCHER

class IDirectoryWatcher;
class FDirectoryWatcherModule;

namespace UE::FileSandboxCore
{
FDirectoryWatcherModule& GetDirectoryWatcherModule();
FDirectoryWatcherModule* GetDirectoryWatcherModuleIfLoaded();
IDirectoryWatcher* GetDirectoryWatcher();
IDirectoryWatcher* GetDirectoryWatcherIfLoaded();
}

#endif