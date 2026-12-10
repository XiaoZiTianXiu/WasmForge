// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#if WITH_DEV_AUTOMATION_TESTS
#if WITH_EDITOR

#include "CQTest.h"
#include "UAFTestsUtilities.h"
#include "UAFTestBlueprintLibrary.h"

#include "AnimNextTest.h"
#include "Module/AnimNextModule.h"
#include "Module/AnimNextModuleFactory.h"
#include "Module/AnimNextModuleInitMethod.h"
#include "Module/AnimNextModule_EditorData.h"
#include "Module/RigUnit_AnimNextModuleEvents.h"
#include "Module/SystemReference.h"
#include "Module/UAFSystemAssetData.h"
#include "RigVMCore/RigVM.h"
#include "RigVMEventTraitTestTypes.h"
#include "RigVMFunctions/Execution/RigVMFunction_UserDefinedEvent.h"
#include "RigVMModel/RigVMClient.h"
#include "RigVMModel/RigVMController.h"
#include "RigVMModel/Nodes/RigVMUnitNode.h"
#include "UncookedOnlyUtils.h"
#include "Variables/UAFInputVariableContext.h"

// CQTest suite for the RigVM side of traits on User Defined Events (FRigVMTrait::OnEventExecute and the compiler's SetupTraits handling).
// Hosted in the UAF test suite because it is the one with graph-building and VM-running infrastructure.
//
// RigVM.UserDefinedEventTraits (FRigVMUserDefinedEventTraitTests)
//   - NoTraits_EntryStartsWithExecute: a trait-less event compiles to a plain Execute, with no SetupTraits.
//   - WithTraits_SetupTraitsBracketsExecute: an event with traits is SetupTraits, Execute, then a cleanup SetupTraits.
//   - TwoTraits_OnEventExecuteCalledForEach: every trait on the event node is called once per run and sees exactly that list.
//   - NoTraits_OnEventExecuteNotCalled: a trait-less event after one with traits doesn't call anyone's OnEventExecute (the
//     runtime only trusts the context's trait list when the previous instruction is a SetupTraits).
//   - ShowOnlySubPins_TraitMetadata_HidesTraitPinRow: ShowOnlySubPins on a trait struct makes its pin show only sub-pins.

namespace UE::UAF::Tests::RigVMEventTraits
{
	static const FName NoTraitsEventName(TEXT("NoTraitsEvent"));
	static const FName OneTraitEventName(TEXT("OneTraitEvent"));
	static const FName TwoTraitsEventName(TEXT("TwoTraitsEvent"));

	struct FEventTraitSystem
	{
		UUAFSystem* System = nullptr;
		URigVMController* Controller = nullptr;
		URigVMUnitNode* TwoTraitsNode = nullptr;
	};

	static URigVMUnitNode* AddUserDefinedEvent(URigVMController* InController, FName InEventName)
	{
		URigVMUnitNode* EventNode = InController->AddUnitNode(FRigVMFunction_UserDefinedEvent::StaticStruct(), TEXT("Execute"), FVector2D::ZeroVector, FString(), /*bSetupUndoRedo=*/ true);
		URigVMPin* EventNamePin = EventNode != nullptr ? EventNode->FindPin(GET_MEMBER_NAME_STRING_CHECKED(FRigVMFunction_UserDefinedEvent, EventName)) : nullptr;
		if (EventNamePin == nullptr || !InController->SetPinDefaultValue(EventNamePin->GetPinPath(), InEventName.ToString()))
		{
			return nullptr;
		}
		return EventNode;
	}

	static bool AddRecorderTrait(URigVMController* InController, URigVMUnitNode* InEventNode, UScriptStruct* InTraitStruct, FName InTraitName)
	{
		FRigVMTrait_TestEventRecorder Defaults;
		FString DefaultValue;
		InTraitStruct->ExportText(DefaultValue, &Defaults, nullptr, nullptr, PPF_None, nullptr);
		return !InController->AddTrait(InEventNode->GetFName(), *InTraitStruct->GetPathName(), InTraitName, DefaultValue, INDEX_NONE, true, false).IsNone();
	}

	// A system with three User Defined Events: one without traits, one with a single trait, one with two traits
	static bool BuildSystem(FEventTraitSystem& OutSystem)
	{
		UUAFSystem* System = CastChecked<UUAFSystem>(
			UAFTestsUtilities::CreateFactoryObject(
				NewObject<UUAFSystemFactory>(GetTransientPackage()),
				UUAFSystem::StaticClass()));
		if (System == nullptr)
		{
			return false;
		}

		UUAFSystem_EditorData* EditorData = CastChecked<UUAFSystem_EditorData>(UE::UAF::UncookedOnly::FUtils::GetEditorData(System));
		IRigVMClientHost* ClientHost = Cast<IRigVMClientHost>(EditorData);
		URigVMController* Controller = ClientHost != nullptr ? ClientHost->GetControllerByName(TEXT("RigVMGraph")) : nullptr;
		if (Controller == nullptr)
		{
			return false;
		}

		URigVMUnitNode* NoTraitsNode = AddUserDefinedEvent(Controller, NoTraitsEventName);
		URigVMUnitNode* OneTraitNode = AddUserDefinedEvent(Controller, OneTraitEventName);
		URigVMUnitNode* TwoTraitsNode = AddUserDefinedEvent(Controller, TwoTraitsEventName);
		if (NoTraitsNode == nullptr || OneTraitNode == nullptr || TwoTraitsNode == nullptr)
		{
			return false;
		}

		UScriptStruct* RecorderStruct = FRigVMTrait_TestEventRecorder::StaticStruct();
		if (!AddRecorderTrait(Controller, OneTraitNode, RecorderStruct, TEXT("Recorder"))
			|| !AddRecorderTrait(Controller, TwoTraitsNode, RecorderStruct, TEXT("RecorderA"))
			|| !AddRecorderTrait(Controller, TwoTraitsNode, RecorderStruct, TEXT("RecorderB")))
		{
			return false;
		}

		UUAFRigVMAssetLibrary::RecompileVM(System);

		OutSystem.System = System;
		OutSystem.Controller = Controller;
		OutSystem.TwoTraitsNode = TwoTraitsNode;
		return true;
	}

	static TArray<ERigVMOpCode> GetEntryOpCodes(const URigVM* InVM, FName InEntryName, int32 InNumOps)
	{
		TArray<ERigVMOpCode> OpCodes;
		const FRigVMByteCode& ByteCode = InVM->GetByteCode();
		const int32 EntryIndex = ByteCode.FindEntryIndex(InEntryName);
		if (EntryIndex != INDEX_NONE)
		{
			const FRigVMInstructionArray Instructions = ByteCode.GetInstructions();
			const int32 FirstInstruction = ByteCode.GetEntry(EntryIndex).InstructionIndex;
			for (int32 Offset = 0; Offset < InNumOps && Instructions.IsValidIndex(FirstInstruction + Offset); ++Offset)
			{
				OpCodes.Add(Instructions[FirstInstruction + Offset].OpCode);
			}
		}
		return OpCodes;
	}

	static void ResetRecorder()
	{
		FRigVMTrait_TestEventRecorder::CallCount = 0;
		FRigVMTrait_TestEventRecorder::LastTraitCount = INDEX_NONE;
	}
}

TEST_CLASS(FRigVMUserDefinedEventTraitTests, "RigVM.UserDefinedEventTraits")
{
	// Creates a system reference that has run its initial update, so events can be run on it in place
	static UE::UAF::FSystemReference MakeSystemRef(UUAFSystem* InSystem)
	{
		UE::UAF::FSystemReference SystemRef(
			FUAFSystemFactoryAsset_System(InSystem),
			UE::UAF::Tests::FUtils::GetWorld(),
			EAnimNextModuleInitMethod::None, UE::UAF::FUAFInputVariableContext::Create());
		SystemRef.RunEvent(FRigUnit_AnimNextPrePhysicsEvent::DefaultEventName, 0.0f);
		return SystemRef;
	}

	TEST_METHOD(NoTraits_EntryStartsWithExecute)
	{
		TestCommandBuilder
			.Do(TEXT("A User Defined Event with no traits compiles to a plain Execute, with no SetupTraits"), [&]()
			{
				using namespace UE::UAF::Tests::RigVMEventTraits;

				FEventTraitSystem Built;
				ASSERT_THAT(IsTrue(BuildSystem(Built)));
				const URigVM* VM = Built.System->GetRigVM();
				ASSERT_THAT(IsNotNull(VM));

				const TArray<ERigVMOpCode> OpCodes = GetEntryOpCodes(VM, NoTraitsEventName, 1);
				ASSERT_THAT(AreEqual(1, OpCodes.Num()));
				ASSERT_THAT(IsTrue(OpCodes[0] == ERigVMOpCode::Execute));
			});
	}

	TEST_METHOD(WithTraits_SetupTraitsBracketsExecute)
	{
		TestCommandBuilder
			.Do(TEXT("A User Defined Event with traits compiles to SetupTraits, Execute, SetupTraits (cleanup)"), [&]()
			{
				using namespace UE::UAF::Tests::RigVMEventTraits;

				FEventTraitSystem Built;
				ASSERT_THAT(IsTrue(BuildSystem(Built)));
				const URigVM* VM = Built.System->GetRigVM();
				ASSERT_THAT(IsNotNull(VM));

				const TArray<ERigVMOpCode> OpCodes = GetEntryOpCodes(VM, OneTraitEventName, 3);
				ASSERT_THAT(AreEqual(3, OpCodes.Num()));
				ASSERT_THAT(IsTrue(OpCodes[0] == ERigVMOpCode::SetupTraits));
				ASSERT_THAT(IsTrue(OpCodes[1] == ERigVMOpCode::Execute));
				ASSERT_THAT(IsTrue(OpCodes[2] == ERigVMOpCode::SetupTraits));
			});
	}

	TEST_METHOD(TwoTraits_OnEventExecuteCalledForEach)
	{
		TestCommandBuilder
			.Do(TEXT("Each trait on the event node gets one OnEventExecute per run, with exactly that node's traits in the context"), [&]()
			{
				using namespace UE::UAF::Tests::RigVMEventTraits;

				FEventTraitSystem Built;
				ASSERT_THAT(IsTrue(BuildSystem(Built)));
				UE::UAF::FSystemReference SystemRef = MakeSystemRef(Built.System);
				ASSERT_THAT(IsTrue(SystemRef.IsValid()));

				ResetRecorder();
				ASSERT_THAT(IsTrue(SystemRef.RunEventByName_ThreadUnsafe(TwoTraitsEventName, 0.1f)));
				ASSERT_THAT(AreEqual(2, FRigVMTrait_TestEventRecorder::CallCount));
				ASSERT_THAT(AreEqual(2, FRigVMTrait_TestEventRecorder::LastTraitCount));

				// A single-trait event right after must see only its own trait
				ResetRecorder();
				ASSERT_THAT(IsTrue(SystemRef.RunEventByName_ThreadUnsafe(OneTraitEventName, 0.1f)));
				ASSERT_THAT(AreEqual(1, FRigVMTrait_TestEventRecorder::CallCount));
				ASSERT_THAT(AreEqual(1, FRigVMTrait_TestEventRecorder::LastTraitCount));

				SystemRef.Reset();
			});
	}

	TEST_METHOD(NoTraits_OnEventExecuteNotCalled)
	{
		TestCommandBuilder
			.Do(TEXT("A trait-less event run after events with traits doesn't call any OnEventExecute"), [&]()
			{
				using namespace UE::UAF::Tests::RigVMEventTraits;

				FEventTraitSystem Built;
				ASSERT_THAT(IsTrue(BuildSystem(Built)));
				UE::UAF::FSystemReference SystemRef = MakeSystemRef(Built.System);
				ASSERT_THAT(IsTrue(SystemRef.IsValid()));

				ASSERT_THAT(IsTrue(SystemRef.RunEventByName_ThreadUnsafe(TwoTraitsEventName, 0.1f)));

				ResetRecorder();
				ASSERT_THAT(IsTrue(SystemRef.RunEventByName_ThreadUnsafe(NoTraitsEventName, 0.1f)));
				ASSERT_THAT(AreEqual(0, FRigVMTrait_TestEventRecorder::CallCount));

				SystemRef.Reset();
			});
	}

	TEST_METHOD(ShowOnlySubPins_TraitMetadata_HidesTraitPinRow)
	{
		TestCommandBuilder
			.Do(TEXT("A trait pin shows only its sub-pins when the trait struct has ShowOnlySubPins metadata, and shows its row otherwise"), [&]()
			{
				using namespace UE::UAF::Tests::RigVMEventTraits;

				FEventTraitSystem Built;
				ASSERT_THAT(IsTrue(BuildSystem(Built)));

				ASSERT_THAT(IsTrue(AddRecorderTrait(Built.Controller, Built.TwoTraitsNode, FRigVMTrait_TestEventRecorderSubPinsOnly::StaticStruct(), TEXT("SubPinsOnly"))));

				const URigVMPin* PlainPin = Built.TwoTraitsNode->FindPin(TEXT("RecorderA"));
				ASSERT_THAT(IsNotNull(PlainPin));
				ASSERT_THAT(IsTrue(PlainPin->IsTraitPin()));
				ASSERT_THAT(IsFalse(PlainPin->ShouldOnlyShowSubPins()));

				const URigVMPin* SubPinsOnlyPin = Built.TwoTraitsNode->FindPin(TEXT("SubPinsOnly"));
				ASSERT_THAT(IsNotNull(SubPinsOnlyPin));
				ASSERT_THAT(IsTrue(SubPinsOnlyPin->IsTraitPin()));
				ASSERT_THAT(IsTrue(SubPinsOnlyPin->ShouldOnlyShowSubPins()));
			});
	}
};

#endif // WITH_EDITOR
#endif // WITH_DEV_AUTOMATION_TESTS
