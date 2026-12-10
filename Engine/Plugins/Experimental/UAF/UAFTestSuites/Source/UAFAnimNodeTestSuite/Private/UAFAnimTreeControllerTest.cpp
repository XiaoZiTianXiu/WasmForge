// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS && WITH_EDITOR

#include "AnimNextRigVMAssetEditorData.h"
#include "AnimNode/UAFAnimTree_EditorData.h"
#include "AnimNode/UAFAnimTreeController.h"
#include "AnimNode/UAFAnimTreeEdGraph.h"
#include "AnimNode/UAFAnimTreeEdGraphNode.h"
#include "AnimNode/UAFAnimTreeGraphLayout.h"
#include "AnimNode/UAFAnimTreeGraphUtils.h"
#include "AnimNode/UAFAnimTreeLibrary.h"
#include "EdGraph/EdGraph.h"
#include "EdGraphNode_Comment.h"
#include "Entries/AnimNextVariableEntry.h"
#include "GraphEditor.h"
#include "HAL/PlatformTime.h"
#include "Editor.h"
#include "Editor/Transactor.h"
#include "Layout/SlateRect.h"
#include "Math/Vector.h"
#include "Misc/CoreMisc.h"
#include "Misc/ITransaction.h"
#include "UAF/AnimNodeCore/UAFAnimNodeDescEx.h"
#include "UAF/AnimNodeCore/UAFAnimTree.h"
#include "UAF/AnimNodes/UAFModifyCurveNode.h"
#include "UAF/AnimNodes/UAFOffsetRootBoneNode.h"
#include "UAF/AnimNodes/UAFScalePlayRateNode.h"
#include "UAF/AnimNodes/UAFSequencePlayerNode.h"
#include "UAF/AnimNodes/UAFTwoWayBlendNode.h"
#include "UAF/AnimNodes/UAFWritePoseToCacheNode.h"
#include "UAF/AnimTree/UAFAnimTreeGraphEditorUtils.h"
#include "UAFAnimTreeValidationTestTypes.h"
#include "UObject/UObjectGlobals.h"
#include "UncookedOnlyUtils.h"

namespace UE::UAF::AnimNode::Tests
{
	namespace
	{
		// File-local, as the sibling anim tree test files are merged into one translation unit by a unity build

		/** Collects the errors the controller reports, which would otherwise fail the test as logged errors. */
		struct FControllerErrors
		{
			TArray<FString> Messages;
			FScopedScriptExceptionHandler Handler{ [this](ELogVerbosity::Type, const TCHAR* InMessage, const TCHAR*) { Messages.Add(InMessage); } };

			/** How many errors were reported since the last call. */
			int32 Take()
			{
				const int32 Num = Messages.Num();
				Messages.Reset();
				return Num;
			}
		};

		/**
		 * Node data holding any struct at all, as script can pass for a TInstancedStruct parameter: the Python plugin wraps
		 * whatever struct it is given without checking the base. Every TInstancedStruct has FInstancedStruct's layout.
		 */
		const TInstancedStruct<FUAFAnimNodeDesc>& AsNodeData(const FInstancedStruct& InStruct)
		{
			return reinterpret_cast<const TInstancedStruct<FUAFAnimNodeDesc>&>(InStruct);
		}

		/** A transient anim tree, made as scripts make one. */
		struct FControllerTestTree
		{
			UUAFAnimTree* Asset = nullptr;
			UUAFAnimTreeController* Controller = nullptr;

			FControllerTestTree()
			{
				Asset = UUAFAnimTreeLibrary::CreateAnimTreeAsset(FString(), TEXT("ControllerTestTree"));
				Controller = Asset != nullptr ? UUAFAnimTreeLibrary::GetAnimTreeController(Asset) : nullptr;
			}

			/** Compiles the tree now. False when the compile reported errors. */
			bool Compile() const
			{
				return Controller->Compile();
			}

			/** Two sequence players blended, the blend scaled, the scale feeding the output. */
			void BuildBlendTree() const
			{
				Controller->AddNode(TInstancedStruct<FUAFAnimNodeDesc>::Make<FUAFSequencePlayerNodeDesc>(), FVector2D::ZeroVector, TEXT("ClipA"));
				Controller->AddNode(TInstancedStruct<FUAFAnimNodeDesc>::Make<FUAFSequencePlayerNodeDesc>(), FVector2D::ZeroVector, TEXT("ClipB"));
				Controller->AddNode(TInstancedStruct<FUAFAnimNodeDesc>::Make<FUAFTwoWayBlendDesc>(), FVector2D::ZeroVector, TEXT("Blend"));
				Controller->AddNode(TInstancedStruct<FUAFAnimNodeDesc>::Make<FUAFScalePlayRateNodeDesc>(), FVector2D::ZeroVector, TEXT("Scale"));
				Controller->AddLink(TEXT("ClipA.Pose"), TEXT("Blend.InputA"));
				Controller->AddLink(TEXT("ClipB.Pose"), TEXT("Blend.InputB"));
				Controller->AddLink(TEXT("Blend.Pose"), TEXT("Scale.Input"));
				Controller->SetOutputPose(TEXT("Scale"));
			}

			const FUAFTwoWayBlendDesc* GetBlend(FName InNodeName = TEXT("Blend")) const
			{
				const UUAFAnimTreeEdGraphNode* Node = Cast<UUAFAnimTreeEdGraphNode>(Controller->GetNode(InNodeName));
				return Node != nullptr ? Node->NodeData.GetPtr<FUAFTwoWayBlendDesc>() : nullptr;
			}
		};
	}

	IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAnimTreeController_Nodes, "Animation.AnimNext.Editor.AnimTree.Controller.Nodes", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

	bool FAnimTreeController_Nodes::RunTest(const FString& InParameters)
	{
		FControllerTestTree Tree;
		if (!TestNotNull(TEXT("A script can make an anim tree and get its controller"), Tree.Controller))
		{
			return false;
		}
		UUAFAnimTreeController& Controller = *Tree.Controller;
		FControllerErrors Errors;

		TestTrue(TEXT("The two way blend is an available node type"), Controller.GetAvailableNodeTypes().Contains(FUAFTwoWayBlendDesc::StaticStruct()));

		// A node takes the descriptor it is given, values and all
		TInstancedStruct<FUAFAnimNodeDesc> BlendData = TInstancedStruct<FUAFAnimNodeDesc>::Make<FUAFTwoWayBlendDesc>();
		BlendData.GetMutable<FUAFTwoWayBlendDesc>().bSyncPhase = false;
		BlendData.GetMutable<FUAFTwoWayBlendDesc>().Alpha.SetConstantValue(0.25f);
		const FName Blend = Controller.AddNode(BlendData, FVector2D(10.0, 20.0), TEXT("Blend"));
		const FName Taken = Controller.AddNode(BlendData, FVector2D::ZeroVector, TEXT("Blend"));
		const FName Unnamed = Controller.AddNode(BlendData);
		TestEqual(TEXT("A node gets the name it asks for"), Blend, FName(TEXT("Blend")));
		TestEqual(TEXT("A taken name is made unique"), Taken, FName(TEXT("Blend_1")));
		TestTrue(TEXT("An unnamed node is named after its type"), Unnamed.ToString().StartsWith(TEXT("TwoWayBlend")));
		TestTrue(TEXT("A node has its descriptor's type"), Controller.GetNodeType(Blend) == FUAFTwoWayBlendDesc::StaticStruct());
		TestTrue(TEXT("A node lands where it is put"), Controller.GetNodePosition(Blend).Equals(FVector2D(10.0, 20.0)));
		if (TestNotNull(TEXT("The node holds a blend"), Tree.GetBlend()))
		{
			TestFalse(TEXT("A plain value came across"), Tree.GetBlend()->bSyncPhase);
			TestEqual(TEXT("A bindable's constant came across"), Tree.GetBlend()->Alpha.GetConstantValue(), 0.25f);
		}
		TestEqual(TEXT("No errors adding nodes"), Errors.Take(), 0);

		// Script can hand over any struct for node data, so the type is checked rather than trusted
		FInstancedStruct NotADesc;
		NotADesc.InitializeAs<FVector>();
		FInstancedStruct HiddenDesc;
		HiddenDesc.InitializeAs<FUAFValidationTestNodeDesc>();
		TestTrue(TEXT("Empty node data adds nothing"), Controller.AddNode(TInstancedStruct<FUAFAnimNodeDesc>()).IsNone());
		TestTrue(TEXT("A struct that is not a descriptor adds nothing"), Controller.AddNode(AsNodeData(NotADesc)).IsNone());
		TestTrue(TEXT("A descriptor no menu offers adds nothing"), Controller.AddNode(AsNodeData(HiddenDesc)).IsNone());
		TestTrue(TEXT("A name with a '.' is refused"), Controller.AddNode(BlendData, FVector2D::ZeroVector, TEXT("Bad.Name")).IsNone());
		TestEqual(TEXT("Each refusal reports an error"), Errors.Take(), 4);
		TestEqual(TEXT("And adds no node"), Controller.GetNodeNames().Num(), 3);

		// A taken name can fail, or update the node that has it, for a script that repeats its edits
		TestTrue(TEXT("A taken name fails when asked to"), Controller.AddNode(BlendData, FVector2D::ZeroVector, TEXT("Blend"), EUAFAnimTreeNameClash::Fail).IsNone());
		TestEqual(TEXT("Which reports an error"), Errors.Take(), 1);
		BlendData.GetMutable<FUAFTwoWayBlendDesc>().Alpha.SetConstantValue(0.75f);
		TestEqual(TEXT("A taken name updates its node when asked to"), Controller.AddNode(BlendData, FVector2D::ZeroVector, TEXT("Blend"), EUAFAnimTreeNameClash::UpdateExisting), Blend);
		TestEqual(TEXT("Which takes the new data"), Tree.GetBlend()->Alpha.GetConstantValue(), 0.75f);
		TestTrue(TEXT("And stays where it was"), Controller.GetNodePosition(Blend).Equals(FVector2D(10.0, 20.0)));
		TestEqual(TEXT("Without a node being added"), Controller.GetNodeNames().Num(), 3);

		// What the user sees of a node
		TestEqual(TEXT("A node's title is the one it shows"), Controller.GetNodeTitle(Blend), FString(TEXT("Two Way Blend")));
		TestNull(TEXT("A blend has no asset"), Controller.GetNodeAsset(Blend));
		TestNull(TEXT("A name that names no node has no type"), Controller.GetNodeType(TEXT("Nope")));
		TestEqual(TEXT("And raises, as every lookup but GetNode does"), Errors.Take(), 1);
		TestNull(TEXT("GetNode tests whether a node exists"), Controller.GetNode(TEXT("Nope")));
		TestEqual(TEXT("Without raising"), Errors.Take(), 0);

		// A descriptor from a module this test does not link against, known only by its path, and set through
		// reflection - so the API needs nothing from a type beyond what script sees
		const UScriptStruct* PluginType = FindObject<UScriptStruct>(nullptr, TEXT("/Script/UAFAnimNodeTestData.UAFTestAnimNodeData"));
		if (TestNotNull(TEXT("The test data module's descriptor is loaded"), PluginType))
		{
			FInstancedStruct PluginData;
			PluginData.InitializeAs(PluginType);
			const FProperty* BoolProperty = PluginType->FindPropertyByName(TEXT("BoolVal"));
			if (TestNotNull(TEXT("It has a bool"), BoolProperty))
			{
				BoolProperty->ImportText_InContainer(TEXT("(ConstantValue=False)"), PluginData.GetMutableMemory(), nullptr, PPF_None);
			}

			const FName PluginNode = Controller.AddNode(AsNodeData(PluginData), FVector2D::ZeroVector, TEXT("Plugin"));
			PluginData.GetMutable<FUAFAnimNodeDesc>().NodeName = PluginNode;
			TestTrue(TEXT("A plugin's descriptor can be placed"), Controller.GetNodeType(PluginNode) == PluginType);

			const TInstancedStruct<FUAFAnimNodeDesc> ReadBack = Controller.GetNodeData(PluginNode);
			TestTrue(TEXT("Its data reads back as its own type"), ReadBack.GetScriptStruct() == PluginType);
			TestTrue(TEXT("With its values"), PluginType->CompareScriptStruct(ReadBack.GetMemory(), PluginData.GetMemory(), PPF_None));
		}

		const TArray<FName> PinNames = Controller.GetPinNames(Blend);
		TestTrue(TEXT("A blend has its inputs then its output"), PinNames == TArray<FName>{ TEXT("InputA"), TEXT("InputB"), UUAFAnimTreeEdGraphNode::PosePinName });

		TestEqual(TEXT("Rename returns the new name"), Controller.RenameNode(Taken, TEXT("Renamed")), FName(TEXT("Renamed")));
		TestNotNull(TEXT("The node is found by its new name"), Controller.GetNode(TEXT("Renamed")));

		TestEqual(TEXT("A rename can change only the case"), Controller.RenameNode(TEXT("Renamed"), TEXT("renamed")), FName(TEXT("renamed")));
		const UEdGraphNode* Recased = Controller.GetNode(TEXT("renamed"));
		TestTrue(TEXT("The node takes the new case"), Recased != nullptr && Recased->GetName().Equals(TEXT("renamed"), ESearchCase::CaseSensitive));
		TestEqual(TEXT("Rename back"), Controller.RenameNode(TEXT("renamed"), TEXT("Renamed")), FName(TEXT("Renamed")));

		TestTrue(TEXT("Nodes can be removed together"), Controller.RemoveNodes({ TEXT("Renamed"), Unnamed }));
		TestNull(TEXT("A removed node is gone"), Controller.GetNode(TEXT("Renamed")));
		TestEqual(TEXT("A removed node's name is free to take"),
			Controller.AddNode(TInstancedStruct<FUAFAnimNodeDesc>::Make<FUAFTwoWayBlendDesc>(), FVector2D::ZeroVector, TEXT("Renamed"), EUAFAnimTreeNameClash::Fail),
			FName(TEXT("Renamed")));
		TestTrue(TEXT("Remove it keeping connections"), Controller.RemoveNode(TEXT("Renamed"), /*bPreserveConnections*/ true));
		TestEqual(TEXT("A node removed keeping connections frees its name too"), Controller.RenameNode(Blend, TEXT("Renamed")), FName(TEXT("Renamed")));

		// The editor's delete command removes through the graph utilities rather than the controller
		if (UUAFAnimTreeEdGraphNode* EditorDeleted = Cast<UUAFAnimTreeEdGraphNode>(Controller.GetNode(TEXT("Renamed"))))
		{
			UncookedOnly::AnimTreeGraph::RemoveNodePreservingConnections(*EditorDeleted);
			TestEqual(TEXT("A node the editor deletes frees its name"),
				Controller.AddNode(BlendData, FVector2D::ZeroVector, TEXT("Renamed"), EUAFAnimTreeNameClash::Fail),
				FName(TEXT("Renamed")));
		}
		const FName Comment = Controller.AddCommentNode(TEXT("Note"), FVector2D::ZeroVector, FVector2D(400.0, 300.0), FLinearColor::White, TEXT("Note"));
		if (UEdGraphNode* EditorDeletedComment = Controller.GetNode(Comment))
		{
			UncookedOnly::AnimTreeGraph::RemoveNodeFromGraph(*EditorDeletedComment);
			TestEqual(TEXT("A comment the editor deletes frees its name"),
				Controller.AddCommentNode(TEXT("Note"), FVector2D::ZeroVector, FVector2D(400.0, 300.0), FLinearColor::White, TEXT("Note")),
				FName(TEXT("Note")));
		}
		TestEqual(TEXT("No errors reusing the names"), Errors.Take(), 0);
		TestFalse(TEXT("The output node cannot be removed"), Controller.RemoveNode(Controller.GetOutputNodeName()));
		TestEqual(TEXT("Which reports an error"), Errors.Take(), 1);

		return true;
	}

	IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAnimTreeController_NodeData, "Animation.AnimNext.Editor.AnimTree.Controller.NodeData", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

	bool FAnimTreeController_NodeData::RunTest(const FString& InParameters)
	{
		FControllerTestTree Tree;
		if (!TestNotNull(TEXT("Controller"), Tree.Controller))
		{
			return false;
		}
		UUAFAnimTreeController& Controller = *Tree.Controller;
		FControllerErrors Errors;

		Tree.BuildBlendTree();

		// Read, edit, write back - the round trip a script makes
		TInstancedStruct<FUAFAnimNodeDesc> Data = Controller.GetNodeData(TEXT("Blend"));
		TestTrue(TEXT("Node data reads back as its type"), Data.GetScriptStruct() == FUAFTwoWayBlendDesc::StaticStruct());
		TestFalse(TEXT("Its pose inputs are empty: they are links"), Data.Get<FUAFTwoWayBlendDesc>().InputA.IsValid());
		Data.GetMutable<FUAFTwoWayBlendDesc>().Alpha.SetConstantValue(0.75f);
		TestTrue(TEXT("Set node data"), Controller.SetNodeData(TEXT("Blend"), Data));
		TestEqual(TEXT("The node took it"), Tree.GetBlend()->Alpha.GetConstantValue(), 0.75f);
		TestEqual(TEXT("Its links are untouched"), Controller.GetLinkedPin(TEXT("Blend.InputA")), FString(TEXT("ClipA.Pose")));

		// Children in the data are not how pose inputs are set, so they are dropped rather than duplicating the links
		Data.GetMutable<FUAFTwoWayBlendDesc>().InputA = FUAFAnimNodeDescEx::Make(TInstancedStruct<FUAFAnimNodeDesc>::Make<FUAFSequencePlayerNodeDesc>(), {});
		TestTrue(TEXT("Set node data holding a child"), Controller.SetNodeData(TEXT("Blend"), Data));
		TestFalse(TEXT("The child is not kept"), Tree.GetBlend()->InputA.IsValid());
		TestEqual(TEXT("And the link stays"), Controller.GetLinkedPin(TEXT("Blend.InputA")), FString(TEXT("ClipA.Pose")));

		FInstancedStruct NotADesc;
		NotADesc.InitializeAs<FVector>();
		TestFalse(TEXT("Data that is not a descriptor is refused"), Controller.SetNodeData(TEXT("Blend"), AsNodeData(NotADesc)));
		TestEqual(TEXT("Which reports an error"), Errors.Take(), 1);
		TestEqual(TEXT("And changes nothing"), Tree.GetBlend()->Alpha.GetConstantValue(), 0.75f);

		// Data of another type changes the node's type, keeping the links its new type has room for
		TestTrue(TEXT("Set data of another type"), Controller.SetNodeData(TEXT("Scale"), TInstancedStruct<FUAFAnimNodeDesc>::Make<FUAFOffsetRootBoneNodeDesc>()));
		TestTrue(TEXT("The node changed type"), Controller.GetNodeType(TEXT("Scale")) == FUAFOffsetRootBoneNodeDesc::StaticStruct());
		TestEqual(TEXT("It kept its input"), Controller.GetLinkedPin(TEXT("Scale.Input")), FString(TEXT("Blend.Pose")));
		TestEqual(TEXT("And still feeds the output"), Controller.GetOutputPoseNode(), FName(TEXT("Scale")));

		// Retyping as the editor's type picker does keeps the values the types share
		TestTrue(TEXT("Retype by struct"), Controller.SetNodeType(TEXT("Scale"), FUAFScalePlayRateNodeDesc::StaticStruct()));
		TestEqual(TEXT("A retyped node keeps its links"), Controller.GetLinkedPin(TEXT("Scale.Input")), FString(TEXT("Blend.Pose")));
		TestFalse(TEXT("A type that is not a descriptor is refused"), Controller.SetNodeType(TEXT("Scale"), TBaseStructure<FVector>::Get()));
		TestFalse(TEXT("A type hidden from the editor is refused"), Controller.SetNodeType(TEXT("Scale"), FUAFWritePoseToCacheNodeDesc::StaticStruct()));
		TestEqual(TEXT("Each refusal reports an error"), Errors.Take(), 2);
		TestTrue(TEXT("A refused retype keeps the type"), Controller.GetNodeType(TEXT("Scale")) == FUAFScalePlayRateNodeDesc::StaticStruct());

		// Both types have an Alpha, at different offsets: after the blend's inputs, and after the modifier base.
		// The value has to be read where the old type keeps it.
		{
			TInstancedStruct<FUAFAnimNodeDesc> RetypedData = TInstancedStruct<FUAFAnimNodeDesc>::Make<FUAFTwoWayBlendDesc>();
			RetypedData.GetMutable<FUAFTwoWayBlendDesc>().Alpha.SetConstantValue(0.3f);
			const FName Retyped = Controller.AddNode(RetypedData, FVector2D::ZeroVector, TEXT("Retyped"));

			TestTrue(TEXT("Retype a blend to a type sharing Alpha"), Controller.SetNodeType(Retyped, FUAFOffsetRootBoneNodeDesc::StaticStruct()));
			TestEqual(TEXT("Alpha carries across at its new offset"), Controller.GetNodeData(Retyped).Get<FUAFOffsetRootBoneNodeDesc>().Alpha.GetConstantValue(), 0.3f);

			TestTrue(TEXT("Retype it back"), Controller.SetNodeType(Retyped, FUAFTwoWayBlendDesc::StaticStruct()));
			TestEqual(TEXT("Alpha carries back"), Controller.GetNodeData(Retyped).Get<FUAFTwoWayBlendDesc>().Alpha.GetConstantValue(), 0.3f);

			Controller.RemoveNode(Retyped);
			TestEqual(TEXT("No errors retyping"), Errors.Take(), 0);
		}

		// A whole tree written as nested descriptors, the way a tree compiles
		TInstancedStruct<FUAFAnimNodeDesc> Nested = TInstancedStruct<FUAFAnimNodeDesc>::Make<FUAFScalePlayRateNodeDesc>();
		{
			TInstancedStruct<FUAFAnimNodeDesc> NestedBlend = TInstancedStruct<FUAFAnimNodeDesc>::Make<FUAFTwoWayBlendDesc>();
			NestedBlend.GetMutable<FUAFTwoWayBlendDesc>().Alpha.SetConstantValue(0.5f);

			// Through the base property, as set_editor_property('base_node', ...) fills a descriptor ex from script,
			// which leaves its baked node empty for the controller to build
			FUAFAnimNodeDescEx ChildA;
			const TInstancedStruct<FUAFAnimNodeDesc> ChildABase = TInstancedStruct<FUAFAnimNodeDesc>::Make<FUAFSequencePlayerNodeDesc>();
			if (const FProperty* BaseProperty = FUAFAnimNodeDescEx::StaticStruct()->FindPropertyByName(TEXT("BaseNode")))
			{
				BaseProperty->CopyCompleteValue(BaseProperty->ContainerPtrToValuePtr<void>(&ChildA), &ChildABase);
			}
			TestFalse(TEXT("A descriptor ex filled through its base property has no baked node"), ChildA.IsValid());
			NestedBlend.GetMutable<FUAFTwoWayBlendDesc>().InputA = ChildA;
			NestedBlend.GetMutable<FUAFTwoWayBlendDesc>().InputB = FUAFAnimNodeDescEx::Make(TInstancedStruct<FUAFAnimNodeDesc>::Make<FUAFSequencePlayerNodeDesc>(), {});

			Nested.GetMutable<FUAFScalePlayRateNodeDesc>().Input = NestedBlend;
		}

		const TArray<FName> Built = Controller.AddNodesFromDesc(Nested, FVector2D(0.0, 600.0));
		TestEqual(TEXT("A node for each descriptor"), Built.Num(), 4);
		TestEqual(TEXT("No errors building a nested tree"), Errors.Take(), 0);
		if (Built.Num() == 4)
		{
			TestTrue(TEXT("The root comes first"), Controller.GetNodeType(Built[0]) == FUAFScalePlayRateNodeDesc::StaticStruct());
			TestTrue(TEXT("Nodes are named after their types"), Built[0].ToString().StartsWith(TEXT("ScalePlayRate")));
			TestTrue(TEXT("The root lands where it is put"), Controller.GetNodePosition(Built[0]).Equals(FVector2D(0.0, 600.0)));

			const FString RootInput = Controller.GetLinkedPin(Built[0].ToString() + TEXT(".Input"));
			FString BlendName, Unused;
			RootInput.Split(TEXT("."), &BlendName, &Unused);
			TestTrue(TEXT("The root takes the blend"), Controller.GetNodeType(FName(*BlendName)) == FUAFTwoWayBlendDesc::StaticStruct());
			TestEqual(TEXT("The blend kept its values"), Tree.GetBlend(FName(*BlendName))->Alpha.GetConstantValue(), 0.5f);
			TestFalse(TEXT("A child given through its base is linked"), Controller.GetLinkedPin(BlendName + TEXT(".InputA")).IsEmpty());
			TestFalse(TEXT("A child given baked is linked"), Controller.GetLinkedPin(BlendName + TEXT(".InputB")).IsEmpty());
		}

		TInstancedStruct<FUAFAnimNodeDesc> BadNested = TInstancedStruct<FUAFAnimNodeDesc>::Make<FUAFScalePlayRateNodeDesc>();
		BadNested.GetMutable<FUAFScalePlayRateNodeDesc>().Input = TInstancedStruct<FUAFAnimNodeDesc>::Make<FUAFValidationTestNodeDesc>();
		const int32 NodesBefore = Controller.GetNodeNames().Num();
		TestTrue(TEXT("A tree with a bad descriptor deep in it is refused"), Controller.AddNodesFromDesc(BadNested).IsEmpty());
		TestEqual(TEXT("Which reports an error"), Errors.Take(), 1);
		TestEqual(TEXT("Before making any node"), Controller.GetNodeNames().Num(), NodesBefore);

		// A modifier on a FUAFAnimNodeDescEx input becomes a node too, so it is checked and named as any other
		FUAFTwoWayBlendDesc ModifiedBlend;
		ModifiedBlend.InputA = FUAFAnimNodeDescEx::Make(TInstancedStruct<FUAFAnimNodeDesc>::Make<FUAFSequencePlayerNodeDesc>(),
			{ TInstancedStruct<FUAFModifierAnimNodeDesc>::Make<FUAFScalePlayRateNodeDesc>() });
		const TArray<FName> WithModifier = Controller.AddNodesFromDesc(TInstancedStruct<FUAFAnimNodeDesc>::Make<FUAFTwoWayBlendDesc>(ModifiedBlend));
		TestEqual(TEXT("The blend, the modifier and the player are built"), WithModifier.Num(), 3);
		TestTrue(TEXT("An unnamed modifier is named after its type"),
			WithModifier.ContainsByPredicate([](FName InName) { return InName.ToString().StartsWith(TEXT("ScalePlayRate")); }));

		FUAFTwoWayBlendDesc HiddenModifierBlend;
		HiddenModifierBlend.InputA = FUAFAnimNodeDescEx::Make(TInstancedStruct<FUAFAnimNodeDesc>::Make<FUAFSequencePlayerNodeDesc>(),
			{ TInstancedStruct<FUAFModifierAnimNodeDesc>::Make<FUAFUpgradedTestNodeDesc>() });
		const int32 NodesBeforeModifier = Controller.GetNodeNames().Num();
		TestTrue(TEXT("A modifier no menu offers is refused"),
			Controller.AddNodesFromDesc(TInstancedStruct<FUAFAnimNodeDesc>::Make<FUAFTwoWayBlendDesc>(HiddenModifierBlend)).IsEmpty());
		TestEqual(TEXT("Which reports an error"), Errors.Take(), 1);
		TestEqual(TEXT("Before making any node"), Controller.GetNodeNames().Num(), NodesBeforeModifier);

		// Bindings: made on the asset declaring the source, then assigned in the node data like any other value
		TestNotNull(TEXT("Add a variable to bind to"), UUAFRigVMAssetLibrary::AddVariable(Tree.Asset, TEXT("Speed"), EPropertyBagPropertyType::Float,
			EPropertyBagContainerType::None, nullptr, TEXT("1.5"), /*bSetupUndoRedo*/ false, /*bPrintPythonCommand*/ false));
		const TInstancedStruct<FBindableValueBase> SpeedBinding = UUAFRigVMAssetLibrary::MakeVariableBinding(Tree.Asset, TEXT("Speed"));
		if (TestTrue(TEXT("A binding is made as the bindable type that holds the variable"), SpeedBinding.GetScriptStruct() == FBindableFloat::StaticStruct()))
		{
			TInstancedStruct<FUAFAnimNodeDesc> ScaleData = Controller.GetNodeData(TEXT("Scale"));
			ScaleData.GetMutable<FUAFScalePlayRateNodeDesc>().PlayRateMultiplier = SpeedBinding.Get<FBindableFloat>();
			TestTrue(TEXT("Node data holding the binding is accepted"), Controller.SetNodeData(TEXT("Scale"), ScaleData));
		}
		const TInstancedStruct<FUAFAnimNodeDesc> BoundScaleData = Controller.GetNodeData(TEXT("Scale"));
		const FBindableFloat& PlayRate = BoundScaleData.Get<FUAFScalePlayRateNodeDesc>().PlayRateMultiplier;
		TestTrue(TEXT("The binding is in the node data"), PlayRate.HasBinding());

		FName SourceName;
		FString SubPropertyPath;
		bool bIsFunction = true;
		UUAFRigVMAsset* SourceOwner = nullptr;
		TestTrue(TEXT("The binding reads back"), UUAFRigVMAssetLibrary::GetBindingSource(TInstancedStruct<FBindableValueBase>::Make<FBindableFloat>(PlayRate), SourceName, SubPropertyPath, bIsFunction, SourceOwner));
		TestEqual(TEXT("To the variable"), SourceName, FName(TEXT("Speed")));
		TestFalse(TEXT("Which is not a function"), bIsFunction);
		TestTrue(TEXT("Declared by the anim tree"), SourceOwner == Tree.Asset);
		TestFalse(TEXT("A bindable holding a constant has no source"), UUAFRigVMAssetLibrary::GetBindingSource(TInstancedStruct<FBindableValueBase>::Make<FBindableFloat>(), SourceName, SubPropertyPath, bIsFunction, SourceOwner));

		const TArray<FUAFVariableInfo> Variables = UUAFRigVMAssetLibrary::GetVariables(Tree.Asset);
		TestTrue(TEXT("The tree lists its variable"), Variables.ContainsByPredicate([](const FUAFVariableInfo& InVariable) { return InVariable.Name == TEXT("Speed") && !InVariable.Type.IsEmpty() && InVariable.ValueType == EPropertyBagPropertyType::Float && InVariable.ContainerType == EPropertyBagContainerType::None; }));
		auto ListsSpeed = [](const TArray<FUAFBindingSourceInfo>& InSources)
		{
			return InSources.ContainsByPredicate([](const FUAFBindingSourceInfo& InSource) { return InSource.Name == TEXT("Speed") && !InSource.bIsFunction; });
		};
		TestTrue(TEXT("A float can bind to the float variable"), ListsSpeed(UUAFRigVMAssetLibrary::GetBindingSources(Tree.Asset, TInstancedStruct<FBindableValueBase>::Make<FBindableFloat>())));
		TestFalse(TEXT("A vector cannot"), ListsSpeed(UUAFRigVMAssetLibrary::GetBindingSources(Tree.Asset, TInstancedStruct<FBindableValueBase>::Make<FBindableVector>())));

		TestTrue(TEXT("A binding can be made as a bindable type that converts the value"),
			UUAFRigVMAssetLibrary::MakeVariableBinding(Tree.Asset, TEXT("Speed"), FString(), FBindableDouble::StaticStruct()).GetScriptStruct() == FBindableDouble::StaticStruct());
		TestEqual(TEXT("No errors making bindings"), Errors.Take(), 0);
		TestFalse(TEXT("A variable that does not exist is refused"), UUAFRigVMAssetLibrary::MakeVariableBinding(Tree.Asset, TEXT("Nope")).IsValid());
		TestFalse(TEXT("A bindable type that cannot hold the value is refused"), UUAFRigVMAssetLibrary::MakeVariableBinding(Tree.Asset, TEXT("Speed"), FString(), FBindableVector::StaticStruct()).IsValid());
		TestFalse(TEXT("A struct that is not bindable is refused"), UUAFRigVMAssetLibrary::MakeVariableBinding(Tree.Asset, TEXT("Speed"), FString(), TBaseStructure<FVector>::Get()).IsValid());
		TestFalse(TEXT("A function that does not exist is refused"), UUAFRigVMAssetLibrary::MakeFunctionBinding(Tree.Asset, TEXT("Nope")).IsValid());
		TestEqual(TEXT("Each refusal reports an error"), Errors.Take(), 4);

		// Binding to another tree's variable makes the tree depend on the other one. Once the other tree reads this one's
		// variable, that would be a cycle, so it is refused before anything makes the other tree's variable public
		const FControllerTestTree OtherTree;
		TestNotNull(TEXT("Another anim tree"), OtherTree.Controller);
		if (OtherTree.Controller != nullptr && OtherTree.Asset != nullptr && SpeedBinding.GetScriptStruct() == FBindableFloat::StaticStruct())
		{
			TInstancedStruct<FUAFAnimNodeDesc> ReadsSpeed = TInstancedStruct<FUAFAnimNodeDesc>::Make<FUAFScalePlayRateNodeDesc>();
			ReadsSpeed.GetMutable<FUAFScalePlayRateNodeDesc>().PlayRateMultiplier = SpeedBinding.Get<FBindableFloat>();
			TestFalse(TEXT("The other tree can read this tree's variable"), OtherTree.Controller->AddNode(ReadsSpeed).IsNone());

			UUAFRigVMAssetLibrary::AddVariable(OtherTree.Asset, TEXT("Hidden"), EPropertyBagPropertyType::Float,
				EPropertyBagContainerType::None, nullptr, TEXT("1.0"), /*bSetupUndoRedo*/ false, /*bPrintPythonCommand*/ false, EUAFVariableScope::Local);
			const TInstancedStruct<FBindableValueBase> HiddenBinding = UUAFRigVMAssetLibrary::MakeVariableBinding(OtherTree.Asset, TEXT("Hidden"));
			if (TestTrue(TEXT("A binding to the other tree's variable can be made"), HiddenBinding.GetScriptStruct() == FBindableFloat::StaticStruct()))
			{
				TInstancedStruct<FUAFAnimNodeDesc> ScaleData = Controller.GetNodeData(TEXT("Scale"));
				ScaleData.GetMutable<FUAFScalePlayRateNodeDesc>().PlayRateMultiplier = HiddenBinding.Get<FBindableFloat>();
				TestFalse(TEXT("But not used, since the other tree depends on this one"), Controller.SetNodeData(TEXT("Scale"), ScaleData));
				TestEqual(TEXT("Which reports an error"), Errors.Take(), 1);

				const TArray<FUAFVariableInfo> OtherVariables = UUAFRigVMAssetLibrary::GetVariables(OtherTree.Asset);
				const FUAFVariableInfo* Hidden = OtherVariables.FindByPredicate([](const FUAFVariableInfo& InVariable) { return InVariable.Name == TEXT("Hidden"); });
				TestTrue(TEXT("The other tree's variable stays local"), Hidden != nullptr && Hidden->Scope == EUAFVariableScope::Local);
			}
		}
		TestEqual(TEXT("No errors besides the refusal"), Errors.Take(), 0);

		TestTrue(TEXT("Disable a node"), Controller.SetNodeEnabled(TEXT("Scale"), false));
		TestFalse(TEXT("It reads as disabled"), Controller.IsNodeEnabled(TEXT("Scale")));
		TestEqual(TEXT("No unexpected errors"), Errors.Take(), 0);

		return true;
	}

	IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAnimTreeController_Links, "Animation.AnimNext.Editor.AnimTree.Controller.Links", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

	bool FAnimTreeController_Links::RunTest(const FString& InParameters)
	{
		FControllerTestTree Tree;
		if (!TestNotNull(TEXT("Controller"), Tree.Controller))
		{
			return false;
		}
		UUAFAnimTreeController& Controller = *Tree.Controller;
		FControllerErrors Errors;

		Tree.BuildBlendTree();
		TestEqual(TEXT("No errors building the tree"), Errors.Take(), 0);

		TestEqual(TEXT("The output pose comes from the scale"), Controller.GetOutputPoseNode(), FName(TEXT("Scale")));
		TestEqual(TEXT("A linked input reports what feeds it"), Controller.GetLinkedPin(TEXT("Blend.InputA")), FString(TEXT("ClipA.Pose")));

		TestFalse(TEXT("A link that would close a loop is refused"), Controller.CanAddLink(TEXT("Scale.Pose"), TEXT("Blend.InputA")));
		TestFalse(TEXT("The refusal says why"), Controller.GetAddLinkError(TEXT("Scale.Pose"), TEXT("Blend.InputA")).IsEmpty());
		TestFalse(TEXT("Linking two inputs is refused"), Controller.CanAddLink(TEXT("Blend.InputA"), TEXT("Scale.Input")));
		TestTrue(TEXT("A link that is allowed has no error"), Controller.GetAddLinkError(TEXT("ClipA.Pose"), TEXT("Blend.InputB")).IsEmpty());
		TestFalse(TEXT("AddLink refuses a loop"), Controller.AddLink(TEXT("Scale.Pose"), TEXT("Blend.InputA")));
		TestFalse(TEXT("A pin that does not exist is refused"), Controller.AddLink(TEXT("ClipA.Nope"), TEXT("Blend.InputA")));
		TestEqual(TEXT("Each refused AddLink reports an error"), Errors.Take(), 2);
		TestEqual(TEXT("A refused link changes nothing"), Controller.GetLinkedPin(TEXT("Blend.InputA")), FString(TEXT("ClipA.Pose")));

		// One link per input: linking an occupied input replaces what fed it
		TestTrue(TEXT("Relinking an input"), Controller.AddLink(TEXT("ClipB.Pose"), TEXT("Blend.InputA")));
		TestEqual(TEXT("The input takes the new pose"), Controller.GetLinkedPin(TEXT("Blend.InputA")), FString(TEXT("ClipB.Pose")));
		TestEqual(TEXT("A pose feeds one input, so it left the other"), Controller.GetLinkedPin(TEXT("Blend.InputB")), FString());
		TestTrue(TEXT("Linking back"), Controller.AddLink(TEXT("ClipA.Pose"), TEXT("Blend.InputA")) && Controller.AddLink(TEXT("ClipB.Pose"), TEXT("Blend.InputB")));

		// Repeating a link changes nothing and succeeds, so a script can repeat its edits
		TestTrue(TEXT("A link already there can be added again"), Controller.CanAddLink(TEXT("ClipA.Pose"), TEXT("Blend.InputA")));
		TestTrue(TEXT("Adding it succeeds"), Controller.AddLink(TEXT("ClipA.Pose"), TEXT("Blend.InputA")));
		TestTrue(TEXT("As does setting the output pose again"), Controller.SetOutputPose(TEXT("Scale")));
		TestTrue(TEXT("And again"), Controller.SetOutputPose(TEXT("Scale")));
		TestEqual(TEXT("Leaving the link as it was"), Controller.GetLinkedPin(TEXT("Blend.InputA")), FString(TEXT("ClipA.Pose")));

		TestTrue(TEXT("The tree compiles"), Tree.Compile());
		const TInstancedStruct<FUAFAnimNodeDesc> Root = Tree.Asset->NodeDesc.Get();
		TestTrue(TEXT("The compiled root is the scale"), Root.GetScriptStruct() == FUAFScalePlayRateNodeDesc::StaticStruct());
		if (const FUAFScalePlayRateNodeDesc* Scale = Root.GetPtr<FUAFScalePlayRateNodeDesc>())
		{
			TestTrue(TEXT("The scale wraps the blend"), Scale->Input.GetScriptStruct() == FUAFTwoWayBlendDesc::StaticStruct());
		}

		// A paste moves whatever holds a name it brings in, so a duplicate must leave the originals their names
		const TArray<FName> Copies = Controller.DuplicateNodes({ TEXT("Blend"), TEXT("ClipA") });
		TestEqual(TEXT("Duplicating two nodes makes two"), Copies.Num(), 2);
		TestTrue(TEXT("The copies are named after their originals"), Copies.Contains(FName(TEXT("Blend_1"))) && Copies.Contains(FName(TEXT("ClipA_1"))));
		TestEqual(TEXT("The original blend still feeds the scale"), Controller.GetLinkedPin(TEXT("Scale.Input")), FString(TEXT("Blend.Pose")));
		TestEqual(TEXT("The original clip still feeds the original blend"), Controller.GetLinkedPin(TEXT("Blend.InputA")), FString(TEXT("ClipA.Pose")));
		TestEqual(TEXT("The copies link to each other"), Controller.GetLinkedPin(TEXT("Blend_1.InputA")), FString(TEXT("ClipA_1.Pose")));
		TestTrue(TEXT("Remove the copies"), Controller.RemoveNodes(Copies));

		// Removing while preserving connections joins what fed the node to what it fed
		TestTrue(TEXT("Remove keeping connections"), Controller.RemoveNode(TEXT("Scale"), /*bPreserveConnections*/ true));
		TestEqual(TEXT("The blend now feeds the output"), Controller.GetOutputPoseNode(), FName(TEXT("Blend")));

		TestTrue(TEXT("Disable a node"), Controller.SetNodeEnabled(TEXT("Blend"), false));
		TestTrue(TEXT("The tree still compiles"), Tree.Compile());
		TestTrue(TEXT("A disabled node passes its first input through"), Tree.Asset->NodeDesc.Get().GetScriptStruct() == FUAFSequencePlayerNodeDesc::StaticStruct());
		TestTrue(TEXT("Enable it again"), Controller.SetNodeEnabled(TEXT("Blend"), true));

		TestTrue(TEXT("Break a link"), Controller.BreakLink(TEXT("ClipA.Pose"), TEXT("Blend.InputA")));
		TestEqual(TEXT("The input is free"), Controller.GetLinkedPin(TEXT("Blend.InputA")), FString());
		TestTrue(TEXT("Unset the output pose"), Controller.SetOutputPose(NAME_None));
		TestTrue(TEXT("The output takes nothing"), Controller.GetOutputPoseNode().IsNone());
		TestEqual(TEXT("No unexpected errors"), Errors.Take(), 0);

		return true;
	}

	IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAnimTreeController_CompilerMessages, "Animation.AnimNext.Editor.AnimTree.Controller.CompilerMessages", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

	bool FAnimTreeController_CompilerMessages::RunTest(const FString& InParameters)
	{
		FControllerTestTree Tree;
		UUAFRigVMAssetEditorData* EditorData = Tree.Asset != nullptr ? UE::UAF::UncookedOnly::FUtils::GetEditorData<UUAFRigVMAssetEditorData>(Tree.Asset) : nullptr;
		if (!TestNotNull(TEXT("Controller"), Tree.Controller) || !TestNotNull(TEXT("Editor data"), EditorData))
		{
			return false;
		}
		UUAFAnimTreeController& Controller = *Tree.Controller;
		FControllerErrors Errors;

		// The messages about InNodeName containing InText
		auto FindMessages = [&Controller](FName InNodeName, const TCHAR* InText)
		{
			TArray<FUAFAnimTreeCompilerMessage> Found = Controller.GetCompilerMessages();
			Found.RemoveAll([InNodeName, InText](const FUAFAnimTreeCompilerMessage& InMessage)
			{
				return InMessage.NodeName != InNodeName || !InMessage.Message.Contains(InText);
			});
			return Found;
		};

		Tree.BuildBlendTree();
		TestTrue(TEXT("The tree compiles"), Tree.Compile());
		TestEqual(TEXT("A linked input has no message"), FindMessages(TEXT("Blend"), TEXT("not connected")).Num(), 0);

		// A node's badge, once, though the compile also writes it to the log
		TestTrue(TEXT("Break a link"), Controller.BreakLink(TEXT("ClipB.Pose"), TEXT("Blend.InputB")));
		TestTrue(TEXT("A free input is not an error"), Tree.Compile());
		const TArray<FUAFAnimTreeCompilerMessage> FreeInput = FindMessages(TEXT("Blend"), TEXT("'InputB' is not connected"));
		if (TestEqual(TEXT("The free input is reported once, on its node"), FreeInput.Num(), 1))
		{
			TestTrue(TEXT("as a warning"), FreeInput[0].Severity == EUAFAnimTreeMessageSeverity::Warning);
			TestEqual(TEXT("in the badge's words"), FreeInput[0].Message, FString(TEXT("This node input 'InputB' is not connected.")));
			TestTrue(TEXT("in the anim tree graph"), FreeInput[0].GraphName.IsEmpty());
		}

		// The output node carries its one message
		TestTrue(TEXT("Unset the output pose"), Controller.SetOutputPose(NAME_None));
		Tree.Compile();
		TestEqual(TEXT("The empty output is reported on the output node"), FindMessages(Controller.GetOutputNodeName(), TEXT("nothing connected")).Num(), 1);
		TestTrue(TEXT("Set the output pose"), Controller.SetOutputPose(TEXT("Scale")));

		// A binding problem has no badge, but its message still names the node
		UUAFRigVMAssetEntry* Speed = EditorData->AddVariable(TEXT("Speed"), FAnimNextParamType::GetType<float>(), TEXT("1.0"), /*bSetupUndoRedo*/ false, /*bPrintPythonCommand*/ false);
		const TInstancedStruct<FBindableValueBase> SpeedBinding = UUAFRigVMAssetLibrary::MakeVariableBinding(Tree.Asset, TEXT("Speed"));
		bool bBound = Speed != nullptr && SpeedBinding.GetScriptStruct() == FBindableFloat::StaticStruct();
		if (bBound)
		{
			TInstancedStruct<FUAFAnimNodeDesc> ScaleData = Controller.GetNodeData(TEXT("Scale"));
			ScaleData.GetMutable<FUAFScalePlayRateNodeDesc>().PlayRateMultiplier = SpeedBinding.Get<FBindableFloat>();
			bBound = Controller.SetNodeData(TEXT("Scale"), ScaleData);
		}
		TestTrue(TEXT("Bind the play rate"), bBound);
		TestTrue(TEXT("Remove the bound variable"), Speed != nullptr && UUAFRigVMAssetLibrary::RemoveEntry(Tree.Asset, Speed, /*bSetupUndoRedo*/ false, /*bPrintPythonCommand*/ false));
		Tree.Compile();
		TestEqual(TEXT("The missing variable is reported on the bound node"), FindMessages(TEXT("Scale"), TEXT("no longer exists")).Num(), 1);
		Errors.Take();

		TestEqual(TEXT("A node with nothing wrong has no message"), FindMessages(TEXT("ClipA"), TEXT("")).Num(), 0);

		return true;
	}

	IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAnimTreeController_DescribeNodeType, "Animation.AnimNext.Editor.AnimTree.Controller.DescribeNodeType", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

	bool FAnimTreeController_DescribeNodeType::RunTest(const FString& InParameters)
	{
		FControllerTestTree Tree;
		if (!TestNotNull(TEXT("Controller"), Tree.Controller))
		{
			return false;
		}
		UUAFAnimTreeController& Controller = *Tree.Controller;
		FControllerErrors Errors;

		auto FindProperty = [](const FUAFAnimTreeNodeTypeInfo& InInfo, FName InName)
		{
			return InInfo.Properties.FindByPredicate([InName](const FUAFAnimTreeNodePropertyInfo& InProperty) { return InProperty.Name == InName; });
		};

		const FUAFAnimTreeNodeTypeInfo Blend = Controller.DescribeNodeType(FUAFTwoWayBlendDesc::StaticStruct());
		TestTrue(TEXT("The type is the one asked about"), Blend.Type == FUAFTwoWayBlendDesc::StaticStruct());
		TestEqual(TEXT("The Python type to build it with"), Blend.PythonType, FString(TEXT("unreal.UAFTwoWayBlendDesc")));
		TestEqual(TEXT("The menu's name"), Blend.DisplayName, FString(TEXT("Two Way Blend")));
		TestEqual(TEXT("The menu's category"), Blend.Category, FString(TEXT("Anim Nodes")));
		TestFalse(TEXT("A blend is not a modifier"), Blend.bIsModifier);
		if (TestEqual(TEXT("A blend has two inputs"), Blend.Inputs.Num(), 2))
		{
			TestEqual(TEXT("in pin order"), Blend.Inputs[0].Name, FName(TEXT("InputA")));
			TestEqual(TEXT("in pin order"), Blend.Inputs[1].Name, FName(TEXT("InputB")));
			TestTrue(TEXT("Each takes any node"), Blend.Inputs[0].AcceptedType == FUAFAnimNodeDesc::StaticStruct());
		}
		TestNull(TEXT("Inputs are not properties"), FindProperty(Blend, TEXT("InputA")));
		if (const FUAFAnimTreeNodePropertyInfo* Alpha = FindProperty(Blend, TEXT("Alpha")))
		{
			TestTrue(TEXT("The alpha takes a binding"), Alpha->bBindable);
			TestFalse(TEXT("The alpha is not an asset"), Alpha->bAsset);
			TestEqual(TEXT("The alpha's type"), Alpha->Type, FString(TEXT("FBindableFloat")));
		}
		else
		{
			AddError(TEXT("The blend should describe its alpha"));
		}
		if (const FUAFAnimTreeNodePropertyInfo* SyncPhase = FindProperty(Blend, TEXT("bSyncPhase")))
		{
			TestEqual(TEXT("A default reads as text"), SyncPhase->DefaultValue, FString(TEXT("True")));
			TestFalse(TEXT("A bool takes no binding"), SyncPhase->bBindable);
		}
		else
		{
			AddError(TEXT("The blend should describe its sync phase"));
		}
		TestEqual(TEXT("The alpha is the blend's one bindable"), Blend.BindablePaths, TArray<FString>{ TEXT("Alpha") });

		const FUAFAnimTreeNodeTypeInfo Scale = Controller.DescribeNodeType(FUAFScalePlayRateNodeDesc::StaticStruct());
		TestTrue(TEXT("A scale is a modifier"), Scale.bIsModifier);
		TestEqual(TEXT("listed with the modifiers"), Scale.Category, FString(TEXT("Modifiers")));
		TestEqual(TEXT("A modifier has one input"), Scale.Inputs.Num(), 1);

		const FUAFAnimTreeNodeTypeInfo Player = Controller.DescribeNodeType(FUAFSequencePlayerNodeDesc::StaticStruct());
		const FUAFAnimTreeNodePropertyInfo* Sequence = FindProperty(Player, TEXT("Sequence"));
		TestTrue(TEXT("The player's sequence is its asset"), Sequence != nullptr && Sequence->bAsset);
		TestEqual(TEXT("A player takes no input"), Player.Inputs.Num(), 0);

		// Bindables inside structs and arrays, after the base type's
		const FUAFAnimTreeNodeTypeInfo Curve = Controller.DescribeNodeType(FUAFModifyCurveNodeDesc::StaticStruct());
		const int32 BaseAlpha = Curve.BindablePaths.IndexOfByKey(TEXT("Alpha"));
		const int32 ApplyMode = Curve.BindablePaths.IndexOfByKey(TEXT("ApplyMode"));
		TestTrue(TEXT("A bindable in an array of structs is a path"), Curve.BindablePaths.Contains(TEXT("ModifyCurveParameters[i].CurveValue")));
		TestTrue(TEXT("The base type's bindables come first"), BaseAlpha != INDEX_NONE && ApplyMode != INDEX_NONE && BaseAlpha < ApplyMode);
		TestFalse(TEXT("A struct holding bindables is not itself one"), Curve.BindablePaths.Contains(TEXT("ModifyCurveParameters[i]")));

		// A plugin's type the test does not link against
		UScriptStruct* PluginType = FindObject<UScriptStruct>(nullptr, TEXT("/Script/UAFAnimNodeTestData.UAFTestAnimNodeData"));
		if (TestNotNull(TEXT("The plugin type is loaded"), PluginType))
		{
			const FUAFAnimTreeNodeTypeInfo Plugin = Controller.DescribeNodeType(PluginType);
			TestEqual(TEXT("A plugin type has a Python type too"), Plugin.PythonType, FString(TEXT("unreal.UAFTestAnimNodeData")));
			TestFalse(TEXT("and its properties"), Plugin.Properties.IsEmpty());
		}

		TestEqual(TEXT("No errors describing descriptor types"), Errors.Take(), 0);
		TestTrue(TEXT("A struct that is not a descriptor is refused"), Controller.DescribeNodeType(TBaseStructure<FVector>::Get()).Type == nullptr);
		TestEqual(TEXT("with an error"), Errors.Take(), 1);

		return true;
	}

	IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAnimTreeController_Selection, "Animation.AnimNext.Editor.AnimTree.Controller.Selection", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

	bool FAnimTreeController_Selection::RunTest(const FString& InParameters)
	{
		FControllerTestTree Tree;
		if (!TestNotNull(TEXT("Controller"), Tree.Controller))
		{
			return false;
		}
		UUAFAnimTreeController& Controller = *Tree.Controller;
		FControllerErrors Errors;
		Tree.BuildBlendTree();

		TestTrue(TEXT("Nothing is selected while the graph is not open"), Controller.GetSelectedNodes().IsEmpty());
		TestFalse(TEXT("Nodes cannot be shown while the graph is not open"), Controller.FocusNodes({ TEXT("Blend") }));
		TestEqual(TEXT("Which is not an error"), Errors.Take(), 0);

		// Another editor of the graph, such as a diff view, made first so that SGraphEditor::FindGraphEditorForGraph finds it
		const TSharedRef<SGraphEditor> DiffView = SNew(SGraphEditor).GraphToEdit(Controller.GetGraph());
		TestFalse(TEXT("Nodes are not shown in an editor the workspace did not make"), Controller.FocusNodes({ TEXT("Blend") }));
		TestTrue(TEXT("Nor is its selection read"), Controller.GetSelectedNodes().IsEmpty());

		// A graph editor showing the graph, recorded as the workspace records the panels it makes
		const TSharedRef<SGraphEditor> GraphEditor = SNew(SGraphEditor).GraphToEdit(Controller.GetGraph());
		AnimNodeEditor::AnimTreeGraph::RecordGraphPanel(*Controller.GetGraph(), GraphEditor);

		const TArray<FName> Clips = { TEXT("ClipA"), TEXT("ClipB") };
		TestTrue(TEXT("Show the clips"), Controller.FocusNodes({ TEXT("ClipB"), TEXT("ClipA") }));
		TestEqual(TEXT("Showing nodes selects them, read back in name order"), Controller.GetSelectedNodes(), Clips);
		TestEqual(TEXT("The editor has them selected"), GraphEditor->GetSelectedNodes().Num(), 2);
		TestEqual(TEXT("The other editor does not"), DiffView->GetSelectedNodes().Num(), 0);

		// The workspace reports the panel's selection as its document's selection changed event fires
		GraphEditor->ClearSelectionSet();
		GraphEditor->SetNodeSelection(Controller.GetNode(TEXT("Scale")), /*bSelect*/ true);
		AnimNodeEditor::AnimTreeGraph::RecordSelection(*Controller.GetGraph(), GraphEditor->GetSelectedNodes());
		TestEqual(TEXT("A selection the user makes reads back"), Controller.GetSelectedNodes(), TArray<FName>{ TEXT("Scale") });

		DiffView->ClearSelectionSet();
		DiffView->SetNodeSelection(Controller.GetNode(TEXT("Blend")), /*bSelect*/ true);
		TestEqual(TEXT("A selection in the other editor is not read"), Controller.GetSelectedNodes(), TArray<FName>{ TEXT("Scale") });

		TestFalse(TEXT("A node that does not exist is refused"), Controller.FocusNodes({ TEXT("Nope") }));
		TestFalse(TEXT("Focusing nothing is refused"), Controller.FocusNodes({}));
		TestEqual(TEXT("Each refusal reports an error"), Errors.Take(), 2);

		return true;
	}

	IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAnimTreeController_Undo,"Animation.AnimNext.Editor.AnimTree.Controller.Undo", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

	bool FAnimTreeController_Undo::RunTest(const FString& InParameters)
	{
		if (GEditor == nullptr)
		{
			AddInfo(TEXT("Undo needs the editor's transaction buffer, which this run does not have."));
			return true;
		}

		FControllerTestTree Tree;
		if (!TestNotNull(TEXT("Controller"), Tree.Controller))
		{
			return false;
		}
		UUAFAnimTreeController& Controller = *Tree.Controller;
		FControllerErrors Errors;

		Controller.AddNode(TInstancedStruct<FUAFAnimNodeDesc>::Make<FUAFSequencePlayerNodeDesc>(), FVector2D::ZeroVector, TEXT("Clip"));
		Controller.SetNodePosition(TEXT("Clip"), FVector2D(100.0, 0.0));
		TestEqual(TEXT("No errors building"), Errors.Take(), 0);

		GEditor->UndoTransaction();
		TestTrue(TEXT("Undo puts a moved node back"), Controller.GetNodePosition(TEXT("Clip")).IsZero());
		GEditor->RedoTransaction();
		TestTrue(TEXT("Redo moves it again"), Controller.GetNodePosition(TEXT("Clip")).Equals(FVector2D(100.0, 0.0)));

		// Node data is one undo step
		TInstancedStruct<FUAFAnimNodeDesc> Data = Controller.GetNodeData(TEXT("Clip"));
		Data.GetMutable<FUAFSequencePlayerNodeDesc>().StartTime = 0.5f;
		Controller.SetNodeData(TEXT("Clip"), Data);
		GEditor->UndoTransaction();
		TestEqual(TEXT("Undo puts node data back"), Controller.GetNodeData(TEXT("Clip")).Get<FUAFSequencePlayerNodeDesc>().StartTime, 0.0f);

		// A bracket is one undo step
		TestTrue(TEXT("Open a bracket"), Controller.OpenUndoBracket(TEXT("Build Blend")));
		Controller.AddNode(TInstancedStruct<FUAFAnimNodeDesc>::Make<FUAFTwoWayBlendDesc>(), FVector2D::ZeroVector, TEXT("Blend"));
		Controller.AddLink(TEXT("Clip.Pose"), TEXT("Blend.InputA"));
		Controller.SetOutputPose(TEXT("Blend"));
		TestTrue(TEXT("Close it"), Controller.CloseUndoBracket());
		TestNotNull(TEXT("The bracket's edits are there"), Controller.GetNode(TEXT("Blend")));

		GEditor->UndoTransaction();
		TestNull(TEXT("One undo takes the whole bracket away"), Controller.GetNode(TEXT("Blend")));
		TestTrue(TEXT("Including its links"), Controller.GetOutputPoseNode().IsNone());
		TestNotNull(TEXT("But not what came before"), Controller.GetNode(TEXT("Clip")));

		// A nested tree is one undo step
		const TArray<FName> Built = Controller.AddNodesFromDesc(TInstancedStruct<FUAFAnimNodeDesc>::Make<FUAFScalePlayRateNodeDesc>());
		TestEqual(TEXT("A nested tree of one"), Built.Num(), 1);
		GEditor->UndoTransaction();
		TestTrue(TEXT("Undo takes it away"), Built.IsEmpty() || Controller.GetNode(Built[0]) == nullptr);

		// A cancelled bracket reverts
		TestTrue(TEXT("Open another bracket"), Controller.OpenUndoBracket(TEXT("Abandoned")));
		Controller.AddNode(TInstancedStruct<FUAFAnimNodeDesc>::Make<FUAFTwoWayBlendDesc>(), FVector2D::ZeroVector, TEXT("Abandoned"));
		TestTrue(TEXT("Cancel it"), Controller.CancelUndoBracket());
		TestNull(TEXT("A cancelled bracket leaves nothing behind"), Controller.GetNode(TEXT("Abandoned")));

		TestFalse(TEXT("Closing a bracket that is not open fails"), Controller.CloseUndoBracket());
		TestEqual(TEXT("And reports it"), Errors.Take(), 1);

		// A cancelled bracket that recorded nothing has nothing to revert, so the edit before it stays
		const FVector2D MovedClip(300.0, 0.0);
		Controller.SetNodePosition(TEXT("Clip"), MovedClip);
		TestTrue(TEXT("Open a bracket that records nothing"), Controller.OpenUndoBracket(TEXT("Empty")));
		FInstancedStruct NotADesc;
		NotADesc.InitializeAs<FVector>();
		TestTrue(TEXT("Its only edit is refused"), Controller.AddNode(AsNodeData(NotADesc)).IsNone());
		TestTrue(TEXT("Cancel it"), Controller.CancelUndoBracket());
		TestEqual(TEXT("The refusal reports an error"), Errors.Take(), 1);
		TestTrue(TEXT("The edit before the bracket stays"), Controller.GetNodePosition(TEXT("Clip")).Equals(MovedClip));

		// An edit that fails inside a bracket leaves the bracket one undo step
		TestTrue(TEXT("Open a bracket around a failed edit"), Controller.OpenUndoBracket(TEXT("Around A Failure")));
		Controller.AddNode(TInstancedStruct<FUAFAnimNodeDesc>::Make<FUAFTwoWayBlendDesc>(), FVector2D::ZeroVector, TEXT("Before"));
		TestTrue(TEXT("Text with nothing to paste is refused"), Controller.ImportNodesFromText(TEXT("just some words")).IsEmpty());
		Controller.AddNode(TInstancedStruct<FUAFAnimNodeDesc>::Make<FUAFTwoWayBlendDesc>(), FVector2D::ZeroVector, TEXT("After"));
		TestTrue(TEXT("Close it"), Controller.CloseUndoBracket());
		TestEqual(TEXT("The failed paste reports an error"), Errors.Take(), 1);

		GEditor->UndoTransaction();
		TestNull(TEXT("One undo takes away the edit before the failure"), Controller.GetNode(TEXT("Before")));
		TestNull(TEXT("And the edit after it"), Controller.GetNode(TEXT("After")));
		TestTrue(TEXT("But not what came before the bracket"), Controller.GetNodePosition(TEXT("Clip")).Equals(MovedClip));

		// And a cancel around a failed edit reverts the whole bracket
		TestTrue(TEXT("Open a bracket to cancel"), Controller.OpenUndoBracket(TEXT("Cancelled Around A Failure")));
		// A name not used before, since a node the undo above took away keeps its name until it is collected
		const FName BeforeCancel = Controller.AddNode(TInstancedStruct<FUAFAnimNodeDesc>::Make<FUAFTwoWayBlendDesc>(), FVector2D::ZeroVector, TEXT("BeforeCancel"));
		TestEqual(TEXT("The edit before the failure gets its name"), BeforeCancel, FName(TEXT("BeforeCancel")));
		Controller.ImportNodesFromText(TEXT("just some words"));
		TestTrue(TEXT("Cancel it"), Controller.CancelUndoBracket());
		TestEqual(TEXT("The failed paste reports an error"), Errors.Take(), 1);
		TestNull(TEXT("The cancel reverts the edit before the failure"), Controller.GetNode(BeforeCancel));
		TestTrue(TEXT("But not what came before the bracket"), Controller.GetNodePosition(TEXT("Clip")).Equals(MovedClip));

		// A controller destroyed with a bracket open still ends the bracket's transaction, a tick later.
		// Last, since the collection also takes this test's tree.
		if (TestFalse(TEXT("No transaction is open"), GEditor->IsTransactionActive()))
		{
			UUAFAnimTreeController* Destroyed = NewObject<UUAFAnimTreeController>(Controller.GetOuter(), NAME_None, RF_Transient);
			TestTrue(TEXT("Open a bracket on a controller nothing holds"), Destroyed->OpenUndoBracket(TEXT("Left Open")));
			TestTrue(TEXT("The bracket opens a transaction"), GEditor->IsTransactionActive());

			AddExpectedMessagePlain(TEXT("undo bracket(s) open, so their transactions end"), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, 1);
			CollectGarbage(GARBAGE_COLLECTION_KEEPFLAGS);

			const double Deadline = FPlatformTime::Seconds() + 5.0;
			ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([this, Deadline]()
			{
				if (GEditor->IsTransactionActive() && FPlatformTime::Seconds() < Deadline)
				{
					return false;
				}

				TestFalse(TEXT("Destroying the controller ends the transaction"), GEditor->IsTransactionActive());
				return true;
			}));
		}

		return true;
	}

	IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAnimTreeController_Migration, "Animation.AnimNext.Editor.AnimTree.Controller.Migration", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

	bool FAnimTreeController_Migration::RunTest(const FString& InParameters)
	{
		if (!TestNotNull(TEXT("The editor"), GEditor) || !TestNotNull(TEXT("The undo buffer"), GEditor->Trans.Get()))
		{
			return false;
		}

		// An anim tree authored before the graph editor existed: a baked tree and no graph. Made as scripts make one, so
		// its editor data is set up as loading sets it up, and an undo that recompiles it can
		UUAFAnimTree* Asset = UUAFAnimTreeLibrary::CreateAnimTreeAsset(FString(), TEXT("MigrationTestTree"));
		UUAFAnimTree_EditorData* EditorData = Asset != nullptr ? UE::UAF::UncookedOnly::FUtils::GetEditorData<UUAFAnimTree_EditorData>(Asset) : nullptr;
		if (Asset == nullptr || EditorData == nullptr)
		{
			AddError(TEXT("A script could not make an anim tree with editor data."));
			return false;
		}

		FUAFTwoWayBlendDesc Blend;
		Blend.InputA = FUAFAnimNodeDescEx::Make(TInstancedStruct<FUAFAnimNodeDesc>::Make<FUAFSequencePlayerNodeDesc>(), {});
		Blend.InputB = FUAFAnimNodeDescEx::Make(TInstancedStruct<FUAFAnimNodeDesc>::Make<FUAFSequencePlayerNodeDesc>(), {});
		Asset->NodeDesc = FUAFAnimNodeDescEx::Make(TInstancedStruct<FUAFAnimNodeDesc>::Make<FUAFTwoWayBlendDesc>(Blend), {});
		TestNull(TEXT("The tree has no graph yet"), EditorData->GetGraph());

		// An edit the transaction records besides the migration, since the buffer drops a transaction that changed nothing
		UEdGraphNode_Comment* Edited = NewObject<UEdGraphNode_Comment>(GetTransientPackage(), NAME_None, RF_Transient | RF_Transactional);
		Edited->NodeComment = TEXT("Before");

		// The first access comes inside a transaction, as it does inside a script's undo bracket
		GEditor->BeginTransaction(TEXT("UAFAnimTreeControllerTest"), INVTEXT("Migrate Inside A Transaction"), nullptr);
		const FGuid TransactionId = GUndo != nullptr ? GUndo->GetContext().TransactionId : FGuid();
		Edited->Modify();
		Edited->NodeComment = TEXT("After");
		// As an edit of the asset's variables does before the first graph access, so the transaction holds the graph unset
		EditorData->Modify();
		UUAFAnimTreeEdGraph* Graph = EditorData->GetOrCreateGraph();
		GEditor->EndTransaction();

		if (!TestNotNull(TEXT("The tree is migrated"), Graph))
		{
			return false;
		}
		TestEqual(TEXT("The blend, two players and the output node"), Graph->Nodes.Num(), 4);

		TSet<FIntPoint> Positions;
		for (const UEdGraphNode* Node : Graph->Nodes)
		{
			if (Node != nullptr && Node->IsA<UUAFAnimTreeEdGraphNode>())
			{
				Positions.Add(FIntPoint(Node->NodePosX, Node->NodePosY));
			}
		}
		TestEqual(TEXT("Migration lays the nodes out, so none sit on top of another"), Positions.Num(), 3);

		// Undo only what this test recorded, never an edit of the user's further down the buffer
		const int32 TopUndoIndex = GEditor->Trans->GetQueueLength() - GEditor->Trans->GetUndoCount() - 1;
		if (TestTrue(TEXT("The transaction is the next one to undo"), TransactionId.IsValid() && GEditor->Trans->FindTransactionIndex(TransactionId) == TopUndoIndex))
		{
			GEditor->UndoTransaction();
			TestEqual(TEXT("The undo reverts the other edit"), Edited->NodeComment, FString(TEXT("Before")));
			TestTrue(TEXT("Undoing the transaction keeps the graph"), EditorData->GetGraph() == Graph);
			TestEqual(TEXT("And the migrated nodes"), Graph->Nodes.Num(), 4);
		}

		return true;
	}

	IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAnimTreeController_Layout, "Animation.AnimNext.Editor.AnimTree.Controller.Layout", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

	bool FAnimTreeController_Layout::RunTest(const FString& InParameters)
	{
		using namespace UE::UAF::UncookedOnly::AnimTreeGraph;

		FControllerTestTree Tree;
		if (!TestNotNull(TEXT("Controller"), Tree.Controller))
		{
			return false;
		}
		UUAFAnimTreeController& Controller = *Tree.Controller;

		// Everything piled at the origin, as a script that does not position nodes leaves them
		Tree.BuildBlendTree();
		const FName Comment = Controller.AddCommentAroundNodes(TEXT("Clips"), { TEXT("ClipA"), TEXT("ClipB") }, FLinearColor::White);
		TestFalse(TEXT("A comment can wrap nodes"), Comment.IsNone());

		TestTrue(TEXT("Lay the graph out"), Controller.LayoutGraph());

		const UEdGraph* Graph = Controller.GetGraph();
		const Layout::FGetNodeSize Sizes = Layout::MakeEstimatingSizeProvider();
		const TArray<FName> Names = Controller.GetNodeNames();
		for (int32 A = 0; A < Names.Num(); ++A)
		{
			for (int32 B = A + 1; B < Names.Num(); ++B)
			{
				const FSlateRect RectA = Layout::GetNodeBounds(*Controller.GetNode(Names[A]), Sizes);
				const FSlateRect RectB = Layout::GetNodeBounds(*Controller.GetNode(Names[B]), Sizes);
				TestFalse(FString::Printf(TEXT("'%s' and '%s' do not overlap"), *Names[A].ToString(), *Names[B].ToString()), FSlateRect::DoRectanglesIntersect(RectA, RectB));
			}
		}

		const double OutputX = Controller.GetNodePosition(Controller.GetOutputNodeName()).X;
		TestTrue(TEXT("The scale is left of the output"), Controller.GetNodePosition(TEXT("Scale")).X < OutputX);
		TestTrue(TEXT("The blend is left of the scale"), Controller.GetNodePosition(TEXT("Blend")).X < Controller.GetNodePosition(TEXT("Scale")).X);
		TestTrue(TEXT("The clips are left of the blend"), Controller.GetNodePosition(TEXT("ClipA")).X < Controller.GetNodePosition(TEXT("Blend")).X);

		const TArray<FName> InComment = Controller.GetNodesInComment(Comment);
		TestTrue(TEXT("The comment followed the nodes it held"), InComment.Contains(TEXT("ClipA")) && InComment.Contains(TEXT("ClipB")));

		const FVector2D EstimatedBlend = FVector2D(Layout::EstimateNodeSize(*Controller.GetNode(TEXT("Blend"))));
		TestTrue(TEXT("A node's estimated size is not degenerate"), EstimatedBlend.X > 0.0 && EstimatedBlend.Y > 0.0 && Graph != nullptr);

		return true;
	}

	IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAnimTreeController_PythonCommands, "Animation.AnimNext.Editor.AnimTree.Controller.PythonCommands", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

	bool FAnimTreeController_PythonCommands::RunTest(const FString& InParameters)
	{
		FControllerTestTree Tree;
		if (!TestNotNull(TEXT("Controller"), Tree.Controller))
		{
			return false;
		}
		UUAFAnimTreeController& Controller = *Tree.Controller;

		Tree.BuildBlendTree();
		TInstancedStruct<FUAFAnimNodeDesc> Data = Controller.GetNodeData(TEXT("Blend"));
		Data.GetMutable<FUAFTwoWayBlendDesc>().Alpha.SetConstantValue(0.5f);
		Controller.SetNodeData(TEXT("Blend"), Data);
		Controller.SetNodeEnabled(TEXT("ClipB"), false);

		const FString Script = FString::Join(Controller.GeneratePythonCommands(), TEXT("\n"));
		TestTrue(TEXT("Nodes are built as their Python struct types"), Script.Contains(TEXT("desc = unreal.UAFTwoWayBlendDesc()")) && Script.Contains(TEXT("blend = controller.add_node(desc, ")));
		TestTrue(TEXT("A node with default values is added directly"), Script.Contains(TEXT("clip_a = controller.add_node(unreal.UAFSequencePlayerNodeDesc(), ")));
		TestTrue(TEXT("Changed values are set as properties"), Script.Contains(TEXT("alpha = unreal.BindableFloat()\nalpha.set_editor_property('constant_value', 0.5)\ndesc.set_editor_property('alpha', alpha)")));
		TestFalse(TEXT("Values Python spells are not imported as text"), Script.Contains(TEXT("import_text")));
		TestTrue(TEXT("Nodes keep their names"), Script.Contains(TEXT("'Blend')")));
		TestTrue(TEXT("Links name nodes by the variables holding them"), Script.Contains(TEXT("controller.add_link(f'{clip_a}.Pose', f'{blend}.InputA')")));
		TestTrue(TEXT("The output pose is written"), Script.Contains(TEXT("controller.set_output_pose(scale)")));
		TestTrue(TEXT("Disabled nodes are written"), Script.Contains(TEXT("controller.set_node_enabled(clip_b, False)")));

		const int32 Scale = Script.Find(TEXT("'Scale')"));
		const int32 Blend = Script.Find(TEXT("'Blend')"));
		const int32 ClipA = Script.Find(TEXT("'ClipA')"));
		const int32 ClipB = Script.Find(TEXT("'ClipB')"));
		TestTrue(TEXT("Nodes are written from the output inward"), Scale >= 0 && Scale < Blend && Blend < ClipA && ClipA < ClipB);

		// A selection, without the tree's variables and functions
		const FString Selection = FString::Join(Controller.GeneratePythonCommands({ TEXT("Blend"), TEXT("ClipA") }, false), TEXT("\n"));
		TestTrue(TEXT("A selection writes its nodes"), Selection.Contains(TEXT("'Blend')")) && Selection.Contains(TEXT("'ClipA')")));
		TestFalse(TEXT("A selection leaves out other nodes"), Selection.Contains(TEXT("'ClipB')")) || Selection.Contains(TEXT("'Scale')")));
		TestTrue(TEXT("A selection links its nodes to each other"), Selection.Contains(TEXT("controller.add_link(f'{clip_a}.Pose', f'{blend}.InputA')")));
		TestFalse(TEXT("A selection without the output node leaves the output alone"), Selection.Contains(TEXT("set_output_pose")));

		const FString WithOutput = FString::Join(Controller.GeneratePythonCommands({ TEXT("Scale"), Controller.GetOutputNodeName() }, false), TEXT("\n"));
		TestTrue(TEXT("A selection holding the output node sets the output"), WithOutput.Contains(TEXT("controller.set_output_pose(scale)")));

		return true;
	}

	IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAnimTreeController_Subtree, "Animation.AnimNext.Editor.AnimTree.Controller.Subtree", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

	bool FAnimTreeController_Subtree::RunTest(const FString& InParameters)
	{
		FControllerTestTree Tree;
		if (!TestNotNull(TEXT("Controller"), Tree.Controller))
		{
			return false;
		}
		UUAFAnimTreeController& Controller = *Tree.Controller;
		FControllerErrors Errors;

		Tree.BuildBlendTree();
		TInstancedStruct<FUAFAnimNodeDesc> BlendData = Controller.GetNodeData(TEXT("Blend"));
		BlendData.GetMutable<FUAFTwoWayBlendDesc>().Alpha.SetConstantValue(0.5f);
		Controller.SetNodeData(TEXT("Blend"), BlendData);

		// A node's descriptor carries the node's name, through a rename too
		TestEqual(TEXT("Node data is named after its node"), Controller.GetNodeData(TEXT("Blend")).Get().NodeName, FName(TEXT("Blend")));
		Controller.RenameNode(TEXT("Blend"), TEXT("Mix"));
		TestEqual(TEXT("A rename renames the node data"), Controller.GetNodeData(TEXT("Mix")).Get().NodeName, FName(TEXT("Mix")));
		Controller.RenameNode(TEXT("Mix"), TEXT("Blend"));

		// Read the tree as one descriptor
		const int32 NumNodes = Controller.GetNodeNames().Num();
		const TInstancedStruct<FUAFAnimNodeDesc> Whole = Controller.GetSubtreeDesc();
		const FUAFScalePlayRateNodeDesc* Scale = Whole.GetPtr<FUAFScalePlayRateNodeDesc>();
		if (!TestNotNull(TEXT("The tree reads from the node feeding the output"), Scale))
		{
			return false;
		}
		TestEqual(TEXT("The root is named after its node"), Scale->NodeName, FName(TEXT("Scale")));

		const FUAFTwoWayBlendDesc* Blend = Scale->Input.GetPtr<FUAFTwoWayBlendDesc>();
		if (!TestNotNull(TEXT("An instanced struct input holds its child"), Blend))
		{
			return false;
		}
		TestEqual(TEXT("A child is named after its node"), Blend->NodeName, FName(TEXT("Blend")));
		TestEqual(TEXT("A child keeps its data"), Blend->Alpha.GetConstantValue(), 0.5f);
		TestFalse(TEXT("A FUAFAnimNodeDescEx input has no baked copy"), Blend->InputA.Get().IsValid());
		const FUAFSequencePlayerNodeDesc* ClipA = Blend->InputA.GetBase().GetPtr<FUAFSequencePlayerNodeDesc>();
		TestTrue(TEXT("A FUAFAnimNodeDescEx input holds its child as its base"), ClipA != nullptr && ClipA->NodeName == TEXT("ClipA"));
		TestEqual(TEXT("Reading changes nothing"), Controller.GetNodeNames().Num(), NumNodes);

		const TInstancedStruct<FUAFAnimNodeDesc> FromBlend = Controller.GetSubtreeDesc(TEXT("Blend"));
		TestTrue(TEXT("A subtree reads from the node named"), FromBlend.GetPtr<FUAFTwoWayBlendDesc>() != nullptr && FromBlend.Get().NodeName == TEXT("Blend"));

		// Writing back a read that skipped a disabled node would remove the node and its other inputs
		Controller.SetNodeEnabled(TEXT("Blend"), false);
		TestFalse(TEXT("A subtree with a disabled node cannot be read"), Controller.GetSubtreeDesc().IsValid());
		TestEqual(TEXT("Which reports an error"), Errors.Take(), 1);
		Controller.SetNodeEnabled(TEXT("Blend"), true);

		// Write it back changed: the nodes are rebuilt under the names they had
		TInstancedStruct<FUAFAnimNodeDesc> Changed = Whole;
		Changed.GetMutable<FUAFScalePlayRateNodeDesc>().Input.GetMutable<FUAFTwoWayBlendDesc>().Alpha.SetConstantValue(0.25f);
		const TArray<FName> Rebuilt = Controller.SetSubtreeDesc(Changed);
		TestEqual(TEXT("Every node is rebuilt"), Rebuilt.Num(), 4);
		TestTrue(TEXT("The root is first"), !Rebuilt.IsEmpty() && Rebuilt[0] == TEXT("Scale"));
		TestEqual(TEXT("The old nodes are gone"), Controller.GetNodeNames().Num(), NumNodes);
		TestEqual(TEXT("The new root feeds the output"), Controller.GetOutputPoseNode(), FName(TEXT("Scale")));
		TestEqual(TEXT("Links are rebuilt"), Controller.GetLinkedPin(TEXT("Blend.InputA")), FString(TEXT("ClipA.Pose")));
		TestEqual(TEXT("Data is rebuilt"), Controller.GetNodeData(TEXT("Blend")).Get<FUAFTwoWayBlendDesc>().Alpha.GetConstantValue(), 0.25f);

		// Replace part of the tree
		FUAFSequencePlayerNodeDesc Solo;
		Solo.NodeName = TEXT("Solo");
		const TArray<FName> Replaced = Controller.SetSubtreeDesc(TInstancedStruct<FUAFAnimNodeDesc>::Make<FUAFSequencePlayerNodeDesc>(Solo), TEXT("Blend"));
		TestTrue(TEXT("A subtree is replaced by the node named in its descriptor"), Replaced.Num() == 1 && Replaced[0] == TEXT("Solo"));
		TestTrue(TEXT("The replaced nodes are gone"), Controller.GetNode(TEXT("Blend")) == nullptr && Controller.GetNode(TEXT("ClipA")) == nullptr && Controller.GetNode(TEXT("ClipB")) == nullptr);
		TestEqual(TEXT("The new node feeds what the old root fed"), Controller.GetLinkedPin(TEXT("Scale.Input")), FString(TEXT("Solo.Pose")));
		for (const FString& Message : Errors.Messages)
		{
			AddError(Message);
		}
		Errors.Take();

		if (GEditor != nullptr)
		{
			GEditor->UndoTransaction();
			TestTrue(TEXT("Undo puts the replaced nodes back"), Controller.GetNode(TEXT("Blend")) != nullptr && Controller.GetNode(TEXT("Solo")) == nullptr);
			TestEqual(TEXT("Undo puts their links back"), Controller.GetLinkedPin(TEXT("Scale.Input")), FString(TEXT("Blend.Pose")));
		}

		return true;
	}
}

#endif // WITH_DEV_AUTOMATION_TESTS && WITH_EDITOR
