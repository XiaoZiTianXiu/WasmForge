// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Modules/ModuleManager.h"

#include "SceneOutlinerPublicTypes.h"

#include "SceneOutlinerModule.h"

void FSharedSceneOutlinerData::UseDefaultColumns()
{
	FSceneOutlinerModule& SceneOutlinerModule = FModuleManager::LoadModuleChecked<FSceneOutlinerModule>("SceneOutliner");

	// Create an instance of every default column type
	for (auto& DefaultColumn : SceneOutlinerModule.DefaultColumnMap)
	{
		ColumnMap.Add(DefaultColumn.Key, DefaultColumn.Value);
	}
}
