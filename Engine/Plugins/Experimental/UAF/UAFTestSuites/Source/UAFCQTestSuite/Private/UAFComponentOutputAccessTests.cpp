// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#if WITH_DEV_AUTOMATION_TESTS
#if WITH_EDITOR

#include "UAFTestsUtilities.h"
#include "CQTest.h"
#include "Editor.h"
#include "AnimNextTest.h"
#include "AnimNextRigVMAssetEditorData.h"
#include "UncookedOnlyUtils.h"
#include "BindingPropertyUtils.h"
#include "BindableValue/UAFPropertyBinding.h"
#include "Component/AnimNextComponent.h"
#include "GameFramework/Actor.h"
#include "Module/AnimNextModuleFactory.h"
#include "Module/ModuleTaskContext.h"
#include "Module/AnimNextModuleInstance.h"
#include "Module/RigUnit_AnimNextModuleEvents.h"
#include "Module/SystemReference.h"
#include "Module/UAFSystemAssetData.h"
#include "Module/UAFWeakSystemReference.h"
#include "UAF/ValueRuntime/ValueBundle.h"
#include "Variables/UAFInputVariableContext.h"
#include "ObjectTools.h"
#include "RigVMModel/RigVMClient.h"
#include "RigVMModel/RigVMController.h"
#include "RigVMModel/RigVMGraph.h"
#include "RigVMModel/RigVMPin.h"
#include "RigVMModel/Nodes/RigVMUnitNode.h"
#include "RigVMModel/Nodes/RigVMVariableNode.h"
#include "RigVMHost.h"
#include "StructUtils/InstancedStruct.h"
#include "UAFTestBlueprintLibrary.h"
#include "Subsystems/EditorActorSubsystem.h"
#include "Entries/AnimNextVariableEntry.h"
#include "Variables/AnimNextSharedVariables.h"
#include "Variables/AnimNextSharedVariablesFactory.h"
#include "Variables/AnimNextUniversalObjectLocatorBindingData.h"
#include "Variables/IAnimNextRigVMVariableInterface.h"
#include "Variables/UAFInputVariableReference.h"
#include "Variables/UAFVariableScope.h"
#include "EdGraph/RigVMEdGraphNode.h"
#include "EdGraphSchema_K2.h"
#include "Engine/Blueprint.h"
#include "Engine/BlueprintGeneratedClass.h"
#include "K2Node_FunctionEntry.h"
#include "K2Node_FunctionResult.h"
#include "Kismet2/BlueprintEditorUtils.h"
#include "Kismet2/CompilerResultsLog.h"
#include "Kismet2/KismetEditorUtilities.h"
#include "Module/AnimNextModuleInitMethod.h"
#include "Variables/K2Node_UAFComponentGetOutputVariable.h"
#include "Variables/UAFOutputVariableReference.h"

namespace UE::UAF::Tests
{

// Output variables against a live system: gameplay reads the published snapshot, and
// animation-side writers reach live storage through checked bindings.
TEST_CLASS(FUAFComponentOutputAccessTests, "Animation.UAF.System")
{
	UUAFSharedVariables* SharedVariables = nullptr;
	UUAFSystem* System = nullptr;
	AActor* Actor = nullptr;
	UUAFComponent* Component = nullptr;
	UEditorActorSubsystem* EditorActorSubsystem = nullptr;
	UBlueprint* Blueprint = nullptr;

	static constexpr float InputDefault = 1.0f;

	BEFORE_EACH()
	{
		EditorActorSubsystem = GEditor->GetEditorSubsystem<UEditorActorSubsystem>();
		ASSERT_THAT(IsNotNull(EditorActorSubsystem));
	}

	AFTER_EACH()
	{
		if (Component)
		{
			Component->UnregisterComponent();
			Component = nullptr;
		}
		if (Actor)
		{
			EditorActorSubsystem->DestroyActor(Actor);
			Actor = nullptr;
		}
		if (Blueprint)
		{
			ObjectTools::DeleteSingleObject(Blueprint);
			Blueprint = nullptr;
		}
		if (System)
		{
			ObjectTools::DeleteSingleObject(System);
			System = nullptr;
		}
		if (SharedVariables)
		{
			ObjectTools::DeleteSingleObject(SharedVariables);
			SharedVariables = nullptr;
		}
		EditorActorSubsystem = nullptr;
		FUtils::CleanupAfterTests();
	}

	// Authors a variable and forces it into the requested scope via the interface (the
	// concrete entry's setters are friend-gated).
	void AddScopedVariable(const FString& InName, const FString& InDefault, EUAFVariableScope InScope)
	{
		UAnimNextVariableEntry* Entry = UAFTestsUtilities::AddVariable(SharedVariables, FAnimNextParamType::GetType<float>(), InName, InDefault);
		ASSERT_THAT(IsNotNull(Entry));
		IUAFRigVMVariableInterface* VariableInterface = Entry;
		ASSERT_THAT(IsTrue(VariableInterface->SetVariableScope(InScope)));
		ASSERT_THAT(AreEqual(InScope, VariableInterface->GetVariableScope()));
	}

	void AddSystemVariable(const TCHAR* InName, const FAnimNextParamType& InType, const TCHAR* InDefault, EUAFVariableScope InScope)
	{
		IUAFRigVMVariableInterface* Variable = UAFTestsUtilities::AddVariable(System, InType, InName, InDefault);
		ASSERT_THAT(IsNotNull(Variable));
		ASSERT_THAT(IsTrue(Variable->SetVariableScope(InScope)));
	}

	void LinkToPrePhysics(URigVMController* InController, URigVMNode* InNode)
	{
		URigVMUnitNode* Event = nullptr;
		for (URigVMNode* Node : InController->GetGraph()->GetNodes())
		{
			URigVMUnitNode* Unit = Cast<URigVMUnitNode>(Node);
			if (Unit && Unit->GetScriptStruct() == FRigUnit_AnimNextPrePhysicsEvent::StaticStruct())
			{
				Event = Unit;
				break;
			}
		}
		if (Event == nullptr)
		{
			ASSERT_FAIL("Pre-physics event node not found");
		}
		const URigVMPin* EventPin = Event->FindPin(TEXT("ExecuteContext"));
		const URigVMPin* NodePin = InNode->FindPin(TEXT("ExecuteContext"));
		ASSERT_THAT(IsNotNull(EventPin));
		ASSERT_THAT(IsNotNull(NodePin));
		ASSERT_THAT(IsTrue(InController->AddLink(EventPin->GetPinPath(), NodePin->GetPinPath(), true)));
	}

	// A System whose pre-physics event sets Output V from 1 to 9.
	void CreateSystemWritingOutput(const TCHAR* InAssetName)
	{
		System = CastChecked<UUAFSystem>(UAFTestsUtilities::CreateFactoryObject(
			NewObject<UUAFSystemFactory>(), UUAFSystem::StaticClass(), InAssetName));
		AddSystemVariable(TEXT("V"), FAnimNextParamType::GetType<float>(), TEXT("1.0"), EUAFVariableScope::Output);
		IRigVMClientHost* Host = CastChecked<IRigVMClientHost>(UE::UAF::UncookedOnly::FUtils::GetEditorData(System));
		URigVMController* Controller = Host->GetControllerByName(TEXT("RigVMGraph"));
		ASSERT_THAT(IsNotNull(Controller));
		URigVMVariableNode* Set = Controller->AddVariableNode(TEXT("V"), TEXT("float"), nullptr, false, TEXT("9.0"), FVector2D::ZeroVector, FString(), true);
		ASSERT_THAT(IsNotNull(Set));
		LinkToPrePhysics(Controller, Set);
		Host->RecompileVM();
		ASSERT_THAT(AreEqual(EAnimNextRigVMAssetState::CompiledWithSuccess, UUAFRigVMAssetLibrary::GetCompilationState(System)));
	}

	// Output publishes at the end of the last user event.
	static void RunFrame(const FSystemReference& InSystem)
	{
		InSystem.RunEvent(FRigUnit_AnimNextPrePhysicsEvent::DefaultEventName, 0.1f);
		if (InSystem.GetLastUserEventName() != FRigUnit_AnimNextPrePhysicsEvent::DefaultEventName)
		{
			InSystem.RunEvent(InSystem.GetLastUserEventName(), 0.1f);
		}
	}

	// Returns -1 when the read fails.
	static float ReadPublishedFloat(const FSystemReference& InSystem, const FUAFOutputVariableReference& InVariable)
	{
		float Value = -1.0f;
		InSystem.ReadVariable(InVariable, FAnimNextParamType::GetType<float>(), [&Value](TConstArrayView<uint8> Data)
		{
			Value = *reinterpret_cast<const float*>(Data.GetData());
		});
		return Value;
	}

	static EPropertyBagResult ReadPublishedResult(const FSystemReference& InSystem, const FUAFOutputVariableReference& InVariable)
	{
		return InSystem.ReadVariable(InVariable, FAnimNextParamType::GetType<float>(), [](TConstArrayView<uint8>)
		{
		});
	}

	TEST_METHOD(ExternalApi_SeparatesInputsAndOutputs)
	{
		TestCommandBuilder
			.Do(TEXT("Author a provider with one variable per scope"), [this]()
			{
				UObject* SharedObject = UAFTestsUtilities::CreateFactoryObject(NewObject<UUAFSharedVariablesFactory>(), UUAFSharedVariables::StaticClass(), TEXT("NewSharedVariables"));
				SharedVariables = CastChecked<UUAFSharedVariables>(SharedObject);

				AddScopedVariable(TEXT("InputVar"), TEXT("1.0"), EUAFVariableScope::Input);
				AddScopedVariable(TEXT("InternalVar"), TEXT("2.0"), EUAFVariableScope::Internal);
				AddScopedVariable(TEXT("LocalVar"), TEXT("3.0"), EUAFVariableScope::Local);
				AddScopedVariable(TEXT("OutputVar"), TEXT("4.0"), EUAFVariableScope::Output);

				IRigVMClientHost* ClientHost = Cast<IRigVMClientHost>(UE::UAF::UncookedOnly::FUtils::GetEditorData(SharedVariables));
				ASSERT_THAT(IsNotNull(ClientHost));
				ClientHost->RecompileVM();

				// Output variables compile into their own bag only
				ASSERT_THAT(IsNotNull(SharedVariables->GetOutputVariableDefaults().FindPropertyDescByName(TEXT("OutputVar"))));
				ASSERT_THAT(IsNull(SharedVariables->GetInternalVariableDefaults().FindPropertyDescByName(TEXT("OutputVar"))));
				ASSERT_THAT(IsNull(SharedVariables->GetInputVariableDefaults().FindPropertyDescByName(TEXT("OutputVar"))));
				ASSERT_THAT(IsNull(SharedVariables->GetOutputVariableDefaults().FindPropertyDescByName(TEXT("InternalVar"))));
			})
			.Then(TEXT("Create a system and run it on a spawned component"), [this]()
			{
				UObject* SystemObject = UAFTestsUtilities::CreateFactoryObject(NewObject<UUAFSystemFactory>(), UUAFSystem::StaticClass(), TEXT("NewUAFSystem"));
				System = CastChecked<UUAFSystem>(SystemObject);
				ASSERT_THAT(IsNotNull(UAFTestsUtilities::AddSharedVariables(System, SharedVariables)));
				CastChecked<IRigVMClientHost>(UE::UAF::UncookedOnly::FUtils::GetEditorData(System))->RecompileVM();

				Actor = EditorActorSubsystem->SpawnActorFromClass(AActor::StaticClass(), FVector::ZeroVector, FRotator::ZeroRotator);
				ASSERT_THAT(IsNotNull(Actor));

				Component = NewObject<UUAFComponent>(Actor);
				ASSERT_THAT(IsNotNull(Component));

				TInstancedStruct<FUAFSystemFactoryAsset> AssetData = TInstancedStruct<FUAFSystemFactoryAsset_System>::Make(System);
				Component->SetAsset(MoveTemp(AssetData));
				Actor->AddInstanceComponent(Component);
				Component->RegisterComponent();

				ASSERT_THAT(IsTrue(Component->GetSystemReference().IsValid()));
			})
			.Then(TEXT("Outputs are readable through their own API and not writable as Inputs"), [this]()
			{
				const FUAFOutputVariableReference Output = FUAFOutputVariableReference::FromName(TEXT("OutputVar"), SharedVariables);
				float Value = 0.0f;
				Component->SystemReference.QueueTask([Output](const FModuleTaskContext& Context)
				{
					Context.SetVariable(FAnimNextVariableReference(Output), 6.0f);
				});
				RunFrame(Component->SystemReference);
				ASSERT_THAT(IsTrue(Component->GetOutputVariable(Output, Value)));
				ASSERT_THAT(IsTrue(Value == 6.0f));
				const FUAFInputVariableReference WrongWrite = FUAFInputVariableReference::FromName(TEXT("OutputVar"), SharedVariables);
				ASSERT_THAT(IsFalse(Component->SetVariable(WrongWrite, 99.0f)));
				ASSERT_THAT(IsFalse(Component->GetOutputVariable(FUAFOutputVariableReference::FromName(TEXT("InputVar"), SharedVariables), Value)));
				ASSERT_THAT(IsFalse(Component->GetOutputVariable(FUAFOutputVariableReference::FromName(TEXT("InternalVar"), SharedVariables), Value)));
				ASSERT_THAT(IsFalse(Component->GetOutputVariable(FUAFOutputVariableReference::FromName(TEXT("LocalVar"), SharedVariables), Value)));
			});
	}

	TEST_METHOD(ModuleTask_OutputIdentityAndPublication)
	{
		TestCommandBuilder.Do(TEXT("Output writes keep provider identity and publish only at end of evaluation"), [this]()
		{
			System = CastChecked<UUAFSystem>(UAFTestsUtilities::CreateFactoryObject(
				NewObject<UUAFSystemFactory>(), UUAFSystem::StaticClass(), TEXT("Sys_OutputTaskIdentity")));
			UAnimNextVariableEntry* Entry = UAFTestsUtilities::AddVariable(System, FAnimNextParamType::GetType<float>(), TEXT("V"), TEXT("1.0"));
			ASSERT_THAT(IsNotNull(Entry));
			IUAFRigVMVariableInterface* Variable = Entry;
			ASSERT_THAT(IsTrue(Variable->SetVariableScope(EUAFVariableScope::Output)));
			CastChecked<IRigVMClientHost>(UE::UAF::UncookedOnly::FUtils::GetEditorData(System))->RecompileVM();

			// This Input provider is deliberately not a static System dependency.
			// An external write registers it lazily, with a name matching the Output.
			SharedVariables = CastChecked<UUAFSharedVariables>(UAFTestsUtilities::CreateFactoryObject(
				NewObject<UUAFSharedVariablesFactory>(), UUAFSharedVariables::StaticClass(), TEXT("SV_OutputTaskInput")));
			AddScopedVariable(TEXT("V"), TEXT("3.0"), EUAFVariableScope::Input);
			const FUAFOutputVariableReference Output = FUAFOutputVariableReference::FromName(TEXT("V"), System);
			const FUAFInputVariableReference Input = FUAFInputVariableReference::FromName(TEXT("V"), SharedVariables);
			UWorld* World = GEditor->GetEditorWorldContext().World();
			ASSERT_THAT(IsNotNull(World));
			FSystemReference SystemRef(FUAFSystemFactoryAsset_System(System), World, EAnimNextModuleInitMethod::None, FUAFInputVariableContext::Create());
			ASSERT_THAT(IsTrue(SystemRef.SetVariable(Input, FAnimNextParamType::GetType<float>(),
				TConstArrayView<uint8>(reinterpret_cast<const uint8*>(&InputDefault), sizeof(float))) == EPropertyBagResult::Success));

			bool bWrote = false;
			bool bLiveRead = false;
			bool bUnpublished = false;
			bool bInputFeedRejected = false;
			SystemRef.QueueTask([&SystemRef, Output, &bInputFeedRejected, &bWrote, &bLiveRead, &bUnpublished](const FModuleTaskContext& Context)
			{
				bInputFeedRejected = !Context.AccessInputVariable<float>(FUAFInputVariableReference(Output),
					[](float& Value)
					{
						Value = 999.0f;
					});
				bWrote = Context.SetVariable(FAnimNextVariableReference(Output), 9.0f);
				float Live = 0.0f;
				bLiveRead = Context.GetModuleInstance()->GetVariable(Output, Live) == EPropertyBagResult::Success && Live == 9.0f;
				bUnpublished = ReadPublishedResult(SystemRef, Output) == EPropertyBagResult::PropertyNotFound;
			});
			SystemRef.RunEvent(FRigUnit_AnimNextPrePhysicsEvent::DefaultEventName, 0.1f);
			if (SystemRef.GetLastUserEventName() != FRigUnit_AnimNextPrePhysicsEvent::DefaultEventName)
			{
				SystemRef.RunEvent(SystemRef.GetLastUserEventName(), 0.1f);
			}
			ASSERT_THAT(IsTrue(bWrote));
			ASSERT_THAT(IsTrue(bInputFeedRejected));
			ASSERT_THAT(IsTrue(bLiveRead));
			ASSERT_THAT(IsTrue(bUnpublished));
			float Published = 0.0f;
			ASSERT_THAT(IsTrue(SystemRef.ReadVariable(Output, FAnimNextParamType::GetType<float>(), [&Published](TConstArrayView<uint8> Data)
			{
				Published = *reinterpret_cast<const float*>(Data.GetData());
			}) == EPropertyBagResult::Success));
			ASSERT_THAT(IsTrue(Published == 9.0f));
			float UnchangedInput = 0.0f;
			SystemRef.ReadVariable(Input, FAnimNextParamType::GetType<float>(), [&UnchangedInput](TConstArrayView<uint8> Data)
			{
				UnchangedInput = *reinterpret_cast<const float*>(Data.GetData());
			});
			ASSERT_THAT(IsTrue(UnchangedInput == InputDefault));
			SystemRef.Reset();
		});
	}

	TEST_METHOD(RigVMSet_WritesLiveOutputAndPublishesWithoutChangingDefaults)
	{
		TestCommandBuilder.Do(TEXT("A RigVM Set node writes Output live storage, not the compiled default"), [this]()
		{
			CreateSystemWritingOutput(TEXT("Sys_OutputRigVM"));
			FSystemReference SystemRef(FUAFSystemFactoryAsset_System(System), GEditor->GetEditorWorldContext().World(),
				EAnimNextModuleInitMethod::None, FUAFInputVariableContext::Create());
			ASSERT_THAT(AreEqual(EPropertyBagResult::PropertyNotFound, ReadPublishedResult(SystemRef, FUAFOutputVariableReference::FromName(TEXT("V"), System))));
			RunFrame(SystemRef);
			ASSERT_THAT(IsTrue(9.0f == ReadPublishedFloat(SystemRef, FUAFOutputVariableReference::FromName(TEXT("V"), System))));
			ASSERT_THAT(IsTrue(1.0f == System->GetOutputVariableDefaults().GetValueFloat(TEXT("V")).GetValue()));
			SystemRef.Reset();
		});
	}

	// A Set node on a referenced provider's Output must bind that provider's live storage. A
	// shifted external layout would write a neighbouring variable instead.
	TEST_METHOD(RigVMSet_WritesReferencedProviderOutput)
	{
		TestCommandBuilder.Do(TEXT("A Set node on a provider's Output writes only that Output"), [this]()
		{
			SharedVariables = CastChecked<UUAFSharedVariables>(UAFTestsUtilities::CreateFactoryObject(
				NewObject<UUAFSharedVariablesFactory>(), UUAFSharedVariables::StaticClass(), TEXT("SV_ProviderOutputSet")));
			AddScopedVariable(TEXT("ProviderInternal"), TEXT("2.0"), EUAFVariableScope::Internal);
			AddScopedVariable(TEXT("ProviderOutput"), TEXT("3.0"), EUAFVariableScope::Output);
			AddScopedVariable(TEXT("ProviderInput"), TEXT("4.0"), EUAFVariableScope::Input);
			CastChecked<IRigVMClientHost>(UE::UAF::UncookedOnly::FUtils::GetEditorData(SharedVariables))->RecompileVM();

			System = CastChecked<UUAFSystem>(UAFTestsUtilities::CreateFactoryObject(
				NewObject<UUAFSystemFactory>(), UUAFSystem::StaticClass(), TEXT("Sys_ProviderOutputSet")));
			AddSystemVariable(TEXT("OwnOutput"), FAnimNextParamType::GetType<float>(), TEXT("1.0"), EUAFVariableScope::Output);
			ASSERT_THAT(IsNotNull(UAFTestsUtilities::AddSharedVariables(System, SharedVariables)));

			IRigVMClientHost* Host = CastChecked<IRigVMClientHost>(UE::UAF::UncookedOnly::FUtils::GetEditorData(System));
			URigVMController* Controller = Host->GetControllerByName(TEXT("RigVMGraph"));
			ASSERT_THAT(IsNotNull(Controller));
			UEdGraph* EdGraph = Cast<UEdGraph>(Host->GetEditorObjectForRigVMGraph(Controller->GetGraph()));
			ASSERT_THAT(IsNotNull(EdGraph));
			TArray<UEdGraphPin*> FromPins;
			const URigVMEdGraphNode* SetEdNode = Cast<URigVMEdGraphNode>(UAFTestsUtilities::AddVariableNode(EdGraph, SharedVariables, TEXT("ProviderOutput"),
				FAnimNextParamType::GetType<float>(), FAnimNextSchemaAction_Variable::EVariableAccessorChoice::Set, FromPins, FVector2f::ZeroVector));
			ASSERT_THAT(IsNotNull(SetEdNode));
			URigVMNode* SetNode = SetEdNode->GetModelNode();
			ASSERT_THAT(IsNotNull(SetNode));
			const URigVMPin* SetValuePin = SetNode->FindPin(TEXT("Value"));
			ASSERT_THAT(IsNotNull(SetValuePin));
			ASSERT_THAT(IsTrue(Controller->SetPinDefaultValue(SetValuePin->GetPinPath(), TEXT("9.0"), true)));
			LinkToPrePhysics(Controller, SetNode);
			Host->RecompileVM();
			ASSERT_THAT(AreEqual(EAnimNextRigVMAssetState::CompiledWithSuccess, UUAFRigVMAssetLibrary::GetCompilationState(System)));

			FSystemReference SystemRef(FUAFSystemFactoryAsset_System(System), GEditor->GetEditorWorldContext().World(),
				EAnimNextModuleInitMethod::None, FUAFInputVariableContext::Create());
			RunFrame(SystemRef);
			ASSERT_THAT(IsTrue(9.0f == ReadPublishedFloat(SystemRef, FUAFOutputVariableReference::FromName(TEXT("ProviderOutput"), SharedVariables))));
			ASSERT_THAT(IsTrue(1.0f == ReadPublishedFloat(SystemRef, FUAFOutputVariableReference::FromName(TEXT("OwnOutput"), System))));

			float Internal = -1.0f;
			ASSERT_THAT(AreEqual(EPropertyBagResult::Success, SystemRef.DebugReadInternalVariable(FAnimNextVariableReference::FromName(TEXT("ProviderInternal"), SharedVariables),
				FAnimNextParamType::GetType<float>(), [&Internal](TConstArrayView<uint8> Data)
				{
					Internal = *reinterpret_cast<const float*>(Data.GetData());
				})));
			ASSERT_THAT(IsTrue(2.0f == Internal));

			float Input = -1.0f;
			ASSERT_THAT(AreEqual(EPropertyBagResult::Success, SystemRef.ReadVariable(FUAFInputVariableReference::FromName(TEXT("ProviderInput"), SharedVariables),
				FAnimNextParamType::GetType<float>(), [&Input](TConstArrayView<uint8> Data)
				{
					Input = *reinterpret_cast<const float*>(Data.GetData());
				})));
			ASSERT_THAT(IsTrue(4.0f == Input));
			SystemRef.Reset();
		});
	}

	// The Blueprint Get Output Variable node compiles and its thunk reads the published snapshot.
	// Success is false while the component has no published System.
	TEST_METHOD(BlueprintNode_ReadsPublishedOutput)
	{
		TestCommandBuilder
			.Do(TEXT("Author a System whose event writes Output V"), [this]()
			{
				CreateSystemWritingOutput(TEXT("Sys_BlueprintOutput"));
			})
			.Then(TEXT("Compile a component Blueprint function that returns V"), [this]()
			{
				Blueprint = FKismetEditorUtilities::CreateBlueprint(UUAFComponent::StaticClass(), GetTransientPackage(),
					MakeUniqueObjectName(GetTransientPackage(), UBlueprint::StaticClass(), TEXT("BP_OutputReader")),
					BPTYPE_Normal, UBlueprint::StaticClass(), UBlueprintGeneratedClass::StaticClass());
				ASSERT_THAT(IsNotNull(Blueprint));
				UEdGraph* Function = FBlueprintEditorUtils::CreateNewGraph(Blueprint, TEXT("ReadOutput"), UEdGraph::StaticClass(), UEdGraphSchema_K2::StaticClass());
				FBlueprintEditorUtils::AddFunctionGraph<UClass>(Blueprint, Function, true, nullptr);
				TArray<UK2Node_FunctionEntry*> Entries;
				Function->GetNodesOfClass(Entries);
				ASSERT_THAT(AreEqual(1, Entries.Num()));
				UK2Node_FunctionResult* Result = FBlueprintEditorUtils::FindOrCreateFunctionResultNode(Entries[0]);
				ASSERT_THAT(IsNotNull(Result));

				FGraphNodeCreator<UK2Node_UAFComponentGetOutputVariable> NodeCreator(*Function);
				UK2Node_UAFComponentGetOutputVariable* Get = NodeCreator.CreateNode(false);
				NodeCreator.Finalize();
				UEdGraphPin* VariablePin = Get->FindPin(TEXT("Variable"));
				ASSERT_THAT(IsNotNull(VariablePin));
				const FAnimNextVariableReference Reference = FAnimNextVariableReference::FromName(TEXT("V"), System);
				FAnimNextVariableReference::StaticStruct()->ExportText(VariablePin->DefaultValue, &Reference, nullptr, nullptr, PPF_None, nullptr);
				static_cast<UEdGraphNode*>(Get)->PinDefaultValueChanged(VariablePin);
				UEdGraphPin* ValuePin = Get->FindPin(TEXT("Value"));
				ASSERT_THAT(IsNotNull(ValuePin));
				ASSERT_THAT(IsNotNull(Result->CreateUserDefinedPin(TEXT("Result"), ValuePin->PinType, EGPD_Input)));
				UEdGraphPin* SuccessPin = Get->FindPin(UEdGraphSchema_K2::PN_ReturnValue);
				ASSERT_THAT(IsNotNull(SuccessPin));
				ASSERT_THAT(IsTrue(SuccessPin->PinType.PinCategory == UEdGraphSchema_K2::PC_Boolean));
				ASSERT_THAT(IsNotNull(Result->CreateUserDefinedPin(TEXT("Success"), SuccessPin->PinType, EGPD_Input)));

				const UEdGraphSchema_K2* Schema = GetDefault<UEdGraphSchema_K2>();
				ASSERT_THAT(IsTrue(Schema->TryCreateConnection(Entries[0]->FindPin(UEdGraphSchema_K2::PN_Then), Get->GetExecPin())));
				ASSERT_THAT(IsTrue(Schema->TryCreateConnection(Get->GetThenPin(), Result->GetExecPin())));
				ASSERT_THAT(IsTrue(Schema->TryCreateConnection(ValuePin, Result->FindPin(TEXT("Result")))));
				ASSERT_THAT(IsTrue(Schema->TryCreateConnection(SuccessPin, Result->FindPin(TEXT("Success")))));

				FCompilerResultsLog Log;
				FKismetEditorUtilities::CompileBlueprint(Blueprint, EBlueprintCompileOptions::None, &Log);
				ASSERT_THAT(AreEqual(0, Log.NumErrors));
				ASSERT_THAT(IsTrue(Blueprint->Status == EBlueprintStatus::BS_UpToDate));
			})
			.Then(TEXT("Calling the function on a live component reports success only after publication"), [this]()
			{
				Actor = EditorActorSubsystem->SpawnActorFromClass(AActor::StaticClass(), FVector::ZeroVector, FRotator::ZeroRotator);
				ASSERT_THAT(IsNotNull(Actor));
				Component = NewObject<UUAFComponent>(Actor, Blueprint->GeneratedClass);
				ASSERT_THAT(IsNotNull(Component));
				TInstancedStruct<FUAFSystemFactoryAsset> AssetData = TInstancedStruct<FUAFSystemFactoryAsset_System>::Make(System);
				Component->SetAsset(MoveTemp(AssetData));

				UFunction* Function = Component->FindFunction(TEXT("ReadOutput"));
				ASSERT_THAT(IsNotNull(Function));
				const FNumericProperty* ResultProperty = CastField<FNumericProperty>(Function->FindPropertyByName(TEXT("Result")));
				ASSERT_THAT(IsNotNull(ResultProperty));
				const FBoolProperty* SuccessProperty = CastField<FBoolProperty>(Function->FindPropertyByName(TEXT("Success")));
				ASSERT_THAT(IsNotNull(SuccessProperty));
				TArray<uint8> Parameters;
				Parameters.SetNumZeroed(Function->ParmsSize);
				SuccessProperty->SetPropertyValue_InContainer(Parameters.GetData(), true);
				Component->ProcessEvent(Function, Parameters.GetData());
				ASSERT_THAT(IsFalse(SuccessProperty->GetPropertyValue_InContainer(Parameters.GetData())));

				Actor->AddInstanceComponent(Component);
				Component->RegisterComponent();
				ASSERT_THAT(IsTrue(Component->GetSystemReference().IsValid()));
				RunFrame(Component->SystemReference);
				FMemory::Memzero(Parameters.GetData(), Parameters.Num());
				Component->ProcessEvent(Function, Parameters.GetData());
				ASSERT_THAT(IsTrue(SuccessProperty->GetPropertyValue_InContainer(Parameters.GetData())));
				ASSERT_THAT(IsTrue(9.0 == ResultProperty->GetFloatingPointPropertyValue(ResultProperty->ContainerPtrToValuePtr<void>(Parameters.GetData()))));
			});
	}
};

} // namespace UE::UAF::Tests

#endif
#endif
