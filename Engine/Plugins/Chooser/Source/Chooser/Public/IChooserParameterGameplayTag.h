// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "UObject/Object.h"
#include "UObject/Interface.h"
#include "StructUtils/InstancedStruct.h"
#include "IChooserParameterBase.h"
#include "IChooserParameterGameplayTag.generated.h"

struct FGameplayTagContainer;
struct FGameplayTagQuery;

UINTERFACE(MinimalAPI, NotBlueprintType, meta = (CannotImplementInterfaceInBlueprint))
class UChooserParameterGameplayTag : public UInterface
{
	GENERATED_BODY()
};

class IChooserParameterGameplayTag
{
	GENERATED_BODY()
public:
	virtual void ConvertToInstancedStruct(FInstancedStruct& OutInstancedStruct) const {}
};

USTRUCT()
struct FChooserParameterGameplayTagBase : public FChooserParameterBase
{
	GENERATED_BODY()
	virtual bool GetValue(FChooserEvaluationContext& Context, FGameplayTagContainer& OutResult) const { return false; }
	virtual bool SetValue(FChooserEvaluationContext& Context, const FGameplayTagContainer& Value) const { return false; }
};

USTRUCT()
struct FChooserParameterGameplayTagQueryBase : public FChooserParameterBase
{
	GENERATED_BODY()
	virtual bool SetValue(FChooserEvaluationContext& Context, const FGameplayTagQuery& Value) const { return false; }
};
