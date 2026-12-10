// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "CoreMinimal.h"
#include "TestHarness.h"

#include "UAF/UAFStack.h"

#include <catch2/catch_test_macros.hpp>
#include <type_traits>

namespace UE::UAF
{
	// Register int32 for basic stack operation tests
	UE_UAF_REGISTER_STACK_TYPE(int32);

	// A minimal struct to verify that non-trivially-movable types are handled correctly.
	// Each instance carries a Value so tests can assert correct LIFO ordering.
	struct FUAFStackTestValue
	{
		int32 Value = 0;
	};
	UE_UAF_REGISTER_STACK_TYPE(FUAFStackTestValue);
}

// ---------------------------------------------------------------------------
// FUAFStackName
// ---------------------------------------------------------------------------

TEST_CASE("FUAFStackName.GetName", "[UAF][UAFAnimNode][unit][MustPass]")
{
	using namespace UE::UAF;

	const FName TestName(TEXT("MyStack"));
	const FUAFStackName StackName(TestName);

	CHECK_EQUAL(StackName.GetName(), TestName);
}

TEST_CASE("FUAFStackName.GetNameHash", "[UAF][UAFAnimNode][unit][MustPass]")
{
	using namespace UE::UAF;

	const FName TestName(TEXT("MyStack"));
	const FUAFStackName StackName(TestName);

	CHECK_EQUAL(StackName.GetNameHash(), GetTypeHash(TestName));
}

// ---------------------------------------------------------------------------
// TUAFStack -- construction
// ---------------------------------------------------------------------------

TEST_CASE("TUAFStack.Construction", "[UAF][UAFAnimNode][unit][MustPass]")
{
	using namespace UE::UAF;

	const FName StackName(TEXT("IntStack"));
	TUAFStack<int32> Stack(StackName);

	CHECK_EQUAL(Stack.GetName(), StackName);
	CHECK_EQUAL(Stack.Num(), 0);
	CHECK(Stack.IsEmpty());
}

TEST_CASE("TUAFStack.GetTypeID", "[UAF][UAFAnimNode][unit][MustPass]")
{
	using namespace UE::UAF;

	TUAFStack<int32> IntStack(FName(TEXT("IntStack")));
	TUAFStack<FUAFStackTestValue> StructStack(FName(TEXT("StructStack")));

	CHECK_EQUAL(IntStack.GetTypeID(), GetStackTypeID<int32>());
	CHECK_EQUAL(StructStack.GetTypeID(), GetStackTypeID<FUAFStackTestValue>());

	// Two stacks of different types must have distinct type IDs
	CHECK_NOT_EQUAL(IntStack.GetTypeID(), StructStack.GetTypeID());
}

TEST_CASE("TUAFStack.IsNotCopyableOrMovable", "[UAF][UAFAnimNode][unit][MustPass]")
{
	using namespace UE::UAF;

	// A stack owns its entries through raw pointers, so a copied or moved stack would free them twice.
	STATIC_REQUIRE(!std::is_copy_constructible_v<TUAFStack<int32>>);
	STATIC_REQUIRE(!std::is_copy_assignable_v<TUAFStack<int32>>);
	STATIC_REQUIRE(!std::is_move_constructible_v<TUAFStack<int32>>);
	STATIC_REQUIRE(!std::is_move_assignable_v<TUAFStack<int32>>);

	// Copying or moving into the base type would slice a typed stack.
	STATIC_REQUIRE(!std::is_copy_constructible_v<FUAFStack>);
	STATIC_REQUIRE(!std::is_copy_assignable_v<FUAFStack>);
	STATIC_REQUIRE(!std::is_move_constructible_v<FUAFStack>);
	STATIC_REQUIRE(!std::is_move_assignable_v<FUAFStack>);
}

// ---------------------------------------------------------------------------
// TUAFStack -- Push / Pop
// ---------------------------------------------------------------------------

TEST_CASE("TUAFStack.PushUpdatesState", "[UAF][UAFAnimNode][unit][MustPass]")
{
	using namespace UE::UAF;

	TUAFStack<int32> Stack(FName(TEXT("IntStack")));

	Stack.Push(10);

	CHECK_EQUAL(Stack.Num(), 1);
	CHECK(!Stack.IsEmpty());
}

TEST_CASE("TUAFStack.PopReturnsValue", "[UAF][UAFAnimNode][unit][MustPass]")
{
	using namespace UE::UAF;

	TUAFStack<int32> Stack(FName(TEXT("IntStack")));
	Stack.Push(42);

	const int32 Result = Stack.Pop();

	CHECK_EQUAL(Result, 42);
	CHECK_EQUAL(Stack.Num(), 0);
	CHECK(Stack.IsEmpty());
}

TEST_CASE("TUAFStack.PopIsLIFO", "[UAF][UAFAnimNode][unit][MustPass]")
{
	using namespace UE::UAF;

	TUAFStack<int32> Stack(FName(TEXT("IntStack")));
	Stack.Push(1);
	Stack.Push(2);
	Stack.Push(3);

	CHECK_EQUAL(Stack.Num(), 3);
	CHECK_EQUAL(Stack.Pop(), 3);
	CHECK_EQUAL(Stack.Pop(), 2);
	CHECK_EQUAL(Stack.Pop(), 1);
	CHECK(Stack.IsEmpty());
}

// ---------------------------------------------------------------------------
// TUAFStack -- Peek
// ---------------------------------------------------------------------------

TEST_CASE("TUAFStack.PeekReturnsTop", "[UAF][UAFAnimNode][unit][MustPass]")
{
	using namespace UE::UAF;

	TUAFStack<int32> Stack(FName(TEXT("IntStack")));
	Stack.Push(100);

	const int32* TopValue = Stack.Peek();

	REQUIRE(TopValue != nullptr);
	CHECK_EQUAL(*TopValue, 100);
}

TEST_CASE("TUAFStack.PeekWithOffset", "[UAF][UAFAnimNode][unit][MustPass]")
{
	using namespace UE::UAF;

	TUAFStack<int32> Stack(FName(TEXT("IntStack")));
	Stack.Push(1);
	Stack.Push(2);
	Stack.Push(3);

	// Peek(0) = top (3), Peek(1) = second (2), Peek(2) = third (1)
	CHECK_EQUAL(*Stack.Peek(0), 3);
	CHECK_EQUAL(*Stack.Peek(1), 2);
	CHECK_EQUAL(*Stack.Peek(2), 1);
}

TEST_CASE("TUAFStack.PeekDoesNotModifyStack", "[UAF][UAFAnimNode][unit][MustPass]")
{
	using namespace UE::UAF;

	TUAFStack<int32> Stack(FName(TEXT("IntStack")));
	Stack.Push(99);

	(void)Stack.Peek();

	CHECK_EQUAL(Stack.Num(), 1);
	CHECK_EQUAL(*Stack.Peek(), 99);
}

// ---------------------------------------------------------------------------
// TUAFStack -- PeekMutable
// ---------------------------------------------------------------------------

TEST_CASE("TUAFStack.PeekMutableAllowsMutation", "[UAF][UAFAnimNode][unit][MustPass]")
{
	using namespace UE::UAF;

	TUAFStack<int32> Stack(FName(TEXT("IntStack")));
	Stack.Push(10);

	int32* TopValue = Stack.PeekMutable();
	REQUIRE(TopValue != nullptr);
	*TopValue = 99;

	CHECK_EQUAL(*Stack.Peek(), 99);
}

TEST_CASE("TUAFStack.PeekMutableWithOffset", "[UAF][UAFAnimNode][unit][MustPass]")
{
	using namespace UE::UAF;

	TUAFStack<int32> Stack(FName(TEXT("IntStack")));
	Stack.Push(1);
	Stack.Push(2);

	// Mutate the second element from the top (offset 1)
	int32* SecondValue = Stack.PeekMutable(1);
	REQUIRE(SecondValue != nullptr);
	*SecondValue = 100;

	CHECK_EQUAL(*Stack.Peek(0), 2);   // top unchanged
	CHECK_EQUAL(*Stack.Peek(1), 100); // second element was mutated
}

// ---------------------------------------------------------------------------
// TUAFStack -- non-trivial struct type
// ---------------------------------------------------------------------------

TEST_CASE("TUAFStack.StructPushPop", "[UAF][UAFAnimNode][unit][MustPass]")
{
	using namespace UE::UAF;

	TUAFStack<FUAFStackTestValue> Stack(FName(TEXT("StructStack")));

	FUAFStackTestValue PushedValue;
	PushedValue.Value = 42;
	Stack.Push(MoveTemp(PushedValue));

	CHECK_EQUAL(Stack.Num(), 1);

	const FUAFStackTestValue Result = Stack.Pop();

	CHECK_EQUAL(Result.Value, 42);
	CHECK(Stack.IsEmpty());
}

TEST_CASE("TUAFStack.StructPeekIsLIFO", "[UAF][UAFAnimNode][unit][MustPass]")
{
	using namespace UE::UAF;

	TUAFStack<FUAFStackTestValue> Stack(FName(TEXT("StructStack")));

	FUAFStackTestValue FirstValue;
	FirstValue.Value = 1;

	FUAFStackTestValue SecondValue;
	SecondValue.Value = 2;

	Stack.Push(MoveTemp(FirstValue));
	Stack.Push(MoveTemp(SecondValue));

	const FUAFStackTestValue* Top = Stack.Peek(0);
	const FUAFStackTestValue* Bottom = Stack.Peek(1);

	REQUIRE(Top != nullptr);
	REQUIRE(Bottom != nullptr);

	CHECK_EQUAL(Top->Value, 2);
	CHECK_EQUAL(Bottom->Value, 1);
}
