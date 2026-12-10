// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Widgets/SCompoundWidget.h"

class UGSTab;

class SEmptyTab final : public SCompoundWidget
{
public:
	SLATE_BEGIN_ARGS(SEmptyTab) {}
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs, UGSTab* InTab);

private:
	FReply OnOpenProjectClicked();

	UGSTab* Tab = nullptr;
};
