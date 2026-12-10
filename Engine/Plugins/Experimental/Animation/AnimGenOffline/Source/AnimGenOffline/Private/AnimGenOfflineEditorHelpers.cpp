// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AnimGenOfflineEditorHelpers.h"
#include "UObject/StrongObjectPtr.h"
#include "AnimGenOfflineCharacterContext.h"
#include "AnimGenOfflineCharacterSource.h"
#include "AnimGenOfflineCharacterCondition.h"
#include "AnimGenOfflineCharacterFavorite.h"
#include "AnimatedRange.h"
#include "MovieSceneBindingReferences.h"
#include "MovieSceneSpawnRegister.h"
#include "AnimGenOfflineRegistry.h"
#include "UniversalObjectLocator.h"
#include "Evaluation/Blending/MovieSceneBlendType.h"
#include "AnimGenOfflineMovementSource.h"
#include "AnimGenOfflineActorTransformSources.h"
#include "AnimGenOfflineControlRigAuthoring.h"
#include "AnimGenOfflineHelpers.h"
#include "AnimGenOfflineEditorSettings.h"
#include "AnimGenOfflineGenerationManager.h"
#include "AnimGenOfflineGeneratorSection.h"
#include "AnimGenOfflineGeneratorChangeReport.h"
#include "AnimGenOfflineModule.h"
#include "AnimGenOfflineGeneratorTrack.h"
#include "Misc/StringBuilder.h"
#include "AnimGenOfflinePoseGenerator.h"
#include "AnimGenOfflineRetargeting.h"
#include "AnimGenOfflineSplineActor.h"
#include "AnimGenOfflineTrajectoryGenerator.h"
#include "AnimGenOfflineLog.h"
#include "AnimGenOfflinePoseGeneratorEditor.h"
#include "LevelSequence.h"
#include "MovieScene.h"
#include "MovieScenePossessable.h"
#include "MovieSceneAnimationMixerTrack.h"
#include "MovieSceneCommonHelpers.h"
#include "MovieSceneToolHelpers.h"
#include "MovieSceneFolder.h"
#include "Tracks/MovieScene3DTransformTrack.h"
#include "Tracks/MovieSceneFloatTrack.h"
#include "Tracks/MovieSceneSpawnTrack.h"
#include "Tracks/MovieScene3DAttachTrack.h"
#include "Tracks/MovieScene3DConstraintTrack.h"
#include "Sections/MovieScene3DAttachSection.h"
#include "Sections/MovieScene3DConstraintSection.h"
#include "Sections/MovieScene3DTransformSection.h"
#include "Sections/MovieSceneFloatSection.h"
#include "Sections/MovieSceneBoolSection.h"
#include "CineCameraRigRail.h"
#include "CineSplineComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Components/SceneComponent.h"
#include "Components/SplineComponent.h"
#include "ComponentReregisterContext.h"
#include "GameFramework/Actor.h"
#include "Engine/SkeletalMesh.h"
#include "Engine/World.h"
#include "Animation/Skeleton.h"
#include "Animation/AnimSequence.h"
#include "Animation/AnimBoneCompressionSettings.h"
#include "ISequencer.h"
#include "ILevelSequenceEditorToolkit.h"
#include "LevelSequenceEditorBlueprintLibrary.h"
#include "Misc/ScopeExit.h"
#include "Misc/ScopedSlowTask.h"
#include "ScopedTransaction.h"
#include "MVVM/Views/SOutlinerView.h"
#include "MVVM/ViewModels/ObjectBindingModel.h"
#include "MVVM/ObjectBindingModelStorageExtension.h"
#include "MVVM/FolderModelStorageExtension.h"
#include "MVVM/ViewModels/FolderModel.h"
#include "MVVM/ViewModels/SequencerEditorViewModel.h"
#include "Framework/Notifications/NotificationManager.h"
#include "Logging/MessageLog.h"
#include "CameraRig_Rail.h"
#include "AssetRegistry/AssetRegistryModule.h"
#include "ContentBrowserModule.h"
#include "IContentBrowserSingleton.h"
#include "Modules/ModuleManager.h"
#include "UObject/Class.h"
#include "UObject/TopLevelAssetPath.h"
#include "UObject/UnrealType.h"
#include "Retargeter/IKRetargeter.h"
#include "Retargeter/IKRetargetProcessor.h"
#include "Rig/IKRigDefinition.h"
#include "Animation/AnimData/IAnimationDataModel.h"
#include "ControlRig.h"
#include "ControlRigAssetReference.h"
#include "Rigs/FKControlRig.h"
#include "Units/Execution/RigUnit_BeginExecution.h"
#include "Rigs/RigHierarchy.h"
#include "Sequencer/MovieSceneControlRigParameterTrack.h"
#include "Sequencer/MovieSceneControlRigParameterSection.h"
#include "Tools/EvaluateSequencerTools.h"
#include "Channels/MovieSceneChannelProxy.h"
#include "Channels/MovieSceneBoolChannel.h"
#include "Channels/MovieSceneByteChannel.h"
#include "Channels/MovieSceneDoubleChannel.h"
#include "Channels/MovieSceneFloatChannel.h"
#include "Channels/MovieSceneIntegerChannel.h"
#include "BoneContainer.h"
#include "BonePose.h"
#include "Animation/AnimationPoseData.h"
#include "Animation/AttributesRuntime.h"
#include "AnimationRuntime.h"
#include "ProfilingDebugging/CpuProfilerTrace.h"

#define LOCTEXT_NAMESPACE "AnimGenOfflineEditorHelpers"

namespace UE::AnimGenOffline
{
	namespace
	{
		TSharedPtr<UE::Sequencer::FFolderModel> FindFolderModel(const ISequencer& Sequencer, UMovieSceneFolder* TargetFolder)
		{
			using namespace UE::Sequencer;

			if (!TargetFolder || !Sequencer.GetViewModel().IsValid() || !Sequencer.GetViewModel()->GetRootModel().IsValid())
			{
				return nullptr;
			}

			const FFolderModelStorageExtension* FolderExtension = Sequencer.GetViewModel()->GetRootModel()->CastDynamic<
				FFolderModelStorageExtension>();
			if (!FolderExtension)
			{
				return nullptr;
			}

			return FolderExtension->FindModelForFolder(TargetFolder);
		}

		template <typename TrackType>
		void SetTracksMuted(const UMovieScene& MovieScene, const FGuid& BindingGuid, bool bMute)
		{
			const FMovieSceneBinding* Binding = MovieScene.FindBinding(BindingGuid);
			if (Binding)
			{
				for (UMovieSceneTrack* Track : Binding->GetTracks())
				{
					if (TrackType* TypedTrack = Cast<TrackType>(Track))
					{
						TypedTrack->Modify();
						TypedTrack->SetEvalDisabled(bMute);
					}
				}
			}
		}

		TArray<FVector> PackBoxes(const TArray<FBox>& Boxes, double Padding)
		{
			const int32 NumBoxes = Boxes.Num();
			TArray<FVector> Offsets;
			Offsets.Init(FVector::ZeroVector, NumBoxes);
			if (NumBoxes == 0)
			{
				return Offsets;
			}

			struct FItem
			{
				int32 Index;
				FVector2D Size;
				FVector Center;
			};

			TArray<FItem> Items;
			Items.Reserve(NumBoxes);

			double TotalArea = 0.0;
			double MaxBoxWidth = 0.0;
			for (int32 Index = 0; Index < NumBoxes; ++Index)
			{
				const FBox& Box = Boxes[Index];
				const FVector BoxSize = Box.IsValid
					? Box.GetSize()
					: FVector::ZeroVector;
				const FVector BoxCenter = Box.IsValid
					? Box.GetCenter()
					: FVector::ZeroVector;
				const double BoxWidth = FMath::Max(0.0, BoxSize.X) + Padding;
				const double BoxHeight = FMath::Max(0.0, BoxSize.Y) + Padding;

				Items.Add({Index, FVector2D(BoxWidth, BoxHeight), BoxCenter});
				TotalArea += BoxWidth * BoxHeight;
				MaxBoxWidth = FMath::Max(MaxBoxWidth, BoxWidth);
			}

			const double TargetShelfWidth = FMath::Max(MaxBoxWidth, FMath::Sqrt(FMath::Max(1.0, TotalArea)));
			Items.Sort([](const FItem& A, const FItem& B)
				{
					if (A.Size.Y != B.Size.Y)
					{
						return A.Size.Y > B.Size.Y;
					}
					return A.Size.X > B.Size.X;
				});

			struct FShelf
			{
				TArray<const FItem*> Row;
				double RowWidth = 0.0;
				double RowHeight = 0.0;
			};

			TArray<FShelf> Shelves;
			{
				FShelf Current;
				for (const FItem& Item : Items)
				{
					const bool bFits = (Current.RowWidth + Item.Size.X) <= TargetShelfWidth || Current.Row.Num() == 0;
					if (!bFits)
					{
						Shelves.Add(MoveTemp(Current));
						Current = FShelf{};
					}

					Current.Row.Add(&Item);
					Current.RowWidth += Item.Size.X;
					Current.RowHeight = FMath::Max(Current.RowHeight, Item.Size.Y);
				}
				if (Current.Row.Num() > 0)
				{
					Shelves.Add(MoveTemp(Current));
				}
			}

			double LayoutWidth = 0.0;
			double LayoutHeight = 0.0;
			for (const FShelf& Shelf : Shelves)
			{
				LayoutWidth = FMath::Max(LayoutWidth, Shelf.RowWidth);
				LayoutHeight += Shelf.RowHeight;
			}

			LayoutWidth += Padding;
			LayoutHeight += Padding;

			const double LeftX = -LayoutWidth * 0.5;
			const double TopY = LayoutHeight * 0.5;

			double CursorYTop = TopY;
			for (const FShelf& Shelf : Shelves)
			{
				double CursorX = LeftX;
				for (const FItem* Item : Shelf.Row)
				{
					const double ItemWidth = Item->Size.X;
					const double ItemHeight = Item->Size.Y;

					const double NewCenterX = CursorX + ItemWidth * 0.5;
					const double NewCenterY = CursorYTop - ItemHeight * 0.5;
					const FVector NewCenter(NewCenterX, NewCenterY, Item->Center.Z);

					Offsets[Item->Index] = NewCenter - Item->Center;
					CursorX += ItemWidth;
				}
				CursorYTop -= Shelf.RowHeight;
			}

			return MoveTemp(Offsets);
		}
	} // Anonymous namespace.

	UAnimGenOfflineGeneratorSection* FAnimGenOfflineEditorHelpers::AddMixerGeneratorSection(UMovieSceneAnimationMixerTrack& Track,
	                                                                                        int32 RowIndex,
	                                                                                        FFrameNumber StartFrame,
	                                                                                        TSubclassOf<UAnimGenOfflinePoseGenerator> PoseGeneratorClass)
	{
		const UMovieScene* MovieScene = Track.GetTypedOuter<UMovieScene>();
		const UClass* GeneratorClass = PoseGeneratorClass.Get();
		if (!MovieScene || (GeneratorClass && GeneratorClass->HasAnyClassFlags(CLASS_Abstract | CLASS_Deprecated | CLASS_NewerVersionExists)))
		{
			return nullptr;
		}

		Track.Modify();
		UAnimGenOfflineGeneratorSection* GeneratorSection = NewObject<UAnimGenOfflineGeneratorSection>(&Track, NAME_None, RF_Transactional);
		GeneratorSection->SetRange(TRange<FFrameNumber>(StartFrame,
			StartFrame + MovieScene->GetTickResolution().AsFrameNumber(DefaultGeneratorSectionDurationSeconds)));
		GeneratorSection->SetRowIndex(RowIndex);
		Track.UMovieSceneTrack::AddSection(*GeneratorSection);
		InitializeActorOwnershipOfAddedSection(*GeneratorSection);

		UAnimGenOfflinePoseGenerator* Generator = GeneratorClass
			? NewObject<UAnimGenOfflinePoseGenerator>(GeneratorSection, GeneratorClass)
			: FAnimGenOfflineModule::CreateDefaultPoseGenerator(GeneratorSection);
		if (Generator)
		{
			GeneratorSection->SetPoseGenerator(Generator);
		}
		return GeneratorSection;
	}

	bool FAnimGenOfflineEditorHelpers::SampleTrajectory(ISequencer& Sequencer,
	                                                    const UAnimGenOfflineGeneratorSection& Section,
	                                                    TArray<FTransform>& OutTransforms,
	                                                    FFrameRate TargetFrameRate)
	{
		const UMovieScene* MovieScene = Sequencer.GetFocusedMovieSceneSequence()
			? Sequencer.GetFocusedMovieSceneSequence()->GetMovieScene()
			: nullptr;

		if (!MovieScene)
		{
			UE_LOGFMT(LogAnimGenOffline, Error, "FAnimGenOfflineEditorHelpers::SampleTrajectory() - Can't find the movie scene!");
			return false;
		}

		const TRange<FFrameNumber> SectionRange = Section.GetRange();
		if (SectionRange.IsDegenerate() || SectionRange.IsEmpty() || !SectionRange.HasLowerBound() || !SectionRange.HasUpperBound())
		{
			UE_LOGFMT(LogAnimGenOffline, Error, "FAnimGenOfflineEditorHelpers::SampleTrajectory() - Section has invalid range!");
			return false;
		}

		const int32 NumFrames = FAnimGenOfflineHelpers::CalcNumFramesForRange(MovieScene, SectionRange, TargetFrameRate);
		TArray<FFrameNumber> FrameNumbers;
		FAnimGenOfflineHelpers::GenerateFrameNumbers(SectionRange, TargetFrameRate, MovieScene->GetTickResolution(), FrameNumbers);
		if (!ensure(FrameNumbers.Num() == NumFrames))
		{
			UE_LOGFMT(LogAnimGenOffline, Error, "FAnimGenOfflineEditorHelpers::SampleTrajectory() - Frame numbers mismatch!");
			return false;
		}

		AActor* Actor = FindActorForSection(Section, Sequencer);
		if (!Actor)
		{
			UE_LOGFMT(LogAnimGenOffline, Error, "FAnimGenOfflineEditorHelpers::SampleTrajectory() - Cannot find actor!");
			return false;
		}

		FText Error;
		return SampleCharacterTransforms(Section, Sequencer, TargetFrameRate, FrameNumbers, OutTransforms, Error);
	}

	// The double channels a transform section keys for location and rotation, in proxy order.
	static constexpr int32 NumActorTransformChannels = 6;

	// Trajectory keys need a bounded, non-empty section range to map model frames onto ticks.
	static bool IsSectionRangeKeyable(const TRange<FFrameNumber>& SectionRange)
	{
		return !SectionRange.IsEmpty() && !SectionRange.IsDegenerate()
			&& SectionRange.HasLowerBound() && SectionRange.HasUpperBound();
	}

	// Deletes every key inside the range on the location and rotation channels. Keys outside it stay.
	static void DeleteActorTransformKeysInRange(TArrayView<FMovieSceneDoubleChannel*> Channels, const TRange<FFrameNumber>& Range)
	{
		const int32 NumKeyedChannels = FMath::Min(Channels.Num(), NumActorTransformChannels);
		TArray<FKeyHandle> KeyHandles;
		for (int32 ChannelIndex = 0; ChannelIndex < NumKeyedChannels; ++ChannelIndex)
		{
			KeyHandles.Reset();
			Channels[ChannelIndex]->GetKeys(Range, /*OutKeyTimes*/ nullptr, &KeyHandles);
			Channels[ChannelIndex]->DeleteKeys(KeyHandles);
		}
	}

	bool FAnimGenOfflineEditorHelpers::ApplyTrajectoryToActorTransformTrack(UAnimGenOfflineGeneratorSection& Section,
	                                                                        ISequencer& Sequencer,
	                                                                        const FAnimGenOfflineFrameData* FrameDataOverride)
	{
		UMovieScene* MovieScene = Section.GetMovieScene();
		const FGuid BindingGuid = Section.GetBindingGuid();
		if (!MovieScene || !BindingGuid.IsValid())
		{
			UE_LOGFMT(LogAnimGenOffline, Warning,
				"ApplyTrajectoryToActorTransformTrack() - The section has no owning MovieScene or binding, so the actor keeps its transform.");
			return false;
		}

		const UAnimGenOfflinePoseGenerator* PoseGenerator = Section.GetPoseGenerator();
		if (PoseGenerator && PoseGenerator->GetSupportsMovementSource() &&
			PoseGenerator->GetMovementSource() == EAnimGenOfflineMovementSource::Sequencer)
		{
			UpdateActorTransformSourcesForMovementSource(Section, Sequencer);
			return true;
		}

		const FAnimGenOfflineFrameData& FrameData =
			FrameDataOverride != nullptr ? *FrameDataOverride : Section.GetFrameData();
		if (FrameData.IsValid() && !FrameData.ShouldTrajectoryDriveActor()
			&& FindActorTransformSources(MovieScene, BindingGuid))
		{
			const bool bUpdated = RebuildGeneratedActorTransforms(Section, FrameDataOverride, false, &Sequencer);
			if (bUpdated)
			{
				Sequencer.NotifyMovieSceneDataChanged(EMovieSceneDataChangeType::MovieSceneStructureItemsChanged);
			}
			return bUpdated;
		}
		if (Section.HasExplicitMainMesh() && FrameData.IsValid() && !FrameData.ShouldTrajectoryDriveActor())
		{
			return true;
		}
		const TArray<FTransform>& TrajectoryTransforms = FrameData.GetTrajectoryTransforms();
		if (!FrameData.IsValid() || !FrameData.ShouldTrajectoryDriveActor()
			|| TrajectoryTransforms.Num() != FrameData.GetNumFrames())
		{
			return false;
		}

		const TRange<FFrameNumber> SectionRange = Section.GetRange();
		if (!IsSectionRangeKeyable(SectionRange))
		{
			return false;
		}

		// An attach track re-parents the actor during evaluation, so world-space keys would land in the
		// wrong space. An attach-driven character (the spline trajectory workflow) keeps its own motion.
		if (const UMovieScene3DAttachTrack* AttachTrack =
			FAnimGenOfflineHelpers::FindTrackForBinding<UMovieScene3DAttachTrack>(MovieScene, BindingGuid))
		{
			for (const UMovieSceneSection* AttachSection : AttachTrack->GetAllSections())
			{
				if (!Section.HasExplicitMainMesh() && AttachSection && AttachSection->GetRange().Overlaps(SectionRange))
				{
					UE_LOGFMT(LogAnimGenOffline, Warning,
						"ApplyTrajectoryToActorTransformTrack() - The character is attach-driven over the section range, so the actor keeps its transform. Remove the attach track to let the actor follow the generated motion.");
					return false;
				}
			}
		}

		// Same wrong-space concern for an actor manually attached to a parent in the level.
		const AActor* Actor = FindActorForSection(Section, Sequencer);
		if (!Section.HasExplicitMainMesh() && Actor && Actor->GetAttachParentActor() != nullptr)
		{
			UE_LOGFMT(LogAnimGenOffline, Warning,
				"ApplyTrajectoryToActorTransformTrack() - Actor '{Actor}' is attached to a parent actor, so the actor keeps its transform. Detach it to let the actor follow the generated motion.",
				Actor->GetName());
			return false;
		}

		// One key per model frame, on the same tick grid the trajectory frames were generated on.
		TArray<FFrameNumber> KeyTicks;
		FAnimGenOfflineHelpers::GenerateFrameNumbers(SectionRange, FrameData.GetFrameRate(), MovieScene->GetTickResolution(), KeyTicks);
		if (KeyTicks.Num() != TrajectoryTransforms.Num())
		{
			UE_LOGFMT(LogAnimGenOffline, Warning,
				"ApplyTrajectoryToActorTransformTrack() - The section spans {NumTicks} model frames but the trajectory holds {NumTransforms}, so the actor keeps its transform.",
				KeyTicks.Num(), TrajectoryTransforms.Num());
			return false;
		}

		if (Section.HasExplicitMainMesh() || FindActorTransformSources(MovieScene, BindingGuid) || FAnimGenOfflineControlRigAuthoring::FindTrack(Sequencer, BindingGuid))
		{
			if (Section.HasExplicitMainMesh())
			{
				TArray<FTransform> ActorTransforms;
				FText Error;
				if (!BuildCharacterActorTransforms(Section, Sequencer, FrameData, ActorTransforms, Error))
				{
					return false;
				}
			}
			UAnimGenOfflineGeneratorTrack* GeneratorTrack = Cast<UAnimGenOfflineGeneratorTrack>(Section.GetOuter());
			if (!GeneratorTrack)
			{
				return false;
			}
			UMovieScene3DTransformTrack* AuthoringTrack = FAnimGenOfflineHelpers::FindTrackForBinding<UMovieScene3DTransformTrack>(MovieScene, BindingGuid);
			UMovieScene3DTransformTrack* PreviousAuthoringAssociation = GeneratorTrack->AuthoringTransformTrack;
			UMovieScene3DTransformTrack* PreviousGeneratedAssociation = GeneratorTrack->GeneratedTransformTrack;
			const bool bPreviousAuthoringSetting = GeneratorTrack->bAuthoringTransformEvalDisabled;
			const bool bPreviousAuthoringOwned = GeneratorTrack->bAuthoringTransformTrackOwned;
			const bool bPreviousEvalDisabled = AuthoringTrack && AuthoringTrack->IsEvalDisabled(false);
			const bool bWasDirty = MovieScene->GetPackage()->IsDirty();
			const TMap<TObjectPtr<UMovieScene3DTransformSection>, EShow3DTrajectory> PreviousSuppressedSettings = GeneratorTrack->SuppressedTrajectorySettings;
			TMap<UMovieScene3DTransformSection*, EShow3DTrajectory> PreviousVisibility;
			PreviousVisibility.Reserve(PreviousSuppressedSettings.Num() + (AuthoringTrack ? AuthoringTrack->GetAllSections().Num() : 0));
			for (const TPair<TObjectPtr<UMovieScene3DTransformSection>, EShow3DTrajectory>& Setting : PreviousSuppressedSettings)
			{
				UMovieScene3DTransformSection* TransformSection = Setting.Key;
				if (TransformSection)
				{
					PreviousVisibility.Add(TransformSection, TransformSection->GetShow3DTrajectory());
				}
			}
			if (AuthoringTrack)
			{
				for (UMovieSceneSection* TrackSection : AuthoringTrack->GetAllSections())
				{
					UMovieScene3DTransformSection* TransformSection = Cast<UMovieScene3DTransformSection>(TrackSection);
					if (TransformSection)
					{
						PreviousVisibility.Add(TransformSection, TransformSection->GetShow3DTrajectory());
					}
				}
			}
			FActorTransformSourceChanges Changes;
			if (!EnsureActorTransformSources(Section, Sequencer, &Changes) || !RebuildGeneratedActorTransforms(Section, FrameDataOverride, false, &Sequencer))
			{
				if (Changes.CreatedGeneratedTrack)
				{
					MovieScene->RemoveTrack(*Changes.CreatedGeneratedTrack);
				}
				if (Changes.CreatedAuthoringTrack)
				{
					MovieScene->RemoveTrack(*Changes.CreatedAuthoringTrack);
				}
				else if (AuthoringTrack && Changes.CreatedAuthoringSection)
				{
					AuthoringTrack->UMovieSceneTrack::RemoveSection(*Changes.CreatedAuthoringSection);
				}
				GeneratorTrack->AuthoringTransformTrack = PreviousAuthoringAssociation;
				GeneratorTrack->GeneratedTransformTrack = PreviousGeneratedAssociation;
				GeneratorTrack->bAuthoringTransformEvalDisabled = bPreviousAuthoringSetting;
				GeneratorTrack->bAuthoringTransformTrackOwned = bPreviousAuthoringOwned;
				GeneratorTrack->SuppressedTrajectorySettings = PreviousSuppressedSettings;
				if (AuthoringTrack)
				{
					AuthoringTrack->SetEvalDisabled(bPreviousEvalDisabled);
					AuthoringTrack->MarkAsChanged();
				}
				for (const TPair<UMovieScene3DTransformSection*, EShow3DTrajectory>& Setting : PreviousVisibility)
				{
					if (Setting.Key)
					{
						Setting.Key->SetShow3DTrajectory(Setting.Value);
					}
				}
				Sequencer.NotifyMovieSceneDataChanged(EMovieSceneDataChangeType::RefreshAllImmediately);
				Sequencer.ForceEvaluate();
				MovieScene->GetPackage()->SetDirtyFlag(bWasDirty);
				return false;
			}
			Sequencer.NotifyMovieSceneDataChanged(EMovieSceneDataChangeType::MovieSceneStructureItemsChanged);
			return true;
		}

		UMovieScene3DTransformTrack* TransformTrack =
			FAnimGenOfflineHelpers::FindTrackForBinding<UMovieScene3DTransformTrack>(MovieScene, BindingGuid);
		const bool bCreatedTrack = TransformTrack == nullptr;
		if (!TransformTrack)
		{
			TransformTrack = FAnimGenOfflineHelpers::CreateTransformTrack(MovieScene, BindingGuid);
			if (!TransformTrack)
			{
				return false;
			}
		}
		TransformTrack->Modify();

		// Key into the section already covering the range start (the Add Character default section), so
		// its channel defaults and any keys outside the range survive. Only a bare track gets a new one.
		UMovieScene3DTransformSection* TransformSection = Cast<UMovieScene3DTransformSection>(
			FAnimGenOfflineHelpers::FindActiveSectionAtFrame(TransformTrack, SectionRange.GetLowerBoundValue()));
		if (!TransformSection)
		{
			TransformSection = Cast<UMovieScene3DTransformSection>(TransformTrack->CreateNewSection());
			if (!TransformSection)
			{
				return false;
			}
			TransformSection->SetRange(TRange<FFrameNumber>::All());
			TransformSection->SetUseQuaternionInterpolation(true);
			TransformTrack->UMovieSceneTrack::AddSection(*TransformSection);
		}

		TransformSection->Modify();
		if (!TransformSection->GetRange().Contains(SectionRange))
		{
			TransformSection->SetRange(TRange<FFrameNumber>::Hull(TransformSection->GetRange(), SectionRange));
		}

		const TArrayView<FMovieSceneDoubleChannel*> Channels = TransformSection->GetChannelProxy().GetChannels<FMovieSceneDoubleChannel>();
		if (Channels.Num() < NumActorTransformChannels)
		{
			return false;
		}

		// Replace whatever keys an earlier generation left inside the range.
		DeleteActorTransformKeysInRange(Channels, SectionRange);

		// Linear keys with each frame's euler angles unwound per axis into continuous values, so the
		// rotation interpolates without flips, matching UAnimGenOfflineTrajectoryGenerator's keyframes.
		const FRotator FirstRotator = TrajectoryTransforms[0].GetRotation().GetNormalized().Rotator();
		double AccumulatedRoll = FirstRotator.Roll;
		double AccumulatedPitch = FirstRotator.Pitch;
		double AccumulatedYaw = FirstRotator.Yaw;
		for (int32 FrameIndex = 0; FrameIndex < KeyTicks.Num(); ++FrameIndex)
		{
			const FRotator Rotator = TrajectoryTransforms[FrameIndex].GetRotation().GetNormalized().Rotator();
			AccumulatedRoll += FMath::FindDeltaAngleDegrees(AccumulatedRoll, Rotator.Roll);
			AccumulatedPitch += FMath::FindDeltaAngleDegrees(AccumulatedPitch, Rotator.Pitch);
			AccumulatedYaw += FMath::FindDeltaAngleDegrees(AccumulatedYaw, Rotator.Yaw);

			const FVector Position = TrajectoryTransforms[FrameIndex].GetTranslation();
			Channels[0]->AddLinearKey(KeyTicks[FrameIndex], Position.X);
			Channels[1]->AddLinearKey(KeyTicks[FrameIndex], Position.Y);
			Channels[2]->AddLinearKey(KeyTicks[FrameIndex], Position.Z);
			Channels[3]->AddLinearKey(KeyTicks[FrameIndex], AccumulatedRoll);
			Channels[4]->AddLinearKey(KeyTicks[FrameIndex], AccumulatedPitch);
			Channels[5]->AddLinearKey(KeyTicks[FrameIndex], AccumulatedYaw);
		}
		Section.SetActorTransformKeysFromGeneration(true);

		// A brand new track needs a structure notification to appear in the tree. Key value changes ride
		// the TrackValueChanged notification every apply path already sends afterwards.
		if (bCreatedTrack)
		{
			Sequencer.NotifyMovieSceneDataChanged(EMovieSceneDataChangeType::MovieSceneStructureItemsChanged);
		}

		return true;
	}

	void FAnimGenOfflineEditorHelpers::RemoveActorTrajectoryKeys(UAnimGenOfflineGeneratorSection& Section)
	{
		if (FindActorTransformSources(Section.GetMovieScene(), Section.GetBindingGuid()))
		{
			RebuildGeneratedActorTransforms(Section, nullptr, true);
			return;
		}
		if (Section.HasExplicitMainMesh())
		{
			return;
		}
		UMovieScene* MovieScene = Section.GetMovieScene();
		const FGuid BindingGuid = Section.GetBindingGuid();
		if (!MovieScene || !BindingGuid.IsValid())
		{
			return;
		}

		const TRange<FFrameNumber> SectionRange = Section.GetRange();
		if (!IsSectionRangeKeyable(SectionRange))
		{
			return;
		}

		UMovieScene3DTransformTrack* TransformTrack =
			FAnimGenOfflineHelpers::FindTrackForBinding<UMovieScene3DTransformTrack>(MovieScene, BindingGuid);
		UMovieScene3DTransformSection* TransformSection = TransformTrack
			? Cast<UMovieScene3DTransformSection>(
				FAnimGenOfflineHelpers::FindActiveSectionAtFrame(TransformTrack, SectionRange.GetLowerBoundValue()))
			: nullptr;
		if (!TransformSection)
		{
			// No section is left to hold generated keys, so a later authored track must not be taken for one.
			Section.SetActorTransformKeysFromGeneration(false);
			return;
		}

		TransformSection->Modify();
		DeleteActorTransformKeysInRange(TransformSection->GetChannelProxy().GetChannels<FMovieSceneDoubleChannel>(), SectionRange);
		Section.SetActorTransformKeysFromGeneration(false);
	}

	void FAnimGenOfflineEditorHelpers::SetFolderExpansion(const ISequencer& Sequencer, UMovieSceneFolder* Folder, bool bExpand)
	{
		using namespace UE::Sequencer;

		const TSharedPtr<FFolderModel> FolderModel = FindFolderModel(Sequencer, Folder);
		if (!FolderModel.IsValid())
		{
			return;
		}

		FolderModel->SetExpansion(bExpand);

		// SetExpansion above only updates the model's saved state. SOutlinerView caches its own live
		// expansion state, so without this it can be out of sync (e.g. parents expanded by scroll side effects).
		if (const TSharedPtr<SOutlinerView> OutlinerView = Sequencer.GetOutlinerViewWidget())
		{
			OutlinerView->ExpandCollapseNode(FolderModel, bExpand, ETreeRecursion::NonRecursive);
		}
	}

	static TSharedPtr<UE::Sequencer::FObjectBindingModel> FindObjectBindingModel(const ISequencer& Sequencer,
	                                                                           const FGuid& BindingGuid)
	{
		using namespace UE::Sequencer;
		if (!Sequencer.GetViewModel().IsValid() || !Sequencer.GetViewModel()->GetRootModel().IsValid())
		{
			return nullptr;
		}

		const FObjectBindingModelStorageExtension* ObjectStorage = Sequencer.GetViewModel()->GetRootModel()->CastDynamic<
			FObjectBindingModelStorageExtension>();
		return ObjectStorage ? ObjectStorage->FindModelForObjectBinding(BindingGuid) : nullptr;
	}

	void FAnimGenOfflineEditorHelpers::ScrollIntoOutlinerView(const ISequencer& Sequencer, const FGuid& BindingGuid)
	{
		using namespace UE::Sequencer;
		const TSharedPtr<FObjectBindingModel> BindingModel = FindObjectBindingModel(Sequencer, BindingGuid);
		const TSharedPtr<SOutlinerView> OutlinerView = Sequencer.GetOutlinerViewWidget();
		if (BindingModel && OutlinerView)
		{
			OutlinerView->RequestScrollIntoView(BindingModel);
		}
	}

	void FAnimGenOfflineEditorHelpers::ExpandBindingInOutliner(const ISequencer& Sequencer, const FGuid& BindingGuid, bool bExpand, bool bRecursive)
	{
		using namespace UE::Sequencer;
		const TSharedPtr<FObjectBindingModel> BindingModel = FindObjectBindingModel(Sequencer, BindingGuid);
		const TSharedPtr<SOutlinerView> OutlinerView = Sequencer.GetOutlinerViewWidget();
		if (!BindingModel || !OutlinerView)
		{
			return;
		}

		OutlinerView->RequestScrollIntoView(BindingModel);
		OutlinerView->ExpandCollapseNode(BindingModel, bExpand, bRecursive
			? ETreeRecursion::Recursive
			: ETreeRecursion::NonRecursive);
	}

	void FAnimGenOfflineEditorHelpers::SetCategoryGroupExpansionInOutliner(const ISequencer& Sequencer,
	                                                                     const FGuid& BindingGuid,
	                                                                     const FText& CategoryGroupText,
	                                                                     bool bExpand)
	{
		using namespace UE::Sequencer;
		if (!Sequencer.GetViewModel().IsValid() || !Sequencer.GetViewModel()->GetRootModel().IsValid())
		{
			return;
		}

		const TSharedPtr<SOutlinerView> OutlinerView = Sequencer.GetOutlinerViewWidget();
		auto ApplyExpansion = [bExpand, &CategoryGroupText, &OutlinerView](const TViewModelPtr<IOutlinerExtension>& OutlinerNode)
		{
			if (!OutlinerNode || !OutlinerNode->GetLabel().EqualTo(CategoryGroupText))
			{
				return;
			}

			OutlinerNode->SetExpansion(bExpand);
			if (OutlinerView)
			{
				OutlinerView->ExpandCollapseNode(OutlinerNode, bExpand, ETreeRecursion::NonRecursive);
			}
		};

		if (const TSharedPtr<FObjectBindingModel> BindingModel = FindObjectBindingModel(Sequencer, BindingGuid))
		{
			for (TViewModelPtr<IOutlinerExtension> OutlinerNode : BindingModel->GetDescendantsOfType<IOutlinerExtension>())
			{
				ApplyExpansion(OutlinerNode);
			}
		}


	}


	void FAnimGenOfflineEditorHelpers::SelectBindingInOutliner(ISequencer& Sequencer, const FGuid& BindingGuid, bool bResetSelectionBefore,
	                                                           bool bThrob)
	{
		if (bResetSelectionBefore)
		{
			Sequencer.EmptySelection();
		}

		Sequencer.SelectObject(BindingGuid);
		if (bThrob)
		{
			Sequencer.ThrobKeySelection();
		}
	}

	USkeletalMeshComponent* FAnimGenOfflineEditorHelpers::FindSkeletalMeshComponent(const UMovieSceneSection* Section, ISequencer& Sequencer)
	{
		if (!Section)
		{
			return nullptr;
		}
		if (const UAnimGenOfflineGeneratorSection* GeneratorSection = Cast<UAnimGenOfflineGeneratorSection>(Section);
			GeneratorSection && GeneratorSection->HasExplicitMainMesh())
		{
			FAnimGenOfflineCharacterContext Context;
			FText Error;
			return FAnimGenOfflineCharacterContext::Resolve(*GeneratorSection, Sequencer, Context, Error) ? Context.MainMesh.Get() : nullptr;
		}

		const UMovieSceneTrack* Track = Section->GetTypedOuter<UMovieSceneTrack>();
		if (!Track)
		{
			return nullptr;
		}

		const UMovieScene* MovieScene = Track->GetTypedOuter<UMovieScene>();
		if (!MovieScene)
		{
			return nullptr;
		}

		FGuid Guid;
		if (!MovieScene->FindTrackBinding(*Track, Guid) || !Guid.IsValid())
		{
			return nullptr;
		}

		const FMovieSceneSequenceID SequenceID = Sequencer.GetFocusedTemplateID();
		const TArrayView<TWeakObjectPtr<UObject>> BoundObjects = Sequencer.FindBoundObjects(Guid, SequenceID);
		UObject* Object = nullptr;
		for (const TWeakObjectPtr<UObject>& Weak : BoundObjects)
		{
			if (Weak.IsValid())
			{
				Object = Weak.Get();
				break;
			}
		}

		if (!Object)
		{
			return nullptr;
		}

		UObject* ResolvedObject = UAnimGenOfflineGeneratorSection::ResolveSkeletalMeshComponentBinding(Object);
		return Cast<USkeletalMeshComponent>(ResolvedObject);
	}

	bool FAnimGenOfflineEditorHelpers::AreSkeletonsCompatible(const USkeleton* CharacterSkeleton, const USkeleton* GenerationSkeleton)
	{
		if (!CharacterSkeleton || !GenerationSkeleton)
		{
			return false;
		}

		if (CharacterSkeleton == GenerationSkeleton)
		{
			return true;
		}

		// Don't use IsCompatibleForEditor here: it short-circuits on the per-user "Allow Incompatible
		// Skeleton Selection" preference. Only an explicit compatibility-list entry counts.
		const FSoftObjectPath CharacterPath(CharacterSkeleton);
		const FSoftObjectPath GenerationPath(GenerationSkeleton);
		for (const TSoftObjectPtr<USkeleton>& Compatible : CharacterSkeleton->GetCompatibleSkeletons())
		{
			if (Compatible.ToSoftObjectPath() == GenerationPath)
			{
				return true;
			}
		}
		for (const TSoftObjectPtr<USkeleton>& Compatible : GenerationSkeleton->GetCompatibleSkeletons())
		{
			if (Compatible.ToSoftObjectPath() == CharacterPath)
			{
				return true;
			}
		}

		// Distinct skeleton assets still count as compatible when the character skeleton contains every
		// generation bone with the same ref pose (e.g. plugin vs project Mannequin copies). Extra bones ignored.
		const FReferenceSkeleton& CharacterRefSkeleton = CharacterSkeleton->GetReferenceSkeleton();
		const FReferenceSkeleton& GenerationRefSkeleton = GenerationSkeleton->GetReferenceSkeleton();
		const TArray<FMeshBoneInfo>& GenerationBones = GenerationRefSkeleton.GetRawRefBoneInfo();
		if (GenerationBones.IsEmpty() || GenerationBones.Num() > CharacterRefSkeleton.GetRawBoneNum())
		{
			return false;
		}

		const TArray<FMeshBoneInfo>& CharacterBones = CharacterRefSkeleton.GetRawRefBoneInfo();
		const TArray<FTransform>& GenerationRefPose = GenerationRefSkeleton.GetRawRefBonePose();
		const TArray<FTransform>& CharacterRefPose = CharacterRefSkeleton.GetRawRefBonePose();
		for (int32 BoneIndex = 0; BoneIndex < GenerationBones.Num(); ++BoneIndex)
		{
			const int32 CharacterBoneIndex = CharacterRefSkeleton.FindRawBoneIndex(GenerationBones[BoneIndex].Name);
			if (CharacterBoneIndex == INDEX_NONE)
			{
				return false;
			}

			// The bone must sit under the same parent in both hierarchies, so inserted
			// or reparented bones are not silently accepted.
			const int32 GenerationParentIndex = GenerationBones[BoneIndex].ParentIndex;
			const int32 CharacterParentIndex = CharacterBones[CharacterBoneIndex].ParentIndex;
			const FName GenerationParentName = (GenerationParentIndex != INDEX_NONE) ? GenerationBones[GenerationParentIndex].Name : NAME_None;
			const FName CharacterParentName = (CharacterParentIndex != INDEX_NONE) ? CharacterBones[CharacterParentIndex].Name : NAME_None;
			if (GenerationParentName != CharacterParentName)
			{
				return false;
			}

			if (!CharacterRefPose[CharacterBoneIndex].Equals(GenerationRefPose[BoneIndex]))
			{
				return false;
			}
		}

		return true;
	}

	USkeletalMesh* FAnimGenOfflineEditorHelpers::GetGenerationSkeletalMesh(UAnimGenOfflineGeneratorSection& Section)
	{
		const UAnimGenOfflinePoseGeneratorEditor* GeneratorEditor = FAnimGenOfflineModule::GetOrCreatePoseGeneratorEditor(Section.GetPoseGenerator());
		return IsValid(GeneratorEditor) ? GeneratorEditor->GetGenerationSkeletalMesh() : nullptr;
	}

	USkeleton* FAnimGenOfflineEditorHelpers::GetGenerationSkeleton(UAnimGenOfflineGeneratorSection& Section)
	{
		USkeletalMesh* GenerationMesh = GetGenerationSkeletalMesh(Section);
		return GenerationMesh ? GenerationMesh->GetSkeleton() : nullptr;
	}

	bool FAnimGenOfflineEditorHelpers::DoesRetargeterSupportGenerationSkeleton(UAnimGenOfflineGeneratorSection& Section,
	                                                                           const USkeleton* GenerationSkeleton)
	{
		if (!GenerationSkeleton)
		{
			return false;
		}

		const UIKRetargeter* Retargeter = Section.GetRetargeter().LoadSynchronous();
		if (!Retargeter)
		{
			return false;
		}

		const UIKRigDefinition* SourceIKRig = Retargeter->GetIKRig(ERetargetSourceOrTarget::Source);
		const USkeletalMesh* SourceMesh = SourceIKRig ? SourceIKRig->GetPreviewMesh() : nullptr;
		const USkeleton* SourceSkeleton = SourceMesh ? SourceMesh->GetSkeleton() : nullptr;
		return AreSkeletonsCompatible(SourceSkeleton, GenerationSkeleton);
	}

	bool FAnimGenOfflineEditorHelpers::IsCharacterMeshCompatibleWithGenerator(ISequencer& Sequencer, UAnimGenOfflineGeneratorSection& Section)
	{
		const USkeleton* GenerationSkeleton = GetGenerationSkeleton(Section);
		if (!GenerationSkeleton)
		{
			// Without a generation mesh the generator works on the bound mesh itself.
			return true;
		}

		// A retargeter whose source skeleton matches the generation skeleton bridges
		// any mismatch with the character's skeleton.
		if (DoesRetargeterSupportGenerationSkeleton(Section, GenerationSkeleton))
		{
			return true;
		}

		const USkeletalMeshComponent* LiveComponent = FindSkeletalMeshComponent(&Section, Sequencer);
		const USkeletalMesh* CurrentMesh = LiveComponent ? LiveComponent->GetSkeletalMeshAsset() : nullptr;
		if (!CurrentMesh || !CurrentMesh->GetSkeleton())
		{
			// Nothing bound to judge. Don't warn about a missing mesh here.
			return true;
		}

		if (AreSkeletonsCompatible(CurrentMesh->GetSkeleton(), GenerationSkeleton))
		{
			return true;
		}

		// Auto-generated retargeters bridge the mismatch just as well as an authored asset, so only report
		// an incompatibility when both skeletons cannot be characterized.
		const FAnimGenOfflineRetargetPair* RetargetPair = GetRetargetPairForSection(Section, Sequencer);
		return RetargetPair && RetargetPair->bIsValid;
	}

	USkeletalMesh* FAnimGenOfflineEditorHelpers::GetPendingCharacterMeshForGenerator(ISequencer& Sequencer, UAnimGenOfflineGeneratorSection& Section)
	{
		if (Section.HasExplicitMainMesh())
		{
			return nullptr;
		}

		USkeletalMesh* NewMesh = GetGenerationSkeletalMesh(Section);
		if (!NewMesh || !NewMesh->GetSkeleton())
		{
			return nullptr;
		}

		// A retargeter whose source skeleton matches the generation skeleton bridges
		// the mismatch, so there is no need to swap the mesh.
		if (DoesRetargeterSupportGenerationSkeleton(Section, NewMesh->GetSkeleton()))
		{
			return nullptr;
		}

		const USkeletalMeshComponent* LiveComponent = FindSkeletalMeshComponent(&Section, Sequencer);
		if (!LiveComponent)
		{
			return nullptr;
		}

		// Only offer a swap when the skeletons are incompatible, so mesh variants
		// the user picked on a compatible skeleton are left alone.
		const USkeletalMesh* CurrentMesh = LiveComponent->GetSkeletalMeshAsset();
		if (CurrentMesh && AreSkeletonsCompatible(CurrentMesh->GetSkeleton(), NewMesh->GetSkeleton()))
		{
			return nullptr;
		}

		// Replacing the user's chosen mesh is the last resort. As long as an auto-generated retargeter can
		// bridge the two skeletons, keep the character they picked.
		const FAnimGenOfflineRetargetPair* RetargetPair = GetRetargetPairForSection(Section, Sequencer);
		if (RetargetPair && RetargetPair->bIsValid)
		{
			return nullptr;
		}

		return NewMesh;
	}

	bool FAnimGenOfflineEditorHelpers::UpdateCharacterMesh(ISequencer& Sequencer, UAnimGenOfflineGeneratorSection& Section, USkeletalMesh* NewMesh)
	{
		if (Section.HasExplicitMainMesh())
		{
			return false;
		}

		if (!NewMesh)
		{
			return false;
		}

		USkeletalMeshComponent* LiveComponent = FindSkeletalMeshComponent(&Section, Sequencer);

		// Auto-generated retargeters are keyed on the mesh pair, so anything built for the outgoing mesh is
		// stale from here on. The incoming mesh is a different key, so whatever it has cached is still valid.
		if (FAnimGenOfflineRetargetCache* RetargetCache = FAnimGenOfflineModule::GetRetargetCache())
		{
			const USkeletalMesh* PreviousMesh = LiveComponent ? LiveComponent->GetSkeletalMeshAsset() : nullptr;
			if (PreviousMesh)
			{
				RetargetCache->Invalidate(PreviousMesh);
			}
		}

		// Resolve the spawnable's object template (null for possessables).
		UMovieSceneSequence* Sequence = Sequencer.GetFocusedMovieSceneSequence();
		const FGuid BindingGuid = Section.GetBindingGuid();
		USkeletalMeshComponent* TemplateComponent = nullptr;
		if (Sequence && BindingGuid.IsValid())
		{
			UObject* TemplateObject = MovieSceneHelpers::GetObjectTemplate(Sequence, BindingGuid, Sequencer.GetSharedPlaybackState(), 0);
			TemplateComponent = Cast<USkeletalMeshComponent>(UAnimGenOfflineGeneratorSection::ResolveSkeletalMeshComponentBinding(TemplateObject));
		}

		if (!LiveComponent && !TemplateComponent)
		{
			return false;
		}

		// No-op while the details panel's property edit transaction is open,
		// opens one for programmatic SetPoseGenerator callers.
		const FScopedTransaction Transaction(LOCTEXT("UpdateCharacterMesh", "Update Character Mesh"), GUndo == nullptr);

		// Persist into the spawnable template in place. The template was created with
		// RF_Transactional cleared, so restore it for the edit to participate in undo.
		if (TemplateComponent)
		{
			Sequence->GetMovieScene()->Modify();
			if (AActor* TemplateActor = TemplateComponent->GetOwner())
			{
				TemplateActor->SetFlags(RF_Transactional);
			}
			TemplateComponent->SetFlags(RF_Transactional);
			TemplateComponent->Modify();
			TemplateComponent->SetSkinnedAssetAndUpdate(NewMesh, true);
		}

		// Update the live component too: the spawn register copies live actors back over the template on
		// destroy or save, which would revert a template-only edit. Also gives instant feedback without a respawn.
		if (LiveComponent && LiveComponent != TemplateComponent)
		{
			LiveComponent->Modify();
			LiveComponent->SetSkinnedAssetAndUpdate(NewMesh, true);
		}

		// Stored target poses hold bones of the mesh that was replaced, so they cannot describe the new skeleton.
		const FAnimGenOfflineTargetPoseData& StoredTargets = Section.GetTargetPoseData();
		if (!StoredTargets.BoneNames.IsEmpty() && !DoTargetPosesMatchCharacter(StoredTargets, *NewMesh))
		{
			Section.DropPoseTargets(EAnimGenOfflineGeneratorChangeDropReason::CharacterMeshChanged);
		}

		// Flush cached evaluation state that still references the old skeleton.
		Sequencer.RequestInvalidateCachedData();
		Sequencer.RequestEvaluate();
		return true;
	}

	// The words a notification uses for one input a pose generator switch dropped.
	static FText MakeGeneratorSwitchDropText(const FAnimGenOfflineGeneratorChangeEntry& Entry)
	{
		switch (Entry.Item)
		{
		case EAnimGenOfflineGeneratorChangeItem::AnimDescriptionText:
			return LOCTEXT("SwitchDropDescriptionText", "the anim description text");
		case EAnimGenOfflineGeneratorChangeItem::AnimDescriptionKeys:
			return Entry.DropReason == EAnimGenOfflineGeneratorChangeDropReason::AdoptedAsText
				? FText::Format(LOCTEXT("SwitchDropDescriptionKeysAdopted", "{0} anim description {0}|plural(one=key,other=keys) (the text at the section start is the description now)"), Entry.NumItems)
				: FText::Format(LOCTEXT("SwitchDropDescriptionKeys", "{0} anim description {0}|plural(one=key,other=keys)"), Entry.NumItems);
		case EAnimGenOfflineGeneratorChangeItem::MovementSource:
			return LOCTEXT("SwitchDropMovementSource", "the Generated Animation movement source");
		case EAnimGenOfflineGeneratorChangeItem::PoseTargetKeys:
			return FText::Format(LOCTEXT("SwitchDropPoseTargetKeys", "{0} {1} target {0}|plural(one=key,other=keys)"), Entry.NumItems, FText::FromName(Entry.ChannelId));
		case EAnimGenOfflineGeneratorChangeItem::TargetTransformKeys:
			return FText::Format(LOCTEXT("SwitchDropTargetTransformKeys", "{0} target transform {0}|plural(one=key,other=keys)"), Entry.NumItems);
		case EAnimGenOfflineGeneratorChangeItem::TargetPoses:
			return FText::Format(LOCTEXT("SwitchDropTargetPoses", "{0} stored target {0}|plural(one=pose,other=poses)"), Entry.NumItems);
		case EAnimGenOfflineGeneratorChangeItem::TargetTransforms:
			return FText::Format(LOCTEXT("SwitchDropTargetTransforms", "{0} stored target {0}|plural(one=transform,other=transforms)"), Entry.NumItems);
		default:
			return FText::GetEmpty();
		}
	}

	void FAnimGenOfflineEditorHelpers::ReportGeneratorSwitch(const UAnimGenOfflineGeneratorSection& Section,
	                                                         const FAnimGenOfflineGeneratorChangeReport& Report,
	                                                         bool bShowNotification)
	{
		if (Report.Entries.IsEmpty())
		{
			return;
		}

		TStringBuilder<512> CarriedList;
		TStringBuilder<512> DroppedList;
		TArray<FText> DroppedTexts;
		DroppedTexts.Reserve(Report.Entries.Num());
		for (const FAnimGenOfflineGeneratorChangeEntry& Entry : Report.Entries)
		{
			const bool bIsDrop = Entry.DropReason != EAnimGenOfflineGeneratorChangeDropReason::None;
			FStringBuilderBase& List = bIsDrop ? DroppedList : CarriedList;
			if (List.Len() > 0)
			{
				List << TEXT(", ");
			}
			List << Entry.NumItems << TEXT(" ") << LexToString(Entry.Item);
			if (!Entry.ChannelId.IsNone())
			{
				List << TEXT(" ") << Entry.ChannelId;
			}
			if (bIsDrop)
			{
				List << TEXT(" (") << LexToString(Entry.DropReason) << TEXT(")");
				DroppedTexts.Add(MakeGeneratorSwitchDropText(Entry));
			}
		}
		UE_LOGFMT(LogAnimGenOffline, Display,
			"Pose generator of section '{Section}' switched from {PreviousClass} to {NewClass}. Carried over: {Carried}. Dropped: {Dropped}.",
			Section.GetPathName(), GetNameSafe(Report.PreviousClass.Get()), GetNameSafe(Report.NewClass.Get()),
			FString(CarriedList.Len() > 0 ? CarriedList.ToString() : TEXT("nothing")),
			FString(DroppedList.Len() > 0 ? DroppedList.ToString() : TEXT("nothing")));

		if (bShowNotification && !DroppedTexts.IsEmpty())
		{
			ShowNotification(LOCTEXT("GeneratorSwitchDropped", "Pose generator switched"),
				FText::Format(LOCTEXT("GeneratorSwitchDroppedDetail", "Dropped: {0}. Control Rig keys were kept. Undo restores what was dropped."),
					FText::Join(LOCTEXT("GeneratorSwitchListDelimiter", ", "), DroppedTexts)));
		}
	}

	bool FAnimGenOfflineEditorHelpers::RefreshForCharacterMeshChange(ISequencer& Sequencer, UAnimGenOfflineGeneratorSection& Section)
	{
		USkeletalMesh* CharacterMesh = GetCharacterSkeletalMesh(Section, Sequencer);
		if (!CharacterMesh)
		{
			// Nothing usable is bound, for example an unspawned spawnable, so there is nothing to compare.
			return false;
		}

		// Resident only, never load: an outgoing mesh no longer in memory cannot own a cached retarget pair
		// either, so the object itself is not needed. Copied out because the record is rewritten below.
		USkeletalMesh* PreviousMesh = Section.GetRetargetedCharacterMesh().Get();
		const FSoftObjectPath PreviousMeshPath = Section.GetRetargetedCharacterMesh().ToSoftObjectPath();
		if (PreviousMeshPath.IsNull() || PreviousMeshPath == FSoftObjectPath(CharacterMesh))
		{
			// This character was never generated for, or its mesh is still the one the sequence was built on.
			return false;
		}

		const USkeleton* PreviousSkeleton = PreviousMesh ? PreviousMesh->GetSkeleton() : nullptr;

		UE_LOGFMT(LogAnimGenOffline, Display,
			"RefreshForCharacterMeshChange() - Character mesh changed from '{Previous}' to '{Current}', redoing the retarget.",
			PreviousMeshPath.GetAssetName(), CharacterMesh->GetName());

		// The pair for the outgoing mesh can never be asked for again, so let it and the four transient
		// assets it holds go. The new mesh is a different cache key and builds its own pair on demand.
		if (PreviousMesh)
		{
			if (FAnimGenOfflineRetargetCache* RetargetCache = FAnimGenOfflineModule::GetRetargetCache())
			{
				RetargetCache->Invalidate(PreviousMesh);
			}
		}

		// Record the new mesh before doing the work, so a failure below cannot retry this every tick.
		Section.Modify();
		Section.SetRetargetedCharacterMesh(CharacterMesh);

		// Retarget the stored frame data onto the new skeleton. When a generation mesh exists this re-bakes
		// the untouched model output through the new retargeter, otherwise a fresh generation is queued below.
		USkeletalMesh* GenerationMesh = GetGenerationSkeletalMesh(Section);
		UAnimGenOfflinePoseGeneratorEditor* GeneratorEditor =
			FAnimGenOfflineModule::GetOrCreatePoseGeneratorEditor(Section.GetPoseGenerator());
		const bool bHasFrameData = Section.GetFrameData().IsValid();
		bool bReapplied = false;
		if (bHasFrameData && GenerationMesh && GeneratorEditor)
		{
			bReapplied = GeneratorEditor->ApplyFrameDataToAnimSequence(Section, GenerationMesh, Sequencer);
		}
		else if (bHasFrameData && !GenerationMesh)
		{
			// The generator produced its frame data straight onto the previous character's skeleton, so no
			// retargeter can bridge it. Only a fresh generation fills the new skeleton.
			FAnimGenOfflineGenerationManager* Manager = FAnimGenOfflineModule::GetGenerationManager();
			if (Manager && GeneratorEditor && GeneratorEditor->SupportsAsyncGeneration())
			{
				UE_LOGFMT(LogAnimGenOffline, Display,
					"RefreshForCharacterMeshChange() - This generator animates the bound mesh directly, so the animation is regenerated for '{Mesh}' instead of retargeted.",
					CharacterMesh->GetName());
				Manager->RequestRegenerate(&Section, Sequencer.AsWeak(), /*bInteractive*/ false);
			}
			else
			{
				UE_LOGFMT(LogAnimGenOffline, Warning,
					"RefreshForCharacterMeshChange() - This generator animates the bound mesh directly, so the generated animation cannot be retargeted onto '{Mesh}'. Generate again to update it.",
					CharacterMesh->GetName());
			}
		}

		bool bLayeredRigNeedsSetup = false;
		if (FindPoseControlRigTrack(Section, Sequencer) != nullptr)
		{
			// The rig's control hierarchy must match the character skeleton.
			bLayeredRigNeedsSetup = PreviousSkeleton != nullptr && PreviousSkeleton != CharacterMesh->GetSkeleton();
		}

		if (bReapplied)
		{
			ShowNotification(
				LOCTEXT("CharacterMeshChangedRetargeted", "Generated animation retargeted"),
				FText::Format(LOCTEXT("CharacterMeshChangedRetargetedSub",
						"The generated animation was retargeted onto '{0}'.\nTarget poses captured on the previous skeleton are recaptured on this one."),
					FText::FromName(CharacterMesh->GetFName())),
				SNotificationItem::CS_Success);
		}
		else if (bHasFrameData && GenerationMesh)
		{
			// The retarget could not be built for the new character, most often because its skeleton matches
			// no known template. The sequence is left holding the generation skeleton's animation.
			ShowNotification(
				LOCTEXT("CharacterMeshChangedRetargetFailed", "Generated animation could not be retargeted"),
				FText::Format(LOCTEXT("CharacterMeshChangedRetargetFailedSub",
						"'{0}' could not be retargeted to. Assign IK Retargeter assets on the generator section, or see the Output Log for details."),
					FText::FromName(CharacterMesh->GetFName())),
				SNotificationItem::CS_Fail);
		}

		if (bLayeredRigNeedsSetup)
		{
			ShowNotification(
				LOCTEXT("CharacterMeshChangedRigStale", "Control Rig still targets the previous skeleton"),
				FText::Format(LOCTEXT("CharacterMeshChangedRigStaleSub",
						"The character now uses '{0}', but its Control Rig track was built for the previous skeleton.\n"
						"Choose a compatible rig before editing. Existing Control Rig keys are preserved."),
					FText::FromName(CharacterMesh->GetFName())),
				SNotificationItem::CS_Fail);
		}

		return true;
	}

	bool FAnimGenOfflineEditorHelpers::RefreshForLegacyRetargetBake(ISequencer& Sequencer,
		UAnimGenOfflineGeneratorSection& Section)
	{
		// Only a section that already holds a bake can hold a stale one. With no record there is nothing
		// baked yet, so the next generation runs the IK pass on its own.
		if (Section.GetRetargetedCharacterMesh().ToSoftObjectPath().IsNull())
		{
			return false;
		}

		// The IK pass always runs now, so the only stale case left is a bake made before it did.
		if (Section.GetRetargetedWithIK())
		{
			return false;
		}

		// Acknowledge the legacy bake before doing the work, so a failure below cannot retry this on every
		// edit. Deliberately not through SetRetargetedCharacterMesh: the mesh record must be left as it is,
		// and resolving it back to a pointer would drop it whenever the mesh is not resident.
		Section.Modify();
		Section.MarkRetargetedWithIK();

		// The IK pass only reaches the animation through an auto-generated retargeter. Without a pair there
		// is none in play, so the bake already reflects the only path there was.
		if (GetRetargetPairForSection(Section, Sequencer) == nullptr)
		{
			return false;
		}

		UAnimGenOfflinePoseGeneratorEditor* GeneratorEditor =
			FAnimGenOfflineModule::GetOrCreatePoseGeneratorEditor(Section.GetPoseGenerator());
		if (!Section.GetFrameData().IsValid() || !GeneratorEditor)
		{
			return false;
		}

		UE_LOGFMT(LogAnimGenOffline, Display,
			"RefreshForLegacyRetargetBake() - Bake predates the always-on retarget IK pass, refreshing the generated animation.");

		// The IK pass changes both directions. Re-baking the stored frame data only redoes the forward leg,
		// but the reverse leg builds the constraints the model is given, so only a regeneration honors it.
		// The pass cannot move the actor, so the trajectory samples of the previous gather still stand.
		FAnimGenOfflineGenerationManager* Manager = FAnimGenOfflineModule::GetGenerationManager();
		if (Manager && GeneratorEditor->SupportsAsyncGeneration())
		{
			Manager->RequestRegenerate(&Section, Sequencer.AsWeak(), /*bInteractive*/ false, /*bTrajectoryDirty*/ false);
			return false;
		}

		// Generators that cannot regenerate in the background still get the forward leg brought up to date.
		USkeletalMesh* GenerationMesh = GetGenerationSkeletalMesh(Section);
		return GenerationMesh != nullptr && GeneratorEditor->ApplyFrameDataToAnimSequence(Section, GenerationMesh, Sequencer);
	}

	AActor* FAnimGenOfflineEditorHelpers::FindActorForSection(const UAnimGenOfflineGeneratorSection& Section, ISequencer& Sequencer)
	{
		const FGuid BindingGuid = Section.GetBindingGuid();
		if (!BindingGuid.IsValid())
		{
			return nullptr;
		}

		const FMovieSceneSequenceID SequenceID = Sequencer.GetFocusedTemplateID();
		const TArrayView<TWeakObjectPtr<UObject>> BoundObjects = Sequencer.FindBoundObjects(BindingGuid, SequenceID);
		for (const TWeakObjectPtr<UObject>& WeakObject : BoundObjects)
		{
			if (AActor* BoundActor = Cast<AActor>(WeakObject.Get()))
			{
				return BoundActor;
			}
		}

		return nullptr;
	}

	FGuid FAnimGenOfflineEditorHelpers::GetBindingGuidForActor(ISequencer& Sequencer, AActor* Actor)
	{
		if (Actor)
		{
			// Lookup only, never create a binding. This also runs from undo/redo notifications, where
			// creating a binding would open a nested FScopedTransaction and assert while transacting.
			constexpr bool bCreateHandleIfMissing = false;
			return Sequencer.GetHandleToObject(Actor, bCreateHandleIfMissing);
		}
		return FGuid();
	}

	FGuid FAnimGenOfflineEditorHelpers::GetAnimationTargetBinding(ISequencer& Sequencer, const FGuid& CharacterBinding)
	{
		const UMovieSceneSequence* Sequence = Sequencer.GetFocusedMovieSceneSequence();
		const UMovieScene* MovieScene = Sequence ? Sequence->GetMovieScene() : nullptr;
		const FMovieSceneBinding* Binding = MovieScene ? MovieScene->FindBinding(CharacterBinding) : nullptr;
		FGuid TargetBinding;
		if (Binding)
		{
			for (const UMovieSceneTrack* Track : Binding->GetTracks())
			{
				const UAnimGenOfflineGeneratorTrack* GeneratorTrack = Cast<UAnimGenOfflineGeneratorTrack>(Track);
				if (GeneratorTrack && !GeneratorTrack->MainMeshLocator.IsEmpty())
				{
					if (!GeneratorTrack->MainMeshBinding.IsValid() || (TargetBinding.IsValid() && TargetBinding != GeneratorTrack->MainMeshBinding.GetGuid()))
					{
						return FGuid();
					}
					TargetBinding = GeneratorTrack->MainMeshBinding.GetGuid();
				}
			}
		}
		return TargetBinding.IsValid() ? TargetBinding : CharacterBinding;
	}

	void FAnimGenOfflineEditorHelpers::FindControlRigTracksForBinding(ISequencer& Sequencer,
	                                                                  const FGuid& BindingGuid,
	                                                                  TArray<UMovieSceneControlRigParameterTrack*>& OutTracks)
	{
		TRACE_CPUPROFILER_EVENT_SCOPE(AnimGenOffline_FindControlRigTracksForBinding);
		OutTracks.Reset();

		UMovieSceneSequence* Sequence = Sequencer.GetFocusedMovieSceneSequence();
		UMovieScene* MovieScene = Sequence ? Sequence->GetMovieScene() : nullptr;
		if (!MovieScene || !BindingGuid.IsValid())
		{
			return;
		}
		const FGuid AnimationBinding = GetAnimationTargetBinding(Sequencer, BindingGuid);
		if (AnimationBinding != BindingGuid)
		{
			const FMovieSceneBinding* ComponentBinding = MovieScene->FindBinding(AnimationBinding);
			if (ComponentBinding)
			{
				for (UMovieSceneTrack* Track : ComponentBinding->GetTracks())
				{
					if (UMovieSceneControlRigParameterTrack* RigTrack = Cast<UMovieSceneControlRigParameterTrack>(Track))
					{
						OutTracks.Add(RigTrack);
					}
				}
			}
			return;
		}
		const UMovieScene* ConstMovieScene = MovieScene;

		// Resolve the character actor so rig tracks on component child bindings of that actor are found too.
		const FMovieSceneSequenceID SequenceID = Sequencer.GetFocusedTemplateID();
		const AActor* BoundActor = nullptr;
		for (const TWeakObjectPtr<UObject>& WeakObject : Sequencer.FindBoundObjects(BindingGuid, SequenceID))
		{
			BoundActor = Cast<AActor>(WeakObject.Get());
			if (BoundActor)
			{
				break;
			}
		}

		for (const FMovieSceneBinding& Binding : ConstMovieScene->GetBindings())
		{
			bool bDrivesCharacter = Binding.GetObjectGuid() == BindingGuid;

			// Component child possessables carry the character binding in their parent chain. This match
			// needs no bound objects, so it holds up mid-transaction when actor resolution can come up empty.
			const FMovieScenePossessable* Possessable = bDrivesCharacter ? nullptr : MovieScene->FindPossessable(Binding.GetObjectGuid());
			for (int32 ParentDepth = 0; Possessable && ParentDepth < 8; ++ParentDepth)
			{
				const FGuid ParentGuid = Possessable->GetParent();
				if (ParentGuid == BindingGuid)
				{
					bDrivesCharacter = true;
					break;
				}
				Possessable = ParentGuid.IsValid() ? MovieScene->FindPossessable(ParentGuid) : nullptr;
			}

			if (!bDrivesCharacter && BoundActor)
			{
				for (const TWeakObjectPtr<UObject>& WeakObject : Sequencer.FindBoundObjects(Binding.GetObjectGuid(), SequenceID))
				{
					const UObject* BoundObject = WeakObject.Get();
					const UActorComponent* BoundComponent = Cast<UActorComponent>(BoundObject);
					if (BoundObject == BoundActor || (BoundComponent && BoundComponent->GetOwner() == BoundActor))
					{
						bDrivesCharacter = true;
						break;
					}
				}
			}
			if (!bDrivesCharacter)
			{
				continue;
			}

			for (UMovieSceneTrack* Track : Binding.GetTracks())
			{
				if (UMovieSceneControlRigParameterTrack* ControlRigTrack = Cast<UMovieSceneControlRigParameterTrack>(Track))
				{
					OutTracks.Add(ControlRigTrack);
				}
			}
		}
	}

	UMovieSceneControlRigParameterTrack* FAnimGenOfflineEditorHelpers::FindPoseControlRigTrack(const UAnimGenOfflineGeneratorSection& Section,
	                                                                                              ISequencer& Sequencer)
	{
		if (UMovieSceneControlRigParameterTrack* ManagedTrack = FAnimGenOfflineControlRigAuthoring::FindTrack(Sequencer, Section.GetBindingGuid()))
		{
			return ManagedTrack;
		}

		TArray<UMovieSceneControlRigParameterTrack*> ControlRigTracks;
		FindControlRigTracksForBinding(Sequencer, Section.GetBindingGuid(), ControlRigTracks);
		for (UMovieSceneControlRigParameterTrack* Track : ControlRigTracks)
		{
			const UControlRig* ControlRig = Track->GetControlRig();
			if (ControlRig && ControlRig->IsAdditive())
			{
				return Track;
			}
		}
		return nullptr;
	}

	void FAnimGenOfflineEditorHelpers::SetupControlRigForBinding(ISequencer& Sequencer,
		const FGuid& BindingGuid, const FSoftObjectPath& ControlRigAssetPath,
		bool bShowNotification, bool bReplaceEmptyRigTracks)
	{
		FText Error;
		if (!FAnimGenOfflineControlRigAuthoring::Setup(Sequencer, BindingGuid, ControlRigAssetPath, Error, bReplaceEmptyRigTracks))
		{
			ShowNotification(LOCTEXT("SetupControlRigFailed", "Could not set up Control Rig"), Error, SNotificationItem::CS_Fail);
		}
		else if (bShowNotification)
		{
			ShowNotification(LOCTEXT("SetupControlRigSucceeded", "Control Rig ready"),
				LOCTEXT("SetupControlRigSucceededDetail", "Use Add CR key from generated pose to start editing a generated frame."),
				SNotificationItem::CS_Success);
		}
	}

	namespace
	{
		bool IsControlRigSectionKeyable(const UMovieSceneControlRigParameterSection& Section, const UMovieSceneControlRigParameterTrack& Track)
		{
			return Section.GetControlRig() != nullptr && Section.IsActive() && !Section.IsLocked() &&
				!Track.IsRowEvalDisabled(Section.GetRowIndex());
		}

		bool IsBaseLayerControlRigSection(const UMovieSceneControlRigParameterSection& Section)
		{
			const FOptionalMovieSceneBlendType BlendType = Section.GetBlendType();
			return !BlendType.IsValid() || BlendType.Get() == EMovieSceneBlendType::Absolute;
		}

		UMovieSceneControlRigParameterSection* ResolveControlRigSectionToKey(UMovieSceneControlRigParameterTrack& Track,
			FFrameNumber KeyTick, bool bBaseLayerOnly = false, ISequencer* Sequencer = nullptr)
		{
			if (FAnimGenOfflineControlRigAuthoring::IsManagedTrack(&Track) && !FAnimGenOfflineControlRigAuthoring::OwnsTrack(&Track))
			{
				UMovieSceneControlRigParameterSection* GeneratedSection = nullptr;
				for (UMovieSceneSection* TrackSection : Track.GetAllSections())
				{
					UMovieSceneControlRigParameterSection* Candidate = Cast<UMovieSceneControlRigParameterSection>(TrackSection);
					const UAnimGenOfflineCharacterCondition* Condition = Candidate ? Cast<UAnimGenOfflineCharacterCondition>(Candidate->ConditionContainer.Condition) : nullptr;
					const UAnimGenOfflineGeneratorSection* Source = Condition ? Condition->GetSourceSection() : nullptr;
					if (!Candidate || !Condition || !Source || !Source->HasExplicitMainMesh() || Condition->RequiresGeneratedAnimation() ||
						!IsControlRigSectionKeyable(*Candidate, Track) || !Candidate->GetRange().Contains(KeyTick))
					{
						continue;
					}
					if (Sequencer && !FAnimGenOfflineCharacterContext::MatchesIdentity(*Source, *Sequencer, Condition->GetExpectedIdentity()))
					{
						continue;
					}
					if (GeneratedSection)
					{
						return nullptr;
					}
					GeneratedSection = Candidate;
				}
				return GeneratedSection;
			}
			UMovieSceneControlRigParameterSection* SectionToKey = Cast<UMovieSceneControlRigParameterSection>(Track.GetSectionToKey());
			if (SectionToKey && (!bBaseLayerOnly || IsBaseLayerControlRigSection(*SectionToKey)) &&
				IsControlRigSectionKeyable(*SectionToKey, Track) && SectionToKey->GetRange().Contains(KeyTick))
			{
				return SectionToKey;
			}
			UMovieSceneControlRigParameterSection* FallbackSection = nullptr;
			for (UMovieSceneSection* TrackSection : Track.GetAllSections())
			{
				UMovieSceneControlRigParameterSection* RigSection = Cast<UMovieSceneControlRigParameterSection>(TrackSection);
				if (!RigSection || (bBaseLayerOnly && !IsBaseLayerControlRigSection(*RigSection)) ||
					!IsControlRigSectionKeyable(*RigSection, Track))
				{
					continue;
				}
				if (RigSection->GetRange().Contains(KeyTick))
				{
					return RigSection;
				}
				if (!FallbackSection || RigSection == SectionToKey)
				{
					FallbackSection = RigSection;
				}
			}
			return FallbackSection;
		}

		// Managed and legacy layered pose tracks receive keys. The modified rig's owner also participates
		// so an edit remains keyable while its actor binding cannot resolve.
		void CollectControlRigSectionsToKey(ISequencer& Sequencer, const FGuid& BindingGuid, FFrameNumber KeyTick,
		                                           UControlRig* ModifiedControlRig,
		                                           TArray<UMovieSceneControlRigParameterSection*>& OutSections)
		{
			OutSections.Reset();

			TArray<UMovieSceneControlRigParameterTrack*> ControlRigTracks;
			FAnimGenOfflineEditorHelpers::FindControlRigTracksForBinding(Sequencer, BindingGuid, ControlRigTracks);

			if (ModifiedControlRig)
			{
				if (UMovieSceneControlRigParameterTrack* OwnerTrack = ModifiedControlRig->GetTypedOuter<UMovieSceneControlRigParameterTrack>())
				{
					ControlRigTracks.AddUnique(OwnerTrack);
				}
			}

			OutSections.Reserve(ControlRigTracks.Num());
			for (UMovieSceneControlRigParameterTrack* Track : ControlRigTracks)
			{
				if (!Track || !FAnimGenOfflineControlRigAuthoring::IsPoseTrack(Track))
				{
					continue;
				}

				if (UMovieSceneControlRigParameterSection* ControlRigSection = ResolveControlRigSectionToKey(*Track, KeyTick, true, &Sequencer))
				{
					OutSections.AddUnique(ControlRigSection);
				}
			}
		}

		template<typename ChannelType>
		bool VisitChannelsInRange(TArrayView<ChannelType*> Channels, int32 StartChannelIndex, int32 EndChannelIndex,
		                          TFunctionRef<void(FMovieSceneChannel&)> Visitor)
		{
			if (!Channels.IsValidIndex(StartChannelIndex) || !Channels.IsValidIndex(EndChannelIndex))
			{
				return false;
			}

			for (int32 ChannelIndex = StartChannelIndex; ChannelIndex <= EndChannelIndex; ++ChannelIndex)
			{
				if (ChannelType* Channel = Channels[ChannelIndex])
				{
					Visitor(*Channel);
				}
			}
			return true;
		}

		// Visits only channels mapped to an animatable control. Section weight, space, and constraint
		// channels are not part of a control's channel range and remain untouched.
		bool VisitControlChannels(UMovieSceneControlRigParameterSection& ControlRigSection,
		                          const FControlSettingsTopology& ControlSettings,
		                          int32 StartChannelIndex, int32 EndChannelIndex,
		                          TFunctionRef<void(FMovieSceneChannel&)> Visitor)
		{
			FMovieSceneChannelProxy& ChannelProxy = ControlRigSection.GetChannelProxy();
			switch (ControlSettings.ControlType)
			{
				case ERigControlType::Bool:
				{
					return VisitChannelsInRange(ChannelProxy.GetChannels<FMovieSceneBoolChannel>(),
						StartChannelIndex, EndChannelIndex, Visitor);
				}
				case ERigControlType::Integer:
				{
					return ControlSettings.ControlEnum
						? VisitChannelsInRange(ChannelProxy.GetChannels<FMovieSceneByteChannel>(),
							StartChannelIndex, EndChannelIndex, Visitor)
						: VisitChannelsInRange(ChannelProxy.GetChannels<FMovieSceneIntegerChannel>(),
							StartChannelIndex, EndChannelIndex, Visitor);
				}
				default:
				{
					return VisitChannelsInRange(ChannelProxy.GetChannels<FMovieSceneFloatChannel>(),
						StartChannelIndex, EndChannelIndex, Visitor);
				}
			}
		}

		bool DoesControlNeedKeyAtTime(UMovieSceneControlRigParameterSection& ControlRigSection,
		                                 const FControlSettingsTopology& ControlSettings,
		                                 int32 StartChannelIndex, int32 EndChannelIndex, FFrameNumber KeyTick,
		                                 TArray<FKeyHandle>& KeyHandlesScratch)
		{
			bool bNeedsKey = false;
			VisitControlChannels(ControlRigSection, ControlSettings, StartChannelIndex, EndChannelIndex,
				[&bNeedsKey, &KeyHandlesScratch, KeyTick](FMovieSceneChannel& Channel)
				{
					KeyHandlesScratch.Reset();
					Channel.GetKeys(TRange<FFrameNumber>(KeyTick, KeyTick + 1), nullptr, &KeyHandlesScratch);
					bNeedsKey |= KeyHandlesScratch.IsEmpty();
				});
			return bNeedsKey;
		}

		struct FControlRigKeyTransferScratch
		{
			TArray<FKeyHandle> QueryHandles;
			TArray<FKeyHandle> MoveCandidateHandles;
			TArray<FFrameNumber> MoveCandidateDestinations;
			TSet<FKeyHandle> MovingSourceHandles;
			TArray<FKeyHandle> MoveHandles;
			TArray<FFrameNumber> MoveDestinations;
			TArray<FKeyHandle> DeleteHandles;
			TArray<FKeyHandle> CopyCandidateHandles;
			TArray<FFrameNumber> CopyCandidateDestinations;
			TArray<FKeyHandle> CopyHandles;
			TArray<FFrameNumber> CopyDestinations;
			TArray<FKeyHandle> DuplicatedHandles;
			TSet<FFrameNumber> ClaimedDestinations;

			void Reserve(int32 NumTransfers)
			{
				MoveCandidateHandles.Reserve(NumTransfers);
				MoveCandidateDestinations.Reserve(NumTransfers);
				MovingSourceHandles.Reserve(NumTransfers);
				MoveHandles.Reserve(NumTransfers);
				MoveDestinations.Reserve(NumTransfers);
				DeleteHandles.Reserve(NumTransfers);
				CopyCandidateHandles.Reserve(NumTransfers);
				CopyCandidateDestinations.Reserve(NumTransfers);
				CopyHandles.Reserve(NumTransfers);
				CopyDestinations.Reserve(NumTransfers);
				DuplicatedHandles.Reserve(NumTransfers);
				ClaimedDestinations.Reserve(NumTransfers);
			}

			void Reset()
			{
				QueryHandles.Reset();
				MoveCandidateHandles.Reset();
				MoveCandidateDestinations.Reset();
				MovingSourceHandles.Reset();
				MoveHandles.Reset();
				MoveDestinations.Reset();
				DeleteHandles.Reset();
				CopyCandidateHandles.Reset();
				CopyCandidateDestinations.Reset();
				CopyHandles.Reset();
				CopyDestinations.Reset();
				DuplicatedHandles.Reset();
				ClaimedDestinations.Reset();
			}
		};

		// With bReplaceDestinationKeys the transferred keys take over their destination and the keys sitting there are
		// deleted, otherwise the stationary destination keys win and a colliding moved key is dropped instead.
		bool TransferControlChannelKeys(FMovieSceneChannel& Channel,
		                                TConstArrayView<TPair<FFrameNumber, FFrameNumber>> KeyMoves,
		                                TConstArrayView<TPair<FFrameNumber, FFrameNumber>> KeyCopies,
		                                bool bReplaceDestinationKeys,
		                                FControlRigKeyTransferScratch& Scratch,
		                                TFunctionRef<void()> OnBeforeChannelChange)
		{
			Scratch.Reset();
			for (const TPair<FFrameNumber, FFrameNumber>& KeyMove : KeyMoves)
			{
				Scratch.QueryHandles.Reset();
				Channel.GetKeys(TRange<FFrameNumber>(KeyMove.Key, KeyMove.Key + 1), nullptr, &Scratch.QueryHandles);
				for (const FKeyHandle SourceHandle : Scratch.QueryHandles)
				{
					if (!Scratch.MovingSourceHandles.Contains(SourceHandle))
					{
						Scratch.MovingSourceHandles.Add(SourceHandle);
						Scratch.MoveCandidateHandles.Add(SourceHandle);
						Scratch.MoveCandidateDestinations.Add(KeyMove.Value);
					}
				}
			}

			for (const TPair<FFrameNumber, FFrameNumber>& KeyCopy : KeyCopies)
			{
				Scratch.QueryHandles.Reset();
				Channel.GetKeys(TRange<FFrameNumber>(KeyCopy.Key, KeyCopy.Key + 1), nullptr, &Scratch.QueryHandles);
				if (!Scratch.QueryHandles.IsEmpty())
				{
					Scratch.CopyCandidateHandles.Add(Scratch.QueryHandles[0]);
					Scratch.CopyCandidateDestinations.Add(KeyCopy.Value);
				}
			}

			// Destination keys that are not themselves being moved. Replacing queues them for deletion.
			auto HasStationaryDestinationKey = [&Channel, &Scratch](FFrameNumber Destination)
			{
				Scratch.QueryHandles.Reset();
				Channel.GetKeys(TRange<FFrameNumber>(Destination, Destination + 1), nullptr, &Scratch.QueryHandles);
				return Scratch.QueryHandles.ContainsByPredicate(
					[&Scratch](FKeyHandle DestinationHandle)
					{
						return !Scratch.MovingSourceHandles.Contains(DestinationHandle);
					});
			};
			auto DeleteStationaryDestinationKeys = [&Channel, &Scratch](FFrameNumber Destination)
			{
				Scratch.QueryHandles.Reset();
				Channel.GetKeys(TRange<FFrameNumber>(Destination, Destination + 1), nullptr, &Scratch.QueryHandles);
				for (const FKeyHandle DestinationHandle : Scratch.QueryHandles)
				{
					if (!Scratch.MovingSourceHandles.Contains(DestinationHandle))
					{
						Scratch.DeleteHandles.Add(DestinationHandle);
					}
				}
			};

			for (int32 CandidateIndex = 0; CandidateIndex < Scratch.MoveCandidateHandles.Num(); ++CandidateIndex)
			{
				const FFrameNumber Destination = Scratch.MoveCandidateDestinations[CandidateIndex];
				if (Scratch.ClaimedDestinations.Contains(Destination))
				{
					Scratch.DeleteHandles.Add(Scratch.MoveCandidateHandles[CandidateIndex]);
					continue;
				}
				if (HasStationaryDestinationKey(Destination))
				{
					if (!bReplaceDestinationKeys)
					{
						Scratch.DeleteHandles.Add(Scratch.MoveCandidateHandles[CandidateIndex]);
						continue;
					}
					DeleteStationaryDestinationKeys(Destination);
				}

				Scratch.ClaimedDestinations.Add(Destination);
				Scratch.MoveHandles.Add(Scratch.MoveCandidateHandles[CandidateIndex]);
				Scratch.MoveDestinations.Add(Destination);
			}

			for (int32 CandidateIndex = 0; CandidateIndex < Scratch.CopyCandidateHandles.Num(); ++CandidateIndex)
			{
				const FFrameNumber Destination = Scratch.CopyCandidateDestinations[CandidateIndex];
				if (Scratch.ClaimedDestinations.Contains(Destination))
				{
					continue;
				}
				if (HasStationaryDestinationKey(Destination))
				{
					if (!bReplaceDestinationKeys)
					{
						continue;
					}
					DeleteStationaryDestinationKeys(Destination);
				}

				Scratch.ClaimedDestinations.Add(Destination);
				Scratch.CopyHandles.Add(Scratch.CopyCandidateHandles[CandidateIndex]);
				Scratch.CopyDestinations.Add(Destination);
			}

			if (Scratch.MoveHandles.IsEmpty() && Scratch.DeleteHandles.IsEmpty() && Scratch.CopyHandles.IsEmpty())
			{
				return false;
			}

			// The channel is about to change, so the caller records undo state for its outer objects
			// here, keeping sections without an actual transfer out of the transaction entirely.
			OnBeforeChannelChange();

			if (!Scratch.CopyHandles.IsEmpty())
			{
				Scratch.DuplicatedHandles.SetNumUninitialized(Scratch.CopyHandles.Num());
				Channel.DuplicateKeys(Scratch.CopyHandles, Scratch.DuplicatedHandles);
			}
			if (!Scratch.DeleteHandles.IsEmpty())
			{
				Channel.DeleteKeys(Scratch.DeleteHandles);
			}
			if (!Scratch.MoveHandles.IsEmpty())
			{
				Channel.SetKeyTimes(Scratch.MoveHandles, Scratch.MoveDestinations);
			}
			if (!Scratch.DuplicatedHandles.IsEmpty())
			{
				Channel.SetKeyTimes(Scratch.DuplicatedHandles, Scratch.CopyDestinations);
			}
			return true;
		}

		// Brings KeyTick into the section's active range the way Sequencer keying does. False when the
		// frame stays outside, where the rig never evaluates and a key would be dead data.
		bool EnsureSectionContainsKeyTick(UMovieSceneSection& Section, FFrameNumber KeyTick)
		{
			if (Section.GetRange().Contains(KeyTick))
			{
				return true;
			}
			Section.ExpandToFrame(KeyTick);
			return Section.GetRange().Contains(KeyTick);
		}

		// Writes hold keys for one control: each of its channels keys the value it evaluates to at KeyTick, mirroring
		// UControlRigSequencerEditorLibrary::KeyControlsAtFrames. Float channels read a matching PreEditRow when given.
		bool KeyControlChannelsAtEvaluatedTime(UMovieSceneControlRigParameterSection& ControlRigSection,
		                                       const FControlSettingsTopology& ControlSettings,
		                                       int32 StartChannelIndex, int32 EndChannelIndex,
		                                       EMovieSceneKeyInterpolation DefaultInterpolation, FFrameNumber KeyTick,
		                                       const FControlRigChannelValues::FSectionValues* PreEditRow,
		                                       int32 PreEditRowIndex)
		{
			FMovieSceneChannelProxy& ChannelProxy = ControlRigSection.GetChannelProxy();
			switch (ControlSettings.ControlType)
			{
				case ERigControlType::Bool:
				{
					const TArrayView<FMovieSceneBoolChannel*> Channels = ChannelProxy.GetChannels<FMovieSceneBoolChannel>();
					if (Channels.IsValidIndex(EndChannelIndex))
					{
						UE::AIE::SetCurrentKeys<FMovieSceneBoolChannel, bool>(Channels, StartChannelIndex, EndChannelIndex,
							DefaultInterpolation, KeyTick);
						return true;
					}
					break;
				}
				case ERigControlType::Integer:
				{
					if (ControlSettings.ControlEnum)
					{
						const TArrayView<FMovieSceneByteChannel*> Channels = ChannelProxy.GetChannels<FMovieSceneByteChannel>();
						if (Channels.IsValidIndex(EndChannelIndex))
						{
							UE::AIE::SetCurrentKeys<FMovieSceneByteChannel, uint8>(Channels, StartChannelIndex, EndChannelIndex,
								DefaultInterpolation, KeyTick);
							return true;
						}
					}
					else
					{
						const TArrayView<FMovieSceneIntegerChannel*> Channels = ChannelProxy.GetChannels<FMovieSceneIntegerChannel>();
						if (Channels.IsValidIndex(EndChannelIndex))
						{
							UE::AIE::SetCurrentKeys<FMovieSceneIntegerChannel, int32>(Channels, StartChannelIndex, EndChannelIndex,
								DefaultInterpolation, KeyTick);
							return true;
						}
					}
					break;
				}
				default:
				{
					const TArrayView<FMovieSceneFloatChannel*> Channels = ChannelProxy.GetChannels<FMovieSceneFloatChannel>();
					if (!Channels.IsValidIndex(EndChannelIndex))
					{
						break;
					}
					// A row from another channel layout would misalign, so it keys live values like no row at all.
					if (!PreEditRow || PreEditRow->NumChannels != Channels.Num())
					{
						UE::AIE::SetCurrentKeys<FMovieSceneFloatChannel, float>(Channels, StartChannelIndex, EndChannelIndex,
							DefaultInterpolation, KeyTick);
						return true;
					}

					// A channel that evaluated to nothing at capture time keys its live value like before.
					const int32 RowOffset = PreEditRowIndex * PreEditRow->NumChannels;
					for (int32 ChannelIndex = StartChannelIndex; ChannelIndex <= EndChannelIndex; ++ChannelIndex)
					{
						FMovieSceneFloatChannel* Channel = Channels[ChannelIndex];
						if (!Channel)
						{
							continue;
						}

						float Value = 0.0f;
						const int32 ValueIndex = RowOffset + ChannelIndex;
						if (PreEditRow->HasValue[ValueIndex])
						{
							Value = PreEditRow->Values[ValueIndex];
						}
						else if (!Channel->Evaluate(FFrameTime(KeyTick), Value))
						{
							continue;
						}
						UE::AIE::AssigneOrSetValue(Channel, Value, KeyTick, DefaultInterpolation);
					}
					return true;
				}
			}
			return false;
		}

		// Legacy additive channels store rig deltas rather than the full hierarchy Euler rotations.
		void FixupControlRotationKeys(UMovieSceneControlRigParameterSection& ControlRigSection, FFrameNumber KeyTick,
		                               TArray<FRigControlElement*>& RigControlsScratch)
		{
			UControlRig* ControlRig = ControlRigSection.GetControlRig();
			if (!ControlRig || !ControlRig->IsAdditive())
			{
				return;
			}

			URigHierarchy* Hierarchy = ControlRig->GetHierarchy();
			if (!Hierarchy)
			{
				return;
			}

			RigControlsScratch.Reset();
			ControlRig->GetControlsInOrder(RigControlsScratch);

			const TArrayView<FMovieSceneFloatChannel*> FloatChannels =
				ControlRigSection.GetChannelProxy().GetChannels<FMovieSceneFloatChannel>();

			for (FRigControlElement* ControlElement : RigControlsScratch)
			{
				if (!ControlElement || !Hierarchy->IsAnimatable(ControlElement) ||
					!ControlRigSection.GetControlNameMask(ControlElement->GetFName()))
				{
					continue;
				}

				const FControlSettingsTopology& ControlSettings = Hierarchy->GetControlSettingsTopology(ControlElement);
				int32 RotationChannelOffset = INDEX_NONE;
				switch (ControlSettings.ControlType)
				{
					case ERigControlType::Rotator:
					{
						RotationChannelOffset = 0;
						break;
					}
					case ERigControlType::Transform:
					case ERigControlType::TransformNoScale:
					case ERigControlType::EulerTransform:
					{
						RotationChannelOffset = 3;
						break;
					}
					default:
					{
						break;
					}
				}
				if (RotationChannelOffset == INDEX_NONE)
				{
					continue;
				}

				int32 StartChannelIndex = 0;
				int32 EndChannelIndex = 0;
				if (!UE::AIE::FControlRigKeys::GetStartEndIndicesForControl(&ControlRigSection, ControlElement,
					StartChannelIndex, EndChannelIndex))
				{
					continue;
				}

				const FVector EulerAngles = ControlRig->GetControlSpecifiedEulerAngle(ControlElement);
				for (int32 AxisIndex = 0; AxisIndex < 3; ++AxisIndex)
				{
					const int32 ChannelIndex = StartChannelIndex + RotationChannelOffset + AxisIndex;
					if (ChannelIndex > EndChannelIndex || !FloatChannels.IsValidIndex(ChannelIndex) || !FloatChannels[ChannelIndex])
					{
						continue;
					}

					TMovieSceneChannelData<FMovieSceneFloatValue> ChannelData = FloatChannels[ChannelIndex]->GetData();
					const int32 KeyIndex = ChannelData.FindKey(KeyTick);
					if (KeyIndex == INDEX_NONE)
					{
						continue;
					}

					// Wind against the preceding key so the euler stays on the continuous branch across keys.
					float AngleDegrees = static_cast<float>(EulerAngles[AxisIndex]);
					if (KeyIndex > 0)
					{
						FMath::WindRelativeAnglesDegrees(ChannelData.GetValues()[KeyIndex - 1].Value, AngleDegrees);
					}
					ChannelData.GetValues()[KeyIndex].Value = AngleDegrees;
				}
			}
		}

		void AutoSetControlRigFloatChannelTangents(UMovieSceneControlRigParameterSection& ControlRigSection)
		{
			for (FMovieSceneFloatChannel* FloatChannel :
				ControlRigSection.GetChannelProxy().GetChannels<FMovieSceneFloatChannel>())
			{
				if (FloatChannel)
				{
					FloatChannel->AutoSetTangents();
				}
			}
		}
	}

	void FAnimGenOfflineEditorHelpers::VisitAnimatableControlChannels(UMovieSceneControlRigParameterSection& ControlRigSection,
	                                                                  TArray<FRigControlElement*>& RigControlsScratch,
	                                                                  TFunctionRef<void(FMovieSceneChannel&)> Visitor)
	{
		UControlRig* ControlRig = ControlRigSection.GetControlRig();
		if (!ControlRig)
		{
			return;
		}
		URigHierarchy* Hierarchy = ControlRig->GetHierarchy();
		if (Hierarchy == nullptr)
		{
			return;
		}

		RigControlsScratch.Reset();
		ControlRig->GetControlsInOrder(RigControlsScratch);
		for (FRigControlElement* ControlElement : RigControlsScratch)
		{
			if (!ControlElement || !Hierarchy->IsAnimatable(ControlElement) ||
				!ControlRigSection.GetControlNameMask(ControlElement->GetFName()))
			{
				continue;
			}

			int32 StartChannelIndex = 0;
			int32 EndChannelIndex = 0;
			if (!UE::AIE::FControlRigKeys::GetStartEndIndicesForControl(&ControlRigSection, ControlElement,
				StartChannelIndex, EndChannelIndex))
			{
				continue;
			}

			const FControlSettingsTopology& ControlSettings = Hierarchy->GetControlSettingsTopology(ControlElement);
			VisitControlChannels(ControlRigSection, ControlSettings, StartChannelIndex, EndChannelIndex, Visitor);
		}
	}

	void FAnimGenOfflineEditorHelpers::RecordControlRigPose(ISequencer& Sequencer,
		UMovieSceneControlRigParameterSection& RigSection, FFrameNumber Tick)
	{
		TArray<FRigControlElement*> Controls;
		RigSection.RecordControlRigKey(Tick, false, Sequencer.GetKeyInterpolation());
		FixupControlRotationKeys(RigSection, Tick, Controls);
		AutoSetControlRigFloatChannelTangents(RigSection);
	}

	bool FAnimGenOfflineEditorHelpers::KeyAllControlRigControls(ISequencer& Sequencer, const FGuid& BindingGuid,
	                                                                   FFrameNumber KeyTick, UControlRig* ModifiedControlRig)
	{
		TRACE_CPUPROFILER_EVENT_SCOPE(AnimGenOffline_KeyAllControlRigControls);
		TArray<UMovieSceneControlRigParameterSection*> ControlRigSections;
		CollectControlRigSectionsToKey(Sequencer, BindingGuid, KeyTick, ModifiedControlRig, ControlRigSections);
		if (ControlRigSections.IsEmpty())
		{
			UE_LOGFMT(LogAnimGenOffline, Warning,
				"KeyAllControlRigControls found no authoring Control Rig section to key for the binding, the target pose key is not pinned by rig keys.");
			return false;
		}

		const FScopedTransaction Transaction(LOCTEXT("KeyControlRigPose", "Key Control Rig Pose"), GUndo == nullptr);
		bool bKeyedAnySection = false;
		for (UMovieSceneControlRigParameterSection* ControlRigSection : ControlRigSections)
		{
			if (!ControlRigSection)
			{
				continue;
			}
			ControlRigSection->SetFlags(RF_Transactional);
			ControlRigSection->Modify();
			if (!EnsureSectionContainsKeyTick(*ControlRigSection, KeyTick))
			{
				continue;
			}

			RecordControlRigPose(Sequencer, *ControlRigSection, KeyTick);
			bKeyedAnySection = true;
		}
		return bKeyedAnySection;
	}

	bool FAnimGenOfflineEditorHelpers::SnapLayeredControlRigToStoredPose(ISequencer& Sequencer,
	                                                                     UAnimGenOfflineGeneratorSection& Section,
	                                                                     const FAnimGenOfflineTargetPoseKeyframe& Keyframe,
	                                                                     FFrameNumber GridTick)
	{
		const USkeletalMeshComponent* MeshComp = FindSkeletalMeshComponent(&Section, Sequencer);
		if (!MeshComp)
		{
			return false;
		}

		const FAnimGenOfflineTargetPoseData& Data = Section.GetTargetPoseData();
		const int32 NumBones = Data.BoneNames.Num();
		if (NumBones == 0 || Keyframe.BonePositions.Num() != NumBones || Keyframe.BoneRotations.Num() != NumBones)
		{
			return false;
		}

		UMovieSceneControlRigParameterTrack* LayeredTrack = FindPoseControlRigTrack(Section, Sequencer);
		UControlRig* ControlRig = LayeredTrack ? LayeredTrack->GetControlRig() : nullptr;

		// Exact snapping needs the FK bone-to-control mapping. A user-supplied layered rig enters the
		// edit state without a snap and the user poses on top of the generated result instead.
		UFKControlRig* FKControlRig = Cast<UFKControlRig>(ControlRig);
		if (!FKControlRig)
		{
			return false;
		}

		// Stored poses are world space, the rig's global space is the mesh component's. Bones walk in parents-first
		// order with a forward solve after each write, so children compute against already snapped parent globals.
		const FTransform WorldToRig = MeshComp->GetComponentTransform().Inverse();
		FRigControlModifiedContext Context;
		Context.SetKey = EControlRigSetKey::Never;
		for (int32 BoneIndex = 0; BoneIndex < NumBones; ++BoneIndex)
		{
			const FName ControlName = UFKControlRig::GetControlName(Data.BoneNames[BoneIndex], ERigElementType::Bone);
			if (!FKControlRig->FindControl(ControlName))
			{
				continue;
			}

			const FTransform WorldBoneTransform(FQuat(Keyframe.BoneRotations[BoneIndex]), FVector(Keyframe.BonePositions[BoneIndex]));
			FKControlRig->SetControlGlobalTransform(ControlName, WorldBoneTransform * WorldToRig,
				/*bNotify*/ true, Context, /*bSetupUndo*/ false, /*bPrintPythonCommands*/ false, /*bFixEulerFlips*/ true);
			FKControlRig->Execute(FRigUnit_BeginExecution::EventName);
		}

		// Key the snapped values so the pose persists at the key frame, exactly like a user repose does.
		return KeyAllControlRigControls(Sequencer, Section.GetBindingGuid(), GridTick, FKControlRig);
	}

	bool FAnimGenOfflineEditorHelpers::KeyAllControlRigControlsAtEvaluatedTimes(ISequencer& Sequencer, const FGuid& BindingGuid,
	                                                                                   TConstArrayView<FFrameNumber> KeyTicks,
	                                                                                   const FControlRigChannelValues* PreEditValues)
	{
		TRACE_CPUPROFILER_EVENT_SCOPE(AnimGenOffline_KeyAllControlRigControlsAtEvaluatedTimes);
		if (KeyTicks.IsEmpty())
		{
			return false;
		}

		TArray<UMovieSceneControlRigParameterTrack*> ControlRigTracks;
		FindControlRigTracksForBinding(Sequencer, BindingGuid, ControlRigTracks);

		struct FControlRigSectionKeyTarget
		{
			UMovieSceneControlRigParameterSection* Section = nullptr;
			FFrameNumber KeyTick;
		};

		TArray<FControlRigSectionKeyTarget> SectionKeyTargets;
		SectionKeyTargets.Reserve(ControlRigTracks.Num() * KeyTicks.Num());
		for (UMovieSceneControlRigParameterTrack* Track : ControlRigTracks)
		{
			if (!Track || !FAnimGenOfflineControlRigAuthoring::IsPoseTrack(Track))
			{
				continue;
			}

			for (const FFrameNumber& KeyTick : KeyTicks)
			{
				if (UMovieSceneControlRigParameterSection* ControlRigSection = ResolveControlRigSectionToKey(*Track, KeyTick, true, &Sequencer))
				{
					SectionKeyTargets.Add({ControlRigSection, KeyTick});
				}
			}
		}
		if (SectionKeyTargets.IsEmpty())
		{
			return false;
		}

		SectionKeyTargets.Sort(
			[](const FControlRigSectionKeyTarget& Left, const FControlRigSectionKeyTarget& Right)
			{
				if (Left.Section != Right.Section)
				{
					return Left.Section->GetUniqueID() < Right.Section->GetUniqueID();
				}
				return Left.KeyTick < Right.KeyTick;
			});

		const EMovieSceneKeyInterpolation DefaultInterpolation = Sequencer.GetKeyInterpolation();
		TUniquePtr<FScopedTransaction> Transaction;
		bool bKeyedAnyControl = false;
		bool bCurrentSectionModified = false;
		bool bCurrentSectionNeedsTangents = false;
		UMovieSceneControlRigParameterSection* CurrentControlRigSection = nullptr;
		URigHierarchy* CurrentHierarchy = nullptr;
		TArray<FRigControlElement*> RigControls;
		TArray<FKeyHandle> KeyHandlesScratch;
		for (const FControlRigSectionKeyTarget& SectionKeyTarget : SectionKeyTargets)
		{
			if (!SectionKeyTarget.Section)
			{
				continue;
			}

			if (CurrentControlRigSection != SectionKeyTarget.Section)
			{
				if (bCurrentSectionNeedsTangents && CurrentControlRigSection)
				{
					AutoSetControlRigFloatChannelTangents(*CurrentControlRigSection);
				}
				CurrentControlRigSection = SectionKeyTarget.Section;
				UControlRig* ControlRig = CurrentControlRigSection->GetControlRig();
				CurrentHierarchy = ControlRig != nullptr ? ControlRig->GetHierarchy() : nullptr;
				RigControls.Reset();
				if (ControlRig != nullptr)
				{
					ControlRig->GetControlsInOrder(RigControls);
				}
				bCurrentSectionModified = false;
				bCurrentSectionNeedsTangents = false;
			}

			// A section whose rig has not been resolved yet carries no controls to key.
			if (!CurrentControlRigSection || !CurrentHierarchy)
			{
				continue;
			}

			int32 PreEditRowIndex = INDEX_NONE;
			const FControlRigChannelValues::FSectionValues* PreEditRow = PreEditValues
				? PreEditValues->FindRow(*CurrentControlRigSection, SectionKeyTarget.KeyTick, PreEditRowIndex)
				: nullptr;

			bool bPreparedKeyTick = false;
			for (FRigControlElement* ControlElement : RigControls)
			{
				if (!ControlElement || !CurrentHierarchy->IsAnimatable(ControlElement) ||
					!CurrentControlRigSection->GetControlNameMask(ControlElement->GetFName()))
				{
					continue;
				}

				int32 StartChannelIndex = 0;
				int32 EndChannelIndex = 0;
				if (!UE::AIE::FControlRigKeys::GetStartEndIndicesForControl(CurrentControlRigSection, ControlElement,
					StartChannelIndex, EndChannelIndex))
				{
					continue;
				}

				const FControlSettingsTopology& ControlSettings = CurrentHierarchy->GetControlSettingsTopology(ControlElement);
				if (!DoesControlNeedKeyAtTime(*CurrentControlRigSection, ControlSettings, StartChannelIndex,
					EndChannelIndex, SectionKeyTarget.KeyTick, KeyHandlesScratch))
				{
					continue;
				}

				if (!bPreparedKeyTick)
				{
					if (!Transaction && GUndo == nullptr)
					{
						Transaction = MakeUnique<FScopedTransaction>(LOCTEXT("KeyControlRigPose", "Key Control Rig Pose"));
					}
					if (!bCurrentSectionModified)
					{
						CurrentControlRigSection->SetFlags(RF_Transactional);
						CurrentControlRigSection->Modify();
						bCurrentSectionModified = true;
					}
					if (!EnsureSectionContainsKeyTick(*CurrentControlRigSection, SectionKeyTarget.KeyTick))
					{
						break;
					}
					bPreparedKeyTick = true;
				}

				if (KeyControlChannelsAtEvaluatedTime(*CurrentControlRigSection, ControlSettings,
					StartChannelIndex, EndChannelIndex, DefaultInterpolation, SectionKeyTarget.KeyTick,
					PreEditRow, PreEditRowIndex))
				{
					bCurrentSectionNeedsTangents = true;
					bKeyedAnyControl = true;
				}
			}
		}
		if (bCurrentSectionNeedsTangents && CurrentControlRigSection)
		{
			AutoSetControlRigFloatChannelTangents(*CurrentControlRigSection);
		}
		return bKeyedAnyControl;
	}

	const FControlRigChannelValues::FSectionValues* FControlRigChannelValues::FindRow(
		const UMovieSceneControlRigParameterSection& Section, FFrameNumber Tick, int32& OutRowIndex) const
	{
		OutRowIndex = INDEX_NONE;
		for (const FSectionValues& SectionValues : Sections)
		{
			if (SectionValues.Section.Get() != &Section)
			{
				continue;
			}
			OutRowIndex = SectionValues.Ticks.IndexOfByKey(Tick);
			return OutRowIndex != INDEX_NONE ? &SectionValues : nullptr;
		}
		return nullptr;
	}

	bool FAnimGenOfflineEditorHelpers::CaptureControlRigChannelValues(TConstArrayView<UMovieSceneControlRigParameterTrack*> ControlRigTracks,
	                                                                         TConstArrayView<FFrameNumber> KeyTicks, bool bForce,
	                                                                         FControlRigChannelValues& InOutValues, bool bBaseLayerOnly)
	{
		TRACE_CPUPROFILER_EVENT_SCOPE(AnimGenOffline_CaptureControlRigChannelValues);
		// Sections can be split across stamp ticks, so each tick must resolve as it does for the hold keys.
		TArray<UMovieSceneControlRigParameterSection*, TInlineAllocator<4>> SectionsToCapture;
		if (!KeyTicks.IsEmpty())
		{
			int32 MaxNumSections = 0;
			for (const UMovieSceneControlRigParameterTrack* Track : ControlRigTracks)
			{
				if (Track)
				{
					MaxNumSections += FMath::Min(Track->GetAllSections().Num(), KeyTicks.Num());
				}
			}
			SectionsToCapture.Reserve(MaxNumSections);
			for (UMovieSceneControlRigParameterTrack* Track : ControlRigTracks)
			{
				if (!Track || !FAnimGenOfflineControlRigAuthoring::IsPoseTrack(Track))
				{
					continue;
				}
				for (const FFrameNumber KeyTick : KeyTicks)
				{
					if (UMovieSceneControlRigParameterSection* ControlRigSection = ResolveControlRigSectionToKey(*Track, KeyTick, bBaseLayerOnly))
					{
						SectionsToCapture.AddUnique(ControlRigSection);
					}
				}
			}
		}

		bool bUnchanged = !bForce && SectionsToCapture.Num() == InOutValues.Sections.Num();
		for (int32 SectionIndex = 0; bUnchanged && SectionIndex < SectionsToCapture.Num(); ++SectionIndex)
		{
			const FControlRigChannelValues::FSectionValues& Captured = InOutValues.Sections[SectionIndex];
			bUnchanged = Captured.Section.Get() == SectionsToCapture[SectionIndex] &&
				Captured.Signature == SectionsToCapture[SectionIndex]->GetSignature() &&
				Captured.Ticks == KeyTicks;
		}
		if (bUnchanged)
		{
			return false;
		}

		InOutValues.Sections.Reset(SectionsToCapture.Num());
		for (UMovieSceneControlRigParameterSection* ControlRigSection : SectionsToCapture)
		{
			const TArrayView<FMovieSceneFloatChannel*> Channels = ControlRigSection->GetChannelProxy().GetChannels<FMovieSceneFloatChannel>();

			FControlRigChannelValues::FSectionValues& SectionValues = InOutValues.Sections.AddDefaulted_GetRef();
			SectionValues.Section = ControlRigSection;
			SectionValues.Signature = ControlRigSection->GetSignature();
			SectionValues.Ticks = KeyTicks;
			SectionValues.NumChannels = Channels.Num();
			SectionValues.Values.SetNumZeroed(KeyTicks.Num() * Channels.Num());
			SectionValues.HasValue.Init(false, SectionValues.Values.Num());

			const UMovieSceneControlRigParameterTrack* OwnerTrack = ControlRigSection->GetTypedOuter<UMovieSceneControlRigParameterTrack>();
			const bool bRestrictCaptureRange = FAnimGenOfflineControlRigAuthoring::IsManagedTrack(OwnerTrack) && !FAnimGenOfflineControlRigAuthoring::OwnsTrack(OwnerTrack);
			int32 ValueIndex = 0;
			for (const FFrameNumber KeyTick : KeyTicks)
			{
				const FFrameTime KeyTime(KeyTick);
				for (const FMovieSceneFloatChannel* Channel : Channels)
				{
					float Value = 0.0f;
					if (Channel && (!bRestrictCaptureRange || ControlRigSection->GetRange().Contains(KeyTick)) && Channel->Evaluate(KeyTime, Value))
					{
						SectionValues.Values[ValueIndex] = Value;
						SectionValues.HasValue[ValueIndex] = true;
					}
					++ValueIndex;
				}
			}
		}
		return true;
	}

	bool FAnimGenOfflineEditorHelpers::MoveControlRigKeys(ISequencer& Sequencer, const FGuid& BindingGuid,
	                                                             TConstArrayView<TPair<FFrameNumber, FFrameNumber>> KeyMoves,
	                                                             TConstArrayView<TPair<FFrameNumber, FFrameNumber>> KeyCopies,
	                                                             bool bReplaceDestinationKeys)
	{
		if (KeyMoves.IsEmpty() && KeyCopies.IsEmpty())
		{
			return false;
		}

		TArray<UMovieSceneControlRigParameterTrack*> ControlRigTracks;
		FindControlRigTracksForBinding(Sequencer, BindingGuid, ControlRigTracks);

		for (UMovieSceneControlRigParameterTrack* Track : ControlRigTracks)
		{
			if (!Track || !FAnimGenOfflineControlRigAuthoring::IsManagedTrack(Track) || FAnimGenOfflineControlRigAuthoring::OwnsTrack(Track))
			{
				continue;
			}
			const auto CanTransfer = [Track, &Sequencer](const TPair<FFrameNumber, FFrameNumber>& Transfer)
			{
				UMovieSceneControlRigParameterSection* Source = ResolveControlRigSectionToKey(*Track, Transfer.Key, true, &Sequencer);
				return Source && Source == ResolveControlRigSectionToKey(*Track, Transfer.Value, true, &Sequencer);
			};
			for (const TPair<FFrameNumber, FFrameNumber>& KeyMove : KeyMoves)
			{
				if (!CanTransfer(KeyMove))
				{
					return false;
				}
			}
			for (const TPair<FFrameNumber, FFrameNumber>& KeyCopy : KeyCopies)
			{
				if (!CanTransfer(KeyCopy))
				{
					return false;
				}
			}
		}
		TArray<TPair<FFrameNumber, FFrameNumber>> SectionMoves;
		TArray<TPair<FFrameNumber, FFrameNumber>> SectionCopies;
		SectionMoves.Reserve(KeyMoves.Num());
		SectionCopies.Reserve(KeyCopies.Num());
		const FScopedTransaction Transaction(LOCTEXT("MoveControlRigPoseKeys", "Move Control Rig Pose Keys"), GUndo == nullptr);
		bool bTransferredAnyKey = false;
		TArray<FRigControlElement*> RigControls;
		FControlRigKeyTransferScratch TransferScratch;
		TransferScratch.Reserve(KeyMoves.Num() + KeyCopies.Num());
		for (UMovieSceneControlRigParameterTrack* Track : ControlRigTracks)
		{
			if (!Track || !FAnimGenOfflineControlRigAuthoring::IsPoseTrack(Track))
			{
				continue;
			}

			for (UMovieSceneSection* TrackSection : Track->GetAllSections())
			{
				UMovieSceneControlRigParameterSection* ControlRigSection = Cast<UMovieSceneControlRigParameterSection>(TrackSection);
				if (!ControlRigSection)
				{
					continue;
				}
				TConstArrayView<TPair<FFrameNumber, FFrameNumber>> Moves = KeyMoves;
				TConstArrayView<TPair<FFrameNumber, FFrameNumber>> Copies = KeyCopies;
				if (FAnimGenOfflineControlRigAuthoring::IsManagedTrack(Track) && !FAnimGenOfflineControlRigAuthoring::OwnsTrack(Track))
				{
					SectionMoves.Reset();
					SectionCopies.Reset();
					for (const TPair<FFrameNumber, FFrameNumber>& KeyMove : KeyMoves)
					{
						if (ResolveControlRigSectionToKey(*Track, KeyMove.Key, true, &Sequencer) == ControlRigSection)
						{
							SectionMoves.Add(KeyMove);
						}
					}
					for (const TPair<FFrameNumber, FFrameNumber>& KeyCopy : KeyCopies)
					{
						if (ResolveControlRigSectionToKey(*Track, KeyCopy.Key, true, &Sequencer) == ControlRigSection)
						{
							SectionCopies.Add(KeyCopy);
						}
					}
					Moves = SectionMoves;
					Copies = SectionCopies;
					if (Moves.IsEmpty() && Copies.IsEmpty())
					{
						continue;
					}
				}
				UControlRig* ControlRig = ControlRigSection->GetControlRig();
				if (!ControlRig)
				{
					continue;
				}

				URigHierarchy* Hierarchy = ControlRig->GetHierarchy();
				if (!Hierarchy)
				{
					continue;
				}

				RigControls.Reset();
				ControlRig->GetControlsInOrder(RigControls);
				bool bModifiedSectionKeys = false;

				// Record undo state lazily, right before the first channel actually changes, so a call
				// that transfers nothing leaves no section in the transaction and no no-op undo entry.
				const auto ModifySectionOnce = [ControlRigSection, &bModifiedSectionKeys]()
					{
						if (ControlRigSection && !bModifiedSectionKeys)
						{
							ControlRigSection->SetFlags(RF_Transactional);
							ControlRigSection->Modify();
						}
					};

				for (FRigControlElement* ControlElement : RigControls)
				{
					if (!ControlElement || !Hierarchy->IsAnimatable(ControlElement) ||
						!ControlRigSection->GetControlNameMask(ControlElement->GetFName()))
					{
						continue;
					}

					int32 StartChannelIndex = 0;
					int32 EndChannelIndex = 0;
					if (!UE::AIE::FControlRigKeys::GetStartEndIndicesForControl(ControlRigSection, ControlElement,
						StartChannelIndex, EndChannelIndex))
					{
						continue;
					}

					VisitControlChannels(*ControlRigSection, Hierarchy->GetControlSettingsTopology(ControlElement),
						StartChannelIndex, EndChannelIndex,
						[&Moves, &Copies, bReplaceDestinationKeys, &TransferScratch, &bModifiedSectionKeys, &ModifySectionOnce](FMovieSceneChannel& Channel)
						{
							bModifiedSectionKeys |= TransferControlChannelKeys(Channel, Moves, Copies, bReplaceDestinationKeys,
								TransferScratch, ModifySectionOnce);
						});
				}

				if (bModifiedSectionKeys)
				{
					for (const TPair<FFrameNumber, FFrameNumber>& KeyMove : Moves)
					{
						EnsureSectionContainsKeyTick(*ControlRigSection, KeyMove.Value);
					}
					for (const TPair<FFrameNumber, FFrameNumber>& KeyCopy : Copies)
					{
						EnsureSectionContainsKeyTick(*ControlRigSection, KeyCopy.Value);
					}
					bTransferredAnyKey = true;
				}
			}
		}
		return bTransferredAnyKey;
	}

	void FAnimGenOfflineEditorHelpers::SampleActorTransforms(AActor* Actor,
	                                                         ISequencer& Sequencer,
	                                                         const FFrameRate& FrameRate,
	                                                         const TArray<FFrameNumber>& FrameNumbers,
	                                                         TArray<FTransform>& OutTransforms)
	{
		SampleActorTransforms(Actor, Sequencer, FrameRate, FrameNumbers, OutTransforms, true);
	}

	void FAnimGenOfflineEditorHelpers::SampleActorTransforms(AActor* Actor,
	                                                         ISequencer& Sequencer,
	                                                         const FFrameRate& FrameRate,
	                                                         const TArray<FFrameNumber>& FrameNumbers,
	                                                         TArray<FTransform>& OutTransforms,
	                                                         bool bMuteGeneratorTracks)
	{
		using namespace UE::MovieScene;

		if (Actor == nullptr || !Sequencer.GetFocusedMovieSceneSequence())
		{
			OutTransforms.Reset();
			return;
		}

		const FQualifiedFrameTime OriginalTime = Sequencer.GetGlobalTime();

		OutTransforms.Reset();
		OutTransforms.Init(FTransform::Identity, FrameNumbers.Num());

		const float DisplayRate = static_cast<float>(FrameRate.AsDecimal());
		const float DeltaTime = DisplayRate > 0.0f
			? 1.0f / DisplayRate
			: 1.0f / 30.0f;

		struct FTransformProvider
		{
			FTransformProvider(AActor* InActor, ISequencer& InSequencer, const FGuid& InBinding, float InDeltaTime)
				: Sequencer(InSequencer)
				, Binding(InBinding)
				, Actor(InActor)
				, Component(InActor->GetRootComponent())
				, DeltaTime(InDeltaTime)
			{
			}

			// Returns false when no actor is bound at the evaluated frame, such as a spawnable outside its spawn range.
			bool GetTransform(FTransform& OutTransform)
			{
				if (!Actor.IsValid() && Binding.IsValid())
				{
					// Sequencer respawns a spawnable as a new actor, so the binding is looked up again.
					AActor* BoundActor = nullptr;
					for (const TWeakObjectPtr<UObject>& WeakObject : Sequencer.FindBoundObjects(Binding, Sequencer.GetFocusedTemplateID()))
					{
						BoundActor = Cast<AActor>(WeakObject.Get());
						if (BoundActor != nullptr)
						{
							break;
						}
					}
					Actor = BoundActor;
					Component = BoundActor != nullptr ? BoundActor->GetRootComponent() : nullptr;
				}

				AActor* Parent = Actor.Get();
				const USceneComponent* RootComponent = Component.Get();
				if (Parent == nullptr || RootComponent == nullptr)
				{
					return false;
				}

				while (Parent)
				{
					Parent->GetComponents(MeshComps, true);

					for (USkeletalMeshComponent* MeshComp : MeshComps)
					{
						MeshComp->TickAnimation(DeltaTime, false);
						MeshComp->RefreshBoneTransforms();
						MeshComp->RefreshFollowerComponents();
						MeshComp->UpdateComponentToWorld();
						MeshComp->FinalizeBoneTransform();
					}

					if (ACameraRig_Rail* RigRailActor = Cast<ACameraRig_Rail>(Parent))
					{
						RigRailActor->Tick(DeltaTime);
					}

					Parent = Parent->GetAttachParentActor();
				}

				OutTransform = RootComponent->GetComponentToWorld();
				return true;
			}

			ISequencer& Sequencer;
			FGuid Binding;
			TWeakObjectPtr<AActor> Actor = nullptr;
			TWeakObjectPtr<USceneComponent> Component = nullptr;
			float DeltaTime = 1.0f / 30.0f;

			// Scratch buffer reused across the per-frame calls so GetComponents does not heap allocate each frame.
			TArray<USkeletalMeshComponent*, TInlineAllocator<8>> MeshComps;
		};

		// Muted generator tracks keep the already-generated animation out of the transform. Muting marks
		// the track changed (enough to recompile). Don't notify the sequencer or it rebuilds the tree.
		const UMovieScene* MovieScene = Sequencer.GetFocusedMovieSceneSequence()->GetMovieScene();
		if (!MovieScene)
		{
			OutTransforms.Reset();
			return;
		}
		const FGuid Binding = GetBindingGuidForActor(Sequencer, Actor);
		TUniquePtr<FScopedControlRigPoseSource> PoseSource;
		bool bMutedGeneratorTracks = false;
		if (bMuteGeneratorTracks)
		{
			if (FAnimGenOfflineControlRigAuthoring::FindTrack(Sequencer, Binding))
			{
				PoseSource = MakeUnique<FScopedControlRigPoseSource>(Sequencer, Binding, EControlRigPoseSource::Authored);
			}
			else
			{
				SetTracksMuted<UAnimGenOfflineGeneratorTrack>(*MovieScene, Binding, true);
				bMutedGeneratorTracks = true;
			}
		}

		FTransformProvider Provider(Actor, Sequencer, Binding, DeltaTime);
		bool bSampledAllFrames = true;
		MovieSceneToolHelpers::RunSequencerTask(&Sequencer, Actor->GetWorld(), FrameNumbers,
			[&OutTransforms, &Provider, &bSampledAllFrames](int32 Index)
				{
					if (OutTransforms.IsValidIndex(Index) && !Provider.GetTransform(OutTransforms[Index]))
					{
						bSampledAllFrames = false;
					}
				});

		if (bMutedGeneratorTracks)
		{
			SetTracksMuted<UAnimGenOfflineGeneratorTrack>(*MovieScene, Binding, false);
		}

		// An identity placeholder would pass as a sampled transform, so a frame without the actor fails the sample.
		if (!bSampledAllFrames)
		{
			OutTransforms.Reset();
		}

		// Wind each quaternion onto the previous frame's hemisphere so interpolation never goes the long
		// way, even when the trajectory accumulates more than 180 degrees of rotation over the range.
		if (OutTransforms.Num() > 1)
		{
			FQuat PreviousQuat = OutTransforms[0].GetRotation();
			for (int32 Index = 1; Index < OutTransforms.Num(); ++Index)
			{
				FQuat CurrentQuat = OutTransforms[Index].GetRotation();
				const double DotProduct = PreviousQuat | CurrentQuat;
				if (DotProduct < 0.0)
				{
					CurrentQuat = -CurrentQuat;
					OutTransforms[Index].SetRotation(CurrentQuat);
				}
				PreviousQuat = CurrentQuat;
			}
		}

		Sequencer.SetGlobalTime(OriginalTime.Time, false);
		Sequencer.ForceEvaluate();
	}

	void FAnimGenOfflineEditorHelpers::UpdateAttachParentRails(const AActor& Actor)
	{
		// A nested rail places its mount from its own actor transform, which its parent rail moves when that ticks.
		TArray<ACameraRig_Rail*, TInlineAllocator<4>> Rails;
		for (AActor* Parent = Actor.GetAttachParentActor(); Parent != nullptr; Parent = Parent->GetAttachParentActor())
		{
			if (ACameraRig_Rail* Rail = Cast<ACameraRig_Rail>(Parent))
			{
				Rails.Add(Rail);
			}
		}
		for (int32 RailIndex = Rails.Num() - 1; RailIndex >= 0; --RailIndex)
		{
			Rails[RailIndex]->Tick(0.0f);
		}
	}

	void FAnimGenOfflineEditorHelpers::SampleActorBoneTransforms(AActor* Actor,
	                                                             USkeletalMeshComponent* MeshComp,
	                                                             ISequencer& Sequencer,
	                                                             const FFrameRate& FrameRate,
	                                                             const TArray<FFrameNumber>& FrameNumbers,
	                                                             TArray<FTransform>& OutBoneTransforms,
	                                                             TArray<FName>& OutBoneNames,
	                                                             bool bMuteGeneratorTracks,
	                                                             TArray<FTransform>* OutActorTransforms)
	{
		using namespace UE::MovieScene;

		OutBoneTransforms.Reset();
		OutBoneNames.Reset();
		if (OutActorTransforms)
		{
			OutActorTransforms->Reset();
		}

		if (!Actor || !MeshComp || !Sequencer.GetFocusedMovieSceneSequence())
		{
			return;
		}

		TArray<UAnimGenOfflineGeneratorSection*> CharacterSections;
		CollectAllGeneratorSectionsForBinding(Sequencer, GetBindingGuidForActor(Sequencer, Actor), CharacterSections);
		for (const UAnimGenOfflineGeneratorSection* CharacterSection : CharacterSections)
		{
			if (CharacterSection && CharacterSection->HasExplicitMainMesh())
			{
				FText Error;
				SampleCharacterBoneTransforms(*CharacterSection, Sequencer, FrameRate, FrameNumbers, OutBoneTransforms, OutBoneNames,
					bMuteGeneratorTracks, OutActorTransforms, Error);
				return;
			}
		}

		const USkeletalMesh* SkeletalMesh = MeshComp->GetSkeletalMeshAsset();
		if (!SkeletalMesh)
		{
			return;
		}

		const FReferenceSkeleton& RefSkeleton = SkeletalMesh->GetRefSkeleton();
		const int32 NumBones = RefSkeleton.GetNum();
		const int32 NumFrames = FrameNumbers.Num();
		if (NumBones == 0 || NumFrames == 0)
		{
			return;
		}

		// Resolve bone names once. Bone order matches the reference skeleton, so the BoneIndex passed
		// to USkeletalMeshComponent::GetBoneTransform corresponds 1:1 with OutBoneNames[BoneIndex].
		OutBoneNames.SetNumUninitialized(NumBones);
		for (int32 BoneIndex = 0; BoneIndex < NumBones; ++BoneIndex)
		{
			OutBoneNames[BoneIndex] = RefSkeleton.GetBoneName(BoneIndex);
		}

		// Single allocation for the flat (NumFrames * NumBones) buffer, indexed [FrameIndex * NumBones + BoneIndex].
		// Identity filled because a frame whose actor or mesh component went away writes no slice at all, and
		// the caller cannot tell garbage transforms from sampled ones.
		OutBoneTransforms.Init(FTransform::Identity, NumFrames * NumBones);
		if (OutActorTransforms)
		{
			OutActorTransforms->Init(FTransform::Identity, NumFrames);
		}

		const FQualifiedFrameTime OriginalTime = Sequencer.GetGlobalTime();

		const float DisplayRate = static_cast<float>(FrameRate.AsDecimal());
		const float DeltaTime = DisplayRate > 0.0f
			? 1.0f / DisplayRate
			: 1.0f / 30.0f;

		// Muting the generator track keeps its animation out of the sampled bone pose. A layered Control
		// Rig needs it unmuted as its pose base. Muting marks the track changed (enough to recompile).
		// Don't notify the sequencer or it rebuilds the tree.
		const UMovieScene* MovieScene = Sequencer.GetFocusedMovieSceneSequence()->GetMovieScene();
		if (!MovieScene)
		{
			OutBoneTransforms.Reset();
			OutBoneNames.Reset();
			if (OutActorTransforms)
			{
				OutActorTransforms->Reset();
			}
			return;
		}
		const FGuid Binding = GetBindingGuidForActor(Sequencer, Actor);
		if (bMuteGeneratorTracks)
		{
			SetTracksMuted<UAnimGenOfflineGeneratorTrack>(*MovieScene, Binding, true);
		}

		// Force LOD 0 for the scrub so every reference-skeleton bone is freshly evaluated. At a reduced
		// LOD the non-required bones keep stale transforms and the captured pose mixes frames.
		const int32 PreviousForcedLOD = MeshComp->GetForcedLOD();
		MeshComp->SetForcedLOD(1);
		MeshComp->UpdateLODStatus();

		// Captured by value into the lambda. Pre-resolved here so we don't pay per-frame for the lookup.
		TWeakObjectPtr<AActor> WeakActor(Actor);
		TWeakObjectPtr<USkeletalMeshComponent> WeakMeshComp(MeshComp);

		// Scratch buffer reused across the per-frame calls so GetComponents does not heap allocate each frame.
		TArray<USkeletalMeshComponent*, TInlineAllocator<8>> MeshComps;

		MovieSceneToolHelpers::RunSequencerTask(&Sequencer, Actor->GetWorld(), FrameNumbers,
			[&OutBoneTransforms, OutActorTransforms, NumBones, DeltaTime, WeakActor, WeakMeshComp, &MeshComps](int32 FrameIndex)
				{
					if (!WeakActor.IsValid() || !WeakMeshComp.IsValid())
					{
						return;
					}

					const AActor* ActorPtr = WeakActor.Get();

					// Tick every skeletal mesh up the actor parent chain so attachments evaluate correctly.
					AActor* Parent = WeakActor.Get();
					while (Parent)
					{
						if (ACameraRig_Rail* RigRailActor = Cast<ACameraRig_Rail>(Parent))
						{
							RigRailActor->Tick(DeltaTime);
						}

						Parent->GetComponents(MeshComps, true);

						for (USkeletalMeshComponent* SkelComp : MeshComps)
						{
							SkelComp->TickAnimation(DeltaTime, false);
							SkelComp->RefreshBoneTransforms();
							SkelComp->RefreshFollowerComponents();
							SkelComp->UpdateComponentToWorld();
							SkelComp->FinalizeBoneTransform();
						}

						Parent = Parent->GetAttachParentActor();
					}

					const USkeletalMeshComponent* TargetMeshComp = WeakMeshComp.Get();
					const TArray<FTransform>& ComponentSpaceTransforms = TargetMeshComp->GetComponentSpaceTransforms();
					const int32 OutOffset = FrameIndex * NumBones;
					const int32 NumValid = FMath::Min(NumBones, ComponentSpaceTransforms.Num());
					const FTransform ActorTransform = ActorPtr->GetTransform();
					if (OutActorTransforms)
					{
						(*OutActorTransforms)[FrameIndex] = ActorTransform;
					}
					// Component space is relative to the mesh component, not the actor, and a bound mesh is
					// not guaranteed to be the actor root. The live capture path composes the same way.
					const FTransform ComponentTransform = TargetMeshComp->GetComponentTransform();
					for (int32 BoneIndex = 0; BoneIndex < NumValid; ++BoneIndex)
					{
						OutBoneTransforms[OutOffset + BoneIndex] = ComponentSpaceTransforms[BoneIndex] * ComponentTransform;
					}
					for (int32 BoneIndex = NumValid; BoneIndex < NumBones; ++BoneIndex)
					{
						OutBoneTransforms[OutOffset + BoneIndex] = FTransform::Identity;
					}
				});

		MeshComp->SetForcedLOD(PreviousForcedLOD);
		MeshComp->UpdateLODStatus();

		if (bMuteGeneratorTracks)
		{
			SetTracksMuted<UAnimGenOfflineGeneratorTrack>(*MovieScene, Binding, false);
		}

		Sequencer.SetGlobalTime(OriginalTime.Time, false);
		Sequencer.ForceEvaluate();
	}

	UWorld* FAnimGenOfflineEditorHelpers::GetSequencerWorld(const ISequencer& InSequencer)
	{
		if (const UObject* Context = InSequencer.GetPlaybackContext())
		{
			if (UWorld* World = Context->GetWorld())
			{
				return World;
			}
		}

		if (const UObject* Sequence = InSequencer.GetFocusedMovieSceneSequence())
		{
			if (UWorld* World = Sequence->GetWorld())
			{
				return World;
			}
		}

		if (GIsEditor && GEditor)
		{
			return GEditor->GetEditorWorldContext().World();
		}

		return nullptr;
	}

	// Set up a freshly spawned trajectory spline actor: two curve points on a straight local segment,
	// visualization disabled, and manual drive mode so the rail position track controls the motion.
	static void ConfigureTrajectorySplineActor(AAnimGenOfflineSplineActor& SplineActor, bool bUseSplinePointRotation, const FColor& SplineColor)
	{
		SplineActor.GetRootComponent()->SetMobility(EComponentMobility::Movable);
		SplineActor.Tags.AddUnique(FName("AnimGenOffline_SplineActor"));
		SplineActor.bUsePointRotation = bUseSplinePointRotation;

		UCineSplineComponent* SplineComponent = SplineActor.GetSplineComponent();
		SplineComponent->SetUnselectedSplineSegmentColor(SplineColor);
		SplineComponent->ClearSplinePoints(false);
		SplineComponent->SetClosedLoop(false);
		SplineComponent->AddSplinePoint(FVector(0, 0, 0), ESplineCoordinateSpace::Local, false);
		SplineComponent->AddSplinePoint(FVector(0, 300, 0), ESplineCoordinateSpace::Local, false);
		for (int32 SplinePointIndex = 0; SplinePointIndex < SplineComponent->GetNumberOfSplinePoints(); ++SplinePointIndex)
		{
			SplineComponent->SetSplinePointType(SplinePointIndex, ESplinePointType::Curve, false);
			SplineComponent->SetAbsolutePositionAtSplinePoint(SplinePointIndex, static_cast<float>(SplinePointIndex + 1));
		}

		SplineComponent->bShouldVisualizePointRotation = false;
		SplineComponent->UpdateSpline();
		SplineComponent->MarkRenderStateDirty();
		SplineActor.bUseAbsolutePosition = false;
		SplineActor.bDisplaySpeedHeatmap = false;
		SplineActor.bShowRailVisualization = false;
		SplineActor.DriveMode = ECineCameraRigRailDriveMode::Manual;
	}

	// Add a CurrentPositionOnRail section with 0 to 1 keys over the range so the character traverses
	// the full spline across the section.
	static void CreateRailPositionKeys(UMovieSceneFloatTrack& FloatTrack, const TRange<FFrameNumber>& Range)
	{
		UMovieSceneFloatSection* FloatSection = Cast<UMovieSceneFloatSection>(FloatTrack.CreateNewSection());
		check(FloatSection);
		FloatSection->SetRange(Range);
		FloatTrack.UMovieSceneTrack::AddSection(*FloatSection);

		if (FMovieSceneFloatChannel* FloatChannel = FloatSection->GetChannelProxy().GetChannel<FMovieSceneFloatChannel>(0))
		{
			// SetRange above makes the upper bound exclusive, so the terminal key folds one tick inside it
			// or it lands outside the section and never evaluates.
			const FFrameNumber FirstTick = Range.GetLowerBoundValue();
			const FFrameNumber LastTick = Range.GetUpperBoundValue() - 1;

			TMovieSceneChannelData<FMovieSceneFloatValue> ChannelData = FloatChannel->GetData();
			ChannelData.AddKey(FirstTick, FMovieSceneFloatValue(0.0f));
			if (LastTick > FirstTick)
			{
				ChannelData.AddKey(LastTick, FMovieSceneFloatValue(1.0f));
			}
		}
	}

	// Sequencer labels an actor it spawns with the name of its spawnable. An instance spawned before the spawnable got its name takes
	// that name here, so a later spawn does not change its label. The template is no instance and keeps its label.
	static void LabelSpawnedActor(AActor* SpawnedActor, const UObject* ActorTemplate, const FString& SpawnableName)
	{
		if (!SpawnedActor || SpawnedActor == ActorTemplate || SpawnableName.IsEmpty() || SpawnedActor->GetActorLabel(false) == SpawnableName)
		{
			return;
		}
		SpawnedActor->SetActorLabel(SpawnableName, false);
	}

	// Add a transform track holding one infinite section, its channel defaults seeded with the actor's
	// relative transform, so the track starts out matching where the actor already is.
	static void CreateTransformTrackWithDefaults(UMovieScene& MovieScene, const FGuid& BindingGuid, const FTransform& RelativeTransform)
	{
		UMovieScene3DTransformTrack* TransformTrack = FAnimGenOfflineHelpers::CreateTransformTrack(&MovieScene, BindingGuid);
		if (!TransformTrack)
		{
			return;
		}

		UMovieScene3DTransformSection* TransformSection = Cast<UMovieScene3DTransformSection>(TransformTrack->CreateNewSection());
		if (!TransformSection)
		{
			return;
		}
		TransformSection->SetRange(TRange<FFrameNumber>::All());
		TransformTrack->UMovieSceneTrack::AddSection(*TransformSection);

		const FVector Location = RelativeTransform.GetLocation();
		const FRotator Rotation = RelativeTransform.Rotator();
		const FVector Scale = RelativeTransform.GetScale3D();

		// The section's double channels are ordered Location XYZ, Rotation XYZ (roll, pitch, yaw), Scale XYZ.
		const double ChannelDefaults[] = {
			Location.X, Location.Y, Location.Z,
			Rotation.Roll, Rotation.Pitch, Rotation.Yaw,
			Scale.X, Scale.Y, Scale.Z
		};

		const TArrayView<FMovieSceneDoubleChannel*> DoubleChannels = TransformSection->GetChannelProxy().GetChannels<FMovieSceneDoubleChannel>();
		const int32 NumChannels = FMath::Min(static_cast<int32>(UE_ARRAY_COUNT(ChannelDefaults)), DoubleChannels.Num());
		for (int32 ChannelIndex = 0; ChannelIndex < NumChannels; ++ChannelIndex)
		{
			if (DoubleChannels[ChannelIndex])
			{
				DoubleChannels[ChannelIndex]->SetDefault(ChannelDefaults[ChannelIndex]);
			}
		}
	}

	void FAnimGenOfflineEditorHelpers::AddCharacterToSequencer(ISequencer& Sequencer,
	                                                           const FAnimGenOfflineCreateCharacterInput& Input,
	                                                           AActor* MainActor,
	                                                           AAnimGenOfflineSplineActor* SplineActor,
	                                                           FAnimGenOfflineCreateCharacterOutput& Output,
	                                                           FText* OutError)
	{
		UMovieSceneSequence* FocusedSequence = Sequencer.GetFocusedMovieSceneSequence();
		if (!FocusedSequence || !MainActor)
		{
			return;
		}
		FocusedSequence->Modify();

		UMovieScene* MovieScene = FocusedSequence->GetMovieScene();
		if (!MovieScene)
		{
			return;
		}

		// The first character added to an empty sequence defines its content, so the play range and the
		// view are fitted to the new generator section below once it exists.
		const bool bSequenceWasEmpty = MovieScene->GetPossessableCount() == 0 && MovieScene->GetSpawnableCount() == 0
			&& MovieScene->GetTracks().IsEmpty() && MovieScene->GetCameraCutTrack() == nullptr;

		UMovieSceneFolder* NewFolder = Input.ExistingActorBinding.IsValid() ? FindFolderForGuid(MovieScene, Input.ExistingActorBinding) : nullptr;
		if (!Input.ExistingActorBinding.IsValid())
		{
			NewFolder = NewObject<UMovieSceneFolder>(MovieScene, NAME_None, RF_Transactional);
			NewFolder->SetFolderName(FName(Input.FolderName));
		}
		// AddRootFolder doesn't call Modify() itself (unlike AddTrack / AddSpawnable / AddPossessable).
		// Without this, undo leaves stale entries in RootFolders and crashes FFolderModel::OnConstruct.
		MovieScene->Modify();
		if (NewFolder && !Input.ExistingActorBinding.IsValid())
		{
			MovieScene->AddRootFolder(NewFolder);
		}

		const FString MainActorBindingName = MainActor->GetName();
		const FString SplineBindingName = MainActor->GetName() + TEXT("_Spline");

		FGuid Binding;
		FGuid SplineBinding;
		if (Input.bSpawnable)
		{
			if (Input.PreparedActor)
			{
				UWorld* SourceWorld = MainActor->GetWorld();
				if (!SourceWorld)
				{
					return;
				}
				FText SpawnError;
				AActor* DefaultActor = SpawnCharacterBlueprintDefaults(*SourceWorld, *MainActor->GetClass(), SpawnError);
				if (!DefaultActor)
				{
					if (OutError)
					{
						*OutError = MoveTemp(SpawnError);
					}
					return;
				}
				Binding = Sequencer.MakeNewSpawnable(*DefaultActor, nullptr, false);
				SourceWorld->DestroyActor(DefaultActor);
			}
			else
			{
				Binding = Sequencer.MakeNewSpawnable(*MainActor, nullptr, false);
			}
			if (FMovieSceneSpawnable* MainSpawnable = MovieScene->FindSpawnable(Binding))
			{
				MainSpawnable->SetName(MainActorBindingName);
			}
			if (!Binding.IsValid())
			{
				return;
			}
			UObject* ActorTemplate = MovieSceneHelpers::GetObjectTemplate(FocusedSequence, Binding, Sequencer.GetSharedPlaybackState());
			if (ActorTemplate)
			{
				ActorTemplate->ClearFlags(RF_Transient);
			}
			UMovieSceneSpawnTrack* SpawnTrack = MovieScene->AddTrack<UMovieSceneSpawnTrack>(Binding);
			if (!SpawnTrack)
			{
				return;
			}
			UMovieSceneBoolSection* SpawnSection = Cast<UMovieSceneBoolSection>(SpawnTrack->CreateNewSection());
			if (!SpawnSection)
			{
				return;
			}
			SpawnSection->GetChannel().SetDefault(true);
			SpawnSection->SetRange(TRange<FFrameNumber>::All());
			SpawnTrack->UMovieSceneTrack::AddSection(*SpawnSection);
			SpawnTrack->SetObjectId(Binding);

			if (SplineActor)
			{
				SplineBinding = Sequencer.MakeNewSpawnable(*SplineActor);
				if (FMovieSceneSpawnable* SplineSpawnable = MovieScene->FindSpawnable(SplineBinding))
				{
					SplineSpawnable->SetName(SplineBindingName);
				}
				// The rail position track drives the spline actor, so its transform track always goes.
				if (UMovieSceneTrack* SplineTransformTrack = MovieScene->
					FindTrack(UMovieScene3DTransformTrack::StaticClass(), SplineBinding, "Transform"))
				{
					MovieScene->RemoveTrack(*SplineTransformTrack);
				}
			}
		}
		else
		{
			Binding = Input.ExistingActorBinding;
			if (!Binding.IsValid())
			{
				Binding = MovieScene->AddPossessable(MainActorBindingName, MainActor->GetClass());
				FocusedSequence->BindPossessableObject(Binding, *MainActor, MainActor->GetWorld());
			}

			FMovieScenePossessable* MovieScenePossessable = MovieScene->FindPossessable(Binding);
			if (MovieScenePossessable && !Input.ExistingActorBinding.IsValid())
			{
				MovieScenePossessable->SetName(MainActorBindingName);
			}

			if (SplineActor)
			{
				SplineBinding = MovieScene->AddPossessable(SplineBindingName, SplineActor->GetClass());
				FocusedSequence->BindPossessableObject(SplineBinding, *SplineActor, SplineActor->GetWorld());

				FMovieScenePossessable* SplinePossessable = MovieScene->FindPossessable(SplineBinding);
				if (ensure(SplinePossessable))
				{
					SplinePossessable->SetName(SplineBindingName);
				}
			}
		}

		const USceneComponent* RootComponent = MainActor->GetRootComponent();
		FTransform CharacterRelativeTransform = RootComponent ? RootComponent->GetRelativeTransform() : FTransform::Identity;
		if (Input.PreparedActor && !Input.ExistingActor && SplineActor && !SplineActor->bUsePointRotation)
		{
			const USkeletalMeshComponent* MainMesh = Input.MainMesh.ResolveComponent(*MainActor);
			if (!MainMesh)
			{
				return;
			}
			const FQuat MeshToActorRotation = MainActor->GetActorQuat().Inverse() * MainMesh->GetComponentQuat();
			CharacterRelativeTransform.SetRotation(FRotator(0.0f, -90.0f, 0.0f).Quaternion() * MeshToActorRotation.Inverse());
			AActor* ActorTemplate = Cast<AActor>(MovieSceneHelpers::GetObjectTemplate(FocusedSequence, Binding, Sequencer.GetSharedPlaybackState()));
			if (!ActorTemplate)
			{
				return;
			}
			ActorTemplate->SetActorRelativeTransform(CharacterRelativeTransform);
			AActor* SpawnedActor = Cast<AActor>(Sequencer.FindSpawnedObjectOrTemplate(Binding));
			if (SpawnedActor && SpawnedActor != ActorTemplate)
			{
				SpawnedActor->SetActorRelativeTransform(CharacterRelativeTransform);
			}
		}

		// The track starts with the same relative placement stored in the character's spawn template.
		if (Input.bAddTransformTrack && !Input.ExistingActor)
		{
			CreateTransformTrackWithDefaults(*MovieScene, Binding, CharacterRelativeTransform);
		}

		UAnimGenOfflineGeneratorTrack* GeneratorTrack = MovieScene->AddTrack<UAnimGenOfflineGeneratorTrack>(Binding);
		check(GeneratorTrack);

		UAnimGenOfflineGeneratorSection* GeneratorSection = Cast<UAnimGenOfflineGeneratorSection>(GeneratorTrack->CreateNewSection());
		check(GeneratorSection);
		GeneratorSection->SetRange(TRange<FFrameNumber>(0, MovieScene->GetTickResolution().AsFrameNumber(DefaultGeneratorSectionDurationSeconds)));
		GeneratorTrack->UMovieSceneTrack::AddSection(*GeneratorSection);
		GeneratorSection->SetOwnsCharacterActor(Input.ExistingActor == nullptr);
		if (!Input.MainMesh.IsEmpty())
		{
			USkeletalMeshComponent* MainMesh = Input.MainMesh.ResolveComponent(*MainActor);
			FMovieSceneBindingReferences* References = FocusedSequence->GetBindingReferences();
			if (MainMesh && References)
			{
				const FGuid ComponentBinding = MovieScene->AddPossessable(MainMesh->GetName(), MainMesh->GetClass());
				if (FMovieScenePossessable* Possessable = MovieScene->FindPossessable(ComponentBinding))
				{
					Possessable->SetParent(Binding, MovieScene);
				}
				FUniversalObjectLocator Locator;
				Locator.AddFragment<FAnimGenOfflineComponentLocator>(Input.MainMesh);
				References->AddBinding(ComponentBinding, MoveTemp(Locator));
				MovieScene->TagBinding("AnimGenOfflineMainMesh", UE::MovieScene::FFixedObjectBindingID(ComponentBinding, MovieSceneSequenceID::Root));
				FAnimGenOfflineCharacterContext CharacterContext;
				FText CharacterError;
				if (FAnimGenOfflineCharacterContext::Inspect(*MainActor, Input.MainMesh, CharacterContext, CharacterError))
				{
					GeneratorSection->ConfigureMainMesh(ComponentBinding, Input.MainMesh, CharacterContext.ComponentToActor);
				}
			}
		}

		// Prefer the caller-supplied instance. Create a default only when requested.
		// The supplied instance is reparented under the section (Instanced UPROPERTY contract).
		UAnimGenOfflinePoseGenerator* Generator = Input.PoseGenerator;
		if (Generator)
		{
			// Drop REN_DoNotDirty so the rename is captured by the surrounding transaction and dirties the package.
			Generator->Rename(nullptr, GeneratorSection, REN_DontCreateRedirectors);
		}
		else if (Input.bCreateDefaultPoseGenerator)
		{
			FAnimGenOfflineModule& EditorModule = FModuleManager::LoadModuleChecked<FAnimGenOfflineModule>("AnimGenOffline");
			Generator = EditorModule.CreateDefaultPoseGenerator(GeneratorSection);
		}
		if (Generator)
		{
			GeneratorSection->SetPoseGenerator(Generator);
		}

		// Without a spline and without a transform track there is no authored trajectory to follow,
		// so the generator falls back to its own constraints (target transforms and poses).
		if (Generator && !Input.bCreateSpline && !Input.bAddTransformTrack)
		{
			Generator->SetMovementSource(EAnimGenOfflineMovementSource::GeneratedAnimation);
		}

		if (NewFolder && !Input.ExistingActorBinding.IsValid())
		{
			if (SplineBinding.IsValid())
			{
				NewFolder->AddChildObjectBinding(SplineBinding);
			}
			NewFolder->AddChildObjectBinding(Binding);
		}

		if (SplineBinding.IsValid())
		{
			UMovieScene3DAttachTrack* AttachTrack = MovieScene->AddTrack<UMovieScene3DAttachTrack>(Binding);
			check(AttachTrack);
			UMovieScene3DAttachSection* AttachSection = Cast<UMovieScene3DAttachSection>(AttachTrack->CreateNewSection());
			check(AttachSection);
			const FMovieSceneObjectBindingID SplineObjectBinding(SplineBinding);
			AttachSection->SetConstraintBindingID(SplineObjectBinding);
			AttachSection->SetCompletionMode(EMovieSceneCompletionMode::KeepState);
			AttachSection->SetRange(GeneratorSection->GetRange());
			AttachTrack->UMovieSceneTrack::AddSection(*AttachSection);

			// Drives the character along the spline via the CurrentPositionOnRail property.
			const FName SplinePropertyName = TEXT("CurrentPositionOnRail");
			UMovieSceneFloatTrack* FloatTrack = FAnimGenOfflineHelpers::FindOrCreateFloatTrack(MovieScene, SplineBinding, SplinePropertyName);
			check(FloatTrack);

			CreateRailPositionKeys(*FloatTrack, GeneratorSection->GetRange());

			Output.AttachTrack = AttachTrack;
			Output.AttachSection = AttachSection;
		}

		if (bSequenceWasEmpty)
		{
			MovieScene->SetPlaybackRange(GeneratorSection->GetRange());
		}

		Sequencer.NotifyMovieSceneDataChanged(EMovieSceneDataChangeType::RefreshAllImmediately);

		// Zoom after the refresh so the fitted view range is not stomped by the data-change handling.
		if (bSequenceWasEmpty)
		{
			ZoomSequencerToPlayRange(Sequencer, /*bAnimateViewTransition*/ false);
		}

		Output.GeneratorTrack = GeneratorTrack;
		Output.GeneratorSection = GeneratorSection;
		Output.Folder = NewFolder;
		Output.MainActorBinding = Binding;
		Output.SplineActorBinding = SplineBinding;
		Output.bCreatedSpline = SplineActor != nullptr;

		if (Input.bSpawnable)
		{
			// For spawnables, the original MainActor/SplineActor passed in were used as templates.
			// The live actors in the world are the spawned instances owned by the spawn register.
			Output.MainActor = Cast<AActor>(Sequencer.FindSpawnedObjectOrTemplate(Binding));
			LabelSpawnedActor(Output.MainActor.Get(), MovieSceneHelpers::GetObjectTemplate(FocusedSequence, Binding, Sequencer.GetSharedPlaybackState()),
				MainActorBindingName);
			if (SplineBinding.IsValid())
			{
				Output.SplineActor = Cast<AAnimGenOfflineSplineActor>(Sequencer.FindSpawnedObjectOrTemplate(SplineBinding));
				LabelSpawnedActor(Output.SplineActor.Get(), MovieSceneHelpers::GetObjectTemplate(FocusedSequence, SplineBinding, Sequencer.GetSharedPlaybackState()),
					SplineBindingName);
			}
		}
		else
		{
			Output.MainActor = MainActor;
			Output.SplineActor = SplineActor;
		}

		// Folder expansion is intentionally deferred to the caller after the final RefreshAllImmediately,
		// otherwise RequestScrollIntoView side effects can overwrite it.
		ExpandBindingInOutliner(Sequencer, Binding);
		SelectBindingInOutliner(Sequencer, Binding, true, true);
	}

	bool FAnimGenOfflineEditorHelpers::CreateCharacter(FAnimGenOfflineCreateCharacterInput& Input,
	                                                   FAnimGenOfflineCreateCharacterOutput& Output)
	{
		if (!Input.SkeletalMesh && !Input.PreparedActor && !Input.ExistingActor)
		{
			UE_LOGFMT(LogAnimGenOffline, Error, "CreateCharacter failed because SkeletalMesh is a nullptr.");
			return false;
		}

		const TSharedPtr<ISequencer> Sequencer = GetLevelEditorSequencer();
		if (!Sequencer.IsValid())
		{
			UE_LOGFMT(LogAnimGenOffline, Error, "CreateCharacter failed because we cannot find the sequencer. Open a level sequence first.");
			return false;
		}

		FAnimGenOfflineGenerationManager* Manager = FAnimGenOfflineModule::GetGenerationManager();
		if (Manager != nullptr)
		{
			Manager->PushAutoGenerateSuppression();
		}
		ON_SCOPE_EXIT
			{
				if (Manager != nullptr)
				{
					Manager->PopAutoGenerateSuppression();
				}
			};

		UWorld* World = GetSequencerWorld(*Sequencer);
		if (!World)
		{
			UE_LOGFMT(LogAnimGenOffline, Error, "CreateCharacter failed because no world can be found.");
			return false;
		}

		if (Input.bAdoptExistingActor && !IsValid(Input.ExistingActor))
		{
			Input.Error = LOCTEXT("MissingAdoptionActor", "The selected level actor is no longer available. Select it again before adding the character.");
			return false;
		}
		if (Input.PreparedActor || Input.ExistingActor)
		{
			AActor* CharacterActor = Input.ExistingActor ? Input.ExistingActor : Input.PreparedActor;
			if (!CharacterActor)
			{
				return false;
			}
			FAnimGenOfflineCharacterContext Context;
			if (!FAnimGenOfflineCharacterContext::Inspect(*CharacterActor, Input.MainMesh, Context, Input.Error))
			{
				return false;
			}
			UMovieSceneSequence* Sequence = Sequencer->GetFocusedMovieSceneSequence();
			UMovieScene* MovieScene = Sequence ? Sequence->GetMovieScene() : nullptr;
			if (!Sequence || !MovieScene || !Sequence->GetBindingReferences())
			{
				Input.Error = LOCTEXT("NoCharacterBindingReferences", "This sequence does not support character component bindings.");
				return false;
			}
			if (Input.ExistingActor)
			{
				if (CharacterActor->GetWorld() != World)
				{
					Input.Error = LOCTEXT("WrongCharacterWorld", "Select an actor in the sequence's editor world.");
					return false;
				}
				Input.bSpawnable = false;
				Input.bCreateSpline = false;
				Input.bAddTransformTrack = false;
				for (const FMovieSceneBinding& Binding : AsConst(*MovieScene).GetBindings())
				{
					for (const TWeakObjectPtr<UObject>& Object : Sequencer->FindBoundObjects(Binding.GetObjectGuid(), Sequencer->GetFocusedTemplateID()))
					{
						if (Object.Get() == CharacterActor)
						{
							Input.ExistingActorBinding = Binding.GetObjectGuid();
						}
					}
				}
			}
			else
			{
				Input.bSpawnable = true;
			}

			AAnimGenOfflineSplineActor* CharacterSpline = nullptr;
			if (Input.bCreateSpline)
			{
				FActorSpawnParameters Parameters;
				Parameters.ObjectFlags &= ~RF_Transactional;
				CharacterSpline = World->SpawnActor<AAnimGenOfflineSplineActor>(AAnimGenOfflineSplineActor::StaticClass(), FTransform::Identity, Parameters);
				if (!CharacterSpline)
				{
					return false;
				}
				ConfigureTrajectorySplineActor(*CharacterSpline, Input.bUseSplinePointRotation, Input.SplineColor);
			}
			ON_SCOPE_EXIT
			{
				if (CharacterSpline)
				{
					World->DestroyActor(CharacterSpline);
				}
			};
			struct FMainMeshTrackBackup
			{
				UAnimGenOfflineGeneratorTrack* Track = nullptr;
				FMovieSceneObjectBindingID MainMeshBinding;
				FAnimGenOfflineComponentLocator MainMeshLocator;
				FTransform MainMeshToActor = FTransform::Identity;
			};
			struct FMainMeshSectionBackup
			{
				UAnimGenOfflineGeneratorSection* Section = nullptr;
				FAnimGenOfflineMainMeshConfigurationState State;
			};
			TArray<FMainMeshTrackBackup, TInlineAllocator<4>> MainMeshTrackBackups;
			TArray<FMainMeshSectionBackup, TInlineAllocator<8>> MainMeshSectionBackups;
			const FMovieSceneBinding* ExistingBinding = Input.ExistingActorBinding.IsValid() ? MovieScene->FindBinding(Input.ExistingActorBinding) : nullptr;
			if (ExistingBinding)
			{
				int32 NumSections = 0;
				for (UMovieSceneTrack* Track : ExistingBinding->GetTracks())
				{
					const UAnimGenOfflineGeneratorTrack* GeneratorTrack = Cast<UAnimGenOfflineGeneratorTrack>(Track);
					if (GeneratorTrack)
					{
						NumSections += GeneratorTrack->GetAllSections().Num();
					}
				}
				MainMeshTrackBackups.Reserve(ExistingBinding->GetTracks().Num());
				MainMeshSectionBackups.Reserve(NumSections);
				for (UMovieSceneTrack* Track : ExistingBinding->GetTracks())
				{
					UAnimGenOfflineGeneratorTrack* GeneratorTrack = Cast<UAnimGenOfflineGeneratorTrack>(Track);
					if (!GeneratorTrack)
					{
						continue;
					}
					FMainMeshTrackBackup& TrackBackup = MainMeshTrackBackups.AddDefaulted_GetRef();
					TrackBackup.Track = GeneratorTrack;
					TrackBackup.MainMeshBinding = GeneratorTrack->MainMeshBinding;
					TrackBackup.MainMeshLocator = GeneratorTrack->MainMeshLocator;
					TrackBackup.MainMeshToActor = GeneratorTrack->MainMeshToActor;
					for (UMovieSceneSection* TrackSection : GeneratorTrack->GetAllSections())
					{
						UAnimGenOfflineGeneratorSection* Section = Cast<UAnimGenOfflineGeneratorSection>(TrackSection);
						if (!Section)
						{
							continue;
						}
						FMainMeshSectionBackup& SectionBackup = MainMeshSectionBackups.AddDefaulted_GetRef();
						SectionBackup.Section = Section;
						SectionBackup.State = Section->CaptureMainMeshConfiguration();
					}
				}
			}
			TSet<FGuid> PreviousBindings;
			TSet<UMovieSceneTrack*> PreviousTracks;
			for (const FMovieSceneBinding& Binding : AsConst(*MovieScene).GetBindings())
			{
				PreviousBindings.Add(Binding.GetObjectGuid());
				PreviousTracks.Append(Binding.GetTracks());
			}
			TArray<UMovieSceneFolder*> PreviousFolders;
			PreviousFolders.Append(MovieScene->GetRootFolders());
			const TRange<FFrameNumber> PreviousPlaybackRange = MovieScene->GetPlaybackRange();
			const TRange<double> PreviousViewRange = Sequencer->GetViewRange();
			const FFrameTime PreviousTime = Sequencer->GetGlobalTime().Time;
			const bool bWasDirty = Sequence->GetPackage()->IsDirty();
			const FMovieSceneObjectBindingIDs* PreviousAdoptedBindings = MovieScene->AllTaggedBindings().Find("AnimGenOfflineAdoptedActor");
			const bool bWasTaggedAdopted = PreviousAdoptedBindings && PreviousAdoptedBindings->IDs.ContainsByPredicate([&Input](const FMovieSceneObjectBindingID& TaggedBinding)
			{
				return TaggedBinding.GetGuid() == Input.ExistingActorBinding;
			});
			TArray<FGuid> PreviousSelection;
			Sequencer->GetSelectedObjects(PreviousSelection);
			bool bCreationSucceeded = false;
			ON_SCOPE_EXIT
			{
				if (!bCreationSucceeded)
				{
					TArray<FGuid> NewBindings;
					TArray<UMovieSceneTrack*> NewTracks;
					for (const FMovieSceneBinding& Binding : AsConst(*MovieScene).GetBindings())
					{
						if (!PreviousBindings.Contains(Binding.GetObjectGuid()))
						{
							NewBindings.Add(Binding.GetObjectGuid());
						}
						for (UMovieSceneTrack* Track : Binding.GetTracks())
						{
							if (Track && !PreviousTracks.Contains(Track))
							{
								NewTracks.Add(Track);
							}
						}
					}
					FMovieSceneBindingReferences* BindingReferences = Sequence->GetBindingReferences();
					if (BindingReferences)
					{
						for (const FGuid& NewBinding : NewBindings)
						{
							const int32 NumBindingReferences = FMath::Max(1, BindingReferences->GetReferences(NewBinding).Num());
							for (int32 BindingIndex = 0; BindingIndex < NumBindingReferences; ++BindingIndex)
							{
								Sequencer->GetSpawnRegister().DestroySpawnedObject(NewBinding, Sequencer->GetFocusedTemplateID(), Sequencer->GetSharedPlaybackState(), BindingIndex);
							}
						}
					}
					FAnimGenOfflineModule* Module = FModuleManager::GetModulePtr<FAnimGenOfflineModule>("AnimGenOffline");
					for (UMovieSceneTrack* Track : NewTracks)
					{
						if (Module)
						{
							for (UMovieSceneSection* TrackSection : Track->GetAllSections())
							{
								if (const UAnimGenOfflineGeneratorSection* GeneratorSection = Cast<UAnimGenOfflineGeneratorSection>(TrackSection))
								{
									Module->GetRegistry().RemovePoseGeneratorEditorInstance(GeneratorSection->GetPoseGenerator());
								}
							}
						}
						MovieScene->RemoveTrack(*Track);
					}
					for (const FGuid& NewBinding : NewBindings)
					{
						MovieScene->RemovePossessable(NewBinding);
						MovieScene->RemoveSpawnable(NewBinding);
						Sequence->GetBindingReferences()->RemoveBinding(NewBinding);
						MovieScene->UntagBinding("AnimGenOfflineMainMesh", UE::MovieScene::FFixedObjectBindingID(NewBinding, MovieSceneSequenceID::Root));
						MovieScene->UntagBinding("AnimGenOfflineAdoptedActor", UE::MovieScene::FFixedObjectBindingID(NewBinding, MovieSceneSequenceID::Root));
					}
					if (Input.ExistingActorBinding.IsValid() && !bWasTaggedAdopted)
					{
						MovieScene->UntagBinding("AnimGenOfflineAdoptedActor", UE::MovieScene::FFixedObjectBindingID(Input.ExistingActorBinding, MovieSceneSequenceID::Root));
					}
					TArray<UMovieSceneFolder*> NewFolders;
					NewFolders.Append(MovieScene->GetRootFolders());
					for (UMovieSceneFolder* Folder : NewFolders)
					{
						if (!PreviousFolders.Contains(Folder))
						{
							MovieScene->RemoveRootFolder(Folder);
						}
					}
					for (const FMainMeshTrackBackup& Backup : MainMeshTrackBackups)
					{
						UAnimGenOfflineGeneratorTrack* Track = Backup.Track;
						if (!Track)
						{
							continue;
						}
						Track->MainMeshBinding = Backup.MainMeshBinding;
						Track->MainMeshLocator = Backup.MainMeshLocator;
						Track->MainMeshToActor = Backup.MainMeshToActor;
						Track->MarkAsChanged();
					}
					for (const FMainMeshSectionBackup& Backup : MainMeshSectionBackups)
					{
						UAnimGenOfflineGeneratorSection* Section = Backup.Section;
						if (!Section)
						{
							continue;
						}
						Section->RestoreMainMeshConfiguration(Backup.State);
					}
					MovieScene->SetPlaybackRange(PreviousPlaybackRange);
					Sequencer->NotifyMovieSceneDataChanged(EMovieSceneDataChangeType::RefreshAllImmediately);
					Sequencer->SetGlobalTime(PreviousTime);
					Sequencer->SetViewRange(PreviousViewRange, EViewRangeInterpolation::Immediate);
					Sequencer->EmptySelection();
					for (const FGuid& SelectedBinding : PreviousSelection)
					{
						Sequencer->SelectObject(SelectedBinding);
					}
					Sequence->GetPackage()->SetDirtyFlag(bWasDirty);
					Output = FAnimGenOfflineCreateCharacterOutput();
				}
			};
			AddCharacterToSequencer(*Sequencer, Input, CharacterActor, CharacterSpline, Output, &Input.Error);
			UAnimGenOfflineGeneratorSection* Section = Output.GeneratorSection.Get();
			if (!Section || !Section->HasExplicitMainMesh() || !Output.IsValid())
			{
				if (Input.Error.IsEmpty())
				{
					Input.Error = LOCTEXT("CharacterBindingFailed", "Could not create the character's Main Mesh binding.");
				}
				return false;
			}
			Section->CharacterSettings = Input.CharacterSettings;
			if (UAnimGenOfflineGeneratorTrack* GeneratorTrack = Output.GeneratorTrack.Get())
			{
				GeneratorTrack->CharacterSettings = Input.CharacterSettings;
			}
			Sequencer->ForceEvaluate();
			FAnimGenOfflineCharacterContext LiveContext;
			if (!FAnimGenOfflineCharacterContext::Resolve(*Section, *Sequencer, LiveContext, Input.Error) ||
				!FAnimGenOfflineCharacterContext::ValidateAnimationDrivers(*Section, *Sequencer, Input.Error, Input.RigTrackToAdopt))
			{
				return false;
			}
			if (const FAnimGenOfflineCharacterSettings* CharacterSettings = Input.CharacterSettings.GetPtr<FAnimGenOfflineCharacterSettings>())
			{
				Section->GetRetargeter() = TSoftObjectPtr<UIKRetargeter>(CharacterSettings->ForwardRetargeterPath);
				Section->GetReverseRetargeter() = TSoftObjectPtr<UIKRetargeter>(CharacterSettings->ReverseRetargeterPath);
			}
			if (Section->GetPoseGenerator())
			{
				ResolveForwardRetargeter(*Section, *Sequencer, Input.Error);
				if (!Input.Error.IsEmpty())
				{
					return false;
				}
				ResolveReverseRetargeter(*Section, *Sequencer, Input.Error);
				if (!Input.Error.IsEmpty())
				{
					return false;
				}
			}
			if (Input.RigTrackToAdopt && !FAnimGenOfflineControlRigAuthoring::AdoptTrack(*Sequencer, Output.MainActorBinding, *Input.RigTrackToAdopt, Input.Error))
			{
				return false;
			}
			if (Input.bSetupLayeredControlRig && !Input.RigTrackToAdopt)
			{
				if (!FAnimGenOfflineControlRigAuthoring::Setup(*Sequencer, Output.MainActorBinding, Input.ControlRigAssetPath, Input.Error, false))
				{
					return false;
				}
			}
			SetFolderExpansion(*Sequencer, Output.Folder.Get(), Input.bAutoExpandFolder);
			bCreationSucceeded = true;
			return true;
		}

		// Loading a Control Rig asset dwarfs the rest of the work, so give that phase most of the bar.
		// Otherwise entering it leaves the bar near full while the user waits out the load.
		constexpr float ControlRigWork = 8.0f;
		const float TotalWork = 2.0f + (Input.bSetupLayeredControlRig ? ControlRigWork : 0.0f);

		// MakeDialogDelayed keeps quick creations silent and only puts up the dialog when work drags on.
		FScopedSlowTask SlowTask(TotalWork, LOCTEXT("CreatingCharacter", "Creating character"));
		SlowTask.MakeDialogDelayed(0.5f);
		SlowTask.EnterProgressFrame(1.0f, LOCTEXT("CreatingCharacterActors", "Creating actors"));

		// Source actors are scratch: MakeNewSpawnable duplicates them into a template, originals get
		// destroyed, RF_Transactional cleared. MakeUniqueObjectName must use the Level, not World, or SpawnActor crashes.
		ULevel* SpawnLevel = World->GetCurrentLevel();
		const FString CharacterName = Input.SkeletalMesh->GetName();
		FActorSpawnParameters SpawnParams;
		SpawnParams.Name = MakeUniqueObjectName(SpawnLevel, AActor::StaticClass(), FName(CharacterName));
		SpawnParams.ObjectFlags &= ~RF_Transactional;
		AActor* Actor = World->SpawnActor<AActor>(AActor::StaticClass(), FTransform::Identity, SpawnParams);
		check(Actor);
		Actor->Tags.AddUnique(FName("AnimGenOffline_MainActor"));

		AAnimGenOfflineSplineActor* SplineActor = nullptr;
		if (Input.bCreateSpline)
		{
			FActorSpawnParameters SplineActorSpawnParams;
			SplineActorSpawnParams.Name = MakeUniqueObjectName(SpawnLevel, AAnimGenOfflineSplineActor::StaticClass(),
				FName(CharacterName + TEXT("_SplineActor")));
			SplineActorSpawnParams.ObjectFlags &= ~RF_Transactional;
			SplineActor = World->SpawnActor<AAnimGenOfflineSplineActor>(
				AAnimGenOfflineSplineActor::StaticClass(),
				FTransform::Identity,
				SplineActorSpawnParams);
			check(SplineActor);
			ConfigureTrajectorySplineActor(*SplineActor, Input.bUseSplinePointRotation, Input.SplineColor);
		}

		USkeletalMeshComponent* SkeletalMeshComponent = NewObject<USkeletalMeshComponent>(Actor);
		Actor->AddInstanceComponent(SkeletalMeshComponent);
		SkeletalMeshComponent->SetSkinnedAssetAndUpdate(Input.SkeletalMesh);
		SkeletalMeshComponent->RegisterComponent();
		SkeletalMeshComponent->SetVisibility(true);
		SkeletalMeshComponent->SetMobility(EComponentMobility::Movable);
		SkeletalMeshComponent->SetCollisionEnabled(ECollisionEnabled::QueryOnly);
		SkeletalMeshComponent->SetAbsolute(false, false, false);
		SkeletalMeshComponent->bSelectable = true;
		SkeletalMeshComponent->bEnableAnimation = true;
		SkeletalMeshComponent->MarkRenderStateDirty();
		Actor->SetRootComponent(SkeletalMeshComponent);

		if (SplineActor && !SplineActor->bUsePointRotation)
		{
			// We want to follow the spline but face forward.
			// If we don't apply this rotation the character will strafe instead of walk forward in a normal way.
			Actor->SetActorRelativeTransform(FTransform(FRotator(0.0f, -90.0f, 0.0f), FVector::ZeroVector));
		}
		else
		{
			// Without a spline, or when the spline points define the exact rotation, we want no offset.
			Actor->SetActorRelativeTransform(FTransform::Identity);
		}

		SlowTask.EnterProgressFrame(1.0f, LOCTEXT("CreatingCharacterTracks", "Adding tracks to Sequencer"));

		// For spawnables, Output.MainActor / SplineActor point at the spawned instances, not the templates.
		AddCharacterToSequencer(*Sequencer, Input, Actor, SplineActor, Output);

		// Apply expansion last. Batch callers re-apply after their final refresh so
		// RequestScrollIntoView side effects can't silently override it.
		SetFolderExpansion(*Sequencer, Output.Folder.Get(), Input.bAutoExpandFolder);

		if (Input.bSpawnable)
		{
			// Source actors are only templates. The spawn register owns the live instances now.
			// Spline rail visualization stays hidden via the spline actor's constructor (Transient flag).
			World->DestroyActor(Actor);
			if (SplineActor)
			{
				World->DestroyActor(SplineActor);
			}
		}

		if (Input.bAutoSelect)
		{
			GEditor->SelectNone(true, true);

			// The spline is what the user drags to shape the motion, so prefer it over the character.
			AActor* ActorToSelect = Output.SplineActor.Get();
			if (!ActorToSelect)
			{
				ActorToSelect = Output.MainActor.Get();
			}
			if (ActorToSelect)
			{
				GEditor->SelectActor(ActorToSelect, true, true);
			}
		}

		// Last, because it needs the binding to resolve to the spawned instance rather than the
		// destroyed template, and it activates the Control Rig edit mode and changes the selection itself.
		if (Input.bSetupLayeredControlRig)
		{
			SlowTask.EnterProgressFrame(ControlRigWork, LOCTEXT("CreatingCharacterControlRig", "Setting up Control Rig"));

			// Silent setup removes empty automatic rig tracks so they cannot override the selected rig.
			// Tracks with authored keys remain available.
			SetupControlRigForBinding(*Sequencer, Output.MainActorBinding, Input.ControlRigAssetPath,
				/*bShowNotification*/ false, /*bReplaceEmptyRigTracks*/ true);
		}

		const FText PoseTargetsGroupText = UAnimGenOfflinePoseGenerator::GetPoseTargetsGroupText();
		FAnimGenOfflineEditorHelpers::SetCategoryGroupExpansionInOutliner(
			*Sequencer, Output.MainActorBinding, PoseTargetsGroupText, true);

		const TWeakPtr<ISequencer> WeakSequencer = Sequencer;
		const FGuid PoseTargetBinding = Output.MainActorBinding;
		GEditor->GetTimerManager()->SetTimerForNextTick([WeakSequencer, PoseTargetBinding, PoseTargetsGroupText]()
			{
				if (const TSharedPtr<ISequencer> PinnedSequencer = WeakSequencer.Pin())
				{
					FAnimGenOfflineEditorHelpers::SetCategoryGroupExpansionInOutliner(
						*PinnedSequencer, PoseTargetBinding, PoseTargetsGroupText, true);
				}
			});

		return true;
	}

	// The scene component a path attaches for a bound object: the root component of an actor, or the component itself.
	static USceneComponent* FindAttachedComponentOfBoundObject(UObject* BoundObject)
	{
		if (const AActor* BoundActor = Cast<AActor>(BoundObject))
		{
			return BoundActor->GetRootComponent();
		}
		return Cast<USceneComponent>(BoundObject);
	}

	// Frees the bound objects of one binding from a stale attach parent. Returns how many components were freed.
	static int32 ReleaseStaleAttachmentsOfBinding(ISequencer& Sequencer, const FGuid& BindingGuid)
	{
		int32 NumReleased = 0;
		for (const TWeakObjectPtr<UObject>& WeakObject : Sequencer.FindBoundObjects(BindingGuid, Sequencer.GetFocusedTemplateID()))
		{
			USceneComponent* Component = FindAttachedComponentOfBoundObject(WeakObject.Get());
			if (Component && FAnimGenOfflineEditorHelpers::ReleaseStaleAttachParent(*Component))
			{
				++NumReleased;
			}
		}
		return NumReleased;
	}

	bool FAnimGenOfflineEditorHelpers::ReleaseStaleAttachParent(USceneComponent& Component)
	{
		const USceneComponent* Parent = Component.GetAttachParent();
		if (!Parent || !Component.IsRegistered())
		{
			return false;
		}
		const AActor* ParentOwner = Parent->GetOwner();
		const bool bParentIsGone = !IsValid(Parent) || ParentOwner == nullptr || !IsValid(ParentOwner) || ParentOwner->GetWorld() == nullptr;
		if (!bParentIsGone && Parent->GetAttachChildren().Contains(&Component))
		{
			return false;
		}

		// The engine asserts that a registered component is a child of the parent it leaves, so it lets go while unregistered.
		const FComponentReregisterContext ReregisterContext(&Component);
		Component.DetachFromComponent(FDetachmentTransformRules(EDetachmentRule::KeepRelative, false));
		return true;
	}

	int32 FAnimGenOfflineEditorHelpers::ReleaseStaleCharacterAttachments(ISequencer& Sequencer)
	{
		const UMovieSceneSequence* FocusedSequence = Sequencer.GetFocusedMovieSceneSequence();
		const UMovieScene* MovieScene = FocusedSequence ? FocusedSequence->GetMovieScene() : nullptr;
		if (!MovieScene)
		{
			return 0;
		}

		int32 NumReleased = 0;
		for (const FMovieSceneBinding& Binding : MovieScene->GetBindings())
		{
			bool bHasGeneratedAnimation = false;
			for (const UMovieSceneTrack* Track : Binding.GetTracks())
			{
				if (!Track)
				{
					continue;
				}
				bHasGeneratedAnimation = Track->GetAllSections().ContainsByPredicate([](const UMovieSceneSection* Section)
					{
						return Section && Section->IsA<UAnimGenOfflineGeneratorSection>();
					});
				if (bHasGeneratedAnimation)
				{
					break;
				}
			}
			if (bHasGeneratedAnimation)
			{
				NumReleased += ReleaseStaleAttachmentsOfBinding(Sequencer, Binding.GetObjectGuid());
			}
		}
		return NumReleased;
	}

	bool FAnimGenOfflineEditorHelpers::CreateSplineActorAndAttach(ISequencer& Sequencer,
	                                                              const FGuid& MainActorBinding,
	                                                              UWorld* World,
	                                                              const FString& ActorName,
	                                                              UMovieScene3DAttachSection* AttachSection,
	                                                              bool bUseSplinePointRotation,
	                                                              FColor SplineColor)
	{
		if (!World)
		{
			return false;
		}
		UMovieSceneSequence* FocusedSequence = Sequencer.GetFocusedMovieSceneSequence();
		if (!FocusedSequence)
		{
			return false;
		}
		UMovieScene* MovieScene = FocusedSequence->GetMovieScene();
		if (!MovieScene)
		{
			return false;
		}
		const TRange<FFrameNumber> Range = FAnimGenOfflineHelpers::GetRangeForBinding(MovieScene, MainActorBinding);
		if (Range.IsDegenerate() || Range.IsEmpty() || !Range.HasLowerBound() || !Range.HasUpperBound())
		{
			return false;
		}

		// A parent that no longer holds the character would trip the engine when the new attachment replaces it.
		ReleaseStaleAttachmentsOfBinding(Sequencer, MainActorBinding);

		// MakeUniqueObjectName must use the Level (the actor's outer), not the World.
		FActorSpawnParameters SplineActorSpawnParams;
		SplineActorSpawnParams.Name = MakeUniqueObjectName(World->GetCurrentLevel(), AAnimGenOfflineSplineActor::StaticClass(), FName(ActorName));
		AAnimGenOfflineSplineActor* SplineActor = World->SpawnActor<AAnimGenOfflineSplineActor>(
			AAnimGenOfflineSplineActor::StaticClass(),
			FTransform::Identity,
			SplineActorSpawnParams);
		check(SplineActor);
		SplineActor->SetFlags(RF_Transient);
		ConfigureTrajectorySplineActor(*SplineActor, bUseSplinePointRotation, SplineColor);

		FocusedSequence->Modify();

		UMovieSceneFolder* Folder = FindFolderForGuid(MovieScene, MainActorBinding);

		const FGuid SplineBinding = MovieScene->AddPossessable(ActorName, SplineActor->GetClass());
		FocusedSequence->BindPossessableObject(SplineBinding, *SplineActor, SplineActor->GetWorld());

		FMovieScenePossessable* SplinePossessable = MovieScene->FindPossessable(SplineBinding);
		if (ensure(SplinePossessable))
		{
			SplinePossessable->SetName(ActorName);
		}

		if (Folder)
		{
			Folder->AddChildObjectBinding(SplineBinding);
		}

		UMovieScene3DAttachTrack* AttachTrack = nullptr;
		if (AttachSection)
		{
			AttachTrack = AttachSection->GetTypedOuter<UMovieScene3DAttachTrack>();
			check(FAnimGenOfflineHelpers::FindTrackForBinding<UMovieScene3DAttachTrack>(MovieScene, MainActorBinding) == AttachTrack);
		}
		else
		{
			AttachTrack = FAnimGenOfflineHelpers::FindTrackForBinding<UMovieScene3DAttachTrack>(MovieScene, MainActorBinding);
		}

		if (!AttachTrack)
		{
			AttachTrack = MovieScene->AddTrack<UMovieScene3DAttachTrack>(MainActorBinding);
			check(AttachTrack);
		}

		if (!AttachSection)
		{
			AttachSection = Cast<UMovieScene3DAttachSection>(AttachTrack->CreateNewSection());
			check(AttachSection);
		}

		const FMovieSceneObjectBindingID SplineObjectBinding(SplineBinding);
		AttachSection->SetConstraintBindingID(SplineObjectBinding);
		AttachSection->SetCompletionMode(EMovieSceneCompletionMode::KeepState);
		AttachSection->SetRange(Range);
		AttachTrack->UMovieSceneTrack::AddSection(*AttachSection);

		// Drives the character along the spline via the CurrentPositionOnRail property.
		const FName SplinePropertyName = TEXT("CurrentPositionOnRail");
		UMovieSceneFloatTrack* FloatTrack = FAnimGenOfflineHelpers::FindOrCreateFloatTrack(MovieScene, SplineBinding, SplinePropertyName);
		check(FloatTrack);

		CreateRailPositionKeys(*FloatTrack, Range);
		Sequencer.NotifyMovieSceneDataChanged(EMovieSceneDataChangeType::RefreshAllImmediately);

		return true;
	}

	// Whether the binding carries the adopted tag, which marks an actor that was there before the generated animation.
	static bool IsBindingTaggedAdopted(const UMovieScene& MovieScene, const FGuid& BindingGuid)
	{
		const FMovieSceneObjectBindingIDs* AdoptedBindings = MovieScene.AllTaggedBindings().Find("AnimGenOfflineAdoptedActor");
		return AdoptedBindings && AdoptedBindings->IDs.ContainsByPredicate([&BindingGuid](const FMovieSceneObjectBindingID& Binding)
		{
			return Binding.GetGuid() == BindingGuid;
		});
	}

	// Removes the sections an adopted rig track holds for one generated animation section. A rig track the character owns goes as a whole.
	static void RemoveAdoptedRigSectionsOfSource(const UAnimGenOfflineGeneratorTrack& GeneratorTrack, const UAnimGenOfflineGeneratorSection& Section)
	{
		UMovieSceneControlRigParameterTrack* RigTrack = Cast<UMovieSceneControlRigParameterTrack>(GeneratorTrack.AuthoringControlRigTrack.Get());
		if (!RigTrack || FAnimGenOfflineControlRigAuthoring::OwnsTrack(RigTrack))
		{
			return;
		}
		TArray<UMovieSceneSection*, TInlineAllocator<8>> RigSectionsToRemove;
		for (UMovieSceneSection* RigSection : RigTrack->GetAllSections())
		{
			if (!RigSection)
			{
				continue;
			}
			const UAnimGenOfflineCharacterCondition* Condition = Cast<UAnimGenOfflineCharacterCondition>(RigSection->ConditionContainer.Condition);
			if (Condition && !Condition->RequiresGeneratedAnimation() && Condition->IsForSource(Section))
			{
				RigSectionsToRemove.Add(RigSection);
			}
		}
		if (RigSectionsToRemove.IsEmpty())
		{
			return;
		}
		RigTrack->Modify();
		for (UMovieSceneSection* RigSection : RigSectionsToRemove)
		{
			if (RigSection)
			{
				RigTrack->UMovieSceneTrack::RemoveSection(*RigSection);
			}
		}
	}

	// Removes a generator track with the tracks it owns: its rig track, the generated transform track and an authoring transform track it made.
	static void RemoveGeneratorTrackAndOwnedTracks(UMovieScene& MovieScene, UAnimGenOfflineGeneratorTrack& GeneratorTrack)
	{
		UMovieSceneControlRigParameterTrack* RigTrack = Cast<UMovieSceneControlRigParameterTrack>(GeneratorTrack.AuthoringControlRigTrack.Get());
		if (RigTrack && FAnimGenOfflineControlRigAuthoring::OwnsTrack(RigTrack))
		{
			MovieScene.RemoveTrack(*RigTrack);
		}
		ReleaseActorTransformSources(GeneratorTrack, MovieScene);
		MovieScene.RemoveTrack(GeneratorTrack);
	}

	// Removes the Main Mesh component bindings below an actor binding that hold no track.
	static void RemoveUnusedMainMeshBindings(UMovieScene& MovieScene, UMovieSceneSequence& Sequence, const FGuid& ActorBinding)
	{
		const FMovieSceneObjectBindingIDs* MainMeshBindings = MovieScene.AllTaggedBindings().Find("AnimGenOfflineMainMesh");
		if (!MainMeshBindings)
		{
			return;
		}
		TArray<FGuid, TInlineAllocator<2>> UnusedBindings;
		for (const FMovieSceneObjectBindingID& ComponentBinding : MainMeshBindings->IDs)
		{
			const FMovieScenePossessable* Possessable = MovieScene.FindPossessable(ComponentBinding.GetGuid());
			const FMovieSceneBinding* BoundComponent = AsConst(MovieScene).FindBinding(ComponentBinding.GetGuid());
			if (Possessable && Possessable->GetParent() == ActorBinding && (!BoundComponent || BoundComponent->GetTracks().IsEmpty()))
			{
				UnusedBindings.Add(ComponentBinding.GetGuid());
			}
		}
		for (const FGuid& ComponentBinding : UnusedBindings)
		{
			MovieScene.UntagBinding("AnimGenOfflineMainMesh", UE::MovieScene::FFixedObjectBindingID(ComponentBinding, MovieSceneSequenceID::Root));
			MovieScene.RemovePossessable(ComponentBinding);
			Sequence.UnbindPossessableObjects(ComponentBinding);
		}
	}

	bool FAnimGenOfflineEditorHelpers::OwnsBoundActor(const ISequencer& Sequencer, const UMovieScene& MovieScene, const FGuid& BindingGuid)
	{
		if (!BindingGuid.IsValid() || IsBindingTaggedAdopted(MovieScene, BindingGuid))
		{
			return false;
		}
		TArray<UAnimGenOfflineGeneratorSection*> CharacterSections;
		CollectAllGeneratorSectionsForBinding(Sequencer, BindingGuid, CharacterSections);
		return !CharacterSections.ContainsByPredicate([](const UAnimGenOfflineGeneratorSection* Section)
		{
			return Section && !Section->OwnsCharacterActor();
		});
	}

	void FAnimGenOfflineEditorHelpers::InitializeActorOwnershipOfAddedSection(UAnimGenOfflineGeneratorSection& NewSection)
	{
		UMovieScene* MovieScene = NewSection.GetTypedOuter<UMovieScene>();
		const FGuid BindingGuid = NewSection.GetBindingGuid();
		const FMovieSceneBinding* Binding = MovieScene && BindingGuid.IsValid() ? AsConst(*MovieScene).FindBinding(BindingGuid) : nullptr;
		if (!MovieScene || !Binding)
		{
			return;
		}

		// The actor was there before this section, unless a section of an Add Character character already owns it.
		bool bOwnsActor = false;
		if (!IsBindingTaggedAdopted(*MovieScene, BindingGuid))
		{
			for (const UMovieSceneTrack* Track : Binding->GetTracks())
			{
				if (!Track)
				{
					continue;
				}
				for (const UMovieSceneSection* TrackSection : Track->GetAllSections())
				{
					const UAnimGenOfflineGeneratorSection* OtherSection = Cast<UAnimGenOfflineGeneratorSection>(TrackSection);
					if (OtherSection && OtherSection != &NewSection && OtherSection->OwnsCharacterActor())
					{
						bOwnsActor = true;
						break;
					}
				}
				if (bOwnsActor)
				{
					break;
				}
			}
		}
		NewSection.SetOwnsCharacterActor(bOwnsActor);
		if (bOwnsActor)
		{
			return;
		}

		// A track on a component binding also marks the actor above it, so removing that binding never destroys the actor.
		FGuid ParentGuid = BindingGuid;
		const int32 MaxParentDepth = MovieScene->GetPossessableCount();
		for (int32 ParentDepth = 0; ParentDepth < MaxParentDepth; ++ParentDepth)
		{
			const FMovieScenePossessable* Possessable = MovieScene->FindPossessable(ParentGuid);
			if (!Possessable || !Possessable->GetParent().IsValid())
			{
				break;
			}
			ParentGuid = Possessable->GetParent();
			MovieScene->TagBinding("AnimGenOfflineAdoptedActor", UE::MovieScene::FFixedObjectBindingID(ParentGuid, MovieSceneSequenceID::Root));
		}
	}

	bool FAnimGenOfflineEditorHelpers::RemoveGeneratedAnimationSection(ISequencer& Sequencer, UMovieScene& MovieScene,
		UAnimGenOfflineGeneratorSection& Section, bool& bOutRemovedTrack)
	{
		bOutRemovedTrack = false;
		UMovieSceneSequence* Sequence = Sequencer.GetFocusedMovieSceneSequence();
		UMovieSceneTrack* Track = Section.GetTypedOuter<UMovieSceneTrack>();
		if (!Sequence || Sequence->GetMovieScene() != &MovieScene || !Track || !Track->HasSection(Section))
		{
			return false;
		}
		FGuid TrackBinding;
		if (!MovieScene.FindTrackBinding(*Track, TrackBinding))
		{
			return false;
		}

		// A generation of a section that is about to go would finish into nothing.
		if (FAnimGenOfflineGenerationManager* Manager = FAnimGenOfflineModule::GetGenerationManager())
		{
			Manager->CancelRequestsFor(&Section);
		}
		if (FAnimGenOfflineModule* Module = FModuleManager::GetModulePtr<FAnimGenOfflineModule>("AnimGenOffline"))
		{
			Module->GetRegistry().RemovePoseGeneratorEditorInstance(Section.GetPoseGenerator());
		}

		Sequence->Modify();
		MovieScene.Modify();
		UAnimGenOfflineGeneratorTrack* GeneratorTrack = Cast<UAnimGenOfflineGeneratorTrack>(Track);
		const bool bIsLastSection = Track->GetAllSections().Num() == 1;
		if (GeneratorTrack)
		{
			RemoveAdoptedRigSectionsOfSource(*GeneratorTrack, Section);

			// The sections that stay keep their part of the generated trajectory.
			if (!bIsLastSection && FindActorTransformSources(&MovieScene, TrackBinding))
			{
				RebuildGeneratedActorTransforms(Section, nullptr, true, &Sequencer);
			}
		}
		Track->Modify();
		Track->RemoveSection(Section);

		// Only a generator track goes with its last section. A mixer track is the user's and stays.
		if (GeneratorTrack && bIsLastSection)
		{
			RemoveGeneratorTrackAndOwnedTracks(MovieScene, *GeneratorTrack);
			bOutRemovedTrack = true;
		}

		// The Main Mesh binding of a character is of no use once the last generated animation section of its actor is gone.
		TArray<UAnimGenOfflineGeneratorSection*> RemainingSections;
		CollectAllGeneratorSectionsForBinding(Sequencer, TrackBinding, RemainingSections);
		if (RemainingSections.IsEmpty())
		{
			RemoveUnusedMainMeshBindings(MovieScene, *Sequence, TrackBinding);
		}
		return true;
	}

	using FAttachedBindingPlacement = FAnimGenOfflineEditorHelpers::FDetachedSplinePlacement;

	/**
	 * Collects the bindings that an attach section ties to the spline rail ParentBinding, each with the world
	 * transform its actor has at the first frame of that section. Removing ParentBinding ends the attachment, and
	 * the transform the actor has relative to the rail would then count as a world transform and move and turn
	 * the actor. A parent that is no spline rail is left out, so other attachments behave as before.
	 */
	static void CollectAttachedBindingPlacements(ISequencer& Sequencer, UMovieSceneSequence& Sequence, const UMovieScene& MovieScene, const FGuid& ParentBinding,
		TArray<FAttachedBindingPlacement>& OutPlacements)
	{
		OutPlacements.Reset();
		bool bParentIsRail = Cast<ACameraRig_Rail>(
			MovieSceneHelpers::GetObjectTemplate(&Sequence, ParentBinding, Sequencer.GetSharedPlaybackState())) != nullptr;
		for (const TWeakObjectPtr<UObject>& WeakObject : Sequencer.FindBoundObjects(ParentBinding, Sequencer.GetFocusedTemplateID()))
		{
			bParentIsRail |= Cast<ACameraRig_Rail>(WeakObject.Get()) != nullptr;
		}
		if (!bParentIsRail)
		{
			return;
		}

		const TRange<FFrameNumber> PlaybackRange = MovieScene.GetPlaybackRange();
		TArray<FFrameNumber> SampleFrames;
		SampleFrames.SetNum(1);
		TArray<FTransform> SampledTransforms;
		for (const FMovieSceneBinding& Binding : MovieScene.GetBindings())
		{
			if (Binding.GetObjectGuid() == ParentBinding)
			{
				continue;
			}
			for (const UMovieSceneTrack* Track : Binding.GetTracks())
			{
				const UMovieScene3DAttachTrack* AttachTrack = Cast<UMovieScene3DAttachTrack>(Track);
				if (!AttachTrack)
				{
					continue;
				}
				for (const UMovieSceneSection* TrackSection : AttachTrack->GetAllSections())
				{
					const UMovieScene3DAttachSection* AttachSection = Cast<UMovieScene3DAttachSection>(TrackSection);
					if (!AttachSection || AttachSection->GetConstraintBindingID().GetGuid() != ParentBinding)
					{
						continue;
					}

					AActor* AttachedActor = nullptr;
					for (const TWeakObjectPtr<UObject>& WeakObject : Sequencer.FindBoundObjects(Binding.GetObjectGuid(), Sequencer.GetFocusedTemplateID()))
					{
						AttachedActor = Cast<AActor>(WeakObject.Get());
						if (AttachedActor)
						{
							break;
						}
					}
					SampledTransforms.Reset();
					if (AttachedActor)
					{
						SampleFrames[0] = AttachSection->HasStartFrame()
							? AttachSection->GetInclusiveStartFrame()
							: (PlaybackRange.HasLowerBound() ? PlaybackRange.GetLowerBoundValue() : FFrameNumber(0));
						constexpr bool bMuteGeneratorTracks = false;
						FAnimGenOfflineEditorHelpers::SampleActorTransforms(AttachedActor, Sequencer, MovieScene.GetDisplayRate(),
							SampleFrames, SampledTransforms, bMuteGeneratorTracks);
					}
					if (SampledTransforms.Num() != 1)
					{
						UE_LOGFMT(LogAnimGenOffline, Warning,
							"The world placement of '{Binding}' on its spline could not be sampled, so it keeps its spline relative transform.",
							MovieScene.GetObjectDisplayName(Binding.GetObjectGuid()).ToString());
						continue;
					}
					FAttachedBindingPlacement& Placement = OutPlacements.AddDefaulted_GetRef();
					Placement.Binding = Binding.GetObjectGuid();
					Placement.AttachRange = AttachSection->GetRange();
					Placement.WorldTransform = SampledTransforms[0];
				}
			}
		}
	}

	/**
	 * Gives a binding that lost its attachment the world transform it had when the attachment started, so its
	 * actor stays where it stood there and keeps its facing over the whole range, without the travel along the
	 * removed parent. The transform sections over the attachment range take the location and rotation as their
	 * channel defaults. A section that another attachment or another placement of the binding covers as well is
	 * split first, so only this range changes. A section with location or rotation keys is left alone, because
	 * its keys describe a motion relative to the removed parent. Without a transform section the transform goes
	 * onto the spawnable template and the bound actors. Generator sections over the range are marked outdated,
	 * since their movement changed.
	 * @param AllPlacements Every placement of the same removal, to find the other ranges of the binding.
	 */
	static void ApplyAttachedBindingPlacement(ISequencer& Sequencer, UMovieSceneSequence& Sequence, UMovieScene& MovieScene,
		const FAttachedBindingPlacement& Placement, TConstArrayView<FAttachedBindingPlacement> AllPlacements)
	{
		const FMovieSceneBinding* Binding = MovieScene.FindBinding(Placement.Binding);
		if (!Binding)
		{
			return;
		}

		TArray<TRange<FFrameNumber>, TInlineAllocator<4>> AttachedRanges;
		for (const FAttachedBindingPlacement& OtherPlacement : AllPlacements)
		{
			if (&OtherPlacement != &Placement && OtherPlacement.Binding == Placement.Binding)
			{
				AttachedRanges.Add(OtherPlacement.AttachRange);
			}
		}
		for (const UMovieSceneTrack* Track : Binding->GetTracks())
		{
			const UMovieScene3DAttachTrack* AttachTrack = Cast<UMovieScene3DAttachTrack>(Track);
			if (!AttachTrack)
			{
				continue;
			}
			for (const UMovieSceneSection* TrackSection : AttachTrack->GetAllSections())
			{
				if (TrackSection)
				{
					AttachedRanges.Add(TrackSection->GetRange());
				}
			}
		}

		// The double channels of a transform section start with location XYZ and rotation XYZ, which is roll, pitch and yaw.
		const FVector Location = Placement.WorldTransform.GetLocation();
		const FRotator Rotation = Placement.WorldTransform.Rotator();
		const double ChannelDefaults[] = {Location.X, Location.Y, Location.Z, Rotation.Roll, Rotation.Pitch, Rotation.Yaw};

		UAnimGenOfflineGeneratorTrack* TransformSources = FindActorTransformSources(&MovieScene, Placement.Binding);
		UMovieScene3DTransformTrack* TransformTrack = TransformSources && TransformSources->AuthoringTransformTrack
			? TransformSources->AuthoringTransformTrack.Get()
			: MovieScene.FindTrack<UMovieScene3DTransformTrack>(Placement.Binding);
		bool bHasTransformSection = false;
		if (TransformTrack)
		{
			const TArray<UMovieSceneSection*> TransformSections = TransformTrack->GetAllSections();
			for (UMovieSceneSection* TrackSection : TransformSections)
			{
				UMovieScene3DTransformSection* TransformSection = Cast<UMovieScene3DTransformSection>(TrackSection);
				if (!TransformSection || !TransformSection->GetRange().Overlaps(Placement.AttachRange))
				{
					continue;
				}
				bHasTransformSection = true;

				const TArrayView<FMovieSceneDoubleChannel*> Channels = TransformSection->GetChannelProxy().GetChannels<FMovieSceneDoubleChannel>();
				bool bCanPlace = Channels.Num() >= static_cast<int32>(UE_ARRAY_COUNT(ChannelDefaults));
				for (int32 ChannelIndex = 0; bCanPlace && ChannelIndex < static_cast<int32>(UE_ARRAY_COUNT(ChannelDefaults)); ++ChannelIndex)
				{
					bCanPlace = Channels[ChannelIndex] && Channels[ChannelIndex]->GetNumKeys() == 0;
				}
				if (!bCanPlace)
				{
					UE_LOGFMT(LogAnimGenOffline, Warning,
						"The Transform track of '{Binding}' has keys relative to the removed parent, so its placement was not converted to world space.",
						MovieScene.GetObjectDisplayName(Placement.Binding).ToString());
					continue;
				}

				TransformTrack->Modify();
				TransformSection->Modify();
				const TRange<FFrameNumber> SectionRange = TransformSection->GetRange();
				const bool bStillAttached = AttachedRanges.ContainsByPredicate([&SectionRange](const TRange<FFrameNumber>& AttachedRange)
				{
					return AttachedRange.Overlaps(SectionRange);
				});
				if (bStillAttached)
				{
					for (const TRange<FFrameNumber>& RemainingRange : TRange<FFrameNumber>::Difference(SectionRange, Placement.AttachRange))
					{
						UMovieScene3DTransformSection* RemainingSection = DuplicateObject<UMovieScene3DTransformSection>(TransformSection, TransformTrack);
						if (RemainingSection)
						{
							RemainingSection->SetRange(RemainingRange);
							TransformTrack->AddSection(*RemainingSection);
						}
					}
					TransformSection->SetRange(TRange<FFrameNumber>::Intersection(SectionRange, Placement.AttachRange));
				}
				for (int32 ChannelIndex = 0; ChannelIndex < static_cast<int32>(UE_ARRAY_COUNT(ChannelDefaults)); ++ChannelIndex)
				{
					FMovieSceneDoubleChannel* Channel = Channels[ChannelIndex];
					if (!Channel)
					{
						continue;
					}
					Channel->SetDefault(ChannelDefaults[ChannelIndex]);
				}
				TransformSection->SetMask(TransformSection->GetMask().GetChannels() |
					EMovieSceneTransformChannel::Translation | EMovieSceneTransformChannel::Rotation);
			}
		}

		if (!bHasTransformSection)
		{
			const auto PlaceActor = [&Placement](AActor* Actor)
			{
				USceneComponent* RootComponent = Actor ? Actor->GetRootComponent() : nullptr;
				if (!Actor || !RootComponent || RootComponent->GetAttachParent())
				{
					return;
				}
				Actor->SetFlags(RF_Transactional);
				Actor->Modify();
				RootComponent->SetFlags(RF_Transactional);
				RootComponent->Modify();
				FTransform RelativeTransform = RootComponent->GetRelativeTransform();
				RelativeTransform.SetLocation(Placement.WorldTransform.GetLocation());
				RelativeTransform.SetRotation(Placement.WorldTransform.GetRotation());
				Actor->SetActorRelativeTransform(RelativeTransform);
			};
			AActor* ActorTemplate = Cast<AActor>(MovieSceneHelpers::GetObjectTemplate(&Sequence, Placement.Binding, Sequencer.GetSharedPlaybackState()));
			PlaceActor(ActorTemplate);
			for (const TWeakObjectPtr<UObject>& WeakObject : Sequencer.FindBoundObjects(Placement.Binding, Sequencer.GetFocusedTemplateID()))
			{
				AActor* BoundActor = Cast<AActor>(WeakObject.Get());
				if (BoundActor != ActorTemplate)
				{
					PlaceActor(BoundActor);
				}
			}
		}

		TArray<UAnimGenOfflineGeneratorSection*> GeneratorSections;
		FAnimGenOfflineEditorHelpers::CollectAllGeneratorSectionsForBinding(Sequencer, Placement.Binding, GeneratorSections);
		bool bRebuiltGeneratedTransforms = false;
		for (UAnimGenOfflineGeneratorSection* GeneratorSection : GeneratorSections)
		{
			if (!GeneratorSection)
			{
				continue;
			}

			// The generated transform track evaluates copies of the authoring sections, which have to follow the new defaults.
			if (TransformSources && bHasTransformSection && !bRebuiltGeneratedTransforms)
			{
				TransformSources->Modify();
				if (UMovieScene3DTransformTrack* GeneratedTrack = TransformSources->GeneratedTransformTrack.Get())
				{
					GeneratedTrack->Modify();
				}
				RebuildGeneratedActorTransforms(*GeneratorSection, nullptr, false, &Sequencer);
				bRebuiltGeneratedTransforms = true;
			}
			if (GeneratorSection->GetRange().Overlaps(Placement.AttachRange))
			{
				GeneratorSection->Modify();
				GeneratorSection->SetNeedsRegenerate(true);
			}
		}
	}

	// Removes the attach and path sections that constrain other bindings to BindingGuid. They would dangle once that binding
	// is gone, and a dangling attach still reads as attach-driven, pinning the character to its transform defaults.
	static void RemoveConstraintSectionsOfBinding(UMovieScene& MovieScene, const FGuid& BindingGuid)
	{
		TArray<UMovieScene3DConstraintTrack*> ConstraintTracks;
		const UMovieScene& ConstMovieScene = MovieScene;
		for (const FMovieSceneBinding& TrackOwnerBinding : ConstMovieScene.GetBindings())
		{
			for (UMovieSceneTrack* Track : TrackOwnerBinding.GetTracks())
			{
				if (UMovieScene3DConstraintTrack* ConstraintTrack = Cast<UMovieScene3DConstraintTrack>(Track))
				{
					ConstraintTracks.Add(ConstraintTrack);
				}
			}
		}

		TArray<UMovieSceneSection*> ConstraintSectionsToRemove;
		for (UMovieScene3DConstraintTrack* ConstraintTrack : ConstraintTracks)
		{
			ConstraintSectionsToRemove.Reset();
			for (UMovieSceneSection* TrackSection : ConstraintTrack->GetAllSections())
			{
				const UMovieScene3DConstraintSection* ConstraintSection = Cast<UMovieScene3DConstraintSection>(TrackSection);
				if (ConstraintSection && ConstraintSection->GetConstraintBindingID().GetGuid() == BindingGuid)
				{
					ConstraintSectionsToRemove.Add(TrackSection);
				}
			}

			if (ConstraintSectionsToRemove.IsEmpty())
			{
				continue;
			}

			ConstraintTrack->Modify();
			for (UMovieSceneSection* TrackSection : ConstraintSectionsToRemove)
			{
				ConstraintTrack->UMovieSceneTrack::RemoveSection(*TrackSection);
			}

			// An empty leftover track would still render a useless Attach row on the character.
			if (ConstraintTrack->IsEmpty())
			{
				MovieScene.RemoveTrack(*ConstraintTrack);
			}
		}
	}

	// Evaluates the float property track of a binding at a frame. The result is unset when the binding has no such track or value.
	static TOptional<float> EvaluateFloatTrackAtFrame(const UMovieScene& MovieScene, const FGuid& Binding, const FName PropertyName,
		const FFrameNumber Frame)
	{
		const FMovieSceneBinding* ObjectBinding = MovieScene.FindBinding(Binding);
		const UMovieSceneFloatTrack* FloatTrack = nullptr;
		if (ObjectBinding)
		{
			for (const UMovieSceneTrack* Track : ObjectBinding->GetTracks())
			{
				const UMovieSceneFloatTrack* Candidate = Cast<UMovieSceneFloatTrack>(Track);
				if (Candidate && Candidate->GetPropertyName() == PropertyName)
				{
					FloatTrack = Candidate;
					break;
				}
			}
		}
		if (!FloatTrack)
		{
			return TOptional<float>();
		}

		const UMovieSceneFloatSection* FloatSection = nullptr;
		for (const UMovieSceneSection* TrackSection : FloatTrack->GetAllSections())
		{
			const UMovieSceneFloatSection* Candidate = Cast<UMovieSceneFloatSection>(TrackSection);
			if (!Candidate)
			{
				continue;
			}
			const bool bContainsFrame = Candidate->GetRange().Contains(Frame);
			if (!FloatSection || bContainsFrame)
			{
				FloatSection = Candidate;
			}
			if (bContainsFrame)
			{
				break;
			}
		}

		float Value = 0.0f;
		if (!FloatSection || !FloatSection->GetChannel().Evaluate(FFrameTime(Frame), Value))
		{
			return TOptional<float>();
		}
		return Value;
	}

	void FAnimGenOfflineEditorHelpers::CollectSplineAttachStarts(const UMovieScene& MovieScene, TArray<FSplineAttachStart>& OutStarts)
	{
		OutStarts.Reset();
		static const FName PositionOnRailName("CurrentPositionOnRail");
		static const FName FacingYawOffsetName("FacingYawOffset");
		const TRange<FFrameNumber> PlaybackRange = MovieScene.GetPlaybackRange();
		for (const FMovieSceneBinding& Binding : MovieScene.GetBindings())
		{
			for (const UMovieSceneTrack* Track : Binding.GetTracks())
			{
				const UMovieScene3DAttachTrack* AttachTrack = Cast<UMovieScene3DAttachTrack>(Track);
				if (!AttachTrack)
				{
					continue;
				}
				for (const UMovieSceneSection* TrackSection : AttachTrack->GetAllSections())
				{
					const UMovieScene3DAttachSection* AttachSection = Cast<UMovieScene3DAttachSection>(TrackSection);
					const FGuid SplineBinding = AttachSection ? AttachSection->GetConstraintBindingID().GetGuid() : FGuid();
					if (!AttachSection || !SplineBinding.IsValid())
					{
						continue;
					}

					const FFrameNumber StartFrame = AttachSection->HasStartFrame()
						? AttachSection->GetInclusiveStartFrame()
						: (PlaybackRange.HasLowerBound() ? PlaybackRange.GetLowerBoundValue() : FFrameNumber(0));
					FSplineAttachStart& AttachStart = OutStarts.AddDefaulted_GetRef();
					AttachStart.SplineBinding = SplineBinding;
					AttachStart.AttachedBinding = Binding.GetObjectGuid();
					AttachStart.AttachRange = AttachSection->GetRange();
					AttachStart.PositionOnRail = EvaluateFloatTrackAtFrame(MovieScene, SplineBinding, PositionOnRailName, StartFrame);
					AttachStart.FacingYawOffset = EvaluateFloatTrackAtFrame(MovieScene, SplineBinding, FacingYawOffsetName, StartFrame);
				}
			}
		}
	}

	void FAnimGenOfflineEditorHelpers::CollectPlacementsOfRemovedSpline(ISequencer& Sequencer, const FGuid& RemovedSplineBinding,
		TConstArrayView<FSplineAttachStart> AttachStarts, TArray<FDetachedSplinePlacement>& OutPlacements)
	{
		if (!RemovedSplineBinding.IsValid() || !Sequencer.GetFocusedMovieSceneSequence())
		{
			return;
		}

		AAnimGenOfflineSplineActor* SplineActor = nullptr;
		for (const TWeakObjectPtr<UObject>& WeakObject : Sequencer.FindBoundObjects(RemovedSplineBinding, Sequencer.GetFocusedTemplateID()))
		{
			SplineActor = Cast<AAnimGenOfflineSplineActor>(WeakObject.Get());
			if (SplineActor)
			{
				break;
			}
		}

		// Another rail, or one that takes its position from elsewhere, would not follow the values that are set below.
		if (!SplineActor || SplineActor->bUseAbsolutePosition || SplineActor->DriveMode != ECineCameraRigRailDriveMode::Manual)
		{
			return;
		}

		for (const FSplineAttachStart& AttachStart : AttachStarts)
		{
			if (AttachStart.SplineBinding != RemovedSplineBinding)
			{
				continue;
			}

			const AActor* AttachedActor = nullptr;
			for (const TWeakObjectPtr<UObject>& WeakObject : Sequencer.FindBoundObjects(AttachStart.AttachedBinding, Sequencer.GetFocusedTemplateID()))
			{
				AttachedActor = Cast<AActor>(WeakObject.Get());
				if (AttachedActor)
				{
					break;
				}
			}
			const USceneComponent* RootComponent = AttachedActor ? AttachedActor->GetRootComponent() : nullptr;
			const USceneComponent* MountComponent = SplineActor->GetDefaultAttachComponent();
			if (!RootComponent || !MountComponent)
			{
				continue;
			}

			// The rail moves its mount when it ticks. The mount is read at the attachment start and the rail then goes back. The
			// actor's transform relative to the mount holds whether or not the playhead is inside the attachment.
			const float PlayheadPositionOnRail = SplineActor->CurrentPositionOnRail;
			const float PlayheadFacingYawOffset = SplineActor->FacingYawOffset;
			SplineActor->CurrentPositionOnRail = AttachStart.PositionOnRail.Get(PlayheadPositionOnRail);
			SplineActor->FacingYawOffset = AttachStart.FacingYawOffset.Get(PlayheadFacingYawOffset);
			SplineActor->Tick(0.0f);
			const FTransform WorldTransform = RootComponent->GetRelativeTransform() * MountComponent->GetComponentTransform();
			SplineActor->CurrentPositionOnRail = PlayheadPositionOnRail;
			SplineActor->FacingYawOffset = PlayheadFacingYawOffset;
			SplineActor->Tick(0.0f);

			FDetachedSplinePlacement& Placement = OutPlacements.AddDefaulted_GetRef();
			Placement.Binding = AttachStart.AttachedBinding;
			Placement.AttachRange = AttachStart.AttachRange;
			Placement.WorldTransform = WorldTransform;
			Placement.RailActor = SplineActor;
		}
	}

	// True when an attach section of Binding is constrained to ParentBinding.
	static bool HasAttachSectionToBinding(const UMovieScene& MovieScene, const FGuid& Binding, const FGuid& ParentBinding)
	{
		const FMovieSceneBinding* ObjectBinding = MovieScene.FindBinding(Binding);
		if (!ObjectBinding)
		{
			return false;
		}
		for (const UMovieSceneTrack* Track : ObjectBinding->GetTracks())
		{
			const UMovieScene3DAttachTrack* AttachTrack = Cast<UMovieScene3DAttachTrack>(Track);
			if (!AttachTrack)
			{
				continue;
			}
			for (const UMovieSceneSection* TrackSection : AttachTrack->GetAllSections())
			{
				const UMovieScene3DAttachSection* AttachSection = Cast<UMovieScene3DAttachSection>(TrackSection);
				if (AttachSection && AttachSection->GetConstraintBindingID().GetGuid() == ParentBinding)
				{
					return true;
				}
			}
		}
		return false;
	}

	// Frees the bound actors of a placement from a rail actor that outlived its binding. They keep their world transform.
	static void DetachBoundActorsFromRail(ISequencer& Sequencer, const FAnimGenOfflineEditorHelpers::FDetachedSplinePlacement& Placement)
	{
		const AActor* RailActor = Placement.RailActor.Get();
		if (!RailActor)
		{
			return;
		}
		for (const TWeakObjectPtr<UObject>& WeakObject : Sequencer.FindBoundObjects(Placement.Binding, Sequencer.GetFocusedTemplateID()))
		{
			AActor* BoundActor = Cast<AActor>(WeakObject.Get());
			USceneComponent* RootComponent = BoundActor ? BoundActor->GetRootComponent() : nullptr;
			if (!BoundActor || !RootComponent || BoundActor->GetAttachParentActor() != RailActor)
			{
				continue;
			}
			BoundActor->SetFlags(RF_Transactional);
			BoundActor->Modify();
			RootComponent->SetFlags(RF_Transactional);
			RootComponent->Modify();
			BoundActor->DetachFromActor(FDetachmentTransformRules::KeepWorldTransform);
		}
	}

	void FAnimGenOfflineEditorHelpers::ApplyPlacementsOfRemovedSpline(ISequencer& Sequencer, const FGuid& RemovedSplineBinding,
		TConstArrayView<FDetachedSplinePlacement> Placements)
	{
		UMovieSceneSequence* Sequence = Sequencer.GetFocusedMovieSceneSequence();
		UMovieScene* MovieScene = Sequence ? Sequence->GetMovieScene() : nullptr;
		if (!Sequence || !MovieScene || MovieScene->FindBinding(RemovedSplineBinding))
		{
			return;
		}

		TArray<FDetachedSplinePlacement, TInlineAllocator<4>> DanglingPlacements;
		for (const FDetachedSplinePlacement& Placement : Placements)
		{
			if (HasAttachSectionToBinding(*MovieScene, Placement.Binding, RemovedSplineBinding))
			{
				DanglingPlacements.Add(Placement);
			}
		}
		if (DanglingPlacements.IsEmpty())
		{
			return;
		}

		Sequence->Modify();
		MovieScene->Modify();
		RemoveConstraintSectionsOfBinding(*MovieScene, RemovedSplineBinding);
		for (const FDetachedSplinePlacement& Placement : DanglingPlacements)
		{
			DetachBoundActorsFromRail(Sequencer, Placement);
			ApplyAttachedBindingPlacement(Sequencer, *Sequence, *MovieScene, Placement, DanglingPlacements);
		}
	}

	bool FAnimGenOfflineEditorHelpers::DeleteBindingAndActor(ISequencer& Sequencer, UMovieScene& MovieScene, const FGuid& BindingGuid)
	{
		if (!BindingGuid.IsValid())
		{
			return false;
		}

		UMovieSceneSequence* Sequence = Sequencer.GetFocusedMovieSceneSequence();
		if (!Sequence || Sequence->GetMovieScene() != &MovieScene)
		{
			return false;
		}
		Sequence->Modify();
		MovieScene.Modify();

		TArray<UAnimGenOfflineGeneratorSection*> CharacterSections;
		CollectAllGeneratorSectionsForBinding(Sequencer, BindingGuid, CharacterSections);
		const bool bAdoptedActor = !OwnsBoundActor(Sequencer, MovieScene, BindingGuid);
		TArray<FGuid> OwnedComponentBindings;
		if (const FMovieSceneObjectBindingIDs* MainMeshBindings = MovieScene.AllTaggedBindings().Find("AnimGenOfflineMainMesh"))
		{
			for (const FMovieSceneObjectBindingID& ComponentBinding : MainMeshBindings->IDs)
			{
				const FMovieScenePossessable* Possessable = MovieScene.FindPossessable(ComponentBinding.GetGuid());
				if (Possessable && Possessable->GetParent() == BindingGuid)
				{
					OwnedComponentBindings.Add(ComponentBinding.GetGuid());
				}
			}
		}
		const auto RemoveOwnedComponentBindings = [&MovieScene, Sequence, &OwnedComponentBindings, bAdoptedActor]()
		{
			for (const FGuid& ComponentBinding : OwnedComponentBindings)
			{
				const FMovieSceneBinding* BoundComponent = MovieScene.FindBinding(ComponentBinding);
				MovieScene.UntagBinding("AnimGenOfflineMainMesh", UE::MovieScene::FFixedObjectBindingID(ComponentBinding, MovieSceneSequenceID::Root));
				if (bAdoptedActor && BoundComponent && !BoundComponent->GetTracks().IsEmpty())
				{
					continue;
				}
				MovieScene.RemovePossessable(ComponentBinding);
				Sequence->UnbindPossessableObjects(ComponentBinding);
			}
		};
		if (bAdoptedActor)
		{
			// The actor was there before the generated animation, so only that animation goes. A section on a mixer track that
			// owns the actor is not part of what was added to it and stays.
			for (UAnimGenOfflineGeneratorSection* Section : CharacterSections)
			{
				if (!Section)
				{
					continue;
				}
				const bool bIsOnGeneratorTrack = Section->GetTypedOuter<UAnimGenOfflineGeneratorTrack>() != nullptr;
				if (!bIsOnGeneratorTrack && Section->OwnsCharacterActor())
				{
					continue;
				}
				bool bRemovedTrack = false;
				RemoveGeneratedAnimationSection(Sequencer, MovieScene, *Section, bRemovedTrack);
			}

			// A generator track that is left has nothing to generate for, so it goes with the tracks it owns.
			TArray<UAnimGenOfflineGeneratorTrack*, TInlineAllocator<2>> RemainingGeneratorTracks;
			if (const FMovieSceneBinding* ActorBinding = MovieScene.FindBinding(BindingGuid))
			{
				for (UMovieSceneTrack* Track : ActorBinding->GetTracks())
				{
					UAnimGenOfflineGeneratorTrack* GeneratorTrack = Cast<UAnimGenOfflineGeneratorTrack>(Track);
					if (GeneratorTrack)
					{
						RemainingGeneratorTracks.Add(GeneratorTrack);
					}
				}
			}
			for (UAnimGenOfflineGeneratorTrack* GeneratorTrack : RemainingGeneratorTracks)
			{
				if (GeneratorTrack)
				{
					RemoveGeneratorTrackAndOwnedTracks(MovieScene, *GeneratorTrack);
				}
			}
			RemoveOwnedComponentBindings();
			Sequencer.NotifyMovieSceneDataChanged(EMovieSceneDataChangeType::RefreshAllImmediately);
			return true;
		}

		RemoveOwnedComponentBindings();

		// Sampled while the attachments still evaluate, since the parent's transform is gone once the binding is removed.
		TArray<FAttachedBindingPlacement> AttachedPlacements;
		CollectAttachedBindingPlacements(Sequencer, *Sequence, MovieScene, BindingGuid, AttachedPlacements);

		// Resolve the actors BEFORE removing the binding: afterward the spawn register won't return
		// them and they leak.
		TArray<AActor*, TInlineAllocator<2>> ActorsToDestroy;
		for (const TWeakObjectPtr<UObject>& WeakObject : Sequencer.FindBoundObjects(BindingGuid, Sequencer.GetFocusedTemplateID()))
		{
			if (AActor* BoundActor = Cast<AActor>(WeakObject.Get()))
			{
				ActorsToDestroy.Add(BoundActor);
			}
		}

		// Drop the cached pose generator editors for sections that die with this binding. The registry
		// strong references each editor, so a stale entry pins the editor and generator all session.
		if (FModuleManager::Get().IsModuleLoaded("AnimGenOffline"))
		{
			FAnimGenOfflineRegistry& Registry = FModuleManager::GetModuleChecked<FAnimGenOfflineModule>("AnimGenOffline").GetRegistry();
			TArray<UAnimGenOfflineGeneratorSection*> GeneratorSections;
			CollectAllGeneratorSectionsForBinding(Sequencer, BindingGuid, GeneratorSections);
			for (const UAnimGenOfflineGeneratorSection* GeneratorSection : GeneratorSections)
			{
				Registry.RemovePoseGeneratorEditorInstance(GeneratorSection->GetPoseGenerator());
			}
		}

		// RemovePossessable/RemoveSpawnable leave the GUID behind in any folder's child binding list.
		// A stale entry trips the FFolderModel::RepopulateChildren ensure on the next full outliner rebuild.
		TArray<UMovieSceneFolder*> AllFolders;
		GetMovieSceneFoldersRecursive(MovieScene.GetRootFolders(), AllFolders);
		for (UMovieSceneFolder* Folder : AllFolders)
		{
			if (Folder && Folder->GetChildObjectBindings().Contains(BindingGuid))
			{
				// Modify() so the child binding removal is transacted, otherwise undo restores the
				// binding in the movie scene but not in the folder and FFolderModel goes inconsistent.
				Folder->Modify();
				Folder->RemoveChildObjectBinding(BindingGuid);
			}
		}

		RemoveConstraintSectionsOfBinding(MovieScene, BindingGuid);

		for (AActor* Actor : ActorsToDestroy)
		{
			if (GEditor && IsValid(Actor) && Actor->IsSelected())
			{
				GEditor->SelectActor(Actor, false, true);
			}
		}
		const FMovieSceneBindingReferences* References = Sequence->GetBindingReferences();
		const int32 NumBindingReferences = References ? FMath::Max(1, References->GetReferences(BindingGuid).Num()) : 1;
		for (int32 BindingIndex = 0; BindingIndex < NumBindingReferences; ++BindingIndex)
		{
			Sequencer.GetSpawnRegister().DestroySpawnedObject(BindingGuid, Sequencer.GetFocusedTemplateID(), Sequencer.GetSharedPlaybackState(), BindingIndex);
		}
		const bool bRemoved = MovieScene.RemovePossessable(BindingGuid)
			|| MovieScene.RemoveSpawnable(BindingGuid);
		if (bRemoved)
		{
			Sequence->UnbindPossessableObjects(BindingGuid);
		}

		// Actors resolved through possessable bindings also need destruction after the binding is removed.
		for (AActor* Actor : ActorsToDestroy)
		{
			if (IsValid(Actor) && !Actor->IsActorBeingDestroyed())
			{
				Actor->Destroy();
			}
		}

		for (const FAttachedBindingPlacement& AttachedPlacement : AttachedPlacements)
		{
			ApplyAttachedBindingPlacement(Sequencer, *Sequence, MovieScene, AttachedPlacement, AttachedPlacements);
		}

		return bRemoved;
	}

	// Appends the generator sections held by the binding's generator and animation mixer tracks.
	static void AppendGeneratorSectionsFromBinding(const FMovieSceneBinding& Binding, TArray<UAnimGenOfflineGeneratorSection*>& OutSections)
	{
		for (const UMovieSceneTrack* Track : Binding.GetTracks())
		{
			const bool bIsGeneratorTrack = Track && Track->IsA<UAnimGenOfflineGeneratorTrack>();
			const bool bIsAnimMixerTrack = Track && Track->IsA<UMovieSceneAnimationMixerTrack>();
			if (!bIsGeneratorTrack && !bIsAnimMixerTrack)
			{
				continue;
			}

			for (UMovieSceneSection* Section : Track->GetAllSections())
			{
				if (UAnimGenOfflineGeneratorSection* GeneratorSection = Cast<UAnimGenOfflineGeneratorSection>(Section))
				{
					OutSections.Add(GeneratorSection);
				}
			}
		}
	}

	void FAnimGenOfflineEditorHelpers::CollectAllGeneratorSectionsForBinding(const ISequencer& Sequencer,
	                                                                         const FGuid& BindingGuid,
	                                                                         TArray<UAnimGenOfflineGeneratorSection*>& OutSections)
	{
		OutSections.Reset();

		if (!Sequencer.GetFocusedMovieSceneSequence() || !BindingGuid.IsValid())
		{
			return;
		}

		const UMovieScene* MovieScene = Sequencer.GetFocusedMovieSceneSequence()->GetMovieScene();
		if (!MovieScene)
		{
			return;
		}

		const FMovieSceneBinding* Binding = MovieScene->FindBinding(BindingGuid);
		if (!Binding)
		{
			return;
		}

		AppendGeneratorSectionsFromBinding(*Binding, OutSections);
	}

	void FAnimGenOfflineEditorHelpers::CollectAllGeneratorSections(const ISequencer& Sequencer, TArray<UAnimGenOfflineGeneratorSection*>& OutSections)
	{
		OutSections.Reset();

		if (!Sequencer.GetFocusedMovieSceneSequence())
		{
			return;
		}

		const UMovieScene* MovieScene = Sequencer.GetFocusedMovieSceneSequence()->GetMovieScene();
		if (!MovieScene)
		{
			return;
		}

		for (const FMovieSceneBinding& Binding : AsConst(*MovieScene).GetBindings())
		{
			AppendGeneratorSectionsFromBinding(Binding, OutSections);
		}
	}

	void FAnimGenOfflineEditorHelpers::CollectAllExportableGeneratorSections(const ISequencer& Sequencer,
	                                                                         TArray<UAnimGenOfflineGeneratorSection*>& OutSections)
	{
		OutSections.Reset();

		TArray<UAnimGenOfflineGeneratorSection*> Sections;
		CollectAllGeneratorSections(Sequencer, Sections);
		for (UAnimGenOfflineGeneratorSection* Section : Sections)
		{
			if (Section->CheckIfCanExportAnimSequence())
			{
				OutSections.Add(Section);
			}
		}
	}

	int32 FAnimGenOfflineEditorHelpers::CalcNumGeneratorSections(const ISequencer& Sequencer)
	{
		TArray<UAnimGenOfflineGeneratorSection*> Sections;
		CollectAllGeneratorSections(Sequencer, Sections);
		return Sections.Num();
	}

	bool FAnimGenOfflineEditorHelpers::HasAnyGeneratorSection(const ISequencer& Sequencer)
	{
		const UMovieSceneSequence* Sequence = Sequencer.GetFocusedMovieSceneSequence();
		const UMovieScene* MovieScene = Sequence ? Sequence->GetMovieScene() : nullptr;
		if (!MovieScene)
		{
			return false;
		}

		for (const FMovieSceneBinding& Binding : AsConst(*MovieScene).GetBindings())
		{
			for (const UMovieSceneTrack* Track : Binding.GetTracks())
			{
				if (!Track || (!Track->IsA<UAnimGenOfflineGeneratorTrack>() && !Track->IsA<UMovieSceneAnimationMixerTrack>()))
				{
					continue;
				}

				for (const UMovieSceneSection* Section : Track->GetAllSections())
				{
					if (Section && Section->IsA<UAnimGenOfflineGeneratorSection>())
					{
						return true;
					}
				}
			}
		}

		return false;
	}

	void FAnimGenOfflineEditorHelpers::CollectDisplayedGlobalSettings(const ISequencer& Sequencer,
	                                                                  TArray<FDisplayedGlobalSetting>& OutSettings)
	{
		OutSettings.Reset();

		TArray<UAnimGenOfflineGeneratorSection*> Sections;
		CollectAllGeneratorSections(Sequencer, Sections);

		// Collect the setting IDs in first-seen order, so each generator's settings stay grouped and
		// an ID shared across generators shows once, with every generator named in the tooltip.
		TArray<FName> OrderedSettingIds;
		TMap<FName, TArray<FString>> GeneratorNamesBySetting;
		TArray<FName> SettingIds;
		for (const UAnimGenOfflineGeneratorSection* Section : Sections)
		{
			const UAnimGenOfflinePoseGeneratorEditor* GeneratorEditor = Section
				? FAnimGenOfflineModule::GetOrCreatePoseGeneratorEditor(Section->GetPoseGenerator())
				: nullptr;
			if (!GeneratorEditor)
			{
				continue;
			}

			SettingIds.Reset();
			GeneratorEditor->GetGlobalSettingIds(SettingIds);
			const FString GeneratorName = GeneratorEditor->GetGeneratorDisplayName().ToString();
			for (const FName SettingId : SettingIds)
			{
				TArray<FString>& GeneratorNames = GeneratorNamesBySetting.FindOrAdd(SettingId);
				if (GeneratorNames.IsEmpty())
				{
					OrderedSettingIds.Add(SettingId);
				}
				GeneratorNames.AddUnique(GeneratorName);
			}
		}

		OutSettings.Reserve(OrderedSettingIds.Num());
		for (const FName SettingId : OrderedSettingIds)
		{
			FDisplayedGlobalSetting& Setting = OutSettings.AddDefaulted_GetRef();
			Setting.SettingId = SettingId;
			Setting.UsedByNames = FString::Join(GeneratorNamesBySetting[SettingId], TEXT(", "));
		}
	}

	void FAnimGenOfflineEditorHelpers::ExecuteGenerateAllAnimationsCommand(ISequencer& Sequencer)
	{
		if (!CanExecuteGenerateAllAnimationsCommand(Sequencer))
		{
			return;
		}

		// The command toggles: while a generation runs or waits in the queue it cancels everything,
		// matching the toolbar button that shows a cancel icon in that state.
		FAnimGenOfflineGenerationManager* Manager = FAnimGenOfflineModule::GetGenerationManager();
		if (Manager && Manager->IsBusy())
		{
			Manager->CancelAll();
			return;
		}
		GenerateAllAnimations(Sequencer);
	}

	bool FAnimGenOfflineEditorHelpers::CanExecuteGenerateAllAnimationsCommand(const ISequencer& Sequencer)
	{
		const FAnimGenOfflineGenerationManager* Manager = FAnimGenOfflineModule::GetGenerationManager();
		return Manager && (Manager->IsBusy() || HasAnyGeneratorSection(Sequencer));
	}

	void FAnimGenOfflineEditorHelpers::GenerateAllAnimations(ISequencer& Sequencer)
	{
		TArray<UAnimGenOfflineGeneratorSection*> Sections;
		CollectAllGeneratorSections(Sequencer, Sections);
		GenerateAnimations(Sequencer, Sections);
	}

	void FAnimGenOfflineEditorHelpers::GenerateAnimations(ISequencer& Sequencer, TConstArrayView<UAnimGenOfflineGeneratorSection*> Sections)
	{
		using namespace UE::AnimGenOffline;

		if (!Sequencer.GetFocusedMovieSceneSequence())
		{
			return;
		}

		UMovieScene* MovieScene = Sequencer.GetFocusedMovieSceneSequence()->GetMovieScene();
		if (!MovieScene)
		{
			return;
		}

		const double StartTime = FPlatformTime::Seconds();

		// Split the sections by generation style. Async-capable generators queue on the generation manager
		// below, the rest run inline with a modal dialog.
		struct FSyncEntry
		{
			UAnimGenOfflineGeneratorSection* Section = nullptr;
			UAnimGenOfflinePoseGeneratorEditor* Generator = nullptr;
			FString BindingName;
		};
		TArray<FSyncEntry> SyncEntries;
		TArray<UAnimGenOfflineGeneratorSection*> AsyncSections;
		int32 NumUpToDate = 0;
		int32 NumBlocked = 0;

		for (UAnimGenOfflineGeneratorSection* Section : Sections)
		{
			if (!Section)
			{
				continue;
			}

			// Sections whose inputs did not change since their last generation are still up to date,
			// so a batch generate leaves them alone. A per-section generate always regenerates.
			if (!Section->GetNeedsRegenerate())
			{
				NumUpToDate++;
				continue;
			}

			Section->UpdateGenerationWarnings();
			if (!Section->CanGenerateAnimation())
			{
				++NumBlocked;
				continue;
			}
			UAnimGenOfflinePoseGeneratorEditor* Generator = FAnimGenOfflineModule::GetOrCreatePoseGeneratorEditor(Section->GetPoseGenerator());
			if (!Generator)
			{
				continue;
			}

			if (Generator->SupportsAsyncGeneration())
			{
				AsyncSections.Add(Section);
			}
			else
			{
				const FString BindingName = FAnimGenOfflineHelpers::FindNameForBinding(MovieScene, Section->GetBindingGuid());
				SyncEntries.Add(FSyncEntry{Section, Generator, BindingName});
			}
		}

		if (SyncEntries.IsEmpty() && AsyncSections.IsEmpty())
		{
			if (NumBlocked > 0)
			{
				ShowNotification(LOCTEXT("GenerationBlocked", "Some animations cannot be generated"),
					LOCTEXT("GenerationBlockedDetails", "Resolve the blocking warnings on the outdated sections and try again."), SNotificationItem::CS_Fail);
			}
			else if (NumUpToDate > 0)
			{
				ShowNotification(LOCTEXT("AllUpToDate", "All animations are up to date"), FText(), SNotificationItem::CS_Success);
			}
			else
			{
				ShowNotification(LOCTEXT("NothingGenerated", "Nothing to generate!"), FText(), SNotificationItem::CS_None);
			}
			return;
		}

		// Synchronous generators run inline with a modal progress dialog. Their results seed the batch
		// report so the final notification covers every section regardless of generation style.
		int32 NumSyncTotal = 0;
		int32 NumSyncSuccessful = 0;
		int32 NumSyncFailed = 0;
		TRange<FFrameNumber> SyncPlayRange = TRange<FFrameNumber>::Empty();
		bool bCancelled = false;

		if (!SyncEntries.IsEmpty())
		{
			// The generates transact the sections, which must not re-mark them as outdated or arm the
			// EdMode's auto-regenerate. The pop runs after the transaction destructor's broadcasts.
			FAnimGenOfflineGenerationManager* Manager = FAnimGenOfflineModule::GetGenerationManager();
			if (Manager)
			{
				Manager->PushAutoGenerateSuppression();
			}
			ON_SCOPE_EXIT
				{
					if (Manager)
					{
						Manager->PopAutoGenerateSuppression();
					}
				};

			// One transaction for the inline generations so a single undo reverts them together. The
			// queued async jobs transact per section when their results are finalized.
			const FScopedTransaction Transaction(LOCTEXT("GenerateAllAnimations_Transaction", "Generate All Animations"));

			FScopedSlowTask Task(SyncEntries.Num(), LOCTEXT("GeneratingAnimations", "Generating animations"));
			Task.MakeDialog(true);

			for (const FSyncEntry& Entry : SyncEntries)
			{
				if (Task.ShouldCancel())
				{
					bCancelled = true;
					break;
				}

				const double TimePassed = FPlatformTime::Seconds() - StartTime;
				const double TimePerSection = NumSyncTotal > 0
					? TimePassed / static_cast<double>(NumSyncTotal)
					: 0.0;
				const double RemainingSeconds = FMath::Max(SyncEntries.Num() - NumSyncTotal, 0) * TimePerSection;

				const FText ProgressText = FText::Format(LOCTEXT("ProgressActorText", "Actor: {0} - Elapsed: {1} - Remaining: {2}"),
					FText::FromString(Entry.BindingName),
					FText::FromString(FAnimGenOfflineHelpers::SecondsToTimeString(TimePassed)),
					FText::FromString(FAnimGenOfflineHelpers::SecondsToTimeString(RemainingSeconds)));
				Task.EnterProgressFrame(1.0f, ProgressText);

				NumSyncTotal++;

				if (!Entry.Generator->Generate(Sequencer))
				{
					int32 StartFrame = 0;
					int32 EndFrame = 0;
					FAnimGenOfflineHelpers::GetSectionDisplayStartAndEndFrame(MovieScene, *Entry.Section, StartFrame, EndFrame);

					const UAnimGenOfflinePoseGenerator* PoseGenerator = Entry.Generator->GetPoseGenerator();
					const FText GeneratorTypeName = PoseGenerator
						? PoseGenerator->GetClass()->GetDisplayNameText()
						: LOCTEXT("UnknownGenerator", "Unknown");

					const FText NewError = FText::Format(
						LOCTEXT("GenerationFailedError", "Frames[{0} - {1}]: Generation with generator type '{2}' failed."),
						StartFrame,
						EndFrame,
						GeneratorTypeName);

					AnimGenOfflineLog(ELogVerbosity::Error, TEXT("%s"), *NewError.ToString());

					NumSyncFailed++;
				}
				else
				{
					NumSyncSuccessful++;
					SyncPlayRange = TRange<FFrameNumber>::Hull(SyncPlayRange, Entry.Section->GetRange());

					// The section matches its inputs again, so drop the outdated marking until the next edit.
					Entry.Section->SetNeedsRegenerate(false);
				}
			}
		}

		// Cancelling the dialog skips the background part too.
		if (bCancelled)
		{
			AsyncSections.Reset();
		}

		// The generation manager owns the report from here: it queues the async sections and fires the results
		// plus the view settings when the last job truly finishes, or immediately when nothing was queued.
		if (FAnimGenOfflineGenerationManager* Manager = FAnimGenOfflineModule::GetGenerationManager())
		{
			Manager->RequestGenerateBatch(AsyncSections, Sequencer.AsShared(),
				NumSyncTotal, NumSyncSuccessful, NumSyncFailed, SyncPlayRange, StartTime);
		}
		else
		{
			AnimGenOfflineLog(ELogVerbosity::Error,
				TEXT("GenerateAllAnimations() - The generation manager is unavailable, so background sections cannot be generated."));
		}
	}

	namespace
	{
		// Folder shared by the export dialogs, so each one opens where the previous one saved. Only the modal
		// dialogs touch it, which run on the game thread, so it needs no lock.
		FString LastExportFolder;

		const TCHAR* GetBatchExportSkipReasonLogText(EAnimGenOfflineBatchExportSkipReason Reason)
		{
			switch (Reason)
			{
			case EAnimGenOfflineBatchExportSkipReason::ExcludedFromBatchExport:
				return TEXT("it is not included in batch export");
			case EAnimGenOfflineBatchExportSkipReason::NotGenerated:
				return TEXT("it has no generated animation yet");
			case EAnimGenOfflineBatchExportSkipReason::RequiresMainMeshBake:
				return TEXT("its animation has to be regenerated for the changed main mesh");
			case EAnimGenOfflineBatchExportSkipReason::NoOutputAsset:
				return TEXT("it has no output animation asset set. Set one in the section's Details panel under Animation Export");
			default:
				return TEXT("it cannot be exported");
			}
		}
	}

	EAnimGenOfflineBatchExportSkipReason FAnimGenOfflineEditorHelpers::GetBatchExportSkipReason(const UAnimGenOfflineGeneratorSection& Section)
	{
		if (Section.CheckIfCanExportAnimSequence())
		{
			return EAnimGenOfflineBatchExportSkipReason::None;
		}
		if (!Section.GetIncludeInBatchExport())
		{
			return EAnimGenOfflineBatchExportSkipReason::ExcludedFromBatchExport;
		}
		if (!Section.GetFrameData().IsValid() || !Section.GetAnimSequence())
		{
			return EAnimGenOfflineBatchExportSkipReason::NotGenerated;
		}
		if (Section.RequiresMainMeshBake())
		{
			return EAnimGenOfflineBatchExportSkipReason::RequiresMainMeshBake;
		}
		return EAnimGenOfflineBatchExportSkipReason::NoOutputAsset;
	}

	FString FAnimGenOfflineEditorHelpers::GetLastExportFolder()
	{
		check(IsInGameThread());
		return LastExportFolder;
	}

	void FAnimGenOfflineEditorHelpers::SetLastExportFolder(const FString& FolderPath)
	{
		check(IsInGameThread());
		LastExportFolder = FolderPath;
	}

	bool FAnimGenOfflineEditorHelpers::PromptForExportOutputAsset(UAnimGenOfflineGeneratorSection& Section)
	{
		check(IsInGameThread());
		const FContentBrowserModule& ContentBrowserModule = FModuleManager::LoadModuleChecked<FContentBrowserModule>("ContentBrowser");
		FSaveAssetDialogConfig SaveAssetConfig;
		SaveAssetConfig.DialogTitleOverride = LOCTEXT("SelectOutputAnimationAssetTitle", "Select Output Animation Asset");
		SaveAssetConfig.DefaultPath = LastExportFolder;
		SaveAssetConfig.DefaultAssetName = TEXT("NewAnimSequence");
		SaveAssetConfig.ExistingAssetPolicy = ESaveAssetDialogExistingAssetPolicy::Type::AllowButWarn;
		SaveAssetConfig.AssetClassNames = {UAnimSequence::StaticClass()->GetClassPathName()};
		const FString SaveObjectPath = ContentBrowserModule.Get().CreateModalSaveAssetDialog(SaveAssetConfig);
		if (SaveObjectPath.IsEmpty())
		{
			return false;
		}

		int32 LastSlashIndex = INDEX_NONE;
		if (SaveObjectPath.FindLastChar(TEXT('/'), LastSlashIndex))
		{
			LastExportFolder = SaveObjectPath.Left(LastSlashIndex);
		}

		const FTopLevelAssetPath TopLevelAssetPath(SaveObjectPath);
		Section.SetExportOutputAssetPath(FSoftObjectPath::ConstructFromAssetPath(TopLevelAssetPath));
		return true;
	}

	void FAnimGenOfflineEditorHelpers::ExportAllAnimations(const ISequencer& Sequencer)
	{
		using namespace UE::AnimGenOffline;

		if (!Sequencer.GetFocusedMovieSceneSequence())
		{
			return;
		}

		const UMovieScene* MovieScene = Sequencer.GetFocusedMovieSceneSequence()->GetMovieScene();
		if (!MovieScene)
		{
			return;
		}

		const int32 TotalNumGeneratorSections = CalcNumGeneratorSections(Sequencer);
		FScopedSlowTask Task(TotalNumGeneratorSections, LOCTEXT("ExportMessage", "Exporting Anim Sequences"));
		Task.MakeDialog();

		int32 NumTotal = 0;
		int32 NumFailed = 0;
		int32 NumSuccessful = 0;
		int32 NumSkipped = 0;
		int32 NumMissingOutputAsset = 0;

		TArray<UAnimGenOfflineGeneratorSection*> Sections;
		const TArray<FMovieSceneBinding>& Bindings = AsConst(*MovieScene).GetBindings();
		for (const FMovieSceneBinding& Binding : Bindings)
		{
			if (Task.ShouldCancel())
			{
				break;
			}

			Sections.Reset();
			CollectAllGeneratorSectionsForBinding(Sequencer, Binding.GetObjectGuid(), Sections);
			NumTotal += Sections.Num();

			const FString BindingName = FAnimGenOfflineHelpers::FindNameForBinding(MovieScene, Binding.GetObjectGuid());

			for (int32 SectionIndex = 0; SectionIndex < Sections.Num(); ++SectionIndex)
			{
				Task.EnterProgressFrame(1.0f);

				UAnimGenOfflineGeneratorSection* Section = Sections[SectionIndex];
				const EAnimGenOfflineBatchExportSkipReason SkipReason = GetBatchExportSkipReason(*Section);
				if (SkipReason != EAnimGenOfflineBatchExportSkipReason::None)
				{
					NumSkipped++;
					int32 StartFrame = 0;
					int32 EndFrame = 0;
					FAnimGenOfflineHelpers::GetSectionDisplayStartAndEndFrame(MovieScene, *Section, StartFrame, EndFrame);

					// A missing output asset is the one skip the user did not ask for, so it is a warning and is counted.
					const bool bMissingOutputAsset = SkipReason == EAnimGenOfflineBatchExportSkipReason::NoOutputAsset;
					NumMissingOutputAsset += bMissingOutputAsset ? 1 : 0;
					AnimGenOfflineLog(bMissingOutputAsset ? ELogVerbosity::Warning : ELogVerbosity::Display,
						TEXT("Skipping section for actor %s with frame range [%d - %d], because %s."),
						*BindingName,
						StartFrame,
						EndFrame,
						GetBatchExportSkipReasonLogText(SkipReason));
					continue;
				}

				if (!ExportAnimationSequence(*Section))
				{
					int32 StartFrame = 0;
					int32 EndFrame = 0;
					FAnimGenOfflineHelpers::GetSectionDisplayStartAndEndFrame(MovieScene, *Section, StartFrame, EndFrame);

					AnimGenOfflineLog(ELogVerbosity::Error,
						TEXT("Failed to export animation sequence for section on actor %s with frame range [%d - %d]. See log for more details."),
						*BindingName,
						StartFrame,
						EndFrame);

					NumFailed++;
				}
				else
				{
					NumSuccessful++;
				}
			}
		}

		if (NumTotal > 0)
		{
			bool bShowLogLink = false;

			FText Message = LOCTEXT("ExportReportHeader", "Animation export results:\n");
			const FText TotalMessage = FText::Format(LOCTEXT("TotalMessage", "Total: {0}"), NumTotal);
			Message = FText::Format(LOCTEXT("SuccessFmt", "{0}\n{1}"), Message, TotalMessage);

			if (NumSuccessful > 0)
			{
				const FText SuccessMessage = FText::Format(LOCTEXT("ExportSuccessMessage", "Success: {0}"), NumSuccessful);
				Message = FText::Format(LOCTEXT("SuccessFmt", "{0}\n{1}"), Message, SuccessMessage);
			}

			if (NumFailed > 0)
			{
				const FText FailedMessage = FText::Format(LOCTEXT("ExportFailedMessage", "Failed: {0}"), NumFailed);
				Message = FText::Format(LOCTEXT("FailedFmt", "{0}\n{1}"), Message, FailedMessage);
				bShowLogLink = true;
			}

			if (NumSkipped > 0)
			{
				const FText SkippedMessage = FText::Format(LOCTEXT("ExportSkippedMessage", "Skipped: {0}"), NumSkipped);
				Message = FText::Format(LOCTEXT("SkippedFmt", "{0}\n{1}"), Message, SkippedMessage);
				bShowLogLink = true;
			}

			if (NumMissingOutputAsset > 0)
			{
				const FText MissingOutputAssetMessage = FText::Format(
					LOCTEXT("ExportMissingOutputAssetMessage",
						"{0} {0}|plural(one=section has,other=sections have) no output animation asset.\nSet one in the section's Details panel under Animation Export."),
					NumMissingOutputAsset);
				Message = FText::Format(LOCTEXT("MissingOutputAssetFmt", "{0}\n\n{1}"), Message, MissingOutputAssetMessage);
			}

			AnimGenOfflineLog(ELogVerbosity::Display, TEXT("%s"), *Message.ToString());

			// An export that wrote nothing must not read as a success, whether its sections failed or were skipped.
			SNotificationItem::ECompletionState State = SNotificationItem::CS_None;
			if (NumSuccessful == 0)
			{
				State = SNotificationItem::CS_Fail;
			}
			else if (NumFailed == 0 && NumSkipped == 0)
			{
				State = SNotificationItem::CS_Success;
			}

			const FSimpleDelegate ShowLogDelegate = !bShowLogLink
				? FSimpleDelegate()
				: FSimpleDelegate::CreateLambda([]()
					{
						FMessageLog("AnimGenOffline").Open();
					});
			const FText LogLinkTitle = bShowLogLink
				? FText(LOCTEXT("ShowLogText", "Show Log"))
				: FText();

			ShowNotification(Message, FText(), State, bShowLogLink
				? 0.0f
				: 8.0f, ShowLogDelegate, LogLinkTitle, bShowLogLink);
		}
		else
		{
			ShowNotification(LOCTEXT("NothingToExport", "Nothing to export!"), FText(), SNotificationItem::CS_None);
		}
	}

	void FAnimGenOfflineEditorHelpers::RearrangeActors(ISequencer& Sequencer, const TArray<AActor*>& ActorsToReposition,
	                                                   const TArray<FGuid>& MainActorGuids,
	                                                   float Padding)
	{
		check(MainActorGuids.Num() == ActorsToReposition.Num());

		FScopedSlowTask RearrangeTask(ActorsToReposition.Num(), LOCTEXT("ArrangingMessage", "Rearranging Trajectories"));
		RearrangeTask.MakeDialog(false);

		TArray<FBox> ActorBounds;
		ActorBounds.Reserve(ActorsToReposition.Num());
		TArray<UAnimGenOfflineGeneratorSection*> GeneratorSections;
		for (int32 ActorIndex = 0; ActorIndex < ActorsToReposition.Num(); ++ActorIndex)
		{
			RearrangeTask.EnterProgressFrame(1.0f);

			FBox ActorBox;
			ActorBox.Init();

			CollectAllGeneratorSectionsForBinding(Sequencer, MainActorGuids[ActorIndex], GeneratorSections);
			for (int32 SectionIndex = 0; SectionIndex < GeneratorSections.Num(); ++SectionIndex)
			{
				UAnimGenOfflinePoseGenerator* Generator = GeneratorSections[SectionIndex]->GetPoseGenerator();
				UAnimGenOfflinePoseGeneratorEditor* EditorGenerator = FAnimGenOfflineModule::GetOrCreatePoseGeneratorEditor(Generator);
				if (Generator && EditorGenerator)
				{
					EditorGenerator->UpdateBounds(*GeneratorSections[SectionIndex], Sequencer);
					ActorBox += Generator->GetBounds();
				}

				GeneratorSections[SectionIndex]->MarkAsChanged();
			}

			ActorBounds.Add(ActorBox);
		}

		// Reposition each actor so the trajectories don't overlap.
		const TArray<FVector> ActorPositions = PackBoxes(ActorBounds, Padding);
		for (int32 ActorIndex = 0; ActorIndex < ActorsToReposition.Num(); ++ActorIndex)
		{
			FTransform NewTransform = FTransform::Identity;
			NewTransform.SetTranslation(ActorPositions[ActorIndex]);
			ActorsToReposition[ActorIndex]->SetActorTransform(NewTransform);
		}
	}

	void FAnimGenOfflineEditorHelpers::SetFocusOnSequencerWindow(const ISequencer& Sequencer)
	{
		const TSharedPtr<SWidget> SequencerWidget = Sequencer.GetSequencerWidget();
		if (!SequencerWidget.IsValid())
		{
			return;
		}

		const TSharedPtr<SWindow> Window = FSlateApplication::Get().FindWidgetWindow(SequencerWidget.ToSharedRef());
		if (Window.IsValid())
		{
			Window->BringToFront();

			// Defer focus to next frame when widget is guaranteed to be ready.
			GEditor->GetTimerManager()->SetTimerForNextTick([SequencerWidget]()
				{
					if (SequencerWidget.IsValid())
					{
						FSlateApplication::Get().SetKeyboardFocus(SequencerWidget);
					}
				});
		}
	}

	void FAnimGenOfflineEditorHelpers::ZoomSequencerToPlayRange(ISequencer& Sequencer, bool bAnimateViewTransition)
	{
		const UMovieSceneSequence* FocusedSequence = Sequencer.GetFocusedMovieSceneSequence();
		if (!FocusedSequence)
		{
			return;
		}

		const UMovieScene* MovieScene = FocusedSequence->GetMovieScene();
		if (!MovieScene)
		{
			return;
		}

		const TRange<FFrameNumber> PlaybackRange = MovieScene->GetPlaybackRange();
		if (PlaybackRange.IsEmpty() || PlaybackRange.IsDegenerate())
		{
			return;
		}

		const FFrameRate TickResolution = MovieScene->GetTickResolution();
		const double RangeStartSeconds = PlaybackRange.GetLowerBoundValue() / TickResolution;
		const double RangeEndSeconds = PlaybackRange.GetUpperBoundValue() / TickResolution;

		// Add 10% padding on each side (matching the built-in ZoomToFit behavior).
		const double RangeDuration = RangeEndSeconds - RangeStartSeconds;
		const double PaddingAmount = RangeDuration * 0.1;

		const TRange<double> ViewRange(RangeStartSeconds - PaddingAmount, RangeEndSeconds + PaddingAmount);
		Sequencer.SetViewRange(ViewRange, bAnimateViewTransition
			? EViewRangeInterpolation::Animated
			: EViewRangeInterpolation::Immediate);
	}

	TSharedPtr<ISequencer> FAnimGenOfflineEditorHelpers::GetLevelEditorSequencer()
	{
		ULevelSequence* LevelSequence = ULevelSequenceEditorBlueprintLibrary::GetCurrentLevelSequence();
		if (!LevelSequence)
		{
			return nullptr;
		}

		UAssetEditorSubsystem* AssetEditorSubsystem = GEditor->GetEditorSubsystem<UAssetEditorSubsystem>();
		IAssetEditorInstance* AssetEditor = AssetEditorSubsystem->FindEditorForAsset(LevelSequence, false);
		TSharedPtr<ISequencer> Sequencer;
		if (AssetEditor && AssetEditor->GetEditorName() == TEXT("LevelSequenceEditor"))
		{
			const ILevelSequenceEditorToolkit* LevelSequenceEditor = static_cast<ILevelSequenceEditorToolkit*>(AssetEditor);
			return LevelSequenceEditor->GetSequencer();
		}

		return nullptr;
	}

	UMovieSceneFolder* FAnimGenOfflineEditorHelpers::FindFolderForGuid(UMovieScene* MovieScene, const FGuid& Guid)
	{
		if (!MovieScene || !Guid.IsValid())
		{
			return nullptr;
		}

		for (UMovieSceneFolder* Folder : MovieScene->GetRootFolders())
		{
			UMovieSceneFolder* ContainingFolder = Folder->FindFolderContaining(Guid);
			if (ContainingFolder)
			{
				return ContainingFolder;
			}
		}

		return nullptr;
	}

	TSharedPtr<SNotificationItem> FAnimGenOfflineEditorHelpers::ShowNotification(const FText& Text,
	                                                    const FText& SubText,
	                                                    SNotificationItem::ECompletionState CompletionState,
	                                                    float Duration,
	                                                    FSimpleDelegate HyperLinkDelegate,
	                                                    FText HyperLinkText,
	                                                    bool bShowDismissButton)
	{
		TSharedPtr<TWeakPtr<SNotificationItem>> ItemHolder = MakeShared<TWeakPtr<SNotificationItem>>();

		FNotificationInfo Info(Text);
		Info.bUseThrobber = CompletionState == SNotificationItem::CS_Pending;
		Info.ExpireDuration = Duration;
		Info.SubText = SubText;
		Info.bFireAndForget = Duration > 0.0f;

		if (bShowDismissButton)
		{
			FNotificationButtonInfo ButtonInfo(
				LOCTEXT("DismissButton", "Dismiss"),
				FText(),
				FSimpleDelegate::CreateLambda([ItemHolder]()
					{
						if (const TSharedPtr<SNotificationItem> Item = ItemHolder->Pin())
						{
							Item->Fadeout();
						}
					}),
				SNotificationItem::CS_Pending
			);
			ButtonInfo.VisibilityOnFail = EVisibility::Visible;
			ButtonInfo.VisibilityOnNone = EVisibility::Visible;
			ButtonInfo.VisibilityOnPending = EVisibility::Visible;
			ButtonInfo.VisibilityOnSuccess = EVisibility::Visible;
			Info.ButtonDetails.Add(ButtonInfo);
		}

		if (HyperLinkDelegate.IsBound())
		{
			Info.Hyperlink = HyperLinkDelegate;
			Info.HyperlinkText = HyperLinkText;
		}

		const TSharedPtr<SNotificationItem> Item = FSlateNotificationManager::Get().AddNotification(Info);
		if (Item.IsValid())
		{
			*ItemHolder = Item;
			Item->SetCompletionState(CompletionState);
		}
		return Item;
	}

	bool FAnimGenOfflineEditorHelpers::OpenAssetInEditor(const FString& AssetPath)
	{
		if (!GEditor)
		{
			return false;
		}

		const FSoftObjectPath SoftPath(AssetPath);
		UObject* Asset = SoftPath.TryLoad();
		if (!Asset)
		{
			return false;
		}

		if (UAssetEditorSubsystem* AssetSystem = GEditor->GetEditorSubsystem<UAssetEditorSubsystem>())
		{
			AssetSystem->OpenEditorForAsset(Asset);
			return true;
		}

		return false;
	}

	bool FAnimGenOfflineEditorHelpers::OpenAssetInEditor(const UObject* Asset)
	{
		if (!GEditor)
		{
			return false;
		}

		if (!Asset)
		{
			return false;
		}

		if (UAssetEditorSubsystem* AssetSystem = GEditor->GetEditorSubsystem<UAssetEditorSubsystem>())
		{
			AssetSystem->OpenEditorForAsset(Asset);
			return true;
		}

		return false;
	}

	bool FAnimGenOfflineEditorHelpers::RetargetAnimSequence(UAnimSequence* AnimSequence, UIKRetargeter* Retargeter,
	                                                        FAnimGenOfflineRetargetBoneCapture* BoneCapture,
	                                                        USkeletalMesh* ActualSourceMesh,
	                                                        USkeletalMesh* ActualTargetMesh)
	{
		if (!AnimSequence || !Retargeter)
		{
			return false;
		}

		const UIKRigDefinition* SourceIKRig = Retargeter->GetIKRig(ERetargetSourceOrTarget::Source);
		const UIKRigDefinition* TargetIKRig = Retargeter->GetIKRig(ERetargetSourceOrTarget::Target);
		USkeletalMesh* SourceMesh = ActualSourceMesh ? ActualSourceMesh : (SourceIKRig ? SourceIKRig->GetPreviewMesh() : nullptr);
		USkeletalMesh* TargetMesh = ActualTargetMesh ? ActualTargetMesh : (TargetIKRig ? TargetIKRig->GetPreviewMesh() : nullptr);

		if (!SourceMesh || !TargetMesh)
		{
			return false;
		}

		USkeleton* SourceSkeleton = SourceMesh->GetSkeleton();
		if (!SourceSkeleton)
		{
			return false;
		}

		USkeleton* TargetSkeleton = TargetMesh->GetSkeleton();
		if (!TargetSkeleton)
		{
			return false;
		}

		FText ValidationError;
		if (!ValidateRetargetMeshes(*Retargeter, *SourceMesh, *TargetMesh, ValidationError))
		{
			return false;
		}

		FIKRetargetProcessor Processor;
		FRetargetProfile RetargetProfile;
		RetargetProfile.FillProfileWithAssetSettings(Retargeter);

		FRetargetInitParameters InitParams;
		InitParams.SourceSkeletalMesh = SourceMesh;
		InitParams.TargetSkeletalMesh = TargetMesh;
		InitParams.RetargeterAsset = Retargeter;
		InitParams.CustomProfile = &RetargetProfile;
		InitParams.bSuppressWarnings = false;
		Processor.Initialize(InitParams);

		if (!Processor.IsInitialized())
		{
			return false;
		}

		const FRetargetSkeleton& SourceRetargetSkeleton = Processor.GetSkeleton(ERetargetSourceOrTarget::Source);
		const FRetargetSkeleton& TargetRetargetSkeleton = Processor.GetSkeleton(ERetargetSourceOrTarget::Target);
		const TArray<FName>& SourceBoneNames = SourceRetargetSkeleton.BoneNames;
		const TArray<FName>& TargetBoneNames = TargetRetargetSkeleton.BoneNames;
		const int32 NumSourceBones = SourceBoneNames.Num();
		const int32 NumTargetBones = TargetBoneNames.Num();

		const FReferenceSkeleton& SourceRefSkeleton = SourceMesh->GetRefSkeleton();
		const int32 NumRefSkeletonBones = SourceRefSkeleton.GetNum();

		TArray<FTransform> SourceLocalPose;
		TArray<FTransform> SourceComponentPose;
		SourceLocalPose.SetNum(NumRefSkeletonBones);
		SourceComponentPose.SetNum(NumSourceBones);

		TArray<FRawAnimSequenceTrack> BoneTracks;
		BoneTracks.SetNumZeroed(NumTargetBones);

		const int32 NumFrames = AnimSequence->GetNumberOfSampledKeys();
		for (int32 TargetBoneIndex = 0; TargetBoneIndex < NumTargetBones; ++TargetBoneIndex)
		{
			BoneTracks[TargetBoneIndex].PosKeys.SetNum(NumFrames);
			BoneTracks[TargetBoneIndex].RotKeys.SetNum(NumFrames);
			BoneTracks[TargetBoneIndex].ScaleKeys.SetNum(NumFrames);
		}

		TArray<uint16> BoneIndices;
		BoneIndices.SetNumUninitialized(NumRefSkeletonBones);
		for (int32 BoneIndex = 0; BoneIndex < NumRefSkeletonBones; ++BoneIndex)
		{
			BoneIndices[BoneIndex] = static_cast<uint16>(BoneIndex);
		}

		FMemMark Mark(FMemStack::Get());

		FBoneContainer BoneContainer;
		BoneContainer.SetUseRAWData(true);
		BoneContainer.SetDisableRetargeting(true);

		// Initialize with the animation's original mesh to ensure correct pose extraction.
		// The animation was created for this mesh's proportions.
		BoneContainer.InitializeTo(BoneIndices, UE::Anim::FCurveFilterSettings(), *SourceMesh);

		// Reused across frames.
		FCompactPose CompactPose;
		FBlendedCurve BlendedCurve;
		UE::Anim::FStackAttributeContainer TempAttributes;
		CompactPose.SetBoneContainer(&BoneContainer);
		BlendedCurve.InitFrom(BoneContainer);
		FAnimationPoseData AnimationPoseData(CompactPose, BlendedCurve, TempAttributes);

		Processor.OnPlaybackReset();

		// Get target ref skeleton data once (doesn't change per frame).
		const FReferenceSkeleton& TargetRefSkeleton = TargetMesh->GetRefSkeleton();
		const TArray<FTransform>& TargetRefPose = TargetRefSkeleton.GetRefBonePose();
		const TArray<FTransform>& SourceRefPose = SourceRefSkeleton.GetRefBonePose();

		// Pre-allocate per-frame scratch buffers so we don't reallocate inside the loop.
		TArray<FTransform> SourceComponentSpaceTransforms;
		SourceComponentSpaceTransforms.SetNum(NumRefSkeletonBones);
		TArray<FTransform> TargetLocalPose;
		TargetLocalPose.SetNum(NumTargetBones);

		// Resolve the capture request against the target skeleton once. Bones the skeleton lacks keep
		// an INDEX_NONE slot and an empty position array, so the arrays stay parallel to the request.
		TArray<int32> CaptureBoneIndices;
		if (BoneCapture)
		{
			const int32 NumCaptureBones = BoneCapture->BoneNames.Num();
			CaptureBoneIndices.SetNumUninitialized(NumCaptureBones);
			BoneCapture->ComponentSpacePositions.Reset();
			BoneCapture->ComponentSpacePositions.SetNum(NumCaptureBones);
			for (int32 CaptureIndex = 0; CaptureIndex < NumCaptureBones; ++CaptureIndex)
			{
				CaptureBoneIndices[CaptureIndex] = TargetBoneNames.IndexOfByKey(BoneCapture->BoneNames[CaptureIndex]);
				if (CaptureBoneIndices[CaptureIndex] != INDEX_NONE)
				{
					BoneCapture->ComponentSpacePositions[CaptureIndex].SetNumUninitialized(NumFrames);
				}
			}
		}

		for (int32 FrameIndex = 0; FrameIndex < NumFrames; ++FrameIndex)
		{
			const double TimeAtCurrentFrame = AnimSequence->GetTimeAtFrame(FrameIndex);
			FAnimExtractContext ExtractionContext(TimeAtCurrentFrame);
			ExtractionContext.bExtractRootMotion = false;
			ExtractionContext.bIgnoreRootLock = true;
			AnimSequence->GetAnimationPose(AnimationPoseData, ExtractionContext);

			// Extract local transforms from compact pose. For bones not present in the compact pose,
			// fall back to the ref pose so we don't carry stale data from the previous frame.
			for (int32 BoneIndex = 0; BoneIndex < NumRefSkeletonBones; ++BoneIndex)
			{
				const FCompactPoseBoneIndex CompactIndex = BoneContainer.MakeCompactPoseIndex(FMeshPoseBoneIndex(BoneIndex));
				if (CompactIndex.IsValid())
				{
					SourceLocalPose[BoneIndex] = CompactPose[CompactIndex];
				}
				else
				{
					SourceLocalPose[BoneIndex] = SourceRefPose[BoneIndex];
				}
			}

			FAnimationRuntime::FillUpComponentSpaceTransforms(SourceRefSkeleton, SourceLocalPose, SourceComponentSpaceTransforms);

			// Retarget skeleton's bone order may differ from the ref skeleton's.
			for (int32 BoneIndex = 0; BoneIndex < NumSourceBones; ++BoneIndex)
			{
				const FName& BoneName = SourceBoneNames[BoneIndex];
				const int32 RefSkeletonBoneIndex = SourceRefSkeleton.FindBoneIndex(BoneName);
				if (RefSkeletonBoneIndex != INDEX_NONE)
				{
					SourceComponentPose[BoneIndex] = SourceComponentSpaceTransforms[RefSkeletonBoneIndex];
				}
				else
				{
					SourceComponentPose[BoneIndex] = FTransform::Identity;
				}
			}

			for (FTransform& Transform : SourceComponentPose)
			{
				Transform.SetScale3D(FVector::OneVector);
			}

			double DeltaTime = AnimSequence->GetSamplingFrameRate().AsInterval();
			if (FrameIndex > 0)
			{
				const double TimeAtPrevFrame = AnimSequence->GetTimeAtFrame(FrameIndex - 1);
				DeltaTime = TimeAtCurrentFrame - TimeAtPrevFrame;
			}

			Processor.ApplySourceScaleToPose(SourceComponentPose);

			FRetargetRunParameters RunParams;
			RunParams.SourceGlobalPose = &SourceComponentPose;
			RunParams.Profile = &RetargetProfile;
			RunParams.DeltaTime = static_cast<float>(DeltaTime);
			TArray<FTransform>& TargetComponentPose = Processor.RunRetargeter(RunParams);

			if (BoneCapture != nullptr)
			{
				for (int32 CaptureIndex = 0; CaptureIndex < CaptureBoneIndices.Num(); ++CaptureIndex)
				{
					const int32 TargetBoneIndex = CaptureBoneIndices[CaptureIndex];
					if (TargetBoneIndex != INDEX_NONE)
					{
						BoneCapture->ComponentSpacePositions[CaptureIndex][FrameIndex] = TargetComponentPose[TargetBoneIndex].GetTranslation();
					}
				}
			}

			// Convert to local space. UpdateLocalTransformsBelowBone with a start index of -1
			// writes every target bone, so no pre-seed copy of TargetComponentPose is required.
			TargetRetargetSkeleton.UpdateLocalTransformsBelowBone(-1, TargetLocalPose, TargetComponentPose);

			for (int32 TargetBoneIndex = 0; TargetBoneIndex < NumTargetBones; ++TargetBoneIndex)
			{
				const FName& TargetBoneName = TargetBoneNames[TargetBoneIndex];
				const FTransform& LocalPose = TargetLocalPose[TargetBoneIndex];
				FRawAnimSequenceTrack& BoneTrack = BoneTracks[TargetBoneIndex];
				BoneTrack.PosKeys[FrameIndex] = FVector3f(LocalPose.GetLocation());
				BoneTrack.RotKeys[FrameIndex] = FQuat4f(LocalPose.GetRotation().GetNormalized());

				// Copy scale back in local space. The retargeter strips scale and handles only translation.
				// Look up by name since the retarget skeleton may differ in bone count/order from the ref skeleton.
				const FVector ScaleFromRetarget = TargetLocalPose[TargetBoneIndex].GetScale3D();
				const int32 TargetRefBoneIndex = TargetRefSkeleton.FindBoneIndex(TargetBoneName);
				const FVector ScaleFromSkeletalMesh = (TargetRefBoneIndex != INDEX_NONE)
					? TargetRefPose[TargetRefBoneIndex].GetScale3D() - FVector::OneVector
					: FVector::ZeroVector;
				BoneTrack.ScaleKeys[FrameIndex] = FVector3f(ScaleFromRetarget + ScaleFromSkeletalMesh);
			}
		}

		IAnimationDataController& Controller = AnimSequence->GetController();
		constexpr bool bShouldTransact = false;
		Controller.OpenBracket(FText::FromString(TEXT("Applying IK Retargeted Animation")), bShouldTransact);
		Controller.RemoveAllBoneTracks(bShouldTransact);
		AnimSequence->SetSkeleton(TargetSkeleton);
		AnimSequence->SetPreviewMesh(TargetMesh);

		// Set the retarget source to the target mesh to prevent double-retargeting at playback.
		// The animation is already retargeted, so the engine treats it as authored for the target proportions.
		AnimSequence->RetargetSource = NAME_None;
		AnimSequence->SetRetargetSourceAsset(TargetMesh);
		AnimSequence->UpdateRetargetSourceAssetData();

		Controller.UpdateWithSkeleton(TargetSkeleton, bShouldTransact);

		for (int32 TargetBoneIndex = 0; TargetBoneIndex < NumTargetBones; ++TargetBoneIndex)
		{
			const FName& TargetBoneName = TargetBoneNames[TargetBoneIndex];
			const FRawAnimSequenceTrack& RawTrack = BoneTracks[TargetBoneIndex];
			Controller.AddBoneCurve(TargetBoneName, bShouldTransact);
			Controller.SetBoneTrackKeys(TargetBoneName, RawTrack.PosKeys, RawTrack.RotKeys, RawTrack.ScaleKeys, bShouldTransact);
		}

		Controller.CloseBracket(bShouldTransact);
		AnimSequence->CacheDerivedDataForCurrentPlatform();

		return true;
	}

	void FAnimGenOfflineEditorHelpers::ApplyHighFidelityCompressionSettings(UAnimSequence& AnimSequence)
	{
		// Bitwise-only keeps every key with no reduction, so generated motion previews and exports
		// without the ACL error-threshold artifacts the default settings introduce.
		static const TCHAR* BoneSettingsPath = TEXT("/Engine/Animation/DefaultRecorderBoneCompression");
		if (UAnimBoneCompressionSettings* BoneSettings = LoadObject<UAnimBoneCompressionSettings>(nullptr, BoneSettingsPath))
		{
			AnimSequence.BoneCompressionSettings = BoneSettings;
		}
	}

	bool FAnimGenOfflineEditorHelpers::ExportAnimationSequence(UAnimGenOfflineGeneratorSection& Section, bool bLastFrameIsClosingKey)
	{
		using namespace UE::AnimGenOffline;

		int32 StartFrame = 0;
		int32 EndFrame = 0;
		FAnimGenOfflineHelpers::GetSectionDisplayStartAndEndFrame(Section.GetMovieScene(), Section, StartFrame, EndFrame);

		FAnimGenOfflineFrameData AnimFrameData = Section.GetFrameData();
		if (!AnimFrameData.IsValid())
		{
			UE_LOGFMT(LogAnimGenOffline, Error,
				"Animation for section with range [{StartFrame} - {EndFrame}] failed to export because it has no generated anim data.",
				StartFrame,
				EndFrame);
			return false;
		}

		const UAnimGenOfflinePoseGeneratorEditor* EditorGenerator = FAnimGenOfflineModule::GetOrCreatePoseGeneratorEditor(Section.GetPoseGenerator());
		if (!EditorGenerator)
		{
			UE_LOGFMT(LogAnimGenOffline, Error,
				"Animation for section with range [{StartFrame} - {EndFrame}] failed to export because we can't find the pose generator editor object.",
				StartFrame,
				EndFrame);
			return false;
		}

		const FSoftObjectPath& OutputAnimPath = Section.GetExportOutputAssetPath();
		if (Section.GetOutputAssetPath().IsEmpty())
		{
			UE_LOGFMT(LogAnimGenOffline, Warning,
				"Animation for section with range [{StartFrame} - {EndFrame}] skipped being exported as it has no export output path set.",
				StartFrame,
				EndFrame);
			return false;
		}
		check(OutputAnimPath.IsValid());
		check(OutputAnimPath == Section.GetOutputAssetPath());

		TSharedPtr<ISequencer> Sequencer;
		FText RetargetError;
		if (Section.HasExplicitMainMesh())
		{
			Sequencer = GetLevelEditorSequencer();
			UMovieSceneSequence* Sequence = Sequencer ? Sequencer->GetFocusedMovieSceneSequence() : nullptr;
			if (!Sequencer || !Sequence || Sequence->GetMovieScene() != Section.GetMovieScene() ||
				!FAnimGenOfflineCharacterContext::ValidateFrameData(Section, *Sequencer, AnimFrameData, RetargetError))
			{
				return false;
			}
		}
		UIKRetargeter* Retargeter = Sequencer ? ResolveForwardRetargeter(Section, *Sequencer, RetargetError) : ResolveForwardRetargeter(Section, RetargetError);
		if (!Retargeter && !RetargetError.IsEmpty())
		{
			UE_LOGFMT(LogAnimGenOffline, Error,
				"UAnimGenOfflineGeneratorSection::ExportAnimationSequence() - {Reason}", RetargetError.ToString());
			return false;
		}

		UE_LOGFMT(LogAnimGenOffline, Display, "Exporting animation to {OutputAnimPath}", OutputAnimPath.ToString());

		// Add the trajectory back in to convert from in-place to world space.
		AnimFrameData.TransformRootFrames(AnimFrameData.GetTrajectoryTransforms());

		// Make the first key start at the origin. This only adjusts the bone translations.
		if (Section.GetExportStartAtOrigin())
		{
			AnimFrameData.TransformToStartAtOrigin();
		}

		USkeletalMesh* GenerationMesh = EditorGenerator->GetGenerationSkeletalMesh();
		USkeletalMesh* CharacterMesh = Sequencer ? GetCharacterSkeletalMesh(Section, *Sequencer) : GetCharacterSkeletalMesh(Section);
		USkeletalMesh* OutputMesh = Section.HasExplicitMainMesh() && !Retargeter ? CharacterMesh : GenerationMesh;
		if (!OutputMesh || (Retargeter && !CharacterMesh))
		{
			return false;
		}
		TStrongObjectPtr<UAnimSequence> StagedAnimation(NewObject<UAnimSequence>(GetTransientPackage()));
		ApplyHighFidelityCompressionSettings(*StagedAnimation);
		AnimFrameData.ToAnimSequence(OutputMesh, *StagedAnimation, bLastFrameIsClosingKey);
		if (Retargeter && !RetargetAnimSequence(StagedAnimation.Get(), Retargeter, nullptr, GenerationMesh, CharacterMesh))
		{
			return false;
		}
		StagedAnimation->WaitOnExistingCompression();
		if (Sequencer && !FAnimGenOfflineCharacterContext::ValidateFrameData(Section, *Sequencer, Section.GetFrameData(), RetargetError))
		{
			return false;
		}

		FString PackageName;
		FString AssetName;
		if (OutputAnimPath.ToString().Contains("."))
		{
			OutputAnimPath.ToString().Split(TEXT("."), &PackageName, &AssetName);
			UPackage* Package = CreatePackage(*PackageName);
			if (!Package)
			{
				UE_LOGFMT(LogAnimGenOffline, Error,
					"UAnimGenOfflineGeneratorSection::ExportAnimationSequence() - Failed to create package {PackageName}",
					PackageName);
				return false;
			}
			Package->FullyLoad();

			UAnimSequence* NewAnimSequence = DuplicateObject<UAnimSequence>(StagedAnimation.Get(), Package, FName(*AssetName));
			if (!NewAnimSequence)
			{
				return false;
			}
			NewAnimSequence->ClearFlags(RF_Transient);
			NewAnimSequence->SetFlags(RF_Public | RF_Standalone);
			NewAnimSequence->CacheDerivedDataForCurrentPlatform();
			NewAnimSequence->WaitOnExistingCompression();

			(void)Package->MarkPackageDirty();
			FAssetRegistryModule::AssetCreated(NewAnimSequence);
		}
		else
		{
			UE_LOGFMT(LogAnimGenOffline, Error,
				"UAnimGenOfflineGeneratorSection::ExportAnimationSequence() - OutputAnimPath doesn't contain a dot (OutputAnimPath: {OutputAnimPath}). Expecting full package name with dot inside it.",
				OutputAnimPath.ToString());

			return false;
		}

		return true;
	}

	void FAnimGenOfflineEditorHelpers::ClearAnimation(UAnimGenOfflineGeneratorSection& Section)
	{
		FAnimGenOfflineGenerationManager* Manager = FAnimGenOfflineModule::GetGenerationManager();
		if (Manager)
		{
			// A queued or in-flight generation for this section would write its result back after the
			// clear, so drop it first. The suppression keeps the clear transaction below from arming the
			// EdMode's auto-regenerate, which would otherwise regenerate right after clearing.
			Manager->CancelRequestsFor(&Section);
			Manager->PushAutoGenerateSuppression();
		}

		// Declared before the transaction so the pop runs after its destructor, which is what
		// broadcasts the OnObjectTransacted events the EdMode listens to.
		ON_SCOPE_EXIT
			{
				if (Manager)
				{
					Manager->PopAutoGenerateSuppression();
				}
			};

		const FScopedTransaction Transaction(LOCTEXT("ClearAnimation_Transaction", "Clear Generated Animation"));

		// A clear discards the baked animation and every piece of generation state around it, so log it
		// to make unexpected clears traceable from the Output Log.
		UE_LOGFMT(LogAnimGenOffline, Display,
			"FAnimGenOfflineEditorHelpers::ClearAnimation() - Clearing the generated animation of section '{Section}'.",
			Section.GetPathName());

		// The actor transform keys mirror the discarded root motion, so they go with it. Checked before
		// the frame data is wiped below, since the flag lives on it.
		if (Section.GetFrameData().ShouldTrajectoryDriveActor())
		{
			RemoveActorTrajectoryKeys(Section);
		}

		// Mark every mutated object so undo restores the frame data, the anim sequence
		// and the pose generator's data together.
		Section.Modify();
		Section.SetFrameData(FAnimGenOfflineFrameData());

		// With the animation gone the section is outdated again, so the timeline marks it and the
		// batch generate picks it up. Set explicitly because the suppression blocks the EdMode's tracking.
		Section.SetNeedsRegenerate(true);

		// Drop the stored variations with the animation, so the variations picker empties out too.
		Section.ClearGeneratedVariations();

		// Drop the viewport foot-contact markers along with the cleared animation.
		Section.ClearFootContactDebugData();

		// With no animation left there is nothing a later mesh swap could re-bake, so forget the character
		// the sequence was built for. The next generation records the one bound at that point.
		Section.SetRetargetedCharacterMesh(nullptr);

		if (Section.GetAnimSequence())
		{
			Section.GetAnimSequence()->Modify();
			Section.GetAnimSequence()->ResetAnimation();
		}
		if (UAnimGenOfflinePoseGenerator* PoseGenerator = Section.GetPoseGenerator())
		{
			// Ensure the generator is transactional so Modify() actually records its state.
			// Assets created before this flag was set in SetPoseGenerator may lack it.
			PoseGenerator->SetFlags(RF_Transactional);
			PoseGenerator->Modify();
			PoseGenerator->OnAnimationCleared();
		}
	}

	void FAnimGenOfflineEditorHelpers::GenerateAnimation(ISequencer& Sequencer, UAnimGenOfflineGeneratorSection& Section)
	{
		const uint64 ModeSerial = FAnimGenOfflineControlRigAuthoring::GetModeSerial(Sequencer, Section.GetBindingGuid());
		Section.UpdateGenerationWarnings();
		if (!Section.CanGenerateAnimation())
		{
			return;
		}

		UAnimGenOfflinePoseGeneratorEditor* Generator = FAnimGenOfflineModule::GetOrCreatePoseGeneratorEditor(Section.GetPoseGenerator());
		if (!Generator)
		{
			return;
		}

		// Async-capable generators run in the background. The generation manager gathers inputs now,
		// runs the model on a worker, and finalizes (with its own transaction) on a later tick.
		if (Generator->SupportsAsyncGeneration())
		{
			if (FAnimGenOfflineGenerationManager* Manager = FAnimGenOfflineModule::GetGenerationManager())
			{
				Manager->RequestGenerateBatch({&Section}, Sequencer.AsShared(), 0, 0, 0,
					TRange<FFrameNumber>::Empty(), FPlatformTime::Seconds());
			}
			return;
		}

		// The generate transacts the section, which must not re-mark it as outdated or arm the EdMode's
		// auto-regenerate. The pop runs after the transaction destructor, which broadcasts those events.
		FAnimGenOfflineGenerationManager* Manager = FAnimGenOfflineModule::GetGenerationManager();
		if (Manager)
		{
			Manager->PushAutoGenerateSuppression();
		}
		ON_SCOPE_EXIT
			{
				if (Manager)
				{
					Manager->PopAutoGenerateSuppression();
				}
			};

		// One transaction so undo reverts the frame data, anim sequence and generator
		// state (e.g. foot contacts) together. Generate() marks the objects dirty.
		const FScopedTransaction Transaction(LOCTEXT("GenerateAnimation_Transaction", "Generate Animation"));

		if (!Generator->Generate(Sequencer))
		{
			ShowGenerationFailed();
		}
		else
		{
			// The section matches its inputs again, so drop the outdated marking until the next edit.
			Section.SetNeedsRegenerate(false);

			// Viewing the result disables authoring evaluation without consuming its keys.
			FAnimGenOfflineControlRigAuthoring::CompleteGeneration(Sequencer, Section, true,
				ModeSerial);
			ShowGenerationSucceeded(Sequencer, Section);
		}

		Sequencer.NotifyMovieSceneDataChanged(EMovieSceneDataChangeType::TrackValueChanged);
	}

	// Resolves a constraint binding through the sequencer so both possessable and
	// spawnable bindings are found, unlike UMovieSceneSequence::LocateBoundObjects.
	static AActor* ResolveConstraintBoundActor(ISequencer& Sequencer, const FMovieSceneObjectBindingID& BindingID)
	{
		if (!BindingID.IsValid())
		{
			return nullptr;
		}

		const FMovieSceneSequenceID SequenceID = Sequencer.GetFocusedTemplateID();
		const TArrayView<TWeakObjectPtr<UObject>> BoundObjects = Sequencer.FindBoundObjects(BindingID.GetGuid(), SequenceID);
		for (const TWeakObjectPtr<UObject>& WeakObject : BoundObjects)
		{
			if (AActor* BoundActor = Cast<AActor>(WeakObject.Get()))
			{
				return BoundActor;
			}
		}

		return nullptr;
	}

	// Copies every property the spline classes declare from one object to another of the same class. Object references
	// and delegates are left alone, so each of the two keeps its own subobjects and listeners.
	static void CopySplineProperties(const UObject& Source, UObject& Target, const UClass& FirstSplineClass)
	{
		for (TFieldIterator<FProperty> PropertyIt(Source.GetClass()); PropertyIt; ++PropertyIt)
		{
			const FProperty* Property = *PropertyIt;
			const UClass* OwnerClass = Property != nullptr ? Property->GetOwnerClass() : nullptr;
			if (Property == nullptr || OwnerClass == nullptr || !OwnerClass->IsChildOf(&FirstSplineClass)
				|| Property->IsA<FObjectPropertyBase>() || Property->IsA<FDelegateProperty>() || Property->IsA<FMulticastDelegateProperty>())
			{
				continue;
			}
			Property->CopyCompleteValue_InContainer(&Target, &Source);
		}
	}

	// A tangent following rail needs the character turned against it to face along the path. With point rotation that turn is wrong,
	// so it leaves the spawn template and the rotation defaults of every unkeyed transform track.
	static void ClearRailTangentFacingOffset(ISequencer& Sequencer, UMovieScene& MovieScene, const FGuid& Binding)
	{
		UMovieSceneSequence* FocusedSequence = Sequencer.GetFocusedMovieSceneSequence();
		AActor* ActorTemplate = FocusedSequence
			? Cast<AActor>(MovieSceneHelpers::GetObjectTemplate(FocusedSequence, Binding, Sequencer.GetSharedPlaybackState()))
			: nullptr;
		if (ActorTemplate)
		{
			// A template can be made without RF_Transactional, which would keep this edit out of the undo of the path.
			ActorTemplate->SetFlags(RF_Transactional);
			ActorTemplate->Modify();
			USceneComponent* TemplateRoot = ActorTemplate->GetRootComponent();
			if (TemplateRoot)
			{
				TemplateRoot->SetFlags(RF_Transactional);
				TemplateRoot->Modify();
			}
			ActorTemplate->SetActorRelativeTransform(FTransform::Identity);
		}
		const FMovieSceneBinding* ObjectBinding = MovieScene.FindBinding(Binding);
		if (!ObjectBinding)
		{
			return;
		}
		constexpr int32 FirstRotationChannel = 3;
		constexpr int32 NumRotationChannels = 3;
		for (UMovieSceneTrack* Track : ObjectBinding->GetTracks())
		{
			const UMovieScene3DTransformTrack* TransformTrack = Cast<UMovieScene3DTransformTrack>(Track);
			if (!TransformTrack)
			{
				continue;
			}
			for (UMovieSceneSection* TrackSection : TransformTrack->GetAllSections())
			{
				UMovieScene3DTransformSection* TransformSection = Cast<UMovieScene3DTransformSection>(TrackSection);
				if (!TransformSection)
				{
					continue;
				}
				const TArrayView<FMovieSceneDoubleChannel*> Channels = TransformSection->GetChannelProxy().GetChannels<FMovieSceneDoubleChannel>();
				if (Channels.Num() < FirstRotationChannel + NumRotationChannels)
				{
					continue;
				}
				bool bHasRotationKeys = false;
				for (int32 ChannelIndex = FirstRotationChannel; ChannelIndex < FirstRotationChannel + NumRotationChannels; ++ChannelIndex)
				{
					bHasRotationKeys |= Channels[ChannelIndex] && Channels[ChannelIndex]->GetNumKeys() > 0;
				}
				if (bHasRotationKeys)
				{
					continue;
				}
				TransformSection->Modify();
				for (int32 ChannelIndex = FirstRotationChannel; ChannelIndex < FirstRotationChannel + NumRotationChannels; ++ChannelIndex)
				{
					if (FMovieSceneDoubleChannel* Channel = Channels[ChannelIndex])
					{
						Channel->SetDefault(0.0);
					}
				}
			}
		}
	}

	// Writes the spline of a spawned rail into the spawnable template of its binding, in place and recorded for undo.
	// A sequence that is opened again spawns the rail from that template. Does nothing for a rail that is no spawnable.
	static void CopySplineToSpawnableTemplate(ISequencer& Sequencer, ACineCameraRigRail& SpawnedRail)
	{
		UMovieSceneSequence* Sequence = Sequencer.GetFocusedMovieSceneSequence();
		const FGuid BindingGuid = Sequencer.FindObjectId(SpawnedRail, Sequencer.GetFocusedTemplateID());
		if (Sequence == nullptr || !BindingGuid.IsValid())
		{
			return;
		}
		ACineCameraRigRail* TemplateRail = Cast<ACineCameraRigRail>(
			MovieSceneHelpers::GetObjectTemplate(Sequence, BindingGuid, Sequencer.GetSharedPlaybackState(), 0));
		if (TemplateRail == nullptr || TemplateRail == &SpawnedRail)
		{
			return;
		}
		UCineSplineComponent* SpawnedSpline = SpawnedRail.GetCineSplineComponent();
		UCineSplineComponent* TemplateSpline = TemplateRail->GetCineSplineComponent();
		if (SpawnedSpline == nullptr || TemplateSpline == nullptr || TemplateSpline->GetClass() != SpawnedSpline->GetClass())
		{
			return;
		}

		// A template is made without RF_Transactional, which would keep these edits out of the undo of the path.
		TemplateRail->SetFlags(RF_Transactional);
		TemplateRail->Modify();
		TemplateRail->bLockOrientationToRail = SpawnedRail.bLockOrientationToRail;
		TemplateRail->bUsePointRotation = SpawnedRail.bUsePointRotation;
		TemplateSpline->SetFlags(RF_Transactional);
		TemplateSpline->Modify();
		CopySplineProperties(*SpawnedSpline, *TemplateSpline, *USplineComponent::StaticClass());

		// The rail positions and the rotations of the points live in the metadata object of each spline.
		const USplineMetadata* SpawnedMetadata = SpawnedSpline->GetSplinePointsMetadata();
		USplineMetadata* TemplateMetadata = TemplateSpline->GetSplinePointsMetadata();
		if (SpawnedMetadata != nullptr && TemplateMetadata != nullptr && TemplateMetadata != SpawnedMetadata
			&& TemplateMetadata->GetClass() == SpawnedMetadata->GetClass())
		{
			TemplateMetadata->SetFlags(RF_Transactional);
			TemplateMetadata->Modify();
			CopySplineProperties(*SpawnedMetadata, *TemplateMetadata, *USplineMetadata::StaticClass());
		}
	}

	bool FAnimGenOfflineEditorHelpers::GenerateTrajectory(ISequencer& Sequencer, UAnimGenOfflineGeneratorSection& Section,
		UAnimGenOfflineTrajectoryGenerator* GeneratorOverride, FText& OutError)
	{
		OutError = FText::GetEmpty();
		UAnimGenOfflineTrajectoryGenerator* TrajectoryGenerator = GeneratorOverride ? GeneratorOverride : Section.GetTrajectoryGenerator();
		if (!TrajectoryGenerator)
		{
			OutError = LOCTEXT("TrajectoryGeneratedFailNoGenerator", "Trajectory failed to generate. The section has no trajectory generator.");
			return false;
		}

		// Settings that cannot make a trajectory are refused before anything is created or changed.
		const UMovieScene* CheckedMovieScene = Section.GetMovieScene();
		FString SettingsError;
		if (CheckedMovieScene
			&& !TrajectoryGenerator->CheckLimits(FAnimGenOfflineHelpers::GetSectionDurationSeconds(CheckedMovieScene, Section), SettingsError))
		{
			OutError = FText::Format(LOCTEXT("TrajectoryGeneratedFailSettings", "Trajectory failed to generate. {0}."), FText::FromString(SettingsError));
			return false;
		}

		// One outer transaction so undo reverts all created and removed MovieScene data at once.
		const FScopedTransaction Transaction(LOCTEXT("GenerateTrajectory_Transaction", "Generate Trajectory"));

		UMovieScene* MovieScene = Section.GetMovieScene();
		UWorld* World = GetSequencerWorld(Sequencer);
		if (!MovieScene || !World)
		{
			OutError = LOCTEXT("TrajectoryGeneratedFailNoWorld", "Trajectory failed to generate.");
			return false;
		}

		const FGuid Binding = Section.GetBindingGuid();

		FColor SplineColor = FColor::White;
		const UAnimGenOfflineEditorSettings* Settings = GetDefault<UAnimGenOfflineEditorSettings>();
		if (Settings)
		{
			SplineColor = Settings->GetDefaultSplineColor();
		}

		// Spawns a spline actor, attaches the binding to it and hands back the binding's attach track, or
		// null with FailureText as the error. Note that if there is already a spline actor, there will now be two.
		auto RecreateSplineAttachment = [&Sequencer, &OutError, Binding, World, MovieScene, SplineColor](const FText& FailureText)
			-> UMovieScene3DAttachTrack*
			{
				UMovieScene3DAttachTrack* RecreatedTrack = nullptr;
				if (CreateSplineActorAndAttach(Sequencer,
					Binding,
					World,
					TEXT("AnimGenOfflineSplineActor"),
					nullptr,
					true,
					SplineColor))
				{
					RecreatedTrack = FAnimGenOfflineHelpers::FindTrackForBinding<UMovieScene3DAttachTrack>(MovieScene, Binding);
				}

				if (!RecreatedTrack)
				{
					OutError = FailureText;
				}

				return RecreatedTrack;
			};

		// Find the attachment track, or try to create a valid setup when it is missing.
		UMovieScene3DAttachTrack* AttachTrack = FAnimGenOfflineHelpers::FindTrackForBinding<UMovieScene3DAttachTrack>(MovieScene, Binding);
		if (!AttachTrack)
		{
			AttachTrack = RecreateSplineAttachment(
				LOCTEXT("TrajectoryGeneratedFailNoAttachTrack", "Trajectory failed to generate."));
			if (!AttachTrack)
			{
				return false;
			}
		}

		// Now figure out what we are attached to.
		UMovieScene3DAttachSection* AttachSection = Cast<UMovieScene3DAttachSection>(
			FAnimGenOfflineHelpers::FindActiveSectionAtFrame(AttachTrack, Section.GetInclusiveStartFrame()));

		// If we didn't find a section try to create a valid setup.
		if (!AttachSection)
		{
			AttachTrack = RecreateSplineAttachment(
				LOCTEXT("TrajectoryGeneratedFailCreateAttach", "Trajectory failed to generate."));
			if (!AttachTrack)
			{
				return false;
			}

			AttachSection = Cast<UMovieScene3DAttachSection>(FAnimGenOfflineHelpers::FindActiveSectionAtFrame(AttachTrack,
				Section.GetInclusiveStartFrame()));
			if (!AttachSection)
			{
				OutError = LOCTEXT("TrajectoryGeneratedFailNoAttachSection", "Trajectory failed to generate. Could not find attach section.");
				return false;
			}
		}

		// Find the actor we are attached to, resolved through the sequencer so possessables and spawnables
		// both work. A stale binding resolves to nothing and triggers the recreate path below.
		FMovieSceneObjectBindingID ParentBindingID = AttachSection->GetConstraintBindingID();
		AActor* BoundActor = ResolveConstraintBoundActor(Sequencer, ParentBindingID);

		// A spawnable that simply hasn't been spawned this frame is not stale, so evaluate and retry.
		if (!BoundActor && ParentBindingID.IsValid() && MovieScene->FindSpawnable(ParentBindingID.GetGuid()))
		{
			Sequencer.ForceEvaluate();
			BoundActor = ResolveConstraintBoundActor(Sequencer, ParentBindingID);
		}

		if (!BoundActor) // Actor doesn't exist anymore.
		{
			// Remove the dead binding so its tracks (like CurrentPositionOnRail) don't accumulate.
			if (ParentBindingID.IsValid())
			{
				if (!MovieScene->RemovePossessable(ParentBindingID.GetGuid()))
				{
					MovieScene->RemoveSpawnable(ParentBindingID.GetGuid());
				}
			}

			AttachTrack->UMovieSceneTrack::RemoveSection(*AttachSection);
			AttachSection = nullptr;

			AttachTrack = RecreateSplineAttachment(
				LOCTEXT("TrajectoryGeneratedFailRecreateAttach", "Trajectory failed to generate."));
			if (!AttachTrack)
			{
				return false;
			}

			AttachSection = Cast<UMovieScene3DAttachSection>(FAnimGenOfflineHelpers::FindActiveSectionAtFrame(AttachTrack,
				Section.GetInclusiveStartFrame()));
			if (!AttachSection)
			{
				OutError = LOCTEXT("TrajectoryGeneratedFailNoRecreatedAttachSection", "Trajectory failed to generate. Could not find attach section.");
				return false;
			}

			ParentBindingID = AttachSection->GetConstraintBindingID();
			BoundActor = ResolveConstraintBoundActor(Sequencer, ParentBindingID);
		}

		// A live actor that is not a rig rail (user attached to something else) falls through
		// to the error below without touching the user's binding or attach section.
		ACineCameraRigRail* AttachedToActor = Cast<ACineCameraRigRail>(BoundActor);

		const bool bRailFollowedTangent = AttachedToActor && !AttachedToActor->bUsePointRotation;
		if (AttachedToActor)
		{
			AttachedToActor->Modify();
			AttachedToActor->bLockOrientationToRail = true;
			AttachedToActor->bUsePointRotation = true;
		}

		UCineSplineComponent* SplineComponent = AttachedToActor
			? AttachedToActor->GetCineSplineComponent()
			: nullptr;
		if (!SplineComponent)
		{
			OutError = LOCTEXT("TrajectoryGeneratedFailNoSplineComponent", "Trajectory failed to generate. Spline component not found.");
			return false;
		}

		// The spline is no root component, so the actor alone does not record its points for undo.
		SplineComponent->SetFlags(RF_Transactional);
		SplineComponent->Modify();
		const bool bGenerated = TrajectoryGenerator->GenerateTrajectorySpline(MovieScene, *SplineComponent, Section, *AttachSection);
		if (!bGenerated)
		{
			OutError = LOCTEXT("TrajectoryGeneratedFailSeeLog", "Trajectory failed to generate.\nView log for more details.");
		}
		else
		{
			AActor* MainActor = FindActorForSection(Section, Sequencer);
			if (MainActor)
			{
				MainActor->Modify();
				MainActor->SetActorRelativeTransform(FTransform::Identity);
			}
			if (bRailFollowedTangent)
			{
				ClearRailTangentFacingOffset(Sequencer, *MovieScene, Binding);
			}
			if (AttachedToActor != nullptr)
			{
				CopySplineToSpawnableTemplate(Sequencer, *AttachedToActor);
			}
		}

		Sequencer.NotifyMovieSceneDataChanged(EMovieSceneDataChangeType::TrackValueChanged);
		return bGenerated;
	}

	void FAnimGenOfflineEditorHelpers::GenerateTrajectoryWithNotification(ISequencer& Sequencer, UAnimGenOfflineGeneratorSection& Section)
	{
		if (!Section.GetTrajectoryGenerator())
		{
			return;
		}

		FText Error;
		if (GenerateTrajectory(Sequencer, Section, nullptr, Error))
		{
			ShowNotification(
				LOCTEXT("TrajectoryGeneratedSuccess", "Trajectory generated successfully"),
				FText(),
				SNotificationItem::CS_Success);
		}
		else
		{
			ShowNotification(Error, FText(), SNotificationItem::CS_Fail);
		}
	}

	void FAnimGenOfflineEditorHelpers::ApplyPostGenerationViewSettings(ISequencer& Sequencer, const TRange<FFrameNumber>& PlayRange)
	{
		// Auto adjust the playback position, range, focus and zoom per the editor settings.
		const UAnimGenOfflineEditorSettings* Settings = GetDefault<UAnimGenOfflineEditorSettings>();
		if (!Settings)
		{
			return;
		}

		if (Settings->GetRewindAfterGenerate() && PlayRange.HasLowerBound())
		{
			Sequencer.SetGlobalTime(PlayRange.GetLowerBoundValue());
		}

		if (Settings->GetAutoAdjustPlayRange()
			&& PlayRange.HasLowerBound() && PlayRange.HasUpperBound()
			&& !PlayRange.IsEmpty() && !PlayRange.IsDegenerate())
		{
			const UMovieSceneSequence* Sequence = Sequencer.GetFocusedMovieSceneSequence();
			UMovieScene* MovieScene = Sequence ? Sequence->GetMovieScene() : nullptr;
			if (MovieScene)
			{
				MovieScene->SetPlaybackRange(PlayRange);
			}
		}

		if (Settings->GetAutoFocusSequencer())
		{
			SetFocusOnSequencerWindow(Sequencer);
		}

		if (Settings->GetAutoZoomSequencerPlayRange())
		{
			ZoomSequencerToPlayRange(Sequencer, true);
		}
	}

	void FAnimGenOfflineEditorHelpers::ShowGenerationSucceeded(ISequencer& Sequencer, UAnimGenOfflineGeneratorSection& Section)
	{
		ApplyPostGenerationViewSettings(Sequencer, Section.GetRange());

		// The toast fades out after the same user-configurable duration as the batch results report.
		const float TimeUntilExpire = GetDefault<UAnimGenOfflineEditorSettings>()->GetGenerationResultsNotificationDuration();
		ShowNotification(
			LOCTEXT("AnimGeneratedSuccess", "Animation generated successfully"),
			FText(),
			SNotificationItem::CS_Success,
			TimeUntilExpire);
	}

	void FAnimGenOfflineEditorHelpers::ShowGenerationFailed()
	{
		ShowNotification(
			LOCTEXT("AnimGeneratedFailed", "Animation generation failed!\nView the log for more details."),
			FText(),
			SNotificationItem::CS_Fail,
			0, // Don't time out.
			FSimpleDelegate::CreateLambda([]()
				{
					FMessageLog("AnimGenOffline").Open();
				}),
			LOCTEXT("ShowLogText", "Show Log"),
			true);
	}

	void FAnimGenOfflineEditorHelpers::ExportAnimationWithNotification(UAnimGenOfflineGeneratorSection& Section)
	{
		if (!Section.GetFrameData().IsValid())
		{
			UE_LOGFMT(LogAnimGenOffline, Warning,
				"Section has no animation data, so there is no animation sequence to export. Please generate the animation first.");
			return;
		}

		// The export has nowhere to write without an output asset, so ask for one instead of failing in the log.
		if (Section.GetOutputAssetPath().IsEmpty() && !PromptForExportOutputAsset(Section))
		{
			return;
		}

		if (!ExportAnimationSequence(Section))
		{
			int32 StartFrame = 0;
			int32 EndFrame = 0;
			const FString ActorName = FAnimGenOfflineHelpers::FindNameForBinding(Section.GetMovieScene(), Section.GetBindingGuid());
			FAnimGenOfflineHelpers::GetSectionDisplayStartAndEndFrame(Section.GetMovieScene(), Section, StartFrame, EndFrame);

			AnimGenOfflineLog(ELogVerbosity::Error,
				TEXT("Failed to export animation sequence for section on actor %s with frame range [%d - %d]. See log for more details."),
				*ActorName,
				StartFrame,
				EndFrame);

			ShowNotification(
				LOCTEXT("ExportFailed", "Exporting animation failed.\nSee the log for more details."),
				FText(),
				SNotificationItem::CS_Fail,
				0, // Don't time out.
				FSimpleDelegate::CreateLambda([]()
					{
						FMessageLog("AnimGenOffline").Open();
					}),
				LOCTEXT("ShowLogText", "Show Log"),
				true // Show dismiss button.
			);
		}
		else
		{
			const FString ExportPath = Section.GetExportOutputAssetPath().ToString();
			ShowNotification(
				LOCTEXT("ExportSuccess", "Exported animation successfully"),
				FText(),
				SNotificationItem::CS_Success,
				8.0f,
				FSimpleDelegate::CreateLambda([ExportPath]()
					{
						OpenAssetInEditor(ExportPath);
					}),
				LOCTEXT("OpenAnimText", "Open Animation Sequence"));
		}
	}

	void FAnimGenOfflineEditorHelpers::SetActiveVariation(ISequencer& Sequencer, UAnimGenOfflineGeneratorSection& Section, int32 VariationIndex)
	{
		// Re-selecting the active variation is only a no-op while the sequence actually holds it. An undo of
		// a switch, or a failed bake, leaves the two disagreeing, and that click is what resyncs them.
		const bool bAlreadyBaked = VariationIndex == Section.GetActiveVariationIndex()
			&& VariationIndex == Section.GetBakedVariationIndex();
		if (bAlreadyBaked || !Section.GetGeneratedVariations().IsValidIndex(VariationIndex) ||
			!Section.GetPoseGenerator())
		{
			return;
		}

		UAnimGenOfflinePoseGeneratorEditor* GeneratorEditor = FAnimGenOfflineModule::GetOrCreatePoseGeneratorEditor(Section.GetPoseGenerator());
		if (!GeneratorEditor)
		{
			return;
		}

		USkeletalMesh* GenerationMesh = GeneratorEditor->ResolveGenerationMesh(Sequencer);
		if (!GenerationMesh)
		{
			UE_LOGFMT(LogAnimGenOffline, Error,
				"FAnimGenOfflineEditorHelpers::SetActiveVariation() - Could not resolve the generation mesh, so the variation cannot be re-baked.");
			return;
		}

		// The switch modifies section data, which must not arm the EdMode's edit-driven auto-generate:
		// the variations already exist and regenerating would replace them.
		FAnimGenOfflineGenerationManager* Manager = FAnimGenOfflineModule::GetGenerationManager();
		if (Manager)
		{
			Manager->PushAutoGenerateSuppression();
		}
		ON_SCOPE_EXIT
			{
				if (Manager)
				{
					Manager->PopAutoGenerateSuppression();
				}
			};

		const FScopedTransaction Transaction(LOCTEXT("SwitchVariation_Transaction", "Switch Variation"));
		Section.Modify();

		const int32 PreviousVariationIndex = Section.GetActiveVariationIndex();
		if (!Section.SetActiveVariationIndex(VariationIndex))
		{
			return;
		}

		if (!GeneratorEditor->ApplyFrameDataToAnimSequence(Section, GenerationMesh, Sequencer))
		{
			UE_LOGFMT(LogAnimGenOffline, Error,
				"FAnimGenOfflineEditorHelpers::SetActiveVariation() - Failed to apply the variation's frame data to the anim sequence.");

			// Restore the mirror to match the animation that remains published after a failed bake.
			Section.SetActiveVariationIndex(PreviousVariationIndex);
			ShowNotification(
				LOCTEXT("SwitchVariationFailed", "Failed to switch variation!\nThe animation could not be re-baked.\nView the log for more details."),
				FText(),
				SNotificationItem::CS_Fail);
		}

		Sequencer.NotifyMovieSceneDataChanged(EMovieSceneDataChangeType::TrackValueChanged);
	}

	void FAnimGenOfflineEditorHelpers::ClearAnimationWithNotification(UAnimGenOfflineGeneratorSection& Section)
	{
		UAnimGenOfflineGeneratorSection* SectionPtr = &Section;
		ClearAnimationsWithNotification(MakeArrayView(&SectionPtr, 1));
	}

	void FAnimGenOfflineEditorHelpers::ClearAnimationsWithNotification(TConstArrayView<UAnimGenOfflineGeneratorSection*> Sections)
	{
		TArray<UAnimGenOfflineGeneratorSection*, TInlineAllocator<4>> ClearableSections;
		for (UAnimGenOfflineGeneratorSection* Section : Sections)
		{
			if (Section && Section->GetPoseGenerator() && Section->GetAnimSequence())
			{
				ClearableSections.Add(Section);
			}
		}
		if (ClearableSections.IsEmpty())
		{
			return;
		}

		{
			// Each clear pops its own suppression before the outer transaction below ends, whose destructor broadcasts
			// the edits to the EdMode, so hold one more across it or the cleared sections would auto-regenerate.
			FAnimGenOfflineGenerationManager* Manager = FAnimGenOfflineModule::GetGenerationManager();
			if (Manager)
			{
				Manager->PushAutoGenerateSuppression();
			}
			ON_SCOPE_EXIT
				{
					if (Manager)
					{
						Manager->PopAutoGenerateSuppression();
					}
				};

			const FScopedTransaction Transaction(ClearableSections.Num() > 1
				? LOCTEXT("ClearAnimations_Transaction", "Clear Generated Animations")
				: LOCTEXT("ClearAnimation_Transaction", "Clear Generated Animation"));
			for (UAnimGenOfflineGeneratorSection* Section : ClearableSections)
			{
				ClearAnimation(*Section);
			}
		}

		ShowNotification(
			ClearableSections.Num() > 1
				? FText::Format(LOCTEXT("ClearSuccessPlural", "{0} animations cleared successfully"), ClearableSections.Num())
				: LOCTEXT("ClearSuccess", "Animation cleared successfully"),
			FText(),
			SNotificationItem::CS_Success,
			5.0f);
	}
} // namespace UE::AnimGenOffline

#undef LOCTEXT_NAMESPACE
