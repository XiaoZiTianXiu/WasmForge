// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "TestHarness.h"

#include "UAF/AnimOpCore/UAFAnimOpNotifyEvaluator.h"
#include "UAF/UAFStack.h"

#include <catch2/catch_test_macros.hpp>

namespace UE::UAF::Tests::AnimOpEvaluator
{
	// Adds itself to a counter owned by the test while it is alive.
	struct FLiveInstanceCounter
	{
		explicit FLiveInstanceCounter(int32& InNumAlive)
			: NumAlive(&InNumAlive)
		{
			++*NumAlive;
		}

		FLiveInstanceCounter(FLiveInstanceCounter&& Other)
			: NumAlive(Other.NumAlive)
		{
			++*NumAlive;
		}

		~FLiveInstanceCounter()
		{
			--*NumAlive;
		}

		int32* NumAlive = nullptr;
	};
}

namespace UE::UAF
{
	UE_UAF_REGISTER_STACK_TYPE(Tests::AnimOpEvaluator::FLiveInstanceCounter);
}

using namespace UE::UAF;
using namespace UE::UAF::Tests::AnimOpEvaluator;

TEST_CASE("FUAFAnimOpEvaluator.GetOrCreateStackDestroysEntriesWithEvaluator", "[UAF][UAFAnimNode][unit][MustPass]")
{
	const FName StackName(TEXT("LiveInstanceStack"));
	int32 NumAlive = 0;

	{
		FUAFNotifyEvaluationResult Result;
		FUAFAnimOpNotifyEvaluator Evaluator(nullptr, Result);

		TUAFStack<FLiveInstanceCounter>& Stack = Evaluator.GetOrCreateStack<FLiveInstanceCounter>(StackName);
		Stack.Push(FLiveInstanceCounter(NumAlive));
		Stack.Push(FLiveInstanceCounter(NumAlive));

		CHECK(Stack.Num() == 2);
		CHECK(NumAlive == 2);
	}

	CHECK(NumAlive == 0);
}

TEST_CASE("FUAFAnimOpEvaluator.GetOrCreateStackReturnsExistingStack", "[UAF][UAFAnimNode][unit][MustPass]")
{
	const FName StackName(TEXT("LiveInstanceStack"));
	int32 NumAlive = 0;

	{
		FUAFNotifyEvaluationResult Result;
		FUAFAnimOpNotifyEvaluator Evaluator(nullptr, Result);

		TUAFStack<FLiveInstanceCounter>& CreatedStack = Evaluator.GetOrCreateStack<FLiveInstanceCounter>(StackName);
		CreatedStack.Push(FLiveInstanceCounter(NumAlive));

		TUAFStack<FLiveInstanceCounter>& ExistingStack = Evaluator.GetOrCreateStack<FLiveInstanceCounter>(StackName);
		CHECK(&ExistingStack == &CreatedStack);
		CHECK(Evaluator.FindStack<FLiveInstanceCounter>(StackName) == &CreatedStack);
		CHECK(ExistingStack.GetName() == StackName);
		CHECK(ExistingStack.GetTypeID() == GetStackTypeID<FLiveInstanceCounter>());
		CHECK(ExistingStack.Num() == 1);

		{
			const FLiveInstanceCounter Popped = ExistingStack.Pop();
			CHECK(Popped.NumAlive == &NumAlive);
		}

		CHECK(ExistingStack.IsEmpty());
		CHECK(NumAlive == 0);
	}

	CHECK(NumAlive == 0);
}

TEST_CASE("FUAFAnimOpEvaluator.FindStackReturnsNullForMissingStack", "[UAF][UAFAnimNode][unit][MustPass]")
{
	const FName StackName(TEXT("LiveInstanceStack"));
	const FName MissingStackName(TEXT("MissingStack"));

	FUAFNotifyEvaluationResult Result;
	FUAFAnimOpNotifyEvaluator Evaluator(nullptr, Result);
	const FUAFAnimOpNotifyEvaluator& ConstEvaluator = Evaluator;

	// No stack exists yet
	CHECK(Evaluator.FindStack<FLiveInstanceCounter>(MissingStackName) == nullptr);
	CHECK(ConstEvaluator.FindStack<FLiveInstanceCounter>(MissingStackName) == nullptr);

	// Other stacks exist, but not the one we look for
	TUAFStack<FLiveInstanceCounter>& CreatedStack = Evaluator.GetOrCreateStack<FLiveInstanceCounter>(StackName);
	CHECK(Evaluator.FindStack<FLiveInstanceCounter>(MissingStackName) == nullptr);
	CHECK(ConstEvaluator.FindStack<FLiveInstanceCounter>(MissingStackName) == nullptr);
	CHECK(ConstEvaluator.FindStack<FLiveInstanceCounter>(StackName) == &CreatedStack);
}
