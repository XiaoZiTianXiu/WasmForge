// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AnimBusSectionMenuProvider.h"

#include "AnimMixerBusUtils.h"
#include "AnimMixerEditorBusUtils.h"
#include "Framework/MultiBox/MultiBoxBuilder.h"
#include "Framework/Notifications/NotificationManager.h"
#include "ISequencer.h"
#include "MovieSceneAnimBusSection.h"
#include "MovieSceneAnimationMixerTrack.h"
#include "MovieSceneAnimMixerEditorStyle.h"
#include "MovieSceneSequence.h"
#include "ScopedTransaction.h"
#include "Systems/MovieSceneAnimMixerSystem.h"
#include "Components/SkeletalMeshComponent.h"
#include "EntitySystem/MovieSceneEntitySystemLinker.h"
#include "GameFramework/Actor.h"
#include "Widgets/Input/SEditableTextBox.h"
#include "Widgets/Notifications/SNotificationList.h"

#define LOCTEXT_NAMESPACE "AnimBusSectionMenuProvider"

const UClass* FAnimBusSectionMenuProvider::GetHandledMixerItemClass() const
{
	return UMovieSceneAnimBusSection::StaticClass();
}

void FAnimBusSectionMenuProvider::PopulateAddMixerItemMenu(
	FMenuBuilder& MenuBuilder,
	TArray<FGuid> ObjectBindings,
	UMovieSceneTrack* Track,
	TSharedPtr<ISequencer> Sequencer,
	int32 RowIndex)
{
	UMovieSceneAnimationMixerTrack* MixerTrack = Cast<UMovieSceneAnimationMixerTrack>(Track);
	if (!MixerTrack || !Sequencer)
	{
		return;
	}

	// Gather the mixer tracks bound to this character. Used both to filter the
	// bus list and to run cycle checks in the submenu. Buses are scoped per bound
	// object, so only surface buses this character's own tracks reference.
	TArray<UMovieSceneAnimationMixerTrack*> TracksForObject =
		AnimMixerEditorBusUtils::GatherMixerTracksForSameObject(MixerTrack, *Sequencer);

	TArray<FName> KnownBuses = AnimMixerEditorBusUtils::GatherBusNamesFromTracks(TracksForObject);

	TWeakObjectPtr<UMovieSceneAnimationMixerTrack> WeakMixerTrack = MixerTrack;
	TWeakPtr<ISequencer> WeakSequencer = Sequencer;

	// Shared creation function used by both the known-bus entries and the new-bus text field
	TFunction<void(FName)> CreateBusSection = [WeakMixerTrack, RowIndex, WeakSequencer](FName InBusName)
	{
		TSharedPtr<ISequencer> Seq = WeakSequencer.Pin();
		UMovieSceneAnimationMixerTrack* MixTrack = WeakMixerTrack.Get();
		if (!Seq || !MixTrack || InBusName.IsNone())
		{
			return;
		}

		FScopedTransaction Transaction(LOCTEXT("AddBusSection", "Add Bus Section"));
		FText Error;
		if (!AnimMixerEditorBusUtils::AddBusSection(MixTrack, RowIndex, InBusName, Seq.Get(), &Error))
		{
			Transaction.Cancel();
			FNotificationInfo Info(Error);
			Info.ExpireDuration = 4.0f;
			FSlateNotificationManager::Get().AddNotification(Info);
			return;
		}

		Seq->NotifyMovieSceneDataChanged(EMovieSceneDataChangeType::MovieSceneStructureItemAdded);
	};

	MenuBuilder.AddSubMenu(
		LOCTEXT("BusSectionMenu", "Bus"),
		LOCTEXT("BusSectionMenuTooltip", "Add a bus section that reads from a named bus."),
		FNewMenuDelegate::CreateLambda([KnownBuses, CreateBusSection, WeakMixerTrack, TracksForObject](FMenuBuilder& SubMenuBuilder)
		{
			UMovieSceneAnimationMixerTrack* MixTrack = WeakMixerTrack.Get();

			for (const FName& BusName : KnownBuses)
			{
				const bool bWouldCycle = MixTrack &&
					FAnimMixerBusUtils::WouldBusSectionCreateCycle(BusName, MixTrack, TracksForObject);

				SubMenuBuilder.AddMenuEntry(
					FText::FromName(BusName),
					bWouldCycle
						? FText::Format(LOCTEXT("BusSectionCycleTooltip", "Cannot read from bus '{0}': would create a dependency cycle."), FText::FromName(BusName))
						: FText::Format(LOCTEXT("BusSectionEntryTooltip", "Read from bus '{0}'."), FText::FromName(BusName)),
					FSlateIcon(FMovieSceneAnimMixerEditorStyle::Get().GetStyleSetName(), "Tracks.Bus"),
					FUIAction(
						FExecuteAction::CreateLambda([CreateBusSection, BusName]() { CreateBusSection(BusName); }),
						FCanExecuteAction::CreateLambda([bWouldCycle]() { return !bWouldCycle; }))
				);
			}

			// "New Bus..." with inline text input
			TSharedRef<SEditableTextBox> TextBox = SNew(SEditableTextBox)
				.HintText(LOCTEXT("NewBusNameHint", "Enter bus name..."))
				.OnTextCommitted_Lambda([CreateBusSection](const FText& InText, ETextCommit::Type CommitType)
				{
					if (CommitType == ETextCommit::OnEnter && !InText.IsEmpty())
					{
						FName BusName(*InText.ToString());
						CreateBusSection(BusName);
						FSlateApplication::Get().DismissAllMenus();
					}
				});

			SubMenuBuilder.AddWidget(
				SNew(SHorizontalBox)
				+ SHorizontalBox::Slot()
				.Padding(4.0f)
				.FillWidth(1.0f)
				[
					TextBox
				],
				LOCTEXT("NewBusLabel", "New Bus..."),
				/*bNoIndent=*/ true
			);
		}),
		/*bInOpenSubMenuOnClick=*/ false,
		FSlateIcon(FMovieSceneAnimMixerEditorStyle::Get().GetStyleSetName(), "Tracks.Bus")
	);
}

#undef LOCTEXT_NAMESPACE
