// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "IDetailCustomization.h"
#include "Layout/Visibility.h"
#include "Templates/SharedPointer.h"

class IDetailLayoutBuilder;
class IPropertyHandle;

namespace UE::ControlRigEditor
{
class FBakeConstraintsViewModel;

/**
 * Customizes FControlRig_ConstraintBakeSettings so the properties read in a sensible order - the two settings the
 * subclass adds would otherwise be listed after everything it inherits - and so the frame range only shows while
 * bCustomRange is set.
 *
 * Hiding the range this way stands in for meta = (EditCondition, EditConditionHides), which cannot be used: the meta
 * would have to sit on StartFrame / EndFrame, which the subclass inherits and so cannot re-annotate.
 *
 * This is applied to a single structure details view through IDetailsView::SetGenericLayoutDetailsDelegate. A property
 * type customization would never be invoked (the root struct of a structure details view is not a property), and neither
 * would a layout registered for the struct (only UClasses are queried for those).
 */
class FConstraintBakeSettingsCustomization : public IDetailCustomization
{
public:

	static TSharedRef<IDetailCustomization> MakeInstance(TSharedRef<FBakeConstraintsViewModel> InViewModel);

	explicit FConstraintBakeSettingsCustomization(const TSharedRef<FBakeConstraintsViewModel>& InViewModel);

	//~ Begin IDetailCustomization Interface
	virtual void CustomizeDetails(IDetailLayoutBuilder& DetailBuilder) override;
	//~ End IDetailCustomization Interface

private:

	/** Seeds the frame range when the user opts into a custom one. */
	TSharedRef<FBakeConstraintsViewModel> ViewModel;

	/** Drives the frame range's visibility; resolved from the laid out properties. */
	TSharedPtr<IPropertyHandle> CustomRangeHandle;

	/** Start / end frame only mean anything for a custom range, so they follow the toggle the way EditConditionHides would. */
	EVisibility GetCustomRangeVisibility() const;

	/** Points the range at the focused sequence, since the frames left over from the last custom range are arbitrary. */
	void OnCustomRangeChanged();
};
}
