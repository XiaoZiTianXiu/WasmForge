// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Editor/RigVMDetailsViewWrapperObject.h"
#include "Rigs/RigHierarchyDefines.h"
#include "ControlRigWrapperObject.generated.h"

#define UE_API CONTROLRIGEDITOR_API

UCLASS(MinimalAPI)
class UControlRigWrapperObject : public URigVMDetailsViewWrapperObject
{
public:
	GENERATED_BODY()

	UE_API virtual UClass* GetClassForStruct(UScriptStruct* InStruct, bool bCreateIfNeeded) const override;

	UE_API virtual void SetContent(const uint8* InStructMemory, const UStruct* InStruct) override;
	UE_API virtual void GetContent(uint8* OutStructMemory, const UStruct* InStruct) const override;;

	FRigHierarchyKey HierarchyKey;
};

#undef UE_API
