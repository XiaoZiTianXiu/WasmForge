// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "CoreMinimal.h"
#include "TestHarness.h"

#include "UAF/AnimNodeCore/IUAFTransitionNode.h"
#include "UAF/AnimNodeCore/UAFAnimNodeReferenceCollector.h"
#include "UAF/AnimNodeCore/UAFAnimNodeUpdate.h"
#include "UAF/AnimNodeCore/UAFTransitionDesc.h"
#include "UAF/AnimNodes/UAFAssetPlayerNode.h"
#include "UAF/AnimNodes/UAFBlendByBoolNode.h"
#include "UAF/AnimNodes/UAFBlendStackNode.h"
#include "UAF/AnimNodes/UAFInstantTransitionDesc.h"
#include "UAF/AnimNodes/UAFNullPoseNode.h"
#include "UAF/AnimNodes/UAFOverrideAssetRequest.h"
#include "UAF/AnimNodes/UAFOverrideAssetSlotNode.h"
#include "UAF/AnimNodes/UAFSimpleTransitionNode.h"

#include <catch2/catch_test_macros.hpp>

namespace UE::UAF::TransitionDescTests
{
	// Examines a transition that a required transition property holds by default
	static void CheckIsDefaultTransition(const TInstancedStruct<FUAFTransitionDesc>& Transition)
	{
		const FUAFSimpleTransitionDesc* SimpleDesc = Transition.GetPtr<FUAFSimpleTransitionDesc>();
		REQUIRE(SimpleDesc != nullptr);
		CHECK_EQUAL(SimpleDesc->Duration.GetConstantValue(), DefaultTransitionDuration);
		CHECK_EQUAL(SimpleDesc->BlendOption.GetConstantValue<EAlphaBlendOption>(), DefaultTransitionBlendOption);
		CHECK_EQUAL(SimpleDesc->PhaseSync.GetConstantValue<EUAFTimedTransitionPhaseSync>(), EUAFTimedTransitionPhaseSync::None);
	}

	// NoClear removes 'None' from the struct picker in the details panel
	static bool IsNoClear(const UScriptStruct* Struct, FName PropertyName)
	{
		const FProperty* Property = Struct->FindPropertyByName(PropertyName);
		REQUIRE(Property != nullptr);
		return Property->HasAnyPropertyFlags(CPF_NoClear);
	}
}

// ---------------------------------------------------------------------------
// Default transition
// ---------------------------------------------------------------------------

TEST_CASE("FUAFTransitionDesc.DefaultIsSimpleTransition", "[UAF][UAFAnimNode][unit][MustPass]")
{
	using namespace UE::UAF;
	using namespace UE::UAF::TransitionDescTests;

	// The default matches Blend Poses by Bool in an Anim Blueprint
	CHECK_EQUAL(DefaultTransitionDuration, 0.1f);
	CHECK_EQUAL(DefaultTransitionBlendOption, UE::Anim::DefaultBlendOption);

	CheckIsDefaultTransition(MakeDefaultTransitionDesc());

	// A Simple Transition that the user selects in the picker is the same as the default transition.
	// Reset to default in the details panel thus gives the same blend as a new selection.
	const FUAFSimpleTransitionDesc PickedDesc;
	CHECK_EQUAL(PickedDesc.Duration.GetConstantValue(), DefaultTransitionDuration);
	CHECK_EQUAL(PickedDesc.BlendOption.GetConstantValue<EAlphaBlendOption>(), DefaultTransitionBlendOption);
}

TEST_CASE("FUAFTransitionDesc.GetDefaultMatchesMakeDefault", "[UAF][UAFAnimNode][unit][MustPass]")
{
	using namespace UE::UAF;

	FUAFAnimNodeReferenceCollector GCReferences;
	FUAFAnimGraphUpdateContext Context(nullptr, nullptr, GCReferences, 0.0f);

	// FUAFBlendStackNode::TransitionTo uses GetDefaultTransitionDesc, and a required property holds a copy
	// from MakeDefaultTransitionDesc. Both must give the same blend.
	const FUAFTransitionDesc& SharedDesc = GetDefaultTransitionDesc();
	const TInstancedStruct<FUAFTransitionDesc> CopiedDesc = MakeDefaultTransitionDesc();
	CHECK_EQUAL(SharedDesc.GetDuration(Context), DefaultTransitionDuration);
	CHECK_EQUAL(CopiedDesc.Get().GetDuration(Context), SharedDesc.GetDuration(Context));

	// Each call gives the same object, and thus the blend stack does not allocate a description
	CHECK(&GetDefaultTransitionDesc() == &SharedDesc);
}

TEST_CASE("FUAFTransitionDesc.RequiredTransitionsForbidNone", "[UAF][UAFAnimNode][unit][MustPass]")
{
	using namespace UE::UAF;
	using namespace UE::UAF::TransitionDescTests;

	CHECK(IsNoClear(FUAFAssetPlayerNodeDesc::StaticStruct(), GET_MEMBER_NAME_CHECKED(FUAFAssetPlayerNodeDesc, Transition)));
	CHECK(IsNoClear(FUAFBlendByBoolNodeDesc::StaticStruct(), GET_MEMBER_NAME_CHECKED(FUAFBlendByBoolNodeDesc, Transition)));
	CHECK(IsNoClear(FUAFOverrideAssetSlotNodeDesc::StaticStruct(), GET_MEMBER_NAME_CHECKED(FUAFOverrideAssetSlotNodeDesc, DefaultBlendIn)));
	CHECK(IsNoClear(FUAFOverrideAssetSlotNodeDesc::StaticStruct(), GET_MEMBER_NAME_CHECKED(FUAFOverrideAssetSlotNodeDesc, DefaultBlendOut)));

	// A property that the user cannot clear must also start with a value
	const FUAFAssetPlayerNodeDesc AssetPlayerDesc;
	CheckIsDefaultTransition(AssetPlayerDesc.Transition);

	const FUAFBlendByBoolNodeDesc BlendByBoolDesc;
	CheckIsDefaultTransition(BlendByBoolDesc.Transition);

	const FUAFOverrideAssetSlotNodeDesc SlotDesc;
	CheckIsDefaultTransition(SlotDesc.DefaultBlendIn);
	CheckIsDefaultTransition(SlotDesc.DefaultBlendOut);
}

TEST_CASE("FUAFTransitionDesc.OverrideTransitionsAllowNone", "[UAF][UAFAnimNode][unit][MustPass]")
{
	using namespace UE::UAF;
	using namespace UE::UAF::TransitionDescTests;

	// An empty override selects the default blend of the node
	CHECK_FALSE(IsNoClear(FUAFOverrideAssetRequest::StaticStruct(), GET_MEMBER_NAME_CHECKED(FUAFOverrideAssetRequest, BlendInOverride)));
	CHECK_FALSE(IsNoClear(FUAFOverrideAssetRequest::StaticStruct(), GET_MEMBER_NAME_CHECKED(FUAFOverrideAssetRequest, BlendOutOverride)));

	const FUAFOverrideAssetRequest Request;
	CHECK_FALSE(Request.BlendInOverride.IsValid());
	CHECK_FALSE(Request.BlendOutOverride.IsValid());
}

// ---------------------------------------------------------------------------
// Instant transition
// ---------------------------------------------------------------------------

TEST_CASE("FUAFInstantTransitionDesc.GivesTheTarget", "[UAF][UAFAnimNode][unit][MustPass]")
{
	using namespace UE::UAF;

	const FUAFInstantTransitionDesc InstantDesc;
	FUAFAnimNodeReferenceCollector GCReferences;

	{
		FUAFAnimGraphUpdateContext Context(nullptr, nullptr, GCReferences, 0.0f);

		// Zero is the length of an instant transition
		CHECK_EQUAL(InstantDesc.GetDuration(Context), 0.0f);

		const FUAFAnimNodePtr Source = MakeAnimNode<FUAFNullPoseNode>(Context);
		const FUAFAnimNodePtr Target = MakeAnimNode<FUAFNullPoseNode>(Context);
		const FUAFAnimNodePtr Result = InstantDesc.CreateInstance(Context, Source, Target);
		CHECK_EQUAL(Result, Target);
	}
}

TEST_CASE("FUAFInstantTransitionDesc.BlendStackSwitchesWithoutBlend", "[UAF][UAFAnimNode][unit][MustPass]")
{
	using namespace UE::UAF;

	const FUAFInstantTransitionDesc InstantDesc;
	FUAFAnimNodeReferenceCollector GCReferences;

	// When you release the last reference to a node, the node goes into a list for destruction. That
	// operation fails an assertion if there is no update context. Therefore keep each node inside a context.
	{
		FUAFAnimGraphUpdateContext Context(nullptr, nullptr, GCReferences, 0.0f);

		const FUAFAnimNodePtr BlendStackPtr = MakeAnimNode<FUAFBlendStackNode>(Context);
		FUAFBlendStackNode* BlendStack = static_cast<FUAFBlendStackNode*>(BlendStackPtr.GetReference());

		const FUAFAnimNodePtr First = MakeAnimNode<FUAFNullPoseNode>(Context);
		BlendStack->TransitionTo(Context, First.GetReference());
		CHECK_EQUAL(BlendStackPtr->GetChildAt(0), First);

		// The instant transition puts the target in the child slot directly
		const FUAFAnimNodePtr Second = MakeAnimNode<FUAFNullPoseNode>(Context);
		BlendStack->TransitionTo(Context, Second.GetReference(), &InstantDesc);
		CHECK_EQUAL(BlendStackPtr->GetChildAt(0), Second);
		CHECK(Cast<IUAFTransitionNode>(BlendStackPtr->GetChildAt(0).GetReference()) == nullptr);

		// Without a transition, the blend stack makes its default blend
		const FUAFAnimNodePtr Third = MakeAnimNode<FUAFNullPoseNode>(Context);
		BlendStack->TransitionTo(Context, Third.GetReference());
		const IUAFTransitionNode* DefaultTransition = Cast<IUAFTransitionNode>(BlendStackPtr->GetChildAt(0).GetReference());
		REQUIRE(DefaultTransition != nullptr);
		CHECK_EQUAL(DefaultTransition->GetSource(), Second);
		CHECK_EQUAL(DefaultTransition->GetTarget(), Third);
	}
}
