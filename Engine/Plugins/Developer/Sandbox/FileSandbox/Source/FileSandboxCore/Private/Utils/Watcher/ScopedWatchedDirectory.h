// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#if UE_SANDBOX_WITH_DIRECTORY_WATCHER

#include "Containers/UnrealString.h"
#include "Delegates/IDelegateInstance.h"
#include "Templates/UnrealTemplate.h"

namespace UE::FileSandboxCore
{
/** Unregisters IDirectoryWatcher when it goes out of scope. */
class FScopedWatchedDirectory : public FNoncopyable
{
public:
	
	FScopedWatchedDirectory() = default;
	FScopedWatchedDirectory(FString InDirectory, FDelegateHandle InHandle);
	FScopedWatchedDirectory(FScopedWatchedDirectory&& Old);
	~FScopedWatchedDirectory();
	
	const FString& GetWatchedDirectory() const { return WatchedDirectory; }
	bool IsValid() const { return Handle.IsValid(); }

private:
	
	FString WatchedDirectory;
	FDelegateHandle Handle;
};
}

#endif