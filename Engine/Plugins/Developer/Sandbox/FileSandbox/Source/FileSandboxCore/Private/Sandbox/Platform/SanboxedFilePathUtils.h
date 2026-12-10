// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

template<typename OptionalType> struct TOptional;

class FString;

namespace UE::FileSandboxCore
{
class FSandboxedPlatformFilePath;

/** @return Whether InNonSandboxFilePath is a file path to InMountPointRoot */
bool IsFileInMountPoint(const FString& InNonSandboxFilePath, const FSandboxedPlatformFilePath& InMountPointRoot);

/** @return Sandboxed file path if InNonSandboxFilePath is under InMountPointRoot. */
TOptional<FSandboxedPlatformFilePath> MakeSandboxedFilePathIfInMountPoint(
	const FString& InNonSandboxFilePath, const FSandboxedPlatformFilePath& InMountPointRoot
	);
}

