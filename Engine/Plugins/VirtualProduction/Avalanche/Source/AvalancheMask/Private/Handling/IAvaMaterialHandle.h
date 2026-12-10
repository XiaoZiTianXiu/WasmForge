// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "AvaType.h"
#include "IAvaObjectHandle.h"

class UMaterialInstance;
class UMaterialInterface;

class IAvaMaterialHandle
	: public IAvaObjectHandle
{
public:
	UE_AVA_INHERITS(IAvaMaterialHandle, IAvaObjectHandle);
	
	virtual ~IAvaMaterialHandle() override = default;

	virtual FString GetMaterialName() = 0;
	virtual UMaterialInterface* GetMaterial() = 0;
	virtual UMaterialInterface* GetParentMaterial() = 0;
	virtual void SetParentMaterial(UMaterialInterface* InMaterial) = 0;

	virtual void CopyParametersFrom(UMaterialInstance* InSourceMaterial) = 0;
};
