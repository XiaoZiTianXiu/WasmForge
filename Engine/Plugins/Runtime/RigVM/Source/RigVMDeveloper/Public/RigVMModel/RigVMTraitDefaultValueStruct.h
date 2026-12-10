// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#pragma once
#include "StructUtils/PropertyBag.h"
#include "RigVMTraitDefaultValueStruct.generated.h"

USTRUCT()
struct FRigVMTraitDefaultValueStruct
{
	GENERATED_BODY()

	static const TCHAR* DefaultValuePropertyName;

	UPROPERTY()
	FInstancedPropertyBag PropertyBag;
	
	void Init(UScriptStruct* InTraitScriptStruct);
	void SetValue(const FString& InDefaultValue);
	FString GetValue() const;
};