// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AnimNextGraphDetails.h"

#include "DetailCategoryBuilder.h"
#include "IDetailChildrenBuilder.h"
#include "IDetailPropertyRow.h"
#include "Graph/AnimNextAnimGraph.h"

namespace UE::UAF::Editor
{

void FAnimNextGraphDetails::CustomizeHeader(TSharedRef<IPropertyHandle> InPropertyHandle, FDetailWidgetRow& InHeaderRow, IPropertyTypeCustomizationUtils& InCustomizationUtils)
{
	// We dont customize the header here, so our children our added inline
}

void FAnimNextGraphDetails::CustomizeChildren(TSharedRef<IPropertyHandle> InPropertyHandle, IDetailChildrenBuilder& InChildBuilder, IPropertyTypeCustomizationUtils& InCustomizationUtils)
{
	TSharedRef<IPropertyHandle> AssetPropertyHandle = InPropertyHandle->GetChildHandle(GET_MEMBER_NAME_CHECKED(FAnimNextAnimGraph, Asset)).ToSharedRef();
	InChildBuilder.AddProperty(AssetPropertyHandle)
	.DisplayName(InPropertyHandle->GetPropertyDisplayName());

	IDetailCategoryBuilder& CategoryBuilder = InChildBuilder.GetParentCategory();
	TSharedRef<IPropertyHandle> HostGraphPropertyHandle = InPropertyHandle->GetChildHandle(GET_MEMBER_NAME_CHECKED(FAnimNextAnimGraph, HostGraph)).ToSharedRef();
	CategoryBuilder.AddProperty(HostGraphPropertyHandle, EPropertyLocation::Advanced);
}

}
