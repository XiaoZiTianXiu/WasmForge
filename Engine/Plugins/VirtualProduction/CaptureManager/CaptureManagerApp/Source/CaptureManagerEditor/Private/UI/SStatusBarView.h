// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "SWidgetDrawer.h"

class SStatusBarView : public SCompoundWidget
{
public:
	SLATE_BEGIN_ARGS(SStatusBarView) { }
	SLATE_END_ARGS()

	virtual ~SStatusBarView() override;

	void Construct(const FArguments& InArgs, FName InStatusBarId);

	void UpdateConnectionState(bool InState);

private:
	TSharedRef<SWidgetDrawer> MakeWidgetDrawer(FName StatusBarId);

	FText GetConnectionStateText() const;
	FText GetStatusToolTip() const;
	FSlateColor GetStatusColor() const;

	TSharedPtr<SWidgetDrawer> WidgetDrawer;

	bool IsConnected;
};
