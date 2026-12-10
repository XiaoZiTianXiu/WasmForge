// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/UnrealString.h"
#include "EFileChangeAction.h"
#include "Misc/Paths.h"

namespace UE::FileSandboxCore
{
/** Describes a file change. This mirrors FFileChangeData from DirectoryWatchers because that module cannot be built in all runtime configurations. */
struct FFileChange
{
	FString Filename;
	EFileChangeAction Action;
	
	FFileChange(const FString& InFilename, EFileChangeAction InAction)
		: Filename(InFilename)
		, Action(InAction)
	{
		FPaths::MakeStandardFilename(Filename);
	}
	
#if UE_SANDBOX_WITH_DIRECTORY_WATCHER
	/** @return Converts this change to the equivalent IDirectoryWatcher type. */
	FFileChangeData ToDirectoryWatcherChange() const
	{
		return FFileChangeData(Filename, ToDirectoryWatcherAction(Action));
	}
#endif
};
}
