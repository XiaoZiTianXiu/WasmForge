// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "AnimNextRigVMAssetSchema.h"
#include "AnimNextAnimationGraphSchema.generated.h"

UCLASS(MinimalAPI)
class UAnimNextAnimationGraphSchema : public UUAFRigVMAssetSchema
{
	GENERATED_BODY()

public:
	// URigVMSchema interface
	virtual bool CanSetNodeTitle(URigVMController* InController, const URigVMNode* InNode) const override;
	virtual bool CanRecolorNode(URigVMController* InController, const URigVMNode* InNode, const FLinearColor& InNewColor) const override;
	virtual bool CanUnfoldPin(URigVMController* InController, const URigVMPin* InPinToUnfold) const override;
	virtual bool ShouldUnfoldStruct(URigVMController* InController, const UStruct* InStruct) const override;
};
