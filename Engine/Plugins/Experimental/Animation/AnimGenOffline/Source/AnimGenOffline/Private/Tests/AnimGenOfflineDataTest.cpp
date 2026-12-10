// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#if WITH_DEV_AUTOMATION_TESTS

#include "AnimGenOfflineBoneMath.h"
#include "AnimGenOfflineFootContactData.h"
#include "AnimGenOfflineFrameData.h"
#include "AnimGenOfflineGenerationJobData.h"
#include "AnimGenOfflineGeneratorTrack.h"
#include "AnimGenOfflineHelpers.h"
#include "AnimGenOfflineRetargeting.h"
#include "AnimGenOfflineTargetPoseData.h"
#include "Animation/AnimSequence.h"
#include "Engine/SkeletalMesh.h"
#include "Misc/AutomationTest.h"
#include "MovieScene.h"
#include "Retargeter/IKRetargeter.h"
#include "Rig/IKRigDefinition.h"
#include "Serialization/MemoryReader.h"
#include "Serialization/MemoryWriter.h"
#include "Serialization/ObjectAndNameAsStringProxyArchive.h"
#include "Serialization/ObjectReader.h"
#include "Serialization/ObjectWriter.h"
#include "Tests/AnimGenOfflineTestFixtures.h"
#include "UObject/StrongObjectPtr.h"
#include "UObject/UnrealType.h"

// 1. Build two variations with three frames, two bones, and one contact point in a synthetic worker result.
// 2. Select the second variation and verify position slice size and position, rotation, and contact offsets.
// 3. Reject negative or out of range indices and truncated second variation data while keeping the first readable.
// 4. Report worker failure and verify its result code remains available without stale position data.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAnimGenOfflineVariationPackingTest, "Animation.AnimGenOffline.Core.Data.VariationPacking",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAnimGenOfflineVariationPackingTest::RunTest(const FString& Parameters)
{
	FAnimGenOfflineInferenceOutput Output;
	Output.ResultCode = 0;
	Output.NumFrames = 3;
	Output.FrameRate = 30;
	Output.NumVariations = 2;
	Output.BoneNames = {TEXT("root"), TEXT("child")};
	Output.ContactPointNames = {TEXT("child")};
	for (int32 ValueIndex = 0; ValueIndex < 36; ++ValueIndex)
	{
		Output.PositionValues.Add(static_cast<float>(ValueIndex));
	}
	for (int32 ValueIndex = 0; ValueIndex < 48; ++ValueIndex)
	{
		Output.RotationValues.Add(static_cast<float>(ValueIndex));
	}
	Output.ContactFlags = {0, 1, 0, 1, 0, 1};
	const FAnimGenOfflineInferenceOutput Second = Output.MakeVariationOutput(1);
	TestEqual(TEXT("Second variation succeeds"), Second.ResultCode, 0);
	TestEqual(TEXT("Position stride"), Second.PositionValues.Num(), 18);
	TestEqual(TEXT("Rotation stride"), Second.RotationValues.Num(), 24);
	TestEqual(TEXT("Contact stride"), Second.ContactFlags.Num(), 3);
	if (Second.PositionValues.IsEmpty() || Second.RotationValues.IsEmpty() || Second.ContactFlags.IsEmpty())
	{
		AddError(TEXT("The second variation carries no packed values"));
		return false;
	}
	TestEqual(TEXT("First position of second variation"), Second.PositionValues[0], 18.0f);
	TestEqual(TEXT("First rotation of second variation"), Second.RotationValues[0], 24.0f);
	TestEqual(TEXT("First contact flag of second variation"), Second.ContactFlags[0], static_cast<uint8>(1));
	TestTrue(TEXT("Negative variation is rejected"), Output.MakeVariationOutput(-1).ResultCode != 0);
	TestTrue(TEXT("Past last variation is rejected"), Output.MakeVariationOutput(2).ResultCode != 0);
	Output.PositionValues.Pop();
	TestTrue(TEXT("Truncated second variation is rejected"), Output.MakeVariationOutput(1).ResultCode != 0);
	TestEqual(TEXT("Complete first variation remains readable"), Output.MakeVariationOutput(0).ResultCode, 0);
	Output.ResultCode = -17;
	const FAnimGenOfflineInferenceOutput Failed = Output.MakeVariationOutput(0);
	TestEqual(TEXT("Worker failure propagates"), Failed.ResultCode, -17);
	TestTrue(TEXT("Failed output never exposes stale arrays"), Failed.PositionValues.IsEmpty());
	return true;
}

// 1. Sample single frame, trimmed, negative start, and unaligned ranges at 30 model frames per second.
// 2. At 24000 ticks per second, verify expected counts, exact 800 tick spacing, and agreement with the input gathering helper.
// 3. At 24000/1001 ticks per second, verify the range from tick zero to tick 24 produces 31 samples.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAnimGenOfflineFrameGridTest, "Animation.AnimGenOffline.Core.Data.FrameGrid",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAnimGenOfflineFrameGridTest::RunTest(const FString& Parameters)
{
	using namespace UE::AnimGenOffline;
	TStrongObjectPtr<UMovieScene> MovieScene(NewObject<UMovieScene>());
	MovieScene->SetTickResolutionDirectly(FFrameRate(24000, 1));
	const TRange<FFrameNumber> Ranges[] = {TRange<FFrameNumber>(0, 800), TRange<FFrameNumber>(800, 24000), TRange<FFrameNumber>(-2400, 2400), TRange<FFrameNumber>(1, 24001)};
	const int32 ExpectedCounts[] = {1, 29, 6, 30};
	TArray<FFrameNumber> Frames;
	for (int32 RangeIndex = 0; RangeIndex < UE_ARRAY_COUNT(Ranges); ++RangeIndex)
	{
		FAnimGenOfflineHelpers::GenerateFrameNumbers(Ranges[RangeIndex], FFrameRate(30, 1), MovieScene->GetTickResolution(), Frames);
		TestEqual(TEXT("Grid count"), Frames.Num(), ExpectedCounts[RangeIndex]);
		TestEqual(TEXT("Gather count agrees with sample grid"),
			FAnimGenOfflineHelpers::CalcNumFramesForRange(MovieScene.Get(), Ranges[RangeIndex], FFrameRate(30, 1)), Frames.Num());
		for (int32 FrameIndex = 1; FrameIndex < Frames.Num(); ++FrameIndex)
		{
			TestEqual(TEXT("Exact model-frame spacing"), (Frames[FrameIndex] - Frames[FrameIndex - 1]).Value, 800);
		}
	}
	MovieScene->SetTickResolutionDirectly(FFrameRate(24000, 1001));
	FAnimGenOfflineHelpers::GenerateFrameNumbers(TRange<FFrameNumber>(0, 24), FFrameRate(30, 1), MovieScene->GetTickResolution(), Frames);
	TestEqual(TEXT("Fractional rate sample count"), Frames.Num(), 31);
	return true;
}

// 1. Create two tracks and verify Full Body auto keying defaults and independent per track settings.
// 2. Disable Full Body, enable the left hand and hips, serialize and reload, and verify selected and unselected channels.
// 3. Add an arbitrary channel ID, remove hips, and repeat the round trip to verify persistent channel identities.
// 4. Migrate legacy Full Body and effector flags through the setter and PostLoad paths.
// 5. Change the legacy fields after migration and verify the migrated selections remain authoritative.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAnimGenOfflineTrackAutoKeySerializationTest,
	"Animation.AnimGenOffline.Core.Data.TrackAutoKeySerialization",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAnimGenOfflineTrackAutoKeySerializationTest::RunTest(const FString& Parameters)
{
	TStrongObjectPtr<UAnimGenOfflineGeneratorTrack> Track(NewObject<UAnimGenOfflineGeneratorTrack>());
	TStrongObjectPtr<UAnimGenOfflineGeneratorTrack> OtherTrack(NewObject<UAnimGenOfflineGeneratorTrack>());
	TestTrue(TEXT("New tracks auto key Full Body"), Track->ShouldAutoKeyFullBody());
	TestFalse(TEXT("New tracks do not auto key Hips"), Track->ShouldAutoKeyEffector(EAnimGenOfflineEffector::Hips));
	Track->SetAutoKeyFullBody(false);
	Track->SetAutoKeyEffector(EAnimGenOfflineEffector::LeftHand, true);
	Track->SetAutoKeyEffector(EAnimGenOfflineEffector::Hips, true);
	TestTrue(TEXT("Another track retains its Full Body default"), OtherTrack->ShouldAutoKeyFullBody());
	TestFalse(TEXT("Another track does not inherit effectors"), OtherTrack->ShouldAutoKeyEffector(EAnimGenOfflineEffector::Hips));

	TArray<uint8> Bytes;
	FObjectWriter Writer(Track.Get(), Bytes);
	TStrongObjectPtr<UAnimGenOfflineGeneratorTrack> RestoredTrack(NewObject<UAnimGenOfflineGeneratorTrack>());
	FObjectReader Reader(RestoredTrack.Get(), Bytes);
	TestFalse(TEXT("Full Body choice survives track serialization"), RestoredTrack->ShouldAutoKeyFullBody());
	TestTrue(TEXT("Left Hand choice survives track serialization"), RestoredTrack->ShouldAutoKeyEffector(EAnimGenOfflineEffector::LeftHand));
	TestTrue(TEXT("Hips choice survives track serialization"), RestoredTrack->ShouldAutoKeyEffector(EAnimGenOfflineEffector::Hips));
	TestFalse(TEXT("Unselected channels remain disabled"), RestoredTrack->ShouldAutoKeyEffector(EAnimGenOfflineEffector::RightHand));
	const FName NewChannelId("Test.AdditionalTarget");
	RestoredTrack->SetAutoKeyChannel(NewChannelId, true);
	RestoredTrack->SetAutoKeyEffector(EAnimGenOfflineEffector::Hips, false);
	TestTrue(TEXT("A new channel ID can be selected"), RestoredTrack->ShouldAutoKeyChannel(NewChannelId));
	TestFalse(TEXT("Removing another channel does not change the new selection"), RestoredTrack->ShouldAutoKeyEffector(EAnimGenOfflineEffector::Hips));

	TArray<uint8> UpdatedBytes;
	FObjectWriter UpdatedWriter(RestoredTrack.Get(), UpdatedBytes);
	TStrongObjectPtr<UAnimGenOfflineGeneratorTrack> UpdatedTrack(NewObject<UAnimGenOfflineGeneratorTrack>());
	FObjectReader UpdatedReader(UpdatedTrack.Get(), UpdatedBytes);
	TestTrue(TEXT("New channel ID survives track serialization"), UpdatedTrack->ShouldAutoKeyChannel(NewChannelId));
	TestTrue(TEXT("Existing channel ID survives track serialization"), UpdatedTrack->ShouldAutoKeyEffector(EAnimGenOfflineEffector::LeftHand));
	TestFalse(TEXT("Removed channel remains disabled after serialization"), UpdatedTrack->ShouldAutoKeyEffector(EAnimGenOfflineEffector::Hips));

	TStrongObjectPtr<UAnimGenOfflineGeneratorTrack> LegacyTrack(NewObject<UAnimGenOfflineGeneratorTrack>());
	LegacyTrack->bAutoKeyFullBody = false;
	LegacyTrack->AutoKeyEffectors = static_cast<uint8>(EAnimGenOfflineEffector::RightFoot);
	LegacyTrack->SetAutoKeyChannel(NewChannelId, true);
	TestFalse(TEXT("Legacy Full Body setting is migrated"), LegacyTrack->ShouldAutoKeyFullBody());
	TestTrue(TEXT("Legacy effector setting is migrated"), LegacyTrack->ShouldAutoKeyEffector(EAnimGenOfflineEffector::RightFoot));
	TestTrue(TEXT("New channel is preserved during migration"), LegacyTrack->ShouldAutoKeyChannel(NewChannelId));

	// Real assets migrate through PostLoad rather than the lazy path a setter takes, so drive it directly.
	TStrongObjectPtr<UAnimGenOfflineGeneratorTrack> LoadedLegacyTrack(NewObject<UAnimGenOfflineGeneratorTrack>());
	LoadedLegacyTrack->bAutoKeyFullBody = false;
	LoadedLegacyTrack->AutoKeyEffectors = static_cast<uint8>(EAnimGenOfflineEffector::LeftFoot);
	LoadedLegacyTrack->PostLoad();
	TestFalse(TEXT("Loading migrates the legacy Full Body setting"), LoadedLegacyTrack->ShouldAutoKeyFullBody());
	TestTrue(TEXT("Loading migrates the legacy effector setting"), LoadedLegacyTrack->ShouldAutoKeyEffector(EAnimGenOfflineEffector::LeftFoot));
	TestFalse(TEXT("Loading leaves unselected effectors disabled"), LoadedLegacyTrack->ShouldAutoKeyEffector(EAnimGenOfflineEffector::RightFoot));
	LoadedLegacyTrack->bAutoKeyFullBody = true;
	LoadedLegacyTrack->AutoKeyEffectors = static_cast<uint8>(EAnimGenOfflineEffector::RightFoot);
	TestFalse(TEXT("Migrated tracks stop reading the legacy Full Body field"), LoadedLegacyTrack->ShouldAutoKeyFullBody());
	TestFalse(TEXT("Migrated tracks stop reading the legacy effector field"), LoadedLegacyTrack->ShouldAutoKeyEffector(EAnimGenOfflineEffector::RightFoot));
	TestTrue(TEXT("Migrated tracks keep the channel IDs PostLoad produced"), LoadedLegacyTrack->ShouldAutoKeyEffector(EAnimGenOfflineEffector::LeftFoot));
	return true;
}

// 1. Convert packed positions and rotations for two bones over two frames into local and world matrices.
// 2. Verify unit scaling, data ordering, hierarchy composition, and recovery of each local matrix from world space.
// 3. Remove and reapply a translated and rotated actor trajectory and verify root motion returns without changing the child local pose.
// 4. Serialize and reload frame data and verify frame count, bone names, pose, trajectory, and the actor driving trajectory flag.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAnimGenOfflineBoneRoundTripTest, "Animation.AnimGenOffline.Core.Data.BoneAndTrajectoryRoundTrip",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAnimGenOfflineBoneRoundTripTest::RunTest(const FString& Parameters)
{
	using namespace UE::AnimGenOffline;
	const TArray<float> Positions = {1, 0, 0, 2, 0, 0, 0, 3, 0, 0, 4, 0};
	const TArray<float> Rotations = {0, 0, 0, 1, 0, 0, 0, 1, 0, 0, 0, 1, 0, 0, 0, 1};
	const TArray<int32> Parents = {INDEX_NONE, 0};
	TArray<FMatrix> Local;
	TArray<FMatrix> World;
	TArray<FMatrix> Recovered;
	FAnimGenOfflineBoneMath::BuildLocalMatrices(2, 2, Positions, Rotations, 100.0f, Local);
	FAnimGenOfflineBoneMath::BuildWorldMatrices(2, Local, Parents, World);
	TestTrue(TEXT("Bone-major input becomes frame-major world positions"), World[3].GetOrigin().Equals(FVector(200, 400, 0)));
	Recovered.SetNumUninitialized(4);
	FAnimGenOfflineBoneMath::CalculateLocalFromWorld(2, 2, Parents, World, Recovered);
	for (int32 MatrixIndex = 0; MatrixIndex < Local.Num(); ++MatrixIndex)
	{
		TestTrue(TEXT("FK inverse preserves every local matrix"), Local[MatrixIndex].Equals(Recovered[MatrixIndex], 0.001));
	}
	FAnimGenOfflineFrameData Data(2, {FName("root"), FName("child")}, FFrameRate(30, 1));
	const TArray<FTransform> Trajectory = {FTransform(FRotator(0, 65, 0), FVector(120, 35, 0)),
		FTransform(FRotator(0, 80, 0), FVector(140, 70, 0))};
	for (int32 FrameIndex = 0; FrameIndex < 2; ++FrameIndex)
	{
		Data.SetBoneTransform(FrameIndex, 0, FTransform(FVector(3, 4, 5)) * Trajectory[FrameIndex]);
		Data.SetBoneTransform(FrameIndex, 1, FTransform(FVector(0, 0, 10)));
	}
	const FAnimGenOfflineFrameData Original = Data;
	Data.SetTrajectoryTransforms(Trajectory);
	Data.MakeRootFramesRelativeToTrajectory();
	TestTrue(TEXT("Root becomes relative to actor"), Data.GetTransformForBone(1, 0).GetLocation().Equals(FVector(3, 4, 5), 0.001));
	Data.TransformRootFrames(Trajectory);
	TestTrue(TEXT("Root roundtrip restores world motion"), Original.GetTransformForBone(1, 0).Equals(Data.GetTransformForBone(1, 0), 0.001));
	TestTrue(TEXT("Child local pose is unchanged"), Original.GetTransformForBone(1, 1).Equals(Data.GetTransformForBone(1, 1)));
	Data.SetTrajectoryDrivesActor(true);
	TArray<uint8> Bytes;
	FMemoryWriter Writer(Bytes);
	FObjectAndNameAsStringProxyArchive SaveArchive(Writer, false);
	FAnimGenOfflineFrameData::StaticStruct()->SerializeItem(SaveArchive, &Data, nullptr);
	FAnimGenOfflineFrameData Loaded;
	FMemoryReader Reader(Bytes);
	FObjectAndNameAsStringProxyArchive LoadArchive(Reader, true);
	FAnimGenOfflineFrameData::StaticStruct()->SerializeItem(LoadArchive, &Loaded, nullptr);
	if (!TestEqual(TEXT("Serialized frame count"), Loaded.GetNumFrames(), Data.GetNumFrames()) ||
		!TestEqual(TEXT("Serialized bone names"), Loaded.GetBoneNames(), Data.GetBoneNames()) ||
		!TestEqual(TEXT("Serialized trajectory count"), Loaded.GetTrajectoryTransforms().Num(), Trajectory.Num()))
	{
		return false;
	}
	TestTrue(TEXT("Actor-driving flag survives serialization"), Loaded.ShouldTrajectoryDriveActor());
	TestTrue(TEXT("Serialized trajectory"), Loaded.GetTrajectoryTransforms()[1].Equals(Trajectory[1]));
	TestTrue(TEXT("Serialized pose"), Loaded.GetTransformForBone(1, 0).Equals(Data.GetTransformForBone(1, 0)));
	return true;
}

// 1. Load three frames of heel and toe flags, pair their contact points, and assign world positions.
// 2. Verify contact indexing and planted toe position retrieval, and reject a position query for an unplanted heel.
// 3. Verify the foot pair remains available, then reset the data and verify validity clears.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAnimGenOfflineFootContactTest, "Animation.AnimGenOffline.Core.Data.FootContacts",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAnimGenOfflineFootContactTest::RunTest(const FString& Parameters)
{
	FAnimGenOfflineFootContactDebugData Contacts;
	TestTrue(TEXT("Dense flags accepted"), Contacts.InitFromDenseFlags(3, FFrameRate(30, 1), {TEXT("heel"), TEXT("toe")},
		{true, false, true, true, false, true}));
	Contacts.AddFootPair(0, 1);
	TestTrue(TEXT("Heel planted on first frame"), Contacts.IsInContact(0, 0));
	TestFalse(TEXT("Heel unplanted on last frame"), Contacts.IsInContact(0, 2));
	TestTrue(TEXT("Toe planted on last frame"), Contacts.IsInContact(1, 2));
	TestTrue(TEXT("Capture heel positions"), Contacts.SetWorldPositions(0, {FVector(1, 0, 0), FVector(2, 0, 0), FVector(3, 0, 0)}));
	TestTrue(TEXT("Capture toe positions"), Contacts.SetWorldPositions(1, {FVector(1, 1, 0), FVector(2, 1, 0), FVector(3, 1, 0)}));
	FVector Position;
	TestTrue(TEXT("Retrieve planted sample"), Contacts.TryGetContactPosition(1, 2, Position));
	TestTrue(TEXT("Frame-major contact indexing"), Position.Equals(FVector(3, 1, 0)));
	TestFalse(TEXT("Unplanted sample has no position"), Contacts.TryGetContactPosition(0, 2, Position));
	TestEqual(TEXT("Foot pair retained"), Contacts.GetNumFootPairs(), 1);
	Contacts.Reset();
	TestFalse(TEXT("Reset clears validity"), Contacts.IsValid());
	return true;
}

// 1. Retarget Manny poses to UEFN, UE4, or Quinn and verify the automatic retarget pair builds and is reused.
// 2. Translate and rotate the source actor and verify every solved target bone receives the same world placement change.
// 3. Rotate the authored upper arm and verify the target hand moves.
// 4. Reverse retarget and verify source bone names and the actor transform are preserved.
IMPLEMENT_COMPLEX_AUTOMATION_TEST(FAnimGenOfflineRetargetRegressionTest, "Animation.AnimGenOffline.Core.Retarget.WorldSpaceCovariance",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

void FAnimGenOfflineRetargetRegressionTest::GetTests(TArray<FString>& Names, TArray<FString>& Commands) const
{
	Names = {TEXT("UEFN"), TEXT("UE4"), TEXT("Quinn")};
	Commands = Names;
}

bool FAnimGenOfflineRetargetRegressionTest::RunTest(const FString& Parameters)
{
	using namespace UE::AnimGenOffline;
	const TCHAR* TargetPath = Parameters == TEXT("UEFN")
		? Tests::TestAssetPaths::UEFNMannequinMesh
		: Parameters == TEXT("UE4")
		? Tests::TestAssetPaths::UE4MannequinMesh
		: Tests::TestAssetPaths::QuinnMesh;
	TStrongObjectPtr<USkeletalMesh> Source(LoadObject<USkeletalMesh>(nullptr,
		Tests::TestAssetPaths::MannyMesh));
	TStrongObjectPtr<USkeletalMesh> Target(LoadObject<USkeletalMesh>(nullptr, TargetPath));
	if (!TestNotNull(TEXT("Plugin source mesh"), Source.Get()) || !TestNotNull(TEXT("Plugin target mesh"), Target.Get()))
	{
		return false;
	}
	FAnimGenOfflineRetargetCache Cache;
	const FAnimGenOfflineRetargetPair* Pair = Cache.GetOrBuild(Source.Get(), Target.Get(), {});
	if (!Pair)
	{
		AddError(TEXT("Automatic retarget pair was not created."));
		return false;
	}
	if (!TestTrue(TEXT("Automatic retarget pair builds"), Pair->bIsValid))
	{
		return false;
	}
	if (Parameters == TEXT("UE4"))
	{
		struct FExpectedFingerChain
		{
			FName ChainName;
			FName StartBoneName;
		};

		static const FExpectedFingerChain ExpectedFingerChains[] =
		{
			{FName("LeftIndex"), FName("index_metacarpal_l")},
			{FName("LeftMiddle"), FName("middle_metacarpal_l")},
			{FName("LeftRing"), FName("ring_metacarpal_l")},
			{FName("LeftPinky"), FName("pinky_metacarpal_l")},
			{FName("RightIndex"), FName("index_metacarpal_r")},
			{FName("RightMiddle"), FName("middle_metacarpal_r")},
			{FName("RightRing"), FName("ring_metacarpal_r")},
			{FName("RightPinky"), FName("pinky_metacarpal_r")}
		};

		for (const FExpectedFingerChain& ExpectedFingerChain : ExpectedFingerChains)
		{
			const FBoneChain* FingerChain = Pair->GenerationIKRig->GetRetargetChainByName(ExpectedFingerChain.ChainName);
			TestTrue(*FString::Printf(TEXT("%s includes its metacarpal for UE4 compatibility"),
				*ExpectedFingerChain.ChainName.ToString()), FingerChain &&
				FingerChain->StartBone.BoneName == ExpectedFingerChain.StartBoneName);
		}
	}
	TestTrue(TEXT("Repeated lookup reuses pair"), Cache.GetOrBuild(Source.Get(), Target.Get(), {}) == Pair);
	FAnimGenOfflineTargetPoseData Input;
	const FReferenceSkeleton& Skeleton = Source->GetRefSkeleton();
	TArray<FTransform> ComponentPose;
	ComponentPose.SetNum(Skeleton.GetNum());
	for (int32 BoneIndex = 0; BoneIndex < Skeleton.GetNum(); ++BoneIndex)
	{
		Input.BoneNames.Add(Skeleton.GetBoneName(BoneIndex));
		const int32 ParentIndex = Skeleton.GetParentIndex(BoneIndex);
		ComponentPose[BoneIndex] = ParentIndex == INDEX_NONE ? Skeleton.GetRefBonePose()[BoneIndex]
			: Skeleton.GetRefBonePose()[BoneIndex] * ComponentPose[ParentIndex];
	}
	const FTransform ActorTransform(FRotator(0, 75, 0), FVector(350, -125, 30));
	Input.PoseKeyframes.SetNum(2);
	for (int32 KeyIndex = 0; KeyIndex < 2; ++KeyIndex)
	{
		FAnimGenOfflineTargetPoseKeyframe& Key = Input.PoseKeyframes[KeyIndex];
		Key.KeyTick = FFrameNumber(KeyIndex * 800);
		Key.FrameIndex = KeyIndex;
		Key.bHasActorTransform = true;
		Key.ActorTransform = KeyIndex == 0 ? FTransform::Identity : ActorTransform;
		for (const FTransform& ComponentTransform : ComponentPose)
		{
			const FTransform WorldTransform = ComponentTransform * Key.ActorTransform;
			Key.BonePositions.Add(FVector3f(WorldTransform.GetLocation()));
			Key.BoneRotations.Add(FQuat4f(WorldTransform.GetRotation()));
		}
	}
	FAnimGenOfflineTargetPoseData Output;
	if (!TestTrue(TEXT("Forward pose retarget succeeds"), RetargetTargetPoseData(*Pair->ForwardRetargeter, Input, Output)) ||
		!TestEqual(TEXT("Both poses retained"), Output.PoseKeyframes.Num(), 2))
	{
		return false;
	}
	for (int32 BoneIndex = 0; BoneIndex < Output.BoneNames.Num(); ++BoneIndex)
	{
		const FVector Expected = ActorTransform.TransformPosition(FVector(Output.PoseKeyframes[0].BonePositions[BoneIndex]));
		TestTrue(TEXT("Retargeting preserves actor world transform"), Expected.Equals(FVector(Output.PoseKeyframes[1].BonePositions[BoneIndex]), 0.05));
	}
	FAnimGenOfflineTargetPoseData PosedInput = Input;
	PosedInput.PoseKeyframes.SetNum(1);
	const int32 UpperArmIndex = Skeleton.FindBoneIndex(FName("upperarm_l"));
	if (!TestTrue(TEXT("Source has the test arm chain"), UpperArmIndex != INDEX_NONE))
	{
		return false;
	}
	for (int32 BoneIndex = 0; BoneIndex < Skeleton.GetNum(); ++BoneIndex)
	{
		FTransform LocalTransform = Skeleton.GetRefBonePose()[BoneIndex];
		if (BoneIndex == UpperArmIndex)
		{
			LocalTransform.SetRotation(FQuat(FVector::UpVector, 0.6) * LocalTransform.GetRotation());
		}
		const int32 ParentIndex = Skeleton.GetParentIndex(BoneIndex);
		ComponentPose[BoneIndex] = ParentIndex == INDEX_NONE ? LocalTransform : LocalTransform * ComponentPose[ParentIndex];
		PosedInput.PoseKeyframes[0].BonePositions[BoneIndex] = FVector3f(ComponentPose[BoneIndex].GetLocation());
		PosedInput.PoseKeyframes[0].BoneRotations[BoneIndex] = FQuat4f(ComponentPose[BoneIndex].GetRotation());
	}
	FAnimGenOfflineTargetPoseData PosedOutput;
	if (TestTrue(TEXT("Authored arm pose retargets"), RetargetTargetPoseData(*Pair->ForwardRetargeter, PosedInput, PosedOutput)))
	{
		const int32 HandIndex = PosedOutput.BoneNames.IndexOfByKey(FName("hand_l"));
		if (TestTrue(TEXT("Target has the matching hand"), HandIndex != INDEX_NONE))
		{
			TestTrue(TEXT("Retargeted hand responds to authored arm motion"),
				FVector3f::Distance(PosedOutput.PoseKeyframes[0].BonePositions[HandIndex], Output.PoseKeyframes[0].BonePositions[HandIndex]) > 1.0f);
		}
	}
	FAnimGenOfflineTargetPoseData RoundTrip;
	if (!TestTrue(TEXT("Reverse pose retarget succeeds"), RetargetTargetPoseData(*Pair->ReverseRetargeter, Output, RoundTrip)) ||
		!TestEqual(TEXT("Both reverse poses retained"), RoundTrip.PoseKeyframes.Num(), Input.PoseKeyframes.Num()))
	{
		return false;
	}
	TestEqual(TEXT("Reverse returns source bone names"), RoundTrip.BoneNames, Input.BoneNames);
	TestTrue(TEXT("Actor transform survives both directions"), RoundTrip.PoseKeyframes[1].ActorTransform.Equals(ActorTransform));
	return true;
}

namespace UE::AnimGenOffline::Tests
{
	bool TestSynchronousFrameDataCompression(FAutomationTestBase& Test, int32 NumPopulations)
	{
		TStrongObjectPtr<USkeletalMesh> Mesh(LoadObject<USkeletalMesh>(nullptr,
			TestAssetPaths::MannyMesh));
		if (!Test.TestNotNull(TEXT("Compression fixture mesh"), Mesh.Get()))
		{
			return false;
		}

		const FReferenceSkeleton& RefSkeleton = Mesh->GetRefSkeleton();
		TArray<FName> BoneNames;
		BoneNames.Reserve(RefSkeleton.GetNum());
		for (int32 BoneIndex = 0; BoneIndex < RefSkeleton.GetNum(); ++BoneIndex)
		{
			BoneNames.Add(RefSkeleton.GetBoneName(BoneIndex));
		}
		constexpr int32 NumFrames = 31;
		FAnimGenOfflineFrameData FrameData(NumFrames, BoneNames, FFrameRate(30, 1));
		for (int32 FrameIndex = 0; FrameIndex < NumFrames; ++FrameIndex)
		{
			for (int32 BoneIndex = 0; BoneIndex < RefSkeleton.GetNum(); ++BoneIndex)
			{
				FrameData.SetBoneTransform(FrameIndex, BoneIndex, RefSkeleton.GetRefBonePose()[BoneIndex]);
			}
		}
		TStrongObjectPtr<UAnimSequence> Sequence(NewObject<UAnimSequence>());
		for (int32 PopulationIndex = 0; PopulationIndex < NumPopulations; ++PopulationIndex)
		{
			for (int32 FrameIndex = 0; FrameIndex < NumFrames; ++FrameIndex)
			{
				FrameData.SetBoneTransform(FrameIndex, 0,
					FTransform(FVector((PopulationIndex + 1) * 100.0 + FrameIndex * 5.0, 0.0, 0.0)));
			}
			FrameData.ToAnimSequence(Mesh.Get(), *Sequence);
			if (!Test.TestFalse(TEXT("Population returns current compressed data"), Sequence->IsCompressedDataOutOfDate()))
			{
				return false;
			}
			for (int32 FrameIndex = 0; FrameIndex < NumFrames; ++FrameIndex)
			{
				FTransform CompressedRoot;
				FAnimExtractContext ExtractContext(Sequence->GetTimeAtFrame(FrameIndex));
				Sequence->GetBoneTransform(CompressedRoot, FSkeletonPoseBoneIndex(0), ExtractContext, false);
				Test.TestTrue(TEXT("Compressed sampling immediately exposes the current population"),
					CompressedRoot.Equals(FrameData.GetTransformForBone(FrameIndex, 0), 0.01));
			}
		}
		return true;
	}
}

// 1. Populate an animation twice with distinct root motion.
// 2. Immediately sample compressed data after each population and verify that the latest motion is available.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAnimGenOfflineSynchronousCompressionTest,
	"Animation.AnimGenOffline.Core.Data.SynchronousCompression", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAnimGenOfflineSynchronousCompressionTest::RunTest(const FString& Parameters)
{
	return UE::AnimGenOffline::Tests::TestSynchronousFrameDataCompression(*this, 2);
}

#endif
