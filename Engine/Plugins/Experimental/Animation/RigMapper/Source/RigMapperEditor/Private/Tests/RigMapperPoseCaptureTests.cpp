// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Misc/AutomationTest.h"

#include "CrossRig/RigMapperPoseCapture.h"

#if WITH_DEV_AUTOMATION_TESTS

/**
 * Covers the pure pose-library logic: snapshot presence semantics, dual-buffer separation, commit
 * validation. Component/sequence/ControlRig capture needs live assets and belongs with the preview
 * scene's own testing - the library logic is separable precisely so the correctness risk (missing
 * vs zero, reference vs mapped) is testable without a world.
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FRigMapperPoseSnapshotTest,
	"RigMapper.CrossRig.PoseSnapshot",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FRigMapperPoseSnapshotTest::RunTest(const FString& Parameters)
{
	FRigMapperPoseSnapshot Snapshot;

	TestTrue(TEXT("A fresh snapshot is empty"), Snapshot.IsEmpty());
	TestNull(TEXT("An empty snapshot has no values"), Snapshot.FindValue(TEXT("browUp")));

	Snapshot.SetValue(TEXT("browUp"), 0.5);
	const FRigMapperPoseValue* Found = Snapshot.FindValue(TEXT("browUp"));
	TestNotNull(TEXT("A set value is found"), Found);
	TestEqual(TEXT("The value round-trips"), Found ? Found->Value : -1.0, 0.5);

	// Missing means missing, not zero: FindValue returning null is what keeps a fit from treating
	// "not measured" as "measured at rest".
	TestNull(TEXT("An unmeasured name is null, not zero"), Snapshot.FindValue(TEXT("jawOpen")));

	// An explicit zero is a measured value and must NOT collapse into missing.
	Snapshot.SetValue(TEXT("jawOpen"), 0.0);
	const FRigMapperPoseValue* ExplicitZero = Snapshot.FindValue(TEXT("jawOpen"));
	TestNotNull(TEXT("An explicit zero is present"), ExplicitZero);
	TestEqual(TEXT("An explicit zero stays zero"), ExplicitZero ? ExplicitZero->Value : 1.0, 0.0);

	// Case sensitivity: names leave the engine as text, so a case-folded match would be a false match.
	TestNull(TEXT("Lookup is case-sensitive"), Snapshot.FindValue(TEXT("BrowUp")));

	// SetValue replaces by exact name rather than appending a duplicate.
	Snapshot.SetValue(TEXT("browUp"), 0.75);
	TestEqual(TEXT("Replacing a value does not duplicate it"), Snapshot.Values.Num(), 2);
	const FRigMapperPoseValue* Replaced = Snapshot.FindValue(TEXT("browUp"));
	TestNotNull(TEXT("The replacement is still findable"), Replaced);
	TestEqual(TEXT("The replacement took"), Replaced ? Replaced->Value : -1.0, 0.75);

	// Empty names are refused rather than stored as unfindable entries.
	Snapshot.SetValue(TEXT(""), 1.0);
	TestEqual(TEXT("Empty names are not stored"), Snapshot.Values.Num(), 2);

	Snapshot.Reset();
	TestTrue(TEXT("Reset empties the snapshot"), Snapshot.IsEmpty());

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FRigMapperPoseLibraryCommitTest,
	"RigMapper.CrossRig.PoseLibraryCommit",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FRigMapperPoseLibraryCommitTest::RunTest(const FString& Parameters)
{
	FRigMapperPoseLibrary Library;
	FString Error;

	// Every precondition fails on its own message, and nothing is added.
	TestFalse(TEXT("Commit with empty buffers is rejected"), Library.CommitCurrentPair(TEXT("raise"), Error));
	TestEqual(TEXT("No pair was added"), Library.Pairs.Num(), 0);

	Library.SourceBuffer.SetValue(TEXT("CTRL_C_brow"), 0.8);
	TestFalse(TEXT("Commit without a reference pose is rejected"), Library.CommitCurrentPair(TEXT("raise"), Error));
	TestEqual(TEXT("Still no pair"), Library.Pairs.Num(), 0);

	TestFalse(TEXT("Commit without a label is rejected"), Library.CommitCurrentPair(TEXT(""), Error));

	Library.TargetReferenceBuffer.SetValue(TEXT("brow_up"), 0.6);
	TestTrue(TEXT("Commit with both buffers succeeds"), Library.CommitCurrentPair(TEXT("raise"), Error));
	TestEqual(TEXT("One pair exists"), Library.Pairs.Num(), 1);

	// Duplicate labels are rejected and leave the library untouched. Casing is significant, so
	// "RAISE" is a different pair from "raise".
	TestFalse(TEXT("A duplicate label is rejected"), Library.CommitCurrentPair(TEXT("raise"), Error));
	TestEqual(TEXT("Still one pair after the rejected duplicate"), Library.Pairs.Num(), 1);
	TestTrue(TEXT("A differently-cased label is a distinct pair"), Library.CommitCurrentPair(TEXT("RAISE"), Error));
	TestEqual(TEXT("Two pairs after the case-distinct commit"), Library.Pairs.Num(), 2);
	TestTrue(TEXT("The differently-cased pair can be removed independently"), Library.RemovePair(TEXT("RAISE")));
	TestEqual(TEXT("The original pair remains"), Library.Pairs.Num(), 1);

	// The committed pair carries a COPY of the buffers: later posing must not rewrite history.
	Library.SourceBuffer.SetValue(TEXT("CTRL_C_brow"), 0.1);
	const FRigMapperPosePair* Pair = Library.FindPair(TEXT("raise"));
	TestNotNull(TEXT("The pair is findable"), Pair);
	const FRigMapperPoseValue* CommittedSource = Pair ? Pair->Source.FindValue(TEXT("CTRL_C_brow")) : nullptr;
	TestNotNull(TEXT("The committed source kept its value"), CommittedSource);
	TestEqual(TEXT("Later buffer edits do not rewrite the pair"), CommittedSource ? CommittedSource->Value : -1.0, 0.8);

	TestTrue(TEXT("Removal by exact label works"), Library.RemovePair(TEXT("raise")));
	TestFalse(TEXT("Removing again finds nothing"), Library.RemovePair(TEXT("raise")));
	TestEqual(TEXT("The library is empty"), Library.Pairs.Num(), 0);

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FRigMapperPoseMappedBufferTest,
	"RigMapper.CrossRig.PoseMappedBuffer",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FRigMapperPoseMappedBufferTest::RunTest(const FString& Parameters)
{
	// The whole point of the dual buffer: mapped output must never be committable as reference.
	// CommitCurrentPair reads only Source and TargetReference, so feeding TargetMapped cannot
	// satisfy the reference precondition even with identical names present.
	FRigMapperPoseLibrary Library;
	FString Error;

	Library.SourceBuffer.SetValue(TEXT("CTRL_C_brow"), 0.8);

	TMap<FName, float> MappedCurves;
	MappedCurves.Add(TEXT("brow_up"), 0.55f);
	FRigMapperPoseCapture::CaptureMappedPose(MappedCurves, Library.TargetMappedBuffer);

	TestFalse(TEXT("A mapped pose alone cannot satisfy the reference requirement"),
		Library.CommitCurrentPair(TEXT("raise"), Error));
	TestEqual(TEXT("No pair was added"), Library.Pairs.Num(), 0);
	TestTrue(TEXT("The mapped buffer still holds the feedback pose"),
		Library.TargetMappedBuffer.FindValue(TEXT("brow_up")) != nullptr);
	TestTrue(TEXT("The reference buffer is untouched by mapped capture"),
		Library.TargetReferenceBuffer.IsEmpty());

	// A mapped value of zero is still recorded: a definition holding a control closed is output,
	// not absence. (The bRemoveIfZero=false precedent from the preview evaluator, applied to data.)
	MappedCurves.Add(TEXT("jaw_open"), 0.0f);
	FRigMapperPoseCapture::CaptureMappedPose(MappedCurves, Library.TargetMappedBuffer);
	const FRigMapperPoseValue* MappedZero = Library.TargetMappedBuffer.FindValue(TEXT("jaw_open"));
	TestNotNull(TEXT("A mapped zero is present"), MappedZero);

	// And once a real reference IS captured, the mapped buffer survives the commit for comparison.
	Library.TargetReferenceBuffer.SetValue(TEXT("brow_up"), 0.6);
	TestTrue(TEXT("Commit succeeds with a real reference"), Library.CommitCurrentPair(TEXT("raise"), Error));
	TestNotNull(TEXT("The mapped buffer survives the commit"),
		Library.TargetMappedBuffer.FindValue(TEXT("brow_up")));

	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
