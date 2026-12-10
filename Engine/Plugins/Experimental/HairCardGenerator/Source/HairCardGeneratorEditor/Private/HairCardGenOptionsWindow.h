// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "GroomAssetCards.h" // for UHairCardGenerationSettings
#include "HairCardGeneratorPluginSettings.h" // UHairCardGeneratorSettings

class UGroomAsset;
struct FHairGroupsCardsSourceDescription;

namespace HairCardGenWindow_Utils
{
	/**
	 * Opens a modal dialog, prompting the user to run hair card generation.
	 * 
	 * @param  OptionsObject	Settings structure defining the settings the user wants to run the generation with (may be modified on return)
	 * @raturn True if the user specified they want to run the generation, false if they canceled the process.
	 */
	bool PromptUserWithHairCardGenDialog(UHairCardGeneratorPluginSettings* OptionsObject);
}
