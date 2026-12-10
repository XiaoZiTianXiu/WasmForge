// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "WorkspaceAssetRegistryInfo.h"
#include "SceneOutlinerFwd.h"

#include "WorkspaceItemMenuContext.generated.h"

class FUICommandList;

UCLASS(MinimalAPI)
class UWorkspaceItemMenuContext : public UObject
{
	GENERATED_BODY()
public:
	TArray<FWorkspaceOutlinerItemExport> SelectedExports;
	TArray<FSceneOutlinerTreeItemPtr> SelectedItems;
	TWeakPtr<FUICommandList> WeakCommandList;
};
