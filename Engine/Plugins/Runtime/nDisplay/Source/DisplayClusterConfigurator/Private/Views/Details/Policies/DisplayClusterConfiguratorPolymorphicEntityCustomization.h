// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Views/Details/DisplayClusterConfiguratorBaseTypeCustomization.h"

/** Base type customization for any types derived from FDisplayClusterConfigurationPolymorphicEntity */
class FDisplayClusterConfiguratorPolymorphicEntityCustomization : public FDisplayClusterConfiguratorBaseTypeCustomization
{
protected:
	//~ FDisplayClusterConfiguratorBaseTypeCustomization overrides begin
	virtual void Initialize(const TSharedRef<IPropertyHandle>& InPropertyHandle, IPropertyTypeCustomizationUtils& CustomizationUtils) override;
	//~ FDisplayClusterConfiguratorBaseTypeCustomization overrides end

	/** The property handle of the Type property of the FDisplayClusterConfigurationPolymorphicEntity type */
	TSharedPtr<IPropertyHandle> TypeHandle;
	
	/** The property handle of the Parameters property of the FDisplayClusterConfigurationPolymorphicEntity type */
	TSharedPtr<IPropertyHandle> ParametersHandle;

	/** The property handle of the bIsCustom property of the FDisplayClusterConfigurationPolymorphicEntity type */
	TSharedPtr<IPropertyHandle> IsCustomHandle;
};
