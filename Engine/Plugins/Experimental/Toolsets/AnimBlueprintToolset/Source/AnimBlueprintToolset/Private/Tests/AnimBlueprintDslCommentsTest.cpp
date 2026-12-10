// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#if WITH_DEV_AUTOMATION_TESTS

#include "AnimBlueprintDslTestKit.h"
#include "AnimGraphEditorUtils.h"
#include "AnimBlueprintDslGraphUtil.h"

#include "AnimGraphNode_Base.h"
#include "AnimGraphNode_BlendListByInt.h"
#include "AnimGraphNode_BlendStack.h"
#include "AnimGraphNode_LinkedAnimLayer.h"
#include "AnimGraphNode_LinkedInputPose.h"
#include "AnimGraphNode_UseCachedPose.h"
#include "AnimationGraph.h"
#include "AnimationGraphSchema.h"
#include "AnimStateNode.h"
#include "Animation/AnimBlueprint.h"
#include "Animation/AnimInstance.h"
#include "AnimationStateMachineGraph.h"
#include "EdGraphNode_Comment.h"
#include "K2Node_VariableGet.h"
#include "EdGraphSchema_K2.h"
#include "Editor.h"
#include "Editor/Transactor.h"
#include "Engine/BlueprintGeneratedClass.h"
#include "GraphDsl/GraphDslService.h"
#include "GraphDsl/GraphDslTestKit.h"
#include "Kismet2/BlueprintEditorUtils.h"
#include "Kismet2/KismetEditorUtilities.h"
#include "Misc/AutomationTest.h"
#include "Misc/Guid.h"
#include "ScopedTransaction.h"

namespace AnimBlueprintDslCommentsTestScope
{
	using namespace AnimBlueprintDslTestKit;

	constexpr EAutomationTestFlags SpecFlags = EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter;

	// Three nodes the text places itself, so the boxes round them are the same in every run.
	const FString BlendPrefix = TEXT(
		"(animgraph `AnimGraph`\n"
		"\t(bind A (`IdentityPose` :!pos [0 0]))\n"
		"\t(bind B (`IdentityPose` :!pos [0 300]))\n"
		"\t(bind Blend (`TwoWayBlend` :`A` A :`B` B :`Alpha` 0.5 :!pos [600 150]))\n"
		"\t(bind Root_0 (`Root` :`Result` Blend :!pos [1200 150]))\n");

	UAnimGraphNode_Base* FindLayerNode(UEdGraph* Graph, const FString& Bind)
	{
		for (UEdGraphNode* Node : Graph->Nodes)
		{
			if (UAnimGraphNode_Base* Candidate = Cast<UAnimGraphNode_Base>(Node))
			{
				if (BindNameFor(Candidate) == Bind)
				{
					return Candidate;
				}
			}
		}
		return nullptr;
	}

	TArray<UEdGraphNode_Comment*> BoxesOf(UAnimBlueprint* Blueprint, const FString& EntryName)
	{
		TArray<UEdGraphNode_Comment*> Boxes;
		const TArray<FEntry> Entries = CollectEntries(Blueprint);
		if (const FEntry* Entry = FindEntry(Entries, EntryName))
		{
			for (UEdGraphNode* Node : Entry->Graph->Nodes)
			{
				if (UEdGraphNode_Comment* Box = Cast<UEdGraphNode_Comment>(Node))
				{
					Boxes.Add(Box);
				}
			}
		}
		return Boxes;
	}
}

BEGIN_DEFINE_SPEC(FAnimBlueprintDslCommentsSpec, "GraphDsl.AnimBlueprint.Comments", AnimBlueprintDslCommentsTestScope::SpecFlags)
	TUniquePtr<AnimBlueprintDslCommentsTestScope::FAnimBlueprintFixture> Fixture;
END_DEFINE_SPEC(FAnimBlueprintDslCommentsSpec)

void FAnimBlueprintDslCommentsSpec::Define()
{
	using namespace AnimBlueprintDslCommentsTestScope;

	BeforeEach([this]()
	{
		Fixture = MakeUnique<FAnimBlueprintFixture>(FString::Printf(TEXT("/Temp/AnimBlueprintDslCommentsTest_%s"), *FGuid::NewGuid().ToString(EGuidFormats::Digits)));
	});
	AfterEach([this]()
	{
		Fixture.Reset();
	});

	It("creates a comment box round its members and reads it back with them", [this]()
	{
		const FString Doc = BlendPrefix + TEXT("\t(comment \"Blend the two poses\" A B Blend))\n");
		TValueOrError<FGraphDslResult, FGraphDslError> Write = FGraphDslService::Get().Write(Domain(), Fixture->Path, Doc, FString());
		if (!TestFalse(*FString::Printf(TEXT("the write succeeds (%s)"), *ErrorText(Write)), Write.HasError()))
		{
			return;
		}
		const TArray<UEdGraphNode_Comment*> Boxes = BoxesOf(Fixture->Asset, TEXT("AnimGraph"));
		if (!TestEqual(TEXT("one box"), Boxes.Num(), 1))
		{
			return;
		}
		const UEdGraphNode_Comment* Box = Boxes[0];
		TestEqual(TEXT("it holds the text"), Box->NodeComment, FString(TEXT("Blend the two poses")));
		TestTrue(TEXT("it starts left of and above its first members"), Box->NodePosX < 0 && Box->NodePosY < 0);
		TestTrue(TEXT("it reaches past its last member"), Box->NodePosX + Box->NodeWidth > 600);

		const FString Text = RaisedText(*this, Fixture->Path);
		AddInfo(Text);
		TestTrue(TEXT("the box reads back with its members"), Text.Contains(TEXT("(comment \"Blend the two poses\" A B Blend")));
		TValueOrError<FGraphDslResult, FGraphDslError> Again = FGraphDslService::Get().Write(Domain(), Fixture->Path, Text, FString());
		if (TestFalse(*FString::Printf(TEXT("the text writes back (%s)"), *ErrorText(Again)), Again.HasError()))
		{
			TestEqual(TEXT("it reads the same"), RaisedText(*this, Fixture->Path), Text);
			TestEqual(TEXT("and still one box"), BoxesOf(Fixture->Asset, TEXT("AnimGraph")).Num(), 1);
		}
	});

	It("keeps the place a box was given and the look it was given", [this]()
	{
		const FString Doc = BlendPrefix +
			TEXT("\t(comment \"Outputs\" Root_0 :!pos [1100 50] :`Width` 500 :`Height` 300 :`FontSize` 32))\n");
		if (!TestFalse(*FString::Printf(TEXT("the write succeeds")), FGraphDslService::Get().Write(Domain(), Fixture->Path, Doc, FString()).HasError()))
		{
			return;
		}
		const TArray<UEdGraphNode_Comment*> Boxes = BoxesOf(Fixture->Asset, TEXT("AnimGraph"));
		if (TestEqual(TEXT("one box"), Boxes.Num(), 1))
		{
			TestEqual(TEXT("x"), Boxes[0]->NodePosX, 1100);
			TestEqual(TEXT("y"), Boxes[0]->NodePosY, 50);
			TestEqual(TEXT("width"), Boxes[0]->NodeWidth, 500);
			TestEqual(TEXT("height"), Boxes[0]->NodeHeight, 300);
			TestEqual(TEXT("font size"), Boxes[0]->FontSize, 32);
		}
		const FString Text = RaisedText(*this, Fixture->Path);
		TestTrue(TEXT("the look reads back"), Text.Contains(TEXT(":`FontSize` 32")));
		TestTrue(TEXT("and the geometry"), Text.Contains(TEXT(":`Width` 500 :`Height` 300")));
	});

	It("matches a box by its text, removes one the text drops and refuses a member that is not there", [this]()
	{
		const FString One = BlendPrefix + TEXT("\t(comment \"First\" A :!pos [-50 -50] :`Width` 300 :`Height` 150)\n\t(comment \"Second\" B :!pos [-50 250] :`Width` 300 :`Height` 150))\n");
		if (!TestFalse(TEXT("two boxes write"), FGraphDslService::Get().Write(Domain(), Fixture->Path, One, FString()).HasError()))
		{
			return;
		}
		TestEqual(TEXT("two boxes"), BoxesOf(Fixture->Asset, TEXT("AnimGraph")).Num(), 2);
		UEdGraphNode_Comment* First = nullptr;
		for (UEdGraphNode_Comment* Box : BoxesOf(Fixture->Asset, TEXT("AnimGraph")))
		{
			if (Box->NodeComment == TEXT("First"))
			{
				First = Box;
			}
		}
		const FString Two = BlendPrefix + TEXT("\t(comment \"First\" A :!pos [-50 -50] :`Width` 300 :`Height` 150))\n");
		if (TestFalse(TEXT("one box writes"), FGraphDslService::Get().Write(Domain(), Fixture->Path, Two, FString()).HasError()))
		{
			const TArray<UEdGraphNode_Comment*> Boxes = BoxesOf(Fixture->Asset, TEXT("AnimGraph"));
			if (TestEqual(TEXT("the other box is gone"), Boxes.Num(), 1))
			{
				TestTrue(TEXT("and the one the text still spells is the same node"), Boxes[0] == First);
			}
		}
		const FString Bad = BlendPrefix + TEXT("\t(comment \"Lost\" NoSuchNode))\n");
		const TValueOrError<FGraphDslResult, FGraphDslError> Refused = FGraphDslService::Get().Write(Domain(), Fixture->Path, Bad, FString());
		ExpectCode(*this, Refused, Codes::UnknownReference, "a comment member that is not a node");
		TestEqual(TEXT("and the box that was there stays"), BoxesOf(Fixture->Asset, TEXT("AnimGraph")).Num(), 1);
	});

	It("lists an animation layer that an implemented interface holds as an AnimGraph entry", [this]()
	{
		UEdGraph* Layer = FBlueprintEditorUtils::CreateNewGraph(Fixture->Asset, TEXT("MyLayer"), UAnimationGraph::StaticClass(), UAnimationGraphSchema::StaticClass());
		FBPInterfaceDescription Interface;
		Interface.Graphs.Add(Layer);
		Fixture->Asset->ImplementedInterfaces.Add(Interface);
		const FString Text = RaisedText(*this, Fixture->Path);
		TestTrue(TEXT("the layer reads as an animgraph entry"), Text.Contains(TEXT("(animgraph `MyLayer`")));
		TestTrue(TEXT("and as a scope"), !RaisedText(*this, Fixture->Path, TEXT("MyLayer")).IsEmpty());
	});

	It("links a node that uses a cached pose to the cache by name, also from a state", [this]()
	{
		const FString Doc =
			TEXT("(animgraph `AnimGraph`\n")
			TEXT("\t(bind A (`IdentityPose`))\n")
			TEXT("\t(bind Saved (`SaveCachedPose` :`Pose` A :`CacheName` \"Base\"))\n")
			TEXT("\t(bind Loco (`StateMachine` :`Machine` `Locomotion`))\n")
			TEXT("\t(bind Root_0 (`Root` :`Result` Loco)))\n")
			TEXT("(statemachine `Locomotion`\n")
			TEXT("\t(entry `Idle`)\n")
			TEXT("\t(state `Idle`\n")
			TEXT("\t\t(bind Cached (`UseCachedPose` :`Cache` \"Base\"))\n")
			TEXT("\t\t(bind StateResult_0 (`StateResult` :`Result` Cached))))\n");
		TValueOrError<FGraphDslResult, FGraphDslError> Write = FGraphDslService::Get().Write(Domain(), Fixture->Path, Doc, FString());
		if (!TestFalse(*FString::Printf(TEXT("the write succeeds (%s)"), *ErrorText(Write)), Write.HasError()))
		{
			return;
		}
		const FString Text = RaisedText(*this, Fixture->Path);
		AddInfo(Text);
		TestTrue(TEXT("the cache reads back by its name"), Text.Contains(TEXT("(`UseCachedPose` :`Cache` \"Base\"")));
		TValueOrError<FGraphDslResult, FGraphDslError> Refused = FGraphDslService::Get().Write(Domain(), Fixture->Path,
			Doc.Replace(TEXT(":`Cache` \"Base\""), TEXT(":`Cache` \"NoSuch\"")), FString());
		ExpectCode(*this, Refused, Codes::UnknownReference, "a cache nothing saves");
	});

	It("reads the parameters of a layer by name in its expressions and writes them back", [this]()
	{
		UEdGraph* Layer = FBlueprintEditorUtils::CreateNewGraph(Fixture->Asset, TEXT("MyLayer"), UAnimationGraph::StaticClass(), UAnimationGraphSchema::StaticClass());
		Fixture->Asset->FunctionGraphs.Add(Layer);
		UAnimGraphNode_LinkedInputPose* Input = NewObject<UAnimGraphNode_LinkedInputPose>(Layer);
		FEdGraphPinType RealType;
		RealType.PinCategory = UEdGraphSchema_K2::PC_Real;
		RealType.PinSubCategory = UEdGraphSchema_K2::PC_Double;
		Input->Inputs.Add(FAnimBlueprintFunctionPinInfo(TEXT("Alpha"), RealType));
		Layer->AddNode(Input, false, false);
		Input->CreateNewGuid();
		Input->PostPlacedNewNode();
		Input->AllocateDefaultPins();
		const FString Before = RaisedText(*this, Fixture->Path, TEXT("MyLayer"));
		AddInfo(Before);
		TestTrue(TEXT("the layer declares its parameter"), Before.Contains(TEXT("(params (Alpha :type")));

		const FString Doc =
			TEXT("(animgraph `MyLayer`\n\t(params (Alpha :type \"Float (double-precision)\"))\n\t(bind In (`LinkedInputPose`))\n\t(bind A (`IdentityPose`))\n\t(bind C (`IdentityPose`))\n\t(bind Blend (`TwoWayBlend` :`A` In :`B` C :`Alpha` (* Alpha 2.0)))\n\t(bind Direct (`TwoWayBlend` :`A` Blend :`B` A :`Alpha` Alpha))\n\t(bind Root_0 (`Root` :`Result` Direct)))\n");
		TValueOrError<FGraphDslResult, FGraphDslError> Write = FGraphDslService::Get().Write(Domain(), Fixture->Path, Doc, FString());
		if (!TestFalse(*FString::Printf(TEXT("the write succeeds (%s)"), *ErrorText(Write)), Write.HasError()))
		{
			return;
		}
		const FString After = RaisedText(*this, Fixture->Path, TEXT("MyLayer"));
		AddInfo(After);
		TestTrue(TEXT("the pin reads as an expression of the parameter"), After.Contains(TEXT(":`Alpha` (* Alpha 2.0)")));
		TestTrue(TEXT("a parameter read straight into a pin is spelled by its name"), After.Contains(TEXT("(`TwoWayBlend` :`A` Blend :`B` A :`Alpha` Alpha")));
		TestFalse(TEXT("and not as a marker"), After.Contains(TEXT("(opaque")));
		UAnimGraphNode_Base* Blend = FindLayerNode(Layer, TEXT("Blend"));
		const UEdGraphPin* Pin = Blend != nullptr ? Blend->FindPin(TEXT("Alpha"), EGPD_Input) : nullptr;
		bool bFromInput = false;
		if (Pin != nullptr && !Pin->LinkedTo.IsEmpty())
		{
			// The multiply node reads the layer's own Alpha output.
			for (const UEdGraphPin* Operand : Pin->LinkedTo[0]->GetOwningNode()->Pins)
			{
				bFromInput |= Operand->Direction == EGPD_Input && !Operand->LinkedTo.IsEmpty() && Operand->LinkedTo[0]->GetOwningNode() == Input;
			}
		}
		TestTrue(TEXT("the expression is wired to the input pose node's parameter pin"), bFromInput);
		TestEqual(TEXT("it reads back the same"), RaisedText(*this, Fixture->Path, TEXT("MyLayer")), After);

		const FString Bad = FString(Doc).Replace(TEXT("(params (Alpha"), TEXT("(params (Beta"));
		ExpectCode(*this, FGraphDslService::Get().Write(Domain(), Fixture->Path, Bad, FString()), Codes::UnknownReference, "a parameter the layer does not have");
	});

	It("grows an array of poses to hold the input a write names, and lists it in the schema", [this]()
	{
		const FString Doc =
			TEXT("(animgraph `AnimGraph`\n\t(bind A (`IdentityPose`))\n\t(bind B (`IdentityPose`))\n\t(bind C (`IdentityPose`))\n\t(bind D (`IdentityPose`))\n\t(bind Pick (`BlendListByInt` :`BlendPose_0` A :`BlendPose_1` B :`BlendPose_2` C :`BlendPose_3` D))\n\t(bind Root_0 (`Root` :`Result` Pick)))\n");
		TValueOrError<FGraphDslResult, FGraphDslError> Write = FGraphDslService::Get().Write(Domain(), Fixture->Path, Doc, FString());
		if (!TestFalse(*FString::Printf(TEXT("the write succeeds (%s)"), *ErrorText(Write)), Write.HasError()))
		{
			return;
		}
		const FString Text = RaisedText(*this, Fixture->Path);
		AddInfo(Text);
		TestTrue(TEXT("all four inputs read back"), Text.Contains(TEXT(":`BlendPose_0` A")) && Text.Contains(TEXT(":`BlendPose_1` B"))
			&& Text.Contains(TEXT(":`BlendPose_2` C")) && Text.Contains(TEXT(":`BlendPose_3` D")));
		// The runtime indexes the blend times by the active pose, so there is one time for each pose.
		const UAnimGraphNode_BlendListByInt* Pick = Cast<UAnimGraphNode_BlendListByInt>(FindAnimNode(Fixture->Asset, TEXT("Pick")));
		if (TestNotNull(TEXT("the blend list"), Pick))
		{
			const FStructProperty* NodeProperty = Pick->GetFNodeProperty();
			const FArrayProperty* Poses = NodeProperty ? CastField<FArrayProperty>(NodeProperty->Struct->FindPropertyByName(TEXT("BlendPose"))) : nullptr;
			const FArrayProperty* Times = NodeProperty ? CastField<FArrayProperty>(NodeProperty->Struct->FindPropertyByName(TEXT("BlendTime"))) : nullptr;
			TestTrue(TEXT("the node has both arrays"), Poses != nullptr && Times != nullptr);
			if (NodeProperty != nullptr && Poses != nullptr && Times != nullptr)
			{
				const void* Node = NodeProperty->ContainerPtrToValuePtr<void>(Pick);
				TestEqual(TEXT("the blend times match the poses"), FScriptArrayHelper(Times, Times->ContainerPtrToValuePtr<void>(Node)).Num(), FScriptArrayHelper(Poses, Poses->ContainerPtrToValuePtr<void>(Node)).Num());
			}
		}
		TValueOrError<FString, FGraphDslError> Schema = FGraphDslService::Get().NodeSchema(Domain(), Fixture->Path, TEXT("BlendListByInt"));
		if (TestFalse(TEXT("the schema is returned"), Schema.HasError()))
		{
			TestTrue(TEXT("it lists the array of poses by its element pattern"), Schema.GetValue().Contains(TEXT("BlendPose_N")));
		}
	});

	It("lists the graph of a blend stack node as an entry and writes what is in it", [this]()
	{
		const FString Doc =
			TEXT("(animgraph `AnimGraph`\n\t(bind Stack (`BlendStack`))\n\t(bind Root_0 (`Root` :`Result` Stack)))\n")
			TEXT("(blendstack `AnimGraph/Stack`\n\t(bind In (`BlendStackInput`))\n\t(bind Other (`IdentityPose`))\n\t(bind Mix (`TwoWayBlend` :`A` In :`B` Other :`Alpha` 0.25))\n\t(bind Out (`BlendStackResult` :`Result` Mix)))\n");
		TValueOrError<FGraphDslResult, FGraphDslError> Write = FGraphDslService::Get().Write(Domain(), Fixture->Path, Doc, FString());
		if (!TestFalse(*FString::Printf(TEXT("the write succeeds (%s)"), *ErrorText(Write)), Write.HasError()))
		{
			return;
		}
		const FString Text = RaisedText(*this, Fixture->Path);
		AddInfo(Text);
		TestTrue(TEXT("the graph reads as a blend stack entry"), Text.Contains(TEXT("(blendstack `AnimGraph/Stack`")));
		TestTrue(TEXT("with the node written into it"), Text.Contains(TEXT("`TwoWayBlend` :`A`")) && Text.Contains(TEXT(":`Alpha` 0.25")));
		TestFalse(TEXT("the scope names it"), RaisedText(*this, Fixture->Path, TEXT("AnimGraph/Stack")).IsEmpty());
		TValueOrError<FGraphDslResult, FGraphDslError> Again = FGraphDslService::Get().Write(Domain(), Fixture->Path, Text, FString());
		if (TestFalse(*FString::Printf(TEXT("the text writes back (%s)"), *ErrorText(Again)), Again.HasError()))
		{
			TestEqual(TEXT("and reads the same"), RaisedText(*this, Fixture->Path), Text);
		}
		const FString Bad = FString(Doc).Replace(TEXT("`AnimGraph/Stack`"), TEXT("`AnimGraph/NoSuchNode`"));
		ExpectCode(*this, FGraphDslService::Get().Write(Domain(), Fixture->Path, Bad, FString()), Codes::UnknownEntry, "a blend stack graph that no node holds");
	});

	It("makes the pins of a linked anim layer node from the layer it names", [this]()
	{
		UEdGraph* Layer = FBlueprintEditorUtils::CreateNewGraph(Fixture->Asset, TEXT("MyLayer"), UAnimationGraph::StaticClass(), UAnimationGraphSchema::StaticClass());
		FBlueprintEditorUtils::AddDomainSpecificGraph(Fixture->Asset, Layer);
		UAnimGraphNode_LinkedInputPose* Input = NewObject<UAnimGraphNode_LinkedInputPose>(Layer);
		Layer->AddNode(Input, false, false);
		Input->CreateNewGuid();
		Input->PostPlacedNewNode();
		Input->AllocateDefaultPins();
		FKismetEditorUtilities::CompileBlueprint(Fixture->Asset);

		// The node is written with the layer's name before it has any pins; the layer gives it its input pose, which the text then links.
		const FString Doc =
			TEXT("(animgraph `AnimGraph`\n\t(bind A (`IdentityPose`))\n\t(bind Use (`LinkedAnimLayer` :`InPose` A :`Layer` MyLayer))\n\t(bind Root_0 (`Root` :`Result` Use)))\n");
		TValueOrError<FGraphDslResult, FGraphDslError> Write = FGraphDslService::Get().Write(Domain(), Fixture->Path, Doc, FString());
		if (!TestFalse(*FString::Printf(TEXT("the write succeeds (%s)"), *ErrorText(Write)), Write.HasError()))
		{
			return;
		}
		const FString Text = RaisedText(*this, Fixture->Path);
		AddInfo(Text);
		TestTrue(TEXT("the layer's input pose is linked and the layer name reads back"), Text.Contains(TEXT("`LinkedAnimLayer` :`InPose` A :`Layer` MyLayer")));
		TValueOrError<FGraphDslResult, FGraphDslError> Again = FGraphDslService::Get().Write(Domain(), Fixture->Path, Text, FString());
		if (TestFalse(*FString::Printf(TEXT("the text writes back (%s)"), *ErrorText(Again)), Again.HasError()))
		{
			TestEqual(TEXT("and reads the same"), RaisedText(*this, Fixture->Path), Text);
		}
	});

	It("keeps where the nodes of a pin expression sit when only part of the expression changes", [this]()
	{
		const FString Before = BlendPrefix + TEXT(")\n");
		const FString WithAbs = Before.Replace(TEXT(":`Alpha` 0.5"), TEXT(":`Alpha` (`KismetMathLibrary.Abs` (`self.Speed`))"));
		if (!TestFalse(TEXT("the first write succeeds"), FGraphDslService::Get().Write(Domain(), Fixture->Path, WithAbs, FString()).HasError()))
		{
			return;
		}
		UEdGraph* Graph = FindEntry(CollectEntries(Fixture->Asset), TEXT("AnimGraph"))->Graph;
		const auto PureNodes = [Graph]()
		{
			TArray<UEdGraphNode*> Result;
			for (UEdGraphNode* Node : Graph->Nodes)
			{
				if (Cast<UAnimGraphNode_Base>(Node) == nullptr && Cast<UEdGraphNode_Comment>(Node) == nullptr)
				{
					Result.Add(Node);
				}
			}
			return Result;
		};
		UEdGraphNode* Getter = nullptr;
		for (UEdGraphNode* Node : PureNodes())
		{
			if (Cast<UK2Node_VariableGet>(Node) != nullptr)
			{
				Getter = Node;
			}
		}
		if (!TestNotNull(TEXT("the expression reads the variable with a node"), Getter))
		{
			return;
		}
		check(Getter);
		Getter->NodePosX = -777;
		Getter->NodePosY = 333;

		// The text is written again with the outer call changed and no positions for the expression's nodes.
		const FString WithSquare = Before.Replace(TEXT(":`Alpha` 0.5"), TEXT(":`Alpha` (`KismetMathLibrary.Square` (`self.Speed`))"));
		TValueOrError<FGraphDslResult, FGraphDslError> Second = FGraphDslService::Get().Write(Domain(), Fixture->Path, WithSquare, FString());
		if (!TestFalse(*FString::Printf(TEXT("the edit writes (%s)"), *ErrorText(Second)), Second.HasError()))
		{
			return;
		}
		UEdGraphNode* GetterAfter = nullptr;
		for (UEdGraphNode* Node : PureNodes())
		{
			AddInfo(FString::Printf(TEXT("%s at (%d,%d)"), *Node->GetClass()->GetName(), Node->NodePosX, Node->NodePosY));
			if (Cast<UK2Node_VariableGet>(Node) != nullptr)
			{
				GetterAfter = Node;
			}
		}
		if (TestNotNull(TEXT("the variable is still read by a node"), GetterAfter) && GetterAfter)
		{
			TestTrue(TEXT("and it sits where it did"), GetterAfter->NodePosX == -777 && GetterAfter->NodePosY == 333);
		}
	});

	It("reads a pin bound to a property as a property access, and binds, rebinds and unbinds it from the text", [this]()
	{
		const FString Doc = BlendPrefix + TEXT(")\n");
		if (!TestFalse(TEXT("the first write succeeds"), FGraphDslService::Get().Write(Domain(), Fixture->Path, Doc, FString()).HasError()))
		{
			return;
		}
		UEdGraph* Graph = FindEntry(CollectEntries(Fixture->Asset), TEXT("AnimGraph"))->Graph;
		UAnimGraphNode_Base* Blend = FindLayerNode(Graph, TEXT("Blend"));
		if (!TestNotNull(TEXT("the blend node"), Blend))
		{
			return;
		}
		const FName AlphaPin(TEXT("Alpha"));
		FAnimGraphNodePropertyBinding Stored;
		FString BindError;

		// What the details panel does: the pin is bound to a variable.
		if (!TestTrue(*FString::Printf(TEXT("the pin binds (%s)"), *BindError), FAnimGraphEditorUtils::SetPropertyBinding(*Blend, AlphaPin, { TEXT("Speed") }, NAME_None, BindError)))
		{
			return;
		}
		const FString Bound = RaisedText(*this, Fixture->Path);
		TestTrue(TEXT("the pin reads as the property access"), Bound.Contains(TEXT(":`Alpha` (`PropertyAccess|Speed`)")));

		// The text writes back, and the pin is still bound.
		TValueOrError<FGraphDslResult, FGraphDslError> Same = FGraphDslService::Get().Write(Domain(), Fixture->Path, Bound, FString());
		TestFalse(*FString::Printf(TEXT("the text writes back (%s)"), *ErrorText(Same)), Same.HasError());
		TestTrue(TEXT("the pin is still bound"), FAnimGraphEditorUtils::GetPropertyBinding(*Blend, AlphaPin, Stored));
		TestEqual(TEXT("and reads the same"), RaisedText(*this, Fixture->Path), Bound);

		// An expression over the binding replaces it with nodes.
		const FString Expression = Bound.Replace(TEXT(":`Alpha` (`PropertyAccess|Speed`)"), TEXT(":`Alpha` (`KismetMathLibrary.Abs` (`self.Speed`))"));
		TValueOrError<FGraphDslResult, FGraphDslError> ToNodes = FGraphDslService::Get().Write(Domain(), Fixture->Path, Expression, FString());
		TestFalse(*FString::Printf(TEXT("an expression over it writes (%s)"), *ErrorText(ToNodes)), ToNodes.HasError());
		TestFalse(TEXT("the pin is no longer bound"), FAnimGraphEditorUtils::GetPropertyBinding(*Blend, AlphaPin, Stored));
		TestTrue(TEXT("and reads as the expression"), RaisedText(*this, Fixture->Path).Contains(TEXT(":`Alpha` (`KismetMathLibrary.Abs`")));

		// A property access binds it again, and takes the wiring away.
		TValueOrError<FGraphDslResult, FGraphDslError> ToBound = FGraphDslService::Get().Write(Domain(), Fixture->Path, Bound, FString());
		TestFalse(*FString::Printf(TEXT("a property access writes (%s)"), *ErrorText(ToBound)), ToBound.HasError());
		TestTrue(TEXT("the pin is bound again"), FAnimGraphEditorUtils::GetPropertyBinding(*Blend, AlphaPin, Stored));
		const UEdGraphPin* Pin = Blend->FindPin(AlphaPin, EGPD_Input);
		TestTrue(TEXT("and nothing is wired to it"), Pin != nullptr && Pin->LinkedTo.IsEmpty());

		// A literal replaces the binding.
		const FString Literal = Bound.Replace(TEXT(":`Alpha` (`PropertyAccess|Speed`)"), TEXT(":`Alpha` 0.75"));
		TValueOrError<FGraphDslResult, FGraphDslError> ToLiteral = FGraphDslService::Get().Write(Domain(), Fixture->Path, Literal, FString());
		TestFalse(*FString::Printf(TEXT("a literal writes (%s)"), *ErrorText(ToLiteral)), ToLiteral.HasError());
		TestFalse(TEXT("the pin is no longer bound"), FAnimGraphEditorUtils::GetPropertyBinding(*Blend, AlphaPin, Stored));
		TestTrue(TEXT("and reads as the literal"), RaisedText(*this, Fixture->Path).Contains(TEXT(":`Alpha` 0.75")));

		// A binding that cannot be made is refused with its reason, and the pin keeps what it had.
		const FString Missing = Literal.Replace(TEXT(":`Alpha` 0.75"), TEXT(":`Alpha` (`PropertyAccess|NoSuchVariable`)"));
		TValueOrError<FGraphDslResult, FGraphDslError> Refused = FGraphDslService::Get().Write(Domain(), Fixture->Path, Missing, FString());
		if (ExpectCode(*this, Refused, Codes::MalformedForm, "a binding to a path that is no variable"))
		{
			TestTrue(*FString::Printf(TEXT("with the reason (%s)"), *ErrorText(Refused)), ErrorText(Refused).Contains(TEXT("not a property or function")));
		}
		TestFalse(TEXT("and the pin is not bound"), FAnimGraphEditorUtils::GetPropertyBinding(*Blend, AlphaPin, Stored));

		// A call site that does not exist, an index that is not closed and an index on a property that is no array are refused rather than stored or resolved.
		const TCHAR* BadAccesses[] = { TEXT("PropertyAccess|Speed@NoSuchCallSite"), TEXT("PropertyAccess|Speed["), TEXT("PropertyAccess|Speed[7]") };
		for (const TCHAR* BadAccess : BadAccesses)
		{
			const FString Bad = Literal.Replace(TEXT(":`Alpha` 0.75"), *FString::Printf(TEXT(":`Alpha` (`%s`)"), BadAccess));
			TestTrue(*FString::Printf(TEXT("%s is refused"), BadAccess), FGraphDslService::Get().Write(Domain(), Fixture->Path, Bad, FString()).HasError());
			TestFalse(TEXT("and the pin is not bound"), FAnimGraphEditorUtils::GetPropertyBinding(*Blend, AlphaPin, Stored));
		}
	});

	It("reads back and writes again a cached pose that was written without a name", [this]()
	{
		const FString Doc = TEXT("(animgraph `AnimGraph`\n\t(bind A (`IdentityPose`))\n\t(bind Saved (`SaveCachedPose` :`Pose` A))\n\t(bind B (`IdentityPose`))\n\t(bind Root_0 (`Root` :`Result` B)))\n");
		TValueOrError<FGraphDslResult, FGraphDslError> First = FGraphDslService::Get().Write(Domain(), Fixture->Path, Doc, FString());
		if (!TestFalse(*FString::Printf(TEXT("the write succeeds (%s)"), *ErrorText(First)), First.HasError()))
		{
			return;
		}
		const FString Text = RaisedText(*this, Fixture->Path);
		TValueOrError<FGraphDslResult, FGraphDslError> Again = FGraphDslService::Get().Write(Domain(), Fixture->Path, Text, FString());
		TestFalse(*FString::Printf(TEXT("the text it gave writes back (%s)"), *ErrorText(Again)), Again.HasError());
	});

	It("refuses a box size that would wrap round when it is stored", [this]()
	{
		const FString Doc = BlendPrefix + TEXT("\t(comment \"Huge\" :`Width` 4294967296 A))\n");
		ExpectCode(*this, FGraphDslService::Get().Write(Domain(), Fixture->Path, Doc, FString()), Codes::MalformedArguments, "a width larger than a 32-bit number");
	});

	It("sizes a box round nodes at the ends of the number range without wrapping", [this]()
	{
		const FString Doc = TEXT(
			"(animgraph `AnimGraph`\n"
			"\t(bind A (`IdentityPose` :!pos [-2147483648 0]))\n"
			"\t(bind B (`IdentityPose` :!pos [2147483647 0]))\n"
			"\t(bind Root_0 (`Root` :`Result` A :!pos [0 0]))\n"
			"\t(comment \"Wide\" A B :`FontSize` 2000000000))\n");
		if (!TestFalse(TEXT("the write succeeds"), FGraphDslService::Get().Write(Domain(), Fixture->Path, Doc, FString()).HasError()))
		{
			return;
		}
		const TArray<UEdGraphNode_Comment*> Boxes = BoxesOf(Fixture->Asset, TEXT("AnimGraph"));
		if (TestEqual(TEXT("one box"), Boxes.Num(), 1) && TestNotNull(TEXT("the box"), Boxes[0]))
		{
			TestTrue(TEXT("its width stays inside the range a box may have"), Boxes[0]->NodeWidth >= 1 && Boxes[0]->NodeWidth <= (1 << 20));
			TestTrue(TEXT("and so does its height"), Boxes[0]->NodeHeight >= 1 && Boxes[0]->NodeHeight <= (1 << 20));
		}
	});

	It("puts a destroyed node back in its graph when the transaction is undone", [this]()
	{
		if (!TestFalse(TEXT("the nodes are written"), FGraphDslService::Get().Write(Domain(), Fixture->Path, BlendPrefix + TEXT(")\n"), FString()).HasError()))
		{
			return;
		}
		const TArray<FEntry> Entries = CollectEntries(Fixture->Asset);
		const FEntry* Entry = FindEntry(Entries, TEXT("AnimGraph"));
		if (!TestNotNull(TEXT("the anim graph"), Entry) || !TestNotNull(TEXT("an editor transaction buffer"), GEditor ? GEditor->Trans.Get() : nullptr))
		{
			return;
		}
		UAnimGraphNode_Base* Blend = FindLayerNode(Entry->Graph, TEXT("Blend"));
		if (!TestNotNull(TEXT("the blend node"), Blend))
		{
			return;
		}
		UEdGraph* Graph = Entry->Graph;
		{
			const FScopedTransaction Transaction(INVTEXT("Destroy a node"));
			DestroyGraphNode(Blend);
		}
		TestFalse(TEXT("the node leaves the graph"), Graph->Nodes.Contains(Blend));
		GEditor->UndoTransaction();
		if (TestTrue(TEXT("undo puts the node back in the graph"), Graph->Nodes.Contains(Blend)))
		{
			TestTrue(TEXT("and it belongs to its graph again"), Blend->GetOuter() == Graph);
		}
	});

	It("restores a box a failed write would have removed", [this]()
	{
		const FString Doc = BlendPrefix + TEXT("\t(comment \"Keep me\" A))\n");
		if (!TestFalse(TEXT("the box is written"), FGraphDslService::Get().Write(Domain(), Fixture->Path, Doc, FString()).HasError()))
		{
			return;
		}
		const TArray<UEdGraphNode_Comment*> Before = BoxesOf(Fixture->Asset, TEXT("AnimGraph"));
		if (!TestEqual(TEXT("one box"), Before.Num(), 1))
		{
			return;
		}
		// The AnimGraph is written first and drops the box. The state machine after it does not exist, so the write fails once the box is gone.
		const FString Bad = FString(
			TEXT("(animgraph `AnimGraph`\n")
			TEXT("\t(bind A (`IdentityPose`))\n")
			TEXT("\t(bind Root_0 (`Root` :`Result` A)))\n")
			TEXT("(statemachine `NoSuchMachine`)\n"));
		ExpectCode(*this, FGraphDslService::Get().Write(Domain(), Fixture->Path, Bad, FString()), Codes::UnknownStateMachine, "a state machine that does not exist");
		const TArray<UEdGraphNode_Comment*> After = BoxesOf(Fixture->Asset, TEXT("AnimGraph"));
		if (TestEqual(TEXT("the box is still there"), After.Num(), 1))
		{
			TestTrue(TEXT("it is the same node"), After[0] == Before[0]);
			TestTrue(TEXT("and still belongs to its graph"), After[0]->GetOuter() == After[0]->GetGraph());
		}
	});

	It("writes a comment box round states in a state machine", [this]()
	{
		const FString Doc =
			TEXT("(animgraph `AnimGraph`\n")
			TEXT("\t(bind Loco (`StateMachine` :`Machine` `Locomotion`))\n")
			TEXT("\t(bind Root_0 (`Root` :`Result` Loco)))\n")
			TEXT("(statemachine `Locomotion`\n")
			TEXT("\t(entry `Idle`)\n")
			TEXT("\t(state `Idle` :!pos [0 0] (bind Pose (`IdentityPose`)) (bind StateResult_0 (`StateResult` :`Result` Pose)))\n")
			TEXT("\t(state `Walk` :!pos [400 0] (bind Pose (`IdentityPose`)) (bind StateResult_0 (`StateResult` :`Result` Pose)))\n")
			TEXT("\t(comment \"Ground\" Idle Walk))\n");
		TValueOrError<FGraphDslResult, FGraphDslError> Write = FGraphDslService::Get().Write(Domain(), Fixture->Path, Doc, FString());
		if (!TestFalse(*FString::Printf(TEXT("the write succeeds (%s)"), *ErrorText(Write)), Write.HasError()))
		{
			return;
		}
		TestEqual(TEXT("the machine has a box"), BoxesOf(Fixture->Asset, TEXT("Locomotion")).Num(), 1);
		const FString Text = RaisedText(*this, Fixture->Path);
		TestTrue(TEXT("it reads back with its states"), Text.Contains(TEXT("(comment \"Ground\" Idle Walk")));
	});

	It("writes a comment box in a state's own graph", [this]()
	{
		const FString Doc =
			TEXT("(animgraph `AnimGraph`\n")
			TEXT("\t(bind Loco (`StateMachine` :`Machine` `Locomotion`))\n")
			TEXT("\t(bind Root_0 (`Root` :`Result` Loco)))\n")
			TEXT("(statemachine `Locomotion`\n")
			TEXT("\t(entry `Idle`)\n")
			TEXT("\t(state `Idle`\n")
			TEXT("\t\t(bind Pose (`IdentityPose` :!pos [0 0]))\n")
			TEXT("\t\t(bind StateResult_0 (`StateResult` :`Result` Pose :!pos [400 0]))\n")
			TEXT("\t\t(comment \"Rest\" Pose)))\n");
		TValueOrError<FGraphDslResult, FGraphDslError> Write = FGraphDslService::Get().Write(Domain(), Fixture->Path, Doc, FString());
		if (TestFalse(*FString::Printf(TEXT("the write succeeds (%s)"), *ErrorText(Write)), Write.HasError()))
		{
			const FString Text = RaisedText(*this, Fixture->Path);
			TestTrue(TEXT("the state's box reads back"), Text.Contains(TEXT("(comment \"Rest\" Pose")));
		}
	});

	It("creates a state machine nested in a state and writes its entry in the same text", [this]()
	{
		const FString Doc =
			TEXT("(animgraph `AnimGraph`\n")
			TEXT("\t(bind Loco (`StateMachine` :`Machine` `Locomotion`))\n")
			TEXT("\t(bind Root_0 (`Root` :`Result` Loco)))\n")
			TEXT("(statemachine `Locomotion`\n")
			TEXT("\t(entry `Walk`)\n")
			TEXT("\t(state `Walk`\n")
			TEXT("\t\t(bind Foot (`StateMachine` :`Machine` `Foot`))\n")
			TEXT("\t\t(bind StateResult_0 (`StateResult` :`Result` Foot))))\n")
			TEXT("(statemachine `Locomotion/Walk/Foot`\n")
			TEXT("\t(entry `Plant`)\n")
			TEXT("\t(state `Plant` (bind Pose (`IdentityPose`)) (bind StateResult_0 (`StateResult` :`Result` Pose)))\n")
			TEXT("\t(state `Lift` (bind Pose (`IdentityPose`)) (bind StateResult_0 (`StateResult` :`Result` Pose)))\n")
			TEXT("\t(transition `Plant` `Lift` (rule (> (`self.Speed`) 1.0))))\n");
		TValueOrError<FGraphDslResult, FGraphDslError> Write = FGraphDslService::Get().Write(Domain(), Fixture->Path, Doc, FString());
		if (!TestFalse(*FString::Printf(TEXT("the write succeeds (%s)"), *ErrorText(Write)), Write.HasError()))
		{
			return;
		}
		const FString Text = RaisedText(*this, Fixture->Path);
		AddInfo(Text);
		TestTrue(TEXT("the nested machine reads back by its path"), Text.Contains(TEXT("(statemachine `Locomotion/Walk/Foot`")));
		TestTrue(TEXT("with its states"), Text.Contains(TEXT("(state `Plant`")) && Text.Contains(TEXT("(state `Lift`")));
		TestTrue(TEXT("and its transition"), Text.Contains(TEXT("(transition `Plant` `Lift`")));
		TestTrue(TEXT("the blueprint compiles without errors"), HasNoCompileError(Fixture->Asset));
	});

	It("feeds a data pin from a property access and reads it back", [this]()
	{
		const FString Doc =
			TEXT("(animgraph `AnimGraph`\n")
			TEXT("\t(bind A (`IdentityPose`))\n")
			TEXT("\t(bind B (`IdentityPose`))\n")
			TEXT("\t(bind Blend (`TwoWayBlend` :`A` A :`B` B :`Alpha` (* (`PropertyAccess|Speed`) 0.1)))\n")
			TEXT("\t(bind Root_0 (`Root` :`Result` Blend)))\n");
		TValueOrError<FGraphDslResult, FGraphDslError> Write = FGraphDslService::Get().Write(Domain(), Fixture->Path, Doc, FString());
		if (TestFalse(*FString::Printf(TEXT("the write succeeds (%s)"), *ErrorText(Write)), Write.HasError()))
		{
			const FString Text = RaisedText(*this, Fixture->Path);
			AddInfo(Text);
			TestTrue(TEXT("the property access reads back by its path"), Text.Contains(TEXT("`PropertyAccess|Speed`")));
			TestFalse(TEXT("and not as a marker"), Text.Contains(TEXT("(opaque")));
		}
	});
}

#endif // WITH_DEV_AUTOMATION_TESTS
