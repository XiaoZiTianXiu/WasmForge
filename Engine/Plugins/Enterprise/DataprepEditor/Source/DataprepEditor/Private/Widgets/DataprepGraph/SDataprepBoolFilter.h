// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Widgets/SCompoundWidget.h"

class UDataprepBoolFilter;

class SDataprepBoolFilter : public SCompoundWidget
{
	SLATE_BEGIN_ARGS(SDataprepBoolFilter) {}
	SLATE_END_ARGS();

	void Construct(const FArguments& InArgs, UDataprepBoolFilter& InFilter);
};
