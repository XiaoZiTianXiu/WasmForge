// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#if WITH_DEV_AUTOMATION_TESTS
#if WITH_EDITOR

#include "UAFTestsUtilities.h"
#include "AnimNextTest.h"
#include "CQTest.h"
#include "EdGraph/EdGraph.h"
#include "EdGraph/EdGraphPin.h"
#include "EdGraphSchema_K2.h"
#include "Engine/Blueprint.h"
#include "Factories/BlueprintFactory.h"
#include "K2Node_CallFunction.h"
#include "Kismet/KismetMathLibrary.h"
#include "ObjectTools.h"
#include "UncookedOnlyUtils.h"
#include "Variables/AnimNextSharedVariables.h"
#include "Variables/AnimNextSharedVariablesFactory.h"
#include "Variables/AnimNextVariableReference.h"
#include "Variables/IAnimNextRigVMVariableInterface.h"
#include "Variables/K2Node_AnimNextComponentSetVariable.h"
#include "Variables/K2Node_UAFComponentGetVariable.h"

namespace UE::UAF::Tests
{

// Split Value pins on the component Get / Set Variable nodes across reconstruction. Reconstruction recreates Value as a
// wildcard, re-splits it from the old pins, and UK2Node_CallFunction::PostReconstructNode resets the unlinked parent to wildcard.
// While the variable's type is unchanged the node must give the parent its type back and keep the sub-pins and their links. When
// the variable was retyped, unlinked sub-pins are recombined into the new type, and linked sub-pins keep the old type (the
// compile reports the mismatch) rather than being dropped.
TEST_CLASS(FUAFComponentVariableSplitPinTests, "Animation.UAF.System")
{
	UUAFSharedVariables* SharedVariables = nullptr;
	UBlueprint* Blueprint = nullptr;

	static constexpr const TCHAR* VarName = TEXT("Offset");

	BEFORE_EACH()
	{
		UObject* SharedObject = UAFTestsUtilities::CreateFactoryObject(NewObject<UUAFSharedVariablesFactory>(), UUAFSharedVariables::StaticClass(), TEXT("NewSplitPinSharedVariables"));
		SharedVariables = CastChecked<UUAFSharedVariables>(SharedObject);

		// A struct variable, so the Value pin can be split.
		UAnimNextVariableEntry* Entry = UAFTestsUtilities::AddVariable(SharedVariables, FAnimNextParamType::GetType<FVector>(), VarName);
		ASSERT_THAT(IsNotNull(Entry));

		UObject* BlueprintObject = UAFTestsUtilities::CreateFactoryObject(NewObject<UBlueprintFactory>(), UBlueprint::StaticClass(), TEXT("NewSplitPinBlueprint"));
		Blueprint = CastChecked<UBlueprint>(BlueprintObject);
		ASSERT_THAT(IsTrue(Blueprint->UbergraphPages.Num() > 0));
	}

	AFTER_EACH()
	{
		if (Blueprint)
		{
			ObjectTools::DeleteSingleObject(Blueprint);
			Blueprint = nullptr;
		}
		if (SharedVariables)
		{
			ObjectTools::DeleteSingleObject(SharedVariables);
			SharedVariables = nullptr;
		}
		FUtils::CleanupAfterTests();
	}

	// Retypes the variable behind the nodes' back, as an edit of the shared variables asset does.
	void SetVariableType(const FAnimNextParamType& InType)
	{
		UUAFRigVMAssetEntry* Entry = UAFTestsUtilities::FindEntryByName(SharedVariables, VarName);
		ASSERT_THAT(IsNotNull(Entry));
		IUAFRigVMVariableInterface* VariableInterface = Cast<IUAFRigVMVariableInterface>(Entry);
		ASSERT_THAT(IsNotNull(VariableInterface));
		ASSERT_THAT(IsTrue(VariableInterface->SetType(InType)));
	}

	// Places a node of the given type and points its Variable pin at VarName, as the editor leaves it after a pick.
	template<typename NodeType>
	NodeType* MakeLiveNode()
	{
		UEdGraph* EventGraph = Blueprint->UbergraphPages[0];

		NodeType* Node = NewObject<NodeType>(EventGraph);
		EventGraph->AddNode(Node, false, false);
		Node->CreateNewGuid();
		Node->PostPlacedNewNode();
		Node->AllocateDefaultPins();

		UEdGraphPin* VariablePin = Node->FindPin(TEXT("Variable"));
		check(VariablePin != nullptr);

		FAnimNextVariableReference Reference = FAnimNextVariableReference::FromName(VarName, SharedVariables);
		FString ReferenceString;
		FAnimNextVariableReference::StaticStruct()->ExportText(ReferenceString, &Reference, nullptr, nullptr, PPF_None, nullptr);
		VariablePin->DefaultValue = ReferenceString;
		static_cast<UEdGraphNode*>(Node)->PinDefaultValueChanged(VariablePin);

		return Node;
	}

	// A double pin to wire a sub-pin to: the return value of a math function for inputs, its parameter for outputs.
	UEdGraphPin* MakeScalarPin(EEdGraphPinDirection InDirection)
	{
		UEdGraph* EventGraph = Blueprint->UbergraphPages[0];

		UK2Node_CallFunction* Node = NewObject<UK2Node_CallFunction>(EventGraph);
		Node->FunctionReference.SetExternalMember(GET_FUNCTION_NAME_CHECKED(UKismetMathLibrary, Abs), UKismetMathLibrary::StaticClass());
		EventGraph->AddNode(Node, false, false);
		Node->CreateNewGuid();
		Node->PostPlacedNewNode();
		Node->AllocateDefaultPins();

		UEdGraphPin* Pin = Node->FindPin(InDirection == EGPD_Output ? UEdGraphSchema_K2::PN_ReturnValue : FName(TEXT("A")));
		check(Pin != nullptr);
		return Pin;
	}

	// A live node whose Value pin is split; the Value pin is returned.
	template<typename NodeType>
	NodeType* MakeSplitNode(UEdGraphPin*& OutValuePin)
	{
		NodeType* Node = MakeLiveNode<NodeType>();
		OutValuePin = Node->FindPin(TEXT("Value"));
		check(OutValuePin != nullptr);
		check(OutValuePin->PinType.PinCategory == UEdGraphSchema_K2::PC_Struct);

		const UEdGraphSchema_K2* Schema = CastChecked<UEdGraphSchema_K2>(OutValuePin->GetSchema());
		Schema->SplitPin(OutValuePin, /*bNotify=*/false);
		check(OutValuePin->SubPins.Num() > 0);
		return Node;
	}

	// Links the first sub-pin to a scalar pin of the opposite direction and returns that scalar pin.
	UEdGraphPin* LinkFirstSubPin(UEdGraphPin* InValuePin)
	{
		UEdGraphPin* ScalarPin = MakeScalarPin(InValuePin->Direction == EGPD_Input ? EGPD_Output : EGPD_Input);
		InValuePin->SubPins[0]->MakeLinkTo(ScalarPin);
		check(InValuePin->SubPins[0]->LinkedTo.Num() == 1);
		return ScalarPin;
	}

	static UScriptStruct* StructOfPin(const UEdGraphPin* InPin)
	{
		return Cast<UScriptStruct>(InPin->PinType.PinSubCategoryObject.Get());
	}

	// Type unchanged: the parent keeps the struct type, the sub-pins and the link survive.
	template<typename NodeType>
	void CheckLinkedSplitPinSurvivesReconstruct()
	{
		UEdGraphPin* ValuePin = nullptr;
		NodeType* Node = MakeSplitNode<NodeType>(ValuePin);
		const int32 NumSubPins = ValuePin->SubPins.Num();
		const FName SubPinName = ValuePin->SubPins[0]->PinName;
		UEdGraphPin* ScalarPin = LinkFirstSubPin(ValuePin);

		static_cast<UEdGraphNode*>(Node)->ReconstructNode();

		ValuePin = Node->FindPin(TEXT("Value"));
		ASSERT_THAT(IsNotNull(ValuePin));
		ASSERT_THAT(AreEqual(UEdGraphSchema_K2::PC_Struct, ValuePin->PinType.PinCategory));
		ASSERT_THAT(AreEqual(TBaseStructure<FVector>::Get(), StructOfPin(ValuePin)));
		ASSERT_THAT(AreEqual(NumSubPins, ValuePin->SubPins.Num()));
		ASSERT_THAT(AreEqual(0, ValuePin->LinkedTo.Num()));

		UEdGraphPin* NewSubPin = Node->FindPin(SubPinName);
		ASSERT_THAT(IsNotNull(NewSubPin));
		ASSERT_THAT(AreEqual(ValuePin, NewSubPin->ParentPin));
		ASSERT_THAT(AreEqual(1, NewSubPin->LinkedTo.Num()));
		ASSERT_THAT(AreEqual(ScalarPin, NewSubPin->LinkedTo[0]));
		ASSERT_THAT(IsTrue(ScalarPin->LinkedTo.Contains(NewSubPin)));
	}

	// Variable retyped, sub-pins unlinked: the pin is recombined and takes the new struct type.
	template<typename NodeType>
	void CheckUnlinkedSplitPinFollowsRetype()
	{
		UEdGraphPin* ValuePin = nullptr;
		NodeType* Node = MakeSplitNode<NodeType>(ValuePin);

		SetVariableType(FAnimNextParamType::GetType<FRotator>());
		static_cast<UEdGraphNode*>(Node)->ReconstructNode();

		ValuePin = Node->FindPin(TEXT("Value"));
		ASSERT_THAT(IsNotNull(ValuePin));
		ASSERT_THAT(AreEqual(UEdGraphSchema_K2::PC_Struct, ValuePin->PinType.PinCategory));
		ASSERT_THAT(AreEqual(TBaseStructure<FRotator>::Get(), StructOfPin(ValuePin)));
		ASSERT_THAT(AreEqual(0, ValuePin->SubPins.Num()));
		ASSERT_THAT(AreEqual(0, ValuePin->LinkedTo.Num()));
		for (const UEdGraphPin* Pin : Node->Pins)
		{
			ASSERT_THAT(IsNull(Pin->ParentPin));
		}
	}

	// Variable retyped, a sub-pin linked: the pin keeps the old struct type, its sub-pins and the link; the compile reports it.
	template<typename NodeType>
	void CheckLinkedSplitPinKeepsOldTypeOnRetype()
	{
		UEdGraphPin* ValuePin = nullptr;
		NodeType* Node = MakeSplitNode<NodeType>(ValuePin);
		const int32 NumSubPins = ValuePin->SubPins.Num();
		const FName SubPinName = ValuePin->SubPins[0]->PinName;
		UEdGraphPin* ScalarPin = LinkFirstSubPin(ValuePin);

		SetVariableType(FAnimNextParamType::GetType<FRotator>());
		static_cast<UEdGraphNode*>(Node)->ReconstructNode();

		ValuePin = Node->FindPin(TEXT("Value"));
		ASSERT_THAT(IsNotNull(ValuePin));
		ASSERT_THAT(AreEqual(TBaseStructure<FVector>::Get(), StructOfPin(ValuePin)));
		ASSERT_THAT(AreEqual(NumSubPins, ValuePin->SubPins.Num()));

		UEdGraphPin* NewSubPin = Node->FindPin(SubPinName);
		ASSERT_THAT(IsNotNull(NewSubPin));
		ASSERT_THAT(AreEqual(1, NewSubPin->LinkedTo.Num()));
		ASSERT_THAT(AreEqual(ScalarPin, NewSubPin->LinkedTo[0]));
	}

	TEST_METHOD(SetVariable_SplitValuePinLinks_SurviveReconstruct)
	{
		TestCommandBuilder
			.Do(TEXT("Reconstructing a Set Variable node with a split, linked Value pin keeps the sub-pins and their links"), [this]()
			{
				CheckLinkedSplitPinSurvivesReconstruct<UK2Node_AnimNextComponentSetVariable>();
			});
	}

	TEST_METHOD(GetVariable_SplitValuePinLinks_SurviveReconstruct)
	{
		TestCommandBuilder
			.Do(TEXT("Reconstructing a Get Variable node with a split, linked Value pin keeps the sub-pins and their links"), [this]()
			{
				CheckLinkedSplitPinSurvivesReconstruct<UK2Node_UAFComponentGetVariable>();
			});
	}

	TEST_METHOD(SetVariable_UnlinkedSplitValuePin_FollowsVariableRetype)
	{
		TestCommandBuilder
			.Do(TEXT("Reconstructing a Set Variable node with an unlinked split Value pin after a variable retype recombines it into the new type"), [this]()
			{
				CheckUnlinkedSplitPinFollowsRetype<UK2Node_AnimNextComponentSetVariable>();
			});
	}

	TEST_METHOD(GetVariable_UnlinkedSplitValuePin_FollowsVariableRetype)
	{
		TestCommandBuilder
			.Do(TEXT("Reconstructing a Get Variable node with an unlinked split Value pin after a variable retype recombines it into the new type"), [this]()
			{
				CheckUnlinkedSplitPinFollowsRetype<UK2Node_UAFComponentGetVariable>();
			});
	}

	TEST_METHOD(SetVariable_LinkedSplitValuePin_KeepsOldTypeOnVariableRetype)
	{
		TestCommandBuilder
			.Do(TEXT("Reconstructing a Set Variable node with a linked split Value pin after a variable retype keeps the old type and the links"), [this]()
			{
				CheckLinkedSplitPinKeepsOldTypeOnRetype<UK2Node_AnimNextComponentSetVariable>();
			});
	}

	TEST_METHOD(GetVariable_LinkedSplitValuePin_KeepsOldTypeOnVariableRetype)
	{
		TestCommandBuilder
			.Do(TEXT("Reconstructing a Get Variable node with a linked split Value pin after a variable retype keeps the old type and the links"), [this]()
			{
				CheckLinkedSplitPinKeepsOldTypeOnRetype<UK2Node_UAFComponentGetVariable>();
			});
	}
};

} // namespace UE::UAF::Tests

#endif // WITH_EDITOR
#endif // WITH_DEV_AUTOMATION_TESTS
