// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS && WITH_EDITOR

#include "Animation/Skeleton.h"
#include "AssetRegistry/AssetData.h"
#include "UAF/AnimNodeCore/UAFAnimNodeDescEx.h"
#include "UAF/AnimNodeCore/UAFAnimNodeReferenceCollector.h"
#include "UAF/AnimNodeCore/UAFAnimNodeUpdate.h"
#include "UAF/AnimNodeCore/UAFAnimTree.h"
#include "UAF/AnimNodes/IUAFAnimNodeDescValidationSink.h"
#include "UAF/AnimNodes/IUAFAnimNodeTimeline.h"
#include "UAF/AnimNodes/UAFAnimTreeNode.h"
#include "UAF/AnimNodes/UAFModifierInputNode.h"
#include "UAF/AnimNodes/UAFModifierTreeNode.h"
#include "UAF/AnimNodes/UAFScalePlayRateNode.h"
#include "UAF/AnimNodes/UAFSequencePlayerNode.h"
#include "UAF/AnimOps/UAFNullAnimOp.h"
#include "BindableValue/UAFPropertyBinding.h"
#include "Misc/ScopeExit.h"
#include "UAFAssetInstance.h"
#include "UObject/Package.h"
#include "UObject/StrongObjectPtr.h"

// A unity build merges the test files of this suite into one translation unit.
// An anonymous namespace does not keep names apart in that unit.
// This namespace keeps the helpers of this file apart from the helpers of the sibling files.
namespace UE::UAF::AnimNode::Tests::ModifierTreeNode
{
	namespace
	{
		// Collects the messages that a desc reports, so a test can check the severity and the text.
		struct FRecordingSink : public IUAFAnimNodeDescValidationSink
		{
			virtual void AddError(const FText& Message) override
			{
				Errors.Add(Message.ToString());
			}

			virtual void AddWarning(const FText& Message) override
			{
				Warnings.Add(Message.ToString());
			}

			TArray<FString> Errors;
			TArray<FString> Warnings;
		};

		template<typename TDesc>
		FRecordingSink Validate(const TDesc& Desc)
		{
			FRecordingSink Sink;
			Desc.Validate(Sink);
			return Sink;
		}

		// Makes a tree whose output is OutputDesc, with the specified input kind.
		// A compile sets the input kind from the nodes of the tree, and a test sets it directly.
		TStrongObjectPtr<UUAFAnimTree> MakeTree(EUAFAnimTreeInputKind InputKind, const TInstancedStruct<FUAFAnimNodeDesc>& OutputDesc)
		{
			TStrongObjectPtr<UUAFAnimTree> Tree(NewObject<UUAFAnimTree>(GetTransientPackage(), NAME_None, RF_Transient));
			Tree->NodeDesc = FUAFAnimNodeDescEx::Make(OutputDesc, {});
			Tree->InputKind = InputKind;
			return Tree;
		}

		// Makes a tree whose nodes match the input kind, as a compile does.
		// A modifier tree outputs a Modifier Input node, and any other tree outputs a sequence player.
		TStrongObjectPtr<UUAFAnimTree> MakeTree(EUAFAnimTreeInputKind InputKind)
		{
			return MakeTree(InputKind, InputKind == EUAFAnimTreeInputKind::Modifier
				? TInstancedStruct<FUAFAnimNodeDesc>::Make<FUAFModifierInputNodeDesc>()
				: TInstancedStruct<FUAFAnimNodeDesc>::Make<FUAFSequencePlayerNodeDesc>());
		}

		// Returns a modifier desc whose input is InputDesc.
		TInstancedStruct<FUAFAnimNodeDesc> MakeModifierDesc(const TInstancedStruct<FUAFAnimNodeDesc>& InputDesc)
		{
			TInstancedStruct<FUAFAnimNodeDesc> Result = TInstancedStruct<FUAFAnimNodeDesc>::Make<FUAFScalePlayRateNodeDesc>();
			Result.GetMutable<FUAFScalePlayRateNodeDesc>().Input = InputDesc;
			return Result;
		}

		// Returns a Modifier Input node desc.
		TInstancedStruct<FUAFAnimNodeDesc> MakeModifierInputDesc()
		{
			return TInstancedStruct<FUAFAnimNodeDesc>::Make<FUAFModifierInputNodeDesc>();
		}

		// Checks that a sink holds no warning and exactly one error, and that the error contains Text.
		void TestOneError(FAutomationTestBase& Test, const FString& What, const FRecordingSink& Sink, const TCHAR* Text)
		{
			Test.TestTrue(FString::Printf(TEXT("%s gives no warning"), *What), Sink.Warnings.IsEmpty());
			if (Test.TestEqual(FString::Printf(TEXT("%s gives one error"), *What), Sink.Errors.Num(), 1))
			{
				Test.TestTrue(FString::Printf(TEXT("%s gives the error '%s'"), *What, Text), Sink.Errors[0].Contains(Text));
			}
		}

		// Checks that a sink holds no error and exactly one warning, and that the warning contains Text.
		void TestOneWarning(FAutomationTestBase& Test, const FString& What, const FRecordingSink& Sink, const TCHAR* Text)
		{
			Test.TestTrue(FString::Printf(TEXT("%s gives no error"), *What), Sink.Errors.IsEmpty());
			if (Test.TestEqual(FString::Printf(TEXT("%s gives one warning"), *What), Sink.Warnings.Num(), 1))
			{
				Test.TestTrue(FString::Printf(TEXT("%s gives the warning '%s'"), *What, Text), Sink.Warnings[0].Contains(Text));
			}
		}

		void TestNoMessage(FAutomationTestBase& Test, const FString& What, const FRecordingSink& Sink)
		{
			Test.TestTrue(FString::Printf(TEXT("%s gives no message"), *What), Sink.Errors.IsEmpty() && Sink.Warnings.IsEmpty());
		}
	}

	IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAnimTreeNode_ValidateRejectsATreeItCannotPlay, "Animation.UAF.AnimNode.AnimTree.Validate.RejectsATreeItCannotPlay", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

	// An Anim Tree node outputs the empty pose for a modifier tree or an invalid tree.
	// Only a Modifier Tree node can play a modifier tree, and nothing can play an invalid tree.
	// The runtime only warns, so the compile must report an error.
	bool FAnimTreeNode_ValidateRejectsATreeItCannotPlay::RunTest(const FString& InParameters)
	{
		const TStrongObjectPtr<UUAFAnimTree> StandaloneTree = MakeTree(EUAFAnimTreeInputKind::Standalone);
		const TStrongObjectPtr<UUAFAnimTree> ModifierTree = MakeTree(EUAFAnimTreeInputKind::Modifier);
		const TStrongObjectPtr<UUAFAnimTree> InvalidTree = MakeTree(EUAFAnimTreeInputKind::Invalid);

		FUAFAnimTreeNodeDesc Desc;
		TestNoMessage(*this, TEXT("An Anim Tree node with no tree"), Validate(Desc));

		Desc.AnimTree = StandaloneTree.Get();
		TestNoMessage(*this, TEXT("An Anim Tree node with a standalone tree"), Validate(Desc));

		Desc.AnimTree = ModifierTree.Get();
		TestOneError(*this, TEXT("An Anim Tree node with a modifier tree"), Validate(Desc), TEXT("Use a Modifier Tree node"));

		Desc.AnimTree = InvalidTree.Get();
		TestOneError(*this, TEXT("An Anim Tree node with an invalid tree"), Validate(Desc), TEXT("is not a chain of modifiers that ends at one of them"));

		return true;
	}

	IMPLEMENT_SIMPLE_AUTOMATION_TEST(FModifierTreeNode_ValidateRejectsAnUnusableTree, "Animation.UAF.AnimNode.ModifierTree.Validate.RejectsAnUnusableTree", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

	// A Modifier Tree node passes its input through when it cannot play its constant asset.
	// The compile must report an error for that asset.
	// A bound asset is known only at runtime, so the compile accepts a binding.
	bool FModifierTreeNode_ValidateRejectsAnUnusableTree::RunTest(const FString& InParameters)
	{
		const TStrongObjectPtr<UUAFAnimTree> StandaloneTree = MakeTree(EUAFAnimTreeInputKind::Standalone);
		const TStrongObjectPtr<UUAFAnimTree> ModifierTree = MakeTree(EUAFAnimTreeInputKind::Modifier);
		const TStrongObjectPtr<UUAFAnimTree> InvalidTree = MakeTree(EUAFAnimTreeInputKind::Invalid);
		const TStrongObjectPtr<USkeleton> Skeleton(NewObject<USkeleton>(GetTransientPackage(), NAME_None, RF_Transient));

		FUAFModifierTreeNodeDesc Desc;
		Desc.AnimTree.SetConstantValue(ModifierTree.Get());
		TestNoMessage(*this, TEXT("A Modifier Tree node with a modifier tree"), Validate(Desc));

		Desc.AnimTree.SetConstantValue(nullptr);
		TestOneError(*this, TEXT("A Modifier Tree node with no tree"), Validate(Desc), TEXT("has no anim tree"));

		Desc.AnimTree.SetConstantValue(Skeleton.Get());
		TestOneError(*this, TEXT("A Modifier Tree node with an asset that is not a tree"), Validate(Desc), TEXT("is not an anim tree"));

		Desc.AnimTree.SetConstantValue(StandaloneTree.Get());
		TestOneError(*this, TEXT("A Modifier Tree node with a standalone tree"), Validate(Desc), TEXT("has no Modifier Input node"));

		Desc.AnimTree.SetConstantValue(InvalidTree.Get());
		TestOneError(*this, TEXT("A Modifier Tree node with an invalid tree"), Validate(Desc), TEXT("is not a chain of modifiers that ends at one of them"));

		// The input kind is Modifier, but the nodes of the tree are not a modifier chain.
		// A stale tree can be in this state.
		const TStrongObjectPtr<UUAFAnimTree> StaleTree = MakeTree(EUAFAnimTreeInputKind::Modifier, TInstancedStruct<FUAFAnimNodeDesc>::Make<FUAFSequencePlayerNodeDesc>());
		Desc.AnimTree.SetConstantValue(StaleTree.Get());
		TestOneError(*this, TEXT("A Modifier Tree node with a modifier tree that is not a modifier chain"), Validate(Desc), TEXT("is not a chain of modifiers"));

		// The constant stays a standalone tree, so a check of the constant would report an error.
		Desc.AnimTree.SetConstantValue(StandaloneTree.Get());
		Desc.AnimTree.SetBinding(FUAFPropertyBinding());
		TestNoMessage(*this, TEXT("A Modifier Tree node with a bound tree"), Validate(Desc));

		return true;
	}

	IMPLEMENT_SIMPLE_AUTOMATION_TEST(FModifierTreeNode_ValidateWarnsWhileTheTreeLoads, "Animation.UAF.AnimNode.ModifierTree.Validate.WarnsWhileTheTreeLoads", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

	// A compile during a load cannot read the input kind of a tree that is still loading.
	// That compile clears the flag that would compile the graph again, so nothing would check the input kind later.
	// The compile must give a warning.
	bool FModifierTreeNode_ValidateWarnsWhileTheTreeLoads::RunTest(const FString& InParameters)
	{
		const TStrongObjectPtr<UUAFAnimTree> Tree = MakeTree(EUAFAnimTreeInputKind::Standalone);

		// A tree is still loading before its Serialize and before its PostLoad.
		// Each flag alone must give the warning.
		for (const EObjectFlags LoadFlag : { RF_NeedLoad, RF_NeedPostLoad })
		{
			const FString FlagName = LoadFlag == RF_NeedLoad ? TEXT("RF_NeedLoad") : TEXT("RF_NeedPostLoad");

			// Make the tree look like it is still loading.
			Tree->SetFlags(LoadFlag);
			ON_SCOPE_EXIT
			{
				Tree->ClearFlags(LoadFlag);
			};

			// A check of the standalone kind would report an error for the Modifier Tree node.
			Tree->InputKind = EUAFAnimTreeInputKind::Standalone;
			FUAFModifierTreeNodeDesc ModifierTreeDesc;
			ModifierTreeDesc.AnimTree.SetConstantValue(Tree.Get());
			TestOneWarning(*this, FString::Printf(TEXT("A Modifier Tree node with a tree that has %s"), *FlagName), Validate(ModifierTreeDesc), TEXT("still loading"));

			// A check of the modifier kind would report an error for the Anim Tree node.
			Tree->InputKind = EUAFAnimTreeInputKind::Modifier;
			FUAFAnimTreeNodeDesc AnimTreeDesc;
			AnimTreeDesc.AnimTree = Tree.Get();
			TestOneWarning(*this, FString::Printf(TEXT("An Anim Tree node with a tree that has %s"), *FlagName), Validate(AnimTreeDesc), TEXT("still loading"));
		}

		return true;
	}

	IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAnimTreeNode_RecompileThatChangesTheInputKindRebuildsTheChild, "Animation.UAF.AnimNode.AnimTree.Recompile.ChangesToTheInputKindRebuildTheChild", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

	// A recompile can add a Modifier Input node to a tree, and the Anim Tree node that plays the tree must then stop.
	// Otherwise the Modifier Input node of the tree can read the input of a host further out.
	// A recompile that removes the Modifier Input node lets the Anim Tree node play the tree again.
	bool FAnimTreeNode_RecompileThatChangesTheInputKindRebuildsTheChild::RunTest(const FString& InParameters)
	{
		AddExpectedMessagePlain(TEXT("An Anim Tree node cannot play its anim tree"), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, 1);

		const TStrongObjectPtr<UUAFAnimTree> Tree = MakeTree(EUAFAnimTreeInputKind::Standalone);

		FUAFAnimTreeNodeDesc Desc;
		Desc.AnimTree = Tree.Get();

		FUAFAssetInstance Instance;
		FUAFAnimNodeReferenceCollector GCReferences;
		FUAFAnimNodePtr Root;
		{
			FUAFAnimGraphUpdateContext Context(nullptr, &Instance, GCReferences, 0.0f);
			Root = Desc.CreateInstance(Context);
		}

		// Runs one update, and returns whether the Anim Tree node plays its tree.
		// The output of the tree is a sequence player, and a sequence player is a timeline.
		// The null pose node is not a timeline.
		const auto UpdateAndCheckPlaysTheTree = [&Root, &Instance, &GCReferences]()
		{
			FUAFAnimGraphUpdateContext Context(nullptr, &Instance, GCReferences, 0.0f);
			UpdateGraph(Context, *Root);
			return Root->GetNumChildren() == 1 && Cast<IUAFAnimNodeTimeline>(Root->GetChildAt(0).GetReference()) != nullptr;
		};

		TestTrue(TEXT("An Anim Tree node plays a standalone tree"), UpdateAndCheckPlaysTheTree());

		Tree->InputKind = EUAFAnimTreeInputKind::Modifier;
		Tree->IncrementCompileCounter();
		TestFalse(TEXT("An Anim Tree node stops after a recompile gives its tree a Modifier Input node"), UpdateAndCheckPlaysTheTree());
		TestTrue(TEXT("An Anim Tree node outputs the empty pose for a modifier tree"),
			Root->GetNumChildren() == 1 && Root->GetChildAt(0)->GetPostAnimOp() == FUAFNullAnimOp::Get());

		Tree->InputKind = EUAFAnimTreeInputKind::Standalone;
		Tree->IncrementCompileCounter();
		TestTrue(TEXT("An Anim Tree node plays its tree again after a recompile removes the Modifier Input node"), UpdateAndCheckPlaysTheTree());

		// A release of the last reference outside a live update context asserts.
		{
			FUAFAnimGraphUpdateContext Context(nullptr, &Instance, GCReferences, 0.0f);
			Root = nullptr;
		}

		return true;
	}

	IMPLEMENT_SIMPLE_AUTOMATION_TEST(FModifierTreeNode_RecompileRebuildsTheHostedTree, "Animation.UAF.AnimNode.ModifierTree.Recompile.RebuildsTheHostedTree", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

	// A recompile rebuilds the hosted tree of a Modifier Tree node, and the Anim Tree node that holds the tree.
	// The new Anim Tree node must be in the hosted mode.
	// Otherwise the Anim Tree node refuses the modifier tree, and the host has no Modifier Input node.
	// A recompile that removes the Modifier Input node makes the host pass its input through.
	bool FModifierTreeNode_RecompileRebuildsTheHostedTree::RunTest(const FString& InParameters)
	{
		AddExpectedMessagePlain(TEXT("A Modifier Tree node cannot play its anim tree"), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, 1);

		// The tree outputs the input of its host.
		// That input is a sequence player.
		const TStrongObjectPtr<UUAFAnimTree> Tree(NewObject<UUAFAnimTree>(GetTransientPackage(), NAME_None, RF_Transient));
		Tree->NodeDesc = FUAFAnimNodeDescEx::Make(TInstancedStruct<FUAFAnimNodeDesc>::Make<FUAFModifierInputNodeDesc>(), {});
		Tree->InputKind = EUAFAnimTreeInputKind::Modifier;

		FUAFModifierTreeNodeDesc Desc;
		Desc.AnimTree.SetConstantValue(Tree.Get());
		Desc.Input = TInstancedStruct<FUAFAnimNodeDesc>::Make<FUAFSequencePlayerNodeDesc>();

		FUAFAssetInstance Instance;
		FUAFAnimNodeReferenceCollector GCReferences;
		FUAFAnimNodePtr Root;
		{
			FUAFAnimGraphUpdateContext Context(nullptr, &Instance, GCReferences, 0.0f);
			Root = Desc.CreateInstance(Context);
		}

		const FUAFModifierTreeNode* Host = Cast<FUAFModifierTreeNode>(Root.GetReference());
		if (!TestNotNull(TEXT("The root is a Modifier Tree node"), Host))
		{
			FUAFAnimGraphUpdateContext Context(nullptr, &Instance, GCReferences, 0.0f);
			Root = nullptr;
			return false;
		}

		// Runs one update, and returns the root of the tree, or null when the host does not play the tree.
		// The child of the host is the Anim Tree node, and the child of the Anim Tree node is the root of the tree.
		// The Modifier Tree node hides the child accessors, so the lambda reads the child through the base node.
		const auto UpdateAndGetTreeRoot = [&Root, &Instance, &GCReferences, Host]() -> FUAFAnimNode*
		{
			FUAFAnimGraphUpdateContext Context(nullptr, &Instance, GCReferences, 0.0f);
			UpdateGraph(Context, *Root);

			const FUAFAnimNode* TreeNode = Host->IsPlayingTree() && Root->GetNumChildren() == 1 ? Root->GetChildAt(0).GetReference() : nullptr;
			return TreeNode != nullptr && TreeNode->GetNumChildren() == 1 ? TreeNode->GetChildAt(0).GetReference() : nullptr;
		};

		// Hold the first Modifier Input node, so the rebuilt Modifier Input node cannot reuse its address.
		FUAFAnimNodePtr FirstTreeRoot = UpdateAndGetTreeRoot();
		const FUAFModifierInputNode* FirstModifierInput = Cast<FUAFModifierInputNode>(FirstTreeRoot.GetReference());
		TestNotNull(TEXT("A Modifier Tree node plays a modifier tree"), FirstModifierInput);
		TestTrue(TEXT("The host reads the input of the Modifier Input node"), FirstModifierInput != nullptr && Host->GetTreeInput() == FirstModifierInput->GetInput());

		Tree->IncrementCompileCounter();
		const FUAFModifierInputNode* RebuiltModifierInput = Cast<FUAFModifierInputNode>(UpdateAndGetTreeRoot());
		TestNotNull(TEXT("A Modifier Tree node still plays its modifier tree after a recompile"), RebuiltModifierInput);
		TestTrue(TEXT("The recompile builds a new Modifier Input node"), RebuiltModifierInput != nullptr && RebuiltModifierInput != FirstModifierInput);
		TestTrue(TEXT("The host reads the input of the new Modifier Input node"), RebuiltModifierInput != nullptr && RebuiltModifierInput->GetInput() != nullptr && Host->GetTreeInput() == RebuiltModifierInput->GetInput());

		Tree->InputKind = EUAFAnimTreeInputKind::Standalone;
		Tree->IncrementCompileCounter();
		TestNull(TEXT("A Modifier Tree node passes its input through after a recompile removes the Modifier Input node"), UpdateAndGetTreeRoot());
		TestFalse(TEXT("A Modifier Tree node does not play a standalone tree"), Host->IsPlayingTree());

		// A release of the last reference outside a live update context asserts.
		{
			FUAFAnimGraphUpdateContext Context(nullptr, &Instance, GCReferences, 0.0f);
			FirstTreeRoot = nullptr;
			Root = nullptr;
		}

		return true;
	}

	IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAnimTree_InputKindTagMatchesThePickerFilter, "Animation.UAF.AnimNode.AnimTree.InputKind.TagMatchesThePickerFilter", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

	// The asset picker of the Modifier Tree node shows only the trees whose tag matches the picker filter.
	// GetInputKind reads the same tag.
	// The test reads the tag that the engine writes for a live tree.
	// A change to the property name or to the tag format then fails this test.
	bool FAnimTree_InputKindTagMatchesThePickerFilter::RunTest(const FString& InParameters)
	{
		const TStrongObjectPtr<UUAFAnimTree> Tree = MakeTree(EUAFAnimTreeInputKind::Standalone);

		for (const EUAFAnimTreeInputKind InputKind : { EUAFAnimTreeInputKind::Standalone, EUAFAnimTreeInputKind::Modifier, EUAFAnimTreeInputKind::Invalid })
		{
			Tree->InputKind = InputKind;
			const FAssetData AssetData(Tree.Get());
			TestTrue(FString::Printf(TEXT("GetInputKind reads the tag of a tree with the kind %d"), static_cast<int32>(InputKind)),
				UUAFAnimTree::GetInputKind(AssetData) == InputKind);
		}

		Tree->InputKind = EUAFAnimTreeInputKind::Modifier;
		const FAssetData AssetData(Tree.Get());
		const FName TagName = GET_MEMBER_NAME_CHECKED(UUAFAnimTree, InputKind);
		FString TagValue;
		if (!TestTrue(TEXT("A tree has the input kind tag"), AssetData.GetTagValue(TagName, TagValue)))
		{
			return false;
		}

		const FProperty* AnimTreeProperty = FUAFModifierTreeNodeDesc::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FUAFModifierTreeNodeDesc, AnimTree));
		if (!TestNotNull(TEXT("The Modifier Tree desc has the AnimTree property"), AnimTreeProperty))
		{
			return false;
		}

		TestEqual(TEXT("The picker filter of the Modifier Tree node matches the tag of a modifier tree"),
			AnimTreeProperty->GetMetaData(TEXT("RequiredAssetDataTags")), FString::Printf(TEXT("%s=%s"), *TagName.ToString(), *TagValue));

		return true;
	}

	IMPLEMENT_SIMPLE_AUTOMATION_TEST(FModifierTree_IsModifierChainAcceptsOnlyAChain, "Animation.UAF.AnimNode.ModifierTree.IsModifierChain.AcceptsOnlyAChain", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

	// A Modifier Tree node needs exactly one Modifier Input node, and that node must update in every frame.
	// Only a chain of modifiers that ends at a Modifier Input node gives this.
	// Each modifier wraps its only input, so the chain has one path to the Modifier Input node.
	bool FModifierTree_IsModifierChainAcceptsOnlyAChain::RunTest(const FString& InParameters)
	{
		const TInstancedStruct<FUAFAnimNodeDesc> SequencePlayerDesc = TInstancedStruct<FUAFAnimNodeDesc>::Make<FUAFSequencePlayerNodeDesc>();

		TestTrue(TEXT("A Modifier Input alone is a modifier chain"), IsModifierChain(MakeModifierInputDesc()));
		TestTrue(TEXT("Two modifiers over a Modifier Input are a modifier chain"), IsModifierChain(MakeModifierDesc(MakeModifierDesc(MakeModifierInputDesc()))));

		// A nested Modifier Tree node is a modifier.
		// The input of the nested Modifier Tree node holds the Modifier Input node of the outer tree.
		TInstancedStruct<FUAFAnimNodeDesc> NestedHostDesc = TInstancedStruct<FUAFAnimNodeDesc>::Make<FUAFModifierTreeNodeDesc>();
		NestedHostDesc.GetMutable<FUAFModifierTreeNodeDesc>().Input = MakeModifierInputDesc();
		TestTrue(TEXT("A nested Modifier Tree node over a Modifier Input is a modifier chain"), IsModifierChain(MakeModifierDesc(NestedHostDesc)));

		TestFalse(TEXT("An empty desc is not a modifier chain"), IsModifierChain(TInstancedStruct<FUAFAnimNodeDesc>()));
		TestFalse(TEXT("A sequence player is not a modifier chain"), IsModifierChain(SequencePlayerDesc));
		TestFalse(TEXT("A modifier over a sequence player is not a modifier chain"), IsModifierChain(MakeModifierDesc(SequencePlayerDesc)));
		TestFalse(TEXT("A modifier with no input is not a modifier chain"), IsModifierChain(MakeModifierDesc(TInstancedStruct<FUAFAnimNodeDesc>())));

		return true;
	}

	IMPLEMENT_SIMPLE_AUTOMATION_TEST(FModifierTreeNode_PassesThroughATreeThatIsNotAModifierChain, "Animation.UAF.AnimNode.ModifierTree.Runtime.PassesThroughATreeThatIsNotAModifierChain", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

	// Cooked data holds only trees that the compile accepted.
	// In the editor, the nodes of a tree can change while the input kind stays the same.
	// So the Modifier Tree node checks the chain itself when it builds the tree.
	// The Modifier Tree node also passes its input through when the tree builds no Modifier Input node.
	// Only the chain check rejects a Modifier Input node off the chain, for example under a blend.
	bool FModifierTreeNode_PassesThroughATreeThatIsNotAModifierChain::RunTest(const FString& InParameters)
	{
		AddExpectedMessagePlain(TEXT("the anim tree is not a chain of modifiers"), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, 1);

		const TStrongObjectPtr<UUAFAnimTree> Tree = MakeTree(EUAFAnimTreeInputKind::Modifier, MakeModifierDesc(MakeModifierInputDesc()));

		FUAFModifierTreeNodeDesc Desc;
		Desc.AnimTree.SetConstantValue(Tree.Get());
		Desc.Input = TInstancedStruct<FUAFAnimNodeDesc>::Make<FUAFSequencePlayerNodeDesc>();

		FUAFAssetInstance Instance;
		FUAFAnimNodeReferenceCollector GCReferences;
		FUAFAnimNodePtr Root;
		{
			FUAFAnimGraphUpdateContext Context(nullptr, &Instance, GCReferences, 0.0f);
			Root = Desc.CreateInstance(Context);
		}

		const FUAFModifierTreeNode* Host = Cast<FUAFModifierTreeNode>(Root.GetReference());
		if (!TestNotNull(TEXT("The root is a Modifier Tree node"), Host))
		{
			FUAFAnimGraphUpdateContext Context(nullptr, &Instance, GCReferences, 0.0f);
			Root = nullptr;
			return false;
		}

		const auto Update = [&Root, &Instance, &GCReferences]()
		{
			FUAFAnimGraphUpdateContext Context(nullptr, &Instance, GCReferences, 0.0f);
			UpdateGraph(Context, *Root);
		};

		Update();
		TestTrue(TEXT("A Modifier Tree node plays a modifier chain"), Host->IsPlayingTree());
		TestNotNull(TEXT("A Modifier Tree node reads the input of the Modifier Input"), Host->GetTreeInput());

		// A recompile replaces the Modifier Input node with a sequence player, and keeps the Modifier input kind.
		// The built nodes refer to the old descs, so a compile replaces the nodes and increments the counter together.
		// The new counter makes the host build its child again and check the new nodes.
		Tree->NodeDesc = FUAFAnimNodeDescEx::Make(MakeModifierDesc(TInstancedStruct<FUAFAnimNodeDesc>::Make<FUAFSequencePlayerNodeDesc>()), {});
		Tree->IncrementCompileCounter();
		Update();
		TestFalse(TEXT("A Modifier Tree node does not play a tree that is not a modifier chain"), Host->IsPlayingTree());
		TestNull(TEXT("A Modifier Tree node that passes its input through has no tree input"), Host->GetTreeInput());

		// A second update keeps the pass-through, and does not warn again.
		Update();
		TestFalse(TEXT("A Modifier Tree node keeps its pass-through"), Host->IsPlayingTree());

		// A release of the last reference outside a live update context asserts.
		{
			FUAFAnimGraphUpdateContext Context(nullptr, &Instance, GCReferences, 0.0f);
			Root = nullptr;
		}

		return true;
	}
}

#endif // WITH_DEV_AUTOMATION_TESTS && WITH_EDITOR
