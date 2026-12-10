// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "DoodleSequencerFunctions.h"
#include "Channels/MovieSceneFloatChannel.h"
#include "DoodleScene.h"
#include "ISequencer.h"
#include "Misc/FrameNumber.h"
#include "Misc/QualifiedFrameTime.h"
#include "MovieScene.h"
#include "MovieSceneDoodleBinding.h"
#include "ScopedTransaction.h"
#include "Sections/MovieSceneFloatSection.h"
#include "SequencerUtilities.h"
#include "Templates/SharedPointer.h"
#include "Tracks/MovieSceneFloatTrack.h"

#define LOCTEXT_NAMESPACE "DoodleSequencerFunctions"

namespace UE::Doodle
{

bool IsDoodleBindingAllowed()
{
	return UMovieScene::IsCustomBindingClassAllowed(UMovieSceneDoodleBinding::StaticClass());
}

bool CreateDoodleBinding(TSharedPtr<ISequencer> InSequencer, UMovieSceneDoodleBinding** OutBinding, FGuid* OutBindingId)
{
	if (!InSequencer.IsValid() || !IsDoodleBindingAllowed())
	{
		return false;
	}

	UMovieSceneSequence* const Sequence = InSequencer->GetFocusedMovieSceneSequence();
	if (!Sequence)
	{
		return false;
	}

	UMovieScene* const MovieScene = Sequence->GetMovieScene();
	if (!MovieScene)
	{
		return false;
	}

	UMovieSceneDoodleBinding* const CustomBindingCDO = GetMutableDefault<UMovieSceneDoodleBinding>();
	if (!ensure(CustomBindingCDO))
	{
		return false;
	}

	UMovieSceneDoodleBinding* const NewBinding = Cast<UMovieSceneDoodleBinding>(CustomBindingCDO->CreateNewCustomBinding(nullptr, *MovieScene));
	if (!ensure(NewBinding))
	{
		return false;
	}

	Sequencer::FCreateBindingParams Params;
	Params.bAllowCustomBinding = true;
	Params.CustomBinding = NewBinding;
	Params.bSetupDefaults = false; // Don't set up defaults (e.g. transform track) as it doesn't make sense here.

	FScopedTransaction Transaction(LOCTEXT("AddDoodle", "Add Doodle Scene"));

	const FGuid BindingId = FSequencerUtilities::CreateOrReplaceBinding(InSequencer.ToSharedRef(), /*Object*/nullptr, Params);
	if (!BindingId.IsValid())
	{
		Transaction.Cancel();
		return false;
	}

	UMovieSceneFloatTrack* const Track = NewObject<UMovieSceneFloatTrack>(MovieScene, NAME_None, RF_Transactional);

	const FName OpacityPropertyName = UDoodleSceneObject::GetGlobalOpacityPropertyName();
	Track->SetPropertyNameAndPath(OpacityPropertyName, OpacityPropertyName.ToString());

	UMovieSceneFloatSection* const Section = CastChecked<UMovieSceneFloatSection>(Track->CreateNewSection());
	constexpr double EaseTime = 0.125;
	const int32 EaseDuration = MovieScene->GetTickResolution().AsFrameNumber(EaseTime).Value;
	const int32 SectionDuration = 1 + 2 * EaseDuration;
	const FFrameNumber PlayheadTime = InSequencer->GetLocalTime().ConvertTo(MovieScene->GetTickResolution()).FloorToFrame();
	const FFrameNumber SectionStartTime = PlayheadTime - FFrameNumber(SectionDuration / 2);

	Section->GetChannel().SetDefault(1.f);
	Section->EvalOptions.EnableAndSetCompletionMode(EMovieSceneCompletionMode::RestoreState);
	Section->InitialPlacementOnRow(Track->GetAllSections(), SectionStartTime, SectionDuration, /*InRowIndex*/0);
	Section->Easing.bManualEaseIn = true;
	Section->Easing.ManualEaseInDuration = EaseDuration;
	Section->Easing.bManualEaseOut = true;
	Section->Easing.ManualEaseOutDuration = EaseDuration;

	Track->AddSection(*Section);

	if (!MovieScene->AddGivenTrack(Track, BindingId))
	{
		Transaction.Cancel();
		return false;
	}

	InSequencer->OnAddTrack(Track, BindingId);

	if (OutBinding)
	{
		*OutBinding = NewBinding;
	}
	if (OutBindingId)
	{
		*OutBindingId = BindingId;
	}
	return true;
}

} // UE::Doodle

#undef LOCTEXT_NAMESPACE
