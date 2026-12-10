// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "UAF/AnimNodeCore/UAFAnimNodeDesc.h"

#include "UAFBlendLayerNodeTestTypes.generated.h"

// A leaf that gives one empty pose, so a test can set a blend layer input of its own.
USTRUCT(meta = (Hidden))
struct FUAFBlendLayerTestLeafDesc : public UE::UAF::FUAFAnimNodeDesc
{
	GENERATED_BODY()

	// FUAFAnimNodeDesc impl
	virtual UE::UAF::FUAFAnimNodePtr CreateInstance(UE::UAF::FUAFAnimGraphUpdateContext& Context) const override;
};
