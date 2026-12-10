// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "DisplayClusterConfiguratorPolymorphicEntityCustomization.h"

#include "DisplayClusterConfigurationTypes.h"

#include "DetailWidgetRow.h"
#include "IDetailChildrenBuilder.h"

void FDisplayClusterConfiguratorPolymorphicEntityCustomization::Initialize(const TSharedRef<IPropertyHandle>& InPropertyHandle, IPropertyTypeCustomizationUtils& CustomizationUtils)
{
	FDisplayClusterConfiguratorBaseTypeCustomization::Initialize(InPropertyHandle, CustomizationUtils);

	TypeHandle = GET_CHILD_HANDLE(FDisplayClusterConfigurationPolymorphicEntity, Type);
	ParametersHandle = GET_CHILD_HANDLE(FDisplayClusterConfigurationPolymorphicEntity, Parameters);
	IsCustomHandle = GET_CHILD_HANDLE(FDisplayClusterConfigurationPolymorphicEntity, bIsCustom);

	IsCustomHandle->MarkHiddenByCustomization();
}