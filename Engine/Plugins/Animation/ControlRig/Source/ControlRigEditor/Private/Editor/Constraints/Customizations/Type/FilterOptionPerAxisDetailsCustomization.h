// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "IPropertyTypeCustomization.h"
#include "Templates/SharedPointer.h"

class IPropertyHandle;

namespace UE::ControlRigEditor
{
/**
 * Displays FFilterOptionPerAxis as a single row of X / Y / Z checkboxes instead of the default expandable
 * struct with separate bX / bY / bZ rows:
 *
 *     DefaultNameWidget | X [] Y [] Z [] | DefaultResetWidgets
 *
 * FTransformFilter needs no customization of its own: its default expandable layout keeps the disclosure
 * arrow, and each of its three FFilterOptionPerAxis children picks up this customization automatically.
 *
 * This is registered as an instanced layout on a specific IDetailsView so it only affects that view, leaving
 * other panels that may display FFilterOptionPerAxis untouched.
 */
class FFilterOptionPerAxisDetailsCustomization : public IPropertyTypeCustomization
{
public:

	static TSharedRef<IPropertyTypeCustomization> MakeInstance();

	//~ Begin IPropertyTypeCustomization Interface
	virtual void CustomizeHeader(TSharedRef<IPropertyHandle> PropertyHandle, FDetailWidgetRow& HeaderRow, IPropertyTypeCustomizationUtils& CustomizationUtils) override;
	virtual void CustomizeChildren(TSharedRef<IPropertyHandle> PropertyHandle, IDetailChildrenBuilder& ChildBuilder, IPropertyTypeCustomizationUtils& CustomizationUtils) override;
	//~ End IPropertyTypeCustomization Interface
};
}
