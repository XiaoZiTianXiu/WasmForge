// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "LevelEditor/AvaLevelEditorUtils.h"
#include "HAL/Platform.h"
#include "LevelEditor.h"
#include "Modules/ModuleManager.h"

namespace UE::AvaEditorCore::Private
{
	static constexpr const TCHAR* LevelEditorModuleName = TEXT("LevelEditor");
}

FLevelEditorModule* FAvaLevelEditorUtils::GetLevelEditorModule()
{
	return FModuleManager::Get().GetModulePtr<FLevelEditorModule>(UE::AvaEditorCore::Private::LevelEditorModuleName);
}

FLevelEditorModule* FAvaLevelEditorUtils::LoadLevelEditorModule()
{
	return FModuleManager::Get().LoadModulePtr<FLevelEditorModule>(UE::AvaEditorCore::Private::LevelEditorModuleName);
}

TConstArrayView<FName> FAvaLevelEditorUtils::GetDetailsViewNames()
{
	static const TArray<FName> DetailsViewIds = {
		LevelEditorTabIds::LevelEditorSelectionDetails,
		LevelEditorTabIds::LevelEditorSelectionDetails2,
		LevelEditorTabIds::LevelEditorSelectionDetails3,
		LevelEditorTabIds::LevelEditorSelectionDetails4
	};

	return DetailsViewIds;
}
