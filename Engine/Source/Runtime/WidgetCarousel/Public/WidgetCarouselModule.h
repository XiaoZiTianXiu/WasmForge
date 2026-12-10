// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#pragma once

#include "CoreMinimal.h"
#include "Modules/ModuleInterface.h"

/**
 * Implements the WidgetCarousel module.
 */
class FWidgetCarouselModule
	: public IModuleInterface
{
public:

	WIDGETCAROUSEL_API virtual void StartupModule( ) override;

	WIDGETCAROUSEL_API virtual void ShutdownModule( ) override;
};
