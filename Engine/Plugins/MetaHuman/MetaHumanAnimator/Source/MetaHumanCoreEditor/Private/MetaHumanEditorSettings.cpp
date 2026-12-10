// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MetaHumanEditorSettings.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(MetaHumanEditorSettings)


UMetaHumanEditorSettings::UMetaHumanEditorSettings()
{
	SampleCount = 2;
	MaximumResolution = 8192;
	bForceSerialIngestion = false;
	bShowDevelopersContent = false;
	bShowOtherDevelopersContent = false;
	bLoadTrackersOnStartup = true;
	bTrainSolversFastLowMemory_DEPRECATED = false;
}

void UMetaHumanEditorSettings::PostEditChangeProperty(struct FPropertyChangedEvent& InPropertyChangeEvent)
{
	Super::PostEditChangeProperty(InPropertyChangeEvent);

	OnSettingsChanged.Broadcast();
}

