// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Framework/Text/TextLayout.h"
#include "Widgets/SWindow.h"

class SPopupTextWindow : public SWindow
{
public:
	SLATE_BEGIN_ARGS(SPopupTextWindow)
		: _BodyTextJustification(ETextJustify::Center)
		, _ShowScrollBars(false)
		{}
		SLATE_ARGUMENT(FText, TitleText)
		SLATE_ARGUMENT(FText, BodyText)
		SLATE_ARGUMENT(ETextJustify::Type, BodyTextJustification)
		SLATE_ARGUMENT(bool, ShowScrollBars)
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs);
};
