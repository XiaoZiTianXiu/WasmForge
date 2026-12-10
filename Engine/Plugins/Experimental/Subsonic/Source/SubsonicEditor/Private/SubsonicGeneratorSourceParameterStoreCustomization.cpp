// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "SubsonicGeneratorSourceParameterStoreCustomization.h"

#include "DetailWidgetRow.h"
#include "IDetailChildrenBuilder.h"
#include "IPropertyUtilities.h"
#include "PropertyBagDetails.h"
#include "PropertyHandle.h"
#include "SubsonicGeneratorSourceParameterStore.h"

#define LOCTEXT_NAMESPACE "SubsonicGeneratorSourceParameterStoreCustomization"

namespace UE::Subsonic::Editor
{
	TSharedRef<IPropertyTypeCustomization> FSubsonicGeneratorSourceParameterStoreCustomization::MakeInstance()
	{
		return MakeShareable(new FSubsonicGeneratorSourceParameterStoreCustomization());
	}

	void FSubsonicGeneratorSourceParameterStoreCustomization::CustomizeHeader(TSharedRef<IPropertyHandle> PropertyHandle, FDetailWidgetRow& HeaderRow, IPropertyTypeCustomizationUtils& Utils)
	{
		HeaderRow.NameContent()
		[
			PropertyHandle->CreatePropertyNameWidget()
		];
	}

	void FSubsonicGeneratorSourceParameterStoreCustomization::CustomizeChildren(TSharedRef<IPropertyHandle> PropertyHandle, IDetailChildrenBuilder& ChildBuilder, IPropertyTypeCustomizationUtils& Utils)
	{
		// Inline the parameter bag's value rows directly: skip the outer
		// Parameters property row (which would add the header + "Add" button)
		// and surface individual parameters as read-only-schema entries.
		const TSharedPtr<IPropertyHandle> ParametersHandle = PropertyHandle->GetChildHandle(GET_MEMBER_NAME_CHECKED(FGeneratorSourceParameterStore, Parameters));
		if (!ParametersHandle.IsValid() || !ParametersHandle->IsValidHandle())
		{
			return;
		}

		FPropertyBagInstanceDataDetails::FConstructParams Params
		{
			.BagStructProperty = ParametersHandle,
			.PropUtils = Utils.GetPropertyUtilities(),
			.bAllowContainers = false,
			.ChildRowFeatures = EPropertyBagChildRowFeatures::ReadOnly
		};

		ChildBuilder.AddCustomBuilder(MakeShared<FPropertyBagInstanceDataDetails>(Params));
	}
} // namespace UE::Subsonic::Editor
#undef LOCTEXT_NAMESPACE
