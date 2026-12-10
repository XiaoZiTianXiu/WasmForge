// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AnimGenOfflineCharacterSampling.h"
#include "AnimGenOfflineEditorHelpers.h"

#include "AnimGenOfflineCharacterContext.h"
#include "AnimGenOfflineControlRigAuthoring.h"
#include "AnimGenOfflineGeneratorSection.h"
#include "AnimGenOfflineFrameData.h"
#include "AnimGenOfflineHelpers.h"
#include "MovieScene.h"
#include "Animation/AnimClassInterface.h"
#include "Animation/AnimInstance.h"
#include "AnimNodes/AnimNode_CopyPoseFromMesh.h"
#include "CameraRig_Rail.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/SkeletalMesh.h"
#include "GameFramework/Actor.h"
#include "ISequencer.h"
#include "MovieSceneToolHelpers.h"
#include "UObject/UnrealType.h"

#define LOCTEXT_NAMESPACE "AnimGenOfflineCharacterSampling"

namespace UE::AnimGenOffline
{
	namespace
	{
		struct FComponentSamplingSettings
		{
			int32 ForcedLOD = 0;
			EVisibilityBasedAnimTickOption VisibilityTick = EVisibilityBasedAnimTickOption::OnlyTickPoseWhenRendered;
			bool bUpdateRateOptimizations = false;
			bool bPauseAnimations = false;
			bool bDisablePostProcess = false;
		};

		class FCharacterEvaluationScope
		{
		public:
			FCharacterEvaluationScope()
			{
				SavedSettings.Reserve(16);
				VisitStates.Reserve(16);
				Components.Reserve(16);
				Parents.Reserve(8);
			}

			~FCharacterEvaluationScope()
			{
				for (const TPair<TWeakObjectPtr<USkeletalMeshComponent>, FComponentSamplingSettings>& Pair : SavedSettings)
				{
					USkeletalMeshComponent* Component = Pair.Key.Get();
					if (!Component)
					{
						continue;
					}
					Component->SetForcedLOD(Pair.Value.ForcedLOD);
					Component->VisibilityBasedAnimTickOption = Pair.Value.VisibilityTick;
					Component->bEnableUpdateRateOptimizations = Pair.Value.bUpdateRateOptimizations;
					Component->bPauseAnims = Pair.Value.bPauseAnimations;
					Component->SetDisablePostProcessBlueprint(Pair.Value.bDisablePostProcess);
					Component->UpdateLODStatus();
				}
			}

			bool Evaluate(AActor& Actor, FText& OutError, USkeletalMeshComponent* InMainMeshWithoutPostProcess = nullptr)
			{
				MainMeshWithoutPostProcess = InMainMeshWithoutPostProcess;
				VisitStates.Reset();
				Parents.Reset();
				for (AActor* Parent = &Actor; Parent; Parent = Parent->GetAttachParentActor())
				{
					if (Parents.Contains(Parent) || Parents.Num() >= 64)
					{
						OutError = LOCTEXT("AttachmentCycle", "The character has an unsupported attachment cycle.");
						return false;
					}
					Parents.Add(Parent);
				}
				for (int32 ParentIndex = Parents.Num() - 1; ParentIndex >= 0; --ParentIndex)
				{
					AActor* Parent = Parents[ParentIndex];
					if (!Parent)
					{
						return false;
					}
					if (ACameraRig_Rail* Rail = Cast<ACameraRig_Rail>(Parent))
					{
						Rail->Tick(0.0f);
					}
					Parent->GetComponents(Components, true);
					for (USkeletalMeshComponent* Component : Components)
					{
						if (Component && !EvaluateComponent(*Component, OutError))
						{
							return false;
						}
					}
				}
				return true;
			}

		private:
			bool EvaluateComponent(USkeletalMeshComponent& Component, FText& OutError)
			{
				const uint8 PreviousState = VisitStates.FindRef(&Component);
				if (PreviousState == 2)
				{
					return true;
				}
				if (PreviousState == 1 || VisitStates.Num() >= 256)
				{
					OutError = FText::Format(LOCTEXT("PoseDependencyCycle", "Pose dependencies contain a cycle or exceed the supported depth at '{0}'."), FText::FromName(Component.GetFName()));
					return false;
				}
				VisitStates.Add(&Component, 1);
				if (!SavedSettings.Contains(&Component))
				{
					FComponentSamplingSettings Settings;
					Settings.ForcedLOD = Component.GetForcedLOD();
					Settings.VisibilityTick = Component.VisibilityBasedAnimTickOption;
					Settings.bUpdateRateOptimizations = Component.bEnableUpdateRateOptimizations;
					Settings.bPauseAnimations = Component.bPauseAnims;
					Settings.bDisablePostProcess = Component.GetDisablePostProcessBlueprint();
					SavedSettings.Add(&Component, Settings);
				}
				if (MainMeshWithoutPostProcess == &Component)
				{
					Component.SetDisablePostProcessBlueprint(true);
				}
				if (USkeletalMeshComponent* Leader = Cast<USkeletalMeshComponent>(Component.LeaderPoseComponent.Get()))
				{
					if (!EvaluateComponent(*Leader, OutError))
					{
						return false;
					}
				}
				for (const FTickPrerequisite& Prerequisite : Component.PrimaryComponentTick.GetPrerequisites())
				{
					USkeletalMeshComponent* Driver = Cast<USkeletalMeshComponent>(Prerequisite.PrerequisiteObject.Get());
					if (Driver && Driver != &Component && !EvaluateComponent(*Driver, OutError))
					{
						return false;
					}
				}
				TArray<UAnimInstance*, TInlineAllocator<8>> Instances;
				Instances.Add(Component.GetAnimInstance());
				if (!Component.GetDisablePostProcessBlueprint())
				{
					Instances.Add(Component.GetPostProcessInstance());
				}
				for (UAnimInstance* LinkedInstance : AsConst(Component).GetLinkedAnimInstances())
				{
					Instances.AddUnique(LinkedInstance);
				}
				for (UAnimInstance* Instance : Instances)
				{
					const IAnimClassInterface* AnimClass = Instance ? IAnimClassInterface::GetFromClass(Instance->GetClass()) : nullptr;
					if (!Instance || !AnimClass)
					{
						continue;
					}
					for (const FStructProperty* Property : AnimClass->GetAnimNodeProperties())
					{
						if (!Property || (!Property->Struct || !Property->Struct->IsChildOf(FAnimNode_CopyPoseFromMesh::StaticStruct())))
						{
							continue;
						}
						const FAnimNode_CopyPoseFromMesh* CopyPose = Property->ContainerPtrToValuePtr<FAnimNode_CopyPoseFromMesh>(Instance);
						if (!CopyPose)
						{
							continue;
						}
						USkeletalMeshComponent* Driver = CopyPose->SourceMeshComponent.Get();
						if (!Driver && CopyPose->bUseAttachedParent)
						{
							USceneComponent* Parent = Component.GetAttachParent();
							for (int32 ParentDepth = 0; Parent && !Driver && ParentDepth < 64; ++ParentDepth)
							{
								Driver = Cast<USkeletalMeshComponent>(Parent);
								Parent = Parent->GetAttachParent();
							}
						}
						if (!Driver || !EvaluateComponent(*Driver, OutError))
						{
							if (!Driver)
							{
								OutError = FText::Format(LOCTEXT("MissingCopyPoseDriver", "Copy Pose on '{0}' has no resolved source mesh."), FText::FromName(Component.GetFName()));
							}
							return false;
						}
					}
				}
				Component.SetForcedLOD(1);
				Component.VisibilityBasedAnimTickOption = EVisibilityBasedAnimTickOption::AlwaysTickPoseAndRefreshBones;
				Component.bEnableUpdateRateOptimizations = false;
				Component.bPauseAnims = false;
				Component.UpdateLODStatus();
				Component.HandleExistingParallelEvaluationTask(true, true);
				Component.TickAnimation(0.0f, false);
				Component.RefreshBoneTransforms();
				Component.RefreshFollowerComponents();
				Component.UpdateComponentToWorld();
				Component.FinalizeBoneTransform();
				VisitStates.Add(&Component, 2);
				return true;
			}

			TMap<TWeakObjectPtr<USkeletalMeshComponent>, FComponentSamplingSettings> SavedSettings;
			TMap<USkeletalMeshComponent*, uint8> VisitStates;
			TArray<USkeletalMeshComponent*> Components;
			TArray<AActor*> Parents;
			TWeakObjectPtr<USkeletalMeshComponent> MainMeshWithoutPostProcess;
		};

		bool SampleCharacter(
			const UAnimGenOfflineGeneratorSection& Section,
			ISequencer& Sequencer,
			const TArray<FFrameNumber>& FrameNumbers,
			TArray<FTransform>& OutComponentTransforms,
			TArray<FTransform>* OutBoneTransforms,
			TArray<FName>* OutBoneNames,
			bool bMuteGeneratorTracks,
			FText& OutError,
			bool bRigPose = false)
		{
			OutComponentTransforms.Reset();
			OutError = FText::GetEmpty();
			UWorld* World = FAnimGenOfflineEditorHelpers::GetSequencerWorld(Sequencer);
			if (!World || FrameNumbers.IsEmpty())
			{
				return false;
			}
			const FScopedControlRigPoseSource PoseSource(Sequencer, Section.GetBindingGuid(),
				bMuteGeneratorTracks ? EControlRigPoseSource::Authored : EControlRigPoseSource::Current);
			FCharacterEvaluationScope Evaluation;
			OutComponentTransforms.SetNumUninitialized(FrameNumbers.Num());
			FString InitialIdentity;
			bool bSucceeded = true;
			MovieSceneToolHelpers::RunSequencerTask(&Sequencer, World, FrameNumbers,
				[&Section, &Sequencer, &Evaluation, &OutComponentTransforms, OutBoneTransforms, OutBoneNames, &InitialIdentity, &OutError, &bSucceeded, bRigPose, &FrameNumbers](int32 FrameIndex)
				{
					if (!bSucceeded)
					{
						return;
					}
					FAnimGenOfflineCharacterContext Context;
					bSucceeded = FAnimGenOfflineCharacterContext::Resolve(Section, Sequencer, Context, OutError);
					AActor* Actor = Context.Actor.Get();
					USkeletalMeshComponent* Component = Context.MainMesh.Get();
					USkeletalMesh* Mesh = Context.Mesh.Get();
					if (!bSucceeded || !Actor || !Component || !Mesh || !Evaluation.Evaluate(*Actor, OutError, bRigPose ? Component : nullptr))
					{
						bSucceeded = false;
						return;
					}
					if (!FAnimGenOfflineCharacterContext::Resolve(Section, Sequencer, Context, OutError))
					{
						bSucceeded = false;
						return;
					}
					Component = Context.MainMesh.Get();
					Mesh = Context.Mesh.Get();
					if (!Component || !Mesh)
					{
						bSucceeded = false;
						return;
					}
					FString Identity;
					if (!FAnimGenOfflineCharacterContext::GetIdentity(Section, Sequencer, Identity, OutError) ||
						(FrameIndex > 0 && Identity != InitialIdentity))
					{
						bSucceeded = false;
						OutError = LOCTEXT("ChangingCharacter", "Main Mesh, its reference pose, or its fixed animation frame changed during sampling.");
						return;
					}
					if (FrameIndex == 0)
					{
						InitialIdentity = MoveTemp(Identity);
						if (OutBoneTransforms && OutBoneNames)
						{
							const FReferenceSkeleton& Skeleton = Mesh->GetRefSkeleton();
							OutBoneNames->SetNumUninitialized(Skeleton.GetNum());
							for (int32 BoneIndex = 0; BoneIndex < Skeleton.GetNum(); ++BoneIndex)
							{
								(*OutBoneNames)[BoneIndex] = Skeleton.GetBoneName(BoneIndex);
							}
							OutBoneTransforms->SetNumUninitialized(FrameNumbers.Num() * Skeleton.GetNum());
						}
					}
					const FTransform ComponentWorld = Component->GetComponentTransform();
					OutComponentTransforms[FrameIndex] = ComponentWorld;
					if (OutBoneTransforms && OutBoneNames)
					{
						const TArray<FTransform>& Pose = Component->GetComponentSpaceTransforms();
						if (Pose.Num() < OutBoneNames->Num())
						{
							bSucceeded = false;
							OutError = LOCTEXT("IncompleteSampledPose", "Main Mesh did not evaluate all required bones.");
							return;
						}
						for (int32 BoneIndex = 0; BoneIndex < OutBoneNames->Num(); ++BoneIndex)
						{
							(*OutBoneTransforms)[FrameIndex * OutBoneNames->Num() + BoneIndex] = bRigPose ? Pose[BoneIndex] : Pose[BoneIndex] * ComponentWorld;
						}
					}
				});
			if (!bSucceeded)
			{
				OutComponentTransforms.Reset();
				if (OutBoneTransforms)
				{
					OutBoneTransforms->Reset();
				}
				if (OutBoneNames)
				{
					OutBoneNames->Reset();
				}
			}
			return bSucceeded;
		}
	}

	bool SampleCharacterRigPoses(const UAnimGenOfflineGeneratorSection& Section, ISequencer& Sequencer,
		TConstArrayView<FFrameNumber> Ticks, TArray<FTransform>& OutComponentTransforms,
		TArray<FTransform>& OutComponentPoses, TArray<FName>& OutBoneNames, FText& OutError)
	{
		const TArray<FFrameNumber> FrameNumbers(Ticks);
		return SampleCharacter(Section, Sequencer, FrameNumbers, OutComponentTransforms,
			&OutComponentPoses, &OutBoneNames, false, OutError, true);
	}

	bool FAnimGenOfflineEditorHelpers::SampleCharacterTransforms(const UAnimGenOfflineGeneratorSection& Section, ISequencer& Sequencer, const FFrameRate& FrameRate,
		const TArray<FFrameNumber>& FrameNumbers, TArray<FTransform>& OutTransforms, FText& OutError)
	{
		return SampleCharacterTransforms(Section, Sequencer, FrameRate, FrameNumbers, OutTransforms, OutError, true);
	}

	bool FAnimGenOfflineEditorHelpers::SampleCharacterTransforms(const UAnimGenOfflineGeneratorSection& Section, ISequencer& Sequencer, const FFrameRate& FrameRate,
		const TArray<FFrameNumber>& FrameNumbers, TArray<FTransform>& OutTransforms, FText& OutError, bool bMuteGeneratorTracks)
	{
		if (!Section.HasExplicitMainMesh())
		{
			AActor* Actor = FindActorForSection(Section, Sequencer);
			if (!Actor)
			{
				return false;
			}

			// Both pose sources share one sampler, which evaluates attach parents such as a spline rail at
			// every frame. A rail only moves the actor when it ticks, so a plain actor read returns one stale frame.
			SampleActorTransforms(Actor, Sequencer, FrameRate, FrameNumbers, OutTransforms, bMuteGeneratorTracks);
			if (OutTransforms.Num() != FrameNumbers.Num())
			{
				OutError = LOCTEXT("CharacterMissingAtSampledFrame", "The character is not spawned at every sampled frame.");
				return false;
			}
			return true;
		}
		return SampleCharacter(Section, Sequencer, FrameNumbers, OutTransforms, nullptr, nullptr, bMuteGeneratorTracks, OutError);
	}

	bool FAnimGenOfflineEditorHelpers::BuildCharacterActorTransforms(const UAnimGenOfflineGeneratorSection& Section, ISequencer& Sequencer,
		const FAnimGenOfflineFrameData& FrameData, TArray<FTransform>& OutTransforms, FText& OutError)
	{
		OutTransforms.Reset();
		if (!Section.HasExplicitMainMesh())
		{
			OutTransforms = FrameData.GetTrajectoryTransforms();
			return true;
		}
		UWorld* World = GetSequencerWorld(Sequencer);
		const UMovieScene* MovieScene = Section.GetMovieScene();
		if (!World || !MovieScene || !FAnimGenOfflineCharacterContext::ValidateFrameData(Section, Sequencer, FrameData, OutError))
		{
			return false;
		}
		TArray<FFrameNumber> Ticks;
		FAnimGenOfflineHelpers::GenerateFrameNumbers(Section.GetRange(), FrameData.GetFrameRate(), MovieScene->GetTickResolution(), Ticks);
		if (Ticks.Num() != FrameData.GetTrajectoryTransforms().Num())
		{
			return false;
		}
		const FScopedControlRigPoseSource PoseSource(Sequencer, Section.GetBindingGuid(), EControlRigPoseSource::Authored);
		FCharacterEvaluationScope Evaluation;
		OutTransforms.SetNumUninitialized(Ticks.Num());
		bool bSucceeded = true;
		MovieSceneToolHelpers::RunSequencerTask(&Sequencer, World, Ticks,
			[&Section, &Sequencer, &FrameData, &OutTransforms, &OutError, &Evaluation, &bSucceeded](int32 FrameIndex)
			{
				if (!bSucceeded)
				{
					return;
				}
				FAnimGenOfflineCharacterContext Context;
				bSucceeded = FAnimGenOfflineCharacterContext::Resolve(Section, Sequencer, Context, OutError);
				AActor* Actor = Context.Actor.Get();
				USceneComponent* Root = Actor ? Actor->GetRootComponent() : nullptr;
				if (!bSucceeded || !Actor || !Root || !Evaluation.Evaluate(*Actor, OutError) ||
					!FAnimGenOfflineCharacterContext::MatchesIdentity(Section, Sequencer, FrameData.CharacterIdentity))
				{
					bSucceeded = false;
					return;
				}
				if (!FAnimGenOfflineCharacterContext::Resolve(Section, Sequencer, Context, OutError))
				{
					bSucceeded = false;
					return;
				}
				Actor = Context.Actor.Get();
				Root = Actor ? Actor->GetRootComponent() : nullptr;
				if (!Root)
				{
					bSucceeded = false;
					return;
				}
				const FTransform& ComponentWorld = FrameData.GetTrajectoryTransforms()[FrameIndex];
				if (!FAnimGenOfflineCharacterContext::IsSupportedFrame(ComponentWorld))
				{
					bSucceeded = false;
					OutError = LOCTEXT("InvalidGeneratedFrame", "Generated movement contains an unsupported animation frame.");
					return;
				}
				const FTransform ActorWorld = Context.ComponentToActor.Inverse() * ComponentWorld;
				const USceneComponent* Parent = Root->GetAttachParent();
				OutTransforms[FrameIndex] = Parent
					? ActorWorld.GetRelativeTransform(Parent->GetSocketTransform(Root->GetAttachSocketName(), RTS_World)) : ActorWorld;
			});
		if (!bSucceeded)
		{
			OutTransforms.Reset();
		}
		return bSucceeded;
	}

	bool FAnimGenOfflineEditorHelpers::SampleCharacterBoneTransforms(const UAnimGenOfflineGeneratorSection& Section, ISequencer& Sequencer, const FFrameRate& FrameRate,
		const TArray<FFrameNumber>& FrameNumbers, TArray<FTransform>& OutBoneTransforms, TArray<FName>& OutBoneNames,
		bool bMuteGeneratorTracks, TArray<FTransform>* OutComponentTransforms, FText& OutError)
	{
		TArray<FTransform> ComponentTransforms;
		return SampleCharacter(Section, Sequencer, FrameNumbers, OutComponentTransforms ? *OutComponentTransforms : ComponentTransforms,
			&OutBoneTransforms, &OutBoneNames, bMuteGeneratorTracks, OutError);
	}
}

#undef LOCTEXT_NAMESPACE
