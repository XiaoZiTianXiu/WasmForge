// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "UObject/Object.h"
#include "Templates/SharedPointer.h"
#include "AvaTagCollectionMenuContext.generated.h"

class IPropertyHandle;

UCLASS()
class UAvaTagCollectionMenuContext : public UObject
{
	GENERATED_BODY()

public:
	TWeakPtr<IPropertyHandle> TagCollectionHandleWeak;
};
