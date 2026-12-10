// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS && WITH_EDITOR

#include "AnimNode/UAFAnimTreeEdGraph.h"
#include "AnimNode/UAFAnimTreeEdGraphNode.h"
#include "AnimNode/UAFAnimTreeEdGraphOutputNode.h"
#include "AnimNode/UAFAnimTreeEdGraphSchema.h"
#include "AnimNode/UAFAnimTreeGraphTypes.h"
#include "AnimNode/UAFAnimTreeGraphUtils.h"
#include "AnimNode/UAFAnimTree_EditorData.h"
#include "AnimNode/UAFRunAnimNodeComponent.h"
#include "AssetRegistry/AssetData.h"
#include "AssetRegistry/IAssetRegistry.h"
#include "BindableValue/UAFBindableTypes.h"
#include "BindableValue/UAFPropertyBinding.h"
#include "Component/AnimNextComponent.h"
#include "Containers/Ticker.h"
#include "Curves/CurveLinearColor.h"
#include "Curves/CurveVector.h"
#include "EdGraph/EdGraphPin.h"
#include "EdGraph/EdGraphSchema.h"
#include "Kismet2/CompilerResultsLog.h"
#include "Logging/TokenizedMessage.h"
#include "Misc/MemStack.h"
#include "Misc/ScopeExit.h"
#include "StructUtils/InstancedStruct.h"
#include "UAF/AnimNodeCore/UAFAnimNodeDesc.h"
#include "UAF/AnimNodeCore/UAFAnimNodeDescEx.h"
#include "UAF/AnimNodeCore/UAFAnimNodeReferenceCollector.h"
#include "UAF/AnimNodeCore/UAFAnimNodeUpdate.h"
#include "UAF/AnimNodeCore/UAFAnimTree.h"
#include "UAF/AnimNodeCore/UAFModifierAnimNodeDesc.h"
#include "UAF/AnimNodes/UAFAnimTreeNode.h"
#include "UAF/AnimNodes/UAFModifierInputNode.h"
#include "UAF/AnimNodes/UAFModifierTreeNode.h"
#include "UAF/AnimNodes/UAFScalePlayRateNode.h"
#include "UAF/AnimNodes/UAFSequencePlayerNode.h"
#include "UAF/AnimNodes/UAFTwoWayBlendNode.h"
#include "UAF/AnimTree/UAFAnimTreeGraphEditorUtils.h"
#include "UAF/UAFAssetData.h"
#include "UAF/UAFAssetFactory.h"
#include "UAF/Viewport/UAFAnimNodeViewportController.h"
#include "UAFAnimNodeDescFactory.h"
#include "UAFAnimTreeTestHelpers.h"
#include "UAFAnimTreeTestUtils.h"
#include "UObject/GarbageCollection.h"
#include "UObject/ObjectSaveContext.h"
#include "UObject/Package.h"
#include "UObject/UObjectGlobals.h"
#include "UObject/WeakObjectPtrTemplates.h"

// Tests the editor half of the Modifier Tree node.
// The editor half is the compile that classifies an anim tree, the checks that refuse a tree in a node that cannot play it, the pickers, the asset factory and the preview.
// The UAFAnimNode low level tests cover the runtime half.
namespace UE::UAF::AnimNode::Tests::ModifierTree
{
	// A unity build merges the test files of this suite into one translation unit.
	// So the helpers live in their own namespace, and use names that the sibling files do not use.

	using namespace UE::UAF::UncookedOnly::AnimTreeGraph;

	struct FModifierCompileResult
	{
		bool bSucceeded = false;
		int32 NumErrors = 0;
		int32 NumWarnings = 0;
	};

	static FModifierCompileResult CompileModifierTestTree(FTestAnimTree& Tree, ECompileReason Reason = ECompileReason::Compile)
	{
		FCompilerResultsLog Log;
		Log.SetSilentMode(true);

		FModifierCompileResult Result;
		Result.bSucceeded = CompileGraphToNodeDesc(*Tree.Graph, *Tree.Asset, Log, Reason);

		// As the editor bake does, so that a live Anim Tree node rebuilds its subtree.
		Tree.Asset->IncrementCompileCounter();
		Result.NumErrors = Log.NumErrors;
		Result.NumWarnings = Log.NumWarnings;
		return Result;
	}

	static int32 CountNodeMessages(const UUAFAnimTreeEdGraphNode& Node, EMessageSeverity::Type Severity)
	{
		int32 Count = 0;
		for (const FUAFAnimTreeNodeMessage& Message : Node.GetCompilerMessages())
		{
			if (Message.Severity == Severity)
			{
				++Count;
			}
		}

		return Count;
	}

	using ::UE::UAF::Tests::MakeAnimTreeOfKind;

	static const TCHAR* LexInputKind(EUAFAnimTreeInputKind InputKind)
	{
		switch (InputKind)
		{
		case EUAFAnimTreeInputKind::Standalone:
			return TEXT("Standalone");
		case EUAFAnimTreeInputKind::Modifier:
			return TEXT("Modifier");
		case EUAFAnimTreeInputKind::Invalid:
			return TEXT("Invalid");
		default:
			return TEXT("Unknown");
		}
	}

	static bool TestInputKind(FAutomationTestBase& Test, const TCHAR* Description, const UUAFAnimTree& Tree, EUAFAnimTreeInputKind Expected)
	{
		return Test.TestTrue(FString::Printf(TEXT("%s (expected %s, got %s)"), Description, LexInputKind(Expected), LexInputKind(Tree.InputKind)),
			Tree.InputKind == Expected);
	}

	static const UScriptStruct* GetNodeDescStruct(const UUAFAnimTreeEdGraphNode* Node)
	{
		return Node != nullptr ? Node->NodeData.GetScriptStruct() : nullptr;
	}

	// Builds, updates and destroys a graph from a root desc.
	// A node can only be built and destroyed under a live update context.
	// An interface query takes its visitor stack from the mem stack, so the scope holds a mark.
	struct FModifierTestRuntime
	{
		FMemMark Mark;
		FUAFAnimNodeReferenceCollector GCReferences;
		TInstancedStruct<FUAFAnimNodeDesc> RootDesc;
		FUAFAnimNodePtr Root;

		FModifierTestRuntime()
			: Mark(FMemStack::Get())
		{
		}

		~FModifierTestRuntime()
		{
			// A release of the last reference outside a live update context asserts.
			FUAFAnimGraphUpdateContext Context(nullptr, nullptr, GCReferences, 0.0f);
			Root = nullptr;
		}

		void Build()
		{
			FUAFAnimGraphUpdateContext Context(nullptr, nullptr, GCReferences, 0.0f);
			Root = RootDesc.Get().CreateInstance(Context);
		}

		void Update()
		{
			FUAFAnimGraphUpdateContext Context(nullptr, nullptr, GCReferences, 0.033f);
			UpdateGraph(Context, *Root);
		}

		FUAFModifierTreeNode* GetHost() const
		{
			return Cast<FUAFModifierTreeNode>(Root.GetReference());
		}
	};

	static TInstancedStruct<FUAFAnimNodeDesc> MakeHostDesc(UUAFAnimTree* Tree, const TInstancedStruct<FUAFAnimNodeDesc>& Input = TInstancedStruct<FUAFAnimNodeDesc>())
	{
		TInstancedStruct<FUAFAnimNodeDesc> HostDesc;
		FUAFModifierTreeNodeDesc& Desc = HostDesc.InitializeAs<FUAFModifierTreeNodeDesc>();
		Desc.AnimTree.SetConstantValue(Tree);
		Desc.Input = Input;
		return HostDesc;
	}

	// Runs the core ticker once, which runs the asset registry tag check that the editor module queues.
	static void TickCoreTicker()
	{
		FTSTicker::GetCoreTicker().Tick(0.0f);
	}

	// A test anim tree that the asset registry knows, with the Standalone kind in its tag.
	// Only an asset has a registry entry, so the tree lives in a package that is not transient.
	struct FRegisteredTestAnimTree : public FTestAnimTree
	{
		IAssetRegistry& AssetRegistry;
		UPackage* Package = nullptr;

		explicit FRegisteredTestAnimTree(IAssetRegistry& InAssetRegistry)
			: AssetRegistry(InAssetRegistry)
		{
			Package = CreatePackage(*FString::Printf(TEXT("/Temp/UAFTests/RegisteredAnimTree_%s"), *FGuid::NewGuid().ToString()));
			Asset->Rename(nullptr, Package, REN_DontCreateRedirectors | REN_NonTransactional);
			Asset->ClearFlags(RF_Transient);
			Asset->SetFlags(RF_Public | RF_Standalone);
			AssetRegistry.AssetCreated(Asset);

			// AssetCreated only broadcasts, so a tag update makes the registry entry.
			AssetRegistry.AssetUpdateTags(Asset, EAssetRegistryTagsCaller::Fast);
		}

		~FRegisteredTestAnimTree()
		{
			// PackageDeleted removes the registry entry, and AssetDeleted only broadcasts.
			AssetRegistry.AssetDeleted(Asset);
			AssetRegistry.PackageDeleted(Package);
			Asset->ClearFlags(RF_Public | RF_Standalone);
			Asset->MarkAsGarbage();
		}

		// Returns false when the registry has no entry for the tree.
		bool TryGetRegistryKind(EUAFAnimTreeInputKind& OutKind) const
		{
			FAssetData AssetData;
			if (AssetRegistry.TryGetAssetByObjectPath(FSoftObjectPath(Asset), AssetData) != UE::AssetRegistry::EExists::Exists)
			{
				return false;
			}

			OutKind = UUAFAnimTree::GetInputKind(AssetData);
			return true;
		}
	};

	static bool TestRegistryKind(FAutomationTestBase& Test, const TCHAR* Description, const FRegisteredTestAnimTree& Tree, EUAFAnimTreeInputKind Expected)
	{
		EUAFAnimTreeInputKind RegistryKind = EUAFAnimTreeInputKind::Invalid;
		if (!Test.TestTrue(FString::Printf(TEXT("%s (the registry has an entry)"), Description), Tree.TryGetRegistryKind(RegistryKind)))
		{
			return false;
		}

		return Test.TestTrue(FString::Printf(TEXT("%s (expected %s, got %s)"), Description, LexInputKind(Expected), LexInputKind(RegistryKind)),
			RegistryKind == Expected);
	}

	//////////////////////////////////////////////////////////////////////////
	// Classification

	IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAnimTreeModifier_NoModifierInputIsStandalone, "Animation.AnimNext.Editor.AnimTree.Modifier.Classification.NoModifierInputIsStandalone", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

	bool FAnimTreeModifier_NoModifierInputIsStandalone::RunTest(const FString& InParameters)
	{
		FTestAnimTree Tree;
		UUAFAnimTreeEdGraphNode* Leaf = AddNode(*Tree.Graph, FUAFSequencePlayerNodeDesc());
		Link(*Leaf, Tree.GetOutputNodePin());

		// A stale value from an earlier compile must not survive.
		Tree.Asset->InputKind = EUAFAnimTreeInputKind::Modifier;

		const FModifierCompileResult Result = CompileModifierTestTree(Tree);

		TestTrue(TEXT("A tree without a Modifier Input node compiles"), Result.bSucceeded);
		TestEqual(TEXT("A tree without a Modifier Input node reports nothing"), Result.NumErrors + Result.NumWarnings, 0);
		TestInputKind(*this, TEXT("A tree without a Modifier Input node is standalone"), *Tree.Asset, EUAFAnimTreeInputKind::Standalone);
		return true;
	}

	IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAnimTreeModifier_OneModifierInputIsModifier, "Animation.AnimNext.Editor.AnimTree.Modifier.Classification.OneModifierInputIsModifier", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

	bool FAnimTreeModifier_OneModifierInputIsModifier::RunTest(const FString& InParameters)
	{
		FTestAnimTree Tree;
		UUAFAnimTreeEdGraphNode* ModifierInput = AddNode(*Tree.Graph, FUAFModifierInputNodeDesc());
		UUAFAnimTreeEdGraphNode* Scale = AddNode(*Tree.Graph, FUAFScalePlayRateNodeDesc());
		Link(*ModifierInput, Scale->GetInputPin(GET_MEMBER_NAME_CHECKED(FUAFModifierAnimNodeDesc, Input)));
		Link(*Scale, Tree.GetOutputNodePin());

		const FModifierCompileResult Result = CompileModifierTestTree(Tree);

		TestTrue(TEXT("A tree that reads its input compiles"), Result.bSucceeded);
		TestEqual(TEXT("A tree that reads its input reports nothing"), Result.NumErrors + Result.NumWarnings, 0);
		TestInputKind(*this, TEXT("A tree that reads its input is a modifier tree"), *Tree.Asset, EUAFAnimTreeInputKind::Modifier);
		return true;
	}

	IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAnimTreeModifier_TwoModifierInputsAreAnError, "Animation.AnimNext.Editor.AnimTree.Modifier.Classification.TwoModifierInputsAreAnError", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

	bool FAnimTreeModifier_TwoModifierInputsAreAnError::RunTest(const FString& InParameters)
	{
		// An anim tree can have only one Modifier Input node.
		// The second one gets the error, so the first one stays clean.
		FTestAnimTree Tree;
		UUAFAnimTreeEdGraphNode* Blend = AddNode(*Tree.Graph, FUAFTwoWayBlendDesc());
		UUAFAnimTreeEdGraphNode* FirstReader = AddNode(*Tree.Graph, FUAFModifierInputNodeDesc());
		UUAFAnimTreeEdGraphNode* SecondReader = AddNode(*Tree.Graph, FUAFModifierInputNodeDesc());
		Link(*FirstReader, Blend->GetInputPin(GET_MEMBER_NAME_CHECKED(FUAFTwoWayBlendDesc, InputA)));
		Link(*SecondReader, Blend->GetInputPin(GET_MEMBER_NAME_CHECKED(FUAFTwoWayBlendDesc, InputB)));
		Link(*Blend, Tree.GetOutputNodePin());

		const FModifierCompileResult Result = CompileModifierTestTree(Tree);

		TestFalse(TEXT("Two Modifier Input nodes fail the compile"), Result.bSucceeded);
		TestEqual(TEXT("The compile reports one error"), Result.NumErrors, 1);
		TestEqual(TEXT("The first Modifier Input node has no message"), FirstReader->GetCompilerMessages().Num(), 0);
		TestEqual(TEXT("The second Modifier Input node has the error"), CountNodeMessages(*SecondReader, EMessageSeverity::Error), 1);
		TestInputKind(*this, TEXT("A tree with two Modifier Input nodes is invalid"), *Tree.Asset, EUAFAnimTreeInputKind::Invalid);
		return true;
	}

	IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAnimTreeModifier_ModifierInputOffTheChainIsInvalid, "Animation.AnimNext.Editor.AnimTree.Modifier.Classification.ModifierInputOffTheChainIsInvalid", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

	bool FAnimTreeModifier_ModifierInputOffTheChainIsInvalid::RunTest(const FString& InParameters)
	{
		// A blend is not a modifier, so a Modifier Input node under a blend is not at the end of a modifier chain.
		{
			FTestAnimTree Tree;
			UUAFAnimTreeEdGraphNode* Blend = AddNode(*Tree.Graph, FUAFTwoWayBlendDesc());
			UUAFAnimTreeEdGraphNode* ModifierInput = AddNode(*Tree.Graph, FUAFModifierInputNodeDesc());
			Link(*ModifierInput, Blend->GetInputPin(GET_MEMBER_NAME_CHECKED(FUAFTwoWayBlendDesc, InputA)));
			Link(*AddNode(*Tree.Graph, FUAFSequencePlayerNodeDesc()), Blend->GetInputPin(GET_MEMBER_NAME_CHECKED(FUAFTwoWayBlendDesc, InputB)));
			Link(*Blend, Tree.GetOutputNodePin());

			const FModifierCompileResult Result = CompileModifierTestTree(Tree);

			TestFalse(TEXT("A Modifier Input node under a blend fails the compile"), Result.bSucceeded);
			TestEqual(TEXT("The compile reports one error"), Result.NumErrors, 1);
			TestEqual(TEXT("The Modifier Input node under a blend has the error"), CountNodeMessages(*ModifierInput, EMessageSeverity::Error), 1);
			TestInputKind(*this, TEXT("A tree with a Modifier Input node under a blend is invalid"), *Tree.Asset, EUAFAnimTreeInputKind::Invalid);
		}

		// A blend in the middle of the chain also breaks the chain.
		{
			FTestAnimTree Tree;
			UUAFAnimTreeEdGraphNode* Scale = AddNode(*Tree.Graph, FUAFScalePlayRateNodeDesc());
			UUAFAnimTreeEdGraphNode* Blend = AddNode(*Tree.Graph, FUAFTwoWayBlendDesc());
			UUAFAnimTreeEdGraphNode* ModifierInput = AddNode(*Tree.Graph, FUAFModifierInputNodeDesc());
			Link(*ModifierInput, Blend->GetInputPin(GET_MEMBER_NAME_CHECKED(FUAFTwoWayBlendDesc, InputA)));
			Link(*AddNode(*Tree.Graph, FUAFSequencePlayerNodeDesc()), Blend->GetInputPin(GET_MEMBER_NAME_CHECKED(FUAFTwoWayBlendDesc, InputB)));
			Link(*Blend, Scale->GetInputPin(GET_MEMBER_NAME_CHECKED(FUAFModifierAnimNodeDesc, Input)));
			Link(*Scale, Tree.GetOutputNodePin());

			const FModifierCompileResult Result = CompileModifierTestTree(Tree);

			TestFalse(TEXT("A blend in the chain fails the compile"), Result.bSucceeded);
			TestEqual(TEXT("The compile reports one error"), Result.NumErrors, 1);
			TestEqual(TEXT("The Modifier Input node after a blend in the chain has the error"), CountNodeMessages(*ModifierInput, EMessageSeverity::Error), 1);
			TestInputKind(*this, TEXT("A tree with a blend in the chain is invalid"), *Tree.Asset, EUAFAnimTreeInputKind::Invalid);
		}

		return true;
	}

	IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAnimTreeModifier_UnreachedModifierInputWarnsAndIsNotCounted, "Animation.AnimNext.Editor.AnimTree.Modifier.Classification.UnreachedModifierInputWarnsAndIsNotCounted", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

	bool FAnimTreeModifier_UnreachedModifierInputWarnsAndIsNotCounted::RunTest(const FString& InParameters)
	{
		// A Modifier Input node that the output does not reach makes no modifier tree.
		{
			FTestAnimTree Tree;
			UUAFAnimTreeEdGraphNode* Leaf = AddNode(*Tree.Graph, FUAFSequencePlayerNodeDesc());
			Link(*Leaf, Tree.GetOutputNodePin());
			UUAFAnimTreeEdGraphNode* Unreached = AddNode(*Tree.Graph, FUAFModifierInputNodeDesc());

			const FModifierCompileResult Result = CompileModifierTestTree(Tree);

			TestTrue(TEXT("An unreached Modifier Input node does not fail the compile"), Result.bSucceeded);
			TestEqual(TEXT("The compile reports one warning"), Result.NumWarnings, 1);
			TestEqual(TEXT("The unreached Modifier Input node has the warning"), CountNodeMessages(*Unreached, EMessageSeverity::Warning), 1);
			TestInputKind(*this, TEXT("An unreached Modifier Input node is not counted"), *Tree.Asset, EUAFAnimTreeInputKind::Standalone);
		}

		// An unreached second Modifier Input node cannot make the tree invalid.
		{
			FTestAnimTree Tree;
			Link(*AddNode(*Tree.Graph, FUAFModifierInputNodeDesc()), Tree.GetOutputNodePin());
			UUAFAnimTreeEdGraphNode* Unreached = AddNode(*Tree.Graph, FUAFModifierInputNodeDesc());

			const FModifierCompileResult Result = CompileModifierTestTree(Tree);

			TestTrue(TEXT("An unreached second Modifier Input node does not fail the compile"), Result.bSucceeded);
			TestEqual(TEXT("The unreached second Modifier Input node has the warning"), CountNodeMessages(*Unreached, EMessageSeverity::Warning), 1);
			TestInputKind(*this, TEXT("An unreached second Modifier Input node is not counted"), *Tree.Asset, EUAFAnimTreeInputKind::Modifier);
		}

		return true;
	}

	IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAnimTreeModifier_DisabledModifierInputIsNotCounted, "Animation.AnimNext.Editor.AnimTree.Modifier.Classification.DisabledModifierInputIsNotCounted", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

	bool FAnimTreeModifier_DisabledModifierInputIsNotCounted::RunTest(const FString& InParameters)
	{
		// A disabled leaf produces no pose, so it reads no input.
		{
			FTestAnimTree Tree;
			UUAFAnimTreeEdGraphNode* ModifierInput = AddNode(*Tree.Graph, FUAFModifierInputNodeDesc());
			ModifierInput->SetEnabledState(ENodeEnabledState::Disabled);
			Link(*ModifierInput, Tree.GetOutputNodePin());

			CompileModifierTestTree(Tree);

			TestInputKind(*this, TEXT("A disabled Modifier Input node is not counted"), *Tree.Asset, EUAFAnimTreeInputKind::Standalone);
		}

		// A disabled node passes its first child through, so a Modifier Input node below it is still reached.
		{
			FTestAnimTree Tree;
			UUAFAnimTreeEdGraphNode* Scale = AddNode(*Tree.Graph, FUAFScalePlayRateNodeDesc());
			Scale->SetEnabledState(ENodeEnabledState::Disabled);
			Link(*AddNode(*Tree.Graph, FUAFModifierInputNodeDesc()), Scale->GetInputPin(GET_MEMBER_NAME_CHECKED(FUAFModifierAnimNodeDesc, Input)));
			Link(*Scale, Tree.GetOutputNodePin());

			CompileModifierTestTree(Tree);

			TestInputKind(*this, TEXT("A Modifier Input node below a disabled node is counted"), *Tree.Asset, EUAFAnimTreeInputKind::Modifier);
		}

		return true;
	}

	IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAnimTreeModifier_RecompileUpdatesTheKind, "Animation.AnimNext.Editor.AnimTree.Modifier.Classification.RecompileUpdatesTheKind", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

	bool FAnimTreeModifier_RecompileUpdatesTheKind::RunTest(const FString& InParameters)
	{
		FTestAnimTree Tree;
		UUAFAnimTreeEdGraphNode* ModifierInput = AddNode(*Tree.Graph, FUAFModifierInputNodeDesc());
		Link(*ModifierInput, Tree.GetOutputNodePin());

		CompileModifierTestTree(Tree);
		TestInputKind(*this, TEXT("The first compile makes a modifier tree"), *Tree.Asset, EUAFAnimTreeInputKind::Modifier);

		Tree.GetOutputNodePin()->BreakAllPinLinks();
		CompileModifierTestTree(Tree);
		TestInputKind(*this, TEXT("A compile without the Modifier Input node makes a standalone tree"), *Tree.Asset, EUAFAnimTreeInputKind::Standalone);

		UUAFAnimTreeEdGraphNode* Blend = AddNode(*Tree.Graph, FUAFTwoWayBlendDesc());
		Link(*ModifierInput, Blend->GetInputPin(GET_MEMBER_NAME_CHECKED(FUAFTwoWayBlendDesc, InputA)));
		Link(*AddNode(*Tree.Graph, FUAFSequencePlayerNodeDesc()), Blend->GetInputPin(GET_MEMBER_NAME_CHECKED(FUAFTwoWayBlendDesc, InputB)));
		Link(*Blend, Tree.GetOutputNodePin());
		CompileModifierTestTree(Tree);
		TestInputKind(*this, TEXT("A compile with the Modifier Input node under a blend makes an invalid tree"), *Tree.Asset, EUAFAnimTreeInputKind::Invalid);

		return true;
	}

	IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAnimTreeModifier_DroppedConnectedModifierInputWarnsAndIsNotCounted, "Animation.AnimNext.Editor.AnimTree.Modifier.Classification.DroppedConnectedModifierInputWarnsAndIsNotCounted", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

	bool FAnimTreeModifier_DroppedConnectedModifierInputWarnsAndIsNotCounted::RunTest(const FString& InParameters)
	{
		// A disabled node passes only its first input through.
		// So the compile drops a Modifier Input node on its second input, although the Modifier Input node is connected.
		FTestAnimTree Tree;
		UUAFAnimTreeEdGraphNode* Blend = AddNode(*Tree.Graph, FUAFTwoWayBlendDesc());
		Blend->SetEnabledState(ENodeEnabledState::Disabled);
		UUAFAnimTreeEdGraphNode* ModifierInput = AddNode(*Tree.Graph, FUAFModifierInputNodeDesc());
		Link(*AddNode(*Tree.Graph, FUAFSequencePlayerNodeDesc()), Blend->GetInputPin(GET_MEMBER_NAME_CHECKED(FUAFTwoWayBlendDesc, InputA)));
		Link(*ModifierInput, Blend->GetInputPin(GET_MEMBER_NAME_CHECKED(FUAFTwoWayBlendDesc, InputB)));
		Link(*Blend, Tree.GetOutputNodePin());

		const FModifierCompileResult Result = CompileModifierTestTree(Tree);

		TestTrue(TEXT("A dropped Modifier Input node does not fail the compile"), Result.bSucceeded);
		TestInputKind(*this, TEXT("A dropped Modifier Input node is not counted"), *Tree.Asset, EUAFAnimTreeInputKind::Standalone);

		if (TestEqual(TEXT("The dropped Modifier Input node has one warning"), CountNodeMessages(*ModifierInput, EMessageSeverity::Warning), 1))
		{
			// The node is connected, so the warning must not say that the node is not connected.
			TestTrue(TEXT("The warning says that the compiled tree does not contain the node"),
				ModifierInput->GetCompilerMessages()[0].Message.Contains(TEXT("not part of the compiled tree")));
		}

		return true;
	}

	IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAnimTreeModifier_KindHoldsWithAnUnrelatedError, "Animation.AnimNext.Editor.AnimTree.Modifier.Classification.KindHoldsWithAnUnrelatedError", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

	bool FAnimTreeModifier_KindHoldsWithAnUnrelatedError::RunTest(const FString& InParameters)
	{
		// The inner Modifier Tree node plays a standalone tree.
		// That is a compile error that has nothing to do with the Modifier Input node.
		// The inner Modifier Tree node is a modifier, so the chain continues into its input.
		FTestAnimTree Tree;
		FUAFModifierTreeNodeDesc InnerHostDesc;
		InnerHostDesc.AnimTree.SetConstantValue(MakeAnimTreeOfKind(EUAFAnimTreeInputKind::Standalone));
		UUAFAnimTreeEdGraphNode* InnerHost = AddNode(*Tree.Graph, InnerHostDesc);
		Link(*AddNode(*Tree.Graph, FUAFModifierInputNodeDesc()), InnerHost->GetInputPin(GET_MEMBER_NAME_CHECKED(FUAFModifierAnimNodeDesc, Input)));
		Link(*InnerHost, Tree.GetOutputNodePin());

		const FModifierCompileResult Result = CompileModifierTestTree(Tree);

		TestFalse(TEXT("The unrelated error fails the compile"), Result.bSucceeded);
		TestEqual(TEXT("The compile reports one error"), Result.NumErrors, 1);
		TestEqual(TEXT("The inner Modifier Tree node has the unrelated error"), CountNodeMessages(*InnerHost, EMessageSeverity::Error), 1);
		TestInputKind(*this, TEXT("The kind holds with an unrelated error"), *Tree.Asset, EUAFAnimTreeInputKind::Modifier);
		return true;
	}

	IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAnimTreeModifier_InputKindChangeIsBroadcast, "Animation.AnimNext.Editor.AnimTree.Modifier.Classification.InputKindChangeIsBroadcast", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

	bool FAnimTreeModifier_InputKindChangeIsBroadcast::RunTest(const FString& InParameters)
	{
		// The preview and the asset registry tag follow the kind through this event, so the event must fire only on a change.
		FTestAnimTree Tree;
		UUAFAnimTreeEdGraphNode* ModifierInput = AddNode(*Tree.Graph, FUAFModifierInputNodeDesc());
		Link(*AddNode(*Tree.Graph, FUAFSequencePlayerNodeDesc()), Tree.GetOutputNodePin());

		int32 NumBroadcasts = 0;
		const UUAFAnimTree* BroadcastTree = nullptr;
		ECompileReason BroadcastReason = ECompileReason::Save;
		const FDelegateHandle Handle = FUAFAnimTreeGraphEditorHooks::OnInputKindChanged.AddLambda(
			[&NumBroadcasts, &BroadcastTree, &BroadcastReason](UUAFAnimTree& InAnimTree, ECompileReason InReason)
			{
				++NumBroadcasts;
				BroadcastTree = &InAnimTree;
				BroadcastReason = InReason;
			});

		ON_SCOPE_EXIT
		{
			FUAFAnimTreeGraphEditorHooks::OnInputKindChanged.Remove(Handle);
		};

		CompileModifierTestTree(Tree);
		TestEqual(TEXT("A compile that keeps the kind does not broadcast"), NumBroadcasts, 0);

		Tree.GetOutputNodePin()->BreakAllPinLinks();
		Link(*ModifierInput, Tree.GetOutputNodePin());
		CompileModifierTestTree(Tree);
		TestEqual(TEXT("A compile that changes the kind broadcasts once"), NumBroadcasts, 1);
		TestTrue(TEXT("The broadcast names the compiled tree"), BroadcastTree == Tree.Asset);
		TestTrue(TEXT("The broadcast of a direct compile has the Compile reason"), BroadcastReason == ECompileReason::Compile);

		CompileModifierTestTree(Tree);
		TestEqual(TEXT("A second compile with the same kind does not broadcast"), NumBroadcasts, 1);

		// The compile passes its reason on, so a listener can tell a save from a compile.
		Tree.GetOutputNodePin()->BreakAllPinLinks();
		CompileModifierTestTree(Tree, ECompileReason::Save);
		TestEqual(TEXT("A save bake that changes the kind broadcasts once"), NumBroadcasts, 2);
		TestTrue(TEXT("The broadcast of a save bake has the Save reason"), BroadcastReason == ECompileReason::Save);

		return true;
	}

	IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAnimTreeModifier_StaleRegistryTagIsBroadcast, "Animation.AnimNext.Editor.AnimTree.Modifier.Classification.StaleRegistryTagIsBroadcast", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

	bool FAnimTreeModifier_StaleRegistryTagIsBroadcast::RunTest(const FString& InParameters)
	{
		IAssetRegistry* AssetRegistry = IAssetRegistry::Get();
		if (!TestNotNull(TEXT("The asset registry exists"), AssetRegistry))
		{
			return false;
		}

		FRegisteredTestAnimTree Tree(*AssetRegistry);

		int32 NumBroadcasts = 0;
		const FDelegateHandle Handle = FUAFAnimTreeGraphEditorHooks::OnInputKindChanged.AddLambda(
			[&NumBroadcasts](UUAFAnimTree&, ECompileReason)
			{
				++NumBroadcasts;
			});

		ON_SCOPE_EXIT
		{
			FUAFAnimTreeGraphEditorHooks::OnInputKindChanged.Remove(Handle);
		};

		UUAFAnimTreeEdGraphNode* SequencePlayer = AddNode(*Tree.Graph, FUAFSequencePlayerNodeDesc());
		Link(*AddNode(*Tree.Graph, FUAFModifierInputNodeDesc()), Tree.GetOutputNodePin());
		CompileModifierTestTree(Tree);
		TestEqual(TEXT("A compile that changes the kind broadcasts once"), NumBroadcasts, 1);

		// A compile from RecompileVM writes the tags when it ends, but a direct compile does not.
		// The editor module checks the tag on the next tick.
		TestRegistryKind(*this, TEXT("The registry tag keeps the old kind until the next tick"), Tree, EUAFAnimTreeInputKind::Standalone);
		TickCoreTicker();
		TestRegistryKind(*this, TEXT("The editor writes the new kind to the registry tag"), Tree, EUAFAnimTreeInputKind::Modifier);

		// An undo restores the graph and the kind together, because the compile that changed them ran in the transaction of the edit.
		// The registry tag keeps the kind of the undone compile.
		Tree.GetOutputNodePin()->BreakAllPinLinks();
		Link(*SequencePlayer, Tree.GetOutputNodePin());
		Tree.Asset->InputKind = EUAFAnimTreeInputKind::Standalone;

		CompileModifierTestTree(Tree);
		TestEqual(TEXT("A compile broadcasts when the registry tag holds another kind"), NumBroadcasts, 2);
		TickCoreTicker();
		TestRegistryKind(*this, TEXT("The editor writes the restored kind to the registry tag"), Tree, EUAFAnimTreeInputKind::Standalone);

		CompileModifierTestTree(Tree);
		TestEqual(TEXT("A compile that matches the registry tag does not broadcast"), NumBroadcasts, 2);

		return true;
	}

	IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAnimTreeModifier_SaveRefreshesTheRegistryTagOnTheNextTick, "Animation.AnimNext.Editor.AnimTree.Modifier.AssetRegistry.SaveRefreshesTheRegistryTagOnTheNextTick", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

	bool FAnimTreeModifier_SaveRefreshesTheRegistryTagOnTheNextTick::RunTest(const FString& InParameters)
	{
		IAssetRegistry* AssetRegistry = IAssetRegistry::Get();
		if (!TestNotNull(TEXT("The asset registry exists"), AssetRegistry))
		{
			return false;
		}

		// An autosave bakes the graph in PreSave and writes no tags.
		FRegisteredTestAnimTree Tree(*AssetRegistry);
		Link(*AddNode(*Tree.Graph, FUAFModifierInputNodeDesc()), Tree.GetOutputNodePin());
		CompileModifierTestTree(Tree, ECompileReason::Save);
		TestInputKind(*this, TEXT("The save bake sets the new kind"), *Tree.Asset, EUAFAnimTreeInputKind::Modifier);

		TestRegistryKind(*this, TEXT("The registry tag keeps the old kind during the save"), Tree, EUAFAnimTreeInputKind::Standalone);
		TickCoreTicker();
		TestRegistryKind(*this, TEXT("The next tick writes the new kind to the registry tag"), Tree, EUAFAnimTreeInputKind::Modifier);
		return true;
	}

	IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAnimTreeModifier_RegistryTagCheckSkipsATreeDeletedBeforeTheTick, "Animation.AnimNext.Editor.AnimTree.Modifier.AssetRegistry.RegistryTagCheckSkipsATreeDeletedBeforeTheTick", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

	bool FAnimTreeModifier_RegistryTagCheckSkipsATreeDeletedBeforeTheTick::RunTest(const FString& InParameters)
	{
		IAssetRegistry* AssetRegistry = IAssetRegistry::Get();
		if (!TestNotNull(TEXT("The asset registry exists"), AssetRegistry))
		{
			return false;
		}

		// The compile changes the kind, so the editor module queues a check of the registry tag.
		// The test deletes the tree before the tick that runs the check.
		FSoftObjectPath AssetPath;
		TWeakObjectPtr<UUAFAnimTree> WeakTree;
		{
			FRegisteredTestAnimTree Tree(*AssetRegistry);
			Link(*AddNode(*Tree.Graph, FUAFModifierInputNodeDesc()), Tree.GetOutputNodePin());
			CompileModifierTestTree(Tree);
			TestTrue(TEXT("The compile leaves a stale registry tag for the queued check"), IsRegistryInputKindStale(*Tree.Asset));

			AssetPath = FSoftObjectPath(Tree.Asset);
			WeakTree = Tree.Asset;
		}

		// The garbage collection frees the tree.
		// The queued check then runs on a freed tree.
		// The queue holds a weak pointer, so the check skips the tree.
		// A raw pointer in the queue would read freed memory, and the test would crash.
		CollectGarbage(GARBAGE_COLLECTION_KEEPFLAGS);
		const bool bEvenIfGarbage = true;
		TestFalse(TEXT("The garbage collection frees the tree before the tick"), WeakTree.IsValid(bEvenIfGarbage));

		TickCoreTicker();

		// The destructor removed the registry entry, so this assert is a sanity check.
		// A refresh of the freed tree would add the entry again.
		FAssetData AssetData;
		TestFalse(TEXT("The check adds no registry entry for the freed tree"),
			AssetRegistry->TryGetAssetByObjectPath(AssetPath, AssetData) == UE::AssetRegistry::EExists::Exists);
		return true;
	}

	IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAnimTreeModifier_PreSaveBroadcastsTheSaveReason, "Animation.AnimNext.Editor.AnimTree.Modifier.AssetRegistry.PreSaveBroadcastsTheSaveReason", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

	bool FAnimTreeModifier_PreSaveBroadcastsTheSaveReason::RunTest(const FString& InParameters)
	{
		UUAFAnimTree* Asset = NewObject<UUAFAnimTree>(GetTransientPackage(), NAME_None, RF_Transient);
		UUAFAnimTree_EditorData* EditorData = NewObject<UUAFAnimTree_EditorData>(Asset, TEXT("EditorData"), RF_Transient);
		Asset->SetEditorData(EditorData);

		UUAFAnimTreeEdGraph* Graph = EditorData->GetOrCreateGraph();
		if (!TestNotNull(TEXT("The editor data has a graph"), Graph))
		{
			return false;
		}

		// PreSave bakes only a graph that changed since its last compile.
		Link(*AddNode(*Graph, FUAFModifierInputNodeDesc()), Graph->FindOutputNode()->GetInputPin());
		Graph->bModifiedSinceCompile = true;

		int32 NumBroadcasts = 0;
		ECompileReason BroadcastReason = ECompileReason::Compile;
		const FDelegateHandle Handle = FUAFAnimTreeGraphEditorHooks::OnInputKindChanged.AddLambda(
			[&NumBroadcasts, &BroadcastReason](UUAFAnimTree&, ECompileReason InReason)
			{
				++NumBroadcasts;
				BroadcastReason = InReason;
			});

		ON_SCOPE_EXIT
		{
			FUAFAnimTreeGraphEditorHooks::OnInputKindChanged.Remove(Handle);
		};

		FObjectSaveContextData SaveContextData;
		EditorData->PreSave(FObjectPreSaveContext(SaveContextData));

		TestInputKind(*this, TEXT("The PreSave bake sets the kind"), *Asset, EUAFAnimTreeInputKind::Modifier);
		TestEqual(TEXT("The PreSave bake broadcasts once"), NumBroadcasts, 1);
		TestTrue(TEXT("The broadcast of the PreSave bake has the Save reason"), BroadcastReason == ECompileReason::Save);
		return true;
	}

	IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAnimTreeModifier_RegistryKindIsNotStaleForAnUnregisteredAsset, "Animation.AnimNext.Editor.AnimTree.Modifier.AssetRegistry.RegistryKindIsNotStaleForAnUnregisteredAsset", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

	bool FAnimTreeModifier_RegistryKindIsNotStaleForAnUnregisteredAsset::RunTest(const FString& InParameters)
	{
		// A transient object is not an asset.
		{
			FTestAnimTree Tree;
			Tree.Asset->InputKind = EUAFAnimTreeInputKind::Modifier;
			TestFalse(TEXT("A transient tree has no stale registry kind"), IsRegistryInputKindStale(*Tree.Asset));
		}

		// A new asset has no registry entry until a save or a tag update makes one.
		UPackage* Package = CreatePackage(*FString::Printf(TEXT("/Temp/UAFTests/UnregisteredAnimTree_%s"), *FGuid::NewGuid().ToString()));
		FTestAnimTree Tree;
		Tree.Asset->Rename(nullptr, Package, REN_DontCreateRedirectors | REN_NonTransactional);
		Tree.Asset->ClearFlags(RF_Transient);
		Tree.Asset->SetFlags(RF_Public | RF_Standalone);

		ON_SCOPE_EXIT
		{
			Tree.Asset->ClearFlags(RF_Public | RF_Standalone);
			Tree.Asset->MarkAsGarbage();
		};

		Tree.Asset->InputKind = EUAFAnimTreeInputKind::Modifier;
		TestTrue(TEXT("The tree is an asset"), Tree.Asset->IsAsset());
		TestFalse(TEXT("An asset that the registry does not know has no stale registry kind"), IsRegistryInputKindStale(*Tree.Asset));

		int32 NumBroadcasts = 0;
		const FDelegateHandle Handle = FUAFAnimTreeGraphEditorHooks::OnInputKindChanged.AddLambda(
			[&NumBroadcasts](UUAFAnimTree&, ECompileReason)
			{
				++NumBroadcasts;
			});

		ON_SCOPE_EXIT
		{
			FUAFAnimTreeGraphEditorHooks::OnInputKindChanged.Remove(Handle);
		};

		Link(*AddNode(*Tree.Graph, FUAFModifierInputNodeDesc()), Tree.GetOutputNodePin());
		CompileModifierTestTree(Tree);
		TestEqual(TEXT("A compile that keeps the kind of an unregistered asset does not broadcast"), NumBroadcasts, 0);
		return true;
	}

	//////////////////////////////////////////////////////////////////////////
	// Validate

	IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAnimTreeModifier_AnimTreeNodeRejectsModifierAndInvalid, "Animation.AnimNext.Editor.AnimTree.Modifier.Validate.AnimTreeNodeRejectsModifierAndInvalid", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

	bool FAnimTreeModifier_AnimTreeNodeRejectsModifierAndInvalid::RunTest(const FString& InParameters)
	{
		const EUAFAnimTreeInputKind Kinds[] = { EUAFAnimTreeInputKind::Standalone, EUAFAnimTreeInputKind::Modifier, EUAFAnimTreeInputKind::Invalid };
		for (const EUAFAnimTreeInputKind Kind : Kinds)
		{
			FTestAnimTree Tree;

			FUAFAnimTreeNodeDesc Desc;
			Desc.AnimTree = MakeAnimTreeOfKind(Kind);
			UUAFAnimTreeEdGraphNode* Node = AddNode(*Tree.Graph, Desc);
			Link(*Node, Tree.GetOutputNodePin());

			const FModifierCompileResult Result = CompileModifierTestTree(Tree);
			const int32 ExpectedErrors = Kind == EUAFAnimTreeInputKind::Standalone ? 0 : 1;

			TestEqual(FString::Printf(TEXT("An Anim Tree node that plays a %s tree reports the expected errors"), LexInputKind(Kind)), Result.NumErrors, ExpectedErrors);
			TestEqual(FString::Printf(TEXT("The Anim Tree node of a %s tree has the expected errors"), LexInputKind(Kind)), CountNodeMessages(*Node, EMessageSeverity::Error), ExpectedErrors);
		}

		return true;
	}

	IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAnimTreeModifier_ModifierTreeNodeRejectsNullStandaloneInvalidConstant, "Animation.AnimNext.Editor.AnimTree.Modifier.Validate.ModifierTreeNodeRejectsNullStandaloneInvalidConstant", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

	bool FAnimTreeModifier_ModifierTreeNodeRejectsNullStandaloneInvalidConstant::RunTest(const FString& InParameters)
	{
		struct FCase
		{
			const TCHAR* Name;
			UUAFAnimTree* Tree;
			int32 ExpectedErrors;
		};

		const FCase Cases[] =
		{
			{ TEXT("no anim tree"), nullptr, 1 },
			{ TEXT("a standalone tree"), MakeAnimTreeOfKind(EUAFAnimTreeInputKind::Standalone), 1 },
			{ TEXT("an invalid tree"), MakeAnimTreeOfKind(EUAFAnimTreeInputKind::Invalid), 1 },
			{ TEXT("a modifier tree"), MakeAnimTreeOfKind(EUAFAnimTreeInputKind::Modifier), 0 },
		};

		for (const FCase& Case : Cases)
		{
			FTestAnimTree Tree;

			FUAFModifierTreeNodeDesc Desc;
			Desc.AnimTree.SetConstantValue(Case.Tree);
			UUAFAnimTreeEdGraphNode* Host = AddNode(*Tree.Graph, Desc);
			Link(*AddNode(*Tree.Graph, FUAFSequencePlayerNodeDesc()), Host->GetInputPin(GET_MEMBER_NAME_CHECKED(FUAFModifierAnimNodeDesc, Input)));
			Link(*Host, Tree.GetOutputNodePin());

			const FModifierCompileResult Result = CompileModifierTestTree(Tree);

			TestEqual(FString::Printf(TEXT("A Modifier Tree node with %s reports the expected errors"), Case.Name), Result.NumErrors, Case.ExpectedErrors);
			TestEqual(FString::Printf(TEXT("The Modifier Tree node with %s has the expected errors"), Case.Name), CountNodeMessages(*Host, EMessageSeverity::Error), Case.ExpectedErrors);
		}

		return true;
	}

	IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAnimTreeModifier_ModifierTreeNodeSkipsBoundValue, "Animation.AnimNext.Editor.AnimTree.Modifier.Validate.ModifierTreeNodeSkipsBoundValue", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

	bool FAnimTreeModifier_ModifierTreeNodeSkipsBoundValue::RunTest(const FString& InParameters)
	{
		FTestAnimTree Tree;

		// The bound value is known only at runtime, where the node checks it again.
		// The constant is a standalone tree, which is an error without the binding.
		FUAFModifierTreeNodeDesc Desc;
		Desc.AnimTree.SetConstantValue(MakeAnimTreeOfKind(EUAFAnimTreeInputKind::Standalone));

		// Validate asks only whether a binding exists, so the binding needs no variable that resolves.
		FUAFPropertyBinding Binding;
		Binding.SourceType = EUAFBindingSourceType::Variable;
		Desc.AnimTree.SetBinding(MoveTemp(Binding));

		UUAFAnimTreeEdGraphNode* Host = AddNode(*Tree.Graph, Desc);
		Link(*AddNode(*Tree.Graph, FUAFSequencePlayerNodeDesc()), Host->GetInputPin(GET_MEMBER_NAME_CHECKED(FUAFModifierAnimNodeDesc, Input)));
		Link(*Host, Tree.GetOutputNodePin());

		const FModifierCompileResult Result = CompileModifierTestTree(Tree);

		TestEqual(TEXT("A bound anim tree is not checked at compile time"), Result.NumErrors, 0);
		TestEqual(TEXT("The Modifier Tree node with a bound anim tree has no error"), CountNodeMessages(*Host, EMessageSeverity::Error), 0);
		return true;
	}

	//////////////////////////////////////////////////////////////////////////
	// Asset registry, palette, pickers and factory

	IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAnimTreeModifier_InputKindTagIsExported, "Animation.AnimNext.Editor.AnimTree.Modifier.AssetRegistry.InputKindTagIsExported", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

	bool FAnimTreeModifier_InputKindTagIsExported::RunTest(const FString& InParameters)
	{
		const FName TagName = GET_MEMBER_NAME_CHECKED(UUAFAnimTree, InputKind);

		const EUAFAnimTreeInputKind Kinds[] = { EUAFAnimTreeInputKind::Standalone, EUAFAnimTreeInputKind::Modifier, EUAFAnimTreeInputKind::Invalid };
		for (const EUAFAnimTreeInputKind Kind : Kinds)
		{
			const FAssetData AssetData(MakeAnimTreeOfKind(Kind));

			FString TagValue;
			TestTrue(FString::Printf(TEXT("A %s tree exports the kind tag"), LexInputKind(Kind)), AssetData.GetTagValue(TagName, TagValue));
			TestEqual(FString::Printf(TEXT("A %s tree exports its kind by name"), LexInputKind(Kind)), TagValue, FString(LexInputKind(Kind)));
		}

		// The anim tree picker of the Modifier Tree node filters on this tag, so its meta data must match the export.
		const FProperty* AnimTreeProperty = FUAFModifierTreeNodeDesc::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FUAFModifierTreeNodeDesc, AnimTree));
		if (!TestNotNull(TEXT("The Modifier Tree node has an AnimTree property"), AnimTreeProperty))
		{
			return false;
		}

		TestEqual(TEXT("The anim tree picker requires a modifier tree"), AnimTreeProperty->GetMetaData(TEXT("RequiredAssetDataTags")), FString(TEXT("InputKind=Modifier")));
		TestTrue(TEXT("A modifier tree carries the tag the picker requires"),
			FAssetData(MakeAnimTreeOfKind(EUAFAnimTreeInputKind::Modifier)).TagsAndValues.ContainsKeyValue(TagName, TEXT("Modifier")));

		return true;
	}

	IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAnimTreeModifier_ModifierInputIsPlaceableInTheGraphOnly, "Animation.AnimNext.Editor.AnimTree.Modifier.Palette.ModifierInputIsPlaceableInTheGraphOnly", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

	bool FAnimTreeModifier_ModifierInputIsPlaceableInTheGraphOnly::RunTest(const FString& InParameters)
	{
		const TArray<const UScriptStruct*> Instantiable = GetInstantiableDescStructs();

		TestTrue(TEXT("The anim tree graph can place a Modifier Input node"), Instantiable.Contains(FUAFModifierInputNodeDesc::StaticStruct()));
		TestTrue(TEXT("The anim tree graph can place a Modifier Tree node"), Instantiable.Contains(FUAFModifierTreeNodeDesc::StaticStruct()));

		// Every other desc picker skips a Hidden desc, so the Modifier Input node stays out of them.
		TestTrue(TEXT("The Modifier Input node is hidden from the other desc pickers"), FUAFModifierInputNodeDesc::StaticStruct()->HasMetaData(TEXT("Hidden")));

		// A new entry in the allowlist must come with a test change.
		TArray<const UScriptStruct*> HiddenInPalette;
		for (const UScriptStruct* Struct : Instantiable)
		{
			if (Struct->HasMetaData(TEXT("Hidden")))
			{
				HiddenInPalette.Add(Struct);
			}
		}

		TestTrue(TEXT("The Modifier Input node is the only Hidden desc in the palette"),
			HiddenInPalette.Num() == 1 && HiddenInPalette[0] == FUAFModifierInputNodeDesc::StaticStruct());
		return true;
	}

	// The Layer asset provider has its own test, Animation.UAF.Layering.FUAFLayerAssetProviderTests.
	// This module does not link the layering editor code.
	IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAnimTreeModifier_BaseSlotRejectsModifierTrees, "Animation.AnimNext.Editor.AnimTree.Modifier.Picker.BaseSlotRejectsModifierTrees", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

	bool FAnimTreeModifier_BaseSlotRejectsModifierTrees::RunTest(const FString& InParameters)
	{
		// The node list base slot, the Chooser result and the layer content ask the factory with this slot.
		FUAFAnimNodeDataFactory::FAssetFilterContext BaseSlot;
		BaseSlot.bAllowModifiers = false;

		// The anim tree graph asks with a slot that allows modifiers.
		FUAFAnimNodeDataFactory::FAssetFilterContext GraphSlot;
		GraphSlot.bAllowModifiers = true;

		UUAFAnimTree* StandaloneTree = MakeAnimTreeOfKind(EUAFAnimTreeInputKind::Standalone);
		UUAFAnimTree* ModifierTree = MakeAnimTreeOfKind(EUAFAnimTreeInputKind::Modifier);
		UUAFAnimTree* InvalidTree = MakeAnimTreeOfKind(EUAFAnimTreeInputKind::Invalid);

		TestTrue(TEXT("A base slot offers a standalone tree"), FUAFAnimNodeDataFactory::IsAssetAllowed(FAssetData(StandaloneTree), BaseSlot));
		TestFalse(TEXT("A base slot refuses a modifier tree"), FUAFAnimNodeDataFactory::IsAssetAllowed(FAssetData(ModifierTree), BaseSlot));
		TestFalse(TEXT("A base slot refuses an invalid tree"), FUAFAnimNodeDataFactory::IsAssetAllowed(FAssetData(InvalidTree), BaseSlot));

		TestTrue(TEXT("The graph offers a standalone tree"), FUAFAnimNodeDataFactory::IsAssetAllowed(FAssetData(StandaloneTree), GraphSlot));
		TestTrue(TEXT("The graph offers a modifier tree"), FUAFAnimNodeDataFactory::IsAssetAllowed(FAssetData(ModifierTree), GraphSlot));
		TestFalse(TEXT("The graph refuses an invalid tree"), FUAFAnimNodeDataFactory::IsAssetAllowed(FAssetData(InvalidTree), GraphSlot));

		// The loaded overload, which a drag hover uses, gives the same answers.
		TestTrue(TEXT("The loaded overload offers a standalone tree to a base slot"), FUAFAnimNodeDataFactory::IsAssetAllowed(StandaloneTree, BaseSlot));
		TestFalse(TEXT("The loaded overload refuses a modifier tree to a base slot"), FUAFAnimNodeDataFactory::IsAssetAllowed(ModifierTree, BaseSlot));
		TestTrue(TEXT("The loaded overload offers a modifier tree to the graph"), FUAFAnimNodeDataFactory::IsAssetAllowed(ModifierTree, GraphSlot));

		// The assignment checks the loaded asset again, because the registry data that a picker reads can be out of date.
		TestTrue(TEXT("A base slot makes an Anim Tree node for a standalone tree"),
			FUAFAnimNodeDataFactory::CreateUAFAnimNodeDataFromObjectForSlot(StandaloneTree, BaseSlot).GetScriptStruct() == FUAFAnimTreeNodeDesc::StaticStruct());
		TestFalse(TEXT("A base slot makes nothing for a modifier tree"),
			FUAFAnimNodeDataFactory::CreateUAFAnimNodeDataFromObjectForSlot(ModifierTree, BaseSlot).IsValid());
		TestFalse(TEXT("A base slot makes nothing for an invalid tree"),
			FUAFAnimNodeDataFactory::CreateUAFAnimNodeDataFromObjectForSlot(InvalidTree, BaseSlot).IsValid());

		// Registry data with no kind tag comes from an asset saved before the tag existed, which has no Modifier Input node.
		// Registry data with an unknown kind comes from a newer version, so nothing can tell how to play the tree.
		const FTopLevelAssetPath AnimTreeClassPath = UUAFAnimTree::StaticClass()->GetClassPathName();
		const FAssetData UntaggedTree(FName(TEXT("/Game/UntaggedTree")), FName(TEXT("/Game")), FName(TEXT("UntaggedTree")), AnimTreeClassPath);

		FAssetDataTagMap UnknownKindTags;
		UnknownKindTags.Add(GET_MEMBER_NAME_CHECKED(UUAFAnimTree, InputKind), TEXT("NotAKind"));
		const FAssetData UnknownKindTree(FName(TEXT("/Game/UnknownKindTree")), FName(TEXT("/Game")), FName(TEXT("UnknownKindTree")), AnimTreeClassPath, MoveTemp(UnknownKindTags));

		TestTrue(TEXT("A base slot offers a tree with no kind tag"), FUAFAnimNodeDataFactory::IsAssetAllowed(UntaggedTree, BaseSlot));
		TestFalse(TEXT("A base slot refuses a tree with an unknown kind"), FUAFAnimNodeDataFactory::IsAssetAllowed(UnknownKindTree, BaseSlot));
		TestFalse(TEXT("The graph refuses a tree with an unknown kind"), FUAFAnimNodeDataFactory::IsAssetAllowed(UnknownKindTree, GraphSlot));

		// A refusal gives its reason, and the reason names the cause.
		const FString ModifierTreeReason = FUAFAnimNodeDataFactory::GetAssetRefusedReason(ModifierTree, BaseSlot).ToString();
		TestTrue(FString::Printf(TEXT("A base slot tells the author to play a modifier tree in a Modifier Tree node (got '%s')"), *ModifierTreeReason),
			ModifierTreeReason.Contains(TEXT("Play it with a Modifier Tree node")));
		const FString InvalidTreeReason = FUAFAnimNodeDataFactory::GetAssetRefusedReason(InvalidTree, GraphSlot).ToString();
		TestTrue(FString::Printf(TEXT("The graph tells the author that no node can play an invalid tree (got '%s')"), *InvalidTreeReason),
			InvalidTreeReason.Contains(TEXT("not a chain of modifiers that ends at one of them")));

		// The registry overload, which a picker uses, gives the same reasons.
		FText RegistryReason;
		TestFalse(TEXT("The registry overload refuses a modifier tree to a base slot"), FUAFAnimNodeDataFactory::IsAssetAllowed(FAssetData(ModifierTree), BaseSlot, &RegistryReason));
		TestTrue(TEXT("The registry overload gives the reason for a modifier tree"), RegistryReason.ToString() == ModifierTreeReason);
		TestFalse(TEXT("The registry overload refuses an invalid tree to the graph"), FUAFAnimNodeDataFactory::IsAssetAllowed(FAssetData(InvalidTree), GraphSlot, &RegistryReason));
		TestTrue(TEXT("The registry overload gives the reason for an invalid tree"), RegistryReason.ToString() == InvalidTreeReason);
		TestTrue(TEXT("An allowed tree has no refusal reason"), FUAFAnimNodeDataFactory::GetAssetRefusedReason(StandaloneTree, BaseSlot).IsEmpty());

		return true;
	}

	IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAnimTreeModifier_TraitDataFactoryAcceptsOnlyStandaloneTrees, "Animation.AnimNext.Editor.AnimTree.Modifier.Factory.TraitDataFactoryAcceptsOnlyStandaloneTrees", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

	bool FAnimTreeModifier_TraitDataFactoryAcceptsOnlyStandaloneTrees::RunTest(const FString& InParameters)
	{
		using UE::UAF::FAssetDataFactory;

		// The trait data factory plays an anim tree in an Anim Tree node, which gives the tree no input pose.
		// A picker reads the filter, and the factory refuses the same trees, so a component cannot play one either.
		const EUAFAnimTreeInputKind Kinds[] = { EUAFAnimTreeInputKind::Standalone, EUAFAnimTreeInputKind::Modifier, EUAFAnimTreeInputKind::Invalid };
		for (const EUAFAnimTreeInputKind Kind : Kinds)
		{
			UUAFAnimTree* Tree = MakeAnimTreeOfKind(Kind);
			const bool bIsStandalone = Kind == EUAFAnimTreeInputKind::Standalone;

			TestEqual(FString::Printf(TEXT("The filter accepts only a standalone tree (kind %s)"), LexInputKind(Kind)),
				FAssetDataFactory::IsAssetAllowed(FAssetData(Tree)), bIsStandalone);
			TestEqual(FString::Printf(TEXT("The factory makes asset data only for a standalone tree (kind %s)"), LexInputKind(Kind)),
				FAssetDataFactory::CreateUAFAssetDataFromObject<FUAFSystemFactoryAsset>(Tree).IsValid(), bIsStandalone);
		}

		// Registry data with no kind tag comes from an asset saved before the tag existed, which has no Modifier Input node.
		// Registry data with an unknown kind comes from a newer version.
		const FTopLevelAssetPath AnimTreeClassPath = UUAFAnimTree::StaticClass()->GetClassPathName();
		const FAssetData UntaggedTree(FName(TEXT("/Game/UntaggedTree")), FName(TEXT("/Game")), FName(TEXT("UntaggedTree")), AnimTreeClassPath);

		FAssetDataTagMap UnknownKindTags;
		UnknownKindTags.Add(GET_MEMBER_NAME_CHECKED(UUAFAnimTree, InputKind), TEXT("NotAKind"));
		const FAssetData UnknownKindTree(FName(TEXT("/Game/UnknownKindTree")), FName(TEXT("/Game")), FName(TEXT("UnknownKindTree")), AnimTreeClassPath, MoveTemp(UnknownKindTags));

		TestTrue(TEXT("The filter accepts a tree with no kind tag"), FAssetDataFactory::IsAssetAllowed(UntaggedTree));
		TestFalse(TEXT("The filter refuses a tree with an unknown kind"), FAssetDataFactory::IsAssetAllowed(UnknownKindTree));

		return true;
	}

	IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAnimTreeModifier_ModifierTreeDropMakesTheHostNode, "Animation.AnimNext.Editor.AnimTree.Modifier.Factory.ModifierTreeDropMakesTheHostNode", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

	bool FAnimTreeModifier_ModifierTreeDropMakesTheHostNode::RunTest(const FString& InParameters)
	{
		const FName InputPinName = GET_MEMBER_NAME_CHECKED(FUAFModifierAnimNodeDesc, Input);

		UUAFAnimTree* StandaloneTree = MakeAnimTreeOfKind(EUAFAnimTreeInputKind::Standalone);
		UUAFAnimTree* ModifierTree = MakeAnimTreeOfKind(EUAFAnimTreeInputKind::Modifier);
		UUAFAnimTree* InvalidTree = MakeAnimTreeOfKind(EUAFAnimTreeInputKind::Invalid);

		// A drop builds the node through the factory.
		{
			FTestAnimTree Tree;

			UUAFAnimTreeEdGraphNode* HostNode = CreateNodeForAsset(*Tree.Graph, ModifierTree, FVector2f::ZeroVector);
			if (!TestTrue(TEXT("A dropped modifier tree makes a Modifier Tree node"), GetNodeDescStruct(HostNode) == FUAFModifierTreeNodeDesc::StaticStruct()))
			{
				return false;
			}

			TestTrue(TEXT("The Modifier Tree node plays the dropped tree"), HostNode->NodeData.Get<FUAFModifierTreeNodeDesc>().AnimTree.GetConstantValue() == ModifierTree);
			TestNotNull(TEXT("The Modifier Tree node has an input pin"), HostNode->GetInputPin(InputPinName));

			TestTrue(TEXT("A dropped standalone tree makes an Anim Tree node"),
				GetNodeDescStruct(CreateNodeForAsset(*Tree.Graph, StandaloneTree, FVector2f::ZeroVector)) == FUAFAnimTreeNodeDesc::StaticStruct());
			TestNull(TEXT("A dropped invalid tree makes no node"), CreateNodeForAsset(*Tree.Graph, InvalidTree, FVector2f::ZeroVector));

			// A drag hover reads the loaded tree, and tells the author why it refuses one.
			const UEdGraphSchema* Schema = Tree.Graph->GetSchema();
			FString TooltipText;
			bool bOkIcon = false;

			Schema->GetAssetsGraphHoverMessage({ FAssetData(ModifierTree) }, Tree.Graph, TooltipText, bOkIcon);
			TestTrue(TEXT("A hover offers a modifier tree"), bOkIcon);

			Schema->GetAssetsGraphHoverMessage({ FAssetData(InvalidTree) }, Tree.Graph, TooltipText, bOkIcon);
			TestFalse(TEXT("A hover refuses an invalid tree"), bOkIcon);
			TestTrue(FString::Printf(TEXT("The hover tells why it refuses an invalid tree (got '%s')"), *TooltipText),
				TooltipText.Contains(TEXT("not a chain of modifiers that ends at one of them")));
		}

		// A new asset on an existing node changes the node type with the kind of the tree.
		{
			FTestAnimTree Tree;

			FUAFAnimTreeNodeDesc Desc;
			Desc.AnimTree = StandaloneTree;
			UUAFAnimTreeEdGraphNode* Node = AddNode(*Tree.Graph, Desc);

			TestTrue(TEXT("A modifier tree can replace the tree of an Anim Tree node"), AnimNodeEditor::AnimTreeGraph::SetNodeAsset(*Node, ModifierTree));
			TestTrue(TEXT("The node becomes a Modifier Tree node"), GetNodeDescStruct(Node) == FUAFModifierTreeNodeDesc::StaticStruct());
			TestNotNull(TEXT("The Modifier Tree node gets an input pin"), Node->GetInputPin(InputPinName));

			TestTrue(TEXT("A standalone tree can replace the tree of a Modifier Tree node"), AnimNodeEditor::AnimTreeGraph::SetNodeAsset(*Node, StandaloneTree));
			TestTrue(TEXT("The node becomes an Anim Tree node again"), GetNodeDescStruct(Node) == FUAFAnimTreeNodeDesc::StaticStruct());
			TestNull(TEXT("The Anim Tree node has no input pin"), Node->GetInputPin(InputPinName));
		}

		return true;
	}

	//////////////////////////////////////////////////////////////////////////
	// Runtime

	IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAnimTreeModifier_RecompileToStandaloneMakesAPassThrough, "Animation.AnimNext.Editor.AnimTree.Modifier.Runtime.RecompileToStandaloneMakesAPassThrough", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

	bool FAnimTreeModifier_RecompileToStandaloneMakesAPassThrough::RunTest(const FString& InParameters)
	{
		FTestAnimTree Tree;
		Link(*AddNode(*Tree.Graph, FUAFModifierInputNodeDesc()), Tree.GetOutputNodePin());
		CompileModifierTestTree(Tree);

		FModifierTestRuntime Runtime;
		Runtime.RootDesc = MakeHostDesc(Tree.Asset);
		Runtime.Build();
		Runtime.Update();

		FUAFModifierTreeNode* Host = Runtime.GetHost();
		if (!TestNotNull(TEXT("The root is a Modifier Tree node"), Host))
		{
			return false;
		}

		TestTrue(TEXT("The host plays the compiled modifier tree"), Host->IsPlayingTree());

		// The live host reads the kind on each update, so a recompile reaches the host without a rebuild.
		Tree.GetOutputNodePin()->BreakAllPinLinks();
		Link(*AddNode(*Tree.Graph, FUAFSequencePlayerNodeDesc()), Tree.GetOutputNodePin());
		CompileModifierTestTree(Tree);

		const bool bIsRegex = false;
		AddExpectedMessage(TEXT("cannot play its anim tree"), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, 1, bIsRegex);
		Runtime.Update();

		TestFalse(TEXT("The host passes its input through after a recompile to a standalone tree"), Host->IsPlayingTree());
		return true;
	}

	IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAnimTreeModifier_HostPlaysTheInnerTreeOverItsInput, "Animation.AnimNext.Editor.AnimTree.Modifier.EndToEnd.HostPlaysTheInnerTreeOverItsInput", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

	bool FAnimTreeModifier_HostPlaysTheInnerTreeOverItsInput::RunTest(const FString& InParameters)
	{
		// The authored tree modifies its input: Output <- Scale Play Rate <- Modifier Input.
		FTestAnimTree Tree;
		UUAFAnimTreeEdGraphNode* Scale = AddNode(*Tree.Graph, FUAFScalePlayRateNodeDesc());
		Link(*AddNode(*Tree.Graph, FUAFModifierInputNodeDesc()), Scale->GetInputPin(GET_MEMBER_NAME_CHECKED(FUAFModifierAnimNodeDesc, Input)));
		Link(*Scale, Tree.GetOutputNodePin());

		if (!TestTrue(TEXT("The modifier tree compiles"), CompileModifierTestTree(Tree).bSucceeded))
		{
			return false;
		}

		// The host input is a sequence player, which the Modifier Input node of the compiled tree spawns.
		FModifierTestRuntime Runtime;
		Runtime.RootDesc = MakeHostDesc(Tree.Asset, TInstancedStruct<FUAFAnimNodeDesc>::Make<FUAFSequencePlayerNodeDesc>(FUAFSequencePlayerNodeDesc()));
		Runtime.Build();
		Runtime.Update();

		FUAFModifierTreeNode* Host = Runtime.GetHost();
		if (!TestNotNull(TEXT("The root is a Modifier Tree node"), Host))
		{
			return false;
		}

		TestTrue(TEXT("The host plays the compiled tree"), Host->IsPlayingTree());

		const FUAFAnimNode* TreeInput = Host->GetTreeInput();
		if (!TestNotNull(TEXT("The Modifier Input node of the compiled tree spawned the host input"), TreeInput))
		{
			return false;
		}

		TestTrue(TEXT("The spawned input is the host input desc"), TreeInput->GetTypeId() == FUAFSequencePlayerNode::AnimNodeTypeId);
		return true;
	}

	//////////////////////////////////////////////////////////////////////////
	// Preview

	// Exposes ApplyAsset, which the Workspace viewport calls for each preview mesh.
	class FModifierTestViewportController : public AnimNodeEditor::FUAFAnimNodeViewportController
	{
	public:
		using AnimNodeEditor::FUAFAnimNodeViewportController::ApplyAsset;
	};

	// Returns the desc type of the anim node that ApplyAsset gives a new component, or null when ApplyAsset refuses the asset.
	static const UScriptStruct* ApplyPreviewAsset(const FModifierTestViewportController& Controller, UObject* Asset)
	{
		UUAFComponent* Component = NewObject<UUAFComponent>(GetTransientPackage(), NAME_None, RF_Transient);
		if (!Controller.ApplyAsset(Component, Asset))
		{
			return nullptr;
		}

		const FUAFSystemFactoryAsset_AnimNode* AnimNodeAsset = Component->GetAssetData().GetPtr<FUAFSystemFactoryAsset_AnimNode>();
		return AnimNodeAsset != nullptr ? AnimNodeAsset->Node.Get().GetScriptStruct() : nullptr;
	}

	IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAnimTreeModifier_PreviewPlaysEachTreeInTheNodeThatCanPlayIt, "Animation.AnimNext.Editor.AnimTree.Modifier.Preview.PreviewPlaysEachTreeInTheNodeThatCanPlayIt", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

	bool FAnimTreeModifier_PreviewPlaysEachTreeInTheNodeThatCanPlayIt::RunTest(const FString& InParameters)
	{
		const FModifierTestViewportController Controller;

		TestTrue(TEXT("The preview plays a standalone tree in an Anim Tree node"),
			ApplyPreviewAsset(Controller, MakeAnimTreeOfKind(EUAFAnimTreeInputKind::Standalone)) == FUAFAnimTreeNodeDesc::StaticStruct());
		TestTrue(TEXT("The preview plays a modifier tree in a Modifier Tree node"),
			ApplyPreviewAsset(Controller, MakeAnimTreeOfKind(EUAFAnimTreeInputKind::Modifier)) == FUAFModifierTreeNodeDesc::StaticStruct());

		const bool bIsRegex = false;
		AddExpectedMessage(TEXT("Failed to build an anim node to run"), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, 1, bIsRegex);
		TestNull(TEXT("The preview refuses an invalid tree"), ApplyPreviewAsset(Controller, MakeAnimTreeOfKind(EUAFAnimTreeInputKind::Invalid)));
		return true;
	}

	IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAnimTreeModifier_PreviewRefusesAModifierThatIsNotATree, "Animation.AnimNext.Editor.AnimTree.Modifier.Preview.PreviewRefusesAModifierThatIsNotATree", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

	bool FAnimTreeModifier_PreviewRefusesAModifierThatIsNotATree::RunTest(const FString& InParameters)
	{
		// UCurveVector and UCurveLinearColor stand in for modifier assets of other classes.
		// UCurveVector has a fixed modifier desc.
		// UCurveLinearColor picks its desc for each asset, as a Control Rig does.
		// A second registration of a class stops the run on a checkf, so the test first checks that both classes are free.
		if (!TestFalse(TEXT("No UAF code registers the stand-in classes"),
			FUAFAnimNodeDataFactory::IsAssetRegistered(UCurveVector::StaticClass()) || FUAFAnimNodeDataFactory::IsAssetRegistered(UCurveLinearColor::StaticClass())))
		{
			return false;
		}

		const FTopLevelAssetPath FixedClassPath = FUAFAnimNodeDataFactory::RegisterAsset<FUAFScalePlayRateNodeDesc, UCurveVector>(
			[](UCurveVector*)
			{
				return FUAFScalePlayRateNodeDesc();
			});

		const FTopLevelAssetPath ChosenClassPath = FUAFAnimNodeDataFactory::RegisterAssetWithChosenDesc(
			FUAFAnimNodeDesc::StaticStruct(),
			UCurveLinearColor::StaticClass(),
			[](UObject*, const FUAFAnimNodeDataFactory::FAssetFilterContext&)
			{
				return TInstancedStruct<FUAFAnimNodeDesc>::Make<FUAFScalePlayRateNodeDesc>();
			});

		ON_SCOPE_EXIT
		{
			FUAFAnimNodeDataFactory::UnregisterAsset(FixedClassPath);
			FUAFAnimNodeDataFactory::UnregisterAsset(ChosenClassPath);
		};

		UCurveVector* FixedModifierAsset = NewObject<UCurveVector>(GetTransientPackage(), NAME_None, RF_Transient);
		UCurveLinearColor* ChosenModifierAsset = NewObject<UCurveLinearColor>(GetTransientPackage(), NAME_None, RF_Transient);
		TestTrue(TEXT("A slot that allows modifiers takes the asset with a fixed modifier desc"),
			FUAFAnimNodeDataFactory::IsAssetAllowed(FixedModifierAsset, FUAFAnimNodeDataFactory::FAssetFilterContext()));
		TestTrue(TEXT("A slot that allows modifiers takes the asset with a chosen modifier desc"),
			FUAFAnimNodeDataFactory::IsAssetAllowed(ChosenModifierAsset, FUAFAnimNodeDataFactory::FAssetFilterContext()));

		// The preview root gets no input pose.
		// ApplyAsset allows a modifier only for a modifier tree.
		const FModifierTestViewportController Controller;
		const bool bIsRegex = false;
		AddExpectedMessage(TEXT("Failed to build an anim node to run"), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, 2, bIsRegex);
		TestNull(TEXT("The preview refuses an asset with a fixed modifier desc"), ApplyPreviewAsset(Controller, FixedModifierAsset));
		TestNull(TEXT("The preview refuses an asset with a chosen modifier desc"), ApplyPreviewAsset(Controller, ChosenModifierAsset));
		return true;
	}

	// Fails on any warning that the test does not expect, so that a rebuild after OnExit fails the test.
	class FModifierTestStrictWarningsBase : public FAutomationTestBase
	{
	public:
		FModifierTestStrictWarningsBase(const FString& InName, const bool bInComplexTask)
			: FAutomationTestBase(InName, bInComplexTask)
		{
		}

		virtual bool ElevateLogWarningsToErrors() override
		{
			return true;
		}
	};

	IMPLEMENT_CUSTOM_SIMPLE_AUTOMATION_TEST(FAnimTreeModifier_PreviewRebuildsOnlyAfterASaveThatChangesTheKind, FModifierTestStrictWarningsBase, "Animation.AnimNext.Editor.AnimTree.Modifier.Preview.PreviewRebuildsOnlyAfterASaveThatChangesTheKind", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

	bool FAnimTreeModifier_PreviewRebuildsOnlyAfterASaveThatChangesTheKind::RunTest(const FString& InParameters)
	{
		UUAFAnimTree* PreviewedTree = MakeAnimTreeOfKind(EUAFAnimTreeInputKind::Modifier);
		UUAFAnimTree* OtherTree = MakeAnimTreeOfKind(EUAFAnimTreeInputKind::Modifier);

		// The context has no scene description, so each build of the preview logs this warning and spawns nothing.
		// The warning counts the builds: two in OnEnter, and one rebuild after the save.
		const bool bIsRegex = false;
		AddExpectedMessage(TEXT("Scene description is missing"), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, 3, bIsRegex);

		UE::Workspace::IWorkspaceViewportController::FViewportContext Context;
		Context.PreviewScene = nullptr;
		Context.OutlinerObject = PreviewedTree;
		Context.SceneDescription = nullptr;

		AnimNodeEditor::FUAFAnimNodeViewportController Controller;
		Controller.OnEnter(Context);

		using FEditorHooks = FUAFAnimTreeGraphEditorHooks;

		// A compile job rebuilds the preview itself when it finishes.
		FEditorHooks::OnInputKindChanged.Broadcast(*PreviewedTree, ECompileReason::Compile);
		TickCoreTicker();

		// A save of another tree does not change the previewed tree.
		FEditorHooks::OnInputKindChanged.Broadcast(*OtherTree, ECompileReason::Save);
		TickCoreTicker();

		// Two saves before the next tick rebuild the preview once.
		FEditorHooks::OnInputKindChanged.Broadcast(*PreviewedTree, ECompileReason::Save);
		FEditorHooks::OnInputKindChanged.Broadcast(*PreviewedTree, ECompileReason::Save);
		TickCoreTicker();
		TickCoreTicker();

		// After OnExit, a rebuild logs "No asset to preview", which fails this test.
		Controller.OnExit(nullptr);
		FEditorHooks::OnInputKindChanged.Broadcast(*PreviewedTree, ECompileReason::Save);
		TickCoreTicker();

		// OnExit also removes a rebuild that a save queued before it.
		Controller.OnEnter(Context);
		FEditorHooks::OnInputKindChanged.Broadcast(*PreviewedTree, ECompileReason::Save);
		Controller.OnExit(nullptr);
		TickCoreTicker();
		return true;
	}
}

#endif // WITH_DEV_AUTOMATION_TESTS && WITH_EDITOR
