// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Styling/SlateStyle.h"

/**
 * 
 */
class FPluginStyleSet : public FSlateStyleSet
{
public:
	FPluginStyleSet(const FName& InPluginName, const FName& InStyleSetName = NAME_None);
};

/**
 * 
 */
class FSearchStyle : public FPluginStyleSet
{
public:

	/** Access the singleton instance for this style set */
	static FSearchStyle& Get();

private:

	FSearchStyle();
	~FSearchStyle();
};
