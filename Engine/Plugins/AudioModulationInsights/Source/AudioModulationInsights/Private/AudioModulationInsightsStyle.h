// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Styling/SlateStyle.h"
#include "Textures/SlateIcon.h"
#include "UObject/NameTypes.h"

class FAudioModulationInsightsStyle final : public FSlateStyleSet
{
public:
	FAudioModulationInsightsStyle();
	~FAudioModulationInsightsStyle();
	
	static const FAudioModulationInsightsStyle& Get();
	static const FName& GetStyleName();

	FSlateIcon CreateIcon(const FName& InName) const;
};
