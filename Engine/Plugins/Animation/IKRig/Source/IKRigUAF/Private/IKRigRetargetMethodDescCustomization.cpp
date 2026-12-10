// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "IKRigRetargetMethodDescCustomization.h"

#if WITH_EDITOR

#include "AnimOps/UAFIKRigRetargetAnimOp.h"
#include "DetailWidgetRow.h"
#include "IDetailChildrenBuilder.h"

namespace UE::UAF::Editor
{
	TSharedRef<IPropertyTypeCustomization> FIKRigRetargetMethodDescCustomization::MakeInstance()
	{
		return MakeShared<FIKRigRetargetMethodDescCustomization>();
	}

	void FIKRigRetargetMethodDescCustomization::CustomizeHeader(TSharedRef<IPropertyHandle> InPropertyHandle, FDetailWidgetRow& InHeaderRow, IPropertyTypeCustomizationUtils& InCustomizationUtils)
	{
		TArray<TSharedPtr<FStructOnScope>> OuterStructs;
		InPropertyHandle->GetOuterStructs(OuterStructs);
		if (OuterStructs.Num() != 1 || OuterStructs[0]->GetStruct() != FUAFIKRigRetargetMethodDesc::StaticStruct())
		{
			return;
		}

		if (TSharedPtr<IPropertyHandle> RetargeterHandle = InPropertyHandle->GetChildHandle(GET_MEMBER_NAME_CHECKED(FUAFIKRigRetargetMethodDesc, IKRetargeter)))
		{
			RetargeterHandle->SetOnChildPropertyValueChanged(FSimpleDelegate::CreateLambda([StructOnScope = OuterStructs[0]]()
			{
				if (FUAFIKRigRetargetMethodDesc* MethodDesc = reinterpret_cast<FUAFIKRigRetargetMethodDesc*>(StructOnScope->GetStructMemory()))
				{
					MethodDesc->RefreshVariableBindings();
				}
			}));
		}

		InHeaderRow
			.NameContent()
		[
			InPropertyHandle->CreatePropertyNameWidget()
		];
	}

	void FIKRigRetargetMethodDescCustomization::CustomizeChildren(TSharedRef<IPropertyHandle> InPropertyHandle, IDetailChildrenBuilder& InChildBuilder, IPropertyTypeCustomizationUtils& InCustomizationUtils)
	{
		uint32 NumChildren = 0;
		if (InPropertyHandle->GetNumChildren(NumChildren) == FPropertyAccess::Success)
		{
			for (uint32 Index = 0; Index < NumChildren; ++Index)
			{
				InChildBuilder.AddProperty(InPropertyHandle->GetChildHandle(Index).ToSharedRef());
			}
		}
	}
}

#endif // WITH_EDITOR
