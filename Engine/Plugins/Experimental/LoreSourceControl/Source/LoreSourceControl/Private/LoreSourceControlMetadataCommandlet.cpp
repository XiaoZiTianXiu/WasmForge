// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "LoreSourceControlMetadataCommandlet.h"
#include "LoreSourceControlMetadata.h"
#include "LoreSourceControlUtils.h"
#include "Misc/Paths.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(LoreSourceControlMetadataCommandlet)

DEFINE_LOG_CATEGORY_STATIC(LogLoreMetadataCommandlet, Log, All);

int32 ULoreSourceControlMetadataCommandlet::Main(FString const& Params)
{
	TArray<FString> Tokens;
	TArray<FString> Switches;
	ParseCommandLine(*Params, Tokens, Switches);

	TArray<FString> Files;

	for (const FString& Switch : Switches)
	{
		FString FilesSwitch;
		FString FileCountsStr;
		if (Switch.Split(TEXT("Files="), &FilesSwitch, &FileCountsStr) || Switch.Split(TEXT("f="), &FilesSwitch, &FileCountsStr))
		{
			TArray<FString> FileCountStrs;
			if (FileCountsStr.ParseIntoArray(FileCountStrs, TEXT(",")) > 0)
			{
				Files = MoveTemp(FileCountStrs);
			}
		}
	}

	if (Files.IsEmpty())
	{
		UE_LOGF(LogLoreMetadataCommandlet, Warning, "You must specify one or more asset files using -Files=path/to/file1.uasset,path/to/file2.uasset");
		return -1;
	}

	int32 Failed = 0;
	int32 Succeeded = 0;

	for (const FString& FileName : Files)
	{
		if (FPaths::FileExists(FileName))
		{
			FString OutputFolder;
			if (Tokens.Num() != 0)
			{
				OutputFolder = Tokens[0];
			}
			if (OutputFolder.IsEmpty())
			{
				OutputFolder = LoreSourceControlUtils::FindIntermediateRoot(FileName);
			}
			if (OutputFolder.IsEmpty())
			{
				OutputFolder = FPaths::GetPath(FileName);
			}
			OutputFolder = FPaths::ConvertRelativePathToFull(OutputFolder);
			FPaths::NormalizeDirectoryName(OutputFolder);

			FString MetadataFilename = LoreSourceControlUtils::GetIntermediateMetadataPath(FileName, OutputFolder);
			FString ThumbnailFilename = LoreSourceControlUtils::GetIntermediateThumbnailPath(FileName, OutputFolder);

			bool bExtractedMetadata = LoreSourceControlMetadata::ExtractMetadata(FileName, MetadataFilename, ThumbnailFilename);
			if (bExtractedMetadata)
			{
				UE_LOGF(LogLoreMetadataCommandlet, Display, "Written thumbnail and metadata for %ls", *FileName);
				++Succeeded;
			}
			else
			{
				UE_LOGF(LogLoreMetadataCommandlet, Error, "Could not write thumbnail or metadata for %ls", *FileName);
				++Failed;
			}
		}
		else
		{
			UE_LOGF(LogLoreMetadataCommandlet, Error, "Could not find input file: %ls", *FileName);
			++Failed;
		}
	}

	return Failed;
}

