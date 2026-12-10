// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "RigVMCore/RigVMExecuteContext.h"
#include "RigVMCore/RigVMTrait.h"
#include "RigVMCore/RigVMTraitScope.h"

#include "RigVMEventTraitTestTypes.generated.h"

// Trait that records what a User Defined Event hands it when the event executes
USTRUCT()
struct FRigVMTrait_TestEventRecorder : public FRigVMTrait
{
	GENERATED_BODY()

	virtual void OnEventExecute(const FRigVMExecuteContext& InContext, const FRigVMTraitScope& InTraitScope) const override
	{
		++CallCount;
		LastTraitCount = InContext.GetTraits().Num();
	}

	static inline int32 CallCount = 0;
	static inline int32 LastTraitCount = INDEX_NONE;

	UPROPERTY(EditAnywhere, Category = "Test")
	int32 Value = 0;
};

// Same, but asks for its programmatic pins to be shown without a row for the trait pin itself
USTRUCT(meta = (ShowOnlySubPins))
struct FRigVMTrait_TestEventRecorderSubPinsOnly : public FRigVMTrait_TestEventRecorder
{
	GENERATED_BODY()
};
