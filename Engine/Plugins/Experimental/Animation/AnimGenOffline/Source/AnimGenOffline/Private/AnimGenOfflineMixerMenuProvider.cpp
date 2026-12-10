// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AnimGenOfflineMixerMenuProvider.h"

#include "AnimGenOfflineEditorHelpers.h"
#include "AnimGenOfflineGeneratorSection.h"
#include "Framework/MultiBox/MultiBoxBuilder.h"
#include "ISequencer.h"
#include "MovieSceneAnimationMixerTrack.h"
#include "ScopedTransaction.h"

#define LOCTEXT_NAMESPACE "AnimGenOfflineMixerMenuProvider"

namespace UE::AnimGenOffline
{
	const UClass* FAnimGenOfflineMixerMenuProvider::GetHandledMixerItemClass() const
	{
		return UAnimGenOfflineGeneratorSection::StaticClass();
	}

	void FAnimGenOfflineMixerMenuProvider::PopulateAddMixerItemMenu(FMenuBuilder& MenuBuilder, TArray<FGuid> ObjectBindings,
		UMovieSceneTrack* Track, TSharedPtr<ISequencer> Sequencer, int32 RowIndex)
	{
		UMovieSceneAnimationMixerTrack* MixerTrack = Cast<UMovieSceneAnimationMixerTrack>(Track);
		if (!MixerTrack || !Sequencer)
		{
			return;
		}

		const TWeakObjectPtr<UMovieSceneAnimationMixerTrack> WeakMixerTrack = MixerTrack;
		const TWeakPtr<ISequencer> WeakSequencer = Sequencer;
		MenuBuilder.AddMenuEntry(
			UAnimGenOfflineGeneratorSection::StaticClass()->GetDisplayNameText(),
			LOCTEXT("AddGeneratedAnimationTooltip", "Adds a Generated Animation section with the default pose generator at the current time."),
			FSlateIcon(),
			FUIAction(FExecuteAction::CreateLambda([WeakMixerTrack, WeakSequencer, RowIndex]()
			{
				UMovieSceneAnimationMixerTrack* LiveMixerTrack = WeakMixerTrack.Get();
				const TSharedPtr<ISequencer> LiveSequencer = WeakSequencer.Pin();
				if (!LiveMixerTrack || !LiveSequencer)
				{
					return;
				}

				FScopedTransaction Transaction(LOCTEXT("AddGeneratedAnimationTransaction", "Add Generated Animation Section"));
				const int32 NewRowIndex = RowIndex != INDEX_NONE ? RowIndex : LiveMixerTrack->ComputeNextAvailableRowIndex();
				const FFrameNumber StartFrame = LiveSequencer->GetLocalTime().Time.FloorToFrame();
				if (!FAnimGenOfflineEditorHelpers::AddMixerGeneratorSection(*LiveMixerTrack, NewRowIndex, StartFrame))
				{
					Transaction.Cancel();
					return;
				}
				LiveSequencer->NotifyMovieSceneDataChanged(EMovieSceneDataChangeType::MovieSceneStructureItemAdded);
			})));
	}
}

#undef LOCTEXT_NAMESPACE
