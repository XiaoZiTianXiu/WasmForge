// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Styling/SlateStyle.h"

namespace UE::TweeningUtilsEditor
{
/** Style for the widgets and commands in this module. */
class FTweeningUtilsStyle final
: public FSlateStyleSet
{
public:
	
	TWEENINGUTILSEDITOR_API static FTweeningUtilsStyle& Get();
	
	FTweeningUtilsStyle();
	virtual ~FTweeningUtilsStyle() override;
};
}
