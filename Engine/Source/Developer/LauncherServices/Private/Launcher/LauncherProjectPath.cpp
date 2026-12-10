// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Launcher/LauncherProjectPath.h"
#include "Misc/Paths.h"

FString FLauncherProjectPath::GetProjectName(const FString& ProjectPath)
{
	if (!ProjectPath.IsEmpty())
	{
		return FPaths::GetBaseFilename(ProjectPath);
	}
	return FString();
}

FString FLauncherProjectPath::GetProjectBasePath(const FString& ProjectPath)
{
	if (!ProjectPath.IsEmpty())
	{
		FString OutPath = ProjectPath;
		FPaths::MakePathRelativeTo(OutPath, *FPaths::RootDir());
		return FPaths::GetPath(OutPath);
	}
	return FString();
}
