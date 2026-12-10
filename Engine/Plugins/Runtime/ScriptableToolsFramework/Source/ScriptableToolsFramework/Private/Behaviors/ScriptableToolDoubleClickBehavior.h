// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "ScriptableToolSingleClickBehavior.h"

#include "ScriptableToolDoubleClickBehavior.generated.h"

UCLASS()
class UScriptableToolDoubleClickBehavior : public UScriptableToolSingleClickBehavior
{
	GENERATED_BODY()

public:
	UScriptableToolDoubleClickBehavior() {};

	virtual USingleClickInputBehavior* CreateNewBehavior() const override;
};
