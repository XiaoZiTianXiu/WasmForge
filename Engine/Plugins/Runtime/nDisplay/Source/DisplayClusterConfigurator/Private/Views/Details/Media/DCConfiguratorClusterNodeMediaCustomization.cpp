// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Views/Details/Media/DCConfiguratorClusterNodeMediaCustomization.h"

#include "IDetailChildrenBuilder.h"
#include "IPropertyUtilities.h"
#include "PropertyHandle.h"

#define LOCTEXT_NAMESPACE "FDCConfiguratorClusterNodeMediaCustomization"


void FDCConfiguratorClusterNodeMediaCustomization::CustomizeChildren(TSharedRef<IPropertyHandle> InPropertyHandle, IDetailChildrenBuilder& InChildBuilder, IPropertyTypeCustomizationUtils& InCustomizationUtils)
{
	// Build all
	Super::CustomizeChildren(InPropertyHandle, InChildBuilder, InCustomizationUtils);

	// Create 'reset' button at the bottom
	AddResetButton(InChildBuilder, LOCTEXT("ResetToDefaultButtonTitle", "Reset Media Output to Default"));
}

#undef LOCTEXT_NAMESPACE
