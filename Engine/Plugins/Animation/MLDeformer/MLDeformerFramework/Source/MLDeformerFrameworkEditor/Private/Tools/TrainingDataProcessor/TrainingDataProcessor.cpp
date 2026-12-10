// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Tools/TrainingDataProcessor/TrainingDataProcessor.h"
#include "Tools/TrainingDataProcessor/TrainingDataProcessorSampling.h"
#include "MLDeformerModule.h"
#include "ReferenceSkeleton.h"
#include "Algo/MaxElement.h"
#include "Misc/ScopedSlowTask.h"
#include "Animation/AnimSequence.h"
#include "Animation/AnimData/IAnimationDataModel.h"
#include "Animation/Skeleton.h"
#include "BonePose.h"
#include "Engine/SkeletalMesh.h"
#include "Animation/AttributesRuntime.h"
#include "Async/ParallelFor.h"
#include "Math/RandomStream.h"
#include "Misc/MemStack.h"
#include "Containers/Set.h"

#define LOCTEXT_NAMESPACE "TrainingDataProcessorAlgo"

namespace UE::MLDeformer::TrainingDataProcessor
{
	void SampleAnimationFrames(
		const UAnimSequence& AnimSequence,
		const USkeleton& Skeleton,
		TArrayView<FTransform3f> OutTransforms,
		EParallelForFlags Flags)
	{
		const IAnimationDataModel* AnimDataModel = AnimSequence.GetDataModel();
		if (!AnimDataModel)
		{
			return;
		}
		const FReferenceSkeleton& RefSkeleton = Skeleton.GetReferenceSkeleton();
		const int32 NumBones = RefSkeleton.GetNum();
		const int32 NumFrames = AnimDataModel->GetNumberOfFrames();
		check(OutTransforms.Num() == NumFrames * NumBones);
		const TArray<FTransform>& RefBonePose = RefSkeleton.GetRefBonePose();
		const FFrameRate FrameRate = AnimSequence.GetSamplingFrameRate();

		TArray<FBoneIndexType> RequiredBoneIndices;
		RequiredBoneIndices.SetNumUninitialized(NumBones);
		for (int32 BoneIndex = 0; BoneIndex < NumBones; ++BoneIndex)
		{
			RequiredBoneIndices[BoneIndex] = BoneIndex;
		}
		FBoneContainer RequiredBones;
		RequiredBones.InitializeTo(RequiredBoneIndices, UE::Anim::ECurveFilterMode::DisallowAll, Skeleton);
		RequiredBones.SetUseRAWData(false);

		TArray<FBoneContainer> BoneContexts;
		ParallelForWithTaskContext(TEXT("TrainingDataProcessor_SampleFrames"), BoneContexts, NumFrames,
			[&RequiredBones](int32 ContextIndex, int32 NumContexts)
			{
				return RequiredBones;
			},
			[&AnimSequence, NumBones, FrameRate, &RefBonePose, OutTransforms](FBoneContainer& TaskBones, int32 FrameNumber)
			{
				FMemMark FrameMark(FMemStack::Get());
				const double SampleTime = FrameNumber / FrameRate.AsDecimal();

				FCompactPose Pose;
				Pose.SetBoneContainer(&TaskBones);
				Pose.ResetToRefPose(TaskBones);

				FBlendedCurve TempCurve;
				UE::Anim::FStackAttributeContainer TempAttributes;

				FAnimExtractContext ExtractionContext(SampleTime);
				ExtractionContext.bExtractWithRootMotionProvider = false;
				FAnimationPoseData AnimPoseData(Pose, TempCurve, TempAttributes);
				AnimSequence.GetAnimationPose(AnimPoseData, ExtractionContext);

				const FCompactPose& CompactPose = AnimPoseData.GetPose();
				const TArray<FTransform, TMemStackAllocator<>>& PoseBoneTransforms = CompactPose.GetBones();
				check(PoseBoneTransforms.Num() == NumBones);

				// Store the transforms for the entire reference skeleton.
				for (int32 BoneIndex = 0; BoneIndex < NumBones; ++BoneIndex)
				{
					const FCompactPoseBoneIndex CompactIndex = TaskBones.GetCompactPoseIndexFromSkeletonIndex(BoneIndex);
					const FTransform& BoneTransform = CompactIndex != INDEX_NONE ? PoseBoneTransforms[CompactIndex.GetInt()] : RefBonePose[BoneIndex];
					OutTransforms[FrameNumber * NumBones + BoneIndex] = FTransform3f(BoneTransform);
				}
			}, Flags);
	}

	FString FTrainingDataProcessor::ValidateSettings(const UMLDeformerTrainingDataProcessorSettings& Settings, const USkeleton* Skeleton)
	{
		if (!Skeleton || Skeleton->GetReferenceSkeleton().GetNum() == 0)
		{
			return TEXT("A skeleton with bones is required.");
		}
		if (!Settings.bReduceFrames && !Settings.bRemixPoses)
		{
			return TEXT("Enable frame reduction or pose remixing.");
		}
		const UAnimSequence* OutputSequence = Settings.OutputAnimSequence.LoadSynchronous();
		if (!OutputSequence || OutputSequence->GetSkeleton() != Skeleton || !OutputSequence->GetDataModel())
		{
			return TEXT("The output must be an animation sequence with the selected skeleton and an editable data model.");
		}
		const FReferenceSkeleton& RefSkeleton = Skeleton->GetReferenceSkeleton();
		if (Settings.bReduceFrames)
		{
			if (Settings.NumOutputFrames <= 0 || Settings.BoneList.BoneNames.IsEmpty())
			{
				return TEXT("Frame reduction requires a positive frame budget and evaluation bones.");
			}
			for (const FName BoneName : Settings.BoneList.BoneNames)
			{
				if (RefSkeleton.FindBoneIndex(BoneName) == INDEX_NONE)
				{
					return FString::Printf(TEXT("Evaluation bone '%s' does not exist in the skeleton."), *BoneName.ToString());
				}
			}
		}
		int64 NumFrames = 0;
		for (const FMLDeformerTrainingDataProcessorAnim& Input : Settings.AnimList)
		{
			if (Input.AnimSequence == Settings.OutputAnimSequence)
			{
				return TEXT("The output animation must not be an input.");
			}
			if (!Input.bEnabled)
			{
				continue;
			}
			const UAnimSequence* Sequence = Input.AnimSequence.LoadSynchronous();
			if (!Sequence || Sequence->GetSkeleton() != Skeleton)
			{
				return TEXT("Every enabled input must load and use the selected skeleton.");
			}
			const IAnimationDataModel* DataModel = Sequence->GetDataModel();
			if (!DataModel || DataModel->GetNumberOfFrames() <= 0)
			{
				return TEXT("Every enabled input must have an animation data model with frames.");
			}
			NumFrames += DataModel->GetNumberOfFrames();
			if (NumFrames > MAX_int32 / RefSkeleton.GetNum())
			{
				return TEXT("The sampled bone transforms exceed the supported array size.");
			}
		}
		if (NumFrames == 0)
		{
			return TEXT("At least one enabled input animation is required.");
		}
		if (Settings.bRemixPoses)
		{
			TSet<FName> GroupedBones;
			for (const FMLDeformerTrainingDataProcessorBoneGroup& Group : Settings.BoneGroups.Groups)
			{
				for (const FName BoneName : Group.BoneNames)
				{
					if (RefSkeleton.FindBoneIndex(BoneName) == INDEX_NONE || GroupedBones.Contains(BoneName))
					{
						return TEXT("Remix groups must contain existing bones without overlapping membership.");
					}
					GroupedBones.Add(BoneName);
				}
			}
			if (GroupedBones.IsEmpty() && !Settings.bReduceFrames)
			{
				return TEXT("Pose remixing requires at least one grouped bone.");
			}
		}
		return FString();
	}

	bool FTrainingDataProcessor::Execute(const UMLDeformerTrainingDataProcessorSettings& Settings, const USkeleton* Skeleton, bool bInShowProgressDialogs)
	{
		const FString ValidationError = ValidateSettings(Settings, Skeleton);
		if (!Skeleton || !ValidationError.IsEmpty())
		{
			UE_LOGF(LogMLDeformer, Error, "%ls", *ValidationError);
			return false;
		}
		bShowProgressDialogs = bInShowProgressDialogs;

		if (!Sample(Settings, *Skeleton, bInShowProgressDialogs))
		{
			UE_LOGF(LogMLDeformer, Warning, "Failed to sample frames, user probably cancelled.");
			return false;
		}

		return ProcessSamples(Settings, Skeleton->GetReferenceSkeleton()) && Write(Settings, Skeleton->GetReferenceSkeleton());
	}

	bool FTrainingDataProcessor::Sample(const UMLDeformerTrainingDataProcessorSettings& Settings, const USkeleton& Skeleton, bool bInShowProgressDialogs)
	{
		bShowProgressDialogs = bInShowProgressDialogs;
		Clear();
		ProcessedFrameIndices.Reset();
		return SampleFrames(Settings, Skeleton);
	}

	bool FTrainingDataProcessor::ProcessSamples(const UMLDeformerTrainingDataProcessorSettings& Settings, const FReferenceSkeleton& RefSkeleton)
	{
		// Perform pose remixing, if desired.
		// This basically randomizes keyframes for groups of bones, as defined in the bone groups that we set up.
		if (Settings.bRemixPoses && !Settings.BoneGroups.Groups.IsEmpty())
		{
			if (!RemixPoses(Settings, RefSkeleton))
			{
				UE_LOGF(LogMLDeformer, Warning, "No best frames found, user probably cancelled.");
				return false;
			}
		}

		// Reduce the number of frames, which essentially only keeps the frames that are as different as possible from each other.
		// It is not the optimal solution as it is a greedy algorithm, but it should pick a good set of diverse poses.
		if (Settings.bReduceFrames)
		{
			ProcessedFrameIndices = FindBestFrameIndices(Settings.NumOutputFrames, RefSkeleton);
			if (ProcessedFrameIndices.IsEmpty())
			{
				UE_LOGF(LogMLDeformer, Warning, "No best frames found, user probably cancelled.");
				return false;
			}
		}

		return true;
	}

	bool FTrainingDataProcessor::Write(const UMLDeformerTrainingDataProcessorSettings& Settings, const FReferenceSkeleton& RefSkeleton)
	{
		if (!SaveAnimationDataInAnimSequence(Settings, RefSkeleton, ProcessedFrameIndices))
		{
			UE_LOGF(LogMLDeformer, Warning, "Failed to save results of the training data processor into the output animation sequence.");
			return false;
		}

		return true;
	}

	bool FTrainingDataProcessor::SampleFrames(const UMLDeformerTrainingDataProcessorSettings& Settings, const USkeleton& Skeleton)
	{
		// Make sure the animations are loaded.
		int32 TotalNumFrames = 0;
		{
			FScopedSlowTask Task(Settings.AnimList.Num(), LOCTEXT("AnimPreloadText", "Loading animations"));
			if (bShowProgressDialogs)
			{
				Task.MakeDialog();
			}
			for (const FMLDeformerTrainingDataProcessorAnim& Anim : Settings.AnimList)
			{
				if (Anim.bEnabled)
				{
					UAnimSequence* AnimSequence = Anim.AnimSequence.LoadSynchronous();
					if (AnimSequence)
					{
						if (AnimSequence->IsCompressedDataOutOfDate())
						{
							AnimSequence->WaitOnExistingCompression(true);
						}

						const IAnimationDataModel* DataModel = AnimSequence->GetDataModel();
						if (!DataModel)
						{
							return false;
						}
						TotalNumFrames += DataModel->GetNumberOfFrames();
					}
				}
				Task.EnterProgressFrame();
			}
		}

		// Build a list of existing bone names.
		AnimFrameData.BoneNames.Reset();
		AnimFrameData.BoneIndices.Reset();
		const FReferenceSkeleton& RefSkeleton = Skeleton.GetReferenceSkeleton();
		for (const FName BoneName : Settings.BoneList.BoneNames)
		{
			const int32 BoneIndex = RefSkeleton.FindBoneIndex(BoneName);
			if (BoneIndex != INDEX_NONE)
			{
				AnimFrameData.BoneNames.Add(BoneName);
				AnimFrameData.BoneIndices.Add(BoneIndex);
			}
		}

		// Allocate space for the frames.
		AnimFrameData.NumRefSkelBones = RefSkeleton.GetNum();
		const int32 NumFrameElements = AnimFrameData.NumRefSkelBones * TotalNumFrames;
		AnimFrameData.Transforms.SetNum(NumFrameElements);
		check(GetNumFrames() == TotalNumFrames);

		// Sample the ref pose and store it.
		const TArray<FTransform>& RefBonePose = RefSkeleton.GetRefBonePose();
		AnimFrameData.RefPoseTransforms.SetNum(AnimFrameData.NumRefSkelBones);
		for (int32 Index = 0; Index < AnimFrameData.NumRefSkelBones; ++Index)
		{
			AnimFrameData.RefPoseTransforms[Index] = FTransform3f(RefBonePose[Index]);
		}

		// Sample all the frames.
		{
			FMemMark Mark(FMemStack::Get());
			FScopedSlowTask Task(TotalNumFrames, LOCTEXT("AnimSamplingText", "Sampling animations"));
			if (bShowProgressDialogs)
			{
				Task.MakeDialogDelayed(1.0f, true, false);
			}

			int32 AnimSeqFrameOffset = 0;
			for (const FMLDeformerTrainingDataProcessorAnim& Anim : Settings.AnimList)
			{
				if (!Anim.bEnabled)
				{
					continue;
				}

				const UAnimSequence* AnimSequence = Anim.AnimSequence.Get();
				if (!AnimSequence)
				{
					continue;
				}

				const IAnimationDataModel* AnimDataModel = AnimSequence->GetDataModel();
				if (!AnimDataModel)
				{
					continue;
				}
				const int32 NumFramesInAnimSequence = AnimDataModel->GetNumberOfFrames();
				TArrayView<FTransform3f> FrameTransforms = MakeArrayView(AnimFrameData.Transforms).Slice(
					AnimSeqFrameOffset * AnimFrameData.NumRefSkelBones, NumFramesInAnimSequence * AnimFrameData.NumRefSkelBones);

				// Sample all frames of this animation sequence.
				SampleAnimationFrames(*AnimSequence, Skeleton, FrameTransforms);

				Task.EnterProgressFrame();
				if (Task.ShouldCancel())
				{
					Clear();
					return false;
				}

				AnimSeqFrameOffset += NumFramesInAnimSequence;
			} // For all animations.

			const SIZE_T NumBytes = AnimFrameData.Transforms.NumBytes();
			UE_LOGF(LogMLDeformer, Display, "Sampled frame data: %zu Bytes (%.2f MB)", NumBytes, NumBytes/(double)(1000*1000));
		}

		return true;
	}

	FTransform3f FTrainingDataProcessor::GetRefPoseTransform(const FReferenceSkeleton& RefSkeleton, FName BoneName)
	{
		const int32 BoneIndex = RefSkeleton.GetRawRefBoneNames().Find(BoneName);
		if (BoneIndex != INDEX_NONE)
		{
			return FTransform3f(RefSkeleton.GetRefBonePose()[BoneIndex]);
		}

		return FTransform3f::Identity;
	}

	void FTrainingDataProcessor::Clear()
	{
		AnimFrameData.Transforms.Empty();
		AnimFrameData.BoneNames.Empty();
		AnimFrameData.BoneIndices.Empty();
		AnimFrameData.RefPoseTransforms.Empty();
		AnimFrameData.NumRefSkelBones = 0;
	}

	int32 FTrainingDataProcessor::GetNumFrames() const
	{
		if (AnimFrameData.NumRefSkelBones == 0)
		{
			return 0;
		}
		check(AnimFrameData.Transforms.Num() % AnimFrameData.NumRefSkelBones == 0);
		return AnimFrameData.Transforms.Num() / AnimFrameData.NumRefSkelBones;
	}

	TArrayView<FTransform3f> FTrainingDataProcessor::GetFrameTransforms(int32 FrameIndex)
	{
		const int32 NumBones = AnimFrameData.NumRefSkelBones;
		check(FrameIndex < GetNumFrames());
		check(NumBones > 0);
		return TArrayView<FTransform3f>(&AnimFrameData.Transforms[NumBones * FrameIndex], NumBones);
	}

	TConstArrayView<FTransform3f> FTrainingDataProcessor::GetFrameTransforms(const TArray<FTransform3f>& Transforms, int32 FrameIndex) const
	{
		const int32 NumBones = AnimFrameData.NumRefSkelBones;
		check(Transforms.Num() == AnimFrameData.Transforms.Num());
		check(FrameIndex < GetNumFrames());
		check(NumBones > 0);
		return TConstArrayView<FTransform3f>(&Transforms[NumBones * FrameIndex], NumBones);
	}

	TConstArrayView<FTransform3f> FTrainingDataProcessor::GetFrameTransforms(int32 FrameIndex) const
	{
		const int32 NumBones = AnimFrameData.NumRefSkelBones;
		check(FrameIndex < GetNumFrames());
		check(NumBones > 0);
		return TConstArrayView<FTransform3f>(&AnimFrameData.Transforms[NumBones * FrameIndex], NumBones);
	}

	TConstArrayView<FTransform3f> FTrainingDataProcessor::GetRefPoseTransforms() const
	{
		const int32 NumBones = AnimFrameData.NumRefSkelBones;
		check(NumBones > 0);
		return TConstArrayView<FTransform3f>(AnimFrameData.RefPoseTransforms.GetData(), NumBones);
	}

	double FTrainingDataProcessor::CalculateMeanError(const TConstArrayView<FTransform3f> PoseA, const TConstArrayView<FTransform3f> PoseB) const
	{
		check(PoseA.Num() == PoseB.Num());
		check(PoseA.Num() == AnimFrameData.NumRefSkelBones);

		double Sum = 0.0;
		for (int32 Index = 0; Index < AnimFrameData.BoneIndices.Num(); ++Index)
		{
			const int32 BoneIndex = AnimFrameData.BoneIndices[Index];
			const FQuat RotA = FQuat(PoseA[BoneIndex].GetRotation());
			const FQuat RotB = FQuat(PoseB[BoneIndex].GetRotation());
			Sum += FMath::Square(RotA.X - RotB.X);
			Sum += FMath::Square(RotA.Y - RotB.Y);
			Sum += FMath::Square(RotA.Z - RotB.Z);
			Sum += FMath::Square(RotA.W - RotB.W);
		}

		const double Mean = Sum / static_cast<double>(AnimFrameData.BoneIndices.Num() * 4); // Times 4 because of the 4 quat values.
		return Mean;
	}

	double FTrainingDataProcessor::CalculateMeanError(int32 PreviousPoseIndex, int32 CurrentPoseIndex) const
	{
		if (PreviousPoseIndex != -1)
		{
			return CalculateMeanError(GetFrameTransforms(PreviousPoseIndex), GetFrameTransforms(CurrentPoseIndex));
		}

		return CalculateMeanError(GetRefPoseTransforms(), GetFrameTransforms(CurrentPoseIndex));
	}

	// Find the best MaxNumFrames number of frames.
	// With best frames we mean frames that are most far apart from each other.
	TArray<int32> FTrainingDataProcessor::FindBestFrameIndices(int32 MaxNumFrames, const FReferenceSkeleton& RefSkeleton) const
	{
		TArray<int32> BestFrames;

		// Now find the best frames.
		const int32 NumSampledFrames = GetNumFrames();
		const int32 NumFramesToFind = FMath::Min(MaxNumFrames, NumSampledFrames);
		BestFrames.Reserve(NumFramesToFind);
		int32 PreviousBestFrameIndex = -1; // The ref pose.

		TArray<double> FrameMeanErrors; // One error per frame.
		FrameMeanErrors.SetNum(NumSampledFrames);

		TArray<int32> FramesToCheck;
		FramesToCheck.SetNum(NumSampledFrames);
		for (int32 FrameIndex = 0; FrameIndex < NumSampledFrames; FrameIndex++)
		{
			FramesToCheck[FrameIndex] = FrameIndex;
		}

		FScopedSlowTask Task(NumFramesToFind, LOCTEXT("FrameReductionText", "Reducing the number of frames"));
		if (bShowProgressDialogs)
		{
			Task.MakeDialogDelayed(1.0f, true);
		}

		for (int32 FrameToFindIndex = 0; FrameToFindIndex < NumFramesToFind; ++FrameToFindIndex)
		{
			// Calculate the mean errors to the previous best pose.
			check(FramesToCheck.Num() == FrameMeanErrors.Num())
			ParallelFor(TEXT("MLDeformer::TrainingDataProcessorAlgo::FindBestFrameIndices"), FramesToCheck.Num(), 5, [this, &FramesToCheck, &FrameMeanErrors, PreviousBestFrameIndex](int32 Index)
			{
				const int32 FrameIndex = FramesToCheck[Index];
				FrameMeanErrors[Index] = CalculateMeanError(PreviousBestFrameIndex, FrameIndex);
			});

			// Find the frame with the highest error, which indicates it diverges most from the previous pose.
			const double* MaxDistancePtr = Algo::MaxElement(FrameMeanErrors);
			const int32 MaxErrorFrameIndex = MaxDistancePtr - FrameMeanErrors.GetData();
			const int32 BestSampledFrameIndex = FramesToCheck[MaxErrorFrameIndex];

			// Store this frame as best frame.
			BestFrames.Add(BestSampledFrameIndex);
			FramesToCheck.RemoveAt(MaxErrorFrameIndex);
			FrameMeanErrors.Pop(); // We can just pop here instead of RemoveAt, as we reinit all values later, and Pop is more efficient.
			PreviousBestFrameIndex = BestSampledFrameIndex;

			Task.EnterProgressFrame();
			if (Task.ShouldCancel())
			{
				BestFrames.Empty();
				break;
			}
		}

		return MoveTemp(BestFrames);
	}

	namespace
	{
		TArray<int32> GenerateShuffledFrameArray(int32 NumFrames, const FRandomStream& RandomStream)
		{
			// First initialize the list to the ordered list of frame numbers.
			TArray<int32> ShuffledFrames;
			ShuffledFrames.SetNum(NumFrames);
			for (int32 FrameIndex = 0; FrameIndex < NumFrames; ++FrameIndex)
			{
				ShuffledFrames[FrameIndex] = FrameIndex;
			}

			// Perform the shuffle.
			for (int32 Index = NumFrames - 1; Index > 0; --Index)
			{
				const int32 RandomFrameIndex = RandomStream.RandRange(0, Index);
				ShuffledFrames.Swap(Index, RandomFrameIndex);
			}

			return MoveTemp(ShuffledFrames);
		}
	}

	bool FTrainingDataProcessor::RemixPoses(const UMLDeformerTrainingDataProcessorSettings& Settings,
	                                            const FReferenceSkeleton& RefSkeleton)
	{
		// We need a backup of our frame data for this to work correctly.
		const TArray<FTransform3f> OriginalTransforms = AnimFrameData.Transforms;

		int32 MaxNumGroupBones = 0;
		for (const FMLDeformerTrainingDataProcessorBoneGroup& BoneGroup : Settings.BoneGroups.Groups)
		{
			MaxNumGroupBones = FMath::Max(MaxNumGroupBones, BoneGroup.BoneNames.Num());
		}

		TArray<int32> GroupBoneIndices;
		GroupBoneIndices.Reserve(MaxNumGroupBones);

		const FRandomStream RandomStream(Settings.RandomSeed);
		for (int32 BoneGroupIndex = 0; BoneGroupIndex < Settings.BoneGroups.Groups.Num(); ++BoneGroupIndex)
		{
			const FMLDeformerTrainingDataProcessorBoneGroup& BoneGroup = Settings.BoneGroups.Groups[BoneGroupIndex];

			// Generate a shuffled frame order for this group. This just reorders the frame numbers.
			// For example frames [0, 1, 2, 3, 4] could be shuffled to turn into [2, 4, 0, 1, 3].
			const TArray<int32> ShuffledFrames = GenerateShuffledFrameArray(GetNumFrames(), RandomStream);

			GroupBoneIndices.Reset();
			for (const FName BoneName : BoneGroup.BoneNames)
			{
				const int32 RefSkelBoneIndex = RefSkeleton.FindBoneIndex(BoneName);
				if (RefSkelBoneIndex != INDEX_NONE)
				{
					GroupBoneIndices.Add(RefSkelBoneIndex);
				}
			}

			// For every frame.
			for (int32 Index = 0; Index < ShuffledFrames.Num(); ++Index)
			{
				// Get the shuffled and current frame transform buffers.
				// With shuffled we mean the transform of another frame number.
				const int32 ShuffledFrameIndex = ShuffledFrames[Index];
				const TConstArrayView<FTransform3f> ShuffledFrameTransforms = GetFrameTransforms(OriginalTransforms, ShuffledFrameIndex);
				TArrayView<FTransform3f> FrameTransforms = GetFrameTransforms(Index);

				// Replace the transform for each bone in this bone group with the shuffled version.
				for (const int32 RefSkelBoneIndex : GroupBoneIndices)
				{
					FrameTransforms[RefSkelBoneIndex] = ShuffledFrameTransforms[RefSkelBoneIndex];
				}
			}
		}

		return true;
	}

	bool FTrainingDataProcessor::SaveAnimationDataInAnimSequence(const UMLDeformerTrainingDataProcessorSettings& Settings,
	                                                                 const FReferenceSkeleton& RefSkeleton,
	                                                                 const TArray<int32>& FramesToInclude)
	{
		UAnimSequence* OutputSequence = Settings.OutputAnimSequence.LoadSynchronous();
		if (!OutputSequence)
		{
			return false;
		}

		(void)OutputSequence->MarkPackageDirty();

		check(RefSkeleton.GetNum() == AnimFrameData.NumRefSkelBones);
		const int32 NumBones = AnimFrameData.NumRefSkelBones;

		FScopedSlowTask Task(NumBones, LOCTEXT("SavingMessage", "Generating Animation Sequence"));
		if (bShowProgressDialogs)
		{
			Task.MakeDialogDelayed(1.0f, true);
		}

		// Clear the current animation data, so all bone and curve tracks etc.
		IAnimationDataController& Controller = OutputSequence->GetController();
		Controller.InitializeModel();
		OutputSequence->ResetAnimation();
		const int32 NumOutputFrames = FramesToInclude.IsEmpty() ? GetNumFrames() : FramesToInclude.Num();
		Controller.SetNumberOfFrames(NumOutputFrames, false);
		Controller.SetFrameRate(FFrameRate(30, 1), false);

		// Preallocate the pos/rot/scale buffers, as we will decompose the FTransforms.
		TArray<FVector3f> PosKeys;
		TArray<FQuat4f> RotKeys;
		TArray<FVector3f> ScaleKeys;
		PosKeys.SetNumUninitialized(NumOutputFrames, EAllowShrinking::No);
		RotKeys.SetNumUninitialized(NumOutputFrames, EAllowShrinking::No);
		ScaleKeys.SetNumUninitialized(NumOutputFrames, EAllowShrinking::No);

		// For all bones, generate a key track.
		Controller.OpenBracket(LOCTEXT("CreateNewAnimBracket", "Create Anim Sequence"));
		for (int32 BoneIndex = 0; BoneIndex < NumBones; ++BoneIndex)
		{
			const FName BoneName = RefSkeleton.GetBoneName(BoneIndex);

			// Decompose the transforms into arrays for pos/rot/scale.
			for (int32 Index = 0; Index < NumOutputFrames; ++Index)
			{
				const int32 FrameIndex = FramesToInclude.IsEmpty() ? Index : FramesToInclude[Index];
				const TConstArrayView<FTransform3f> FrameTransforms = GetFrameTransforms(FrameIndex);
				const FTransform3f& Transform = FrameTransforms[BoneIndex];

				PosKeys[Index] = AnimFrameData.RefPoseTransforms[BoneIndex].GetTranslation();
				RotKeys[Index] = Transform.GetRotation();
				ScaleKeys[Index] = AnimFrameData.RefPoseTransforms[BoneIndex].GetScale3D();
			}

			Controller.AddBoneCurve(BoneName, false);
			Controller.SetBoneTrackKeys(BoneName, PosKeys, RotKeys, ScaleKeys, false);

			Task.EnterProgressFrame();
		}
		Controller.CloseBracket();

		Controller.NotifyPopulated();
		OutputSequence->RefreshCacheData();

		return true;
	}
} // namespace UE::MLDeformer::TrainingDataProcessor

#undef LOCTEXT_NAMESPACE
