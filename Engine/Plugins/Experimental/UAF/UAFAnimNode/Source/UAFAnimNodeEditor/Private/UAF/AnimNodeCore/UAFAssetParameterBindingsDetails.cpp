// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UAF/AnimNodeCore/UAFAssetParameterBindingsDetails.h"

#include "DetailWidgetRow.h"
#include "IDetailChildrenBuilder.h"
#include "PropertyBagDetails.h"
#include "PropertyHandle.h"
#include "UAF/AnimNodeCore/UAFAssetParameterBindings.h"

namespace UE::UAF::AnimNodeEditor
{
	TSharedRef<IPropertyTypeCustomization> FAssetParameterBindingsDetails::MakeInstance()
	{
		return MakeShared<FAssetParameterBindingsDetails>();
	}

	void FAssetParameterBindingsDetails::CustomizeHeader(TSharedRef<IPropertyHandle> InPropertyHandle, FDetailWidgetRow& InHeaderRow, IPropertyTypeCustomizationUtils& InCustomizationUtils)
	{
		InHeaderRow
			.NameContent()
			[
				InPropertyHandle->CreatePropertyNameWidget()
			];
	}

	void FAssetParameterBindingsDetails::CustomizeChildren(TSharedRef<IPropertyHandle> InPropertyHandle, IDetailChildrenBuilder& InChildBuilder, IPropertyTypeCustomizationUtils& InCustomizationUtils)
	{
		const TSharedPtr<IPropertyHandle> BindingsHandle = InPropertyHandle->GetChildHandle(GET_MEMBER_NAME_CHECKED(FUAFAssetParameterBindings, Bindings));
		if (!BindingsHandle.IsValid())
		{
			return;
		}

		// The bag's entries become our children directly.
		// The FixedLayout meta on Bindings stops users adding or removing entries, because the layout mirrors the asset's Parameter variables.
		static const FName FixedLayoutMetaName("FixedLayout");
		const bool bFixedLayout = BindingsHandle->HasMetaData(FixedLayoutMetaName);
		InChildBuilder.AddCustomBuilder(MakeShared<FPropertyBagInstanceDataDetails>(BindingsHandle, InCustomizationUtils.GetPropertyUtilities(), bFixedLayout));
	}
}
