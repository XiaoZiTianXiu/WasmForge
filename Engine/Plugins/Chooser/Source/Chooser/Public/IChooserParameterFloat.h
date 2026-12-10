// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "UObject/Object.h"
#include "UObject/Interface.h"
#include "StructUtils/InstancedStruct.h"
#include "IChooserParameterBase.h"
#include "IChooserParameterFloat.generated.h"

UINTERFACE(MinimalAPI, NotBlueprintType, meta = (CannotImplementInterfaceInBlueprint))
class UChooserParameterFloat : public UInterface
{
	GENERATED_BODY()
};

class IChooserParameterFloat
{
	GENERATED_BODY()
public:
	virtual void ConvertToInstancedStruct(FInstancedStruct& OutInstancedStruct) const {}
};

USTRUCT()
struct FChooserParameterFloatBase : public FChooserParameterBase
{
	GENERATED_BODY()
    
public:
	virtual bool GetValue(FChooserEvaluationContext& Context, double& OutResult) const { return false; }
    virtual bool SetValue(FChooserEvaluationContext& Context, double InValue) const { return false; }

#if WITH_EDITOR
		virtual FLinearColor GetIconColor() const override
    	{
			return FLinearColor(0.039216f, 0.666667f, 0.0f, 1.0f);
    	}
#endif
};
