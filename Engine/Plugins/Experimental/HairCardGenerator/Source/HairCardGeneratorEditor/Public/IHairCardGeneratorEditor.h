// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Modules/ModuleInterface.h"
#include "Modules/ModuleManager.h"
#include "IHairCardGenerator.h"

class IHairCardGeneratorEditor : public IModuleInterface, public IHairCardGenerator
{
public:
	static inline IHairCardGeneratorEditor& Get()
	{
		return FModuleManager::LoadModuleChecked<IHairCardGeneratorEditor>("HairCardGeneratorEditor");
	}
};
