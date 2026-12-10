// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "KinematicActorSimulation.h"
#include "Misc/AutomationTest.h"
#include "MoverComponent.h"
#include "MoverDataModelTypes.h"
#include "MoverSimulationExtension.h"
#include "Serialization/MemoryReader.h"
#include "Serialization/MemoryWriter.h"
#include "UAFMoverKinematicHost.h"
#include "UAFMoverSimulationHost.h"
#include "UAFMoverSyncStateSyncExtension.h"
#include "UAFMoverTypes.h"
#include "Serialization/ObjectAndNameAsStringProxyArchive.h"
#include "UObject/StrongObjectPtr.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace UE::UAF::Mover::Tests
{
	// Runs OnPostStep of the extension against the sync state with a hand-built context
	static void RunPostStep(const FUAFMoverSyncStateSyncExtension& Extension, UMoverSimulation& Simulation, FMoverSyncState& SyncState)
	{
		FMoverTimeStep TimeStep;
		FMoverAuxStateContext AuxState;
		FMoverDataCollection AdditionalOutput;
		FMoverDataCollection ExtensionData;
		FMoverSimContext SimContext;
		SimContext.Simulation = &Simulation;
		FMoverPostStepContext Context{ TimeStep, SyncState, AuxState, AdditionalOutput, ExtensionData, SimContext };
		Extension.OnPostStep(Context);
	}

	static void RunPreStep(const FUAFMoverSyncStateSyncExtension& Extension, UMoverSimulation& Simulation, FMoverSyncState& SyncState)
	{
		FMoverTimeStep TimeStep;
		FMoverInputCmdContext InputCmd;
		FMoverAuxStateContext AuxState;
		FMoverDataCollection AdditionalOutput;
		FMoverDataCollection ExtensionData;
		FMoverSimContext SimContext;
		SimContext.Simulation = &Simulation;
		FMoverPreStepContext Context{ TimeStep, InputCmd, SyncState, AuxState, AdditionalOutput, ExtensionData, SimContext };
		Extension.OnPreStep(Context);
	}

	// Serializes the struct through a name-and-object proxy archive and reads it back into a fresh instance
	template<typename T>
	static bool RoundTrip(T& Source, T& Dest)
	{
		TArray<uint8> Bytes;
		bool bWriteOk = false;
		{
			FMemoryWriter Writer(Bytes);
			FObjectAndNameAsStringProxyArchive WriteProxy(Writer, /* bInLoadIfFindFails = */ false);
			Source.NetSerialize(WriteProxy, nullptr, bWriteOk);
		}
		bool bReadOk = false;
		{
			FMemoryReader Reader(Bytes);
			FObjectAndNameAsStringProxyArchive ReadProxy(Reader, /* bInLoadIfFindFails = */ true);
			Dest.NetSerialize(ReadProxy, nullptr, bReadOk);
		}
		return bWriteOk && bReadOk;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUAFMoverSyncStateSyncTest,
	"UAF.Mover.SyncStateSync.StepStateRoundTrip",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter)

bool FUAFMoverSyncStateSyncTest::RunTest(const FString& Parameters)
{
	using namespace UE::UAF::Mover;
	using namespace UE::UAF::Mover::Tests;

	TStrongObjectPtr<UMoverComponent> MoverComp(NewObject<UMoverComponent>(GetTransientPackage()));
	TStrongObjectPtr<UKinematicActorSimulation> Simulation(NewObject<UKinematicActorSimulation>(MoverComp.Get()));

	const TSharedPtr<IUAFMoverSimulationHost> Host = FindOrCreateHost(*Simulation);
	if (!TestNotNull(TEXT("A kinematic simulation gets a host"), Host.Get()))
	{
		return false;
	}
	TestTrue(TEXT("The kinematic host keeps its state in the sync state"), Host->UsesSyncStateStorage());

	const FUAFMoverSyncStateSyncExtension Extension;
	FMoverSyncState SyncState;

	// Post-step: what the step put in the host lands in the sync state
	{
		FUAFMoverGraphStepResults& Results = Host->GetStepState().FindOrAddMutableDataByType<FUAFMoverGraphStepResults>();
		FUAFMoverGraphStepResult& Result = Results.FindOrAddResult(TEXT("Graph"));
		Result.Frame = 7;
		Result.BlendWeight = 0.25f;
		Host->GetStepState().FindOrAddMutableDataByType<FUAFMoverTrajectoryHistory>().Samples.AddDefaulted();

		RunPostStep(Extension, *Simulation, SyncState);

		const FUAFMoverGraphStepResults* InSync = SyncState.SyncStateCollection.FindDataByType<FUAFMoverGraphStepResults>();
		if (TestNotNull(TEXT("Step results are in the sync state"), InSync) && TestEqual(TEXT("One result"), InSync->Results.Num(), 1))
		{
			TestEqual(TEXT("Result frame"), InSync->Results[0].Frame, 7);
			TestEqual(TEXT("Result weight"), InSync->Results[0].BlendWeight, 0.25f);
		}
		TestNotNull(TEXT("Trajectory history is in the sync state"), SyncState.SyncStateCollection.FindDataByType<FUAFMoverTrajectoryHistory>());
		TestNull(TEXT("A snapshot the step did not produce is not in the sync state"), SyncState.SyncStateCollection.FindDataByType<FUAFMoverGraphSnapshot>());
	}

	// Pre-step of the next step: the sync state's entries are the previous state, the step state is empty
	{
		RunPreStep(Extension, *Simulation, SyncState);

		const FUAFMoverGraphStepResults* Previous = Host->GetPreviousStepState().FindDataByType<FUAFMoverGraphStepResults>();
		if (TestNotNull(TEXT("Previous step state exposes the results"), Previous) && TestEqual(TEXT("One previous result"), Previous->Results.Num(), 1))
		{
			TestEqual(TEXT("Previous result frame"), Previous->Results[0].Frame, 7);
		}
		TestNotNull(TEXT("Previous step state exposes the history"), Host->GetPreviousStepState().FindDataByType<FUAFMoverTrajectoryHistory>());
		TestNull(TEXT("Step state is empty"), Host->GetStepState().FindDataByType<FUAFMoverGraphStepResults>());
		TestNull(TEXT("Step state has no history"), Host->GetStepState().FindDataByType<FUAFMoverTrajectoryHistory>());
	}

	// A rolled-back sync state without the entries empties the previous state
	{
		FMoverSyncState OlderSyncState;
		RunPreStep(Extension, *Simulation, OlderSyncState);
		TestNull(TEXT("Previous step state follows the sync state it was seeded from"), Host->GetPreviousStepState().FindDataByType<FUAFMoverGraphStepResults>());
	}

	// Prediction extrapolates the start velocity
	{
		FMoverTickStartData StartState;
		FMoverDefaultSyncState& Default = StartState.SyncState.SyncStateCollection.FindOrAddMutableDataByType<FMoverDefaultSyncState>();
		Default.SetTransforms_WorldSpace(FVector(100.0, 0.0, 0.0), FRotator(0.0, 90.0, 0.0), FVector(0.0, 200.0, 0.0), FVector::ZeroVector);
		FMoverTimeStep TimeStep;
		TimeStep.BaseSimTimeMs = 1000.0;
		FUAFMoverPredictedTrajectory Predicted;
		const bool bPredicted = Host->PredictTrajectory(TimeStep, StartState, 3, 0.5f, Predicted);
		TestTrue(TEXT("Kinematic host predicts"), bPredicted);
		if (TestEqual(TEXT("Three samples"), Predicted.Deltas.Num(), 3))
		{
			TestEqual(TEXT("Sample time"), Predicted.Deltas[2].SimTimeMs, 2000.0);
			FTransform World = Predicted.BaseTransform;
			World = Predicted.Deltas[1].Transform * World;
			World = Predicted.Deltas[2].Transform * World;
			TestTrue(TEXT("Two steps of 0.5 s at 200 cm/s move 200 cm along +Y"), World.GetTranslation().Equals(FVector(100.0, 200.0, 0.0), 0.01));
		}
	}

	// NetSerialize round trip of the three runner state types
	{
		FUAFMoverGraphStepResults Results;
		FUAFMoverGraphStepResult& Result = Results.FindOrAddResult(TEXT("Graph"));
		Result.Frame = 12;
		Result.RootMotionDelta = FTransform(FQuat::Identity, FVector(1.0, 2.0, 3.0));
		Result.bRootMotionWritten = true;
		Result.BlendWeight = 0.5f;
		Result.FinalLinearVelocity = FVector(4.0, 5.0, 6.0);
		Result.bFinalMoveWritten = true;
		FUAFMoverGraphStepResults ResultsOut;
		TestTrue(TEXT("Results round trip"), RoundTrip(Results, ResultsOut));
		if (TestEqual(TEXT("Result count"), ResultsOut.Results.Num(), 1))
		{
			const FUAFMoverGraphStepResult& Out = ResultsOut.Results[0];
			TestEqual(TEXT("Result graph id"), Out.GraphId, FName(TEXT("Graph")));
			TestEqual(TEXT("Result frame"), Out.Frame, 12);
			TestTrue(TEXT("Result root motion"), Out.RootMotionDelta.Equals(Result.RootMotionDelta) && Out.bRootMotionWritten);
			TestEqual(TEXT("Result weight"), Out.BlendWeight, 0.5f);
			TestEqual(TEXT("Result final velocity"), Out.FinalLinearVelocity, Result.FinalLinearVelocity);
			TestTrue(TEXT("Result final move flag"), Out.bFinalMoveWritten);
		}
		TestFalse(TEXT("Results never request a correction"), Results.ShouldReconcile(ResultsOut));

		FUAFMoverTrajectoryHistory History;
		FUAFMoverTrajectoryHistorySample& Sample = History.Samples.AddDefaulted_GetRef();
		Sample.Position = FVector(7.0, 8.0, 9.0);
		Sample.Facing = FQuat(FRotator(0.0, 45.0, 0.0));
		Sample.SimTimeMs = 250.0;
		FUAFMoverTrajectoryHistory HistoryOut;
		TestTrue(TEXT("History round trip"), RoundTrip(History, HistoryOut));
		if (TestEqual(TEXT("Sample count"), HistoryOut.Samples.Num(), 1))
		{
			TestEqual(TEXT("Sample position"), HistoryOut.Samples[0].Position, Sample.Position);
			TestTrue(TEXT("Sample facing"), HistoryOut.Samples[0].Facing.Equals(Sample.Facing));
			TestEqual(TEXT("Sample time"), HistoryOut.Samples[0].SimTimeMs, 250.0);
		}
		TestFalse(TEXT("History never requests a correction"), History.ShouldReconcile(HistoryOut));

		FUAFMoverGraphSnapshot Snapshot;
		FUAFMoverGraphSnapshotEntry& Entry = Snapshot.FindOrAddEntry(TEXT("Graph"));
		Entry.Snapshot.NodeData = { 1, 2, 3, 4 };
		Entry.CapturedFrame = 9;
		FUAFMoverGraphSnapshot SnapshotOut;
		TestTrue(TEXT("Snapshot round trip"), RoundTrip(Snapshot, SnapshotOut));
		if (TestEqual(TEXT("Entry count"), SnapshotOut.Entries.Num(), 1))
		{
			TestEqual(TEXT("Entry bytes"), SnapshotOut.Entries[0].Snapshot.NodeData, Entry.Snapshot.NodeData);
			TestEqual(TEXT("Entry frame"), SnapshotOut.Entries[0].CapturedFrame, 9);
		}
	}

	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
