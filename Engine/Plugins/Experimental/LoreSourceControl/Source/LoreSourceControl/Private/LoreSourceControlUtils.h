// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "LoreSourceControlState.h"
#include "LoreSourceControlProgress.h"
#include "HAL/ThreadSafeBool.h"

struct FSourceControlProjectInfo;

/**
 * Helper struct for maintaining temporary files for passing to commands
 */
class FLoreScopedTempFile
{
public:
	/** Constructors - open & write string to temp file */
	FLoreScopedTempFile(const FText& InText);
	FLoreScopedTempFile(const FString& InText);
	FLoreScopedTempFile(const TArray<FString>& InLines);

	/** Destructor - delete temp file */
	~FLoreScopedTempFile();

	/** Get the filename of this temp file - empty if it failed to be created */
	const FString& GetFilename() const { return Filename; }

private:
	/** The filename we are writing to */
	FString Filename;
};

namespace LoreSourceControlUtils
{

/**
 * Checks whether someone can answer a modal prompt.
 */
bool CanPromptUser();

/**
 * Resets cached values.
 */
void Reset();

/**
 * Unlinks packages to release file handles.
 */
void UnlinkPackages(const TArray<FString>& InFiles);
void UnlinkPackagesOnMainThread(const TArray<FString>& InFiles);

/**
 * Updates the cached source control project directory / source control projects.
 */
void UpdateSourceControlProjectDir(FString&& InProjectDir);
void UpdateSourceControlProjects(TArray<FSourceControlProjectInfo>&& InProjects);

/**
 * Returns the cached source control project directory.
 * This is the project directory of the MAIN project.
 */
FString GetSourceControlProjectDir();

/**
 * Returns the cached source control project directories.
 * These are the project directories of ALL projects.
 */
TArray<FString> GetSourceControlProjectDirs();

/**
 * Returns the cached source control repositories.
 * These are the repository directory roots that contain ALL projects.
 */
TArray<FString> GetSourceControlRepositories();

/**
 * Returns the cached source control projects.
 * These are the project infos of ALL projects.
 */
TArray<FSourceControlProjectInfo> GetSourceControlProjects();

/**
 * Returns the source control locations.
 * UE:   All content folders.
 * UEFN: All project folders.
 * @returns
 */
TArray<FString> GetSourceControlLocations();
TArray<FString> GetSourceControlLocationsUnderRoot(const FString& InRoot);

/**
 * Determines the paths to the Lore repository roots (if any)
 * @returns an array of roots
 */
TArray<FString> FindRepositoryRoots(const TArray<FString>& InPaths);

/**
 * Determines the path to the Lore repository root (if any)
 * @returns an empty string if the path is not part of a Lore repository
 */
FString FindRepositoryRoot(const FString& InPath);

/**
 * Determines the path to the Lore intermediate root (if any)
 * @returns an empty string if the path is not part of a Lore repository
 */
FString FindIntermediateRoot(const FString& InPath);

/**
 * Determines the path to the Lore file root for conflicting assets (if any)
 * @returns an empty string if the path is not part of a Lore repository
 */
FString FindConflictFileRoot(const FString& InPath);

/**
 * Determines the path to the Lore thumbnail root for conflicting assets (if any)
 * @returns an empty string if the path is not part of a Lore repository
 */
FString FindConflictThumbnailRoot(const FString& InPath);

/**
 * Determines the path to the Lore metadata root for conflicting assets (if any)
 * @returns an empty string if the directory is not part of a Lore repository
 */
FString FindConflictMetadataRoot(const FString& InPath);

/**
 * Returns the temporary path to store the extracted metadata of the given file.
 * This should be in sync with what the CLI expects.
 * @param InPath An absolute path.
 * @returns an empty string if the directory is not part of a Lore repository
 */
FString GetIntermediateMetadataPath(const FString& InPath, const FString& InIntermediateRoot = FString());

/**
 * Returns the temporary path to store the extracted thumbnail of the given file.
 * This should be in sync with what the CLI expects.
 * @param InPath An absolute path.
 * @returns an empty string if the path is not part of a Lore repository
 */
FString GetIntermediateThumbnailPath(const FString& InPath, const FString& InIntermediateRoot = FString());

/**
 * Returns the path where to find the version of the given conflicting file.
 * This should be in sync with what the CLI uses.
 * @param InPath An absolute path.
 * @returns an empty string if the path is not part of a Lore repository
 */
FString GetConflictFilePathBase(const FString& InPath);
FString GetConflictFilePathMine(const FString& InPath);
FString GetConflictFilePathTheirs(const FString& InPath);

/**
 * Returns the path where to find the thumbnail of the given conflicting file.
 * This should be in sync with what the CLI uses.
 * @param InPath An absolute path.
 * @returns an empty string if the path is not part of a Lore repository
 *          the returned file path does not necessarily exist!
 */
FString GetConflictThumbnailPathMine(const FString& InPath);
FString GetConflictThumbnailPathTheirs(const FString& InPath);

/**
 * Returns the path where to find the metadata of the given conflicting file.
 * This should be in sync with what the CLI uses.
 * @param InPath An absolute path.
 * @returns an empty string if the path is not part of a Lore repository
 *          the returned file path does not necessarily exist!
 */
FString GetConflictMetadataPathMine(const FString& InPath);
FString GetConflictMetadataPathTheirs(const FString& InPath);

/**
 * Finds out if the given directory is part of a URCv1/URCv2 repository
 *
 * @param	InPath				The directory to check
 * @param	bUseCache			The cache can be used
 * @returns true if a Lore repository was found.
 */
bool IsRepositoryV1(bool bUseCache = false);
bool IsRepositoryV1(const FString& InPath, bool bUseCache = false);
bool IsRepositoryV2(bool bUseCache = false);
bool IsRepositoryV2(const FString& InPath, bool bUseCache = false);

/**
 * Checks if a file contains conflict markers
 * @param	InMergeableFile		The file path to check
 * @returns	true if file does contain conflict markers.
 *			false otherwise
 */
bool IsConflictRemaining(const FString& InMergeableFile);

/**
 * Checks if a file is located under a source control location.
 * @param	InFile				The file path to check
 * @returns	true if file is under source control.
 *			false otherwise
 */
bool IsUnderSourceControlLocation(const FString& InFile);

/**
 * Returns a pretty personal branch name instead of name-GUID format
 * @param InBranchName		The original branch name
 * @param InOwnerName		Owner name of the personal branch
 * @returns The name of the branch suited for display
 */
FText GetPersonalBranchDisplayName(const FString& InBranchName, const FString& InOwnerName);

/**
 * Returns a pretty asset name
 * @param InPath			The path to the file
 */
FText GetAssetDisplayName(const FString& InPath);

}