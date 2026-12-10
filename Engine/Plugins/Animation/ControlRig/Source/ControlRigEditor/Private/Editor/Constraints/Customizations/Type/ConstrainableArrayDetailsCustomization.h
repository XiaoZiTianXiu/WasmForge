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
 * Replaces the default layout of FControlRig_ConstrainableArray with a SMultiConstraintsTargetPicker, letting the user
 * pick the constraint's children (a set of actors, optionally refined to a component/socket).
 *
 * This is registered as an instanced layout on a specific IDetailsView so it only affects that view, leaving other
 * panels that may display FControlRig_ConstrainableArray untouched.
 */
class FConstrainableArrayDetailsCustomization : public IPropertyTypeCustomization
{
public:

	static TSharedRef<IPropertyTypeCustomization> MakeInstance(TSharedRef<FActorPickingViewModel> InActorPickingViewModel);

	explicit FConstrainableArrayDetailsCustomization(const TSharedRef<FActorPickingViewModel>& InActorPickingViewModel);

	//~ Begin IPropertyTypeCustomization Interface
	virtual void CustomizeHeader(TSharedRef<IPropertyHandle> PropertyHandle, FDetailWidgetRow& HeaderRow, IPropertyTypeCustomizationUtils& CustomizationUtils) override;
	virtual void CustomizeChildren(TSharedRef<IPropertyHandle> PropertyHandle, IDetailChildrenBuilder& ChildBuilder, IPropertyTypeCustomizationUtils& CustomizationUtils) override;
	//~ End IPropertyTypeCustomization Interface

private:

	/** Reads the FControlRig_ConstrainableArray pointed to by the handle into a plain list of FConstrainable. */
	TArray<FConstrainable> ReadConstrainables() const;

	/** Writes InConstrainables back into the FControlRig_ConstrainableArray pointed to by the handle (with proper change notification). */
	void WriteConstrainables(const TArray<FConstrainable>& InConstrainables) const;

	/** Drives the row's reset-to-default affordance: visible only once at least one target has been picked. */
	bool IsResetToDefaultVisible(TSharedPtr<IPropertyHandle> InPropertyHandle) const;

	/** Clears the picked targets when the row's reset-to-default affordance is clicked. */
	void OnResetToDefault(TSharedPtr<IPropertyHandle> InPropertyHandle);

	/** Handle to the FControlRig_ConstrainableArray property being customized. */
	TSharedPtr<IPropertyHandle> StructHandle;

	/** Fills the child targets from the selection; passed to the picker for its "use selected" action. */
	TSharedRef<FActorPickingViewModel> ActorPickingViewModel;
};
}
