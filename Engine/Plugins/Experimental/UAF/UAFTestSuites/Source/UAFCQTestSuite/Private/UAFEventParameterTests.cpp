// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#if WITH_DEV_AUTOMATION_TESTS
#if WITH_EDITOR

#include "CQTest.h"
#include "UAFTestsUtilities.h"
#include "UAFTestBlueprintLibrary.h"

#include "AnimNextTest.h"
#include "Common/UAFEventParametersLayout.h"
#include "RigVMEventTraitTestTypes.h"
#include "Component/AnimNextComponent.h"
#include "Module/AnimNextModule.h"
#include "Module/AnimNextModuleFactory.h"
#include "Module/AnimNextModuleInitMethod.h"
#include "Module/AnimNextModule_EditorData.h"
#include "Module/RigUnit_AnimNextModuleEvents.h"
#include "Module/RigVMTrait_UAFEventParameters.h"
#include "Module/SystemReference.h"
#include "Module/UAFSystemAssetData.h"
#include "Param/ParamType.h"
#include "RigVMFunctions/Execution/RigVMFunction_UserDefinedEvent.h"
#include "RigVMModel/RigVMClient.h"
#include "RigVMModel/RigVMController.h"
#include "RigVMModel/RigVMNotifications.h"
#include "RigVMModel/Nodes/RigVMUnitNode.h"
#include "RigVMModel/Nodes/RigVMVariableNode.h"
#include "StructUtils/PropertyBag.h"
#include "UncookedOnlyUtils.h"
#include "Variables/AnimNextVariableReference.h"
#include "Variables/UAFInputVariableContext.h"

// CQTest suite for User Defined Event parameters (FRigVMTrait_UAFEventParameters + FSystemReference::RunEventByName_ThreadUnsafe).
//
// Animation.UAF.EventParameters (FUAFEventParametersTests)
//   Each test builds a UAF system whose User Defined Event carries the Event Parameters trait and copies the
//   parameter pin into a variable, then runs the event in place through FSystemReference::RunEventByName_ThreadUnsafe.
//   - RunEventByName_FloatParameter_WritesVariable: the argument reaches the event, and a later run replaces it.
//   - RunEventByName_MissingArgument_ResetsParameterToDefault: a run that doesn't supply the argument sees the default, not the last run's value.
//   - RunEventByName_CoercibleArgumentType_IsConverted: an int argument fills a float parameter.
//   - RunEventByName_UnknownEvent_ReturnsFalse: a name the system has no entry for doesn't run anything.
//   - Layout_AddParameter_NoTrait_AddsFirstParameter: the first "+" on an event without the trait adds the trait with one parameter.
//   - Layout_AddParameter_ExistingParameters_Appends: "+" keeps the declared parameters and adds one after them.
//   - Layout_AddParameter_UnreadableTrait_LeavesTraitUntouched: "+" where the EventParameters pin can't be read as the parameters trait doesn't write over it.

namespace UE::UAF::Tests
{
	// Reaches the private parameter editing of the event details layout
	struct FEventParametersLayoutTestAccess
	{
		static bool ReadParameters(const Editor::FEventParametersLayout& InLayout, TArray<FUAFEventParameterInfo>& OutParameters)
		{
			return InLayout.ReadParameters(OutParameters);
		}

		static void AddParameter(Editor::FEventParametersLayout& InLayout)
		{
			InLayout.AddParameter();
		}
	};
}

namespace UE::UAF::Tests::EventParameters
{
	static const FName TraitName(TEXT("EventParameters"));

	// A system with a bare User Defined Event node, optionally carrying the Event Parameters trait, for the details layout to edit
	struct FEventNodeFixture
	{
		UUAFSystem* System = nullptr;
		URigVMController* Controller = nullptr;
		URigVMUnitNode* EventNode = nullptr;
	};

	static bool BuildEventNode(FEventNodeFixture& OutFixture, const FRigVMTrait_UAFEventParameters* InTrait)
	{
		UUAFSystem* System = CastChecked<UUAFSystem>(
			UAFTestsUtilities::CreateFactoryObject(
				NewObject<UUAFSystemFactory>(GetTransientPackage()),
				UUAFSystem::StaticClass()));
		UUAFSystem_EditorData* EditorData = System != nullptr ? CastChecked<UUAFSystem_EditorData>(UE::UAF::UncookedOnly::FUtils::GetEditorData(System)) : nullptr;
		IRigVMClientHost* ClientHost = Cast<IRigVMClientHost>(EditorData);
		URigVMController* Controller = ClientHost != nullptr ? ClientHost->GetControllerByName(TEXT("RigVMGraph")) : nullptr;
		if (Controller == nullptr)
		{
			return false;
		}

		URigVMUnitNode* EventNode = Controller->AddUnitNode(FRigVMFunction_UserDefinedEvent::StaticStruct(), TEXT("Execute"), FVector2D::ZeroVector, FString(), /*bSetupUndoRedo=*/ true);
		if (EventNode == nullptr)
		{
			return false;
		}

		if (InTrait != nullptr)
		{
			FString TraitValue;
			FRigVMTrait_UAFEventParameters::StaticStruct()->ExportText(TraitValue, InTrait, nullptr, nullptr, PPF_None, nullptr);
			if (Controller->AddTrait(EventNode->GetFName(), *FRigVMTrait_UAFEventParameters::StaticStruct()->GetPathName(), TraitName, TraitValue, INDEX_NONE, true, false).IsNone())
			{
				return false;
			}
		}

		OutFixture.System = System;
		OutFixture.Controller = Controller;
		OutFixture.EventNode = EventNode;
		return true;
	}

	static const FName EventName(TEXT("TestEvent"));
	static const FName ParameterName(TEXT("Value"));
	static const FName ReceivedVariableName(TEXT("Received"));

	// A system with a Received float variable and a User Defined Event that copies its Value parameter into it
	struct FEventParameterSystem
	{
		UUAFSystem* System = nullptr;
	};

	static bool BuildSystem(FEventParameterSystem& OutSystem, const FAnimNextParamType& InParameterType)
	{
		UUAFSystem* System = CastChecked<UUAFSystem>(
			UAFTestsUtilities::CreateFactoryObject(
				NewObject<UUAFSystemFactory>(GetTransientPackage()),
				UUAFSystem::StaticClass()));
		if (System == nullptr || UAFTestsUtilities::AddVariable(System, FAnimNextParamType::GetType<float>(), ReceivedVariableName.ToString(), TEXT("-1.0")) == nullptr)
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

		URigVMUnitNode* EventNode = Controller->AddUnitNode(FRigVMFunction_UserDefinedEvent::StaticStruct(), TEXT("Execute"), FVector2D::ZeroVector, FString(), /*bSetupUndoRedo=*/ true);
		URigVMPin* EventNamePin = EventNode != nullptr ? EventNode->FindPin(GET_MEMBER_NAME_STRING_CHECKED(FRigVMFunction_UserDefinedEvent, EventName)) : nullptr;
		if (EventNamePin == nullptr || !Controller->SetPinDefaultValue(EventNamePin->GetPinPath(), EventName.ToString()))
		{
			return false;
		}

		FRigVMTrait_UAFEventParameters Trait;
		Trait.Parameters.Emplace(ParameterName, InParameterType);
		FString TraitValue;
		FRigVMTrait_UAFEventParameters::StaticStruct()->ExportText(TraitValue, &Trait, nullptr, nullptr, PPF_None, nullptr);
		if (Controller->AddTrait(EventNode->GetFName(), *FRigVMTrait_UAFEventParameters::StaticStruct()->GetPathName(), TraitName, TraitValue, INDEX_NONE, true, false).IsNone())
		{
			return false;
		}

		URigVMVariableNode* SetReceivedNode = Controller->AddVariableNode(ReceivedVariableName, TEXT("float"), nullptr, /*bIsGetter=*/ false, FString(), FVector2D::ZeroVector, FString(), /*bSetupUndoRedo=*/ true);
		if (SetReceivedNode == nullptr)
		{
			return false;
		}

		URigVMPin* ParameterPin = EventNode->FindPin(TraitName.ToString());
		ParameterPin = ParameterPin != nullptr ? ParameterPin->FindSubPin(ParameterName.ToString()) : nullptr;
		if (ParameterPin == nullptr)
		{
			return false;
		}

		URigVMGraph* Graph = Controller->GetGraph();
		if (!UAFTestsUtilities::LinkPinsInGraph(System, Graph, EventNode->GetName() + TEXT(".ExecuteContext"), SetReceivedNode->GetName() + TEXT(".ExecuteContext"))
			|| !UAFTestsUtilities::LinkPinsInGraph(System, Graph, ParameterPin->GetPinPath(), SetReceivedNode->GetName() + TEXT(".Value")))
		{
			return false;
		}

		UUAFRigVMAssetLibrary::RecompileVM(System);

		OutSystem.System = System;
		return true;
	}
}

TEST_CLASS(FUAFEventParametersTests, "Animation.UAF.EventParameters")
{
	static float ReadReceived(const UE::UAF::FSystemReference& InSystemRef, const UUAFSystem* InSystem)
	{
		float Value = 0.0f;
		InSystemRef.DebugReadInternalVariable(FAnimNextVariableReference::FromName(UE::UAF::Tests::EventParameters::ReceivedVariableName, InSystem), FAnimNextParamType::GetType<float>(),
			[&Value](TConstArrayView<uint8> InData)
			{
				if (InData.Num() >= static_cast<int32>(sizeof(float)))
				{
					FMemory::Memcpy(&Value, InData.GetData(), sizeof(float));
				}
			});
		return Value;
	}

	// Creates a system reference that has run its initial update, so events can be run on it in place. The editor world
	// doesn't tick spawned systems, so the first PrePhysics run is driven by hand to get past the pending initialize.
	static UE::UAF::FSystemReference MakeSystemRef(UUAFSystem* InSystem)
	{
		UE::UAF::FSystemReference SystemRef(
			FUAFSystemFactoryAsset_System(InSystem),
			UE::UAF::Tests::FUtils::GetWorld(),
			EAnimNextModuleInitMethod::None, UE::UAF::FUAFInputVariableContext::Create());
		SystemRef.RunEvent(FRigUnit_AnimNextPrePhysicsEvent::DefaultEventName, 0.0f);
		return SystemRef;
	}

	TEST_METHOD(RunEventByName_FloatParameter_WritesVariable)
	{
		TestCommandBuilder
			.Do(TEXT("Event copies its float parameter into a variable; each run replaces the previous value"), [&]()
			{
				using namespace UE::UAF::Tests::EventParameters;

				FEventParameterSystem Built;
				ASSERT_THAT(IsTrue(BuildSystem(Built, FAnimNextParamType::GetType<float>())));

				UE::UAF::FSystemReference SystemRef = MakeSystemRef(Built.System);
				ASSERT_THAT(IsTrue(SystemRef.IsValid()));
				ASSERT_THAT(IsNear(-1.0f, ReadReceived(SystemRef, Built.System), 0.0001f));

				FInstancedPropertyBag Arguments;
				Arguments.AddProperty(ParameterName, EPropertyBagPropertyType::Float);

				ASSERT_THAT(IsTrue(Arguments.SetValueFloat(ParameterName, 3.5f) == EPropertyBagResult::Success));
				ASSERT_THAT(IsTrue(SystemRef.RunEventByName_ThreadUnsafe(EventName, 0.1f, Arguments)));
				ASSERT_THAT(IsNear(3.5f, ReadReceived(SystemRef, Built.System), 0.0001f));

				ASSERT_THAT(IsTrue(Arguments.SetValueFloat(ParameterName, -7.25f) == EPropertyBagResult::Success));
				ASSERT_THAT(IsTrue(SystemRef.RunEventByName_ThreadUnsafe(EventName, 0.1f, Arguments)));
				ASSERT_THAT(IsNear(-7.25f, ReadReceived(SystemRef, Built.System), 0.0001f));

				SystemRef.Reset();
			});
	}

	TEST_METHOD(RunEventByName_MissingArgument_ResetsParameterToDefault)
	{
		TestCommandBuilder
			.Do(TEXT("A run without the argument, or with no argument bag at all, sees the default 0 rather than the last run's value"), [&]()
			{
				using namespace UE::UAF::Tests::EventParameters;

				FEventParameterSystem Built;
				ASSERT_THAT(IsTrue(BuildSystem(Built, FAnimNextParamType::GetType<float>())));

				UE::UAF::FSystemReference SystemRef = MakeSystemRef(Built.System);
				ASSERT_THAT(IsTrue(SystemRef.IsValid()));

				FInstancedPropertyBag Arguments;
				Arguments.AddProperty(ParameterName, EPropertyBagPropertyType::Float);
				ASSERT_THAT(IsTrue(Arguments.SetValueFloat(ParameterName, 9.0f) == EPropertyBagResult::Success));
				ASSERT_THAT(IsTrue(SystemRef.RunEventByName_ThreadUnsafe(EventName, 0.1f, Arguments)));
				ASSERT_THAT(IsNear(9.0f, ReadReceived(SystemRef, Built.System), 0.0001f));

				// Bag exists but doesn't contain the parameter
				const FInstancedPropertyBag EmptyArguments;
				ASSERT_THAT(IsTrue(SystemRef.RunEventByName_ThreadUnsafe(EventName, 0.1f, EmptyArguments)));
				ASSERT_THAT(IsNear(0.0f, ReadReceived(SystemRef, Built.System), 0.0001f));

				// Supplied again, then run through the overload without arguments
				ASSERT_THAT(IsTrue(SystemRef.RunEventByName_ThreadUnsafe(EventName, 0.1f, Arguments)));
				ASSERT_THAT(IsNear(9.0f, ReadReceived(SystemRef, Built.System), 0.0001f));
				ASSERT_THAT(IsTrue(SystemRef.RunEventByName_ThreadUnsafe(EventName, 0.1f)));
				ASSERT_THAT(IsNear(0.0f, ReadReceived(SystemRef, Built.System), 0.0001f));

				SystemRef.Reset();
			});
	}

	TEST_METHOD(RunEventByName_CoercibleArgumentType_IsConverted)
	{
		TestCommandBuilder
			.Do(TEXT("An int32 argument fills a float parameter"), [&]()
			{
				using namespace UE::UAF::Tests::EventParameters;

				FEventParameterSystem Built;
				ASSERT_THAT(IsTrue(BuildSystem(Built, FAnimNextParamType::GetType<float>())));

				UE::UAF::FSystemReference SystemRef = MakeSystemRef(Built.System);
				ASSERT_THAT(IsTrue(SystemRef.IsValid()));

				FInstancedPropertyBag Arguments;
				Arguments.AddProperty(ParameterName, EPropertyBagPropertyType::Int32);
				ASSERT_THAT(IsTrue(Arguments.SetValueInt32(ParameterName, 4) == EPropertyBagResult::Success));
				ASSERT_THAT(IsTrue(SystemRef.RunEventByName_ThreadUnsafe(EventName, 0.1f, Arguments)));
				ASSERT_THAT(IsNear(4.0f, ReadReceived(SystemRef, Built.System), 0.0001f));

				SystemRef.Reset();
			});
	}

	TEST_METHOD(RunEventByName_UnknownEvent_ReturnsFalse)
	{
		TestCommandBuilder
			.Do(TEXT("Running an event the system doesn't have returns false and leaves state untouched"), [&]()
			{
				using namespace UE::UAF::Tests::EventParameters;

				FEventParameterSystem Built;
				ASSERT_THAT(IsTrue(BuildSystem(Built, FAnimNextParamType::GetType<float>())));

				UE::UAF::FSystemReference SystemRef = MakeSystemRef(Built.System);
				ASSERT_THAT(IsTrue(SystemRef.IsValid()));

				TestRunner->AddExpectedError(TEXT("Could not find event"), EAutomationExpectedErrorFlags::Contains, 0);
				FInstancedPropertyBag Arguments;
				Arguments.AddProperty(ParameterName, EPropertyBagPropertyType::Float);
				ASSERT_THAT(IsFalse(SystemRef.RunEventByName_ThreadUnsafe(TEXT("NoSuchEvent"), 0.1f, Arguments)));
				ASSERT_THAT(IsNear(-1.0f, ReadReceived(SystemRef, Built.System), 0.0001f));

				SystemRef.Reset();
			});
	}

	TEST_METHOD(Layout_AddParameter_NoTrait_AddsFirstParameter)
	{
		TestCommandBuilder
			.Do(TEXT("An event without the trait gets it, with one parameter, on the first add"), [&]()
			{
				using namespace UE::UAF::Tests;
				using namespace UE::UAF::Tests::EventParameters;

				FEventNodeFixture Fixture;
				ASSERT_THAT(IsTrue(BuildEventNode(Fixture, nullptr)));
				ASSERT_THAT(IsNull(Fixture.EventNode->FindPin(TraitName.ToString())));

				UE::UAF::Editor::FEventParametersLayout Layout(Fixture.EventNode, Fixture.Controller);
				FEventParametersLayoutTestAccess::AddParameter(Layout);

				TArray<FUAFEventParameterInfo> Parameters;
				ASSERT_THAT(IsTrue(FEventParametersLayoutTestAccess::ReadParameters(Layout, Parameters)));
				ASSERT_THAT(AreEqual(1, Parameters.Num()));
				ASSERT_THAT(IsTrue(Parameters[0].Name == FName(TEXT("Parameter"))));
			});
	}

	TEST_METHOD(Layout_AddParameter_ExistingParameters_Appends)
	{
		TestCommandBuilder
			.Do(TEXT("An add keeps the declared parameters and appends a uniquely named one"), [&]()
			{
				using namespace UE::UAF::Tests;
				using namespace UE::UAF::Tests::EventParameters;

				FRigVMTrait_UAFEventParameters Trait;
				Trait.Parameters.Emplace(ParameterName, FAnimNextParamType::GetType<float>());

				FEventNodeFixture Fixture;
				ASSERT_THAT(IsTrue(BuildEventNode(Fixture, &Trait)));

				UE::UAF::Editor::FEventParametersLayout Layout(Fixture.EventNode, Fixture.Controller);
				FEventParametersLayoutTestAccess::AddParameter(Layout);
				FEventParametersLayoutTestAccess::AddParameter(Layout);

				TArray<FUAFEventParameterInfo> Parameters;
				ASSERT_THAT(IsTrue(FEventParametersLayoutTestAccess::ReadParameters(Layout, Parameters)));
				ASSERT_THAT(AreEqual(3, Parameters.Num()));
				ASSERT_THAT(IsTrue(Parameters[0].Name == ParameterName));
				ASSERT_THAT(IsTrue(Parameters[0].Type == FAnimNextParamType::GetType<float>()));
				ASSERT_THAT(IsTrue(Parameters[1].Name == FName(TEXT("Parameter"))));
				ASSERT_THAT(IsTrue(Parameters[2].Name == FName(TEXT("Parameter_1"))));
			});
	}

	TEST_METHOD(Layout_AddParameter_UnreadableTrait_LeavesTraitUntouched)
	{
		TestCommandBuilder
			.Do(TEXT("An add where the node's EventParameters pin can't be read as the parameters trait doesn't write over it"), [&]()
			{
				using namespace UE::UAF::Tests;
				using namespace UE::UAF::Tests::EventParameters;

				FEventNodeFixture Fixture;
				ASSERT_THAT(IsTrue(BuildEventNode(Fixture, nullptr)));

				// A different trait under the parameters trait's attach name reads as unreadable, which is what a trait value that fails to import does too
				FRigVMTrait_TestEventRecorder Foreign;
				Foreign.Value = 7;
				FString ForeignValue;
				FRigVMTrait_TestEventRecorder::StaticStruct()->ExportText(ForeignValue, &Foreign, nullptr, nullptr, PPF_None, nullptr);
				ASSERT_THAT(IsFalse(Fixture.Controller->AddTrait(Fixture.EventNode->GetFName(), *FRigVMTrait_TestEventRecorder::StaticStruct()->GetPathName(), TraitName, ForeignValue, INDEX_NONE, true, false).IsNone()));

				const URigVMPin* TraitPin = Fixture.EventNode->FindPin(TraitName.ToString());
				ASSERT_THAT(IsNotNull(TraitPin));
				const FString ValueBefore = TraitPin->GetDefaultValue();
				const int32 NumPinsBefore = Fixture.EventNode->GetAllPinsRecursively().Num();

				UE::UAF::Editor::FEventParametersLayout Layout(Fixture.EventNode, Fixture.Controller);
				TArray<FUAFEventParameterInfo> Parameters;
				ASSERT_THAT(IsFalse(FEventParametersLayoutTestAccess::ReadParameters(Layout, Parameters)));

				// Writing back is visible as graph modifications even when the foreign trait ends up with the same value
				int32 NumModifications = 0;
				const FDelegateHandle ModifiedHandle = Fixture.Controller->OnModified().AddLambda([&NumModifications](ERigVMGraphNotifType, URigVMGraph*, UObject*)
				{
					++NumModifications;
				});
				FEventParametersLayoutTestAccess::AddParameter(Layout);
				Fixture.Controller->OnModified().Remove(ModifiedHandle);
				ASSERT_THAT(AreEqual(0, NumModifications));

				TraitPin = Fixture.EventNode->FindPin(TraitName.ToString());
				ASSERT_THAT(IsNotNull(TraitPin));
				ASSERT_THAT(IsTrue(TraitPin->GetScriptStruct() == FRigVMTrait_TestEventRecorder::StaticStruct()));
				ASSERT_THAT(IsTrue(ValueBefore == TraitPin->GetDefaultValue()));
				ASSERT_THAT(AreEqual(NumPinsBefore, Fixture.EventNode->GetAllPinsRecursively().Num()));
			});
	}
};

#endif // WITH_EDITOR
#endif // WITH_DEV_AUTOMATION_TESTS
