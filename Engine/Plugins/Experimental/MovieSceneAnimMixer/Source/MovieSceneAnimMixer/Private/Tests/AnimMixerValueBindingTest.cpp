// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AnimMixerDescReconcile.h"
#include "AnimMixerNodes/MovieSceneAnimMixerContainerNode.h"
#include "AnimMixerNodes/MovieSceneAnimMixerScopeNode.h"
#include "AnimMixerOps/MovieSceneAnimMixerBlendOps.h"
#include "Misc/AutomationTest.h"
#include "Systems/MovieSceneAnimMixerSystem.h"
#include "Tests/AnimMixerTestNodes.h"
#include "UAF/AnimNodeCore/UAFAnimNodeReferenceCollector.h"
#include "UAF/AnimNodeCore/UAFAnimNodeUpdate.h"
#include "UObject/Package.h"

#if WITH_DEV_AUTOMATION_TESTS

/**
 * The stores a mixer tree's per-frame values are bound to.
 *
 * A contribution's values are found on its descriptions by reflection and stored on the mixer entry the
 * contribution came from, so these build a mixer by hand and bind trees against it the way the mixer
 * system does each evaluation.
 */
namespace UE::MovieScene::Tests
{

static constexpr EAutomationTestFlags GValueBindingTestFlags =
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter;

/** A stand-in for a section, since only its identity matters here. */
static FObjectKey MakeTestSection(const TCHAR* InName)
{
	return FObjectKey(NewObject<UPackage>(GetTransientPackage(), InName));
}

/** An entry standing in for one section of one sequence instance. The caller's pointer is what keeps it alive. */
static TSharedPtr<FMovieSceneAnimMixerEntry> AddTestEntry(FMovieSceneAnimMixer& InMixer, FObjectKey InSection, uint16 InInstanceID)
{
	TSharedPtr<FMovieSceneAnimMixerEntry> Entry = MakeShared<FMovieSceneAnimMixerEntry>();
	Entry->EntityOwner = InSection;
	Entry->InstanceHandle = FInstanceHandle(InInstanceID, 0);
	InMixer.WeakEntries.Add(Entry);
	return Entry;
}

/** A base pose wrapped in InNumOps weight ops, the first carrying InFirstScale and each after it one more. */
static DescReconcile::FDescStruct MakeScaleChain(int32 InNumOps, float InFirstScale)
{
	DescReconcile::FDescStruct Node;
	Node.InitializeAs<FMovieSceneMixerBasePoseDesc>();

	for (int32 Index = 0; Index < InNumOps; ++Index)
	{
		FMovieSceneBlendOverwriteOpDesc Op;
		Op.Scale = InFirstScale + static_cast<float>(Index);
		Op.Input = MoveTemp(Node);
		Node.InitializeAs<FMovieSceneBlendOverwriteOpDesc>(MoveTemp(Op));
	}

	return Node;
}

static FMovieSceneAnimMixerContainerSlot MakeSlot(const FMovieSceneAnimMixerEntry& InEntry, DescReconcile::FDescStruct&& InDesc)
{
	FMovieSceneAnimMixerContainerSlot Slot;
	Slot.Desc = MoveTemp(InDesc);
	Slot.Section = InEntry.EntityOwner;
	Slot.Instance = InEntry.InstanceHandle;
	return Slot;
}

static DescReconcile::FDescStruct MakeContainerTree(TArray<FMovieSceneAnimMixerContainerSlot>&& InSlots, float InDeltaTime = 1.0f / 30.0f)
{
	FMovieSceneAnimMixerContainerDesc Container;
	Container.SequenceDeltaTime = InDeltaTime;
	Container.Slots = MoveTemp(InSlots);

	DescReconcile::FDescStruct Tree;
	Tree.InitializeAs<FMovieSceneAnimMixerContainerDesc>(MoveTemp(Container));
	return Tree;
}

/** A weight op's bound value, and the store in scope where the op sits. */
struct FFoundScale
{
	const FBindableFloat* Field = nullptr;
	FUAFAssetInstance* Store = nullptr;
};

/** Finds every weight op in a tree in walk order, with the store a node there would have in scope. */
static void FindScales(const DescReconcile::FDescStruct& InNode, FUAFAssetInstance* InStore, TArray<FFoundScale>& OutScales)
{
	if (!InNode.IsValid())
	{
		return;
	}

	if (const FMovieSceneAnimMixerScopeDesc* Scope = InNode.GetPtr<FMovieSceneAnimMixerScopeDesc>())
	{
		InStore = Scope->Values.IsValid() ? &Scope->Values->Instance : nullptr;
	}

	if (const FMovieSceneBlendOverwriteOpDesc* Op = InNode.GetPtr<FMovieSceneBlendOverwriteOpDesc>())
	{
		OutScales.Add(FFoundScale{ &Op->Scale, InStore });
	}

	DescReconcile::FDescStruct& MutableNode = const_cast<DescReconcile::FDescStruct&>(InNode);
	DescReconcile::FChildSlots Slots;
	DescReconcile::GetChildSlots(MutableNode.GetScriptStruct(), MutableNode.GetMutable<UE::UAF::FUAFAnimNodeDesc>(), Slots);
	for (const DescReconcile::FDescStruct* Slot : Slots)
	{
		FindScales(*Slot, InStore, OutScales);
	}
}

static TArray<FFoundScale> FindScales(const DescReconcile::FDescStruct& InTree)
{
	TArray<FFoundScale> Scales;
	FindScales(InTree, nullptr, Scales);
	return Scales;
}

/** The container a bound tree holds beneath the root's scope. */
static const FMovieSceneAnimMixerContainerDesc* GetBoundContainer(const DescReconcile::FDescStruct& InTree)
{
	const FMovieSceneAnimMixerScopeDesc* RootScope = InTree.GetPtr<FMovieSceneAnimMixerScopeDesc>();
	return RootScope ? RootScope->Input.GetPtr<FMovieSceneAnimMixerContainerDesc>() : nullptr;
}

} // namespace UE::MovieScene::Tests

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FAnimMixerValueBinding_BindsAndResolves,
	"MovieScene.AnimMixer.ValueBinding.BindsAndResolves",
	UE::MovieScene::Tests::GValueBindingTestFlags)
bool FAnimMixerValueBinding_BindsAndResolves::RunTest(const FString&)
{
	using namespace UE::MovieScene;
	using namespace UE::MovieScene::Tests;

	FMovieSceneAnimMixer Mixer;
	TSharedPtr<FMovieSceneAnimMixerEntry> Entry = AddTestEntry(Mixer, MakeTestSection(TEXT("BoundSection")), 1);

	TArray<FMovieSceneAnimMixerContainerSlot> Slots;
	Slots.Add(MakeSlot(*Entry, MakeScaleChain(1, 0.25f)));
	DescReconcile::FDescStruct Tree = MakeContainerTree(MoveTemp(Slots));

	BindMixerValues(Mixer, Tree);

	const FMovieSceneAnimMixerScopeDesc* RootScope = Tree.GetPtr<FMovieSceneAnimMixerScopeDesc>();
	const FMovieSceneAnimMixerContainerDesc* Container = GetBoundContainer(Tree);
	if (RootScope == nullptr || Container == nullptr || !Mixer.ValueStore.IsValid() || !Entry->ValueStore.IsValid())
	{
		AddError(TEXT("BindsAndResolves: the tree or its contribution was not given a store."));
		return false;
	}

	TestTrue(TEXT("The tree's own values are kept on the mixer"), RootScope->Values == Mixer.ValueStore);
	TestEqual(TEXT("The tree's own value reads back from the mixer's store"),
		Container->SequenceDeltaTime.GetValue(&Mixer.ValueStore->Instance), 1.0f / 30.0f);

	const TArray<FFoundScale> Scales = FindScales(Tree);
	if (Scales.Num() != 1)
	{
		AddError(FString::Printf(TEXT("BindsAndResolves: found %d weight ops rather than one."), Scales.Num()));
		return false;
	}

	const FBindableFloat& Scale = *Scales[0].Field;
	TestTrue(TEXT("The contribution's value is kept on its entry"), Scales[0].Store == &Entry->ValueStore->Instance);
	TestEqual(TEXT("The entry's store holds exactly the contribution's values"), Entry->ValueStore->Layout->GetPropertyDescs().Num(), 1);
	TestTrue(TEXT("The field is bound"), Scale.HasBinding());
	TestEqual(TEXT("The bound value reads back through the entry's store"), Scale.GetValue(Scales[0].Store), 0.25f);

	// Left alone so a consumer with nothing pushed still reads the right number
	TestEqual(TEXT("The constant is still the value it was bound with"), Scale.GetConstantValue(), 0.25f);
	TestEqual(TEXT("With no store the field falls back to that constant"), Scale.GetValue(nullptr), 0.25f);

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FAnimMixerValueBinding_FieldsAreFoundByReflection,
	"MovieScene.AnimMixer.ValueBinding.FieldsAreFoundByReflection",
	UE::MovieScene::Tests::GValueBindingTestFlags)
bool FAnimMixerValueBinding_FieldsAreFoundByReflection::RunTest(const FString&)
{
	using namespace UE::MovieScene;
	using namespace UE::MovieScene::Tests;

	const FTransform TransformValue(FQuat(FVector::UpVector, PI / 3.0), FVector(3.0, 4.0, 5.0));

	// A type only registered for reconciling, over two weight ops of the same contribution, which name the
	// same field and so have to be told apart
	FAnimMixerTestValuesDesc Values;
	Values.Float = 0.75f;
	Values.Bool = true;
	Values.Int = 7;
	Values.Transform = TransformValue;
	Values.Nested.Inner = 0.5f;
	Values.Input = MakeScaleChain(2, 2.0f);

	DescReconcile::FDescStruct Desc;
	Desc.InitializeAs<FAnimMixerTestValuesDesc>(MoveTemp(Values));

	FMovieSceneAnimMixer Mixer;
	TSharedPtr<FMovieSceneAnimMixerEntry> Entry = AddTestEntry(Mixer, MakeTestSection(TEXT("ReflectedSection")), 1);

	TArray<FMovieSceneAnimMixerContainerSlot> Slots;
	Slots.Add(MakeSlot(*Entry, MoveTemp(Desc)));
	DescReconcile::FDescStruct Tree = MakeContainerTree(MoveTemp(Slots));

	BindMixerValues(Mixer, Tree);

	const FMovieSceneAnimMixerContainerDesc* Container = GetBoundContainer(Tree);
	const FMovieSceneAnimMixerScopeDesc* SlotScope = Container ? Container->Slots[0].Desc.GetPtr<FMovieSceneAnimMixerScopeDesc>() : nullptr;
	const FAnimMixerTestValuesDesc* Bound = SlotScope ? SlotScope->Input.GetPtr<FAnimMixerTestValuesDesc>() : nullptr;
	if (Bound == nullptr || !Entry->ValueStore.IsValid())
	{
		AddError(TEXT("FieldsAreFoundByReflection: the contribution was not given a store."));
		return false;
	}

	const UPropertyBag* Layout = Entry->ValueStore->Layout;
	for (const TCHAR* Name : { TEXT("Float"), TEXT("Bool"), TEXT("Int"), TEXT("Transform"), TEXT("Nested_Inner"), TEXT("Scale"), TEXT("Scale_1") })
	{
		TestNotNull(FString::Printf(TEXT("The store holds %s"), Name), Layout->FindPropertyDescByName(FName(Name)));
	}
	TestEqual(TEXT("Nothing else is stored, and a field that cannot be is left out"), Layout->GetPropertyDescs().Num(), 7);
	TestFalse(TEXT("A field that cannot be stored is left unbound"), Bound->Unstorable.HasBinding());

	FUAFAssetInstance* Store = &Entry->ValueStore->Instance;
	TestEqual(TEXT("A bound float reads back"), Bound->Float.GetValue(Store), 0.75f);
	TestTrue(TEXT("A bound bool reads back"), Bound->Bool.GetValue(Store));
	TestEqual(TEXT("A bound int reads back"), Bound->Int.GetValue(Store), 7);
	TestTrue(TEXT("A bound transform reads back"), Bound->Transform.GetValue(Store).Equals(TransformValue, 1.0e-4));
	TestEqual(TEXT("A field in a nested struct reads back"), Bound->Nested.Inner.GetValue(Store), 0.5f);

	const TArray<FFoundScale> Scales = FindScales(Tree);
	TestEqual(TEXT("Both weight ops are found beneath the type"), Scales.Num(), 2);
	for (int32 Index = 0; Index < Scales.Num(); ++Index)
	{
		TestTrue(TEXT("A child description belongs to the same contribution"), Scales[Index].Store == Store);
		TestEqual(TEXT("A field named twice in one contribution keeps its own value"),
			Scales[Index].Field->GetValue(Store), Scales[Index].Field->GetConstantValue());
	}

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FAnimMixerValueBinding_InstancesDoNotShareStorage,
	"MovieScene.AnimMixer.ValueBinding.InstancesDoNotShareStorage",
	UE::MovieScene::Tests::GValueBindingTestFlags)
bool FAnimMixerValueBinding_InstancesDoNotShareStorage::RunTest(const FString&)
{
	using namespace UE::MovieScene;
	using namespace UE::MovieScene::Tests;

	// The same section reached through two sequence instances. If the instance were ignored the two would
	// land on one another's store and swap values from one evaluation to the next.
	const FObjectKey SharedSection = MakeTestSection(TEXT("SharedSection"));

	FMovieSceneAnimMixer Mixer;
	TSharedPtr<FMovieSceneAnimMixerEntry> First = AddTestEntry(Mixer, SharedSection, 1);
	TSharedPtr<FMovieSceneAnimMixerEntry> Second = AddTestEntry(Mixer, SharedSection, 2);

	TArray<FMovieSceneAnimMixerContainerSlot> Slots;
	Slots.Add(MakeSlot(*First, MakeScaleChain(1, 0.25f)));
	Slots.Add(MakeSlot(*Second, MakeScaleChain(1, 0.75f)));
	DescReconcile::FDescStruct Tree = MakeContainerTree(MoveTemp(Slots));

	BindMixerValues(Mixer, Tree);

	if (!First->ValueStore.IsValid() || !Second->ValueStore.IsValid())
	{
		AddError(TEXT("InstancesDoNotShareStorage: an instance was not given a store."));
		return false;
	}

	TestTrue(TEXT("Each instance of the section has a store of its own"), First->ValueStore != Second->ValueStore);

	const TArray<FFoundScale> Scales = FindScales(Tree);
	if (Scales.Num() != 2)
	{
		AddError(FString::Printf(TEXT("InstancesDoNotShareStorage: found %d weight ops rather than two."), Scales.Num()));
		return false;
	}

	TestTrue(TEXT("The first reads from its own entry"), Scales[0].Store == &First->ValueStore->Instance);
	TestTrue(TEXT("The second reads from its own entry"), Scales[1].Store == &Second->ValueStore->Instance);
	TestEqual(TEXT("The first reads its own weight"), Scales[0].Field->GetValue(Scales[0].Store), 0.25f);
	TestEqual(TEXT("The second reads its own weight"), Scales[1].Field->GetValue(Scales[1].Store), 0.75f);

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FAnimMixerValueBinding_StoresAreKeptAndReleased,
	"MovieScene.AnimMixer.ValueBinding.StoresAreKeptAndReleased",
	UE::MovieScene::Tests::GValueBindingTestFlags)
bool FAnimMixerValueBinding_StoresAreKeptAndReleased::RunTest(const FString&)
{
	using namespace UE::MovieScene;
	using namespace UE::MovieScene::Tests;

	FMovieSceneAnimMixer Mixer;
	TSharedPtr<FMovieSceneAnimMixerEntry> Staying = AddTestEntry(Mixer, MakeTestSection(TEXT("StayingSection")), 1);
	TSharedPtr<FMovieSceneAnimMixerEntry> Leaving = AddTestEntry(Mixer, MakeTestSection(TEXT("LeavingSection")), 1);

	TArray<FMovieSceneAnimMixerContainerSlot> FirstSlots;
	FirstSlots.Add(MakeSlot(*Staying, MakeScaleChain(1, 0.25f)));
	FirstSlots.Add(MakeSlot(*Leaving, MakeScaleChain(1, 0.5f)));
	TOptional<DescReconcile::FDescStruct> FirstTree(MakeContainerTree(MoveTemp(FirstSlots)));
	BindMixerValues(Mixer, FirstTree.GetValue());

	const TSharedPtr<FAnimMixerValueStore> StayingStore = Staying->ValueStore;
	const TWeakPtr<FAnimMixerValueStore> LeavingStore = Leaving->ValueStore;
	if (!StayingStore.IsValid() || !LeavingStore.IsValid())
	{
		AddError(TEXT("StoresAreKeptAndReleased: a contribution was not given a store."));
		return false;
	}

	// The next evaluation, after the leaving section's entity, and so its entry, has gone
	Leaving.Reset();

	TArray<FMovieSceneAnimMixerContainerSlot> SecondSlots;
	SecondSlots.Add(MakeSlot(*Staying, MakeScaleChain(1, 0.3f)));
	TOptional<DescReconcile::FDescStruct> SecondTree(MakeContainerTree(MoveTemp(SecondSlots)));
	BindMixerValues(Mixer, SecondTree.GetValue());

	TestTrue(TEXT("A contribution still present keeps its store"), Staying->ValueStore == StayingStore);

	const TArray<FFoundScale> SecondScales = FindScales(SecondTree.GetValue());
	if (SecondScales.Num() != 1)
	{
		AddError(FString::Printf(TEXT("StoresAreKeptAndReleased: found %d weight ops rather than one."), SecondScales.Num()));
		return false;
	}
	TestEqual(TEXT("The kept store holds this evaluation's value"), SecondScales[0].Field->GetValue(&StayingStore->Instance), 0.3f);

	TestTrue(TEXT("A tree a consumer has not reconciled away keeps a departed contribution's store alive"), LeavingStore.IsValid());
	FirstTree.Reset();
	TestFalse(TEXT("A departed contribution's store is released once nothing holds its tree"), LeavingStore.IsValid());

	// Different values are a different layout; a new store is made, since a consumer may still be reading
	// from the old one
	TArray<FMovieSceneAnimMixerContainerSlot> ThirdSlots;
	ThirdSlots.Add(MakeSlot(*Staying, MakeScaleChain(2, 0.3f)));
	DescReconcile::FDescStruct ThirdTree = MakeContainerTree(MoveTemp(ThirdSlots));
	BindMixerValues(Mixer, ThirdTree);

	TestTrue(TEXT("A change of values takes a new store"), Staying->ValueStore.IsValid() && Staying->ValueStore != StayingStore);
	TestEqual(TEXT("The store it replaced still holds what the older tree reads"),
		FindScales(SecondTree.GetValue())[0].Field->GetValue(&StayingStore->Instance), 0.3f);

	// A contribution with nothing to store gives its store up
	TArray<FMovieSceneAnimMixerContainerSlot> FourthSlots;
	FourthSlots.Add(MakeSlot(*Staying, MakeScaleChain(0, 0.0f)));
	DescReconcile::FDescStruct FourthTree = MakeContainerTree(MoveTemp(FourthSlots));
	BindMixerValues(Mixer, FourthTree);

	TestFalse(TEXT("A contribution with no values holds no store"), Staying->ValueStore.IsValid());

	return true;
}

/**
 * A node inside a mixer tree must still see the graph as its variables owner.
 *
 * Anything beneath the mixer that reaches through the variables owner for its graph asset does so with a
 * checked cast, as a StateTree node does. So this looks from inside the tree, where that node would run,
 * since the context once the update is over has already popped the push either way.
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FAnimMixerValueBinding_NodesBeneathSeeTheGraphAsOwner,
	"MovieScene.AnimMixer.ValueBinding.NodesBeneathSeeTheGraphAsOwner",
	UE::MovieScene::Tests::GValueBindingTestFlags)
bool FAnimMixerValueBinding_NodesBeneathSeeTheGraphAsOwner::RunTest(const FString&)
{
	using namespace UE::MovieScene;
	using namespace UE::MovieScene::Tests;
	using namespace UE::UAF;

	FAnimMixerContextObservation Observation;

	// The observer sits between the contribution's scope and the op that reads the weight, which is where a
	// node from the host graph would sit
	FAnimMixerTestContextObserverDesc Observer;
	Observer.Observation = &Observation;
	Observer.Input = MakeScaleChain(1, 0.25f);

	DescReconcile::FDescStruct ObserverDesc;
	ObserverDesc.InitializeAs<FAnimMixerTestContextObserverDesc>(MoveTemp(Observer));

	FMovieSceneAnimMixer Mixer;
	TSharedPtr<FMovieSceneAnimMixerEntry> Entry = AddTestEntry(Mixer, MakeTestSection(TEXT("ObservedSection")), 1);

	TArray<FMovieSceneAnimMixerContainerSlot> Slots;
	Slots.Add(MakeSlot(*Entry, MoveTemp(ObserverDesc)));
	DescReconcile::FDescStruct Tree = MakeContainerTree(MoveTemp(Slots), 1.0f / 60.0f);

	BindMixerValues(Mixer, Tree);

	if (!Entry->ValueStore.IsValid())
	{
		AddError(TEXT("NodesBeneathSeeTheGraphAsOwner: the contribution was not given a store."));
		return false;
	}

	FUAFAssetInstance GraphInstance;
	FUAFAssetInstance* const ContributionStore = &Entry->ValueStore->Instance;

	FUAFAnimNodeReferenceCollector GCReferences;
	FUAFAnimNodePtr Root;
	{
		FUAFAnimGraphUpdateContext Context(nullptr, &GraphInstance, GCReferences, 1.0f / 60.0f);

		Root = Tree.Get<FUAFAnimNodeDesc>().CreateInstance(Context);
		UpdateGraph(Context, *Root);

		TestEqual(TEXT("The graph is still the variables owner once the tree has run"),
			Context.GetVariablesOwner(), &GraphInstance);
	}

	TestEqual(TEXT("The observer inside the tree was updated"), Observation.NumUpdates, 1);
	TestEqual(TEXT("A node beneath the mixer sees the graph as its variables owner"),
		Observation.VariablesOwner, &GraphInstance);
	TestEqual(TEXT("And finds its contribution's store as the mixer's variables"),
		Observation.MixerVariables, ContributionStore);

	// The weight still has to resolve from the store, or the checks above would pass for the wrong reason
	const TArray<FFoundScale> Scales = FindScales(Tree);
	TestTrue(TEXT("The contribution's weight is bound to its store"), Scales.Num() == 1 && Scales[0].Store == ContributionStore);
	if (Scales.Num() == 1)
	{
		TestEqual(TEXT("The contribution's weight reads back from its store"), Scales[0].Field->GetValue(ContributionStore), 0.25f);
	}

	{
		// Nodes may only be torn down inside an update
		FUAFAnimGraphUpdateContext Context(nullptr, &GraphInstance, GCReferences, 0.0f);
		Root.SafeRelease();
	}

	return true;
}

/**
 * What one bound value costs to read, comparing every value in one store against each in a store of its own.
 *
 * Resolving a binding against a property bag walks its properties comparing names, on both the write and
 * the read, so a small per-contribution store keeps every read cheap.
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FAnimMixerValueBinding_ResolveCost,
	"MovieScene.AnimMixer.ValueBinding.ResolveCost",
	UE::MovieScene::Tests::GValueBindingTestFlags)
bool FAnimMixerValueBinding_ResolveCost::RunTest(const FString&)
{
	using namespace UE::MovieScene;
	using namespace UE::MovieScene::Tests;

	constexpr int32 NumValues = 100;
	constexpr int32 NumPasses = 200;

	const FObjectKey Section = MakeTestSection(TEXT("CostSection"));

	auto Measure = [this, &Section](bool bOneStorePerValue) -> double
	{
		FMovieSceneAnimMixer Mixer;
		TArray<TSharedPtr<FMovieSceneAnimMixerEntry>> Entries;
		TArray<FMovieSceneAnimMixerContainerSlot> Slots;

		if (bOneStorePerValue)
		{
			for (int32 Index = 0; Index < NumValues; ++Index)
			{
				Entries.Add(AddTestEntry(Mixer, Section, static_cast<uint16>(Index + 1)));
				Slots.Add(MakeSlot(*Entries.Last(), MakeScaleChain(1, static_cast<float>(Index + 1))));
			}
		}
		else
		{
			Entries.Add(AddTestEntry(Mixer, Section, 1));
			Slots.Add(MakeSlot(*Entries.Last(), MakeScaleChain(NumValues, 1.0f)));
		}

		DescReconcile::FDescStruct Tree = MakeContainerTree(MoveTemp(Slots));
		BindMixerValues(Mixer, Tree);

		const TArray<FFoundScale> Scales = FindScales(Tree);
		if (Scales.Num() != NumValues)
		{
			return 0.0;
		}

		// Summed so the reads cannot be optimised away
		double Sink = 0.0;
		const double Start = FPlatformTime::Seconds();
		for (int32 Pass = 0; Pass < NumPasses; ++Pass)
		{
			for (const FFoundScale& Scale : Scales)
			{
				Sink += Scale.Field->GetValue(Scale.Store);
			}
		}
		const double Elapsed = FPlatformTime::Seconds() - Start;

		const double NanosecondsPerRead = (Elapsed / static_cast<double>(NumValues * NumPasses)) * 1.0e9;

		AddInfo(FString::Printf(
			TEXT("ResolveCost: %d values, %s, %.0f ns per read, sink %.0f."),
			NumValues, bOneStorePerValue ? TEXT("one store each") : TEXT("one store for all"), NanosecondsPerRead, Sink));

		return NanosecondsPerRead;
	};

	const double TogetherCost = Measure(false);
	const double ScopedCost = Measure(true);

	TestTrue(TEXT("Reading a bound value costs something measurable"), TogetherCost > 0.0 && ScopedCost > 0.0);

	AddInfo(FString::Printf(TEXT("ResolveCost: a store per contribution reads at %.0f ns against %.0f ns for one store."), ScopedCost, TogetherCost));

	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
