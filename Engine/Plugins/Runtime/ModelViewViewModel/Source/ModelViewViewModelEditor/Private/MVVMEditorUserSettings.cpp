// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MVVMEditorUserSettings.h"

#include "Editor.h"
#include "MVVMEditorSubsystem.h"
#include "UObject/UnrealType.h"

#define LOCTEXT_NAMESPACE "MVVMEditorUserSettings"

FName UMVVMEditorUserSettings::GetContainerName() const
{
	return FName("Editor");
}

FName UMVVMEditorUserSettings::GetCategoryName() const
{
	return FName("ContentEditors");
}

FText UMVVMEditorUserSettings::GetSectionText() const
{
	return LOCTEXT("MVVMEditorUserSettings", "UMG Model View Viewmodel");
}

void UMVVMEditorUserSettings::PostEditChangeProperty(FPropertyChangedEvent& PropertyChangedEvent)
{
	Super::PostEditChangeProperty(PropertyChangedEvent);

	if (PropertyChangedEvent.GetPropertyName() == GET_MEMBER_NAME_CHECKED(UMVVMEditorUserSettings, bEnableDesignTimeViewModelPreview))
	{
		if (UMVVMEditorSubsystem* Subsystem = GEditor ? GEditor->GetEditorSubsystem<UMVVMEditorSubsystem>() : nullptr)
		{
			Subsystem->NotifyDesignerPreviewUserSettingChanged();
		}
	}
}

#undef LOCTEXT_NAMESPACE
