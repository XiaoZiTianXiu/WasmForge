// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UAFMoverGraphStep.h"

#include "ChaosVisualDebugger/ChaosVDTraceMacros.h"
#include "ChaosVisualDebugger/ChaosVisualDebuggerTrace.h"
#include "Component/AnimNextComponent.h"
#include "MoverDataModelTypes.h"
#include "HAL/IConsoleManager.h"
#include "MoverSimulation.h"
#include "MoverSimulationTypes.h"
#include "ProfilingDebugging/CpuProfilerTrace.h"
#include "ReferencePose.h"
#include "StructUtils/PropertyBag.h"
#include "TransformArray.h"
#include "TransformArrayOperations.h"
#include "UAFMoverLog.h"
#include "UObject/GarbageCollection.h"
#include "UObject/StrongObjectPtr.h"

namespace UE::UAF::Mover
{
	static bool bCVDTracePose = false;
	static FAutoConsoleVariableRef CVarCVDTracePose(
		TEXT("UAFMover.Debug.CVDTracePose"),
		bCVDTracePose,
		TEXT("Traces the UAF step pose into CVD per physics frame as bone lines. Red = authority, blue = client."));

	static bool bSnapshotInSyncState = false;
	static FAutoConsoleVariableRef CVarSnapshotInSyncState(
		TEXT("UAFMover.SnapshotInSyncState"),
		bSnapshotInSyncState,
		TEXT("Keeps the UAF graph snapshots in the Mover sync state instead of the simulation's local state, so they replicate with the frame "
			 "and are compared against the server's. See UAFMover.ReconcileOnSnapshotDivergence for what a difference does. "
			 "Must be set the same on the server and every client: a sync state with an extra entry on one side differs on "
			 "every frame and requests a resimulation each time, whatever ReconcileOnSnapshotDivergence says."));

	bool IsSnapshotInSyncState()
	{
		return bSnapshotInSyncState;
	}

	// Returns the current frame's local state entry of type T, seeded from the previous frame on the first access.
	template <typename T>
	static T& FindOrSeedLocalState(IUAFMoverSimulationHost& Host)
	{
		FMoverDataCollection& Current = Host.GetStepState();
		if (T* Existing = Current.FindMutableDataByType<T>())
		{
			return *Existing;
		}
		T& Added = Current.FindOrAddMutableDataByType<T>();
		if (const T* Previous = Host.GetPreviousStepState().FindDataByType<T>())
		{
			Added = *Previous;
		}
		return Added;
	}

	const FUAFMoverGraphStepResult* RunGraphStepOnce(const FUAFMoverGraphStepRequest& Request)
	{
		TRACE_CPUPROFILER_EVENT_SCOPE(UAFMover_GraphStep);

		if (!Request.Simulation || !Request.Host || !Request.Binding || !Request.StartState || !Request.SimContext)
		{
			return nullptr;
		}

		const int32 Frame = Request.TimeStep.ServerFrame;
		FUAFMoverGraphStepResults& Results = FindOrSeedLocalState<FUAFMoverGraphStepResults>(*Request.Host);
		FUAFMoverGraphStepResult& Result = Results.FindOrAddResult(Request.Binding->GraphId);
		if (Result.Frame == Frame)
		{
			return &Result;
		}

		// Pinned for the whole call: the event runs off the game thread and must not lose its component to garbage collection.
		TStrongObjectPtr<UUAFComponent> PinnedComponent = Request.Binding->Component.Pin();
		if (!PinnedComponent)
		{
			return nullptr;
		}

		FUAFMoverGraphSnapshotEntry& Entry = FindOrSeedLocalState<FUAFMoverGraphSnapshot>(*Request.Host).FindOrAddEntry(Request.Binding->GraphId);
		if (bSnapshotInSyncState)
		{
			// The start state carries the snapshot this step begins from: the previous step's capture, or the server's
			// on a corrected frame via FUAFMoverSnapshotSyncExtension. It overwrites whatever the local slot held.
			if (const FUAFMoverGraphSnapshot* SyncSnapshot = Request.StartState->SyncState.SyncStateCollection.FindDataByType<FUAFMoverGraphSnapshot>())
			{
				if (const FUAFMoverGraphSnapshotEntry* SyncEntry = SyncSnapshot->FindEntry(Request.Binding->GraphId))
				{
					Entry = *SyncEntry;
				}
			}
		}

		Result = FUAFMoverGraphStepResult();
		Result.GraphId = Request.Binding->GraphId;
		Result.Frame = Frame;

		// Records this step's start transform into the trajectory history that the trajectory units read.
		FindOrSeedLocalState<FUAFMoverTrajectoryHistory>(*Request.Host).Record(*Request.StartState, Request.TimeStep);

		FUAFMoverPose Pose;
		FUAFMoverStepTrajectoryCache Scratch;
		FUAFMoverStepContext Context;
		Context.StartState = Request.StartState;
		Context.TimeStep = Request.TimeStep;
		Context.SimContext = Request.SimContext;
		Context.Host = Request.Host;
		Context.ModeMove = Request.ModeMove;
		Context.StackMove = Request.StackMove;
		Context.Snapshot = &Entry.Snapshot;
		Context.SnapshotCapturedFrame = Entry.CapturedFrame;
		Context.OutResult = &Result;
		Context.OutPose = &Pose;
		Context.PredictionSteps = Request.PredictionSteps;
		Context.PredictionSecondsPerStep = Request.PredictionSecondsPerStep;
		Context.Scratch = &Scratch;

		// The graph runs script that reads and may write object references. The pin keeps the component alive while the
		// event runs. The guard prevents reachability analysis from running at the same time.
		TOptional<FGCScopeGuard> NoGarbageCollectionDuringGraph;
		{
			TRACE_CPUPROFILER_EVENT_SCOPE(UAFMover_GraphStep_WaitForGCGuard);
			NoGarbageCollectionDuringGraph.Emplace();
		}
		// The event runs in place on the component's system on this thread. Nothing else may run the component's events
		// at the same time; the run scope is what the step units validate the context against.
		bool bRan = false;
		{
			TRACE_CPUPROFILER_EVENT_SCOPE(UAFMover_GraphStep_RunEvent);
			const float StepSeconds = Request.TimeStep.StepMs * 0.001f;
			const FUAFMoverStepRunScope RunScope(Context);
			FInstancedPropertyBag Arguments;
			Arguments.AddProperty(Request.Binding->ContextParameterName, EPropertyBagPropertyType::Struct, FUAFMoverStepContext::StaticStruct());
			Arguments.SetValueStruct(Request.Binding->ContextParameterName, Context);
			bRan = PinnedComponent->RunEventByName_ThreadUnsafe(Request.Binding->EventName, StepSeconds, Arguments);
		}
		if (!bRan)
		{
			UE_LOGF(LogUAFMover, Verbose, "%ls: event '%ls' did not run for graph '%ls' on frame %d", *GetNameSafe(PinnedComponent.Get()), *Request.Binding->EventName.ToString(), *Request.Binding->GraphId.ToString(), Frame);
			Result.Frame = INDEX_NONE;
			return nullptr;
		}
		if (Entry.Snapshot.IsValid())
		{
			Entry.CapturedFrame = Frame;
		}

		// A step with no pose carries no pose entry: nothing to marshal to the game thread, nothing to interpolate
		if (FMoverDataCollection* StepOutput = Request.Simulation->GetStepAdditionalOutputData())
		{
			if (Result.bPoseWritten)
			{
				StepOutput->FindOrAddMutableDataByType<FUAFMoverPose>() = Pose;
			}
			else
			{
				StepOutput->RemoveDataByType(FUAFMoverPose::StaticStruct());
			}
		}

		if (bCVDTracePose && Result.bPoseWritten && Pose.LODPose.IsValid() && Pose.LODPose.RefPose != nullptr)
		{
			const FMoverDefaultSyncState* SyncState = Request.StartState->SyncState.SyncStateCollection.FindDataByType<FMoverDefaultSyncState>();
			if (SyncState)
			{
				const TArrayView<const FBoneIndexType> ParentIndices = Pose.LODPose.RefPose->GetLODBoneIndexToParentLODBoneIndexMap(Pose.LODPose.LODLevel);
				UE::UAF::TTransformArray<FDefaultAllocator> MeshSpace = Pose.LODPose.LocalTransforms;
				UE::UAF::ConvertPoseLocalToMeshRotationTranslation(MeshSpace.GetView(), ParentIndices);

				const FTransform ToWorld(SyncState->GetOrientation_WorldSpace(), SyncState->GetLocation_WorldSpace());
				const FColor PoseColor = Request.Host->IsAuthority() ? FColor::Red : FColor::Blue;
				const auto View = MeshSpace.GetConstView();
				const int32 NumBones = FMath::Min(View.Num(), ParentIndices.Num());
				for (int32 BoneIndex = 1; BoneIndex < NumBones; ++BoneIndex)
				{
					const int32 ParentIndex = ParentIndices[BoneIndex];
					if (ParentIndex < 0 || ParentIndex >= View.Num())
					{
						continue;
					}
					const FVector BonePos   = ToWorld.TransformPosition(View[BoneIndex].GetTranslation());
					const FVector ParentPos = ToWorld.TransformPosition(View[ParentIndex].GetTranslation());
					CVD_TRACE_DEBUG_DRAW_LINE(ParentPos, BonePos, FName("UAFPose"), PoseColor, INDEX_NONE);
				}
			}
		}
		return &Result;
	}
}
