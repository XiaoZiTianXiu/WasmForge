// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "PythonAdditionalPaths.h"

#include "CoreGlobals.h"
#include "Misc/CoreMisc.h"
#include "Misc/PackageName.h"
#include "Misc/Paths.h"
#include "Misc/PathViews.h"

#include "PyGIL.h"
#include "PyUtil.h"
#include "PythonScriptPlugin.h"
#include "PythonScriptTypes.h"

FPythonAdditionalPaths& FPythonAdditionalPaths::Get()
{
	static FPythonAdditionalPaths Instance;
	return Instance;
}

bool FPythonAdditionalPaths::IsScriptRemovalAllowed(const FAdditionalPath& AdditionalPath)
{
#if WITH_PYTHON
	if (const FPythonScriptPlugin* PythonPlugin = FPythonScriptPlugin::Get())
	{
		if (const FPythonContentModuleInfo* ContentModule = PythonPlugin->FindContentModuleForPythonPath(AdditionalPath.AbsolutePath))
		{
			const FString Message = FString::Printf(TEXT("Cannot remove mount-managed Python path '%s' from a script. ContentModule '%s' must be unloaded by its native owner."), *AdditionalPath.AbsolutePath, *ContentModule->Name);
			FScriptExceptionHandler::Get().HandleException(ELogVerbosity::Error, *Message, TEXT(""));
			return false;
		}
	}
#endif // WITH_PYTHON
	return true;
}

bool FPythonAdditionalPaths::CanRemoveAdditionalPathFromScript(const FString& Path, FName Owner) const
{
	check(IsInGameThread());
#if WITH_PYTHON
	if (const TArray<FAdditionalPathPtr>* Paths = AdditionalPathsByOwner.Find(Owner))
	{
		FString NormalizedPath = Path;
		if (!PyUtil::NormalizePythonPath(NormalizedPath))
		{
			return false;
		}
		for (const FAdditionalPathPtr& AdditionalPath : *Paths)
		{
			if (AdditionalPath->AbsolutePath == NormalizedPath)
			{
				return IsScriptRemovalAllowed(*AdditionalPath);
			}
		}
	}
#endif // WITH_PYTHON
	return true;
}

bool FPythonAdditionalPaths::CanRemoveAdditionalPathsFromScript(FName Owner) const
{
	check(IsInGameThread());
	if (const TArray<FAdditionalPathPtr>* Paths = AdditionalPathsByOwner.Find(Owner))
	{
		for (const FAdditionalPathPtr& AdditionalPath : *Paths)
		{
			if (!IsScriptRemovalAllowed(*AdditionalPath))
			{
				return false;
			}
		}
	}
	return true;
}

void FPythonAdditionalPaths::GetAdditionalPathPackageRoots(FName Owner, TArray<FString>& OutPackageRoots) const
{
	check(IsInGameThread());
	if (const TArray<FAdditionalPathPtr>* Paths = AdditionalPathsByOwner.Find(Owner))
	{
		for (const FAdditionalPathPtr& AdditionalPath : *Paths)
		{
			if (!AdditionalPath->MountPointRoot.IsEmpty())
			{
				OutPackageRoots.AddUnique(AdditionalPath->MountPointRoot / TEXT(""));
			}
		}
	}
}

bool FPythonAdditionalPaths::HasAdditionalPathPackageRootOverlap(FStringView PackageRoot) const
{
	check(IsInGameThread());
	for (const TPair<FName, TArray<FAdditionalPathPtr>>& OwnerPaths : AdditionalPathsByOwner)
	{
		for (const FAdditionalPathPtr& AdditionalPath : OwnerPaths.Value)
		{
			if (!AdditionalPath->MountPointRoot.IsEmpty()
				&& (FPathViews::IsParentPathOf(PackageRoot, AdditionalPath->MountPointRoot)
					|| FPathViews::IsParentPathOf(AdditionalPath->MountPointRoot, PackageRoot)))
			{
				return true;
			}
		}
	}
	return false;
}

bool FPythonAdditionalPaths::AddAdditionalPath(const FString& Path, const FName Owner, const FString& MountPointRoot)
{
	check(IsInGameThread());

#if WITH_PYTHON
	if (FPaths::IsRelative(Path))
	{
		return false;
	}

	if (!MountPointRoot.IsEmpty() && !FPackageName::IsValidLongPackageName(MountPointRoot))
	{
		// This has to be a valid package path, as we may try and create a UPackage there via PyUtil::GetGeneratedTypeOuterAndName
		return false;
	}

	FString NormalizedPath = Path;
	if (!PyUtil::NormalizePythonPath(NormalizedPath))
	{
		return false;
	}

	bool bAddedPath = false;
	{
		FPyScopedGIL GIL;
		bAddedPath = PyUtil::AddSystemPath(NormalizedPath);
	}

	if (bAddedPath)
	{
		FAdditionalPathPtr AdditionalPath = MakeShared<FAdditionalPath>();
		AdditionalPath->AbsolutePath = MoveTemp(NormalizedPath);
		AdditionalPath->MountPointRoot = MountPointRoot;

		if (!AdditionalPath->MountPointRoot.IsEmpty())
		{
			AdditionalPathsToMountPoints.FindOrAdd(AdditionalPath->AbsolutePath) = AdditionalPath;
		}
		AdditionalPathsByOwner.FindOrAdd(Owner).Add(MoveTemp(AdditionalPath));

		return true;
	}
#endif	// WITH_PYTHON

	return false;
}

bool FPythonAdditionalPaths::RemoveAdditionalPath(const FString& InPath, const FName Owner)
{
	check(IsInGameThread());

#if WITH_PYTHON
	if (FPaths::IsRelative(InPath))
	{
		return false;
	}

	if (TArray<FAdditionalPathPtr>* AdditionalPathsForOwner = AdditionalPathsByOwner.Find(Owner))
	{
		FString Path = InPath;
		if (!PyUtil::NormalizePythonPath(Path))
		{
			return false;
		}

		if (int32 AdditionalPathIndex = AdditionalPathsForOwner->IndexOfByPredicate([&Path](const FAdditionalPathPtr& AdditionalPath) { return AdditionalPath->AbsolutePath == Path; });
			AdditionalPathIndex != INDEX_NONE)
		{
			AdditionalPathsForOwner->RemoveAt(AdditionalPathIndex);
			if (AdditionalPathsForOwner->IsEmpty())
			{
				AdditionalPathsByOwner.Remove(Owner);
			}
			AdditionalPathsToMountPoints.Remove(Path);
			{
				FPyScopedGIL GIL;
				const FPythonScriptPlugin* PythonPlugin = FPythonScriptPlugin::Get();
				if (!PythonPlugin || !PythonPlugin->FindContentModuleForPythonPath(Path))
				{
					PyUtil::RemoveSystemPath(Path);
				}
			}
			return true;
		}
	}
#endif	// WITH_PYTHON

	return false;
}

bool FPythonAdditionalPaths::RemoveAdditionalPaths(const FName Owner)
{
	check(IsInGameThread());

#if WITH_PYTHON
	TArray<FAdditionalPathPtr> RemovedPaths;
	if (!AdditionalPathsByOwner.RemoveAndCopyValue(Owner, RemovedPaths))
	{
		return false;
	}
	for (const FAdditionalPathPtr& AdditionalPath : RemovedPaths)
	{
		AdditionalPathsToMountPoints.Remove(AdditionalPath->AbsolutePath);
	}
	{
		FPyScopedGIL GIL;
		const FPythonScriptPlugin* PythonPlugin = FPythonScriptPlugin::Get();
		for (const FAdditionalPathPtr& AdditionalPath : RemovedPaths)
		{
			if (!PythonPlugin || !PythonPlugin->FindContentModuleForPythonPath(AdditionalPath->AbsolutePath))
			{
				PyUtil::RemoveSystemPath(AdditionalPath->AbsolutePath);
			}
		}
	}
	return true;
#else	// WITH_PYTHON
	return false;
#endif	// WITH_PYTHON
}

void FPythonAdditionalPaths::GetAdditionalPaths(TArray<FString>& OutPaths) const
{
	check(IsInGameThread());

#if WITH_PYTHON
	for (const TTuple<FName, TArray<FAdditionalPathPtr>>& OwnerAndPathsPair : AdditionalPathsByOwner)
	{
		for (const FAdditionalPathPtr& AdditionalPath : OwnerAndPathsPair.Value)
		{
			OutPaths.Add(AdditionalPath->AbsolutePath);
		}
	}
#endif	// WITH_PYTHON
}

bool FPythonAdditionalPaths::GetAdditionalPaths(const FName Owner, TArray<FString>& OutPaths) const
{
	check(IsInGameThread());

#if WITH_PYTHON
	if (const TArray<FAdditionalPathPtr>* AdditionalPathsForOwner = AdditionalPathsByOwner.Find(Owner))
	{
		for (const FAdditionalPathPtr& AdditionalPath : *AdditionalPathsForOwner)
		{
			OutPaths.Add(AdditionalPath->AbsolutePath);
		}
		return true;
	}
#endif	// WITH_PYTHON

	return false;
}

bool FPythonAdditionalPaths::TryConvertFilenameToAdditionalPathMountPoint(FStringView Filename, FString& OutMountPoint) const
{
	return TryConvertFilenameToAdditionalPathMountPointImpl(Filename, 
		[&OutMountPoint](FStringView MountPointRoot, FStringView RemainingPath)
		{
			OutMountPoint += MountPointRoot;
			OutMountPoint /= RemainingPath;
		});
}

bool FPythonAdditionalPaths::TryConvertFilenameToAdditionalPathMountPoint(FStringView Filename, FStringBuilderBase& OutMountPoint) const
{
	return TryConvertFilenameToAdditionalPathMountPointImpl(Filename, 
		[&OutMountPoint](FStringView MountPointRoot, FStringView RemainingPath)
		{
			OutMountPoint += MountPointRoot;
			FPathViews::AppendPath(OutMountPoint, RemainingPath);
		});
}

bool FPythonAdditionalPaths::TryConvertFilenameToAdditionalPathMountPointImpl(FStringView Filename, TFunctionRef<void(FStringView MountPointRoot, FStringView RemainingPath)> StringBuilder) const
{
	check(IsInGameThread());

#if WITH_PYTHON
	if (FPathViews::IsRelativePath(Filename))
	{
		return false;
	}

	FString NormalizedFilename = FString(Filename);
	if (!PyUtil::NormalizePythonPath(NormalizedFilename))
	{
		return false;
	}

	// Do not strip the extension from paths with an empty pathname; if we do the caller can't tell the difference between /Path/.ext and /Path/
	FStringView SearchName = NormalizedFilename;
	{
		FStringView SplitOutPath;
		FStringView SplitOutName;
		FStringView SplitOutExtension;
		FPathViews::Split(SearchName, SplitOutPath, SplitOutName, SplitOutExtension);

		if (!SplitOutName.IsEmpty() || SplitOutExtension.IsEmpty())
		{
			SearchName = FStringView(SplitOutPath.GetData(), UE_PTRDIFF_TO_INT32(SplitOutName.GetData() + SplitOutName.Len() - SplitOutPath.GetData()));
		}
	}

	// Find the best mount point for the given path
	const FAdditionalPathPtr* AdditionalPathPtr = AdditionalPathsToMountPoints.FindClosestValue(SearchName);
	if (!AdditionalPathPtr || !AdditionalPathPtr->IsValid() || (*AdditionalPathPtr)->AbsolutePath.IsEmpty())
	{
		return false;
	}

	if (FStringView RemainingPath;
		FPathViews::TryMakeChildPathRelativeTo(SearchName, (*AdditionalPathPtr)->AbsolutePath, RemainingPath))
	{
		StringBuilder((*AdditionalPathPtr)->MountPointRoot, RemainingPath);
		return true;
	}
#endif	// WITH_PYTHON

	return false;
}
