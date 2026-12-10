// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Widgets/CustomPropertyWidgets/SFloatingPropertiesLinearColorPropertyEditor.h"
#include "PropertyHandle.h"

void SFloatingPropertiesLinearColorPropertyEditor::PrivateRegisterAttributes(FSlateAttributeInitializer& InInitializer)
{
}

TSharedPtr<SWidget> SFloatingPropertiesLinearColorPropertyEditor::CreateWidget(TSharedRef<IPropertyHandle> InPropertyHandle)
{
	if (FStructProperty* StructProperty = CastField<FStructProperty>(InPropertyHandle->GetProperty()))
	{
		if (StructProperty->Struct == TBaseStructure<FColor>::Get())
		{
			return SNew(SFloatingPropertiesLinearColorPropertyEditor, InPropertyHandle);
		}
	}

	return nullptr;
}

void SFloatingPropertiesLinearColorPropertyEditor::Construct(const FArguments& InArgs, TSharedRef<IPropertyHandle> InPropertyHandle)
{
	SFloatingPropertiesColorPropertyEditorBase::Construct(
		SFloatingPropertiesColorPropertyEditorBase::FArguments(),
		InPropertyHandle
	);
}

FLinearColor SFloatingPropertiesLinearColorPropertyEditor::GetColorValue(FProperty* InProperty, UObject* InObject) const
{
	FLinearColor Value;
	InProperty->GetValue_InContainer(InObject, &Value);
	return Value;
}

void SFloatingPropertiesLinearColorPropertyEditor::SetColorValue(FProperty* InProperty, UObject* InObject, const FLinearColor& InNewValue)
{
	InProperty->SetValue_InContainer(InObject, &InNewValue);
}
