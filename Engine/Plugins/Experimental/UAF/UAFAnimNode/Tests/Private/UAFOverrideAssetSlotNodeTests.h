// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "UAF/AnimNodeCore/UAFAnimNodeDesc.h"

#include "UAFOverrideAssetSlotNodeTests.generated.h"

// Fallback descriptions for the Override Asset Slot tests.
//
// These must be reflected types. FUAFAnimNodeDescEx keeps its branch in a TInstancedStruct, and thus it
// needs a true UScriptStruct. UHT reads only header files, and therefore these types cannot be in the
// .cpp file. The matching .cpp file holds the code for each function, with the nodes that they make.

namespace UE::UAF::OverrideAssetSlotTests
{
	struct FTestEnv;
}

// This description always makes a test leaf node. Thus a test can count the fallback branches.
USTRUCT(meta = (Hidden))
struct FUAFTestFallbackDesc : public UE::UAF::FUAFAnimNodeDesc
{
	GENERATED_BODY()

	// This member is not a UPROPERTY. The test uses it only to count the nodes that it makes.
	UE::UAF::OverrideAssetSlotTests::FTestEnv* Env = nullptr;

	virtual UE::UAF::FUAFAnimNodePtr CreateInstance(UE::UAF::FUAFAnimGraphUpdateContext& Context) const override;
};

// A description that gives no node is not permitted. See FUAFAnimNodeDesc::CreateInstance.
