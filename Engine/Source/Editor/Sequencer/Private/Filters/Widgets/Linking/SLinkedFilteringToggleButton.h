// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Widgets/DeclarativeSyntaxSupport.h"
#include "Widgets/SCompoundWidget.h"

namespace UE::Sequencer
{
class ILinkedFilterViewModel;

/** Toggle button for switching between the linked and instanced filter modes. */
class SLinkedFilteringToggleButton : public SCompoundWidget
{
public:
	
	SLATE_BEGIN_ARGS(SLinkedFilteringToggleButton){}
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs, const TSharedRef<ILinkedFilterViewModel>& InLinkedFilterViewModel);
	
private:
	
	/** Used to toggle between the filter modes. */
	TSharedPtr<ILinkedFilterViewModel> LinkedFilterViewModel;

	ECheckBoxState IsChecked() const;
	FText GetToolTipText() const;
	void OnButtonClicked(ECheckBoxState CheckBoxState);
	const FSlateBrush* GetIcon() const;
};
} // namespace UE::Sequencer
