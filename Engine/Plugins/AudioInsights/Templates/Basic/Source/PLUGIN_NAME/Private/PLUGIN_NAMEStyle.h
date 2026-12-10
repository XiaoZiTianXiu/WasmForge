// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once
 
#include "Styling/SlateStyle.h"
#include "Textures/SlateIcon.h"
#include "UObject/NameTypes.h"
 
namespace PLUGIN_NAME
{
	/**
	 * Slate style set for this plugin's custom icons and visual elements.
	 * Register custom brushes and icons in the FStyle constructor (PLUGIN_NAMEStyle.cpp)
	 * and reference them by name throughout the plugin.
	 */
	class FStyle final : public FSlateStyleSet
	{
	public:
		FStyle();
		~FStyle();

		static const FStyle& Get();
		static const FName& GetStyleName();
	
		FSlateIcon CreateIcon(const FName& InName) const;
	};
}
