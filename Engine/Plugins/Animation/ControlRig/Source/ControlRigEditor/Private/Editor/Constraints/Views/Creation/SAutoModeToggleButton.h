// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Widgets/DeclarativeSyntaxSupport.h"
#include "Widgets/SCompoundWidget.h"

enum class ECheckBoxState : uint8;

namespace UE::ControlRigEditor
{
class FConstraintsAutoModeViewModel;

/** Toggles the constraint creation selection auto mode between None (off) and Cycle (on). */
class SAutoModeToggleButton : public SCompoundWidget
{
public:

	SLATE_BEGIN_ARGS(SAutoModeToggleButton) {}
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs, const TSharedRef<FConstraintsAutoModeViewModel>& InModel);

private:

	/** Source and sink of the active auto mode. */
	TSharedPtr<FConstraintsAutoModeViewModel> ViewModel;

	/** @return Checked while Cycle is the active auto mode. */
	ECheckBoxState IsChecked() const;

	/** Enables Cycle when checked, otherwise returns to None. */
	void OnCheckStateChanged(ECheckBoxState InCheckBoxState);

	/** @return A tooltip that reflects whether Cycle mode is currently on or off. */
	FText GetToolTipText() const;
};
}
