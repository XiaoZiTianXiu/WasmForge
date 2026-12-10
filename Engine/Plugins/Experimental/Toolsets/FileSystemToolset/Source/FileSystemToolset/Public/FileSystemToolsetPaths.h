// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/UnrealString.h"

namespace UE::FileSystemToolset
{
	/** Sets the calling thread's relative-path context. Nested scopes restore it; workers do not inherit it. */
	class FScopedWorkingDirectory
	{
	public:
		FILESYSTEMTOOLSET_API explicit FScopedWorkingDirectory(const FString& WorkingDirectory);
		FILESYSTEMTOOLSET_API ~FScopedWorkingDirectory();
		FScopedWorkingDirectory(const FScopedWorkingDirectory&) = delete;
		FScopedWorkingDirectory& operator=(const FScopedWorkingDirectory&) = delete;

	private:
		FString ScopedWorkingDirectory;
		const FString* PreviousWorkingDirectory;
	};

	/**
	 * Resolves native, relative, file-URI, and Unreal virtual paths without raising a script error.
	 * Virtual paths retain root-containment/link checks and, in Editor, visibility and asset-root permissions.
	 * Native paths retain unrestricted filesystem semantics; file existence and OS access are checked by the caller's I/O.
	 * Call before deferring work so relative paths use the requesting thread's working-directory scope.
	 * @param bRequireWritable Also apply the Editor writable-folder policy to virtual content paths.
	 * @param OutFullPath Absolute filesystem path, valid only on success.
	 * @param OutError Failure message; empty on success.
	 */
	FILESYSTEMTOOLSET_API bool TryResolvePath(
		const FString& Path,
		bool bRequireWritable,
		FString& OutFullPath,
		FString& OutError);
}
