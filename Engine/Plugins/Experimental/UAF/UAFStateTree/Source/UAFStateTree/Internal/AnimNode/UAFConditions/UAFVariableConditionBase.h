// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"

#include "StateTreeConditionBase.h"
#include "StateTreeExecutionContext.h"
#include "StateTreeLinker.h"
#include "StateTreeTypes.h"

#include "UAFStateTreeContext.h"

#include "UAFVariableConditionBase.generated.h"

namespace UE::UAF::StateTree
{

USTRUCT()
struct FUAFDummyInstanceData
{
	GENERATED_BODY()
};

// Base class for UAF StateTree conditions that compare bindable values.
// Provides the FUAFStateTreeContext external data handle for variable access.
USTRUCT(MinimalAPI, Meta = (Hidden))
struct FUAFVariableConditionBase : public FStateTreeConditionBase
{
	GENERATED_BODY()

	using FInstanceDataType = FUAFDummyInstanceData;

	FUAFVariableConditionBase() = default;

	virtual bool Link(FStateTreeLinker& Linker) override
	{
		Linker.LinkExternalData(ContextHandle);
		return true;
	}

	virtual const UStruct* GetInstanceDataType() const override
	{
		return FInstanceDataType::StaticStruct();
	}

	TStateTreeExternalDataHandle<FUAFStateTreeContext> ContextHandle;
};

// Equality test outcome mode. Used by conditions whose raw output is a single
// "match / no match" bit; replaces the older bInvert flag with a self-describing
// two-value dropdown.
UENUM()
enum class EUAFEqualityOperator : uint8
{
	Equal,
	NotEqual,
};

// Unit that a condition's angle inputs and thresholds are expressed in.
UENUM()
enum class EUAFAngleUnit : uint8
{
	Degrees,
	Radians,
};

} // namespace UE::UAF::StateTree
