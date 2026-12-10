// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "DisplayClusterConfiguratorClusterDetailsCustomization.h"

#include "DisplayClusterConfigurationTypes.h"

#include "DisplayClusterRootActor.h"

#include "DetailLayoutBuilder.h"

void FDisplayClusterConfiguratorClusterDetailsCustomization::CustomizeDetails(IDetailLayoutBuilder& InLayoutBuilder)
{
	FDisplayClusterConfiguratorBaseDetailCustomization::CustomizeDetails(InLayoutBuilder);

	if (ToolkitPtr.IsValid())
	{
		check (RootActorPtr.IsValid());
		if (RootActorPtr->GetConfigData())
		{
			{
				const TSharedPtr<IPropertyHandle> PropertyHandle = InLayoutBuilder.AddObjectPropertyData(
					{ RootActorPtr->GetConfigData() },
					GET_MEMBER_NAME_CHECKED(UDisplayClusterConfigurationData, Info));
				check(PropertyHandle->IsValidHandle());
				InLayoutBuilder.AddPropertyToCategory(PropertyHandle);
			}

			{
				const TSharedPtr<IPropertyHandle> PropertyHandle = InLayoutBuilder.AddObjectPropertyData(
					{ RootActorPtr->GetConfigData() },
					GET_MEMBER_NAME_CHECKED(UDisplayClusterConfigurationData, Diagnostics));
				check(PropertyHandle->IsValidHandle());
				InLayoutBuilder.AddPropertyToCategory(PropertyHandle);
			}
		}
	}
}
