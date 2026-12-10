// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "AnimNextEdGraphSchema.h"
#include "RigVMModel/RigVMSchema.h"
#include "AnimNextRigVMAssetSchema.generated.h"

#define UE_API UAFUNCOOKEDONLY_API

UCLASS(MinimalAPI)
class UUAFRigVMAssetSchema : public URigVMSchema
{
	GENERATED_BODY()

	virtual UClass* GetEdGraphSchemaClass() const override
	{
		return UAnimNextEdGraphSchema::StaticClass();
	}

	virtual bool SupportsNodeLayouts(const URigVMGraph* InGraph) const override
	{
		return true;
	}

protected:
	UE_API UUAFRigVMAssetSchema();
	
	virtual bool ShouldPatchGraphSchema() const override { return false; }

	UE_API virtual bool SupportsUnitFunction_NoLock(URigVMController* InController, const FRigVMFunction* InUnitFunction,
		FRigVMRegistryHandle& InRegistry) const override;
};

#undef UE_API
