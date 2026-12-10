// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "IChooserParameterBase.h"
#include "IChooserParameterStruct.generated.h"

struct FInstancedStruct;
class UStruct;

USTRUCT()
struct FChooserParameterStructBase : public FChooserParameterBase
{
	GENERATED_BODY()

	virtual bool SetValue(FChooserEvaluationContext& Context, const FInstancedStruct &Value)  const { return false; }

#if WITH_EDITOR
	virtual UScriptStruct* GetStructType() const { return nullptr; }
#endif
};
