// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Widgets/Input/SButton.h"


class STextBlock;

class SImButton : public SButton
{
	SLATE_DECLARE_WIDGET(SImButton, SButton)

public:
	SLATE_BEGIN_ARGS(SImButton) {}
		SLATE_EVENT(FOnClicked, OnClicked)
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs);

	void SetText(const FStringView& InText);

private:
	TSharedPtr<STextBlock> TextBox;
};
