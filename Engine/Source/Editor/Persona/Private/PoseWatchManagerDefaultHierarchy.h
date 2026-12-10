// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "PoseWatchManagerFwd.h"
#include "IPoseWatchManagerTreeItem.h"

class FPoseWatchManagerDefaultMode;

class FPoseWatchManagerDefaultHierarchy
{
public:
	FPoseWatchManagerDefaultHierarchy(FPoseWatchManagerDefaultMode* InMode);

	FPoseWatchManagerTreeItemPtr FindParent(const IPoseWatchManagerTreeItem& Item, const TMap<FObjectKey, FPoseWatchManagerTreeItemPtr>& Items) const;

	void CreateItems(TArray<FPoseWatchManagerTreeItemPtr>& OutItems) const;

	FPoseWatchManagerDefaultMode* Mode;
};