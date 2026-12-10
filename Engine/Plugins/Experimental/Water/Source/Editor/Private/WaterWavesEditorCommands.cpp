// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "WaterWavesEditorCommands.h"

#define LOCTEXT_NAMESPACE "WaterWavesEditorCommands"

void FWaterWavesEditorCommands::RegisterCommands()
{
	UI_COMMAND(TogglePauseWaveTime, "Pause Time", "Pause wave time", EUserInterfaceActionType::ToggleButton, FInputChord());
}

#undef LOCTEXT_NAMESPACE