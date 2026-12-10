// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AnimGenOfflineFrameData.h"
#include "AnimGenOfflineEditorHelpers.h"
#include "AnimGenOfflineFootContactData.h"
#include "AnimGenOfflineGeneratorSection.h"
#include "Tests/AnimGenOfflineRegressionFixtures.h"
#include "Tests/AnimGenOfflineTestFixtures.h"
#include "ISequencer.h"
#include "Animation/AnimSequence.h"
#include "Animation/AnimCurveTypes.h"
#include "Animation/AttributesRuntime.h"
#include "Animation/Skeleton.h"
#include "Animation/AnimationPoseData.h"
#include "BoneContainer.h"
#include "BonePose.h"
#include "Misc/MemStack.h"
#include "ReferenceSkeleton.h"
#include "UObject/Package.h"
#include "UObject/StrongObjectPtr.h"
#include "UObject/UObjectGlobals.h"
#include "Animation/AnimData/IAnimationDataModel.h"
#include "ScopedTransaction.h"
#include "UObject/GarbageCollection.h"
#include "UObject/UObjectHash.h"
#include "AnimGenOfflineRetargeting.h"
#include "AnimGenOfflineRetargetTask.h"
#include "Editor.h"
#include "Engine/SkeletalMesh.h"
#include "Misc/AutomationTest.h"
#include "Misc/ScopeExit.h"
#include "Tasks/Task.h"
#include "Retargeter/IKRetargeter.h"

#if WITH_DEV_AUTOMATION_TESTS

// 1. Prepare a background retarget from source frame data and verify its immutable transient retargeter snapshot.
// 2. Run and commit the task, checking progress, compressed output, fresh publication, and foot contacts in the incoming trajectory.
// 3. Reject invalid staging, verify preservation and collection of retired output, and cancel a task before it processes frames.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FAnimGenOfflineBackgroundRetargetTaskTest,
	"Animation.AnimGenOffline.Core.Retarget.BackgroundTask",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAnimGenOfflineBackgroundRetargetTaskTest::RunTest(const FString& Parameters)
{
	using namespace UE::AnimGenOffline;

	TStrongObjectPtr<USkeletalMesh> SourceMesh(LoadObject<USkeletalMesh>(
		nullptr,
		Tests::TestAssetPaths::MannyMesh));
	TStrongObjectPtr<USkeletalMesh> TargetMesh(LoadObject<USkeletalMesh>(
		nullptr,
		Tests::TestAssetPaths::UEFNMannequinMesh));
	if (!TestNotNull(TEXT("Source mesh"), SourceMesh.Get()) || !SourceMesh ||
		!TestNotNull(TEXT("Target mesh"), TargetMesh.Get()) || !TargetMesh)
	{
		return false;
	}

	FAnimGenOfflineRetargetCache RetargetCache;
	const FAnimGenOfflineRetargetPair* RetargetPair =
		RetargetCache.GetOrBuild(SourceMesh.Get(), TargetMesh.Get(), {});
	if (!TestNotNull(TEXT("Retarget pair"), RetargetPair) || !RetargetPair ||
		!TestTrue(TEXT("Retarget pair is valid"), RetargetPair->bIsValid))
	{
		return false;
	}

	const FReferenceSkeleton& SourceReferenceSkeleton = SourceMesh->GetRefSkeleton();
	TArray<FName> SourceBoneNames;
	SourceBoneNames.Reserve(SourceReferenceSkeleton.GetNum());
	for (int32 BoneIndex = 0; BoneIndex < SourceReferenceSkeleton.GetNum(); ++BoneIndex)
	{
		SourceBoneNames.Add(SourceReferenceSkeleton.GetBoneName(BoneIndex));
	}

	constexpr int32 NumFrames = 2;
	FAnimGenOfflineFrameData FrameData(NumFrames, SourceBoneNames, FFrameRate(30, 1));
	const int32 SourceRootIndex = FrameData.FindRootBoneIndex();
	for (int32 FrameIndex = 0; FrameIndex < NumFrames; ++FrameIndex)
	{
		for (int32 BoneIndex = 0; BoneIndex < SourceReferenceSkeleton.GetNum(); ++BoneIndex)
		{
			FTransform BoneTransform = SourceReferenceSkeleton.GetRefBonePose()[BoneIndex];
			if (FrameIndex == 1 && BoneIndex == SourceRootIndex)
			{
				BoneTransform.AddToTranslation(FVector(100.0, 0.0, 0.0));
			}
			FrameData.SetBoneTransform(
				FrameIndex,
				BoneIndex,
				BoneTransform);
		}
	}

	TArray<FTransform> TrajectoryTransforms;
	TrajectoryTransforms.Emplace(FRotator(0.0, 75.0, 0.0), FVector(300.0, -200.0, 10.0));
	TrajectoryTransforms.Emplace(FRotator(0.0, 110.0, 0.0), FVector(425.0, -150.0, 20.0));
	FrameData.SetTrajectoryTransforms(TrajectoryTransforms);
	FAnimGenOfflineFrameData CancelledFrameData = FrameData;
	TSharedPtr<FAnimGenOfflineRetargetTaskContext, ESPMode::ThreadSafe> Context;
	FText Error;
	const EAnimGenOfflineRetargetPreparationResult PreparationResult = PrepareRetargetTask(
		MoveTemp(FrameData),
		RetargetPair->ForwardRetargeter,
		{FName("foot_l"), FName("foot_r")},
		{0, 1},
		Context,
		Error);
	if (!TestEqual(
			TEXT("Task preparation succeeds"),
			PreparationResult,
			EAnimGenOfflineRetargetPreparationResult::Ready))
	{
		AddError(Error.ToString());
		return false;
	}
	if (!Context || !Context->Processor || !Context->RetargeterSnapshot)
	{
		AddError(TEXT("Prepared retarget task requires a context, processor, and retargeter snapshot"));
		return false;
	}
	TestFalse(TEXT("Task preparation moves the source frame data"), FrameData.IsValid());
	const UIKRetargeter* OriginalRetargeter = RetargetPair->ForwardRetargeter;
	TestTrue(TEXT("The background task uses an immutable retargeter snapshot"),
		Context->Processor->GetRetargetAsset() != OriginalRetargeter);
	TestTrue(TEXT("The retargeter snapshot is transient"),
		Context->RetargeterSnapshot->HasAnyFlags(RF_Transient));
	TestFalse(TEXT("The retargeter snapshot cannot remain as a standalone asset"),
		Context->RetargeterSnapshot->HasAnyFlags(RF_Public | RF_Standalone));

	const TSharedRef<FAnimGenOfflineRetargetTaskContext, ESPMode::ThreadSafe> TaskContext =
		Context.ToSharedRef();
	UE::Tasks::FTask Task = UE::Tasks::Launch(
		UE_SOURCE_LOCATION,
		[TaskContext]()
		{
			ExecuteRetargetTask(TaskContext);
		});
	Task.Wait();

	TestTrue(TEXT("Background task succeeds"), Context->bSucceeded);
	TestEqual(TEXT("All sampled keys complete"), Context->NumFramesCompleted.Load(), NumFrames + 1);
	TestEqual(
		TEXT("One output track exists per target bone"),
		Context->TargetBoneTracks.Num(),
		TargetMesh->GetRefSkeleton().GetNum());
	const int32 TargetRootIndex = Context->TargetBoneNames.IndexOfByKey(FName("root"));
	if (!TestTrue(TEXT("Target root exists"), TargetRootIndex != INDEX_NONE) ||
		!TestTrue(TEXT("Target root has an output track"), Context->TargetBoneTracks.IsValidIndex(TargetRootIndex)))
	{
		return false;
	}
	const FRawAnimSequenceTrack& TargetRootTrack = Context->TargetBoneTracks[TargetRootIndex];
	if (!TestTrue(TEXT("Target root track carries the sampled keys"), TargetRootTrack.PosKeys.Num() > NumFrames))
	{
		return false;
	}
	TestNotEqual(
		TEXT("Background retarget retains generated motion"),
		TargetRootTrack.PosKeys[0],
		TargetRootTrack.PosKeys[1]);

	TStrongObjectPtr<UAnimSequence> Sequence(NewObject<UAnimSequence>());
	if (!TestTrue(TEXT("Retarget output commits"), CommitRetargetTask(*Sequence, *Context)) ||
		!TestFalse(TEXT("Retarget commit returns current compressed data"), Sequence->IsCompressedDataOutOfDate()))
	{
		return false;
	}
	TestEqual(TEXT("Fresh commit uses the target skeleton"), Sequence->GetSkeleton(), TargetMesh->GetSkeleton());
	TestEqual(TEXT("Background bake caches the target mesh reference pose"),
		Sequence->GetRetargetTransformsSourceName(), Sequence->GetOutermost()->GetFName());
	TStrongObjectPtr<UAnimSequence> SynchronousSequence(NewObject<UAnimSequence>());
	CancelledFrameData.ToAnimSequence(SourceMesh.Get(), *SynchronousSequence);
	if (!TestTrue(TEXT("Synchronous retarget succeeds"), FAnimGenOfflineEditorHelpers::RetargetAnimSequence(
		SynchronousSequence.Get(), RetargetPair->ForwardRetargeter, nullptr, SourceMesh.Get(), TargetMesh.Get())))
	{
		return false;
	}
	TestEqual(TEXT("Synchronous bake caches the target mesh reference pose"),
		SynchronousSequence->GetRetargetTransformsSourceName(), SynchronousSequence->GetOutermost()->GetFName());
	TestEqual(TEXT("Fresh commit preserves the frame rate"), Sequence->GetDataModel()->GetFrameRate(), FFrameRate(30, 1));
	TestTrue(TEXT("Fresh commit preserves interval duration"),
		FMath::IsNearlyEqual(Sequence->GetPlayLength(), static_cast<double>(NumFrames) / 30.0));
	TestTrue(TEXT("Fresh commit enables root motion"), Sequence->bEnableRootMotion);
	TestFalse(TEXT("A populated sequence cannot be overwritten"), CommitRetargetTask(*Sequence, *Context));
	FTransform CompressedRoot;
	FAnimExtractContext ExtractContext(Sequence->GetTimeAtFrame(1));
	Sequence->GetBoneTransform(CompressedRoot, FSkeletonPoseBoneIndex(TargetRootIndex), ExtractContext, false);
	TestTrue(TEXT("Retargeted motion is immediately available to compressed sampling"),
		CompressedRoot.GetTranslation().Equals(FVector(Context->TargetBoneTracks[TargetRootIndex].PosKeys[1]), 0.01));

	Tests::FAnimGenOfflineTestLevelSequence TestLevelSequence(TEXT("LS_RetargetFootContacts"));
	if (!TestTrue(TEXT("Foot contact test sequence opens"), TestLevelSequence.IsOpen()))
	{
		return false;
	}
	const TSharedPtr<ISequencer> Sequencer = TestLevelSequence.GetSequencer();
	if (!Sequencer)
	{
		AddError(TEXT("Foot contact test requires a live Sequencer"));
		return false;
	}
	TStrongObjectPtr<UAnimGenOfflineRegressionEditor> Editor(NewObject<UAnimGenOfflineRegressionEditor>());
	TStrongObjectPtr<UAnimGenOfflineGeneratorSection> Section(NewObject<UAnimGenOfflineGeneratorSection>());
	TArray<TWeakObjectPtr<UAnimSequence>> RetiredSequences;
	for (int32 GenerationIndex = 0; GenerationIndex < 2; ++GenerationIndex)
	{
		if (GenerationIndex > 0)
		{
			FAnimGenOfflineFrameData PreviousFrameData = Context->SourceFrameData;
			TArray<FTransform> PreviousTrajectory;
			PreviousTrajectory.Init(FTransform(FVector(-900.0, 700.0, 0.0)), NumFrames);
			PreviousFrameData.SetTrajectoryTransforms(PreviousTrajectory);
			Section->SetFrameData(MoveTemp(PreviousFrameData));
		}
		FAnimGenOfflineFootContactDebugData Contacts;
		Contacts.InitFromDenseFlags(NumFrames, FFrameRate(30, 1),
			{TEXT("foot_l"), TEXT("foot_r")}, {true, true, true, true});
		Section->SetFootContactDebugData(MoveTemp(Contacts));
		TStrongObjectPtr<UAnimSequence> PreviousSequence(Section->GetAnimSequence());
		const FGuid PreviousSignature = Section->GetSignature();
		if (!TestTrue(TEXT("Background bake publishes foot contacts"),
			Editor->CommitFrameDataRetargetTask(*Section, *Sequencer, *Context, false)))
		{
			return false;
		}
		UAnimSequence* PublishedBake = Section->GetAnimSequence();
		if (!TestNotNull(TEXT("A bake publishes an animation"), PublishedBake) || !PublishedBake)
		{
			return false;
		}
		TestNotEqual(TEXT("Each bake publishes a fresh sequence"), PublishedBake, PreviousSequence.Get());
		TestNotEqual(TEXT("Publishing invalidates cached evaluation entities"), Section->GetSignature(), PreviousSignature);
		TestFalse(TEXT("Published animation is ready for compressed sampling"), PublishedBake->IsCompressedDataOutOfDate());
		if (PreviousSequence)
		{
			RetiredSequences.Add(PreviousSequence.Get());
			TestEqual(TEXT("Retired animation keeps its target skeleton"), PreviousSequence->GetSkeleton(), TargetMesh->GetSkeleton());
			FTransform PreviousRoot;
			PreviousSequence->GetBoneTransform(PreviousRoot, FSkeletonPoseBoneIndex(TargetRootIndex), ExtractContext, false);
			TestTrue(TEXT("Retired animation remains sampleable"), PreviousRoot.Equals(CompressedRoot));
		}
		if (!TestEqual(TEXT("Both retargeted feet have a capture track"),
			Context->BoneCapture.ComponentSpacePositions.Num(), 2))
		{
			return false;
		}
		for (int32 PointIndex = 0; PointIndex < 2; ++PointIndex)
		{
			if (!TestEqual(TEXT("Both retargeted feet were captured"),
				Context->BoneCapture.ComponentSpacePositions[PointIndex].Num(), NumFrames + 1))
			{
				return false;
			}
			for (int32 FrameIndex = 0; FrameIndex < NumFrames; ++FrameIndex)
			{
				FVector ContactPosition;
				TestTrue(TEXT("The planted foot is retained"),
					Section->GetFootContactDebugData().TryGetContactPosition(PointIndex, FrameIndex, ContactPosition));
				const FVector ExpectedPosition = TrajectoryTransforms[FrameIndex].TransformPosition(
					Context->BoneCapture.ComponentSpacePositions[PointIndex][FrameIndex]);
				TestTrue(TEXT("Foot markers use the incoming bake trajectory, not the previous section trajectory"),
					ContactPosition.Equals(ExpectedPosition, 0.001));
			}
		}
	}

	UAnimSequence* PublishedSequence = Section->GetAnimSequence();
	Context->bSucceeded = false;
	TestFalse(TEXT("Failed staging does not publish"), Editor->CommitFrameDataRetargetTask(*Section, *Sequencer, *Context, false));
	TestEqual(TEXT("Failed staging preserves the previous animation"), Section->GetAnimSequence(), PublishedSequence);
	Context->bSucceeded = true;
	CollectGarbage(RF_NoFlags);
	TestEqual(TEXT("Garbage collection retains the published animation"), Section->GetAnimSequence(), PublishedSequence);
	for (const TWeakObjectPtr<UAnimSequence>& RetiredSequence : RetiredSequences)
	{
		TestFalse(TEXT("Unreferenced retired animation is reclaimed"), RetiredSequence.IsValid());
	}

	TSharedPtr<FAnimGenOfflineRetargetTaskContext, ESPMode::ThreadSafe> CancelledContext;
	const EAnimGenOfflineRetargetPreparationResult CancelledPreparationResult = PrepareRetargetTask(
		MoveTemp(CancelledFrameData),
		RetargetPair->ForwardRetargeter,
		{},
		{},
		CancelledContext,
		Error);
	if (!TestEqual(
			TEXT("Cancelled task preparation succeeds"),
			CancelledPreparationResult,
			EAnimGenOfflineRetargetPreparationResult::Ready))
	{
		return false;
	}

	if (!CancelledContext)
	{
		AddError(TEXT("Prepared cancellation test requires a retarget task context"));
		return false;
	}
	CancelledContext->RequestCancel();
	ExecuteRetargetTask(CancelledContext.ToSharedRef());
	TestFalse(TEXT("Cancelled task does not succeed"), CancelledContext->bSucceeded);
	TestEqual(TEXT("Cancelled task processes no frames"), CancelledContext->NumFramesCompleted.Load(), 0);
	return true;
}


// 1. Prepare direct and retargeted bakes with empty frame data and an existing context.
// 2. Verify the direct path needs no task, invalid retargeting clears the context, and failure supplies a diagnostic.
// 3. Prepare valid source data with an invalid retargeter and verify failed preparation preserves the source pose.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAnimGenOfflineFailedBakePreparationTest,
	"Animation.AnimGenOffline.Core.Retarget.FailedBakePreparation", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAnimGenOfflineFailedBakePreparationTest::RunTest(const FString& Parameters)
{
	using namespace UE::AnimGenOffline;
	TSharedPtr<FAnimGenOfflineRetargetTaskContext, ESPMode::ThreadSafe> Context;
	FText Error;
	FAnimGenOfflineFrameData EmptyData;
	TestEqual(TEXT("A direct bake needs no retarget task"), PrepareRetargetTask(MoveTemp(EmptyData), nullptr, {}, {}, Context, Error),
		EAnimGenOfflineRetargetPreparationResult::NotRequired);
	TStrongObjectPtr<UIKRetargeter> Retargeter(NewObject<UIKRetargeter>());
	Context = MakeShared<FAnimGenOfflineRetargetTaskContext, ESPMode::ThreadSafe>();
	TestEqual(TEXT("Empty frame data is rejected"), PrepareRetargetTask(MoveTemp(EmptyData), Retargeter.Get(), {}, {}, Context, Error),
		EAnimGenOfflineRetargetPreparationResult::Failed);
	TestFalse(TEXT("Rejected preparation clears stale context"), Context.IsValid());
	TestFalse(TEXT("Rejected preparation explains the failure"), Error.IsEmpty());
	FAnimGenOfflineFrameData ValidData(2, {FName("root")}, FFrameRate(30, 1));
	ValidData.SetBoneTransform(0, 0, FTransform::Identity);
	ValidData.SetBoneTransform(1, 0, FTransform::Identity);
	TestEqual(TEXT("Invalid retargeter is rejected"), PrepareRetargetTask(MoveTemp(ValidData), Retargeter.Get(), {}, {}, Context, Error),
		EAnimGenOfflineRetargetPreparationResult::Failed);
	TestFalse(TEXT("Invalid retargeter does not allocate a task context"), Context.IsValid());
	TestTrue(TEXT("Failed preparation preserves source frame data"), ValidData.IsValid());
	return true;
}

namespace UE::AnimGenOffline::Tests
{
	bool TestFreshSequenceBuild(FAutomationTestBase& Test, int32 NumGenerations)
	{
		USkeletalMesh* FixtureMesh = LoadObject<USkeletalMesh>(nullptr, TestAssetPaths::UEFNMannequinMesh);
		if (FixtureMesh == nullptr)
		{
			Test.AddError(TEXT("Fresh sequence fixture mesh is missing"));
			return false;
		}
		TStrongObjectPtr<USkeletalMesh> TargetMesh(DuplicateObject<USkeletalMesh>(FixtureMesh, GetTransientPackage()));
		if (TargetMesh.Get() == nullptr)
		{
			Test.AddError(TEXT("Fresh sequence fixture mesh cannot be duplicated"));
			return false;
		}
		USkeleton* FixtureSkeleton = TargetMesh->GetSkeleton();
		if (FixtureSkeleton == nullptr)
		{
			Test.AddError(TEXT("Fresh sequence fixture skeleton is missing"));
			return false;
		}
		TStrongObjectPtr<USkeleton> TargetSkeleton(DuplicateObject<USkeleton>(FixtureSkeleton, GetTransientPackage()));
		if (TargetSkeleton.Get() == nullptr)
		{
			Test.AddError(TEXT("Fresh sequence fixture skeleton cannot be duplicated"));
			return false;
		}
		TargetMesh->SetSkeleton(TargetSkeleton.Get());
		const int32 PelvisBoneIndex = TargetMesh->GetRefSkeleton().FindBoneIndex(FName("pelvis"));
		const int32 SkeletonPelvisIndex = TargetSkeleton->GetReferenceSkeleton().FindBoneIndex(FName("pelvis"));
		if (!Test.TestTrue(TEXT("Fixture mesh and skeleton have a pelvis"),
			PelvisBoneIndex != INDEX_NONE && SkeletonPelvisIndex != INDEX_NONE))
		{
			return false;
		}
		TargetSkeleton->SetBoneTranslationRetargetingMode(SkeletonPelvisIndex, EBoneTranslationRetargetingMode::AnimationScaled);
		FTransform PelvisReferenceTransform = TargetMesh->GetRefSkeleton().GetRefBonePose()[PelvisBoneIndex];
		PelvisReferenceTransform.ScaleTranslation(0.8);
		{
			FReferenceSkeletonModifier Modifier(TargetMesh->GetRefSkeleton(), TargetSkeleton.Get());
			Modifier.UpdateRefPoseTransform(PelvisBoneIndex, PelvisReferenceTransform);
		}

		constexpr int32 NumFrames = 150;
		FAnimGenOfflineRetargetTaskContext Context;
		Context.TargetMesh.Reset(TargetMesh.Get());
		Context.SourceFrameData = FAnimGenOfflineFrameData(NumFrames, {FName("root")}, FFrameRate(30, 1));
		Context.NumFrames = NumFrames + 1;
		Context.bSucceeded = true;
		const FReferenceSkeleton& RefSkeleton = TargetMesh->GetRefSkeleton();
		Context.TargetBoneNames.Reserve(RefSkeleton.GetNum());
		Context.TargetBoneTracks.SetNum(RefSkeleton.GetNum());
		for (int32 BoneIndex = 0; BoneIndex < RefSkeleton.GetNum(); ++BoneIndex)
		{
			Context.TargetBoneNames.Add(RefSkeleton.GetBoneName(BoneIndex));
			const FTransform& RefTransform = RefSkeleton.GetRefBonePose()[BoneIndex];
			FRawAnimSequenceTrack& BoneTrack = Context.TargetBoneTracks[BoneIndex];
			BoneTrack.PosKeys.Init(FVector3f(RefTransform.GetLocation()), Context.NumFrames);
			BoneTrack.RotKeys.Init(FQuat4f(RefTransform.GetRotation()), Context.NumFrames);
			BoneTrack.ScaleKeys.Init(FVector3f(RefTransform.GetScale3D()), Context.NumFrames);
		}

		// Each generation opens its own transaction, so clear the buffer on every exit path or the leftovers
		// keep referencing retired sequences and leak into the tests that run after this one.
		ON_SCOPE_EXIT
		{
			GEditor->ResetTransaction(NSLOCTEXT("AnimGenOfflineTests", "FreshSequenceTeardown", "Fresh Sequence Commit Test Teardown"));
		};
		TStrongObjectPtr<UAnimGenOfflineGeneratorSection> Section(NewObject<UAnimGenOfflineGeneratorSection>());
		TArray<TWeakObjectPtr<UAnimSequence>> RetiredSequences;
		RetiredSequences.Reserve(NumGenerations);
		TArray<TWeakObjectPtr<UObject>> RetiredSubobjects;
		TArray<UObject*> OwnedObjects;
		int64 RetiredCompressedBytes = 0;
		const int32 RootBoneIndex = Context.TargetBoneNames.IndexOfByKey(FName("root"));
		if (!Test.TestTrue(TEXT("Target has a root bone"), RootBoneIndex != INDEX_NONE))
		{
			return false;
		}
		for (int32 GenerationIndex = 0; GenerationIndex < NumGenerations; ++GenerationIndex)
		{
			for (int32 FrameIndex = 0; FrameIndex < Context.NumFrames; ++FrameIndex)
			{
				Context.TargetBoneTracks[RootBoneIndex].PosKeys[FrameIndex] =
					FVector3f(GenerationIndex * 100.0f + FrameIndex, 0.0f, 0.0f);
			}
			const FScopedTransaction Transaction(NSLOCTEXT("AnimGenOfflineTests", "FreshSequenceBuild", "Build Generated Animation"));
			Section->Modify();
			if (Section->GetAnimSequence())
			{
				UAnimSequence* RetiredSequence = Section->GetAnimSequence();
				RetiredSequences.Add(RetiredSequence);
				RetiredCompressedBytes += RetiredSequence->GetApproxCompressedSize();
				OwnedObjects.Reset();
				GetObjectsWithOuter(RetiredSequence, OwnedObjects, EGetObjectsFlags::IncludeNestedObjects);
				if (RetiredSubobjects.IsEmpty())
				{
					RetiredSubobjects.Reserve(OwnedObjects.Num() * NumGenerations);
				}
				for (UObject* OwnedObject : OwnedObjects)
				{
					RetiredSubobjects.Add(OwnedObject);
				}
			}
			TStrongObjectPtr<UAnimSequence> Sequence(NewObject<UAnimSequence>(Section.Get()));
			FAnimGenOfflineEditorHelpers::ApplyHighFidelityCompressionSettings(*Sequence);
			if (!Test.TestTrue(TEXT("Fresh target animation builds"), CommitRetargetTask(*Sequence, Context)))
			{
				return false;
			}
			Section->SetAnimSequence(*Sequence);
			Test.TestFalse(TEXT("Published animation is compressed"), Sequence->IsCompressedDataOutOfDate());
			const TArray<FTransform>& RetargetTransforms = Sequence->GetRetargetTransforms();
			if (!Test.TestTrue(TEXT("Baked reference pose contains the pelvis"), RetargetTransforms.IsValidIndex(SkeletonPelvisIndex)))
			{
				return false;
			}
			Test.TestTrue(TEXT("Baked reference pose uses mesh proportions instead of shared skeleton proportions"),
				RetargetTransforms[SkeletonPelvisIndex].Equals(PelvisReferenceTransform, 1.e-6));
			{
				FMemMark MemoryMark(FMemStack::Get());
				TArray<FBoneIndexType> RequiredBoneIndices;
				RequiredBoneIndices.SetNumUninitialized(RefSkeleton.GetNum());
				for (int32 BoneIndex = 0; BoneIndex < RequiredBoneIndices.Num(); ++BoneIndex)
				{
					RequiredBoneIndices[BoneIndex] = static_cast<FBoneIndexType>(BoneIndex);
				}
				FBoneContainer BoneContainer(RequiredBoneIndices,
					UE::Anim::FCurveFilterSettings(UE::Anim::ECurveFilterMode::DisallowAll), *TargetMesh);
				FCompactPose Pose;
				Pose.SetBoneContainer(&BoneContainer);
				FBlendedCurve Curves;
				Curves.InitFrom(BoneContainer);
				UE::Anim::FStackAttributeContainer Attributes;
				FAnimationPoseData PoseData(Pose, Curves, Attributes);
				const FCompactPoseBoneIndex CompactPelvisIndex = BoneContainer.MakeCompactPoseIndex(FMeshPoseBoneIndex(PelvisBoneIndex));
				if (!Test.TestTrue(TEXT("Playback pose contains the pelvis"), CompactPelvisIndex.IsValid()))
				{
					return false;
				}
				FAnimExtractContext PlaybackContext(0.0);
				PlaybackContext.bIgnoreRootLock = true;
				for (const bool bUseRawData : {true, false})
				{
					BoneContainer.SetUseRAWData(bUseRawData);
					Sequence->GetAnimationPose(PoseData, PlaybackContext);
					Test.TestTrue(bUseRawData ? TEXT("Raw playback preserves target pelvis height") : TEXT("Compressed playback preserves target pelvis height"),
						Pose[CompactPelvisIndex].GetTranslation().Equals(PelvisReferenceTransform.GetTranslation(), 0.01));
				}
			}
			Test.TestEqual(TEXT("Published animation contains all target bones"),
				Sequence->GetDataModel()->GetNumBoneTracks(), RefSkeleton.GetNum());
			FAnimExtractContext ExtractContext(Sequence->GetTimeAtFrame(NumFrames - 1));
			FTransform CompressedRoot;
			Sequence->GetBoneTransform(CompressedRoot, FSkeletonPoseBoneIndex(RootBoneIndex), ExtractContext, false);
			Test.TestTrue(TEXT("Compressed sampling exposes this generation"),
				CompressedRoot.GetLocation().Equals(FVector(GenerationIndex * 100.0 + NumFrames - 1, 0.0, 0.0), 0.01));
		}
		TStrongObjectPtr<UAnimSequence> InvalidSequence(NewObject<UAnimSequence>(Section.Get()));
		Context.TargetBoneTracks[RootBoneIndex].PosKeys.Pop();
		Test.TestFalse(TEXT("Truncated target tracks cannot be committed"), CommitRetargetTask(*InvalidSequence, Context));
		Test.TestFalse(TEXT("Rejected staging leaves the data model unpopulated"), InvalidSequence->GetDataModel()->HasBeenPopulated());
		InvalidSequence.Reset();
		OwnedObjects.Reset();
		CollectGarbage(RF_NoFlags, true);
		for (const TWeakObjectPtr<UAnimSequence>& RetiredSequence : RetiredSequences)
		{
			Test.TestNull(TEXT("Retired sequence is destroyed, not merely unreachable"), RetiredSequence.GetEvenIfUnreachable());
		}
		for (const TWeakObjectPtr<UObject>& RetiredSubobject : RetiredSubobjects)
		{
			Test.TestNull(TEXT("Retired sequence subobject is fully destroyed"), RetiredSubobject.GetEvenIfUnreachable());
		}
		GetObjectsWithOuter(Section.Get(), OwnedObjects, EGetObjectsFlags::None);
		int32 NumRemainingSequences = 0;
		for (UObject* OwnedObject : OwnedObjects)
		{
			if (OwnedObject->IsA<UAnimSequence>())
			{
				++NumRemainingSequences;
			}
		}
		Test.TestEqual(TEXT("Only the current sequence remains after full purge"), NumRemainingSequences, 1);
		Test.TestNotNull(TEXT("Current animation survives garbage collection"), Section->GetAnimSequence());
		Test.AddInfo(FString::Printf(
			TEXT("Full purge verified: %d retired sequences and %d owned subobjects destroyed. Retired compressed payload: %lld bytes. Remaining sequences: %d."),
			RetiredSequences.Num(), RetiredSubobjects.Num(), RetiredCompressedBytes, NumRemainingSequences));
		return true;
	}
}

// 1. Build and publish fresh target animation sequences and verify bone tracks, compression, root motion, and mesh proportions.
// 2. Reject truncated staging without populating its data model.
// 3. Fully collect retired sequences and their subobjects while preserving the current published animation.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAnimGenOfflineFreshSequenceCommitTest,
	"Animation.AnimGenOffline.Core.Retarget.FreshSequenceCommit", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAnimGenOfflineFreshSequenceCommitTest::RunTest(const FString& Parameters)
{
	return UE::AnimGenOffline::Tests::TestFreshSequenceBuild(*this, 2);
}

#endif
