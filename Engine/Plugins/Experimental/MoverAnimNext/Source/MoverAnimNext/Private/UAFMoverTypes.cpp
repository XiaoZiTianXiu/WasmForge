// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UAFMoverTypes.h"

#include "HAL/IConsoleManager.h"
#include "TransformArrayOperations.h"
#include "UAFMoverLog.h"

#include <atomic>

#include UE_INLINE_GENERATED_CPP_BY_NAME(UAFMoverTypes)

namespace UE::UAF::Mover
{
	static bool bReconcileOnSnapshotDivergence = true;
	static FAutoConsoleVariableRef CVarReconcileOnSnapshotDivergence(
		TEXT("UAFMover.ReconcileOnSnapshotDivergence"),
		bReconcileOnSnapshotDivergence,
		TEXT("When the UAF graph snapshot is in the Mover sync state (UAFMover.SnapshotInSyncState), any byte of difference "
			 "between the client's and the server's snapshot requests a resimulation. Off: the snapshot never requests one."));
}

FUAFMoverGraphBinding* FUAFMoverExtensionData::FindGraph(FName GraphId)
{
	return Graphs.FindByPredicate([GraphId](const FUAFMoverGraphBinding& Binding) { return Binding.GraphId == GraphId; });
}

const FUAFMoverGraphSnapshotEntry* FUAFMoverGraphSnapshot::FindEntry(FName GraphId) const
{
	return Entries.FindByPredicate([GraphId](const FUAFMoverGraphSnapshotEntry& Candidate) { return Candidate.GraphId == GraphId; });
}

FUAFMoverGraphSnapshotEntry& FUAFMoverGraphSnapshot::FindOrAddEntry(FName GraphId)
{
	if (FUAFMoverGraphSnapshotEntry* Entry = Entries.FindByPredicate([GraphId](const FUAFMoverGraphSnapshotEntry& Candidate) { return Candidate.GraphId == GraphId; }))
	{
		return *Entry;
	}
	FUAFMoverGraphSnapshotEntry& Added = Entries.AddDefaulted_GetRef();
	Added.GraphId = GraphId;
	return Added;
}

FUAFMoverGraphStepResult* FUAFMoverGraphStepResults::FindResult(FName GraphId)
{
	return Results.FindByPredicate([GraphId](const FUAFMoverGraphStepResult& Candidate) { return Candidate.GraphId == GraphId; });
}

FUAFMoverGraphStepResult& FUAFMoverGraphStepResults::FindOrAddResult(FName GraphId)
{
	if (FUAFMoverGraphStepResult* Result = FindResult(GraphId))
	{
		return *Result;
	}
	FUAFMoverGraphStepResult& Added = Results.AddDefaulted_GetRef();
	Added.GraphId = GraphId;
	return Added;
}

void FUAFMoverTrajectoryHistory::Record(const FMoverTickStartData& StartState, const FMoverTimeStep& TimeStep)
{
	const FMoverDefaultSyncState* SyncState = StartState.SyncState.SyncStateCollection.FindDataByType<FMoverDefaultSyncState>();
	if (!SyncState)
	{
		return;
	}

	// Drop samples at or after the current time: a second graph in the same step, or a history restored from a later
	// frame, would not add new data.
	while (!Samples.IsEmpty() && Samples.Last().SimTimeMs >= TimeStep.BaseSimTimeMs)
	{
		Samples.Pop(EAllowShrinking::No);
	}

	int32 NumExpired = 0;
	const double OldestKeptMs = TimeStep.BaseSimTimeMs - MaxSeconds * 1000.0;
	while (NumExpired < Samples.Num() && Samples[NumExpired].SimTimeMs < OldestKeptMs)
	{
		++NumExpired;
	}
	if (NumExpired > 0)
	{
		Samples.RemoveAt(0, NumExpired, EAllowShrinking::No);
	}

	FUAFMoverTrajectoryHistorySample& Sample = Samples.AddDefaulted_GetRef();
	Sample.Position = SyncState->GetLocation_WorldSpace();
	Sample.Facing = SyncState->GetOrientation_WorldSpace().Quaternion();
	Sample.SimTimeMs = TimeStep.BaseSimTimeMs;
}

void FUAFMoverTrajectoryHistory::ToString(FAnsiStringBuilderBase& Out) const
{
	Out.Appendf("TrajectoryHistory: %d sample(s)", Samples.Num());
	if (!Samples.IsEmpty())
	{
		Out.Appendf(", %.0f ms to %.0f ms", Samples[0].SimTimeMs, Samples.Last().SimTimeMs);
	}
	Out.Append("\n");
}

void FUAFMoverGraphStepResults::ToString(FAnsiStringBuilderBase& Out) const
{
	Out.Appendf("GraphStepResults: %d graph(s)\n", Results.Num());
	for (const FUAFMoverGraphStepResult& Result : Results)
	{
		Out.Appendf("  %s: frame %d, weight %.2f, root motion %s, final move %s, pose %s\n",
			TCHAR_TO_ANSI(*Result.GraphId.ToString()),
			Result.Frame,
			Result.BlendWeight,
			Result.bRootMotionWritten ? "yes" : "no",
			Result.bFinalMoveWritten ? "yes" : "no",
			Result.bPoseWritten ? "yes" : "no");
	}
}

bool FUAFMoverGraphSnapshot::NetSerialize(FArchive& Ar, UPackageMap* Map, bool& bOutSuccess)
{
	int32 NumEntries = Entries.Num();
	Ar << NumEntries;
	if (Ar.IsLoading())
	{
		Entries.SetNum(NumEntries);
	}
	for (FUAFMoverGraphSnapshotEntry& Entry : Entries)
	{
		// Names go through as strings: a network archive cannot serialize an FName without a name table
		FString GraphId = Entry.GraphId.ToString();
		Ar << GraphId;
		if (Ar.IsLoading())
		{
			Entry.GraphId = FName(*GraphId);
		}
		Ar << Entry.Snapshot.NodeData;
		Ar << Entry.CapturedFrame;
	}
	bOutSuccess = !Ar.IsError();
	return bOutSuccess;
}

bool FUAFMoverGraphSnapshot::ShouldReconcile(const FMoverDataStructBase& AuthorityState) const
{
	// Only reached when the snapshot is a sync-state entry. The graph is meant to be deterministic given the same
	// inputs, so a differing snapshot is a divergence like any other in the frame; the CVar turns it into a
	// correction, or only logs it (Verbose) to measure how often the graphs disagree.
	const TArray<FUAFMoverGraphSnapshotEntry>& Theirs = static_cast<const FUAFMoverGraphSnapshot&>(AuthorityState).Entries;
	auto Divergence = [this, &Theirs]() -> FString
	{
		if (Entries.Num() != Theirs.Num())
		{
			return FString::Printf(TEXT("%d graphs here, %d on the server"), Entries.Num(), Theirs.Num());
		}
		for (int32 Index = 0; Index < Entries.Num(); ++Index)
		{
			const TArray<uint8>& MyBytes = Entries[Index].Snapshot.NodeData;
			const TArray<uint8>& TheirBytes = Theirs[Index].Snapshot.NodeData;
			if (Entries[Index].GraphId != Theirs[Index].GraphId)
			{
				return FString::Printf(TEXT("graph '%s' here, '%s' on the server"), *Entries[Index].GraphId.ToString(), *Theirs[Index].GraphId.ToString());
			}
			if (MyBytes.Num() != TheirBytes.Num() || FMemory::Memcmp(MyBytes.GetData(), TheirBytes.GetData(), MyBytes.Num()) != 0)
			{
				return FString::Printf(TEXT("graph '%s': %d bytes here, %d on the server"), *Entries[Index].GraphId.ToString(), MyBytes.Num(), TheirBytes.Num());
			}
		}
		return FString();
	}();

	if (Divergence.IsEmpty())
	{
		return false;
	}
	if (!UE::UAF::Mover::bReconcileOnSnapshotDivergence)
	{
		UE_LOGF(LogUAFMover, Verbose, "Graph snapshot differs from the server's (%ls); not requesting a correction, UAFMover.ReconcileOnSnapshotDivergence is off", *Divergence);
		return false;
	}
	return true;
}

bool FUAFMoverGraphStepResults::NetSerialize(FArchive& Ar, UPackageMap* Map, bool& bOutSuccess)
{
	int32 NumResults = Results.Num();
	Ar << NumResults;
	if (Ar.IsLoading())
	{
		Results.SetNum(NumResults);
	}
	for (FUAFMoverGraphStepResult& Result : Results)
	{
		// Names go through as strings: a network archive cannot serialize an FName without a name table
		FString GraphId = Result.GraphId.ToString();
		Ar << GraphId;
		if (Ar.IsLoading())
		{
			Result.GraphId = FName(*GraphId);
		}
		Ar << Result.Frame;
		Ar << Result.RootMotionDelta;
		Ar << Result.bRootMotionWritten;
		Ar << Result.BlendWeight;
		Ar << Result.bKeepBaseVerticalVelocity;
		Ar << Result.bApplyRootMotionRotation;
		Ar << Result.FinalLinearVelocity;
		Ar << Result.FinalAngularVelocityDegrees;
		Ar << Result.bFinalMoveWritten;
		Ar << Result.bPoseWritten;
	}
	bOutSuccess = !Ar.IsError();
	return bOutSuccess;
}

bool FUAFMoverGraphStepResults::ShouldReconcile(const FMoverDataStructBase& AuthorityState) const
{
	// Derived from the rest of the step state, so it never requests its own correction.
	return false;
}

void FUAFMoverGraphStepResults::Interpolate(const FMoverDataStructBase& From, const FMoverDataStructBase& To, float Pct)
{
	*this = static_cast<const FUAFMoverGraphStepResults&>(To);
}

bool FUAFMoverTrajectoryHistory::NetSerialize(FArchive& Ar, UPackageMap* Map, bool& bOutSuccess)
{
	int32 NumSamples = Samples.Num();
	Ar << NumSamples;
	if (Ar.IsLoading())
	{
		Samples.SetNum(NumSamples);
	}
	for (FUAFMoverTrajectoryHistorySample& Sample : Samples)
	{
		Ar << Sample.Position;
		Ar << Sample.Facing;
		Ar << Sample.SimTimeMs;
	}
	bOutSuccess = !Ar.IsError();
	return bOutSuccess;
}

bool FUAFMoverTrajectoryHistory::ShouldReconcile(const FMoverDataStructBase& AuthorityState) const
{
	// Derived from the recorded sync-state transforms, which are compared directly.
	return false;
}

void FUAFMoverTrajectoryHistory::Interpolate(const FMoverDataStructBase& From, const FMoverDataStructBase& To, float Pct)
{
	*this = static_cast<const FUAFMoverTrajectoryHistory&>(To);
}

void FUAFMoverGraphSnapshot::Interpolate(const FMoverDataStructBase& From, const FMoverDataStructBase& To, float Pct)
{
	// Opaque bytes cannot be blended; take the nearer frame.
	*this = static_cast<const FUAFMoverGraphSnapshot&>(Pct < 0.5f ? From : To);
}

void FUAFMoverGraphSnapshot::ToString(FAnsiStringBuilderBase& Out) const
{
	Out.Appendf("GraphSnapshot: %d graph(s)\n", Entries.Num());
	for (const FUAFMoverGraphSnapshotEntry& Entry : Entries)
	{
		Out.Appendf("  %s: %d bytes\n", TCHAR_TO_ANSI(*Entry.GraphId.ToString()), Entry.Snapshot.NodeData.Num());
	}
}

void FUAFMoverPose::Interpolate(const FMoverDataStructBase& From, const FMoverDataStructBase& To, float Pct)
{
	const FUAFMoverPose& FromPose = static_cast<const FUAFMoverPose&>(From);
	const FUAFMoverPose& ToPose = static_cast<const FUAFMoverPose&>(To);

	const int32 NumTransforms = FromPose.LODPose.LocalTransforms.Num();
	const bool bCanBlend = !FromPose.bIsRefPose && !ToPose.bIsRefPose
		&& NumTransforms > 0
		&& NumTransforms == ToPose.LODPose.LocalTransforms.Num()
		&& FromPose.LODPose.LODLevel == ToPose.LODPose.LODLevel;
	if (!bCanBlend)
	{
		*this = (Pct < 0.5f) ? FromPose : ToPose;
		return;
	}

	// Weighted sum of the two poses; rotations come out unnormalized and are fixed up after
	*this = FromPose;
	UE::UAF::BlendOverwriteWithScale(LODPose.LocalTransforms.GetView(), FromPose.LODPose.LocalTransforms.GetConstView(), 1.0f - Pct);
	UE::UAF::BlendAddWithScale(LODPose.LocalTransforms.GetView(), ToPose.LODPose.LocalTransforms.GetConstView(), Pct);
	UE::UAF::NormalizeRotations(LODPose.LocalTransforms.GetView());
}

void FUAFMoverPose::ToString(FAnsiStringBuilderBase& Out) const
{
	Out.Appendf("Pose: %d bones, LOD %d%s\n", LODPose.LocalTransforms.Num(), LODPose.LODLevel, bIsRefPose ? " (ref pose)" : "");
}

namespace UE::UAF::Mover
{
	static thread_local uint32 GCurrentStepRunSerial = 0;
	static std::atomic<uint32> GNextStepRunSerial{ 1 };

	uint32 CurrentStepRunSerial()
	{
		return GCurrentStepRunSerial;
	}

	FUAFMoverStepRunScope::FUAFMoverStepRunScope(FUAFMoverStepContext& Context)
	{
		uint32 Serial = GNextStepRunSerial.fetch_add(1);
		if (Serial == 0)
		{
			Serial = GNextStepRunSerial.fetch_add(1);
		}
		Context.RunSerial = Serial;
		GCurrentStepRunSerial = Serial;
	}

	FUAFMoverStepRunScope::~FUAFMoverStepRunScope()
	{
		GCurrentStepRunSerial = 0;
	}
}

bool FUAFMoverStepContext::IsInStep() const
{
	return StartState != nullptr && SimContext != nullptr && RunSerial != 0 && RunSerial == UE::UAF::Mover::CurrentStepRunSerial();
}

const FTransformTrajectory* FUAFMoverStepContext::GetPredictedTrajectory() const
{
	if (Scratch == nullptr)
	{
		return nullptr;
	}
	if (Scratch->bPredictedTrajectoryResolved)
	{
		return Scratch->PredictedTrajectory.GetPtrOrNull();
	}
	Scratch->bPredictedTrajectoryResolved = true;

	if (!Host || !StartState || PredictionSteps <= 0)
	{
		return nullptr;
	}

	FUAFMoverPredictedTrajectory Predicted;
	const bool bPredicted = Host->PredictTrajectory(
		TimeStep,
		*StartState,
		PredictionSteps,
		PredictionSecondsPerStep,
		Predicted);
	if (bPredicted && !Predicted.Deltas.IsEmpty())
	{
		// The host predicts as a chain of per-sample deltas anchored at the start state. Convert to world-space samples
		// timed from there. Deltas[0] is the identity anchored at BaseTransform; each later delta is relative to the
		// previous sample.
		const TArray<FTrajectorySampleInfo>& Deltas = Predicted.Deltas;
		FTransformTrajectory& Trajectory = Scratch->PredictedTrajectory.Emplace();
		Trajectory.Samples.Reserve(Deltas.Num());

		FTransform WorldTransform = Predicted.BaseTransform;
		const double StepTimeMs = Deltas[0].SimTimeMs;
		for (int32 Index = 0; Index < Deltas.Num(); ++Index)
		{
			if (Index > 0)
			{
				WorldTransform = Deltas[Index].Transform * WorldTransform;
			}

			FTransformTrajectorySample& Sample = Trajectory.Samples.AddDefaulted_GetRef();
			Sample.Position = WorldTransform.GetTranslation();
			Sample.Facing = WorldTransform.GetRotation();
			Sample.TimeInSeconds = static_cast<float>((Deltas[Index].SimTimeMs - StepTimeMs) * 0.001);
		}
	}

	return Scratch->PredictedTrajectory.GetPtrOrNull();
}

const FTransformTrajectory* FUAFMoverStepContext::GetPredictedTrajectoryForMotionMatching(const FUAFMotionMatchingTrajectoryParams& Params) const
{
	if (Scratch == nullptr)
	{
		return nullptr;
	}
	if (Scratch->bMotionMatchingPredictedTrajectoryResolved)
	{
		return Scratch->MotionMatchingPredictedTrajectory.GetPtrOrNull();
	}
	Scratch->bMotionMatchingPredictedTrajectoryResolved = true;

	if (!Host || !StartState)
	{
		return nullptr;
	}

	const FMoverDefaultSyncState* DefaultSyncState = StartState->SyncState.SyncStateCollection.FindDataByType<FMoverDefaultSyncState>();
	if (!DefaultSyncState)
	{
		return nullptr;
	}

	const FTransform VisualRelativeTransform = Host->GetVisualRelativeTransform();

	// Current transform in visual component world space (t = 0)
	const FTransform CurrentTransform = VisualRelativeTransform * DefaultSyncState->GetTransform_WorldSpace();

	const int32 NumHistory = FMath::Max(0, Params.NumHistorySamples);
	const int32 NumFuture = FMath::Max(0, Params.NumFutureSamples);
	FTransformTrajectory& Trajectory = Scratch->MotionMatchingPredictedTrajectory.Emplace();
	Trajectory.Samples.Reserve(NumHistory + 1 + NumFuture);

	// Past history samples from the simulation local state (oldest to newest, t < 0), converted to visual component space.
	TArray<FTransformTrajectorySample, TInlineAllocator<128>> HistRaw;
	if (const FUAFMoverTrajectoryHistory* History = Host->GetStepState().FindDataByType<FUAFMoverTrajectoryHistory>())
	{
		for (const FUAFMoverTrajectoryHistorySample& Sample : History->Samples)
		{
			if (Sample.SimTimeMs >= TimeStep.BaseSimTimeMs)
			{
				break;
			}
			const FTransform VisualTransform = VisualRelativeTransform * FTransform(Sample.Facing, Sample.Position);
			FTransformTrajectorySample& Raw = HistRaw.AddDefaulted_GetRef();
			Raw.Position = VisualTransform.GetTranslation();
			Raw.Facing = VisualTransform.GetRotation();
			Raw.TimeInSeconds = static_cast<float>((Sample.SimTimeMs - TimeStep.BaseSimTimeMs) * 0.001);
		}
	}
	const int32 NumHistRaw = HistRaw.Num();

	auto ResampleHistory = [&](float TargetTime) -> TPair<FVector, FQuat>
	{
		if (NumHistRaw == 0)
		{
			return { CurrentTransform.GetTranslation(), CurrentTransform.GetRotation() };
		}

		// HistRaw is sorted ascending by time; find the first sample at or after TargetTime
		int32 UpperIdx = NumHistRaw - 1;
		bool bAfterAll = true;
		for (int32 j = 0; j < NumHistRaw; ++j)
		{
			if (HistRaw[j].TimeInSeconds >= TargetTime)
			{
				UpperIdx = j;
				bAfterAll = false;
				break;
			}
		}
		const int32 LowerIdx = FMath::Max(0, UpperIdx - 1);

		if (bAfterAll || LowerIdx == UpperIdx)
		{
			return { HistRaw[UpperIdx].Position, HistRaw[UpperIdx].Facing };
		}

		const FTransformTrajectorySample& Before = HistRaw[LowerIdx];
		const FTransformTrajectorySample& After = HistRaw[UpperIdx];
		const float Range = After.TimeInSeconds - Before.TimeInSeconds;
		const float Alpha = FMath::IsNearlyZero(Range) ? 0.f : FMath::Clamp((TargetTime - Before.TimeInSeconds) / Range, 0.f, 1.f);
		return
		{
			FMath::Lerp(Before.Position, After.Position, Alpha),
			FQuat::Slerp(Before.Facing, After.Facing, Alpha)
		};
	};

	for (int32 i = 0; i < NumHistory; ++i)
	{
		const float TargetTime = static_cast<float>(i - NumHistory) * Params.HistoryStepSeconds;
		const TPair<FVector, FQuat> HistSample = ResampleHistory(TargetTime);
		FTransformTrajectorySample& S = Trajectory.Samples.AddDefaulted_GetRef();
		S.TimeInSeconds = TargetTime;
		S.Position = HistSample.Key;
		S.Facing = HistSample.Value;
	}

	// Current sample (t = 0)
	{
		FTransformTrajectorySample& S = Trajectory.Samples.AddDefaulted_GetRef();
		S.TimeInSeconds = 0.f;
		S.Position = CurrentTransform.GetTranslation();
		S.Facing = CurrentTransform.GetRotation();
	}

	// Future samples from GetPredictedTrajectory (actor-root space), resampled and converted to visual component space
	const FTransformTrajectory* PredictedFuture = GetPredictedTrajectory();
	const TArray<FTransformTrajectorySample>* FutureRaw = PredictedFuture ? &PredictedFuture->Samples : nullptr;
	const int32 NumFutureRaw = FutureRaw ? FutureRaw->Num() : 0;

	for (int32 i = 1; i <= NumFuture; ++i)
	{
		const float TargetTime = static_cast<float>(i) * Params.FutureStepSeconds;
		FTransformTrajectorySample& OutSample = Trajectory.Samples.AddDefaulted_GetRef();
		OutSample.TimeInSeconds = TargetTime;

		if (NumFutureRaw == 0)
		{
			OutSample.Position = CurrentTransform.GetTranslation();
			OutSample.Facing = CurrentTransform.GetRotation();
			continue;
		}

		int32 UpperIdx = NumFutureRaw - 1;
		bool bAfterAll = true;
		for (int32 j = 0; j < NumFutureRaw; ++j)
		{
			if ((*FutureRaw)[j].TimeInSeconds >= TargetTime)
			{
				UpperIdx = j;
				bAfterAll = false;
				break;
			}
		}
		const int32 LowerIdx = FMath::Max(0, UpperIdx - 1);

		FVector InterpPos;
		FQuat InterpFacing;
		if (bAfterAll || LowerIdx == UpperIdx)
		{
			InterpPos = (*FutureRaw)[UpperIdx].Position;
			InterpFacing = (*FutureRaw)[UpperIdx].Facing;
		}
		else
		{
			const FTransformTrajectorySample& Before = (*FutureRaw)[LowerIdx];
			const FTransformTrajectorySample& After = (*FutureRaw)[UpperIdx];
			const float Range = After.TimeInSeconds - Before.TimeInSeconds;
			const float Alpha = FMath::IsNearlyZero(Range) ? 0.f : FMath::Clamp((TargetTime - Before.TimeInSeconds) / Range, 0.f, 1.f);
			InterpPos = FMath::Lerp(Before.Position, After.Position, Alpha);
			InterpFacing = FQuat::Slerp(Before.Facing, After.Facing, Alpha);
		}

		// Future trajectory is in actor-root space; convert to visual component space.
		const FTransform ActorTransform(InterpFacing, InterpPos);
		const FTransform VisualTransform = VisualRelativeTransform * ActorTransform;
		OutSample.Position = VisualTransform.GetTranslation();
		OutSample.Facing = VisualTransform.GetRotation();
	}

	return &Scratch->MotionMatchingPredictedTrajectory.GetValue();
}
