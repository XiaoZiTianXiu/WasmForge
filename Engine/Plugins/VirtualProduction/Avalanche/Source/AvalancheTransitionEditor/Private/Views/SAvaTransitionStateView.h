// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Templates/SharedPointer.h"
#include "Widgets/SCompoundWidget.h"

class FAvaTransitionStateViewModel;
class SHorizontalBox;
class UStateTreeState;

class SAvaTransitionStateView : public SCompoundWidget
{
public:
	SLATE_BEGIN_ARGS(SAvaTransitionStateView) {}
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs, const TSharedRef<FAvaTransitionStateViewModel>& InStateViewModel);

private:
	TSharedRef<SWidget> CreateStateSlotWidget(const TSharedRef<SHorizontalBox>& InStateBox, const TSharedRef<FAvaTransitionStateViewModel>& InStateViewModel);

	const FSlateBrush* GetSelectorIcon() const;

	FText GetSelectorTooltip() const;

	FSlateColor GetActiveStateColor() const;

	EVisibility GetStateBreakpointVisibility() const;

	TWeakPtr<FAvaTransitionStateViewModel> StateViewModelWeak;
};
