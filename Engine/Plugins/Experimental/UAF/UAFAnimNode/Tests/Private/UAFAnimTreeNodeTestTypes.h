// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "UAF/AnimNodeCore/UAFAnimNodeDesc.h"

#include "UAFAnimTreeNodeTestTypes.generated.h"

namespace UE::UAF
{
	class UUAFAnimTree;
}

/**
 * Builds two anim tree nodes side by side for the same anim tree.
 *
 * An anim tree can be in use more than once in a graph. Only a use inside itself is recursion, so a test uses this to
 * check that siblings still build.
 */
USTRUCT(meta = (Hidden))
struct FUAFAnimTreeTestPairDesc : public UE::UAF::FUAFAnimNodeDesc
{
	GENERATED_BODY()

	// FUAFAnimNodeDesc impl
	virtual UE::UAF::FUAFAnimNodePtr CreateInstance(UE::UAF::FUAFAnimGraphUpdateContext& Context) const override;

	// Not a UPROPERTY: the test owns the anim tree and keeps it alive while it builds
	UE::UAF::UUAFAnimTree* AnimTree = nullptr;
};
