// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Folder.h"

class UWorld;
class UWorldFolders;
struct FFolder;

/**
 * This class is reserved for low-level Engine use, therefore relevant APIs are marked UE_INTERNAL.
 * The public, non-engine API for Folder operations is through the FActorFolders struct.
 */
class FWorldFoldersImplementation
{
public:
	FWorldFoldersImplementation(UWorldFolders& Owner);
	virtual ~FWorldFoldersImplementation() = default;
	UE_INTERNAL virtual bool AddFolder(const FFolder& InFolder) { return true; }
	UE_INTERNAL virtual bool RemoveFolder(const FFolder& InFolder, bool bShouldDeleteFolder) { return true; }
	UE_INTERNAL virtual bool RenameFolder(const FFolder& InOldFolder, const FFolder& InNewFolder) { return true; }
	UE_INTERNAL virtual bool ContainsFolder(const FFolder& InFolder) const;
	UE_INTERNAL UWorld* GetWorld() const;

protected:
	UWorldFolders& Owner;
};
