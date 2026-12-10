// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "RigVMModel/Nodes/RigVMUnitNode.h"

#include "AnimNextUnitNode.generated.h"

/**
  * Implements AnimNext RigVM unit node extensions
  */
UCLASS(MinimalAPI)
class UAnimNextUnitNode : public URigVMUnitNode
{
	GENERATED_BODY()

public:
	// Override node functions
	virtual bool HasNonNativePins() const
	{
		return true;
	}
};
