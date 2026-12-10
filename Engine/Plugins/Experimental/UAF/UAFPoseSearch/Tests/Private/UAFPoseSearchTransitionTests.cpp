// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "CoreMinimal.h"
#include "TestHarness.h"

#include "AnimNode/MotionMatchingNode.h"
#include "UAF/AnimNodes/UAFSimpleTransitionNode.h"

#include <catch2/catch_test_macros.hpp>

namespace UE::UAF::MotionMatchingTransitionTests
{
	// NoClear removes 'None' from the struct picker in the details panel
	static bool IsNoClear(const UScriptStruct* Struct, FName PropertyName)
	{
		const FProperty* Property = Struct->FindPropertyByName(PropertyName);
		REQUIRE(Property != nullptr);
		return Property->HasAnyPropertyFlags(CPF_NoClear);
	}

	// Examines a transition that a required transition property holds by default. See MakeDefaultTransitionDesc.
	static void CheckIsDefaultTransition(const TInstancedStruct<FUAFTransitionDesc>& Transition)
	{
		const FUAFSimpleTransitionDesc* SimpleDesc = Transition.GetPtr<FUAFSimpleTransitionDesc>();
		REQUIRE(SimpleDesc != nullptr);
		CHECK_EQUAL(SimpleDesc->Duration.GetConstantValue(), DefaultTransitionDuration);
		CHECK_EQUAL(SimpleDesc->BlendOption.GetConstantValue<EAlphaBlendOption>(), DefaultTransitionBlendOption);
	}
}

TEST_CASE("FMotionMatchingNodeDesc.TransitionForbidsNone", "[UAF][UAFPoseSearch][unit][MustPass]")
{
	using namespace UE::UAF;
	using namespace UE::UAF::MotionMatchingTransitionTests;

	CHECK(IsNoClear(FMotionMatchingNodeDesc::StaticStruct(), GET_MEMBER_NAME_CHECKED(FMotionMatchingNodeDesc, Transition)));

	const FMotionMatchingNodeDesc Desc;
	CheckIsDefaultTransition(Desc.Transition);
}
