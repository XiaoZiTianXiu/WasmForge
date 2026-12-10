// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

class FString;

namespace UE::TakeRecorder::Private
{
/** Returns if the provided path is valid for the project */
bool IsValidPath(const FString& InPathBase);

/** Return the current default project path. */
FString GetDefaultProjectPath();

/** Resolve a path relative to the current project. */
FString ResolvePathToProject(const FString& InPath);

/** Remove the /Game or /Project part of the path. */
FString RemoveProjectFromPath(const FString& InPath);

}
