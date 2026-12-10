// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "LabelBindingCustomization.h"

#include "DetailWidgetRow.h"
#include "UAF/AbstractSkeleton/SLabelReferencePicker.h"
#include "UAF/AbstractSkeleton/LabelReference.h"
#include "UAF/AbstractSkeleton/LabelBinding.h"

namespace UE::UAF::Editor
{
	void FUAFLabelBindingCustomization::CustomizeHeader(TSharedRef<IPropertyHandle> StructPropertyHandle, FDetailWidgetRow& HeaderRow, IPropertyTypeCustomizationUtils& StructCustomizationUtils)
	{
		TSharedPtr<IPropertyHandle> LabelReferenceProperty = StructPropertyHandle->GetChildHandle(GET_MEMBER_NAME_CHECKED(FUAFLabelBinding, LabelReference));
		TSharedPtr<IPropertyHandle> LabelRequiredTypeProperty = StructPropertyHandle->GetChildHandle(GET_MEMBER_NAME_CHECKED(FUAFLabelBinding, LabelRequiredType));
		check(LabelReferenceProperty && LabelReferenceProperty->IsValidHandle() && LabelRequiredTypeProperty && LabelRequiredTypeProperty->IsValidHandle());

		const UScriptStruct* LabelRequiredType = nullptr;
		{
			void* RawTypeData = nullptr;
			if (LabelRequiredTypeProperty->GetValueData(RawTypeData) == FPropertyAccess::Success && RawTypeData)
			{
				LabelRequiredType = *static_cast<const UScriptStruct**>(RawTypeData);
			}
		}
		
		HeaderRow
		.NameContent()
		[
			StructPropertyHandle->CreatePropertyNameWidget()
		]
		.ValueContent()
		[
			SNew(SLabelReferencePicker)
			.LabelReference_Lambda([LabelReferenceProperty]()
			{
				void* RawData = nullptr;
				if (LabelReferenceProperty->GetValueData(RawData) == FPropertyAccess::Success && RawData)
				{
					FUAFLabelReference* LabelReference = static_cast<FUAFLabelReference*>(RawData);
					return *LabelReference;
				}
				return FUAFLabelReference();
			})
			.OnLabelSelectionChanged_Lambda([LabelReferenceProperty](const FUAFLabelReference& InLabelReference)
			{
				LabelReferenceProperty->NotifyPreChange();
				{
					void* RawData = nullptr;
					if (LabelReferenceProperty->GetValueData(RawData) == FPropertyAccess::Success && RawData)
					{
						FUAFLabelReference* LabelReference = static_cast<FUAFLabelReference*>(RawData);
						*LabelReference = InLabelReference;
					}
				}
				LabelReferenceProperty->NotifyPostChange(EPropertyChangeType::ValueSet);
			})
			.LabelRequiredType(LabelRequiredType)
		];
	}
}
