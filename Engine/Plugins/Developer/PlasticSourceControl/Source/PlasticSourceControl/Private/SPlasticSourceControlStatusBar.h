// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"

#include "Widgets/SCompoundWidget.h"

class FReply;

/**
 * Status bar displaying the name of the current branch
 */
class SPlasticSourceControlStatusBar : public SCompoundWidget
{
public:
	SLATE_BEGIN_ARGS(SPlasticSourceControlStatusBar)	{}
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs);

private:
	FText GetStatusBarText() const;

	FReply OnClicked();
};
