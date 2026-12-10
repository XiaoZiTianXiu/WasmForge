// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "IDetailCustomization.h"
#include "Templates/SharedPointer.h"

class IDetailLayoutBuilder;
class SWidget;

namespace UE::ControlRigEditor
{
class FConstraintCreationViewModel;
class FConstraintsAutoModeViewModel;

/**
 * Customizes UControlRig_ConstraintCreationMainOptionsObject so that the constraint Type property is displayed
 * as a single row of icon buttons (see FTransformConstraintTypeCustomization) instead of the default enum
 * drop-down, and adds the Swap button and auto-mode toggle to the Options category header.
 *
 * This is registered as an instanced layout on a specific IDetailsView so it only affects that view, leaving
 * other panels that may display the object untouched.
 */
class FConstraintCreationOptionsCustomization : public IDetailCustomization
{
public:

	static TSharedRef<IDetailCustomization> MakeInstance(
		TSharedRef<FConstraintCreationViewModel> InViewModel,
		TSharedRef<FConstraintsAutoModeViewModel> InAutoModeViewModel
		);

	FConstraintCreationOptionsCustomization(
		const TSharedRef<FConstraintCreationViewModel>& InViewModel,
		const TSharedRef<FConstraintsAutoModeViewModel>& InAutoModeViewModel
		);

	//~ Begin IDetailCustomization Interface
	virtual void CustomizeDetails(IDetailLayoutBuilder& DetailBuilder) override;
	//~ End IDetailCustomization Interface

private:

	/** Provides the swap-targets action injected into the Options category header. */
	TSharedRef<FConstraintCreationViewModel> ViewModel;

	/** Drives the auto-mode toggle placed in the Options category header. */
	TSharedRef<FConstraintsAutoModeViewModel> AutoModeViewModel;

	/** Builds the right-aligned Options category header row: the Swap button followed by the auto-mode toggle. */
	TSharedRef<SWidget> MakeHeaderContent() const;

	/** Builds the Swap button that exchanges the constraint's parent and child. */
	TSharedRef<SWidget> MakeSwapButton() const;
};
}