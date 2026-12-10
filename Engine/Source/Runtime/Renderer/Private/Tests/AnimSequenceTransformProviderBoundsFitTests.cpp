// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "CoreTypes.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Misc/AutomationTest.h"
#include "Skinning/AnimSequenceTransformProvider.h"
#include "Skinning/AnimSequenceTransformProviderBoundsDispatch.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAnimSequenceTransformProviderBoundsFitTrackerTest,
	"System.Renderer.AnimSequenceTransformProvider.BoundsFitTracker",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter)

bool FAnimSequenceTransformProviderBoundsFitTrackerTest::RunTest(const FString& Parameters)
{
	using namespace UE::AnimSequenceTransformProvider;

	FBoundsFitTracker Tracker;
	Tracker.Reset(2, false, 10u);
	Tracker.Reset(2, true, 11u);
	TestEqual(TEXT("Both variants are pending"), Tracker.GetNumPending(), 2u);
	TestTrue(TEXT("Primary is active"), Tracker.IsActive(2, false));
	TestTrue(TEXT("Opposite is active"), Tracker.IsActive(2, true));
	TestNull(TEXT("Variants size independently"), Tracker.Find(3, true));

	Tracker.Reset(2, true, 11u);
	TestEqual(TEXT("Resetting to the same generation is a no-op"), Tracker.GetNumPending(), 2u);

	TestFalse(TEXT("Passes that are not in flight are ignored"), Tracker.CompletePass(2, false, 10u));
	TestFalse(TEXT("A stale generation does not start"), Tracker.StartPass(2, false, 9u));

	TestTrue(TEXT("Primary starts"), Tracker.StartPass(2, false, 10u));
	TestFalse(TEXT("An in-flight fit does not start twice"), Tracker.StartPass(2, false, 10u));
	TestTrue(TEXT("In-flight primary is still active"), Tracker.IsActive(2, false));

	Tracker.RequeuePass(2, false, 10u);
	TestTrue(TEXT("A requeued fit can start again"), Tracker.StartPass(2, false, 10u));
	TestEqual(TEXT("Requeueing keeps the fit pending"), Tracker.GetNumPending(), 2u);

	TestTrue(TEXT("Opposite starts"), Tracker.StartPass(2, true, 11u));
	TestFalse(TEXT("Generation mismatch is ignored"), Tracker.CompletePass(2, true, 10u));

	TestTrue(TEXT("A single pass completes the primary fit"), Tracker.CompletePass(2, false, 10u));
	TestFalse(TEXT("Completed primary is inactive"), Tracker.IsActive(2, false));
	TestFalse(TEXT("A completed fit does not complete twice"), Tracker.CompletePass(2, false, 10u));
	TestTrue(TEXT("Opposite is unaffected by primary completion"), Tracker.IsActive(2, true));
	TestEqual(TEXT("Primary completion releases one pending fit"), Tracker.GetNumPending(), 1u);

	TestTrue(TEXT("The opposite fit completes"), Tracker.CompletePass(2, true, 11u));
	TestEqual(TEXT("All fits released"), Tracker.GetNumPending(), 0u);

	Tracker.Reset(2, false, 10u);
	TestFalse(TEXT("A completed generation is not requested again on the same proxy"), Tracker.StartPass(2, false, 10u));

	Tracker.Reset(2, true, 12u);
	Tracker.Reset(2, true, 0u);
	TestEqual(TEXT("Releasing an unfinished fit releases its pending count"), Tracker.GetNumPending(), 0u);
	TestFalse(TEXT("Released variant is inactive"), Tracker.IsActive(2, true));

	Tracker.Reset(0, false, 20u);
	Tracker.Reset(0, false, 21u);
	TestEqual(TEXT("Replacing a pending generation does not leak"), Tracker.GetNumPending(), 1u);
	Tracker.Reset(-1, true, 30u);
	TestEqual(TEXT("Negative slots are ignored"), Tracker.GetNumPending(), 1u);

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAnimSequenceTransformProviderBoundsFitDecisionTest,
	"System.Renderer.AnimSequenceTransformProvider.BoundsFitDecision",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter)

bool FAnimSequenceTransformProviderBoundsFitDecisionTest::RunTest(const FString& Parameters)
{
	using namespace UE::AnimSequenceTransformProvider;

	// Every combination of inputs, checked against the decision rules stated as properties.
	const EBoundsFitStage Stages[] = { EBoundsFitStage::Idle, EBoundsFitStage::Pending, EBoundsFitStage::InFlight, EBoundsFitStage::Complete };
	int32 NumCases = 0;
	int32 NumMismatches = 0;
	for (const uint32 Generation : { 0u, 5u })
	{
		for (const EBoundsFitStage Stage : Stages)
		{
			for (uint32 Bits = 0; Bits < (1u << 8); ++Bits)
			{
				FBoundsFitInputs Inputs;
				Inputs.Generation = Generation;
				Inputs.Stage = Stage;
				Inputs.bHasSequence = (Bits & (1u << 0)) != 0;
				Inputs.bAdditive = (Bits & (1u << 1)) != 0;
				Inputs.NumFrames = (Bits & (1u << 2)) != 0 ? 3u : 0u;
				Inputs.bAllFramesResident = (Bits & (1u << 3)) != 0;
				Inputs.bShapesResident = (Bits & (1u << 4)) != 0;
				Inputs.bNeedsMirrorTable = (Bits & (1u << 5)) != 0;
				Inputs.bMirrorTableResident = (Bits & (1u << 6)) != 0;
				Inputs.bShapesCannotFit = (Bits & (1u << 7)) != 0;

				const bool bFitPending = Generation != 0u && Stage == EBoundsFitStage::Pending;
				const bool bNeverProducesBounds = !Inputs.bHasSequence || Inputs.bAdditive || Inputs.NumFrames == 0u || Inputs.bShapesCannotFit;
				const bool bStillUploading = !Inputs.bAllFramesResident || !Inputs.bShapesResident || (Inputs.bNeedsMirrorTable && !Inputs.bMirrorTableResident);
				const EBoundsFitDecision Expected = !bFitPending ? EBoundsFitDecision::None
					: bNeverProducesBounds ? EBoundsFitDecision::Fail
					: bStillUploading ? EBoundsFitDecision::Wait
					: EBoundsFitDecision::Dispatch;

				++NumCases;
				if (DecideBoundsFit(Inputs) != Expected)
				{
					++NumMismatches;
					AddError(FString::Printf(TEXT("Decision mismatch: generation %u, stage %d, bits 0x%02x"), Generation, int32(Stage), Bits));
				}
			}
		}
	}

	TestEqual(TEXT("Every input combination was checked"), NumCases, 2 * 4 * 256);
	TestEqual(TEXT("No decision mismatches"), NumMismatches, 0);

	// Spot checks for the rules that caused stuck fits before.
	FBoundsFitInputs ZeroFrames;
	ZeroFrames.Generation = 1u;
	ZeroFrames.Stage = EBoundsFitStage::Pending;
	ZeroFrames.bHasSequence = true;
	TestTrue(TEXT("A sequence without frames fails instead of waiting to become resident"), DecideBoundsFit(ZeroFrames) == EBoundsFitDecision::Fail);

	FBoundsFitInputs NoMirrorData = ZeroFrames;
	NoMirrorData.NumFrames = 4u;
	NoMirrorData.bAllFramesResident = true;
	NoMirrorData.bShapesResident = true;
	TestTrue(TEXT("A mirror request without mirror data dispatches unmirrored"), DecideBoundsFit(NoMirrorData) == EBoundsFitDecision::Dispatch);

	// A shape set with nothing to fit is never resident, so waiting on it would keep the slot pending forever.
	FBoundsFitInputs NoShapes = NoMirrorData;
	NoShapes.bShapesResident = false;
	NoShapes.bShapesCannotFit = true;
	TestTrue(TEXT("A shape set with nothing to fit fails instead of waiting"), DecideBoundsFit(NoShapes) == EBoundsFitDecision::Fail);

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAnimSequenceTransformProviderBoundsFitReduceTest,
	"System.Renderer.AnimSequenceTransformProvider.BoundsFitReduce",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter)

bool FAnimSequenceTransformProviderBoundsFitReduceTest::RunTest(const FString& Parameters)
{
	using namespace UE::AnimSequenceTransformProvider;

	struct FEntry
	{
		int32 FitId;
		bool bValid;
		double Center;
	};

	// One entry per sampled frame, as the readback delivers them.
	const TArray<FEntry> Entries =
	{
		{ 0, true, 0.0 }, { 0, true, 10.0 }, { 0, true, 5.0 },
		{ 1, false, 0.0 }, { 1, true, 1.0 },
		{ 2, true, 0.0 }, { 2, false, 0.0 }, { 2, true, 2.0 },
		{ 3, true, 7.0 },
		{ 4, false, 0.0 }, { 4, false, 0.0 },
	};

	const auto IsSameFit = [&Entries](int32 PreviousIndex, int32 Index)
	{
		return Entries[PreviousIndex].FitId == Entries[Index].FitId;
	};

	const auto GetEntryBounds = [&Entries](int32 Index, FBox& OutBounds)
	{
		OutBounds = FBox(FVector(Entries[Index].Center - 1.0), FVector(Entries[Index].Center + 1.0));
		return Entries[Index].bValid;
	};

	TArray<FBoundsFitRun> Runs;
	ReduceBoundsFitEntries(Entries.Num(), IsSameFit, GetEntryBounds, Runs);
	if (!TestEqual(TEXT("One run per fit"), Runs.Num(), 5))
	{
		return false;
	}

	TestEqual(TEXT("Runs keep their frame counts"), Runs[0].NumEntries, 3);
	TestEqual(TEXT("Runs start at their first frame"), Runs[2].FirstEntry, 5);
	TestTrue(TEXT("A fit with every frame valid is accepted"), Runs[0].bAccepted);
	TestTrue(TEXT("An accepted fit unions every frame"), Runs[0].Bounds.Min.Equals(FVector(-1.0)) && Runs[0].Bounds.Max.Equals(FVector(11.0)));
	TestFalse(TEXT("A fit whose first frame is invalid is rejected"), Runs[1].bAccepted);
	TestFalse(TEXT("A fit with an invalid middle frame is rejected"), Runs[2].bAccepted);
	TestTrue(TEXT("A single-frame fit is accepted"), Runs[3].bAccepted);
	TestFalse(TEXT("A fit with no valid frame is rejected"), Runs[4].bAccepted);

	ReduceBoundsFitEntries(0, IsSameFit, GetEntryBounds, Runs);
	TestEqual(TEXT("No entries produce no runs"), Runs.Num(), 0);

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAnimSequenceTransformProviderBoundsDispatchSplitTest,
	"System.Renderer.AnimSequenceTransformProvider.BoundsDispatchSplit",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter)

bool FAnimSequenceTransformProviderBoundsDispatchSplitTest::RunTest(const FString& Parameters)
{
	using namespace UE::AnimSequenceTransformProvider;

	struct FCase
	{
		const TCHAR* Name;
		uint32 NumRequests;
		uint32 InstancesPerGroup;
		uint32 MaxGroupsPerDispatch;
		int32 ExpectedNumChunks;
	};

	const FCase Cases[] =
	{
		{ TEXT("No requests"), 0u, 4u, 10u, 0 },
		{ TEXT("Fits in one dispatch"), 37u, 4u, 10u, 1 },
		{ TEXT("Exactly one full dispatch"), 40u, 4u, 10u, 1 },
		{ TEXT("One request over the limit"), 41u, 4u, 10u, 2 },
		{ TEXT("Several dispatches with a remainder"), 105u, 4u, 10u, 3 },
		{ TEXT("One group per dispatch"), 7u, 3u, 1u, 3 },
		{ TEXT("One instance per group"), 5u, 1u, 2u, 3 },
		{ TEXT("Limit large enough to overflow 32 bits"), 1000u, 32u, MAX_uint32, 1 },
	};

	for (const FCase& Case : Cases)
	{
		const FBoundsDispatchChunks Chunks = SplitBoundsDispatch(Case.NumRequests, Case.InstancesPerGroup, Case.MaxGroupsPerDispatch);
		TestEqual(FString::Printf(TEXT("%s: chunk count"), Case.Name), Chunks.Num(), Case.ExpectedNumChunks);

		// Chunks cover every request once, in order, each within the group limit and with enough groups for its requests.
		uint32 NextRequest = 0;
		for (const FBoundsDispatchChunk& Chunk : Chunks)
		{
			TestEqual(FString::Printf(TEXT("%s: chunk starts where the previous ended"), Case.Name), Chunk.FirstRequest, NextRequest);
			TestTrue(FString::Printf(TEXT("%s: chunk is not empty"), Case.Name), Chunk.NumRequests > 0u);
			TestTrue(FString::Printf(TEXT("%s: chunk is within the group limit"), Case.Name), Chunk.NumGroups <= Case.MaxGroupsPerDispatch);
			TestEqual(FString::Printf(TEXT("%s: chunk has just enough groups"), Case.Name), Chunk.NumGroups, FMath::DivideAndRoundUp(Chunk.NumRequests, Case.InstancesPerGroup));
			NextRequest += Chunk.NumRequests;
		}
		TestEqual(FString::Printf(TEXT("%s: all requests covered"), Case.Name), NextRequest, Case.NumRequests);
	}

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAnimSequenceTransformProviderMirrorBoundsVariantTest,
	"System.Renderer.AnimSequenceTransformProvider.MirrorBoundsVariant",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter)

bool FAnimSequenceTransformProviderMirrorBoundsVariantTest::RunTest(const FString& Parameters)
{
	using UE::AnimSequenceTransformProvider::SelectMirrorBoundsVariant;

	int32 Primary0 = 0;
	int32 Primary1 = 1;
	int32 Opposite0 = 10;
	TArray<int32*> Records = { &Primary0, &Primary1 };
	TArray<int32*> OppositeRecords = { &Opposite0, nullptr };
	TArray<int32*> NoOppositeRecords;

	TestTrue(TEXT("Unmirrored track uses the authored variant"), SelectMirrorBoundsVariant<int32>(Records, OppositeRecords, 0, false) == &Primary0);
	TestTrue(TEXT("Pose mirroring selects the opposite variant"), SelectMirrorBoundsVariant<int32>(Records, OppositeRecords, 0, true) == &Opposite0);
	TestNull(TEXT("Unacquired opposite variant falls back"), SelectMirrorBoundsVariant<int32>(Records, OppositeRecords, 1, true));
	TestNull(TEXT("Opposite variant falls back without pose mirroring storage"), SelectMirrorBoundsVariant<int32>(Records, NoOppositeRecords, 1, true));
	TestTrue(TEXT("Authored variant is unaffected by missing opposite storage"), SelectMirrorBoundsVariant<int32>(Records, NoOppositeRecords, 1, false) == &Primary1);

	return true;
}

#endif
