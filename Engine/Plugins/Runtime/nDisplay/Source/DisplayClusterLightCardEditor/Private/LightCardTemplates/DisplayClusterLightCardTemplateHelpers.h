// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"

class UDisplayClusterLightCardTemplate;

namespace UE::DisplayClusterLightCardTemplateHelpers
{
	/**
	 * Load and return all light card templates
	 * 
	 * @param bFavoritesOnly only return light card templates that are marked as a user favorite
	 * @return the light card template objects, loaded from their asset
	 */
	TArray<UDisplayClusterLightCardTemplate*> GetLightCardTemplates(bool bFavoritesOnly = false);
}