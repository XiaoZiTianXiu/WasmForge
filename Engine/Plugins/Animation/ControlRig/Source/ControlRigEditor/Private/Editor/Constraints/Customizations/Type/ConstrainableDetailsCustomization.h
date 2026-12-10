// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "IPropertyTypeCustomization.h"
#include "Templates/SharedPointer.h"

class IPropertyHandle;
struct FConstrainable;

namespace UE::ControlRigEditor
{
class FActorPickingViewModel;

/**
 * Replaces the default struct layout of FControlRig_Constrainable with a SConstraintsTargetPicker, letting the user
 * pick the constraint's child / parent (an actor, optionally refined to a component/socket).
 *
 * This is registered as an instanced layout on a specific IDetailsView so it only affects that view, leaving other
 * panels that may display FControlRig_Constrainable untouched.
 */
class FConstrainableDetailsCustomization : public IPropertyTypeCustomization
{
public:

	static TSharedRef<IPropertyTypeCustomization> MakeInstance(TSharedRef<FActorPickingViewModel> InActorPickingViewModel);

	explicit FConstrainableDetailsCustomization(const TSharedRef<FActorPickingViewModel>& InActorPickingViewModel);

	//~ Begin IPropertyTypeCustomization Interface
	virtual void CustomizeHeader(TSharedRef<IPropertyHandle> PropertyHandle, FDetailWidgetRow& HeaderRow, IPropertyTypeCustomizationUtils& CustomizationUtils) override;
	virtual void CustomizeChildren(TSharedRef<IPropertyHandle> PropertyHandle, IDetailChildrenBuilder& ChildBuilder, IPropertyTypeCustomizationUtils& CustomizationUtils) override;
	//~ End IPropertyTypeCustomization Interface

private:

	/** Reads the FControlRig_Constrainable pointed to by the handle into a plain FConstrainable. */
	FConstrainable ReadConstrainable() const;

	/** Writes InConstrainable back into the FControlRig_Constrainable pointed to by the handle (with proper change notification). */
	void WriteConstrainable(const FConstrainable& InConstrainable) const;

	/** Drives the row's reset-to-default affordance: visible only once a target has been picked. */
	bool IsResetToDefaultVisible(TSharedPtr<IPropertyHandle> InPropertyHandle) const;

	/** Clears the picked target when the row's reset-to-default affordance is clicked. */
	void OnResetToDefault(TSharedPtr<IPropertyHandle> InPropertyHandle);

	/** Handle to the FControlRig_Constrainable property being customized. */
	TSharedPtr<IPropertyHandle> StructHandle;

	/** Fills the parent target from the selection; passed to the picker for its "use selected" action. */
	TSharedRef<FActorPickingViewModel> ActorPickingViewModel;
};
}