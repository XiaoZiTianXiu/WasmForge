// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "EaseCurveToolSettings.h"

#define LOCTEXT_NAMESPACE "EaseCurveToolSettings"

UEaseCurveToolSettings::UEaseCurveToolSettings()
{
	CategoryName = TEXT("Sequencer");
	SectionName = TEXT("Ease Curve Tool");

	DefaultPresetLibrary = FSoftObjectPath(TEXT("/EaseCurveTool/DefaultPresetLibrary.DefaultPresetLibrary"));

	NewPresetCategory = LOCTEXT("NewPresetCategory", "Custom");
}

FEaseCurveToolSequencerTypeSettings UEaseCurveToolSettings::GetSequencerTypeSettings(const FName InSequencerTypeId) const
{
	const FEaseCurveToolSequencerTypeSettings* const SavedSettings = SequencerTypeSettings.FindByPredicate(
		[InSequencerTypeId](const FEaseCurveToolSequencerTypeSettings& InSettings)
		{
			return InSettings.SequencerTypeId == InSequencerTypeId;
		});

	if (SavedSettings)
	{
		return *SavedSettings;
	}

	// A Sequencer type with nothing saved starts at the defaults the settings page carries.
	FEaseCurveToolSequencerTypeSettings DefaultTypeSettings;
	DefaultTypeSettings.SequencerTypeId = InSequencerTypeId;
	DefaultTypeSettings.GraphSize = GraphSize;
	DefaultTypeSettings.GridSize = GridSize;
	DefaultTypeSettings.bGridSnap = bGridSnap;
	DefaultTypeSettings.bAutoZoomToFit = bAutoZoomToFit;
	DefaultTypeSettings.bAutoFlipTangents = bAutoFlipTangents;

	return DefaultTypeSettings;
}

void UEaseCurveToolSettings::SetSequencerTypeSettings(const FEaseCurveToolSequencerTypeSettings& InTypeSettings)
{
	FEaseCurveToolSequencerTypeSettings* const SavedSettings = SequencerTypeSettings.FindByPredicate(
		[InSequencerTypeId = InTypeSettings.SequencerTypeId](const FEaseCurveToolSequencerTypeSettings& InSettings)
		{
			return InSettings.SequencerTypeId == InSequencerTypeId;
		});

	if (SavedSettings)
	{
		*SavedSettings = InTypeSettings;
	}
	else
	{
		SequencerTypeSettings.Add(InTypeSettings);
	}

	// Broadcast whether the record was replaced or added, so a tool that has never been changed still
	// hears the first change another tool on its Sequencer type makes.
	SequencerTypeSettingsChangedDelegate.Broadcast(InTypeSettings.SequencerTypeId);
}

#undef LOCTEXT_NAMESPACE
