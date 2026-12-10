// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS && WITH_EDITOR

#include "AnimNextFunctionReference.h"
#include "AnimNode/UAFAnimTreeEdGraph.h"
#include "AnimNode/UAFAnimTreeEdGraphNode.h"
#include "AnimNode/UAFAnimTreeEdGraphOutputNode.h"
#include "AnimNode/UAFAnimTreeEdGraphSchema.h"
#include "AnimNode/UAFAnimTreeGraphTypes.h"
#include "AnimNode/UAFAnimTreeGraphUtils.h"
#include "AssetRegistry/AssetData.h"
#include "Curves/CurveFloat.h"
#include "EdGraph/EdGraph.h"
#include "UAF/AnimTree/UAFAnimTreeGraphEditorUtils.h"
#include "EdGraph/EdGraphPin.h"
#include "Editor.h"
#include "Editor/EditorEngine.h"
#include "Editor/Transactor.h"
#include "Kismet2/CompilerResultsLog.h"
#include "Misc/OutputDevice.h"
#include "Misc/OutputDeviceRedirector.h"
#include "Misc/StringOutputDevice.h"
#include "Serialization/MemoryReader.h"
#include "Serialization/MemoryWriter.h"
#include "Serialization/ObjectAndNameAsStringProxyArchive.h"
#include "Tests/EnsureScope.h"
#include "UAF/AnimNodeCore/UAFAnimNodeDesc.h"
#include "UAF/AnimNodeCore/UAFAnimNodeDescEx.h"
#include "UAF/AnimNodeCore/UAFAnimNodeDescUpgrade.h"
#include "UAF/AnimNodeCore/UAFAnimTree.h"
#include "UAF/AnimNodeCore/UAFModifierAnimNodeDesc.h"
#include "UAF/AnimNodes/UAFApplyAdditiveNode.h"
#include "UAF/AnimNodes/UAFAssetPlayerNode.h"
#include "UAF/AnimNodes/UAFCallFunctionNode.h"
#include "UAF/AnimNodes/UAFModifierInputNode.h"
#include "UAF/AnimNodes/UAFScalePlayRateNode.h"
#include "UAF/AnimNodes/UAFSequencePlayerNode.h"
#include "UAF/AnimNodes/UAFTwoWayBlendNode.h"
#include "UAF/AnimNodes/UAFWritePoseToCacheNode.h"
#include "UAFAnimTreeTestUtils.h"
#include "UAFAnimTreeValidationTestTypes.h"
#include "UObject/Package.h"
#include "UObject/StructOnScope.h"

#include <atomic>

namespace UE::UAF::AnimNode::Tests
{
	using namespace UE::UAF::UncookedOnly::AnimTreeGraph;

	// The clipboard half of the graph utilities lives in the editor module.
	using AnimNodeEditor::AnimTreeGraph::CanPasteText;
	using AnimNodeEditor::AnimTreeGraph::ExportNodesToText;
	using AnimNodeEditor::AnimTreeGraph::PasteText;

	static TInstancedStruct<FUAFModifierAnimNodeDesc> MakeScalePlayRate(float Multiplier)
	{
		FUAFScalePlayRateNodeDesc Desc;
		Desc.PlayRateMultiplier.SetConstantValue(Multiplier);
		return TInstancedStruct<FUAFModifierAnimNodeDesc>::Make<FUAFScalePlayRateNodeDesc>(Desc);
	}

	static TInstancedStruct<FUAFModifierAnimNodeDesc> MakeCachePose(bool bPushBack)
	{
		FUAFWritePoseToCacheNodeDesc Desc;
		Desc.bAutoPushCachedPoseReference = bPushBack;
		return TInstancedStruct<FUAFModifierAnimNodeDesc>::Make<FUAFWritePoseToCacheNodeDesc>(Desc);
	}

	/** The baked descriptor held in one of Desc's child node entries. */
	static TInstancedStruct<FUAFAnimNodeDesc> GetBakedChild(const TInstancedStruct<FUAFAnimNodeDesc>& Desc, const FUAFChildNodeEntry& Entry)
	{
		const uint8* DescMemory = Desc.GetMemory();

		if (Entry.Kind == EUAFChildNodeEntryKind::DescEx)
		{
			return Entry.Property->ContainerPtrToValuePtr<FUAFAnimNodeDescEx>(DescMemory)->Get();
		}

		const FInstancedStruct* Nested = Entry.Property->ContainerPtrToValuePtr<FInstancedStruct>(DescMemory);
		TInstancedStruct<FUAFAnimNodeDesc> Result;
		if (Nested->IsValid())
		{
			Result.InitializeAsScriptStruct(Nested->GetScriptStruct(), Nested->GetMemory());
		}

		return Result;
	}

	/**
	 * Compares two baked descriptor trees by type, by every property that is not a child node entry, and by child structure.
	 *
	 * A plain deep compare would not do: the base-plus-modifier-stack split inside FUAFAnimNodeDescEx is authoring
	 * state, and the graph deliberately does not preserve it - a migrated modifier becomes a standalone node, so it
	 * comes back as a nested base rather than a stack entry. Only the baked chain has to match.
	 */
	static bool CompareBakedTrees(
		const TInstancedStruct<FUAFAnimNodeDesc>& Expected,
		const TInstancedStruct<FUAFAnimNodeDesc>& Actual,
		const FString& Path,
		FString& OutError)
	{
		if (Expected.IsValid() != Actual.IsValid())
		{
			OutError = FString::Printf(TEXT("%s: expected %s, got %s"), *Path,
				Expected.IsValid() ? TEXT("a descriptor") : TEXT("nothing"),
				Actual.IsValid() ? TEXT("a descriptor") : TEXT("nothing"));
			return false;
		}

		if (!Expected.IsValid())
		{
			return true;
		}

		const UScriptStruct* Struct = Expected.GetScriptStruct();
		if (Struct != Actual.GetScriptStruct())
		{
			OutError = FString::Printf(TEXT("%s: expected type %s, got %s"), *Path,
				*Struct->GetName(), *Actual.GetScriptStruct()->GetName());
			return false;
		}

		for (const FProperty* Property = Struct->PropertyLink; Property != nullptr; Property = Property->PropertyLinkNext)
		{
			// A compiled descriptor names the node it came from, which a source tree does not
			if (IsChildNodeEntryProperty(Property) || Property->GetFName() == GET_MEMBER_NAME_CHECKED(FUAFAnimNodeDesc, NodeName))
			{
				continue;
			}

			if (!Property->Identical_InContainer(Expected.GetMemory(), Actual.GetMemory()))
			{
				OutError = FString::Printf(TEXT("%s: property %s differs"), *Path, *Property->GetName());
				return false;
			}
		}

		for (const FUAFChildNodeEntry& Entry : GetChildNodeEntries(Struct))
		{
			const FString ChildPath = FString::Printf(TEXT("%s.%s"), *Path, *Entry.Name.ToString());
			if (!CompareBakedTrees(GetBakedChild(Expected, Entry), GetBakedChild(Actual, Entry), ChildPath, OutError))
			{
				return false;
			}
		}

		return true;
	}

	/** Whether the child node entry list for DescStruct is exactly ExpectedNames, in order. */
	static bool HasChildNodeEntries(const UScriptStruct* DescStruct, TConstArrayView<FName> ExpectedNames)
	{
		const TConstArrayView<FUAFChildNodeEntry> Entries = GetChildNodeEntries(DescStruct);
		if (Entries.Num() != ExpectedNames.Num())
		{
			return false;
		}

		for (int32 EntryIndex = 0; EntryIndex < Entries.Num(); ++EntryIndex)
		{
			if (Entries[EntryIndex].Name != ExpectedNames[EntryIndex])
			{
				return false;
			}
		}

		return true;
	}

	IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAnimTreeGraph_ChildNodeEntries, "Animation.AnimNext.Editor.AnimTree.ChildNodeEntries", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

	bool FAnimTreeGraph_ChildNodeEntries::RunTest(const FString& InParameters)
	{
		const FName InputName = GET_MEMBER_NAME_CHECKED(FUAFModifierAnimNodeDesc, Input);

		TestTrue(TEXT("Two Way Blend exposes InputA then InputB"),
			HasChildNodeEntries(FUAFTwoWayBlendDesc::StaticStruct(),
				{ GET_MEMBER_NAME_CHECKED(FUAFTwoWayBlendDesc, InputA), GET_MEMBER_NAME_CHECKED(FUAFTwoWayBlendDesc, InputB) }));

		TestTrue(TEXT("Apply Additive exposes BaseNode then AdditiveNode"),
			HasChildNodeEntries(FUAFApplyAdditiveNodeDesc::StaticStruct(),
				{ GET_MEMBER_NAME_CHECKED(FUAFApplyAdditiveNodeDesc, BaseNode), GET_MEMBER_NAME_CHECKED(FUAFApplyAdditiveNodeDesc, AdditiveNode) }));

		TestTrue(TEXT("Scale Play Rate exposes its inherited Input"),
			HasChildNodeEntries(FUAFScalePlayRateNodeDesc::StaticStruct(), { InputName }));

		TestTrue(TEXT("Write Pose To Cache exposes its inherited Input"),
			HasChildNodeEntries(FUAFWritePoseToCacheNodeDesc::StaticStruct(), { InputName }));

		TestTrue(TEXT("Sequence Player has no child node entries"),
			HasChildNodeEntries(FUAFSequencePlayerNodeDesc::StaticStruct(), {}));

		// Asset Player declares a TInstancedStruct<FUAFTransitionDesc>. That is a transition, not a pose, so it must
		// not be mistaken for a child.
		TestTrue(TEXT("Asset Player's transition is not treated as a child node entry"),
			HasChildNodeEntries(FUAFAssetPlayerNodeDesc::StaticStruct(), {}));

		TestTrue(TEXT("The descriptor base itself has no child node entries"),
			HasChildNodeEntries(FUAFAnimNodeDesc::StaticStruct(), {}));

		const TArray<const UScriptStruct*> Instantiable = GetInstantiableDescStructs();

		TestFalse(TEXT("The descriptor base is not placeable"), Instantiable.Contains(FUAFAnimNodeDesc::StaticStruct()));
		TestFalse(TEXT("The modifier base is not placeable"), Instantiable.Contains(FUAFModifierAnimNodeDesc::StaticStruct()));
		TestTrue(TEXT("Modifiers are placeable"), Instantiable.Contains(FUAFScalePlayRateNodeDesc::StaticStruct()));
		TestTrue(TEXT("Two Way Blend is placeable"), Instantiable.Contains(FUAFTwoWayBlendDesc::StaticStruct()));

		for (const UScriptStruct* Struct : Instantiable)
		{
			// The Modifier Input node is Hidden, which keeps it out of every other desc picker.
			// The graph places it through an allowlist.
			// Only a tree in a Modifier Tree node can read a host input.
			if (Struct == FUAFModifierInputNodeDesc::StaticStruct())
			{
				continue;
			}

			if (!TestFalse(FString::Printf(TEXT("%s is not marked Hidden"), *Struct->GetName()), Struct->HasMetaData(TEXT("Hidden"))))
			{
				break;
			}
		}

		return true;
	}

	IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAnimTreeGraph_RoundTrip, "Animation.AnimNext.Editor.AnimTree.RoundTrip", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

	bool FAnimTreeGraph_RoundTrip::RunTest(const FString& InParameters)
	{
		// A tree with a modifier stack on each leg and another wrapping the whole thing, which is the shape the graph
		// has to flatten into standalone nodes and then rebuild.
		FUAFTwoWayBlendDesc Blend;
		Blend.bSyncPhase = false;
		Blend.bUpdateAlphaOnBlendOut = true;
		Blend.Alpha.SetConstantValue(0.25f);
		Blend.InputA = FUAFAnimNodeDescEx::Make(
			TInstancedStruct<FUAFAnimNodeDesc>::Make<FUAFSequencePlayerNodeDesc>(FUAFSequencePlayerNodeDesc()),
			{ MakeScalePlayRate(2.5f), MakeCachePose(true) });
		Blend.InputB = FUAFAnimNodeDescEx::Make(
			TInstancedStruct<FUAFAnimNodeDesc>::Make<FUAFSequencePlayerNodeDesc>(FUAFSequencePlayerNodeDesc()),
			{ MakeScalePlayRate(0.5f) });

		const FUAFAnimNodeDescEx Source = FUAFAnimNodeDescEx::Make(
			TInstancedStruct<FUAFAnimNodeDesc>::Make<FUAFTwoWayBlendDesc>(Blend),
			{ MakeScalePlayRate(3.0f) });

		FTestAnimTree Tree;
		Tree.Asset->NodeDesc = Source;

		InitializeGraphFromNodeDesc(*Tree.Graph, *Tree.Asset);

		// Blend, two sequence players, three scales, one cache pose, plus the output node.
		TestEqual(TEXT("Every descriptor became its own node"), Tree.Graph->Nodes.Num(), 8);

		FCompilerResultsLog Log;
		Log.SetSilentMode(true);
		const bool bCompiled = CompileGraphToNodeDesc(*Tree.Graph, *Tree.Asset, Log, ECompileReason::Compile);

		TestTrue(TEXT("A migrated graph compiles without errors"), bCompiled);
		TestEqual(TEXT("A migrated graph compiles without warnings"), Log.NumWarnings, 0);

		FString CompareError;
		const bool bMatches = CompareBakedTrees(Source.Get(), Tree.Asset->NodeDesc.Get(), TEXT("NodeDesc"), CompareError);
		TestTrue(FString::Printf(TEXT("The compiled tree matches the original (%s)"), *CompareError), bMatches);

		TestFalse(TEXT("Compiling clears the graph's modified flag"), Tree.Graph->bModifiedSinceCompile);

		return true;
	}

	IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAnimTreeGraph_DescriptorValidation, "Animation.AnimNext.Editor.AnimTree.DescriptorValidation", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

	bool FAnimTreeGraph_DescriptorValidation::RunTest(const FString& InParameters)
	{
		// Builds a one node graph whose descriptor reports what the test asks for
		auto MakeTree = [](FTestAnimTree& Tree, bool bReportError, bool bReportWarning)
		{
			FUAFValidationTestNodeDesc Desc;
			Desc.bReportError = bReportError;
			Desc.bReportWarning = bReportWarning;

			UUAFAnimTreeEdGraphNode* Node = AddNode(*Tree.Graph, Desc);
			Link(*Node, Tree.Graph->FindOutputNode()->GetInputPin());
			return Node;
		};

		// A descriptor that reports nothing leaves the compile alone, and the compiler still asks it
		{
			FTestAnimTree Tree;
			MakeTree(Tree, /*bReportError*/ false, /*bReportWarning*/ false);

			FUAFValidationTestNodeDesc::NumValidateCalls = 0;

			FCompilerResultsLog Log;
			Log.SetSilentMode(true);

			TestTrue(TEXT("A silent descriptor compiles"), CompileGraphToNodeDesc(*Tree.Graph, *Tree.Asset, Log, ECompileReason::Compile));
			TestEqual(TEXT("A silent descriptor reports nothing"), Log.NumErrors + Log.NumWarnings, 0);
			TestEqual(TEXT("The compiler validates the node exactly once"), FUAFValidationTestNodeDesc::NumValidateCalls, 1);
		}

		// An error from a descriptor has to fail the compile, which is what stops a Control Rig node
		// running a rig of the wrong kind
		{
			FTestAnimTree Tree;
			UUAFAnimTreeEdGraphNode* Node = MakeTree(Tree, /*bReportError*/ true, /*bReportWarning*/ false);

			FCompilerResultsLog Log;
			Log.SetSilentMode(true);

			TestFalse(TEXT("A descriptor error fails the compile"), CompileGraphToNodeDesc(*Tree.Graph, *Tree.Asset, Log, ECompileReason::Compile));
			TestEqual(TEXT("The error reaches the log"), Log.NumErrors, 1);
			TestEqual(TEXT("The error badges the node that reported it"), Node->GetCompilerMessages().Num(), 1);
		}

		// An error fails the compile but does not stop it, so one compile reports the errors of every node
		{
			FTestAnimTree Tree;

			FUAFValidationTestNodeDesc Desc;
			Desc.bReportError = true;

			UUAFAnimTreeEdGraphNode* Blend = AddNode(*Tree.Graph, FUAFTwoWayBlendDesc());
			UUAFAnimTreeEdGraphNode* First = AddNode(*Tree.Graph, Desc);
			UUAFAnimTreeEdGraphNode* Second = AddNode(*Tree.Graph, Desc);
			Link(*First, Blend->GetInputPin(GET_MEMBER_NAME_CHECKED(FUAFTwoWayBlendDesc, InputA)));
			Link(*Second, Blend->GetInputPin(GET_MEMBER_NAME_CHECKED(FUAFTwoWayBlendDesc, InputB)));
			Link(*Blend, Tree.Graph->FindOutputNode()->GetInputPin());

			FCompilerResultsLog Log;
			Log.SetSilentMode(true);

			TestFalse(TEXT("Two descriptor errors fail the compile"), CompileGraphToNodeDesc(*Tree.Graph, *Tree.Asset, Log, ECompileReason::Compile));
			TestEqual(TEXT("One compile reports the error of each node"), Log.NumErrors, 2);
			TestEqual(TEXT("The first node is badged"), First->GetCompilerMessages().Num(), 1);
			TestEqual(TEXT("The second node is badged"), Second->GetCompilerMessages().Num(), 1);
		}

		// A warning leaves the graph usable
		{
			FTestAnimTree Tree;
			MakeTree(Tree, /*bReportError*/ false, /*bReportWarning*/ true);

			FCompilerResultsLog Log;
			Log.SetSilentMode(true);

			TestTrue(TEXT("A descriptor warning still compiles"), CompileGraphToNodeDesc(*Tree.Graph, *Tree.Asset, Log, ECompileReason::Compile));
			TestEqual(TEXT("The warning reaches the log"), Log.NumWarnings, 1);
		}

		// A modifier gets asked like any other descriptor, and each node is asked once. A modifier wraps
		// another descriptor, and validating the modifier must not validate what it wraps as well
		{
			FTestAnimTree Tree;

			UUAFAnimTreeEdGraphNode* Modifier = AddNode(*Tree.Graph, FUAFValidationTestModifierDesc());
			UUAFAnimTreeEdGraphNode* Child = AddNode(*Tree.Graph, FUAFValidationTestNodeDesc());
			Link(*Child, Modifier->GetInputPin(GET_MEMBER_NAME_CHECKED(FUAFModifierAnimNodeDesc, Input)));
			Link(*Modifier, Tree.Graph->FindOutputNode()->GetInputPin());

			FUAFValidationTestModifierDesc::NumValidateCalls = 0;
			FUAFValidationTestNodeDesc::NumValidateCalls = 0;

			FCompilerResultsLog Log;
			Log.SetSilentMode(true);

			TestTrue(TEXT("A modifier above a silent descriptor compiles"), CompileGraphToNodeDesc(*Tree.Graph, *Tree.Asset, Log, ECompileReason::Compile));
			TestEqual(TEXT("The compiler validates the modifier itself"), FUAFValidationTestModifierDesc::NumValidateCalls, 1);
			TestEqual(TEXT("The compiler validates what it wraps once, as its own node"), FUAFValidationTestNodeDesc::NumValidateCalls, 1);
		}

		return true;
	}

	IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAnimTreeGraph_DescriptorUpgrade, "Animation.AnimNext.Editor.AnimTree.DescriptorUpgrade", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

	bool FAnimTreeGraph_DescriptorUpgrade::RunTest(const FString& InParameters)
	{
		// The authored half. A graph node keeps its children as pin links, and the pins outlive a change of
		// descriptor type, so a linked pin with no matching entry is what the upgrade reads
		{
			FTestAnimTree Tree;

			FUAFUpgradeTestNodeDesc Desc;
			UUAFAnimTreeEdGraphNode* Node = AddNode(*Tree.Graph, Desc);
			UUAFAnimTreeEdGraphNode* Leaf = AddNode(*Tree.Graph, FUAFSequencePlayerNodeDesc());

			// The old descriptor declared this pin. Create it by hand, because the current one does not
			Node->CreatePin(EGPD_Input, UUAFAnimTreeEdGraphSchema::MakePosePinType(), FUAFUpgradeTestNodeDesc::OldInputPinName);
			Link(*Leaf, Node->FindPin(FUAFUpgradeTestNodeDesc::OldInputPinName, EGPD_Input));

			Node->UpgradeNodeData();

			TestTrue(TEXT("A linked pin with no entry upgrades the descriptor"),
				Node->NodeData.GetScriptStruct() == FUAFUpgradedTestNodeDesc::StaticStruct());

			UEdGraphPin* InputPin = Node->FindPin(FUAFUpgradeTestNodeDesc::OldInputPinName, EGPD_Input);
			TestTrue(TEXT("The link survives the upgrade"), InputPin != nullptr && InputPin->LinkedTo.Num() == 1);

			// The replacement declares an entry of that name, so the pin is accounted for again
			const TConstArrayView<FUAFChildNodeEntry> Entries = GetChildNodeEntries(Node->NodeData.GetScriptStruct());
			TestTrue(TEXT("The replacement declares the entry the pin needs"),
				Entries.ContainsByPredicate([](const FUAFChildNodeEntry& Entry) { return Entry.Name == FUAFUpgradeTestNodeDesc::OldInputPinName; }));
		}

		// An unconnected pin is not a reason to upgrade. Converting anyway would change every correct node
		{
			FTestAnimTree Tree;

			FUAFUpgradeTestNodeDesc Desc;
			UUAFAnimTreeEdGraphNode* Node = AddNode(*Tree.Graph, Desc);
			Node->CreatePin(EGPD_Input, UUAFAnimTreeEdGraphSchema::MakePosePinType(), FUAFUpgradeTestNodeDesc::OldInputPinName);

			Node->UpgradeNodeData();

			TestTrue(TEXT("An unlinked pin leaves the descriptor alone"),
				Node->NodeData.GetScriptStruct() == FUAFUpgradeTestNodeDesc::StaticStruct());
		}

		// A stale link is not a connection either. ReconstructNode drops it, so an upgrade that counted it would
		// convert the node and then lose the input that caused the conversion
		{
			FTestAnimTree Tree;

			FUAFUpgradeTestNodeDesc Desc;
			UUAFAnimTreeEdGraphNode* Node = AddNode(*Tree.Graph, Desc);
			UUAFAnimTreeEdGraphNode* Leaf = AddNode(*Tree.Graph, FUAFSequencePlayerNodeDesc());

			Node->CreatePin(EGPD_Input, UUAFAnimTreeEdGraphSchema::MakePosePinType(), FUAFUpgradeTestNodeDesc::OldInputPinName);
			Link(*Leaf, Node->FindPin(FUAFUpgradeTestNodeDesc::OldInputPinName, EGPD_Input));

			// Take the pin out of its node and keep the link. RemovePin would break the link as well
			UEdGraphPin* StalePin = Leaf->GetOutputPin();
			Leaf->Pins.Remove(StalePin);

			Node->UpgradeNodeData();

			const bool bKeptType = Node->NodeData.GetScriptStruct() == FUAFUpgradeTestNodeDesc::StaticStruct();
			TestTrue(TEXT("A stale link leaves the descriptor alone"), bKeptType);

			// An upgrade reconstructs the node. That drops the link on the node's side and destroys the pin that
			// this side names, so clear this side too
			if (!bKeptType)
			{
				StalePin->LinkedTo.Reset();
			}

			// Give the pin back to its node, so the node frees it. Without an upgrade, the link points both ways again
			Leaf->Pins.Add(StalePin);

			if (bKeptType)
			{
				UEdGraphPin* InputPin = Node->FindPin(FUAFUpgradeTestNodeDesc::OldInputPinName, EGPD_Input);
				TestTrue(TEXT("The restored link points both ways"),
					InputPin != nullptr && InputPin->LinkedTo.Contains(StalePin) && StalePin->LinkedTo.Contains(InputPin));
			}
		}

		// The baked half. A baked tree keeps its children on the descriptors, so the walk reaches a
		// descriptor nested below the root
		{
			// A descriptor that carries its old input reports it without being asked about any pin
			FUAFUpgradeTestNodeDesc OldDesc;
			OldDesc.bHasDeprecatedInput = true;

			FUAFTwoWayBlendDesc Root;
			Root.InputA = FUAFAnimNodeDescEx::Make(TInstancedStruct<FUAFAnimNodeDesc>::Make<FUAFUpgradeTestNodeDesc>(OldDesc), {});
			Root.InputB = FUAFAnimNodeDescEx::Make(TInstancedStruct<FUAFAnimNodeDesc>::Make<FUAFSequencePlayerNodeDesc>(FUAFSequencePlayerNodeDesc()), {});

			TInstancedStruct<FUAFAnimNodeDesc> Tree = TInstancedStruct<FUAFAnimNodeDesc>::Make<FUAFTwoWayBlendDesc>(Root);

			TestTrue(TEXT("The walk reports a change"), UpgradeDescTree(Tree));

			// Reading the baked node also proves the rebuild ran: the walk upgrades the authored base, and
			// the baked node is regenerated from it
			TestTrue(TEXT("The nested descriptor was upgraded"),
				Tree.Get<FUAFTwoWayBlendDesc>().InputA.Get().GetScriptStruct() == FUAFUpgradedTestNodeDesc::StaticStruct());
			TestTrue(TEXT("Its sibling was left alone"),
				Tree.Get<FUAFTwoWayBlendDesc>().InputB.Get().GetScriptStruct() == FUAFSequencePlayerNodeDesc::StaticStruct());

			// Running twice must be safe: an asset loads many times between saves
			TestFalse(TEXT("A second walk changes nothing"), UpgradeDescTree(Tree));
		}

		// A descriptor with nothing to convert leaves the tree untouched
		{
			TInstancedStruct<FUAFAnimNodeDesc> Tree = TInstancedStruct<FUAFAnimNodeDesc>::Make<FUAFUpgradeTestNodeDesc>(FUAFUpgradeTestNodeDesc());

			TestFalse(TEXT("Nothing to convert reports no change"), UpgradeDescTree(Tree));
			TestTrue(TEXT("The descriptor keeps its type"), Tree.GetScriptStruct() == FUAFUpgradeTestNodeDesc::StaticStruct());
		}

		// A descriptor below a modifier converts in place. The upgrade must not reach the modifier, or the walk
		// replaces the modifier with what the descriptor below it asked for
		{
			FUAFUpgradeTestNodeDesc OldDesc;
			OldDesc.bHasDeprecatedInput = true;

			FUAFScalePlayRateNodeDesc Modifier;
			Modifier.Input = TInstancedStruct<FUAFAnimNodeDesc>::Make<FUAFUpgradeTestNodeDesc>(OldDesc);

			TInstancedStruct<FUAFAnimNodeDesc> Tree = TInstancedStruct<FUAFAnimNodeDesc>::Make<FUAFScalePlayRateNodeDesc>(Modifier);

			TestTrue(TEXT("The walk reports a change"), UpgradeDescTree(Tree));

			// Read the type before reading the struct: Get asserts on the wrong type, and a replaced
			// modifier would take the test down with it rather than report
			const bool bKeptType = Tree.GetScriptStruct() == FUAFScalePlayRateNodeDesc::StaticStruct();
			TestTrue(TEXT("The modifier keeps its own type"), bKeptType);

			if (bKeptType)
			{
				TestTrue(TEXT("The descriptor the modifier wraps was upgraded"),
					Tree.Get<FUAFScalePlayRateNodeDesc>().Input.GetScriptStruct() == FUAFUpgradedTestNodeDesc::StaticStruct());
			}
		}

		// Every node converts itself from PostLoad, and UpgradeNodeData walks nothing: an authored graph is
		// a flat set of nodes, so reaching all of them depends on the engine calling PostLoad on each one
		// rather than on a walk from the root. Two siblings are what distinguishes the two
		{
			FTestAnimTree Tree;

			UUAFAnimTreeEdGraphNode* Blend = AddNode(*Tree.Graph, FUAFTwoWayBlendDesc());
			UUAFAnimTreeEdGraphNode* FirstOld = AddNode(*Tree.Graph, FUAFUpgradeTestNodeDesc());
			UUAFAnimTreeEdGraphNode* SecondOld = AddNode(*Tree.Graph, FUAFUpgradeTestNodeDesc());
			UUAFAnimTreeEdGraphNode* FirstLeaf = AddNode(*Tree.Graph, FUAFSequencePlayerNodeDesc());
			UUAFAnimTreeEdGraphNode* SecondLeaf = AddNode(*Tree.Graph, FUAFSequencePlayerNodeDesc());

			// The old descriptor declared this pin on both nodes. Create them by hand, because the current
			// type does not
			FirstOld->CreatePin(EGPD_Input, UUAFAnimTreeEdGraphSchema::MakePosePinType(), FUAFUpgradeTestNodeDesc::OldInputPinName);
			SecondOld->CreatePin(EGPD_Input, UUAFAnimTreeEdGraphSchema::MakePosePinType(), FUAFUpgradeTestNodeDesc::OldInputPinName);
			Link(*FirstLeaf, FirstOld->FindPin(FUAFUpgradeTestNodeDesc::OldInputPinName, EGPD_Input));
			Link(*SecondLeaf, SecondOld->FindPin(FUAFUpgradeTestNodeDesc::OldInputPinName, EGPD_Input));

			Link(*FirstOld, Blend->GetInputPin(GET_MEMBER_NAME_CHECKED(FUAFTwoWayBlendDesc, InputA)));
			Link(*SecondOld, Blend->GetInputPin(GET_MEMBER_NAME_CHECKED(FUAFTwoWayBlendDesc, InputB)));
			Link(*Blend, Tree.Graph->FindOutputNode()->GetInputPin());

			// PostLoad rather than UpgradeNodeData: the call from the load path is what has no other coverage
			for (UEdGraphNode* Node : Tree.Graph->Nodes)
			{
				Node->PostLoad();
			}

			TestTrue(TEXT("A node below the root upgrades from its own PostLoad"),
				FirstOld->NodeData.GetScriptStruct() == FUAFUpgradedTestNodeDesc::StaticStruct());
			TestTrue(TEXT("So does its sibling, which no walk from the root would reach twice"),
				SecondOld->NodeData.GetScriptStruct() == FUAFUpgradedTestNodeDesc::StaticStruct());
			TestTrue(TEXT("A node whose descriptor asks for no upgrade keeps its type"),
				Blend->NodeData.GetScriptStruct() == FUAFTwoWayBlendDesc::StaticStruct());
			TestTrue(TEXT("A leaf keeps its type"),
				FirstLeaf->NodeData.GetScriptStruct() == FUAFSequencePlayerNodeDesc::StaticStruct());
		}

		// FUAFAnimNodeDescEx converts from its own serialization, which is what reaches a descriptor stored outside an
		// anim tree: a chooser result, a State Tree task, a layer, a system factory asset, a Run Anim Node pin default.
		// Binary load goes through PostSerialize
		{
			FUAFUpgradeTestNodeDesc OldDesc;
			OldDesc.bHasDeprecatedInput = true;

			FUAFAnimNodeDescEx DescEx;
			DescEx.SetBase(TInstancedStruct<FUAFAnimNodeDesc>::Make<FUAFUpgradeTestNodeDesc>(OldDesc));

			TestTrue(TEXT("The stored descriptor starts out old"),
				DescEx.GetBase().GetScriptStruct() == FUAFUpgradeTestNodeDesc::StaticStruct());

			// An empty reader is enough: PostSerialize only asks the archive whether it is loading
			TArray<uint8> Bytes;
			FMemoryReader Reader(Bytes);
			DescEx.PostSerialize(Reader);

			TestTrue(TEXT("PostSerialize converts the stored descriptor"),
				DescEx.GetBase().GetScriptStruct() == FUAFUpgradedTestNodeDesc::StaticStruct());

			// The baked node is what the runtime reads, so the rebuild has to see the replacement
			TestTrue(TEXT("The baked node is rebuilt from the replacement"),
				DescEx.Get().GetScriptStruct() == FUAFUpgradedTestNodeDesc::StaticStruct());
		}

		// A RigVM graph keeps a pin default as text, so that path runs through ImportTextItem instead
		{
			FUAFUpgradeTestNodeDesc OldDesc;
			OldDesc.bHasDeprecatedInput = true;

			FUAFAnimNodeDescEx Source;
			Source.SetBase(TInstancedStruct<FUAFAnimNodeDesc>::Make<FUAFUpgradeTestNodeDesc>(OldDesc));

			FString Text;
			FUAFAnimNodeDescEx::StaticStruct()->ExportText(Text, &Source, &Source, nullptr, PPF_None, nullptr);

			FUAFAnimNodeDescEx Imported;
			const TCHAR* Buffer = *Text;
			FStringOutputDevice ImportErrors;
			TestTrue(TEXT("The pin default text imports"), Imported.ImportTextItem(Buffer, PPF_None, nullptr, &ImportErrors));
			TestTrue(TEXT("The pin default import consumes the whole text"), Buffer != nullptr && *Buffer == TCHAR('\0'));

			TestTrue(TEXT("Text import converts the stored descriptor"),
				Imported.GetBase().GetScriptStruct() == FUAFUpgradedTestNodeDesc::StaticStruct());

			// A conversion skips the Refresh at the end of ImportTextItem, so the baked node depends on the rebuild in
			// the upgrade
			TestTrue(TEXT("Text import rebuilds the baked node from the replacement"),
				Imported.Get().GetScriptStruct() == FUAFUpgradedTestNodeDesc::StaticStruct());
		}

		return true;
	}

	IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAnimTreeGraph_UpgradeSlotType, "Animation.AnimNext.Editor.AnimTree.UpgradeSlotType", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

	bool FAnimTreeGraph_UpgradeSlotType::RunTest(const FString& InParameters)
	{
		// The declared type of the slot decides what an upgrade can store there. The base of a FUAFAnimNodeDescEx
		// holds any descriptor, so a modifier stored there can upgrade to a non-modifier
		{
			FUAFAnimNodeDescEx DescEx;
			DescEx.SetBase(TInstancedStruct<FUAFAnimNodeDesc>::Make<FUAFModifierToLeafUpgradeTestDesc>(FUAFModifierToLeafUpgradeTestDesc()));

			TestTrue(TEXT("A modifier base that upgrades to a non-modifier reports a change"), UpgradeDescEx(DescEx));
			TestTrue(TEXT("The base holds the non-modifier"),
				DescEx.GetBase().GetScriptStruct() == FUAFSequencePlayerNodeDesc::StaticStruct());
			TestTrue(TEXT("The baked node is rebuilt from the non-modifier"),
				DescEx.Get().GetScriptStruct() == FUAFSequencePlayerNodeDesc::StaticStruct());
		}

		// The refused upgrades below fire the ensure. Swallow it before it logs: under Gauntlet, -CrashForUAT adds marker
		// lines around the callstack that an expected error pattern would also have to match. The walk is a template,
		// and each instantiation has its own ensure, so the child entry block fires it too. An ensure fires once per
		// session, so the count is not checked. Other ensures still fail the test
		FEnsureScope UpgradeEnsureScope([](const FEnsureHandlerArgs& Args)
		{
			return Args.Expression != nullptr && FCStringAnsi::Strstr(Args.Expression, "CanStoreUpgrade") != nullptr;
		});

		// A modifier list holds modifiers only, so it keeps the modifier, and the ensure reports the upgrade
		{
			TArray<TInstancedStruct<FUAFModifierAnimNodeDesc>> Modifiers;
			Modifiers.Add(TInstancedStruct<FUAFModifierAnimNodeDesc>::Make<FUAFModifierToLeafUpgradeTestDesc>());

			TestFalse(TEXT("A modifier list refuses a non-modifier"), UpgradeModifierList(Modifiers));
			TestTrue(TEXT("The modifier list keeps the modifier"),
				Modifiers.Num() == 1 && Modifiers[0].GetScriptStruct() == FUAFModifierToLeafUpgradeTestDesc::StaticStruct());
		}

		// A child entry declared as TInstancedStruct<FUAFModifierAnimNodeDesc> holds modifiers only, the same as a
		// modifier list. The ensure may already have fired in an earlier run, so only the result tells the check ran
		{
			FUAFModifierSlotTestNodeDesc Desc;
			Desc.Modifier = TInstancedStruct<FUAFModifierAnimNodeDesc>::Make<FUAFModifierToLeafUpgradeTestDesc>();

			TInstancedStruct<FUAFAnimNodeDesc> Tree = TInstancedStruct<FUAFAnimNodeDesc>::Make<FUAFModifierSlotTestNodeDesc>(Desc);

			TestFalse(TEXT("A modifier child entry refuses a non-modifier"), UpgradeDescTree(Tree));
			TestTrue(TEXT("The modifier child entry keeps the modifier"),
				Tree.Get<FUAFModifierSlotTestNodeDesc>().Modifier.GetScriptStruct() == FUAFModifierToLeafUpgradeTestDesc::StaticStruct());
		}

		// The same child entry accepts a replacement that is a modifier, and stores it in place
		{
			FUAFModifierSlotTestNodeDesc Desc;
			Desc.Modifier = TInstancedStruct<FUAFModifierAnimNodeDesc>::Make<FUAFUpgradeTestModifierDesc>();

			TInstancedStruct<FUAFAnimNodeDesc> Tree = TInstancedStruct<FUAFAnimNodeDesc>::Make<FUAFModifierSlotTestNodeDesc>(Desc);

			TestTrue(TEXT("A modifier child entry accepts a modifier"), UpgradeDescTree(Tree));
			TestTrue(TEXT("The modifier child entry holds the replacement"),
				Tree.Get<FUAFModifierSlotTestNodeDesc>().Modifier.GetScriptStruct() == FUAFUpgradedTestNodeDesc::StaticStruct());
		}

		return true;
	}

	/**
	 * Counts the log lines that contain Pattern while it is in scope.
	 *
	 * An expected message can require a count of one or more, but not zero, so a test that must prove a warning
	 * stays out of the log counts the lines itself.
	 */
	class FScopedLogLineCounter : public FOutputDevice
	{
	public:
		explicit FScopedLogLineCounter(const TCHAR* InPattern)
			: Pattern(InPattern)
		{
			GLog->AddOutputDevice(this);
		}

		virtual ~FScopedLogLineCounter() override
		{
			GLog->RemoveOutputDevice(this);
		}

		int32 GetCount() const
		{
			return Count.load();
		}

		virtual bool CanBeUsedOnAnyThread() const override
		{
			return true;
		}

		// The redirector calls a device that allows multiple threads directly on the logging thread, without
		// buffering, so a line is counted before the log call returns
		virtual bool CanBeUsedOnMultipleThreads() const override
		{
			return true;
		}

		virtual void Serialize(const TCHAR* Message, ELogVerbosity::Type Verbosity, const FName& Category) override
		{
			if (FCString::Strstr(Message, Pattern) != nullptr)
			{
				Count++;
			}
		}

	private:
		const TCHAR* Pattern = nullptr;
		std::atomic<int32> Count = 0;
	};

	IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAnimTreeGraph_UpgradeDroppedLink, "Animation.AnimNext.Editor.AnimTree.UpgradeDroppedLink", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

	bool FAnimTreeGraph_UpgradeDroppedLink::RunTest(const FString& InParameters)
	{
		// A node that upgrades to a descriptor with no input for a linked pin loses that link. The warning on the node
		// goes away at the next compile, so the upgrade must also write the loss to the log
		{
			FTestAnimTree Tree;

			UUAFAnimTreeEdGraphNode* Node = AddNode(*Tree.Graph, FUAFModifierToLeafUpgradeTestDesc());
			UUAFAnimTreeEdGraphNode* Leaf = AddNode(*Tree.Graph, FUAFSequencePlayerNodeDesc());
			Link(*Leaf, Node->GetInputPin(GET_MEMBER_NAME_CHECKED(FUAFModifierAnimNodeDesc, Input)));
			Link(*Node, Tree.Graph->FindOutputNode()->GetInputPin());

			AddExpectedMessagePlain(TEXT("dropped the connection on input 'Input'"), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, 1);

			// Also proves that the counter sees the warning, so a count of zero below means something
			FScopedLogLineCounter DroppedLinkLines(TEXT("dropped the connection"));

			Node->PostLoad();

			TestTrue(TEXT("The node upgrades to a descriptor with no input"),
				Node->NodeData.GetScriptStruct() == FUAFSequencePlayerNodeDesc::StaticStruct());
			TestTrue(TEXT("The link from the leaf is gone"), Leaf->GetOutputPin()->LinkedTo.IsEmpty());
			TestEqual(TEXT("A dropped link logs one warning"), DroppedLinkLines.GetCount(), 1);
		}

		// ReconstructNode moves the link of a single renamed input to the single free input. That link is kept, so
		// the upgrade logs nothing
		{
			FTestAnimTree Tree;

			FUAFUpgradeTestNodeDesc OldDesc;
			OldDesc.bHasDeprecatedInput = true;

			UUAFAnimTreeEdGraphNode* Node = AddNode(*Tree.Graph, OldDesc);
			UUAFAnimTreeEdGraphNode* Leaf = AddNode(*Tree.Graph, FUAFSequencePlayerNodeDesc());

			// A pin name the replacement does not declare, so the link survives only through the rename
			const FName RenamedPinName(TEXT("OldPose"));
			Node->CreatePin(EGPD_Input, UUAFAnimTreeEdGraphSchema::MakePosePinType(), RenamedPinName);
			Link(*Leaf, Node->FindPin(RenamedPinName, EGPD_Input));
			Link(*Node, Tree.Graph->FindOutputNode()->GetInputPin());

			FScopedLogLineCounter DroppedLinkLines(TEXT("dropped the connection"));

			Node->PostLoad();

			const UEdGraphPin* InputPin = Node->GetInputPin(GET_MEMBER_NAME_CHECKED(FUAFModifierAnimNodeDesc, Input));
			TestTrue(TEXT("The node upgrades to a descriptor with one input"),
				Node->NodeData.GetScriptStruct() == FUAFUpgradedTestNodeDesc::StaticStruct());
			TestTrue(TEXT("The link moves to the new input"),
				InputPin != nullptr && InputPin->LinkedTo.Contains(Leaf->GetOutputPin()));
			TestEqual(TEXT("A kept link logs no warning"), DroppedLinkLines.GetCount(), 0);
		}

		// One output feeds two inputs of the node. The schema refuses that, but an old or pasted graph can hold it.
		// The replacement keeps the input it still declares and drops the other, and the drop must still be logged
		// although the output keeps a link to the node
		{
			FTestAnimTree Tree;

			FUAFUpgradeTestNodeDesc OldDesc;
			OldDesc.bHasDeprecatedInput = true;

			UUAFAnimTreeEdGraphNode* Node = AddNode(*Tree.Graph, OldDesc);
			UUAFAnimTreeEdGraphNode* Leaf = AddNode(*Tree.Graph, FUAFSequencePlayerNodeDesc());

			// The replacement declares Input, so that link stays. It declares nothing for OldPose, and Input is no
			// longer free when the reconstruct looks for a pin to move OldPose to
			const FName KeptPinName = GET_MEMBER_NAME_CHECKED(FUAFModifierAnimNodeDesc, Input);
			const FName DroppedPinName(TEXT("OldPose"));
			Node->CreatePin(EGPD_Input, UUAFAnimTreeEdGraphSchema::MakePosePinType(), KeptPinName);
			Node->CreatePin(EGPD_Input, UUAFAnimTreeEdGraphSchema::MakePosePinType(), DroppedPinName);
			Link(*Leaf, Node->FindPin(KeptPinName, EGPD_Input));
			Link(*Leaf, Node->FindPin(DroppedPinName, EGPD_Input));
			Link(*Node, Tree.Graph->FindOutputNode()->GetInputPin());

			AddExpectedMessagePlain(TEXT("dropped the connection on input 'OldPose'"), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, 1);

			FScopedLogLineCounter DroppedLinkLines(TEXT("dropped the connection"));

			Node->PostLoad();

			const UEdGraphPin* InputPin = Node->GetInputPin(KeptPinName);
			TestTrue(TEXT("The input the replacement declares keeps its link"),
				InputPin != nullptr && InputPin->LinkedTo.Contains(Leaf->GetOutputPin()));
			TestEqual(TEXT("The output keeps one link to the node"), Leaf->GetOutputPin()->LinkedTo.Num(), 1);
			TestEqual(TEXT("The dropped link of a shared output logs one warning"), DroppedLinkLines.GetCount(), 1);
		}

		return true;
	}

	IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAnimTreeGraph_ModifierUpgradeInPlace, "Animation.AnimNext.Editor.AnimTree.ModifierUpgradeInPlace", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

	bool FAnimTreeGraph_ModifierUpgradeInPlace::RunTest(const FString& InParameters)
	{
		// The walk runs on every editor load and text import of every modifier list, and almost always finds nothing to
		// convert. That case must not copy a modifier, or the subtree the modifier holds
		{
			TArray<TInstancedStruct<FUAFModifierAnimNodeDesc>> Modifiers;
			Modifiers.Add(TInstancedStruct<FUAFModifierAnimNodeDesc>::Make<FUAFCopyCountTestModifierDesc>());

			FUAFCopyCountTestModifierDesc::NumCopies = 0;

			TestFalse(TEXT("A modifier list with nothing to convert reports no change"), UpgradeModifierList(Modifiers));
			TestEqual(TEXT("A modifier list with nothing to convert copies no modifier"), FUAFCopyCountTestModifierDesc::NumCopies, 0);
		}

		// The same for the modifiers of a FUAFAnimNodeDescEx
		{
			FUAFAnimNodeDescEx DescEx = FUAFAnimNodeDescEx::Make(
				TInstancedStruct<FUAFAnimNodeDesc>::Make<FUAFSequencePlayerNodeDesc>(FUAFSequencePlayerNodeDesc()),
				{ TInstancedStruct<FUAFModifierAnimNodeDesc>::Make<FUAFCopyCountTestModifierDesc>() });

			FUAFCopyCountTestModifierDesc::NumCopies = 0;

			TestFalse(TEXT("A FUAFAnimNodeDescEx with nothing to convert reports no change"), UpgradeDescEx(DescEx));
			TestEqual(TEXT("A FUAFAnimNodeDescEx with nothing to convert copies no modifier"), FUAFCopyCountTestModifierDesc::NumCopies, 0);
		}

		// A modifier in the list of a FUAFAnimNodeDescEx converts where it is, and the baked node wraps the base in
		// the replacement
		{
			FUAFAnimNodeDescEx DescEx = FUAFAnimNodeDescEx::Make(
				TInstancedStruct<FUAFAnimNodeDesc>::Make<FUAFSequencePlayerNodeDesc>(FUAFSequencePlayerNodeDesc()),
				{ TInstancedStruct<FUAFModifierAnimNodeDesc>::Make<FUAFUpgradeTestModifierDesc>() });

			TestTrue(TEXT("A listed modifier of a FUAFAnimNodeDescEx reports a change"), UpgradeDescEx(DescEx));
			TestTrue(TEXT("The listed modifier of a FUAFAnimNodeDescEx was upgraded"),
				DescEx.GetModifiers().Num() == 1 && DescEx.GetModifiers()[0].GetScriptStruct() == FUAFUpgradedTestNodeDesc::StaticStruct());

			// Read the type before reading the struct: Get asserts on the wrong type
			const bool bBakedIsReplacement = DescEx.Get().GetScriptStruct() == FUAFUpgradedTestNodeDesc::StaticStruct();
			TestTrue(TEXT("The baked node is the replacement modifier"), bBakedIsReplacement);

			if (bBakedIsReplacement)
			{
				TestTrue(TEXT("The replacement modifier wraps the base"),
					DescEx.Get().Get<FUAFUpgradedTestNodeDesc>().Input.GetScriptStruct() == FUAFSequencePlayerNodeDesc::StaticStruct());
			}
		}

		// A load that converts bakes once. Every bake copies every modifier, so one SetBase gives the cost of one bake
		{
			FUAFAnimNodeDescEx DescEx = FUAFAnimNodeDescEx::Make(
				TInstancedStruct<FUAFAnimNodeDesc>::Make<FUAFSequencePlayerNodeDesc>(FUAFSequencePlayerNodeDesc()),
				{ TInstancedStruct<FUAFModifierAnimNodeDesc>::Make<FUAFCopyCountTestModifierDesc>() });

			FUAFUpgradeTestNodeDesc OldDesc;
			OldDesc.bHasDeprecatedInput = true;

			FUAFCopyCountTestModifierDesc::NumCopies = 0;
			DescEx.SetBase(TInstancedStruct<FUAFAnimNodeDesc>::Make<FUAFUpgradeTestNodeDesc>(OldDesc));
			const int32 NumCopiesPerBake = FUAFCopyCountTestModifierDesc::NumCopies;

			// An empty reader is enough: PostSerialize only asks the archive whether it is loading
			TArray<uint8> Bytes;
			FMemoryReader Reader(Bytes);

			FUAFCopyCountTestModifierDesc::NumCopies = 0;
			DescEx.PostSerialize(Reader);

			TestTrue(TEXT("A bake copies the modifier"), NumCopiesPerBake > 0);
			TestTrue(TEXT("PostSerialize converts the stored descriptor"),
				DescEx.GetBase().GetScriptStruct() == FUAFUpgradedTestNodeDesc::StaticStruct());
			TestEqual(TEXT("A load that converts bakes once"), FUAFCopyCountTestModifierDesc::NumCopies, NumCopiesPerBake);
		}

		// The walk works in the modifier itself, so a child that the modifier holds converts where it is
		{
			FUAFUpgradeTestNodeDesc OldDesc;
			OldDesc.bHasDeprecatedInput = true;

			FUAFScalePlayRateNodeDesc Modifier;
			Modifier.Input = TInstancedStruct<FUAFAnimNodeDesc>::Make<FUAFUpgradeTestNodeDesc>(OldDesc);

			TArray<TInstancedStruct<FUAFModifierAnimNodeDesc>> Modifiers;
			Modifiers.Add(TInstancedStruct<FUAFModifierAnimNodeDesc>::Make<FUAFScalePlayRateNodeDesc>(Modifier));

			TestTrue(TEXT("A child below a listed modifier reports a change"), UpgradeModifierList(Modifiers));

			// Read the type before reading the struct: Get asserts on the wrong type
			const bool bKeptType = Modifiers.Num() == 1 && Modifiers[0].GetScriptStruct() == FUAFScalePlayRateNodeDesc::StaticStruct();
			TestTrue(TEXT("The listed modifier keeps its own type"), bKeptType);

			if (bKeptType)
			{
				TestTrue(TEXT("The child below the listed modifier was upgraded"),
					Modifiers[0].Get<FUAFScalePlayRateNodeDesc>().Input.GetScriptStruct() == FUAFUpgradedTestNodeDesc::StaticStruct());
			}
		}

		return true;
	}

	/** A FUAFAnimNodeDescEx holding a descriptor that asks to be replaced. */
	static FUAFAnimNodeDescEx MakeDescExAwaitingUpgrade()
	{
		FUAFUpgradeTestNodeDesc OldDesc;
		OldDesc.bHasDeprecatedInput = true;

		FUAFAnimNodeDescEx DescEx;
		DescEx.SetBase(TInstancedStruct<FUAFAnimNodeDesc>::Make<FUAFUpgradeTestNodeDesc>(OldDesc));
		return DescEx;
	}

	/** One container that stores a descriptor, named by path rather than by C++ type. */
	struct FDescContainer
	{
		const TCHAR* StructPath = nullptr;
		const TCHAR* PropertyName = nullptr;
	};

	/**
	 * The FUAFAnimNodeDescEx property Container names, or null with a reason.
	 *
	 * Reflection rather than the C++ type on purpose. These structs live in modules this one does not link, and their
	 * virtuals are not exported, so naming them in C++ would not link even with the dependency added. Reaching them by
	 * path also means a new container costs one row here.
	 */
	static const FStructProperty* FindDescProperty(const FDescContainer& Container, UScriptStruct*& OutStruct, FString& OutError)
	{
		OutStruct = FindObject<UScriptStruct>(nullptr, Container.StructPath);
		if (OutStruct == nullptr)
		{
			OutError = FString::Printf(TEXT("%s is not loaded, so this container is not covered"), Container.StructPath);
			return nullptr;
		}

		const FStructProperty* DescProperty = CastField<FStructProperty>(OutStruct->FindPropertyByName(Container.PropertyName));
		if (DescProperty == nullptr || DescProperty->Struct != FUAFAnimNodeDescEx::StaticStruct())
		{
			OutError = FString::Printf(TEXT("%s has no FUAFAnimNodeDescEx property named %s"), Container.StructPath, Container.PropertyName);
			return nullptr;
		}

		return DescProperty;
	}

	IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAnimTreeGraph_ContainerUpgrade, "Animation.AnimNext.Editor.AnimTree.ContainerUpgrade", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

	bool FAnimTreeGraph_ContainerUpgrade::RunTest(const FString& InParameters)
	{
		// Containers that store a descriptor without going through the anim tree graph. Each is converted by
		// FUAFAnimNodeDescEx's own serialization or not at all
		const FDescContainer Containers[] =
		{
			{ TEXT("/Script/UAFChooser.AnimNodeResult"), TEXT("NodeData") },
			{ TEXT("/Script/UAFAnimNode.RigUnit_RunAnimNode_v2"), TEXT("AnimNode") },
			{ TEXT("/Script/UAFAnimNode.RigUnit_RunAnimNode_v1"), TEXT("AnimNode") },
			{ TEXT("/Script/UAFAnimNode.UAFSystemFactoryAsset_AnimNode"), TEXT("Node") },
			{ TEXT("/Script/UAFAnimNode.UAFRunAnimNodeData"), TEXT("Node") },
			{ TEXT("/Script/UAFStateTree.UAFAnimationTask"), TEXT("AnimNode") },
			{ TEXT("/Script/UAFStateTree.AnimNextStateTreeGraphInstanceTask"), TEXT("NodeDesc") },
			{ TEXT("/Script/UAFLayering.UAFDefaultLayerNodeDesc"), TEXT("Content") },
			{ TEXT("/Script/UAFLayering.UAFLayerConfig"), TEXT("BaseNodeDesc") },
			{ TEXT("/Script/UAFLayeringUncookedOnly.UAFLayerAssetProvider"), TEXT("LayerAssetAnimNodeDesc") },
			{ TEXT("/Script/UAFLayeringUncookedOnly.UAFLayerContentProviderWithInput"), TEXT("CustomInputPose") },
		};

		// A saved asset reaches the descriptor through tagged property serialization, which a direct PostSerialize
		// call cannot prove: the nested struct has to be visited for its hook to run at all
		for (const FDescContainer& Container : Containers)
		{
			UScriptStruct* ContainerStruct = nullptr;
			FString Error;
			const FStructProperty* DescProperty = FindDescProperty(Container, ContainerStruct, Error);
			if (DescProperty == nullptr)
			{
				AddError(Error);
				continue;
			}

			FStructOnScope Saved(ContainerStruct);
			*DescProperty->ContainerPtrToValuePtr<FUAFAnimNodeDescEx>(Saved.GetStructMemory()) = MakeDescExAwaitingUpgrade();

			// A proxy that writes object references as path strings. A descriptor lives in a TInstancedStruct,
			// which serializes its UScriptStruct pointer, and a plain memory archive refuses that
			TArray<uint8> Bytes;
			{
				FMemoryWriter Writer(Bytes);
				FObjectAndNameAsStringProxyArchive SaveProxy(Writer, /*bInLoadIfFindFails*/ false);
				ContainerStruct->SerializeItem(SaveProxy, Saved.GetStructMemory(), nullptr);
			}

			FStructOnScope Loaded(ContainerStruct);
			FMemoryReader Reader(Bytes);
			FObjectAndNameAsStringProxyArchive LoadProxy(Reader, /*bInLoadIfFindFails*/ false);
			ContainerStruct->SerializeItem(LoadProxy, Loaded.GetStructMemory(), nullptr);

			const FUAFAnimNodeDescEx& LoadedDescEx = *DescProperty->ContainerPtrToValuePtr<FUAFAnimNodeDescEx>(Loaded.GetStructMemory());

			TestTrue(FString::Printf(TEXT("Loading %s converts the descriptor it holds"), Container.StructPath),
				LoadedDescEx.GetBase().GetScriptStruct() == FUAFUpgradedTestNodeDesc::StaticStruct());
			TestTrue(FString::Printf(TEXT("Loading %s rebuilds its baked node from the replacement"), Container.StructPath),
				LoadedDescEx.Get().GetScriptStruct() == FUAFUpgradedTestNodeDesc::StaticStruct());
		}

		// Layer providers that keep a list of modifiers outside any FUAFAnimNodeDescEx. Each converts that list from
		// its own serialization
		const FDescContainer ModifierLists[] =
		{
			{ TEXT("/Script/UAFLayeringUncookedOnly.UAFCachedPoseProvider"), TEXT("ModifierNodes") },
			{ TEXT("/Script/UAFLayeringUncookedOnly.UAFExternalPoseProvider"), TEXT("ModifierNodes") },
		};

		using FModifierList = TArray<TInstancedStruct<FUAFModifierAnimNodeDesc>>;

		for (const FDescContainer& Container : ModifierLists)
		{
			UScriptStruct* ContainerStruct = FindObject<UScriptStruct>(nullptr, Container.StructPath);
			const FArrayProperty* ListProperty = ContainerStruct != nullptr ? CastField<FArrayProperty>(ContainerStruct->FindPropertyByName(Container.PropertyName)) : nullptr;
			if (ListProperty == nullptr)
			{
				AddError(FString::Printf(TEXT("%s has no modifier list named %s, so this container is not covered"), Container.StructPath, Container.PropertyName));
				continue;
			}

			auto IsListUpgraded = [ListProperty](const FStructOnScope& Scope)
				{
					const FModifierList& List = *ListProperty->ContainerPtrToValuePtr<FModifierList>(Scope.GetStructMemory());
					return List.Num() == 1 && List[0].GetScriptStruct() == FUAFUpgradedTestNodeDesc::StaticStruct();
				};

			FStructOnScope Saved(ContainerStruct);
			ListProperty->ContainerPtrToValuePtr<FModifierList>(Saved.GetStructMemory())->Add(TInstancedStruct<FUAFModifierAnimNodeDesc>::Make<FUAFUpgradeTestModifierDesc>());

			TArray<uint8> Bytes;
			{
				FMemoryWriter Writer(Bytes);
				FObjectAndNameAsStringProxyArchive SaveProxy(Writer, /*bInLoadIfFindFails*/ false);
				ContainerStruct->SerializeItem(SaveProxy, Saved.GetStructMemory(), nullptr);
			}

			FStructOnScope Loaded(ContainerStruct);
			FMemoryReader Reader(Bytes);
			FObjectAndNameAsStringProxyArchive LoadProxy(Reader, /*bInLoadIfFindFails*/ false);
			ContainerStruct->SerializeItem(LoadProxy, Loaded.GetStructMemory(), nullptr);

			TestTrue(FString::Printf(TEXT("Loading %s converts its modifier list"), Container.StructPath), IsListUpgraded(Loaded));

			// Text is the copy and paste path for a provider
			FString Text;
			ContainerStruct->ExportText(Text, Saved.GetStructMemory(), Saved.GetStructMemory(), nullptr, PPF_None, nullptr);

			FStructOnScope Imported(ContainerStruct);
			FStringOutputDevice ImportErrors;
			ContainerStruct->ImportText(*Text, Imported.GetStructMemory(), nullptr, PPF_None, &ImportErrors, ContainerStruct->GetName());

			TestTrue(FString::Printf(TEXT("%s imports without error"), Container.StructPath), ImportErrors.IsEmpty());
			TestTrue(FString::Printf(TEXT("Importing %s converts its modifier list"), Container.StructPath), IsListUpgraded(Imported));
		}

		// Run Anim Node keeps its descriptor as a RigVM pin default, which a graph stores as text. Text is therefore
		// the load path for that container, and it runs through ImportTextItem rather than PostSerialize
		{
			const FDescContainer RunAnimNode = { TEXT("/Script/UAFAnimNode.RigUnit_RunAnimNode_v2"), TEXT("AnimNode") };

			UScriptStruct* ContainerStruct = nullptr;
			FString Error;
			const FStructProperty* DescProperty = FindDescProperty(RunAnimNode, ContainerStruct, Error);
			if (DescProperty == nullptr)
			{
				AddError(Error);
				return false;
			}

			FStructOnScope Source(ContainerStruct);
			*DescProperty->ContainerPtrToValuePtr<FUAFAnimNodeDescEx>(Source.GetStructMemory()) = MakeDescExAwaitingUpgrade();

			FString PinDefault;
			ContainerStruct->ExportText(PinDefault, Source.GetStructMemory(), Source.GetStructMemory(), nullptr, PPF_None, nullptr);

			FStructOnScope Imported(ContainerStruct);
			FStringOutputDevice ImportErrors;
			ContainerStruct->ImportText(*PinDefault, Imported.GetStructMemory(), nullptr, PPF_None, &ImportErrors, ContainerStruct->GetName());

			const FUAFAnimNodeDescEx& ImportedDescEx = *DescProperty->ContainerPtrToValuePtr<FUAFAnimNodeDescEx>(Imported.GetStructMemory());

			TestTrue(TEXT("The Run Anim Node pin default imports without error"), ImportErrors.IsEmpty());
			TestTrue(TEXT("Importing a Run Anim Node pin default converts the descriptor it holds"),
				ImportedDescEx.GetBase().GetScriptStruct() == FUAFUpgradedTestNodeDesc::StaticStruct());
			TestTrue(TEXT("Importing a Run Anim Node pin default rebuilds its baked node from the replacement"),
				ImportedDescEx.Get().GetScriptStruct() == FUAFUpgradedTestNodeDesc::StaticStruct());
		}

		return true;
	}

	IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAnimTreeGraph_NestedUpgradeAskedOnce, "Animation.AnimNext.Editor.AnimTree.NestedUpgradeAskedOnce", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

	bool FAnimTreeGraph_NestedUpgradeAskedOnce::RunTest(const FString& InParameters)
	{
		// Every FUAFAnimNodeDescEx runs the upgrade from its own serialization, innermost first. A parent that walked
		// into a nested FUAFAnimNodeDescEx again would ask its replacement too, so a replacement that is itself
		// upgradable would convert a different number of times depending on its depth. The chained descriptor shows
		// the difference: asked once it becomes a FUAFUpgradeTestNodeDesc, asked twice a FUAFUpgradedTestNodeDesc
		FUAFTwoWayBlendDesc Root;
		Root.InputA = FUAFAnimNodeDescEx::Make(TInstancedStruct<FUAFAnimNodeDesc>::Make<FUAFChainedUpgradeTestNodeDesc>(FUAFChainedUpgradeTestNodeDesc()), {});
		Root.InputB = FUAFAnimNodeDescEx::Make(TInstancedStruct<FUAFAnimNodeDesc>::Make<FUAFSequencePlayerNodeDesc>(FUAFSequencePlayerNodeDesc()), {});

		const FUAFAnimNodeDescEx Saved = FUAFAnimNodeDescEx::Make(TInstancedStruct<FUAFAnimNodeDesc>::Make<FUAFTwoWayBlendDesc>(Root), {});
		UScriptStruct* DescExStruct = FUAFAnimNodeDescEx::StaticStruct();

		// Read the type before reading the struct: Get asserts on the wrong type
		auto GetNestedStruct = [](const FUAFAnimNodeDescEx& DescEx) -> const UScriptStruct*
			{
				if (DescEx.GetBase().GetScriptStruct() != FUAFTwoWayBlendDesc::StaticStruct())
				{
					return nullptr;
				}

				return DescEx.GetBase().Get<FUAFTwoWayBlendDesc>().InputA.GetBase().GetScriptStruct();
			};

		// Binary load, through tagged property serialization so the nested hook runs as it does for a saved asset
		{
			TArray<uint8> Bytes;
			{
				FMemoryWriter Writer(Bytes);
				FObjectAndNameAsStringProxyArchive SaveProxy(Writer, /*bInLoadIfFindFails*/ false);
				DescExStruct->SerializeItem(SaveProxy, const_cast<FUAFAnimNodeDescEx*>(&Saved), nullptr);
			}

			FUAFAnimNodeDescEx Loaded;
			FMemoryReader Reader(Bytes);
			FObjectAndNameAsStringProxyArchive LoadProxy(Reader, /*bInLoadIfFindFails*/ false);
			DescExStruct->SerializeItem(LoadProxy, &Loaded, nullptr);

			TestTrue(TEXT("A load upgrades a nested descriptor once"), GetNestedStruct(Loaded) == FUAFUpgradeTestNodeDesc::StaticStruct());
		}

		// Text import, the load path for a Run Anim Node pin default and for a paste
		{
			FString Text;
			DescExStruct->ExportText(Text, &Saved, &Saved, nullptr, PPF_None, nullptr);

			FUAFAnimNodeDescEx Imported;
			FStringOutputDevice ImportErrors;
			DescExStruct->ImportText(*Text, &Imported, nullptr, PPF_None, &ImportErrors, DescExStruct->GetName());

			TestTrue(TEXT("The descriptor imports without error"), ImportErrors.IsEmpty());
			TestTrue(TEXT("A text import upgrades a nested descriptor once"), GetNestedStruct(Imported) == FUAFUpgradeTestNodeDesc::StaticStruct());
		}

		return true;
	}

	/**
	 * Saves a FUAFAnimNodeDescEx and loads it back through tagged property serialization, as a saved asset loads.
	 * bWriteDeprecated also writes deprecated members, which a normal save skips, to stand in for old content.
	 */
	static FUAFAnimNodeDescEx LoadDescExCopy(const FUAFAnimNodeDescEx& Saved, bool bWriteDeprecated)
	{
		UScriptStruct* DescExStruct = FUAFAnimNodeDescEx::StaticStruct();

		TArray<uint8> Bytes;
		{
			FMemoryWriter Writer(Bytes);
			FObjectAndNameAsStringProxyArchive SaveProxy(Writer, /*bInLoadIfFindFails*/ false);
			if (bWriteDeprecated)
			{
				Writer.SetPortFlags(PPF_UseDeprecatedProperties);
				SaveProxy.SetPortFlags(PPF_UseDeprecatedProperties);
			}

			DescExStruct->SerializeItem(SaveProxy, const_cast<FUAFAnimNodeDescEx*>(&Saved), nullptr);
		}

		FUAFAnimNodeDescEx Loaded;
		FMemoryReader Reader(Bytes);
		FObjectAndNameAsStringProxyArchive LoadProxy(Reader, /*bInLoadIfFindFails*/ false);
		DescExStruct->SerializeItem(LoadProxy, &Loaded, nullptr);

		return Loaded;
	}

	IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAnimTreeGraph_MovedChildUpgrade, "Animation.AnimNext.Editor.AnimTree.MovedChildUpgrade", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

	bool FAnimTreeGraph_MovedChildUpgrade::RunTest(const FString& InParameters)
	{
		// An upgrade can move a child between a FUAFAnimNodeDescEx entry and a TInstancedStruct entry. Each loaded
		// descriptor must still be asked once: not skipped because it moved into a FUAFAnimNodeDescEx that nothing
		// serialized, and not asked again because it moved out of one that already upgraded itself

		// Out of a FUAFAnimNodeDescEx. Asked once, the chained child becomes a FUAFUpgradeTestNodeDesc
		{
			FUAFMoveOutOfDescExTestNodeDesc Old;
			Old.Input = FUAFAnimNodeDescEx::Make(TInstancedStruct<FUAFAnimNodeDesc>::Make<FUAFChainedUpgradeTestNodeDesc>(FUAFChainedUpgradeTestNodeDesc()), {});

			const FUAFAnimNodeDescEx Loaded = LoadDescExCopy(
				FUAFAnimNodeDescEx::Make(TInstancedStruct<FUAFAnimNodeDesc>::Make<FUAFMoveOutOfDescExTestNodeDesc>(Old), {}), /*bWriteDeprecated*/ false);

			// Read the type before reading the struct: Get asserts on the wrong type
			const bool bParentUpgraded = Loaded.GetBase().GetScriptStruct() == FUAFUpgradedTestNodeDesc::StaticStruct();
			TestTrue(TEXT("The parent upgrades to a modifier"), bParentUpgraded);

			if (bParentUpgraded)
			{
				TestTrue(TEXT("A child moved out of a FUAFAnimNodeDescEx is asked once"),
					Loaded.GetBase().Get<FUAFUpgradedTestNodeDesc>().Input.GetScriptStruct() == FUAFUpgradeTestNodeDesc::StaticStruct());
			}
		}

		// Into a FUAFAnimNodeDescEx. The old child upgrades to a FUAFUpgradedTestNodeDesc when it is asked
		auto GetMovedChild = [](const FUAFAnimNodeDescEx& DescEx) -> const UScriptStruct*
			{
				if (DescEx.GetBase().GetScriptStruct() != FUAFTwoWayBlendDesc::StaticStruct())
				{
					return nullptr;
				}

				return DescEx.GetBase().Get<FUAFTwoWayBlendDesc>().InputA.GetBase().GetScriptStruct();
			};

		FUAFUpgradeTestNodeDesc OldChild;
		OldChild.bHasDeprecatedInput = true;
		const TInstancedStruct<FUAFAnimNodeDesc> Child = TInstancedStruct<FUAFAnimNodeDesc>::Make<FUAFUpgradeTestNodeDesc>(OldChild);

		{
			FUAFMoveIntoDescExTestNodeDesc Old;
			Old.Child = Child;

			const FUAFAnimNodeDescEx Loaded = LoadDescExCopy(
				FUAFAnimNodeDescEx::Make(TInstancedStruct<FUAFAnimNodeDesc>::Make<FUAFMoveIntoDescExTestNodeDesc>(Old), {}), /*bWriteDeprecated*/ false);

			TestTrue(TEXT("A child moved into a FUAFAnimNodeDescEx is asked"), GetMovedChild(Loaded) == FUAFUpgradedTestNodeDesc::StaticStruct());
		}

		// From a deprecated member, which is not a pin but still holds a child that old content saved
		{
			FUAFDeprecatedChildTestNodeDesc Old;
			Old.Child_DEPRECATED = Child;

			const FUAFAnimNodeDescEx Loaded = LoadDescExCopy(
				FUAFAnimNodeDescEx::Make(TInstancedStruct<FUAFAnimNodeDesc>::Make<FUAFDeprecatedChildTestNodeDesc>(Old), {}), /*bWriteDeprecated*/ true);

			TestTrue(TEXT("A child in a deprecated member is asked"), GetMovedChild(Loaded) == FUAFUpgradedTestNodeDesc::StaticStruct());
		}

		return true;
	}

	IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAnimTreeGraph_CallFunctionLoadsOldData, "Animation.AnimNext.Editor.AnimTree.CallFunctionLoadsOldData", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

	bool FAnimTreeGraph_CallFunctionLoadsOldData::RunTest(const FString& InParameters)
	{
		const FAnimNextFunctionReference Reference = FAnimNextFunctionReference::FromEventName(FName("OldFunction"), nullptr);

		FUAFLegacyCallFunctionTestNodeDesc OldDesc;
		OldDesc.FunctionReference = Reference;
		OldDesc.CallSite = EUAFCallFunctionSite::PreUpdate;
		OldDesc.Input = TInstancedStruct<FUAFAnimNodeDesc>::Make<FUAFSequencePlayerNodeDesc>(FUAFSequencePlayerNodeDesc());

		auto IsLoadedFromOldDesc = [&Reference](const FUAFCallFunctionNodeDesc* Desc)
			{
				return Desc != nullptr
					&& Desc->FunctionCall.GetFunction() == Reference
					&& Desc->CallSite == EUAFCallFunctionSite::PreUpdate
					&& Desc->Input.GetScriptStruct() == FUAFSequencePlayerNodeDesc::StaticStruct();
			};

		// Tagged binary data, which is how an asset stores its tree
		{
			TArray<uint8> Bytes;
			{
				FMemoryWriter Writer(Bytes);
				FObjectAndNameAsStringProxyArchive SaveProxy(Writer, /*bInLoadIfFindFails*/ false);
				FUAFLegacyCallFunctionTestNodeDesc::StaticStruct()->SerializeItem(SaveProxy, &OldDesc, nullptr);
			}

			// SerializeItem rather than SerializeTaggedProperties, because only SerializeItem runs PostSerialize
			FUAFCallFunctionNodeDesc Loaded;
			FMemoryReader Reader(Bytes);
			FObjectAndNameAsStringProxyArchive LoadProxy(Reader, /*bInLoadIfFindFails*/ false);
			FUAFCallFunctionNodeDesc::StaticStruct()->SerializeItem(LoadProxy, &Loaded, nullptr);

			TestTrue(TEXT("Binary data keeps the function, the call site and the input"), IsLoadedFromOldDesc(&Loaded));
		}

		// Text is the load path for a Run Anim Node pin default and for pasted nodes
		{
			FUAFAnimNodeDescEx Source;
			Source.SetBase(TInstancedStruct<FUAFAnimNodeDesc>::Make<FUAFLegacyCallFunctionTestNodeDesc>(OldDesc));

			FString Text;
			FUAFAnimNodeDescEx::StaticStruct()->ExportText(Text, &Source, &Source, nullptr, PPF_None, nullptr);

			// The old type wrote the same fields under its own name
			const FString LegacyPath = FUAFLegacyCallFunctionTestNodeDesc::StaticStruct()->GetPathName();
			if (!TestTrue(TEXT("The text holds the old layout"), Text.Contains(LegacyPath)))
			{
				return false;
			}
			Text.ReplaceInline(*LegacyPath, *FUAFCallFunctionNodeDesc::StaticStruct()->GetPathName());

			FUAFAnimNodeDescEx Imported;
			const TCHAR* Buffer = *Text;
			FStringOutputDevice ImportErrors;
			TestTrue(TEXT("The old text imports"), Imported.ImportTextItem(Buffer, PPF_None, nullptr, &ImportErrors));
			TestTrue(TEXT("The old text imports without error"), ImportErrors.IsEmpty());
			TestTrue(TEXT("Text import keeps the stored node"), IsLoadedFromOldDesc(Imported.GetBase().GetPtr<FUAFCallFunctionNodeDesc>()));
			TestTrue(TEXT("Text import keeps the baked node"), IsLoadedFromOldDesc(Imported.Get().GetPtr<FUAFCallFunctionNodeDesc>()));
		}

		return true;
	}

	IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAnimTreeGraph_Diagnostics, "Animation.AnimNext.Editor.AnimTree.Diagnostics", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

	bool FAnimTreeGraph_Diagnostics::RunTest(const FString& InParameters)
	{
		// An empty graph is legal but useless, so it warns rather than errors.
		{
			FTestAnimTree Tree;
			FCompilerResultsLog Log;
			Log.SetSilentMode(true);

			TestTrue(TEXT("An empty graph compiles"), CompileGraphToNodeDesc(*Tree.Graph, *Tree.Asset, Log, ECompileReason::Compile));
			TestEqual(TEXT("An empty graph warns once"), Log.NumWarnings, 1);
			TestFalse(TEXT("An empty graph produces no descriptor"), Tree.Asset->NodeDesc.IsValid());
		}

		// A disabled node compiles to its first child.
		{
			FTestAnimTree Tree;
			UUAFAnimTreeEdGraphNode* Leaf = AddNode(*Tree.Graph, FUAFSequencePlayerNodeDesc());

			FUAFScalePlayRateNodeDesc ScaleDesc;
			ScaleDesc.PlayRateMultiplier.SetConstantValue(4.0f);
			UUAFAnimTreeEdGraphNode* Scale = AddNode(*Tree.Graph, ScaleDesc);
			// bUserAction must stay true, as it is in the editor's own disable command: a node disabled without it
			// looks like an automatically placed ghost node, and MakeLinkTo re-enables those.
			Scale->SetEnabledState(ENodeEnabledState::Disabled);

			Link(*Leaf, Scale->GetInputPin(GET_MEMBER_NAME_CHECKED(FUAFModifierAnimNodeDesc, Input)));
			Link(*Scale, Tree.Graph->FindOutputNode()->GetInputPin());

			FCompilerResultsLog Log;
			Log.SetSilentMode(true);

			TestTrue(TEXT("A graph with a disabled node compiles"), CompileGraphToNodeDesc(*Tree.Graph, *Tree.Asset, Log, ECompileReason::Compile));

			const UScriptStruct* CompiledStruct = Tree.Asset->NodeDesc.Get().GetScriptStruct();
			TestTrue(FString::Printf(TEXT("A disabled node is skipped to its child (got %s)"),
					CompiledStruct != nullptr ? *CompiledStruct->GetName() : TEXT("nothing")),
				CompiledStruct == FUAFSequencePlayerNodeDesc::StaticStruct());
		}

		// An unconnected input is reported but does not stop the compile, whatever the node type.
		{
			FTestAnimTree Tree;
			UUAFAnimTreeEdGraphNode* Scale = AddNode(*Tree.Graph, FUAFScalePlayRateNodeDesc());
			Link(*Scale, Tree.Graph->FindOutputNode()->GetInputPin());

			FCompilerResultsLog Log;
			Log.SetSilentMode(true);

			TestTrue(TEXT("An unconnected single-input node still compiles"), CompileGraphToNodeDesc(*Tree.Graph, *Tree.Asset, Log, ECompileReason::Compile));
			TestEqual(TEXT("The unconnected input warns"), Log.NumWarnings, 1);
			TestTrue(TEXT("The offending node is flagged"), Scale->bHasCompilerMessage);
		}

		// A node with several inputs may be usable with one leg empty, so that also only warns.
		{
			FTestAnimTree Tree;
			UUAFAnimTreeEdGraphNode* Leaf = AddNode(*Tree.Graph, FUAFSequencePlayerNodeDesc());
			UUAFAnimTreeEdGraphNode* Blend = AddNode(*Tree.Graph, FUAFTwoWayBlendDesc());

			Link(*Leaf, Blend->GetInputPin(GET_MEMBER_NAME_CHECKED(FUAFTwoWayBlendDesc, InputA)));
			Link(*Blend, Tree.Graph->FindOutputNode()->GetInputPin());

			FCompilerResultsLog Log;
			Log.SetSilentMode(true);

			TestTrue(TEXT("A half-connected blend still compiles"), CompileGraphToNodeDesc(*Tree.Graph, *Tree.Asset, Log, ECompileReason::Compile));
			TestEqual(TEXT("The empty leg warns"), Log.NumWarnings, 1);
			TestEqual(TEXT("The blend records one message"), Blend->GetCompilerMessages().Num(), 1);
		}

		// A node can have more than one thing wrong with it, and every problem should be kept.
		{
			FTestAnimTree Tree;
			UUAFAnimTreeEdGraphNode* Blend = AddNode(*Tree.Graph, FUAFTwoWayBlendDesc());
			Link(*Blend, Tree.Graph->FindOutputNode()->GetInputPin());

			FCompilerResultsLog Log;
			Log.SetSilentMode(true);
			CompileGraphToNodeDesc(*Tree.Graph, *Tree.Asset, Log, ECompileReason::Compile);

			TestEqual(TEXT("Both empty legs are recorded"), Blend->GetCompilerMessages().Num(), 2);
			TestTrue(TEXT("The badge mentions the first input"), Blend->ErrorMsg.Contains(TEXT("InputA")));
			TestTrue(TEXT("The badge mentions the second input too"), Blend->ErrorMsg.Contains(TEXT("InputB")));

			// Recompiling must not accumulate across runs.
			FCompilerResultsLog SecondLog;
			SecondLog.SetSilentMode(true);
			CompileGraphToNodeDesc(*Tree.Graph, *Tree.Asset, SecondLog, ECompileReason::Compile);
			TestEqual(TEXT("Recompiling replaces messages rather than appending"), Blend->GetCompilerMessages().Num(), 2);
		}

		// The schema makes fan-out unauthorable, but a migrated or pasted graph can still contain it.
		{
			FTestAnimTree Tree;
			UUAFAnimTreeEdGraphNode* Shared = AddNode(*Tree.Graph, FUAFSequencePlayerNodeDesc());
			UUAFAnimTreeEdGraphNode* Blend = AddNode(*Tree.Graph, FUAFTwoWayBlendDesc());

			Link(*Shared, Blend->GetInputPin(GET_MEMBER_NAME_CHECKED(FUAFTwoWayBlendDesc, InputA)));
			Link(*Shared, Blend->GetInputPin(GET_MEMBER_NAME_CHECKED(FUAFTwoWayBlendDesc, InputB)));
			Link(*Blend, Tree.Graph->FindOutputNode()->GetInputPin());

			TestEqual(TEXT("The test built a fan-out"), Shared->GetOutputPin()->LinkedTo.Num(), 2);

			FCompilerResultsLog Log;
			Log.SetSilentMode(true);

			TestFalse(TEXT("A shared pose fails to compile"), CompileGraphToNodeDesc(*Tree.Graph, *Tree.Asset, Log, ECompileReason::Compile));
		}

		// A cycle must be reported rather than recursed into.
		{
			FTestAnimTree Tree;
			UUAFAnimTreeEdGraphNode* First = AddNode(*Tree.Graph, FUAFScalePlayRateNodeDesc());
			UUAFAnimTreeEdGraphNode* Second = AddNode(*Tree.Graph, FUAFWritePoseToCacheNodeDesc());

			const FName InputName = GET_MEMBER_NAME_CHECKED(FUAFModifierAnimNodeDesc, Input);
			Link(*First, Second->GetInputPin(InputName));
			Link(*Second, First->GetInputPin(InputName));
			Link(*Second, Tree.Graph->FindOutputNode()->GetInputPin());

			FCompilerResultsLog Log;
			Log.SetSilentMode(true);

			TestFalse(TEXT("A cycle fails to compile"), CompileGraphToNodeDesc(*Tree.Graph, *Tree.Asset, Log, ECompileReason::Compile));
		}

		return true;
	}

	IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAnimTreeGraph_Clipboard, "Animation.AnimNext.Editor.AnimTree.Clipboard", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

	bool FAnimTreeGraph_Clipboard::RunTest(const FString& InParameters)
	{
		const FName ModifierInputName = GET_MEMBER_NAME_CHECKED(FUAFModifierAnimNodeDesc, Input);

		// Copying two connected nodes and pasting them back should give two more nodes, still connected to each other.
		{
			FTestAnimTree Tree;
			UUAFAnimTreeEdGraphNode* Leaf = AddNode(*Tree.Graph, FUAFSequencePlayerNodeDesc());
			UUAFAnimTreeEdGraphNode* Scale = AddNode(*Tree.Graph, FUAFScalePlayRateNodeDesc());
			Link(*Leaf, Scale->GetInputPin(ModifierInputName));

			TSet<UObject*> Selection;
			Selection.Add(Leaf);
			Selection.Add(Scale);

			const FString Exported = ExportNodesToText(Selection);
			TestFalse(TEXT("Selected nodes export to text"), Exported.IsEmpty());
			TestTrue(TEXT("Exported node text is recognised as pasteable"), CanPasteText(*Tree.Graph, Exported));

			const int32 NodesBefore = Tree.Graph->Nodes.Num();
			const FGraphBuildResult Result = PasteText(*Tree.Graph, FVector2f(400.0f, 0.0f), Exported);

			TestEqual(TEXT("Pasting adds a copy of each node"), Tree.Graph->Nodes.Num(), NodesBefore + 2);
			TestEqual(TEXT("Both copies are reported"), Result.CreatedNodes.Num(), 2);

			// The pasted scale node should be fed by the pasted leaf, not by the original.
			const UUAFAnimTreeEdGraphNode* PastedScale = nullptr;
			for (UUAFAnimTreeEdGraphNode* Created : Result.CreatedNodes)
			{
				if (Created->NodeData.GetScriptStruct() == FUAFScalePlayRateNodeDesc::StaticStruct())
				{
					PastedScale = Created;
				}
			}

			if (TestNotNull(TEXT("A scale node was pasted"), PastedScale))
			{
				if (PastedScale) // hack workaround for static analysis not realizing TestNotNull tests for null...
				{
					const UEdGraphPin* PastedInput = PastedScale->GetInputPin(ModifierInputName);
					TestEqual(TEXT("The pasted connection was kept"), PastedInput->LinkedTo.Num(), 1);
					TestFalse(TEXT("The copy is wired to the other copy, not the original"),
						PastedInput->LinkedTo.Contains(Leaf->GetOutputPin()));
				}
			}
		}

		// The output node cannot be copied, so a selection containing only it exports nothing.
		{
			FTestAnimTree Tree;
			TSet<UObject*> Selection;
			Selection.Add(Tree.Graph->FindOutputNode());

			TestTrue(TEXT("The output node is not copyable"), ExportNodesToText(Selection).IsEmpty());
		}

		// Pasting an FUAFAnimNodeDescEx, as copied from a details panel, rebuilds its whole chain.
		{
			const FUAFAnimNodeDescEx Source = FUAFAnimNodeDescEx::Make(
				TInstancedStruct<FUAFAnimNodeDesc>::Make<FUAFSequencePlayerNodeDesc>(FUAFSequencePlayerNodeDesc()),
				{ MakeScalePlayRate(2.0f), MakeCachePose(true) });

			FString ExportedText;
			FUAFAnimNodeDescEx::StaticStruct()->ExportText(ExportedText, &Source, &Source, nullptr, PPF_None, nullptr);

			FTestAnimTree Tree;
			TestTrue(TEXT("A descriptor blob is recognised as pasteable"), CanPasteText(*Tree.Graph, ExportedText));

			const FGraphBuildResult Result = PasteText(*Tree.Graph, FVector2f::ZeroVector, ExportedText);
			TestEqual(TEXT("The base and both modifiers each became a node"), Result.CreatedNodes.Num(), 3);
			TestTrue(TEXT("The outermost modifier is reported as the root"),
				Result.RootNode != nullptr && Result.RootNode->NodeData.GetScriptStruct() == FUAFWritePoseToCacheNodeDesc::StaticStruct());
		}

		// Pasting a bare descriptor, the form FInstancedStruct exports, makes a single node.
		{
			FUAFScalePlayRateNodeDesc ScaleDesc;
			ScaleDesc.PlayRateMultiplier.SetConstantValue(3.0f);
			const TInstancedStruct<FUAFAnimNodeDesc> Source =
				TInstancedStruct<FUAFAnimNodeDesc>::Make<FUAFScalePlayRateNodeDesc>(ScaleDesc);

			FString ExportedText;
			FInstancedStruct::StaticStruct()->ExportText(ExportedText, &static_cast<const FInstancedStruct&>(Source),
				&static_cast<const FInstancedStruct&>(Source), nullptr, PPF_None, nullptr);

			FTestAnimTree Tree;
			TestTrue(TEXT("A bare descriptor is recognised as pasteable"), CanPasteText(*Tree.Graph, ExportedText));

			const FGraphBuildResult Result = PasteText(*Tree.Graph, FVector2f::ZeroVector, ExportedText);
			TestEqual(TEXT("One node was created"), Result.CreatedNodes.Num(), 1);
			TestTrue(TEXT("It kept the descriptor type"),
				Result.RootNode != nullptr && Result.RootNode->NodeData.GetScriptStruct() == FUAFScalePlayRateNodeDesc::StaticStruct());
		}

		// Text that means nothing must be rejected rather than producing an empty node.
		{
			FTestAnimTree Tree;
			TestFalse(TEXT("Arbitrary text is not pasteable"), CanPasteText(*Tree.Graph, TEXT("just some words")));
			TestFalse(TEXT("Empty text is not pasteable"), CanPasteText(*Tree.Graph, FString()));
		}

		return true;
	}

	IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAnimTreeGraph_Editing, "Animation.AnimNext.Editor.AnimTree.Editing", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

	bool FAnimTreeGraph_Editing::RunTest(const FString& InParameters)
	{
		const FName ModifierInputName = GET_MEMBER_NAME_CHECKED(FUAFModifierAnimNodeDesc, Input);

		// Deleting out of the middle of a chain must not sever the tree below it.
		{
			FTestAnimTree Tree;
			UUAFAnimTreeEdGraphNode* Leaf = AddNode(*Tree.Graph, FUAFSequencePlayerNodeDesc());
			UUAFAnimTreeEdGraphNode* Middle = AddNode(*Tree.Graph, FUAFScalePlayRateNodeDesc());
			UUAFAnimTreeEdGraphOutputNode* OutputNode = Tree.Graph->FindOutputNode();

			Link(*Leaf, Middle->GetInputPin(ModifierInputName));
			Link(*Middle, OutputNode->GetInputPin());

			RemoveNodePreservingConnections(*Middle);

			TestTrue(TEXT("Deleting a node rejoins its child to its consumer"),
				OutputNode->GetInputPin()->LinkedTo.Contains(Leaf->GetOutputPin()));

			FCompilerResultsLog Log;
			Log.SetSilentMode(true);
			TestTrue(TEXT("The graph still compiles after a delete"), CompileGraphToNodeDesc(*Tree.Graph, *Tree.Asset, Log, ECompileReason::Compile));
			TestTrue(TEXT("The surviving child became the root"),
				Tree.Asset->NodeDesc.Get().GetScriptStruct() == FUAFSequencePlayerNodeDesc::StaticStruct());
		}

		// Dragging off an already-connected output splices the new node in rather than stealing the connection.
		{
			FTestAnimTree Tree;
			UUAFAnimTreeEdGraphNode* Leaf = AddNode(*Tree.Graph, FUAFSequencePlayerNodeDesc());
			UUAFAnimTreeEdGraphOutputNode* OutputNode = Tree.Graph->FindOutputNode();
			Link(*Leaf, OutputNode->GetInputPin());

			UUAFAnimTreeEdGraphNode* Inserted = AddNode(*Tree.Graph, FUAFScalePlayRateNodeDesc());
			Inserted->AutowireNewNode(Leaf->GetOutputPin());

			TestTrue(TEXT("The leaf now feeds the inserted node"),
				Inserted->GetInputPin(ModifierInputName)->LinkedTo.Contains(Leaf->GetOutputPin()));
			TestTrue(TEXT("The inserted node took over the old consumer"),
				OutputNode->GetInputPin()->LinkedTo.Contains(Inserted->GetOutputPin()));
			TestEqual(TEXT("The leaf still feeds exactly one consumer"), Leaf->GetOutputPin()->LinkedTo.Num(), 1);
		}

		// The same, dragging from an occupied input: the displaced child moves under the new node.
		{
			FTestAnimTree Tree;
			UUAFAnimTreeEdGraphNode* Leaf = AddNode(*Tree.Graph, FUAFSequencePlayerNodeDesc());
			UUAFAnimTreeEdGraphOutputNode* OutputNode = Tree.Graph->FindOutputNode();
			Link(*Leaf, OutputNode->GetInputPin());

			UUAFAnimTreeEdGraphNode* Inserted = AddNode(*Tree.Graph, FUAFScalePlayRateNodeDesc());
			Inserted->AutowireNewNode(OutputNode->GetInputPin());

			TestTrue(TEXT("The inserted node feeds the output"),
				OutputNode->GetInputPin()->LinkedTo.Contains(Inserted->GetOutputPin()));
			TestTrue(TEXT("The displaced leaf moved under the inserted node"),
				Inserted->GetInputPin(ModifierInputName)->LinkedTo.Contains(Leaf->GetOutputPin()));
		}

		return true;
	}

	IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAnimTreeGraph_Schema, "Animation.AnimNext.Editor.AnimTree.Schema", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

	bool FAnimTreeGraph_Schema::RunTest(const FString& InParameters)
	{
		FTestAnimTree Tree;
		const UUAFAnimTreeEdGraphSchema* Schema = CastChecked<UUAFAnimTreeEdGraphSchema>(Tree.Graph->GetSchema());

		UUAFAnimTreeEdGraphOutputNode* OutputNode = Tree.Graph->FindOutputNode();
		TestNotNull(TEXT("A new graph has an output node"), OutputNode);
		TestFalse(TEXT("The output node cannot be deleted"), OutputNode->CanUserDeleteNode());

		UUAFAnimTreeEdGraphNode* FirstLeaf = AddNode(*Tree.Graph, FUAFSequencePlayerNodeDesc());
		UUAFAnimTreeEdGraphNode* SecondLeaf = AddNode(*Tree.Graph, FUAFSequencePlayerNodeDesc());
		UUAFAnimTreeEdGraphNode* Blend = AddNode(*Tree.Graph, FUAFTwoWayBlendDesc());

		UEdGraphPin* InputAPin = Blend->GetInputPin(GET_MEMBER_NAME_CHECKED(FUAFTwoWayBlendDesc, InputA));
		UEdGraphPin* InputBPin = Blend->GetInputPin(GET_MEMBER_NAME_CHECKED(FUAFTwoWayBlendDesc, InputB));

		TestTrue(TEXT("A pose connects to a free input"), Schema->TryCreateConnection(FirstLeaf->GetOutputPin(), InputAPin));

		// One pose feeds one consumer, so reusing the leaf moves it rather than sharing it.
		TestTrue(TEXT("Reusing a pose is allowed"), Schema->TryCreateConnection(FirstLeaf->GetOutputPin(), InputBPin));
		TestEqual(TEXT("Reusing a pose moves it instead of sharing it"), FirstLeaf->GetOutputPin()->LinkedTo.Num(), 1);
		TestTrue(TEXT("The pose moved to the second input"), InputBPin->LinkedTo.Contains(FirstLeaf->GetOutputPin()));
		TestEqual(TEXT("The first input was vacated"), InputAPin->LinkedTo.Num(), 0);

		// One input holds one pose, so a second source replaces the first.
		TestTrue(TEXT("Filling an occupied input is allowed"), Schema->TryCreateConnection(SecondLeaf->GetOutputPin(), InputBPin));
		TestEqual(TEXT("An occupied input holds only the new pose"), InputBPin->LinkedTo.Num(), 1);
		TestEqual(TEXT("The displaced pose is disconnected"), FirstLeaf->GetOutputPin()->LinkedTo.Num(), 0);

		Schema->TryCreateConnection(Blend->GetOutputPin(), OutputNode->GetInputPin());

		const FPinConnectionResponse LoopResponse = Schema->CanCreateConnection(
			Blend->GetOutputPin(), Blend->GetInputPin(GET_MEMBER_NAME_CHECKED(FUAFTwoWayBlendDesc, InputA)));
		TestEqual(TEXT("A node cannot feed itself"), LoopResponse.Response, CONNECT_RESPONSE_DISALLOW);

		const FPinConnectionResponse IndirectLoopResponse = Schema->CanCreateConnection(
			Blend->GetOutputPin(), SecondLeaf->GetOutputPin());
		TestEqual(TEXT("Two outputs cannot connect"), IndirectLoopResponse.Response, CONNECT_RESPONSE_DISALLOW);

		return true;
	}

	IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAnimTreeGraph_BreakLinkIsUndoable, "Animation.AnimNext.Editor.AnimTree.BreakLinkIsUndoable", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

	bool FAnimTreeGraph_BreakLinkIsUndoable::RunTest(const FString& InParameters)
	{
		// The graph editor calls the schema directly to break a link, from the pin context menu, an Alt+click or a Ctrl+drag.
		// So the schema opens the undo transaction, or Ctrl+Z skips the edit and undoes an older one.
		// A local pointer with an explicit test keeps static analysis from flagging GEditor as null.
		UEditorEngine* Editor = GEditor;
		if (Editor == nullptr || Editor->Trans == nullptr)
		{
			AddError(TEXT("The test needs the editor transaction buffer"));
			return false;
		}

		UTransactor* Transactor = Editor->Trans;

		struct FBreakCase
		{
			const TCHAR* Name;
			const TCHAR* ExpectedTitle;
			bool bBreakAllLinks;
		};

		const FBreakCase BreakCases[] =
		{
			{ TEXT("BreakSinglePinLink"), TEXT("Break Pin Link"), false },
			{ TEXT("BreakPinLinks"), TEXT("Break Pin Links"), true },
		};

		const FName ModifierInputName = GET_MEMBER_NAME_CHECKED(FUAFModifierAnimNodeDesc, Input);

		for (const FBreakCase& BreakCase : BreakCases)
		{
			FTestAnimTree Tree;
			UUAFAnimTreeEdGraphNode* Leaf = AddNode(*Tree.Graph, FUAFSequencePlayerNodeDesc());
			UUAFAnimTreeEdGraphNode* Scale = AddNode(*Tree.Graph, FUAFScalePlayRateNodeDesc());
			UEdGraphPin* ScaleInputPin = Scale->GetInputPin(ModifierInputName);
			UEdGraphPin* LeafOutputPin = Leaf->GetOutputPin();
			Link(*Leaf, ScaleInputPin);
			Link(*Scale, Tree.GetOutputNodePin());

			// The queue also holds the undone transactions, and a new transaction removes them.
			// So count only the transactions that can be undone.
			const int32 NumUndoableBefore = Transactor->GetQueueLength() - Transactor->GetUndoCount();

			const UEdGraphSchema* Schema = Tree.Graph->GetSchema();
			if (BreakCase.bBreakAllLinks)
			{
				Schema->BreakPinLinks(*ScaleInputPin, /*bSendsNodeNotification*/ true);
			}
			else
			{
				Schema->BreakSinglePinLink(ScaleInputPin, LeafOutputPin);
			}

			TestFalse(FString::Printf(TEXT("%s: the link is broken"), BreakCase.Name), ScaleInputPin->LinkedTo.Contains(LeafOutputPin));

			// Without a new transaction, an undo reverts an older transaction that this test does not own.
			const int32 NumUndoableAfter = Transactor->GetQueueLength() - Transactor->GetUndoCount();
			if (!TestEqual(FString::Printf(TEXT("%s: the break makes one undo transaction"), BreakCase.Name), NumUndoableAfter, NumUndoableBefore + 1))
			{
				continue;
			}

			TestEqual(FString::Printf(TEXT("%s: the undo transaction has the expected title"), BreakCase.Name),
				Transactor->GetUndoContext().Title.ToString(), FString(BreakCase.ExpectedTitle));

			// As a compile does, so that the test can see the undo mark the graph again.
			Tree.Graph->bModifiedSinceCompile = false;

			if (!TestTrue(FString::Printf(TEXT("%s: the undo succeeds"), BreakCase.Name), Editor->UndoTransaction()))
			{
				continue;
			}

			// An undo can replace the pins of a node, so get them again.
			UEdGraphPin* RestoredScaleInputPin = Scale->GetInputPin(ModifierInputName);
			UEdGraphPin* RestoredLeafOutputPin = Leaf->GetOutputPin();
			if (!TestNotNull(FString::Printf(TEXT("%s: the input pin exists after the undo"), BreakCase.Name), RestoredScaleInputPin)
				|| !TestNotNull(FString::Printf(TEXT("%s: the output pin exists after the undo"), BreakCase.Name), RestoredLeafOutputPin))
			{
				continue;
			}

			TestTrue(FString::Printf(TEXT("%s: the undo restores the link on the input pin"), BreakCase.Name), RestoredScaleInputPin->LinkedTo.Contains(RestoredLeafOutputPin));
			TestTrue(FString::Printf(TEXT("%s: the undo restores the link on the output pin"), BreakCase.Name), RestoredLeafOutputPin->LinkedTo.Contains(RestoredScaleInputPin));
			TestTrue(FString::Printf(TEXT("%s: the undo marks the graph for compile"), BreakCase.Name), Tree.Graph->bModifiedSinceCompile);
		}

		return true;
	}

	/**
	 * Points the factory bridge at one test asset while in scope, so a test can drop an asset on a pin without real
	 * animation data. The editor module binds the bridge at startup, and the destructor puts those bindings back.
	 */
	class FScopedTestFactoryBridge
	{
	public:
		UE_NONCOPYABLE(FScopedTestFactoryBridge);

		// The descriptor that the factory makes for the test asset
		TInstancedStruct<FUAFAnimNodeDesc> DescToMake;

		// The times that a drop refused the asset
		int32 NumRefusals = 0;

		// The reason that the factory gives for an asset that it refuses
		FText RefusedReason;

		explicit FScopedTestFactoryBridge(const UObject* InAsset)
			: Asset(InAsset)
			, SavedIsAssetSupported(FUAFAnimNodeDescFactoryBridge::IsAssetSupported)
			, SavedMakeDescFromAsset(FUAFAnimNodeDescFactoryBridge::MakeDescFromAsset)
			, SavedSpawnAssetRefusedNotification(FUAFAnimNodeDescFactoryBridge::SpawnAssetRefusedNotification)
			, SavedGetAssetRefusedReason(FUAFAnimNodeDescFactoryBridge::GetAssetRefusedReason)
		{
			FUAFAnimNodeDescFactoryBridge::IsAssetSupported.BindLambda([this](const UObject* Query)
			{
				return Query == Asset;
			});
			FUAFAnimNodeDescFactoryBridge::MakeDescFromAsset.BindLambda([this](UObject* Query, const TInstancedStruct<FUAFAnimNodeDesc>& CurrentDesc)
			{
				return DescToMake;
			});
			FUAFAnimNodeDescFactoryBridge::SpawnAssetRefusedNotification.BindLambda([this](const UObject* Query)
			{
				++NumRefusals;
			});
			FUAFAnimNodeDescFactoryBridge::GetAssetRefusedReason.BindLambda([this](const UObject* Query)
			{
				return Query == Asset ? FText::GetEmpty() : RefusedReason;
			});
		}

		~FScopedTestFactoryBridge()
		{
			FUAFAnimNodeDescFactoryBridge::IsAssetSupported = SavedIsAssetSupported;
			FUAFAnimNodeDescFactoryBridge::MakeDescFromAsset = SavedMakeDescFromAsset;
			FUAFAnimNodeDescFactoryBridge::SpawnAssetRefusedNotification = SavedSpawnAssetRefusedNotification;
			FUAFAnimNodeDescFactoryBridge::GetAssetRefusedReason = SavedGetAssetRefusedReason;
		}

	private:
		const UObject* Asset = nullptr;
		FUAFAnimNodeDescFactoryBridge::FIsAssetSupported SavedIsAssetSupported;
		FUAFAnimNodeDescFactoryBridge::FMakeDescFromAsset SavedMakeDescFromAsset;
		FUAFAnimNodeDescFactoryBridge::FSpawnAssetRefusedNotification SavedSpawnAssetRefusedNotification;
		FUAFAnimNodeDescFactoryBridge::FGetAssetRefusedReason SavedGetAssetRefusedReason;
	};

	/** The descriptor types that the context menu offers when the author drags from FromPin. */
	static TArray<const UScriptStruct*> GetMenuDescStructs(const UUAFAnimTreeEdGraph& Graph, const UEdGraphPin* FromPin)
	{
		FGraphContextMenuBuilder Builder(&Graph);
		Builder.FromPin = FromPin;
		Graph.GetSchema()->GetGraphContextActions(Builder);

		TArray<const UScriptStruct*> Result;
		for (int32 ActionIndex = 0; ActionIndex < Builder.GetNumActions(); ++ActionIndex)
		{
			const TSharedPtr<FEdGraphSchemaAction>& Action = Builder.GetSchemaAction(ActionIndex);
			if (Action.IsValid() && Action->GetTypeId() == FUAFAnimTreeSchemaAction_NewNode::StaticGetTypeId())
			{
				Result.Add(StaticCastSharedPtr<FUAFAnimTreeSchemaAction_NewNode>(Action)->DescStruct);
			}
		}

		return Result;
	}

	IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAnimTreeGraph_ChildEntryBase,"Animation.AnimNext.Editor.AnimTree.ChildEntryBase", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

	bool FAnimTreeGraph_ChildEntryBase::RunTest(const FString& InParameters)
	{
		const FName SlotName = GET_MEMBER_NAME_CHECKED(FUAFModifierSlotTestNodeDesc, Modifier);
		const FName ModifierInputName = GET_MEMBER_NAME_CHECKED(FUAFModifierAnimNodeDesc, Input);

		// The pin shows the type that its child entry declares
		{
			FTestAnimTree Tree;
			UUAFAnimTreeEdGraphNode* Slot = AddNode(*Tree.Graph, FUAFModifierSlotTestNodeDesc());
			UEdGraphPin* SlotPin = Slot->GetInputPin(SlotName);

			TestTrue(TEXT("The slot pin shows the modifier base"),
				SlotPin != nullptr && SlotPin->PinType.PinSubCategoryObject == FUAFModifierAnimNodeDesc::StaticStruct());
		}

		// A non-modifier in a modifier slot does not compile. Old graphs and pasted text can hold this link, so the
		// test makes it without the schema
		{
			FTestAnimTree Tree;
			UUAFAnimTreeEdGraphNode* Leaf = AddNode(*Tree.Graph, FUAFSequencePlayerNodeDesc());
			UUAFAnimTreeEdGraphNode* Slot = AddNode(*Tree.Graph, FUAFModifierSlotTestNodeDesc());

			Link(*Leaf, Slot->GetInputPin(SlotName));
			Link(*Slot, Tree.Graph->FindOutputNode()->GetInputPin());

			FCompilerResultsLog Log;
			Log.SetSilentMode(true);

			TestFalse(TEXT("A non-modifier in a modifier slot fails to compile"), CompileGraphToNodeDesc(*Tree.Graph, *Tree.Asset, Log, ECompileReason::Compile));
			TestEqual(TEXT("The bad link reports one error"), Log.NumErrors, 1);
			TestTrue(TEXT("The slot node is flagged"), Slot->bHasCompilerMessage && Slot->ErrorType == EMessageSeverity::Error);
			TestTrue(TEXT("The badge names the input"), Slot->ErrorMsg.Contains(SlotName.ToString()));

			const TInstancedStruct<FUAFAnimNodeDesc> Compiled = Tree.Asset->NodeDesc.Get();
			TestTrue(TEXT("The slot node compiles"), Compiled.GetScriptStruct() == FUAFModifierSlotTestNodeDesc::StaticStruct());
			if (Compiled.GetScriptStruct() == FUAFModifierSlotTestNodeDesc::StaticStruct())
			{
				TestFalse(TEXT("The modifier slot stays empty"), Compiled.Get<FUAFModifierSlotTestNodeDesc>().Modifier.IsValid());
			}
		}

		// A modifier in the same slot compiles clean
		{
			FTestAnimTree Tree;
			UUAFAnimTreeEdGraphNode* Leaf = AddNode(*Tree.Graph, FUAFSequencePlayerNodeDesc());
			UUAFAnimTreeEdGraphNode* Scale = AddNode(*Tree.Graph, FUAFScalePlayRateNodeDesc());
			UUAFAnimTreeEdGraphNode* Slot = AddNode(*Tree.Graph, FUAFModifierSlotTestNodeDesc());

			Link(*Leaf, Scale->GetInputPin(ModifierInputName));
			Link(*Scale, Slot->GetInputPin(SlotName));
			Link(*Slot, Tree.Graph->FindOutputNode()->GetInputPin());

			FCompilerResultsLog Log;
			Log.SetSilentMode(true);

			TestTrue(TEXT("A modifier in a modifier slot compiles"), CompileGraphToNodeDesc(*Tree.Graph, *Tree.Asset, Log, ECompileReason::Compile));
			TestEqual(TEXT("A modifier in a modifier slot reports no error"), Log.NumErrors, 0);
			TestEqual(TEXT("A modifier in a modifier slot reports no warning"), Log.NumWarnings, 0);

			const TInstancedStruct<FUAFAnimNodeDesc> Compiled = Tree.Asset->NodeDesc.Get();
			TestTrue(TEXT("The slot node compiles"), Compiled.GetScriptStruct() == FUAFModifierSlotTestNodeDesc::StaticStruct());
			if (Compiled.GetScriptStruct() == FUAFModifierSlotTestNodeDesc::StaticStruct())
			{
				TestTrue(TEXT("The modifier slot holds the modifier"),
					Compiled.Get<FUAFModifierSlotTestNodeDesc>().Modifier.GetScriptStruct() == FUAFScalePlayRateNodeDesc::StaticStruct());
			}
		}

		// The schema refuses to make the link that the compiler rejects
		{
			FTestAnimTree Tree;
			const UUAFAnimTreeEdGraphSchema* Schema = CastChecked<UUAFAnimTreeEdGraphSchema>(Tree.Graph->GetSchema());

			UUAFAnimTreeEdGraphNode* Leaf = AddNode(*Tree.Graph, FUAFSequencePlayerNodeDesc());
			UUAFAnimTreeEdGraphNode* Scale = AddNode(*Tree.Graph, FUAFScalePlayRateNodeDesc());
			UUAFAnimTreeEdGraphNode* Slot = AddNode(*Tree.Graph, FUAFModifierSlotTestNodeDesc());
			UEdGraphPin* SlotPin = Slot->GetInputPin(SlotName);

			const FPinConnectionResponse LeafResponse = Schema->CanCreateConnection(Leaf->GetOutputPin(), SlotPin);
			TestEqual(TEXT("A non-modifier cannot connect to a modifier slot"), LeafResponse.Response, CONNECT_RESPONSE_DISALLOW);

			const FPinConnectionResponse ReversedLeafResponse = Schema->CanCreateConnection(SlotPin, Leaf->GetOutputPin());
			TestEqual(TEXT("The pin order does not matter"), ReversedLeafResponse.Response, CONNECT_RESPONSE_DISALLOW);

			const FPinConnectionResponse ScaleResponse = Schema->CanCreateConnection(Scale->GetOutputPin(), SlotPin);
			TestEqual(TEXT("A modifier can connect to a modifier slot"), ScaleResponse.Response, CONNECT_RESPONSE_MAKE);

			// An entry declared as TInstancedStruct<FUAFAnimNodeDesc> takes any descriptor
			const FPinConnectionResponse WideResponse = Schema->CanCreateConnection(Leaf->GetOutputPin(), Scale->GetInputPin(ModifierInputName));
			TestEqual(TEXT("A non-modifier can connect to a wide modifier input"), WideResponse.Response, CONNECT_RESPONSE_MAKE);

			// A DescEx entry also takes any descriptor
			UUAFAnimTreeEdGraphNode* Blend = AddNode(*Tree.Graph, FUAFTwoWayBlendDesc());
			const FPinConnectionResponse DescExResponse = Schema->CanCreateConnection(
				Leaf->GetOutputPin(), Blend->GetInputPin(GET_MEMBER_NAME_CHECKED(FUAFTwoWayBlendDesc, InputA)));
			TestEqual(TEXT("A non-modifier can connect to a DescEx input"), DescExResponse.Response, CONNECT_RESPONSE_MAKE);
		}

		// A drag from a pin offers only the nodes that the new link can take, because a refused link leaves the new
		// node unconnected
		{
			FTestAnimTree Tree;
			UUAFAnimTreeEdGraphNode* Scale = AddNode(*Tree.Graph, FUAFScalePlayRateNodeDesc());
			UUAFAnimTreeEdGraphNode* Slot = AddNode(*Tree.Graph, FUAFModifierSlotTestNodeDesc());

			const TArray<const UScriptStruct*> SlotMenu = GetMenuDescStructs(*Tree.Graph, Slot->GetInputPin(SlotName));
			TestTrue(TEXT("A drag from a modifier slot offers a modifier"), SlotMenu.Contains(FUAFScalePlayRateNodeDesc::StaticStruct()));
			TestFalse(TEXT("A drag from a modifier slot does not offer a non-modifier"), SlotMenu.Contains(FUAFSequencePlayerNodeDesc::StaticStruct()));

			const TArray<const UScriptStruct*> WideMenu = GetMenuDescStructs(*Tree.Graph, Scale->GetInputPin(ModifierInputName));
			TestTrue(TEXT("A drag from a wide input offers a non-modifier"), WideMenu.Contains(FUAFSequencePlayerNodeDesc::StaticStruct()));
		}

		// A drop on a pin makes a node only if the link to the pin can take it. The test bridge stands in for the
		// factory, so any object will do as the asset
		{
			FTestAnimTree Tree;
			const UUAFAnimTreeEdGraphSchema* Schema = CastChecked<UUAFAnimTreeEdGraphSchema>(Tree.Graph->GetSchema());

			UUAFAnimTreeEdGraphNode* Leaf = AddNode(*Tree.Graph, FUAFSequencePlayerNodeDesc());
			UUAFAnimTreeEdGraphNode* Slot = AddNode(*Tree.Graph, FUAFModifierSlotTestNodeDesc());
			UEdGraphPin* SlotPin = Slot->GetInputPin(SlotName);

			UCurveFloat* Asset = NewObject<UCurveFloat>(GetTransientPackage(), NAME_None, RF_Transient);
			const TArray<FAssetData> Assets = { FAssetData(Asset) };
			FScopedTestFactoryBridge Bridge(Asset);

			FString Tooltip;
			bool bOkIcon = false;

			// A non-modifier asset over a modifier slot
			Bridge.DescToMake = TInstancedStruct<FUAFAnimNodeDesc>::Make<FUAFSequencePlayerNodeDesc>();
			Schema->GetAssetsPinHoverMessage(Assets, SlotPin, Tooltip, bOkIcon);
			TestFalse(TEXT("The hover refuses a non-modifier over a modifier slot"), bOkIcon);

			const int32 NumNodes = Tree.Graph->Nodes.Num();
			Schema->DroppedAssetsOnPin(Assets, FVector2f::ZeroVector, SlotPin);
			TestEqual(TEXT("A drop of a non-modifier on a modifier slot adds no node"), Tree.Graph->Nodes.Num(), NumNodes);
			TestEqual(TEXT("A drop of a non-modifier on a modifier slot tells the author"), Bridge.NumRefusals, 1);

			// An asset that makes a node with a modifier slot, over the output of a non-modifier. The new node's first
			// input is the slot, which cannot take the pose
			Bridge.DescToMake = TInstancedStruct<FUAFAnimNodeDesc>::Make<FUAFModifierSlotTestNodeDesc>();
			Schema->GetAssetsPinHoverMessage(Assets, Leaf->GetOutputPin(), Tooltip, bOkIcon);
			TestFalse(TEXT("The hover refuses a modifier slot node over a non-modifier output"), bOkIcon);

			Schema->DroppedAssetsOnPin(Assets, FVector2f::ZeroVector, Leaf->GetOutputPin());
			TestEqual(TEXT("A drop of a modifier slot node on a non-modifier output adds no node"), Tree.Graph->Nodes.Num(), NumNodes);
			TestEqual(TEXT("A drop of a modifier slot node on a non-modifier output tells the author"), Bridge.NumRefusals, 2);

			// A modifier asset over the modifier slot
			Bridge.DescToMake = TInstancedStruct<FUAFAnimNodeDesc>::Make<FUAFScalePlayRateNodeDesc>();
			Schema->GetAssetsPinHoverMessage(Assets, SlotPin, Tooltip, bOkIcon);
			TestTrue(FString::Printf(TEXT("The hover accepts a modifier over a modifier slot (tooltip '%s')"), *Tooltip), bOkIcon);

			Schema->DroppedAssetsOnPin(Assets, FVector2f::ZeroVector, SlotPin);
			TestEqual(TEXT("A drop of a modifier on a modifier slot adds a node"), Tree.Graph->Nodes.Num(), NumNodes + 1);
			TestEqual(TEXT("The new modifier feeds the slot"), SlotPin->LinkedTo.Num(), 1);
			TestEqual(TEXT("A drop that succeeds does not refuse"), Bridge.NumRefusals, 2);
		}

		return true;
	}

	IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAnimTreeGraph_AssetRefusedReason, "Animation.AnimNext.Editor.AnimTree.AssetRefusedReason", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

	// A drag of an asset that the factory refuses shows the reason that the factory gives, in place of the general
	// message. The test bridge supports one asset only, so a second object stands in for the refused asset
	bool FAnimTreeGraph_AssetRefusedReason::RunTest(const FString& InParameters)
	{
		FTestAnimTree Tree;
		const UUAFAnimTreeEdGraphSchema* Schema = CastChecked<UUAFAnimTreeEdGraphSchema>(Tree.Graph->GetSchema());

		UCurveFloat* SupportedAsset = NewObject<UCurveFloat>(GetTransientPackage(), NAME_None, RF_Transient);
		UCurveFloat* RefusedAsset = NewObject<UCurveFloat>(GetTransientPackage(), NAME_None, RF_Transient);
		const TArray<FAssetData> RefusedAssets = { FAssetData(RefusedAsset) };
		FScopedTestFactoryBridge Bridge(SupportedAsset);

		FString Tooltip;
		bool bOkIcon = true;

		Schema->GetAssetsGraphHoverMessage(RefusedAssets, Tree.Graph, Tooltip, bOkIcon);
		TestFalse(TEXT("The hover refuses an asset that the factory refuses"), bOkIcon);
		TestFalse(TEXT("A refusal without a reason shows the general message"), Tooltip.IsEmpty());
		const FString GeneralMessage = Tooltip;

		Bridge.RefusedReason = FText::FromString(TEXT("This test asset reads an input that no node provides."));
		Schema->GetAssetsGraphHoverMessage(RefusedAssets, Tree.Graph, Tooltip, bOkIcon);
		TestFalse(TEXT("The hover still refuses the asset when the factory gives a reason"), bOkIcon);
		TestEqual(TEXT("The hover shows the reason that the factory gives"), Tooltip, Bridge.RefusedReason.ToString());
		TestNotEqual(TEXT("The reason replaces the general message"), Tooltip, GeneralMessage);

		// The hover over an asset that the factory supports shows no reason
		Schema->GetAssetsGraphHoverMessage({ FAssetData(SupportedAsset) }, Tree.Graph, Tooltip, bOkIcon);
		TestTrue(FString::Printf(TEXT("The hover accepts a supported asset (tooltip '%s')"), *Tooltip), bOkIcon);
		return true;
	}
}

#endif // WITH_DEV_AUTOMATION_TESTS && WITH_EDITOR
