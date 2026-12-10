// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AnimGenOfflineControlRigAuthoring.h"
#include <atomic>
#include "ProfilingDebugging/CpuProfilerTrace.h"
#include "AnimGenOfflineCharacterContext.h"
#include "AnimGenOfflineCharacterCondition.h"
#include "AnimGenOfflineCharacterSampling.h"
#include "AnimGenOfflineActorTransformSources.h"
#include "Tracks/MovieScene3DTransformTrack.h"
#include "AnimGenOfflineControlRigPoseFit.h"
#include "AnimGenOfflineControlRigPoseImport.h"
#include "AnimationDataSource.h"

#include "AnimGenOfflineEditorHelpers.h"
#include "AnimGenOfflineEditorSettings.h"
#include "AnimGenOfflineLog.h"
#include "AnimGenOfflineGenerationTiming.h"
#include "AnimGenOfflineGeneratorSection.h"
#include "AnimGenOfflineGeneratorTrack.h"
#include "AnimGenOfflineHelpers.h"
#include "AnimGenOfflinePoseGenerator.h"
#include "AnimGenOfflineTargetPoseSampling.h"
#include "Channels/MovieSceneChannel.h"
#include "Channels/MovieSceneBoolChannel.h"
#include "Channels/MovieSceneByteChannel.h"
#include "Channels/MovieSceneFloatChannel.h"
#include "Channels/MovieSceneIntegerChannel.h"
#include "Misc/ScopeExit.h"
#include "Components/SkeletalMeshComponent.h"
#include "ControlRig.h"
#include "ControlRigObjectBinding.h"
#include "ControlRigAssetReference.h"
#include "ControlRigRuntimeAsset.h"
#include "Animation/Skeleton.h"
#include "Async/Async.h"
#include "AnimGenOfflineValidationTask.h"
#include "Containers/Map.h"
#include "Containers/BitArray.h"
#include "UObject/UObjectGlobals.h"
#include "UObject/UnrealType.h"
#include "ControlRigSequencerEditorLibrary.h"
#include "Engine/SkeletalMesh.h"
#include "ReferenceSkeleton.h"
#include "Rendering/SkeletalMeshRenderData.h"
#include "ISequencer.h"
#include "IControlRigObjectBinding.h"
#include "LevelSequence.h"
#include "MovieScene.h"
#include "MovieSceneBinding.h"
#include "MovieScenePossessable.h"
#include "MovieSceneToolHelpers.h"
#include "Rigs/FKControlRig.h"
#include "Rigs/RigHierarchy.h"
#include "Rigs/RigHierarchyController.h"
#include "ScopedTransaction.h"
#include "Sequencer/MovieSceneControlRigParameterSection.h"
#include "Sequencer/MovieSceneControlRigParameterTrack.h"
#include "Units/Execution/RigUnit_BeginExecution.h"
#include "Units/Execution/RigUnit_InverseExecution.h"
#include "UObject/SoftObjectPath.h"
#include "UObject/ObjectKey.h"
#include "UObject/StrongObjectPtr.h"
#include "UObject/Package.h"

#define LOCTEXT_NAMESPACE "AnimGenOfflineControlRigAuthoring"

namespace UE::AnimGenOffline
{
	void RebaseControlRigPose(TArrayView<FTransform> ComponentSpacePose,
		const FTransform& SourceComponentTransform, const FTransform& TargetComponentTransform)
	{
		for (FTransform& BoneTransform : ComponentSpacePose)
		{
			BoneTransform = (BoneTransform * SourceComponentTransform).GetRelativeTransform(TargetComponentTransform);
		}
	}

	bool IsRigHierarchyCompatible(const URigHierarchy& Hierarchy, const FReferenceSkeleton& Skeleton, FText& OutError)
	{
		OutError = FText::GetEmpty();
		int32 NumMappedBones = 0;
		for (const FRigBoneElement* Bone : Hierarchy.GetBoneElements())
		{
			if (!Bone || Bone->BoneType != ERigBoneType::Imported)
			{
				continue;
			}
			int32 MeshBoneIndex = Skeleton.FindBoneIndex(Bone->GetKey().Name);
			if (MeshBoneIndex == INDEX_NONE)
			{
				continue;
			}
			++NumMappedBones;
			FRigElementKey RigBoneKey = Bone->GetKey();
			while (MeshBoneIndex != INDEX_NONE)
			{
				const FRigElementKey RigParent = Hierarchy.GetFirstParent(RigBoneKey);
				const int32 MeshParentIndex = Skeleton.GetParentIndex(MeshBoneIndex);
				const bool bParentsMatch = MeshParentIndex == INDEX_NONE ? !RigParent.IsValid()
					: RigParent.Type == ERigElementType::Bone && RigParent.Name == Skeleton.GetBoneName(MeshParentIndex);
				if (!bParentsMatch)
				{
					OutError = FText::Format(LOCTEXT("RigBoneMismatch", "Main Mesh does not match the Control Rig hierarchy at bone '{0}'."), FText::FromName(RigBoneKey.Name));
					return false;
				}
				RigBoneKey = RigParent;
				MeshBoneIndex = MeshParentIndex;
			}
		}
		if (NumMappedBones == 0)
		{
			OutError = LOCTEXT("NoCompatibleRigBones", "The selected Control Rig contains no imported bones from Main Mesh.");
			return false;
		}
		return true;
	}

	namespace
	{
		template<typename ChannelType>
		struct TControlRigChannelBackup
		{
			explicit TControlRigChannelBackup(FMovieSceneChannelProxy& Proxy)
			{
				const TArrayView<ChannelType*> Channels = Proxy.GetChannels<ChannelType>();
				SavedChannels.Reserve(Channels.Num());
				SavedKeyHandles.Reserve(Channels.Num());
				for (ChannelType* Channel : Channels)
				{
					SavedChannels.Add(*Channel);
					TArray<FKeyHandle>& Handles = SavedKeyHandles.AddDefaulted_GetRef();
					Handles.Reserve(Channel->GetNumKeys());
					Channel->GetKeys(TRange<FFrameNumber>::All(), nullptr, &Handles);
				}
			}

			void Restore(FMovieSceneChannelProxy& Proxy)
			{
				const TArrayView<ChannelType*> Channels = Proxy.GetChannels<ChannelType>();
				check(Channels.Num() == SavedChannels.Num());
				for (int32 ChannelIndex = 0; ChannelIndex < Channels.Num(); ++ChannelIndex)
				{
					*Channels[ChannelIndex] = MoveTemp(SavedChannels[ChannelIndex]);
					const TArray<FKeyHandle>& Handles = SavedKeyHandles[ChannelIndex];
					for (int32 KeyIndex = 0; KeyIndex < Handles.Num(); ++KeyIndex)
					{
						Channels[ChannelIndex]->GetHandle(KeyIndex);
						Channels[ChannelIndex]->GetData().ReplaceKeyHandle(KeyIndex, Handles[KeyIndex]);
					}
				}
			}

			TArray<ChannelType> SavedChannels;
			TArray<TArray<FKeyHandle>> SavedKeyHandles;
		};

		struct FControlRigSectionKeyBackup
		{
			explicit FControlRigSectionKeyBackup(UMovieSceneControlRigParameterSection& InSection)
				: Section(InSection)
				, Range(InSection.GetRange())
				, FloatChannels(InSection.GetChannelProxy())
				, BoolChannels(InSection.GetChannelProxy())
				, ByteChannels(InSection.GetChannelProxy())
				, IntegerChannels(InSection.GetChannelProxy())
			{
			}

			void Restore()
			{
				FMovieSceneChannelProxy& Proxy = Section.GetChannelProxy();
				FloatChannels.Restore(Proxy);
				BoolChannels.Restore(Proxy);
				ByteChannels.Restore(Proxy);
				IntegerChannels.Restore(Proxy);
				Section.SetRange(Range);
			}

			UMovieSceneControlRigParameterSection& Section;
			TRange<FFrameNumber> Range;
			TControlRigChannelBackup<FMovieSceneFloatChannel> FloatChannels;
			TControlRigChannelBackup<FMovieSceneBoolChannel> BoolChannels;
			TControlRigChannelBackup<FMovieSceneByteChannel> ByteChannels;
			TControlRigChannelBackup<FMovieSceneIntegerChannel> IntegerChannels;
		};

		int32 EvaluationChangeDepth = 0;

		class FScopedEvaluationChange
		{
		public:
			FScopedEvaluationChange()
			{
				++EvaluationChangeDepth;
			}

			~FScopedEvaluationChange()
			{
				--EvaluationChangeDepth;
			}
		};

		class FScopedMovieSceneReadOnly
		{
		public:
			explicit FScopedMovieSceneReadOnly(UMovieScene& InMovieScene)
				: MovieScene(InMovieScene), bWasReadOnly(InMovieScene.IsReadOnly())
			{
				MovieScene.SetReadOnly(true);
			}

			~FScopedMovieSceneReadOnly()
			{
				MovieScene.SetReadOnly(bWasReadOnly);
			}

		private:
			UMovieScene& MovieScene;
			bool bWasReadOnly;
		};

		UMovieScene* GetMovieScene(ISequencer& Sequencer)
		{
			UMovieSceneSequence* Sequence = Sequencer.GetFocusedMovieSceneSequence();
			return Sequence ? Sequence->GetMovieScene() : nullptr;
		}

		// Depth limit of the possessable parent walk. Deep enough for actor to component to subcomponent
		// binding chains, while a corrupted parent chain can never hang the walk.
		constexpr int32 MaxBindingParentDepth = 8;

		// Visits Child and its possessable ancestors up to the depth limit, stopping at the first binding
		// the predicate accepts. Returns whether any of them was accepted.
		template <typename PredicateType>
		bool VisitBindingAncestors(UMovieScene& MovieScene, FGuid Child, PredicateType Predicate)
		{
			for (int32 Depth = 0; Depth < MaxBindingParentDepth && Child.IsValid(); ++Depth)
			{
				if (Predicate(Child))
				{
					return true;
				}
				const FMovieScenePossessable* Possessable = MovieScene.FindPossessable(Child);
				Child = Possessable ? Possessable->GetParent() : FGuid();
			}
			return false;
		}

		// Whether Child is the character binding itself or reaches it through its possessable parents.
		bool IsBindingUnderCharacter(UMovieScene& MovieScene, const FGuid& Child, const FGuid& Character)
		{
			return VisitBindingAncestors(MovieScene, Child,
				[&Character](const FGuid& Candidate)
					{
						return Candidate == Character;
					});
		}

		// Invokes Visitor for the binding's generator tracks until it returns false.
		template <typename FuncType>
		void ForEachGeneratorTrack(const UMovieScene* MovieScene, const FGuid& Binding, FuncType Visitor)
		{
			const FMovieSceneBinding* ObjectBinding = MovieScene ? MovieScene->FindBinding(Binding) : nullptr;
			if (ObjectBinding == nullptr)
			{
				return;
			}
			for (UMovieSceneTrack* Track : ObjectBinding->GetTracks())
			{
				UAnimGenOfflineGeneratorTrack* GeneratorTrack = Cast<UAnimGenOfflineGeneratorTrack>(Track);
				if (GeneratorTrack && !Visitor(*GeneratorTrack))
				{
					return;
				}
			}
		}

		// Invokes Visitor for every generator track in the movie scene until it returns false.
		template <typename FuncType>
		void ForEachGeneratorTrack(const UMovieScene* MovieScene, FuncType Visitor)
		{
			if (MovieScene == nullptr)
			{
				return;
			}
			for (const FMovieSceneBinding& Binding : AsConst(*MovieScene).GetBindings())
			{
				for (UMovieSceneTrack* Track : Binding.GetTracks())
				{
					UAnimGenOfflineGeneratorTrack* GeneratorTrack = Cast<UAnimGenOfflineGeneratorTrack>(Track);
					if (GeneratorTrack && !Visitor(*GeneratorTrack))
					{
						return;
					}
				}
			}
		}

		UAnimGenOfflineGeneratorTrack* FindGeneratorTrack(ISequencer& Sequencer, const FGuid& Binding)
		{
			UAnimGenOfflineGeneratorTrack* FoundTrack = nullptr;
			ForEachGeneratorTrack(GetMovieScene(Sequencer), Binding,
				[&FoundTrack](UAnimGenOfflineGeneratorTrack& GeneratorTrack)
					{
						if (GeneratorTrack.AuthoringControlRigTrack)
						{
							FoundTrack = &GeneratorTrack;
							return false;
						}
						return true;
					});
			return FoundTrack;
		}

		bool ValidateRigHierarchy(const URigHierarchy* Hierarchy, TConstArrayView<FName> Events,
			const USkeletalMesh& Mesh, FText& OutError)
		{
			if (!Hierarchy || !Events.Contains(FRigUnit_InverseExecution::EventName))
			{
				OutError = LOCTEXT("InvalidRigHierarchy", "The selected Control Rig needs a compatible bone hierarchy and Backwards Solve for Main Mesh.");
				return false;
			}
			return IsRigHierarchyCompatible(*Hierarchy, Mesh.GetRefSkeleton(), OutError);
		}

		bool BindingTargetsComponent(ISequencer& Sequencer, const FGuid& Binding, USkeletalMeshComponent& Component)
		{
			bool bFound = false;
			for (const TWeakObjectPtr<UObject>& Object : Sequencer.FindBoundObjects(Binding, Sequencer.GetFocusedTemplateID()))
			{
				if (Object.Get() != &Component || bFound)
				{
					return false;
				}
				bFound = true;
			}
			return bFound;
		}

		bool ValidateSourceActivation(ISequencer& Sequencer, const FGuid& Binding, bool bEditing, FText& OutError,
			const UMovieSceneTrack* AllowedTrack = nullptr)
		{
			bool bValid = true;
			ForEachGeneratorTrack(GetMovieScene(Sequencer), Binding,
				[&Sequencer, bEditing, &OutError, AllowedTrack, &bValid](const UAnimGenOfflineGeneratorTrack& Track)
				{
					for (const UMovieSceneSection* TrackSection : Track.GetAllSections())
					{
						const UAnimGenOfflineGeneratorSection* Section = Cast<UAnimGenOfflineGeneratorSection>(TrackSection);
						if (!Section || !Section->HasExplicitMainMesh() || !Section->IsActive())
						{
							continue;
						}
						if (!FAnimGenOfflineCharacterContext::ValidateAnimationDrivers(*Section, Sequencer, OutError, AllowedTrack) ||
							(!bEditing && Section->GetAnimSequence() &&
								!FAnimGenOfflineCharacterContext::MatchesIdentity(*Section, Sequencer, Section->GetAnimSequenceCharacterIdentity())))
						{
							bValid = false;
							if (OutError.IsEmpty())
							{
								OutError = LOCTEXT("StaleRigActivation", "Generate animation for the current Main Mesh before switching to generated motion.");
							}
							return false;
						}
						if (bEditing)
						{
							const UMovieSceneControlRigParameterTrack* RigTrack = Cast<UMovieSceneControlRigParameterTrack>(Track.AuthoringControlRigTrack.Get());
							if (!RigTrack)
							{
								continue;
							}
							for (const UMovieSceneSection* RigSection : RigTrack->GetAllSections())
							{
								const UAnimGenOfflineCharacterCondition* Condition = RigSection ? Cast<UAnimGenOfflineCharacterCondition>(RigSection->ConditionContainer.Condition) : nullptr;
								if (Condition && !Condition->RequiresGeneratedAnimation() &&
									!FAnimGenOfflineCharacterContext::MatchesIdentity(*Section, Sequencer, Condition->GetExpectedIdentity()))
								{
									OutError = LOCTEXT("StaleAuthoredRig", "The Control Rig contains poses for a different Main Mesh configuration. Restore that configuration or replace the rig before editing.");
									bValid = false;
									return false;
								}
							}
						}
					}
					return true;
				});
			return bValid;
		}

		bool ValidateAdoptedKeyRanges(const UMovieSceneControlRigParameterTrack& Track,
			const TRange<FFrameNumber>& Range, const UMovieSceneSection* IgnoredSection, FText& OutError)
		{
			if (FAnimGenOfflineControlRigAuthoring::OwnsTrack(&Track))
			{
				return true;
			}
			TArray<FFrameNumber> KeyTimes;
			for (const UMovieSceneSection* TrackSection : Track.GetAllSections())
			{
				if (!TrackSection || TrackSection == IgnoredSection)
				{
					continue;
				}
				for (const FMovieSceneChannelEntry& Entry : TrackSection->GetChannelProxy().GetAllEntries())
				{
					for (FMovieSceneChannel* Channel : Entry.GetChannels())
					{
						if (!Channel || Channel->GetNumKeys() == 0)
						{
							continue;
						}
						KeyTimes.Reset();
						Channel->GetKeys(TRange<FFrameNumber>::All(), &KeyTimes, nullptr);
						if (KeyTimes.IsEmpty())
						{
							continue;
						}
						FFrameNumber FirstKey = KeyTimes[0];
						FFrameNumber LastKey = FirstKey;
						for (const FFrameNumber KeyTime : KeyTimes)
						{
							FirstKey = FMath::Min(FirstKey, KeyTime);
							LastKey = FMath::Max(LastKey, KeyTime);
						}
						const TRange<FFrameNumber> KeyRange(TRangeBound<FFrameNumber>::Inclusive(FirstKey), TRangeBound<FFrameNumber>::Inclusive(LastKey));
						if (Range.Overlaps(TRange<FFrameNumber>::Intersection(TrackSection->GetRange(), KeyRange)))
						{
							OutError = FText::Format(LOCTEXT("ProtectedAdoptedRigKeys", "Control Rig '{0}' has existing keys in the requested range. Add generated keys outside that range or use a separate owned rig."), Track.GetDisplayName());
							return false;
						}
					}
				}
			}
			return true;
		}

		struct FGeneratorTrackAssociationBackup
		{
			explicit FGeneratorTrackAssociationBackup(UAnimGenOfflineGeneratorTrack& InTrack)
				: Track(InTrack), AuthoringTrack(InTrack.AuthoringControlRigTrack.Get()), bEvalDisabled(InTrack.IsEvalDisabled(false)),
				  bEditingGeneratedPose(InTrack.bEditingGeneratedPose), EditSection(InTrack.GeneratedPoseEditSection),
				  EditTime(InTrack.GeneratedPoseEditTime), ModeSerial(InTrack.ControlRigModeSerial), bOwned(InTrack.bAuthoringControlRigTrackOwned)
			{
			}

			void Restore() const
			{
				Track.AuthoringControlRigTrack = AuthoringTrack.Get();
				Track.bAuthoringControlRigTrackOwned = bOwned;
				Track.SetEvalDisabled(bEvalDisabled);
				Track.bEditingGeneratedPose = bEditingGeneratedPose;
				Track.GeneratedPoseEditSection = EditSection;
				Track.GeneratedPoseEditTime = EditTime;
				Track.ControlRigModeSerial = ModeSerial;
				Track.MarkAsChanged();
			}

			UAnimGenOfflineGeneratorTrack& Track;
			TWeakObjectPtr<UMovieSceneTrack> AuthoringTrack;
			bool bEvalDisabled;
			bool bEditingGeneratedPose;
			TWeakObjectPtr<UMovieSceneSection> EditSection;
			FFrameTime EditTime;
			uint64 ModeSerial;
			bool bOwned;
		};

		void AssociateTrack(ISequencer& Sequencer, const FGuid& Binding, UMovieSceneControlRigParameterTrack* ControlRigTrack, bool bOwned = true)
		{
			ForEachGeneratorTrack(GetMovieScene(Sequencer), Binding,
				[ControlRigTrack, bOwned](UAnimGenOfflineGeneratorTrack& GeneratorTrack)
					{
						GeneratorTrack.Modify();
						GeneratorTrack.AuthoringControlRigTrack = ControlRigTrack;
						GeneratorTrack.bAuthoringControlRigTrackOwned = bOwned;
						GeneratorTrack.SetEvalDisabled(false);
						return true;
					});
		}

		bool CanTransferPose(const UControlRig* ControlRig)
		{
			return ControlRig && (ControlRig->IsA<UFKControlRig>() ||
				ControlRig->GetSupportedEvents().Contains(FRigUnit_InverseExecution::EventName));
		}

		struct FCapturedPose
		{
			FFrameNumber Tick;
			FTransform ComponentTransform;
			TArray<FTransform> ComponentSpaceTransforms;
		};

		bool CapturePoses(ISequencer& Sequencer, const UAnimGenOfflineGeneratorSection& Section, USkeletalMeshComponent& MeshComponent,
			TConstArrayView<FFrameNumber> Ticks, TArray<FCapturedPose>& OutPoses, FText& OutError)
		{
			if (Section.HasExplicitMainMesh())
			{
				TArray<FTransform> ComponentFrames;
				TArray<FTransform> ComponentPoses;
				TArray<FName> BoneNames;
				if (!SampleCharacterRigPoses(Section, Sequencer, Ticks, ComponentFrames, ComponentPoses, BoneNames, OutError))
				{
					return false;
				}
				OutPoses.Reset();
				OutPoses.SetNum(Ticks.Num());
				for (int32 PoseIndex = 0; PoseIndex < Ticks.Num(); ++PoseIndex)
				{
					FCapturedPose& Pose = OutPoses[PoseIndex];
					Pose.Tick = Ticks[PoseIndex];
					Pose.ComponentTransform = ComponentFrames[PoseIndex];
					Pose.ComponentSpaceTransforms.Append(ComponentPoses.GetData() + PoseIndex * BoneNames.Num(), BoneNames.Num());
				}
				return true;
			}
			const USkeletalMesh* Mesh = MeshComponent.GetSkeletalMeshAsset();
			if (!Mesh || Ticks.IsEmpty())
			{
				return false;
			}
			const int32 NumBones = Mesh->GetRefSkeleton().GetNum();
			OutPoses.SetNum(Ticks.Num());
			for (int32 PoseIndex = 0; PoseIndex < Ticks.Num(); ++PoseIndex)
			{
				OutPoses[PoseIndex].Tick = Ticks[PoseIndex];
				OutPoses[PoseIndex].ComponentSpaceTransforms.SetNum(NumBones);
			}
			// Corrective bones are applied by the mesh after rig evaluation, not baked into the rig input.
			const bool bPostProcessDisabled = MeshComponent.GetDisablePostProcessBlueprint();
			MeshComponent.SetDisablePostProcessBlueprint(true);
			const int32 PreviousLOD = MeshComponent.GetForcedLOD();
			MeshComponent.SetForcedLOD(1);
			MeshComponent.UpdateLODStatus();
			const TArray<FFrameNumber> FrameNumbers(Ticks);
			bool bValid = true;
			MovieSceneToolHelpers::RunSequencerTask(&Sequencer, MeshComponent.GetWorld(), FrameNumbers,
				[&MeshComponent, &OutPoses, NumBones, &bValid](int32 PoseIndex)
				{
					MeshComponent.TickAnimation(0.0f, false);
					MeshComponent.RefreshBoneTransforms();
					MeshComponent.RefreshFollowerComponents();
					MeshComponent.FinalizeBoneTransform();
					OutPoses[PoseIndex].ComponentTransform = MeshComponent.GetComponentTransform();
					const TArray<FTransform>& Transforms = MeshComponent.GetComponentSpaceTransforms();
					if (Transforms.Num() != NumBones)
					{
						bValid = false;
						return;
					}
					for (int32 BoneIndex = 0; BoneIndex < NumBones; ++BoneIndex)
					{
						bValid &= !Transforms[BoneIndex].ContainsNaN();
						OutPoses[PoseIndex].ComponentSpaceTransforms[BoneIndex] = Transforms[BoneIndex];
					}
				});
			MeshComponent.SetDisablePostProcessBlueprint(bPostProcessDisabled);
			MeshComponent.SetForcedLOD(PreviousLOD);
			MeshComponent.UpdateLODStatus();
			return bValid;
		}
	}

	bool FControlRigPoseImportState::IsValid(const UControlRig& Rig, const USkeletalMesh& SkeletalMesh) const
	{
		const URigHierarchy* RigHierarchy = Hierarchy.Get();
		if (RigHierarchy == nullptr)
		{
			return false;
		}
		const TSharedPtr<IControlRigObjectBinding> RigObjectBinding = Rig.GetObjectBinding();
		return ControlRig == &Rig && Mesh == &SkeletalMesh && RigHierarchy == Rig.GetHierarchy() &&
			TopologyVersion == RigHierarchy->GetTopologyVersion() && !Rig.IsConstructionRequired() &&
			BoundObject == (RigObjectBinding.IsValid() ? RigObjectBinding->GetBoundObject() : nullptr);
	}

	namespace
	{
		/**
		 * Derives the local and the global transform of each element of a rig hierarchy.
		 * A solve writes one of the two for an element and leaves the other to be derived when it is read. The owner of
		 * a rig, such as the Sequencer evaluation when it sets up its bone mapping, can declare either of the two the
		 * valid one for the bones without deriving it first. A transform that was never derived then becomes the pose,
		 * while elements that hang from those bones keep the place the solve gave them, and a rig that turns such an
		 * element in global space stores that stale place in it for good. Deriving both after each solve this plugin runs
		 * keeps the pose the same whichever of the two is read next.
		 *
		 * @param Hierarchy The hierarchy of a rig this plugin just solved.
		 */
		void ResolveRigTransforms(URigHierarchy& Hierarchy)
		{
			const int32 NumElements = Hierarchy.Num();
			for (int32 ElementIndex = 0; ElementIndex < NumElements; ++ElementIndex)
			{
				Hierarchy.GetLocalTransform(ElementIndex);
				Hierarchy.GetGlobalTransform(ElementIndex);
			}
		}

		// What pose imports learned about a rig asset on a mesh, shared by previews and keying so both choose the same modes and
		// the search runs once. Entries are by control and bone name and are checked against the error on every use.
		FControlRigPoseFit& FindOrAddRigPoseFit(const UControlRig& ControlRig, const USkeletalMesh& Mesh)
		{
			// A rig made from a runtime asset shares its class with every other such rig, so the asset identifies it.
			const UObject* RigSource = ControlRig.GetGeneratedByAsset().GetObject();
			if (RigSource == nullptr)
			{
				RigSource = ControlRig.GetClass();
			}
			static TMap<TPair<FObjectKey, FObjectKey>, TUniquePtr<FControlRigPoseFit>> RigPoseFits;
			const TPair<FObjectKey, FObjectKey> FitKey{FObjectKey(RigSource), FObjectKey(&Mesh)};
			if (const TUniquePtr<FControlRigPoseFit>* ExistingFit = RigPoseFits.Find(FitKey))
			{
				if (ExistingFit->IsValid())
				{
					return **ExistingFit;
				}
			}

			// A new pair drops the fits of rig sources and meshes that were collected since.
			for (auto FitIterator = RigPoseFits.CreateIterator(); FitIterator; ++FitIterator)
			{
				if (FitIterator.Key().Key.ResolveObjectPtr() == nullptr || FitIterator.Key().Value.ResolveObjectPtr() == nullptr)
				{
					FitIterator.RemoveCurrent();
				}
			}
			TUniquePtr<FControlRigPoseFit>& RigPoseFit = RigPoseFits.Add(FitKey, MakeUnique<FControlRigPoseFit>());
			return *RigPoseFit;
		}
	}

	bool FAnimGenOfflineControlRigAuthoring::UseBoundMeshRestPose(UControlRig& ControlRig)
	{
		if (ControlRig.IsA<UFKControlRig>())
		{
			return false;
		}
		const TSharedPtr<IControlRigObjectBinding> ObjectBinding = ControlRig.GetObjectBinding();
		USkeletalMeshComponent* MeshComponent = ObjectBinding.IsValid() ? Cast<USkeletalMeshComponent>(ObjectBinding->GetBoundObject()) : nullptr;
		if (MeshComponent == nullptr || MeshComponent->GetSkeletalMeshAsset() == nullptr)
		{
			return false;
		}

		// One flag per rig, raised by the rig whenever it is initialized and lowered here once the bones are set again.
		static TMap<FObjectKey, TSharedPtr<std::atomic<bool>>> InitializedRigs;
		TSharedPtr<std::atomic<bool>> bInitialized = InitializedRigs.FindRef(FObjectKey(&ControlRig));
		if (!bInitialized.IsValid())
		{
			for (auto RigIterator = InitializedRigs.CreateIterator(); RigIterator; ++RigIterator)
			{
				if (RigIterator.Key().ResolveObjectPtr() == nullptr)
				{
					RigIterator.RemoveCurrent();
				}
			}
			// An evaluation of the mesh in flight can broadcast the initialization of the rig, so it finishes before the listener is added.
			MeshComponent->HandleExistingParallelEvaluationTask(true, true);
			bInitialized = MakeShared<std::atomic<bool>>(true);
			InitializedRigs.Add(FObjectKey(&ControlRig), bInitialized);
			ControlRig.OnInitialized_AnyThread().AddLambda([bInitialized](URigVMHost*, const FName&)
			{
				bInitialized->store(true);
			});
		}
		if (!bInitialized->load())
		{
			return false;
		}

		// An evaluation of the mesh in flight can initialize the rig again and rebuild its hierarchy, so it finishes before either is read.
		MeshComponent->HandleExistingParallelEvaluationTask(true, true);
		URigHierarchy* Hierarchy = ControlRig.GetHierarchy();
		URigHierarchyController* HierarchyController = Hierarchy ? Hierarchy->GetController() : nullptr;
		if (Hierarchy == nullptr || HierarchyController == nullptr)
		{
			return false;
		}
		const TArray<FRigHierarchyKey> SelectedKeys = Hierarchy->GetSelectedHierarchyKeys();
		if (ControlRig.IsInitRequired())
		{
			// An initialization that is still pending would run inside the evaluation below and build the controls for the
			// skeleton of the rig asset again, so it runs first.
			ControlRig.Evaluate_AnyThread();
		}
		ControlRig.SetBoneInitialTransformsFromSkeletalMeshComponent(MeshComponent, true);
		ControlRig.RequestConstruction();
		ControlRig.Evaluate_AnyThread();
		ResolveRigTransforms(*Hierarchy);
		HierarchyController->SetHierarchySelection(SelectedKeys);
		bInitialized->store(false);
		return true;
	}

	bool ApplyControlRigPose(
		UControlRig& ControlRig,
		const USkeletalMesh& Mesh,
		TConstArrayView<FTransform> ComponentSpacePose,
		FText& OutError,
		FControlRigPoseImportState* ImportState,
		FControlRigPoseFit* PoseFit)
	{
		FAnimGenOfflineGenerationTiming Timing(TEXT("ApplyControlRigPose"), 1, ComponentSpacePose.Num());
		OutError = FText::GetEmpty();
		const bool bInitializeRig = !ImportState || !ImportState->IsValid(ControlRig, Mesh);
		if (ImportState)
		{
			*ImportState = {};
		}
		URigHierarchy* Hierarchy = ControlRig.GetHierarchy();
		const FReferenceSkeleton& Skeleton = Mesh.GetRefSkeleton();
		if (!Hierarchy || ComponentSpacePose.Num() != Skeleton.GetNum() || !CanTransferPose(&ControlRig))
		{
			OutError = LOCTEXT("InvalidPoseImport", "The pose and Control Rig must have a compatible skeleton and backward solve.");
			return false;
		}
		for (const FTransform& Transform : ComponentSpacePose)
		{
			if (Transform.ContainsNaN())
			{
				OutError = LOCTEXT("InvalidPoseTransforms", "The generated pose contains invalid transforms. No keys were changed.");
				return false;
			}
		}
		// A rig its owner already set up for this mesh keeps its state. Setting the bones again can move the rest transforms of
		// its controls for the length of the import only, and keys made against those would mean another pose afterwards.
		bool bMatchesMesh = true;
		for (int32 BoneIndex = 0; bMatchesMesh && BoneIndex < Skeleton.GetNum(); ++BoneIndex)
		{
			const int32 RigBoneIndex = Hierarchy->GetIndex(FRigElementKey(Skeleton.GetBoneName(BoneIndex), ERigElementType::Bone));
			bMatchesMesh = RigBoneIndex == INDEX_NONE || Hierarchy->GetInitialLocalTransform(RigBoneIndex).Equals(Skeleton.GetRefBonePose()[BoneIndex], 0.01);
		}
		if (bInitializeRig && !ControlRig.IsA<UFKControlRig>() && (!bMatchesMesh || ControlRig.IsConstructionRequired()))
		{
			const TArray<FRigHierarchyKey> SelectedKeys = Hierarchy->GetSelectedHierarchyKeys();
			if (!bMatchesMesh)
			{
				ControlRig.SetBoneInitialTransformsFromRefSkeleton(Skeleton);
			}

			// A pending construction would reset the pose in the middle of the import, so it runs first.
			ControlRig.Evaluate_AnyThread();
			URigHierarchyController* HierarchyController = Hierarchy->GetController();
			if (HierarchyController == nullptr)
			{
				OutError = LOCTEXT("MissingHierarchyController", "The Control Rig hierarchy controller could not be found.");
				return false;
			}
			HierarchyController->SetHierarchySelection(SelectedKeys);
		}
		Timing.RecordStage(TEXT("InitializeRig"));
		// The fit is steered by the bones that skin the mesh and their parents, which the engine keeps active since they place the
		// skinned bones and the root motion. Without render data or skinned bones every bone counts.
		TBitArray<> SkinnedBones;
		if (const FSkeletalMeshRenderData* RenderData = Mesh.GetResourceForRendering())
		{
			if (!RenderData->LODRenderData.IsEmpty())
			{
				SkinnedBones.Init(false, Skeleton.GetNum());
				for (const FBoneIndexType SkinnedBoneIndex : RenderData->LODRenderData[0].ActiveBoneIndices)
				{
					if (SkinnedBones.IsValidIndex(SkinnedBoneIndex))
					{
						SkinnedBones[SkinnedBoneIndex] = true;
					}
				}
				if (SkinnedBones.Find(true) == INDEX_NONE)
				{
					SkinnedBones.Reset();
				}
			}
		}
		TArray<FControlRigPoseFitBone> FitBones;
		FitBones.Reserve(Skeleton.GetNum());
		for (int32 BoneIndex = 0; BoneIndex < Skeleton.GetNum(); ++BoneIndex)
		{
			const int32 RigBoneIndex = Hierarchy->GetIndex(FRigElementKey(Skeleton.GetBoneName(BoneIndex), ERigElementType::Bone));
			if (RigBoneIndex != INDEX_NONE)
			{
				const int32 ParentIndex = Skeleton.GetParentIndex(BoneIndex);
				const FTransform LocalTransform = ParentIndex == INDEX_NONE ? ComponentSpacePose[BoneIndex]
					: ComponentSpacePose[BoneIndex].GetRelativeTransform(ComponentSpacePose[ParentIndex]);
				FitBones.Add({RigBoneIndex, LocalTransform, ComponentSpacePose[BoneIndex], SkinnedBones.IsEmpty() || SkinnedBones[BoneIndex]});
			}
		}
		if (FitBones.IsEmpty())
		{
			OutError = LOCTEXT("NoPoseImportBones", "The Control Rig contains no bones from this character.");
			return false;
		}
		Timing.RecordStage(TEXT("SetBones"));
		if (ControlRig.IsA<UFKControlRig>())
		{
			// An FK rig has one control per bone, so its backward solve already is the exact answer and there is nothing to fit.
			for (const FControlRigPoseFitBone& FitBone : FitBones)
			{
				Hierarchy->SetLocalTransform(FitBone.RigBoneIndex, FitBone.LocalTransform, true);
			}
			ControlRig.Execute(FRigUnit_InverseExecution::EventName);
			ControlRig.Execute(FRigUnit_BeginExecution::EventName);
		}
		else
		{
			FControlRigPoseFit& Fit = PoseFit ? *PoseFit : FindOrAddRigPoseFit(ControlRig, Mesh);
			const FControlRigPoseFitResult FitResult = FitControlRigPose(ControlRig, *Hierarchy, FitBones, Fit);
			UE_LOGF(LogAnimGenOffline, Verbose, "Fitted Control Rig '%ls' to the pose with %d backward and %d forward solves, max bone error %.4f cm.",
				*ControlRig.GetName(), FitResult.NumBackwardSolves, FitResult.NumForwardSolves, FitResult.MaxError);
		}
		ResolveRigTransforms(*Hierarchy);
		Timing.RecordStage(TEXT("FitControls"));
		for (int32 BoneIndex = 0; BoneIndex < Skeleton.GetNum(); ++BoneIndex)
		{
			const FRigElementKey BoneKey(Skeleton.GetBoneName(BoneIndex), ERigElementType::Bone);
			if (Hierarchy->GetIndex(BoneKey) != INDEX_NONE &&
				Hierarchy->GetGlobalTransform(BoneKey).ContainsNaN())
			{
				OutError = FText::Format(LOCTEXT("InvalidSolvedPose", "The Control Rig solve produced an invalid transform for bone '{0}'. No keys were changed."),
					FText::FromName(BoneKey.Name));
				return false;
			}
		}
		if (ImportState)
		{
			ImportState->ControlRig = &ControlRig;
			ImportState->Mesh = &Mesh;
			ImportState->Hierarchy = Hierarchy;
			const TSharedPtr<IControlRigObjectBinding> RigObjectBinding = ControlRig.GetObjectBinding();
			ImportState->BoundObject = RigObjectBinding.IsValid() ? RigObjectBinding->GetBoundObject() : nullptr;
			ImportState->TopologyVersion = Hierarchy->GetTopologyVersion();
		}
		return true;
	}

	FScopedControlRigPoseSource::FScopedControlRigPoseSource(ISequencer& InSequencer, const FGuid& Binding, EControlRigPoseSource Source)
		: Sequencer(InSequencer)
		, OriginalTime(InSequencer.GetLocalTime().Time)
	{
		++EvaluationChangeDepth;
		if (Source == EControlRigPoseSource::Current)
		{
			return;
		}
		UMovieScene* MovieScene = GetMovieScene(Sequencer);
		const FMovieSceneBinding* ObjectBinding = MovieScene ? MovieScene->FindBinding(Binding) : nullptr;
		if (!MovieScene || !ObjectBinding)
		{
			return;
		}
		const auto OverrideTrack = [this](UMovieSceneTrack& Track, bool bDisabled)
		{
			Tracks.Add({&Track, Track.IsEvalDisabled(false), Track.IsLocalEvalDisabled()});
			Track.SetEvalDisabled(bDisabled);
			Track.SetLocalEvalDisabled(false);
			Track.MarkAsChanged();
		};
		if (UAnimGenOfflineGeneratorTrack* Sources = FindActorTransformSources(MovieScene, Binding))
		{
			UMovieScene3DTransformTrack* AuthoringTransformTrack = Sources->AuthoringTransformTrack.Get();
			UMovieScene3DTransformTrack* GeneratedTransformTrack = Sources->GeneratedTransformTrack.Get();
			if (AuthoringTransformTrack != nullptr && GeneratedTransformTrack != nullptr)
			{
				OverrideTrack(*AuthoringTransformTrack, Source == EControlRigPoseSource::Generated);
				OverrideTrack(*GeneratedTransformTrack, Source == EControlRigPoseSource::Authored);
			}
		}
		if (UMovieSceneControlRigParameterTrack* RigTrack = FAnimGenOfflineControlRigAuthoring::FindTrack(Sequencer, Binding))
		{
			OverrideTrack(*RigTrack, Source == EControlRigPoseSource::Generated);
		}
		for (UMovieSceneTrack* Track : ObjectBinding->GetTracks())
		{
			if (Track->IsA<UAnimGenOfflineGeneratorTrack>())
			{
				OverrideTrack(*Track, Source == EControlRigPoseSource::Authored);
			}
		}
	}

	FScopedControlRigPoseSource::~FScopedControlRigPoseSource()
	{
		for (const FTrackState& State : Tracks)
		{
			if (UMovieSceneTrack* Track = State.Track.Get())
			{
				Track->SetEvalDisabled(State.bDisabled);
				Track->SetLocalEvalDisabled(State.bLocallyDisabled);
				Track->MarkAsChanged();
			}
		}
		Sequencer.SetLocalTimeDirectly(OriginalTime);
		Sequencer.ForceEvaluate();
		--EvaluationChangeDepth;
	}

	UMovieSceneControlRigParameterTrack* FAnimGenOfflineControlRigAuthoring::FindTrack(ISequencer& Sequencer, const FGuid& Binding)
	{
		TRACE_CPUPROFILER_EVENT_SCOPE(AnimGenOffline_FindAuthoringTrack);
		UMovieScene* MovieScene = GetMovieScene(Sequencer);
		const FMovieSceneBinding* ObjectBinding = MovieScene ? MovieScene->FindBinding(Binding) : nullptr;
		if (!MovieScene || !ObjectBinding)
		{
			return nullptr;
		}
		const FGuid AnimationTargetBinding = FAnimGenOfflineEditorHelpers::GetAnimationTargetBinding(Sequencer, Binding);
		for (const UMovieSceneTrack* Track : ObjectBinding->GetTracks())
		{
			const UAnimGenOfflineGeneratorTrack* GeneratorTrack = Cast<UAnimGenOfflineGeneratorTrack>(Track);
			UMovieSceneControlRigParameterTrack* RigTrack = GeneratorTrack
				? Cast<UMovieSceneControlRigParameterTrack>(GeneratorTrack->AuthoringControlRigTrack) : nullptr;
			if (RigTrack && RigTrack->GetControlRig())
			{
				for (const FMovieSceneBinding& RigBinding : AsConst(*MovieScene).GetBindings())
				{
					if (RigBinding.GetTracks().Contains(RigTrack) &&
						(AnimationTargetBinding == Binding
							? IsBindingUnderCharacter(*MovieScene, RigBinding.GetObjectGuid(), Binding)
							: [&Sequencer, &AnimationTargetBinding, &RigBinding]()
							{
								USkeletalMeshComponent* MainMesh = nullptr;
								for (const TWeakObjectPtr<UObject>& Object : Sequencer.FindBoundObjects(
									AnimationTargetBinding, Sequencer.GetFocusedTemplateID()))
								{
									USkeletalMeshComponent* Component = Cast<USkeletalMeshComponent>(Object.Get());
									if (!Component || MainMesh)
									{
										return false;
									}
									MainMesh = Component;
								}
								return MainMesh && BindingTargetsComponent(Sequencer, RigBinding.GetObjectGuid(), *MainMesh);
							}()))
					{
						return RigTrack;
					}
				}
			}
		}
		return nullptr;
	}

	UMovieSceneControlRigParameterTrack* FAnimGenOfflineControlRigAuthoring::FindAvailableTrack(ISequencer& Sequencer, const FGuid& Binding)
	{
		if (UMovieSceneControlRigParameterTrack* ManagedTrack = FindTrack(Sequencer, Binding))
		{
			return ManagedTrack;
		}
		UMovieScene* MovieScene = GetMovieScene(Sequencer);
		if (MovieScene == nullptr || FAnimGenOfflineEditorHelpers::GetAnimationTargetBinding(Sequencer, Binding) != Binding)
		{
			return nullptr;
		}
		bool bHasGeneratorTrack = false;
		ForEachGeneratorTrack(MovieScene, Binding,
			[&bHasGeneratorTrack](const UAnimGenOfflineGeneratorTrack& GeneratorTrack)
			{
				bHasGeneratorTrack = true;
				return false;
			});
		if (!bHasGeneratorTrack)
		{
			return nullptr;
		}
		for (const FMovieSceneBinding& RigBinding : AsConst(*MovieScene).GetBindings())
		{
			if (!IsBindingUnderCharacter(*MovieScene, RigBinding.GetObjectGuid(), Binding))
			{
				continue;
			}
			for (UMovieSceneTrack* BoundTrack : RigBinding.GetTracks())
			{
				UMovieSceneControlRigParameterTrack* RigTrack = Cast<UMovieSceneControlRigParameterTrack>(BoundTrack);
				const UControlRig* Rig = RigTrack ? RigTrack->GetControlRig() : nullptr;
				if (Rig && !Rig->IsAdditive())
				{
					return RigTrack;
				}
			}
		}
		return nullptr;
	}

	bool FAnimGenOfflineControlRigAuthoring::IsManagedTrack(const UMovieSceneControlRigParameterTrack* Track)
	{
		bool bIsManaged = false;
		ForEachGeneratorTrack(Track ? Track->GetTypedOuter<UMovieScene>() : nullptr,
			[Track, &bIsManaged](const UAnimGenOfflineGeneratorTrack& GeneratorTrack)
				{
					bIsManaged = GeneratorTrack.AuthoringControlRigTrack == Track;
					return !bIsManaged;
				});
		return bIsManaged;
	}

	bool FAnimGenOfflineControlRigAuthoring::OwnsTrack(const UMovieSceneControlRigParameterTrack* Track)
	{
		bool bOwned = false;
		ForEachGeneratorTrack(Track ? Track->GetTypedOuter<UMovieScene>() : nullptr,
			[Track, &bOwned](const UAnimGenOfflineGeneratorTrack& GeneratorTrack)
			{
				if (GeneratorTrack.AuthoringControlRigTrack == Track)
				{
					bOwned = GeneratorTrack.bAuthoringControlRigTrackOwned;
					return false;
				}
				return true;
			});
		return bOwned;
	}

	bool FAnimGenOfflineControlRigAuthoring::IsPoseTrack(const UMovieSceneControlRigParameterTrack* Track)
	{
		const UControlRig* Rig = Track ? Track->GetControlRig() : nullptr;
		if (!Rig)
		{
			return false;
		}
		if (IsManagedTrack(Track))
		{
			return true;
		}
		if (!Track)
		{
			return false;
		}
		bool bExplicitCharacter = false;
		UMovieScene* OwningMovieScene = Track->GetTypedOuter<UMovieScene>();
		if (OwningMovieScene)
		{
			for (const FMovieSceneBinding& Binding : AsConst(*OwningMovieScene).GetBindings())
			{
				if (!Binding.GetTracks().Contains(Track))
				{
					continue;
				}
				bExplicitCharacter = VisitBindingAncestors(*OwningMovieScene, Binding.GetObjectGuid(),
					[OwningMovieScene](const FGuid& Candidate)
					{
						const FMovieSceneBinding* CharacterBinding = OwningMovieScene->FindBinding(Candidate);
						if (!CharacterBinding)
						{
							return false;
						}
						for (const UMovieSceneTrack* CharacterTrack : CharacterBinding->GetTracks())
						{
							const UAnimGenOfflineGeneratorTrack* GeneratorTrack = Cast<UAnimGenOfflineGeneratorTrack>(CharacterTrack);
							if (GeneratorTrack && GeneratorTrack->MainMeshBinding.IsValid())
							{
								return true;
							}
						}
						return false;
					});
				break;
			}
		}
		if (bExplicitCharacter || !Rig->IsAdditive())
		{
			return false;
		}
		if (Track == nullptr)
		{
			return false;
		}
		UMovieScene* MovieScene = Track->GetTypedOuter<UMovieScene>();
		if (MovieScene)
		{
			for (const FMovieSceneBinding& Binding : AsConst(*MovieScene).GetBindings())
			{
				if (!Binding.GetTracks().Contains(Track))
				{
					continue;
				}

				// A layered rig owned by a character that already has a managed authoring rig is that
				// character's own track, not a separate pose track.
				const bool bUnderManagedCharacter = VisitBindingAncestors(*MovieScene, Binding.GetObjectGuid(),
					[MovieScene](const FGuid& Candidate)
						{
							if (MovieScene == nullptr)
							{
								return false;
							}
							const FMovieSceneBinding* OwnerBinding = MovieScene->FindBinding(Candidate);
							if (OwnerBinding == nullptr)
							{
								return false;
							}
							for (const UMovieSceneTrack* OwnerTrack : OwnerBinding->GetTracks())
							{
								const UAnimGenOfflineGeneratorTrack* GeneratorTrack = Cast<UAnimGenOfflineGeneratorTrack>(OwnerTrack);
								if (GeneratorTrack && GeneratorTrack->AuthoringControlRigTrack)
								{
									return true;
								}
							}
							return false;
						});
				if (bUnderManagedCharacter)
				{
					return false;
				}
				break;
			}
		}
		return true;
	}

	bool FAnimGenOfflineControlRigAuthoring::IsChangingEvaluation()
	{
		return EvaluationChangeDepth > 0;
	}

	bool FAnimGenOfflineControlRigAuthoring::IsEditing(ISequencer& Sequencer, const FGuid& Binding)
	{
		const UMovieSceneControlRigParameterTrack* Track = FindAvailableTrack(Sequencer, Binding);
		return Track && !Track->IsEvalDisabled() && !IsEditingGeneratedPose(Sequencer, Binding);
	}

	bool FAnimGenOfflineControlRigAuthoring::IsEditingGeneratedPose(ISequencer& Sequencer, const FGuid& Binding)
	{
		const UAnimGenOfflineGeneratorTrack* Track = FindGeneratorTrack(Sequencer, Binding);
		return Track && Track->bEditingGeneratedPose;
	}

	bool FAnimGenOfflineControlRigAuthoring::IsCapturingLivePose(ISequencer& Sequencer, const FGuid& Binding)
	{
		return FindTrack(Sequencer, Binding) == nullptr || IsEditing(Sequencer, Binding) || IsEditingGeneratedPose(Sequencer, Binding);
	}

	bool FAnimGenOfflineControlRigAuthoring::BeginGeneratedPoseEdit(ISequencer& Sequencer,
		UAnimGenOfflineGeneratorSection& Section, FText& OutError)
	{
		if (!GetDefault<UAnimGenOfflineEditorSettings>()->IsPosingAllowedInViewMode())
		{
			OutError = LOCTEXT("ViewModePosingDisabled", "Switch to edit mode to pose the character, or enable Allow Posing in View Mode in the AnimGenOffline editor settings.");
			return false;
		}
		if (IsEditingGeneratedPose(Sequencer, Section.GetBindingGuid()))
		{
			return true;
		}
		FScopedTransaction Transaction(LOCTEXT("EditGeneratedPose", "Adjust Generated Pose"), GUndo == nullptr);
		if (!Section.IsActive() || IsEditing(Sequencer, Section.GetBindingGuid()) ||
			Sequencer.GetPlaybackStatus() == EMovieScenePlayerStatus::Playing ||
			!AddKeyFromGeneratedPose(Sequencer, Section, OutError, true))
		{
			Transaction.Cancel();
			return false;
		}
		UAnimGenOfflineGeneratorTrack* Track = FindGeneratorTrack(Sequencer, Section.GetBindingGuid());
		if (Track == nullptr)
		{
			OutError = LOCTEXT("MissingGeneratorTrack", "The generator track that owns this section could not be found.");
			Transaction.Cancel();
			return false;
		}
		Track->Modify();
		Track->bEditingGeneratedPose = true;
		Track->GeneratedPoseEditTime = Sequencer.GetLocalTime().Time;
		Track->GeneratedPoseEditSection = &Section;
		return true;
	}

	void FAnimGenOfflineControlRigAuthoring::FinishGeneratedPoseEdit(ISequencer& Sequencer, const FGuid& Binding)
	{
		if (IsEditingGeneratedPose(Sequencer, Binding))
		{
			SetEditingInternal(Sequencer, Binding, false, false);
		}
	}

	void FAnimGenOfflineControlRigAuthoring::UpdateGeneratedPoseEdit(ISequencer& Sequencer, const FGuid& Binding)
	{
		const UAnimGenOfflineGeneratorTrack* Track = FindGeneratorTrack(Sequencer, Binding);
		const UAnimGenOfflineGeneratorSection* Section = Track ? Cast<UAnimGenOfflineGeneratorSection>(Track->GeneratedPoseEditSection.Get()) : nullptr;
		const UMovieSceneTrack* SectionTrack = Section ? Section->GetTypedOuter<UMovieSceneTrack>() : nullptr;
		if (!IsChangingEvaluation() && Track && Track->bEditingGeneratedPose &&
			(!GetDefault<UAnimGenOfflineEditorSettings>()->IsPosingAllowedInViewMode() ||
			 !Section || !SectionTrack || !SectionTrack->HasSection(*Section) || !Section->IsActive() || !Section->GetAnimSequence() ||
			 Sequencer.GetLocalTime().Time != Track->GeneratedPoseEditTime ||
			 Sequencer.GetPlaybackStatus() == EMovieScenePlayerStatus::Playing || !Sequencer.IsAllowedToChange() ||
			 (!Track->AuthoringControlRigTrack || Track->AuthoringControlRigTrack->IsEvalDisabled())))
		{
			FinishGeneratedPoseEdit(Sequencer, Binding);
		}
	}

	bool FAnimGenOfflineControlRigAuthoring::UpdateGeneratedPoseControls(ISequencer& Sequencer,
		UAnimGenOfflineGeneratorSection& Section, TArray<FTransform>& PoseScratch, FText& OutError, FControlRigPoseImportState& ImportState)
	{
		if (!GetDefault<UAnimGenOfflineEditorSettings>()->IsPosingAllowedInViewMode())
		{
			return false;
		}
		if (!FAnimGenOfflineCharacterContext::ValidateFrameData(Section, Sequencer, Section.GetFrameData(), OutError))
		{
			return false;
		}
		UMovieSceneControlRigParameterTrack* Track = FindTrack(Sequencer, Section.GetBindingGuid());
		UControlRig* Rig = Track ? Track->GetControlRig() : nullptr;
		USkeletalMeshComponent* MeshComponent = FAnimGenOfflineEditorHelpers::FindSkeletalMeshComponent(&Section, Sequencer);
		if (!Track || !Rig || !CanTransferPose(Rig) || !MeshComponent || !MeshComponent->GetSkeletalMeshAsset() || !Section.GetAnimSequence() ||
			!Section.IsActive() || !Sequencer.IsAllowedToChange() || !Track->IsEvalDisabled(false) || Track->IsLocalEvalDisabled())
		{
			return false;
		}
		const FScopedEvaluationChange EvaluationGuard;
		TSharedPtr<IControlRigObjectBinding> RigObjectBinding = Rig->GetObjectBinding();
		if (!RigObjectBinding.IsValid())
		{
			Rig->SetObjectBinding(MakeShared<FControlRigObjectBinding>());
			RigObjectBinding = Rig->GetObjectBinding();
		}
		if (!RigObjectBinding.IsValid())
		{
			return false;
		}
		if (RigObjectBinding->GetBoundObject() != MeshComponent)
		{
			RigObjectBinding->BindToObject(MeshComponent);
			Rig->GetDataSourceRegistry()->RegisterDataSource(UControlRig::OwnerComponent, MeshComponent);
		}
		MeshComponent->HandleExistingParallelEvaluationTask(true, true);
		UseBoundMeshRestPose(*Rig);
		const bool bPostProcessDisabled = MeshComponent->GetDisablePostProcessBlueprint();
		const bool bHasPostProcess = !bPostProcessDisabled && MeshComponent->GetPostProcessInstance() != nullptr;
		if (bHasPostProcess)
		{
			MeshComponent->SetDisablePostProcessBlueprint(true);
		}
		MeshComponent->TickAnimation(0.0f, false);
		MeshComponent->RefreshBoneTransforms();
		PoseScratch = MeshComponent->GetComponentSpaceTransforms();
		if (bHasPostProcess)
		{
			MeshComponent->SetDisablePostProcessBlueprint(bPostProcessDisabled);
		}
		UMovieScene* MovieScene = GetMovieScene(Sequencer);
		if (MovieScene == nullptr)
		{
			return false;
		}
		bool bApplied = false;
		{
			const FScopedMovieSceneReadOnly ReadOnlyGuard(*MovieScene);
			bApplied = ApplyControlRigPose(*Rig, *MeshComponent->GetSkeletalMeshAsset(), PoseScratch, OutError, &ImportState);
		}
		if (bHasPostProcess)
		{
			MeshComponent->TickAnimation(0.0f, false);
			MeshComponent->RefreshBoneTransforms();
		}
		if (bApplied)
		{
			Rig->SetControlsVisible(true);
			MeshComponent->FinalizeBoneTransform();
		}
		return bApplied;
	}

	uint64 FAnimGenOfflineControlRigAuthoring::GetModeSerial(ISequencer& Sequencer, const FGuid& Binding)
	{
		uint64 Serial = 0;
		ForEachGeneratorTrack(GetMovieScene(Sequencer), Binding,
			[&Serial](const UAnimGenOfflineGeneratorTrack& GeneratorTrack)
				{
					Serial = FMath::Max(Serial, GeneratorTrack.ControlRigModeSerial);
					return true;
				});
		return Serial;
	}

	bool FAnimGenOfflineControlRigAuthoring::SetEditing(ISequencer& Sequencer, const FGuid& Binding, bool bEditing)
	{
		TArray<UAnimGenOfflineGeneratorSection*> CharacterSections;
		FAnimGenOfflineEditorHelpers::CollectAllGeneratorSectionsForBinding(Sequencer, Binding, CharacterSections);
		FText Error;
		for (const UAnimGenOfflineGeneratorSection* Section : CharacterSections)
		{
			if (Section && !FAnimGenOfflineCharacterContext::ValidateAnimationDrivers(*Section, Sequencer, Error))
			{
				return false;
			}
		}
		UMovieSceneControlRigParameterTrack* Track = FindAvailableTrack(Sequencer, Binding);
		UMovieScene* MovieScene = GetMovieScene(Sequencer);
		if (!Track || !MovieScene || !MovieScene->FindBinding(Binding) || !Sequencer.IsAllowedToChange() ||
			(bEditing && Track->IsLocalEvalDisabled()))
		{
			return false;
		}
		const FScopedTransaction Transaction(LOCTEXT("SwitchPoseSource", "Switch Control Rig Pose Source"), GUndo == nullptr);
		return AssociateExistingTrack(Sequencer, Binding) && SetEditingInternal(Sequencer, Binding, bEditing, true);
	}

	bool FAnimGenOfflineControlRigAuthoring::AssociateExistingTrack(ISequencer& Sequencer, const FGuid& Binding)
	{
		if (!Sequencer.IsAllowedToChange())
		{
			return false;
		}
		if (FindTrack(Sequencer, Binding))
		{
			return true;
		}
		UMovieSceneControlRigParameterTrack* Track = FindAvailableTrack(Sequencer, Binding);
		if (Track == nullptr)
		{
			return false;
		}
		const bool bEditing = !Track->IsEvalDisabled(false);
		UMovieScene* MovieScene = GetMovieScene(Sequencer);
		if ((bEditing && Track->IsLocalEvalDisabled()) || !MovieScene || !MovieScene->FindBinding(Binding))
		{
			return false;
		}
		AssociateTrack(Sequencer, Binding, Track);
		if (UControlRig* Rig = Track->GetControlRig())
		{
			Rig->SetControlsVisible(bEditing || (GetDefault<UAnimGenOfflineEditorSettings>()->IsPosingAllowedInViewMode() && CanTransferPose(Rig)));
		}
		return SetEditingInternal(Sequencer, Binding, bEditing, true);
	}

	struct FAnimGenOfflineControlRigCompatibilityValidator::FImplementation
	{
		FImplementation(UObject& LoadedRigAsset, USkeletalMesh& TargetMesh, bool bInRunAsync)
			: Asset(&LoadedRigAsset), Mesh(&TargetMesh), bRunAsync(bInRunAsync)
		{
			PropertyChangedHandle = FCoreUObjectDelegates::OnObjectPropertyChanged.AddRaw(this, &FImplementation::OnPropertyChanged);
			ObjectsReplacedHandle = FCoreUObjectDelegates::OnObjectsReplaced.AddRaw(this, &FImplementation::OnObjectsReplaced);
		}

		~FImplementation()
		{
			FCoreUObjectDelegates::OnObjectPropertyChanged.Remove(PropertyChangedHandle);
			FCoreUObjectDelegates::OnObjectsReplaced.Remove(ObjectsReplacedHandle);
		}

		bool IsObservedObject(const UObject* Object) const
		{
			return Object && (Object == Asset.Get() || Object == Mesh.Get() || Object == Skeleton.Get() ||
				Object == Hierarchy.Get() || Object == RigDefaults.Get() || Object == RigClass.Get());
		}

		void OnPropertyChanged(UObject* Object, FPropertyChangedEvent& Event)
		{
			bInputsChanged |= IsObservedObject(Object);
		}

		void OnObjectsReplaced(const TMap<UObject*, UObject*>& ReplacementObjects)
		{
			for (const TPair<UObject*, UObject*>& Replacement : ReplacementObjects)
			{
				if (IsObservedObject(Replacement.Key))
				{
					bInputsChanged = true;
					return;
				}
			}
		}

		void FailMetadata(const FText& Reason, bool bInvalidatedInputs = false)
		{
			HierarchyTask.Cancel();
			Error = Reason;
			bInvalidated = bInvalidatedInputs;
			BackwardsSolveSupport.Reset();
			HierarchyCompatibility.Reset();
			bComplete = true;
			bSuccessful = false;
			bMetadataUnavailable = true;
		}

		bool ReadMetadata(URigHierarchy*& OutHierarchy, bool& bOutHasBackwardsSolve, bool& bOutHasEvents)
		{
			UObject* LoadedAsset = Asset.Get();
			if (!LoadedAsset || !IsValid(LoadedAsset))
			{
				FailMetadata(LOCTEXT("RigMetadataAssetUnavailable", "The loaded Control Rig is no longer available. Select it again."));
				return false;
			}
			const FControlRigAssetStrongReference Reference(LoadedAsset);
			UControlRigRuntimeAsset* RuntimeAsset = Reference.GetControlRigAsset().Get();
			if (RuntimeAsset)
			{
				OutHierarchy = RuntimeAsset->GetHierarchy();
				const TArray<FName>& Events = RuntimeAsset->GetSupportedEventNames();
				bOutHasEvents = !Events.IsEmpty();
				bOutHasBackwardsSolve = Events.Contains(FRigUnit_InverseExecution::EventName);
				return true;
			}
			UClass* LoadedClass = Reference.GetBlueprintClass().Get();
			if (!LoadedClass || !LoadedClass->IsChildOf(UControlRig::StaticClass()) ||
				LoadedClass->HasAnyClassFlags(CLASS_Abstract | CLASS_Deprecated | CLASS_NewerVersionExists))
			{
				FailMetadata(LOCTEXT("RigMetadataClassUnavailable", "The loaded Control Rig has no current compiled class. Compile and save the rig, then select it again."));
				return false;
			}
			UControlRig* Defaults = Cast<UControlRig>(LoadedClass->GetDefaultObject(false));
			if (!Defaults)
			{
				FailMetadata(LOCTEXT("RigMetadataDefaultsUnavailable", "The Control Rig has no loaded defaults. Compile and save the rig, then select it again."));
				return false;
			}
			if (RigDefaults && (RigDefaults.Get() != Defaults || RigClass.Get() != LoadedClass))
			{
				FailMetadata(LOCTEXT("RigMetadataChanged", "The Control Rig changed during compatibility validation. Select it again."), true);
				return false;
			}
			RigClass.Reset(LoadedClass);
			RigDefaults.Reset(Defaults);
			OutHierarchy = Defaults->GetHierarchy();
			const TArray<FName>& Events = Defaults->GetSupportedEvents();
			bOutHasEvents = !Events.IsEmpty();
			bOutHasBackwardsSolve = Events.Contains(FRigUnit_InverseExecution::EventName);
			return true;
		}

		struct FHierarchySnapshot
		{
			TMap<FName, int32> MeshBoneIndices;
			TArray<FName> MeshBoneNames;
			TArray<int32> MeshParentIndices;
			TMap<FName, FRigElementKey> RigParents;
			TArray<FName> ImportedBones;
		};

		struct FHierarchyResult
		{
			bool bCompatible = false;
			FName MismatchedBone;
		};

		static FHierarchyResult CompareHierarchy(const FHierarchySnapshot& Snapshot, const std::atomic<bool>& bCanceled)
		{
			TBitArray<> CheckedParents(false, Snapshot.MeshBoneNames.Num());
			int32 NumMappedBones = 0;
			for (const FName ImportedBone : Snapshot.ImportedBones)
			{
				if (bCanceled.load(std::memory_order_relaxed))
				{
					return {};
				}
				const int32* MappedIndex = Snapshot.MeshBoneIndices.Find(ImportedBone);
				if (!MappedIndex)
				{
					continue;
				}
				++NumMappedBones;
				int32 MeshIndex = *MappedIndex;
				FName RigName = ImportedBone;
				while (MeshIndex != INDEX_NONE && !CheckedParents[MeshIndex])
				{
					if (bCanceled.load(std::memory_order_relaxed))
					{
						return {};
					}
					const FRigElementKey* RigParent = Snapshot.RigParents.Find(RigName);
					const int32 MeshParentIndex = Snapshot.MeshParentIndices[MeshIndex];
					if (!RigParent || (MeshParentIndex == INDEX_NONE ? RigParent->IsValid() :
						RigParent->Type != ERigElementType::Bone || RigParent->Name != Snapshot.MeshBoneNames[MeshParentIndex]))
					{
						return {false, RigName};
					}
					CheckedParents[MeshIndex] = true;
					MeshIndex = MeshParentIndex;
					RigName = RigParent->Name;
				}
			}
			return {NumMappedBones > 0, NAME_None};
		}

		void TickAsyncHierarchy(const URigHierarchy& CurrentHierarchy, const FReferenceSkeleton& ReferenceSkeleton, int32 MaximumOperations, double Deadline)
		{
			if (HierarchyTask.IsValid())
			{
				if (!HierarchyTask.IsReady())
				{
					return;
				}
				const FHierarchyResult Result = HierarchyTask.GetResult();
				HierarchyCompatibility = Result.bCompatible;
				bComplete = true;
				bSuccessful = Result.bCompatible && BackwardsSolveSupport.Get(false);
				if (!Result.MismatchedBone.IsNone())
				{
					Error = FText::Format(LOCTEXT("RigBoneMismatch", "Main Mesh does not match the Control Rig hierarchy at bone '{0}'."), FText::FromName(Result.MismatchedBone));
				}
				else if (!Result.bCompatible)
				{
					Error = LOCTEXT("NoCompatibleRigBones", "The selected Control Rig contains no imported bones from Main Mesh.");
				}
				else if (!BackwardsSolveSupport.Get(false))
				{
					Error = LOCTEXT("RigNeedsBackwardsSolve", "The selected Control Rig does not support Backwards Solve.");
				}
				return;
			}
			const TArray<FRigBoneElement*>& Bones = CurrentHierarchy.GetBoneElements();
			if (!HierarchySnapshot)
			{
				HierarchySnapshot = MakeUnique<FHierarchySnapshot>();
				HierarchySnapshot->MeshBoneIndices.Reserve(NumMeshBones);
				HierarchySnapshot->MeshBoneNames.Reserve(NumMeshBones);
				HierarchySnapshot->MeshParentIndices.Reserve(NumMeshBones);
				HierarchySnapshot->RigParents.Reserve(Bones.Num());
				HierarchySnapshot->ImportedBones.Reserve(Bones.Num());
			}
			int32 NumOperations = 0;
			while (SnapshotMeshIndex < NumMeshBones && NumOperations < MaximumOperations &&
				((NumOperations & 31) != 0 || FPlatformTime::Seconds() < Deadline))
			{
				const FName BoneName = ReferenceSkeleton.GetBoneName(SnapshotMeshIndex);
				HierarchySnapshot->MeshBoneIndices.Add(BoneName, SnapshotMeshIndex);
				HierarchySnapshot->MeshBoneNames.Add(BoneName);
				HierarchySnapshot->MeshParentIndices.Add(ReferenceSkeleton.GetParentIndex(SnapshotMeshIndex));
				++SnapshotMeshIndex;
				++NumOperations;
			}
			while (SnapshotRigIndex < Bones.Num() && NumOperations < MaximumOperations &&
				((NumOperations & 31) != 0 || FPlatformTime::Seconds() < Deadline))
			{
				const FRigBoneElement* Bone = Bones[SnapshotRigIndex++];
				++NumOperations;
				if (!Bone)
				{
					continue;
				}
				const FRigElementKey BoneKey = Bone->GetKey();
				HierarchySnapshot->RigParents.Add(BoneKey.Name, CurrentHierarchy.GetFirstParent(BoneKey));
				if (Bone->BoneType == ERigBoneType::Imported)
				{
					HierarchySnapshot->ImportedBones.Add(BoneKey.Name);
				}
			}
			if (SnapshotMeshIndex == NumMeshBones && SnapshotRigIndex == Bones.Num())
			{
				HierarchyTask.Start([Snapshot = MoveTemp(*HierarchySnapshot)](const std::atomic<bool>& bCanceled)
				{
					return CompareHierarchy(Snapshot, bCanceled);
				}, TEXT("AnimGenOffline_RigHierarchyWorker"));
				HierarchySnapshot.Reset();
			}
		}

		void Tick(int32 MaximumOperations, double MaximumSeconds)
		{
			const double Deadline = FPlatformTime::Seconds() + FMath::Max(MaximumSeconds, 0.0);
			if ((bComplete && !bInitialized) || MaximumOperations <= 0)
			{
				return;
			}
			USkeletalMesh* TargetMesh = Mesh.Get();
			if (!TargetMesh || !IsValid(TargetMesh) || bInputsChanged)
			{
				FailMetadata(LOCTEXT("RigCompatibilityInputsChanged", "The character or Control Rig changed during compatibility validation. Select the character again."), true);
				return;
			}
			if (TargetMesh->IsCompiling())
			{
				if (bInitialized)
				{
					FailMetadata(LOCTEXT("RigCompatibilityMeshChanged", "Main Mesh is rebuilding. Select the character again after the mesh finishes compiling."), true);
				}
				return;
			}
			URigHierarchy* CurrentHierarchy = nullptr;
			bool bHasBackwardsSolve = false;
			bool bHasEvents = false;
			if (!ReadMetadata(CurrentHierarchy, bHasBackwardsSolve, bHasEvents))
			{
				return;
			}
			if (bInitialized && BackwardsSolveSupport.IsSet() && BackwardsSolveSupport.GetValue() != bHasBackwardsSolve)
			{
				FailMetadata(LOCTEXT("RigEventsChanged", "Control Rig events changed during validation. Check the rig again."), true);
				return;
			}
			BackwardsSolveSupport = bHasEvents ? TOptional<bool>(bHasBackwardsSolve) : TOptional<bool>();
			if (!CurrentHierarchy || !bHasEvents)
			{
				FailMetadata(LOCTEXT("RigCompatibilityMetadataIncomplete", "Control Rig compatibility cannot be checked from its loaded hierarchy and events. Compile and save the rig, then select it again."), bInitialized);
				BackwardsSolveSupport = bHasEvents ? TOptional<bool>(bHasBackwardsSolve) : TOptional<bool>();
				return;
			}
			const FReferenceSkeleton& ReferenceSkeleton = TargetMesh->GetRefSkeleton();
			USkeleton* CurrentSkeleton = TargetMesh->GetSkeleton();
			if (!bInitialized)
			{
				Hierarchy.Reset(CurrentHierarchy);
				Skeleton = CurrentSkeleton;
				SkeletonGuid = CurrentSkeleton ? CurrentSkeleton->GetGuid() : FGuid();
				TopologyVersion = CurrentHierarchy->GetTopologyVersion();
				NumMeshBones = ReferenceSkeleton.GetNum();
				if (!bRunAsync)
				{
					ValidatedParents.Init(false, NumMeshBones);
				}
				bInitialized = true;
			}
			if (CurrentHierarchy != Hierarchy.Get() || CurrentHierarchy->GetTopologyVersion() != TopologyVersion ||
				CurrentSkeleton != Skeleton.Get() || ReferenceSkeleton.GetNum() != NumMeshBones ||
				(CurrentSkeleton && CurrentSkeleton->GetGuid() != SkeletonGuid))
			{
				FailMetadata(LOCTEXT("RigCompatibilityTopologyChanged", "Main Mesh or Control Rig hierarchy changed during compatibility validation. Select the character again."), true);
				return;
			}
			if (bComplete)
			{
				return;
			}
			if (bRunAsync)
			{
				TickAsyncHierarchy(*CurrentHierarchy, ReferenceSkeleton, MaximumOperations, Deadline);
				return;
			}
			const TArray<FRigBoneElement*>& Bones = CurrentHierarchy->GetBoneElements();
			int32 NumOperations = 0;
			while (NumOperations < MaximumOperations &&
				((NumOperations & 31) != 0 || FPlatformTime::Seconds() < Deadline))
			{
				++NumOperations;
				if (MeshBoneIndex != INDEX_NONE)
				{
					if (ValidatedParents[MeshBoneIndex])
					{
						MeshBoneIndex = INDEX_NONE;
						continue;
					}
					const FRigElementKey RigParent = CurrentHierarchy->GetFirstParent(RigBoneKey);
					const int32 MeshParentIndex = ReferenceSkeleton.GetParentIndex(MeshBoneIndex);
					const bool bParentsMatch = MeshParentIndex == INDEX_NONE ? !RigParent.IsValid() :
						RigParent.Type == ERigElementType::Bone && RigParent.Name == ReferenceSkeleton.GetBoneName(MeshParentIndex);
					if (!bParentsMatch)
					{
						Error = FText::Format(LOCTEXT("RigBoneMismatch", "Main Mesh does not match the Control Rig hierarchy at bone '{0}'."), FText::FromName(RigBoneKey.Name));
						HierarchyCompatibility = false;
						bComplete = true;
						return;
					}
					ValidatedParents[MeshBoneIndex] = true;
					RigBoneKey = RigParent;
					MeshBoneIndex = MeshParentIndex;
					continue;
				}
				if (RigBoneIndex >= Bones.Num())
				{
					bComplete = true;
					HierarchyCompatibility = NumMappedBones > 0;
					bSuccessful = HierarchyCompatibility.GetValue() && bHasBackwardsSolve;
					if (!HierarchyCompatibility.GetValue())
					{
						Error = LOCTEXT("NoCompatibleRigBones", "The selected Control Rig contains no imported bones from Main Mesh.");
					}
					else if (!bHasBackwardsSolve)
					{
						Error = LOCTEXT("RigNeedsBackwardsSolve", "The selected Control Rig does not support Backwards Solve.");
					}
					return;
				}
				const FRigBoneElement* Bone = Bones[RigBoneIndex++];
				if (!Bone || Bone->BoneType != ERigBoneType::Imported)
				{
					continue;
				}
				MeshBoneIndex = ReferenceSkeleton.FindBoneIndex(Bone->GetKey().Name);
				if (MeshBoneIndex != INDEX_NONE)
				{
					++NumMappedBones;
					RigBoneKey = Bone->GetKey();
				}
			}
		}

		void Cancel()
		{
			bComplete = true;
			bSuccessful = false;
			bMetadataUnavailable = false;
			Asset.Reset();
			Mesh.Reset();
			Hierarchy.Reset();
			RigDefaults.Reset();
			RigClass.Reset();
			ValidatedParents.Reset();
			HierarchySnapshot.Reset();
			HierarchyTask.Cancel();
			BackwardsSolveSupport.Reset();
			HierarchyCompatibility.Reset();
			Error = LOCTEXT("RigCompatibilityCanceled", "Control Rig compatibility validation was canceled.");
		}

		TStrongObjectPtr<UObject> Asset;
		TStrongObjectPtr<USkeletalMesh> Mesh;
		TStrongObjectPtr<URigHierarchy> Hierarchy;
		TStrongObjectPtr<UControlRig> RigDefaults;
		TStrongObjectPtr<UClass> RigClass;
		TWeakObjectPtr<USkeleton> Skeleton;
		TOptional<bool> BackwardsSolveSupport;
		TOptional<bool> HierarchyCompatibility;
		TBitArray<> ValidatedParents;
		TUniquePtr<FHierarchySnapshot> HierarchySnapshot;
		TAnimGenOfflineValidationTask<FHierarchyResult> HierarchyTask;
		int32 SnapshotMeshIndex = 0;
		int32 SnapshotRigIndex = 0;
		bool bRunAsync = false;
		FRigElementKey RigBoneKey;
		FGuid SkeletonGuid;
		FText Error;
		FDelegateHandle PropertyChangedHandle;
		FDelegateHandle ObjectsReplacedHandle;
		uint32 TopologyVersion = 0;
		int32 NumMeshBones = 0;
		int32 RigBoneIndex = 0;
		int32 MeshBoneIndex = INDEX_NONE;
		int32 NumMappedBones = 0;
		bool bInitialized = false;
		bool bInputsChanged = false;
		bool bComplete = false;
		bool bSuccessful = false;
		bool bMetadataUnavailable = false;
		bool bInvalidated = false;
	};

	FAnimGenOfflineControlRigCompatibilityValidator::FAnimGenOfflineControlRigCompatibilityValidator(UObject& LoadedRigAsset, USkeletalMesh& Mesh, bool bRunAsync)
		: Implementation(MakeUnique<FImplementation>(LoadedRigAsset, Mesh, bRunAsync))
	{
		check(IsInGameThread());
	}

	FAnimGenOfflineControlRigCompatibilityValidator::~FAnimGenOfflineControlRigCompatibilityValidator() = default;

	void FAnimGenOfflineControlRigCompatibilityValidator::Tick(int32 MaximumOperations, double MaximumSeconds)
	{
		TRACE_CPUPROFILER_EVENT_SCOPE(AnimGenOffline_RigCompatibilityTick);
		check(IsInGameThread());
		Implementation->Tick(MaximumOperations, MaximumSeconds);
	}

	bool FAnimGenOfflineControlRigCompatibilityValidator::MatchesInputs(const UObject& LoadedRigAsset, const USkeletalMesh& Mesh) const
	{
		return Implementation->Asset.Get() == &LoadedRigAsset && Implementation->Mesh.Get() == &Mesh;
	}

	void FAnimGenOfflineControlRigCompatibilityValidator::Cancel()
	{
		check(IsInGameThread());
		Implementation->Cancel();
	}

	bool FAnimGenOfflineControlRigCompatibilityValidator::IsComplete() const
	{
		return Implementation->bComplete;
	}

	bool FAnimGenOfflineControlRigCompatibilityValidator::IsSuccessful() const
	{
		return Implementation->bSuccessful;
	}

	bool FAnimGenOfflineControlRigCompatibilityValidator::IsMetadataUnavailable() const
	{
		return Implementation->bMetadataUnavailable;
	}

	bool FAnimGenOfflineControlRigCompatibilityValidator::IsInvalidated() const
	{
		return Implementation->bInvalidated;
	}

	TOptional<bool> FAnimGenOfflineControlRigCompatibilityValidator::GetBackwardsSolveSupport() const
	{
		return Implementation->BackwardsSolveSupport;
	}

	TOptional<bool> FAnimGenOfflineControlRigCompatibilityValidator::GetHierarchyCompatibility() const
	{
		return Implementation->HierarchyCompatibility;
	}

	const FText& FAnimGenOfflineControlRigCompatibilityValidator::GetError() const
	{
		return Implementation->Error;
	}

	bool FAnimGenOfflineControlRigAuthoring::ValidateRigForMesh(const FSoftObjectPath& RigPath,
		USkeletalMesh& Mesh, FText& OutError)
	{
		OutError = FText::GetEmpty();
		if (RigPath.IsNull())
		{
			return true;
		}
		const FControlRigAssetStrongReference Reference(RigPath.TryLoad());
		if (!Reference.IsValid())
		{
			OutError = LOCTEXT("InvalidRig", "The selected Control Rig could not be loaded.");
			return false;
		}
		const URigHierarchy* Hierarchy = Reference.GetDefaultHierarchy();
		const TArray<FName>& SupportedEvents = Reference.GetSupportedEvents();
		if (Hierarchy && SupportedEvents.Contains(FRigUnit_InverseExecution::EventName))
		{
			return ValidateRigHierarchy(Hierarchy, SupportedEvents, Mesh, OutError);
		}
		const TStrongObjectPtr<UControlRig> RigGuard(Reference.CreateInstance(GetTransientPackage(), NAME_None, RF_Transient));
		const UControlRig* Rig = RigGuard.Get();
		if (!Rig)
		{
			OutError = LOCTEXT("InvalidRig", "The selected Control Rig could not be loaded.");
			return false;
		}
		return ValidateRigHierarchy(Rig->GetHierarchy(), Rig->GetSupportedEvents(), Mesh, OutError);
	}

	bool FAnimGenOfflineControlRigAuthoring::IsRigReferenceAllowed(const UMovieSceneSequence* Sequence,
		const FSoftObjectPath& RigPath, FText& OutError)
	{
		OutError = FText::GetEmpty();
		const ULevelSequence* LevelSequence = Cast<ULevelSequence>(Sequence);
		UObject* RigAsset = RigPath.ResolveObject();
		if (LevelSequence == nullptr || RigAsset == nullptr)
		{
			return true;
		}
		const FControlRigAssetStrongReference Reference(RigAsset);
		FString ReferenceError;
		if (!Reference.IsValid() || UControlRigSequencerEditorLibrary::IsControlRigReferenceAllowed(LevelSequence, Reference, ReferenceError))
		{
			return true;
		}
		OutError = FText::Format(LOCTEXT("RigReferenceRefused", "Sequence '{0}' cannot use Control Rig '{1}'. {2}."),
			FText::FromString(LevelSequence->GetName()), FText::FromString(RigPath.GetAssetName()), FText::FromString(ReferenceError));
		return false;
	}

	bool FAnimGenOfflineControlRigAuthoring::AdoptTrack(ISequencer& Sequencer, const FGuid& Binding,
		UMovieSceneControlRigParameterTrack& Track, FText& OutError)
	{
		OutError = FText::GetEmpty();
		UMovieScene* MovieScene = GetMovieScene(Sequencer);
		UControlRig* Rig = Track.GetControlRig();
		if (!MovieScene || !Sequencer.IsAllowedToChange() || !Rig || Rig->IsAdditive())
		{
			OutError = LOCTEXT("CannotAdoptRig", "Select a writable body Control Rig track to adopt.");
			return false;
		}
		if (UMovieSceneControlRigParameterTrack* Existing = FindTrack(Sequencer, Binding))
		{
			if (Existing == &Track)
			{
				return true;
			}
			OutError = LOCTEXT("AlreadyAssociatedRig", "This character already has an associated Control Rig.");
			return false;
		}
		TArray<UAnimGenOfflineGeneratorSection*> Sections;
		FAnimGenOfflineEditorHelpers::CollectAllGeneratorSectionsForBinding(Sequencer, Binding, Sections);
		if (Sections.IsEmpty() || !Sections[0] || !Sections[0]->HasExplicitMainMesh())
		{
			OutError = LOCTEXT("AdoptionNeedsMainMesh", "Configure Main Mesh before adopting a Control Rig.");
			return false;
		}
		FAnimGenOfflineCharacterContext Context;
		if (!FAnimGenOfflineCharacterContext::Resolve(*Sections[0], Sequencer, Context, OutError))
		{
			return false;
		}
		USkeletalMeshComponent* MainMesh = Context.MainMesh.Get();
		USkeletalMesh* Mesh = Context.Mesh.Get();
		if (!MainMesh || !Mesh)
		{
			return false;
		}
		bool bTargetsMainMesh = false;
		for (const FMovieSceneBinding& Candidate : AsConst(*MovieScene).GetBindings())
		{
			if (Candidate.GetTracks().Contains(&Track))
			{
				bTargetsMainMesh = BindingTargetsComponent(Sequencer, Candidate.GetObjectGuid(), *MainMesh);
				break;
			}
		}
		TArray<FName> SupportedEvents = Rig->GetSupportedEvents();
		if (Rig->IsA<UFKControlRig>())
		{
			SupportedEvents.AddUnique(FRigUnit_InverseExecution::EventName);
		}
		if (!bTargetsMainMesh || !ValidateRigHierarchy(Rig->GetHierarchy(), SupportedEvents, *Mesh, OutError))
		{
			if (OutError.IsEmpty())
			{
				OutError = LOCTEXT("AdoptWrongMesh", "The selected Control Rig must resolve only to this character's Main Mesh.");
			}
			return false;
		}
		if (!ValidateSourceActivation(Sequencer, Binding, true, OutError, &Track))
		{
			return false;
		}
		const FScopedTransaction Transaction(LOCTEXT("AdoptRig", "Adopt Character Control Rig"), GUndo == nullptr);
		AssociateTrack(Sequencer, Binding, &Track, false);
		const bool bEditing = !Track.IsEvalDisabled(false);
		ForEachGeneratorTrack(MovieScene, Binding,
			[bEditing](UAnimGenOfflineGeneratorTrack& GeneratorTrack)
			{
				GeneratorTrack.SetEvalDisabled(bEditing);
				GeneratorTrack.MarkAsChanged();
				return true;
			});
		Sequencer.NotifyMovieSceneDataChanged(EMovieSceneDataChangeType::TrackValueChanged);
		return true;
	}

	bool FAnimGenOfflineControlRigAuthoring::SetEditingInternal(ISequencer& Sequencer, const FGuid& Binding,
		bool bEditing, bool bTransact)
	{
		UMovieSceneControlRigParameterTrack* Track = FindTrack(Sequencer, Binding);
		if (!Track || (bTransact && !Sequencer.IsAllowedToChange()) || (bEditing && Track->IsLocalEvalDisabled()))
		{
			return false;
		}
		UMovieScene* MovieScene = GetMovieScene(Sequencer);
		const FMovieSceneBinding* ObjectBinding = MovieScene ? MovieScene->FindBinding(Binding) : nullptr;
		if (ObjectBinding == nullptr)
		{
			return false;
		}
		FText ActivationError;
		if (!ValidateSourceActivation(Sequencer, Binding, bEditing, ActivationError))
		{
			UE_LOGF(LogAnimGenOffline, Warning, "%ls", *ActivationError.ToString());
			return false;
		}
		bool bSourcesMatch = Track->IsEvalDisabled(false) == !bEditing && !IsEditingGeneratedPose(Sequencer, Binding);
		for (const UMovieSceneTrack* BoundTrack : ObjectBinding->GetTracks())
		{
			if (BoundTrack->IsA<UAnimGenOfflineGeneratorTrack>())
			{
				bSourcesMatch &= BoundTrack->IsEvalDisabled(false) == bEditing;
			}
		}
		UAnimGenOfflineGeneratorTrack* TransformSources = FindActorTransformSources(MovieScene, Binding);
		UMovieScene3DTransformTrack* AuthoringTransformTrack = TransformSources ? TransformSources->AuthoringTransformTrack.Get() : nullptr;
		UMovieScene3DTransformTrack* GeneratedTransformTrack = TransformSources ? TransformSources->GeneratedTransformTrack.Get() : nullptr;
		if (TransformSources != nullptr && AuthoringTransformTrack != nullptr && GeneratedTransformTrack != nullptr)
		{
			bSourcesMatch &= AuthoringTransformTrack->IsEvalDisabled(false)
				== (!bEditing || TransformSources->bAuthoringTransformEvalDisabled);
			bSourcesMatch &= GeneratedTransformTrack->IsEvalDisabled(false) == bEditing;
		}
		if (bSourcesMatch)
		{
			return true;
		}
		const FScopedEvaluationChange EvaluationGuard;
		const FScopedTransaction Transaction(LOCTEXT("SwitchPoseSource", "Switch Control Rig Pose Source"), bTransact && GUndo == nullptr);
		if (bTransact)
		{
			Track->Modify();
		}
		Track->SetEvalDisabled(!bEditing);
		Track->MarkAsChanged();
		if (UControlRig* ControlRig = Track->GetControlRig())
		{
			ControlRig->SetControlsVisible(bEditing || (GetDefault<UAnimGenOfflineEditorSettings>()->IsPosingAllowedInViewMode() && CanTransferPose(ControlRig)));
		}
		if (TransformSources != nullptr && AuthoringTransformTrack != nullptr && GeneratedTransformTrack != nullptr)
		{
			if (bTransact)
			{
				AuthoringTransformTrack->Modify();
				GeneratedTransformTrack->Modify();
			}
			AuthoringTransformTrack->SetEvalDisabled(!bEditing || TransformSources->bAuthoringTransformEvalDisabled);
			GeneratedTransformTrack->SetEvalDisabled(bEditing);
			AuthoringTransformTrack->MarkAsChanged();
			GeneratedTransformTrack->MarkAsChanged();
			UpdateActorTransformTrajectoryVisibility(*TransformSources);
		}
		for (UMovieSceneTrack* BoundTrack : ObjectBinding->GetTracks())
		{
			if (UAnimGenOfflineGeneratorTrack* GeneratorTrack = Cast<UAnimGenOfflineGeneratorTrack>(BoundTrack))
			{
				if (bTransact)
				{
					GeneratorTrack->Modify();
				}
				GeneratorTrack->bEditingGeneratedPose = false;
				GeneratorTrack->GeneratedPoseEditSection.Reset();
				GeneratorTrack->SetEvalDisabled(bEditing);
				GeneratorTrack->MarkAsChanged();
				++GeneratorTrack->ControlRigModeSerial;
			}
		}
		Sequencer.NotifyMovieSceneDataChanged(EMovieSceneDataChangeType::TrackValueChanged);
		Sequencer.ForceEvaluate();

		// When the evaluation above made Sequencer initialize the rig, its controls are built for the character again, and one
		// more evaluation puts the keyed values back that the construction reset.
		UControlRig* EditedRig = bEditing ? Track->GetControlRig() : nullptr;
		if (EditedRig != nullptr && UseBoundMeshRestPose(*EditedRig))
		{
			Sequencer.ForceEvaluate();

			// A rig can need a second evaluation after its keyed values arrive before each of its bones lands.
			EditedRig->Evaluate_AnyThread();
			if (URigHierarchy* EditedHierarchy = EditedRig->GetHierarchy())
			{
				ResolveRigTransforms(*EditedHierarchy);
			}
		}
		return true;
	}

	bool FAnimGenOfflineControlRigAuthoring::Setup(ISequencer& Sequencer, const FGuid& Binding,
		const FSoftObjectPath& RigPath, FText& OutError, bool bReplaceEmptyRigTracks, bool bValidateCompatibility)
	{
		TRACE_CPUPROFILER_EVENT_SCOPE(AnimGenOffline_SetupCharacterControlRig);
		OutError = FText::GetEmpty();
		TArray<UAnimGenOfflineGeneratorSection*> CharacterSections;
		FAnimGenOfflineEditorHelpers::CollectAllGeneratorSectionsForBinding(Sequencer, Binding, CharacterSections);
		for (const UAnimGenOfflineGeneratorSection* Section : CharacterSections)
		{
			if (Section && !FAnimGenOfflineCharacterContext::ValidateAnimationDrivers(*Section, Sequencer, OutError))
			{
				return false;
			}
		}
		if (FindTrack(Sequencer, Binding))
		{
			return true;
		}
		ULevelSequence* Sequence = Cast<ULevelSequence>(Sequencer.GetFocusedMovieSceneSequence());
		if (!Sequence || !Sequencer.IsAllowedToChange())
		{
			OutError = LOCTEXT("ReadOnly", "A writable Level Sequence is required.");
			return false;
		}
		UMovieScene* MovieScene = Sequence->GetMovieScene();
		if (MovieScene == nullptr)
		{
			OutError = LOCTEXT("MissingMovieScene", "The Level Sequence must contain a Movie Scene.");
			return false;
		}
		const FGuid AnimationBinding = FAnimGenOfflineEditorHelpers::GetAnimationTargetBinding(Sequencer, Binding);
		const bool bExplicitTarget = AnimationBinding != Binding;
		TArray<UMovieSceneControlRigParameterTrack*> Tracks;
		FAnimGenOfflineEditorHelpers::FindControlRigTracksForBinding(Sequencer, Binding, Tracks);
		for (const UMovieSceneControlRigParameterTrack* Track : Tracks)
		{
			if (!bExplicitTarget && Track && Track->GetControlRig() && Track->GetControlRig()->IsAdditive())
			{
				OutError = LOCTEXT("LegacyRig", "A persistent Control Rig cannot be set up while an additive Control Rig track is present.");
				return false;
			}
		}
		FControlRigAssetStrongReference Reference{TSubclassOf<UControlRig>(UFKControlRig::StaticClass())};
		if (!RigPath.IsNull())
		{
			Reference = FControlRigAssetStrongReference(RigPath.TryLoad());
			if (!Reference.IsValid())
			{
				OutError = LOCTEXT("InvalidRig", "The selected Control Rig could not be loaded.");
				return false;
			}
		}
		UMovieSceneControlRigParameterTrack* Track = nullptr;
		for (UMovieSceneControlRigParameterTrack* ExistingTrack : Tracks)
		{
			if (ExistingTrack && ExistingTrack->GetControlRig() && !ExistingTrack->GetControlRig()->IsAdditive() && Reference.IsSourceOf(ExistingTrack->GetControlRig()))
			{
				Track = ExistingTrack;
				break;
			}
		}

		// Reusing a track adds no asset reference, so only a new track has to pass the sequence's reference rules.
		if (Track == nullptr && !IsRigReferenceAllowed(Sequence, RigPath, OutError))
		{
			return false;
		}
		if (!AnimationBinding.IsValid())
		{
			OutError = LOCTEXT("AmbiguousRigTarget", "The character has inconsistent Main Mesh bindings. Add the character again before adding a Control Rig.");
			return false;
		}
		if (bExplicitTarget)
		{
			for (const UMovieSceneControlRigParameterTrack* ExistingTrack : Tracks)
			{
				const UControlRig* ExistingRig = ExistingTrack ? ExistingTrack->GetControlRig() : nullptr;
				if (ExistingTrack && !IsManagedTrack(ExistingTrack) && (!ExistingRig || !ExistingRig->IsAdditive()))
				{
					OutError = FText::Format(LOCTEXT("UnownedRigConflict", "Main Mesh already has an unowned Control Rig track '{0}'. Explicitly adopt it before authoring generated animation."), ExistingTrack->GetDisplayName());
					return false;
				}
			}
			if (bValidateCompatibility && !RigPath.IsNull())
			{
				USkeletalMeshComponent* TargetComponent = nullptr;
				for (const TWeakObjectPtr<UObject>& Object : Sequencer.FindBoundObjects(AnimationBinding, Sequencer.GetFocusedTemplateID()))
				{
					TargetComponent = Cast<USkeletalMeshComponent>(Object.Get());
				}
				USkeletalMesh* Mesh = TargetComponent ? TargetComponent->GetSkeletalMeshAsset() : nullptr;
				if (!Mesh || !ValidateRigForMesh(RigPath, *Mesh, OutError))
				{
					return false;
				}
			}
		}
		FString RigCharacterIdentity;
		UAnimGenOfflineGeneratorSection* RigSource = CharacterSections.IsEmpty() ? nullptr : CharacterSections[0];
		if (bExplicitTarget && (!RigSource || !FAnimGenOfflineCharacterContext::GetIdentity(*RigSource, Sequencer, RigCharacterIdentity, OutError)))
		{
			return false;
		}
		const FScopedEvaluationChange EvaluationGuard;
		const FScopedTransaction Transaction(LOCTEXT("SetupRig", "Set Up Control Rig"));
		const bool bCreatedRig = Track == nullptr;
		if (!Track)
		{
			Track = UControlRigSequencerEditorLibrary::AddControlRigToBinding(Sequence, Reference, AnimationBinding, nullptr, false, nullptr);
		}
		if (!Track)
		{
			OutError = LOCTEXT("CreateFailed", "The Control Rig track could not be created.");
			return false;
		}
		if (bReplaceEmptyRigTracks && !bExplicitTarget)
		{
			for (UMovieSceneControlRigParameterTrack* ExistingTrack : Tracks)
			{
				if (ExistingTrack == Track)
				{
					continue;
				}
				bool bHasKeys = false;
				for (UMovieSceneSection* ExistingSection : ExistingTrack->GetAllSections())
				{
					for (const FMovieSceneChannelEntry& Entry : ExistingSection->GetChannelProxy().GetAllEntries())
					{
						for (FMovieSceneChannel* Channel : Entry.GetChannels())
						{
							bHasKeys |= Channel->GetNumKeys() != 0;
						}
					}
				}
				if (!bHasKeys)
				{
					MovieScene->Modify();
					MovieScene->RemoveTrack(*ExistingTrack);
				}
			}
			Sequencer.NotifyMovieSceneDataChanged(EMovieSceneDataChangeType::MovieSceneStructureItemRemoved);
		}
		AssociateTrack(Sequencer, Binding, Track);
		UControlRig* ControlRig = Track->GetControlRig();
		TArray<UAnimGenOfflineGeneratorSection*> GeneratorSections;
		FAnimGenOfflineEditorHelpers::CollectAllGeneratorSectionsForBinding(Sequencer, Binding, GeneratorSections);
		if (ControlRig != nullptr && !GeneratorSections.IsEmpty())
		{
			if (USkeletalMeshComponent* MeshComponent = FAnimGenOfflineEditorHelpers::FindSkeletalMeshComponent(GeneratorSections[0], Sequencer))
			{
				TSharedPtr<IControlRigObjectBinding> RigObjectBinding = ControlRig->GetObjectBinding();
				if (!RigObjectBinding.IsValid())
				{
					ControlRig->SetObjectBinding(MakeShared<FControlRigObjectBinding>());
					RigObjectBinding = ControlRig->GetObjectBinding();
				}
				if (!RigObjectBinding.IsValid())
				{
					OutError = LOCTEXT("MissingRigObjectBinding", "The Control Rig object binding could not be created.");
					return false;
				}
				RigObjectBinding->BindToObject(MeshComponent);
				ControlRig->GetDataSourceRegistry()->RegisterDataSource(UControlRig::OwnerComponent, MeshComponent);
				if (!ControlRig->IsA<UFKControlRig>() && (bCreatedRig || bReplaceEmptyRigTracks))
				{
					ControlRig->SetBoneInitialTransformsFromSkeletalMeshComponent(MeshComponent, true);
					ControlRig->RequestConstruction();
					ControlRig->Evaluate_AnyThread();
					if (URigHierarchy* SolvedHierarchy = ControlRig->GetHierarchy())
					{
						ResolveRigTransforms(*SolvedHierarchy);
					}
				}

				if (UFKControlRig* FKRig = Cast<UFKControlRig>(ControlRig))
				{
					URigHierarchy* Hierarchy = FKRig->GetHierarchy();
					if (Hierarchy != nullptr && Hierarchy->GetControlElements().IsEmpty())
					{
						FKRig->Initialize();
						FKRig->SetApplyMode(EControlRigFKRigExecuteMode::Replace);
					}
				}
			}
		}
		Track->Modify();
		Track->SetEvalDisabled(false);
		Sequencer.NotifyMovieSceneDataChanged(EMovieSceneDataChangeType::MovieSceneStructureItemAdded);
		Sequencer.ForceEvaluate();
		for (UMovieSceneSection* TrackSection : Track->GetAllSections())
		{
			if (UMovieSceneControlRigParameterSection* RigSection = Cast<UMovieSceneControlRigParameterSection>(TrackSection);
				RigSection && RigSection->ControlChannelMap.IsEmpty())
			{
				// Recreating rewrites the mask, the control channel map and the parameter channels, and
				// neither this call nor SetControlRig self-modifies, so undo needs the section recorded.
				RigSection->Modify();
				RigSection->RecreateWithThisControlRig(ControlRig, true);
			}
		}
		if (bExplicitTarget && RigSource)
		{
			for (UMovieSceneSection* RigSection : Track->GetAllSections())
			{
				if (RigSection)
				{
					RigSection->Modify();
					UAnimGenOfflineCharacterCondition::Install(*RigSection, *RigSource, RigCharacterIdentity, false);
				}
			}
		}
		Track->SetEvalDisabled(true);
		Sequencer.NotifyMovieSceneDataChanged(EMovieSceneDataChangeType::MovieSceneStructureItemAdded);
		Sequencer.ForceEvaluate();
		if (ControlRig != nullptr)
		{
			ControlRig->SetControlsVisible(GetDefault<UAnimGenOfflineEditorSettings>()->IsPosingAllowedInViewMode() && CanTransferPose(ControlRig));
		}
		return true;
	}

	namespace
	{
		// Fills the poses a keying pass applies from the stored target poses of the section, one per tick. They stay in world
		// space under an identity component transform, which the keying pass rebases onto the authoring component.
		bool BuildStoredTargetPoses(const UAnimGenOfflineGeneratorSection& Section, const UMovieScene& MovieScene,
			const USkeletalMeshComponent& MeshComponent, TConstArrayView<FFrameNumber> Ticks, TArray<FCapturedPose>& OutPoses, FText& OutError)
		{
			const UAnimGenOfflinePoseGenerator* Generator = Section.GetPoseGenerator();
			const USkeletalMesh* Mesh = MeshComponent.GetSkeletalMeshAsset();
			if (!Generator || !Mesh || !Section.HasStartFrame() || !Section.HasEndFrame())
			{
				OutError = LOCTEXT("StoredPoseNeedsCharacter", "A pose generator, a skeletal mesh and a closed section range are required to write stored target poses.");
				return false;
			}
			const FAnimGenOfflineTargetPoseData& Data = Section.GetTargetPoseData();
			const FReferenceSkeleton& Skeleton = Mesh->GetRefSkeleton();
			const int32 NumBones = Skeleton.GetNum();
			bool bFitsSkeleton = NumBones > 0 && Data.BoneNames.Num() == NumBones;
			for (int32 BoneIndex = 0; bFitsSkeleton && BoneIndex < NumBones; ++BoneIndex)
			{
				bFitsSkeleton = Data.BoneNames[BoneIndex] == Skeleton.GetBoneName(BoneIndex);
			}
			if (!bFitsSkeleton)
			{
				OutError = LOCTEXT("StoredPoseSkeletonMismatch", "The stored target poses do not fit the skeleton of the character.");
				return false;
			}

			TArray<FFrameNumber> GridTicks;
			FAnimGenOfflineHelpers::GenerateFrameNumbers(Section.GetRange(), Generator->GetModelFrameRate(), MovieScene.GetTickResolution(), GridTicks);
			OutPoses.Reset();
			OutPoses.SetNum(Ticks.Num());
			for (int32 PoseIndex = 0; PoseIndex < Ticks.Num(); ++PoseIndex)
			{
				const int32 FrameIndex = GridTicks.IndexOfByKey(Ticks[PoseIndex]);
				const FAnimGenOfflineTargetPoseKeyframe* Keyframe = FrameIndex == INDEX_NONE ? nullptr : Data.PoseKeyframes.FindByPredicate(
					[FrameIndex](const FAnimGenOfflineTargetPoseKeyframe& Candidate)
					{
						return Candidate.FrameIndex == FrameIndex;
					});
				if (!Keyframe || Keyframe->BonePositions.Num() != NumBones || Keyframe->BoneRotations.Num() != NumBones)
				{
					OutError = LOCTEXT("MissingStoredPose", "A frame has no stored target pose that could be written to the Control Rig.");
					return false;
				}
				FCapturedPose& Pose = OutPoses[PoseIndex];
				Pose.Tick = Ticks[PoseIndex];
				Pose.ComponentTransform = FTransform::Identity;
				Pose.ComponentSpaceTransforms.SetNumUninitialized(NumBones);
				for (int32 BoneIndex = 0; BoneIndex < NumBones; ++BoneIndex)
				{
					Pose.ComponentSpaceTransforms[BoneIndex] = FTransform(FQuat(Keyframe->BoneRotations[BoneIndex]), FVector(Keyframe->BonePositions[BoneIndex]));
				}
			}
			return true;
		}
	}

	bool FAnimGenOfflineControlRigAuthoring::KeyGeneratedPoses(ISequencer& Sequencer,
		UAnimGenOfflineGeneratorSection& Section, TConstArrayView<FFrameNumber> Ticks,
		bool bOnlyUnkeyedFrames, FText& OutError)
	{
		return KeyPoses(Sequencer, Section, Ticks, bOnlyUnkeyedFrames, false, OutError);
	}

	bool FAnimGenOfflineControlRigAuthoring::KeyStoredTargetPoses(ISequencer& Sequencer, UAnimGenOfflineGeneratorSection& Section,
		TConstArrayView<FFrameNumber> Ticks, FText& OutError, TArray<double>* OutMaxPositionErrors)
	{
		OutError = FText::GetEmpty();
		if (OutMaxPositionErrors)
		{
			OutMaxPositionErrors->Reset();
		}
		if (Ticks.IsEmpty())
		{
			return true;
		}

		// These rig keys mirror stored data. The evaluation change keeps the edit mode and the rig listener from reading them as a
		// repose, and the notify inside it lets the listener take the new keys into its snapshots.
		const FScopedControlRigPoseSource AuthoringSource(Sequencer, Section.GetBindingGuid(), EControlRigPoseSource::Authored);
		if (!KeyPoses(Sequencer, Section, Ticks, false, true, OutError))
		{
			if (OutError.IsEmpty())
			{
				OutError = LOCTEXT("CannotKeyStoredPoses", "The stored target poses could not be written to the Control Rig.");
			}
			return false;
		}
		Sequencer.NotifyMovieSceneDataChanged(EMovieSceneDataChangeType::TrackValueChanged);
		if (!OutMaxPositionErrors)
		{
			return true;
		}

		// Reads back what the rig now produces at each tick, which is what a later capture from the rig would store.
		USkeletalMeshComponent* MeshComponent = FAnimGenOfflineEditorHelpers::FindSkeletalMeshComponent(&Section, Sequencer);
		const UMovieScene* MovieScene = GetMovieScene(Sequencer);
		TArray<FCapturedPose> StoredPoses;
		TArray<FCapturedPose> RigPoses;
		FText MeasureError;
		if (!MeshComponent || !MovieScene || !BuildStoredTargetPoses(Section, *MovieScene, *MeshComponent, Ticks, StoredPoses, MeasureError)
			|| !CapturePoses(Sequencer, Section, *MeshComponent, Ticks, RigPoses, MeasureError) || RigPoses.Num() != StoredPoses.Num())
		{
			return true;
		}
		OutMaxPositionErrors->Reserve(StoredPoses.Num());
		for (int32 PoseIndex = 0; PoseIndex < StoredPoses.Num(); ++PoseIndex)
		{
			const FCapturedPose& StoredPose = StoredPoses[PoseIndex];
			const FCapturedPose& RigPose = RigPoses[PoseIndex];
			const int32 NumBones = FMath::Min(StoredPose.ComponentSpaceTransforms.Num(), RigPose.ComponentSpaceTransforms.Num());
			double MaxDistance = 0.0;
			for (int32 BoneIndex = 0; BoneIndex < NumBones; ++BoneIndex)
			{
				const FVector RigPosition = RigPose.ComponentTransform.TransformPosition(RigPose.ComponentSpaceTransforms[BoneIndex].GetTranslation());
				MaxDistance = FMath::Max(MaxDistance, FVector::Dist(RigPosition, StoredPose.ComponentSpaceTransforms[BoneIndex].GetTranslation()));
			}
			OutMaxPositionErrors->Add(MaxDistance);
		}
		return true;
	}

	bool FAnimGenOfflineControlRigAuthoring::KeyPoses(ISequencer& Sequencer,
		UAnimGenOfflineGeneratorSection& Section, TConstArrayView<FFrameNumber> Ticks,
		bool bOnlyUnkeyedFrames, bool bFromStoredTargets, FText& OutError)
	{
		FAnimGenOfflineGenerationTiming Timing(bFromStoredTargets ? TEXT("StoredPoseKeying") : TEXT("GeneratedPoseKeying"));
		OutError = FText::GetEmpty();
		UMovieScene* MovieScene = GetMovieScene(Sequencer);
		if (!MovieScene)
		{
			OutError = LOCTEXT("MissingPoseMovieScene", "The focused sequence must contain a Movie Scene before importing poses.");
			return false;
		}

		// Stored poses belong to the character as it is now. Generated poses belong to the character the animation was made for.
		const auto ValidateCharacter = [&Section, &Sequencer, bFromStoredTargets](FText& OutValidationError)
		{
			return bFromStoredTargets
				? FAnimGenOfflineCharacterContext::ValidateAnimationDrivers(Section, Sequencer, OutValidationError)
				: FAnimGenOfflineCharacterContext::ValidateFrameData(Section, Sequencer, Section.GetFrameData(), OutValidationError);
		};
		FString CharacterIdentity = Section.GetFrameData().CharacterIdentity;
		if (!ValidateCharacter(OutError)
			|| (bFromStoredTargets && !FAnimGenOfflineCharacterContext::GetIdentity(Section, Sequencer, CharacterIdentity, OutError)))
		{
			return false;
		}
		UMovieSceneControlRigParameterTrack* Track = FindTrack(Sequencer, Section.GetBindingGuid());
		UControlRig* Rig = Track ? Track->GetControlRig() : nullptr;
		USkeletalMeshComponent* MeshComponent = FAnimGenOfflineEditorHelpers::FindSkeletalMeshComponent(&Section, Sequencer);
		if (!Sequencer.IsAllowedToChange() || !Track || !Rig || !CanTransferPose(Rig) || !MeshComponent ||
			!MeshComponent->GetSkeletalMeshAsset() || Track->IsLocalEvalDisabled())
		{
			OutError = LOCTEXT("CannotTransferFrames", "An editable Control Rig with a compatible backward solve is required.");
			return false;
		}
		TArray<FFrameNumber> UnkeyedTicks;
		UnkeyedTicks.Reserve(Ticks.Num());
		TSet<FFrameNumber> UnkeyedTickSet;
		UnkeyedTickSet.Reserve(Ticks.Num());
		TArray<FRigControlElement*> Controls;
		TArray<FKeyHandle> Handles;
		for (FFrameNumber Tick : Ticks)
		{
			bool bHasKey = false;
			if (bOnlyUnkeyedFrames)
			{
				for (UMovieSceneSection* TrackSection : Track->GetAllSections())
				{
					if (UMovieSceneControlRigParameterSection* RigSection = Cast<UMovieSceneControlRigParameterSection>(TrackSection))
					{
						FAnimGenOfflineEditorHelpers::VisitAnimatableControlChannels(*RigSection, Controls,
							[Tick, &Handles, &bHasKey](FMovieSceneChannel& Channel)
							{
								Handles.Reset();
								Channel.GetKeys(TRange<FFrameNumber>(Tick, Tick + 1), nullptr, &Handles);
								bHasKey |= !Handles.IsEmpty();
							});
					}
				}
			}
			if (!bHasKey)
			{
				bool bAlreadyCollected = false;
				UnkeyedTickSet.Add(Tick, &bAlreadyCollected);
				if (!bAlreadyCollected)
				{
					UnkeyedTicks.Add(Tick);
				}
			}
		}
		if (UnkeyedTicks.IsEmpty())
		{
			return true;
		}
		UMovieSceneControlRigParameterSection* ExplicitRigSection = nullptr;
		FFrameNumber FirstTick = UnkeyedTicks[0];
		FFrameNumber LastTick = FirstTick;
		for (FFrameNumber Tick : UnkeyedTicks)
		{
			FirstTick = FMath::Min(FirstTick, Tick);
			LastTick = FMath::Max(LastTick, Tick);
		}
		TRange<FFrameNumber> KeyRange(TRangeBound<FFrameNumber>::Inclusive(FirstTick), TRangeBound<FFrameNumber>::Inclusive(LastTick));
		const bool bOwnsRig = OwnsTrack(Track);
		if (Section.HasExplicitMainMesh())
		{
			if (bOwnsRig)
			{
				ExplicitRigSection = Cast<UMovieSceneControlRigParameterSection>(Track->GetSectionToKey());
				const UAnimGenOfflineCharacterCondition* Condition = ExplicitRigSection ? Cast<UAnimGenOfflineCharacterCondition>(ExplicitRigSection->ConditionContainer.Condition) : nullptr;
				if (!ExplicitRigSection || ExplicitRigSection->IsLocked() || !ExplicitRigSection->IsActive() ||
					!Condition || Condition->RequiresGeneratedAnimation() || Condition->GetExpectedIdentity() != CharacterIdentity)
				{
					OutError = LOCTEXT("NoCompatibleRigSection", "Choose an editable Control Rig section captured for this Main Mesh configuration before baking poses.");
					return false;
				}
			}
			else
			{
				for (UMovieSceneSection* TrackSection : Track->GetAllSections())
				{
					UMovieSceneControlRigParameterSection* Candidate = Cast<UMovieSceneControlRigParameterSection>(TrackSection);
					const UAnimGenOfflineCharacterCondition* Condition = Candidate ? Cast<UAnimGenOfflineCharacterCondition>(Candidate->ConditionContainer.Condition) : nullptr;
					if (Candidate && !Candidate->IsLocked() && Candidate->IsActive() && Condition && Condition->IsForSource(Section) &&
						!Condition->RequiresGeneratedAnimation() && Condition->GetExpectedIdentity() == CharacterIdentity)
					{
						ExplicitRigSection = Candidate;
						KeyRange = TRange<FFrameNumber>::Hull(KeyRange, Candidate->GetRange());
						break;
					}
				}
			}
		}
		if (!ValidateAdoptedKeyRanges(*Track, KeyRange, ExplicitRigSection, OutError))
		{
			return false;
		}
		const FScopedEvaluationChange EvaluationGuard;
		TArray<FCapturedPose> Poses;
		if (bFromStoredTargets)
		{
			if (!BuildStoredTargetPoses(Section, *MovieScene, *MeshComponent, UnkeyedTicks, Poses, OutError))
			{
				return false;
			}
		}
		else
		{
			const FScopedControlRigPoseSource Source(Sequencer, Section.GetBindingGuid(), EControlRigPoseSource::Generated);
			if (!CapturePoses(Sequencer, Section, *MeshComponent, UnkeyedTicks, Poses, OutError))
			{
				if (OutError.IsEmpty())
				{
					OutError = LOCTEXT("CannotCaptureFrames", "The generated poses could not be evaluated.");
				}
				return false;
			}
		}
		Timing.RecordStage(TEXT("CaptureGeneratedPoses"));
		const FFrameTime OriginalTime = Sequencer.GetLocalTime().Time;
		const FScopedControlRigPoseSource AuthoringSource(Sequencer, Section.GetBindingGuid(), EControlRigPoseSource::Authored);
		for (FCapturedPose& Pose : Poses)
		{
			Sequencer.SetLocalTimeDirectly(Pose.Tick);
			Sequencer.ForceEvaluate();
			MeshComponent = FAnimGenOfflineEditorHelpers::FindSkeletalMeshComponent(&Section, Sequencer);
			if (!MeshComponent || !ValidateCharacter(OutError))
			{
				return false;
			}
			const FTransform AuthoringComponentTransform = MeshComponent->GetComponentTransform();
			if (bFromStoredTargets)
			{
				// Stored poses carry no scale. Giving them the scale of the component keeps the rebased bones at unit scale.
				for (FTransform& BoneTransform : Pose.ComponentSpaceTransforms)
				{
					BoneTransform.SetScale3D(AuthoringComponentTransform.GetScale3D());
				}
			}
			RebaseControlRigPose(Pose.ComponentSpaceTransforms, Pose.ComponentTransform, AuthoringComponentTransform);
		}
		TArray<UMovieSceneControlRigParameterTrack*> PoseTracks;
		if (!Section.HasExplicitMainMesh())
		{
			FAnimGenOfflineEditorHelpers::FindControlRigTracksForBinding(Sequencer, Section.GetBindingGuid(), PoseTracks);
			PoseTracks.AddUnique(Track);
		}
		int32 NumSections = 0;
		for (const UMovieSceneControlRigParameterTrack* PoseTrack : PoseTracks)
		{
			if (PoseTrack == nullptr)
			{
				continue;
			}
			NumSections += PoseTrack->GetAllSections().Num();
		}
		TArray<FControlRigSectionKeyBackup> Backups;
		Backups.Reserve(NumSections + (ExplicitRigSection ? 1 : 0));
		for (UMovieSceneControlRigParameterTrack* PoseTrack : PoseTracks)
		{
			if (!PoseTrack || !IsPoseTrack(PoseTrack))
			{
				continue;
			}
			for (UMovieSceneSection* TrackSection : PoseTrack->GetAllSections())
			{
				if (UMovieSceneControlRigParameterSection* RigSection = Cast<UMovieSceneControlRigParameterSection>(TrackSection))
				{
					Backups.Emplace(*RigSection);
				}
			}
		}
		if (ExplicitRigSection)
		{
			Backups.Emplace(*ExplicitRigSection);
		}
		FScopedTransaction Transaction(LOCTEXT("KeyGeneratedFrames", "Key Generated Poses"), GUndo == nullptr);
		TMap<FName, TWeakObjectPtr<UMovieSceneSection>> OriginalSectionsToKey = Track->GetSectionToKeyPerControl();
		TUniquePtr<FControlRigParameterTrackSectionToKeyRestore> RestoreKeyTarget = MakeUnique<FControlRigParameterTrackSectionToKeyRestore>(
			Track, Track->GetSectionToKey(), OriginalSectionsToKey);
		bool bCreatedRigSection = false;
		bool bSucceeded = false;
		ON_SCOPE_EXIT
		{
			if (!bSucceeded)
			{
				for (FControlRigSectionKeyBackup& Backup : Backups)
				{
					Backup.Restore();
				}
				if (bCreatedRigSection && ExplicitRigSection)
				{
					Track->UMovieSceneTrack::RemoveSection(*ExplicitRigSection);
					Track->MarkAsChanged();
					Sequencer.NotifyMovieSceneDataChanged(EMovieSceneDataChangeType::MovieSceneStructureItemRemoved);
				}
				Transaction.Cancel();
			}
		};
		if (Section.HasExplicitMainMesh())
		{
			if (!ExplicitRigSection)
			{
				Track->Modify();
				ExplicitRigSection = Cast<UMovieSceneControlRigParameterSection>(Track->CreateNewSection());
				if (!ExplicitRigSection)
				{
					return false;
				}
				ExplicitRigSection->SetBlendType(EMovieSceneBlendType::Override);
				ExplicitRigSection->RecreateWithThisControlRig(Rig, true);
				int32 RowIndex = 0;
				int32 Priority = 0;
				for (const UMovieSceneSection* ExistingSection : Track->GetAllSections())
				{
					if (ExistingSection)
					{
						RowIndex = FMath::Max(RowIndex, ExistingSection->GetRowIndex() + 1);
						Priority = FMath::Max(Priority, ExistingSection->GetOverlapPriority() + 1);
					}
				}
				ExplicitRigSection->SetRowIndex(RowIndex);
				ExplicitRigSection->SetOverlapPriority(Priority);
				UAnimGenOfflineCharacterCondition::Install(*ExplicitRigSection, Section, CharacterIdentity, false);
				Track->UMovieSceneTrack::AddSection(*ExplicitRigSection);
				bCreatedRigSection = true;
			}
			ExplicitRigSection->Modify();
			ExplicitRigSection->SetRange(bOwnsRig ? TRange<FFrameNumber>::Hull(ExplicitRigSection->GetRange(), KeyRange) : KeyRange);
			Sequencer.NotifyMovieSceneDataChanged(EMovieSceneDataChangeType::MovieSceneStructureItemAdded);
		}
		for (const FCapturedPose& Pose : Poses)
		{
			Sequencer.SetLocalTimeDirectly(Pose.Tick);
			Sequencer.ForceEvaluate();
			MeshComponent = FAnimGenOfflineEditorHelpers::FindSkeletalMeshComponent(&Section, Sequencer);
			if (!MeshComponent || !MeshComponent->GetSkeletalMeshAsset() || !ValidateCharacter(OutError))
			{
				return false;
			}
			TSharedPtr<IControlRigObjectBinding> ObjectBinding = Rig->GetObjectBinding();
			if (!ObjectBinding)
			{
				Rig->SetObjectBinding(MakeShared<FControlRigObjectBinding>());
				ObjectBinding = Rig->GetObjectBinding();
			}
			if (!ObjectBinding)
			{
				return false;
			}
			if (ObjectBinding->GetBoundObject() != MeshComponent)
			{
				ObjectBinding->BindToObject(MeshComponent);
				Rig->GetDataSourceRegistry()->RegisterDataSource(UControlRig::OwnerComponent, MeshComponent);
			}
			if (UseBoundMeshRestPose(*Rig))
			{
				// Controls the import does not write keep what Sequencer evaluates for them, which the construction reset.
				Sequencer.ForceEvaluate();
			}
			bool bApplied = false;
			{
				const FScopedMovieSceneReadOnly ReadOnlyGuard(*MovieScene);
				bApplied = ApplyControlRigPose(*Rig, *MeshComponent->GetSkeletalMeshAsset(), Pose.ComponentSpaceTransforms, OutError);
			}
			if (!bApplied)
			{
				Sequencer.SetLocalTimeDirectly(OriginalTime);
				return false;
			}
			if (ExplicitRigSection)
			{
				FAnimGenOfflineEditorHelpers::RecordControlRigPose(Sequencer, *ExplicitRigSection, Pose.Tick);
			}
			else if (!FAnimGenOfflineEditorHelpers::KeyAllControlRigControls(Sequencer, Section.GetBindingGuid(), Pose.Tick, Rig))
			{
				Sequencer.SetLocalTimeDirectly(OriginalTime);
				OutError = LOCTEXT("NoSectionForFrames", "No editable Control Rig section was found at this frame.");
				return false;
			}
		}
		RestoreKeyTarget.Reset();
		if (ExplicitRigSection && !bOwnsRig)
		{
			Track->Modify();
			Track->SetSectionToKey(ExplicitRigSection);
		}
		bSucceeded = true;
		Sequencer.SetLocalTimeDirectly(OriginalTime);
		return true;
	}

	bool FAnimGenOfflineControlRigAuthoring::AddKeyFromGeneratedPose(ISequencer& Sequencer,
		UAnimGenOfflineGeneratorSection& Section, FText& OutError, bool bBeginEditing)
	{
		FAnimGenOfflineGenerationTiming Timing(TEXT("AddGeneratedPoseKey"));
		OutError = FText::GetEmpty();
		UMovieSceneControlRigParameterTrack* Track = FindAvailableTrack(Sequencer, Section.GetBindingGuid());
		UControlRig* Rig = Track ? Track->GetControlRig() : nullptr;
		USkeletalMeshComponent* MeshComponent = FAnimGenOfflineEditorHelpers::FindSkeletalMeshComponent(&Section, Sequencer);
		UAnimGenOfflinePoseGenerator* Generator = Section.GetPoseGenerator();
		FFrameNumber GridTick;
		TOptional<FFrameNumber> ExistingTick;
		TOptional<FFrameNumber> MergedTick;
		if (!Sequencer.IsAllowedToChange() || !CanTransferPose(Rig) || !MeshComponent || !Generator ||
			!Generator->GetTargetPoseChannel() || !Section.GetAnimSequence() ||
			!FindTargetPoseKeyAtPlayhead(Sequencer, Section, *Generator->GetTargetPoseChannel(), GridTick, ExistingTick, MergedTick))
		{
			OutError = LOCTEXT("CannotCapture", "A generated frame, an editable Control Rig, and a compatible backward solve are required.");
			return false;
		}
		TArray<FGeneratorTrackAssociationBackup, TInlineAllocator<4>> AssociationBackups;
		struct FTrackEvaluationBackup
		{
			TWeakObjectPtr<UMovieSceneTrack> Track;
			bool bEvalDisabled;
		};
		TArray<FTrackEvaluationBackup, TInlineAllocator<4>> EvaluationBackups;
		const bool bControlsVisible = Rig && Rig->GetControlsVisible();
		const bool bHadAssociation = FindTrack(Sequencer, Section.GetBindingGuid()) != nullptr;
		if (!bHadAssociation)
		{
			ForEachGeneratorTrack(GetMovieScene(Sequencer), Section.GetBindingGuid(),
				[&AssociationBackups](UAnimGenOfflineGeneratorTrack& GeneratorTrack)
				{
					AssociationBackups.Emplace(GeneratorTrack);
					return true;
				});
			const auto BackupEvaluation = [&EvaluationBackups](UMovieSceneTrack* SourceTrack)
			{
				if (SourceTrack)
				{
					EvaluationBackups.Add({SourceTrack, SourceTrack->IsEvalDisabled(false)});
				}
			};
			BackupEvaluation(Track);
			ForEachGeneratorTrack(GetMovieScene(Sequencer), Section.GetBindingGuid(),
				[&BackupEvaluation](UAnimGenOfflineGeneratorTrack& GeneratorTrack)
				{
					BackupEvaluation(GeneratorTrack.AuthoringTransformTrack.Get());
					BackupEvaluation(GeneratorTrack.GeneratedTransformTrack.Get());
					return true;
				});
		}
		const bool bStartedTransaction = GUndo == nullptr;
		FScopedTransaction Transaction(LOCTEXT("AddGeneratedKey", "Add CR key from generated pose"), bStartedTransaction);
		bool bSucceeded = false;
		ON_SCOPE_EXIT
		{
			if (!bSucceeded)
			{
				for (const FGeneratorTrackAssociationBackup& Backup : AssociationBackups)
				{
					Backup.Restore();
				}
				for (const FTrackEvaluationBackup& Backup : EvaluationBackups)
				{
					if (UMovieSceneTrack* SourceTrack = Backup.Track.Get())
					{
						SourceTrack->SetEvalDisabled(Backup.bEvalDisabled);
						SourceTrack->MarkAsChanged();
					}
				}
				for (const FGeneratorTrackAssociationBackup& Backup : AssociationBackups)
				{
					UpdateActorTransformTrajectoryVisibility(Backup.Track);
				}
				if (!bHadAssociation && Rig)
				{
					Rig->SetControlsVisible(bControlsVisible);
					Sequencer.NotifyMovieSceneDataChanged(EMovieSceneDataChangeType::TrackValueChanged);
					Sequencer.ForceEvaluate();
				}
				if (bStartedTransaction)
				{
					Transaction.Cancel();
				}
			}
		};
		if (!AssociateExistingTrack(Sequencer, Section.GetBindingGuid()))
		{
			OutError = LOCTEXT("CannotAssociateRig", "The existing Control Rig could not be connected to the generated animation track.");
			return false;
		}
		const FScopedControlRigPoseSource AuthoringSource(Sequencer, Section.GetBindingGuid(),
			bBeginEditing ? EControlRigPoseSource::Current : EControlRigPoseSource::Authored);
		{
			const FScopedEvaluationChange EvaluationGuard;
			if (!KeyGeneratedPoses(Sequencer, Section, MakeArrayView(&GridTick, 1), false, OutError))
			{
				return false;
			}
			if (bBeginEditing)
			{
				SetEditing(Sequencer, Section.GetBindingGuid(), true);
			}
			Sequencer.SetLocalTimeDirectly(GridTick);
			Sequencer.ForceEvaluate();
		}
		Timing.RecordStage(TEXT("ImportAndKeyRig"));
		bool bAddedTargetKey = false;
		const UAnimGenOfflineGeneratorTrack* GeneratorTrack = Section.GetTypedOuter<UAnimGenOfflineGeneratorTrack>();
		if (GeneratorTrack)
		{
			TArray<FAnimGenOfflinePoseTargetChannel> TargetChannels;
			Generator->GetPoseTargetChannels(TargetChannels);
			for (const FAnimGenOfflinePoseTargetChannel& TargetChannel : TargetChannels)
			{
				if (TargetChannel.Channel && GeneratorTrack->ShouldAutoKeyChannel(TargetChannel.Id))
				{
					bAddedTargetKey |= AddPoseTargetChannelKeyAtPlayhead(Sequencer, Section, TargetChannel.Id);
				}
			}
		}
		Timing.RecordStage(TEXT("AddTargetPoseKey"));
		if (bAddedTargetKey)
		{
			Section.MarkTargetPoseTickForRecapture(MergedTick.Get(GridTick));
			Section.SetNeedsRegenerate(true);
			ReconcileTargetPoses(Sequencer, Section, ETargetSampleMode::Full, false, true);
		}
		Timing.RecordStage(TEXT("ReconcileTargetPoses"));
		bSucceeded = true;
		Sequencer.NotifyMovieSceneDataChanged(EMovieSceneDataChangeType::TrackValueChanged);
		return true;
	}

	void FAnimGenOfflineControlRigAuthoring::CompleteGeneration(ISequencer& Sequencer,
		UAnimGenOfflineGeneratorSection& Section, bool bViewResult, uint64 ExpectedModeSerial)
	{
		if (FindTrack(Sequencer, Section.GetBindingGuid()))
		{
			if (bViewResult && GetModeSerial(Sequencer, Section.GetBindingGuid()) == ExpectedModeSerial)
			{
				SetEditing(Sequencer, Section.GetBindingGuid(), false);
			}
		}
	}
}

#undef LOCTEXT_NAMESPACE
