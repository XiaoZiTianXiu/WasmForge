// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

// UAF coverage plan: Systems & Events. Each test is tagged with the CovIDs it closes.

#if WITH_DEV_AUTOMATION_TESTS
#if WITH_EDITOR

#include "UAFCoverageCommon.h"

#include "UAFVariablesTestTypes.h"

#include "CQTest.h"
#include "Editor.h"
#include "AnimNextTest.h"
#include "Engine/EngineBaseTypes.h"
#include "GameFramework/Character.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "Module/AnimNextModuleInitMethod.h"
#include "Subsystems/EditorActorSubsystem.h"
#include "UObject/UnrealType.h"

namespace UE::UAF::Coverage::Systems
{
	using namespace UE::UAF::Coverage::VariablesSystems;

	static bool HasPrerequisite(const FTickFunction* InTickFunction, const FTickFunction& InPrerequisite)
	{
		if (InTickFunction == nullptr)
		{
			return false;
		}
		for (const FTickPrerequisite& Prerequisite : InTickFunction->GetPrerequisites())
		{
			if (Prerequisite.PrerequisiteTickFunction == &InPrerequisite)
			{
				return true;
			}
		}
		return false;
	}

	// Private UPROPERTYs on UUAFComponent are set the way the details panel does, through reflection
	static bool SetComponentInitMethod(UUAFComponent* InComponent, EAnimNextModuleInitMethod InMethod)
	{
		if (FEnumProperty* EnumProperty = FindFProperty<FEnumProperty>(UUAFComponent::StaticClass(), TEXT("InitMethod")))
		{
			EnumProperty->GetUnderlyingProperty()->SetIntPropertyValue(EnumProperty->ContainerPtrToValuePtr<void>(InComponent), static_cast<int64>(InMethod));
			return true;
		}
		if (FByteProperty* ByteProperty = FindFProperty<FByteProperty>(UUAFComponent::StaticClass(), TEXT("InitMethod")))
		{
			ByteProperty->SetPropertyValue_InContainer(InComponent, static_cast<uint8>(InMethod));
			return true;
		}
		return false;
	}

	static bool SetComponentBool(UUAFComponent* InComponent, const TCHAR* InName, bool bInValue)
	{
		FBoolProperty* Property = FindFProperty<FBoolProperty>(UUAFComponent::StaticClass(), InName);
		if (Property == nullptr)
		{
			return false;
		}
		Property->SetPropertyValue_InContainer(InComponent, bInValue);
		return true;
	}

	static bool SetComponentOutputMesh(UUAFComponent* InComponent, USkeletalMeshComponent* InMesh)
	{
		FStructProperty* Property = FindFProperty<FStructProperty>(UUAFComponent::StaticClass(), TEXT("OutputComponent"));
		if (Property == nullptr || Property->Struct != FComponentReference::StaticStruct())
		{
			return false;
		}
		FComponentReference* Reference = Property->ContainerPtrToValuePtr<FComponentReference>(InComponent);
		Reference->OverrideComponent = InMesh;
		return true;
	}

TEST_CLASS(FUAFSystemsTests, "Animation.UAF.Coverage.Systems")
{
	TArray<UObject*> Assets;
	FCoverageGameWorld World;

	AFTER_EACH()
	{
		World.Destroy();
		DeleteAssets(Assets);
		UE::UAF::Tests::FUtils::CleanupAfterTests();
	}

	UUAFSystem* BuildCounter(const TCHAR* InName, float InStep, FString* OutAddNodeName = nullptr)
	{
		FCounterSystem Counter;
		const FString Error = BuildCounterSystem(InName, InStep, Counter);
		if (!Error.IsEmpty())
		{
			ReportFailure(Error);
			return nullptr;
		}
		Assets.Add(Counter.System);
		if (OutAddNodeName)
		{
			*OutAddNodeName = Counter.AddNodeName;
		}
		return Counter.System;
	}

	void ReportFailure(const FString& InError)
	{
		TestRunner->AddError(InError);
	}



	// CovID: G1-073 - Events run in the tick group fixed by their type even when renamed; End Tick Group is honoured
	TEST_METHOD(RenamedEvent_KeepsTickGroup_EndTickGroupHonoured)
	{
		UUAFSystem* System = Track(CreateSystem(TEXT("SYS_CovTickGroups")));
		ASSERT_THAT(IsNotNull(AddFloat(System, TEXT("X"), TEXT("0.0"), EUAFVariableScope::Internal)));
		URigVMController* Controller = GetMainController(System);
		URigVMUnitNode* PrePhysics = FindEventNode(Controller->GetGraph(), FRigUnit_AnimNextPrePhysicsEvent::StaticStruct());
		URigVMUnitNode* PostPhysics = Controller->AddUnitNodeFromStructPath(FRigUnit_AnimNextPostPhysicsEvent::StaticStruct()->GetPathName(), TEXT("Execute"), FVector2D(0, 400), FString(), false);
		ASSERT_THAT(IsTrue(PrePhysics != nullptr && PostPhysics != nullptr));
		CA_ASSUME(PrePhysics != nullptr && PostPhysics != nullptr);

		// Rename the PostPhysics event to "Early" and give both events an explicit end tick group
		ASSERT_THAT(IsTrue(Controller->SetPinDefaultValue(PostPhysics->GetName() + TEXT(".Name"), TEXT("Early"), true, false)));
		ASSERT_THAT(IsTrue(Controller->SetPinDefaultValue(PostPhysics->GetName() + TEXT(".EndTickGroup"), TEXT("TG_PostUpdateWork"), true, false)));
		ASSERT_THAT(IsTrue(Controller->SetPinDefaultValue(PrePhysics->GetName() + TEXT(".EndTickGroup"), TEXT("TG_PostPhysics"), true, false)));

		// Give each event a body so both are implemented
		for (URigVMUnitNode* Event : { PrePhysics, PostPhysics })
		{
			URigVMVariableNode* Set = Controller->AddVariableNode(TEXT("X"), TEXT("float"), nullptr, false, TEXT("1.0"), FVector2D(300, 0), FString(), false);
			ASSERT_THAT(IsNotNull(Set));
			ASSERT_THAT(IsTrue(Controller->AddLink(Event->GetName() + TEXT(".ExecuteContext"), Set->GetName() + TEXT(".ExecuteContext"), false)));
		}
		Recompile(System);
		ASSERT_THAT(AreEqual(EAnimNextRigVMAssetState::CompiledWithSuccess, CompileState(System)));

		ASSERT_THAT(IsTrue(World.Create(TEXT("CovTickGroupWorld"))));
		AActor* Actor = nullptr;
		UUAFComponent* Component = SpawnUAFActor(World.World, System, true, Actor);
		ASSERT_THAT(IsNotNull(Component));

		const FTickFunction* Early = Component->FindTickFunction(TEXT("Early"));
		ASSERT_THAT(IsNotNull(Early, TEXT("The renamed event must register a tick function under its new name")));
		ASSERT_THAT(IsNull(Component->FindTickFunction(FRigUnit_AnimNextPostPhysicsEvent::DefaultEventName), TEXT("The old event name must not register")));
		ASSERT_THAT(AreEqual(static_cast<int32>(TG_PostPhysics), static_cast<int32>(Early->TickGroup.GetValue()), TEXT("Renaming does not move the event out of its type's tick group")));
		ASSERT_THAT(AreEqual(static_cast<int32>(TG_PostUpdateWork), static_cast<int32>(Early->EndTickGroup.GetValue()), TEXT("End Tick Group is honoured")));

		const FTickFunction* Pre = Component->FindTickFunction(FRigUnit_AnimNextPrePhysicsEvent::DefaultEventName);
		ASSERT_THAT(IsNotNull(Pre));
		ASSERT_THAT(AreEqual(static_cast<int32>(TG_PrePhysics), static_cast<int32>(Pre->TickGroup.GetValue())));
		ASSERT_THAT(AreEqual(static_cast<int32>(TG_PostPhysics), static_cast<int32>(Pre->EndTickGroup.GetValue())));
	}

	// CovID: G1-075 - Adding a second begin-execution event of the same type does not create a duplicate
	// Initialize (can only exist once) returns the existing node with an error; a second PostPhysics is refused
	// ("An event named ... already exists"), so no duplicate reaches the graph. UI paste is not driven here.
	TEST_METHOD(DuplicateEventNode_NotAddedTwice)
	{
		UUAFSystem* System = Track(CreateSystem(TEXT("SYS_CovDuplicateEvent")));
		URigVMController* Controller = GetMainController(System);
		URigVMGraph* Graph = Controller->GetGraph();
		URigVMUnitNode* Initialize = FindEventNode(Graph, FRigUnit_AnimNextInitializeEvent::StaticStruct());
		ASSERT_THAT(IsNotNull(Initialize));

		TestRunner->AddExpectedError(TEXT("can only contain one single"), EAutomationExpectedErrorFlags::Contains, 0);
		URigVMUnitNode* SecondInitialize = Controller->AddUnitNode(FRigUnit_AnimNextInitializeEvent::StaticStruct(), FRigVMStruct::ExecuteName, FVector2D(0, 600), FString(), false);
		ASSERT_THAT(IsTrue(SecondInitialize == Initialize, TEXT("A second Initialize add returns the existing node")));
		ASSERT_THAT(AreEqual(1, CountUnitNodes(Graph, FRigUnit_AnimNextInitializeEvent::StaticStruct())));

		URigVMUnitNode* PostPhysics = Controller->AddUnitNode(FRigUnit_AnimNextPostPhysicsEvent::StaticStruct(), FRigVMStruct::ExecuteName, FVector2D(0, 800), FString(), false);
		ASSERT_THAT(IsNotNull(PostPhysics));
		TestRunner->AddExpectedError(TEXT("already exists"), EAutomationExpectedErrorFlags::Contains, 0);
		URigVMUnitNode* SecondPostPhysics = Controller->AddUnitNode(FRigUnit_AnimNextPostPhysicsEvent::StaticStruct(), FRigVMStruct::ExecuteName, FVector2D(0, 1000), FString(), false);
		ASSERT_THAT(IsTrue(SecondPostPhysics == nullptr || SecondPostPhysics == PostPhysics, TEXT("A second PostPhysics event must not be created")));
		ASSERT_THAT(AreEqual(1, CountUnitNodes(Graph, FRigUnit_AnimNextPostPhysicsEvent::StaticStruct())));

		Recompile(System);
		ASSERT_THAT(AreEqual(EAnimNextRigVMAssetState::CompiledWithSuccess, CompileState(System)));
	}

	template<typename T>
	T* Track(T* InAsset)
	{
		Assets.Add(InAsset);
		return InAsset;
	}

	// Spawns a character whose own mesh is the UAF output unless InOutputMesh redirects it
	UUAFComponent* SpawnCharacterWithUAF(UUAFSystem* InSystem, bool bInDependencySetting, bool bInRedirectOutput, ACharacter*& OutCharacter)
	{
		OutCharacter = World.World->SpawnActor<ACharacter>();
		if (OutCharacter == nullptr)
		{
			return nullptr;
		}
		OutCharacter->GetMesh()->SetSkeletalMesh(LoadTestSkeletalMesh());
		OutCharacter->GetMesh()->bEnableAnimation = false;

		UUAFComponent* Component = NewObject<UUAFComponent>(OutCharacter, TEXT("UAF"));
		Component->SetAsset(TInstancedStruct<FUAFSystemFactoryAsset>::Make<FUAFSystemFactoryAsset_System>(InSystem));
		if (!SetComponentBool(Component, TEXT("bSetupCharacterMovementDependency"), bInDependencySetting))
		{
			ReportFailure(TEXT("bSetupCharacterMovementDependency not found"));
		}
		if (bInRedirectOutput)
		{
			USkeletalMeshComponent* OtherMesh = NewObject<USkeletalMeshComponent>(OutCharacter, TEXT("OtherMesh"));
			OtherMesh->SetSkeletalMesh(LoadTestSkeletalMesh());
			OtherMesh->bEnableAnimation = false;
			OtherMesh->SetupAttachment(OutCharacter->GetRootComponent());
			OutCharacter->AddInstanceComponent(OtherMesh);
			OtherMesh->RegisterComponent();
			if (!SetComponentOutputMesh(Component, OtherMesh))
			{
				ReportFailure(TEXT("OutputComponent not found"));
			}
		}
		OutCharacter->AddInstanceComponent(Component);
		Component->RegisterComponent();
		return Component;
	}

	// CovID: G1-066 - Auto tick-after-CMC only when the output is the Character's own mesh (and the setting is on)
	TEST_METHOD(CharacterMovementDependency_OnlyForOwnMeshWithSettingOn)
	{
		UUAFSystem* System = BuildCounter(TEXT("SYS_CovCMC"), 1.0f);
		ASSERT_THAT(IsNotNull(System));
		ASSERT_THAT(IsTrue(World.Create(TEXT("CovCMCWorld"))));
		const FName FirstEvent = FRigUnit_AnimNextPrePhysicsEvent::DefaultEventName;

		ACharacter* Character = nullptr;
		UUAFComponent* OwnMesh = SpawnCharacterWithUAF(System, true, false, Character);
		ASSERT_THAT(IsNotNull(OwnMesh));
		ASSERT_THAT(IsTrue(HasPrerequisite(OwnMesh->FindTickFunction(FirstEvent), Character->GetCharacterMovement()->PrimaryComponentTick),
			TEXT("Writing the character's own mesh: the UAF tick must depend on the CMC")));

		UUAFComponent* OtherMesh = SpawnCharacterWithUAF(System, true, true, Character);
		ASSERT_THAT(IsNotNull(OtherMesh));
		ASSERT_THAT(IsNotNull(OtherMesh->FindTickFunction(FirstEvent)));
		ASSERT_THAT(IsFalse(HasPrerequisite(OtherMesh->FindTickFunction(FirstEvent), Character->GetCharacterMovement()->PrimaryComponentTick),
			TEXT("Writing a different mesh: no CMC prerequisite")));

		UUAFComponent* SettingOff = SpawnCharacterWithUAF(System, false, false, Character);
		ASSERT_THAT(IsNotNull(SettingOff));
		ASSERT_THAT(IsNotNull(SettingOff->FindTickFunction(FirstEvent)));
		ASSERT_THAT(IsFalse(HasPrerequisite(SettingOff->FindTickFunction(FirstEvent), Character->GetCharacterMovement()->PrimaryComponentTick),
			TEXT("Setting off: no CMC prerequisite")));
	}

	// Spawns a counter runner with an explicit init method; bActivate mirrors BeginPlay activating it
	UUAFComponent* SpawnCounter(UWorld* InWorld, UUAFSystem* InSystem, EAnimNextModuleInitMethod InMethod, bool bInActivate)
	{
		AActor* Actor = InWorld->SpawnActor<AActor>();
		// The component outputs to a mesh; UAF writes the pose, so the mesh must not be anim-BP driven
		USkeletalMeshComponent* Mesh = NewObject<USkeletalMeshComponent>(Actor, TEXT("Mesh"));
		Mesh->SetSkeletalMesh(LoadTestSkeletalMesh());
		Mesh->bEnableAnimation = false;
		Actor->SetRootComponent(Mesh);
		Actor->AddInstanceComponent(Mesh);
		Mesh->RegisterComponent();
		UUAFComponent* Component = NewObject<UUAFComponent>(Actor, TEXT("UAF"));
		Component->SetAsset(TInstancedStruct<FUAFSystemFactoryAsset>::Make<FUAFSystemFactoryAsset_System>(InSystem));
		if (!SetComponentInitMethod(Component, InMethod))
		{
			ReportFailure(TEXT("InitMethod property not found"));
		}
		Actor->AddInstanceComponent(Component);
		Component->RegisterComponent();
		if (bInActivate)
		{
			static_cast<UActorComponent*>(Component)->Activate();
		}
		return Component;
	}

	// CovID: G1-064 - Init Method: default 'Initialize and pause in editor' runs in game; Initialize and Pause poses once and freezes
	// The editor-viewport half (level-placed actor, no PIE) is approximated with Initialize And Pause, which takes the same
	// first-update-then-disable path (ModuleTickFunction.cpp) that InitializeAndPauseInEditor takes in an Editor world.
	TEST_METHOD(InitMethod_PauseFreezesAfterFirstUpdate_DefaultRunsInGame)
	{
		UUAFSystem* System = BuildCounter(TEXT("SYS_CovInitMethod"), 1.0f);
		ASSERT_THAT(IsNotNull(System));
		ASSERT_THAT(IsTrue(World.Create(TEXT("CovInitMethodWorld"))));

		UUAFComponent* Default = SpawnCounter(World.World, System, EAnimNextModuleInitMethod::InitializeAndPauseInEditor, true);
		UUAFComponent* Paused = SpawnCounter(World.World, System, EAnimNextModuleInitMethod::InitializeAndPause, true);
		UUAFComponent* Running = SpawnCounter(World.World, System, EAnimNextModuleInitMethod::InitializeAndRun, true);
		World.Tick(6);

		const float DefaultCount = ReadOutputFloat(Default, TEXT("Out"), System);
		const float PausedCount = ReadOutputFloat(Paused, TEXT("Out"), System);
		const float RunningCount = ReadOutputFloat(Running, TEXT("Out"), System);
		ASSERT_THAT(IsTrue(RunningCount >= 5.0f, *FString::Printf(TEXT("InitializeAndRun must keep updating, Out=%f"), RunningCount)));
		ASSERT_THAT(IsNear(RunningCount, DefaultCount, 0.5f, TEXT("InitializeAndPauseInEditor runs like InitializeAndRun outside the editor world")));
		ASSERT_THAT(IsNear(1.0f, PausedCount, 0.01f, TEXT("InitializeAndPause performs exactly one update then freezes")));

		World.Tick(3);
		ASSERT_THAT(IsNear(1.0f, ReadOutputFloat(Paused, TEXT("Out"), System), 0.01f, TEXT("A paused system stays frozen")));
		ASSERT_THAT(IsTrue(ReadOutputFloat(Running, TEXT("Out"), System) > RunningCount));
	}

	// CovID: G1-036 - Input values live on the component: survive System recompile and a System swap sharing the same SV
	TEST_METHOD(InputValues_SurviveRecompileAndSystemSwap)
	{
		UUAFSharedVariables* Loco = Track(CreateSharedVariables(TEXT("SV_CovLoco")));
		ASSERT_THAT(IsNotNull(AddFloat(Loco, TEXT("Gait"), TEXT("0.0"), EUAFVariableScope::Input)));
		Recompile(Loco);

		UUAFSystem* SystemA = Track(CreateSystem(TEXT("SYS_CovSwapA")));
		ASSERT_THAT(IsNotNull(AddFloat(SystemA, TEXT("OnlyA"), TEXT("5.0"), EUAFVariableScope::Input)));
		ASSERT_THAT(IsNotNull(UAFTestsUtilities::AddSharedVariables(SystemA, Loco)));
		Recompile(SystemA);
		UUAFSystem* SystemB = Track(CreateSystem(TEXT("SYS_CovSwapB")));
		ASSERT_THAT(IsNotNull(AddFloat(SystemB, TEXT("OnlyB"), TEXT("9.0"), EUAFVariableScope::Input)));
		ASSERT_THAT(IsNotNull(UAFTestsUtilities::AddSharedVariables(SystemB, Loco)));
		Recompile(SystemB);

		ASSERT_THAT(IsTrue(World.Create(TEXT("CovSwapWorld"))));
		AActor* Actor = nullptr;
		UUAFComponent* Component = SpawnUAFActor(World.World, SystemA, true, Actor);
		ASSERT_THAT(IsNotNull(Component));

		const FUAFInputVariableReference Gait = FUAFInputVariableReference::FromName(TEXT("Gait"), Loco);
		const FUAFInputVariableReference OnlyA = FUAFInputVariableReference::FromName(TEXT("OnlyA"), SystemA);
		const FUAFInputVariableReference OnlyB = FUAFInputVariableReference::FromName(TEXT("OnlyB"), SystemB);
		ASSERT_THAT(IsTrue(Component->SetVariable(Gait, 2.0f)));
		ASSERT_THAT(IsTrue(Component->SetVariable(OnlyA, 7.0f)));
		World.Tick(2);

		// Recompile the running System
		Recompile(SystemA);
		World.Tick(2);
		float Value = 0.0f;
		ASSERT_THAT(IsTrue(Component->GetVariable(Gait, Value)));
		ASSERT_THAT(IsNear(2.0f, Value, UE_KINDA_SMALL_NUMBER, TEXT("Gait survives a recompile of the running System")));
		ASSERT_THAT(IsTrue(Component->GetVariable(OnlyA, Value)));
		ASSERT_THAT(IsNear(7.0f, Value, UE_KINDA_SMALL_NUMBER, TEXT("The System's own Input survives its recompile")));

		// Swap the component to SYS_B, which imports the same SV_Loco
		Component->UnregisterComponent();
		Component->SetAsset(TInstancedStruct<FUAFSystemFactoryAsset>::Make<FUAFSystemFactoryAsset_System>(SystemB));
		Component->RegisterComponent();
		static_cast<UActorComponent*>(Component)->Activate();
		ASSERT_THAT(IsTrue(Component->GetSystemReference().IsValid()));
		World.Tick(2);
		Value = 0.0f;
		ASSERT_THAT(IsTrue(Component->GetVariable(Gait, Value)));
		ASSERT_THAT(IsNear(2.0f, Value, UE_KINDA_SMALL_NUMBER, TEXT("Gait survives a swap to a System sharing SV_Loco")));
		ASSERT_THAT(IsTrue(Component->GetVariable(OnlyB, Value)));
		ASSERT_THAT(IsNear(9.0f, Value, UE_KINDA_SMALL_NUMBER, TEXT("Non-shared Inputs of the new System start at their defaults")));
		// The component's root input context is kept across swaps by design (AnimNextComponent.h InputVariableContext), so the
		// old System's own Input value is still held there; it is simply not part of SYS_B.
	}

	// CovID: G1-092 - Compiling a System while it runs re-initialises the running copies: every runner picks up the edit, Inputs carry over
	TEST_METHOD(LiveRecompile_RunningCopiesPickUpEdit_InputsCarried)
	{
		FString AddNodeName;
		UUAFSystem* System = BuildCounter(TEXT("SYS_CovLiveRecompile"), 1.0f, &AddNodeName);
		ASSERT_THAT(IsNotNull(System));
		ASSERT_THAT(IsNotNull(AddFloat(System, TEXT("In"), TEXT("0.0"), EUAFVariableScope::Input)));
		Recompile(System);
		ASSERT_THAT(AreEqual(EAnimNextRigVMAssetState::CompiledWithSuccess, CompileState(System)));

		ASSERT_THAT(IsTrue(World.Create(TEXT("CovLiveRecompileWorld"))));
		TArray<UUAFComponent*> Runners;
		const FUAFInputVariableReference In = FUAFInputVariableReference::FromName(TEXT("In"), System);
		for (int32 Index = 0; Index < 3; ++Index)
		{
			AActor* Actor = nullptr;
			UUAFComponent* Component = SpawnUAFActor(World.World, System, true, Actor);
			ASSERT_THAT(IsNotNull(Component));
			ASSERT_THAT(IsTrue(Component->SetVariable(In, 40.0f + Index)));
			Runners.Add(Component);
		}
		World.Tick(3);
		for (UUAFComponent* Runner : Runners)
		{
			const float Before = ReadOutputFloat(Runner, TEXT("Out"), System);
			World.Tick(1);
			ASSERT_THAT(IsNear(1.0f, ReadOutputFloat(Runner, TEXT("Out"), System) - Before, 0.01f, TEXT("Step 1 before the edit")));
		}

		// Edit the graph (step 1 -> 10) and compile while the runners are live
		ASSERT_THAT(IsTrue(GetMainController(System)->SetPinDefaultValue(AddNodeName + TEXT(".B"), TEXT("10.0"), true, false)));
		Recompile(System);
		ASSERT_THAT(AreEqual(EAnimNextRigVMAssetState::CompiledWithSuccess, CompileState(System)));
		World.Tick(2);

		for (int32 Index = 0; Index < Runners.Num(); ++Index)
		{
			UUAFComponent* Runner = Runners[Index];
			ASSERT_THAT(IsTrue(Runner->GetSystemReference().IsValid(), TEXT("The runner survives the recompile")));
			const float Before = ReadOutputFloat(Runner, TEXT("Out"), System);
			World.Tick(1);
			const float After = ReadOutputFloat(Runner, TEXT("Out"), System);
			ASSERT_THAT(IsNear(10.0f, After - Before, 0.01f, *FString::Printf(TEXT("Runner %d did not pick up the edit (before %f after %f)"), Index, Before, After)));
			float InValue = 0.0f;
			ASSERT_THAT(IsTrue(Runner->GetVariable(In, InValue)));
			ASSERT_THAT(IsNear(40.0f + Index, InValue, UE_KINDA_SMALL_NUMBER, TEXT("Inputs carry over the live recompile")));
		}
	}
};

} // namespace UE::UAF::Coverage::Systems

#endif // WITH_EDITOR
#endif // WITH_DEV_AUTOMATION_TESTS
