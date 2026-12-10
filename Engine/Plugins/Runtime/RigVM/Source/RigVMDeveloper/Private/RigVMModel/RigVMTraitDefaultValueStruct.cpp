// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "RigVMModel/RigVMTraitDefaultValueStruct.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(RigVMTraitDefaultValueStruct)

const TCHAR* FRigVMTraitDefaultValueStruct::DefaultValuePropertyName = TEXT("DefaultValue");

void FRigVMTraitDefaultValueStruct::Init(UScriptStruct* InTraitScriptStruct)
{
	PropertyBag.AddProperty(DefaultValuePropertyName, EPropertyBagPropertyType::Struct, InTraitScriptStruct);	
}

void FRigVMTraitDefaultValueStruct::SetValue(const FString& InDefaultValue)
{
	PropertyBag.SetValueSerializedString(DefaultValuePropertyName, InDefaultValue);	
}

FString FRigVMTraitDefaultValueStruct::GetValue() const
{
	TValueOrError<FString, EPropertyBagResult> TraitDefaultValue = PropertyBag.GetValueSerializedString(DefaultValuePropertyName);
	
	check(TraitDefaultValue.HasValue())
	return TraitDefaultValue.GetValue();
}
