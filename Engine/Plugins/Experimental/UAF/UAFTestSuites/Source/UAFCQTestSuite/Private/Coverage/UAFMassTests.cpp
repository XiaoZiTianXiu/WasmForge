// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

// Coverage tests for UAF Mass integration (UAFMass), on a game world's Mass entity manager.
// The UAFMass fragment/processor types are private to their module, so they are reached through reflection.
// Each test System prints a marker from its PrePhysics event; the marker lines in the log are how an evaluation
// is observed from outside (Mass hosts no output adapter and the fragment's FSystemReference is not accessible).

#if WITH_DEV_AUTOMATION_TESTS && WITH_EDITOR

#include "UAFCoverageCommon.h"

#include "CQTest.h"
#include "UAFPoseSearchTestTypes.h"

// Streams that predate the MassCore module have these headers in MassEntity, under their old names
#if __has_include("Mass/EntityManager.h")
#include "Mass/EntityManager.h"
#include "Mass/Executor.h"
#include "Mass/ProcessingContext.h"
#include "Mass/Processor.h"
#else
#include "MassEntityManager.h"
#include "MassExecutor.h"
#include "MassProcessingContext.h"
#include "MassProcessor.h"
#endif
#include "MassEntitySubsystem.h"
#include "MassProcessingPhaseManager.h"
#include "MassSimulationSubsystem.h"
#include "AnimNextTest.h"
#include "UObject/ReferenceChainSearch.h"
#include "Module/AnimNextModule_EditorData.h"
#include "Module/RigVMTrait_ModuleEventDependency.h"
#include "MassCharacterTrajectoryFragments.h"
#include "Fragments/MassUAFComponentFragment.h"
#include "Variables/UAFInputVariableReference.h"
#include "Variables/AnimNextSharedVariables.h"
#include "Variables/AnimNextSharedVariablesFactory.h"

namespace UE::UAF::Coverage::Mass
{
	using namespace UE::UAF::Coverage::PoseSearchHarness;

	// Logged by a Mover Toggle Root Motion unit that has no Mover component: one line per evaluation of the System
	static const TCHAR* EvalMarker = TEXT("Could not toggle root motion - No valid mover component provided");

	// A System whose PrePhysics event runs a unit that logs EvalMarker every time it executes
	static UUAFSystem* MakeMarkerSystem()
	{
		UUAFSystem* System = Cast<UUAFSystem>(UAFTestsUtilities::CreateFactoryObject(NewObject<UUAFSystemFactory>(GetTransientPackage()), UUAFSystem::StaticClass()));
		if (System == nullptr)
		{
			return nullptr;
		}
		IRigVMClientHost* ClientHost = Cast<IRigVMClientHost>(UE::UAF::UncookedOnly::FUtils::GetEditorData(System));
		URigVMGraph* Graph = ClientHost->GetControllerByName(TEXT("RigVMGraph"))->GetGraph();
		UEdGraph* EdGraph = Cast<UEdGraph>(ClientHost->GetEditorObjectForRigVMGraph(Graph));
		TArray<UEdGraphPin*> FromPins;
		UEdGraphNode* Marker = UAFTestsUtilities::AddUnitNode(EdGraph, TEXT("/Script/MoverAnimNext.RigUnit_MoverToggleRootMotion"), FromPins, FVector2f(300.f, 0.f));
		if (Marker == nullptr
			|| !UAFTestsUtilities::AddLink(System, TEXT("RigUnit_AnimNextPrePhysicsEvent.ExecuteContext"), Marker->GetFName().ToString() + TEXT(".ExecuteContext")))
		{
			return nullptr;
		}
		UUAFRigVMAssetLibrary::RecompileVM(System);
		return System;
	}

	static FInstancedStruct MakeUAFFragment(const UUAFSystem* InSystem)
	{
		FInstancedStruct Fragment;
		const UScriptStruct* FragmentStruct = FindStruct(TEXT("/Script/UAFMass.MassUAFFragment"));
		if (FragmentStruct)
		{
			Fragment.InitializeAs(FragmentStruct);
			if (TInstancedStruct<FUAFSystemFactoryAsset>* Asset = UE::UAF::Coverage::PoseSearchHarness::StructMember<TInstancedStruct<FUAFSystemFactoryAsset>>(FragmentStruct, Fragment.GetMutableMemory(), TEXT("Asset")))
			{
				*Asset = TInstancedStruct<FUAFSystemFactoryAsset>::Make<FUAFSystemFactoryAsset_System>(InSystem);
			}
		}
		return Fragment;
	}

	static UMassProcessor* MakeProcessor(const TCHAR* InClassPath, FMassEntityManager& InEntityManager)
	{
		UClass* ProcessorClass = FindObject<UClass>(nullptr, InClassPath);
		if (ProcessorClass == nullptr)
		{
			return nullptr;
		}
		UMassProcessor* Processor = NewObject<UMassProcessor>(GetTransientPackage(), ProcessorClass);
		Processor->CallInitialize(Processor, InEntityManager.AsShared());
		return Processor;
	}
}

TEST_CLASS(FUAFMassTests, "Animation.UAF.Coverage.Mass")
{
	FActorTestSpawner Spawner;
	// Factory-created assets (and their packages) are RF_Standalone: released in AFTER_EACH so they do not pile up
	TArray<TWeakObjectPtr<UObject>> FactoryAssets;

	AFTER_EACH()
	{
		for (const TWeakObjectPtr<UObject>& Asset : FactoryAssets)
		{
			if (UObject* Object = Asset.Get())
			{
				Object->ClearFlags(RF_Standalone);
				Object->GetPackage()->ClearFlags(RF_Standalone);
			}
		}
		FactoryAssets.Reset();
		CollectGarbage(GARBAGE_COLLECTION_KEEPFLAGS);
	}

	template<typename T>
	T* TrackFactoryAsset(T* InAsset)
	{
		if (InAsset)
		{
			FactoryAssets.Add(InAsset);
		}
		return InAsset;
	}

	FMassEntityManager* GetEntityManager()
	{
		UMassEntitySubsystem* EntitySubsystem = Spawner.GetWorld().GetSubsystem<UMassEntitySubsystem>();
		return EntitySubsystem ? &EntitySubsystem->GetMutableEntityManager() : nullptr;
	}

	// CovID: G4-102 - MassUAFProcessor evaluates every entity's UAF System once per execution
	TEST_METHOD(MassUAFProcessor_EvaluatesEachEntitySystemOncePerExecution)
	{
		using namespace UE::UAF::Coverage::Mass;

		FMassEntityManager* EntityManager = GetEntityManager();
		ASSERT_THAT(IsNotNull(EntityManager));
		UUAFSystem* System = TrackFactoryAsset(MakeMarkerSystem());
		ASSERT_THAT(IsNotNull(System));

		const FInstancedStruct Fragment = MakeUAFFragment(System);
		ASSERT_THAT(IsTrue(Fragment.IsValid()));

		// Creating the entities runs UMassUAFInitializer (observer), which creates one System instance per entity
		TArray<FMassEntityHandle> Entities;
		for (int32 Index = 0; Index < 3; ++Index)
		{
			Entities.Add(EntityManager->CreateEntity(MakeArrayView(&Fragment, 1)));
			ASSERT_THAT(IsTrue(EntityManager->IsEntityValid(Entities.Last())));
		}

		UMassProcessor* Processor = MakeProcessor(TEXT("/Script/UAFMass.MassUAFProcessor"), *EntityManager);
		ASSERT_THAT(IsNotNull(Processor));

		TestRunner->AddExpectedMessagePlain(EvalMarker, ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, 0);
		FLogCapture Capture(NAME_None, ELogVerbosity::VeryVerbose);
		for (int32 Run = 0; Run < 2; ++Run)
		{
			UE::Mass::FProcessingContext ProcessingContext(*EntityManager, UE::UAF::Coverage::DefaultTickDelta);
			UE::Mass::Executor::Run(*Processor, ProcessingContext);
		}
		// 3 entities x 2 executions, each running the System's PrePhysics event
		ASSERT_THAT(AreEqual(6, Capture.CountContaining(EvalMarker)));

		EntityManager->BatchDestroyEntities(Entities);
	}

	// CovID: G4-103 - Spawn/despawn lifecycle: UAF instances are released on despawn (no growth over 20 cycles of 500)
	TEST_METHOD(SpawnDespawnCycles_ReleaseEveryUAFInstance)
	{
		using namespace UE::UAF::Coverage::Mass;

		FMassEntityManager* EntityManager = GetEntityManager();
		ASSERT_THAT(IsNotNull(EntityManager));
		UUAFSystem* System = TrackFactoryAsset(MakeMarkerSystem());
		ASSERT_THAT(IsNotNull(System));
		UMassProcessor* Processor = MakeProcessor(TEXT("/Script/UAFMass.MassUAFProcessor"), *EntityManager);
		ASSERT_THAT(IsNotNull(Processor));

		{
			const FInstancedStruct Fragment = MakeUAFFragment(System);
			for (int32 Cycle = 0; Cycle < 20; ++Cycle)
			{
				TArray<FMassEntityHandle> Entities;
				Entities.Reserve(500);
				for (int32 Index = 0; Index < 500; ++Index)
				{
					Entities.Add(EntityManager->CreateEntity(MakeArrayView(&Fragment, 1)));
				}
				for (const FMassEntityHandle& Entity : Entities)
				{
					ASSERT_THAT(IsTrue(EntityManager->IsEntityValid(Entity)));
				}

				// Destroying runs UMassUAFDestructor (observer), which resets each entity's System reference
				EntityManager->BatchDestroyEntities(Entities);
				for (const FMassEntityHandle& Entity : Entities)
				{
					ASSERT_THAT(IsFalse(EntityManager->IsEntityValid(Entity)));
				}
			}
		}

		// Nothing is left to evaluate
		{
			FLogCapture Capture(NAME_None, ELogVerbosity::VeryVerbose);
			UE::Mass::FProcessingContext ProcessingContext(*EntityManager, UE::UAF::Coverage::DefaultTickDelta);
			UE::Mass::Executor::Run(*Processor, ProcessingContext);
			ASSERT_THAT(AreEqual(0, Capture.CountContaining(EvalMarker)));
		}

		// No dangling instances: once the pool has flushed, nothing keeps the System asset alive
		for (int32 Frame = 0; Frame < 3; ++Frame)
		{
			++GFrameCounter;
			Spawner.GetWorld().Tick(LEVELTICK_All, UE::UAF::Coverage::DefaultTickDelta);
		}
		TWeakObjectPtr<UUAFSystem> WeakSystem = System;
		System->ClearFlags(RF_Standalone);
		System->GetPackage()->ClearFlags(RF_Standalone);
		System = nullptr;
		Processor = nullptr;
		UE::UAF::Tests::FUtils::CleanupAfterTests();
		if (WeakSystem.IsValid())
		{
			// Prints the chain that keeps the System alive, to tell a leaked instance from an unrelated holder
			FReferenceChainSearch Search(WeakSystem.Get(), EReferenceChainSearchMode::Shortest | EReferenceChainSearchMode::PrintResults);
		}
		ASSERT_THAT(IsFalse(WeakSystem.IsValid()));
	}

	// CovID: G4-105 - Mass Phase Processor dependency orders the UAF event after the configured Mass phase
	TEST_METHOD(MassPhaseDependency_OrdersUAFEventAfterTheMassPhase)
	{
		using namespace UE::UAF::Coverage::Mass;

		UUAFSystem* System = TrackFactoryAsset(MakeMarkerSystem());
		ASSERT_THAT(IsNotNull(System));

		// Author the dependency on the System (editor data), then recompile so the runtime asset carries it
		UUAFSystem_EditorData* EditorData = Cast<UUAFSystem_EditorData>(UE::UAF::UncookedOnly::FUtils::GetEditorData(System));
		ASSERT_THAT(IsNotNull(EditorData));
		const FArrayProperty* DependenciesProperty = CastField<FArrayProperty>(UUAFSystem_EditorData::StaticClass()->FindPropertyByName(TEXT("Dependencies")));
		ASSERT_THAT(IsNotNull(DependenciesProperty));
		TArray<TInstancedStruct<FRigVMTrait_ModuleEventDependency>>* Dependencies =
			DependenciesProperty->ContainerPtrToValuePtr<TArray<TInstancedStruct<FRigVMTrait_ModuleEventDependency>>>(EditorData);
		const UScriptStruct* TraitStruct = FindStruct(TEXT("/Script/UAFMass.RigVMTrait_ModuleEventDependency_MassPhaseProcessor"));
		ASSERT_THAT(IsNotNull(TraitStruct));
		TInstancedStruct<FRigVMTrait_ModuleEventDependency>& Dependency = Dependencies->AddDefaulted_GetRef();
		Dependency.InitializeAsScriptStruct(TraitStruct);
		FRigVMTrait_ModuleEventDependency& DependencyBase = *reinterpret_cast<FRigVMTrait_ModuleEventDependency*>(Dependency.GetMutableMemory());
		DependencyBase.EventName = FRigUnit_AnimNextPrePhysicsEvent::DefaultEventName;
		DependencyBase.Ordering = EAnimNextModuleEventDependencyOrdering::Before;
		if (EMassProcessingPhase* Phase = UE::UAF::Coverage::PoseSearchHarness::StructMember<EMassProcessingPhase>(TraitStruct, Dependency.GetMutableMemory(), TEXT("DependentMassPhase")))
		{
			*Phase = EMassProcessingPhase::PrePhysics;
		}
		UUAFRigVMAssetLibrary::RecompileVM(System);

		// The UAF component's own world provides the Mass simulation; it is normally started on world BeginPlay,
		// which registers the phase tick functions the dependency attaches to
		FSystemRunner Runner;
		UMassSimulationSubsystem* Simulation = nullptr;
		ASSERT_THAT(AreEqual(FString(), Runner.Start(System, [&Simulation](AActor& InActor)
		{
			Simulation = InActor.GetWorld()->GetSubsystem<UMassSimulationSubsystem>();
			if (Simulation && !Simulation->IsSimulationStarted())
			{
				// World BeginPlay is what starts the Mass simulation (UMassSimulationSubsystem::OnWorldBeginPlay)
				InActor.GetWorld()->BeginPlay();
			}
		})));
		ASSERT_THAT(IsNotNull(Simulation));
		ASSERT_THAT(IsTrue(Simulation->IsSimulationStarted()));
		const FTickFunction& PhaseTick = Simulation->GetMutablePhaseManager().GetProcessingPhaseTickFunction(EMassProcessingPhase::PrePhysics);
		const FTickFunction* EventTick = Runner.Component->FindTickFunction(FRigUnit_AnimNextPrePhysicsEvent::DefaultEventName);
		ASSERT_THAT(IsNotNull(EventTick));

		bool bPhaseIsPrerequisite = false;
		for (const FTickPrerequisite& Prerequisite : const_cast<FTickFunction*>(EventTick)->GetPrerequisites())
		{
			bPhaseIsPrerequisite |= Prerequisite.Get() == &PhaseTick;
		}
		// "Before" ordering: the Mass phase tick is a prerequisite of the UAF event tick, so it runs first every frame
		ASSERT_THAT(IsTrue(bPhaseIsPrerequisite));

		// And the System still evaluates every frame with the dependency in place
		TestRunner->AddExpectedMessagePlain(EvalMarker, ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, 0);
		FLogCapture Capture(NAME_None, ELogVerbosity::VeryVerbose);
		for (int32 Frame = 0; Frame < 3; ++Frame)
		{
			Runner.Tick(UE::UAF::Coverage::DefaultTickDelta);
		}
		ASSERT_THAT(AreEqual(3, Capture.CountContaining(EvalMarker)));
	}

	// CovID: G4-104 - CharacterTrajectoryToUAFProcessor writes the entity's trajectory fragment into its UAF component's variables
	TEST_METHOD(CharacterTrajectoryToUAF_WritesTheFragmentIntoTheComponentVariables)
	{
		using namespace UE::UAF::Coverage::Mass;

		FMassEntityManager* EntityManager = GetEntityManager();
		ASSERT_THAT(IsNotNull(EntityManager));

		// The processor writes by name (FCharacterTrajectoryUAFData defaults) into Input variables of the component's System
		UUAFSharedVariables* Variables = TrackFactoryAsset(Cast<UUAFSharedVariables>(UAFTestsUtilities::CreateFactoryObject(NewObject<UUAFSharedVariablesFactory>(GetTransientPackage()), UUAFSharedVariables::StaticClass())));
		ASSERT_THAT(IsNotNull(Variables));
		auto AddInput = [Variables](const FAnimNextParamType& InType, const TCHAR* InName)
		{
			UAnimNextVariableEntry* Entry = UAFTestsUtilities::AddVariable(Variables, InType, InName, FString());
			if (Entry)
			{
				IUAFRigVMVariableInterface* VariableInterface = Entry;
				VariableInterface->SetVariableScope(EUAFVariableScope::Input, false);
			}
			return Entry != nullptr;
		};
		ASSERT_THAT(IsTrue(AddInput(StructParamType(TEXT("/Script/Engine.TransformTrajectory")), TEXT("Trajectory"))));
		ASSERT_THAT(IsTrue(AddInput(FAnimNextParamType::GetType<FQuat>(), TEXT("TargetOrientation"))));
		ASSERT_THAT(IsTrue(AddInput(FAnimNextParamType::GetType<FTransform>(), TEXT("MeshWorldTransform"))));
		ASSERT_THAT(IsTrue(AddInput(FAnimNextParamType::GetType<FTransform>(), TEXT("DeltaTransform"))));
		UUAFRigVMAssetLibrary::RecompileVM(Variables);

		UUAFSystem* System = TrackFactoryAsset(Cast<UUAFSystem>(UAFTestsUtilities::CreateFactoryObject(NewObject<UUAFSystemFactory>(GetTransientPackage()), UUAFSystem::StaticClass())));
		ASSERT_THAT(IsNotNull(System));
		ASSERT_THAT(IsNotNull(UAFTestsUtilities::AddSharedVariables(System, Variables)));
		UUAFRigVMAssetLibrary::RecompileVM(System);

		FSystemRunner Runner;
		ASSERT_THAT(AreEqual(FString(), Runner.Start(System)));

		// Entity: trajectory fragment + UAF component wrapper + the UAF trajectory setup (const shared)
		const UScriptStruct* TrajectoryFragmentStruct = FindStruct(TEXT("/Script/MassCharacterTrajectory.CharacterTrajectoryFragment"));
		const UScriptStruct* WrapperStruct = FindStruct(TEXT("/Script/UAFMass.MassUAFComponentWrapperFragment"));
		const UScriptStruct* SetupStruct = FindStruct(TEXT("/Script/UAFMass.CharacterTrajectoryUAFData"));
		ASSERT_THAT(IsNotNull(TrajectoryFragmentStruct));
		ASSERT_THAT(IsNotNull(WrapperStruct));
		ASSERT_THAT(IsNotNull(SetupStruct));

		const float DeltaTime = UE::UAF::Coverage::DefaultTickDelta;
		const FQuat Steering(FVector::UpVector, 0.5);
		const FTransform MeshRoot(FQuat::Identity, FVector(5.0, 6.0, 7.0));

		TArray<FInstancedStruct> Fragments;
		{
			FInstancedStruct& Trajectory = Fragments.AddDefaulted_GetRef();
			Trajectory.InitializeAs(TrajectoryFragmentStruct);
			FCharacterTrajectoryFragment& TrajectoryFragment = *reinterpret_cast<FCharacterTrajectoryFragment*>(Trajectory.GetMutableMemory());
			TrajectoryFragment.SteeringTarget = Steering;
			TrajectoryFragment.MeshRootWorldTransform = MeshRoot;
			FTransformTrajectorySample& Previous = TrajectoryFragment.Trajectory.Samples.AddDefaulted_GetRef();
			Previous.TimeInSeconds = 0.f;
			Previous.Position = FVector::ZeroVector;
			FTransformTrajectorySample& Current = TrajectoryFragment.Trajectory.Samples.AddDefaulted_GetRef();
			Current.TimeInSeconds = DeltaTime;
			Current.Position = FVector(10.0, 0.0, 0.0);
			FTransformTrajectorySample& Future = TrajectoryFragment.Trajectory.Samples.AddDefaulted_GetRef();
			Future.TimeInSeconds = 0.5f;
			Future.Position = FVector(100.0, 0.0, 0.0);

			FInstancedStruct& Wrapper = Fragments.AddDefaulted_GetRef();
			Wrapper.InitializeAs(WrapperStruct);
			reinterpret_cast<FMassUAFComponentWrapperFragment*>(Wrapper.GetMutableMemory())->Component = Runner.Component;
		}
		FInstancedStruct Setup;
		Setup.InitializeAs(SetupStruct);
		FMassArchetypeSharedFragmentValues SharedValues;
		SharedValues.Add(EntityManager->GetOrCreateConstSharedFragment(*SetupStruct, Setup.GetMemory()));
		SharedValues.Sort();
		// The archetype must list the const shared fragment type for the processor's query to match it
		// (CreateEntity(FragmentInstances, SharedValues) builds a composition without the shared types)
		const FMassArchetypeHandle Archetype = EntityManager->CreateArchetype(FMassArchetypeCompositionDescriptor(Fragments,
			FMassTagBitSet(), FMassChunkFragmentBitSet(), FMassSharedFragmentBitSet(), FMassConstSharedFragmentBitSet(SetupStruct)));
		ASSERT_THAT(IsTrue(Archetype.IsValid()));
		const FMassEntityHandle Entity = EntityManager->CreateEntity(Archetype, SharedValues);
		ASSERT_THAT(IsTrue(EntityManager->IsEntityValid(Entity)));
		// Members that are not UPROPERTYs do not survive the reflected copy into the chunk: write them in place
		{
			FStructView TrajectoryView = EntityManager->GetFragmentDataStruct(Entity, TrajectoryFragmentStruct);
			FStructView WrapperView = EntityManager->GetFragmentDataStruct(Entity, WrapperStruct);
			ASSERT_THAT(IsTrue(TrajectoryView.IsValid()));
			ASSERT_THAT(IsTrue(WrapperView.IsValid()));
			*reinterpret_cast<FCharacterTrajectoryFragment*>(TrajectoryView.GetMemory()) = *reinterpret_cast<const FCharacterTrajectoryFragment*>(Fragments[0].GetMemory());
			// (the members are plain C++ fields, so they are copied natively here)
			reinterpret_cast<FMassUAFComponentWrapperFragment*>(WrapperView.GetMemory())->Component = Runner.Component;
		}

		UMassProcessor* Processor = MakeProcessor(TEXT("/Script/UAFMass.CharacterTrajectoryToUAFProcessor"), *EntityManager);
		ASSERT_THAT(IsNotNull(Processor));
		UE::Mass::FProcessingContext ProcessingContext(*EntityManager, DeltaTime);
		UE::Mass::Executor::Run(*Processor, ProcessingContext);
		// The component sees the fragment values straight away (Input variables, buffered for the next UAF update)
		FTransform MeshWorldTransform;
		ASSERT_THAT(IsTrue(Runner.Component->GetVariable(FUAFInputVariableReference::FromName(TEXT("MeshWorldTransform"), Variables), MeshWorldTransform)));
		ASSERT_THAT(IsTrue(MeshWorldTransform.GetLocation().Equals(MeshRoot.GetLocation(), 1e-3)));
		FQuat TargetOrientation;
		ASSERT_THAT(IsTrue(Runner.Component->GetVariable(FUAFInputVariableReference::FromName(TEXT("TargetOrientation"), Variables), TargetOrientation)));
		ASSERT_THAT(IsTrue(TargetOrientation.Equals(Steering, 1e-4)));
		// Delta = current sample (t = dt) relative to the previous one (t = 0)
		FTransform DeltaTransform;
		ASSERT_THAT(IsTrue(Runner.Component->GetVariable(FUAFInputVariableReference::FromName(TEXT("DeltaTransform"), Variables), DeltaTransform)));
		ASSERT_THAT(IsTrue(DeltaTransform.GetLocation().Equals(FVector(10.0, 0.0, 0.0), 1e-3)));

		// The trajectory itself goes to the Input variable the same way; its value is not read back here (its struct
		// type has no exported StaticStruct for the typed component getter)

		EntityManager->DestroyEntity(Entity);
	}
};

#endif // WITH_DEV_AUTOMATION_TESTS && WITH_EDITOR
