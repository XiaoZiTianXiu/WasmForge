// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AnimGenOfflineTargetPoseDrawing.h"
#include "AnimGenOfflineBoneMath.h"
#include "AnimGenOfflineEditorHelpers.h"
#include "AnimGenOfflineEditorSettings.h"
#include "AnimGenOfflineFrameData.h"
#include "AnimGenOfflineGeneratorSection.h"
#include "AnimGenOfflineHelpers.h"
#include "AnimGenOfflineLog.h"
#include "AnimGenOfflineOverlayDrawing.h"
#include "AnimGenOfflinePoseGenerator.h"
#include "AnimGenOfflineRetargeting.h"
#include "AnimGenOfflineTargetHitProxies.h"
#include "AnimGenOfflineTargetPoseData.h"
#include "Components/SkeletalMeshComponent.h"
#include "DrawDebugLibrary.h"
#include "Engine/SkeletalMesh.h"
#include "GameFramework/Actor.h"
#include "ISequencer.h"
#include "PrimitiveDrawInterface.h"
#include "ReferenceSkeleton.h"
#include "Rendering/SkeletalMeshRenderData.h"
#include "Tracks/MovieScene3DTransformTrack.h"
#include "ProfilingDebugging/CpuProfilerTrace.h"

namespace UE::AnimGenOffline
{
	IMPLEMENT_HIT_PROXY(HAnimGenTargetProxyBase, HHitProxy);
	IMPLEMENT_HIT_PROXY(HAnimGenTargetTransformProxy, HAnimGenTargetProxyBase);
	IMPLEMENT_HIT_PROXY(HAnimGenTargetPoseProxy, HAnimGenTargetProxyBase);

	FRetargetPairKey MakeRetargetPairKey(const FAnimGenOfflineRetargetPair* Pair)
	{
		FRetargetPairKey Key;
		if (Pair == nullptr)
		{
			return Key;
		}

		Key.GenerationIKRig = FObjectKey(Pair->GenerationIKRig.Get());
		Key.CharacterIKRig = FObjectKey(Pair->CharacterIKRig.Get());
		Key.ForwardRetargeter = FObjectKey(Pair->ForwardRetargeter.Get());
		Key.ReverseRetargeter = FObjectKey(Pair->ReverseRetargeter.Get());
		Key.GenerationTemplateName = Pair->GenerationTemplateName;
		Key.CharacterTemplateName = Pair->CharacterTemplateName;
		Key.bHasPair = true;
		Key.bIsValid = Pair->bIsValid;
		return Key;
	}

	namespace
	{
		// Constrained effectors draw a marker sphere on their bone over the captured poses, so keyed hands,
		// feet, and hips read at a glance. The world-centimeter radius keeps its size relative to the character.
		constexpr float EffectorMarkerRadius = 3.0f;
		constexpr int32 EffectorMarkerSegments = 12;

		// The fat points are the viewport click targets, sized in pixels (screen space).
		constexpr float TransformMarkerPointSize = 16.0f;
		constexpr float PoseMarkerPointSize = 12.0f;

		/**
		 * Reports the worst distance the retarget round trip left any constrained effector from the position
		 * that was captured. The captured pose and the round trip both speak the character skeleton, so the
		 * two are directly comparable per bone, and a nonzero gap here is error the pair introduced on its
		 * own, before the model ever ran. One Verbose line per cache rebuild, and the comparison only runs while
		 * Verbose logging of LogAnimGenOffline is active.
		 */
		void LogRoundTripError(UAnimGenOfflineGeneratorSection& Section,
		                       ISequencer& Sequencer,
		                       const FAnimGenOfflineTargetPoseData& RoundTripData)
		{
			if (!UE_LOG_ACTIVE(LogAnimGenOffline, Verbose))
			{
				return;
			}
			const FAnimGenOfflineTargetPoseData& CapturedData = Section.GetTargetPoseData();
			const UAnimGenOfflinePoseGenerator* Generator = Section.GetPoseGenerator();
			if (!Generator || !Generator->GetSupportsEndEffectorTargets()
				|| CapturedData.BoneNames.Num() != RoundTripData.BoneNames.Num())
			{
				return;
			}

			int32 NumComparedEffectorKeys = 0;
			float WorstErrorCm = 0.0f;
			int32 WorstFrameIndex = INDEX_NONE;
			FName WorstBoneName;
			for (const EAnimGenOfflineEffector Effector : GetEffectorValues())
			{
				const FName EffectorBoneName = ResolveCharacterBoneName(Section, Sequencer, Generator->GetEffectorBoneName(Effector));
				const int32 BoneIndex = EffectorBoneName.IsNone()
					? INDEX_NONE
					: CapturedData.BoneNames.IndexOfByKey(EffectorBoneName);
				if (BoneIndex == INDEX_NONE)
				{
					continue;
				}

				for (int32 KeyframeIndex = 0; KeyframeIndex < RoundTripData.PoseKeyframes.Num(); ++KeyframeIndex)
				{
					const FAnimGenOfflineTargetPoseKeyframe& RoundTripKeyframe = RoundTripData.PoseKeyframes[KeyframeIndex];
					if (!EnumHasAnyFlags(RoundTripKeyframe.Effectors, Effector)
						|| !CapturedData.PoseKeyframes.IsValidIndex(KeyframeIndex)
						|| !RoundTripKeyframe.BonePositions.IsValidIndex(BoneIndex))
					{
						continue;
					}

					const FAnimGenOfflineTargetPoseKeyframe& CapturedKeyframe = CapturedData.PoseKeyframes[KeyframeIndex];
					if (!CapturedKeyframe.BonePositions.IsValidIndex(BoneIndex))
					{
						continue;
					}

					const FVector3f Captured = CapturedKeyframe.BonePositions[BoneIndex];
					const FVector3f RoundTrip = RoundTripKeyframe.BonePositions[BoneIndex];
					const float ErrorCm = (RoundTrip - Captured).Size();
					++NumComparedEffectorKeys;
					if (ErrorCm > WorstErrorCm)
					{
						WorstErrorCm = ErrorCm;
						WorstFrameIndex = RoundTripKeyframe.FrameIndex;
						WorstBoneName = EffectorBoneName;
					}
				}
			}

			if (WorstFrameIndex != INDEX_NONE)
			{
				UE_LOGF(LogAnimGenOffline, Verbose,
					"Retarget round trip over %d constrained effector keys: worst error %.1f cm at frame %d on bone '%ls'.",
					NumComparedEffectorKeys, WorstErrorCm, WorstFrameIndex, *WorstBoneName.ToString());
			}
		}
	}

	void DrawRetargetDebugData(const FDebugDrawer& Drawer,
	                           UAnimGenOfflineGeneratorSection& Section,
	                           const TSharedPtr<ISequencer>& Sequencer,
	                           FRetargetDebugDrawScratch& Scratch)
	{
		TRACE_CPUPROFILER_EVENT_SCOPE(AnimGenOffline_DrawRetargetDebugData);
		if (!Sequencer.IsValid())
		{
			return;
		}

		USkeletalMesh* GenerationMesh = FAnimGenOfflineEditorHelpers::GetGenerationSkeletalMesh(Section);
		if (!GenerationMesh)
		{
			return;
		}
		const FReferenceSkeleton& GenerationRefSkeleton = GenerationMesh->GetRefSkeleton();

		// Rebuilding runs the reverse retargeter over every keyframe, so only do it when something the
		// overlay depends on actually changed.
		const FRetargetPairKey RetargetPairKey = MakeRetargetPairKey(GetRetargetPairForSection(Section, *Sequencer));
		if (Scratch.bNeedsRefresh
			|| Scratch.FrameDataBoneParents.Num() != Section.GetFrameData().GetNumBones()
			|| Scratch.CachedSection.Get() != &Section
			|| Scratch.CachedGenerationMesh.Get() != GenerationMesh
			|| Scratch.CachedRetargetPair != RetargetPairKey)
		{
			FText RetargetError;
			if (!GetGenerationSpaceTargetPoseData(Section, *Sequencer, Scratch.GenerationSpaceData, RetargetError))
			{
				Scratch.GenerationSpaceData.Reset();
			}

			FAnimGenOfflineBoneMath::BuildParents(GenerationRefSkeleton, Scratch.GenerationSpaceData.BoneNames,
				Scratch.GenerationBoneParents);
			Scratch.GenerationBoneIndices.SetNumUninitialized(Scratch.GenerationSpaceData.BoneNames.Num());
			for (int32 BoneIndex = 0; BoneIndex < Scratch.GenerationBoneIndices.Num(); ++BoneIndex)
			{
				Scratch.GenerationBoneIndices[BoneIndex] = BoneIndex;
			}

			const FAnimGenOfflineFrameData& FrameData = Section.GetFrameData();
			FAnimGenOfflineBoneMath::BuildParents(GenerationRefSkeleton, FrameData.GetBoneNames(),
				Scratch.FrameDataBoneParents);
			Scratch.FrameDataBoneIndices.SetNumUninitialized(FrameData.GetNumBones());
			for (int32 BoneIndex = 0; BoneIndex < Scratch.FrameDataBoneIndices.Num(); ++BoneIndex)
			{
				Scratch.FrameDataBoneIndices[BoneIndex] = BoneIndex;
			}

			// Carry the constraints back onto the character, so the pair's round trip can be compared
			// against the captured poses that produced them. A pair that does not compose to the identity
			// hands the model a goal that cannot come back to where the user put it.
			Scratch.RoundTripData.Reset();
			Scratch.RoundTripBoneParents.Reset();
			Scratch.RoundTripBoneIndices.Reset();
			FText ForwardError;
			UIKRetargeter* ForwardRetargeter = ResolveForwardRetargeter(Section, *Sequencer, ForwardError);
			USkeletalMesh* CharacterMesh = GetCharacterSkeletalMesh(Section, *Sequencer);
			if (ForwardRetargeter && CharacterMesh && !Scratch.GenerationSpaceData.PoseKeyframes.IsEmpty())
			{
				if (RetargetTargetPoseData(*ForwardRetargeter, Scratch.GenerationSpaceData, Scratch.RoundTripData, GenerationMesh, CharacterMesh))
				{
					FAnimGenOfflineBoneMath::BuildParents(CharacterMesh->GetRefSkeleton(),
						Scratch.RoundTripData.BoneNames, Scratch.RoundTripBoneParents);
					Scratch.RoundTripBoneIndices.SetNumUninitialized(Scratch.RoundTripData.BoneNames.Num());
					for (int32 BoneIndex = 0; BoneIndex < Scratch.RoundTripBoneIndices.Num(); ++BoneIndex)
					{
						Scratch.RoundTripBoneIndices[BoneIndex] = BoneIndex;
					}

					LogRoundTripError(Section, *Sequencer, Scratch.RoundTripData);
				}
				else
				{
					Scratch.RoundTripData.Reset();
				}
			}

			Scratch.CachedSection = &Section;
			Scratch.CachedGenerationMesh = GenerationMesh;
			Scratch.CachedRetargetPair = RetargetPairKey;
			Scratch.bNeedsRefresh = false;
		}

		FDrawDebugSkeletonSettings SkeletonSettings;
		SkeletonSettings.bDrawRoot = false;
		// Bones parented to a top-level root would draw a long link down to the origin, suppress those.
		SkeletonSettings.bDrawRootLinks = false;

		const UAnimGenOfflineEditorSettings* EditorSettings = GetDefault<UAnimGenOfflineEditorSettings>();

		// What the model was told to hit, already on the generation skeleton. Orange by default.
		const FAnimGenOfflineTargetPoseData& GenerationData = Scratch.GenerationSpaceData;
		const int32 NumGenerationBones = GenerationData.BoneNames.Num();
		if (NumGenerationBones > 0 && Scratch.GenerationBoneParents.Num() == NumGenerationBones)
		{
			const FLinearColor ConstraintColor = EditorSettings->GetRetargetConstraintColor();
			Scratch.BoneLocations.SetNumUninitialized(NumGenerationBones);
			Scratch.BoneRotations.SetNumUninitialized(NumGenerationBones);

			for (const FAnimGenOfflineTargetPoseKeyframe& Keyframe : GenerationData.PoseKeyframes)
			{
				if (Keyframe.BonePositions.Num() != NumGenerationBones || Keyframe.BoneRotations.Num() != NumGenerationBones)
				{
					continue;
				}

				for (int32 BoneIndex = 0; BoneIndex < NumGenerationBones; ++BoneIndex)
				{
					Scratch.BoneLocations[BoneIndex] = FVector(Keyframe.BonePositions[BoneIndex]);
					Scratch.BoneRotations[BoneIndex] = Keyframe.BoneRotations[BoneIndex];
				}

				UDrawDebugLibrary::DrawDebugSkeletonArrayView(Drawer, Scratch.BoneLocations[0], Scratch.BoneRotations[0],
					Scratch.BoneLocations, Scratch.BoneRotations, Scratch.GenerationBoneIndices,
					Scratch.GenerationBoneParents, ConstraintColor, true, SkeletonSettings);
			}
		}

		// What the model produced at those frames before the forward retarget, red by default. Frame data is
		// local space with the root relative to the trajectory, which seeds the FK to land back in world space.
		const FAnimGenOfflineFrameData& FrameData = Section.GetFrameData();
		const int32 NumFrameDataBones = FrameData.GetNumBones();
		const TArray<FTransform>& TrajectoryTransforms = FrameData.GetTrajectoryTransforms();
		if (NumFrameDataBones > 0 && Scratch.FrameDataBoneParents.Num() == NumFrameDataBones)
		{
			const FLinearColor GeneratedColor = EditorSettings->GetRetargetGeneratedPoseColor();
			Scratch.BoneLocations.SetNumUninitialized(NumFrameDataBones);
			Scratch.BoneRotations.SetNumUninitialized(NumFrameDataBones);
			Scratch.ComponentTransforms.SetNumUninitialized(NumFrameDataBones);

			for (const FAnimGenOfflineTargetPoseKeyframe& Keyframe : GenerationData.PoseKeyframes)
			{
				const int32 FrameIndex = Keyframe.FrameIndex;
				if (FrameIndex < 0 || FrameIndex >= FrameData.GetNumFrames())
				{
					continue;
				}

				const FTransform RootParentTransform = TrajectoryTransforms.IsValidIndex(FrameIndex)
					? TrajectoryTransforms[FrameIndex]
					: FTransform::Identity;

				const TConstArrayView<FTransform> LocalTransforms = FrameData.GetTransformsForFrame(FrameIndex);
				if (LocalTransforms.Num() != NumFrameDataBones)
				{
					continue;
				}

				// Parents always precede their children in the bone list, so one forward pass suffices.
				for (int32 BoneIndex = 0; BoneIndex < NumFrameDataBones; ++BoneIndex)
				{
					const int32 ParentIndex = Scratch.FrameDataBoneParents[BoneIndex];
					const FTransform& ParentTransform = Scratch.ComponentTransforms.IsValidIndex(ParentIndex)
						? Scratch.ComponentTransforms[ParentIndex]
						: RootParentTransform;
					Scratch.ComponentTransforms[BoneIndex] = LocalTransforms[BoneIndex] * ParentTransform;

					Scratch.BoneLocations[BoneIndex] = Scratch.ComponentTransforms[BoneIndex].GetLocation();
					Scratch.BoneRotations[BoneIndex] = FQuat4f(Scratch.ComponentTransforms[BoneIndex].GetRotation());
				}

				UDrawDebugLibrary::DrawDebugSkeletonArrayView(Drawer, Scratch.BoneLocations[0], Scratch.BoneRotations[0],
					Scratch.BoneLocations, Scratch.BoneRotations, Scratch.FrameDataBoneIndices,
					Scratch.FrameDataBoneParents, GeneratedColor, true, SkeletonSettings);
			}
		}

		// The constraints carried back onto the character, purple by default. This is the pair's round
		// trip, so any gap between it and the captured pose is error the retargeters introduced themselves.
		const int32 NumRoundTripBones = Scratch.RoundTripData.BoneNames.Num();
		if (NumRoundTripBones > 0 && Scratch.RoundTripBoneParents.Num() == NumRoundTripBones)
		{
			const FLinearColor RoundTripColor = EditorSettings->GetRetargetRoundTripColor();
			Scratch.BoneLocations.SetNumUninitialized(NumRoundTripBones);
			Scratch.BoneRotations.SetNumUninitialized(NumRoundTripBones);

			for (const FAnimGenOfflineTargetPoseKeyframe& Keyframe : Scratch.RoundTripData.PoseKeyframes)
			{
				if (Keyframe.BonePositions.Num() != NumRoundTripBones || Keyframe.BoneRotations.Num() != NumRoundTripBones)
				{
					continue;
				}

				for (int32 BoneIndex = 0; BoneIndex < NumRoundTripBones; ++BoneIndex)
				{
					Scratch.BoneLocations[BoneIndex] = FVector(Keyframe.BonePositions[BoneIndex]);
					Scratch.BoneRotations[BoneIndex] = Keyframe.BoneRotations[BoneIndex];
				}

				UDrawDebugLibrary::DrawDebugSkeletonArrayView(Drawer, Scratch.BoneLocations[0], Scratch.BoneRotations[0],
					Scratch.BoneLocations, Scratch.BoneRotations, Scratch.RoundTripBoneIndices,
					Scratch.RoundTripBoneParents, RoundTripColor, true, SkeletonSettings);
			}
		}
	}

	void DrawTargetPoseDebugData(const FDebugDrawer& Drawer,
	                             FPrimitiveDrawInterface* PDI,
	                             const FAnimGenOfflineTargetPoseData& Data,
	                             UAnimGenOfflineGeneratorSection& Section,
	                             const TSharedPtr<ISequencer>& Sequencer,
	                             FTargetPoseDrawScratch& Scratch)
	{
		TRACE_CPUPROFILER_EVENT_SCOPE(AnimGenOffline_DrawTargetPoseDebugData);
		const bool bHitTesting = PDI && PDI->IsHitTesting();

		// Draw the target-pose skeletons. The bone hierarchy comes from the bound mesh's reference
		// skeleton, so a valid sequencer is needed to resolve it.
		const int32 NumBones = Data.BoneNames.Num();
		if (Data.PoseKeyframes.Num() > 0 && NumBones > 0 && Sequencer.IsValid())
		{
			USkeletalMeshComponent* MeshComp = FAnimGenOfflineEditorHelpers::FindSkeletalMeshComponent(&Section, *Sequencer);
			const USkeletalMesh* SkeletalMesh = MeshComp ? MeshComp->GetSkeletalMeshAsset() : nullptr;
			if (SkeletalMesh && SkeletalMesh->GetRefSkeleton().GetNum() == NumBones)
			{
				const FReferenceSkeleton& RefSkeleton = SkeletalMesh->GetRefSkeleton();

				// By default captured poses draw as grays so the effector highlight stands out: brighter
				// where the full body constrains, dimmer where the pose is only context around keyed effectors.
				const UAnimGenOfflineEditorSettings* EditorSettings = GetDefault<UAnimGenOfflineEditorSettings>();
				const FLinearColor FullBodyPoseColor = EditorSettings->GetTargetPoseColor();
				const FLinearColor EffectorPoseColor = EditorSettings->GetEffectorTargetPoseColor();
				const FDrawDebugLineStyle EffectorMarkerStyle(EditorSettings->GetEffectorMarkerColor());

				// Bone indices and parents depend on skeleton identity, and the effector bones resolve
				// through the retarget pair's chain mapping, so a change to either rebuilds the cache.
				const FRetargetPairKey RetargetPairKey = MakeRetargetPairKey(GetRetargetPairForSection(Section, *Sequencer));
				if (Scratch.CachedSkeletalMesh.Get() != SkeletalMesh || Scratch.BoneParents.Num() != NumBones
					|| Scratch.CachedRetargetPair != RetargetPairKey)
				{
					Scratch.BoneParents.SetNumUninitialized(NumBones);
					for (int32 BoneIndex = 0; BoneIndex < NumBones; ++BoneIndex)
					{
						Scratch.BoneParents[BoneIndex] = RefSkeleton.GetParentIndex(BoneIndex);
					}

					// Draw only bones that influence the rendered mesh. Utility bones such as IK targets and
					// attach helpers carry no skinning and draw as long stray links across the pose.
					Scratch.BoneIndices.Reset();
					const FSkeletalMeshRenderData* RenderData = SkeletalMesh->GetResourceForRendering();
					if (RenderData && !RenderData->LODRenderData.IsEmpty())
					{
						const TArray<FBoneIndexType>& ActiveBoneIndices = RenderData->LODRenderData[0].ActiveBoneIndices;
						Scratch.BoneIndices.Reserve(ActiveBoneIndices.Num());
						for (const FBoneIndexType ActiveBoneIndex : ActiveBoneIndices)
						{
							if (ActiveBoneIndex < NumBones)
							{
								Scratch.BoneIndices.Add(ActiveBoneIndex);
							}
						}
					}
					if (Scratch.BoneIndices.IsEmpty())
					{
						Scratch.BoneIndices.SetNumUninitialized(NumBones);
						for (int32 BoneIndex = 0; BoneIndex < NumBones; ++BoneIndex)
						{
							Scratch.BoneIndices[BoneIndex] = BoneIndex;
						}
					}

					// Only effectors this generator authors and whose bone the skeleton actually has, so the draw
					// loop below neither re-resolves names nor needs to match a fixed effector order. Effector
					// bones are named on the generation skeleton, so they go through the retarget chain
					// mapping to reach the equivalent bone on the character being drawn.
					Scratch.EffectorBones.Reset();
					if (const UAnimGenOfflinePoseGenerator* EffectorGenerator = Section.GetPoseGenerator())
					{
						for (const EAnimGenOfflineEffector Effector : GetEffectorValues())
						{
							const FName EffectorBoneName =
								ResolveCharacterBoneName(Section, *Sequencer, EffectorGenerator->GetEffectorBoneName(Effector));
							const int32 EffectorBoneIndex = EffectorBoneName.IsNone()
								? INDEX_NONE
								: RefSkeleton.FindBoneIndex(EffectorBoneName);
							if (EffectorBoneIndex != INDEX_NONE)
							{
								Scratch.EffectorBones.Emplace(Effector, EffectorBoneIndex);
							}
						}
					}

					Scratch.CachedSkeletalMesh = SkeletalMesh;
					Scratch.CachedRetargetPair = RetargetPairKey;
				}

				Scratch.BoneLocations.SetNumUninitialized(NumBones);
				Scratch.BoneRotations.SetNumUninitialized(NumBones);

				// The skeleton's root bone is index 0, drawn like any other joint, so disable the
				// synthetic root link instead of anchoring to a separate component transform. Links
				// into the root bone itself would draw down to the origin, suppress those too.
				FDrawDebugSkeletonSettings SkeletonSettings;
				SkeletonSettings.bDrawRoot = false;
				SkeletonSettings.bDrawRootLinks = false;

				for (const FAnimGenOfflineTargetPoseKeyframe& Keyframe : Data.PoseKeyframes)
				{
					if (Keyframe.BonePositions.Num() != NumBones || Keyframe.BoneRotations.Num() != NumBones)
					{
						continue;
					}

					for (int32 BoneIndex = 0; BoneIndex < NumBones; ++BoneIndex)
					{
						Scratch.BoneLocations[BoneIndex] = FVector(Keyframe.BonePositions[BoneIndex]);
						Scratch.BoneRotations[BoneIndex] = Keyframe.BoneRotations[BoneIndex];
					}

					// The skeleton shares one pose hit proxy. Effector markers override it below so a click
					// can identify the constrained joint while still entering the same pose edit state.
					if (bHitTesting)
					{
						PDI->SetHitProxy(new HAnimGenTargetPoseProxy(&Section, Keyframe.KeyTick));
					}

					const FLinearColor PoseColor = Keyframe.bIsFullBodyTarget ? FullBodyPoseColor : EffectorPoseColor;

					// Every keyframe draws its full captured pose, since an effector-only frame captures one
					// too. The pose tone tells the two apart, the effector markers show what constrains.
					// The root anchor is unused because SkeletonSettings disables all root drawing, but pass
					// the root bone transform so the call stays correct if that is ever re-enabled.
					UDrawDebugLibrary::DrawDebugSkeletonArrayView(
						Drawer,
						Scratch.BoneLocations[0],
						Scratch.BoneRotations[0],
						Scratch.BoneLocations,
						Scratch.BoneRotations,
						Scratch.BoneIndices,
						Scratch.BoneParents,
						PoseColor,
						true,
						SkeletonSettings);

					// A fat screen-space point at the root joint gives the ghost a reliable click target,
					// since the thin skeleton lines are hard to hit.
					if (PDI)
					{
						PDI->DrawPoint(Scratch.BoneLocations[0], PoseColor, PoseMarkerPointSize, SDPG_Foreground);
					}

					// A wireframe marker sphere on each constrained effector bone shows exactly which joints
					// the keyframe captures, without recoloring limb segments the constraint does not own.
					for (const TPair<EAnimGenOfflineEffector, int32>& EffectorBone : Scratch.EffectorBones)
					{
						if (EnumHasAnyFlags(Keyframe.Effectors, EffectorBone.Key))
						{
							if (bHitTesting)
							{
								PDI->SetHitProxy(new HAnimGenTargetPoseProxy(&Section, Keyframe.KeyTick, EffectorBone.Key));
							}
							UDrawDebugLibrary::DrawDebugSphere(Drawer, Scratch.BoneLocations[EffectorBone.Value],
								FRotator::ZeroRotator, EffectorMarkerStyle, true, EffectorMarkerRadius, EffectorMarkerSegments);
						}
					}

					if (bHitTesting)
					{
						PDI->SetHitProxy(nullptr);
					}
				}
			}
		}
	}

	void DrawTargetTransformMarkers(const FDebugDrawer& Drawer,
	                                FPrimitiveDrawInterface* PDI,
	                                const FAnimGenOfflineTargetPoseData& Data,
	                                UAnimGenOfflineGeneratorSection& Section,
	                                const TSharedPtr<ISequencer>& Sequencer,
	                                const TOptional<FFrameNumber>& SelectedKeyTick)
	{
		TRACE_CPUPROFILER_EVENT_SCOPE(AnimGenOffline_DrawTargetTransformMarkers);
		// A heading arrow inside a circle, in UE world space. The generator supplies the actor-local axis its character faces,
		// so the arrow lines up with the rendered body for a model that faces +Y as well as one that faces +X.
		const UAnimGenOfflineEditorSettings* EditorSettings = GetDefault<UAnimGenOfflineEditorSettings>();
		const FLinearColor TransformColor = EditorSettings->GetTargetTransformColor();
		const FLinearColor SelectionColor = EditorSettings->GetTargetSelectionColor();
		constexpr float OrientationScale = 30.0f; // cm, matches the circle radius of the gizmo.

		const UAnimGenOfflinePoseGenerator* PoseGenerator = Section.GetPoseGenerator();
		const FVector FacingAxis = PoseGenerator ? PoseGenerator->GetModelFacingAxis() : FVector::ForwardVector;
		const bool bHitTesting = PDI && PDI->IsHitTesting();

		// Consecutive targets link up with a dashed line showing the rough travel path: transform keys
		// contribute their marker center, pose keys their root joint, two-pointer merged in timeline order.
		// Drawn before any hit proxy is set, so the connecting lines are not click targets.
		constexpr float PathDashWidth = 10.0f; // cm, sized for paths that span meters of floor.
		constexpr float PathDashSpacing = 5.0f; // cm.
		const FDrawDebugLineStyle PathLineStyle(TransformColor, 0.0f, EDrawDebugLineType::Dashed,
			PathDashWidth, PathDashSpacing);
		{
			int32 TransformIndex = 0;
			int32 PoseIndex = 0;
			FVector PreviousPathPoint = FVector::ZeroVector;
			bool bHasPreviousPathPoint = false;

			// The path starts where the character starts: the keyed transform track evaluated at the section
			// start, falling back to the actor's live transform for unkeyed and attach-driven characters.
			const AActor* Actor = Sequencer.IsValid()
				? FAnimGenOfflineEditorHelpers::FindActorForSection(Section, *Sequencer)
				: nullptr;
			if (Actor && Section.HasStartFrame())
			{
				FTransform StartTransform = Actor->GetActorTransform();
				const UMovieScene3DTransformTrack* TransformTrack =
					FAnimGenOfflineHelpers::FindTrackForBinding<UMovieScene3DTransformTrack>(
						Section.GetMovieScene(), Section.GetBindingGuid());
				if (TransformTrack)
				{
					FAnimGenOfflineHelpers::EvaluateTransformAtTime(TransformTrack, Section.GetInclusiveStartFrame(), StartTransform);
				}

				PreviousPathPoint = StartTransform.GetLocation();
				PreviousPathPoint.Z += GroundOverlayLiftZCm;
				bHasPreviousPathPoint = true;
			}

			while (TransformIndex < Data.TransformKeyframes.Num() || PoseIndex < Data.PoseKeyframes.Num())
			{
				FVector PathPoint;
				const bool bTakeTransformKey = PoseIndex >= Data.PoseKeyframes.Num()
					|| (TransformIndex < Data.TransformKeyframes.Num()
						&& Data.TransformKeyframes[TransformIndex].KeyTick <= Data.PoseKeyframes[PoseIndex].KeyTick);
				if (bTakeTransformKey)
				{
					PathPoint = Data.TransformKeyframes[TransformIndex].Transform.GetLocation();
					PathPoint.Z += GroundOverlayLiftZCm;
					++TransformIndex;
				}
				else
				{
					const FAnimGenOfflineTargetPoseKeyframe& PoseKeyframe = Data.PoseKeyframes[PoseIndex];
					++PoseIndex;
					if (PoseKeyframe.BonePositions.IsEmpty())
					{
						continue;
					}
					PathPoint = FVector(PoseKeyframe.BonePositions[0]);
				}

				if (bHasPreviousPathPoint)
				{
					UDrawDebugLibrary::DrawDebugLine(Drawer, PreviousPathPoint, PathPoint, PathLineStyle, true);
				}
				PreviousPathPoint = PathPoint;
				bHasPreviousPathPoint = true;
			}
		}

		for (const FAnimGenOfflineTargetTransformKeyframe& Keyframe : Data.TransformKeyframes)
		{
			FVector CenterWorld = Keyframe.Transform.GetLocation();
			CenterWorld.Z += GroundOverlayLiftZCm;

			const FRotator Rotation = Keyframe.Transform.GetRotation().Rotator();

			constexpr float ArrowSize = (2.0f / 3.0f) * OrientationScale;
			const FVector ArrowDirection = Rotation.RotateVector(FacingAxis);
			const FVector ArrowPosition = CenterWorld - (2.0f * ArrowSize / 3.0f) * ArrowDirection;

			// One hit proxy covers the whole marker, so the arrow, circle, and center point all select it.
			if (bHitTesting)
			{
				PDI->SetHitProxy(new HAnimGenTargetTransformProxy(&Section, Keyframe.KeyTick));
			}

			const bool bIsSelected = SelectedKeyTick.IsSet() && Keyframe.KeyTick == SelectedKeyTick.GetValue();
			const FLinearColor MarkerColor = bIsSelected ? SelectionColor : TransformColor;
			const FDrawDebugLineStyle TransformLineStyle(MarkerColor);

			UDrawDebugLibrary::DrawDebugFlatArrow(
				Drawer,
				ArrowPosition,
				ArrowDirection.Rotation(),
				TransformLineStyle,
				true,
				2.0f * ArrowSize,
				2.0f * ArrowSize);

			UDrawDebugLibrary::DrawDebugCircle(
				Drawer,
				CenterWorld,
				FRotator::ZeroRotator,
				TransformLineStyle,
				true,
				OrientationScale,
				31);

			// A fat screen-space point at the center gives the marker a reliable click target, since the
			// thin circle and arrow lines are hard to hit.
			if (PDI)
			{
				PDI->DrawPoint(CenterWorld, MarkerColor, TransformMarkerPointSize, SDPG_Foreground);
			}

			if (bHitTesting)
			{
				PDI->SetHitProxy(nullptr);
			}
		}
	}
}
