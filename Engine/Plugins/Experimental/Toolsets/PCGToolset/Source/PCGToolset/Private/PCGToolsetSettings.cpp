// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "PCGToolsetSettings.h"

#define LOCTEXT_NAMESPACE "PCGToolsetSettings"

UPCGToolsetSettings::UPCGToolsetSettings()
{
	// Set default directories
	SubgraphDirectories.Add(FDirectoryPath{TEXT("/PCGPrimitives/Primitives")});
	ExampleGraphDirectories.Add(FDirectoryPath{TEXT("/PCGPrimitives/Examples")});
	InstantGraphDirectories.Add(FDirectoryPath{TEXT("/PCGPrimitives/Instants")});
}

FName UPCGToolsetSettings::GetCategoryName() const
{
	return TEXT("Plugins");
}

FName UPCGToolsetSettings::GetSectionName() const
{
	return TEXT("PCGToolsetSettings");
}

#if WITH_EDITOR
FText UPCGToolsetSettings::GetSectionText() const
{
	return LOCTEXT("SectionText", "PCG Toolset");
}

FText UPCGToolsetSettings::GetSectionDescription() const
{
	return LOCTEXT("SectionDescription", "Configure AI-assisted PCG graph generation settings");
}
#endif

TSet<FName> UPCGToolsetSettings::GetSubgraphDirectories() const
{
	TSet<FName> Directories;
	for (const FDirectoryPath& DirPath : SubgraphDirectories)
	{
		Directories.Add(FName(*DirPath.Path));
	}

	return Directories;
}

TSet<FName> UPCGToolsetSettings::GetExamplesDirectories() const
{
	TSet<FName> Directories;
	for (const FDirectoryPath& DirPath : ExampleGraphDirectories)
	{
		Directories.Add(FName(*DirPath.Path));
	}

	return Directories;
}

TSet<FName> UPCGToolsetSettings::GetInstantGraphDirectories() const
{
	TSet<FName> Directories;
	for (const FDirectoryPath& DirPath : InstantGraphDirectories)
	{
		Directories.Add(FName(*DirPath.Path));
	}

	return Directories;
}

#undef LOCTEXT_NAMESPACE
