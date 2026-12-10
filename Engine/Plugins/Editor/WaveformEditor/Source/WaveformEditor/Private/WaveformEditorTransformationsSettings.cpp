// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "WaveformEditorTransformationsSettings.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(WaveformEditorTransformationsSettings)


FName UWaveformEditorTransformationsSettings::GetCategoryName() const
{
	return TEXT("Plugins");
}

#if WITH_EDITOR

FText UWaveformEditorTransformationsSettings::GetSectionText() const
{
	return NSLOCTEXT("WaveformEditorTransformations", "WaveformEditorTransformationsSettingsSection", "Waveform Editor Transformations");
}

FName UWaveformEditorTransformationsSettings::GetSectionName() const
{
	return TEXT("Waveform Editor Transformations");
}
#endif
