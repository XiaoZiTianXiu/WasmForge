// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Templates/SharedPointer.h"

class FSlateStyleSet;
class ISlateStyle;


class FLiveLinkDeviceStyle
{
public:
	static void Initialize();
	static void Shutdown();

	static TSharedPtr<ISlateStyle> Get();

	static FName GetStyleSetName()
	{
		static const FName StyleSetName("LiveLinkDeviceStyle");
		return StyleSetName;
	}

private:
	static TSharedPtr<FSlateStyleSet> StyleSet;
};
