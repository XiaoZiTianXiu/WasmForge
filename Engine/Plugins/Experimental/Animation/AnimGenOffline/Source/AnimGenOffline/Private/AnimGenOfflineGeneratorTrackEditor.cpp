// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AnimGenOfflineGeneratorTrackEditor.h"
#include "AnimGenOfflineMovementSource.h"
#include "AnimGenOfflineActorTransformSources.h"
#include "UObject/Class.h"
#include "AnimGenOfflineCommands.h"
#include "AnimGenOfflineGeneratorSection.h"
#include "AnimGenOfflinePoseGenerator.h"
#include "AnimGenOfflineTargetPoseData.h"
#include "AnimGenOfflineTargetPoseSampling.h"
#include "IKeyArea.h"
#include "SAnimGenOfflineKeyNavigationButtons.h"
#include "AnimGenOfflinePoseGeneratorEditor.h"
#include "AnimGenOfflineTrajectoryGenerator.h"
#include "AnimGenOfflineGeneratorTrack.h"
#include "AnimGenOfflineGeneratorSectionDetails.h"
#include "AnimGenOfflineEditorHelpers.h"
#include "AnimGenOfflineEditorSettings.h"
#include "AnimGenOfflineDrawSplineTool.h"
#include "AnimGenOfflineControlRigAuthoring.h"
#include "Sequencer/MovieSceneControlRigParameterTrack.h"
#include "MVVM/ViewModels/OutlinerColumns/OutlinerColumnTypes.h"
#include "MVVM/ViewModels/ObjectBindingModel.h"
#include "MVVM/ViewModels/ChannelModel.h"
#include "MVVM/Views/SOutlinerItemViewBase.h"
#include "MVVM/Views/ViewUtilities.h"
#include "Channels/MovieSceneChannelHandle.h"
#include "Widgets/Input/SCheckBox.h"
#include "Widgets/Input/SButton.h"
#include "AnimGenOfflineModule.h"
#include "AnimGenOfflineLog.h"
#include "CoreGlobals.h"
#include "Framework/Commands/UICommandList.h"
#include "HAL/PlatformTime.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/SkeletalMesh.h"
#include "Containers/StringConv.h"
#include "Misc/Char.h"
#include "Misc/MessageDialog.h"
#include "Framework/MultiBox/MultiBoxBuilder.h"
#include "MVVM/ViewModels/ViewDensity.h"
#include "Rendering/DrawElements.h"
#include "Rendering/SlateLayoutTransform.h"
#include "SequencerSectionPainter.h"
#include "TimeToPixel.h"
#include "Styling/AppStyle.h"
#include "Styling/StyleColors.h"
#include "IDetailsView.h"
#include "MovieSceneToolHelpers.h"
#include "MovieScene.h"
#include "MovieSceneBinding.h"
#include "MovieSceneTrack.h"
#include "MovieSceneSequence.h"
#include "ScopedTransaction.h"
#include "UObject/Package.h"
#include "Widgets/Images/SImage.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/SBoxPanel.h"

#define LOCTEXT_NAMESPACE "AnimGenOfflineTrackEditor"

namespace UE::AnimGenOffline
{
	namespace
	{
		class FAnimGenOfflineCharacterEditingState : public TSharedFromThis<FAnimGenOfflineCharacterEditingState>
		{
		public:
			FAnimGenOfflineCharacterEditingState(TWeakPtr<ISequencer> InSequencer, const FGuid& InBinding)
				: WeakSequencer(InSequencer), Binding(InBinding)
			{
			}

			~FAnimGenOfflineCharacterEditingState()
			{
				if (const TSharedPtr<ISequencer> Sequencer = WeakSequencer.Pin())
				{
					Sequencer->OnMovieSceneDataChanged().Remove(DataChangedHandle);
				}
			}

			void Bind(ISequencer& Sequencer)
			{
				DataChangedHandle = Sequencer.OnMovieSceneDataChanged().AddSP(
					AsShared(), &FAnimGenOfflineCharacterEditingState::Invalidate);
			}

			bool IsEditing()
			{
				const TSharedPtr<ISequencer> Sequencer = WeakSequencer.Pin();
				if (!Sequencer)
				{
					return false;
				}
				if (bNeedsTrackLookup || FocusedSequence != Sequencer->GetFocusedMovieSceneSequence())
				{
					RigTrack = FAnimGenOfflineControlRigAuthoring::FindAvailableTrack(*Sequencer, Binding);
					FocusedSequence = Sequencer->GetFocusedMovieSceneSequence();
					GeneratorTracks.Reset();
					const UMovieSceneSequence* Sequence = FocusedSequence.Get();
					const UMovieScene* MovieScene = Sequence ? Sequence->GetMovieScene() : nullptr;
					const FMovieSceneBinding* ObjectBinding = MovieScene ? MovieScene->FindBinding(Binding) : nullptr;
					if (ObjectBinding)
					{
						for (UMovieSceneTrack* BoundTrack : ObjectBinding->GetTracks())
						{
							if (UAnimGenOfflineGeneratorTrack* GeneratorTrack = Cast<UAnimGenOfflineGeneratorTrack>(BoundTrack))
							{
								GeneratorTracks.Add(GeneratorTrack);
							}
						}
					}
					bNeedsTrackLookup = false;
				}
				const UMovieSceneControlRigParameterTrack* Track = RigTrack.Get();
				if (!Track || Track->IsEvalDisabled())
				{
					return false;
				}
				for (const TWeakObjectPtr<UAnimGenOfflineGeneratorTrack>& WeakTrack : GeneratorTracks)
				{
					const UAnimGenOfflineGeneratorTrack* GeneratorTrack = WeakTrack.Get();
					if (GeneratorTrack && GeneratorTrack->AuthoringControlRigTrack)
					{
						return !GeneratorTrack->bEditingGeneratedPose;
					}
				}
				return true;
			}

		private:
			void Invalidate(EMovieSceneDataChangeType ChangeType)
			{
				bNeedsTrackLookup = true;
			}

			TWeakPtr<ISequencer> WeakSequencer;
			FGuid Binding;
			TWeakObjectPtr<UMovieSceneControlRigParameterTrack> RigTrack;
			TWeakObjectPtr<UMovieSceneSequence> FocusedSequence;
			TArray<TWeakObjectPtr<UAnimGenOfflineGeneratorTrack>, TInlineAllocator<4>> GeneratorTracks;
			FDelegateHandle DataChangedHandle;
			bool bNeedsTrackLookup = true;
		};

		class FAnimGenOfflineGeneratorChannelModel : public UE::Sequencer::FChannelModel
		{
		public:
			UE_SEQUENCER_DECLARE_CASTABLE(FAnimGenOfflineGeneratorChannelModel, UE::Sequencer::FChannelModel);

			FAnimGenOfflineGeneratorChannelModel(FName InChannelName, TWeakPtr<ISequencerSection> InSection,
				FMovieSceneChannelHandle InChannel, TWeakPtr<ISequencer> InSequencer,
				FName InPoseTargetChannelId = NAME_None, bool bInTargetTransform = false)
				: FChannelModel(InChannelName, InSection, InChannel)
				, WeakSequencer(InSequencer)
				, PoseTargetChannelId(InPoseTargetChannelId)
				, bTargetTransform(bInTargetTransform)
			{
			}

			virtual TSharedPtr<SWidget> CreateOutlinerViewForColumn(
				const UE::Sequencer::FCreateOutlinerViewParams& InParams, const FName& InColumnName) override
			{
				using namespace UE::Sequencer;
				if (InColumnName != FCommonOutlinerNames::KeyFrame && InColumnName != FCommonOutlinerNames::Nav)
				{
					return nullptr;
				}
				const TViewModelPtr<IOutlinerExtension> OutlinerItem = GetLinkedOutlinerItem();
				if (!OutlinerItem.IsValid())
				{
					return nullptr;
				}
				const EKeyNavigationButtons Buttons = InColumnName == FCommonOutlinerNames::KeyFrame
					? EKeyNavigationButtons::AddKey
					: InParams.TreeViewRow->IsColumnVisible(FCommonOutlinerNames::KeyFrame)
						? EKeyNavigationButtons::NavOnly : EKeyNavigationButtons::All;
				const TSharedRef<SAnimGenOfflineKeyNavigationButtons> Navigation = SNew(SAnimGenOfflineKeyNavigationButtons, OutlinerItem.AsModel(),
					MakeAttributeSP(this, &FAnimGenOfflineGeneratorChannelModel::CanKey))
					.Buttons(Buttons)
					.AddKeyToolTip(LOCTEXT("AddGeneratorOutlinerKey", "Add a key at the current time"))
					.PreviousKeyToolTip(LOCTEXT("PreviousGeneratorChannelKey", "Set the time to the previous key"))
					.NextKeyToolTip(LOCTEXT("NextGeneratorChannelKey", "Set the time to the next key"))
					.GetNavigatableTimes(this, &FAnimGenOfflineGeneratorChannelModel::GetNavigatableTimes)
					.Time(this, &FAnimGenOfflineGeneratorChannelModel::GetTime)
					.OnSetTime(this, &FAnimGenOfflineGeneratorChannelModel::SetTime)
					.OnAddKey(this, &FAnimGenOfflineGeneratorChannelModel::AddKey)
					.IsEnabled_Lambda([WeakSequencer = WeakSequencer]()
					{
						return WeakSequencer.IsValid();
					});
				return Navigation;
			}

		private:
			TSharedPtr<UE::Sequencer::FChannelModel> ResolveChannelModel() const
			{
				const TSharedPtr<ISequencer> Sequencer = WeakSequencer.Pin();
				const UE::Sequencer::TViewModelPtr<UE::Sequencer::IOutlinerExtension> OutlinerItem = GetLinkedOutlinerItem();
				if (!Sequencer.IsValid() || !OutlinerItem.IsValid())
				{
					return nullptr;
				}
				const TSharedPtr<UE::Sequencer::FChannelGroupModel> Group =
					OutlinerItem.AsModel()->CastThisShared<UE::Sequencer::FChannelGroupModel>();
				if (!Group.IsValid())
				{
					return nullptr;
				}
				const FFrameNumber KeyTime = Sequencer->GetLocalTime().Time.FloorToFrame();
				TSharedPtr<UE::Sequencer::FChannelModel> SelectedChannel;
				UAnimGenOfflineGeneratorSection* SelectedSection = nullptr;
				for (const UE::Sequencer::TWeakViewModelPtr<UE::Sequencer::FChannelModel>& WeakChannel : Group->GetChannels())
				{
					const TSharedPtr<UE::Sequencer::FChannelModel> ChannelModel = WeakChannel.Pin();
					UAnimGenOfflineGeneratorSection* Section = ChannelModel.IsValid()
						? Cast<UAnimGenOfflineGeneratorSection>(ChannelModel->GetSection()) : nullptr;
					if (!ChannelModel.IsValid() || !Section || Section->IsReadOnly() || !Section->GetRange().Contains(KeyTime))
					{
						continue;
					}
					const UMovieSceneTrack* Track = Section->GetTypedOuter<UMovieSceneTrack>();
					const TSharedPtr<IKeyArea> ChannelKeyArea = ChannelModel->GetKeyArea();
					const FMovieSceneChannelMetaData* MetaData = ChannelKeyArea.IsValid() ? ChannelKeyArea->GetChannel().GetMetaData() : nullptr;
					if (!Track || !ChannelKeyArea.IsValid() || !ChannelKeyArea->ResolveChannel() ||
						(MetaData && (!MetaData->bEnabled || !MetaData->bCanBeKeyed)))
					{
						continue;
					}
					if (Track->GetSectionToKey() == Section)
					{
						return ChannelModel;
					}
					if (!SelectedSection || SelectedSection->GetOverlapPriority() < Section->GetOverlapPriority())
					{
						SelectedSection = Section;
						SelectedChannel = ChannelModel;
					}
				}
				return SelectedChannel;
			}

			bool CanKey() const
			{
				const TSharedPtr<ISequencer> Sequencer = WeakSequencer.Pin();
				const TSharedPtr<UE::Sequencer::FChannelModel> ChannelModel = ResolveChannelModel();
				const UAnimGenOfflineGeneratorSection* Section = ChannelModel.IsValid()
					? Cast<UAnimGenOfflineGeneratorSection>(ChannelModel->GetSection()) : nullptr;
				if (!Sequencer.IsValid() || !ChannelModel.IsValid() || Sequencer->IsReadOnly() || !Section || Section->IsReadOnly())
				{
					return false;
				}
				UAnimGenOfflinePoseGenerator* Generator = Section->GetPoseGenerator();
				return Generator && (!bTargetTransform ||
					(Generator->GetUsesTargetTransforms() && Generator->GetTargetTransformChannel() == ChannelModel->GetChannel()));
			}

			FFrameTime GetTime() const
			{
				const TSharedPtr<ISequencer> Sequencer = WeakSequencer.Pin();
				return Sequencer.IsValid() ? Sequencer->GetLocalTime().Time : FFrameTime();
			}

			void SetTime(FFrameTime Time)
			{
				const TSharedPtr<ISequencer> Sequencer = WeakSequencer.Pin();
				if (Sequencer.IsValid())
				{
					Sequencer->SetLocalTime(Time);
				}
			}

			void GetNavigatableTimes(TArray<FFrameNumber>& OutTimes)
			{
				const UE::Sequencer::TViewModelPtr<UE::Sequencer::IOutlinerExtension> OutlinerItem = GetLinkedOutlinerItem();
				if (!OutlinerItem.IsValid())
				{
					return;
				}
				const TSharedPtr<UE::Sequencer::FChannelGroupModel> Group =
					OutlinerItem.AsModel()->CastThisShared<UE::Sequencer::FChannelGroupModel>();
				if (!Group.IsValid())
				{
					return;
				}
				for (const UE::Sequencer::TWeakViewModelPtr<UE::Sequencer::FChannelModel>& WeakChannel : Group->GetChannels())
				{
					const TSharedPtr<UE::Sequencer::FChannelModel> ChannelModel = WeakChannel.Pin();
					const TSharedPtr<IKeyArea> ChannelKeyArea = ChannelModel.IsValid() ? ChannelModel->GetKeyArea() : nullptr;
					if (ChannelKeyArea.IsValid())
					{
						ChannelKeyArea->GetKeyTimes(OutTimes);
					}
				}
			}

			void AddKey(FFrameTime Time, TSharedPtr<UE::Sequencer::FViewModel> Model)
			{
				const TSharedPtr<ISequencer> Sequencer = WeakSequencer.Pin();
				const TSharedPtr<UE::Sequencer::FChannelModel> ChannelModel = ResolveChannelModel();
				UAnimGenOfflineGeneratorSection* Section = ChannelModel.IsValid()
					? Cast<UAnimGenOfflineGeneratorSection>(ChannelModel->GetSection()) : nullptr;
				if (!Sequencer.IsValid() || !ChannelModel.IsValid() || !Section || !CanKey())
				{
					return;
				}
				FScopedTransaction Transaction(LOCTEXT("AddGeneratorOutlinerKeyTransaction", "Add Generator Channel Key"));
				bool bAddedKey = false;
				if (bTargetTransform)
				{
					bAddedKey = AddTargetTransformKeyAtPlayhead(*Sequencer, *Section);
				}
				else if (!PoseTargetChannelId.IsNone())
				{
					bAddedKey = AddPoseTargetChannelKeyAtPlayhead(*Sequencer, *Section, PoseTargetChannelId);
				}
				else
				{
					const TSharedPtr<IKeyArea> ChannelKeyArea = ChannelModel->GetKeyArea();
					UObject* OwningObject = ChannelKeyArea.IsValid() ? ChannelKeyArea->GetOwningObject() : nullptr;
					if (!ChannelKeyArea.IsValid() || !OwningObject)
					{
						Transaction.Cancel();
						return;
					}
					Section->Modify();
					if (OwningObject != Section)
					{
						OwningObject->Modify();
					}
					bAddedKey = ChannelKeyArea->AddOrUpdateKey(Time.FloorToFrame(), Section->GetBindingGuid(), *Sequencer).IsValid();
				}
				if (bAddedKey)
				{
					Sequencer->UpdatePlaybackRange();
					Sequencer->NotifyMovieSceneDataChanged(EMovieSceneDataChangeType::TrackValueChanged);
				}
				else
				{
					Transaction.Cancel();
				}
			}

			TWeakPtr<ISequencer> WeakSequencer;
			FName PoseTargetChannelId;
			bool bTargetTransform;
		};
		UE_SEQUENCER_DEFINE_CASTABLE(FAnimGenOfflineGeneratorChannelModel);

		class FAnimGenOfflineAutoKeyChannelModel : public FAnimGenOfflineGeneratorChannelModel
		{
		public:
			UE_SEQUENCER_DECLARE_CASTABLE(FAnimGenOfflineAutoKeyChannelModel, FAnimGenOfflineGeneratorChannelModel);

			FAnimGenOfflineAutoKeyChannelModel(FName InChannelName, TWeakPtr<ISequencerSection> InSection,
				FMovieSceneChannelHandle InChannel, FName InChannelId,
				UAnimGenOfflineGeneratorTrack* InTrack, TWeakPtr<ISequencer> InSequencer)
				: FAnimGenOfflineGeneratorChannelModel(InChannelName, InSection, InChannel, InSequencer, InChannelId)
				, ChannelId(InChannelId)
				, WeakTrack(InTrack)
			{
			}

			virtual TSharedPtr<SWidget> CreateOutlinerViewForColumn(
				const UE::Sequencer::FCreateOutlinerViewParams& InParams, const FName& InColumnName) override
			{
				using namespace UE::Sequencer;
				if (InColumnName != FCommonOutlinerNames::Label)
				{
					return FAnimGenOfflineGeneratorChannelModel::CreateOutlinerViewForColumn(InParams, InColumnName);
				}

				const TViewModelPtr<IOutlinerExtension> OutlinerItem = GetLinkedOutlinerItem();
				if (!OutlinerItem)
				{
					return nullptr;
				}

				const FName AutoKeyChannelId = ChannelId;
				const TWeakObjectPtr<UAnimGenOfflineGeneratorTrack> AutoKeyTrack = WeakTrack;

				// The warning icon of this row, shown while a warning of the section names this channel.
				const FName WarningChannelName = GetChannelName();
				const TWeakObjectPtr<UAnimGenOfflineGeneratorSection> WarningSection = Cast<UAnimGenOfflineGeneratorSection>(GetSection());
				return SNew(SOutlinerItemViewBase, OutlinerItem, InParams.Editor, InParams.TreeViewRow)
					.AdditionalLabelContent()
					[
						SNew(SHorizontalBox)
						+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(0.0f, 0.0f, 4.0f, 0.0f)
						[
							SNew(SImage)
							.Image(FAppStyle::GetBrush("Icons.WarningWithColor"))
							.Visibility_Lambda([WarningSection, WarningChannelName]()
								{
									const UAnimGenOfflineGeneratorSection* Section = WarningSection.Get();
									return Section && Section->HasChannelWarning(WarningChannelName) ? EVisibility::Visible : EVisibility::Collapsed;
								})
							.ToolTipText_Lambda([WarningSection, WarningChannelName]()
								{
									const UAnimGenOfflineGeneratorSection* Section = WarningSection.Get();
									return Section ? Section->GetChannelWarningText(WarningChannelName) : FText::GetEmpty();
								})
						]
						+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)
						[
							SNew(SCheckBox)
							.Style(FAppStyle::Get(), "Sequencer.Outliner.ToggleButton")
							.Type(ESlateCheckBoxType::ToggleButton)
							.IsFocusable(false)
							.ToolTipText(LOCTEXT("AutoKeyChannelToggleTooltip", "Key this target channel when capturing a generated frame or posing the Control Rig without selected target channels."))
							.IsChecked_Lambda([AutoKeyChannelId, AutoKeyTrack]()
								{
									const UAnimGenOfflineGeneratorTrack* Track = AutoKeyTrack.Get();
									if (!Track)
									{
										return ECheckBoxState::Unchecked;
									}
									const bool bEnabled = Track->ShouldAutoKeyChannel(AutoKeyChannelId);
									return bEnabled ? ECheckBoxState::Checked : ECheckBoxState::Unchecked;
								})
							.OnCheckStateChanged_Lambda([AutoKeyChannelId, AutoKeyTrack](ECheckBoxState CheckState)
								{
									UAnimGenOfflineGeneratorTrack* Track = AutoKeyTrack.Get();
									if (!Track)
									{
										return;
									}
									const FScopedTransaction Transaction(LOCTEXT("SetAutoKeyChannel", "Set Auto Key Channel"));
									Track->Modify();
									const bool bEnabled = CheckState == ECheckBoxState::Checked;
									Track->SetAutoKeyChannel(AutoKeyChannelId, bEnabled);
								})
							[
								SNew(SBox)
								.WidthOverride(12.0f)
								.HeightOverride(12.0f)
								[
									SNew(SImage)
									.Image(FAppStyle::GetBrush("Sequencer.ToggleAutoKeyEnabled"))
								]
							]
						]
					];
			}

		private:
			FName ChannelId;
			TWeakObjectPtr<UAnimGenOfflineGeneratorTrack> WeakTrack;
		};
		UE_SEQUENCER_DEFINE_CASTABLE(FAnimGenOfflineAutoKeyChannelModel);
	}

	FAnimGenOfflineGeneratorSectionEditor::FAnimGenOfflineGeneratorSectionEditor(UMovieSceneSection& InSection, TWeakPtr<ISequencer> InSequencer)
		: WeakSection(CastChecked<UAnimGenOfflineGeneratorSection>(&InSection))
		, WeakSequencer(InSequencer)
	{
		WeakSection->UpdateGenerationWarnings();
		PostPropertyChangedHandle = WeakSection->OnPostEditChangeProperty().AddRaw(this,
			&FAnimGenOfflineGeneratorSectionEditor::OnSectionPropertyChanged);
	}

	FAnimGenOfflineGeneratorSectionEditor::~FAnimGenOfflineGeneratorSectionEditor()
	{
		if (UAnimGenOfflineGeneratorSection* Section = WeakSection.Get())
		{
			Section->OnPostEditChangeProperty().Remove(PostPropertyChangedHandle);
		}
	}

	UMovieSceneSection* FAnimGenOfflineGeneratorSectionEditor::GetSectionObject()
	{
		return WeakSection.Get();
	}

	TSharedPtr<UE::Sequencer::FChannelModel> FAnimGenOfflineGeneratorSectionEditor::ConstructChannelModel(
		FName InChannelName, const FMovieSceneChannelHandle& InChannelHandle) const
	{
		UAnimGenOfflineGeneratorSection* Section = WeakSection.Get();
		UAnimGenOfflinePoseGenerator* Generator = Section ? Section->GetPoseGenerator() : nullptr;
		FMovieSceneChannel* Channel = InChannelHandle.Get();
		if (!Section || !Generator || !Channel)
		{
			return nullptr;
		}

		const TSharedRef<FAnimGenOfflineGeneratorSectionEditor> SectionInterface =
			ConstCastSharedRef<FAnimGenOfflineGeneratorSectionEditor>(AsShared());
		if (Channel == Generator->GetTargetTransformChannel())
		{
			return MakeShared<FAnimGenOfflineGeneratorChannelModel>(InChannelName, SectionInterface,
				InChannelHandle, WeakSequencer, NAME_None, true);
		}

		TArray<FAnimGenOfflinePoseTargetChannel> TargetChannels;
		Generator->GetPoseTargetChannels(TargetChannels);
		const FAnimGenOfflinePoseTargetChannel* TargetChannel = TargetChannels.FindByPredicate(
			[Channel](const FAnimGenOfflinePoseTargetChannel& Candidate)
			{
				return Candidate.Channel == Channel;
			});
		if (!TargetChannel || TargetChannel->Id.IsNone())
		{
			return MakeShared<FAnimGenOfflineGeneratorChannelModel>(InChannelName, SectionInterface,
				InChannelHandle, WeakSequencer);
		}

		return MakeShared<FAnimGenOfflineAutoKeyChannelModel>(InChannelName, SectionInterface, InChannelHandle,
			TargetChannel->Id, Section->GetTypedOuter<UAnimGenOfflineGeneratorTrack>(), WeakSequencer);
	}

	// Longest anim description the one line section title shows. The tooltip shows a longer one in full.
	static constexpr int32 MaxTitleDescriptionLength = 60;

	/**
	 * Shortens an anim description for the section title by replacing its middle with an ellipsis, so the title keeps its start
	 * and end and still has room for the movement mode and generation status after it. Cuts at a space when one is near, so
	 * words stay whole, and never splits a surrogate pair.
	 * @param FullDescription The full anim description. Whitespace around it is ignored.
	 * @return The trimmed description when it has at most MaxTitleDescriptionLength characters, otherwise its start and end
	 *         joined by " ... ", at most MaxTitleDescriptionLength characters in total.
	 */
	static FString ElideTitleDescription(const FString& FullDescription)
	{
		const FString Description = FullDescription.TrimStartAndEnd();
		const int32 DescriptionLength = Description.Len();
		if (DescriptionLength <= MaxTitleDescriptionLength)
		{
			return Description;
		}
		static constexpr TCHAR Ellipsis[] = TEXT(" ... ");
		const int32 KeptLength = MaxTitleDescriptionLength - static_cast<int32>(UE_ARRAY_COUNT(Ellipsis) - 1);
		const int32 TailLength = KeptLength / 2;
		int32 HeadEnd = KeptLength - TailLength;
		int32 TailStart = DescriptionLength - TailLength;

		// Each cut moves to the nearest space inside its part, unless that space would drop more than half of the part.
		if (!FChar::IsWhitespace(Description[HeadEnd]))
		{
			for (int32 CharIndex = HeadEnd - 1; CharIndex > HeadEnd / 2; --CharIndex)
			{
				if (FChar::IsWhitespace(Description[CharIndex]))
				{
					HeadEnd = CharIndex;
					break;
				}
			}
		}
		if (!FChar::IsWhitespace(Description[TailStart - 1]))
		{
			for (int32 CharIndex = TailStart; CharIndex < DescriptionLength - (TailLength + 1) / 2; ++CharIndex)
			{
				if (FChar::IsWhitespace(Description[CharIndex]))
				{
					TailStart = CharIndex + 1;
					break;
				}
			}
		}
		if (StringConv::IsHighSurrogate(Description[HeadEnd - 1]))
		{
			--HeadEnd;
		}
		if (StringConv::IsLowSurrogate(Description[TailStart]))
		{
			++TailStart;
		}
		FString ElidedDescription = Description.Left(HeadEnd).TrimEnd();
		ElidedDescription += Ellipsis;
		ElidedDescription += Description.RightChop(TailStart).TrimStart();
		return ElidedDescription;
	}

	FText FAnimGenOfflineGeneratorSectionEditor::GetSectionTitle() const
	{
		const UAnimGenOfflineGeneratorSection* Section = WeakSection.Get();
		const UAnimGenOfflinePoseGenerator* PoseGenerator = Section ? Section->GetPoseGenerator() : nullptr;
		if (!Section || !PoseGenerator)
		{
			return LOCTEXT("NoGenerator", "No Generator Selected");
		}
		const UAnimGenOfflinePoseGeneratorEditor* Generator =
			FAnimGenOfflineModule::GetOrCreatePoseGeneratorEditor(Section->GetPoseGenerator());
		if (!IsValid(Generator))
		{
			return LOCTEXT("NoGenerator", "No Generator Selected");
		}

		const FText DisplayName = Generator->GetGeneratorDisplayName();
		const FText Description = Generator->GetGeneratorSectionDescription();
		const FText GenerationPhase = FAnimGenOfflineModule::GetGenerationPhaseText(Section);
		const bool bSupportsMovementSource = PoseGenerator->CanSelectMovementSource();
		const uint8 MovementSource = static_cast<uint8>(PoseGenerator->GetMovementSource());
		if (TitlePoseGenerator == PoseGenerator && TitleMovementSource == MovementSource &&
			bTitleSupportsMovementSource == bSupportsMovementSource && DisplayNameSnapshot.IdenticalTo(DisplayName) &&
			DescriptionSnapshot.IsDisplayStringEqualTo(Description) && GenerationPhaseSnapshot.IdenticalTo(GenerationPhase))
		{
			return CachedSectionTitle;
		}

		FText SectionTitle = DisplayName;
		if (!Description.IsEmpty())
		{
			const FString& DescriptionString = Description.ToString();
			const FText TitleDescription = DescriptionString.Len() > MaxTitleDescriptionLength
				? FText::FromString(ElideTitleDescription(DescriptionString)) : Description;
			SectionTitle = FText::Format(LOCTEXT("SectionTitleContentFormat2", "{0} - {1}"), SectionTitle, TitleDescription);
		}
		if (bSupportsMovementSource)
		{
			const UEnum* MovementSourceEnum = StaticEnum<EAnimGenOfflineMovementSource>();
			if (MovementSourceEnum)
			{
				SectionTitle = FText::Format(LOCTEXT("MovementSourceSectionTitle", "{0} - Movement: {1}"), SectionTitle,
					MovementSourceEnum->GetDisplayNameTextByValue(MovementSource));
			}
		}
		if (!GenerationPhase.IsEmpty())
		{
			SectionTitle = FText::Format(LOCTEXT("GeneratingSectionTitleContentFormat1", "{0} - {1}"), SectionTitle, GenerationPhase);
		}
		TitlePoseGenerator = PoseGenerator;
		TitleMovementSource = MovementSource;
		bTitleSupportsMovementSource = bSupportsMovementSource;
		DisplayNameSnapshot = FTextSnapshot(DisplayName);
		DescriptionSnapshot = FTextSnapshot(Description);
		GenerationPhaseSnapshot = FTextSnapshot(GenerationPhase);
		CachedSectionTitle = MoveTemp(SectionTitle);
		return CachedSectionTitle;
	}

	FText FAnimGenOfflineGeneratorSectionEditor::GetSectionToolTip() const
	{
		const UAnimGenOfflineGeneratorSection* Section = WeakSection.Get();
		if (!Section)
		{
			return FText::GetEmpty();
		}

		// The title shortens a long description, so the tooltip carries it in full.
		FText FullDescription;
		if (UAnimGenOfflinePoseGenerator* PoseGenerator = Section->GetPoseGenerator())
		{
			const UAnimGenOfflinePoseGeneratorEditor* Generator = FAnimGenOfflineModule::GetOrCreatePoseGeneratorEditor(PoseGenerator);
			if (IsValid(Generator))
			{
				const FText Description = Generator->GetGeneratorSectionDescription();
				if (Description.ToString().Len() > MaxTitleDescriptionLength)
				{
					FullDescription = Description;
				}
			}
		}
		if (!Section->GetNeedsRegenerate())
		{
			return FullDescription;
		}
		const FText OutdatedToolTip = LOCTEXT("SectionOutdatedToolTip",
			"Out of date: inputs changed since the last generation.\nGenerate the animation to bring it up to date.");
		if (FullDescription.IsEmpty())
		{
			return OutdatedToolTip;
		}
		return FText::Format(LOCTEXT("SectionDescriptionAndOutdatedToolTip", "{0}\n\n{1}"), FullDescription, OutdatedToolTip);
	}

	// Fallback row height when the view density dictates none, sized for the section's content widget rather
	// than the engine's 27 pixel default. TODO: Source it from the content widget instead of hardcoding it.
	static constexpr float DefaultGeneratorSectionHeight = 28.0f;

	float FAnimGenOfflineGeneratorSectionEditor::GetSectionHeight(const UE::Sequencer::FViewDensityInfo& ViewDensity) const
	{
		return ViewDensity.UniformHeight.Get(DefaultGeneratorSectionHeight);
	}

	FMargin FAnimGenOfflineGeneratorSectionEditor::GetContentPadding() const
	{
		return FMargin(8.0f, 8.0f);
	}

	// Opacity of the white that lightens every second anim description segment. Small, so the section keeps its own colors.
	static constexpr float LighterSegmentOpacity = 0.012f;

	int32 FAnimGenOfflineGeneratorSectionEditor::OnPaintSection(FSequencerSectionPainter& Painter) const
	{
		Painter.LayerId = Painter.PaintSectionBackground();

		const UAnimGenOfflineGeneratorSection* Section = WeakSection.Get();
		if (!Section)
		{
			return Painter.LayerId;
		}

		const ESlateDrawEffect DrawEffects = Painter.bParentEnabled
			? ESlateDrawEffect::None
			: ESlateDrawEffect::DisabledEffect;

		// Anim description segments: every second one is a little lighter, and faint dashed lines mark where they meet. Both lie
		// under everything else of the section. Lines of automatic splits are fainter and more open than those of keys.
		const TConstArrayView<FSegmentBorder> Borders = GetSegmentBorders();
		if (!Borders.IsEmpty())
		{
			static const FSlateBrush* SegmentBrush = FAppStyle::Get().GetBrush("WhiteBrush");
			const FLinearColor LighterSegmentColor(1.0f, 1.0f, 1.0f, LighterSegmentOpacity);
			const FLinearColor KeyBorderColor(1.0f, 1.0f, 1.0f, 0.2f);
			const FLinearColor AutoSplitBorderColor(1.0f, 1.0f, 1.0f, 0.12f);
			const FVector2f SectionSize = Painter.SectionGeometry.GetLocalSize();
			const FTimeToPixel& TimeToPixel = Painter.GetTimeConverter();
			for (int32 BorderIndex = 0; BorderIndex < Borders.Num(); BorderIndex += 2)
			{
				const float LighterStartX = FMath::Clamp(TimeToPixel.FrameToPixel(FFrameTime(Borders[BorderIndex].Tick)), 0.0f, SectionSize.X);
				const float LighterEndX = Borders.IsValidIndex(BorderIndex + 1)
					? FMath::Clamp(TimeToPixel.FrameToPixel(FFrameTime(Borders[BorderIndex + 1].Tick)), 0.0f, SectionSize.X)
					: SectionSize.X;
				if (LighterEndX <= LighterStartX)
				{
					continue;
				}
				FSlateDrawElement::MakeBox(
					Painter.DrawElements,
					Painter.LayerId,
					Painter.SectionGeometry.ToPaintGeometry(FVector2f(LighterEndX - LighterStartX, SectionSize.Y),
						FSlateLayoutTransform(FVector2f(LighterStartX, 0.0f))),
					SegmentBrush,
					DrawEffects,
					LighterSegmentColor);
			}
			Painter.LayerId++;

			for (const FSegmentBorder& Border : Borders)
			{
				const float BorderX = TimeToPixel.FrameToPixel(FFrameTime(Border.Tick));
				if (BorderX < 0.0f || BorderX >= SectionSize.X)
				{
					continue;
				}
				const float DashLength = Border.bAutoSplit ? 2.0f : 3.0f;
				constexpr float DashStep = 6.0f;
				const int32 NumDashes = FMath::CeilToInt32(SectionSize.Y / DashStep);
				for (int32 DashIndex = 0; DashIndex < NumDashes; ++DashIndex)
				{
					const float DashY = DashIndex * DashStep;
					FSlateDrawElement::MakeBox(
						Painter.DrawElements,
						Painter.LayerId,
						Painter.SectionGeometry.ToPaintGeometry(FVector2f(1.0f, FMath::Min(DashLength, SectionSize.Y - DashY)),
							FSlateLayoutTransform(FVector2f(BorderX, DashY))),
						SegmentBrush,
						DrawEffects,
						Border.bAutoSplit ? AutoSplitBorderColor : KeyBorderColor);
				}
			}
			Painter.LayerId++;
		}

		// Frame outdated sections with a colored border, signaling that an input changed since the
		// last generation (or the section was never generated) and a regenerate is needed.
		if (Section->GetNeedsRegenerate())
		{
			static const FSlateBrush* OutdatedSectionOverlay = FAppStyle::Get().GetBrush("Sequencer.Section.ErroredSectionOverlay");
			const FLinearColor OutdatedColor(1.0f, 0.65f, 0.0f);
			FSlateDrawElement::MakeBox(
				Painter.DrawElements,
				Painter.LayerId,
				Painter.SectionGeometry.ToPaintGeometry(Painter.SectionGeometry.GetLocalSize() - FVector2D(1.0f, 1.0f),
					FSlateLayoutTransform(FVector2D(1.0f, 1.0f))),
				OutdatedSectionOverlay,
				DrawEffects,
				OutdatedColor.CopyWithNewOpacity(0.8f));
			Painter.LayerId++;
		}

		// Overlay a thin progress bar along the bottom edge of the section header while this section's
		// animation is being generated (the bar stays empty while queued).
		uint64 ProgressJobSerial = 0;
		const TOptional<float> GenerationProgress = FAnimGenOfflineModule::GetGenerationProgress(Section, &ProgressJobSerial);
		if (GenerationProgress.IsSet())
		{
			static const FSlateBrush* ProgressBarBrush = FAppStyle::Get().GetBrush("WhiteBrush");
			const FLinearColor ProgressBarColor = FStyleColors::AccentBlue.GetSpecifiedColor();
			const float ProgressBarHeight = 3.0f;
			const FVector2D HeaderSize = Painter.HeaderGeometry.GetLocalSize();
			const FVector2D ProgressBarOffset(1.0f, HeaderSize.Y - ProgressBarHeight);
			const float ProgressBarWidth = FMath::Max(HeaderSize.X - 2.0f, 0.0f);

			FSlateDrawElement::MakeBox(
				Painter.DrawElements,
				Painter.LayerId,
				Painter.HeaderGeometry.ToPaintGeometry(FVector2D(ProgressBarWidth, ProgressBarHeight),
					FSlateLayoutTransform(ProgressBarOffset)),
				ProgressBarBrush,
				DrawEffects,
				FLinearColor(0.0f, 0.0f, 0.0f, 0.5f));

			const float SmoothedProgress = ProgressSmoothing.Update(
				GenerationProgress.GetValue(), ProgressJobSerial, FPlatformTime::Seconds());
			const float FilledWidth = ProgressBarWidth * SmoothedProgress;

			// Draw a full height gradient trail behind the progress bar end, fading in toward the current
			// progress position, clamped at the section start so it never spills outside the section.
			const float TrailWidth = 100.0f;
			const float ProgressEndX = ProgressBarOffset.X + FilledWidth;
			const float TrailStartX = FMath::Max(ProgressEndX - TrailWidth, 0.0f);
			const float VisibleTrailWidth = ProgressEndX - TrailStartX;
			if (VisibleTrailWidth > 0.0f)
			{
				const float TrailMaxOpacity = 0.25f;
				const float TrailStartOpacity = TrailMaxOpacity * (1.0f - (VisibleTrailWidth / TrailWidth));

				TArray<FSlateGradientStop> TrailGradientStops;
				TrailGradientStops.Reserve(2);
				TrailGradientStops.Emplace(FVector2D(0.0f, 0.0f), ProgressBarColor.CopyWithNewOpacity(TrailStartOpacity));
				TrailGradientStops.Emplace(FVector2D(VisibleTrailWidth, 0.0f), ProgressBarColor.CopyWithNewOpacity(TrailMaxOpacity));

				const FVector2D SectionSize = Painter.SectionGeometry.GetLocalSize();
				FSlateDrawElement::MakeGradient(
					Painter.DrawElements,
					Painter.LayerId,
					Painter.SectionGeometry.ToPaintGeometry(FVector2D(VisibleTrailWidth, SectionSize.Y),
						FSlateLayoutTransform(FVector2D(TrailStartX, 0.0f))),
					MoveTemp(TrailGradientStops),
					Orient_Vertical,
					DrawEffects);
				Painter.LayerId++;
			}

			FSlateDrawElement::MakeBox(
				Painter.DrawElements,
				Painter.LayerId,
				Painter.HeaderGeometry.ToPaintGeometry(FVector2D(FilledWidth, ProgressBarHeight),
					FSlateLayoutTransform(ProgressBarOffset)),
				ProgressBarBrush,
				DrawEffects,
				ProgressBarColor);
			Painter.LayerId++;
		}
		else
		{
			// No generation is running for this section, so the next one starts its smoothing fresh.
			ProgressSmoothing.Reset();
		}

		return Painter.LayerId;
	}


	TConstArrayView<FAnimGenOfflineGeneratorSectionEditor::FSegmentBorder> FAnimGenOfflineGeneratorSectionEditor::GetSegmentBorders() const
	{
		const UAnimGenOfflineGeneratorSection* Section = WeakSection.Get();
		UAnimGenOfflinePoseGenerator* Generator = Section ? Section->GetPoseGenerator() : nullptr;
		const UMovieScene* MovieScene = Section ? Section->GetTypedOuter<UMovieScene>() : nullptr;
		if (!Section || !Generator || !MovieScene || !Section->HasStartFrame() || !Section->HasEndFrame() || !Generator->GetSupportsAnimDescription())
		{
			SegmentBorders.Reset();
			bHasSegmentBorderSourceHash = false;
			return SegmentBorders;
		}

		// The borders only change with the generator, the range, the frame rates, the segment limit, the key times and which texts are empty.
		const TRange<FFrameNumber> Range = Section->GetRange();
		const FFrameRate TickResolution = MovieScene->GetTickResolution();
		const FFrameRate ModelFrameRate = Generator->GetModelFrameRate();
		uint32 SourceHash = PointerHash(Generator);
		SourceHash = HashCombineFast(SourceHash, GetTypeHash(Range.GetLowerBoundValue().Value));
		SourceHash = HashCombineFast(SourceHash, GetTypeHash(Range.GetUpperBoundValue().Value));
		SourceHash = HashCombineFast(SourceHash, GetTypeHash(TickResolution.Numerator) ^ (GetTypeHash(TickResolution.Denominator) << 16));
		SourceHash = HashCombineFast(SourceHash, GetTypeHash(ModelFrameRate.Numerator) ^ (GetTypeHash(ModelFrameRate.Denominator) << 16));
		SourceHash = HashCombineFast(SourceHash, Generator->GetAnimDescription().IsEmpty() ? 1u : 0u);
		SourceHash = HashCombineFast(SourceHash, GetTypeHash(Generator->GetMaxAnimDescriptionSegmentFrames()));
		if (const FMovieSceneStringChannel* DescriptionKeys = Generator->GetAnimDescriptionKeys())
		{
			const TMovieSceneChannelData<const FString> KeyData = DescriptionKeys->GetData();
			const TArrayView<const FFrameNumber> KeyTimes = KeyData.GetTimes();
			const TArrayView<const FString> KeyTexts = KeyData.GetValues();
			for (int32 KeyIndex = 0; KeyIndex < KeyTimes.Num() && KeyIndex < KeyTexts.Num(); ++KeyIndex)
			{
				SourceHash = HashCombineFast(SourceHash, GetTypeHash(KeyTimes[KeyIndex].Value));
				SourceHash = HashCombineFast(SourceHash, KeyTexts[KeyIndex].IsEmpty() ? 1u : 0u);
			}
		}
		if (bHasSegmentBorderSourceHash && SourceHash == SegmentBorderSourceHash)
		{
			return SegmentBorders;
		}
		SegmentBorderSourceHash = SourceHash;
		bHasSegmentBorderSourceHash = true;

		TArray<FString> SegmentDescriptions;
		TArray<int32> SegmentNumFrames;
		TArray<FAnimGenOfflineAnimDescriptionSegmentSource> SegmentSources;
		Generator->GetAnimDescriptionSegments(*Section, SegmentDescriptions, SegmentNumFrames, &SegmentSources);
		SegmentBorders.Reset(FMath::Max(SegmentNumFrames.Num() - 1, 0));
		int32 SegmentStartFrame = 0;
		for (int32 SegmentIndex = 0; SegmentIndex + 1 < SegmentNumFrames.Num(); ++SegmentIndex)
		{
			SegmentStartFrame += SegmentNumFrames[SegmentIndex];
			FSegmentBorder& Border = SegmentBorders.AddDefaulted_GetRef();
			Border.Tick = Range.GetLowerBoundValue() + FFrameRate::TransformTime(FFrameTime(SegmentStartFrame), ModelFrameRate, TickResolution).RoundToFrame();

			// A border between two parts of one split segment is automatic. A border where a key starts a segment is not.
			Border.bAutoSplit = SegmentSources.IsValidIndex(SegmentIndex + 1) && SegmentSources.IsValidIndex(SegmentIndex)
				&& SegmentSources[SegmentIndex + 1].SourceSegmentIndex == SegmentSources[SegmentIndex].SourceSegmentIndex;
		}
		return SegmentBorders;
	}

	void FAnimGenOfflineGeneratorSectionEditor::CustomizePropertiesDetailsView(TSharedRef<IDetailsView> DetailsView,
	                                                                           const FSequencerSectionPropertyDetailsViewCustomizationParams&
	                                                                           InParams) const
	{
		DetailsView->RegisterInstancedCustomPropertyLayout(
			UAnimGenOfflineGeneratorSection::StaticClass(),
			FOnGetDetailCustomizationInstance::CreateLambda([SequencerWeak = InParams.SequencerWeak]()
				{
					return FAnimGenOfflineGeneratorSectionDetails::MakeInstance(SequencerWeak);
				}));
	}

	void FAnimGenOfflineGeneratorSectionEditor::BuildSectionContextMenu(FMenuBuilder& MenuBuilder, const FGuid& ObjectBinding)
	{
		// The menu can stay open after the section is deleted, so the actions capture weak pointers.
		const TWeakObjectPtr<UAnimGenOfflineGeneratorSection> SectionWeak = WeakSection;
		TWeakPtr<ISequencer> SequencerWeak = WeakSequencer;

		MenuBuilder.BeginSection("AnimGenOffline", LOCTEXT("AnimGenOfflineMenuHeading", "Generated Animation"));
		{
			MenuBuilder.AddMenuEntry(
				LOCTEXT("GenerateAnimationMenu", "Generate Animation"),
				LOCTEXT("GenerateAnimationMenuTooltip", "Generates the animation for this section, even when it is already up to date."),
				FSlateIcon(FAppStyle::GetAppStyleSetName(), "Icons.Refresh"),
				FUIAction(
					FExecuteAction::CreateLambda([SectionWeak, SequencerWeak]()
						{
							UAnimGenOfflineGeneratorSection* Section = SectionWeak.Get();
							const TSharedPtr<ISequencer> SequencerPtr = SequencerWeak.Pin();
							if (Section && SequencerPtr.IsValid())
							{
								FAnimGenOfflineEditorHelpers::GenerateAnimation(*SequencerPtr, *Section);
							}
						}),
					FCanExecuteAction::CreateLambda([SectionWeak]()
						{
							const UAnimGenOfflineGeneratorSection* Section = SectionWeak.Get();
							return Section && Section->CanGenerateAnimation();
						})
				));

			// Mirrors the section details panel behavior: hidden without a trajectory generator and only
			// enabled once that generator has everything it needs to generate.
			MenuBuilder.AddMenuEntry(
				LOCTEXT("GenerateTrajectoryMenu", "Generate Trajectory"),
				LOCTEXT("GenerateTrajectoryMenuTooltip", "Generates the trajectory. This overwrites all keyframes in the trajectory track!"),
				FSlateIcon(FAppStyle::GetAppStyleSetName(), "GenericCurveEditor.Curves"),
				FUIAction(
					FExecuteAction::CreateLambda([SectionWeak, SequencerWeak]()
						{
							UAnimGenOfflineGeneratorSection* Section = SectionWeak.Get();
							const TSharedPtr<ISequencer> SequencerPtr = SequencerWeak.Pin();
							if (Section && SequencerPtr.IsValid())
							{
								FAnimGenOfflineEditorHelpers::GenerateTrajectoryWithNotification(*SequencerPtr, *Section);
							}
						}),
					FCanExecuteAction::CreateLambda([SectionWeak]()
						{
							const UAnimGenOfflineGeneratorSection* Section = SectionWeak.Get();
							if (!Section || !Section->GetPoseGenerator())
							{
								return false;
							}

							const UAnimGenOfflineTrajectoryGenerator* TrajectoryGenerator = Section->GetTrajectoryGenerator();
							if (!TrajectoryGenerator)
							{
								return false;
							}

							return TrajectoryGenerator->IsReadyToGenerateTrajectory();
						}),
					FGetActionCheckState(),
					FIsActionButtonVisible::CreateLambda([SectionWeak]()
						{
							const UAnimGenOfflineGeneratorSection* Section = SectionWeak.Get();
							return Section && Section->GetPoseGenerator() != nullptr && Section->GetTrajectoryGenerator() != nullptr;
						})
				));

			MenuBuilder.AddMenuEntry(
				LOCTEXT("ExportAnimationMenu", "Export Animation"),
				LOCTEXT("ExportAnimationMenuTooltip",
					"Exports the generated animation to an animation sequence asset.\nAsks for the output asset when the section has none set."),
				FSlateIcon(FAppStyle::GetAppStyleSetName(), "Icons.Export"),
				FUIAction(
					FExecuteAction::CreateLambda([SectionWeak]()
						{
							if (UAnimGenOfflineGeneratorSection* Section = SectionWeak.Get())
							{
								FAnimGenOfflineEditorHelpers::ExportAnimationWithNotification(*Section);
							}
						}),
					FCanExecuteAction::CreateLambda([SectionWeak]()
						{
							const UAnimGenOfflineGeneratorSection* Section = SectionWeak.Get();
							return Section && Section->GetFrameData().IsValid();
						})
				));

			MenuBuilder.AddMenuEntry(
				LOCTEXT("ClearAnimationMenu", "Clear Animation"),
				LOCTEXT("ClearAnimationMenuTooltip", "Clears the generated animation for this section."),
				FSlateIcon(FAppStyle::GetAppStyleSetName(), "Icons.Delete"),
				FUIAction(
					FExecuteAction::CreateLambda([SectionWeak]()
						{
							if (UAnimGenOfflineGeneratorSection* Section = SectionWeak.Get())
							{
								FAnimGenOfflineEditorHelpers::ClearAnimationWithNotification(*Section);
							}
						}),
					FCanExecuteAction::CreateLambda([SectionWeak]()
						{
							const UAnimGenOfflineGeneratorSection* Section = SectionWeak.Get();
							return Section && Section->GetPoseGenerator() != nullptr && Section->GetAnimSequence() != nullptr;
						})
				));

			MenuBuilder.AddSeparator();
			AddDrawSplineMenuEntry(MenuBuilder, SequencerWeak, SectionWeak);
		}
		MenuBuilder.EndSection();
	}

	void FAnimGenOfflineGeneratorSectionEditor::OnSectionPropertyChanged(FPropertyChangedEvent& PropertyChangedEvent)
	{
		UAnimGenOfflineGeneratorSection* Section = WeakSection.Get();
		const FProperty* Property = PropertyChangedEvent.Property;
		if (!Section || !Property)
		{
			return;
		}

		if (Property->GetFName() == UAnimGenOfflinePoseGenerator::GetMovementSourcePropertyName())
		{
			const TSharedPtr<ISequencer> Sequencer = WeakSequencer.Pin();
			if (Sequencer && Sequencer->IsAllowedToChange())
			{
				UpdateActorTransformSourcesForMovementSource(*Section, *Sequencer);
			}
		}
		if (Property->GetFName() == UAnimGenOfflineGeneratorSection::GetPoseGeneratorPropertyName())
		{
			InitGenerator();

			// Clear the generated animation, as it was produced by the previous generator.
			FAnimGenOfflineEditorHelpers::ClearAnimation(*Section);

			// When the new generator works on a different skeleton, offer to swap the
			// character's mesh, as the generated animation cannot play on the current one.
			const TSharedPtr<ISequencer> Sequencer = WeakSequencer.Pin();
			if (Sequencer.IsValid())
			{
				USkeletalMesh* NewMesh = FAnimGenOfflineEditorHelpers::GetPendingCharacterMeshForGenerator(*Sequencer, *Section);
				if (NewMesh)
				{
					const FText Message = FText::Format(
						LOCTEXT("SwitchGeneratorMeshPrompt",
							"The selected pose generator uses a different skeleton.\n"
							"Update the character's skeletal mesh to '{0}'?\n\n"
							"If you keep the current mesh, the generated animation will not play on this character."),
						FText::FromName(NewMesh->GetFName()));
					if (FMessageDialog::Open(EAppMsgType::YesNo, EAppReturnType::No, Message) == EAppReturnType::Yes)
					{
						FAnimGenOfflineEditorHelpers::UpdateCharacterMesh(*Sequencer, *Section, NewMesh);
					}
				}
			}

			// A script reports the switch itself once it has handled the character mesh, and it never gets a notification.
			if (!GIsRunningUnattendedScript)
			{
				FAnimGenOfflineEditorHelpers::ReportGeneratorSwitch(*Section, Section->GetLastGeneratorChangeReport(), true);
			}
		}
	}

	FAnimGenOfflineGeneratorTrackEditor::FAnimGenOfflineGeneratorTrackEditor(TSharedRef<ISequencer> InSequencer)
		: FMovieSceneTrackEditor(InSequencer)
	{
	}

	TSharedRef<ISequencerTrackEditor> FAnimGenOfflineGeneratorTrackEditor::CreateTrackEditor(TSharedRef<ISequencer> InSequencer)
	{
		return MakeShareable(new FAnimGenOfflineGeneratorTrackEditor(InSequencer));
	}

	bool FAnimGenOfflineGeneratorTrackEditor::SupportsSequence(UMovieSceneSequence* InSequence) const
	{
		const ETrackSupport TrackSupported = InSequence
			? InSequence->IsTrackSupported(UAnimGenOfflineGeneratorTrack::StaticClass())
			: ETrackSupport::NotSupported;
		return TrackSupported != ETrackSupport::NotSupported;
	}

	bool FAnimGenOfflineGeneratorTrackEditor::SupportsType(TSubclassOf<UMovieSceneTrack> Type) const
	{
		return Type == UAnimGenOfflineGeneratorTrack::StaticClass();
	}

	bool FAnimGenOfflineGeneratorTrackEditor::GetDefaultExpansionState(UMovieSceneTrack* InTrack) const
	{
		// Expand freshly created tracks so their sections and channels are visible right away.
		// Once the user collapses the track, the saved expansion state takes priority over this.
		return true;
	}

	void FAnimGenOfflineGeneratorSectionEditor::InitGenerator() const
	{
		const UAnimGenOfflineGeneratorSection* Section = WeakSection.Get();
		UAnimGenOfflinePoseGenerator* PoseGenerator = Section ? Section->GetPoseGenerator() : nullptr;
		if (!PoseGenerator)
		{
			return;
		}

		const bool bIsModuleLoaded = FModuleManager::Get().IsModuleLoaded("AnimGenOffline");
		if (ensure(bIsModuleLoaded))
		{
			FAnimGenOfflineModule& AnimGenOfflineModule = FModuleManager::GetModuleChecked<FAnimGenOfflineModule>("AnimGenOffline");
			FAnimGenOfflineRegistry& Registry = AnimGenOfflineModule.GetRegistry();

			// If there is an existing editor generator, remove it.
			const UAnimGenOfflinePoseGeneratorEditor* EditorGenerator = Registry.FindPoseGeneratorEditor(PoseGenerator);
			if (EditorGenerator)
			{
				Registry.RemovePoseGeneratorEditorInstance(PoseGenerator);
				check(!Registry.FindPoseGeneratorEditor(PoseGenerator));
			}

			// Create the new editor generator.
			const UAnimGenOfflinePoseGeneratorEditor* Generator = Registry.GetOrCreatePoseGeneratorEditor(PoseGenerator);
			if (!ensure(Generator))
			{
				UE_LOGFMT(LogAnimGenOffline, Error,
					"FAnimGenOfflineGeneratorSectionEditor::InitGenerator() - Failed to get or create an editor generator.");
			}
		}
	}

	void FAnimGenOfflineGeneratorTrackEditor::BuildObjectBindingColumnWidgets(
		TFunctionRef<TSharedRef<SHorizontalBox>()> GetEditBox,
		const UE::Sequencer::TViewModelPtr<UE::Sequencer::FObjectBindingModel>& ObjectBinding,
		const UE::Sequencer::FCreateOutlinerViewParams& InParams, const FName& InColumnName)
	{
		using namespace UE::Sequencer;
		const TSharedPtr<ISequencer> Sequencer = GetSequencer();
		const FGuid Binding = ObjectBinding->GetObjectGuid();
		if (!Sequencer || !FAnimGenOfflineControlRigAuthoring::FindAvailableTrack(*Sequencer, Binding))
		{
			return;
		}
		const bool bShow = InColumnName == FCommonOutlinerNames::Nav ||
			(InColumnName == FCommonOutlinerNames::KeyFrame && !InParams.TreeViewRow->IsColumnVisible(FCommonOutlinerNames::Nav)) ||
			(InColumnName == FCommonOutlinerNames::Edit && !InParams.TreeViewRow->IsColumnVisible(FCommonOutlinerNames::Nav) &&
			 !InParams.TreeViewRow->IsColumnVisible(FCommonOutlinerNames::KeyFrame));
		if (!bShow)
		{
			return;
		}
		const TWeakPtr<ISequencer> WeakSequencer = Sequencer;
		const TSharedRef<FAnimGenOfflineCharacterEditingState> EditingState =
			MakeShared<FAnimGenOfflineCharacterEditingState>(WeakSequencer, Binding);
		EditingState->Bind(*Sequencer);
		GetEditBox()->AddSlot().AutoWidth().VAlign(VAlign_Center)
		[
			SNew(SCheckBox)
			.Style(FAppStyle::Get(), "Sequencer.Outliner.ToggleButton")
			.Type(ESlateCheckBoxType::ToggleButton)
			.IsFocusable(false)
			.IsEnabled_Lambda([WeakSequencer]()
			{
				const TSharedPtr<ISequencer> CurrentSequencer = WeakSequencer.Pin();
				return CurrentSequencer && CurrentSequencer->IsAllowedToChange();
			})
			.IsChecked_Lambda([EditingState]()
			{
				return EditingState->IsEditing()
					? ECheckBoxState::Unchecked : ECheckBoxState::Checked;
			})
			.OnCheckStateChanged_Lambda([WeakSequencer, Binding](ECheckBoxState State)
			{
				if (const TSharedPtr<ISequencer> CurrentSequencer = WeakSequencer.Pin())
				{
					FAnimGenOfflineControlRigAuthoring::SetEditing(*CurrentSequencer, Binding, State != ECheckBoxState::Checked);
				}
			})
			.ToolTipText_Lambda([EditingState]()
			{
				if (EditingState->IsEditing())
				{
					return LOCTEXT("EditingRig", "Edit Poses: click to view generated animation. Control Rig keys are preserved.");
				}
				if (!GetDefault<UAnimGenOfflineEditorSettings>()->IsPosingAllowedInViewMode())
				{
					return LOCTEXT("ViewingResultPosingDisabled", "View Generated: click to edit target poses with the Control Rig. The keyframe button can still capture this generated frame on each enabled target channel.");
				}
				return LOCTEXT("ViewingResult", "View Generated: drag a rig control to key and adjust this generated frame. Scrubbing resumes generated animation. Click to edit the interpolation between Control Rig keys.");
			})
			[
				SNew(SImage)
				.Image_Lambda([EditingState]()
				{
					return FAppStyle::GetBrush(EditingState->IsEditing()
						? "Icons.Edit" : "Icons.Visible");
				})
			]
		];
		GetEditBox()->AddSlot().AutoWidth().VAlign(VAlign_Center)
		[
			SNew(SButton)
			.ButtonStyle(FAppStyle::Get(), "NoBorder")
			.IsFocusable(false)
			.ToolTipText(LOCTEXT("CaptureGeneratedPoseButton", "Key the generated frame under the playhead on each enabled target channel while keeping the current edit/view mode."))
			.IsEnabled_Lambda([WeakSequencer]()
			{
				const TSharedPtr<ISequencer> CurrentSequencer = WeakSequencer.Pin();
				return CurrentSequencer && CurrentSequencer->IsAllowedToChange();
			})
			.OnClicked_Lambda([WeakSequencer, Binding]()
			{
				if (const TSharedPtr<ISequencer> CurrentSequencer = WeakSequencer.Pin())
				{
					TArray<UAnimGenOfflineGeneratorSection*> Sections;
					FAnimGenOfflineEditorHelpers::CollectAllGeneratorSectionsForBinding(*CurrentSequencer, Binding, Sections);
					const FFrameNumber Tick = CurrentSequencer->GetLocalTime().Time.FloorToFrame();
					for (UAnimGenOfflineGeneratorSection* Section : Sections)
					{
						if (Section && Section->IsActive() && Section->GetAnimSequence() && Section->GetRange().Contains(Tick))
						{
							FText Error;
							if (!FAnimGenOfflineControlRigAuthoring::AddKeyFromGeneratedPose(*CurrentSequencer, *Section, Error))
							{
								FAnimGenOfflineEditorHelpers::ShowNotification(LOCTEXT("PoseKeyFailed", "Could not key generated pose"), Error, SNotificationItem::CS_Fail);
							}
							break;
						}
					}
				}
				return FReply::Handled();
			})
			[
				SNew(SImage).Image(FAppStyle::GetBrush("Sequencer.KeyCircle"))
			]
		];
	}

	TSharedPtr<SWidget> FAnimGenOfflineGeneratorTrackEditor::BuildOutlinerEditColumnWidget(const FGuid& ObjectBinding, UMovieSceneTrack* Track, const FBuildEditWidgetParams& Params)
	{
		const TWeakObjectPtr<UMovieSceneTrack> WeakTrack = Track;
		const TSharedRef<SHorizontalBox> Controls = SNew(SHorizontalBox)
			+ SHorizontalBox::Slot().FillWidth(1.0f).HAlign(HAlign_Right).VAlign(VAlign_Center)
			[
				SNew(SImage)
				.Image(FAppStyle::GetBrush("Icons.WarningWithColor"))
				.Visibility_Lambda([WeakTrack]()
					{
						if (const UMovieSceneTrack* CurrentTrack = WeakTrack.Get())
						{
							for (const UMovieSceneSection* MovieSection : CurrentTrack->GetAllSections())
							{
								const UAnimGenOfflineGeneratorSection* Section = Cast<UAnimGenOfflineGeneratorSection>(MovieSection);
								if (Section && !Section->GetGenerationWarnings().IsEmpty())
								{
									return EVisibility::Visible;
								}
							}
						}
						return EVisibility::Collapsed;
					})
				.ToolTipText_Lambda([WeakTrack]()
					{
						TArray<FText> Messages;
						if (const UMovieSceneTrack* CurrentTrack = WeakTrack.Get())
						{
							const TArray<UMovieSceneSection*>& Sections = CurrentTrack->GetAllSections();
							int32 NumWarnings = 0;
							for (const UMovieSceneSection* MovieSection : Sections)
							{
								if (const UAnimGenOfflineGeneratorSection* Section = Cast<UAnimGenOfflineGeneratorSection>(MovieSection))
								{
									NumWarnings += Section->GetGenerationWarnings().Num();
								}
							}
							Messages.Reserve(NumWarnings);
							for (int32 SectionIndex = 0; SectionIndex < Sections.Num(); ++SectionIndex)
							{
								const UAnimGenOfflineGeneratorSection* Section = Cast<UAnimGenOfflineGeneratorSection>(Sections[SectionIndex]);
								if (Section && !Section->GetGenerationWarnings().IsEmpty())
								{
									const FText SectionNumber = FText::AsNumber(SectionIndex + 1);
									FText SectionLabel = FText::Format(LOCTEXT("WarningSectionLabel", "Section {0}"), SectionNumber);
									const UMovieScene* MovieScene = Section->GetTypedOuter<UMovieScene>();
									if (MovieScene && Section->HasStartFrame() && Section->HasEndFrame() && !Section->GetRange().IsEmpty())
									{
										const FFrameRate TickResolution = MovieScene->GetTickResolution();
										const FFrameRate DisplayRate = MovieScene->GetDisplayRate();
										const FFrameNumber FirstFrame = FFrameRate::TransformTime(Section->GetInclusiveStartFrame(), TickResolution, DisplayRate).FloorToFrame();
										const FFrameNumber LastFrame = FFrameRate::TransformTime(Section->GetExclusiveEndFrame(), TickResolution, DisplayRate).CeilToFrame() - 1;
										SectionLabel = FText::Format(LOCTEXT("WarningSectionFrameRange", "Section {0} (frames {1} to {2}, inclusive)"),
											SectionNumber, FText::AsNumber(FirstFrame.Value), FText::AsNumber(LastFrame.Value));
									}
									for (const FAnimGenOfflineGenerationWarning& Warning : Section->GetGenerationWarnings())
									{
										Messages.Add(FText::Format(LOCTEXT("SectionWarning", "{0}: {1}"), SectionLabel, Warning.Message));
									}
								}
							}
						}
						return FText::Join(FText::FromString(TEXT("\n")), Messages);
					})
			];

		return Controls;
	}

	void FAnimGenOfflineGeneratorTrackEditor::OnInitialize()
	{
		FAnimGenOfflineModule::RegisterSequencerForEdMode(GetSequencer());

		// Bind the generate-all chord into this sequencer's own command list, so it fires while the
		// Sequencer panel has keyboard focus and the toolbar button resolves its action and tooltip.
		const TSharedPtr<ISequencer> Sequencer = GetSequencer();
		if (Sequencer.IsValid())
		{
			const TWeakPtr<ISequencer> SequencerWeak = Sequencer.ToWeakPtr();
			Sequencer->GetCommandBindings()->MapAction(
				FAnimGenOfflineCommands::Get().GenerateAllAnimations,
				FExecuteAction::CreateLambda([SequencerWeak]()
					{
						const TSharedPtr<ISequencer> SequencerPtr = SequencerWeak.Pin();
						if (SequencerPtr.IsValid())
						{
							FAnimGenOfflineEditorHelpers::ExecuteGenerateAllAnimationsCommand(*SequencerPtr);
						}
					}),
				FCanExecuteAction::CreateLambda([SequencerWeak]()
					{
						const TSharedPtr<ISequencer> SequencerPtr = SequencerWeak.Pin();
						return SequencerPtr.IsValid()
							&& FAnimGenOfflineEditorHelpers::CanExecuteGenerateAllAnimationsCommand(*SequencerPtr);
					}));
		}
	}

	void FAnimGenOfflineGeneratorTrackEditor::Tick(float DeltaTime)
	{
		const UMovieScene* MovieScene = GetFocusedMovieScene();
		for (int32 SourceIndex = TrajectorySources.Num() - 1; SourceIndex >= 0; --SourceIndex)
		{
			UAnimGenOfflineGeneratorTrack* Sources = TrajectorySources[SourceIndex].Get();
			FGuid Binding;
			if (!Sources || !MovieScene || !MovieScene->FindTrackBinding(*Sources, Binding))
			{
				if (Sources)
				{
					UpdateActorTransformTrajectoryVisibility(*Sources, true);
				}
				TrajectorySources.RemoveAtSwap(SourceIndex);
			}
		}
		if (!MovieScene)
		{
			return;
		}
		for (const FMovieSceneBinding& Binding : MovieScene->GetBindings())
		{
			for (UMovieSceneTrack* Track : Binding.GetTracks())
			{
				UAnimGenOfflineGeneratorTrack* Sources = Cast<UAnimGenOfflineGeneratorTrack>(Track);
				if (Sources && (Sources->AuthoringTransformTrack || Sources->GeneratedTransformTrack ||
					!Sources->SuppressedTrajectorySettings.IsEmpty()))
				{
					TrajectorySources.AddUnique(Sources);
					UpdateActorTransformTrajectoryVisibility(*Sources);
				}
			}
		}
	}

	void FAnimGenOfflineGeneratorTrackEditor::OnRelease()
	{
		for (const TWeakObjectPtr<UAnimGenOfflineGeneratorTrack>& WeakSources : TrajectorySources)
		{
			if (UAnimGenOfflineGeneratorTrack* Sources = WeakSources.Get())
			{
				UpdateActorTransformTrajectoryVisibility(*Sources, true);
			}
		}
		TrajectorySources.Reset();
		const TSharedPtr<ISequencer> Sequencer = GetSequencer();
		if (Sequencer.IsValid())
		{
			Sequencer->GetCommandBindings()->UnmapAction(FAnimGenOfflineCommands::Get().GenerateAllAnimations);
		}

		FAnimGenOfflineModule::UnregisterSequencerForEdMode(GetSequencer());
	}

	void FAnimGenOfflineGeneratorTrackEditor::OnAddTrack(FGuid BindingGuid) const
	{
		UMovieScene* MovieScene = GetFocusedMovieScene();
		if (!MovieScene || MovieScene->IsReadOnly())
		{
			return;
		}

		const UAnimGenOfflineGeneratorSection* NewSection = AddTrackToBinding(*MovieScene, BindingGuid, GetSequencer().Get());
		if (!NewSection)
		{
			UE_LOGFMT(LogAnimGenOffline, Error, "FAnimGenOfflineGeneratorTrackEditor::OnAddTrack() - Failed to add a generated animation track.");
		}
	}

	bool FAnimGenOfflineGeneratorTrackEditor::CanAddTrackToBindingClass(const UClass* ObjectClass)
	{
		return ObjectClass && (ObjectClass->IsChildOf(USkeletalMeshComponent::StaticClass()) || ObjectClass->IsChildOf(AActor::StaticClass())
			|| ObjectClass->IsChildOf(UChildActorComponent::StaticClass()));
	}

	UAnimGenOfflineGeneratorSection* FAnimGenOfflineGeneratorTrackEditor::AddTrackToBinding(UMovieScene& MovieScene, const FGuid& BindingGuid,
		ISequencer* Sequencer)
	{
		if (!BindingGuid.IsValid() || !MovieScene.FindBinding(BindingGuid) || !UMovieScene::IsTrackClassAllowed(UAnimGenOfflineGeneratorTrack::StaticClass()))
		{
			return nullptr;
		}

		const FScopedTransaction Transaction(LOCTEXT("AddAnimGenOfflineGeneratorTrack_Transaction", "Add a generated animation track."));
		MovieScene.Modify();

		UAnimGenOfflineGeneratorTrack* NewTrack = MovieScene.AddTrack<UAnimGenOfflineGeneratorTrack>(BindingGuid);
		if (!NewTrack)
		{
			return nullptr;
		}

		UAnimGenOfflineGeneratorSection* NewSection = AddNewSection(&MovieScene, NewTrack);
		if (!NewSection)
		{
			// A track without a section is of no use, so the half made track goes and the caller reports the failure.
			MovieScene.RemoveTrack(*NewTrack);
			return nullptr;
		}

		// The actor of the binding was there before this track, so the track must never take it along when it is removed.
		FAnimGenOfflineEditorHelpers::InitializeActorOwnershipOfAddedSection(*NewSection);
		if (Sequencer)
		{
			Sequencer->OnAddTrack(NewTrack, BindingGuid);
		}
		return NewSection;
	}

	UAnimGenOfflineGeneratorSection* FAnimGenOfflineGeneratorTrackEditor::AddNewSection(const UMovieScene* MovieScene, UMovieSceneTrack* Track)
	{
		using namespace UE::MovieScene;

		if (!ensure(Track) || !ensure(MovieScene))
		{
			return nullptr;
		}

		const FScopedTransaction Transaction(LOCTEXT("AddSection_Transaction", "Add Generated Animation Section"));
		Track->Modify();

		UAnimGenOfflineGeneratorSection* NewSection = Cast<UAnimGenOfflineGeneratorSection>(Track->CreateNewSection());
		if (ensureMsgf(NewSection, TEXT("Track->CreateNewSection() returned unexpected type or null")))
		{
			// Start at the playback range start and last the shared default generator section duration.
			const TRange<FFrameNumber> PlaybackRange = MovieScene->GetPlaybackRange();
			const FFrameNumber SectionStart = (PlaybackRange.IsEmpty() || PlaybackRange.IsDegenerate())
				? FFrameNumber(0)
				: PlaybackRange.GetLowerBoundValue();
			const FFrameNumber SectionEnd = SectionStart + MovieScene->GetTickResolution().AsFrameNumber(DefaultGeneratorSectionDurationSeconds);
			NewSection->SetRange(TRange<FFrameNumber>(SectionStart, SectionEnd));
			Track->AddSection(*NewSection);
		}

		return NewSection;
	}

	TSharedRef<ISequencerSection> FAnimGenOfflineGeneratorTrackEditor::MakeSectionInterface(
		UMovieSceneSection& SectionObject,
		UMovieSceneTrack& Track,
		FGuid ObjectBinding)
	{
		check(SupportsType(SectionObject.GetOuter()->GetClass()));
		FAnimGenOfflineGeneratorSectionEditor* SectionEditor = new FAnimGenOfflineGeneratorSectionEditor(SectionObject, GetSequencer());
		TSharedRef<FAnimGenOfflineGeneratorSectionEditor> EditorRef = MakeShareable(SectionEditor);
		EditorRef->InitGenerator();
		return EditorRef;
	}

	void FAnimGenOfflineGeneratorTrackEditor::BuildObjectBindingTrackMenu(FMenuBuilder& MenuBuilder, const TArray<FGuid>& ObjectBindings,
	                                                                      const UClass* ObjectClass)
	{
		if (CanAddTrackToBindingClass(ObjectClass))
		{
			MenuBuilder.AddMenuEntry(
				LOCTEXT("AnimGenOfflineGeneratorTrack", "Generated Animation"),
				LOCTEXT("AnimGenOfflineGeneratorTrackTooltip", "Adds a generated animation track."),
				FSlateIcon(),
				FUIAction(
					FExecuteAction::CreateRaw(this, &FAnimGenOfflineGeneratorTrackEditor::OnAddTrack, ObjectBindings)
				)
			);
		}
	}

	void FAnimGenOfflineGeneratorTrackEditor::OnAddTrack(TArray<FGuid> ObjectBindings) const
	{
		for (const FGuid& Guid : ObjectBindings)
		{
			OnAddTrack(Guid);
		}
	}
} // namespace UE::AnimGenOffline

#undef LOCTEXT_NAMESPACE
