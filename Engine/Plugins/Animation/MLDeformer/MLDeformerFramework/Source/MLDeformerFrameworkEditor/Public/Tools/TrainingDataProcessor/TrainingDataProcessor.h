// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "MLDeformerTrainingDataProcessorSettings.h"

#define UE_API MLDEFORMERFRAMEWORKEDITOR_API

struct FReferenceSkeleton;
class USkeleton;

namespace UE::MLDeformer::TrainingDataProcessor
{
	/** Processes sampled poses with optional bone group remixing followed by greedy frame reduction. */
	class FTrainingDataProcessor final
	{
	public:
		/**
		 * Run the algorithm using specific settings.
		 * The output of this process is a UAnimSequence that is specified inside the Settings.
		 * @param Settings The settings to use during execution. This could come from the UMLDeformerModel::GetTrainingDataProcessorSettings() for example.
		 * @param Skeleton The skeleton to use when sampling animations and apply the transforms on in the output animation.
		 * @return Returns true if successful, or false if not. Errors will be logged in case false is returned. 
		 */
		UE_API bool Execute(const UMLDeformerTrainingDataProcessorSettings& Settings, const USkeleton* Skeleton, bool bShowProgressDialogs = true);

		/** Returns an empty string when every enabled input and the output can be processed safely, without modifying animations. */
		static UE_API FString ValidateSettings(const UMLDeformerTrainingDataProcessorSettings& Settings, const USkeleton* Skeleton);

		/** Sampling and writing require the game thread. ProcessSamples can run on a worker with immutable settings and skeleton snapshots. */
		UE_API bool Sample(const UMLDeformerTrainingDataProcessorSettings& Settings, const USkeleton& Skeleton, bool bInShowProgressDialogs = false);
		UE_API bool ProcessSamples(const UMLDeformerTrainingDataProcessorSettings& Settings, const FReferenceSkeleton& RefSkeleton);
		UE_API bool Write(const UMLDeformerTrainingDataProcessorSettings& Settings, const FReferenceSkeleton& RefSkeleton);

	private:
		UE_API void Clear();
		UE_API bool SampleFrames(const UMLDeformerTrainingDataProcessorSettings& Settings, const USkeleton& Skeleton);
		UE_API TArray<int32> FindBestFrameIndices(int32 MaxNumFrames, const FReferenceSkeleton& RefSkeleton) const;
		UE_API bool RemixPoses(const UMLDeformerTrainingDataProcessorSettings& Settings, const FReferenceSkeleton& RefSkeleton);
		UE_API bool SaveAnimationDataInAnimSequence(const UMLDeformerTrainingDataProcessorSettings& Settings, const FReferenceSkeleton& RefSkeleton, const TArray<int32>& FramesToInclude);
		UE_API int32 GetNumFrames() const;
		UE_API TArrayView<FTransform3f> GetFrameTransforms(int32 FrameIndex);
		UE_API TConstArrayView<FTransform3f> GetFrameTransforms(int32 FrameIndex) const;
		UE_API TConstArrayView<FTransform3f> GetFrameTransforms(const TArray<FTransform3f>& Transforms, int32 FrameIndex) const;
		UE_API TConstArrayView<FTransform3f> GetRefPoseTransforms() const;
		UE_API double CalculateMeanError(TConstArrayView<FTransform3f> PoseA, TConstArrayView<FTransform3f> PoseB) const;
		UE_API double CalculateMeanError(int32 PreviousPoseIndex, int32 CurrentPoseIndex) const;
		static UE_API FTransform3f GetRefPoseTransform(const FReferenceSkeleton& RefSkeleton, FName BoneName);
		
	private:
		/** Bone transforms stored by frame, with a separate reference pose and sampled bone metadata. */
		struct FAnimFrameData
		{
			// NumRefSkelBones * GetNumFrames().
			TArray<FTransform3f> Transforms;

			// NumRefSkelBones FTransforms.			
			TArray<FTransform3f> RefPoseTransforms;

			// Bone names in the bones list, that actually exist.
			TArray<FName> BoneNames;

			// For each entry in the BoneNames array, this contains an index into the FReferenceSkeleton.
			TArray<int32> BoneIndices;

			// Number of bones in the reference skeleton.
			int32 NumRefSkelBones = 0;
		};

		/** Sampled animation transforms, reference pose and bone metadata. */
		FAnimFrameData AnimFrameData;
		TArray<int32> ProcessedFrameIndices;

		bool bShowProgressDialogs = true;
	};
} // namespace UE::MLDeformer::TrainingDataProcessor

#undef UE_API
