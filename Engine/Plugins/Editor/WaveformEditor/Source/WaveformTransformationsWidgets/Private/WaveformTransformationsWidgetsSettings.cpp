// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "WaveformTransformationsWidgetsSettings.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(WaveformTransformationsWidgetsSettings)

UWaveformTransformationsWidgetsSettings::UWaveformTransformationsWidgetsSettings(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
	, MarkerColor(WaveformTransformationWidgetSharedDefaults::DefaultMarkerColor)
	, LoopColors(WaveformTransformationWidgetSharedDefaults::DefaultLoopColors)
	, LabelTextColor(WaveformTransformationWidgetSharedDefaults::DefaultLabelTextColor)
	, LabelFontSize(WaveformTransformationWidgetSharedDefaults::DefaultLabelFontSize)
{
}

FName UWaveformTransformationsWidgetsSettings::GetCategoryName() const
{
	return TEXT("Plugins");
}

FName UWaveformTransformationsWidgetsSettings::GetSectionName() const
{
	return TEXT("Waveform Transformations Display");
}

#if WITH_EDITOR
FText UWaveformTransformationsWidgetsSettings::GetSectionText() const
{
	return NSLOCTEXT("WaveformTransformationsDisplay", "WaveformTransformationsDisplaySettingsSection", "Waveform Transformations Display");
}

void UWaveformTransformationsWidgetsSettings::PostEditChangeProperty(FPropertyChangedEvent& PropertyChangedEvent)
{
	Super::PostEditChangeProperty(PropertyChangedEvent);

	if (PropertyChangedEvent.Property != nullptr)
	{
		SettingsChangedDelegate.Broadcast(PropertyChangedEvent.GetPropertyName(), this);
	}
}

void UWaveformTransformationsWidgetsSettings::PostEditUndo()
{
	Super::PostEditUndo();

	SettingsChangedDelegate.Broadcast(NAME_None, this);
}

FOnWaveformTransformationsWidgetsSettingsChanged& UWaveformTransformationsWidgetsSettings::OnSettingChanged()
{
	return SettingsChangedDelegate;
}

FOnWaveformTransformationsWidgetsSettingsChanged UWaveformTransformationsWidgetsSettings::SettingsChangedDelegate;
#endif// WITH_EDITOR
