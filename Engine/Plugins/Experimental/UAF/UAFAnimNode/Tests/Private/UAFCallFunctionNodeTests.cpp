// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "CoreMinimal.h"
#include "TestHarness.h"

#include "BindableValue/UAFBindableTypes.h"
#include "BindableValue/UAFPropertyBinding.h"
#include "RigVMCore/RigVMGraphFunctionDefinition.h"
#include "UAFAnimNodeTests.h"
#include "UAFAssetInstance.h"
#include "UAFCallFunctionNodeTestTypes.h"
#include "UAF/AnimNodeCore/UAFAnimNodeReferenceCollector.h"
#include "UAF/AnimNodeCore/UAFAnimNodeUpdate.h"
#include "UAF/AnimNodes/UAFCallFunctionNode.h"
#include "UObject/Package.h"

#include <catch2/catch_test_macros.hpp>

namespace UE::UAF::CallFunctionNodeTests
{
	// Leaf node that records its own updates, so a test can see where the call sits relative to the input
	class FTestLeafNode : public FUAFAnimNode
	{
	public:
		FTestLeafNode(FUAFAnimGraphUpdateContext& Context, FCallTrace& InTrace)
			: FUAFAnimNode(Context)
			, Trace(&InTrace)
		{
			InitializeAs<FTestLeafNode>(Context);

			// A leaf must produce an output
			SetPostAnimOp(&PostOp);
		}

	protected:
		virtual void PreUpdate(FUAFAnimGraphUpdateContext& Context) override
		{
			Trace->Events.Add(TEXT("ChildPre"));
		}

		virtual void PostUpdate(FUAFAnimGraphUpdateContext& Context) override
		{
			Trace->Events.Add(TEXT("ChildPost"));
		}

	private:
		Tests::FUAFDummyPostAnimOp PostOp;
		FCallTrace* Trace = nullptr;
	};

	// Builds a function reference that is not None, without needing a real RigVM asset
	static FAnimNextFunctionReference MakeTestFunctionReference(const TCHAR* InName)
	{
		FRigVMGraphFunctionHeader Header;
		Header.Name = InName;
		Header.LibraryPointer = FRigVMGraphFunctionIdentifier(FSoftObjectPath(), FString(), FGuid::NewGuid());

		return FAnimNextFunctionReference::FromHeader(Header, nullptr);
	}

	// An argument holding InBindable for the input called InName
	template<typename BindableType>
	static FUAFFunctionArgument MakeArgument(FName InName, const BindableType& InBindable)
	{
		return FUAFFunctionArgument(InName, TInstancedStruct<FBindableValueBase>::Make<BindableType>(InBindable));
	}

	// A function binding to InReference, passing InArguments
	static FUAFPropertyBinding MakeFunctionBinding(const FAnimNextFunctionReference& InReference, TArray<FUAFFunctionArgument> InArguments = {})
	{
		FUAFPropertyBinding Binding;
		Binding.SourceType = EUAFBindingSourceType::Function;
		Binding.FunctionCall = FUAFFunctionCall(InReference, MoveTemp(InArguments));
		return Binding;
	}

	// A bindable bound to a call of InReference whose argument is bound the same way, NumLevels deep
	// The innermost call passes no arguments
	static FBindableInt32 MakeNestedArgument(const FAnimNextFunctionReference& InReference, int32 NumLevels)
	{
		FBindableInt32 Argument(-1);
		Argument.SetBinding(MakeFunctionBinding(InReference));
		for (int32 Level = 1; Level < NumLevels; ++Level)
		{
			FBindableInt32 Outer(-1);
			Outer.SetBinding(MakeFunctionBinding(InReference, { MakeArgument("Count", Argument) }));
			Argument = MoveTemp(Outer);
		}
		return Argument;
	}

	// Owns the graph built from the call function descriptor, plus the asset instance that hosts
	// the recording script component. Anim nodes must be created and destroyed inside a live
	// update context, so every step below opens its own scope.
	struct FTestGraph
	{
		FCallTrace Trace;

		// Hosts above the graph's own instance, ordered from nearest to furthest.
		// Declared before Instance so that it outlives Instance.
		TArray<TSharedPtr<FUAFAssetInstance>> Hosts;

		FUAFAssetInstance Instance;
		FUAFAnimNodeReferenceCollector GCReferences;
		FUAFCallFunctionNodeDesc Desc;
		FUAFAnimNodePtr Root;

		~FTestGraph()
		{
			// Guards against a test that returns early: releasing the last reference outside a
			// live update context asserts.
			if (Root.IsValid())
			{
				Destroy();
			}
		}

		// Adds the recording script component to the asset instance. Call before Build.
		void AddScriptComponent()
		{
			AddScriptComponentTo(Instance, Trace);
		}

		// Adds a recording script component to the supplied instance, feeding the supplied trace
		static void AddScriptComponentTo(FUAFAssetInstance& InInstance, FCallTrace& InTrace)
		{
			InInstance.GetOrAddComponent<FUAFCallFunctionTestScriptComponent>().Trace = &InTrace;
		}

		// Adds one host above the chain and returns it. The first call becomes the direct host of
		// the graph's own instance; each later call becomes the host of the one before it, so the
		// last call is the root of the chain.
		FUAFAssetInstance& AddHost()
		{
			TSharedPtr<FUAFAssetInstance> NewHost = MakeShared<FUAFAssetInstance>();

			Tests::FUAFAnimNodeTestFixture::SetHost(Hosts.IsEmpty() ? Instance : *Hosts.Last(), NewHost.Get());

			Hosts.Add(NewHost);
			return *NewHost;
		}

		// Builds the graph through the descriptor, the way the runtime does, with nothing
		// describing the node's input
		void BuildWithoutInput()
		{
			FUAFAnimGraphUpdateContext Context(nullptr, &Instance, GCReferences, 0.0f);
			Root = Desc.CreateInstance(Context);
		}

		// Builds the graph with a recording leaf attached as the node's input
		void Build()
		{
			Desc.Input.InitializeAs<FUAFCallFunctionTestLeafDesc>().Trace = &Trace;
			BuildWithoutInput();
		}

		void Update()
		{
			FUAFAnimGraphUpdateContext Context(nullptr, &Instance, GCReferences, 0.033f);
			UpdateGraph(Context, *Root);
		}

		void Destroy()
		{
			FUAFAnimGraphUpdateContext Context(nullptr, &Instance, GCReferences, 0.0f);
			Root = nullptr;
		}

		// The number of dispatches the script component has recorded
		int32 NumCalls() const
		{
			return Trace.DispatchedFunctions.Num();
		}
	};
}

UE::UAF::FUAFAnimNodePtr FUAFCallFunctionTestLeafDesc::CreateInstance(UE::UAF::FUAFAnimGraphUpdateContext& Context) const
{
	using namespace UE::UAF;
	using namespace UE::UAF::CallFunctionNodeTests;

	return MakeAnimNode<FTestLeafNode>(Context, *Trace);
}

TEST_CASE("FUAFCallFunctionNode.OnCreateCallsOnce", "[UAF][UAFAnimNode][unit][MustPass]")
{
	using namespace UE::UAF;
	using namespace UE::UAF::CallFunctionNodeTests;

	FTestGraph Graph;
	Graph.AddScriptComponent();
	Graph.Desc.CallSite = EUAFCallFunctionSite::OnCreate;
	Graph.Desc.FunctionCall = FUAFFunctionCall(MakeTestFunctionReference(TEXT("TestFunction")));

	Graph.Build();
	Graph.Update();
	Graph.Update();

	// The call site fires once per node instance, no matter how many updates run
	CHECK_EQUAL(Graph.NumCalls(), 1);

	REQUIRE(Graph.Trace.Events.Num() == 5);
	CHECK(Graph.Trace.Events[0] == TEXT("Call"));
	CHECK(Graph.Trace.Events[1] == TEXT("ChildPre"));
	CHECK(Graph.Trace.Events[2] == TEXT("ChildPost"));
	CHECK(Graph.Trace.Events[3] == TEXT("ChildPre"));
	CHECK(Graph.Trace.Events[4] == TEXT("ChildPost"));

	Graph.Destroy();
}

TEST_CASE("FUAFCallFunctionNode.PreUpdateCallsBeforeInput", "[UAF][UAFAnimNode][unit][MustPass]")
{
	using namespace UE::UAF;
	using namespace UE::UAF::CallFunctionNodeTests;

	FTestGraph Graph;
	Graph.AddScriptComponent();
	Graph.Desc.CallSite = EUAFCallFunctionSite::PreUpdate;
	Graph.Desc.FunctionCall = FUAFFunctionCall(MakeTestFunctionReference(TEXT("TestFunction")));

	Graph.Build();
	Graph.Update();
	Graph.Update();

	CHECK_EQUAL(Graph.NumCalls(), 2);

	REQUIRE(Graph.Trace.Events.Num() == 6);
	CHECK(Graph.Trace.Events[0] == TEXT("Call"));
	CHECK(Graph.Trace.Events[1] == TEXT("ChildPre"));
	CHECK(Graph.Trace.Events[2] == TEXT("ChildPost"));
	CHECK(Graph.Trace.Events[3] == TEXT("Call"));
	CHECK(Graph.Trace.Events[4] == TEXT("ChildPre"));
	CHECK(Graph.Trace.Events[5] == TEXT("ChildPost"));

	Graph.Destroy();
}

TEST_CASE("FUAFCallFunctionNode.PostUpdateCallsAfterInput", "[UAF][UAFAnimNode][unit][MustPass]")
{
	using namespace UE::UAF;
	using namespace UE::UAF::CallFunctionNodeTests;

	FTestGraph Graph;
	Graph.AddScriptComponent();
	Graph.Desc.CallSite = EUAFCallFunctionSite::PostUpdate;
	Graph.Desc.FunctionCall = FUAFFunctionCall(MakeTestFunctionReference(TEXT("TestFunction")));

	Graph.Build();
	Graph.Update();
	Graph.Update();

	CHECK_EQUAL(Graph.NumCalls(), 2);

	REQUIRE(Graph.Trace.Events.Num() == 6);
	CHECK(Graph.Trace.Events[0] == TEXT("ChildPre"));
	CHECK(Graph.Trace.Events[1] == TEXT("ChildPost"));
	CHECK(Graph.Trace.Events[2] == TEXT("Call"));
	CHECK(Graph.Trace.Events[3] == TEXT("ChildPre"));
	CHECK(Graph.Trace.Events[4] == TEXT("ChildPost"));
	CHECK(Graph.Trace.Events[5] == TEXT("Call"));

	Graph.Destroy();
}

TEST_CASE("FUAFCallFunctionNode.DispatchesTheConfiguredFunction", "[UAF][UAFAnimNode][unit][MustPass]")
{
	using namespace UE::UAF;
	using namespace UE::UAF::CallFunctionNodeTests;

	const FAnimNextFunctionReference Reference = MakeTestFunctionReference(TEXT("MyFunction"));

	FTestGraph Graph;
	Graph.AddScriptComponent();
	Graph.Desc.CallSite = EUAFCallFunctionSite::OnCreate;
	Graph.Desc.FunctionCall = FUAFFunctionCall(Reference);

	Graph.Build();
	Graph.Update();

	REQUIRE(Graph.Trace.DispatchedFunctions.Num() == 1);
	CHECK(Graph.Trace.DispatchedFunctions[0] == Reference.GetDebugName());

	Graph.Destroy();
}

TEST_CASE("FUAFCallFunctionNode.PassesItsArguments", "[UAF][UAFAnimNode][unit][MustPass]")
{
	using namespace UE::UAF;
	using namespace UE::UAF::CallFunctionNodeTests;

	FTestGraph Graph;
	Graph.AddScriptComponent();
	Graph.Desc.CallSite = EUAFCallFunctionSite::OnCreate;
	Graph.Desc.FunctionCall = FUAFFunctionCall(MakeTestFunctionReference(TEXT("TestFunction")), { MakeArgument("Count", FBindableInt32(5)) });

	Graph.Build();

	REQUIRE(Graph.Trace.DispatchedInputs.Num() == 1);
	CHECK(Graph.Trace.DispatchedInputs[0] == TEXT("Count=5"));

	Graph.Destroy();
}

TEST_CASE("FUAFCallFunctionNode.ResolvesEachArgumentType", "[UAF][UAFAnimNode][unit][MustPass]")
{
	using namespace UE::UAF;
	using namespace UE::UAF::CallFunctionNodeTests;

	const FVector Location(1.0, 2.0, 3.0);
	const FTransform Pose(FQuat(FVector::UpVector, 0.5), FVector(4.0, 5.0, 6.0), FVector(2.0));

	FTestGraph Graph;
	Graph.AddScriptComponent();
	Graph.Desc.CallSite = EUAFCallFunctionSite::OnCreate;
	Graph.Desc.FunctionCall = FUAFFunctionCall(MakeTestFunctionReference(TEXT("TestFunction")), {
		MakeArgument("bFlag", FBindableBool(true)),
		MakeArgument("Weight", FBindableFloat(1.5f)),
		MakeArgument("Time", FBindableDouble(2.5)),
		MakeArgument("Big", FBindableInt64(int64(1) << 33)),
		MakeArgument("Small", FBindableByte(7)),
		MakeArgument("Label", FBindableName(FName("Label"))),
		MakeArgument("Location", FBindableVector(Location)),
		MakeArgument("Rotation", FBindableQuat(Pose.GetRotation())),
		MakeArgument("Pose", FBindableTransform(Pose)),
		MakeArgument("Mode", FBindableEnum(EUAFCallFunctionTestMode::Second)),
		MakeArgument("Object", FBindableObject(GetTransientPackage())) });

	Graph.Build();

	REQUIRE(Graph.Trace.DispatchedInputs.Num() == 11);
	for (const FString& Input : Graph.Trace.DispatchedInputs)
	{
		CHECK(!Input.EndsWith(TEXT("=")));
	}

	const FUAFCallFunctionTestInputs& Written = Graph.Trace.WrittenInputs;
	CHECK(Written.bFlag);
	CHECK(Written.Weight == 1.5f);
	CHECK(Written.Time == 2.5);
	CHECK(Written.Big == (int64(1) << 33));
	CHECK(Written.Small == 7);
	CHECK(Written.Label == FName("Label"));
	CHECK(Written.Location == Location);
	CHECK(Written.Rotation == Pose.GetRotation());
	CHECK(Written.Pose.Equals(Pose, 0.0));
	CHECK(Written.Mode == EUAFCallFunctionTestMode::Second);
	CHECK(Written.Object == GetTransientPackage());

	Graph.Destroy();
}

TEST_CASE("FUAFCallFunctionNode.ArgumentThatCantResolveSkipsTheCall", "[UAF][UAFAnimNode][unit][MustPass]")
{
	using namespace UE::UAF;
	using namespace UE::UAF::CallFunctionNodeTests;

	FTestGraph Graph;
	Graph.AddScriptComponent();
	Graph.Desc.CallSite = EUAFCallFunctionSite::OnCreate;
	Graph.Desc.FunctionCall = FUAFFunctionCall(MakeTestFunctionReference(TEXT("TestFunction")), {
		MakeArgument("Count", FBindableInt32(5)),
		FUAFFunctionArgument("Weight", TInstancedStruct<FBindableValueBase>()) });

	Graph.Build();

	// An argument with no value can't resolve, so the function is never called
	CHECK_EQUAL(Graph.NumCalls(), 0);
	CHECK(Graph.Trace.DispatchedInputs.IsEmpty());

	Graph.Destroy();
}

TEST_CASE("FUAFCallFunctionNode.ArgumentWithNoTypeSkipsTheCall", "[UAF][UAFAnimNode][unit][MustPass]")
{
	using namespace UE::UAF;
	using namespace UE::UAF::CallFunctionNodeTests;

	// A container with no type, and a bindable type that arguments don't support
	const FUAFFunctionArgument Arguments[] = {
		MakeArgument("Count", FBindableContainer()),
		FUAFFunctionArgument("Count", TInstancedStruct<FBindableValueBase>::Make<FBindableValueBase>()) };

	for (const FUAFFunctionArgument& Argument : Arguments)
	{
		FTestGraph Graph;
		Graph.AddScriptComponent();
		Graph.Desc.CallSite = EUAFCallFunctionSite::OnCreate;
		Graph.Desc.FunctionCall = FUAFFunctionCall(MakeTestFunctionReference(TEXT("TestFunction")), { Argument });

		Graph.Build();

		CHECK_EQUAL(Graph.NumCalls(), 0);

		Graph.Destroy();
	}
}

TEST_CASE("FUAFCallFunctionNode.EnumArgumentWithoutAnEnumPassesAnInt32", "[UAF][UAFAnimNode][unit][MustPass]")
{
	using namespace UE::UAF;
	using namespace UE::UAF::CallFunctionNodeTests;

	FBindableEnum Value;
	Value.SetConstantValue(5);

	FTestGraph Graph;
	Graph.AddScriptComponent();
	Graph.Desc.CallSite = EUAFCallFunctionSite::OnCreate;
	Graph.Desc.FunctionCall = FUAFFunctionCall(MakeTestFunctionReference(TEXT("TestFunction")), { MakeArgument("Count", Value) });

	Graph.Build();

	// With no enum class the value is a plain int32, so it reaches an int32 input
	REQUIRE(Graph.Trace.DispatchedInputs.Num() == 1);
	CHECK(Graph.Trace.DispatchedInputs[0] == TEXT("Count=5"));

	Graph.Destroy();
}

TEST_CASE("FUAFCallFunctionNode.ArgumentsResolveAgainstTheVariablesOwner", "[UAF][UAFAnimNode][unit][MustPass]")
{
	using namespace UE::UAF;
	using namespace UE::UAF::CallFunctionNodeTests;

	// Declared before the graph so that the trace outlives the host that writes to it
	FCallTrace HostTrace;

	FTestGraph Graph;

	// The host dispatches the node's call, and the graph's own instance owns the variables
	FUAFAssetInstance& Host = Graph.AddHost();
	FTestGraph::AddScriptComponentTo(Host, HostTrace);

	// The argument's own call can only dispatch through the variables owner, which has no script component, so it falls back to 7
	const FAnimNextFunctionReference Reference = MakeTestFunctionReference(TEXT("TestFunction"));
	FBindableInt32 Argument(7);
	Argument.SetBinding(MakeFunctionBinding(Reference));

	Graph.Desc.CallSite = EUAFCallFunctionSite::OnCreate;
	Graph.Desc.FunctionCall = FUAFFunctionCall(Reference, { MakeArgument("Count", Argument) });

	Graph.Build();

	// Resolving against the host would dispatch the argument's call there as well, and pass its result of 0
	CHECK_EQUAL(HostTrace.DispatchedFunctions.Num(), 1);
	REQUIRE(HostTrace.DispatchedInputs.Num() == 1);
	CHECK(HostTrace.DispatchedInputs[0] == TEXT("Count=7"));

	Graph.Destroy();
}

TEST_CASE("FUAFCallFunctionNode.NestingPastTheLimitDispatchesNothing", "[UAF][UAFAnimNode][unit][MustPass]")
{
	using namespace UE::UAF;
	using namespace UE::UAF::CallFunctionNodeTests;

	const FAnimNextFunctionReference Reference = MakeTestFunctionReference(TEXT("TestFunction"));

	// With the node's own call, these arguments nest exactly MaxCallDepth calls, so every call dispatches
	FTestGraph Graph;
	Graph.AddScriptComponent();
	Graph.Desc.CallSite = EUAFCallFunctionSite::OnCreate;
	Graph.Desc.FunctionCall = FUAFFunctionCall(Reference, { MakeArgument("Count", MakeNestedArgument(Reference, FUAFFunctionCall::MaxCallDepth - 1)) });

	Graph.Build();

	CHECK_EQUAL(Graph.NumCalls(), FUAFFunctionCall::MaxCallDepth);

	Graph.Destroy();

	// One more level fails the innermost call before it dispatches, and no enclosing call dispatches with a fallback value
	FTestGraph DeepGraph;
	DeepGraph.AddScriptComponent();
	DeepGraph.Desc.CallSite = EUAFCallFunctionSite::OnCreate;
	DeepGraph.Desc.FunctionCall = FUAFFunctionCall(Reference, { MakeArgument("Count", MakeNestedArgument(Reference, FUAFFunctionCall::MaxCallDepth)) });

	DeepGraph.Build();

	CHECK_EQUAL(DeepGraph.NumCalls(), 0);

	DeepGraph.Destroy();
}

TEST_CASE("FUAFCallFunctionNode.CallFromInsideACallCountsTowardsTheLimit", "[UAF][UAFAnimNode][unit][MustPass]")
{
	using namespace UE::UAF;
	using namespace UE::UAF::CallFunctionNodeTests;

	// Declared before the instance so that the trace outlives the script component that writes to it
	FCallTrace Trace;

	FUAFAssetInstance Instance;
	FUAFCallFunctionTestScriptComponent& ScriptComponent = Instance.GetOrAddComponent<FUAFCallFunctionTestScriptComponent>();
	ScriptComponent.Trace = &Trace;

	const FUAFFunctionCall FunctionCall(MakeTestFunctionReference(TEXT("TestFunction")));

	// Each dispatch calls the same function again, as a function that evaluates a function binding would
	// The cap only stops the recursion if the limit fails to
	// Once that chain has returned, the outermost dispatch makes one more call, which starts at a shallow depth
	TArray<bool> NestedResults;
	TOptional<bool> LaterResult;
	Trace.OnCall = [&Trace, &Instance, &ScriptComponent, &FunctionCall, &NestedResults, &LaterResult]()
	{
		const bool bIsOutermostDispatch = Trace.DispatchedFunctions.Num() == 1;
		if (Trace.DispatchedFunctions.Num() <= FUAFFunctionCall::MaxCallDepth)
		{
			NestedResults.Add(FunctionCall.Call(Instance, ScriptComponent, {}));
		}

		if (bIsOutermostDispatch)
		{
			LaterResult = FunctionCall.Call(Instance, ScriptComponent, {});
		}
	};

	CHECK_FALSE(FunctionCall.Call(Instance, ScriptComponent, {}));

	// Neither the call past the limit nor the later call dispatches, and every call that encloses the first one fails
	CHECK_EQUAL(Trace.DispatchedFunctions.Num(), FUAFFunctionCall::MaxCallDepth);
	REQUIRE(NestedResults.Num() == FUAFFunctionCall::MaxCallDepth);
	for (const bool bNestedResult : NestedResults)
	{
		CHECK_FALSE(bNestedResult);
	}

	// Every call on the thread fails until the outermost one returns, even one that starts after the chain has unwound
	REQUIRE(LaterResult.IsSet());
	CHECK_FALSE(LaterResult.GetValue());
}

TEST_CASE("FUAFCallFunctionNode.ObjectBindingFallsBackWhenANestedCallGoesTooDeep", "[UAF][UAFAnimNode][unit][MustPass]")
{
	using namespace UE::UAF;
	using namespace UE::UAF::CallFunctionNodeTests;

	// Declared before the instance so that the trace outlives the script component that writes to it
	FCallTrace Trace;
	Trace.ReturnedObject = GetTransientPackage();

	FUAFAssetInstance Instance;
	FUAFCallFunctionTestScriptComponent& ScriptComponent = Instance.GetOrAddComponent<FUAFCallFunctionTestScriptComponent>();
	ScriptComponent.Trace = &Trace;

	const FAnimNextFunctionReference Reference = MakeTestFunctionReference(TEXT("TestFunction"));
	FBindableObject Bindable;
	Bindable.SetBinding(MakeFunctionBinding(Reference));

	// With nothing nested, the binding returns the object the function returns
	CHECK(Bindable.GetValue(&Instance) == GetTransientPackage());

	// The function nests calls one past the limit and still returns its object, as a function that evaluates function bindings would
	const FUAFFunctionCall NestedCall(Reference);
	int32 NumNestedCalls = 0;
	Trace.OnCall = [&Instance, &ScriptComponent, &NestedCall, &NumNestedCalls]()
	{
		if (NumNestedCalls < FUAFFunctionCall::MaxCallDepth)
		{
			++NumNestedCalls;
			NestedCall.Call(Instance, ScriptComponent, {});
		}
	};

	// The binding's call fails, so the binding falls back to its constant rather than the object
	CHECK(Bindable.GetValue(&Instance) == nullptr);
}

TEST_CASE("FUAFCallFunctionNode.NoFunctionMakesNoCall", "[UAF][UAFAnimNode][unit][MustPass]")
{
	using namespace UE::UAF;
	using namespace UE::UAF::CallFunctionNodeTests;

	FTestGraph Graph;
	Graph.AddScriptComponent();
	Graph.Desc.CallSite = EUAFCallFunctionSite::PreUpdate;

	// FunctionCall is left at its default, which is None
	REQUIRE(Graph.Desc.FunctionCall.IsNone());

	Graph.Build();
	Graph.Update();

	CHECK_EQUAL(Graph.NumCalls(), 0);

	// The input still updates: the node stays a pass-through
	REQUIRE(Graph.Trace.Events.Num() == 2);
	CHECK(Graph.Trace.Events[0] == TEXT("ChildPre"));
	CHECK(Graph.Trace.Events[1] == TEXT("ChildPost"));

	Graph.Destroy();
}

TEST_CASE("FUAFCallFunctionNode.NoFunctionStillCollapsesOnCreate", "[UAF][UAFAnimNode][unit][MustPass]")
{
	using namespace UE::UAF;
	using namespace UE::UAF::CallFunctionNodeTests;

	FTestGraph Graph;
	Graph.AddScriptComponent();
	Graph.Desc.CallSite = EUAFCallFunctionSite::OnCreate;

	// FunctionCall is left at its default, which is None
	REQUIRE(Graph.Desc.FunctionCall.IsNone());

	Graph.Build();

	// Nothing to call, but the call site still decides the shape of the branch
	REQUIRE(Graph.Root.IsValid());
	CHECK(!Graph.Root->IsModifier());

	Graph.Update();

	CHECK_EQUAL(Graph.NumCalls(), 0);

	REQUIRE(Graph.Trace.Events.Num() == 2);
	CHECK(Graph.Trace.Events[0] == TEXT("ChildPre"));
	CHECK(Graph.Trace.Events[1] == TEXT("ChildPost"));

	Graph.Destroy();
}

TEST_CASE("FUAFCallFunctionNode.NoScriptComponentMakesNoCall", "[UAF][UAFAnimNode][unit][MustPass]")
{
	using namespace UE::UAF;
	using namespace UE::UAF::CallFunctionNodeTests;

	FTestGraph Graph;

	// Deliberately skip AddScriptComponent: the instance has nothing to dispatch through
	Graph.Desc.CallSite = EUAFCallFunctionSite::PreUpdate;
	Graph.Desc.FunctionCall = FUAFFunctionCall(MakeTestFunctionReference(TEXT("TestFunction")));

	Graph.Build();
	Graph.Update();
	Graph.Update();

	CHECK_EQUAL(Graph.NumCalls(), 0);

	// The input still updates
	REQUIRE(Graph.Trace.Events.Num() == 4);
	CHECK(Graph.Trace.Events[0] == TEXT("ChildPre"));
	CHECK(Graph.Trace.Events[3] == TEXT("ChildPost"));

	Graph.Destroy();
}

TEST_CASE("FUAFCallFunctionNode.NearestHostScriptComponentWins", "[UAF][UAFAnimNode][unit][MustPass]")
{
	using namespace UE::UAF;
	using namespace UE::UAF::CallFunctionNodeTests;

	// Declared before the graph so that both traces outlive the hosts that write to them
	FCallTrace MiddleTrace;
	FCallTrace RootTrace;

	FTestGraph Graph;

	// A referenced graph pushes its own variables owner, which need not host a script component.
	// Here the graph's own instance hosts none, and both hosts above it do.
	FUAFAssetInstance& MiddleHost = Graph.AddHost();
	FUAFAssetInstance& RootHost = Graph.AddHost();
	FTestGraph::AddScriptComponentTo(MiddleHost, MiddleTrace);
	FTestGraph::AddScriptComponentTo(RootHost, RootTrace);

	Graph.Desc.CallSite = EUAFCallFunctionSite::OnCreate;
	Graph.Desc.FunctionCall = FUAFFunctionCall(MakeTestFunctionReference(TEXT("TestFunction")));

	Graph.Build();
	Graph.Update();

	// The search stops at the nearest host, which keeps the dispatch in the closest variable scope
	CHECK_EQUAL(MiddleTrace.DispatchedFunctions.Num(), 1);
	CHECK_EQUAL(RootTrace.DispatchedFunctions.Num(), 0);

	Graph.Destroy();
}

TEST_CASE("FUAFCallFunctionNode.RootHostScriptComponentDispatches", "[UAF][UAFAnimNode][unit][MustPass]")
{
	using namespace UE::UAF;
	using namespace UE::UAF::CallFunctionNodeTests;

	// Declared before the graph so that the trace outlives the host that writes to it
	FCallTrace RootTrace;

	FTestGraph Graph;

	// Neither the graph's own instance nor the middle host hosts a script component
	Graph.AddHost();
	FUAFAssetInstance& RootHost = Graph.AddHost();
	FTestGraph::AddScriptComponentTo(RootHost, RootTrace);

	Graph.Desc.CallSite = EUAFCallFunctionSite::PreUpdate;
	Graph.Desc.FunctionCall = FUAFFunctionCall(MakeTestFunctionReference(TEXT("TestFunction")));

	Graph.Build();
	Graph.Update();
	Graph.Update();

	// The search walks past the middle host and reaches the root of the chain
	CHECK_EQUAL(RootTrace.DispatchedFunctions.Num(), 2);

	// Nothing dispatched through the graph's own instance
	CHECK_EQUAL(Graph.NumCalls(), 0);

	Graph.Destroy();
}

TEST_CASE("FUAFCallFunctionNode.NoInputStillCalls", "[UAF][UAFAnimNode][unit][MustPass]")
{
	using namespace UE::UAF;
	using namespace UE::UAF::CallFunctionNodeTests;

	FTestGraph Graph;
	Graph.AddScriptComponent();
	Graph.Desc.CallSite = EUAFCallFunctionSite::OnCreate;
	Graph.Desc.FunctionCall = FUAFFunctionCall(MakeTestFunctionReference(TEXT("TestFunction")));

	Graph.BuildWithoutInput();
	Graph.Update();

	CHECK_EQUAL(Graph.NumCalls(), 1);

	Graph.Destroy();
}

TEST_CASE("FUAFCallFunctionNode.OnCreateFiresAgainForANewInstance", "[UAF][UAFAnimNode][unit][MustPass]")
{
	using namespace UE::UAF;
	using namespace UE::UAF::CallFunctionNodeTests;

	FTestGraph Graph;
	Graph.AddScriptComponent();
	Graph.Desc.CallSite = EUAFCallFunctionSite::OnCreate;
	Graph.Desc.FunctionCall = FUAFFunctionCall(MakeTestFunctionReference(TEXT("TestFunction")));

	Graph.Build();
	Graph.Update();
	Graph.Destroy();

	CHECK_EQUAL(Graph.NumCalls(), 1);

	// Rebuilding the branch from the same desc produces a fresh instance, which calls again
	Graph.Build();
	Graph.Update();

	CHECK_EQUAL(Graph.NumCalls(), 2);

	Graph.Destroy();
}

TEST_CASE("FUAFCallFunctionNode.OnCreateCollapsesOntoItsInput", "[UAF][UAFAnimNode][unit][MustPass]")
{
	using namespace UE::UAF;
	using namespace UE::UAF::CallFunctionNodeTests;

	FTestGraph Graph;
	Graph.AddScriptComponent();
	Graph.Desc.CallSite = EUAFCallFunctionSite::OnCreate;
	Graph.Desc.FunctionCall = FUAFFunctionCall(MakeTestFunctionReference(TEXT("TestFunction")));

	Graph.Build();

	// The call is spent at creation, so no node survives to wrap the input
	REQUIRE(Graph.Root.IsValid());
	CHECK(!Graph.Root->IsModifier());

	Graph.Update();

	CHECK_EQUAL(Graph.NumCalls(), 1);

	// The input took the node's place and still updates
	REQUIRE(Graph.Trace.Events.Num() == 3);
	CHECK(Graph.Trace.Events[0] == TEXT("Call"));
	CHECK(Graph.Trace.Events[1] == TEXT("ChildPre"));
	CHECK(Graph.Trace.Events[2] == TEXT("ChildPost"));

	Graph.Destroy();
}

TEST_CASE("FUAFCallFunctionNode.DescCreatesTheNode", "[UAF][UAFAnimNode][unit][MustPass]")
{
	using namespace UE::UAF;
	using namespace UE::UAF::CallFunctionNodeTests;

	FTestGraph Graph;
	Graph.AddScriptComponent();
	Graph.Desc.CallSite = EUAFCallFunctionSite::PreUpdate;
	Graph.Desc.FunctionCall = FUAFFunctionCall(MakeTestFunctionReference(TEXT("TestFunction")));

	Graph.Build();

	// A per-update call site needs something to update, so the branch keeps a live node
	REQUIRE(Graph.Root.IsValid());
	CHECK(Graph.Root->IsModifier());

	Graph.Update();

	CHECK_EQUAL(Graph.NumCalls(), 1);

	Graph.Destroy();
}
