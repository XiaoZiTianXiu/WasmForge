// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once
#include "Widgets/SCompoundWidget.h"

class FText;

class SChaosVDWarningMessageBox : public SCompoundWidget
{
public:
	SLATE_BEGIN_ARGS(SChaosVDWarningMessageBox)
		: _WarningText()
	{}
		/** The  text to show in the warning */
		SLATE_ATTRIBUTE(FText, WarningText)
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs);
};
