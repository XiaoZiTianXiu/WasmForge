// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MetaHumanCharacterAssemblySettings.h"

FMetaHumanCharacterAssemblySettings::FMetaHumanCharacterAssemblySettings()
{
	if (IModularFeatures::Get().IsModularFeatureAvailable(IMetaHumanCharacterAssemblySettingsExtender::FeatureName))
	{
		TArray<IMetaHumanCharacterAssemblySettingsExtender*> Extenders = IModularFeatures::Get().GetModularFeatureImplementations<IMetaHumanCharacterAssemblySettingsExtender>(IMetaHumanCharacterAssemblySettingsExtender::FeatureName);
		for (IMetaHumanCharacterAssemblySettingsExtender* Extender : Extenders)
		{
			Extender->PostConstructionEdit(this);
		}
	}
}

FMetaHumanCharacterAssemblySettings::~FMetaHumanCharacterAssemblySettings() = default;