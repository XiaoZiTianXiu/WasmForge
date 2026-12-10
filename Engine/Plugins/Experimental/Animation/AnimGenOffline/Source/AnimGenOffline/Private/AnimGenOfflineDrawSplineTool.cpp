// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AnimGenOfflineDrawSplineTool.h"
#include "AnimGenOfflineMovementSource.h"

#include "AnimGenOfflineEditorHelpers.h"
#include "AnimGenOfflineControlRigAuthoring.h"
#include "AnimGenOfflineActorTransformSources.h"
#include "AnimGenOfflineFrameData.h"
#include "AnimGenOfflineEditorSettings.h"
#include "AnimGenOfflineGeneratorSection.h"
#include "AnimGenOfflinePoseGenerator.h"
#include "AnimGenOfflineSplineActor.h"
#include "Channels/MovieSceneAudioTriggerChannel.h"
#include "Channels/MovieSceneChannel.h"
#include "Channels/MovieSceneChannelProxy.h"
#include "Channels/MovieSceneDoubleChannel.h"
#include "CineSplineComponent.h"
#include "Components/SceneComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Components/SplineComponent.h"
#include "Application/SlateApplicationBase.h"
#include "Editor.h"
#include "EditorModeManager.h"
#include "EditorModes.h"
#include "Engine/World.h"
#include "Framework/MultiBox/MultiBoxBuilder.h"
#include "InteractiveToolManager.h"
#include "ISequencer.h"
#include "Misc/MessageDialog.h"
#include "Misc/ScopeExit.h"
#include "ModelingToolsEditorMode.h"
#include "MovieScene.h"
#include "MovieSceneBinding.h"
#include "MovieSceneFolder.h"
#include "MovieSceneSequence.h"
#include "ScopedTransaction.h"
#include "Sequencer/MovieSceneControlRigParameterTrack.h"
#include "Sections/MovieScene3DAttachSection.h"
#include "Sections/MovieScene3DTransformSection.h"
#include "Sections/MovieSceneFloatSection.h"
#include "Styling/AppStyle.h"
#include "Subsystems/AssetEditorSubsystem.h"
#include "TimerManager.h"
#include "Tools/EdModeInteractiveToolsContext.h"
#include "Tracks/MovieScene3DAttachTrack.h"
#include "Tracks/MovieScene3DConstraintTrack.h"
#include "Tracks/MovieScene3DTransformTrack.h"
#include "Tracks/MovieSceneFloatTrack.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(AnimGenOfflineDrawSplineTool)

#define LOCTEXT_NAMESPACE "AnimGenOfflineDrawSplineTool"

namespace UE::AnimGenOffline
{
	namespace
	{
		const FString DrawSplineToolIdentifier = TEXT("AnimGenOfflineDrawSpline");

		FTimerHandle RestoreEditorModeHandle;

		void RequestEditorModeRestore(FName PreviousMode, TWeakObjectPtr<UInteractiveToolManager> PreviousToolManager)
		{
			if (!GEditor || PreviousMode.IsNone() || PreviousMode == UModelingToolsEditorMode::EM_ModelingToolsEditorModeId)
			{
				return;
			}
			RestoreEditorModeHandle = GEditor->GetTimerManager()->SetTimerForNextTick([PreviousMode, PreviousToolManager]()
			{
				if (!GEditor || !PreviousToolManager.IsValid())
				{
					return;
				}
				FEditorModeTools& ModeTools = GLevelEditorModeTools();
				UEdMode* ModelingMode = ModeTools.GetActiveScriptableMode(UModelingToolsEditorMode::EM_ModelingToolsEditorModeId);
				if (ModelingMode && ModelingMode->GetToolManager() == PreviousToolManager.Get() &&
					!PreviousToolManager->HasAnyActiveTool())
				{
					ModeTools.ActivateMode(PreviousMode);
				}
			});
		}

		bool IsLocalSplineBinding(ISequencer& Sequencer, const FMovieSceneObjectBindingID& BindingID)
		{
			if (!BindingID.IsValid() ||
				BindingID.ResolveSequenceID(Sequencer.GetFocusedTemplateID(), Sequencer) != Sequencer.GetFocusedTemplateID())
			{
				return false;
			}

			for (const TWeakObjectPtr<UObject>& Object : Sequencer.FindBoundObjects(BindingID.GetGuid(), Sequencer.GetFocusedTemplateID()))
			{
				const AActor* Actor = Cast<AActor>(Object.Get());
				if (Actor && Actor->FindComponentByClass<USplineComponent>())
				{
					return true;
				}
			}

			UMovieSceneSequence* FocusedSequence = Sequencer.GetFocusedMovieSceneSequence();
			UMovieScene* FocusedMovieScene = FocusedSequence ? FocusedSequence->GetMovieScene() : nullptr;
			if (!FocusedMovieScene)
			{
				return false;
			}
			const FMovieSceneSpawnable* Spawnable = FocusedMovieScene->FindSpawnable(BindingID.GetGuid());
			const AActor* Template = Spawnable ? Cast<AActor>(Spawnable->GetObjectTemplate()) : nullptr;
			return Template && Template->FindComponentByClass<USplineComponent>();
		}

		bool IsSplineReferenced(const UMovieScene& MovieScene, const FGuid& SplineBinding)
		{
			for (const FMovieSceneBinding& Binding : MovieScene.GetBindings())
			{
				for (const UMovieSceneTrack* Track : Binding.GetTracks())
				{
					if (!Track->IsA<UMovieScene3DConstraintTrack>())
					{
						continue;
					}
					for (const UMovieSceneSection* Section : Track->GetAllSections())
					{
						const UMovieScene3DConstraintSection* Constraint = Cast<UMovieScene3DConstraintSection>(Section);
						if (Constraint && Constraint->GetConstraintBindingID().GetGuid() == SplineBinding)
						{
							return true;
						}
					}
				}
			}
			return false;
		}

		void VisitControlRigKeys(UMovieScene& MovieScene, const UAnimGenOfflineGeneratorSection& Section, const TRange<FFrameNumber>& Range,
			TFunctionRef<void(UMovieSceneSection&, FMovieSceneChannel&, TConstArrayView<FKeyHandle>)> Visitor)
		{
			const FMovieSceneBinding* Binding = MovieScene.FindBinding(Section.GetBindingGuid());
			if (!Binding)
			{
				return;
			}
			TArray<FKeyHandle> Handles;
			TArray<FFrameNumber> KeyTimes;
			for (UMovieSceneTrack* Track : Binding->GetTracks())
			{
				if (!Track->IsA<UMovieSceneControlRigParameterTrack>())
				{
					continue;
				}
				for (UMovieSceneSection* RigSection : Track->GetAllSections())
				{
					if (!RigSection->GetRange().Overlaps(Range))
					{
						continue;
					}
					for (const FMovieSceneChannelEntry& Entry : RigSection->GetChannelProxy().GetAllEntries())
					{
						for (FMovieSceneChannel* Channel : Entry.GetChannels())
						{
							Handles.Reset();
							KeyTimes.Reset();
							Channel->GetKeys(Range, &KeyTimes, &Handles);
							for (int32 KeyIndex = KeyTimes.Num() - 1; KeyIndex >= 0; --KeyIndex)
							{
								if (!Range.Contains(KeyTimes[KeyIndex]))
								{
									Handles.RemoveAtSwap(KeyIndex, EAllowShrinking::No);
								}
							}
							if (!Handles.IsEmpty())
							{
								Visitor(*RigSection, *Channel, Handles);
							}
						}
					}
				}
			}
		}

		bool HasPoseOrControlRigKeys(UMovieScene& MovieScene, const UAnimGenOfflineGeneratorSection& Section)
		{
			if (UAnimGenOfflinePoseGenerator* Generator = Section.GetPoseGenerator())
			{
				TArray<FAnimGenOfflinePoseTargetChannel> TargetChannels;
				Generator->GetPoseTargetChannels(TargetChannels);
				for (const FAnimGenOfflinePoseTargetChannel& TargetChannel : TargetChannels)
				{
					if (TargetChannel.Channel && TargetChannel.Channel->GetNumKeys() > 0)
					{
						return true;
					}
				}
			}
			bool bHasKeys = false;
			VisitControlRigKeys(MovieScene, Section, Section.GetRange(),
				[&bHasKeys](UMovieSceneSection& RigSection, FMovieSceneChannel& Channel, TConstArrayView<FKeyHandle> Handles)
				{
					bHasKeys = true;
				});
			return bHasKeys;
		}

		void ResetSplineRelativeTransform(UMovieScene& MovieScene, const FGuid& CharacterBinding, const TRange<FFrameNumber>& Range)
		{
			UMovieScene3DTransformTrack* TransformTrack = MovieScene.FindTrack<UMovieScene3DTransformTrack>(CharacterBinding);
			if (!TransformTrack)
			{
				TransformTrack = MovieScene.AddTrack<UMovieScene3DTransformTrack>(CharacterBinding);
			}
			TransformTrack->Modify();
			TArray<UMovieSceneSection*> TransformSections = TransformTrack->GetAllSections();
			if (!TransformSections.ContainsByPredicate([Range](const UMovieSceneSection* TransformSection)
			{
				return TransformSection->GetRange().Overlaps(Range);
			}))
			{
				UMovieScene3DTransformSection* TransformSection = CastChecked<UMovieScene3DTransformSection>(TransformTrack->CreateNewSection());
				TransformSection->SetMask(EMovieSceneTransformChannel::Translation | EMovieSceneTransformChannel::Rotation);
				TransformSection->SetCompletionMode(EMovieSceneCompletionMode::RestoreState);
				TransformSection->SetRange(Range);
				TransformTrack->UMovieSceneTrack::AddSection(*TransformSection);
				TransformSections.Add(TransformSection);
			}
			constexpr double ChannelDefaults[] = {0.0, 0.0, 0.0, 0.0, 0.0, -90.0};
			for (UMovieSceneSection* TrackSection : TransformSections)
			{
				UMovieScene3DTransformSection* TransformSection = Cast<UMovieScene3DTransformSection>(TrackSection);
				if (!TransformSection || !TransformSection->GetRange().Overlaps(Range))
				{
					continue;
				}
				const TRange<FFrameNumber> OriginalRange = TransformSection->GetRange();
				for (const TRange<FFrameNumber>& RemainingRange : TRange<FFrameNumber>::Difference(OriginalRange, Range))
				{
					UMovieScene3DTransformSection* Copy = DuplicateObject<UMovieScene3DTransformSection>(TransformSection, TransformTrack);
					Copy->SetRange(RemainingRange);
					TransformTrack->UMovieSceneTrack::AddSection(*Copy);
				}
				TransformSection->Modify();
				TransformSection->SetRange(TRange<FFrameNumber>::Intersection(OriginalRange, Range));
				const TArrayView<FMovieSceneDoubleChannel*> Channels = TransformSection->GetChannelProxy().GetChannels<FMovieSceneDoubleChannel>();
				if (Channels.Num() < UE_ARRAY_COUNT(ChannelDefaults))
				{
					continue;
				}
				for (int32 ChannelIndex = 0; ChannelIndex < UE_ARRAY_COUNT(ChannelDefaults); ++ChannelIndex)
				{
					Channels[ChannelIndex]->Reset();
					Channels[ChannelIndex]->SetDefault(ChannelDefaults[ChannelIndex]);
				}
				TransformSection->SetMask(TransformSection->GetMask().GetChannels() |
					EMovieSceneTransformChannel::Translation | EMovieSceneTransformChannel::Rotation);
			}
		}

		bool AttachDrawnSpline(ISequencer& Sequencer, UAnimGenOfflineGeneratorSection& Section,
			AAnimGenOfflineSplineActor& SplineActor, bool bRemoveTargetKeys, FText& OutError)
		{
			UMovieSceneSequence* Sequence = Sequencer.GetFocusedMovieSceneSequence();
			UMovieScene* MovieScene = Sequence ? Sequence->GetMovieScene() : nullptr;
			if (!MovieScene)
			{
				OutError = LOCTEXT("NoFocusedMovieScene", "Sequencer has no focused sequence to add the spline to. The drawn spline was kept in the level.");
				return false;
			}
			const FGuid CharacterBinding = Section.GetBindingGuid();
			const TRange<FFrameNumber> Range = Section.GetRange();
			UMovieScene3DAttachTrack* AttachTrack = MovieScene->FindTrack<UMovieScene3DAttachTrack>(CharacterBinding);
			if (AttachTrack)
			{
				for (UMovieSceneSection* TrackSection : AttachTrack->GetAllSections())
				{
					const UMovieScene3DAttachSection* Candidate = Cast<UMovieScene3DAttachSection>(TrackSection);
					if (Candidate && Candidate->GetRange().Overlaps(Range) &&
						!IsLocalSplineBinding(Sequencer, Candidate->GetConstraintBindingID()))
					{
						OutError = LOCTEXT("UnrelatedAttachment", "This range overlaps an attachment to another object. Adjust that attachment before replacing the spline. The drawn spline was kept in the level.");
						return false;
					}
				}
			}
			const FScopedControlRigPoseSource PoseSource(Sequencer, CharacterBinding, EControlRigPoseSource::Current);
			Sequence->Modify();
			MovieScene->Modify();
			Section.Modify();

			for (const TWeakObjectPtr<UObject>& Object : Sequencer.FindBoundObjects(CharacterBinding, Sequencer.GetFocusedTemplateID()))
			{
				AActor* Character = Cast<AActor>(Object.Get());
				USceneComponent* RootComponent = Character ? Character->GetRootComponent() : nullptr;
				if (RootComponent)
				{
					Character->SetFlags(RF_Transactional);
					Character->Modify();
					RootComponent->SetFlags(RF_Transactional);
					RootComponent->Modify();
					if (USceneComponent* Parent = RootComponent->GetAttachParent())
					{
						if (AActor* ParentActor = Parent->GetOwner())
						{
							ParentActor->SetFlags(RF_Transactional);
							ParentActor->Modify();
						}
						Parent->SetFlags(RF_Transactional);
						Parent->Modify();
					}
				}
			}

			const FGuid SplineBinding = Sequencer.MakeNewSpawnable(SplineActor);
			if (!SplineBinding.IsValid())
			{
				OutError = LOCTEXT("CannotCreateSplineBinding", "Could not add the spline to Sequencer. The drawn spline was kept in the level.");
				return false;
			}
			if (UMovieSceneFolder* Folder = FAnimGenOfflineEditorHelpers::FindFolderForGuid(MovieScene, CharacterBinding))
			{
				Folder->Modify();
				Folder->AddChildObjectBinding(SplineBinding);
			}

			if (!AttachTrack)
			{
				AttachTrack = MovieScene->AddTrack<UMovieScene3DAttachTrack>(CharacterBinding);
			}
			AttachTrack->Modify();

			UMovieScene3DAttachSection* AttachSection = nullptr;
			TArray<FGuid, TInlineAllocator<4>> OldSplineBindings;
			const TArray<UMovieSceneSection*> AttachSections = AttachTrack->GetAllSections();
			for (UMovieSceneSection* TrackSection : AttachSections)
			{
				UMovieScene3DAttachSection* Candidate = Cast<UMovieScene3DAttachSection>(TrackSection);
				if (!Candidate || !Candidate->GetRange().Overlaps(Range))
				{
					continue;
				}
				OldSplineBindings.AddUnique(Candidate->GetConstraintBindingID().GetGuid());
				for (const TRange<FFrameNumber>& RemainingRange : TRange<FFrameNumber>::Difference(Candidate->GetRange(), Range))
				{
					UMovieScene3DAttachSection* Copy = DuplicateObject<UMovieScene3DAttachSection>(Candidate, AttachTrack);
					Copy->SetRange(RemainingRange);
					AttachTrack->UMovieSceneTrack::AddSection(*Copy);
				}
				if (!AttachSection)
				{
					AttachSection = Candidate;
				}
				else
				{
					AttachTrack->UMovieSceneTrack::RemoveSection(*Candidate);
				}
			}

			if (!AttachSection)
			{
				AttachSection = CastChecked<UMovieScene3DAttachSection>(AttachTrack->CreateNewSection());
				AttachTrack->UMovieSceneTrack::AddSection(*AttachSection);
			}
			AttachSection->Modify();
			AttachSection->SetConstraintBindingID(FMovieSceneObjectBindingID(SplineBinding));
			AttachSection->AttachSocketName = NAME_None;
			AttachSection->AttachComponentName = NAME_None;
			AttachSection->AttachmentLocationRule = EAttachmentRule::SnapToTarget;
			AttachSection->AttachmentRotationRule = EAttachmentRule::KeepRelative;
			AttachSection->SetRange(Range);
			AttachSection->SetCompletionMode(EMovieSceneCompletionMode::RestoreState);

			UMovieSceneFloatTrack* PositionTrack = MovieScene->AddTrack<UMovieSceneFloatTrack>(SplineBinding);
			PositionTrack->SetPropertyNameAndPath(FName("CurrentPositionOnRail"), TEXT("CurrentPositionOnRail"));
			UMovieSceneFloatSection* PositionSection = CastChecked<UMovieSceneFloatSection>(PositionTrack->CreateNewSection());
			PositionSection->SetRange(Range);
			const FFrameNumber StartFrame = Section.GetInclusiveStartFrame();
			const FFrameNumber LastDisplayFrame = FFrameRate::TransformTime(Section.GetExclusiveEndFrame(),
				MovieScene->GetTickResolution(), MovieScene->GetDisplayRate()).CeilToFrame() - 1;
			const FFrameNumber EndFrame = FFrameRate::TransformTime(LastDisplayFrame,
				MovieScene->GetDisplayRate(), MovieScene->GetTickResolution()).RoundToFrame();
			PositionSection->GetChannel().AddLinearKey(StartFrame, 0.0f);
			if (EndFrame > StartFrame)
			{
				PositionSection->GetChannel().AddLinearKey(EndFrame, 1.0f);
			}
			PositionTrack->UMovieSceneTrack::AddSection(*PositionSection);

			ClearTargetKeysForNewPath(*MovieScene, Section, bRemoveTargetKeys, Section.GetRange());
			if (UAnimGenOfflinePoseGenerator* Generator = Section.GetPoseGenerator())
			{
				Generator->SetMovementSource(EAnimGenOfflineMovementSource::Sequencer);
			}
			Section.GetFrameData().SetTrajectoryDrivesActor(false);
			ResetSplineRelativeTransform(*MovieScene, CharacterBinding, Range);
			RebuildGeneratedActorTransforms(Section, nullptr, false, &Sequencer);
			Section.SetNeedsRegenerate(true);

			Sequencer.NotifyMovieSceneDataChanged(EMovieSceneDataChangeType::RefreshAllImmediately);
			Sequencer.ForceEvaluate();

			for (const FGuid& OldSplineBinding : OldSplineBindings)
			{
				if (!IsSplineReferenced(*MovieScene, OldSplineBinding))
				{
					FAnimGenOfflineEditorHelpers::DeleteBindingAndActor(Sequencer, *MovieScene, OldSplineBinding);
					Sequence->UnbindPossessableObjects(OldSplineBinding);
				}
			}
			Sequencer.NotifyMovieSceneDataChanged(EMovieSceneDataChangeType::RefreshAllImmediately);
			Sequencer.ForceEvaluate();
			return true;
		}
	}

	FAnimGenOfflineClearedTargetKeys ClearTargetKeysForNewPath(UMovieScene& MovieScene, UAnimGenOfflineGeneratorSection& Section,
		bool bRemovePoseTargets, const TRange<FFrameNumber>& ControlRigKeyRange)
	{
		FAnimGenOfflineClearedTargetKeys ClearedKeys;
		if (UAnimGenOfflinePoseGenerator* Generator = Section.GetPoseGenerator())
		{
			Generator->Modify();
			if (FMovieSceneAudioTriggerChannel* TargetTransforms = Generator->GetTargetTransformChannel())
			{
				ClearedKeys.NumTargetTransformKeys = TargetTransforms->GetNumKeys();
				TargetTransforms->Reset();
			}
			if (bRemovePoseTargets)
			{
				TArray<FAnimGenOfflinePoseTargetChannel> TargetChannels;
				Generator->GetPoseTargetChannels(TargetChannels);
				for (const FAnimGenOfflinePoseTargetChannel& TargetChannel : TargetChannels)
				{
					if (TargetChannel.Channel)
					{
						ClearedKeys.NumPoseTargetKeys += TargetChannel.Channel->GetNumKeys();
						TargetChannel.Channel->Reset();
					}
				}
			}
		}
		if (bRemovePoseTargets)
		{
			VisitControlRigKeys(MovieScene, Section, ControlRigKeyRange,
				[&ClearedKeys](UMovieSceneSection& RigSection, FMovieSceneChannel& Channel, TConstArrayView<FKeyHandle> Handles)
				{
					RigSection.Modify();
					ClearedKeys.NumControlRigKeys += Handles.Num();
					Channel.DeleteKeys(Handles);
					RigSection.MarkAsChanged();
				});
			Section.ClearTargetPoseData();
		}
		else
		{
			Section.ClearTargetTransformKeyframes();
		}
		return ClearedKeys;
	}

	bool CanDrawSpline(ISequencer& Sequencer, const UAnimGenOfflineGeneratorSection& Section)
	{
		const UMovieSceneSequence* Sequence = Sequencer.GetFocusedMovieSceneSequence();
		const UMovieScene* MovieScene = Sequence ? Sequence->GetMovieScene() : nullptr;
		if (!GEditor || !Sequencer.IsAllowedToChange() || !MovieScene || MovieScene != Section.GetMovieScene() ||
			!Sequence->AllowsSpawnableObjects() || !Section.HasStartFrame() || !Section.HasEndFrame() || Section.GetRange().IsEmpty())
		{
			return false;
		}
		const FMovieSceneBinding* Binding = MovieScene->FindBinding(Section.GetBindingGuid());
		const UMovieSceneTrack* Track = Section.GetTypedOuter<UMovieSceneTrack>();
		return Binding && Track && Binding->GetTracks().Contains(Track) && Track->HasSection(Section) &&
			FAnimGenOfflineEditorHelpers::FindSkeletalMeshComponent(&Section, Sequencer);
	}

	bool StartDrawSpline(TSharedRef<ISequencer> Sequencer, UAnimGenOfflineGeneratorSection& Section)
	{
		if (!CanDrawSpline(*Sequencer, Section))
		{
			return false;
		}
		FEditorModeTools& ModeTools = GLevelEditorModeTools();
		UModeManagerInteractiveToolsContext* EditorToolsContext = ModeTools.GetInteractiveToolsContext();
		if (!EditorToolsContext)
		{
			FAnimGenOfflineEditorHelpers::ShowNotification(LOCTEXT("DrawSplineModeUnavailable", "Could not activate Modeling mode."), FText::GetEmpty());
			return false;
		}
		if (EditorToolsContext->HasActiveTool())
		{
			if (EditorToolsContext->ActiveToolHasAccept() || !EditorToolsContext->ToolManager)
			{
				FAnimGenOfflineEditorHelpers::ShowNotification(LOCTEXT("DrawSplineToolBusy", "Finish or cancel the active tool before drawing a spline."), FText::GetEmpty());
				return false;
			}
			EditorToolsContext->ToolManager->DeactivateTool(EToolSide::Left, EToolShutdownType::Completed);
		}
		GEditor->GetTimerManager()->ClearTimer(RestoreEditorModeHandle);
		FName PreviousMode = FBuiltinEditorModes::EM_Default;
		if (const UAssetEditorSubsystem* AssetEditorSubsystem = GEditor->GetEditorSubsystem<UAssetEditorSubsystem>())
		{
			for (const FEditorModeInfo& ModeInfo : AssetEditorSubsystem->GetEditorModeInfoOrderedByPriority())
			{
				if (ModeInfo.IsVisible() && ModeTools.IsModeActive(ModeInfo.ID))
				{
					PreviousMode = ModeInfo.ID;
					break;
				}
			}
		}
		ModeTools.ActivateMode(UModelingToolsEditorMode::EM_ModelingToolsEditorModeId);
		UEdMode* ModelingMode = ModeTools.GetActiveScriptableMode(UModelingToolsEditorMode::EM_ModelingToolsEditorModeId);
		UInteractiveToolManager* ToolManager = ModelingMode ? ModelingMode->GetToolManager() : nullptr;
		if (!ModelingMode || !ToolManager)
		{
			FAnimGenOfflineEditorHelpers::ShowNotification(LOCTEXT("DrawSplineModeUnavailable", "Could not activate Modeling mode."), FText::GetEmpty());
			return false;
		}
		if (ToolManager->HasAnyActiveTool())
		{
			FAnimGenOfflineEditorHelpers::ShowNotification(LOCTEXT("DrawSplineModelingToolBusy", "Finish or cancel the active Modeling tool before drawing a spline."), FText::GetEmpty());
			return false;
		}

		ToolManager->UnregisterToolType(DrawSplineToolIdentifier);
		UAnimGenOfflineDrawSplineToolBuilder* Builder = NewObject<UAnimGenOfflineDrawSplineToolBuilder>(ToolManager);
		Builder->Sequencer = Sequencer;
		Builder->Section = &Section;
		Builder->PreviousMode = PreviousMode;
		ToolManager->RegisterToolType(DrawSplineToolIdentifier, Builder);
		UEditorInteractiveToolsContext* ModelingToolsContext = ModelingMode->GetInteractiveToolsContext();
		if (!ModelingToolsContext)
		{
			FAnimGenOfflineEditorHelpers::ShowNotification(LOCTEXT("DrawSplineModeUnavailable", "Could not activate Modeling mode."), FText::GetEmpty());
			return false;
		}
		ModelingToolsContext->StartTool(DrawSplineToolIdentifier);
		return true;
	}

	void AddDrawSplineMenuEntry(FMenuBuilder& MenuBuilder, TWeakPtr<ISequencer> Sequencer,
		TWeakObjectPtr<UAnimGenOfflineGeneratorSection> Section)
	{
		MenuBuilder.AddMenuEntry(
			LOCTEXT("DrawSpline", "Draw Spline"),
			LOCTEXT("DrawSplineTooltip", "Draw a spline trajectory for this Generated Animation section."),
			FSlateIcon(FAppStyle::GetAppStyleSetName(), "GenericCurveEditor.Curves"),
			FUIAction(
				FExecuteAction::CreateLambda([Sequencer, Section]()
				{
					const TSharedPtr<ISequencer> PinnedSequencer = Sequencer.Pin();
					if (PinnedSequencer && Section.IsValid())
					{
						StartDrawSpline(PinnedSequencer.ToSharedRef(), *Section.Get());
					}
				}),
				FCanExecuteAction::CreateLambda([Sequencer, Section]()
				{
					const TSharedPtr<ISequencer> PinnedSequencer = Sequencer.Pin();
					return PinnedSequencer && Section.IsValid() && CanDrawSpline(*PinnedSequencer, *Section.Get());
				})));
	}
}

UAnimGenOfflineDrawSplineTool::UAnimGenOfflineDrawSplineTool()
{
	ConfirmTargetKeyRemoval = []()
	{
		return FMessageDialog::Open(EAppMsgType::YesNo, EAppReturnType::No,
			LOCTEXT("RemoveTargetKeysMessage", "Remove all full body, hips, hand, and foot pose target keys for this section, along with Control Rig keys in this section's range?"),
			LOCTEXT("RemoveTargetKeysTitle", "Remove Pose and Control Rig Keys")) == EAppReturnType::Yes;
	};
}

UDrawSplineToolProperties* UAnimGenOfflineDrawSplineTool::GetSplineSettings() const
{
	for (UObject* PropertySet : GetToolProperties())
	{
		if (UDrawSplineToolProperties* SplineSettings = Cast<UDrawSplineToolProperties>(PropertySet))
		{
			return SplineSettings;
		}
	}
	return nullptr;
}

void UAnimGenOfflineDrawSplineTool::Setup()
{
	SetSelectedActor(nullptr);
	Super::Setup();
	if (UDrawSplineToolProperties* SplineSettings = GetSplineSettings())
	{
		SplineSettings->OutputMode = EDrawSplineOutputMode::EmptyActor;
		SplineSettings->DrawMode = EDrawSplineDrawMode::FreeDraw;
		SplineSettings->MinPointSpacing = 50.0;
		SplineSettings->CheckAndUpdateWatched();
	}
	GetToolManager()->DisplayMessage(
		LOCTEXT("DrawTrajectoryInstructions", "Draw the character's trajectory. Accept replaces its spline and clears this section's target transform keys."),
		EToolMessageLevel::UserNotification);
}

void UAnimGenOfflineDrawSplineTool::OnPropertyModified(UObject* PropertySet, FProperty* Property)
{
	if (UDrawSplineToolProperties* SplineSettings = Cast<UDrawSplineToolProperties>(PropertySet))
	{
		SplineSettings->OutputMode = EDrawSplineOutputMode::EmptyActor;
	}
	Super::OnPropertyModified(PropertySet, Property);
}

bool UAnimGenOfflineDrawSplineTool::CanAccept() const
{
	const TSharedPtr<ISequencer> PinnedSequencer = Sequencer.Pin();
	return PinnedSequencer && Section.IsValid() && Sequence.IsValid() &&
		PinnedSequencer->GetFocusedMovieSceneSequence() == Sequence.Get() &&
		UE::AnimGenOffline::CanDrawSpline(*PinnedSequencer, *Section.Get()) && Super::CanAccept();
}

void UAnimGenOfflineDrawSplineTool::Shutdown(EToolShutdownType ShutdownType)
{
	ON_SCOPE_EXIT
	{
		UE::AnimGenOffline::RequestEditorModeRestore(PreviousMode, GetToolManager());
		if (FSlateApplicationBase::IsInitialized())
		{
			FSlateApplicationBase::Get().InvalidateAllWidgets(false);
		}
	};
	UDrawSplineToolProperties* SplineSettings = GetSplineSettings();
	if (ShutdownType != EToolShutdownType::Accept || !SplineSettings || !CanAccept())
	{
		Super::Shutdown(EToolShutdownType::Cancel);
		return;
	}

	const bool bRemoveTargetKeys = UE::AnimGenOffline::HasPoseOrControlRigKeys(*Section->GetMovieScene(), *Section.Get()) && ConfirmTargetKeyRemoval();
	if (!CanAccept())
	{
		Super::Shutdown(EToolShutdownType::Cancel);
		return;
	}

	const TSharedPtr<ISequencer> PinnedSequencer = Sequencer.Pin();
	UWorld* World = GetTargetWorld();
	if (!World)
	{
		Super::Shutdown(EToolShutdownType::Cancel);
		return;
	}

	const FScopedTransaction Transaction(LOCTEXT("DrawSplineTransaction", "Draw Spline"));
	FActorSpawnParameters SpawnParameters;
	SpawnParameters.ObjectFlags &= ~RF_Transactional;
	AAnimGenOfflineSplineActor* SplineActor = World->SpawnActor<AAnimGenOfflineSplineActor>(
		AAnimGenOfflineSplineActor::StaticClass(), FTransform::Identity, SpawnParameters);
	if (!SplineActor)
	{
		Super::Shutdown(EToolShutdownType::Cancel);
		return;
	}
	USceneComponent* SplineRootComponent = SplineActor->GetRootComponent();
	UCineSplineComponent* SplineComponent = SplineActor->GetSplineComponent();
	if (!SplineRootComponent || !SplineComponent)
	{
		World->DestroyActor(SplineActor);
		Super::Shutdown(EToolShutdownType::Cancel);
		return;
	}
	SplineActor->SetActorLabel(TEXT("AnimGenOffline Spline"));
	SplineActor->Tags.AddUnique(FName("AnimGenOffline_SplineActor"));
	SplineRootComponent->SetMobility(EComponentMobility::Movable);
	SplineActor->bUseAbsolutePosition = false;
	SplineActor->bUsePointRotation = false;
	SplineActor->bLockOrientationToRail = true;
	SplineActor->bDisplaySpeedHeatmap = false;
	SplineActor->DriveMode = ECineCameraRigRailDriveMode::Manual;
	SplineComponent->SetUnselectedSplineSegmentColor(
		GetDefault<UAnimGenOfflineEditorSettings>()->GetDefaultSplineColor());

	// The modeling tool owns its preview. Copy its accepted output into a scratch actor
	// so the sequence can store the completed spline as a spawnable template.
	SplineSettings->OutputMode = EDrawSplineOutputMode::ExistingActor;
	SplineSettings->TargetActor = SplineActor;
	SplineSettings->ExistingSplineIndexToReplace = 0;
	Super::Shutdown(EToolShutdownType::Accept);
	SplineSettings->OutputMode = EDrawSplineOutputMode::EmptyActor;
	SplineSettings->TargetActor.Reset();
	SplineSettings->SaveProperties(this);

	FText Error;
	if (!UE::AnimGenOffline::AttachDrawnSpline(*PinnedSequencer, *Section.Get(), *SplineActor, bRemoveTargetKeys, Error))
	{
		SplineActor->SetFlags(RF_Transactional);
		World->MarkPackageDirty();
		UE::AnimGenOffline::FAnimGenOfflineEditorHelpers::ShowNotification(LOCTEXT("AttachSplineFailed", "Could not attach the drawn spline"), Error);
		return;
	}
	if (SplineActor->IsSelected())
	{
		GEditor->SelectActor(SplineActor, false, true);
	}
	World->DestroyActor(SplineActor);
}

USingleSelectionMeshEditingTool* UAnimGenOfflineDrawSplineToolBuilder::CreateNewTool(const FToolBuilderState& SceneState) const
{
	UAnimGenOfflineDrawSplineTool* Tool = NewObject<UAnimGenOfflineDrawSplineTool>(SceneState.ToolManager);
	Tool->Sequencer = Sequencer;
	Tool->Section = Section;
	Tool->PreviousMode = PreviousMode;
	if (const TSharedPtr<ISequencer> PinnedSequencer = Sequencer.Pin())
	{
		Tool->Sequence = PinnedSequencer->GetFocusedMovieSceneSequence();
	}
	return Tool;
}

#undef LOCTEXT_NAMESPACE
