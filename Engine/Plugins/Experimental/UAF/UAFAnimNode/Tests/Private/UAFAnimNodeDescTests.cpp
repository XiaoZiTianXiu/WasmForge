// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "CoreMinimal.h"
#include "TestHarness.h"

#include "UAFAnimNodeDescTestTypes.h"

#include <catch2/catch_test_macros.hpp>

namespace UE::UAF::AnimNodeDescTests
{
	// Returns Desc as a base pointer. The global UObject Cast<To, From>(From*) matches a derived pointer exactly,
	// so it beats the descriptor Cast, which needs a conversion to FUAFAnimNodeDesc*
	FUAFAnimNodeDesc* ToDesc(FUAFAnimNodeDesc& Desc)
	{
		return &Desc;
	}

	// Returns the interface that Desc answers with, so a test can compare it against a query result
	ITestDescInterface* AsInterface(FUAFAnimNodeDesc& Desc)
	{
		FUAFAnimNodeDescVisitorStack VisitorStack;
		return static_cast<ITestDescInterface*>(Desc.GetInterface(ITestDescInterface::InterfaceId, VisitorStack));
	}

	// Makes a modifier that wraps a descriptor with the test interface
	FUAFModifierAnimNodeDesc MakeModifierOverInterface(int32 Tag)
	{
		FUAFModifierAnimNodeDesc Modifier;
		Modifier.Input.InitializeAs<FUAFTestInterfaceDesc>();
		Modifier.Input.GetMutable<FUAFTestInterfaceDesc>().Tag = Tag;
		return Modifier;
	}
}

//////////////////////////////////////////////////////////////////////////
// Cast / CastChecked

TEST_CASE("FUAFAnimNodeDesc.Cast.AsksTheDescriptorAlone", "[UAF][UAFAnimNode][unit][MustPass]")
{
	using namespace UE::UAF;
	using namespace UE::UAF::AnimNodeDescTests;

	SECTION("A descriptor that implements the interface")
	{
		FUAFTestInterfaceDesc Implementer;
		Implementer.Tag = 1;

		ITestDescInterface* Direct = Cast<ITestDescInterface>(ToDesc(Implementer));
		REQUIRE(Direct != nullptr);
		CHECK(Direct == static_cast<ITestDescInterface*>(&Implementer));

		const FUAFAnimNodeDesc* ConstDesc = &Implementer;
		const ITestDescInterface* ConstDirect = Cast<ITestDescInterface>(ConstDesc);
		CHECK(ConstDirect == Direct);
	}

	SECTION("A descriptor that implements nothing")
	{
		FUAFAnimNodeDesc Plain;
		CHECK(Cast<ITestDescInterface>(ToDesc(Plain)) == nullptr);
	}

	SECTION("A null descriptor")
	{
		CHECK(Cast<ITestDescInterface>(static_cast<FUAFAnimNodeDesc*>(nullptr)) == nullptr);
		CHECK(Cast<ITestDescInterface>(static_cast<const FUAFAnimNodeDesc*>(nullptr)) == nullptr);
	}

	SECTION("A modifier does not report the interface of the descriptor it wraps")
	{
		// A modifier implements nothing itself, so Cast must not report the interface of its input
		FUAFModifierAnimNodeDesc Modifier = MakeModifierOverInterface(1);
		CHECK(Cast<ITestDescInterface>(ToDesc(Modifier)) == nullptr);
	}

	SECTION("A FUAFAnimNodeDescEx wrapper does not report the interface of the node it holds")
	{
		FUAFTestInterfaceDesc Base;
		Base.Tag = 1;

		FUAFTestDescExWrapperDesc Wrapper;
		Wrapper.Input.Build(TInstancedStruct<FUAFAnimNodeDesc>::Make<FUAFTestInterfaceDesc>(Base), {});
		REQUIRE(Wrapper.Input.IsValid());

		CHECK(Cast<ITestDescInterface>(ToDesc(Wrapper)) == nullptr);
	}
}

TEST_CASE("FUAFAnimNodeDesc.CastChecked", "[UAF][UAFAnimNode][unit][MustPass]")
{
	using namespace UE::UAF;
	using namespace UE::UAF::AnimNodeDescTests;

	FUAFTestInterfaceDesc Implementer;
	Implementer.Tag = 1;

	ITestDescInterface* Direct = CastChecked<ITestDescInterface>(ToDesc(Implementer));
	CHECK(Direct == static_cast<ITestDescInterface*>(&Implementer));

	const FUAFAnimNodeDesc* ConstDesc = &Implementer;
	CHECK(CastChecked<ITestDescInterface>(ConstDesc) == Direct);

	// A null descriptor returns null rather than asserting
	CHECK(CastChecked<ITestDescInterface>(static_cast<FUAFAnimNodeDesc*>(nullptr)) == nullptr);
}

//////////////////////////////////////////////////////////////////////////
// FindInterface

TEST_CASE("FUAFAnimNodeDesc.FindInterface.ReachesWrappedDescriptors", "[UAF][UAFAnimNode][unit][MustPass]")
{
	using namespace UE::UAF;
	using namespace UE::UAF::AnimNodeDescTests;

	SECTION("A descriptor answers for itself")
	{
		FUAFTestInterfaceDesc Implementer;
		Implementer.Tag = 1;

		CHECK(Implementer.FindInterface<ITestDescInterface>() == static_cast<ITestDescInterface*>(&Implementer));
	}

	SECTION("A descriptor that implements nothing and wraps nothing")
	{
		FUAFAnimNodeDesc Plain;
		CHECK(Plain.FindInterface<ITestDescInterface>() == nullptr);
	}

	SECTION("A modifier reaches the descriptor it wraps")
	{
		FUAFModifierAnimNodeDesc Modifier = MakeModifierOverInterface(2);

		ITestDescInterface* Found = Modifier.FindInterface<ITestDescInterface>();
		REQUIRE(Found != nullptr);
		CHECK(Found->GetTag() == 2);

		// The answer points into the modifier's own input, so a caller that writes back reaches the right descriptor
		CHECK(Found == AsInterface(Modifier.Input.GetMutable()));

		const FUAFModifierAnimNodeDesc& ConstModifier = Modifier;
		CHECK(ConstModifier.FindInterface<ITestDescInterface>() == Found);
	}

	SECTION("Nested modifiers reach the innermost descriptor")
	{
		FUAFModifierAnimNodeDesc Outer;
		Outer.Input.InitializeAs<FUAFModifierAnimNodeDesc>(MakeModifierOverInterface(3));

		ITestDescInterface* Found = Outer.FindInterface<ITestDescInterface>();
		REQUIRE(Found != nullptr);
		CHECK(Found->GetTag() == 3);
		CHECK(Cast<ITestDescInterface>(ToDesc(Outer)) == nullptr);
	}

	SECTION("A modifier with no input")
	{
		FUAFModifierAnimNodeDesc Modifier;
		CHECK(Modifier.FindInterface<ITestDescInterface>() == nullptr);
	}

	SECTION("A modifier over a descriptor that implements nothing")
	{
		FUAFModifierAnimNodeDesc Modifier;
		Modifier.Input.InitializeAs<FUAFAnimNodeDesc>();
		CHECK(Modifier.FindInterface<ITestDescInterface>() == nullptr);
	}
}

TEST_CASE("FUAFAnimNodeDesc.FindInterface.OuterDescriptorAnswersFirst", "[UAF][UAFAnimNode][unit][MustPass]")
{
	using namespace UE::UAF;
	using namespace UE::UAF::AnimNodeDescTests;

	FUAFTestInterfaceModifierDesc Modifier;
	Modifier.Tag = 1;
	Modifier.Input.InitializeAs<FUAFTestInterfaceDesc>();
	Modifier.Input.GetMutable<FUAFTestInterfaceDesc>().Tag = 2;

	// When both implement the interface, the search stops at the modifier
	ITestDescInterface* Found = Modifier.FindInterface<ITestDescInterface>();
	REQUIRE(Found != nullptr);
	CHECK(Found->GetTag() == 1);

	// Cast agrees, as the modifier implements the interface itself
	ITestDescInterface* Direct = Cast<ITestDescInterface>(ToDesc(Modifier));
	REQUIRE(Direct != nullptr);
	CHECK(Direct->GetTag() == 1);
}

TEST_CASE("FUAFAnimNodeDesc.FindInterface.OuterDescExWrapperAnswersFirst", "[UAF][UAFAnimNode][unit][MustPass]")
{
	using namespace UE::UAF;
	using namespace UE::UAF::AnimNodeDescTests;

	FUAFTestInterfaceDesc Base;
	Base.Tag = 2;

	FUAFTestInterfaceDescExWrapperDesc Wrapper;
	Wrapper.Tag = 1;
	Wrapper.Input.Build(TInstancedStruct<FUAFAnimNodeDesc>::Make<FUAFTestInterfaceDesc>(Base), {});
	REQUIRE(Wrapper.Input.IsValid());

	// When both implement the interface, the search stops at the wrapper
	ITestDescInterface* Found = Wrapper.FindInterface<ITestDescInterface>();
	REQUIRE(Found != nullptr);
	CHECK(Found->GetTag() == 1);

	ITestDescInterface* Direct = Cast<ITestDescInterface>(ToDesc(Wrapper));
	REQUIRE(Direct != nullptr);
	CHECK(Direct->GetTag() == 1);

	// The wrapped node still answers for itself when asked through the FUAFAnimNodeDescEx
	ITestDescInterface* Inner = Wrapper.Input.FindInterface<ITestDescInterface>();
	REQUIRE(Inner != nullptr);
	CHECK(Inner->GetTag() == 2);
}

//////////////////////////////////////////////////////////////////////////
// FUAFAnimNodeDescEx

TEST_CASE("FUAFAnimNodeDescEx.AddToVisitorStack", "[UAF][UAFAnimNode][unit][MustPass]")
{
	using namespace UE::UAF;
	using namespace UE::UAF::AnimNodeDescTests;

	SECTION("An empty FUAFAnimNodeDescEx adds nothing")
	{
		FUAFAnimNodeDescEx Empty;
		REQUIRE_FALSE(Empty.IsValid());

		FUAFAnimNodeDescVisitorStack VisitorStack;
		Empty.AddToVisitorStack(VisitorStack);
		CHECK(VisitorStack.IsEmpty());

		CHECK(Empty.FindInterface<ITestDescInterface>() == nullptr);

		FUAFTestDescExWrapperDesc Wrapper;
		CHECK(Wrapper.FindInterface<ITestDescInterface>() == nullptr);
	}

	SECTION("A FUAFAnimNodeDescEx adds the node it generated")
	{
		FUAFTestInterfaceDesc Base;
		Base.Tag = 4;

		FUAFAnimNodeDescEx Input = FUAFAnimNodeDescEx::Make(
			TInstancedStruct<FUAFAnimNodeDesc>::Make<FUAFTestInterfaceDesc>(Base),
			{ TInstancedStruct<FUAFModifierAnimNodeDesc>::Make<FUAFModifierAnimNodeDesc>() });
		REQUIRE(Input.IsValid());

		FUAFAnimNodeDescVisitorStack VisitorStack;
		Input.AddToVisitorStack(VisitorStack);
		REQUIRE(VisitorStack.Num() == 1);

		// The generated node is the modifier, which wraps the base
		const FUAFAnimNodeDesc* Generated = Input.Get().GetPtr();
		CHECK(VisitorStack[0] == Generated);
		CHECK(Cast<ITestDescInterface>(Generated) == nullptr);

		ITestDescInterface* Found = Input.FindInterface<ITestDescInterface>();
		REQUIRE(Found != nullptr);
		CHECK(Found->GetTag() == 4);

		const FUAFAnimNodeDescEx& ConstInput = Input;
		CHECK(ConstInput.FindInterface<ITestDescInterface>() == Found);
	}

	SECTION("A descriptor that holds a FUAFAnimNodeDescEx reaches through it")
	{
		FUAFTestInterfaceDesc Base;
		Base.Tag = 5;

		FUAFTestDescExWrapperDesc Wrapper;
		Wrapper.Input.Build(
			TInstancedStruct<FUAFAnimNodeDesc>::Make<FUAFTestInterfaceDesc>(Base),
			{ TInstancedStruct<FUAFModifierAnimNodeDesc>::Make<FUAFModifierAnimNodeDesc>() });
		REQUIRE(Wrapper.Input.IsValid());

		ITestDescInterface* Found = Wrapper.FindInterface<ITestDescInterface>();
		REQUIRE(Found != nullptr);
		CHECK(Found->GetTag() == 5);
		CHECK(Found == Wrapper.Input.FindInterface<ITestDescInterface>());
	}
}
