// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "FileSystemToolsetPaths.h"

#include "Containers/Array.h"
#include "Containers/StringView.h"
#include "HAL/FileManager.h"
#include "Interfaces/IPluginManager.h"
#include "Misc/Char.h"
#include "Misc/MountPoint.h"
#include "Misc/PackageName.h"
#include "Misc/PathViews.h"
#include "Misc/Paths.h"
#include "Templates/RefCounting.h"

#if WITH_EDITOR
#include "ToolsetRegistry/ToolsetLibrary.h"
#endif

#if PLATFORM_UNIX || PLATFORM_MAC
#include <sys/stat.h>
#endif

namespace UE::FileSystemToolset
{
	static thread_local const FString* CurrentWorkingDirectory = nullptr;

	FScopedWorkingDirectory::FScopedWorkingDirectory(const FString& WorkingDirectory)
		: ScopedWorkingDirectory(WorkingDirectory)
		, PreviousWorkingDirectory(CurrentWorkingDirectory)
	{
		CurrentWorkingDirectory = &ScopedWorkingDirectory;
	}

	FScopedWorkingDirectory::~FScopedWorkingDirectory()
	{
		CurrentWorkingDirectory = PreviousWorkingDirectory;
	}

	static FString GetWorkingDirectory()
	{
		// Converted here rather than trusted from the scope: joining onto a base that is itself
		// relative leaves the result relative, and a caller that deferred work would then resolve
		// it against whatever directory the later I/O happens to use.
		return CurrentWorkingDirectory && !CurrentWorkingDirectory->IsEmpty()
			? FPaths::ConvertRelativePathToFull(*CurrentWorkingDirectory)
			: FPaths::ConvertRelativePathToFull(FPaths::ProjectDir());
	}

	static bool IsSymbolicLinkOrJunction(const FString& Path)
	{
#if PLATFORM_UNIX || PLATFORM_MAC
		struct stat FileInfo;
		return lstat(TCHAR_TO_UTF8(*Path), &FileInfo) == 0 && S_ISLNK(FileInfo.st_mode);
#else
		return IFileManager::Get().IsSymlink(*Path);
#endif
	}

	static bool ContainsSymbolicLinkOrJunction(const FString& RootDirectory, const FString& FullPath)
	{
		FString RelativePath = FullPath;
		FString RelativeRoot = RootDirectory;
		FPaths::NormalizeDirectoryName(RelativeRoot);
		RelativeRoot += TEXT("/");
		if (!FPaths::MakePathRelativeTo(RelativePath, *RelativeRoot))
		{
			return true;
		}
		TArray<FString> PathComponents;
		RelativePath.ParseIntoArray(PathComponents, TEXT("/"), true);
		FString CurrentPath = RootDirectory;
		for (const FString& PathComponent : PathComponents)
		{
			CurrentPath = FPaths::Combine(CurrentPath, PathComponent);
			if (IsSymbolicLinkOrJunction(CurrentPath))
			{
				return true;
			}
		}
		return false;
	}

	bool TryResolvePath(
		const FString& Path,
		bool bRequireWritable,
		FString& OutFullPath,
		FString& OutError)
	{
		OutFullPath.Reset();
		OutError.Reset();
		if (Path.IsEmpty())
		{
			OutError = TEXT("FileSystemToolset: Path must not be empty.");
			return false;
		}

		FString NormalizedPath = Path.Replace(TEXT("\\"), TEXT("/"));
		if (NormalizedPath.StartsWith(TEXT("file://"), ESearchCase::IgnoreCase))
		{
			FString NativePath = NormalizedPath.Mid(7);
#if PLATFORM_WINDOWS
			if (NativePath.Len() >= 3 && NativePath[0] == TEXT('/') && FChar::IsAlpha(NativePath[1]) && NativePath[2] == TEXT(':'))
			{
				NativePath.RightChopInline(1);
			}
#endif
			if (NativePath.IsEmpty() || FPaths::IsRelative(NativePath))
			{
				OutError = FString::Printf(TEXT("FileSystemToolset: File URI '%s' must contain an absolute native path."), *Path);
				return false;
			}
			OutFullPath = FPaths::ConvertRelativePathToFull(NativePath);
			return true;
		}
		if (NormalizedPath.Equals(TEXT("/Saved"), ESearchCase::IgnoreCase) || NormalizedPath.StartsWith(TEXT("/Saved/"), ESearchCase::IgnoreCase))
		{
			const FString SavedDirectory = FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir());
			OutFullPath = NormalizedPath.Len() == 6 ? SavedDirectory : FPaths::ConvertRelativePathToFull(SavedDirectory, NormalizedPath.Mid(7));
			if (!FPaths::IsUnderDirectory(OutFullPath, SavedDirectory) && !FPaths::IsSamePath(OutFullPath, SavedDirectory))
			{
				OutError = FString::Printf(TEXT("FileSystemToolset: Path '%s' escapes the project Saved directory."), *Path);
				return false;
			}
			if (!FPaths::IsSamePath(OutFullPath, SavedDirectory) && ContainsSymbolicLinkOrJunction(SavedDirectory, OutFullPath))
			{
				OutError = FString::Printf(TEXT("FileSystemToolset: Path '%s' contains a symbolic link or junction."), *Path);
				return false;
			}
			return true;
		}

		if (NormalizedPath.StartsWith(TEXT("/")))
		{
			const FStringView PluginPath = FStringView(NormalizedPath).RightChop(1);
			FStringView PluginName;
			FStringView RelativePath;
			FPathViews::SplitFirstComponent(PluginPath, PluginName, RelativePath);
			const TSharedPtr<IPlugin> Plugin = PluginName.IsEmpty() ? nullptr : IPluginManager::Get().FindPlugin(PluginName);
			if (Plugin)
			{
				const FString PluginDirectory = FPaths::ConvertRelativePathToFull(Plugin->GetBaseDir());
				const FString PluginFullPath = RelativePath.IsEmpty() ? PluginDirectory : FPaths::ConvertRelativePathToFull(PluginDirectory, FString(RelativePath));
				if (!FPaths::IsSamePath(PluginFullPath, PluginDirectory) && !FPaths::IsUnderDirectory(PluginFullPath, PluginDirectory))
				{
					OutError = FString::Printf(TEXT("FileSystemToolset: Plugin path '%s' escapes its plugin directory."), *Path);
					return false;
				}
				if (!Plugin->IsMounted())
				{
					if (ContainsSymbolicLinkOrJunction(PluginDirectory, PluginFullPath))
					{
						OutError = FString::Printf(TEXT("FileSystemToolset: Plugin path '%s' contains a symbolic link or junction."), *Path);
						return false;
					}
					OutFullPath = PluginFullPath;
					return true;
				}
			}
		}

#if WITH_EDITOR
		NormalizedPath = UToolsetLibrary::ResolveAssetPath(NormalizedPath);
#endif

		const TRefCountPtr<UE::PackageName::IMountPoint> MountPoint = NormalizedPath.StartsWith(TEXT("/")) ? FPackageName::FindMountPointByChildLongPackageName(NormalizedPath) : nullptr;
		if (MountPoint && MountPoint->IsMounted())
		{
			FString PackageFilename;
			if (!FPackageName::TryConvertLongPackageNameToFilename(NormalizedPath, PackageFilename))
			{
				OutError = FString::Printf(TEXT("FileSystemToolset: Unreal virtual path '%s' is invalid."), *Path);
				return false;
			}
			const FString MountDirectory = FPaths::ConvertRelativePathToFull(FString(MountPoint->GetLocalPathAbsolute()));
			OutFullPath = FPaths::ConvertRelativePathToFull(PackageFilename);
			if (!FPaths::IsSamePath(OutFullPath, MountDirectory) && !FPaths::IsUnderDirectory(OutFullPath, MountDirectory))
			{
				OutError = FString::Printf(TEXT("FileSystemToolset: Unreal virtual path '%s' escapes its mount point."), *Path);
				return false;
			}
			if (ContainsSymbolicLinkOrJunction(MountDirectory, OutFullPath))
			{
				OutError = FString::Printf(TEXT("FileSystemToolset: Unreal virtual path '%s' contains a symbolic link or junction."), *Path);
				return false;
			}
#if WITH_EDITOR
			if (!UToolsetLibrary::IsPathVisible(NormalizedPath))
			{
				OutError = FString::Printf(TEXT("FileSystemToolset: Asset or folder does not exist: %s"), *NormalizedPath);
				return false;
			}
			if (!UToolsetLibrary::TryValidateAssetPath(NormalizedPath, bRequireWritable, OutError))
			{
				return false;
			}
#endif
			return true;
		}

		OutFullPath = FPaths::IsRelative(Path) ? FPaths::ConvertRelativePathToFull(GetWorkingDirectory(), Path) : FPaths::ConvertRelativePathToFull(Path);
		return true;
	}

}
