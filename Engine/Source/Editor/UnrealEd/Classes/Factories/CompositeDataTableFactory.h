// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "DataTableFactory.h"
#include "CompositeDataTableFactory.generated.h"

UCLASS(hidecategories = Object, MinimalAPI)
class UCompositeDataTableFactory : public UDataTableFactory
{
	GENERATED_UCLASS_BODY()

protected:
	UNREALED_API virtual UDataTable* MakeNewDataTable(UObject* InParent, FName Name, EObjectFlags Flags) override;
};

