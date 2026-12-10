// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Widgets/SCompoundWidget.h"

class SDMMaterialSelectPrompt : public SCompoundWidget
{
	SLATE_DECLARE_WIDGET(SDMMaterialSelectPrompt, SCompoundWidget)

	SLATE_BEGIN_ARGS(SDMMaterialSelectPrompt) {}
	SLATE_END_ARGS()

public:
	virtual ~SDMMaterialSelectPrompt() override = default;

	void Construct(const FArguments& InArgs);
};
