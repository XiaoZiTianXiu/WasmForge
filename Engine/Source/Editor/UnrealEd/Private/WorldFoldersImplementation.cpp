// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "WorldFoldersImplementation.h"

#include "Containers/Map.h"
#include "WorldFolders.h"

FWorldFoldersImplementation::FWorldFoldersImplementation(UWorldFolders& InWorldFolders)
	: Owner(InWorldFolders)
{
}

UWorld* FWorldFoldersImplementation::GetWorld() const
{
	return Owner.GetWorld();
}

bool FWorldFoldersImplementation::ContainsFolder(const FFolder& InFolder) const
{
	return Owner.FoldersProperties.Contains(InFolder);
}