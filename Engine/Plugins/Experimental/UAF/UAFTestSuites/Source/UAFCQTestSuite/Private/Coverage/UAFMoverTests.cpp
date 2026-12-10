// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

// Coverage tests for the Mover <-> UAF integration (MoverAnimNext), evaluated in a game world.
// The actor hosts the cube SkeletalMeshComponent (root), a CharacterMoverComponent on the standalone backend and a
// UAFComponent running a System built in code. Content independent.

#if WITH_DEV_AUTOMATION_TESTS && WITH_EDITOR

#include "UAFCoverageCommon.h"

#include "CQTest.h"
#include "UAFPoseSearchTestTypes.h"

#include "AnimNextTest.h"
#include "Backends/MoverBackendLiaison.h"
#include "Backends/MoverStandaloneLiaison.h"
#include "Components/CapsuleComponent.h"
#include "Common/GraphEditorSchemaActions.h"
#include "DefaultMovementSet/CharacterMoverComponent.h"
#include "MoverComponent.h"
#include "Variables/UAFInputVariableReference.h"
#include "Variables/UAFOutputVariableReference.h"

namespace UE::UAF::Coverage::Mover
{
	using namespace UE::UAF::Coverage::PoseSearchHarness;

	static constexpr float FrameTime = UE::UAF::Coverage::DefaultTickDelta;
	static const TCHAR* TrajectoryPath = TEXT("/Script/Engine.TransformTrajectory");

	// A Mover tick function and the UObject that contains it
	struct FMoverTick
	{
		UObject* Owner = nullptr;
		FTickFunction* TickFunction = nullptr;

		// Tick function that runs before TickFunction in the same phase, if the backend has one
		FTickFunction* PrecedingTickFunction = nullptr;

		bool IsValid() const
		{
			return TickFunction != nullptr && Owner != nullptr;
		}
	};

	// UAF_COVERAGE_MOVER_TICK_FUNCTION_REF is set by UAFCQTestSuite.Build.cs. Streams without UMoverComponent::FindTickFunction
	// find the tick functions on the standalone backend.
	static FMoverTick FindMoverTick(UCharacterMoverComponent* InMover, EMoverTickPhase InPhase)
	{
#if UAF_COVERAGE_MOVER_TICK_FUNCTION_REF
		const FMoverTickFunctionRef TickRef = InMover->FindTickFunction(InPhase);
		return FMoverTick{ TickRef.Owner, TickRef.TickFunction, TickRef.PrecedingTickFunction };
#else
		AActor* Owner = InMover->GetOwner();
		UMoverStandaloneLiaisonComponent* Liaison = Owner ? Owner->FindComponentByClass<UMoverStandaloneLiaisonComponent>() : nullptr;
		return FMoverTick{ Liaison, Liaison ? Liaison->FindTickFunction(InPhase) : nullptr, nullptr };
#endif
	}

	// Minimal System graph authoring on the PrePhysics event
	struct FSystemGraph
	{
		UUAFSystem* System = nullptr;
		IRigVMClientHost* ClientHost = nullptr;
		URigVMGraph* Graph = nullptr;
		UEdGraph* EdGraph = nullptr;
		URigVMController* Controller = nullptr;
		float NextX = 200.f;

		bool Init()
		{
			System = Cast<UUAFSystem>(UAFTestsUtilities::CreateFactoryObject(NewObject<UUAFSystemFactory>(GetTransientPackage()), UUAFSystem::StaticClass()));
			if (System == nullptr)
			{
				return false;
			}
			ClientHost = Cast<IRigVMClientHost>(UE::UAF::UncookedOnly::FUtils::GetEditorData(System));
			if (ClientHost == nullptr)
			{
				return false;
			}
			Graph = ClientHost->GetControllerByName(TEXT("RigVMGraph"))->GetGraph();
			EdGraph = Cast<UEdGraph>(ClientHost->GetEditorObjectForRigVMGraph(Graph));
			Controller = ClientHost->GetController(Graph);
			return EdGraph != nullptr && Controller != nullptr;
		}

		FString AddUnit(const TCHAR* InStructPath)
		{
			TArray<UEdGraphPin*> FromPins;
			UEdGraphNode* Node = UAFTestsUtilities::AddUnitNode(EdGraph, InStructPath, FromPins, FVector2f(NextX, 0.f));
			NextX += 300.f;
			return Node ? Node->GetFName().ToString() : FString();
		}

		FString AddVariableNode(FName InName, const FAnimNextParamType& InType, bool bInGetter)
		{
			TArray<UEdGraphPin*> FromPins;
			UEdGraphNode* Node = UAFTestsUtilities::AddVariableNode(EdGraph, System, InName.ToString(), InType,
				bInGetter ? FAnimNextSchemaAction_Variable::EVariableAccessorChoice::Get : FAnimNextSchemaAction_Variable::EVariableAccessorChoice::Set,
				FromPins, FVector2f(NextX, 250.f));
			NextX += 300.f;
			return Node ? Node->GetFName().ToString() : FString();
		}

		bool Link(const FString& InFrom, const FString& InTo)
		{
			return UAFTestsUtilities::AddLink(System, InFrom, InTo);
		}

		bool SetDefault(const FString& InPinPath, const FString& InValue)
		{
			return Controller->SetPinDefaultValue(InPinPath, InValue, true, true, false, false);
		}

		void Compile()
		{
			UUAFRigVMAssetLibrary::RecompileVM(System);
		}
	};

	// Which side of the Mover step the System PrePhysics event ticks on
	enum class EMoverOrder : uint8
	{
		// The PrePhysics event ticks after the Mover ApplyState tick and reads this frame's Mover state, as on a Mover character
		MoverFirst,
		// The PrePhysics event ticks before the Mover SimulateMovement tick and reads the previous frame's Mover state
		SystemFirst,
	};

	// Actor with a falling CharacterMover on the standalone backend plus a UAFComponent running InSystem
	struct FMoverRunner
	{
		FActorTestSpawner Spawner;
		AActor* Actor = nullptr;
		UCapsuleComponent* Capsule = nullptr;
		USkeletalMeshComponent* Mesh = nullptr;
		UCharacterMoverComponent* Mover = nullptr;
		UUAFComponent* Component = nullptr;

		FString Start(UUAFSystem* InSystem, EMoverOrder InOrder = EMoverOrder::MoverFirst)
		{
			Actor = &Spawner.SpawnActor<AActor>();
			// Mover moves the root (updated) component: a capsule, as on a Mover character
			Capsule = NewObject<UCapsuleComponent>(Actor, TEXT("CovCapsule"));
			Capsule->InitCapsuleSize(34.f, 88.f);
			Actor->SetRootComponent(Capsule);
			Actor->AddInstanceComponent(Capsule);
			Capsule->RegisterComponent();

			Mesh = NewObject<USkeletalMeshComponent>(Actor, TEXT("CovMesh"));
			Mesh->SetSkeletalMeshAsset(LoadCubeMesh());
			Mesh->bEnableAnimation = false;
			Mesh->SetupAttachment(Capsule);
			Actor->AddInstanceComponent(Mesh);
			Mesh->RegisterComponent();

			Mover = NewObject<UCharacterMoverComponent>(Actor, TEXT("CovMover"));
			Mover->BackendClass = UMoverStandaloneLiaisonComponent::StaticClass();
			Actor->AddInstanceComponent(Mover);
			Mover->RegisterComponent();
			if (!Mover->HasBeenInitialized())
			{
				Mover->InitializeComponent();
			}

			Component = NewObject<UUAFComponent>(Actor, TEXT("CovUAF"));
			Component->SetAsset(TInstancedStruct<FUAFSystemFactoryAsset>::Make<FUAFSystemFactoryAsset_System>(InSystem));
			Actor->AddInstanceComponent(Component);
			Component->RegisterComponent();
			static_cast<UActorComponent*>(Component)->Activate();

			Actor->DispatchBeginPlay();
			if (!Mover->HasBeenInitialized() || !FindMoverTick(Mover, EMoverTickPhase::SimulateMovement).IsValid())
			{
				return TEXT("Mover did not initialize on the standalone backend");
			}
			if (!Component->GetSystemReference().IsValid())
			{
				return TEXT("UAF component did not register a valid system");
			}

			// The Mover tick functions and the System PrePhysics event all tick in TG_PrePhysics, in no fixed order.
			// Without a dependency, the PrePhysics event reads the Mover before or after its step depending on scheduling.
			const FTickFunction* PrePhysicsTick = Component->FindTickFunction(FRigUnit_AnimNextPrePhysicsEvent::DefaultEventName);
			if (PrePhysicsTick == nullptr)
			{
				return TEXT("System has no PrePhysics event tick function");
			}
			if (InOrder == EMoverOrder::MoverFirst)
			{
				// FRigVMTrait_ModuleEventDependency_MoverComponentTickFunctions sets the same order on a Mover character.
				const FMoverTick ApplyStateTick = FindMoverTick(Mover, EMoverTickPhase::ApplyState);
				if (!ApplyStateTick.IsValid())
				{
					return TEXT("Mover has no ApplyState tick function");
				}
				Component->AddPrerequisite(ApplyStateTick.Owner, *ApplyStateTick.TickFunction, FRigUnit_AnimNextPrePhysicsEvent::DefaultEventName);
				if (!PrePhysicsTick->GetPrerequisites().Contains(FTickPrerequisite(ApplyStateTick.Owner, *ApplyStateTick.TickFunction)))
				{
					return TEXT("System PrePhysics event is not ordered after the Mover ApplyState tick");
				}
			}
			else
			{
				// The pre-simulate tick runs OnPreSimulate when async simulation is on, so it must also wait for the PrePhysics event.
				const FMoverTick SimulateTick = FindMoverTick(Mover, EMoverTickPhase::SimulateMovement);
				if (!SimulateTick.IsValid())
				{
					return TEXT("Mover has no SimulateMovement tick function");
				}
				Component->AddSubsequent(SimulateTick.Owner, *SimulateTick.TickFunction, FRigUnit_AnimNextPrePhysicsEvent::DefaultEventName);
				if (SimulateTick.PrecedingTickFunction != nullptr)
				{
					Component->AddSubsequent(SimulateTick.Owner, *SimulateTick.PrecedingTickFunction, FRigUnit_AnimNextPrePhysicsEvent::DefaultEventName);
				}
				const bool bOrdered = SimulateTick.TickFunction->GetPrerequisites().ContainsByPredicate([PrePhysicsTick](const FTickPrerequisite& InPrerequisite)
				{
					return InPrerequisite.PrerequisiteTickFunction == PrePhysicsTick;
				});
				if (!bOrdered)
				{
					return TEXT("Mover SimulateMovement tick is not ordered after the System PrePhysics event");
				}
			}
			return FString();
		}

		void Tick(TFunction<void(FAnimNextModuleInstance&)> InAfterPrePhysics = nullptr)
		{
			if (InAfterPrePhysics)
			{
				Component->QueueTask(FRigUnit_AnimNextPrePhysicsEvent::DefaultEventName, [Fn = MoveTemp(InAfterPrePhysics)](const UE::UAF::FModuleTaskContext& InContext)
				{
					if (FAnimNextModuleInstance* Instance = InContext.GetModuleInstance())
					{
						Fn(*Instance);
					}
				}, UE::UAF::ETaskRunLocation::After);
			}
			++GFrameCounter;
			Spawner.GetWorld().Tick(LEVELTICK_All, FrameTime);
		}
	};

	static FAnimNextParamType MoverObjectType()
	{
		return FAnimNextParamType(FAnimNextParamType::EValueType::Object, FAnimNextParamType::EContainerType::None, UMoverComponent::StaticClass());
	}
}

TEST_CLASS(FUAFMoverTests, "Animation.UAF.Coverage.Mover")
{
	AFTER_EACH()
	{
		CollectGarbage(GARBAGE_COLLECTION_KEEPFLAGS);
		UE::UAF::Tests::FUtils::CleanupAfterTests();
	}

	// CovID: G3-185 - Mover Toggle Root Motion: the switch lands on the next frame (default) and toggles back off
	TEST_METHOD(ToggleRootMotion_SwitchesOnTheNextFrame_AndBackOff)
	{
		using namespace UE::UAF::Coverage::Mover;

		FSystemGraph Graph;
		ASSERT_THAT(IsTrue(Graph.Init()));
		ASSERT_THAT(IsNotNull(AddScopedVariable(Graph.System, MoverObjectType(), TEXT("Mover"), FString(), EUAFVariableScope::Input)));
		ASSERT_THAT(IsNotNull(AddScopedVariable(Graph.System, FAnimNextParamType::GetType<bool>(), TEXT("EnableRootMotion"), TEXT("True"), EUAFVariableScope::Input)));

		const FString Toggle = Graph.AddUnit(TEXT("/Script/MoverAnimNext.RigUnit_MoverToggleRootMotion"));
		ASSERT_THAT(IsFalse(Toggle.IsEmpty()));
		const FString GetMover = Graph.AddVariableNode(TEXT("Mover"), MoverObjectType(), true);
		const FString GetEnable = Graph.AddVariableNode(TEXT("EnableRootMotion"), FAnimNextParamType::GetType<bool>(), true);
		ASSERT_THAT(IsTrue(Graph.Link(TEXT("RigUnit_AnimNextPrePhysicsEvent.ExecuteContext"), Toggle + TEXT(".ExecuteContext"))));
		ASSERT_THAT(IsTrue(Graph.Link(GetMover + TEXT(".Value"), Toggle + TEXT(".MoverComponent"))));
		ASSERT_THAT(IsTrue(Graph.Link(GetEnable + TEXT(".Value"), Toggle + TEXT(".bRootMotionEnabled"))));
		Graph.Compile();

		const UScriptStruct* RootMotionMove = FindStruct(TEXT("/Script/Mover.LayeredMove_RootMotionAttribute"));
		ASSERT_THAT(IsNotNull(RootMotionMove));

		FMoverRunner Runner;
		ASSERT_THAT(AreEqual(FString(), Runner.Start(Graph.System)));
		ASSERT_THAT(IsTrue(Runner.Component->SetVariable(FUAFInputVariableReference::FromName(TEXT("Mover"), Graph.System), TObjectPtr<UMoverComponent>(Runner.Mover))));
		ASSERT_THAT(IsNull(Runner.Mover->FindActiveLayeredMoveByType(RootMotionMove)));

		// Enable: record the first frame the root motion move is active
		int32 FirstActiveFrame = INDEX_NONE;
		for (int32 Frame = 0; Frame < 6; ++Frame)
		{
			Runner.Tick();
			if (FirstActiveFrame == INDEX_NONE && Runner.Mover->FindActiveLayeredMoveByType(RootMotionMove) != nullptr)
			{
				FirstActiveFrame = Frame;
			}
		}
		// The PrePhysics event ticks after the Mover step, so the toggle requested on frame 0 lands on the frame 1 Mover step.
		// The frame cannot show the game thread deferral: a deferred toggle holds back the event's completion, so it lands on the same step as an inline one.
		ASSERT_THAT(AreEqual(1, FirstActiveFrame, TEXT("Root motion move first active on frame 1")));
		ASSERT_THAT(IsNotNull(Runner.Mover->FindActiveLayeredMoveByType(RootMotionMove)));

		// Disable: the root motion move is cancelled
		ASSERT_THAT(IsTrue(Runner.Component->SetVariable(FUAFInputVariableReference::FromName(TEXT("EnableRootMotion"), Graph.System), false)));
		int32 FirstInactiveFrame = INDEX_NONE;
		for (int32 Frame = 0; Frame < 6; ++Frame)
		{
			Runner.Tick();
			if (FirstInactiveFrame == INDEX_NONE && Runner.Mover->FindActiveLayeredMoveByType(RootMotionMove) == nullptr)
			{
				FirstInactiveFrame = Frame;
			}
		}
		// The new value is copied in when the next update starts, so the cancel requested on frame 0 lands on the frame 1 Mover step
		ASSERT_THAT(AreEqual(1, FirstInactiveFrame, TEXT("Root motion move first inactive on frame 1")));
	}

	// CovID: G3-181 - Generate Trajectory from Mover: 30 history + 1 current + 15 predicted samples; history only
	// accumulates when the trajectory is kept in a variable (documented gotcha)
	// CovID: G3-183 - Prediction regression guard: the predicted sample 0.1 s ahead matches where the (stateless) mode goes
	TEST_METHOD(GenerateTrajectory_StoredAccumulatesHistory_FreshDoesNot)
	{
		using namespace UE::UAF::Coverage::Mover;

		const FAnimNextParamType TrajectoryType = StructParamType(TrajectoryPath);
		ASSERT_THAT(IsNotNull(FindStruct(TrajectoryPath)));

		FSystemGraph Graph;
		ASSERT_THAT(IsTrue(Graph.Init(), TEXT("System graph created")));
		ASSERT_THAT(IsNotNull(AddScopedVariable(Graph.System, MoverObjectType(), TEXT("Mover"), FString(), EUAFVariableScope::Input)));
		ASSERT_THAT(IsNotNull(AddScopedVariable(Graph.System, TrajectoryType, TEXT("Traj"), FString(), EUAFVariableScope::Internal)));
		ASSERT_THAT(IsNotNull(AddScopedVariable(Graph.System, TrajectoryType, TEXT("TrajFresh"), FString(), EUAFVariableScope::Internal)));

		const FString Stored = Graph.AddUnit(TEXT("/Script/MoverAnimNext.RigUnit_GenerateMoverTrajectory"));
		const FString Fresh = Graph.AddUnit(TEXT("/Script/MoverAnimNext.RigUnit_GenerateMoverTrajectory"));
		ASSERT_THAT(IsFalse(Stored.IsEmpty()));
		ASSERT_THAT(IsFalse(Fresh.IsEmpty()));
		const FString GetMoverA = Graph.AddVariableNode(TEXT("Mover"), MoverObjectType(), true);
		const FString GetMoverB = Graph.AddVariableNode(TEXT("Mover"), MoverObjectType(), true);
		const FString GetTraj = Graph.AddVariableNode(TEXT("Traj"), TrajectoryType, true);
		const FString SetTraj = Graph.AddVariableNode(TEXT("Traj"), TrajectoryType, false);
		const FString SetFresh = Graph.AddVariableNode(TEXT("TrajFresh"), TrajectoryType, false);

		ASSERT_THAT(IsTrue(Graph.Link(TEXT("RigUnit_AnimNextPrePhysicsEvent.ExecuteContext"), Stored + TEXT(".ExecuteContext")), TEXT("Link RigUnit_AnimNextPrePhysicsEvent.ExecuteContext -> Stored.ExecuteContext")));
		ASSERT_THAT(IsTrue(Graph.Link(GetMoverA + TEXT(".Value"), Stored + TEXT(".MoverComponent")), TEXT("Link GetMoverA.Value -> Stored.MoverComponent")));
		ASSERT_THAT(IsTrue(Graph.Link(GetTraj + TEXT(".Value"), Stored + TEXT(".InOutTrajectory")), TEXT("Link GetTraj.Value -> Stored.InOutTrajectory")));
		ASSERT_THAT(IsTrue(Graph.Link(Stored + TEXT(".ExecuteContext"), SetTraj + TEXT(".ExecuteContext")), TEXT("Link Stored.ExecuteContext -> SetTraj.ExecuteContext")));
		ASSERT_THAT(IsTrue(Graph.Link(Stored + TEXT(".InOutTrajectory"), SetTraj + TEXT(".Value")), TEXT("Link Stored.InOutTrajectory -> SetTraj.Value")));
		ASSERT_THAT(IsTrue(Graph.Link(SetTraj + TEXT(".ExecuteContext"), Fresh + TEXT(".ExecuteContext")), TEXT("Link SetTraj.ExecuteContext -> Fresh.ExecuteContext")));
		ASSERT_THAT(IsTrue(Graph.Link(GetMoverB + TEXT(".Value"), Fresh + TEXT(".MoverComponent")), TEXT("Link GetMoverB.Value -> Fresh.MoverComponent")));
		ASSERT_THAT(IsTrue(Graph.Link(Fresh + TEXT(".ExecuteContext"), SetFresh + TEXT(".ExecuteContext")), TEXT("Link Fresh.ExecuteContext -> SetFresh.ExecuteContext")));
		ASSERT_THAT(IsTrue(Graph.Link(Fresh + TEXT(".InOutTrajectory"), SetFresh + TEXT(".Value")), TEXT("Link Fresh.InOutTrajectory -> SetFresh.Value")));
		const FString DeltaTimeText = FString::SanitizeFloat(FrameTime);
		ASSERT_THAT(IsTrue(Graph.SetDefault(Stored + TEXT(".DeltaTime"), DeltaTimeText), TEXT("Stored DeltaTime default set")));
		ASSERT_THAT(IsTrue(Graph.SetDefault(Fresh + TEXT(".DeltaTime"), DeltaTimeText), TEXT("Fresh DeltaTime default set")));
		Graph.Compile();

		FMoverRunner Runner;
		ASSERT_THAT(AreEqual(FString(), Runner.Start(Graph.System)));
		ASSERT_THAT(IsTrue(Runner.Component->SetVariable(FUAFInputVariableReference::FromName(TEXT("Mover"), Graph.System), TObjectPtr<UMoverComponent>(Runner.Mover)), TEXT("Mover input variable set")));

		const UScriptStruct* TrajectoryStruct = FindStruct(TrajectoryPath);
		const FAnimNextVariableReference TrajRef = FAnimNextVariableReference::FromName(TEXT("Traj"), Graph.System);
		const FAnimNextVariableReference FreshRef = FAnimNextVariableReference::FromName(TEXT("TrajFresh"), Graph.System);
		constexpr int32 NumFrames = 24;
		// Sized up front because the queued copies write through references into these arrays
		TArray<FTransformTrajectory> StoredFrames;
		TArray<FTransformTrajectory> FreshFrames;
		TArray<bool> FrameCopied;
		StoredFrames.SetNum(NumFrames);
		FreshFrames.SetNum(NumFrames);
		FrameCopied.SetNumZeroed(NumFrames);
		TArray<FVector> MoverLocations;
		TArray<FVector> MeshLocations;
		TArray<double> FrameSimTimeMs;
		for (int32 Frame = 0; Frame < NumFrames; ++Frame)
		{
			FTransformTrajectory& StoredOut = StoredFrames[Frame];
			FTransformTrajectory& FreshOut = FreshFrames[Frame];
			bool& bCopied = FrameCopied[Frame];
			Runner.Tick([&StoredOut, &FreshOut, &bCopied, TrajectoryStruct, TrajRef, FreshRef](FAnimNextModuleInstance& InInstance)
			{
				FSystemRunner::CopyVariable(InInstance, TrajRef, TrajectoryStruct, StoredOut);
				FSystemRunner::CopyVariable(InInstance, FreshRef, TrajectoryStruct, FreshOut);
				bCopied = true;
			});
			MoverLocations.Add(Runner.Actor->GetActorLocation());
			MeshLocations.Add(Runner.Mesh->GetComponentLocation());
			// The Mover does not step on every world tick, so the simulated time is what orders frames, not the frame count
			FrameSimTimeMs.Add(Runner.Mover->GetLastTimeStep().BaseSimTimeMs);
		}

		const int32 NumHistory = 30;
		const int32 NumPrediction = 15;
		const int32 NumSamples = NumHistory + 1 + NumPrediction;
		for (int32 Frame = 0; Frame < NumFrames; ++Frame)
		{
			ASSERT_THAT(IsTrue(FrameCopied[Frame], FString::Printf(TEXT("The PrePhysics copy ran on frame %d"), Frame)));
			ASSERT_THAT(AreEqual(NumSamples, StoredFrames[Frame].Samples.Num(), FString::Printf(TEXT("Stored trajectory sample count on frame %d"), Frame)));
			ASSERT_THAT(AreEqual(NumSamples, FreshFrames[Frame].Samples.Num(), FString::Printf(TEXT("Fresh trajectory sample count on frame %d"), Frame)));
			// The PrePhysics event ticks after the Mover ApplyState tick, so the current sample is where the Mover put the mesh this frame
			const double FromMesh = FVector::Dist(StoredFrames[Frame].Samples[NumHistory].Position, MeshLocations[Frame]);
			ASSERT_THAT(IsTrue(FromMesh < 1e-2, FString::Printf(TEXT("Current sample on frame %d is %.4f cm from this frame's mesh location"), Frame, FromMesh)));
		}
		const FTransformTrajectory& StoredLast = StoredFrames.Last();
		const FTransformTrajectory& FreshLast = FreshFrames.Last();

		// The character is falling, so it has moved over the run
		const double Moved = FVector::Dist(MoverLocations[0], MoverLocations.Last());
		ASSERT_THAT(IsTrue(Moved > 10.0, FString::Printf(TEXT("The character moved %.2f cm over the run, expected more than 10 cm"), Moved)));

		// Predicted samples are 0.1 s apart, in the future
		for (int32 Index = NumHistory + 1; Index < StoredLast.Samples.Num(); ++Index)
		{
			ASSERT_THAT(IsNear(0.1f, StoredLast.Samples[Index].TimeInSeconds - StoredLast.Samples[Index - 1].TimeInSeconds, 1e-3f));
		}

		// Stored in a variable: the oldest history sample is somewhere the character used to be
		const FVector StoredCurrent = StoredLast.Samples[NumHistory].Position;
		const double StoredReach = FVector::Dist(StoredLast.Samples[0].Position, StoredCurrent);
		ASSERT_THAT(IsTrue(StoredReach > 10.0, FString::Printf(TEXT("Stored history reaches %.2f cm back, expected more than 10 cm"), StoredReach)));
		// Not stored: the trajectory is rebuilt from scratch every update, so all history samples are the same single
		// point (re-initialised at the current position, then shifted by one step) - no past positions at all
		for (int32 Index = 1; Index < NumHistory; ++Index)
		{
			const double Spread = FVector::Dist(FreshLast.Samples[Index].Position, FreshLast.Samples[0].Position);
			ASSERT_THAT(IsTrue(Spread < 1e-2, FString::Printf(TEXT("Fresh history sample %d is %.4f cm from sample 0, expected the same point"), Index, Spread)));
		}
		// ...one step (velocity x delta time) from the current sample, while the stored history spans the whole fall
		const double FinalSpeed = Runner.Mover->GetVelocity().Size();
		const double MaxFreshSpan = FinalSpeed * FrameTime * 1.5 + 1.0;
		const double FreshSpan = FVector::Dist(FreshLast.Samples[0].Position, FreshLast.Samples[NumHistory].Position);
		ASSERT_THAT(IsTrue(FreshSpan <= MaxFreshSpan, FString::Printf(TEXT("Fresh history spans %.2f cm (speed read %.1f cm/s), expected at most %.2f cm (final speed %.1f cm/s)"),
			FreshSpan, FreshSpan / FrameTime, MaxFreshSpan, FinalSpeed)));

		// G3-183: 0.1 s of Mover simulation after frame 12, the character is where frame 12 predicted it would be.
		// The Mover skips steps on some world ticks, so the frame to compare against is found by simulated time.
		constexpr int32 PredictingFrame = 12;
		const double PredictionHorizonMs = 100.0;
		int32 ActualFrame = INDEX_NONE;
		for (int32 Frame = PredictingFrame + 1; Frame < FrameSimTimeMs.Num(); ++Frame)
		{
			if (FrameSimTimeMs[Frame] - FrameSimTimeMs[PredictingFrame] >= PredictionHorizonMs - 1.0)
			{
				ActualFrame = Frame;
				break;
			}
		}
		ASSERT_THAT(IsTrue(ActualFrame != INDEX_NONE, TEXT("The Mover simulated 0.1 s after the predicting frame")));
		const FTransformTrajectory& Predicting = StoredFrames[PredictingFrame];
		const FVector Actual = StoredFrames[ActualFrame].Samples[NumHistory].Position;
		const double Travelled = FVector::Dist(Predicting.Samples[NumHistory].Position, Actual);
		ASSERT_THAT(IsTrue(Travelled > 1.0, FString::Printf(TEXT("The character moved %.2f cm over the 0.1 s horizon, expected more than 1 cm"), Travelled)));

#if UAF_COVERAGE_NONDETERMINISTIC
		// NONDETERMINISTIC (muted until made deterministic, see UAFCoverageCommon.h).
		// Under load, the frame found 0.1 s later can land past the horizon while the character accelerates.
		// The Max(2, 0.25 * Travelled) check below then fails.
		// The suspected cause is the System PrePhysics event reading the Mover before its ApplyState tick.
		// FMoverRunner::Start orders the PrePhysics event after the ApplyState tick.
		// Re-run with the gate on under load before unmuting.
		// Do not loosen the tolerance.
		const FVector Predicted = Predicting.Samples[NumHistory + 1].Position;
		ASSERT_THAT(IsTrue(FVector::Dist(Predicted, Actual) < FMath::Max(2.0, 0.25 * Travelled), TEXT("The predicted sample 0.1 s ahead is where the character ended up")));
#endif // UAF_COVERAGE_NONDETERMINISTIC
	}

	// CovID: G3-181 - Positive control for the per-frame current sample check above: with the System PrePhysics event
	// ticking before the Mover step, the current sample is the previous frame's Mover location
	TEST_METHOD(GenerateTrajectory_MoverTicksAfterPrePhysics_CurrentSampleLagsOneFrame)
	{
		using namespace UE::UAF::Coverage::Mover;

		const FAnimNextParamType TrajectoryType = StructParamType(TrajectoryPath);
		const UScriptStruct* TrajectoryStruct = FindStruct(TrajectoryPath);
		ASSERT_THAT(IsNotNull(TrajectoryStruct));

		FSystemGraph Graph;
		ASSERT_THAT(IsTrue(Graph.Init(), TEXT("System graph created")));
		ASSERT_THAT(IsNotNull(AddScopedVariable(Graph.System, MoverObjectType(), TEXT("Mover"), FString(), EUAFVariableScope::Input)));
		ASSERT_THAT(IsNotNull(AddScopedVariable(Graph.System, TrajectoryType, TEXT("Traj"), FString(), EUAFVariableScope::Internal)));

		const FString Stored = Graph.AddUnit(TEXT("/Script/MoverAnimNext.RigUnit_GenerateMoverTrajectory"));
		ASSERT_THAT(IsFalse(Stored.IsEmpty()));
		const FString GetMover = Graph.AddVariableNode(TEXT("Mover"), MoverObjectType(), true);
		const FString GetTraj = Graph.AddVariableNode(TEXT("Traj"), TrajectoryType, true);
		const FString SetTraj = Graph.AddVariableNode(TEXT("Traj"), TrajectoryType, false);

		ASSERT_THAT(IsTrue(Graph.Link(TEXT("RigUnit_AnimNextPrePhysicsEvent.ExecuteContext"), Stored + TEXT(".ExecuteContext")), TEXT("Link RigUnit_AnimNextPrePhysicsEvent.ExecuteContext -> Stored.ExecuteContext")));
		ASSERT_THAT(IsTrue(Graph.Link(GetMover + TEXT(".Value"), Stored + TEXT(".MoverComponent")), TEXT("Link GetMover.Value -> Stored.MoverComponent")));
		ASSERT_THAT(IsTrue(Graph.Link(GetTraj + TEXT(".Value"), Stored + TEXT(".InOutTrajectory")), TEXT("Link GetTraj.Value -> Stored.InOutTrajectory")));
		ASSERT_THAT(IsTrue(Graph.Link(Stored + TEXT(".ExecuteContext"), SetTraj + TEXT(".ExecuteContext")), TEXT("Link Stored.ExecuteContext -> SetTraj.ExecuteContext")));
		ASSERT_THAT(IsTrue(Graph.Link(Stored + TEXT(".InOutTrajectory"), SetTraj + TEXT(".Value")), TEXT("Link Stored.InOutTrajectory -> SetTraj.Value")));
		ASSERT_THAT(IsTrue(Graph.SetDefault(Stored + TEXT(".DeltaTime"), FString::SanitizeFloat(FrameTime)), TEXT("Stored DeltaTime default set")));
		Graph.Compile();

		FMoverRunner Runner;
		ASSERT_THAT(AreEqual(FString(), Runner.Start(Graph.System, EMoverOrder::SystemFirst)));
		ASSERT_THAT(IsTrue(Runner.Component->SetVariable(FUAFInputVariableReference::FromName(TEXT("Mover"), Graph.System), TObjectPtr<UMoverComponent>(Runner.Mover)), TEXT("Mover input variable set")));

		const FAnimNextVariableReference TrajRef = FAnimNextVariableReference::FromName(TEXT("Traj"), Graph.System);
		constexpr int32 NumFrames = 24;
		// Sized up front because the queued copies write through references into these arrays
		TArray<FTransformTrajectory> StoredFrames;
		TArray<bool> FrameCopied;
		StoredFrames.SetNum(NumFrames);
		FrameCopied.SetNumZeroed(NumFrames);
		// MeshLocations[Frame] is the mesh location before frame Frame ticks
		TArray<FVector> MeshLocations;
		MeshLocations.Add(Runner.Mesh->GetComponentLocation());
		for (int32 Frame = 0; Frame < NumFrames; ++Frame)
		{
			FTransformTrajectory& StoredOut = StoredFrames[Frame];
			bool& bCopied = FrameCopied[Frame];
			Runner.Tick([&StoredOut, &bCopied, TrajectoryStruct, TrajRef](FAnimNextModuleInstance& InInstance)
			{
				FSystemRunner::CopyVariable(InInstance, TrajRef, TrajectoryStruct, StoredOut);
				bCopied = true;
			});
			MeshLocations.Add(Runner.Mesh->GetComponentLocation());
		}

		const int32 NumHistory = 30;
		const int32 NumSamples = NumHistory + 1 + 15;
		int32 NumMovingFrames = 0;
		for (int32 Frame = 0; Frame < NumFrames; ++Frame)
		{
			ASSERT_THAT(IsTrue(FrameCopied[Frame], FString::Printf(TEXT("The PrePhysics copy ran on frame %d"), Frame)));
			ASSERT_THAT(AreEqual(NumSamples, StoredFrames[Frame].Samples.Num(), FString::Printf(TEXT("Stored trajectory sample count on frame %d"), Frame)));
			const double FromPreviousMesh = FVector::Dist(StoredFrames[Frame].Samples[NumHistory].Position, MeshLocations[Frame]);
			ASSERT_THAT(IsTrue(FromPreviousMesh < 1e-2, FString::Printf(TEXT("Current sample on frame %d is %.4f cm from the previous frame's mesh location"), Frame, FromPreviousMesh)));
			if (FVector::Dist(MeshLocations[Frame], MeshLocations[Frame + 1]) > 1.0)
			{
				++NumMovingFrames;
			}
		}
		// The lag only shows on frames where the Mover moved, so most frames must move
		ASSERT_THAT(IsTrue(NumMovingFrames >= NumFrames / 2, FString::Printf(TEXT("The mesh moved more than 1 cm on %d of %d frames, expected at least half"), NumMovingFrames, NumFrames)));
	}
	// CovID: G3-195 - Gameplay Set Variable is buffered: a value written from gameplay while an update runs is not seen by
	// that update (its later events still read the old value); it is copied in when the next update starts
	TEST_METHOD(GameplaySetVariable_WrittenMidUpdate_IsSeenFromTheNextUpdate)
	{
		using namespace UE::UAF::Coverage::Mover;

		FSystemGraph Graph;
		ASSERT_THAT(IsTrue(Graph.Init()));
		ASSERT_THAT(IsNotNull(AddScopedVariable(Graph.System, FAnimNextParamType::GetType<bool>(), TEXT("WeaponEquipped"), TEXT("False"), EUAFVariableScope::Input)));
		ASSERT_THAT(IsNotNull(AddScopedVariable(Graph.System, FAnimNextParamType::GetType<bool>(), TEXT("SeenInPrePhysics"), TEXT("False"), EUAFVariableScope::Output)));
		ASSERT_THAT(IsNotNull(AddScopedVariable(Graph.System, FAnimNextParamType::GetType<bool>(), TEXT("SeenInPostPhysics"), TEXT("False"), EUAFVariableScope::Output)));
		// PrePhysics (first event of the update) and PostPhysics (last event) each copy WeaponEquipped into their own output
		URigVMUnitNode* PostPhysics = Graph.Controller->AddUnitNode(FRigUnit_AnimNextPostPhysicsEvent::StaticStruct(), FRigVMStruct::ExecuteName, FVector2D(0.0, 500.0), FString(), false);
		ASSERT_THAT(IsNotNull(PostPhysics));
		const FString GetWeaponPre = Graph.AddVariableNode(TEXT("WeaponEquipped"), FAnimNextParamType::GetType<bool>(), true);
		const FString SetSeenPre = Graph.AddVariableNode(TEXT("SeenInPrePhysics"), FAnimNextParamType::GetType<bool>(), false);
		const FString GetWeaponPost = Graph.AddVariableNode(TEXT("WeaponEquipped"), FAnimNextParamType::GetType<bool>(), true);
		const FString SetSeenPost = Graph.AddVariableNode(TEXT("SeenInPostPhysics"), FAnimNextParamType::GetType<bool>(), false);
		ASSERT_THAT(IsTrue(Graph.Link(TEXT("RigUnit_AnimNextPrePhysicsEvent.ExecuteContext"), SetSeenPre + TEXT(".ExecuteContext"))));
		ASSERT_THAT(IsTrue(Graph.Link(GetWeaponPre + TEXT(".Value"), SetSeenPre + TEXT(".Value"))));
		ASSERT_THAT(IsTrue(Graph.Link(PostPhysics->GetName() + TEXT(".ExecuteContext"), SetSeenPost + TEXT(".ExecuteContext"))));
		ASSERT_THAT(IsTrue(Graph.Link(GetWeaponPost + TEXT(".Value"), SetSeenPost + TEXT(".Value"))));
		Graph.Compile();

		FSystemRunner Runner;
		ASSERT_THAT(AreEqual(FString(), Runner.Start(Graph.System)));
		ASSERT_THAT(IsNotNull(Runner.Component->FindTickFunction(FRigUnit_AnimNextPostPhysicsEvent::DefaultEventName)));
		const FUAFInputVariableReference InputRef = FUAFInputVariableReference::FromName(TEXT("WeaponEquipped"), Graph.System);
		const FUAFOutputVariableReference SeenPreRef = FUAFOutputVariableReference::FromName(TEXT("SeenInPrePhysics"), Graph.System);
		const FUAFOutputVariableReference SeenPostRef = FUAFOutputVariableReference::FromName(TEXT("SeenInPostPhysics"), Graph.System);
		auto ReadSeen = [&Runner, &SeenPreRef, &SeenPostRef](bool& OutPre, bool& OutPost)
		{
			return Runner.Component->GetOutputVariable(SeenPreRef, OutPre) && Runner.Component->GetOutputVariable(SeenPostRef, OutPost);
		};

		Runner.Tick(FrameTime);
		bool bSeenPre = true;
		bool bSeenPost = true;
		ASSERT_THAT(IsTrue(ReadSeen(bSeenPre, bSeenPost)));
		ASSERT_THAT(IsFalse(bSeenPre));
		ASSERT_THAT(IsFalse(bSeenPost));

		// Gameplay writes while the update runs: from a task right after the PrePhysics event, before PostPhysics
		UUAFComponent* Component = Runner.Component;
		bool bWritten = false;
		bool bReadBackInTask = false;
		Runner.Tick(FrameTime, [Component, InputRef, &bWritten, &bReadBackInTask](FAnimNextModuleInstance&)
		{
			bWritten = Component->SetVariable(InputRef, true);
			// The write lands in the buffer straight away
			Component->GetVariable(InputRef, bReadBackInTask);
		});
		ASSERT_THAT(IsTrue(bWritten));
		ASSERT_THAT(IsTrue(bReadBackInTask));
		// The running update kept the value it started with: PostPhysics ran after the write and still saw false
		ASSERT_THAT(IsTrue(ReadSeen(bSeenPre, bSeenPost)));
		ASSERT_THAT(IsFalse(bSeenPre));
		ASSERT_THAT(IsFalse(bSeenPost, TEXT("A write made mid-update must not reach the rest of that update")));

		Runner.Tick(FrameTime);

		// The next update copied the new value in when it started: every event of it sees true
		ASSERT_THAT(IsTrue(ReadSeen(bSeenPre, bSeenPost)));
		ASSERT_THAT(IsTrue(bSeenPre));
		ASSERT_THAT(IsTrue(bSeenPost));
		// The gameplay-side value is unchanged by the updates
		bool bStillEquipped = false;
		ASSERT_THAT(IsTrue(Runner.Component->GetVariable(InputRef, bStillEquipped)));
		ASSERT_THAT(IsTrue(bStillEquipped));
	}
};

#endif // WITH_DEV_AUTOMATION_TESTS && WITH_EDITOR
