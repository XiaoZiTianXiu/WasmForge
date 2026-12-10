// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "RCAction.h"
#include "RCFunctionAction.generated.h"

/**
 * Function Action which is executes bound exposed function 
 */
UCLASS()
class REMOTECONTROLLOGIC_API URCFunctionAction : public URCAction
{
	GENERATED_BODY()

public:
	//~ Begin URCAction Interface
	virtual void Execute() const override;
	//~ End URCAction Interface
};
