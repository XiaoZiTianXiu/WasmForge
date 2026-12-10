// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "KimodoPoseGeneratorEditor.h"
#include "AnimGenOfflineMovementSource.h"
#include "AnimGenOfflineGenerationTiming.h"
#include "KimodoModule.h"
#include "KimodoPoseGenerator.h"
#include "KimodoSettings.h"
#include "KimodoWorkerCorrectionService.h"
#include "AnimGenOfflineBoneMath.h"
#include "AnimGenOfflineCharacterContext.h"
#include "AnimGenOfflineCoordinatePolicy.h"
#include "AnimGenOfflineEditorHelpers.h"
#include "AnimGenOfflineFootContactData.h"
#include "AnimGenOfflineGenerationJobData.h"
#include "AnimGenOfflineGeneratorSection.h"
#include "AnimGenOfflineFrameData.h"
#include "AnimGenOfflineHelpers.h"
#include "AnimGenOfflineLog.h"
#include "AnimGenOfflineModule.h"
#include "AnimGenOfflinePoseGenerator.h"
#include "AnimGenOfflinePythonInterface.h"
#include "AnimGenOfflineRetargeting.h"
#include "AnimGenOfflineScriptingSubsystem.h"
#include "AnimGenOfflineTargetPoseData.h"
#include "AnimGenOfflineTargetPoseSampling.h"
#include "AnimGenOfflineTrajectoryBuilder.h"
#include "Animation/Skeleton.h"
#include "Components/SkeletalMeshComponent.h"
#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"
#include "Editor.h"
#include "Engine/SkeletalMesh.h"
#include "Interfaces/IPluginManager.h"
#include "ISequencer.h"
#include "Misc/Paths.h"
#include "Misc/StringBuilder.h"
#include "MovieScene.h"
#include "ReferenceSkeleton.h"
#include "Scripting/KimodoModelStatus.h"
#include "ProfilingDebugging/CpuProfilerTrace.h"

#define LOCTEXT_NAMESPACE "KimodoPoseGeneratorEditor"

namespace
{
	bool HasMatchingBoneArrays(const FAnimGenOfflineTargetPoseKeyframe& Keyframe, int32 NumBones)
	{
		return Keyframe.BonePositions.Num() == NumBones && Keyframe.BoneRotations.Num() == NumBones;
	}

	// Kimodo's Y-up meters frame: the self inverse basis swap plus the meters to centimeters scale.
	// One shared description of the conversion, since it is fixed for the model.
	const UE::AnimGenOffline::FAnimGenOfflineCoordinatePolicy& GetKimodoCoordinatePolicy()
	{
		static const UE::AnimGenOffline::FAnimGenOfflineCoordinatePolicy Policy =
			UE::AnimGenOffline::MakeBasisSwapMetersPolicy();
		return Policy;
	}

	FQuat PackKimodoTransform(const FTransform& Transform, const FVector& Origin,
		float* OutPosition, float* OutRotation, const FQuat* PreviousRotation = nullptr, double InverseWorldScale = 1.0)
	{
		const UE::AnimGenOffline::FAnimGenOfflineCoordinatePolicy& Policy = GetKimodoCoordinatePolicy();
		FMatrix Matrix = Transform.ToMatrixNoScale();
		Matrix.SetOrigin((Matrix.GetOrigin() - Origin) * InverseWorldScale);
		const FMatrix ConvertedMatrix = Policy.UnrealToModel(Matrix);
		const FVector Position = ConvertedMatrix.GetOrigin() / Policy.ModelToUnrealScale;
		FQuat Rotation = ConvertedMatrix.ToQuat().GetNormalized();
		if (PreviousRotation)
		{
			Rotation.EnforceShortestArcWith(*PreviousRotation);
		}

		OutPosition[0] = Position.X;
		OutPosition[1] = Position.Y;
		OutPosition[2] = Position.Z;
		OutRotation[0] = Rotation.W;
		OutRotation[1] = Rotation.X;
		OutRotation[2] = Rotation.Y;
		OutRotation[3] = Rotation.Z;
		return Rotation;
	}

	// Worker status codes the Kimodo Python side reports through the shared status code slot.
	// Must match the KIMODO_STATUS_* constants in kimodo_generate.py.
	enum class EKimodoWorkerStatus : int32
	{
		None = 0,
		LoadingModel = 1,
		DownloadingModelWeights = 2,
		DownloadingTextEncoder = 3,
		LoadingTextEncoder = 4,
		UploadingToGpu = 5,
		ApplyingTextEncoderAdapter = 6,
		UploadingTextEncoder = 7,
		PreparingModel = 8,
		WarmingUpTextEncoder = 9,
		SavingTextEncoderCache = 10,
		QuantizingTextEncoder = 11,
		EncodingText = 12,
		CheckingAccess = 13,
		PreparingRequest = 14,
	};

	// The model measures heading from the left-to-right hip vector, see hip_joint_names on the SOMA
	// skeletons in kimodo/skeleton/definitions.py.
	const FName KimodoRightHipBoneName(TEXT("RightLeg"));
	const FName KimodoLeftHipBoneName(TEXT("LeftLeg"));

	// UE world rotation for the heading the model reads off a hip vector: atan2(hip.z, -hip.x) in its Y-up
	// frame, so atan2(hip.Y, -hip.X) in UE. Exact inverse of how trajectory orientations reach the model.
	FQuat MakeHeadingRotation(const FVector& HipVector)
	{
		const double HeadingAngle = FMath::Atan2(HipVector.Y, -HipVector.X);
		const FQuat KimodoHeading(0.0, FMath::Sin(HeadingAngle * 0.5), 0.0, FMath::Cos(HeadingAngle * 0.5));
		return GetKimodoCoordinatePolicy().ModelToUnreal(FQuatRotationMatrix(KimodoHeading)).ToQuat().GetNormalized();
	}


}

UKimodoPoseGeneratorEditor* UKimodoPoseGeneratorEditor::MakeInstance(UObject* Outer)
{
	return NewObject<UKimodoPoseGeneratorEditor>(Outer);
}

UKimodoPoseGenerator* UKimodoPoseGeneratorEditor::GetKimodoPoseGenerator() const
{
	return Cast<UKimodoPoseGenerator>(GetPoseGenerator());
}

bool UKimodoPoseGeneratorEditor::SupportsAsyncGeneration() const
{
	return true;
}

bool UKimodoPoseGeneratorEditor::GatherInputs(UAnimGenOfflineGeneratorSection& Section,
                                              const FReferenceSkeleton& RefSkeleton,
                                              ISequencer& Sequencer,
                                              FAnimGenOfflineInferenceInput& OutInput,
                                              bool bCanReuseTrajectory)
{
	using namespace UE::AnimGenOffline;

	const UKimodoPoseGenerator* PoseGen = GetKimodoPoseGenerator();
	if (!PoseGen)
	{
		return false;
	}

	check(Section.GetPoseGenerator() == PoseGen);
	Section.UpdateGenerationWarnings();
	if (!Section.CanGenerateAnimation())
	{
		return false;
	}

	// Authoritative frame count at the model's fixed rate via exact FFrameRate math, computed up
	// front because the segment builder partitions it. Avoids float32 truncation drift in Python.
	const FFrameRate KimodoFrameRate = PoseGen->GetModelFrameRate();
	const UMovieScene* MovieScene = nullptr;
	int32 NumFramesToGenerate = 0;
	if (!PrepareGeneration(Section, KimodoFrameRate, MovieScene, NumFramesToGenerate))
	{
		return false;
	}

	TArray<FString> SegmentDescriptions;
	TArray<int32> SegmentNumFrames;
	PoseGen->GetAnimDescriptionSegments(Section, SegmentDescriptions, SegmentNumFrames);
	if (SegmentDescriptions.IsEmpty())
	{
		return false;
	}
	const FString Description = SegmentDescriptions[0];
	if (SegmentDescriptions.Num() == 1)
	{
		SegmentDescriptions.Reset();
		SegmentNumFrames.Reset();
	}

	const EAnimGenOfflineMovementSource MovementSource = PoseGen->GetMovementSource();

	// Fills RootTrajectoryTransforms, sampled at the model's fixed rate. Pose-only edits
	// (bCanReuseTrajectory) reuse the samples of the previous gather, skipping the per-frame
	// sequencer scrub over the whole section.
	if (MovementSource == EAnimGenOfflineMovementSource::Sequencer)
	{
		if (!UpdateTrajectory(Sequencer, Section, KimodoFrameRate, bCanReuseTrajectory))
		{
			AnimGenOfflineLog(ELogVerbosity::Error,
				TEXT("UKimodoPoseGeneratorEditor::GatherInputs() - Failed to sample trajectory!"));
			return false;
		}
		if (RootTrajectoryTransforms.Num() != NumFramesToGenerate)
		{
			AnimGenOfflineLog(ELogVerbosity::Error,
				TEXT("UKimodoPoseGeneratorEditor::GatherInputs() - Frame count mismatch! Expected %d frames but the trajectory has %d transforms."),
				NumFramesToGenerate, RootTrajectoryTransforms.Num());
			return false;
		}

		// Trajectory is in use, so sparse Target Transform constraints are not sent through. Clear
		// the buffers so the model side sees an empty array and skips that constraint branch.
		TargetTransformFrameIndices.Reset();
		TargetTransformPositions.Reset();
		TargetTransformOrientations.Reset();
	}
	else
	{
		// Generated movement only needs the section-start transform to anchor its world origin and heading.
		if (!SampleActorInitialTransform(Sequencer, Section, KimodoFrameRate, bCanReuseTrajectory))
		{
			AnimGenOfflineLog(ELogVerbosity::Error,
				TEXT("UKimodoPoseGeneratorEditor::GatherInputs() - Failed to sample the initial actor transform!"));
			return false;
		}
		// Reconcile sparse visible transforms at Target Transform keys into the section (UE space), then marshal them
		// to Root2D position + yaw constraints. The section-start animation frame anchors frame 0 and its heading.
		if (ReconcileTargetTransforms(Sequencer, Section, ETargetSampleMode::Full))
		{
			SetTargetTransformConstraints(Section.GetTargetPoseData(), InitialTransform,
				Section.HasExplicitMainMesh() ? InitialTransform.GetScale3D().X : 1.0);
		}
		else
		{
			// A member buffer left alone here would send the previous generation's transform constraints.
			SetTargetTransformConstraints(FAnimGenOfflineTargetPoseData(), InitialTransform,
				Section.HasExplicitMainMesh() ? InitialTransform.GetScale3D().X : 1.0);

			AnimGenOfflineLog(ELogVerbosity::Warning,
				TEXT(
					"UKimodoPoseGeneratorEditor::GatherInputs() - Failed to sample target transforms; continuing without sparse transform constraints."));
		}
	}

	// Reconcile target poses at Target Pose keys into the section (UE space), then marshal them to the
	// model constraints. Mutes the generator track while sampling so the generated animation cannot feed back.
	if (ReconcileTargetPoses(Sequencer, Section, ETargetSampleMode::Full))
	{
		// The poses were captured on the character, which may be a very different size to SOMA, so bring
		// them back onto the generation skeleton before the model sees them as absolute joint positions.
		FAnimGenOfflineTargetPoseData GenerationSpaceData;
		FText RetargetError;
		if (!GetGenerationSpaceTargetPoseData(Section, Sequencer, GenerationSpaceData, RetargetError))
		{
			AnimGenOfflineLog(ELogVerbosity::Error,
				TEXT("UKimodoPoseGeneratorEditor::GatherInputs() - %s"), *RetargetError.ToString());
			return false;
		}

		SetTargetPoseConstraints(GenerationSpaceData, Section.HasExplicitMainMesh() ? InitialTransform.GetScale3D().X : 1.0);
		SetEffectorTargetConstraints(GenerationSpaceData);
	}
	else
	{
		// These buffers are members, so leaving them alone would send the previous generation's constraints.
		SetTargetPoseConstraints(FAnimGenOfflineTargetPoseData());
		SetEffectorTargetConstraints(FAnimGenOfflineTargetPoseData());

		AnimGenOfflineLog(ELogVerbosity::Warning,
			TEXT("UKimodoPoseGeneratorEditor::GatherInputs() - Failed to sample target poses; continuing without pose constraints."));
	}

	// Pack the plain input. The model coordinate trajectory floats are mirrored here, while the
	// UE-space trajectory transforms and initial transform are kept for the finalize phase rebase.
	OutInput.NumFramesToGenerate = NumFramesToGenerate;
	OutInput.ModelFrameRate = FMath::RoundToInt32(KimodoFrameRate.AsDecimal());
	OutInput.MovementSource = MovementSource;
	OutInput.bMoveActorWithAnimation = MovementSource == EAnimGenOfflineMovementSource::GeneratedAnimation;
	OutInput.NumVariations = PoseGen->GetNumVariations();
	OutInput.TrajectoryPositions = TrajectoryPositions;
	OutInput.TrajectoryOrientations = TrajectoryOrientations;
	OutInput.RootTrajectoryTransforms = RootTrajectoryTransforms;
	OutInput.InitialTransform = InitialTransform;
	OutInput.BoolParams.Add(TEXT("use_main_mesh_frame"), Section.HasExplicitMainMesh());

	// Keys must match what kimodo_generate.infer_only reads from the input dict. The Hugging Face
	// token, device, text encoder placement, and encoder precision travel per request so Editor
	// Preferences changes apply without a relaunch.
	const UKimodoSettings* Settings = GetDefault<UKimodoSettings>();
	const EKimodoTextEncoderPlacement TextEncoderPlacement = Settings->GetEffectiveTextEncoderPlacement();

	// Remember what this request ships so the load notifications describe the shipped configuration
	// rather than the live settings, which the user can edit while the async generation runs.
	SubmittedModelPlacement = Settings->ModelPlacement;
	SubmittedTextEncoderPlacement = TextEncoderPlacement;
	SubmittedTextEncoderPrecision = Settings->TextEncoderPrecision;

	OutInput.StringParams.Add(TEXT("description"), Description);
	AddWorkerSettingsParams(*Settings, OutInput);
	OutInput.IntParams.Add(TEXT("random_seed"), PoseGen->GetRandomSeed());
	OutInput.IntParams.Add(TEXT("diffusion_steps"), PoseGen->GetDiffusionSteps());
	OutInput.IntParams.Add(TEXT("num_transition_frames"), PoseGen->GetTransitionFrames());
	OutInput.FloatParams.Add(TEXT("percentage_transition_override"), PoseGen->GetTransitionOverlapFraction());
	OutInput.FloatParams.Add(TEXT("root_margin"), PoseGen->GetRootMargin());
	OutInput.FloatParams.Add(TEXT("foot_contact_threshold"), PoseGen->GetFootContactThreshold());
	OutInput.FloatParams.Add(TEXT("cfg_text_weight"), PoseGen->GetCfgTextWeight());
	OutInput.FloatParams.Add(TEXT("cfg_constraint_weight"), PoseGen->GetCfgConstraintWeight());
	OutInput.BoolParams.Add(TEXT("post_processing"), PoseGen->GetPostProcessing());
	OutInput.BoolParams.Add(TEXT("enable_cfg"), PoseGen->GetEnableCfg());
	OutInput.StringArrayParams.Add(TEXT("segment_descriptions"), MoveTemp(SegmentDescriptions));
	OutInput.IntArrayParams.Add(TEXT("segment_num_frames"), MoveTemp(SegmentNumFrames));
	OutInput.StringArrayParams.Add(TEXT("target_pose_bone_names"), TargetPoseBoneNames);
	OutInput.IntArrayParams.Add(TEXT("target_pose_frame_indices"), TargetPoseFrameIndices);
	OutInput.FloatArrayParams.Add(TEXT("target_pose_positions"), TargetPosePositions);
	OutInput.FloatArrayParams.Add(TEXT("target_pose_rotations"), TargetPoseRotations);
	OutInput.IntArrayParams.Add(TEXT("target_pose_fullbody_flags"), TargetPoseFullBodyFlags);
	OutInput.IntArrayParams.Add(TEXT("target_effector_frame_indices"), TargetEffectorFrameIndices);
	OutInput.StringArrayParams.Add(TEXT("target_effector_names"), TargetEffectorNames);
	OutInput.IntArrayParams.Add(TEXT("target_transform_frame_indices"), TargetTransformFrameIndices);
	OutInput.FloatArrayParams.Add(TEXT("target_transform_positions"), TargetTransformPositions);
	OutInput.FloatArrayParams.Add(TEXT("target_transform_orientations"), TargetTransformOrientations);

	// Per-key heading flags parallel to the Target Transform keys, so a later per-key UI needs no
	// protocol change. Every key constrains the heading, so the flags are uniformly one.
	TArray<int32> TargetTransformHeadingFlags;
	TargetTransformHeadingFlags.Init(1, TargetTransformFrameIndices.Num());
	OutInput.IntArrayParams.Add(TEXT("target_transform_heading_flags"), MoveTemp(TargetTransformHeadingFlags));

	// Deliberate fallback the model only reads when no frame 0 Target Transform key arrives, which
	// SetTargetTransformConstraints always synthesizes today. Shipped through the shared basis conversion.
	if (MovementSource == EAnimGenOfflineMovementSource::GeneratedAnimation)
	{
		const FMatrix ConvertedHeading = GetKimodoCoordinatePolicy().UnrealToModel(
			FTransform(InitialTransform.GetRotation()).ToMatrixNoScale());
		const FQuat KimodoHeading = ConvertedHeading.ToQuat().GetNormalized();
		TArray<float> HeadingOrientation;
		HeadingOrientation.Reserve(4);
		HeadingOrientation.Add(static_cast<float>(KimodoHeading.W));
		HeadingOrientation.Add(static_cast<float>(KimodoHeading.X));
		HeadingOrientation.Add(static_cast<float>(KimodoHeading.Y));
		HeadingOrientation.Add(static_cast<float>(KimodoHeading.Z));
		OutInput.FloatArrayParams.Add(TEXT("first_heading_orientation"), MoveTemp(HeadingOrientation));
	}

	return true;
}

bool UKimodoPoseGeneratorEditor::UpdateTrajectory(ISequencer& Sequencer,
                                                  const UAnimGenOfflineGeneratorSection& Section,
                                                  FFrameRate TargetFrameRate,
                                                  bool bCanReuseCache)
{
	using namespace UE::AnimGenOffline;

	const AActor* Actor = FAnimGenOfflineEditorHelpers::FindActorForSection(Section, Sequencer);
	if (bCanReuseCache && IsTrajectoryCacheValid(Actor, Section, Sequencer, TargetFrameRate, /*bWithConstraintBuffers*/ true))
	{
		return true;
	}
	bTrajectoryCacheValid = false;

	// Kimodo consumes positions relative to the section start in its Y-up meters frame with wxyz orientation.
	const FAnimGenOfflineCoordinatePolicy& Policy = GetKimodoCoordinatePolicy();
	if (!BuildTrajectoryBuffers(Sequencer, Section, TargetFrameRate, Policy,
		RootTrajectoryTransforms, InitialTransform, TrajectoryPositions, TrajectoryOrientations, true))
	{
		AnimGenOfflineLog(ELogVerbosity::Error,
			TEXT("UKimodoPoseGeneratorEditor::UpdateTrajectory() - Failed to build trajectory buffers!"));
		return false;
	}

	if (Section.HasExplicitMainMesh() && !FAnimGenOfflineCharacterContext::IsSupportedFrame(InitialTransform))
	{
		UE_LOGF(LogAnimGenOffline, Error, "The initial Main Mesh transform must have positive uniform scale.");
		return false;
	}

	StampTrajectoryCache(Actor, Section, Sequencer, TargetFrameRate, /*bWithConstraintBuffers*/ true);
	return true;
}

bool UKimodoPoseGeneratorEditor::SampleActorInitialTransform(ISequencer& Sequencer,
                                                                const UAnimGenOfflineGeneratorSection& Section,
                                                                FFrameRate TargetFrameRate,
                                                                bool bCanReuseCache)
{
	using namespace UE::AnimGenOffline;

	AActor* Actor = FAnimGenOfflineEditorHelpers::FindActorForSection(Section, Sequencer);
	if (bCanReuseCache && IsTrajectoryCacheValid(Actor, Section, Sequencer, TargetFrameRate, /*bWithConstraintBuffers*/ false))
	{
		return true;
	}
	bTrajectoryCacheValid = false;

	// Empty model-facing buffers keep the dense Root2D constraint off for generated movement.
	TrajectoryPositions.Reset();
	TrajectoryOrientations.Reset();

	if ((!Section.HasExplicitMainMesh() && Actor == nullptr) || !Section.GetRange().HasLowerBound())
	{
		return false;
	}

	const TArray<FFrameNumber> FrameNumbers = {Section.GetRange().GetLowerBoundValue()};
	FText SamplingError;
	if (!FAnimGenOfflineEditorHelpers::SampleCharacterTransforms(Section, Sequencer, TargetFrameRate, FrameNumbers,
		RootTrajectoryTransforms, SamplingError))
	{
		UE_LOGF(LogAnimGenOffline, Error, "Failed to sample the character's initial animation frame: %ls", *SamplingError.ToString());
		return false;
	}
	if (RootTrajectoryTransforms.Num() != 1)
	{
		return false;
	}
	InitialTransform = RootTrajectoryTransforms[0];

	if (Section.HasExplicitMainMesh() && !FAnimGenOfflineCharacterContext::IsSupportedFrame(InitialTransform))
	{
		UE_LOGF(LogAnimGenOffline, Error, "The initial Main Mesh transform must have positive uniform scale.");
		return false;
	}

	StampTrajectoryCache(Actor, Section, Sequencer, TargetFrameRate, /*bWithConstraintBuffers*/ false);
	return true;
}

bool UKimodoPoseGeneratorEditor::IsTrajectoryCacheValid(const AActor* Actor,
                                                        const UAnimGenOfflineGeneratorSection& Section,
                                                        ISequencer& Sequencer,
                                                        FFrameRate TargetFrameRate,
                                                        bool bWithConstraintBuffers) const
{
	using namespace UE::AnimGenOffline;

	if (!bTrajectoryCacheValid ||
		TrajectoryCacheSection.Get() != &Section ||
		bTrajectoryCacheWithConstraintBuffers != bWithConstraintBuffers ||
		TrajectoryCacheFrameRate != TargetFrameRate ||
		TrajectoryCacheRange != Section.GetRange())
	{
		return false;
	}

	// Explicit targets retain their semantic identity across equivalent actor respawns.
	if (!Section.HasExplicitMainMesh() && (Actor == nullptr || TrajectoryCacheActor.Get() != Actor))
	{
		return false;
	}
	FString CharacterIdentity;
	FText CharacterError;
	if (!FAnimGenOfflineCharacterContext::GetIdentity(Section, Sequencer, CharacterIdentity, CharacterError) ||
		CharacterIdentity != TrajectoryCacheCharacterIdentity)
	{
		return false;
	}

	// Guard the buffer length so a tick-resolution change cannot slip a wrong-sized buffer through.
	const UMovieScene* MovieScene = Section.GetTypedOuter<UMovieScene>();
	if (MovieScene == nullptr)
	{
		return false;
	}
	const int32 ExpectedNumFrames = FAnimGenOfflineHelpers::CalcNumFramesForRange(MovieScene, Section.GetRange(), TargetFrameRate);
	const int32 ExpectedNumTransforms = bWithConstraintBuffers ? ExpectedNumFrames : 1;
	return ExpectedNumFrames > 0 && RootTrajectoryTransforms.Num() == ExpectedNumTransforms;
}

void UKimodoPoseGeneratorEditor::StampTrajectoryCache(const AActor* Actor,
                                                      const UAnimGenOfflineGeneratorSection& Section,
                                                      ISequencer& Sequencer,
                                                      FFrameRate TargetFrameRate,
                                                      bool bWithConstraintBuffers)
{
	TrajectoryCacheSection = &Section;
	TrajectoryCacheActor = Section.HasExplicitMainMesh() ? nullptr : Actor;
	TrajectoryCacheRange = Section.GetRange();
	TrajectoryCacheFrameRate = TargetFrameRate;
	bTrajectoryCacheWithConstraintBuffers = bWithConstraintBuffers;
	FText CharacterError;
	bTrajectoryCacheValid = (Section.HasExplicitMainMesh() || Actor != nullptr) &&
		UE::AnimGenOffline::FAnimGenOfflineCharacterContext::GetIdentity(Section, Sequencer, TrajectoryCacheCharacterIdentity, CharacterError);
}

void UKimodoPoseGeneratorEditor::SetTargetPoseConstraints(const FAnimGenOfflineTargetPoseData& Data, double WorldScale)
{
	TargetPoseFrameIndices.Reset();
	TargetPoseBoneNames.Reset();
	TargetPosePositions.Reset();
	TargetPoseRotations.Reset();
	TargetPoseFullBodyFlags.Reset();

	const int32 NumKeyframes = Data.PoseKeyframes.Num();
	const int32 NumBones = Data.BoneNames.Num();
	if (NumKeyframes == 0 || NumBones == 0)
	{
		return;
	}

	TargetPoseBoneNames.SetNum(NumBones);
	for (int32 BoneIndex = 0; BoneIndex < NumBones; ++BoneIndex)
	{
		TargetPoseBoneNames[BoneIndex] = Data.BoneNames[BoneIndex].ToString();
	}

	TargetPoseFrameIndices.Reserve(NumKeyframes);
	TargetPoseFullBodyFlags.Reserve(NumKeyframes);
	TargetPosePositions.Reserve(NumKeyframes * NumBones * 3);
	TargetPoseRotations.Reserve(NumKeyframes * NumBones * 4);

	// Convert world poses relative to the section start into Kimodo's Y-up meters frame without character scale.
	// World rotations retain the heading encoded in the hip vector per keyframe.
	const double InverseWorldScale = 1.0 / WorldScale;
	for (const FAnimGenOfflineTargetPoseKeyframe& Keyframe : Data.PoseKeyframes)
	{
		if (!HasMatchingBoneArrays(Keyframe, NumBones))
		{
			UE_LOGF(LogAnimGenOffline, Warning,
				"Skipping target pose at frame %d because its bone arrays do not match the %d bone names.",
				Keyframe.FrameIndex, NumBones);
			continue;
		}

		TargetPoseFrameIndices.Add(Keyframe.FrameIndex);
		TargetPoseFullBodyFlags.Add(Keyframe.bIsFullBodyTarget ? 1 : 0);
		const int32 PositionOffset = TargetPosePositions.AddUninitialized(NumBones * 3);
		const int32 RotationOffset = TargetPoseRotations.AddUninitialized(NumBones * 4);
		for (int32 BoneIndex = 0; BoneIndex < NumBones; ++BoneIndex)
		{
			const FTransform BoneTransform(FQuat(Keyframe.BoneRotations[BoneIndex]),
				FVector(Keyframe.BonePositions[BoneIndex]));
			PackKimodoTransform(BoneTransform, InitialTransform.GetTranslation(),
				TargetPosePositions.GetData() + PositionOffset + BoneIndex * 3,
				TargetPoseRotations.GetData() + RotationOffset + BoneIndex * 4, nullptr, InverseWorldScale);
		}
	}
}

void UKimodoPoseGeneratorEditor::SetEffectorTargetConstraints(const FAnimGenOfflineTargetPoseData& Data)
{
	TargetEffectorFrameIndices.Reset();
	TargetEffectorNames.Reset();

	const int32 NumBones = Data.BoneNames.Num();
	if (NumBones == 0)
	{
		return;
	}

	for (const FAnimGenOfflineTargetPoseKeyframe& Keyframe : Data.PoseKeyframes)
	{
		if (!HasMatchingBoneArrays(Keyframe, NumBones) || Keyframe.Effectors == EAnimGenOfflineEffector::None)
		{
			continue;
		}

		for (const EAnimGenOfflineEffector Effector : UE::AnimGenOffline::GetEffectorValues())
		{
			if (!EnumHasAnyFlags(Keyframe.Effectors, Effector))
			{
				continue;
			}

			const TCHAR* EffectorName = UE::AnimGenOffline::GetEffectorModelName(Effector);
			if (!EffectorName)
			{
				UE::AnimGenOffline::AnimGenOfflineLog(ELogVerbosity::Warning,
					TEXT("UKimodoPoseGeneratorEditor::SetEffectorTargetConstraints() - Effector flag %d at frame %d has no model name, so it is left out."),
					static_cast<int32>(Effector), Keyframe.FrameIndex);
				continue;
			}

			TargetEffectorFrameIndices.Add(Keyframe.FrameIndex);
			TargetEffectorNames.Add(EffectorName);
		}
	}

	// The Python side logs the constraints it builds from these, so logging what left here at Verbose is what
	// tells a missing effector target apart from one the model dropped.
	if (TargetEffectorNames.IsEmpty() || !UE_LOG_ACTIVE(LogKimodo, Verbose))
	{
		return;
	}

	TStringBuilder<512> EffectorSummary;
	for (int32 EffectorIndex = 0; EffectorIndex < TargetEffectorNames.Num(); ++EffectorIndex)
	{
		if (EffectorIndex > 0)
		{
			EffectorSummary << TEXT(", ");
		}
		EffectorSummary << TargetEffectorNames[EffectorIndex] << TEXT("@") << TargetEffectorFrameIndices[EffectorIndex];
	}

	UE_LOGF(LogKimodo, Verbose, "UKimodoPoseGeneratorEditor::SetEffectorTargetConstraints() - Sending %d end effector targets: %ls.",
		TargetEffectorNames.Num(), EffectorSummary.ToString());
}

void UKimodoPoseGeneratorEditor::SetTargetTransformConstraints(const FAnimGenOfflineTargetPoseData& Data,
                                                               const FTransform& StartTransform,
                                                               double WorldScale)
{
	TargetTransformFrameIndices.Reset();
	TargetTransformPositions.Reset();
	TargetTransformOrientations.Reset();

	// The animation frame at the section start acts as a key on the first frame, so the character starts
	// where it stands, unless the user authored a key there that takes precedence.
	bool bHasFirstFrameKey = false;
	for (const FAnimGenOfflineTargetTransformKeyframe& Keyframe : Data.TransformKeyframes)
	{
		if (Keyframe.FrameIndex == 0)
		{
			bHasFirstFrameKey = true;
			break;
		}
	}

	const int32 NumKeyframes = Data.TransformKeyframes.Num() + (bHasFirstFrameKey ? 0 : 1);
	TargetTransformFrameIndices.Reserve(NumKeyframes);
	TargetTransformPositions.Reserve(NumKeyframes * 3);
	TargetTransformOrientations.Reserve(NumKeyframes * 4);

	// Convert animation frame positions relative to the section start into Kimodo's Y-up meters without character scale.
	// World rotations provide yaw around Y for the Root2D heading constraint.
	const double InverseWorldScale = 1.0 / WorldScale;
	FQuat PrevQuat = FQuat::Identity;
	auto AppendConstraint = [this, &PrevQuat, &StartTransform, InverseWorldScale](int32 FrameIndex, const FTransform& Transform)
	{
		float Position[3];
		float RotationValues[4];
		const FQuat Rotation = PackKimodoTransform(Transform, StartTransform.GetTranslation(),
			Position, RotationValues, TargetTransformFrameIndices.IsEmpty() ? nullptr : &PrevQuat, InverseWorldScale);

		TargetTransformFrameIndices.Add(FrameIndex);
		TargetTransformPositions.Append(Position, UE_ARRAY_COUNT(Position));
		TargetTransformOrientations.Append(RotationValues, UE_ARRAY_COUNT(RotationValues));

		PrevQuat = Rotation;
	};

	if (!bHasFirstFrameKey)
	{
		AppendConstraint(0, StartTransform);
	}
	for (const FAnimGenOfflineTargetTransformKeyframe& Keyframe : Data.TransformKeyframes)
	{
		AppendConstraint(Keyframe.FrameIndex, Keyframe.Transform);
	}
}

void UKimodoPoseGeneratorEditor::GetInferenceWorkerConfig(FString& OutWorkerScriptPath, TArray<FString>& OutExtraPythonPaths) const
{
	// The Kimodo worker server (kimodo_worker.py) imports kimodo_generate (which self-inserts the
	// vendored kimodo package paths) and runs infer_only. Both scripts live in Content/Python/kimodo/,
	// which must be on sys.path together with the AnimGenOffline Content/Python.
	const TSharedPtr<IPlugin> KimodoPlugin = IPluginManager::Get().FindPlugin(TEXT("Kimodo"));
	const TSharedPtr<IPlugin> AnimGenOfflinePlugin = IPluginManager::Get().FindPlugin(TEXT("AnimGenOffline"));

	if (KimodoPlugin.IsValid())
	{
		const FString WorkerPythonDir = KimodoPlugin->GetContentDir() / TEXT("Python") / TEXT("kimodo");
		OutWorkerScriptPath = WorkerPythonDir / TEXT("kimodo_worker.py");
		OutExtraPythonPaths.Add(WorkerPythonDir);
	}

	if (AnimGenOfflinePlugin.IsValid())
	{
		OutExtraPythonPaths.Add(AnimGenOfflinePlugin->GetContentDir() / TEXT("Python"));
	}
}

void UKimodoPoseGeneratorEditor::AddWorkerSettingsParams(const UKimodoSettings& Settings, FAnimGenOfflineInferenceInput& OutInput)
{
	// The worker applies these per request, so Editor Preferences changes reach it without a relaunch.
	const EKimodoTextEncoderPlacement TextEncoderPlacement = Settings.GetEffectiveTextEncoderPlacement();
	OutInput.StringParams.Add(TEXT("hf_token"), Settings.HuggingFaceToken.TrimStartAndEnd());
	OutInput.StringParams.Add(TEXT("kimodo_device"), Settings.ModelPlacement == EKimodoModelPlacement::Cpu ? TEXT("cpu") : TEXT("cuda"));
	OutInput.StringParams.Add(TEXT("kimodo_text_encoder_device"),
		TextEncoderPlacement == EKimodoTextEncoderPlacement::Cpu ? TEXT("cpu") : TEXT(""));
	OutInput.StringParams.Add(TEXT("text_encoder_precision"),
		UKimodoSettings::GetTextEncoderPrecisionToken(Settings.TextEncoderPrecision));
	// Absolute, since the worker process runs with a different working directory.
	OutInput.StringParams.Add(TEXT("text_encoder_cache_dir"),
		FPaths::ConvertRelativePathToFull(UKimodoSettings::GetTextEncoderCacheDir()));
	OutInput.FloatParams.Add(TEXT("idle_unload_seconds"), static_cast<float>(Settings.GetIdleUnloadSeconds()));
	OutInput.BoolParams.Add(TEXT("park_text_encoder"), TextEncoderPlacement == EKimodoTextEncoderPlacement::SystemRam);
}

bool UKimodoPoseGeneratorEditor::AddGenerationReportFacts(FJsonObject& OutFacts) const
{
	// The worker reports its model state and devices itself. They are read from it, never guessed from memory use.
	UAnimGenOfflineScriptingSubsystem* Scripting = GEditor ? GEditor->GetEditorSubsystem<UAnimGenOfflineScriptingSubsystem>() : nullptr;
	const UKimodoSettings* Settings = GetDefault<UKimodoSettings>();
	FAnimGenOfflineWorkerStatus WorkerStatus;
	if (!Scripting || !Settings || !Scripting->FindWorkerStatusByGeneratorClass(UKimodoPoseGenerator::StaticClass(), WorkerStatus))
	{
		return false;
	}
	const TSharedRef<FJsonObject> Status = UE::Kimodo::Scripting::MakeModelStatusJson(WorkerStatus, *Settings);
	const TCHAR* const FactFields[] = {TEXT("model_state"), TEXT("model_loaded"), TEXT("loaded"), TEXT("last_request"), TEXT("settings_match"),
		TEXT("differences")};
	for (const TCHAR* FactField : FactFields)
	{
		const TSharedPtr<FJsonValue> Value = Status->TryGetField(FactField);
		if (Value.IsValid())
		{
			OutFacts.SetField(FactField, Value);
		}
	}
	OutFacts.SetStringField(TEXT("source"), TEXT("worker"));
	return true;
}

int32 UKimodoPoseGeneratorEditor::FinalizeFrameData(UAnimGenOfflineGeneratorSection& Section,
                                                    const FReferenceSkeleton& RefSkeleton,
                                                    const FAnimGenOfflineInferenceInput& Input,
                                                    const FAnimGenOfflineInferenceOutput& Output,
                                                    FAnimGenOfflineFrameData& OutFrameData)
{
	TRACE_CPUPROFILER_EVENT_SCOPE(Kimodo_FinalizeFrameData);
	UE::AnimGenOffline::FAnimGenOfflineGenerationTiming Timing(TEXT("Kimodo_FinalizeFrameData"), Output.NumFrames, Output.BoneNames.Num());

	using namespace UE::AnimGenOffline;

	OutFrameData = FAnimGenOfflineFrameData();

	const int32 NumFrames = Output.NumFrames;
	if (!UAnimGenOfflinePythonInterface::ValidateBoneArrays(NumFrames, Output.FrameRate, Output.BoneNames,
		Output.PositionValues, Output.RotationValues))
	{
		return -1;
	}

	// Empty bone arrays pass the shared validator, and the frame data constructor asserts on them.
	const int32 NumBones = Output.BoneNames.Num();
	if (NumBones == 0)
	{
		AnimGenOfflineLog(ELogVerbosity::Error,
			TEXT("UKimodoPoseGeneratorEditor::FinalizeFrameData() - The worker returned no bones."));
		return -1;
	}

	const bool bUseMainMeshFrame = Input.BoolParams.FindRef(TEXT("use_main_mesh_frame"));
	if (bUseMainMeshFrame && !FAnimGenOfflineCharacterContext::IsSupportedFrame(Input.InitialTransform))
	{
		UE_LOGF(LogAnimGenOffline, Error, "The initial Main Mesh transform must have positive uniform scale.");
		return -1;
	}
	const double WorldScale = bUseMainMeshFrame ? Input.InitialTransform.GetScale3D().X : 1.0;

	TArray<FName> BoneNames;
	UAnimGenOfflinePythonInterface::StringsToBoneNames(Output.BoneNames, BoneNames);

	OutFrameData = FAnimGenOfflineFrameData(NumFrames, BoneNames, FFrameRate(Output.FrameRate, 1));

	// Local matrices in Kimodo's frame, with meters scaled to UE centimeters. The basis change to
	// UE's frame is applied below. Index as [FrameIndex * NumBones + BoneIndex].
	const FAnimGenOfflineCoordinatePolicy& Policy = GetKimodoCoordinatePolicy();
	TArray<FMatrix> LocalMatrices;
	FAnimGenOfflineBoneMath::BuildLocalMatrices(NumFrames, NumBones, Output.PositionValues, Output.RotationValues,
		Policy.ModelToUnrealScale, LocalMatrices);
	Timing.RecordStage(TEXT("ValidateAllocateAndBuildLocalMatrices"));

	// Convert each local matrix from Kimodo's frame to UE's frame. The similarity transform
	// distributes over matrix multiplication, so converting local matrices needs no FK round-trip.
	for (int32 FrameIndex = 0; FrameIndex < NumFrames; ++FrameIndex)
	{
		for (int32 BoneIndex = 0; BoneIndex < NumBones; ++BoneIndex)
		{
			const int32 MatrixIndex = FrameIndex * NumBones + BoneIndex;
			LocalMatrices[MatrixIndex] = Policy.ModelToUnreal(LocalMatrices[MatrixIndex]);
		}
	}

	const int32 RootBoneIndex = OutFrameData.FindRootBoneIndex();
	for (int32 FrameIndex = 0; FrameIndex < NumFrames; ++FrameIndex)
	{
		FMatrix& RootMatrix = LocalMatrices[FrameIndex * NumBones + RootBoneIndex];
		RootMatrix.SetOrigin(RootMatrix.GetOrigin() * WorldScale + Input.InitialTransform.GetTranslation());
		if (bUseMainMeshFrame)
		{
			FTransform RootTransform(RootMatrix);
			RootTransform.SetScale3D(FVector(WorldScale));
			RootMatrix = RootTransform.ToMatrixWithScale();
		}
	}

	// Forward kinematics for the foot contact capture and the free roam heading below. The root's
	// restored section origin and character scale place these matrices in UE world space.
	Timing.RecordStage(TEXT("ConvertBasisAndRestoreOrigin"));
	TArray<FMatrix> WorldMatrices;
	if (Output.ContactPointNames.Num() > 0 || Input.bMoveActorWithAnimation)
	{
		TArray<int32> ParentIndices;
		FAnimGenOfflineBoneMath::BuildParents(RefSkeleton, BoneNames, ParentIndices);
		FAnimGenOfflineBoneMath::BuildWorldMatrices(NumFrames, LocalMatrices, ParentIndices, WorldMatrices);
	}

	// Rebuild the foot contact debug data from the dense flags and capture the contact bone world positions.
	Timing.RecordStage(TEXT("ForwardKinematics"));
	FAnimGenOfflineFootContactDebugData FootContactData;
	if (Output.ContactPointNames.Num() > 0)
	{
		TArray<bool> ContactFlags;
		ContactFlags.SetNumUninitialized(Output.ContactFlags.Num());
		for (int32 FlagIndex = 0; FlagIndex < Output.ContactFlags.Num(); ++FlagIndex)
		{
			ContactFlags[FlagIndex] = Output.ContactFlags[FlagIndex] != 0;
		}
		// A rejected flag array leaves the point list empty, where every pair below would log its own
		// error, so bail on the one real failure instead.
		if (!FootContactData.InitFromDenseFlags(NumFrames, FFrameRate(Output.FrameRate, 1), Output.ContactPointNames, ContactFlags))
		{
			AnimGenOfflineLog(ELogVerbosity::Error,
				TEXT("UKimodoPoseGeneratorEditor::FinalizeFrameData() - The worker's foot contact flags do not describe %d frames over %d contact points."),
				NumFrames, Output.ContactPointNames.Num());
			return -1;
		}

		const int32 NumPairs = FMath::Min(Output.ContactRearIndices.Num(), Output.ContactFrontIndices.Num());
		for (int32 PairIndex = 0; PairIndex < NumPairs; ++PairIndex)
		{
			FootContactData.AddFootPair(Output.ContactRearIndices[PairIndex], Output.ContactFrontIndices[PairIndex]);
		}

		FootContactData.CaptureWorldPositionsFromMatrices(NumFrames, NumBones, BoneNames, WorldMatrices);
	}

	// Fill our output frame data buffer with the generated data.
	Timing.RecordStage(TEXT("FootContactCapture"));
	const TArray<FTransform>& RefTransforms = RefSkeleton.GetRefBonePose();

	// Pre-compute a bone-name -> ref-skeleton-index map once instead of calling FindBoneIndex
	// per bone inside the loop (which is O(NumBones * lookup-cost) per generation).
	TArray<int32> RefBoneIndices;
	RefBoneIndices.SetNumUninitialized(NumBones);
	for (int32 BoneIndex = 0; BoneIndex < NumBones; ++BoneIndex)
	{
		RefBoneIndices[BoneIndex] = RefSkeleton.FindBoneIndex(BoneNames[BoneIndex]);
	}

	// Missing bones are reported in one message after the loop, so a skeleton mismatch does not add a message per bone.
	TStringBuilder<256> MissingBoneNames;
	int32 NumMissingBones = 0;
	for (int32 BoneIndex = 0; BoneIndex < NumBones; ++BoneIndex)
	{
		const int32 RefBoneIndex = RefBoneIndices[BoneIndex];
		if (RefBoneIndex == INDEX_NONE)
		{
			MissingBoneNames << (NumMissingBones > 0 ? TEXT(", ") : TEXT("")) << BoneNames[BoneIndex];
			++NumMissingBones;
			continue;
		}

		const FVector RefScale = RefTransforms[RefBoneIndex].GetScale3D();
		const bool bScaledWorldRoot = bUseMainMeshFrame && BoneIndex == RootBoneIndex;
		const FVector BoneScale = bScaledWorldRoot ? RefScale * WorldScale : RefScale;

		FQuat PrevQuat = FQuat::Identity;
		for (int32 FrameIndex = 0; FrameIndex < NumFrames; ++FrameIndex)
		{
			const int32 MatrixIndex = FrameIndex * NumBones + BoneIndex;
			FQuat AnimRotation = bScaledWorldRoot ? FTransform(LocalMatrices[MatrixIndex]).GetRotation() :
				LocalMatrices[MatrixIndex].ToQuat().GetNormalized();

			// Make sure our quaternions are all on the same hemisphere.
			if (FrameIndex > 0)
			{
				AnimRotation.EnforceShortestArcWith(PrevQuat);
			}
			PrevQuat = AnimRotation;

			// The synthetic root includes the section origin, while all child transforms remain local.
			// The per-frame trajectory rebase below expresses the root relative to the animation frame.
			const FVector AnimPosition = LocalMatrices[MatrixIndex].GetOrigin();
			FTransform BoneTransform(AnimRotation, AnimPosition, BoneScale);

			OutFrameData.SetBoneTransform(FrameIndex, BoneIndex, BoneTransform);
		} // For all frames.
	} // For all bones.
	if (NumMissingBones > 0)
	{
		AnimGenOfflineLog(ELogVerbosity::Warning,
			TEXT("UKimodoPoseGeneratorEditor::FinalizeFrameData() - %d bones not found in the reference skeleton: %s."),
			NumMissingBones, MissingBoneNames.ToString());
	}

	// Make world root transforms relative to the per-frame trajectory.
	// The trajectory is retained so ToAnimSequence can un-rebase on asset export.
	Timing.RecordStage(TEXT("BuildFrameTransforms"));
	if (Input.bMoveActorWithAnimation)
	{
		// Derive the trajectory from the generated root motion, leaving the baked root relative to it, so the bake
		// keys the actor to travel along. The synthetic root has no rotation, so the hips give the model's heading.
		const int32 RightHipBoneIndex = BoneNames.IndexOfByKey(KimodoRightHipBoneName);
		const int32 LeftHipBoneIndex = BoneNames.IndexOfByKey(KimodoLeftHipBoneName);
		const bool bHasHipBones = RightHipBoneIndex != INDEX_NONE && LeftHipBoneIndex != INDEX_NONE &&
			WorldMatrices.Num() == NumFrames * NumBones;
		if (!bHasHipBones)
		{
			AnimGenOfflineLog(ELogVerbosity::Warning,
				TEXT("UKimodoPoseGeneratorEditor::FinalizeFrameData() - Hip bones not found, the actor keeps the generated root rotation instead of the character heading."));
		}

		TArray<FTransform> GeneratedTrajectory;
		GeneratedTrajectory.Reserve(NumFrames);
		for (int32 FrameIndex = 0; FrameIndex < NumFrames; ++FrameIndex)
		{
			const FTransform& RootTransform = OutFrameData.GetTransformForBone(FrameIndex, RootBoneIndex);
			FQuat TrajectoryRotation = RootTransform.GetRotation();
			if (bHasHipBones)
			{
				const FVector RightHipPosition = WorldMatrices[FrameIndex * NumBones + RightHipBoneIndex].GetOrigin();
				const FVector LeftHipPosition = WorldMatrices[FrameIndex * NumBones + LeftHipBoneIndex].GetOrigin();
				TrajectoryRotation = MakeHeadingRotation(RightHipPosition - LeftHipPosition);
			}
			GeneratedTrajectory.Emplace(TrajectoryRotation, RootTransform.GetTranslation(), FVector(WorldScale));
		}
		OutFrameData.SetTrajectoryTransforms(GeneratedTrajectory);
		OutFrameData.MakeRootFramesRelativeToTrajectory();
		OutFrameData.SetTrajectoryDrivesActor(true);
	}
	else
	{
		const TArray<FTransform>& TrajectoryTransforms = Input.RootTrajectoryTransforms;
		if (OutFrameData.GetNumFrames() != TrajectoryTransforms.Num())
		{
			AnimGenOfflineLog(ELogVerbosity::Error,
				TEXT("UKimodoPoseGeneratorEditor::FinalizeFrameData() - Frame count mismatch! Generated %d frames but trajectory has %d transforms."),
				OutFrameData.GetNumFrames(),
				TrajectoryTransforms.Num());
			return -1;
		}
		OutFrameData.SetTrajectoryTransforms(TrajectoryTransforms);
		OutFrameData.MakeRootFramesRelativeToTrajectory();
	}

	// Store the foot-contact debug data on the section so viewport markers survive the editor being
	// re-instanced. The positions are already in UE world space, so no transform is needed.
	Section.SetFootContactDebugData(MoveTemp(FootContactData));
	Timing.RecordStage(TEXT("TrajectoryAndPublishContacts"));

	return 0;
}

void UKimodoPoseGeneratorEditor::TickInference()
{
	// The out-of-process worker cannot reach the native motion correction, so it round-trips
	// requests through files in its exchange directory that this editor services while it runs.
	if (WorkerExchangeDir.IsEmpty())
	{
		FString WorkerScriptPath;
		TArray<FString> ExtraPythonPaths;
		GetInferenceWorkerConfig(WorkerScriptPath, ExtraPythonPaths);
		WorkerExchangeDir = UE::AnimGenOffline::FAnimGenOfflineModule::GetWorkerExchangeDir(WorkerScriptPath);
		UE::Kimodo::MakeCorrectionRequestPaths(WorkerExchangeDir, WorkerRequestManifestPath, WorkerRequestBlobPath);
	}
	UE::Kimodo::ServiceWorkerCorrectionRequests(WorkerExchangeDir, WorkerRequestManifestPath, WorkerRequestBlobPath);
}

bool UKimodoPoseGeneratorEditor::HandleGenerationError(const FAnimGenOfflineInferenceOutput& Output)
{
	// Only surface a dialog when Python populated a user-facing message (e.g. Hugging Face token
	// missing). Internal failures leave ErrorMessage empty and stay in the Output Log.
	if (Output.ErrorMessage.IsEmpty())
	{
		return false;
	}

	UKimodoSettings::ShowErrorDialog(
		NSLOCTEXT("Kimodo", "KimodoErrorDialogTitle", "Kimodo"),
		FText::FromString(Output.ErrorMessage));
	return true;
}

FText UKimodoPoseGeneratorEditor::GetStatusText(int32 StatusCode) const
{
	switch (static_cast<EKimodoWorkerStatus>(StatusCode))
	{
	case EKimodoWorkerStatus::LoadingModel:
		return LOCTEXT("KimodoStatusLoadingModel", "Loading Kimodo model");
	case EKimodoWorkerStatus::DownloadingModelWeights:
		return LOCTEXT("KimodoStatusDownloadingModelWeights", "Downloading Kimodo weights");
	case EKimodoWorkerStatus::DownloadingTextEncoder:
		return LOCTEXT("KimodoStatusDownloadingTextEncoder", "Downloading Llama 3 weights");
	case EKimodoWorkerStatus::LoadingTextEncoder:
		return LOCTEXT("KimodoStatusLoadingTextEncoder", "Loading text encoder");
	case EKimodoWorkerStatus::UploadingToGpu:
		return LOCTEXT("KimodoStatusUploadingToGpu", "Uploading model to GPU");
	case EKimodoWorkerStatus::ApplyingTextEncoderAdapter:
		return LOCTEXT("KimodoStatusApplyingAdapter", "Applying LLM2Vec adapter");
	case EKimodoWorkerStatus::UploadingTextEncoder:
		return LOCTEXT("KimodoStatusUploadingTextEncoder", "Uploading text encoder");
	case EKimodoWorkerStatus::PreparingModel:
		return LOCTEXT("KimodoStatusPreparingModel", "Preparing model");
	case EKimodoWorkerStatus::WarmingUpTextEncoder:
		return LOCTEXT("KimodoStatusWarmingUpTextEncoder", "Warming up encoder");
	case EKimodoWorkerStatus::SavingTextEncoderCache:
		return LOCTEXT("KimodoStatusSavingTextEncoderCache", "Saving encoder cache");
	case EKimodoWorkerStatus::QuantizingTextEncoder:
		return LOCTEXT("KimodoStatusQuantizingTextEncoder", "Quantizing Llama 3 to NF4");
	case EKimodoWorkerStatus::EncodingText:
		return LOCTEXT("KimodoStatusEncodingText", "Encoding animation description");
	case EKimodoWorkerStatus::CheckingAccess:
		return LOCTEXT("KimodoStatusCheckingAccess", "Checking model access");
	case EKimodoWorkerStatus::PreparingRequest:
		return LOCTEXT("KimodoStatusPreparingRequest", "Preparing generation");
	default:
		return FText();
	}
}

FText UKimodoPoseGeneratorEditor::GetGenerationPhaseText(int32 StatusCode) const
{
	const EKimodoWorkerStatus Status = static_cast<EKimodoWorkerStatus>(StatusCode);
	if (Status == EKimodoWorkerStatus::EncodingText || Status == EKimodoWorkerStatus::CheckingAccess || Status == EKimodoWorkerStatus::PreparingRequest)
	{
		return GetStatusText(StatusCode);
	}
	return Super::GetGenerationPhaseText(StatusCode);
}

UE::AnimGenOffline::EAnimGenOfflineGenerationStage UKimodoPoseGeneratorEditor::GetGenerationStage(int32 StatusCode) const
{
	using namespace UE::AnimGenOffline;

	// Every code the worker publishes maps to one stage. The steps after the weight read still belong to the model load.
	switch (static_cast<EKimodoWorkerStatus>(StatusCode))
	{
	case EKimodoWorkerStatus::None:
		return EAnimGenOfflineGenerationStage::Generating;
	case EKimodoWorkerStatus::DownloadingModelWeights:
	case EKimodoWorkerStatus::DownloadingTextEncoder:
		return EAnimGenOfflineGenerationStage::Downloading;
	case EKimodoWorkerStatus::LoadingModel:
	case EKimodoWorkerStatus::LoadingTextEncoder:
	case EKimodoWorkerStatus::UploadingToGpu:
	case EKimodoWorkerStatus::ApplyingTextEncoderAdapter:
	case EKimodoWorkerStatus::UploadingTextEncoder:
	case EKimodoWorkerStatus::PreparingModel:
	case EKimodoWorkerStatus::WarmingUpTextEncoder:
	case EKimodoWorkerStatus::SavingTextEncoderCache:
	case EKimodoWorkerStatus::QuantizingTextEncoder:
		return EAnimGenOfflineGenerationStage::LoadingModel;
	case EKimodoWorkerStatus::EncodingText:
		return EAnimGenOfflineGenerationStage::EncodingText;
	case EKimodoWorkerStatus::CheckingAccess:
	case EKimodoWorkerStatus::PreparingRequest:
		// The request is still being prepared: the worker checks its access to the weights, then builds the constraints.
		return EAnimGenOfflineGenerationStage::Preparing;
	default:
		return Super::GetGenerationStage(StatusCode);
	}
}

FText UKimodoPoseGeneratorEditor::GetStatusNotificationText(int32 StatusCode) const
{
	const EKimodoWorkerStatus Status = static_cast<EKimodoWorkerStatus>(StatusCode);

	// Each download and load gets its own notification. Only the fast GPU re-upload stays silent.
	if (Status == EKimodoWorkerStatus::DownloadingTextEncoder)
	{
		return LOCTEXT("KimodoStatusDownloadingNotification",
			"Kimodo is downloading the Llama 3 text encoder weights (about 17.5 GB). This one-time download can take a long time. Generation continues automatically when it completes.");
	}

	if (Status == EKimodoWorkerStatus::DownloadingModelWeights)
	{
		return LOCTEXT("KimodoStatusDownloadingCheckpointNotification",
			"Kimodo is downloading its model checkpoint (about 1 GB). This is a one-time download. Generation continues automatically when it completes.");
	}

	// Both load phases describe the placements the submitted job shipped rather than the live settings,
	// which the user can edit while the worker loads. Each phase names only its own model, its own size,
	// and the pool it lands in, since the two differ by more than an order of magnitude.
	if (Status == EKimodoWorkerStatus::LoadingModel)
	{
		// The diffusion model alone. The text encoder is reported by its own phase below.
		return FText::Format(LOCTEXT("KimodoStatusLoadingDiffusionNotification",
			"The Kimodo diffusion model (about 1 GB) is loading into {0}. The first generation of a session takes extra time until the load completes."),
			SubmittedModelPlacement == EKimodoModelPlacement::Cpu
				? LOCTEXT("KimodoPoolSystemMemory", "system memory")
				: LOCTEXT("KimodoPoolVRAM", "VRAM"));
	}

	if (Status == EKimodoWorkerStatus::LoadingTextEncoder)
	{
		// A CPU encode is the only case that doubles a full precision encoder into fp32. It is also
		// the only case where the encoder resides in system memory instead of VRAM.
		const bool bEncodesOnCpu = SubmittedModelPlacement == EKimodoModelPlacement::Cpu
			|| SubmittedTextEncoderPlacement == EKimodoTextEncoderPlacement::Cpu;
		const uint64 EncoderGB = UKimodoSettings::GetTextEncoderFootprintGB(SubmittedTextEncoderPrecision, bEncodesOnCpu);
		const FText PrecisionText = UKimodoSettings::GetTextEncoderPrecisionDisplayText(SubmittedTextEncoderPrecision);

		// A parked encoder rests in system memory but still visits the GPU to encode, so it needs room
		// in both pools and is worth calling out separately.
		if (SubmittedModelPlacement == EKimodoModelPlacement::Gpu
			&& SubmittedTextEncoderPlacement == EKimodoTextEncoderPlacement::SystemRam)
		{
			return FText::Format(LOCTEXT("KimodoStatusLoadingEncoderParkedNotification",
				"The Llama 3 text encoder ({0}, about {1} GB) is loading into system memory. It visits VRAM only to encode a new description, needing about {1} GB there at that moment. This can take a minute."),
				PrecisionText, FText::AsNumber(EncoderGB));
		}

		return FText::Format(LOCTEXT("KimodoStatusLoadingEncoderNotification",
			"The Llama 3 text encoder ({0}, about {1} GB) is loading into {2}. This can take a minute."),
			PrecisionText, FText::AsNumber(EncoderGB),
			bEncodesOnCpu
				? LOCTEXT("KimodoPoolSystemMemory", "system memory")
				: LOCTEXT("KimodoPoolVRAM", "VRAM"));
	}

	// The steps after the weight load. Each one runs long enough to look frozen without its own message.
	if (Status == EKimodoWorkerStatus::ApplyingTextEncoderAdapter)
	{
		return LOCTEXT("KimodoStatusApplyingAdapterNotification",
			"The LLM2Vec adapter is being folded into the Llama 3 weights. Every layer is unpacked, merged and repacked, so this is the longest step of the load.");
	}

	if (Status == EKimodoWorkerStatus::QuantizingTextEncoder)
	{
		return LOCTEXT("KimodoStatusQuantizingTextEncoderNotification",
			"Every linear layer of the Llama 3 text encoder is being packed into 4 bit NF4 blocks, one of the longest steps of a cold load. Once the result is cached to disk, later loads skip this pass.");
	}

	if (Status == EKimodoWorkerStatus::UploadingTextEncoder)
	{
		return LOCTEXT("KimodoStatusUploadingTextEncoderNotification",
			"The packed text encoder weights are being transferred into VRAM in one go, so VRAM never has to hold them twice.");
	}

	if (Status == EKimodoWorkerStatus::PreparingModel)
	{
		return LOCTEXT("KimodoStatusPreparingModelNotification",
			"The text encoder is ready. The Kimodo diffusion model is being built and placed on its device.");
	}

	if (Status == EKimodoWorkerStatus::WarmingUpTextEncoder)
	{
		return LOCTEXT("KimodoStatusWarmingUpTextEncoderNotification",
			"A throwaway prompt is being encoded so the GPU compiles its kernels now, rather than stalling the first real generation.");
	}

	if (Status == EKimodoWorkerStatus::SavingTextEncoderCache)
	{
		return LOCTEXT("KimodoStatusSavingTextEncoderCacheNotification",
			"The quantized and merged text encoder is being written to disk. This happens once, and every later load reads it back instead of quantizing and merging again, which is about three times faster. Clear it from Tools > Kimodo.");
	}

	return FText();
}

bool UKimodoPoseGeneratorEditor::ShouldShowStatusAsNotification(int32 StatusCode) const
{
	switch (static_cast<EKimodoWorkerStatus>(StatusCode))
	{
	case EKimodoWorkerStatus::None:
	case EKimodoWorkerStatus::UploadingToGpu:
	case EKimodoWorkerStatus::EncodingText:
		// These short phases remain visible through the section and batch progress displays.
		return false;
	default:
		return true;
	}
}

FText UKimodoPoseGeneratorEditor::GetLoadPhaseNotificationTitle() const
{
	return LOCTEXT("KimodoLoadPhaseTitle", "Initializing Kimodo");
}

#undef LOCTEXT_NAMESPACE
