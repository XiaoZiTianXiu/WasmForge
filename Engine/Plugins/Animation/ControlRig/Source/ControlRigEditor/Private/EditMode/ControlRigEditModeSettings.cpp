// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "EditMode/ControlRigEditModeSettings.h"
#include "EditorModeManager.h"
#include "EditMode/ControlRigEditMode.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(ControlRigEditModeSettings)

UControlRigEditModeSettings::FOnUpdateSettings UControlRigEditModeSettings::OnSettingsChange;

void UControlRigEditModeSettings::PreEditChange(FProperty* PropertyAboutToChange)
{
	Super::PreEditChange(PropertyAboutToChange);
}

void UControlRigEditModeSettings::PostEditChangeProperty(struct FPropertyChangedEvent& PropertyChangedEvent)
{
	Super::PostEditChangeProperty(PropertyChangedEvent);
	if (PropertyChangedEvent.ChangeType != EPropertyChangeType::Interactive)
	{
		// Dragging spinboxes causes this to be called every frame so we wait until they've finished dragging before saving.
		SaveConfig();
	}
	OnSettingsChange.Broadcast(this);
}

#if WITH_EDITOR
void UControlRigEditModeSettings::PostEditUndo()
{
	OnSettingsChange.Broadcast(this);
}
#endif


