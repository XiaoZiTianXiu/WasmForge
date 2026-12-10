// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Styling/SlateTypes.h"
#include "ToolMenuContext.h"

#include "CheckBoxStateObject.generated.h"

UCLASS()
class UCheckBoxStateObject : public UObject
{
	GENERATED_BODY()

public:
	UCheckBoxStateObject() = default;

	void SetStateToReturn(const ECheckBoxState InState)
	{
		StateToReturn = InState;
	}

	UFUNCTION()
	ECheckBoxState GetActionCheckState(const FToolMenuContext& InContext) const
	{
		return StateToReturn;
	}

private:
	ECheckBoxState StateToReturn;
};
