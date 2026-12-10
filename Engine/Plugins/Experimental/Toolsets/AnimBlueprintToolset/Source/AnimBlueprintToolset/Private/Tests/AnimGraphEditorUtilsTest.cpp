// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AnimGraphEditorUtils.h"
#include "AnimGraphNode_CustomProperty.h"
#include "AnimGraphNode_LinkedAnimGraph.h"
#include "AnimGraphNode_LinkedInputPose.h"
#include "AnimGraphNode_SequencePlayer.h"
#include "AnimGraphNode_StateMachine.h"
#include "AnimGraphNode_MultiWayBlend.h"
#include "AnimGraphNode_TwoWayBlend.h"
#include "AnimStateNode.h"
#include "AnimationGraph.h"
#include "AnimationGraphSchema.h"
#include "AnimStateTransitionNode.h"
#include "Animation/AnimBlueprint.h"
#include "Animation/AnimBlueprintGeneratedClass.h"
#include "Animation/AnimInstance.h"
#include "AnimationStateMachineGraph.h"
#include "EdGraph/EdGraph.h"
#include "EdGraphSchema_K2.h"
#include "Editor.h"
#include "K2Node_VariableGet.h"
#include "ScopedTransaction.h"
#include "Kismet2/BlueprintEditorUtils.h"
#include "Kismet2/KismetEditorUtilities.h"
#include "Misc/AutomationTest.h"
#include "UObject/Package.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace UE::AnimGraph::TransitionRuleGetterTests
{
	// A template anim blueprint needs no skeleton. CreateBlueprint marks the asset standalone, so release that on scope exit.
	struct FTempAnimBlueprint
	{
		UAnimBlueprint* Blueprint = nullptr;

		FTempAnimBlueprint()
		{
			Blueprint = Cast<UAnimBlueprint>(FKismetEditorUtilities::CreateBlueprint(
				UAnimInstance::StaticClass(),
				GetTransientPackage(),
				MakeUniqueObjectName(GetTransientPackage(), UAnimBlueprint::StaticClass(), FName(TEXT("TransitionGetterIdentity"))),
				BPTYPE_Normal,
				UAnimBlueprint::StaticClass(),
				UAnimBlueprintGeneratedClass::StaticClass(),
				NAME_None));
			if (Blueprint)
			{
				Blueprint->bIsTemplate = true;
				Blueprint->TargetSkeleton = nullptr;
			}
		}

		~FTempAnimBlueprint()
		{
			if (Blueprint)
			{
				Blueprint->ClearFlags(RF_Standalone);
			}
		}
	};

	template<typename NodeType>
	static NodeType* SpawnNode(UEdGraph& Graph)
	{
		FGraphNodeCreator<NodeType> NodeCreator(Graph);
		NodeType* Node = NodeCreator.CreateNode();
		NodeCreator.Finalize();
		return Node;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FExpressionInputBaseTest, "GraphDsl.AnimBlueprint.EditorUtils.ExpressionInput.Base",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FExpressionInputBaseTest::RunTest(const FString& Parameters)
{
	using namespace UE::AnimGraph::TransitionRuleGetterTests;

	FTempAnimBlueprint Temp;
	if (!TestNotNull(TEXT("the template anim blueprint"), Temp.Blueprint))
	{
		return false;
	}
	UEdGraph* AnimGraph = nullptr;
	for (UEdGraph* Graph : Temp.Blueprint->FunctionGraphs)
	{
		if (Graph && Graph->GetFName() == UEdGraphSchema_K2::GN_AnimGraph)
		{
			AnimGraph = Graph;
		}
	}
	if (!TestNotNull(TEXT("the AnimGraph"), AnimGraph))
	{
		return false;
	}
	check(AnimGraph);
	UAnimGraphNode_TwoWayBlend* Blend = SpawnNode<UAnimGraphNode_TwoWayBlend>(*AnimGraph);
	UAnimGraphNode_Base* Input = Blend;
	if (!TestNotNull(TEXT("a blend node"), Input))
	{
		return false;
	}

	// Pose inputs take no expression, the other visible inputs do.
	int32 DataInputs = 0;
	for (const UEdGraphPin* Pin : Blend->Pins)
	{
		if (Pin->Direction != EGPD_Input || Pin->bHidden)
		{
			continue;
		}
		if (UAnimationGraphSchema::IsPosePin(Pin->PinType))
		{
			TestFalse(*FString::Printf(TEXT("pose pin %s takes no expression"), *Pin->PinName.ToString()), FAnimGraphEditorUtils::CanFeedWithExpression(*Input, Pin->PinName));
		}
		else
		{
			++DataInputs;
			TestTrue(*FString::Printf(TEXT("data pin %s takes an expression"), *Pin->PinName.ToString()), FAnimGraphEditorUtils::CanFeedWithExpression(*Input, Pin->PinName));
		}
	}
	TestTrue(TEXT("the blend node shows a data input"), DataInputs > 0);
	TestFalse(TEXT("a name the node does not have"), FAnimGraphEditorUtils::CanFeedWithExpression(*Input, TEXT("NoSuchPin")));
	TestNull(TEXT("and no pin is shown for it"), FAnimGraphEditorUtils::ShowExpressionInputPin(*Input, TEXT("NoSuchPin")));

	// A hidden property that can be toggled is shown by asking for it; one that cannot be toggled is refused.
	int32 HiddenIndex = INDEX_NONE;
	int32 FixedIndex = INDEX_NONE;
	for (int32 Index = 0; Index < Blend->ShowPinForProperties.Num(); ++Index)
	{
		const FOptionalPinFromProperty& Optional = Blend->ShowPinForProperties[Index];
		if (!Optional.bShowPin && Optional.bCanToggleVisibility && HiddenIndex == INDEX_NONE && Blend->FindPin(Optional.PropertyName, EGPD_Input) == nullptr)
		{
			HiddenIndex = Index;
		}
		if (!Optional.bCanToggleVisibility && FixedIndex == INDEX_NONE && Blend->FindPin(Optional.PropertyName, EGPD_Input) == nullptr)
		{
			FixedIndex = Index;
		}
	}
	if (TestTrue(TEXT("the blend node has a hidden property that can be shown"), HiddenIndex != INDEX_NONE))
	{
		const FName Hidden = Blend->ShowPinForProperties[HiddenIndex].PropertyName;
		TestNull(TEXT("it has no pin yet"), Blend->FindPin(Hidden, EGPD_Input));
		TestTrue(TEXT("but an expression can feed it"), FAnimGraphEditorUtils::CanFeedWithExpression(*Input, Hidden));
		UEdGraphPin* Shown = FAnimGraphEditorUtils::ShowExpressionInputPin(*Input, Hidden);
		if (TestNotNull(TEXT("asking shows the pin"), Shown))
		{
			TestEqual(TEXT("under the property's name"), Shown->PinName, Hidden);
			TestTrue(TEXT("and the node records it"), Blend->ShowPinForProperties[HiddenIndex].bShowPin);
			TestTrue(TEXT("a shown pin takes an expression"), FAnimGraphEditorUtils::CanFeedWithExpression(*Input, Hidden));
			TestEqual(TEXT("asking again returns the pin"), FAnimGraphEditorUtils::ShowExpressionInputPin(*Input, Hidden), Blend->FindPin(Hidden, EGPD_Input));
		}
	}
	// The blend node has settings that are never a pin, such as how the alpha is read, so this case must be found.
	if (TestTrue(TEXT("the blend node has a property that cannot be shown as a pin"), FixedIndex != INDEX_NONE))
	{
		const FName Fixed = Blend->ShowPinForProperties[FixedIndex].PropertyName;
		TestFalse(TEXT("a property that cannot be toggled takes no expression"), FAnimGraphEditorUtils::CanFeedWithExpression(*Input, Fixed));
		TestNull(TEXT("and is not shown"), FAnimGraphEditorUtils::ShowExpressionInputPin(*Input, Fixed));
	}

	// The change is undone with the transaction that holds it.
	// The property shown above is hidden again, since it is the only one this node hides that can be shown.
	const int32 UndoIndex = HiddenIndex;
	if (UndoIndex != INDEX_NONE)
	{
		Blend->ShowPinForProperties[UndoIndex].bShowPin = false;
		Blend->ReconstructNode();
	}
	if (TestTrue(TEXT("the editor keeps a transaction buffer"), GEditor != nullptr && GEditor->Trans != nullptr) && UndoIndex != INDEX_NONE)
	{
		const FName Name = Blend->ShowPinForProperties[UndoIndex].PropertyName;
		{
			const FScopedTransaction Transaction(FText::FromString(TEXT("Show an expression input")));
			TestNotNull(TEXT("a second hidden property is shown"), FAnimGraphEditorUtils::ShowExpressionInputPin(*Input, Name));
		}
		GEditor->UndoTransaction(false);
		TestFalse(TEXT("undo hides it again"), Blend->ShowPinForProperties[UndoIndex].bShowPin);
	}
	return !HasAnyErrors();
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FExpressionInputParametersTest, "GraphDsl.AnimBlueprint.EditorUtils.ExpressionInput.Parameters",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FExpressionInputParametersTest::RunTest(const FString& Parameters)
{
	using namespace UE::AnimGraph::TransitionRuleGetterTests;

	FTempAnimBlueprint Temp;
	if (!TestNotNull(TEXT("the template anim blueprint"), Temp.Blueprint))
	{
		return false;
	}
	UEdGraph* Layer = FBlueprintEditorUtils::CreateNewGraph(Temp.Blueprint, TEXT("MyLayer"), UAnimationGraph::StaticClass(), UAnimationGraphSchema::StaticClass());
	Temp.Blueprint->FunctionGraphs.Add(Layer);
	UAnimGraphNode_LinkedInputPose* InputPose = NewObject<UAnimGraphNode_LinkedInputPose>(Layer);
	FEdGraphPinType RealType;
	RealType.PinCategory = UEdGraphSchema_K2::PC_Real;
	RealType.PinSubCategory = UEdGraphSchema_K2::PC_Double;
	InputPose->Inputs.Add(FAnimBlueprintFunctionPinInfo(TEXT("Alpha"), RealType));
	Layer->AddNode(InputPose, false, false);
	InputPose->CreateNewGuid();
	InputPose->PostPlacedNewNode();
	InputPose->AllocateDefaultPins();

	const UAnimGraphNode_Base* Input = InputPose;
	if (!TestNotNull(TEXT("the input pose node"), Input))
	{
		return false;
	}
	TArray<UEdGraphPin*> Pins;
	FAnimGraphEditorUtils::GetExpressionParameterPins(*Input, Pins);
	if (TestEqual(TEXT("one parameter"), Pins.Num(), 1))
	{
		TestEqual(TEXT("named as the layer's input"), Pins[0]->PinName, FName(TEXT("Alpha")));
		TestEqual(TEXT("an output"), Pins[0]->Direction, EGPD_Output);
		TestFalse(TEXT("which an expression does not feed"), FAnimGraphEditorUtils::CanFeedWithExpression(*Input, Pins[0]->PinName));
	}

	// A node that is not an input pose has no parameters.
	UEdGraph* AnimGraph = nullptr;
	for (UEdGraph* Graph : Temp.Blueprint->FunctionGraphs)
	{
		if (Graph && Graph->GetFName() == UEdGraphSchema_K2::GN_AnimGraph)
		{
			AnimGraph = Graph;
		}
	}
	if (TestNotNull(TEXT("the AnimGraph"), AnimGraph) && AnimGraph)
	{
		UAnimGraphNode_TwoWayBlend* Blend = SpawnNode<UAnimGraphNode_TwoWayBlend>(*AnimGraph);
		TArray<UEdGraphPin*> None;
		FAnimGraphEditorUtils::GetExpressionParameterPins(*Blend, None);
		TestEqual(TEXT("a blend node has no parameters"), None.Num(), 0);
	}
	return !HasAnyErrors();
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FExpressionInputCustomPropertyTest, "GraphDsl.AnimBlueprint.EditorUtils.ExpressionInput.CustomProperty",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FExpressionInputCustomPropertyTest::RunTest(const FString& Parameters)
{
	using namespace UE::AnimGraph::TransitionRuleGetterTests;

	FTempAnimBlueprint Temp;
	if (!TestNotNull(TEXT("the template anim blueprint"), Temp.Blueprint))
	{
		return false;
	}
	UEdGraph* AnimGraph = nullptr;
	for (UEdGraph* Graph : Temp.Blueprint->FunctionGraphs)
	{
		if (Graph && Graph->GetFName() == UEdGraphSchema_K2::GN_AnimGraph)
		{
			AnimGraph = Graph;
		}
	}
	if (!TestNotNull(TEXT("the AnimGraph"), AnimGraph))
	{
		return false;
	}
	check(AnimGraph);
	UAnimGraphNode_LinkedAnimGraph* Linked = SpawnNode<UAnimGraphNode_LinkedAnimGraph>(*AnimGraph);
	UAnimGraphNode_Base* Input = Linked;
	if (!TestNotNull(TEXT("a node with custom pins"), Input))
	{
		return false;
	}

	// The list of properties of the target class is protected, so the test reaches it through reflection, as a details panel would.
	const FArrayProperty* List = FindFProperty<FArrayProperty>(UAnimGraphNode_CustomProperty::StaticClass(), TEXT("CustomPinProperties"));
	if (!TestNotNull(TEXT("the custom pin list"), List))
	{
		return false;
	}
	FScriptArrayHelper Helper(List, List->ContainerPtrToValuePtr<void>(Linked));
	const int32 Added = Helper.AddValue();
	FOptionalPinFromProperty* Entry = reinterpret_cast<FOptionalPinFromProperty*>(Helper.GetRawPtr(Added));
	Entry->PropertyName = TEXT("TargetVariable");
	Entry->bShowPin = false;
	Entry->bCanToggleVisibility = true;

	TestTrue(TEXT("a property of the target class can be fed"), FAnimGraphEditorUtils::CanFeedWithExpression(*Input, TEXT("TargetVariable")));
	TestFalse(TEXT("a name in neither list cannot"), FAnimGraphEditorUtils::CanFeedWithExpression(*Input, TEXT("NoSuchVariable")));
	FAnimGraphEditorUtils::ShowExpressionInputPin(*Input, TEXT("TargetVariable"));

	// Reconstructing the node can rebuild its list, so the entry is read again.
	FScriptArrayHelper After(List, List->ContainerPtrToValuePtr<void>(Linked));
	bool bShown = false;
	for (int32 Index = 0; Index < After.Num(); ++Index)
	{
		const FOptionalPinFromProperty* Candidate = reinterpret_cast<const FOptionalPinFromProperty*>(After.GetRawPtr(Index));
		bShown |= Candidate->PropertyName == TEXT("TargetVariable") && Candidate->bShowPin;
	}
	TestTrue(TEXT("showing it sets the node's custom entry, not the node's own list"), bShown);
	return !HasAnyErrors();
}

namespace UE::AnimGraph::PropertyBindingTests
{
	using namespace UE::AnimGraph::TransitionRuleGetterTests;

	// A template anim blueprint with a few variables and an AnimGraph, compiled so that it has a skeleton class.
	struct FBindingFixture
	{
		FTempAnimBlueprint Temp;
		UEdGraph* AnimGraph = nullptr;

		explicit FBindingFixture(FAutomationTestBase& Test)
		{
			if (!Test.TestNotNull(TEXT("the template anim blueprint"), Temp.Blueprint))
			{
				return;
			}
			FEdGraphPinType RealType;
			RealType.PinCategory = UEdGraphSchema_K2::PC_Real;
			RealType.PinSubCategory = UEdGraphSchema_K2::PC_Double;
			FBlueprintEditorUtils::AddMemberVariable(Temp.Blueprint, TEXT("Speed"), RealType);
			FBlueprintEditorUtils::AddMemberVariable(Temp.Blueprint, TEXT("OtherSpeed"), RealType);
			FEdGraphPinType StringType;
			StringType.PinCategory = UEdGraphSchema_K2::PC_String;
			FBlueprintEditorUtils::AddMemberVariable(Temp.Blueprint, TEXT("Label"), StringType);
			FKismetEditorUtilities::CompileBlueprint(Temp.Blueprint);
			for (UEdGraph* Graph : Temp.Blueprint->FunctionGraphs)
			{
				if (Graph && Graph->GetFName() == UEdGraphSchema_K2::GN_AnimGraph)
				{
					AnimGraph = Graph;
				}
			}
			Test.TestNotNull(TEXT("the AnimGraph"), AnimGraph);
		}

		bool IsValid() const { return Temp.Blueprint != nullptr && AnimGraph != nullptr; }
	};

	// The first visible real input of a node: a float pin an expression or a binding can feed.
	static FName FirstRealInput(const UAnimGraphNode_Base& Node)
	{
		for (const UEdGraphPin* Pin : Node.Pins)
		{
			if (Pin->Direction == EGPD_Input && !Pin->bHidden && Pin->PinType.PinCategory == UEdGraphSchema_K2::PC_Real)
			{
				return Pin->PinName;
			}
		}
		return NAME_None;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPropertyBindingTest, "GraphDsl.AnimBlueprint.EditorUtils.PropertyBinding.SetGetAndRefuse",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FPropertyBindingTest::RunTest(const FString& Parameters)
{
	using namespace UE::AnimGraph::PropertyBindingTests;

	FBindingFixture Fixture(*this);
	if (!Fixture.IsValid())
	{
		return false;
	}
	UAnimGraphNode_TwoWayBlend* Blend = SpawnNode<UAnimGraphNode_TwoWayBlend>(*Fixture.AnimGraph);
	const FName RealPin = Blend != nullptr ? FirstRealInput(*Blend) : NAME_None;
	if (!TestFalse(TEXT("the blend node has a real input"), RealPin.IsNone()))
	{
		return false;
	}
	FString Error;
	FAnimGraphNodePropertyBinding Stored;
	TestFalse(TEXT("nothing is bound at first"), FAnimGraphEditorUtils::GetPropertyBinding(*Blend, RealPin, Stored));

	// A variable binds, and reads back with every field.
	if (TestTrue(*FString::Printf(TEXT("a variable binds (%s)"), *Error), FAnimGraphEditorUtils::SetPropertyBinding(*Blend, RealPin, { TEXT("Speed") }, NAME_None, Error)))
	{
		TestTrue(TEXT("the pin is bound"), Blend->HasBinding(RealPin));
		if (TestTrue(TEXT("and the binding reads back"), FAnimGraphEditorUtils::GetPropertyBinding(*Blend, RealPin, Stored)))
		{
			TestEqual(TEXT("under the pin's name"), Stored.PropertyName, RealPin);
			TestEqual(TEXT("with its path"), Stored.PropertyPath, TArray<FString>({ TEXT("Speed") }));
			TestTrue(TEXT("as a property"), Stored.Type == EAnimGraphNodePropertyBindingType::Property);
			TestTrue(TEXT("that is bound"), Stored.bIsBound);
			TestEqual(TEXT("not of an array"), Stored.ArrayIndex, static_cast<int32>(INDEX_NONE));
		}
		TestNotNull(TEXT("the pin is still there"), Blend->FindPin(RealPin, EGPD_Input));
	}

	// Another variable replaces it.
	if (TestTrue(*FString::Printf(TEXT("another variable rebinds (%s)"), *Error), FAnimGraphEditorUtils::SetPropertyBinding(*Blend, RealPin, { TEXT("OtherSpeed") }, NAME_None, Error)))
	{
		TestTrue(TEXT("the binding reads back"), FAnimGraphEditorUtils::GetPropertyBinding(*Blend, RealPin, Stored) && Stored.PropertyPath == TArray<FString>({ TEXT("OtherSpeed") }));
	}

	// What is refused leaves the binding as it was, and says why.
	const auto Refused = [this, &Error, Blend, RealPin, &Stored](const TCHAR* What, FName Pin, const TArray<FString>& Path, const TCHAR* Message)
	{
		Error.Reset();
		TestFalse(*FString::Printf(TEXT("%s is refused"), What), FAnimGraphEditorUtils::SetPropertyBinding(*Blend, Pin, Path, NAME_None, Error));
		TestTrue(*FString::Printf(TEXT("%s says why (%s)"), What, *Error), Error.Contains(Message));
		TestTrue(*FString::Printf(TEXT("%s leaves the binding"), What), FAnimGraphEditorUtils::GetPropertyBinding(*Blend, RealPin, Stored) && Stored.PropertyPath == TArray<FString>({ TEXT("OtherSpeed") }));
	};
	Refused(TEXT("an empty path"), RealPin, {}, TEXT("empty"));
	Refused(TEXT("a pin the node does not have"), TEXT("NoSuchPin"), { TEXT("Speed") }, TEXT("not a pin that can be bound"));
	Refused(TEXT("a pose pin"), TEXT("A"), { TEXT("Speed") }, TEXT("not a pin that can be bound"));
	Refused(TEXT("a name that is no variable"), RealPin, { TEXT("NoSuchVariable") }, TEXT("not a property or function"));
	Refused(TEXT("a string for a real"), RealPin, { TEXT("Label") }, TEXT("not compatible"));

	// A blueprint with no skeleton class has nothing to resolve a path against, and says so instead of failing a check.
	{
		UBlueprint* Blueprint = Fixture.Temp.Blueprint;
		UClass* Skeleton = Blueprint->SkeletonGeneratedClass;
		Blueprint->SkeletonGeneratedClass = nullptr;
		Error.Reset();
		TestFalse(TEXT("a blueprint without a skeleton class refuses"), FAnimGraphEditorUtils::SetPropertyBinding(*Blend, RealPin, { TEXT("Speed") }, NAME_None, Error));
		TestTrue(*FString::Printf(TEXT("and asks for a compile (%s)"), *Error), Error.Contains(TEXT("compile")));
		Blueprint->SkeletonGeneratedClass = Skeleton;
	}

	// A binding replaces what was wired to the pin.
	{
		UAnimGraphNode_TwoWayBlend* Other = SpawnNode<UAnimGraphNode_TwoWayBlend>(*Fixture.AnimGraph);
		FGraphNodeCreator<UK2Node_VariableGet> Creator(*Fixture.AnimGraph);
		UK2Node_VariableGet* Get = Creator.CreateNode();
		Get->VariableReference.SetSelfMember(TEXT("Speed"));
		Creator.Finalize();
		UEdGraphPin* OtherPin = Other->FindPin(RealPin, EGPD_Input);
		if (TestTrue(TEXT("a variable is wired to the pin"), Get->GetValuePin() != nullptr && OtherPin != nullptr
			&& Fixture.AnimGraph->GetSchema()->TryCreateConnection(Get->GetValuePin(), OtherPin) && !OtherPin->LinkedTo.IsEmpty()))
		{
			TestTrue(*FString::Printf(TEXT("binding it works (%s)"), *Error), FAnimGraphEditorUtils::SetPropertyBinding(*Other, RealPin, { TEXT("Speed") }, NAME_None, Error));
			const UEdGraphPin* After = Other->FindPin(RealPin, EGPD_Input);
			TestTrue(TEXT("and the link is gone"), After != nullptr && After->LinkedTo.IsEmpty());
		}
	}

	// Removing the binding is part of the transaction that holds it.
	if (GEditor != nullptr && GEditor->Trans != nullptr)
	{
		{
			const FScopedTransaction Transaction(FText::FromString(TEXT("Remove a binding")));
			FAnimGraphEditorUtils::ClearPropertyBinding(*Blend, RealPin);
		}
		TestFalse(TEXT("the binding is removed"), FAnimGraphEditorUtils::GetPropertyBinding(*Blend, RealPin, Stored));
		GEditor->UndoTransaction(false);
		TestTrue(TEXT("undo brings it back"), FAnimGraphEditorUtils::GetPropertyBinding(*Blend, RealPin, Stored) && Stored.PropertyPath == TArray<FString>({ TEXT("OtherSpeed") }));
	}
	return !HasAnyErrors();
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPropertyBindingArrayTest, "GraphDsl.AnimBlueprint.EditorUtils.PropertyBinding.ArrayElement",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FPropertyBindingArrayTest::RunTest(const FString& Parameters)
{
	using namespace UE::AnimGraph::PropertyBindingTests;

	FBindingFixture Fixture(*this);
	if (!Fixture.IsValid())
	{
		return false;
	}
	UAnimGraphNode_MultiWayBlend* Blend = SpawnNode<UAnimGraphNode_MultiWayBlend>(*Fixture.AnimGraph);
	if (!TestNotNull(TEXT("a multi-way blend node"), Blend))
	{
		return false;
	}

	// The alphas of the node are an array of reals, one input pin each.
	FName ElementPin = NAME_None;
	for (const UEdGraphPin* Pin : Blend->Pins)
	{
		if (Pin->Direction == EGPD_Input && !Pin->bHidden && Pin->PinName.GetNumber() > 0 && Pin->PinType.PinCategory == UEdGraphSchema_K2::PC_Real)
		{
			ElementPin = Pin->PinName;
			break;
		}
	}
	if (!TestFalse(TEXT("the node has a numbered real input"), ElementPin.IsNone()))
	{
		return false;
	}
	FString Error;
	if (TestTrue(*FString::Printf(TEXT("an element pin binds to a real variable (%s)"), *Error), FAnimGraphEditorUtils::SetPropertyBinding(*Blend, ElementPin, { TEXT("Speed") }, NAME_None, Error)))
	{
		FAnimGraphNodePropertyBinding Stored;
		if (TestTrue(TEXT("the binding reads back by the element's pin"), FAnimGraphEditorUtils::GetPropertyBinding(*Blend, ElementPin, Stored)))
		{
			TestEqual(TEXT("with the element it binds"), Stored.ArrayIndex, ElementPin.GetNumber() - 1);
		}
		TestNotNull(TEXT("the element pin is still there"), Blend->FindPin(ElementPin, EGPD_Input));
	}
	Error.Reset();
	TestFalse(TEXT("a string does not fit a real element"), FAnimGraphEditorUtils::SetPropertyBinding(*Blend, ElementPin, { TEXT("Label") }, NAME_None, Error));
	TestTrue(*FString::Printf(TEXT("and the refusal says so (%s)"), *Error), Error.Contains(TEXT("not compatible")));
	return !HasAnyErrors();
}

#endif // WITH_DEV_AUTOMATION_TESTS
