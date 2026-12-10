// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AnimGenOfflineTrajectoryBuilder.h"
#include "AnimGenOfflineCoordinatePolicy.h"
#include "AnimGenOfflineEditorHelpers.h"
#include "AnimGenOfflineLog.h"
#include "AnimGenOfflineGeneratorSection.h"

namespace UE::AnimGenOffline
{
	bool BuildTrajectoryBuffers(ISequencer& Sequencer, const UAnimGenOfflineGeneratorSection& Section,
	                            FFrameRate TargetFrameRate, const FAnimGenOfflineCoordinatePolicy& Policy,
	                            TArray<FTransform>& OutRootTransforms, FTransform& OutInitialTransform,
	                            TArray<float>& OutPositions, TArray<float>& OutOrientations, bool bRelativeToInitialPosition)
	{
		if (!FAnimGenOfflineEditorHelpers::SampleTrajectory(Sequencer, Section, OutRootTransforms, TargetFrameRate))
		{
			UE_LOGFMT(LogAnimGenOffline, Error, "BuildTrajectoryBuffers() - SampleTrajectory failed!");
			return false;
		}

		const int32 NumFrames = OutRootTransforms.Num();

		OutInitialTransform = FTransform::Identity;
		if (NumFrames > 0)
		{
			OutInitialTransform = OutRootTransforms[0];
		}

		// Convert each transform into the coordinate system the Python script expects and store the
		// flat buffers. Positions use the requested origin and are scaled from UE centimeters to the model's units.
		const FVector PositionOrigin = bRelativeToInitialPosition ? OutInitialTransform.GetTranslation() : FVector::ZeroVector;
		const double WorldScale = Section.HasExplicitMainMesh() ? OutInitialTransform.GetScale3D().X : 1.0;
		const bool bQuatWFirst = Policy.TrajectoryQuatOrder == EAnimGenOfflineQuatOrder::WXYZ;
		OutPositions.SetNum(NumFrames * 3);
		OutOrientations.SetNum(NumFrames * 4);
		FQuat PrevQuat = FQuat::Identity;
		for (int32 FrameIndex = 0; FrameIndex < NumFrames; ++FrameIndex)
		{
			FMatrix Matrix = OutRootTransforms[FrameIndex].ToMatrixNoScale();
			Matrix.SetOrigin((Matrix.GetOrigin() - PositionOrigin) / WorldScale);
			const FMatrix ConvertedMatrix = Policy.UnrealToModel(Matrix);
			const FVector Position = ConvertedMatrix.GetOrigin() / Policy.ModelToUnrealScale;
			FQuat Rotation = ConvertedMatrix.ToQuat().GetNormalized();

			// Keep the quaternions on the same hemisphere across frames.
			if (FrameIndex != 0)
			{
				Rotation.EnforceShortestArcWith(PrevQuat);
			}

			OutPositions[FrameIndex * 3 + 0] = Position.X;
			OutPositions[FrameIndex * 3 + 1] = Position.Y;
			OutPositions[FrameIndex * 3 + 2] = Position.Z;

			if (bQuatWFirst)
			{
				OutOrientations[FrameIndex * 4 + 0] = Rotation.W;
				OutOrientations[FrameIndex * 4 + 1] = Rotation.X;
				OutOrientations[FrameIndex * 4 + 2] = Rotation.Y;
				OutOrientations[FrameIndex * 4 + 3] = Rotation.Z;
			}
			else
			{
				OutOrientations[FrameIndex * 4 + 0] = Rotation.X;
				OutOrientations[FrameIndex * 4 + 1] = Rotation.Y;
				OutOrientations[FrameIndex * 4 + 2] = Rotation.Z;
				OutOrientations[FrameIndex * 4 + 3] = Rotation.W;
			}

			PrevQuat = Rotation;
		}

		return true;
	}
}
