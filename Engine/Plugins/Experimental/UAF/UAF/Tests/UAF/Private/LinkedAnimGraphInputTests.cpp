// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

// Tests for the input properties that FAnimNode_CustomProperty copies into a linked anim graph instance (UE-402918).
//
// A linked anim graph node pairs the outer instance's pin properties with same-named properties on the linked
// instance class. Their types only agree for the class the pins were compiled against, but the node can switch to
// another class at runtime. The pairing used to check the types in editor builds only, so other builds copied
// between mismatched properties, writing the wrong number of bytes.
//
// These are low level tests because they must run without WITH_EDITOR to catch that. Editor builds always had the
// check. The anim instance classes are native, so no anim blueprint has to be compiled.

#include "CoreMinimal.h"
#include "TestHarness.h"

#include "Animation/AnimNode_LinkedAnimGraph.h"
#include "Components/SkeletalMeshComponent.h"
#include "LinkedAnimGraphInputTestAnimInstances.h"
#include "UObject/Package.h"
#include "UObject/StrongObjectPtr.h"

#include <catch2/catch_test_macros.hpp>

namespace UE::UAF::LinkedAnimGraphInputTests
{
	// Maps the outer's Weight pin to the linked instance's Weight, as the compiler would, and re-exports the protected
	// members that the owning anim instance normally drives.
	struct FTestLinkedAnimGraphNode : public FAnimNode_LinkedAnimGraph
	{
		FTestLinkedAnimGraphNode()
		{
			SourcePropertyNames.Add(GET_MEMBER_NAME_CHECKED(ULinkedAnimGraphInputTestOuterAnimInstance, Weight));
			DestPropertyNames.Add(GET_MEMBER_NAME_CHECKED(ULinkedAnimGraphInputTestFloatAnimInstance, Weight));
		}

		using FAnimNode_LinkedAnimGraph::InitializeProperties;
		using FAnimNode_LinkedAnimGraph::PropagateInputProperties;
		using FAnimNode_LinkedAnimGraph::SourceProperties;
		using FAnimNode_LinkedAnimGraph::DestProperties;
	};

	template<typename AnimInstanceType>
	TStrongObjectPtr<AnimInstanceType> NewAnimInstance(USkeletalMeshComponent* Component)
	{
		// UAnimInstance is Within=SkeletalMeshComponent, so the component must be the outer
		return TStrongObjectPtr<AnimInstanceType>(NewObject<AnimInstanceType>(Component, NAME_None, RF_Transient));
	}
}

TEST_CASE("UAF.LinkedAnimGraphInputs.SwitchedInstanceClassWithMismatchedTypeIsNotCopied", "[UAF][unit][MustPass]")
{
	using namespace UE::UAF::LinkedAnimGraphInputTests;

	// The component is only the outer of the anim instances, so it stays unregistered
	TStrongObjectPtr<USkeletalMeshComponent> Component(NewObject<USkeletalMeshComponent>(GetTransientPackage(), NAME_None, RF_Transient));
	TStrongObjectPtr<ULinkedAnimGraphInputTestOuterAnimInstance> OuterInstance = NewAnimInstance<ULinkedAnimGraphInputTestOuterAnimInstance>(Component.Get());
	TStrongObjectPtr<ULinkedAnimGraphInputTestFloatAnimInstance> FloatInstance = NewAnimInstance<ULinkedAnimGraphInputTestFloatAnimInstance>(Component.Get());
	TStrongObjectPtr<ULinkedAnimGraphInputTestIntAnimInstance> IntInstance = NewAnimInstance<ULinkedAnimGraphInputTestIntAnimInstance>(Component.Get());

	OuterInstance->Weight = 1.5f;

	FTestLinkedAnimGraphNode Node;

	// The class the pin was compiled against receives the input, which proves that the node is set up to copy it
	Node.InitializeProperties(OuterInstance.Get(), ULinkedAnimGraphInputTestFloatAnimInstance::StaticClass());
	Node.SetTargetInstance(FloatInstance.Get());
	Node.PropagateInputProperties(OuterInstance.Get());
	CHECK(FloatInstance->Weight == 1.5f);

	// After switching to a class whose Weight has another type, the input must be dropped rather than copied.
	// Without the type check, the float's bits land in the int.
	Node.InitializeProperties(OuterInstance.Get(), ULinkedAnimGraphInputTestIntAnimInstance::StaticClass());
	CHECK(Node.SourceProperties.Num() == Node.DestProperties.Num());
	CHECK_FALSE(Node.DestProperties.Contains(ULinkedAnimGraphInputTestIntAnimInstance::StaticClass()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(ULinkedAnimGraphInputTestIntAnimInstance, Weight))));

	Node.SetTargetInstance(IntInstance.Get());
	Node.PropagateInputProperties(OuterInstance.Get());
	CHECK(IntInstance->Weight == 0);
}
