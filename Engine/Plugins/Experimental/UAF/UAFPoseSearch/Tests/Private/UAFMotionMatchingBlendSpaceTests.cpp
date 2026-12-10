// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "CoreMinimal.h"
#include "TestHarness.h"

#include "AnimNode/MotionMatchingNode.h"
#include "MotionMatchingTraitData.h"

#include <catch2/catch_test_macros.hpp>

// The node is the anim node form of the trait, so a graph moved from one to the other skips blends the same way.
// The trait's blend space inputs have no node counterpart: a Blend Space Parameter Override above the node does that.
TEST_CASE("FMotionMatchingNodeDesc.BlendSpaceOptionsMatchTheTrait", "[UAF][UAFPoseSearch][unit][MustPass]")
{
	using namespace UE::UAF;

	const FMotionMatchingNodeDesc NodeDesc;
	const FMotionMatchingTraitSharedData TraitData;

	CHECK_EQUAL(NodeDesc.bTrySkipBlendsForBlendSpaces.GetConstantValue(), TraitData.bTrySkipBlendsForBlendSpaces);
	CHECK_EQUAL(NodeDesc.MaxDeltaAssetTimeToTrySkipBlendsForBlendSpaces.GetConstantValue(), TraitData.MaxDeltaAssetTimeToTrySkipBlendsForBlendSpaces);
}
