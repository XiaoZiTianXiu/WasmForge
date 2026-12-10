// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MuCO/CustomizableObjectMaterialInstanceDynamic.h"

#include "UObject/Package.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(CustomizableObjectMaterialInstanceDynamic)


UCustomizableObjectMaterialInstanceDynamic* UCustomizableObjectMaterialInstanceDynamic::Create(UMaterialInterface* ParentMaterial, UObject* InOuter, FName Name)
{
	LLM_SCOPE(ELLMTag::MaterialInstance);

	UObject* Outer = InOuter ? InOuter : GetTransientPackage();

	// NewObject would replace an existing object with the same name and outer, so make the name unique first.
	if (Name != NAME_None && StaticFindObjectFast(nullptr, Outer, Name))
	{
		Name = MakeUniqueObjectName(Outer, StaticClass(), Name);
	}

	UCustomizableObjectMaterialInstanceDynamic* MID = NewObject<UCustomizableObjectMaterialInstanceDynamic>(Outer, Name);
	MID->InitializeMID(ParentMaterial);
	return MID;
}
