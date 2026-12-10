// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Provenance/Settings/ConfiguredPathUtilsC2PA.h"

#include "Misc/Paths.h"

namespace UE::ProvenanceC2PA::ConfiguredPathUtils
{
FString ToAbsolute(const FString& InPath)
{
	// ProjectDir() is relative to the process base directory, so it has to be made absolute before it can be a base.
	const FString ProjectDir = FPaths::ConvertRelativePathToFull(FPaths::ProjectDir());
	return FPaths::ConvertRelativePathToFull(ProjectDir, InPath);
}

FString ToConfigured(const FString& InAbsolutePath)
{
	const FString& ProjectDir = FPaths::ProjectDir();
	if (!FPaths::IsUnderDirectory(InAbsolutePath, ProjectDir))
	{
		return InAbsolutePath;
	}

	FString Configured = InAbsolutePath;
	FPaths::MakePathRelativeTo(Configured, *ProjectDir);
	return Configured;
}
}
