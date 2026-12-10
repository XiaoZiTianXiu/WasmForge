// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MetaHumanCharacterPaletteProjectSettings.h"
#include "MetaHumanTypes.h"

UMetaHumanCharacterPaletteProjectSettings::UMetaHumanCharacterPaletteProjectSettings()
{
#if WITH_EDITORONLY_DATA
	// Add the slots for all possible legacy pipelines to be configured in the project settings
	DefaultCharacterLegacyPipelines.Add(EMetaHumanQualityLevel::Cinematic);
	DefaultCharacterLegacyPipelines.Add(EMetaHumanQualityLevel::High);
	DefaultCharacterLegacyPipelines.Add(EMetaHumanQualityLevel::Medium);
	DefaultCharacterLegacyPipelines.Add(EMetaHumanQualityLevel::Low);

	DefaultCharacterUEFNPipelines.Add(EMetaHumanQualityLevel::High);
	DefaultCharacterUEFNPipelines.Add(EMetaHumanQualityLevel::Medium);
	DefaultCharacterUEFNPipelines.Add(EMetaHumanQualityLevel::Low);
#endif // WITH_EDITORONLY_DATA
}