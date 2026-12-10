// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#if WITH_DEV_AUTOMATION_TESTS
#if WITH_EDITOR

#include "UAFTestsUtilities.h"
#include "CQTest.h"
#include "AssetRegistry/AssetRegistryModule.h"
#include "Editor.h"
#include "Animation/AnimSequence.h"
#include "AnimNextTest.h"
#include "AnimNextRigVMAssetEditorData.h"
#include "UncookedOnlyUtils.h"
#include "AnimNextControllerBase.h"
#include "AnimNextSharedVariableNode.h"
#include "BindingPropertyUtils.h"
#include "BindableValue/UAFOutputPropertyBinding.h"
#include "BindableValue/UAFPropertyBinding.h"
#include "Component/AnimNextComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "GameFramework/Actor.h"
#include "Module/AnimNextModuleFactory.h"
#include "Module/ModuleTaskContext.h"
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
#include "RigVMHost.h"
#include "StructUtils/InstancedStruct.h"
#include "UAFTestBlueprintLibrary.h"
#include "Subsystems/EditorActorSubsystem.h"
#include "Entries/AnimNextSharedVariablesEntry.h"
#include "Entries/AnimNextVariableEntry.h"
#include "Variables/AnimNextSharedVariables.h"
#include "Variables/AnimNextSharedVariablesFactory.h"
#include "Variables/AnimNextUniversalObjectLocatorBindingData.h"
#include "Variables/IAnimNextRigVMVariableInterface.h"
#include "Variables/AnimNextSoftVariableReference.h"
#include "Variables/UAFInputVariableReference.h"
#include "Variables/UAFVariableScope.h"
#include "Variables/VariablePickerArgs.h"
#include "Variables/VariablePickerContainers.h"
#include "EdGraph/RigVMEdGraphNode.h"
#include "Module/AnimNextModuleInitMethod.h"
#include "Module/AnimNextModuleInstance.h"
#include "NativeInputVariableTestTypes.h"
#include "SharedVariablesComponentTestTypes.h"
#include "RigVMModel/RigVMPin.h"
#include "RigVMModel/Nodes/RigVMUnitNode.h"

namespace UE::UAF::Tests
{

// Verifies the external UUAFComponent variable API against a live system: the boundary
// only reaches Input-scope variables. Internal and Local (private) variables must be
// unreachable from outside UAF even though they exist on the same provider asset.
TEST_CLASS(FUAFComponentVariableAccessTests, "Animation.UAF.System")
{
	UUAFSharedVariables* SharedVariables = nullptr;
	UUAFSharedVariables* MoveTargetAsset = nullptr;
	UUAFSystem* System = nullptr;
	AActor* Actor = nullptr;
	UUAFComponent* Component = nullptr;
	UEditorActorSubsystem* EditorActorSubsystem = nullptr;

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
		if (System)
		{
			ObjectTools::DeleteSingleObject(System);
			System = nullptr;
		}
		// Extra assets can reference SharedVariables, and a referenced asset is not deleted
		for (UObject* ExtraTestAsset : ExtraTestAssets)
		{
			ObjectTools::DeleteSingleObject(ExtraTestAsset);
		}
		ExtraTestAssets.Reset();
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

	TEST_METHOD(ExternalApi_ReachesInputScopeOnly)
	{
		TestCommandBuilder
			.Do(TEXT("Author a provider with one variable per scope"), [&]()
			{
				UObject* SharedObject = UAFTestsUtilities::CreateFactoryObject(NewObject<UUAFSharedVariablesFactory>(), UUAFSharedVariables::StaticClass(), TEXT("NewSharedVariables"));
				SharedVariables = CastChecked<UUAFSharedVariables>(SharedObject);

				AddScopedVariable(TEXT("InputVar"), TEXT("1.0"), EUAFVariableScope::Input);
				AddScopedVariable(TEXT("InternalVar"), TEXT("2.0"), EUAFVariableScope::Internal);
				AddScopedVariable(TEXT("LocalVar"), TEXT("3.0"), EUAFVariableScope::Local);

				IRigVMClientHost* ClientHost = Cast<IRigVMClientHost>(UE::UAF::UncookedOnly::FUtils::GetEditorData(SharedVariables));
				ASSERT_THAT(IsNotNull(ClientHost));
				ClientHost->RecompileVM();

				// The compile must place Input variables in the Input bag and the rest in the Internal bag
				ASSERT_THAT(IsTrue(SharedVariables->GetInputVariableDefaults().FindPropertyDescByName(TEXT("InputVar")) != nullptr));
				ASSERT_THAT(IsTrue(SharedVariables->GetInternalVariableDefaults().FindPropertyDescByName(TEXT("InternalVar")) != nullptr));
				ASSERT_THAT(IsTrue(SharedVariables->GetInternalVariableDefaults().FindPropertyDescByName(TEXT("LocalVar")) != nullptr));
				ASSERT_THAT(IsTrue(SharedVariables->GetInputVariableDefaults().FindPropertyDescByName(TEXT("InternalVar")) == nullptr));
			})
			.Then(TEXT("Create a system and run it on a spawned component"), [&]()
			{
				UObject* SystemObject = UAFTestsUtilities::CreateFactoryObject(NewObject<UUAFSystemFactory>(), UUAFSystem::StaticClass(), TEXT("NewUAFSystem"));
				System = CastChecked<UUAFSystem>(SystemObject);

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
			.Then(TEXT("Input variables round-trip through the external API"), [&]()
			{
				const FUAFInputVariableReference InputRef = FUAFInputVariableReference::FromName(TEXT("InputVar"), SharedVariables);

				// Read the compiled default back first
				float Value = 0.0f;
				ASSERT_THAT(IsTrue(Component->GetVariable(InputRef, Value)));
				ASSERT_THAT(IsTrue(Value == InputDefault));

				// Then write and read back the new value (visible without a flush)
				ASSERT_THAT(IsTrue(Component->SetVariable(InputRef, 42.0f)));
				Value = 0.0f;
				ASSERT_THAT(IsTrue(Component->GetVariable(InputRef, Value)));
				ASSERT_THAT(IsTrue(Value == 42.0f));
			})
			.Then(TEXT("Internal variables are not reachable from outside UAF"), [&]()
			{
				const FUAFInputVariableReference InternalRef = FUAFInputVariableReference::FromName(TEXT("InternalVar"), SharedVariables);

				float Value = 0.0f;
				ASSERT_THAT(IsFalse(Component->GetVariable(InternalRef, Value)));
				ASSERT_THAT(IsFalse(Component->SetVariable(InternalRef, 99.0f)));
			})
			.Then(TEXT("Local (private) variables are not reachable from outside UAF"), [&]()
			{
				const FUAFInputVariableReference LocalRef = FUAFInputVariableReference::FromName(TEXT("LocalVar"), SharedVariables);

				float Value = 0.0f;
				ASSERT_THAT(IsFalse(Component->GetVariable(LocalRef, Value)));
				ASSERT_THAT(IsFalse(Component->SetVariable(LocalRef, 99.0f)));
			});
	}

	// Flips a System-owned variable's scope by name and recompiles - mirrors the outliner path
	// (IUAFRigVMVariableInterface::SetVariableScope).
	void SetSystemVariableScope(const FName& InName, EUAFVariableScope InScope)
	{
		UUAFRigVMAssetEntry* Entry = UAFTestsUtilities::FindEntryByName(System, InName);
		ASSERT_THAT(IsNotNull(Entry));
		IUAFRigVMVariableInterface* VariableInterface = Cast<IUAFRigVMVariableInterface>(Entry);
		ASSERT_THAT(IsNotNull(VariableInterface));
		ASSERT_THAT(IsTrue(VariableInterface->SetVariableScope(InScope)));

		IRigVMClientHost* ClientHost = Cast<IRigVMClientHost>(UE::UAF::UncookedOnly::FUtils::GetEditorData(System));
		ASSERT_THAT(IsNotNull(ClientHost));
		ClientHost->RecompileVM();
	}

	// Flipping a variable that a graph Get node reads to Input and back must recompile and
	// bind the VM without crashing. Reaching the end of the test without a crash is the
	// assertion; the name-checked bind then also fails loud rather than binding mismatched memory.
	TEST_METHOD(ScopeFlip_WithGetNode_RecompilesAndBindsWithoutCrash)
	{
		TestCommandBuilder
			.Do(TEXT("Create a system with a variable read by a graph Get node"), [&]()
			{
				UObject* SystemObject = UAFTestsUtilities::CreateFactoryObject(NewObject<UUAFSystemFactory>(), UUAFSystem::StaticClass(), TEXT("NewUAFSystem"));
				System = CastChecked<UUAFSystem>(SystemObject);

				UAnimNextVariableEntry* Entry = UAFTestsUtilities::AddVariable(System, FAnimNextParamType::GetType<float>(), TEXT("V"), TEXT("1.0"));
				ASSERT_THAT(IsNotNull(Entry));

				IRigVMClientHost* ClientHost = Cast<IRigVMClientHost>(UE::UAF::UncookedOnly::FUtils::GetEditorData(System));
				ASSERT_THAT(IsNotNull(ClientHost));
				URigVMController* Controller = ClientHost->GetControllerByName(TEXT("RigVMGraph"));
				ASSERT_THAT(IsNotNull(Controller));
				URigVMGraph* Graph = Controller->GetGraph();
				ASSERT_THAT(IsNotNull(Graph));

				URigVMVariableNode* GetNode = UAFTestsUtilities::AddVariableGetterNode(System, Graph, TEXT("V"), TEXT("float"));
				ASSERT_THAT(IsNotNull(GetNode));

				ClientHost->RecompileVM();
			})
			.Then(TEXT("Flip the read variable Internal -> Input -> Internal -> Input (recompiles each time, no crash)"), [&]()
			{
				SetSystemVariableScope(TEXT("V"), EUAFVariableScope::Input);
				ASSERT_THAT(IsTrue(System->GetInputVariableDefaults().FindPropertyDescByName(TEXT("V")) != nullptr));

				SetSystemVariableScope(TEXT("V"), EUAFVariableScope::Internal);
				ASSERT_THAT(IsTrue(System->GetInternalVariableDefaults().FindPropertyDescByName(TEXT("V")) != nullptr));

				// Leave it Input for the bind check below.
				SetSystemVariableScope(TEXT("V"), EUAFVariableScope::Input);
			})
			.Then(TEXT("Binding the system on a component initializes (name-checked bind) without crashing"), [&]()
			{
				Actor = EditorActorSubsystem->SpawnActorFromClass(AActor::StaticClass(), FVector::ZeroVector, FRotator::ZeroRotator);
				ASSERT_THAT(IsNotNull(Actor));

				Component = NewObject<UUAFComponent>(Actor);
				ASSERT_THAT(IsNotNull(Component));

				TInstancedStruct<FUAFSystemFactoryAsset> AssetData = TInstancedStruct<FUAFSystemFactoryAsset_System>::Make(System);
				Component->SetAsset(MoveTemp(AssetData));
				Actor->AddInstanceComponent(Component);
				Component->RegisterComponent();

				ASSERT_THAT(IsTrue(Component->GetSystemReference().IsValid()));
			});
	}

	// Writing an Input variable from a graph Set node is forbidden. The compile must fail on
	// both channels: the results window and the asset's CompilationState. CompilationState
	// drives the compile-button status; an error that only reaches the log shows a green tick
	// over broken content.
	TEST_METHOD(SetNodeOnInputVariable_FailsCompileState)
	{
		TestCommandBuilder
			.Do(TEXT("Create a system with a graph Set node writing a variable"), [&]()
			{
				UObject* SystemObject = UAFTestsUtilities::CreateFactoryObject(NewObject<UUAFSystemFactory>(), UUAFSystem::StaticClass(), TEXT("NewUAFSystem"));
				System = CastChecked<UUAFSystem>(SystemObject);

				UAnimNextVariableEntry* Entry = UAFTestsUtilities::AddVariable(System, FAnimNextParamType::GetType<float>(), TEXT("V"), TEXT("1.0"));
				ASSERT_THAT(IsNotNull(Entry));

				IRigVMClientHost* ClientHost = Cast<IRigVMClientHost>(UE::UAF::UncookedOnly::FUtils::GetEditorData(System));
				ASSERT_THAT(IsNotNull(ClientHost));
				URigVMController* Controller = ClientHost->GetControllerByName(TEXT("RigVMGraph"));
				ASSERT_THAT(IsNotNull(Controller));

				URigVMVariableNode* SetNode = Controller->AddVariableNode(TEXT("V"), TEXT("float"), /*InCPPTypeObject*/ nullptr, /*bIsGetter*/ false, FString(), FVector2D::ZeroVector, FString(), /*bSetupUndoRedo*/ true);
				ASSERT_THAT(IsNotNull(SetNode));
			})
			.Then(TEXT("Writing an Internal variable compiles clean (green tick)"), [&]()
			{
				SetSystemVariableScope(TEXT("V"), EUAFVariableScope::Internal);
				ASSERT_THAT(AreEqual(EAnimNextRigVMAssetState::CompiledWithSuccess, UUAFRigVMAssetLibrary::GetCompilationState(System)));
			})
			.Then(TEXT("Flipping the written variable to Input makes the Set forbidden: compile fails"), [&]()
			{
				// Occurrences=0 means "expected at least once". A scope flip drives several recompiles, so
				// the exact count is not pinned.
				TestRunner->AddExpectedError(TEXT("which has Input scope"), EAutomationExpectedErrorFlags::Contains, 0);

				SetSystemVariableScope(TEXT("V"), EUAFVariableScope::Input);
				ASSERT_THAT(AreEqual(EAnimNextRigVMAssetState::CompiledWithErrors, UUAFRigVMAssetLibrary::GetCompilationState(System)));
			});
	}

	// Component input pose bindings queue module tasks that mutate an Input-scope
	// FUAFValueBundle in place. Both mutable-access and set paths must reach the Input
	// storage; a task that cannot update its bundle silently breaks every pose binding.
	TEST_METHOD(InputBinding_TaskCanWriteInputValueBundle)
	{
		TestCommandBuilder
			.Do(TEXT("Author a provider with an Input-scope value bundle variable"), [&]()
			{
				UObject* SharedObject = UAFTestsUtilities::CreateFactoryObject(NewObject<UUAFSharedVariablesFactory>(), UUAFSharedVariables::StaticClass(), TEXT("SV_InputBundle"));
				SharedVariables = CastChecked<UUAFSharedVariables>(SharedObject);

				UAnimNextVariableEntry* Entry = UAFTestsUtilities::AddVariable(SharedVariables, FAnimNextParamType::GetType<FUAFValueBundle>(), TEXT("Pose"), FString());
				ASSERT_THAT(IsNotNull(Entry));
				IUAFRigVMVariableInterface* VariableInterface = Entry;
				ASSERT_THAT(IsTrue(VariableInterface->SetVariableScope(EUAFVariableScope::Input)));

				IRigVMClientHost* ClientHost = Cast<IRigVMClientHost>(UE::UAF::UncookedOnly::FUtils::GetEditorData(SharedVariables));
				ASSERT_THAT(IsNotNull(ClientHost));
				ClientHost->RecompileVM();
				ASSERT_THAT(IsTrue(SharedVariables->GetInputVariableDefaults().FindPropertyDescByName(TEXT("Pose")) != nullptr));
			})
			.Then(TEXT("A queued module task can mutate the Input bundle in place"), [&]()
			{
				UObject* SystemObject = UAFTestsUtilities::CreateFactoryObject(NewObject<UUAFSystemFactory>(), UUAFSystem::StaticClass(), TEXT("Sys_InputBundle"));
				System = CastChecked<UUAFSystem>(SystemObject);

				UWorld* World = GEditor->GetEditorWorldContext().World();
				ASSERT_THAT(IsNotNull(World));

				FSystemReference SystemRef(FUAFSystemFactoryAsset_System(System), World, EAnimNextModuleInitMethod::None, FUAFInputVariableContext::Create());
				ASSERT_THAT(IsTrue(SystemRef.IsValid()));

				const FUAFInputVariableReference PoseRef = FUAFInputVariableReference::FromName(TEXT("Pose"), SharedVariables);

				// The same task shape the component's pose bindings queue; injection requests use the set
				// path. Both must reach Input storage from a module task.
				bool bTaskRan = false;
				bool bAccessSucceeded = false;
				bool bSetSucceeded = false;
				SystemRef.QueueTask([&bTaskRan, &bAccessSucceeded, &bSetSucceeded, PoseRef, &SystemRef](const FModuleTaskContext& InContext)
				{
					bTaskRan = true;

					FUAFValueBundle SetBundle;
					bSetSucceeded = InContext.SetVariable(FAnimNextVariableReference(PoseRef), SetBundle);

					bAccessSucceeded = InContext.AccessVariable<FUAFValueBundle>(FAnimNextVariableReference(PoseRef), [&SystemRef](FUAFValueBundle& InValueBundle)
					{
						InValueBundle.SetAsSystemOutput(FUAFWeakSystemReference(SystemRef));
					});
				});
				SystemRef.RunEvent(FRigUnit_AnimNextPrePhysicsEvent::DefaultEventName, 0.1f);

				ASSERT_THAT(IsTrue(bTaskRan));
				ASSERT_THAT(IsTrue(bAccessSucceeded));
				ASSERT_THAT(IsTrue(bSetSucceeded));

				// The write must be observable through the external read path
				bool bIsRefPose = true;
				const EPropertyBagResult ReadResult = SystemRef.ReadVariable(PoseRef, FAnimNextParamType::GetType<FUAFValueBundle>(), [&bIsRefPose](TConstArrayView<uint8> InData)
				{
					FUAFValueBundle Bundle;
					FUAFValueBundle::StaticStruct()->CopyScriptStruct(&Bundle, InData.GetData());
					bIsRefPose = Bundle.IsRefPose();
				});
				ASSERT_THAT(AreEqual(EPropertyBagResult::Success, ReadResult));
				ASSERT_THAT(IsFalse(bIsRefPose));

				SystemRef.Reset();
			});
	}

	// Input-scope reads must convert between compatible types like container reads do
	// (choosers read float variables as double). Name-only references must resolve to Input
	// variables through the registered providers.
	TEST_METHOD(InputRead_ConvertsTypesAndResolvesNameOnly)
	{
		TestCommandBuilder
			.Do(TEXT("Author a referenced provider with an Input float variable"), [&]()
			{
				UObject* SharedObject = UAFTestsUtilities::CreateFactoryObject(NewObject<UUAFSharedVariablesFactory>(), UUAFSharedVariables::StaticClass(), TEXT("SV_ConvertRead"));
				SharedVariables = CastChecked<UUAFSharedVariables>(SharedObject);
				AddScopedVariable(TEXT("F"), TEXT("1.5"), EUAFVariableScope::Input);

				IRigVMClientHost* ClientHost = Cast<IRigVMClientHost>(UE::UAF::UncookedOnly::FUtils::GetEditorData(SharedVariables));
				ASSERT_THAT(IsNotNull(ClientHost));
				ClientHost->RecompileVM();

				UObject* SystemObject = UAFTestsUtilities::CreateFactoryObject(NewObject<UUAFSystemFactory>(), UUAFSystem::StaticClass(), TEXT("Sys_ConvertRead"));
				System = CastChecked<UUAFSystem>(SystemObject);
				UUAFRigVMAssetEditorData* SystemEditorData = UE::UAF::UncookedOnly::FUtils::GetEditorData<UUAFRigVMAssetEditorData>(System);
				ASSERT_THAT(IsNotNull(SystemEditorData));
				ASSERT_THAT(IsNotNull(SystemEditorData->AddSharedVariables(SharedVariables)));
			})
			.Then(TEXT("External and in-module reads convert; name-only references resolve"), [&]()
			{
				UWorld* World = GEditor->GetEditorWorldContext().World();
				ASSERT_THAT(IsNotNull(World));

				FSystemReference SystemRef(FUAFSystemFactoryAsset_System(System), World, EAnimNextModuleInitMethod::None, FUAFInputVariableContext::Create());
				ASSERT_THAT(IsTrue(SystemRef.IsValid()));

				const FUAFInputVariableReference QualifiedRef = FUAFInputVariableReference::FromName(TEXT("F"), SharedVariables);

				// External converting read (float variable read as double)
				double ExternalValue = 0.0;
				const EPropertyBagResult ExternalResult = SystemRef.ReadVariable(QualifiedRef, FAnimNextParamType::GetType<double>(), [&ExternalValue](TConstArrayView<uint8> InData)
				{
					ExternalValue = *reinterpret_cast<const double*>(InData.GetData());
				});
				ASSERT_THAT(AreEqual(EPropertyBagResult::Success, ExternalResult));
				ASSERT_THAT(IsTrue(ExternalValue == 1.5));

				// In-module reads: converting typed read and legacy name-only resolution
				bool bConvertedRead = false;
				bool bNameOnlyRead = false;
				SystemRef.QueueTask([&bConvertedRead, &bNameOnlyRead, QualifiedRef](const FModuleTaskContext& InContext)
				{
					double ConvertedValue = 0.0;
					bConvertedRead = InContext.GetAssetInstance().GetVariable(FAnimNextVariableReference(QualifiedRef), ConvertedValue) == EPropertyBagResult::Success && ConvertedValue == 1.5;

					PRAGMA_DISABLE_DEPRECATION_WARNINGS
					const FAnimNextVariableReference NameOnlyRef(FName(TEXT("F")));
					PRAGMA_ENABLE_DEPRECATION_WARNINGS
					float NameOnlyValue = 0.0f;
					bNameOnlyRead = InContext.GetAssetInstance().GetVariable(NameOnlyRef, NameOnlyValue) == EPropertyBagResult::Success && NameOnlyValue == 1.5f;
				});
				SystemRef.RunEvent(FRigUnit_AnimNextPrePhysicsEvent::DefaultEventName, 0.1f);

				ASSERT_THAT(IsTrue(bConvertedRead));
				ASSERT_THAT(IsTrue(bNameOnlyRead));

				SystemRef.Reset();
			});
	}

	// A loaded soft pointer written from outside lands in a hard object Input variable.
	TEST_METHOD(InputWrite_ConvertsSoftObjectToObject)
	{
		TestCommandBuilder
			.Do(TEXT("Author a provider with an Input anim sequence variable"), [&]()
			{
				SharedVariables = CastChecked<UUAFSharedVariables>(UAFTestsUtilities::CreateFactoryObject(NewObject<UUAFSharedVariablesFactory>(), UUAFSharedVariables::StaticClass(), TEXT("SV_SoftWrite")));
				UAnimNextVariableEntry* Entry = UAFTestsUtilities::AddVariable(SharedVariables, FAnimNextParamType::GetType<TObjectPtr<UAnimSequence>>(), TEXT("Anim"), FString());
				ASSERT_THAT(IsNotNull(Entry));
				IUAFRigVMVariableInterface* VariableInterface = Entry;
				ASSERT_THAT(IsTrue(VariableInterface->SetVariableScope(EUAFVariableScope::Input)));

				IRigVMClientHost* ClientHost = Cast<IRigVMClientHost>(UE::UAF::UncookedOnly::FUtils::GetEditorData(SharedVariables));
				ASSERT_THAT(IsNotNull(ClientHost));
				ClientHost->RecompileVM();

				System = CastChecked<UUAFSystem>(UAFTestsUtilities::CreateFactoryObject(NewObject<UUAFSystemFactory>(), UUAFSystem::StaticClass(), TEXT("Sys_SoftWrite")));
				UUAFRigVMAssetEditorData* SystemEditorData = UE::UAF::UncookedOnly::FUtils::GetEditorData<UUAFRigVMAssetEditorData>(System);
				ASSERT_THAT(IsNotNull(SystemEditorData));
				ASSERT_THAT(IsNotNull(SystemEditorData->AddSharedVariables(SharedVariables)));
			})
			.Then(TEXT("Spawn a component running the system"), [&]()
			{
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
			.Then(TEXT("A soft pointer write reads back as the hard pointer"), [&]()
			{
				UAnimSequence* Sequence = NewObject<UAnimSequence>(GetTransientPackage(), MakeUniqueObjectName(GetTransientPackage(), UAnimSequence::StaticClass(), TEXT("SoftWriteSequence")));
				const TSoftObjectPtr<UAnimSequence> SoftSequence(Sequence);
				const FUAFInputVariableReference AnimRef = FUAFInputVariableReference::FromName("Anim", SharedVariables);

				ASSERT_THAT(IsTrue(Component->SetVariable(AnimRef, SoftSequence)));

				TObjectPtr<UAnimSequence> ReadBack = nullptr;
				ASSERT_THAT(IsTrue(Component->GetVariable(AnimRef, ReadBack)));
				ASSERT_THAT(IsTrue(ReadBack == Sequence));

				// A soft pointer of an unrelated class is rejected and the value stands
				const TSoftObjectPtr<UUAFSystem> WrongClass(System);
				ASSERT_THAT(IsFalse(Component->SetVariable(AnimRef, WrongClass)));
				ReadBack = nullptr;
				ASSERT_THAT(IsTrue(Component->GetVariable(AnimRef, ReadBack)));
				ASSERT_THAT(IsTrue(ReadBack == Sequence));
			});
	}

	// Pose input bindings feed Input-scope bundles only, including through a name-only reference.
	// A bundle left Internal is neither bound nor written.
	TEST_METHOD(SetInputBinding_FeedsOnlyInputScopeBundles)
	{
		TestCommandBuilder
			.Do(TEXT("Author Input and Internal value bundle variables"), [&]()
			{
				SharedVariables = CastChecked<UUAFSharedVariables>(UAFTestsUtilities::CreateFactoryObject(NewObject<UUAFSharedVariablesFactory>(), UUAFSharedVariables::StaticClass(), TEXT("SV_PoseInputScopes")));
				for (const TPair<const TCHAR*, EUAFVariableScope>& Variable : { TPair<const TCHAR*, EUAFVariableScope>(TEXT("InputPose"), EUAFVariableScope::Input), TPair<const TCHAR*, EUAFVariableScope>(TEXT("NameOnlyPose"), EUAFVariableScope::Input), TPair<const TCHAR*, EUAFVariableScope>(TEXT("InternalPose"), EUAFVariableScope::Internal) })
				{
					UAnimNextVariableEntry* Entry = UAFTestsUtilities::AddVariable(SharedVariables, FAnimNextParamType::GetType<FUAFValueBundle>(), Variable.Key, FString());
					ASSERT_THAT(IsNotNull(Entry));
					IUAFRigVMVariableInterface* VariableInterface = Entry;
					ASSERT_THAT(IsTrue(VariableInterface->SetVariableScope(Variable.Value)));
				}
				CastChecked<IRigVMClientHost>(UE::UAF::UncookedOnly::FUtils::GetEditorData(SharedVariables))->RecompileVM();

				System = CastChecked<UUAFSystem>(UAFTestsUtilities::CreateFactoryObject(NewObject<UUAFSystemFactory>(), UUAFSystem::StaticClass(), TEXT("Sys_PoseInputScopes")));
				ASSERT_THAT(IsNotNull(UAFTestsUtilities::AddSharedVariables(System, SharedVariables)));
			})
			.Then(TEXT("Bind a skeletal mesh to both bundles and run a frame"), [&]()
			{
				Actor = EditorActorSubsystem->SpawnActorFromClass(AActor::StaticClass(), FVector::ZeroVector, FRotator::ZeroRotator);
				ASSERT_THAT(IsNotNull(Actor));
				USkeletalMeshComponent* Mesh = NewObject<USkeletalMeshComponent>(Actor);
				Actor->AddInstanceComponent(Mesh);
				Mesh->RegisterComponent();

				Component = NewObject<UUAFComponent>(Actor);
				TInstancedStruct<FUAFSystemFactoryAsset> AssetData = TInstancedStruct<FUAFSystemFactoryAsset_System>::Make(System);
				Component->SetAsset(MoveTemp(AssetData));
				Actor->AddInstanceComponent(Component);
				Component->RegisterComponent();
				ASSERT_THAT(IsTrue(Component->GetSystemReference().IsValid()));

				Component->BlueprintSetInputBinding(FUAFInputVariableReference::FromName(TEXT("InputPose"), SharedVariables), Mesh);
				PRAGMA_DISABLE_DEPRECATION_WARNINGS
				const FUAFInputVariableReference NameOnlyPose(FAnimNextVariableReference(FName(TEXT("NameOnlyPose"))));
				PRAGMA_ENABLE_DEPRECATION_WARNINGS
				Component->BlueprintSetInputBinding(NameOnlyPose, Mesh);
				TestRunner->AddExpectedError(TEXT("Cannot bind 'InternalPose'"), EAutomationExpectedErrorFlags::Contains, 1);
				Component->BlueprintSetInputBinding(FUAFInputVariableReference::FromName(TEXT("InternalPose"), SharedVariables), Mesh);
				Component->SystemReference.RunEvent(FRigUnit_AnimNextPrePhysicsEvent::DefaultEventName, 0.1f);
			})
			.Then(TEXT("Only the Input bundle reads the mesh pose"), [&]()
			{
				bool bInputIsRefPose = true;
				ASSERT_THAT(AreEqual(EPropertyBagResult::Success, Component->SystemReference.ReadVariable(FUAFInputVariableReference::FromName(TEXT("InputPose"), SharedVariables),
					FAnimNextParamType::GetType<FUAFValueBundle>(), [&bInputIsRefPose](TConstArrayView<uint8> Data)
					{
						bInputIsRefPose = reinterpret_cast<const FUAFValueBundle*>(Data.GetData())->IsRefPose();
					})));
				ASSERT_THAT(IsFalse(bInputIsRefPose));

				bool bNameOnlyIsRefPose = true;
				ASSERT_THAT(AreEqual(EPropertyBagResult::Success, Component->SystemReference.ReadVariable(FUAFInputVariableReference::FromName(TEXT("NameOnlyPose"), SharedVariables),
					FAnimNextParamType::GetType<FUAFValueBundle>(), [&bNameOnlyIsRefPose](TConstArrayView<uint8> Data)
					{
						bNameOnlyIsRefPose = reinterpret_cast<const FUAFValueBundle*>(Data.GetData())->IsRefPose();
					})));
				ASSERT_THAT(IsFalse(bNameOnlyIsRefPose));

				bool bInternalIsRefPose = false;
				ASSERT_THAT(AreEqual(EPropertyBagResult::Success, Component->SystemReference.DebugReadInternalVariable(FAnimNextVariableReference::FromName(TEXT("InternalPose"), SharedVariables),
					FAnimNextParamType::GetType<FUAFValueBundle>(), [&bInternalIsRefPose](TConstArrayView<uint8> Data)
					{
						bInternalIsRefPose = reinterpret_cast<const FUAFValueBundle*>(Data.GetData())->IsRefPose();
					})));
				ASSERT_THAT(IsTrue(bInternalIsRefPose));
			});
	}

	// Moving a variable between assets must preserve its scope (the binary access bridge
	// cannot express Input) and its binding. The binding is only accepted once the moved entry
	// is Input scope.
	TEST_METHOD(MoveVariableToAsset_PreservesInputScopeAndBinding)
	{
		TestCommandBuilder
			.Do(TEXT("Author a bound Input variable and a move target"), [&]()
			{
				SharedVariables = CastChecked<UUAFSharedVariables>(UAFTestsUtilities::CreateFactoryObject(NewObject<UUAFSharedVariablesFactory>(), UUAFSharedVariables::StaticClass(), TEXT("SV_MoveSource")));
				AddScopedVariable(TEXT("BoundVar"), TEXT("1.0"), EUAFVariableScope::Input);

				UAnimNextVariableEntry* Entry = CastChecked<UAnimNextVariableEntry>(UAFTestsUtilities::FindEntryByName(SharedVariables, TEXT("BoundVar")));
				IUAFRigVMVariableInterface* EntryInterface = Entry;
				EntryInterface->SetBindingType(FAnimNextUniversalObjectLocatorBindingData::StaticStruct(), /*bSetupUndoRedo=*/ false);
				ASSERT_THAT(IsTrue(EntryInterface->GetBinding().IsValid()));

				MoveTargetAsset = CastChecked<UUAFSharedVariables>(UAFTestsUtilities::CreateFactoryObject(NewObject<UUAFSharedVariablesFactory>(), UUAFSharedVariables::StaticClass(), TEXT("SV_MoveTarget")));
			})
			.Then(TEXT("Move preserves Input scope and the binding"), [&]()
			{
				UAnimNextVariableEntry* Entry = CastChecked<UAnimNextVariableEntry>(UAFTestsUtilities::FindEntryByName(SharedVariables, TEXT("BoundVar")));
				UAnimNextVariableEntry* MovedEntry = UE::UAF::UncookedOnly::FUtils::MoveVariableToAsset(Entry, MoveTargetAsset, /*bSetupUndoRedo=*/ false, /*bPrintPythonCommands=*/ false);
				ASSERT_THAT(IsNotNull(MovedEntry));

				IUAFRigVMVariableInterface* MovedInterface = MovedEntry;
				ASSERT_THAT(AreEqual(EUAFVariableScope::Input, MovedInterface->GetVariableScope()));
				ASSERT_THAT(IsTrue(MovedInterface->GetBinding().IsValid()));

				ObjectTools::DeleteSingleObject(MoveTargetAsset);
				MoveTargetAsset = nullptr;
			});
	}

	// A binding to another asset's Local variable can never resolve at runtime, so it must
	// not validate; the same variable is a legal source within its own asset.
	TEST_METHOD(BindingValidation_RejectsCrossAssetLocalVariable)
	{
		TestCommandBuilder
			.Do(TEXT("A Local variable of another asset does not validate as a binding source"), [&]()
			{
				SharedVariables = CastChecked<UUAFSharedVariables>(UAFTestsUtilities::CreateFactoryObject(NewObject<UUAFSharedVariablesFactory>(), UUAFSharedVariables::StaticClass(), TEXT("SV_BindingSource")));
				AddScopedVariable(TEXT("L"), TEXT("1.0"), EUAFVariableScope::Local);

				System = CastChecked<UUAFSystem>(UAFTestsUtilities::CreateFactoryObject(NewObject<UUAFSystemFactory>(), UUAFSystem::StaticClass(), TEXT("Sys_BindingUser")));

				FUAFPropertyBinding Binding;
				Binding.SourceType = EUAFBindingSourceType::Variable;
				Binding.SourceVariable = FAnimNextVariableReference::FromName(TEXT("L"), SharedVariables);

				using namespace UE::UAF::UncookedOnly;
				const EBindingValidationResult CrossAssetResult = BindingPropertyUtils::Validation::ValidatePropertyBinding(Binding, FAnimNextParamType::GetType<float>(), System);
				ASSERT_THAT(IsFalse(CrossAssetResult == EBindingValidationResult::Valid));

				const EBindingValidationResult OwnAssetResult = BindingPropertyUtils::Validation::ValidatePropertyBinding(Binding, FAnimNextParamType::GetType<float>(), SharedVariables);
				ASSERT_THAT(IsTrue(OwnAssetResult == EBindingValidationResult::Valid));
			});
	}

	// The deprecated name-only Blueprint Set Variable node passes a provider-less
	// reference; the external write path must resolve the bare name against the module's
	// registered Input providers.
	TEST_METHOD(DeprecatedNameOnlySet_ResolvesAgainstInputProviders)
	{
		TestCommandBuilder
			.Do(TEXT("Author a referenced provider with an Input variable"), [&]()
			{
				UObject* SharedObject = UAFTestsUtilities::CreateFactoryObject(NewObject<UUAFSharedVariablesFactory>(), UUAFSharedVariables::StaticClass(), TEXT("SV_NameOnly"));
				SharedVariables = CastChecked<UUAFSharedVariables>(SharedObject);
				AddScopedVariable(TEXT("InputVar"), TEXT("1.0"), EUAFVariableScope::Input);

				IRigVMClientHost* ClientHost = Cast<IRigVMClientHost>(UE::UAF::UncookedOnly::FUtils::GetEditorData(SharedVariables));
				ASSERT_THAT(IsNotNull(ClientHost));
				ClientHost->RecompileVM();

				UObject* SystemObject = UAFTestsUtilities::CreateFactoryObject(NewObject<UUAFSystemFactory>(), UUAFSystem::StaticClass(), TEXT("Sys_NameOnly"));
				System = CastChecked<UUAFSystem>(SystemObject);

				UUAFRigVMAssetEditorData* SystemEditorData = UE::UAF::UncookedOnly::FUtils::GetEditorData<UUAFRigVMAssetEditorData>(System);
				ASSERT_THAT(IsNotNull(SystemEditorData));
				ASSERT_THAT(IsNotNull(SystemEditorData->AddSharedVariables(SharedVariables)));
			})
			.Then(TEXT("Run the system on a spawned component"), [&]()
			{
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
			.Then(TEXT("A name-only write resolves to the registered Input provider"), [&]()
			{
				// The exact reference shape the deprecated thunk constructs
				PRAGMA_DISABLE_DEPRECATION_WARNINGS
				const FUAFInputVariableReference NameOnlyRef((FAnimNextVariableReference(TEXT("InputVar"))));
				PRAGMA_ENABLE_DEPRECATION_WARNINGS

				ASSERT_THAT(IsTrue(Component->SetVariable(NameOnlyRef, 7.0f)));

				const FUAFInputVariableReference QualifiedRef = FUAFInputVariableReference::FromName(TEXT("InputVar"), SharedVariables);
				float Value = 0.0f;
				ASSERT_THAT(IsTrue(Component->GetVariable(QualifiedRef, Value)));
				ASSERT_THAT(IsTrue(Value == 7.0f));
			});
	}

	// Native shared variable struct members: NativeInput is in an Input struct, NativeInternal in an Internal one
	static constexpr const TCHAR* NativeInputName = TEXT("NativeInput");
	static constexpr const TCHAR* NativeInternalName = TEXT("NativeInternal");
	static constexpr const TCHAR* NativeMirrorName = TEXT("Mirror");

	static const UScriptStruct* GetNativeInputStruct()
	{
		return FUAFTestNativeInputSharedVariables::StaticStruct();
	}

	static const UScriptStruct* GetNativeInternalStruct()
	{
		return FUAFTestNativeInternalSharedVariables::StaticStruct();
	}

	IRigVMClientHost* GetSystemHost() const
	{
		return CastChecked<IRigVMClientHost>(UE::UAF::UncookedOnly::FUtils::GetEditorData(System));
	}

	void CreateSystemReferencingStruct(const TCHAR* InAssetName)
	{
		System = CastChecked<UUAFSystem>(UAFTestsUtilities::CreateFactoryObject(
			NewObject<UUAFSystemFactory>(), UUAFSystem::StaticClass(), InAssetName));
		UUAFRigVMAssetEditorData* EditorData = UE::UAF::UncookedOnly::FUtils::GetEditorData<UUAFRigVMAssetEditorData>(System);
		ASSERT_THAT(IsNotNull(EditorData->AddSharedVariablesStruct(GetNativeInputStruct(), false, false)));
		ASSERT_THAT(IsNotNull(EditorData->AddSharedVariablesStruct(GetNativeInternalStruct(), false, false)));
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

	URigVMNode* AddStructVariableNode(const TCHAR* InName, FAnimNextSchemaAction_Variable::EVariableAccessorChoice InAccessor)
	{
		URigVMController* Controller = GetSystemHost()->GetControllerByName(TEXT("RigVMGraph"));
		UEdGraph* EdGraph = Cast<UEdGraph>(GetSystemHost()->GetEditorObjectForRigVMGraph(Controller->GetGraph()));
		if (EdGraph == nullptr)
		{
			return nullptr;
		}
		TArray<UEdGraphPin*> FromPins;
		const URigVMEdGraphNode* EdNode = Cast<URigVMEdGraphNode>(UAFTestsUtilities::AddVariableNode(EdGraph, GetNativeInputStruct(), InName,
			FAnimNextParamType::GetType<float>(), InAccessor, FromPins, FVector2f::ZeroVector));
		return EdNode != nullptr ? EdNode->GetModelNode() : nullptr;
	}

	// A System whose pre-physics event copies the native Input member into Internal Mirror
	void CreateSystemMirroringNativeInput(const TCHAR* InAssetName)
	{
		CreateSystemReferencingStruct(InAssetName);
		IUAFRigVMVariableInterface* Mirror = UAFTestsUtilities::AddVariable(System, FAnimNextParamType::GetType<float>(), NativeMirrorName, TEXT("-1.0"));
		ASSERT_THAT(IsNotNull(Mirror));
		ASSERT_THAT(IsTrue(Mirror->SetVariableScope(EUAFVariableScope::Internal)));

		URigVMController* Controller = GetSystemHost()->GetControllerByName(TEXT("RigVMGraph"));
		ASSERT_THAT(IsNotNull(Controller));
		URigVMNode* GetNode = AddStructVariableNode(NativeInputName, FAnimNextSchemaAction_Variable::EVariableAccessorChoice::Get);
		ASSERT_THAT(IsNotNull(GetNode));
		URigVMNode* SetNode = Controller->AddVariableNode(NativeMirrorName, TEXT("float"), nullptr, false, FString(), FVector2D::ZeroVector, FString(), true);
		ASSERT_THAT(IsNotNull(SetNode));

		const URigVMPin* GetValuePin = GetNode->FindPin(TEXT("Value"));
		const URigVMPin* SetValuePin = SetNode->FindPin(TEXT("Value"));
		ASSERT_THAT(IsNotNull(GetValuePin));
		ASSERT_THAT(IsNotNull(SetValuePin));
		ASSERT_THAT(IsTrue(Controller->AddLink(GetValuePin->GetPinPath(), SetValuePin->GetPinPath(), true)));
		LinkToPrePhysics(Controller, SetNode);

		GetSystemHost()->RecompileVM();
		ASSERT_THAT(AreEqual(EAnimNextRigVMAssetState::CompiledWithSuccess, UUAFRigVMAssetLibrary::GetCompilationState(System)));
	}

	static void RunFrame(const FSystemReference& InSystem)
	{
		InSystem.RunEvent(FRigUnit_AnimNextPrePhysicsEvent::DefaultEventName, 0.1f);
		if (InSystem.GetLastUserEventName() != FRigUnit_AnimNextPrePhysicsEvent::DefaultEventName)
		{
			InSystem.RunEvent(InSystem.GetLastUserEventName(), 0.1f);
		}
	}

	float ReadMirror(const FSystemReference& InSystem) const
	{
		float Value = -100.0f;
		InSystem.DebugReadInternalVariable(FAnimNextVariableReference::FromName(NativeMirrorName, System), FAnimNextParamType::GetType<float>(), [&Value](TConstArrayView<uint8> Data)
		{
			Value = *reinterpret_cast<const float*>(Data.GetData());
		});
		return Value;
	}

	static EPropertyBagResult SetFloat(const FSystemReference& InSystem, const FUAFInputVariableReference& InVariable, float InValue)
	{
		return InSystem.SetVariable(InVariable, FAnimNextParamType::GetType<float>(), TConstArrayView<uint8>(reinterpret_cast<const uint8*>(&InValue), sizeof(float)));
	}

	TEST_METHOD(NativeStruct_CompilePartitionsInputStructs)
	{
		TestCommandBuilder.Do(TEXT("Input struct members compile into the Input domain, Internal struct members stay Internal"), [this]()
		{
			CreateSystemReferencingStruct(TEXT("Sys_NativeInputCompile"));
			GetSystemHost()->RecompileVM();
			ASSERT_THAT(AreEqual(EAnimNextRigVMAssetState::CompiledWithSuccess, UUAFRigVMAssetLibrary::GetCompilationState(System)));

			const FInstancedPropertyBag& ReferencedInputs = System->GetReferencedInputVariableDefaults();
			ASSERT_THAT(IsTrue(ReferencedInputs.FindPropertyDescByName(NativeInputName) != nullptr, TEXT("The Input member must be in the referenced Input bag")));
			ASSERT_THAT(IsTrue(ReferencedInputs.FindPropertyDescByName(NativeInternalName) == nullptr, TEXT("The Internal member must not be in the referenced Input bag")));
			ASSERT_THAT(IsTrue(4.0f == ReferencedInputs.GetValueFloat(NativeInputName).GetValue(), TEXT("The Input default must come from the native initializer")));

			const TArray<FRigVMExternalVariable> Externals = System->GetExternalVariables();
			const int32 InputIndex = Externals.IndexOfByPredicate([](const FRigVMExternalVariable& InExternal) { return InExternal.GetName() == NativeInputName; });
			const int32 InternalIndex = Externals.IndexOfByPredicate([](const FRigVMExternalVariable& InExternal) { return InExternal.GetName() == NativeInternalName; });
			ASSERT_THAT(IsTrue(InputIndex != INDEX_NONE && InternalIndex != INDEX_NONE, TEXT("Both members must be RigVM externals")));
			ASSERT_THAT(IsTrue(InputIndex > InternalIndex, TEXT("Input externals are appended after the Internal set")));
		});
	}

	TEST_METHOD(NativeStruct_GetNodeReadsExternallyWrittenInput)
	{
		TestCommandBuilder.Do(TEXT("A Get node reads the native default, then the flushed external write"), [this]()
		{
			CreateSystemMirroringNativeInput(TEXT("Sys_NativeInputGet"));
			FSystemReference SystemRef(FUAFSystemFactoryAsset_System(System), GEditor->GetEditorWorldContext().World(),
				EAnimNextModuleInitMethod::None, FUAFInputVariableContext::Create());

			RunFrame(SystemRef);
			ASSERT_THAT(IsTrue(4.0f == ReadMirror(SystemRef), TEXT("Before any write the Get node reads the native default")));

			const FUAFInputVariableReference InputRef = FUAFInputVariableReference::FromName(NativeInputName, GetNativeInputStruct());
			ASSERT_THAT(AreEqual(EPropertyBagResult::Success, SetFloat(SystemRef, InputRef, 42.0f)));
			RunFrame(SystemRef);
			ASSERT_THAT(IsTrue(42.0f == ReadMirror(SystemRef), TEXT("The Get node reads the flushed external write")));

			const FUAFInputVariableReference InternalRef = FUAFInputVariableReference::FromName(NativeInternalName, GetNativeInternalStruct());
			ASSERT_THAT(AreEqual(EPropertyBagResult::PropertyNotFound, SetFloat(SystemRef, InternalRef, 99.0f)));
			SystemRef.Reset();
		});
	}

	TEST_METHOD(NativeStruct_PickedInputReferenceWritesTheRunningSystem)
	{
		TestCommandBuilder.Do(TEXT("A reference from the Input variable picker writes the native Input member the graph reads"), [this]()
		{
			CreateSystemMirroringNativeInput(TEXT("Sys_NativeInputPicked"));
			FAssetRegistryModule::AssetCreated(System);

			Editor::FVariablePickerArgs Args;
			Args.OnGetIncludeExcludeFilter = Editor::FOnGetIncludeExcludeFilter::CreateLambda([](EAnimNextExportedVariableFlags& OutFlagInclusionFilter, EAnimNextExportedVariableFlags& OutFlagExclusionFilter)
			{
				OutFlagInclusionFilter = EAnimNextExportedVariableFlags::Declared | EAnimNextExportedVariableFlags::Input;
				OutFlagExclusionFilter = EAnimNextExportedVariableFlags::Referenced;
			});
			const TArray<Editor::FVariablePickerContainer> Containers = Editor::GatherVariablePickerContainers(Args);
			const Editor::FVariablePickerContainer* StructContainer = Containers.FindByPredicate([](const Editor::FVariablePickerContainer& InContainer)
			{
				return InContainer.OwnerPath == FSoftObjectPath(GetNativeInputStruct());
			});
			ASSERT_THAT(IsNotNull(StructContainer, TEXT("The Input picker offers the native Input struct")));
			ASSERT_THAT(IsNotNull(StructContainer->PropertyBag->FindPropertyDescByName(NativeInputName)));

			// The same conversion the FUAFInputVariableReference customization applies to a pick
			const FUAFInputVariableReference PickedRef((FAnimNextVariableReference(FAnimNextSoftVariableReference::FromName(NativeInputName, StructContainer->OwnerPath))));
			FSystemReference SystemRef(FUAFSystemFactoryAsset_System(System), GEditor->GetEditorWorldContext().World(),
				EAnimNextModuleInitMethod::None, FUAFInputVariableContext::Create());
			ASSERT_THAT(AreEqual(EPropertyBagResult::Success, SetFloat(SystemRef, PickedRef, 42.0f)));
			RunFrame(SystemRef);
			ASSERT_THAT(IsTrue(42.0f == ReadMirror(SystemRef), TEXT("The graph reads the value written through the picked reference")));
			SystemRef.Reset();
		});
	}

	TEST_METHOD(NativeStruct_EditorClassifiesByStructBase)
	{
		TestCommandBuilder.Do(TEXT("Editor scope checks and output binding validation follow the struct's base class"), [this]()
		{
			CreateSystemReferencingStruct(TEXT("Sys_NativeInputClassify"));
			GetSystemHost()->RecompileVM();

			using namespace UE::UAF::UncookedOnly;
			const FAnimNextVariableReference InputRef = FAnimNextVariableReference::FromName(NativeInputName, GetNativeInputStruct());
			const FAnimNextVariableReference InternalRef = FAnimNextVariableReference::FromName(NativeInternalName, GetNativeInternalStruct());
			ASSERT_THAT(IsTrue(UE::UAF::UncookedOnly::FUtils::IsInputScopeVariable(InputRef)));
			ASSERT_THAT(IsFalse(UE::UAF::UncookedOnly::FUtils::IsInputScopeVariable(InternalRef), TEXT("An Internal struct's members are not Input")));

			FUAFOutputPropertyBinding InputTarget;
			InputTarget.TargetVariable = InputRef;
			ASSERT_THAT(IsTrue(BindingPropertyUtils::Validation::ValidateOutputPropertyBinding(InputTarget, FAnimNextParamType::GetType<float>(), System) == EBindingValidationResult::VariableNotWritable,
				TEXT("An output binding can't write an Input struct member")));

			FUAFOutputPropertyBinding InternalTarget;
			InternalTarget.TargetVariable = InternalRef;
			ASSERT_THAT(IsTrue(BindingPropertyUtils::Validation::ValidateOutputPropertyBinding(InternalTarget, FAnimNextParamType::GetType<float>(), System) == EBindingValidationResult::Valid));
		});
	}

	TEST_METHOD(NativeStruct_ComponentApiReachesInputOnly)
	{
		TestCommandBuilder.Do(TEXT("The component API round-trips the Input member and rejects the Internal one"), [this]()
		{
			CreateSystemReferencingStruct(TEXT("Sys_NativeInputComponent"));
			GetSystemHost()->RecompileVM();

			Actor = EditorActorSubsystem->SpawnActorFromClass(AActor::StaticClass(), FVector::ZeroVector, FRotator::ZeroRotator);
			ASSERT_THAT(IsNotNull(Actor));
			Component = NewObject<UUAFComponent>(Actor);
			ASSERT_THAT(IsNotNull(Component));
			TInstancedStruct<FUAFSystemFactoryAsset> AssetData = TInstancedStruct<FUAFSystemFactoryAsset_System>::Make(System);
			Component->SetAsset(MoveTemp(AssetData));
			Actor->AddInstanceComponent(Component);
			Component->RegisterComponent();
			ASSERT_THAT(IsTrue(Component->GetSystemReference().IsValid()));

			const FUAFInputVariableReference InputRef = FUAFInputVariableReference::FromName(NativeInputName, GetNativeInputStruct());
			float Value = 0.0f;
			ASSERT_THAT(IsTrue(Component->GetVariable(InputRef, Value)));
			ASSERT_THAT(IsTrue(4.0f == Value));
			ASSERT_THAT(IsTrue(Component->SetVariable(InputRef, 42.0f)));
			ASSERT_THAT(IsTrue(Component->GetVariable(InputRef, Value)));
			ASSERT_THAT(IsTrue(42.0f == Value));

			const FUAFInputVariableReference InternalRef = FUAFInputVariableReference::FromName(NativeInternalName, GetNativeInternalStruct());
			ASSERT_THAT(IsFalse(Component->GetVariable(InternalRef, Value)));
			ASSERT_THAT(IsFalse(Component->SetVariable(InternalRef, 99.0f)));
		});
	}

	TEST_METHOD(NativeStruct_SetNodeOnInputFailsCompile)
	{
		TestCommandBuilder.Do(TEXT("The editor refuses a Set node on a native Input member, and one already in a graph is a compile error"), [this]()
		{
			// Adding and linking the node already recompiles, so expect the error before authoring
			TestRunner->AddExpectedError(TEXT("which has Input scope"), EAutomationExpectedErrorFlags::Contains, 0);
			CreateSystemReferencingStruct(TEXT("Sys_NativeInputSet"));
			URigVMController* Controller = GetSystemHost()->GetControllerByName(TEXT("RigVMGraph"));
			ASSERT_THAT(IsNotNull(Controller));
			ASSERT_THAT(IsNull(AddStructVariableNode(NativeInputName, FAnimNextSchemaAction_Variable::EVariableAccessorChoice::Set), TEXT("The graph schema refuses the Set node")));

			// Content authored before the struct became Input can still hold one
			UAnimNextControllerBase* UAFController = Cast<UAnimNextControllerBase>(Controller);
			ASSERT_THAT(IsNotNull(UAFController));
			URigVMNode* SetNode = UAFController->AddSharedVariableNode(GetNativeInputStruct()->GetPathName(), NativeInputName, TEXT("float"), FString(), false, FString(), FVector2D::ZeroVector, FString(), false, false);
			ASSERT_THAT(IsNotNull(SetNode));
			LinkToPrePhysics(Controller, SetNode);

			GetSystemHost()->RecompileVM();
			ASSERT_THAT(AreEqual(EAnimNextRigVMAssetState::CompiledWithErrors, UUAFRigVMAssetLibrary::GetCompilationState(System)));
		});
	}

	TEST_METHOD(NativeStruct_InputNameOverlapFailsCompile)
	{
		TestCommandBuilder.Do(TEXT("A native Input member sharing a name with an Internal variable is a compile error"), [this]()
		{
			TestRunner->AddExpectedError(TEXT("has an overlapping name"), EAutomationExpectedErrorFlags::Contains, 0, /*IsRegex*/ false);
			CreateSystemReferencingStruct(TEXT("Sys_NativeInputOverlap"));
			ASSERT_THAT(IsNotNull(UAFTestsUtilities::AddVariable(System, FAnimNextParamType::GetType<float>(), NativeInputName, TEXT("0.0"))));
			GetSystemHost()->RecompileVM();
			ASSERT_THAT(AreEqual(EAnimNextRigVMAssetState::CompiledWithErrors, UUAFRigVMAssetLibrary::GetCompilationState(System)));
		});
	}

	TEST_METHOD(NativeStruct_AccessVariablesStructSkipsInputStructs)
	{
		TestCommandBuilder.Do(TEXT("Struct access refuses an Input struct and still reaches an Internal one"), [this]()
		{
			CreateSystemReferencingStruct(TEXT("Sys_NativeInputStructAccess"));
			GetSystemHost()->RecompileVM();
			ASSERT_THAT(AreEqual(EAnimNextRigVMAssetState::CompiledWithSuccess, UUAFRigVMAssetLibrary::GetCompilationState(System)));

			FSystemReference SystemRef(FUAFSystemFactoryAsset_System(System), GEditor->GetEditorWorldContext().World(),
				EAnimNextModuleInitMethod::None, FUAFInputVariableContext::Create());

			bool bInputAccessed = true;
			bool bInternalAccessed = false;
			int32 NumVisitedStructs = 0;
			SystemRef.QueueTask([&bInputAccessed, &bInternalAccessed, &NumVisitedStructs](const FModuleTaskContext& InContext)
			{
				bInputAccessed = InContext.GetAssetInstance().AccessVariablesStruct<FUAFTestNativeInputSharedVariables>([](FUAFTestNativeInputSharedVariables& InStruct)
				{
					InStruct.NativeInput = 7.0f;
				});
				bInternalAccessed = InContext.GetAssetInstance().AccessVariablesStruct<FUAFTestNativeInternalSharedVariables>([](FUAFTestNativeInternalSharedVariables& InStruct)
				{
					InStruct.NativeInternal = 5.0f;
				});
				InContext.GetAssetInstance().ForEachVariablesStruct([&NumVisitedStructs](FStructView InStructView)
				{
					NumVisitedStructs += InStructView.GetScriptStruct() == FUAFTestNativeInputSharedVariables::StaticStruct() ? 100 : 1;
				});
			});
			RunFrame(SystemRef);
			ASSERT_THAT(IsFalse(bInputAccessed, TEXT("An Input struct is written through the variable API, not struct access")));
			ASSERT_THAT(IsTrue(bInternalAccessed));
			ASSERT_THAT(IsTrue(NumVisitedStructs < 100, TEXT("Struct iteration skips Input structs")));

			float Input = -1.0f;
			SystemRef.ReadVariable(FUAFInputVariableReference::FromName(NativeInputName, GetNativeInputStruct()), FAnimNextParamType::GetType<float>(), [&Input](TConstArrayView<uint8> Data)
			{
				Input = *reinterpret_cast<const float*>(Data.GetData());
			});
			ASSERT_THAT(IsTrue(4.0f == Input, TEXT("The refused access left the Input at its native default")));

			float Internal = -1.0f;
			ASSERT_THAT(AreEqual(EPropertyBagResult::Success, SystemRef.DebugReadInternalVariable(FAnimNextVariableReference::FromName(NativeInternalName, GetNativeInternalStruct()),
				FAnimNextParamType::GetType<float>(), [&Internal](TConstArrayView<uint8> Data)
				{
					Internal = *reinterpret_cast<const float*>(Data.GetData());
				})));
			ASSERT_THAT(IsTrue(5.0f == Internal, TEXT("The Internal write lands in the container")));
			SystemRef.Reset();
		});
	}

	// Assets the shared variable component tests create besides System and SharedVariables
	TArray<UObject*> ExtraTestAssets;

	// Creates a shared variable asset whose Additional Components hold the test module component.
	UUAFSharedVariables* CreateSharedVariablesWithComponent(const TCHAR* InAssetName)
	{
		UUAFSharedVariables* Asset = CastChecked<UUAFSharedVariables>(UAFTestsUtilities::CreateFactoryObject(NewObject<UUAFSharedVariablesFactory>(), UUAFSharedVariables::StaticClass(), InAssetName));
		return AddTestModuleComponent(Asset) ? Asset : nullptr;
	}

	// AdditionalComponents is protected, so the test writes it through reflection, as the details panel does.
	static bool AddTestModuleComponent(UUAFRigVMAsset* InAsset)
	{
		UUAFRigVMAssetEditorData* EditorData = UE::UAF::UncookedOnly::FUtils::GetEditorData<UUAFRigVMAssetEditorData>(InAsset);
		const FArrayProperty* AdditionalComponentsProperty = FindFProperty<FArrayProperty>(UUAFRigVMAssetEditorData::StaticClass(), TEXT("AdditionalComponents"));
		if (AdditionalComponentsProperty == nullptr)
		{
			return false;
		}
		AdditionalComponentsProperty->ContainerPtrToValuePtr<TArray<TInstancedStruct<FUAFAssetInstanceComponent>>>(EditorData)->Add(
			TInstancedStruct<FUAFAssetInstanceComponent>::Make<FUAFTestSharedVariablesModuleComponent>());
		CastChecked<IRigVMClientHost>(EditorData)->RecompileVM();
		return true;
	}

	// Makes System reference InReferenced and compiles it; returns whether the compile succeeded.
	bool CompileSystemReferencing(TConstArrayView<UUAFRigVMAsset*> InReferenced)
	{
		for (UUAFRigVMAsset* Referenced : InReferenced)
		{
			if (UAFTestsUtilities::AddSharedVariables(System, CastChecked<UUAFSharedVariables>(Referenced)) == nullptr)
			{
				return false;
			}
		}
		GetSystemHost()->RecompileVM();
		return UUAFRigVMAssetLibrary::GetCompilationState(System) == EAnimNextRigVMAssetState::CompiledWithSuccess;
	}

	// Instances System with the bind counter reset.
	FSystemReference InstanceSystem() const
	{
		FUAFTestSharedVariablesModuleComponent::NumBound = 0;
		return FSystemReference(FUAFSystemFactoryAsset_System(System), GEditor->GetEditorWorldContext().World(),
			EAnimNextModuleInitMethod::None, FUAFInputVariableContext::Create());
	}

	// Creates an empty System.
	UUAFSystem* CreateTestSystem(const TCHAR* InAssetName)
	{
		return CastChecked<UUAFSystem>(UAFTestsUtilities::CreateFactoryObject(NewObject<UUAFSystemFactory>(), UUAFSystem::StaticClass(), InAssetName));
	}

	TEST_METHOD(SharedVariablesComponents_BindOnReferencingSystem)
	{
		TestCommandBuilder.Do(TEXT("A module component on a shared variable asset binds once when the System that references it initializes"), [this]()
		{
			SharedVariables = CreateSharedVariablesWithComponent(TEXT("SV_WithComponent"));
			ASSERT_THAT(IsNotNull(SharedVariables));
			System = CreateTestSystem(TEXT("Sys_SharedVariablesComponent"));
			ASSERT_THAT(IsTrue(CompileSystemReferencing({ SharedVariables })));
			FSystemReference SystemRef = InstanceSystem();
			ASSERT_THAT(AreEqual(1, FUAFTestSharedVariablesModuleComponent::NumBound));
			SystemRef.Reset();
		});
	}

	TEST_METHOD(SharedVariablesComponents_BindWhenAddedAtRuntime)
	{
		TestCommandBuilder.Do(TEXT("A shared variable asset that becomes live after init binds its module component once, in the same frame"), [this]()
		{
			SharedVariables = CreateSharedVariablesWithComponent(TEXT("SV_AddedAtRuntime"));
			ASSERT_THAT(IsNotNull(SharedVariables));
			// The child instance runs an asset that references the shared variable asset, as a played tree does.
			// An instance of the shared variable asset itself would also bind the asset's own components on that instance.
			UUAFSharedVariables* Referencer = CastChecked<UUAFSharedVariables>(UAFTestsUtilities::CreateFactoryObject(NewObject<UUAFSharedVariablesFactory>(), UUAFSharedVariables::StaticClass(), TEXT("SV_ReferencesAddedAtRuntime")));
			ExtraTestAssets.Add(Referencer);
			ASSERT_THAT(IsNotNull(UAFTestsUtilities::AddSharedVariables(Referencer, SharedVariables)));
			CastChecked<IRigVMClientHost>(UE::UAF::UncookedOnly::FUtils::GetEditorData(Referencer))->RecompileVM();

			System = CreateTestSystem(TEXT("Sys_RuntimeSharedVariables"));
			ASSERT_THAT(IsTrue(CompileSystemReferencing({})));
			FSystemReference SystemRef = InstanceSystem();
			ASSERT_THAT(AreEqual(0, FUAFTestSharedVariablesModuleComponent::NumBound));

			// The child instance makes the shared variable asset live during evaluation, and the component must bind before the task returns.
			int32 NumBoundInTask = -1;
			auto MakeSourceLive = [Referencer, &NumBoundInTask](const FModuleTaskContext& InContext)
			{
				FUAFAssetInstance ChildInstance(Referencer, InContext.GetModuleInstance());
				NumBoundInTask = FUAFTestSharedVariablesModuleComponent::NumBound;
			};

			SystemRef.QueueTask(MakeSourceLive);
			RunFrame(SystemRef);
			ASSERT_THAT(AreEqual(1, NumBoundInTask));
			ASSERT_THAT(AreEqual(1, FUAFTestSharedVariablesModuleComponent::NumBound));

			SystemRef.QueueTask(MakeSourceLive);
			RunFrame(SystemRef);
			ASSERT_THAT(AreEqual(1, FUAFTestSharedVariablesModuleComponent::NumBound));
			SystemRef.Reset();
		});
	}

	TEST_METHOD(SharedVariablesComponents_SameStructBindsOnce)
	{
		TestCommandBuilder.Do(TEXT("Two shared variable assets with the same module component struct bind it once"), [this]()
		{
			SharedVariables = CreateSharedVariablesWithComponent(TEXT("SV_FirstWithComponent"));
			UUAFSharedVariables* SecondSharedVariables = CreateSharedVariablesWithComponent(TEXT("SV_SecondWithComponent"));
			ASSERT_THAT(IsNotNull(SharedVariables));
			ASSERT_THAT(IsNotNull(SecondSharedVariables));
			ExtraTestAssets.Add(SecondSharedVariables);
			System = CreateTestSystem(TEXT("Sys_TwoSharedVariablesComponents"));
			ASSERT_THAT(IsTrue(CompileSystemReferencing({ SharedVariables, SecondSharedVariables })));
			FSystemReference SystemRef = InstanceSystem();
			ASSERT_THAT(AreEqual(1, FUAFTestSharedVariablesModuleComponent::NumBound));
			SystemRef.Reset();
		});
	}

	TEST_METHOD(SharedVariablesComponents_ReferencedSystemAddsNone)
	{
		TestCommandBuilder.Do(TEXT("A System referenced as shared variables keeps its components on its own instance"), [this]()
		{
			UUAFSystem* ReferencedSystem = CreateTestSystem(TEXT("Sys_ReferencedWithComponent"));
			ExtraTestAssets.Add(ReferencedSystem);
			ASSERT_THAT(IsTrue(AddTestModuleComponent(ReferencedSystem)));
			System = CreateTestSystem(TEXT("Sys_ReferencingSystem"));
			ASSERT_THAT(IsTrue(CompileSystemReferencing({ ReferencedSystem })));
			FSystemReference SystemRef = InstanceSystem();
			ASSERT_THAT(AreEqual(0, FUAFTestSharedVariablesModuleComponent::NumBound));
			SystemRef.Reset();
		});
	}

	TEST_METHOD(SharedVariablesComponents_RebindAfterSystemRecompile)
	{
		TestCommandBuilder.Do(TEXT("Recompiling the System keeps the module component of a referenced shared variable asset and binds it again"), [this]()
		{
			SharedVariables = CreateSharedVariablesWithComponent(TEXT("SV_RecompiledReferencer"));
			ASSERT_THAT(IsNotNull(SharedVariables));
			System = CreateTestSystem(TEXT("Sys_RecompiledWithComponent"));
			ASSERT_THAT(IsTrue(CompileSystemReferencing({ SharedVariables })));
			FSystemReference SystemRef = InstanceSystem();
			ASSERT_THAT(AreEqual(1, FUAFTestSharedVariablesModuleComponent::NumBound));

			// The compile job reinitializes the live instance, migrating its variables
			GetSystemHost()->RecompileVM();
			ASSERT_THAT(AreEqual(2, FUAFTestSharedVariablesModuleComponent::NumBound));
			const bool bHasComponent = SystemRef.ReadComponent<FUAFTestSharedVariablesModuleComponent>([](TConstStructView<FUAFTestSharedVariablesModuleComponent>) {});
			ASSERT_THAT(IsTrue(bHasComponent));
			SystemRef.Reset();
		});
	}

	TEST_METHOD(SharedVariablesComponents_ChildOwnAssetAddsNone)
	{
		TestCommandBuilder.Do(TEXT("A child instance of a shared variable asset binds the asset's module component on itself, not on the module"), [this]()
		{
			SharedVariables = CreateSharedVariablesWithComponent(TEXT("SV_ChildOwnAsset"));
			ASSERT_THAT(IsNotNull(SharedVariables));
			System = CreateTestSystem(TEXT("Sys_ChildOwnAsset"));
			ASSERT_THAT(IsTrue(CompileSystemReferencing({})));
			FSystemReference SystemRef = InstanceSystem();

			bool bModuleHasComponent = true;
			SystemRef.QueueTask([this, &bModuleHasComponent](const FModuleTaskContext& InContext)
			{
				FUAFAssetInstance ChildInstance(SharedVariables, InContext.GetModuleInstance());
				bModuleHasComponent = InContext.GetModuleInstance()->TryGetComponent<FUAFTestSharedVariablesModuleComponent>() != nullptr;
			});
			RunFrame(SystemRef);
			ASSERT_THAT(IsFalse(bModuleHasComponent));
			ASSERT_THAT(AreEqual(1, FUAFTestSharedVariablesModuleComponent::NumBound));
			SystemRef.Reset();
		});
	}

	TEST_METHOD(SharedVariablesComponents_RemovedReferenceDropsAfterRecompile)
	{
		TestCommandBuilder.Do(TEXT("A shared variable asset the recompiled System no longer references adds no module component"), [this]()
		{
			SharedVariables = CreateSharedVariablesWithComponent(TEXT("SV_RemovedReference"));
			ASSERT_THAT(IsNotNull(SharedVariables));
			System = CreateTestSystem(TEXT("Sys_RemovedReference"));
			UUAFSharedVariablesEntry* Entry = UAFTestsUtilities::AddSharedVariables(System, SharedVariables);
			ASSERT_THAT(IsNotNull(Entry));
			ASSERT_THAT(IsTrue(CompileSystemReferencing({})));
			FSystemReference SystemRef = InstanceSystem();
			ASSERT_THAT(AreEqual(1, FUAFTestSharedVariablesModuleComponent::NumBound));

			ASSERT_THAT(IsTrue(UUAFRigVMAssetLibrary::RemoveEntry(System, Entry, false, false)));
			GetSystemHost()->RecompileVM();
			const bool bHasComponent = SystemRef.ReadComponent<FUAFTestSharedVariablesModuleComponent>([](TConstStructView<FUAFTestSharedVariablesModuleComponent>) {});
			ASSERT_THAT(IsFalse(bHasComponent));
			ASSERT_THAT(AreEqual(1, FUAFTestSharedVariablesModuleComponent::NumBound));
			SystemRef.Reset();
		});
	}

	TEST_METHOD(SharedVariablesComponents_DynamicSourceRebindsWhileLive)
	{
		TestCommandBuilder.Do(TEXT("A recompile keeps the module component of a source a child instance made live, until that child is gone"), [this]()
		{
			SharedVariables = CreateSharedVariablesWithComponent(TEXT("SV_DynamicSource"));
			ASSERT_THAT(IsNotNull(SharedVariables));
			UUAFSharedVariables* Referencer = CastChecked<UUAFSharedVariables>(UAFTestsUtilities::CreateFactoryObject(NewObject<UUAFSharedVariablesFactory>(), UUAFSharedVariables::StaticClass(), TEXT("SV_ReferencesDynamicSource")));
			ExtraTestAssets.Add(Referencer);
			ASSERT_THAT(IsNotNull(UAFTestsUtilities::AddSharedVariables(Referencer, SharedVariables)));
			CastChecked<IRigVMClientHost>(UE::UAF::UncookedOnly::FUtils::GetEditorData(Referencer))->RecompileVM();

			System = CreateTestSystem(TEXT("Sys_DynamicSource"));
			ASSERT_THAT(IsTrue(CompileSystemReferencing({})));
			FSystemReference SystemRef = InstanceSystem();

			// Declared after SystemRef, so the child goes before the module on every exit
			TSharedPtr<FUAFAssetInstance> Child;
			SystemRef.QueueTask([Referencer, &Child](const FModuleTaskContext& InContext)
			{
				Child = MakeShared<FUAFAssetInstance>(Referencer, InContext.GetModuleInstance());
			});
			RunFrame(SystemRef);
			ASSERT_THAT(AreEqual(1, FUAFTestSharedVariablesModuleComponent::NumBound));

			auto HasComponent = [&SystemRef]()
			{
				return SystemRef.ReadComponent<FUAFTestSharedVariablesModuleComponent>([](TConstStructView<FUAFTestSharedVariablesModuleComponent>) {});
			};

			GetSystemHost()->RecompileVM();
			ASSERT_THAT(IsTrue(HasComponent()));
			ASSERT_THAT(AreEqual(2, FUAFTestSharedVariablesModuleComponent::NumBound));

			Child.Reset();
			GetSystemHost()->RecompileVM();
			ASSERT_THAT(IsFalse(HasComponent()));
			ASSERT_THAT(AreEqual(2, FUAFTestSharedVariablesModuleComponent::NumBound));
			SystemRef.Reset();
		});
	}
};

} // namespace UE::UAF::Tests

#endif // WITH_EDITOR
#endif // WITH_DEV_AUTOMATION_TESTS
