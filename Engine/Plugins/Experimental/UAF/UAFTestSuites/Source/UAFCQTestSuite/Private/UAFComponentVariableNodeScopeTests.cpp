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
#include "Engine/Blueprint.h"
#include "Factories/BlueprintFactory.h"
#include "Kismet2/CompilerResultsLog.h"
#include "ObjectTools.h"
#include "UncookedOnlyUtils.h"
#include "Variables/AnimNextSharedVariables.h"
#include "Variables/AnimNextSharedVariablesFactory.h"
#include "Variables/AnimNextVariableReference.h"
#include "Variables/IAnimNextRigVMVariableInterface.h"
#include "Variables/K2Node_AnimNextComponentSetVariable.h"
#include "Variables/UAFVariableScope.h"

namespace UE::UAF::Tests
{

// Blueprint component variable nodes keep their variable reference regardless of the
// variable's scope. A non-Input reference fails compilation with a fix that rescopes the
// variable. Once the scope is Input again the same node validates with no errors - no node
// refresh or reconstruction in between.
TEST_CLASS(FUAFComponentVariableNodeScopeTests, "Animation.UAF.System")
{
	UUAFSharedVariables* SharedVariables = nullptr;
	UBlueprint* Blueprint = nullptr;

	static constexpr const TCHAR* VarName = TEXT("CharacterMovementComponent");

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

	// Builds a Set Variable node: the live "Variable" pin carries a reference to VarName and
	// the Value pin is typed from it, as the editor leaves it after a pick.
	UK2Node_AnimNextComponentSetVariable* MakeLiveSetNode()
	{
		UEdGraph* EventGraph = Blueprint->UbergraphPages[0];

		UK2Node_AnimNextComponentSetVariable* Node = NewObject<UK2Node_AnimNextComponentSetVariable>(EventGraph);
		EventGraph->AddNode(Node, false, false);
		Node->CreateNewGuid();
		Node->PostPlacedNewNode();
		Node->AllocateDefaultPins();

		UEdGraphPin* LivePin = Node->FindPin(TEXT("Variable"));
		check(LivePin != nullptr);

		FAnimNextVariableReference Reference = FAnimNextVariableReference::FromName(VarName, SharedVariables);
		FString ReferenceString;
		FAnimNextVariableReference::StaticStruct()->ExportText(ReferenceString, &Reference, nullptr, nullptr, PPF_None, nullptr);
		LivePin->DefaultValue = ReferenceString;
		static_cast<UEdGraphNode*>(Node)->PinDefaultValueChanged(LivePin);

		return Node;
	}

	// Builds a node as legacy content loads: live Variable pin empty, reference on an orphaned
	// pin of the old type.
	UK2Node_AnimNextComponentSetVariable* MakeLegacyPinSetNode()
	{
		UEdGraph* EventGraph = Blueprint->UbergraphPages[0];

		UK2Node_AnimNextComponentSetVariable* Node = NewObject<UK2Node_AnimNextComponentSetVariable>(EventGraph);
		EventGraph->AddNode(Node, false, false);
		Node->CreateNewGuid();
		Node->PostPlacedNewNode();
		Node->AllocateDefaultPins();

		UEdGraphPin* LivePin = Node->FindPin(TEXT("Variable"));
		check(LivePin != nullptr);

		FAnimNextVariableReference Reference = FAnimNextVariableReference::FromName(VarName, SharedVariables);
		FString ReferenceString;
		FAnimNextVariableReference::StaticStruct()->ExportText(ReferenceString, &Reference, nullptr, nullptr, PPF_None, nullptr);

		FEdGraphPinType LegacyPinType = LivePin->PinType;
		LegacyPinType.PinSubCategoryObject = FAnimNextVariableReference::StaticStruct();
		UEdGraphPin* LegacyPin = Node->CreatePin(EGPD_Input, LegacyPinType, TEXT("Variable"));
		LegacyPin->bOrphanedPin = true;
		LegacyPin->DefaultValue = ReferenceString;

		return Node;
	}

	// Reconstruction carries a legacy-pin reference onto the retyped live pin; the orphan goes
	// and the node validates with no errors.
	TEST_METHOD(LegacyReferencePin_UpgradesOnReconstruct)
	{
		TestCommandBuilder
			.Do(TEXT("Reconstructing a legacy-pin node moves the reference onto the live pin"), [&]()
			{
				SetScope(EUAFVariableScope::Input);
				UK2Node_AnimNextComponentSetVariable* Node = MakeLegacyPinSetNode();

				// The override is access-restricted; dispatch through the public base declaration
				static_cast<UEdGraphNode*>(Node)->ReconstructNode();

				int32 VariablePinCount = 0;
				UEdGraphPin* LivePin = nullptr;
				for (UEdGraphPin* Pin : Node->Pins)
				{
					if (Pin != nullptr && Pin->GetFName() == TEXT("Variable"))
					{
						++VariablePinCount;
						LivePin = Pin;
					}
				}
				ASSERT_THAT(AreEqual(1, VariablePinCount, TEXT("The legacy orphan must be removed, leaving one Variable pin")));
				ASSERT_THAT(IsNotNull(LivePin));
				if (LivePin == nullptr)
				{
					return;
				}
				ASSERT_THAT(IsFalse(LivePin->bOrphanedPin));

				const FAnimNextVariableReference Upgraded = UE::UAF::UncookedOnly::FUtils::ParseVariableReferenceFromPin(LivePin);
				ASSERT_THAT(IsTrue(Upgraded.IsValid()));
				ASSERT_THAT(AreEqual(FName(VarName), Upgraded.GetName()));

				FCompilerResultsLog MessageLog;
				static_cast<UEdGraphNode*>(Node)->ValidateNodeDuringCompilation(MessageLog);
				ASSERT_THAT(AreEqual(0, MessageLog.NumErrors));
			});
	}

	// The reference lookup searches both compiled bags, so a non-Input reference still
	// resolves with a valid type. Compilation must reject it rather than fail only at runtime.
	TEST_METHOD(LiveSetNode_NonInputVariable_FailsValidation)
	{
		TestCommandBuilder
			.Do(TEXT("A Set node referencing an Internal variable must not validate"), [&]()
			{
				SetScope(EUAFVariableScope::Internal);
				UK2Node_AnimNextComponentSetVariable* Node = MakeLiveSetNode();

				TestRunner->AddExpectedError(TEXT("is not Input scope"), EAutomationExpectedErrorFlags::Contains, 0);

				FCompilerResultsLog MessageLog;
				static_cast<UEdGraphNode*>(Node)->ValidateNodeDuringCompilation(MessageLog);
				ASSERT_THAT(IsTrue(MessageLog.NumErrors > 0));
			});
	}

	// The node must hold onto a non-Input reference rather than shed it: the reference is
	// what the scope-fix error token points at, and what makes the node work again the
	// moment the variable is Input scope.
	TEST_METHOD(LiveSetNode_KeepsReferenceThroughReconstruct)
	{
		TestCommandBuilder
			.Do(TEXT("Reconstructing a node referencing an Internal variable keeps the reference"), [&]()
			{
				SetScope(EUAFVariableScope::Internal);
				UK2Node_AnimNextComponentSetVariable* Node = MakeLiveSetNode();

				static_cast<UEdGraphNode*>(Node)->ReconstructNode();

				UEdGraphPin* LivePin = Node->FindPin(TEXT("Variable"));
				ASSERT_THAT(IsNotNull(LivePin));
				const FAnimNextVariableReference Reference = UE::UAF::UncookedOnly::FUtils::ParseVariableReferenceFromPin(LivePin);
				ASSERT_THAT(IsTrue(Reference.IsValid()));
				ASSERT_THAT(AreEqual(FName(VarName), Reference.GetName()));
			});
	}

	// The fix round trip: after rescoping the variable to Input, the same node validates with
	// no errors - no node refresh in between.
	TEST_METHOD(LiveSetNode_ValidatesCleanOnceVariableIsInput)
	{
		TestCommandBuilder
			.Do(TEXT("Rescoping the variable to Input clears the node's validation errors"), [&]()
			{
				SetScope(EUAFVariableScope::Internal);
				UK2Node_AnimNextComponentSetVariable* Node = MakeLiveSetNode();

				TestRunner->AddExpectedError(TEXT("is not Input scope"), EAutomationExpectedErrorFlags::Contains, 0);

				FCompilerResultsLog InternalScopeLog;
				static_cast<UEdGraphNode*>(Node)->ValidateNodeDuringCompilation(InternalScopeLog);
				ASSERT_THAT(IsTrue(InternalScopeLog.NumErrors > 0));

				SetScope(EUAFVariableScope::Input);

				FCompilerResultsLog InputScopeLog;
				static_cast<UEdGraphNode*>(Node)->ValidateNodeDuringCompilation(InputScopeLog);
				ASSERT_THAT(AreEqual(0, InputScopeLog.NumErrors));
			});
	}
};

} // namespace UE::UAF::Tests

#endif // WITH_EDITOR
#endif // WITH_DEV_AUTOMATION_TESTS
