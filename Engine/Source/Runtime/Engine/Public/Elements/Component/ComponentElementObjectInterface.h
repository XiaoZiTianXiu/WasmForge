// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Elements/Interfaces/TypedElementObjectInterface.h"
#include "ComponentElementObjectInterface.generated.h"

UCLASS(MinimalAPI)
class UComponentElementObjectInterface : public UObject, public ITypedElementObjectInterface
{
	GENERATED_BODY()

public:
	ENGINE_API virtual UObject* GetObject(const FTypedElementHandle& InElementHandle) override;
};
