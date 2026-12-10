// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "UAF/AnimNodeCore/UAFAnimNodeDesc.h"
#include "UAF/AnimNodeCore/UAFModifierAnimNodeDesc.h"

#include "UAFLayerNodeContentStateTests.generated.h"

// Stands in for the layer input that a slot driven slot gets as its fallback
USTRUCT(meta = (Hidden))
struct FUAFTestLayerFallbackDesc : public UE::UAF::FUAFAnimNodeDesc
{
	GENERATED_BODY()

	virtual UE::UAF::FUAFAnimNodePtr CreateInstance(UE::UAF::FUAFAnimGraphUpdateContext& Context) const override;
};

// Stands in for a modifier that replaces its input.
// A Modifier Tree node builds a new input when it swaps its tree.
USTRUCT(meta = (Hidden))
struct FUAFTestRebuildInputModifierDesc : public UE::UAF::FUAFModifierAnimNodeDesc
{
	GENERATED_BODY()

	virtual UE::UAF::FUAFAnimNodePtr CreateInstance(UE::UAF::FUAFAnimGraphUpdateContext& Context) const override;
};
