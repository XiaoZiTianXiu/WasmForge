// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#if WITH_DEV_AUTOMATION_TESTS
#if WITH_EDITOR

#include "UAFTestsUtilities.h"
#include "AnimNextTest.h"
#include "CQTest.h"
#include "Editor.h"
#include "EdGraph/EdGraph.h"
#include "EdGraph/EdGraphPin.h"
#include "EdGraphSchema_K2.h"
#include "Engine/Blueprint.h"
#include "Factories/BlueprintFactory.h"
#include "K2Node_CallFunction.h"
#include "Kismet/KismetMathLibrary.h"
#include "Kismet2/CompilerResultsLog.h"
#include "ObjectTools.h"
#include "UncookedOnlyUtils.h"
#include "Variables/AnimNextSharedVariables.h"
#include "Variables/AnimNextSharedVariablesFactory.h"
#include "Variables/AnimNextVariableReference.h"
#include "Variables/IAnimNextRigVMVariableInterface.h"
#include "Variables/K2Node_UAFComponentGetOutputVariable.h"
#include "Variables/K2Node_UAFComponentGetVariable.h"
#include "Variables/UAFVariableScope.h"

namespace UE::UAF::Tests
{

// Get Output Variable nodes keep their reference whatever the variable's scope. A non-Output
// reference fails compilation, and the same node validates once the variable is Output again.
TEST_CLASS(FUAFComponentOutputNodeScopeTests, "Animation.UAF.System")
{
	UUAFSharedVariables* SharedVariables = nullptr;
	UBlueprint* Blueprint = nullptr;

	static constexpr const TCHAR* VarName = TEXT("OutputValue");

	BEFORE_EACH()
	{
		UObject* SharedObject = UAFTestsUtilities::CreateFactoryObject(NewObject<UUAFSharedVariablesFactory>(), UUAFSharedVariables::StaticClass(), TEXT("NewSharedVariables"));
		SharedVariables = CastChecked<UUAFSharedVariables>(SharedObject);

		// Author the variable; scope is set per-test.
		UAnimNextVariableEntry* Entry = UAFTestsUtilities::AddVariable(SharedVariables, FAnimNextParamType::GetType<float>(), VarName, TEXT("1.0"));
		ASSERT_THAT(IsNotNull(Entry));

		UObject* BlueprintObject = UAFTestsUtilities::CreateFactoryObject(NewObject<UBlueprintFactory>(), UBlueprint::StaticClass(), TEXT("NewNodeScopeBlueprint"));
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

	void SetScope(EUAFVariableScope InScope)
	{
		UUAFRigVMAssetEntry* Entry = UAFTestsUtilities::FindEntryByName(SharedVariables, VarName);
		ASSERT_THAT(IsNotNull(Entry));
		IUAFRigVMVariableInterface* VariableInterface = Cast<IUAFRigVMVariableInterface>(Entry);
		ASSERT_THAT(IsNotNull(VariableInterface));
		ASSERT_THAT(IsTrue(VariableInterface->SetVariableScope(InScope)));
	}

	void SetType(const FAnimNextParamType& InType)
	{
		IUAFRigVMVariableInterface* VariableInterface = Cast<IUAFRigVMVariableInterface>(UAFTestsUtilities::FindEntryByName(SharedVariables, VarName));
		ASSERT_THAT(IsNotNull(VariableInterface));
		ASSERT_THAT(IsTrue(VariableInterface->SetType(InType)));
	}

	// Builds a component variable node: the live "Variable" pin carries a reference to VarName and
	// the Value pin is typed from it, as the editor leaves it after a pick.
	template<typename NodeType = UK2Node_UAFComponentGetOutputVariable>
	NodeType* MakeLiveGetNode()
	{
		UEdGraph* EventGraph = Blueprint->UbergraphPages[0];

		NodeType* Node = NewObject<NodeType>(EventGraph);
		EventGraph->AddNode(Node, false, false);
		Node->CreateNewGuid();
		Node->PostPlacedNewNode();
		Node->AllocateDefaultPins();

		UEdGraphPin* LivePin = Node->FindPin(TEXT("Variable"));
		if (LivePin == nullptr)
		{
			return nullptr;
		}

		FAnimNextVariableReference Reference = FAnimNextVariableReference::FromName(VarName, SharedVariables);
		FString ReferenceString;
		FAnimNextVariableReference::StaticStruct()->ExportText(ReferenceString, &Reference, nullptr, nullptr, PPF_None, nullptr);
		LivePin->DefaultValue = ReferenceString;
		static_cast<UEdGraphNode*>(Node)->PinDefaultValueChanged(LivePin);

		return Node;
	}

	// The node keeps a non-Output reference so it works again once the variable is Output.
	TEST_METHOD(LiveGetNode_KeepsReferenceThroughReconstruct)
	{
		TestCommandBuilder
			.Do(TEXT("Reconstructing a node referencing an Internal variable keeps the reference"), [this]()
			{
				SetScope(EUAFVariableScope::Internal);
				UK2Node_UAFComponentGetOutputVariable* Node = MakeLiveGetNode();
				ASSERT_THAT(IsNotNull(Node));

				static_cast<UEdGraphNode*>(Node)->ReconstructNode();

				UEdGraphPin* LivePin = Node->FindPin(TEXT("Variable"));
				ASSERT_THAT(IsNotNull(LivePin));
				const FAnimNextVariableReference Reference = UE::UAF::UncookedOnly::FUtils::ParseVariableReferenceFromPin(LivePin);
				ASSERT_THAT(IsTrue(Reference.IsValid()));
				ASSERT_THAT(AreEqual(FName(VarName), Reference.GetName()));
			});
	}

	// Validation rejects Input and Internal references, and the same node validates once the
	// variable is Output, with no refresh in between.
	TEST_METHOD(LiveGetNode_ValidatesOnlyOutputVariables)
	{
		TestCommandBuilder
			.Do(TEXT("Input and Internal references fail validation until the variable is Output"), [this]()
			{
				SetScope(EUAFVariableScope::Input);
				UK2Node_UAFComponentGetOutputVariable* Node = MakeLiveGetNode();
				ASSERT_THAT(IsNotNull(Node));

				TestRunner->AddExpectedError(TEXT("is not Output scope"), EAutomationExpectedErrorFlags::Contains, 0);

				FCompilerResultsLog InputScopeLog;
				static_cast<UEdGraphNode*>(Node)->ValidateNodeDuringCompilation(InputScopeLog);
				ASSERT_THAT(IsTrue(InputScopeLog.NumErrors > 0));

				SetScope(EUAFVariableScope::Internal);
				FCompilerResultsLog InternalScopeLog;
				static_cast<UEdGraphNode*>(Node)->ValidateNodeDuringCompilation(InternalScopeLog);
				ASSERT_THAT(IsTrue(InternalScopeLog.NumErrors > 0));

				SetScope(EUAFVariableScope::Output);
				FCompilerResultsLog OutputScopeLog;
				static_cast<UEdGraphNode*>(Node)->ValidateNodeDuringCompilation(OutputScopeLog);
				ASSERT_THAT(AreEqual(0, OutputScopeLog.NumErrors));
			});
	}

	// Reconstruct keeps a linked Value pin's type and reports a type change at compile. It retypes an unlinked pin.
	template<typename NodeType>
	void CheckReconstructFollowsVariableType(EUAFVariableScope InScope)
	{
		SetScope(InScope);
		SetType(FAnimNextParamType::GetType<bool>());
		NodeType* Node = MakeLiveGetNode<NodeType>();
		ASSERT_THAT(IsNotNull(Node));
		UEdGraphPin* ValuePin = Node->FindPin(TEXT("Value"));
		ASSERT_THAT(IsNotNull(ValuePin));
		ASSERT_THAT(AreEqual(UEdGraphSchema_K2::PC_Boolean, ValuePin->PinType.PinCategory));

		FGraphNodeCreator<UK2Node_CallFunction> NodeCreator(*Blueprint->UbergraphPages[0]);
		UK2Node_CallFunction* Consumer = NodeCreator.CreateNode(false);
		Consumer->SetFromFunction(UKismetMathLibrary::StaticClass()->FindFunctionByName(GET_FUNCTION_NAME_CHECKED(UKismetMathLibrary, Not_PreBool)));
		NodeCreator.Finalize();
		ASSERT_THAT(IsTrue(GetDefault<UEdGraphSchema_K2>()->TryCreateConnection(ValuePin, Consumer->FindPin(TEXT("A")))));

		static_cast<UEdGraphNode*>(Node)->ReconstructNode();
		ValuePin = Node->FindPin(TEXT("Value"));
		ASSERT_THAT(IsNotNull(ValuePin));
		ASSERT_THAT(AreEqual(UEdGraphSchema_K2::PC_Boolean, ValuePin->PinType.PinCategory));
		ASSERT_THAT(AreEqual(1, ValuePin->LinkedTo.Num()));

		SetType(FAnimNextParamType::GetType<int32>());
		static_cast<UEdGraphNode*>(Node)->ReconstructNode();
		ValuePin = Node->FindPin(TEXT("Value"));
		ASSERT_THAT(IsNotNull(ValuePin));
		ASSERT_THAT(AreEqual(UEdGraphSchema_K2::PC_Boolean, ValuePin->PinType.PinCategory));
		ASSERT_THAT(AreEqual(1, ValuePin->LinkedTo.Num()));

		TestRunner->AddExpectedError(TEXT("mismatched type"), EAutomationExpectedErrorFlags::Contains, 0);
		FCompilerResultsLog MismatchLog;
		static_cast<UEdGraphNode*>(Node)->ValidateNodeDuringCompilation(MismatchLog);
		ASSERT_THAT(IsTrue(MismatchLog.NumErrors > 0));

		ValuePin->BreakAllPinLinks();
		static_cast<UEdGraphNode*>(Node)->ReconstructNode();
		ValuePin = Node->FindPin(TEXT("Value"));
		ASSERT_THAT(IsNotNull(ValuePin));
		ASSERT_THAT(AreEqual(UEdGraphSchema_K2::PC_Int, ValuePin->PinType.PinCategory));
	}

	TEST_METHOD(OutputNodeReconstruct_KeepsLinksThroughTypeChange)
	{
		TestCommandBuilder.Do([this]()
		{
			CheckReconstructFollowsVariableType<UK2Node_UAFComponentGetOutputVariable>(EUAFVariableScope::Output);
		});
	}

	TEST_METHOD(InputNodeReconstruct_KeepsLinksThroughTypeChange)
	{
		TestCommandBuilder.Do([this]()
		{
			CheckReconstructFollowsVariableType<UK2Node_UAFComponentGetVariable>(EUAFVariableScope::Input);
		});
	}
};

} // namespace UE::UAF::Tests

#endif // WITH_EDITOR
#endif // WITH_DEV_AUTOMATION_TESTS
