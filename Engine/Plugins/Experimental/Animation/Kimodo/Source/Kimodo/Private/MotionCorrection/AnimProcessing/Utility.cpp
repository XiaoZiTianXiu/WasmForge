// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

/*
 * SPDX-FileCopyrightText: Copyright (c) 2026 NVIDIA CORPORATION & AFFILIATES. All rights reserved.
 * SPDX-License-Identifier: Apache-2.0
 *
 * Original code modified by Epic Games, Inc.
 */

// Epic modifications to the vendored NVIDIA motion correction port:
// - Guarded every parent chain lookup so an INDEX_NONE parent can no longer index JointParents, DefaultPose or
//   the correction mask map, and gave the double ankle phase 2 loop the same hip guard as phase 1.
// - Phase 2 now looks its saved ankle and toe targets up instead of using TMap::operator[] on an absent key.
// - A degenerate forward and up pair now keeps the existing bone rotation instead of snapping it to identity.
// - TargetReachFalloff early outs instead of relying on check(), and no longer divides by a zero reach.
// - Per clip difference matrices and per call rotation correction buffers are built once and reused.
// - Deleted a dead hierarchy walk that only existed for removed logging.
// - Cached the debug interval environment variable read, added the direct Eigen include, and applied the
//   naming, explicit capture, INDEX_NONE and literal type standards.

#include "Utility.h"
#include "TrajectoryCorrector.h"
#include "InverseKinematics.h"
#include "MotionMath.h"
#include "KimodoModule.h"
#include "HAL/PlatformMisc.h"

#include <Eigen/Core>

namespace UE::Kimodo
{
	static constexpr float PosWeight = 0.001f;
	static constexpr float VelWeight = 1.0f;
	static constexpr float AccWeight = 10.0f;

	namespace
	{
		// A half-open [Start, End) frame range over which a joint is in contact.
		struct FContactInterval
		{
			int32 Start = 0;
			int32 End = 0;
		};

		// Buffers reused by CorrectRotationsForBone so the per joint calls do not allocate.
		struct FRotationCorrectionScratch
		{
			void Initialize(int32 NumFrames)
			{
				if (ForwardUp.Num() == 6 * NumFrames)
				{
					return;
				}

				ForwardUp.SetNumUninitialized(6 * NumFrames);
				TargetForwardUp.SetNumUninitialized(6 * NumFrames);
				Channel.resize(NumFrames, 1);
				Observations.resize(NumFrames, 1);
				FixedChannel.resize(NumFrames, 1);
				Observations.setZero();
			}

			TArray<float> ForwardUp;
			TArray<float> TargetForwardUp;
			Eigen::MatrixXd Channel;
			Eigen::MatrixXd Observations;
			Eigen::MatrixXd FixedChannel;
		};

		// Enable with: MOTIONCORRECTION_DEBUG_INTERVALS=1
		// Default: off (no Interval printing).
		bool DebugPrintIntervalsEnabled()
		{
			// Treat "0" or empty as false; any other non-empty value enables.
			const FString Value = FPlatformMisc::GetEnvironmentVariable(TEXT("MOTIONCORRECTION_DEBUG_INTERVALS"));
			return !Value.IsEmpty() && Value != TEXT("0");
		}

		void FilterContactIntervals(TArray<FContactInterval>& ContactIntervals, const TArray<float>& Mask, bool bOneBoneContact = false)
		{
			// Contact correction cannot avoid popping when the interval is constrained at both ends.
			ContactIntervals.RemoveAll([&Mask, bOneBoneContact](const FContactInterval& Interval)
			{
				const bool bStartConstrained = Interval.Start != 0 && Mask[Interval.Start - 1] > 0.0f;
				const bool bEndConstrained = Interval.End != Mask.Num() && Mask[Interval.End] > 0.0f;
				return bOneBoneContact ? bStartConstrained || bEndConstrained : bStartConstrained && bEndConstrained;
			});
		}

		TArray<FContactInterval> ComputeContactIntervals(const TArray<float>& Contacts, const TArray<float>& Mask, float ContactThreshold)
		{
			TArray<FContactInterval> ContactIntervals;
			ContactIntervals.Reserve((Mask.Num() + 1) / 2);
			int32 Start = INDEX_NONE;
			for (int32 Frame = 0; Frame < Mask.Num(); ++Frame)
			{
				const bool bIsContact = (Mask[Frame] > 0.0f ? 0.0f : Contacts[Frame]) > ContactThreshold;
				if (bIsContact && Start == INDEX_NONE)
				{
					Start = Frame;
				}
				else if (!bIsContact && Start != INDEX_NONE)
				{
					ContactIntervals.Add(FContactInterval{Start, Frame});
					Start = INDEX_NONE;
				}
			}

			// Close the final interval if needed:
			if (Start != INDEX_NONE)
			{
				ContactIntervals.Add(FContactInterval{Start, Mask.Num()});
			}
			return ContactIntervals;
		}

		void FindContactPoints(TArray<FVector3f>& Points,
		                       TArray<int32>& InContact,
		                       const TArray<int32>& JointParents,
		                       int32 JointIndex,
		                       const TArray<TArray<FTransform3f>>& Poses,
		                       const TArray<FContactInterval>& ContactIntervals,
		                       const TArray<float>& Mask,
		                       int32 FrameCount,
		                       float MinHeight)
		{
			// Use a constrained boundary as the contact target, or the midpoint when neither boundary is constrained.
			InContact.Init(0, FrameCount);
			Points.SetNum(FrameCount);
			// The environment is not expected to change while the editor runs, so only read it once.
			static const bool bPrintIntervals = DebugPrintIntervalsEnabled();
			for (int32 IntervalIndex = 0; IntervalIndex < ContactIntervals.Num(); ++IntervalIndex)
			{
				const FContactInterval& Interval = ContactIntervals[IntervalIndex];
				int32 TargetFrame = INDEX_NONE;
				const bool bStartConstrained = (Interval.Start != 0 && Mask[Interval.Start - 1] > 0.0f);
				const bool bEndConstrained = (Interval.End != Mask.Num() && Mask[Interval.End] > 0.0f);

				// Debug output (opt-in via env var)
				if (bPrintIntervals)
				{
					UE_LOGF(LogKimodo, Display, "Interval %d: start=%d, end=%d, startConstrained=%d, endConstrained=%d",
						IntervalIndex, Interval.Start, Interval.End, bStartConstrained, bEndConstrained);
				}

				if (bStartConstrained)
				{
					// Use the preceding constrained frame as the contact target.
					TargetFrame = Interval.Start - 1;
				}
				else if (bEndConstrained)
				{
					// If the interval ends on a constraint, use the constrained frame
					// as a target:
					TargetFrame = Interval.End;
				}
				else
				{
					// Otherwise use the midpoint of the interval:
					TargetFrame = (Interval.Start + Interval.End) / 2;
				}

				// get the target point:
				const FVector3f Target = Animation::JointLocalToGlobal(JointParents, JointIndex, Poses[TargetFrame]).GetTranslation();
				for (int32 Frame = Interval.Start; Frame < Interval.End; ++Frame)
				{
					InContact[Frame] = 1;
					Points[Frame] = Target;
					if (!bStartConstrained && !bEndConstrained)
					{
						const FVector3f FramePosition = Animation::JointLocalToGlobal(JointParents, JointIndex, Poses[Frame]).GetTranslation();
						Points[Frame].Y = FMath::Max(FramePosition.Y, MinHeight);
					}
				}
			}
		}

		// Gaussian falloff that fades the IK correction out as the target leaves the chain's reach. Returns 0,
		// meaning no correction, when the chain is too short or has no reach to measure the target against.
		float TargetReachFalloff(const TArray<int32>& JointParents,
		                         const TArray<FTransform3f>& DefaultPose,
		                         int32 JointIndex,
		                         Animation::EIKType IkType,
		                         const FVector3f& Target,
		                         const TArray<FTransform3f>& LocalPose,
		                         const FTransform3f& RootTx = FTransform3f::Identity)
		{
			float MaxReach = DefaultPose[JointIndex].GetTranslation().Size();
			if (IkType == Animation::EIKType::TwoBone)
			{
				JointIndex = JointParents[JointIndex];
				if (JointIndex < 0)
				{
					return 0.0f;
				}
				MaxReach += DefaultPose[JointIndex].GetTranslation().Size();
			}

			// Get base joint world Tx
			JointIndex = JointParents[JointIndex];
			if (JointIndex < 0 || MaxReach <= UE_SMALL_NUMBER)
			{
				return 0.0f;
			}
			const FTransform3f WorldTx = Animation::JointLocalToGlobal(JointParents, JointIndex, LocalPose, RootTx);

			const float TargetDist = FVector3f::Dist(Target, WorldTx.GetTranslation());
			float Falloff = FMath::Max(TargetDist / MaxReach - 0.99f, 0.0f) / 0.01f;
			Falloff = Falloff * Falloff;
			return FMath::Exp(-2.0f * Falloff * Falloff);
		}

		void CorrectHipsY(TArray<TArray<FTransform3f>>& Poses,
		                  const TArray<TArray<FTransform3f>>& TargetPoses,
		                  const TArray<float>& FullBodyMask)
		{
			// Correct the y coordinates of the root.
			const int32 NumFrames = Poses.Num();
			Eigen::MatrixXd Trajectory(NumFrames, 1);
			Eigen::MatrixXd Observations(NumFrames, 1);
			Eigen::MatrixXd FixedTrajectory(NumFrames, 1);

			// Fill in the initial trajectory and the values we want to hit when we warp it (Observations):
			Eigen::VectorXd YCorrectMargins(NumFrames);
			for (int32 Frame = 0; Frame < NumFrames; ++Frame)
			{
				YCorrectMargins[Frame] = FullBodyMask[Frame] > 0.0f ? 0.0 : -1.0;
				Trajectory(Frame, 0) = Poses[Frame][0].GetTranslation().Y;
				Observations(Frame, 0) = TargetPoses[Frame][0].GetTranslation().Y;
			}

			const FTrajectoryCorrector YCorrector(YCorrectMargins, PosWeight * 10.0f, VelWeight, AccWeight * 0.1f);
			YCorrector.Interpolate(FixedTrajectory, Observations, Trajectory);

			// fill channel again:
			for (int32 Frame = 0; Frame < NumFrames; ++Frame)
			{
				FVector3f Translation = Poses[Frame][0].GetTranslation();
				Translation.Y = float(FixedTrajectory(Frame, 0));
				Poses[Frame][0].SetTranslation(Translation);
			}
		}

		void SmoothChannels(Eigen::MatrixXd& Channels, const TArray<float>& Mask)
		{
			for (int32 Frame = 0; Frame < Mask.Num(); ++Frame)
			{
				const int32 PreviousFrame = Frame == 0 ? 0 : Frame - 1;
				const int32 NextFrame = FMath::Min(Frame + 1, Mask.Num() - 1);
				if (Frame > 0 && Mask[Frame] > 0.0f && Mask[PreviousFrame] == 0.0f)
				{
					// if the previous frame is unconstrained and the current frame is constrained,
					// replace the current frame with the average of its neighbors:
					for (int32 ChannelIndex = 0; ChannelIndex < Channels.cols(); ++ChannelIndex)
					{
						Channels(Frame, ChannelIndex) = 0.5 * (Channels(PreviousFrame, ChannelIndex) + Channels(NextFrame, ChannelIndex));
					}
				}
				if (Mask[Frame] > 0.0f && Mask[NextFrame] == 0.0f)
				{
					// if the next frame is unconstrained and the current frame is constrained,
					// replace the current frame with the average of its neighbors:
					for (int32 ChannelIndex = 0; ChannelIndex < Channels.cols(); ++ChannelIndex)
					{
						Channels(Frame, ChannelIndex) = 0.5 * (Channels(PreviousFrame, ChannelIndex) + Channels(NextFrame, ChannelIndex));
					}
				}
			}
		}

		void CorrectHipsXZ(TArray<TArray<FTransform3f>>& Poses,
		                   const TArray<TArray<FTransform3f>>& TargetPoses,
		                   const TArray<float>& FullBodyMask,
		                   const TArray<float>& RootMask,
		                   const TArray<Animation::FContactInfo>& EndEffectorPins,
		                   const Eigen::VectorXd& VelocityWeights,
		                   float RootMargin)
		{
			const int32 NumFrames = Poses.Num();
			Eigen::VectorXd Margins(NumFrames);
			for (int32 Frame = 0; Frame < NumFrames; ++Frame)
			{
				Margins[Frame] = FullBodyMask[Frame] > 0.0f ? 0.0 : -1.0;
			}

			TArray<float> RootCombinedMask;
			RootCombinedMask.Init(0.0f, NumFrames);
			for (int32 Frame = 0; Frame < NumFrames; ++Frame)
			{
				RootCombinedMask[Frame] = (FullBodyMask[Frame] > 0.0f || RootMask[Frame] > 0.0f) ? 1.0f : 0.0f;
				if (RootMask[Frame] > 0.0f && Margins[Frame] != 0.0)
				{
					Margins[Frame] = RootMargin;
				}
				for (const Animation::FContactInfo& Pin : EndEffectorPins)
				{
					if (Pin.ContactMask[Frame] > 0.0f && Margins[Frame] != 0.0)
					{
						Margins[Frame] = RootMargin;
					}
				}
			}
			const FTrajectoryCorrector XzCorrector(Margins, PosWeight, VelWeight, AccWeight, VelocityWeights);

			// Enforce pose constraints on root xz trajectory:
			Eigen::MatrixXd Trajectory(NumFrames, 2);
			Eigen::MatrixXd Observations(NumFrames, 2);
			Eigen::MatrixXd FixedTrajectory(NumFrames, 2);

			Observations.setZero();
			for (int32 Frame = 0; Frame < NumFrames; ++Frame)
			{
				const FVector3f Translation = Poses[Frame][0].GetTranslation();
				Trajectory(Frame, 0) = Translation.X;
				Trajectory(Frame, 1) = Translation.Z;

				const FVector3f TargetTranslation = TargetPoses[Frame][0].GetTranslation();
				Observations(Frame, 0) = TargetTranslation.X;
				Observations(Frame, 1) = TargetTranslation.Z;
			}

			SmoothChannels(Trajectory, RootCombinedMask);

			XzCorrector.Interpolate(FixedTrajectory, Observations, Trajectory);

			// fill channels again:
			for (int32 Frame = 0; Frame < NumFrames; ++Frame)
			{
				FVector3f Translation = Poses[Frame][0].GetTranslation();
				Translation.X = float(FixedTrajectory(Frame, 0));
				Translation.Z = float(FixedTrajectory(Frame, 1));
				Poses[Frame][0].SetTranslation(Translation);
			}
		}

		void CorrectRotationsForBone(TArray<TArray<FTransform3f>>& Poses,
		                             const TArray<TArray<FTransform3f>>& TargetPoses,
		                             const TArray<float>& Mask,
		                             const FTrajectoryCorrector& Corrector,
		                             int32 BoneIndex,
		                             bool bPerformChannelSmoothing,
		                             FRotationCorrectionScratch& Scratch)
		{
			const int32 NumFrames = Poses.Num();
			Scratch.Initialize(NumFrames);

			// Forward/up vectors avoid quaternion sign flips when interpolating through 180 degrees.

			// convert time series to 6d forward/up:
			TArray<float>& ForwardUp = Scratch.ForwardUp;
			TArray<float>& TargetForwardUp = Scratch.TargetForwardUp;
			for (int32 Frame = 0; Frame < NumFrames; ++Frame)
			{
				FQuat4f Rotation = Poses[Frame][BoneIndex].GetRotation();
				FVector3f Forward = Rotation.GetAxisZ();
				FVector3f Up = Rotation.GetAxisY();
				ForwardUp[NumFrames * 0 + Frame] = Forward.X;
				ForwardUp[NumFrames * 1 + Frame] = Forward.Y;
				ForwardUp[NumFrames * 2 + Frame] = Forward.Z;
				ForwardUp[NumFrames * 3 + Frame] = Up.X;
				ForwardUp[NumFrames * 4 + Frame] = Up.Y;
				ForwardUp[NumFrames * 5 + Frame] = Up.Z;

				Rotation = TargetPoses[Frame][BoneIndex].GetRotation();
				Forward = Rotation.GetAxisZ();
				Up = Rotation.GetAxisY();
				TargetForwardUp[NumFrames * 0 + Frame] = Forward.X;
				TargetForwardUp[NumFrames * 1 + Frame] = Forward.Y;
				TargetForwardUp[NumFrames * 2 + Frame] = Forward.Z;
				TargetForwardUp[NumFrames * 3 + Frame] = Up.X;
				TargetForwardUp[NumFrames * 4 + Frame] = Up.Y;
				TargetForwardUp[NumFrames * 5 + Frame] = Up.Z;
			}

			// correct trajectories:
			for (int32 Dim = 0; Dim < 6; ++Dim)
			{
				for (int32 Frame = 0; Frame < NumFrames; ++Frame)
				{
					Scratch.Channel(Frame, 0) = ForwardUp[NumFrames * Dim + Frame];
					Scratch.Observations(Frame, 0) = Mask[Frame] * TargetForwardUp[NumFrames * Dim + Frame];
				}

				if (bPerformChannelSmoothing)
				{
					SmoothChannels(Scratch.Channel, Mask);
				}

				Corrector.Interpolate(Scratch.FixedChannel, Scratch.Observations, Scratch.Channel);

				// fill channel again:
				for (int32 Frame = 0; Frame < NumFrames; ++Frame)
				{
					ForwardUp[NumFrames * Dim + Frame] = float(Scratch.FixedChannel(Frame, 0));
				}
			}

			for (int32 Frame = 0; Frame < NumFrames; ++Frame)
			{
				const FVector3f Forward =
					FVector3f(ForwardUp[NumFrames * 0 + Frame], ForwardUp[NumFrames * 1 + Frame], ForwardUp[NumFrames * 2 + Frame]).GetSafeNormal();
				const FVector3f Up =
					FVector3f(ForwardUp[NumFrames * 3 + Frame], ForwardUp[NumFrames * 4 + Frame], ForwardUp[NumFrames * 5 + Frame]).GetSafeNormal();

				// The six channels are smoothed independently, so they can end up parallel. Keep the existing
				// rotation in that case rather than letting a zero basis row snap the bone to identity.
				FQuat4f CorrectedRotation;
				if (KimodoMath::LookRotation(CorrectedRotation, Forward, Up))
				{
					Poses[Frame][BoneIndex].SetRotation(CorrectedRotation);
				}
			}
		}

		void CorrectJointRotations(TArray<TArray<FTransform3f>>& Poses,
		                           const TArray<TArray<FTransform3f>>& TargetPoses,
		                           const TArray<float>& FullBodyMask,
		                           const Eigen::VectorXd& VelocityWeights)
		{
			const int32 NumFrames = Poses.Num();

			// Create a trajectory corrector for fixing the full body FullBodyMask positions:
			Eigen::VectorXd Margins(NumFrames);
			for (int32 Frame = 0; Frame < NumFrames; ++Frame)
			{
				Margins[Frame] = FullBodyMask[Frame] > 0.0f ? 0.0 : -1.0;
			}
			const FTrajectoryCorrector Corrector(Margins, PosWeight * 10.0f, VelWeight, AccWeight, VelocityWeights);

			FRotationCorrectionScratch Scratch;
			Scratch.Initialize(NumFrames);
			for (int32 BoneIndex = 0; BoneIndex < Poses[0].Num(); ++BoneIndex)
			{
				CorrectRotationsForBone(Poses, TargetPoses, FullBodyMask, Corrector, BoneIndex, true, Scratch);
			}
		}

		void DoEffectorIK(TArray<TArray<FTransform3f>>& Poses,
		                  const TArray<TArray<FTransform3f>>& TargetPoses,
		                  const TArray<float>& FullBodyMask,
		                  const TArray<Animation::FContactInfo>& EndEffectorPins,
		                  const TArray<int32>& JointParents)
		{
			if (EndEffectorPins.IsEmpty())
			{
				return;
			}

			const int32 NumFrames = Poses.Num();
			TMap<int32, TArray<float>> JointCorrectionMasks;
			TArray<TArray<FTransform3f>> IkFixedPoses = Poses;

			// Seeded with the full body constraint mask because we want to constrain that anyway.
			auto AddCorrectionMask = [&JointCorrectionMasks, &FullBodyMask](int32 MaskJointIndex)
				{
					TArray<float>& CorrectionMask = JointCorrectionMasks.FindOrAdd(MaskJointIndex);
					if (CorrectionMask.IsEmpty())
					{
						CorrectionMask = FullBodyMask;
					}
				};

			for (const Animation::FContactInfo& Pin : EndEffectorPins)
			{
				const int32 JointIndex = Pin.JointIndex;
				if (!JointParents.IsValidIndex(JointIndex))
				{
					continue;
				}

				const int32 ParentIndex = JointParents[JointIndex];
				if (ParentIndex < 0)
				{
					continue;
				}
				const int32 GrandParentIndex = JointParents[ParentIndex];
				const bool bTwoBone = Pin.ContactType == Animation::EIKType::TwoBone;
				if (bTwoBone && GrandParentIndex < 0)
				{
					continue;
				}

				AddCorrectionMask(JointIndex);
				AddCorrectionMask(ParentIndex);
				if (bTwoBone)
				{
					AddCorrectionMask(GrandParentIndex);
				}

				for (int32 FixFrame = 0; FixFrame < FullBodyMask.Num(); ++FixFrame)
				{
					if (Pin.ContactMask[FixFrame] <= 0.0f)
					{
						continue;
					}

					const FTransform3f TargetGlobalTransform = Animation::JointLocalToGlobal(JointParents, JointIndex, TargetPoses[FixFrame]);

					// flag the parent joint as fixed in its correction mask:
					JointCorrectionMasks[ParentIndex][FixFrame] = 1.0f;
					switch (Pin.ContactType)
					{
					case Animation::EIKType::OneBone:
						{
							IK::OneBoneIK(IkFixedPoses[FixFrame], FTransform3f::Identity, JointIndex, 1.0f,
								TargetGlobalTransform.GetTranslation(), JointParents);
							break;
						}
					case Animation::EIKType::TwoBone:
						{
							// flag the parent parent joint as fixed in its correction mask:
							JointCorrectionMasks[GrandParentIndex][FixFrame] = 1.0f;
							IK::TwoBoneIK(
								IkFixedPoses[FixFrame], FTransform3f::Identity, JointIndex, 1.0f, TargetGlobalTransform.GetTranslation(),
								JointParents, Pin.HintOffset
							);
							break;
						}
					}

					// now we need to fix things so the global rotation of the joint
					// matches the input:
					JointCorrectionMasks[JointIndex][FixFrame] = 1.0f;
					const FTransform3f ParentGlobalTransform = Animation::JointLocalToGlobal(JointParents, ParentIndex, IkFixedPoses[FixFrame]);
					// Original applies "target * parentConjugate"; FQuat4f reverses the operands
					// and the conjugate of a unit rotation is its inverse.
					IkFixedPoses[FixFrame][JointIndex].SetRotation(
						ParentGlobalTransform.GetRotation().Inverse() * TargetGlobalTransform.GetRotation());
				}
			}

			// Smooth modified joints between effector pins to prevent popping. Only the margins differ per
			// joint, so the difference matrices and the channel buffers are built once for the whole clip.
			FDiffMatrixCache DiffMatrices;
			DiffMatrices.Initialize(uint32(NumFrames));
			FRotationCorrectionScratch Scratch;
			Scratch.Initialize(NumFrames);

			Eigen::VectorXd Margins(NumFrames);
			for (TPair<int32, TArray<float>>& Pair : JointCorrectionMasks)
			{
				for (int32 Frame = 0; Frame < NumFrames; ++Frame)
				{
					Margins[Frame] = Pair.Value[Frame] > 0.0f ? 0.0 : -1.0;
				}
				const FTrajectoryCorrector Corrector(Margins, PosWeight * 10.0f, VelWeight, AccWeight, DiffMatrices);

				CorrectRotationsForBone(Poses, IkFixedPoses, Pair.Value, Corrector, Pair.Key, false, Scratch);
			}
		}

		void DoContactIK(TArray<TArray<FTransform3f>>& Poses,
		                 const TArray<float>& FullBodyMask,
		                 const TArray<Animation::FContactInfo>& Contacts,
		                 const TArray<Animation::FContactInfo>& EndEffectorPins,
		                 const TArray<int32>& JointParents,
		                 const TArray<FTransform3f>& DefaultPose,
		                 float ContactThreshold,
		                 bool bHasDoubleAnkleJoints)
		{
			if (Contacts.IsEmpty())
			{
				return;
			}

			const int32 NumFrames = Poses.Num();
			Eigen::VectorXd Margins = Eigen::VectorXd::Zero(NumFrames);

			TMap<int32, TArray<float>> JointCorrectionMasks;
			TArray<TArray<FTransform3f>> IkFixedPoses = Poses;

			// Only the margins differ between the per joint correctors below, so these are built once.
			FDiffMatrixCache DiffMatrices;
			DiffMatrices.Initialize(uint32(NumFrames));
			FRotationCorrectionScratch Scratch;
			Scratch.Initialize(NumFrames);

			// Save original poses before any modifications (for double ankle correction later)
			const TArray<TArray<FTransform3f>> OriginalPoses = bHasDoubleAnkleJoints ? Poses : TArray<TArray<FTransform3f>>();

			// Track which frames were corrected for each 2-bone contact (for double ankle correction later)
			TMap<int32, TArray<bool>> TwoBoneContactFrames;

			auto AddEndEffectorMask = [&EndEffectorPins](int32 MaskJointIndex, int32 MaskParentIndex, TArray<float>& JointMask)
				{
					const Animation::FContactInfo* Pin = EndEffectorPins.FindByPredicate(
						[MaskJointIndex](const Animation::FContactInfo& Candidate)
							{
								return MaskJointIndex == Candidate.JointIndex;
							}
					);
					if (Pin == nullptr)
					{
						// We could be correcting the toe joint, in which case we need to use
						// the parent joint instead:
						Pin = EndEffectorPins.FindByPredicate(
							[MaskParentIndex](const Animation::FContactInfo& Candidate)
								{
									return MaskParentIndex == Candidate.JointIndex;
								}
						);
					}
					if (Pin != nullptr)
					{
						const TArray<float>& PinMask = Pin->ContactMask;
						for (int32 Frame = 0; Frame < PinMask.Num(); ++Frame)
						{
							if (PinMask[Frame] > 0.0f)
							{
								JointMask[Frame] = 1.0f;
							}
						}
					}
				};

			auto AddCorrectionMask = [&JointCorrectionMasks](int32 MaskJointIndex, const TArray<float>& SeedMask)
				{
					TArray<float>& CorrectionMask = JointCorrectionMasks.FindOrAdd(MaskJointIndex);
					if (CorrectionMask.IsEmpty())
					{
						CorrectionMask = SeedMask;
					}
				};

			auto SmoothCorrectedJoints = [&JointCorrectionMasks, &Margins, &Poses, &IkFixedPoses, &DiffMatrices, &Scratch, NumFrames]()
				{
					for (TPair<int32, TArray<float>>& Pair : JointCorrectionMasks)
					{
						for (int32 Frame = 0; Frame < NumFrames; ++Frame)
						{
							Margins[Frame] = Pair.Value[Frame] > 0.0f ? 0.0 : -1.0;
						}
						const FTrajectoryCorrector Corrector(Margins, PosWeight * 10.0f, VelWeight, AccWeight, DiffMatrices);
						CorrectRotationsForBone(Poses, IkFixedPoses, Pair.Value, Corrector, Pair.Key, false, Scratch);
					}
				};

			// Process two bone contacts first:
			for (const Animation::FContactInfo& Contact : Contacts)
			{
				if (Contact.ContactType != Animation::EIKType::TwoBone)
				{
					continue;
				}
				const int32 JointIndex = Contact.JointIndex;
				if (!JointParents.IsValidIndex(JointIndex))
				{
					continue;
				}
				const int32 ParentIndex = JointParents[JointIndex];
				if (ParentIndex < 0)
				{
					continue;
				}
				const int32 GrandParentIndex = JointParents[ParentIndex];
				if (GrandParentIndex < 0)
				{
					continue;
				}

				TArray<float> JointMask = FullBodyMask;
				AddEndEffectorMask(JointIndex, ParentIndex, JointMask);

				// We'll actually be modifying 3 joints here:
				// * The two joints immediately up in the hierarchy because of the 2 bone IK
				// * The joint itself because we restore its original global rotation
				AddCorrectionMask(ParentIndex, JointMask);
				AddCorrectionMask(GrandParentIndex, JointMask);
				AddCorrectionMask(JointIndex, JointMask);

				// Compute the intervals in which the joint is in contact with the floor:
				TArray<FContactInterval> ContactIntervals = ComputeContactIntervals(Contact.ContactMask, JointMask, ContactThreshold);
				FilterContactIntervals(ContactIntervals, JointMask);

				TArray<FVector3f> ContactPoints;
				TArray<int32> InContact;
				FindContactPoints(ContactPoints, InContact, JointParents, JointIndex, Poses, ContactIntervals, JointMask,
					Contact.ContactMask.Num(), Contact.MinHeight);

				for (int32 FixFrame = 0; FixFrame < FullBodyMask.Num(); ++FixFrame)
				{
					if (InContact[FixFrame] == 0)
					{
						continue;
					}

					const FVector3f Target = ContactPoints[FixFrame];
					JointCorrectionMasks[ParentIndex][FixFrame] = 1.0f;
					JointCorrectionMasks[GrandParentIndex][FixFrame] = 1.0f;
					JointCorrectionMasks[JointIndex][FixFrame] = 1.0f;

					// Track this frame for double ankle correction later
					if (bHasDoubleAnkleJoints)
					{
						TArray<bool>& ContactFrames = TwoBoneContactFrames.FindOrAdd(JointIndex);
						if (ContactFrames.IsEmpty())
						{
							ContactFrames.Init(false, FullBodyMask.Num());
						}
						ContactFrames[FixFrame] = true;
					}

					// save the original global rotation of the joint:
					const FQuat4f JointGlobalRotation =
						Animation::JointLocalToGlobal(JointParents, JointIndex, IkFixedPoses[FixFrame]).GetRotation();

					const float ReachWeight =
						TargetReachFalloff(JointParents, DefaultPose, JointIndex, Contact.ContactType, Target, IkFixedPoses[FixFrame]);

					// apply the 2 bone IK:
					const FQuat4f OrigParentRotation = IkFixedPoses[FixFrame][ParentIndex].GetRotation();
					const FQuat4f OrigGrandParentRotation = IkFixedPoses[FixFrame][GrandParentIndex].GetRotation();
					IK::TwoBoneIK(IkFixedPoses[FixFrame], FTransform3f::Identity, JointIndex, 1.0f, Target, JointParents, Contact.HintOffset);
					IkFixedPoses[FixFrame][ParentIndex].SetRotation(
						FQuat4f::Slerp(OrigParentRotation, IkFixedPoses[FixFrame][ParentIndex].GetRotation(), ReachWeight));
					IkFixedPoses[FixFrame][GrandParentIndex].SetRotation(
						FQuat4f::Slerp(OrigGrandParentRotation, IkFixedPoses[FixFrame][GrandParentIndex].GetRotation(), ReachWeight)
					);

					// restore previous global rotation of this joint:
					const FQuat4f ParentGlobalRotation =
						Animation::JointLocalToGlobal(JointParents, ParentIndex, IkFixedPoses[FixFrame]).GetRotation();

					JointCorrectionMasks[JointIndex][FixFrame] = 1.0f;
					// Original applies "jointGlobal * parentConjugate"; FQuat4f reverses the
					// operands and a unit rotation's conjugate is its inverse.
					IkFixedPoses[FixFrame][JointIndex].SetRotation(ParentGlobalRotation.Inverse() * JointGlobalRotation);
				}
			}

			SmoothCorrectedJoints();
			JointCorrectionMasks.Reset();

			// Then process one bone contacts:
			for (const Animation::FContactInfo& Contact : Contacts)
			{
				if (Contact.ContactType != Animation::EIKType::OneBone)
				{
					continue;
				}
				const int32 JointIndex = Contact.JointIndex;
				if (!JointParents.IsValidIndex(JointIndex))
				{
					continue;
				}
				const int32 ParentIndex = JointParents[JointIndex];
				if (ParentIndex < 0)
				{
					continue;
				}

				// We can't touch frames that have been constrained with full body constraints
				// or the end effector constraints for this joint, so let's combine FullBodyMask
				// with the end effector mask for this joint if it exists so we can use that
				// information later:
				TArray<float> JointMask = FullBodyMask;
				AddEndEffectorMask(JointIndex, ParentIndex, JointMask);

				// Add a trajectory correction mask for the parent joint:
				AddCorrectionMask(ParentIndex, JointMask);

				// Compute the intervals in which the joint is in contact with the floor:
				TArray<FContactInterval> ContactIntervals = ComputeContactIntervals(Contact.ContactMask, JointMask, ContactThreshold);
				FilterContactIntervals(ContactIntervals, JointMask, true);
				for (const FContactInterval& Interval : ContactIntervals)
				{
					for (int32 FixFrame = Interval.Start; FixFrame < Interval.End; ++FixFrame)
					{
						// All we're going to do here is stick the joint to the floor -
						// we're going to allow it to slide from side to side.

						// Find a target position that lies on the floor by iteratively
						// projecting the joint to the floor (pure laziness really, this could
						// be done analytically):
						const FVector3f ParentPos =
							Animation::JointLocalToGlobal(JointParents, ParentIndex, IkFixedPoses[FixFrame]).GetTranslation();
						FVector3f Target = Animation::JointLocalToGlobal(JointParents, JointIndex, IkFixedPoses[FixFrame]).GetTranslation();
						const float JointLength = (Target - ParentPos).Size();
						for (int32 Iteration = 0; Iteration < 10; ++Iteration)
						{
							Target.Y = Contact.MinHeight;
							const FVector3f Direction = (Target - ParentPos).GetSafeNormal();
							Target = ParentPos + Direction * JointLength;
						}

						IK::OneBoneIK(IkFixedPoses[FixFrame], FTransform3f::Identity, JointIndex, 1.0f, Target, JointParents);
						JointCorrectionMasks[ParentIndex][FixFrame] = 1.0f;
					}
				}
			}

			// Fixing the contacts with IK will introduce popping into the animation,
			// so let's apply the interpolator to all the joints we modified so as to
			// line the trajectory up properly again:
			SmoothCorrectedJoints();

			if (!bHasDoubleAnkleJoints)
			{
				return;
			}

			// Maps to save target positions BEFORE 2-bone IK modifies them
			TMap<int32, TMap<int32, FVector3f>> SavedFirstAnkleTargets; // [FirstAnkleIndex][frame] -> position
			TMap<int32, TMap<int32, FVector3f>> SavedToeTargets; // [FirstAnkleIndex][frame] -> position
			TMap<int32, int32> ContactToToeIndex; // FirstAnkleIndex -> toe index

			// Find toe joints for each leg
			for (const Animation::FContactInfo& ToeContact : Contacts)
			{
				if (ToeContact.ContactType == Animation::EIKType::OneBone && JointParents.IsValidIndex(ToeContact.JointIndex))
				{
					// The parent of the toe is the 1st ankle
					const int32 ParentIndex = JointParents[ToeContact.JointIndex];
					if (ParentIndex >= 0)
					{
						ContactToToeIndex.Add(ParentIndex, ToeContact.JointIndex);
					}
				}
			}

			// For each 2-bone contact, correct the parent (2nd ankle) joint
			for (const Animation::FContactInfo& Contact : Contacts)
			{
				if (Contact.ContactType != Animation::EIKType::TwoBone)
				{
					continue;
				}

				const int32 FirstAnkleIndex = Contact.JointIndex;
				if (!JointParents.IsValidIndex(FirstAnkleIndex))
				{
					continue;
				}
				const int32 SecondAnkleIndex = JointParents[FirstAnkleIndex];
				if (SecondAnkleIndex < 0)
				{
					continue;
				}
				const int32 KneeIndex = JointParents[SecondAnkleIndex];
				if (KneeIndex < 0)
				{
					continue;
				}
				const int32 HipIndex = JointParents[KneeIndex];
				if (HipIndex < 0)
				{
					continue;
				}

				// Get saved contact frames for this ankle
				const TArray<bool>* ContactFramesPtr = TwoBoneContactFrames.Find(FirstAnkleIndex);
				if (ContactFramesPtr == nullptr)
				{
					continue;
				}
				const TArray<bool>& ContactFrames = *ContactFramesPtr;

				// Add correction mask for knee and hip
				TArray<float> JointMask = FullBodyMask;
				AddEndEffectorMask(FirstAnkleIndex, SecondAnkleIndex, JointMask);

				AddCorrectionMask(KneeIndex, JointMask);
				AddCorrectionMask(HipIndex, JointMask);

				const int32* ToeIndexPtr = ContactToToeIndex.Find(FirstAnkleIndex);

				for (int32 FixFrame = 0; FixFrame < FullBodyMask.Num(); ++FixFrame)
				{
					// Only correct frames where the 1st ankle was corrected
					if (!ContactFrames[FixFrame])
					{
						continue;
					}

					// Save the target positions before the 2 bone IK below moves them.
					SavedFirstAnkleTargets.FindOrAdd(FirstAnkleIndex)
					                      .Add(FixFrame,
						                      Animation::JointLocalToGlobal(JointParents, FirstAnkleIndex,
							                      IkFixedPoses[FixFrame]).GetTranslation());

					if (ToeIndexPtr != nullptr)
					{
						SavedToeTargets.FindOrAdd(FirstAnkleIndex)
						               .Add(
							               FixFrame,
							               Animation::JointLocalToGlobal(JointParents, *ToeIndexPtr, IkFixedPoses[FixFrame]).GetTranslation()
						               );
					}

					// Get original global transforms (before any IK corrections)
					const FTransform3f OriginalFirstAnkleGlobal =
						Animation::JointLocalToGlobal(JointParents, FirstAnkleIndex, OriginalPoses[FixFrame]);
					const FTransform3f OriginalSecondAnkleGlobal =
						Animation::JointLocalToGlobal(JointParents, SecondAnkleIndex, OriginalPoses[FixFrame]);

					// Compute delta from 1st ankle to 2nd ankle in original animation
					const FTransform3f DeltaFirstToSecond = KimodoMath::Delta(OriginalFirstAnkleGlobal, OriginalSecondAnkleGlobal);

					// Get corrected 1st ankle global transform
					const FTransform3f CorrectedFirstAnkleGlobal =
						Animation::JointLocalToGlobal(JointParents, FirstAnkleIndex, IkFixedPoses[FixFrame]);

					// Apply the original delta to the corrected 1st ankle to get target for 2nd ankle
					const FVector3f Target = (DeltaFirstToSecond * CorrectedFirstAnkleGlobal).GetTranslation();

					// Apply 2-bone IK: Hip -> Knee -> 2nd Ankle
					IK::TwoBoneIK(IkFixedPoses[FixFrame], FTransform3f::Identity, SecondAnkleIndex, 1.0f, Target, JointParents,
						Contact.HintOffset);

					JointCorrectionMasks[KneeIndex][FixFrame] = 1.0f;
					JointCorrectionMasks[HipIndex][FixFrame] = 1.0f;
				}
			}

			// Smooth the corrected joints
			SmoothCorrectedJoints();

			// Phase 2: one bone IKs to restore the 1st ankle and the toe.
			JointCorrectionMasks.Reset();

			for (const Animation::FContactInfo& Contact : Contacts)
			{
				if (Contact.ContactType != Animation::EIKType::TwoBone)
				{
					continue;
				}

				const int32 FirstAnkleIndex = Contact.JointIndex;
				if (!JointParents.IsValidIndex(FirstAnkleIndex))
				{
					continue;
				}
				const int32 SecondAnkleIndex = JointParents[FirstAnkleIndex];
				if (SecondAnkleIndex < 0)
				{
					continue;
				}
				// Phase 1 skipped legs with fewer than four joints above the ankle, so skip them here too or
				// the saved target lookups below have nothing to find.
				const int32 KneeIndex = JointParents[SecondAnkleIndex];
				if (KneeIndex < 0 || JointParents[KneeIndex] < 0)
				{
					continue;
				}

				const TArray<bool>* ContactFramesPtr = TwoBoneContactFrames.Find(FirstAnkleIndex);
				if (ContactFramesPtr == nullptr)
				{
					continue;
				}
				const TArray<bool>& ContactFrames = *ContactFramesPtr;

				const TMap<int32, FVector3f>* SavedAnkleTargets = SavedFirstAnkleTargets.Find(FirstAnkleIndex);
				if (SavedAnkleTargets == nullptr)
				{
					continue;
				}
				const TMap<int32, FVector3f>* SavedToeTargetsForLeg = SavedToeTargets.Find(FirstAnkleIndex);
				const int32* ToeIndexPtr = ContactToToeIndex.Find(FirstAnkleIndex);

				// Setup correction masks
				TArray<float> JointMask = FullBodyMask;
				AddEndEffectorMask(FirstAnkleIndex, SecondAnkleIndex, JointMask);

				AddCorrectionMask(SecondAnkleIndex, JointMask);
				AddCorrectionMask(FirstAnkleIndex, JointMask);

				for (int32 FixFrame = 0; FixFrame < FullBodyMask.Num(); ++FixFrame)
				{
					if (!ContactFrames[FixFrame])
					{
						continue;
					}

					const FVector3f* SavedAnkleTarget = SavedAnkleTargets->Find(FixFrame);
					if (SavedAnkleTarget == nullptr)
					{
						continue;
					}

					// 1-bone IK: Rotate 2nd ankle so 1st ankle reaches saved target
					IK::OneBoneIK(IkFixedPoses[FixFrame], FTransform3f::Identity, FirstAnkleIndex, 1.0f, *SavedAnkleTarget, JointParents);
					JointCorrectionMasks[SecondAnkleIndex][FixFrame] = 1.0f;

					// 1-bone IK: Rotate 1st ankle so toe reaches saved target
					if (ToeIndexPtr == nullptr || SavedToeTargetsForLeg == nullptr)
					{
						continue;
					}
					const FVector3f* SavedToeTarget = SavedToeTargetsForLeg->Find(FixFrame);
					if (SavedToeTarget == nullptr)
					{
						continue;
					}

					IK::OneBoneIK(IkFixedPoses[FixFrame], FTransform3f::Identity, *ToeIndexPtr, 1.0f, *SavedToeTarget, JointParents);
					JointCorrectionMasks[FirstAnkleIndex][FixFrame] = 1.0f;
				}
			}

			// Smooth 2nd ankle and 1st ankle
			SmoothCorrectedJoints();
		}
	} // namespace

	FTransform3f Animation::JointLocalToGlobal(const TArray<int32>& JointParents,
	                                           int32 Index,
	                                           const TArray<FTransform3f>& LocalPose,
	                                           const FTransform3f& RootTx)
	{
		FTransform3f WorldTx = FTransform3f::Identity;
		while (Index > INDEX_NONE)
		{
			WorldTx = WorldTx * LocalPose[Index];
			Index = JointParents[Index];
		}

		return WorldTx * RootTx;
	}

	void Animation::CorrectMotion(TArray<TArray<FTransform3f>>& Poses,
	                              const TArray<TArray<FTransform3f>>& TargetPoses,
	                              const TArray<float>& FullBodyMask,
	                              const TArray<float>& RootMask,
	                              const TArray<FContactInfo>& Contacts,
	                              const TArray<FContactInfo>& EndEffectorPins,
	                              const TArray<int32>& JointParents,
	                              const TArray<FTransform3f>& DefaultPose,
	                              float ContactThreshold,
	                              float RootMargin,
	                              bool bHasDoubleAnkleJoints)
	{
		// Calculate some weights so we can preserve velocities more strongly on frames where
		// the root velocity is low
		const int32 NumFrames = Poses.Num();
		Eigen::VectorXd VelocityWeights(NumFrames);
		for (int32 Frame = 1; Frame < NumFrames; ++Frame)
		{
			// work out xz velocity for this frame:
			const float DiffX = Poses[Frame][0].GetTranslation()[0] - Poses[Frame - 1][0].GetTranslation()[0];
			const float DiffZ = Poses[Frame][0].GetTranslation()[2] - Poses[Frame - 1][0].GetTranslation()[2];

			// find velocity magnitude, divided by a typical walking speed:
			float VelocityMagnitude = FMath::Sqrt(DiffX * DiffX + DiffZ * DiffZ) / 0.05f;

			// weight lower velocities higher so that the corrector doesn't make the character drift around
			// when it's supposed to stand still:
			VelocityMagnitude = FMath::Max(VelocityMagnitude, 1.0f / 1000.0f);
			VelocityWeights(Frame) = 1.0f / VelocityMagnitude;
		}
		// Difference matrix row 0 is weighted with entry 0, so it has to carry the first segment's weight.
		VelocityWeights[0] = VelocityWeights[1];

		// Match constrained root heights while preserving the reference motion between them.
		CorrectHipsY(Poses, TargetPoses, FullBodyMask);

		// Match full-body root targets and keep other constrained roots within RootMargin.
		CorrectHipsXZ(Poses, TargetPoses, FullBodyMask, RootMask, EndEffectorPins, VelocityWeights, RootMargin);

		// Correct joint rotations by warping the rotations so they match TargetPoses on frames
		// where FullBodyMask = 1:
		CorrectJointRotations(Poses, TargetPoses, FullBodyMask, VelocityWeights);

		// Apply IK for end effector pins
		DoEffectorIK(Poses, TargetPoses, FullBodyMask, EndEffectorPins, JointParents);

		// Apply IK to stabilize limbs on contacts
		DoContactIK(Poses, FullBodyMask, Contacts, EndEffectorPins, JointParents, DefaultPose, ContactThreshold, bHasDoubleAnkleJoints);
	}
} // namespace UE::Kimodo
