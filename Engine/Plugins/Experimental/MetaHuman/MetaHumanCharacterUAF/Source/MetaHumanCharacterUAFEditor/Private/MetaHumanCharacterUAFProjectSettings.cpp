// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MetaHumanCharacterUAFProjectSettings.h"
#include "MetaHumanTypes.h"

UMetaHumanCharacterUAFProjectSettings::UMetaHumanCharacterUAFProjectSettings()
{
	// Add the slots for all possible legacy pipelines to be configured in the project settings.
	Blueprints.Add(EMetaHumanQualityLevel::Cinematic);
	Blueprints.Add(EMetaHumanQualityLevel::High);
	Blueprints.Add(EMetaHumanQualityLevel::Medium);
	Blueprints.Add(EMetaHumanQualityLevel::Low);
}