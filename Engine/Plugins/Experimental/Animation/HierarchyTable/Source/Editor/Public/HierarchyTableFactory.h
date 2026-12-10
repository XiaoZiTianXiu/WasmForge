// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Factories/Factory.h"
#include "HierarchyTableType.h"
#include "StructUtils/InstancedStruct.h"

#include "HierarchyTableFactory.generated.h"

class UScriptStruct;

UCLASS()
class UHierarchyTableFactory : public UFactory
{
	GENERATED_BODY()

public:
	UHierarchyTableFactory();

	// UFactory interface
	UObject* FactoryCreateNew(UClass* Class, UObject* InParent, FName Name, EObjectFlags Flags, UObject* Context, FFeedbackContext* Warn) override;
	virtual bool ConfigureProperties() override;

private:
	bool ConfigureTableType();

	bool ConfigureElementType();

	FInstancedStruct TableMetadata;

	const UScriptStruct* ElementType;
};
