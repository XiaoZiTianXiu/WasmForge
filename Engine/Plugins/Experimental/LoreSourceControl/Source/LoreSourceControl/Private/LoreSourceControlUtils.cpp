// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "LoreSourceControlUtils.h"
#include "LoreSourceControlTasks.h"
#include "SourceControlHelpers.h"
#include "PackageTools.h"
#include "ISourceControlModule.h"
#include "HAL/PlatformFileManager.h"
#include "HAL/FileManager.h"
#include "Misc/FileHelper.h"
#include "Misc/PackageName.h"
#include "Misc/Paths.h"
#include "Misc/PathViews.h"
#include "Misc/SecureHash.h"
#include "Tasks/Task.h"
#include "UObject/Linker.h"
#include "UObject/Package.h"
#include "UObject/PrimaryAssetId.h"
#include "AssetRegistry/AssetData.h"
#include "AssetRegistry/IAssetRegistry.h"
#include "CoreGlobals.h"
#include "Framework/Application/SlateApplication.h"
#include "Misc/App.h"

FLoreScopedTempFile::FLoreScopedTempFile(const FText& InText)
{
	Filename = FPaths::CreateTempFilename(*FPaths::ProjectLogDir(), TEXT("URC-Temp"), TEXT(".txt"));
	if (!FFileHelper::SaveStringToFile(InText.ToString(), *Filename, FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM))
	{
		UE_LOGF(LogSourceControl, Error, "Failed to write to temp file: %ls", *Filename);
	}
}

FLoreScopedTempFile::FLoreScopedTempFile(const FString& InText)
{
	Filename = FPaths::CreateTempFilename(*FPaths::ProjectLogDir(), TEXT("URC-Temp"), TEXT(".txt"));
	if (!FFileHelper::SaveStringToFile(InText, *Filename, FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM))
	{
		UE_LOGF(LogSourceControl, Error, "Failed to write to temp file: %ls", *Filename);
	}
}

FLoreScopedTempFile::FLoreScopedTempFile(const TArray<FString>& InLines)
{
	Filename = FPaths::CreateTempFilename(*FPaths::ProjectLogDir(), TEXT("URC-Temp"), TEXT(".txt"));
	if (!FFileHelper::SaveStringArrayToFile(InLines, *Filename, FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM))
	{
		UE_LOGF(LogSourceControl, Error, "Failed to write to temp file: %ls", *Filename);
	}
}

FLoreScopedTempFile::~FLoreScopedTempFile()
{
	if (FPaths::FileExists(Filename))
	{
		if (!FPlatformFileManager::Get().GetPlatformFile().DeleteFile(*Filename))
		{
			UE_LOGF(LogSourceControl, Error, "Failed to delete temp file: %ls", *Filename);
		}
	}
}

namespace
{

// Removes locations that are already covered by another location in the list,
// e.g. drops "/path/to/Content" when "/path/to" is also present.
static void DeduplicateOverlappingLocations(TArray<FString>& InOutLocations)
{
	for (FString& Location : InOutLocations)
	{
		FPaths::NormalizeDirectoryName(Location);
	}
	InOutLocations.Sort();

	// After sorting lexicographically, any descendant of a kept location appears
	// directly after it (or after another descendant of the same kept location),
	// so checking against the most recent kept entry is sufficient.
	int32 KeepIndex = 0;
	for (int32 Index = 1; Index < InOutLocations.Num(); ++Index)
	{
		if (!FPathViews::IsParentPathOf(InOutLocations[KeepIndex], InOutLocations[Index]))
		{
			++KeepIndex;
			if (KeepIndex != Index)
			{
				InOutLocations[KeepIndex] = MoveTemp(InOutLocations[Index]);
			}
		}
	}
	if (!InOutLocations.IsEmpty())
	{
		InOutLocations.SetNum(KeepIndex + 1);
	}
}

}

namespace LoreSourceControlUtils
{

static FCriticalSection CachedLock;

static TSet<FString> CachedRepositoryV1Roots;
static TSet<FString> CachedRepositoryV2Roots;
static TMap<FString, FString> CachedRepositoryDataDirs;
static TMap<FString, FString> CachedRepositoryDirs;

static FString CachedSourceControlProjectDir;
static TArray<FSourceControlProjectInfo> CachedSourceControlProjects;
static TArray<FString> CachedSourceControlLocations;
static TArray<FString> CachedSourceControlRepositories;

}

namespace LoreSourceControlUtils
{

bool CanPromptUser()
{
	return !FApp::IsUnattended() && !GIsRunningUnattendedScript && !IsRunningCommandlet() && FSlateApplication::IsInitialized();
}

void Reset()
{
	FScopeLock ScopedLock(&CachedLock);

	CachedRepositoryV1Roots.Empty();
	CachedRepositoryV2Roots.Empty();
	CachedRepositoryDataDirs.Empty();
	CachedRepositoryDirs.Empty();

	CachedSourceControlProjectDir.Empty();
	CachedSourceControlProjects.Empty();
	CachedSourceControlLocations.Empty();
	CachedSourceControlRepositories.Empty();
}

void UnlinkPackages(const TArray<FString>& InFiles)
{
	TArray<FString> PackageNames;

	// Find the ones that are asset packages.
	for (const FString& FileName : InFiles)
	{
		FString PackageName;
		if (FPackageName::TryConvertFilenameToLongPackageName(FileName, PackageName))
		{
			PackageNames.Add(PackageName);
		}
	}

	// Release file locks on them.
	if (PackageNames.Num() > 0)
	{
		TArray<UObject*> LoadedObjects;
		TArray<int32> PendingPackageRequestIds;
		LoadedObjects.Reserve(PackageNames.Num());
		PendingPackageRequestIds.Reserve(PackageNames.Num());
		for (const FString& PackageName : PackageNames)
		{
			UPackage* Package = FindPackage(nullptr, *PackageName);
			if (Package)
			{
				LoadedObjects.Emplace(Package);

				if (!Package->IsFullyLoaded())
				{
					PendingPackageRequestIds.Emplace(LoadPackageAsync(PackageName));
				}
			}
		}

		FlushAsyncLoading(PendingPackageRequestIds);
		ResetLoaders(LoadedObjects);
	}
}

void UnlinkPackagesOnMainThread(const TArray<FString>& InFiles)
{
	LoreSourceControlTasks::ExecuteOnGameThreadAndWait(UE_SOURCE_LOCATION,
		[&InFiles]()
		{
			LoreSourceControlUtils::UnlinkPackages(InFiles);
		}
	);
}

void UpdateSourceControlProjectDir(FString&& InProjectDir)
{
	FScopeLock ScopedLock(&CachedLock);

	CachedSourceControlProjectDir = MoveTemp(InProjectDir);
}

void UpdateSourceControlProjects(TArray<FSourceControlProjectInfo>&& InProjects)
{
	// Build outside CachedLock, worker threads take it for every repository root lookup.
	TArray<FSourceControlProjectInfo> Projects = MoveTemp(InProjects);
	TArray<FString> Locations;
	TArray<FString> Repositories;

	// Sort so that the main project remains first, following by the rest in alphabetic order.
	if (Projects.Num() > 2)
	{
		Algo::SortBy(MakeArrayView(Projects.GetData() + 1, Projects.Num() - 1),
			[](const FSourceControlProjectInfo& Project)
			{
				return FPaths::GetCleanFilename(Project.ProjectDirectory);
			}
		);
	}

	// Locations derive from projects.
	if (Projects.IsEmpty())
	{
		// UE style - focus on content only.
		Locations = SourceControlHelpers::GetSourceControlLocations(/*bContentOnly*/true);
	}
	else
	{
		// UEFN style - focus on the entire project directory. Custom projects can have
		// overlapping roots (e.g. one project's dir nested under another's), so prune
		// descendants to avoid double-iterating the same files on disk.
		Locations = SourceControlHelpers::GetSourceControlLocations(/*bContentOnly*/false);
		DeduplicateOverlappingLocations(Locations);
	}

	// Repositories derive from projects.
	if (Projects.IsEmpty())
	{
		const FString RepositoryRoot = LoreSourceControlUtils::FindRepositoryRoot(GetSourceControlProjectDir());
		if (RepositoryRoot.Len() > 0)
		{
			Repositories.Add(RepositoryRoot);
		}
	}
	else
	{
		for (const FSourceControlProjectInfo& Project : Projects)
		{
			const FString RepositoryRoot = LoreSourceControlUtils::FindRepositoryRoot(Project.ProjectDirectory);
			if (RepositoryRoot.Len() > 0)
			{
				Repositories.AddUnique(RepositoryRoot);
			}
		}
	}

	FScopeLock ScopedLock(&CachedLock);

	CachedSourceControlProjects = MoveTemp(Projects);
	CachedSourceControlLocations = MoveTemp(Locations);
	CachedSourceControlRepositories = MoveTemp(Repositories);
}

FString GetSourceControlProjectDir()
{
	FScopeLock ScopedLock(&CachedLock);

	return CachedSourceControlProjectDir;
}

TArray<FString> GetSourceControlProjectDirs()
{
	FScopeLock ScopedLock(&CachedLock);

	TArray<FString> SourceControlProjectDirs;
	if (CachedSourceControlProjects.Num() > 0)
	{
		for (const FSourceControlProjectInfo& Project : CachedSourceControlProjects)
		{
			const FString SourceControlProjectDir = Project.ProjectDirectory;
			if (SourceControlProjectDir.Len() > 0)
			{
				SourceControlProjectDirs.Add(SourceControlProjectDir);
			}
		}
	}
	else
	{
		const FString SourceControlProjectDir = GetSourceControlProjectDir();
		if (SourceControlProjectDir.Len() > 0)
		{
			SourceControlProjectDirs.Add(SourceControlProjectDir);
		}
	}
	return SourceControlProjectDirs;
}

TArray<FSourceControlProjectInfo> GetSourceControlProjects()
{
	FScopeLock ScopedLock(&CachedLock);

	return CachedSourceControlProjects;
}

TArray<FString> GetSourceControlLocations()
{
	FScopeLock ScopedLock(&CachedLock);

	return CachedSourceControlLocations;
}

TArray<FString> GetSourceControlLocationsUnderRoot(const FString& InRoot)
{
	FScopeLock ScopedLock(&CachedLock);

	TArray<FString> SourceControlLocations;
	for (const FString& Location : CachedSourceControlLocations)
	{
		if (FPathViews::IsParentPathOf(InRoot, Location))
		{
			SourceControlLocations.Emplace(Location);
		}
	}
	return MoveTemp(SourceControlLocations);
}

TArray<FString> GetSourceControlRepositories()
{
	FScopeLock ScopedLock(&CachedLock);

	return CachedSourceControlRepositories;
}

TArray<FString> FindRepositoryRoots(const TArray<FString>& InPaths)
{
	TSet<FString> RepositoryRoots;

	// Check on file heuristics.
	// - See if any of the project is a URC v1 or v2 project.
	// - See if the project is part of the currently loaded custom projects.
	if (RepositoryRoots.IsEmpty() && InPaths.Num() > 0)
	{
		TSet<FString> InvalidRoots;
		InvalidRoots.Reserve(InPaths.Num());

		const TArray<FSourceControlProjectInfo> CustomProjects = GetSourceControlProjects();
		for (const FString& Path : InPaths)
		{
			FString RepositoryRoot = LoreSourceControlUtils::FindRepositoryRoot(Path);
			if (RepositoryRoot.IsEmpty())
			{
				continue;
			}
			if (InvalidRoots.Contains(RepositoryRoot))
			{
				continue;
			}

			if (CustomProjects.Num() > 0)
			{
				if (!CustomProjects.ContainsByPredicate([RepositoryRoot](const FSourceControlProjectInfo& ProjectInfo) { return ProjectInfo.ProjectDirectory == RepositoryRoot; }))
				{
					InvalidRoots.Emplace(RepositoryRoot);
					continue;
				}
			}

			if (LoreSourceControlUtils::IsRepositoryV2(RepositoryRoot, /*bUseCache=*/true))
			{
				RepositoryRoots.Emplace(RepositoryRoot);
			}
			else if (LoreSourceControlUtils::IsRepositoryV1(RepositoryRoot, /*bUseCache=*/true))
			{
				RepositoryRoots.Emplace(RepositoryRoot);
			}

			InvalidRoots.Emplace(RepositoryRoot);
		}
	}

	// Check on main project directory.
	if (RepositoryRoots.IsEmpty())
	{
		const FString RepositoryRoot = LoreSourceControlUtils::FindRepositoryRoot(LoreSourceControlUtils::GetSourceControlProjectDir());
		if (RepositoryRoot.Len() > 0)
		{
			if (LoreSourceControlUtils::IsRepositoryV2(RepositoryRoot, /*bUseCache=*/true))
			{
				RepositoryRoots.Emplace(RepositoryRoot);
			}
			else if (LoreSourceControlUtils::IsRepositoryV1(RepositoryRoot, /*bUseCache=*/true))
			{
				RepositoryRoots.Emplace(RepositoryRoot);
			}
		}
	}

	// Check on desired default.
	if (RepositoryRoots.IsEmpty())
	{
		const FString RepositoryRoot = LoreSourceControlUtils::GetSourceControlProjectDir(); // Could be empty.
		if (RepositoryRoot.Len() > 0)
		{
			RepositoryRoots.Emplace(RepositoryRoot);
		}
	}

	return RepositoryRoots.Array();
}

FString FindRepositoryRoot(const FString& InPath, FString& OutDataDir)
{
	FScopeLock ScopedLock(&CachedLock);

	FString Path = FPaths::ConvertRelativePathToFull(InPath);
	FPaths::NormalizeDirectoryName(Path);

	// Do we have a cached value for a directory to speed up project directory -> repository root lookups?
	const bool bIsDirectory = FPaths::GetExtension(InPath, false).IsEmpty();
	if (bIsDirectory)
	{
		if (const FString* Root = CachedRepositoryDirs.Find(Path))
		{
			OutDataDir = CachedRepositoryDataDirs[*Root];
			return *Root;
		}
	}

	// Do we have a cached value?
	if (CachedRepositoryV1Roots.Num() > 0)
	{
		for (const FString& Root : CachedRepositoryV1Roots)
		{
			if (FPathViews::IsParentPathOf(Root, Path))
			{
				OutDataDir = CachedRepositoryDataDirs[Root];
				return Root;
			}
		}
	}
	if (CachedRepositoryV2Roots.Num() > 0)
	{
		for (const FString& Root : CachedRepositoryV2Roots)
		{
			if (FPathViews::IsParentPathOf(Root, Path))
			{
				OutDataDir = CachedRepositoryDataDirs[Root];
				return Root;
			}
		}
	}

	// Look for the "id" file present at the root of every Lore repository in a ".urc" or ".lore" subdirectory
	FString PathToRepositoryRoot = Path;
	while (!PathToRepositoryRoot.IsEmpty())
	{
		const FString PathToV1File = PathToRepositoryRoot / TEXT(".urc") / TEXT("urc.sqlite");
		const FString PathToV2FileUrc = PathToRepositoryRoot / TEXT(".urc") / TEXT("id");
		const FString PathToV2FileLore = PathToRepositoryRoot / TEXT(".lore") / TEXT("id");

		const bool bFoundV2Lore = IFileManager::Get().FileExists(*PathToV2FileLore);
		if (bFoundV2Lore)
		{
			// Found V2 repository!
			CachedRepositoryV1Roots.Remove(PathToRepositoryRoot);
			CachedRepositoryV2Roots.Add(PathToRepositoryRoot);
			CachedRepositoryDataDirs.Add(PathToRepositoryRoot, TEXT(".lore"));
			OutDataDir = TEXT(".lore");
			break;
		}
		
		const bool bFoundV2Urc = IFileManager::Get().FileExists(*PathToV2FileUrc);
		if (bFoundV2Urc)
		{
			// Found V2 repository!
			CachedRepositoryV1Roots.Remove(PathToRepositoryRoot);
			CachedRepositoryV2Roots.Add(PathToRepositoryRoot);
			CachedRepositoryDataDirs.Add(PathToRepositoryRoot, TEXT(".urc"));
			OutDataDir = TEXT(".urc");
			break;
		}

		const bool bFoundV1 = IFileManager::Get().FileExists(*PathToV1File);
		if (bFoundV1)
		{
			// Found V1 repository!
			CachedRepositoryV1Roots.Add(PathToRepositoryRoot);
			CachedRepositoryV2Roots.Remove(PathToRepositoryRoot);
			CachedRepositoryDataDirs.Add(PathToRepositoryRoot, TEXT(".urc"));
			OutDataDir = TEXT(".urc");
			break;
		}

		int32 LastSlashIndex;
		if (PathToRepositoryRoot.FindLastChar('/', LastSlashIndex))
		{
			PathToRepositoryRoot.LeftInline(LastSlashIndex);
		}
		else
		{
			PathToRepositoryRoot.Empty();
		}
	}

	if (bIsDirectory && !PathToRepositoryRoot.IsEmpty())
	{
		CachedRepositoryDirs.Add(Path, PathToRepositoryRoot);
	}

	return PathToRepositoryRoot;
}

FString FindRepositoryRoot(const FString& InPath)
{
	FString DummyDataDir;
	return FindRepositoryRoot(InPath, DummyDataDir);
}

FString FindIntermediateRoot(const FString& InPath)
{
	FString PathToRepositoryRoot = FindRepositoryRoot(InPath);
	if (!PathToRepositoryRoot.IsEmpty())
	{
		FTCHARToUTF8 RepositoryRootLowerCase(*PathToRepositoryRoot.ToLower());
		FString RepositoryRootHash = FMD5::HashBytes((const uint8*)RepositoryRootLowerCase.Get(), RepositoryRootLowerCase.Length());
		FString PlatformTempDir = FPlatformProcess::UserTempDir();

		return FPaths::Combine(PlatformTempDir, RepositoryRootHash);
	}
	return FString();
}

FString FindConflictFileRoot(const FString& InPath)
{
	FString DataDir;
	FString PathToRepositoryRoot = FindRepositoryRoot(InPath, DataDir);
	if (!PathToRepositoryRoot.IsEmpty())
	{
		return FPaths::ProjectSavedDir() / TEXT("Lore") / FString::Printf(TEXT("%u"), GetTypeHash(PathToRepositoryRoot)) / TEXT("conflicts");
	}
	return FString();
}

FString FindConflictThumbnailRoot(const FString& InPath)
{
	const FString ConflictFileRoot = FindConflictFileRoot(InPath);
	if (!ConflictFileRoot.IsEmpty())
	{
		return ConflictFileRoot / TEXT("conflicts_thumbnails");
	}
	return FString();
}

FString FindConflictMetadataRoot(const FString& InPath)
{
	const FString ConflictFileRoot = FindConflictFileRoot(InPath);
	if (!ConflictFileRoot.IsEmpty())
	{
		return ConflictFileRoot / TEXT("conflicts_metadata");
	}
	return FString();
}

FString GetIntermediatePath(const FString& InPath, const FString& InIntermediateRoot)
{
	FString PathToRepositoryRoot = FindRepositoryRoot(InPath);
	FString PathToIntermediateRoot = InIntermediateRoot.IsEmpty() ? FindIntermediateRoot(InPath) : InIntermediateRoot;
	if (!PathToRepositoryRoot.IsEmpty() && !PathToIntermediateRoot.IsEmpty())
	{
		PathToRepositoryRoot += TEXT("/");

		FString PathRelative = *InPath;
		if (FPaths::MakePathRelativeTo(PathRelative, *PathToRepositoryRoot))
		{
			FString Result = FPaths::Combine(PathToIntermediateRoot, PathRelative);
			FPaths::NormalizeFilename(Result);

			return Result;
		}
	}

	return FString();
}

FString GetIntermediateMetadataPath(const FString& InPath, const FString& InIntermediateRoot)
{
	FString IntermediatePath = GetIntermediatePath(InPath, InIntermediateRoot);
	if (!IntermediatePath.IsEmpty())
	{
		return FPaths::GetBaseFilename(IntermediatePath, false) + TEXT(".metadata.json");
	}
	return FString();
}

FString GetIntermediateThumbnailPath(const FString& InPath, const FString& InIntermediateRoot)
{
	FString IntermediatePath = GetIntermediatePath(InPath, InIntermediateRoot);
	if (!IntermediatePath.IsEmpty())
	{
		return FPaths::GetBaseFilename(IntermediatePath, false) + TEXT(".thumbnail.png");
	}
	return FString();
}

FString GetConflictFilePath(const FString& InPath, const FString& InKind /* mine / theirs / base */)
{
	FString PathToRepositoryRoot = FindRepositoryRoot(InPath);
	FString PathToFileRoot = FindConflictFileRoot(InPath);
	if (!PathToRepositoryRoot.IsEmpty() && !PathToFileRoot.IsEmpty())
	{
		PathToRepositoryRoot += TEXT("/");

		FString PathRelative = *InPath;
		if (FPaths::MakePathRelativeTo(PathRelative, *PathToRepositoryRoot))
		{
			FString Result;
			Result = FPaths::Combine(PathToFileRoot, InKind, PathRelative);
			FPaths::NormalizeFilename(Result);

			return Result;
		}
	}
	return FString();
}

FString GetConflictFilePathBase(const FString& InPath)
{
	return GetConflictFilePath(InPath, TEXT("base"));
}

FString GetConflictFilePathMine(const FString& InPath)
{
	return GetConflictFilePath(InPath, TEXT("mine"));
}

FString GetConflictFilePathTheirs(const FString& InPath)
{
	return GetConflictFilePath(InPath, TEXT("theirs"));
}

FString GetConflictThumbnailPath(const FString& InPath, const FString& InKind /* mine / theirs / base */)
{
	FString PathToRepositoryRoot = FindRepositoryRoot(InPath);
	FString PathToThumbnailRoot = FindConflictThumbnailRoot(InPath);
	if (!PathToRepositoryRoot.IsEmpty() && !PathToThumbnailRoot.IsEmpty())
	{
		PathToRepositoryRoot += TEXT("/");

		FString PathRelative = *InPath;
		if (FPaths::MakePathRelativeTo(PathRelative, *PathToRepositoryRoot))
		{
			FString Result;
			Result = FPaths::Combine(PathToThumbnailRoot, InKind, PathRelative);
			Result = FPaths::ChangeExtension(Result, TEXT(".png"));
			FPaths::NormalizeFilename(Result);

			return Result;
		}
	}
	return FString();
}

FString GetConflictThumbnailPathMine(const FString& InPath)
{
	return GetConflictThumbnailPath(InPath, TEXT("mine"));
}

FString GetConflictThumbnailPathTheirs(const FString& InPath)
{
	return GetConflictThumbnailPath(InPath, TEXT("theirs"));
}

FString GetConflictMetadataPath(const FString& InPath, const FString& InKind /* mine / theirs / base */)
{
	FString PathToRepositoryRoot = FindRepositoryRoot(InPath);
	FString PathToMetadataRoot = FindConflictMetadataRoot(InPath);
	if (!PathToRepositoryRoot.IsEmpty() && !PathToMetadataRoot.IsEmpty())
	{
		PathToRepositoryRoot += TEXT("/");

		FString PathRelative = *InPath;
		if (FPaths::MakePathRelativeTo(PathRelative, *PathToRepositoryRoot))
		{
			FString Result;
			Result = FPaths::Combine(PathToMetadataRoot, InKind, PathRelative);
			Result = FPaths::ChangeExtension(Result, TEXT(".json"));
			FPaths::NormalizeFilename(Result);

			return Result;
		}
	}
	return FString();
}

FString GetConflictMetadataPathMine(const FString& InPath)
{
	return GetConflictMetadataPath(InPath, TEXT("mine"));
}

FString GetConflictMetadataPathTheirs(const FString& InPath)
{
	return GetConflictMetadataPath(InPath, TEXT("theirs"));
}

bool UpdateRepositoryRootCache(const FString& InPath)
{
	FString RepositoryRoot = FindRepositoryRoot(InPath);
	return (RepositoryRoot.Len() > 0);
}

bool UpdateRepositoryRootCache()
{
	return UpdateRepositoryRootCache(LoreSourceControlUtils::GetSourceControlProjectDir());
}

bool IsRepositoryV1(bool bUseCache /* = false */)
{
	return IsRepositoryV1(LoreSourceControlUtils::GetSourceControlProjectDir(), bUseCache);
}

bool IsRepositoryV1(const FString& InPath, bool bUseCache /* = false */)
{
	FScopeLock ScopedLock(&CachedLock);

	if (!bUseCache)
	{
		CachedRepositoryV1Roots.Empty();
		CachedRepositoryDirs.Empty();
		UpdateRepositoryRootCache(InPath);
	}

	for (const FString& Root : CachedRepositoryV1Roots)
	{
		if (FPathViews::IsParentPathOf(Root, InPath))
		{
			return true;
		}
	}

	return false;
}

bool IsRepositoryV2(bool bUseCache /* = false */)
{
	return IsRepositoryV2(LoreSourceControlUtils::GetSourceControlProjectDir(), bUseCache);
}

bool IsRepositoryV2(const FString& InPath, bool bUseCache /* = false */)
{
	FScopeLock ScopedLock(&CachedLock);

	if (!bUseCache)
	{
		CachedRepositoryV2Roots.Empty();
		CachedRepositoryDirs.Empty();
		UpdateRepositoryRootCache(InPath);
	}

	for (const FString& Root : CachedRepositoryV2Roots)
	{
		if (FPathViews::IsParentPathOf(Root, InPath))
		{
			return true;
		}
	}

	return false;
}

bool IsConflictRemaining(const FString& InMergeableFile)
{
	TArray<FString> Lines;
	if (FFileHelper::LoadFileToStringArray(Lines, *InMergeableFile))
	{
		for (const FString& Line : Lines)
		{
			if (Line.StartsWith(TEXT("|||||||")))
			{
				return true;
			}
			if (Line.StartsWith(TEXT("<<<<<<<")))
			{
				return true;
			}
			if (Line.StartsWith(TEXT(">>>>>>>")))
			{
				return true;
			}
		}
	}
	return false;
}

bool IsUnderSourceControlLocation(const FString& InFile)
{
	const TArray<FString> Locations = GetSourceControlLocations();
	for (const FString& Location : Locations)
	{
		if (FPathViews::IsParentPathOf(Location, InFile))
		{
			return true;
		}
	}

	return false;
}

FText GetPersonalBranchDisplayName(const FString& InBranchName, const FString& InOwnerName)
{
	FString RootName;
	FString BranchGuid;
	InBranchName.Split(TEXT("-"), &RootName, &BranchGuid, ESearchCase::IgnoreCase, ESearchDir::FromEnd);
	FString MaskedName = FString::Format(TEXT("{0}-{1}"), { InOwnerName, BranchGuid.Right(4) });
	return FText::FromString(MaskedName);
}

FText GetAssetDisplayName(const FString& InPath)
{
	static const FName NAME_ActorLabel(TEXT("ActorLabel"));

	FString PackageName;
	if (!FPackageName::TryConvertFilenameToLongPackageName(InPath, PackageName))
	{
		return FText::FromString(FPaths::GetCleanFilename(InPath));
	}

	TArray<FAssetData> Assets;
	IAssetRegistry::GetChecked().GetAssetsByPackageName(*PackageName, Assets, /*bIncludeOnlyOnDiskAssets=*/false);

	// Prefer the asset the user actually interacts with, skipping redirectors.
	const FAssetData* AssetData = Assets.FindByPredicate([](const FAssetData& In) { return !In.IsRedirector(); });
	if (AssetData == nullptr)
	{
		// No usable asset data (e.g. a brand new, never-saved asset): fall back to the short package name.
		return FText::FromString(FPackageName::GetShortName(PackageName));
	}

	FString AssetName;
	if (AssetData->GetTagValue(NAME_ActorLabel, AssetName) || AssetData->GetTagValue(FPrimaryAssetId::PrimaryAssetDisplayNameTag, AssetName))
	{
		return FText::FromString(MoveTemp(AssetName));
	}

	return FText::FromName(AssetData->AssetName);
}

}