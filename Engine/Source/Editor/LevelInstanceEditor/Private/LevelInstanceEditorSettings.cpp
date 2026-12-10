// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "LevelInstanceEditorSettings.h"
#include "LevelInstance/LevelInstanceActor.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(LevelInstanceEditorSettings)

ULevelInstanceEditorSettings::ULevelInstanceEditorSettings()
{
	LevelInstanceClassName = ALevelInstance::StaticClass()->GetPathName();
	bEnableStreaming = false;
	bIsEditInPlaceStreamingEnabled = false;
}

ULevelInstanceEditorPerProjectUserSettings::ULevelInstanceEditorPerProjectUserSettings()
{
	bAlwaysShowDialog = true;
	PivotType = ELevelInstancePivotType::CenterMinZ;
}

void ULevelInstanceEditorPerProjectUserSettings::UpdateFrom(const FNewLevelInstanceParams& Params)
{
	ULevelInstanceEditorPerProjectUserSettings* UserSettings = GetMutableDefault<ULevelInstanceEditorPerProjectUserSettings>();

	if (Params.PivotType != UserSettings->PivotType || Params.bAlwaysShowDialog != UserSettings->bAlwaysShowDialog)
	{
		UserSettings->bAlwaysShowDialog = Params.bAlwaysShowDialog;
		UserSettings->PivotType = Params.PivotType;
		UserSettings->SaveConfig();
	}
}
