// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "IPythonAdditionalPaths.h"

#include "Containers/DirectoryTree.h"
#include "Containers/Map.h"
#include "Containers/StringView.h"
#include "Templates/Function.h"
#include "Templates/SharedPointer.h"

class FPythonAdditionalPaths final : public IPythonAdditionalPaths
{
public:
	static FPythonAdditionalPaths& Get();

	/** Reject script removal of paths currently managed by content mounts, before changing any ownership. */
	bool CanRemoveAdditionalPathFromScript(const FString& Path, FName Owner) const;
	bool CanRemoveAdditionalPathsFromScript(FName Owner) const;

	/** Snapshot non-empty naming roots before removing an owner's registrations. */
	void GetAdditionalPathPackageRoots(FName Owner, TArray<FString>& OutPackageRoots) const;

	/** Whether any remaining registration can generate types under an overlapping naming root. */
	bool HasAdditionalPathPackageRootOverlap(FStringView PackageRoot) const;

	virtual bool AddAdditionalPath(const FString& Path, const FName Owner = NAME_None, const FString& MountPointRoot = FString()) override;
	virtual bool RemoveAdditionalPath(const FString& Path, const FName Owner = NAME_None) override;
	virtual bool RemoveAdditionalPaths(const FName Owner) override;
	virtual void GetAdditionalPaths(TArray<FString>& OutPaths) const override;
	virtual bool GetAdditionalPaths(const FName Owner, TArray<FString>& OutPaths) const override;
	virtual bool TryConvertFilenameToAdditionalPathMountPoint(FStringView Filename, FString& OutMountPoint) const override;
	virtual bool TryConvertFilenameToAdditionalPathMountPoint(FStringView Filename, FStringBuilderBase& OutMountPoint) const override;

private:
	struct FAdditionalPath
	{
		FString AbsolutePath;
		FString MountPointRoot;
	};

	bool TryConvertFilenameToAdditionalPathMountPointImpl(FStringView Filename, TFunctionRef<void(FStringView MountPointRoot, FStringView RemainingPath)> StringBuilder) const;

	using FAdditionalPathPtr = TSharedPtr<FAdditionalPath>;
	static bool IsScriptRemovalAllowed(const FAdditionalPath& AdditionalPath);

	TMap<FName, TArray<FAdditionalPathPtr>> AdditionalPathsByOwner;
	TDirectoryTree<FAdditionalPathPtr> AdditionalPathsToMountPoints;
};
