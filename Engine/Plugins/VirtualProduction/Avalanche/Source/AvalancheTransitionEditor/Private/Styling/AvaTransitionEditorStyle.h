// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Styling/SlateStyle.h"

struct FSlateIcon;

class FAvaTransitionEditorStyle final : public FSlateStyleSet
{
public:
	static FAvaTransitionEditorStyle& Get()
	{
		static FAvaTransitionEditorStyle Instance;
		return Instance;
	}

	FAvaTransitionEditorStyle();
	virtual ~FAvaTransitionEditorStyle() override;

	static FLinearColor LerpColorSRGB(const FLinearColor& InA, const FLinearColor& InB, float InAlpha);

	static FSlateIcon ParseIcon(FName InIconName);

private:
	void SetupFonts();
};
