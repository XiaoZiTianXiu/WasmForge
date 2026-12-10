// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "BuildPatchInstall.h"

#include "BuildPatchFileConstructor.h"

uint64 BuildPatchServices::CalculateRequiredDiskSpace(const IBuildManifestPtr& CurrentManifest, const IBuildManifestRef& BuildManifest, const BuildPatchServices::EInstallMode & InstallMode, const TSet<FString>& InstallTags)
{
	return FileConstructorHelpers::CalculateRequiredDiskSpace(StaticCastSharedPtr<FBuildPatchAppManifest>(CurrentManifest), StaticCastSharedRef<FBuildPatchAppManifest>(BuildManifest), InstallMode, InstallTags);
}
