// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Factories/Factory.h"
#include "StructUtils/InstancedStruct.h"
#include "Templates/NonNullPointer.h"

#include "BlendMaskFactory.generated.h"

class UHierarchyTable_TableTypeHandler;
class UAbstractSkeletonSetCollection;
class USkeleton;

UCLASS()
class UUAFBlendMaskFactory : public UFactory
{
	GENERATED_BODY()

public:
	UUAFBlendMaskFactory();

	// UFactory interface
	UObject* FactoryCreateNew(UClass* Class, UObject* InParent, FName Name, EObjectFlags Flags, UObject* Context, FFeedbackContext* Warn) override;
	virtual bool ConfigureProperties() override;

	// Configures the factory to create a skeleton blend mask for InSkeleton, without the ConfigureProperties dialogs.
	// Returns false if no hierarchy table handler is registered for skeleton tables.
	bool ConfigureForSkeleton(TNonNullPtr<USkeleton> InSkeleton);

private:
	// Creates the skeleton table handler and empty skeleton table metadata, and returns false if no handler is registered.
	bool InitSkeletonTable();

	UPROPERTY()
	TObjectPtr<UHierarchyTable_TableTypeHandler> TableHandler;

	FInstancedStruct TableMetadata;

	UPROPERTY()
	TObjectPtr<UClass> MaskClass;

	UPROPERTY()
	TObjectPtr<UAbstractSkeletonSetCollection> SetCollection;
};
