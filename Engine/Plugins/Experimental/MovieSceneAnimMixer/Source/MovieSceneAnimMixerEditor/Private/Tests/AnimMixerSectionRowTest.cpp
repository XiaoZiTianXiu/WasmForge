// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "MovieScene.h"
#include "MovieSceneAnimTransitionSectionBase.h"
#include "MovieSceneAnimationMaskDecoration.h"
#include "MovieSceneAnimationMixerLayer.h"
#include "MovieSceneAnimationMixerTrack.h"
#include "MovieSceneSection.h"
#include "Tracks/MovieSceneFloatTrack.h"
#include "UObject/Package.h"

namespace UE::MovieScene::Tests::AnimMixerSectionRow
{
	/** Adds a two-second section, in the movie scene's tick resolution, starting StartSeconds in. */
	UMovieSceneSection* AddSectionOnRow(UMovieSceneAnimationMixerTrack& MixerTrack, int32 RowIndex, double StartSeconds = 0.0)
	{
		const FFrameRate TickResolution = MixerTrack.GetTypedOuter<UMovieScene>()->GetTickResolution();
		UMovieSceneSection* Section = MixerTrack.CreateNewSection();
		Section->SetRange(TRange<FFrameNumber>(TickResolution.AsFrameNumber(StartSeconds), TickResolution.AsFrameNumber(StartSeconds + 2.0)));
		Section->SetRowIndex(RowIndex);
		// The base track's add, as the Mixer's own adds use: the animation track's add would re-place the row.
		MixerTrack.UMovieSceneTrack::AddSection(*Section);
		return Section;
	}

	bool IsOnLayer(const UMovieSceneAnimationMixerTrack& MixerTrack, UMovieSceneSection* Section, int32 LayerIndex)
	{
		const UMovieSceneAnimationMixerLayer* Layer = MixerTrack.GetLayer(LayerIndex);
		return Layer && Layer->ContainsSection(Section);
	}
}

/**
 * A section's layer follows its row whoever sets the row, so a section moved by a raw row change (from a script, a
 * Blueprint or native code) blends on the layer it is shown on. Rows the track cannot take are put back.
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FAnimMixerTrack_SectionRowChangeMovesItsLayer,
	"MovieScene.AnimMixer.Track.SectionRowChangeMovesItsLayer",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FAnimMixerTrack_SectionRowChangeMovesItsLayer::RunTest(const FString&)
{
	using namespace UE::MovieScene::Tests::AnimMixerSectionRow;

	UMovieScene* MovieScene = NewObject<UMovieScene>(GetTransientPackage());
	UMovieSceneAnimationMixerTrack* MixerTrack = NewObject<UMovieSceneAnimationMixerTrack>(MovieScene);
	UMovieSceneSection* First = AddSectionOnRow(*MixerTrack, 0);
	UMovieSceneSection* Second = AddSectionOnRow(*MixerTrack, 1);
	if (!IsOnLayer(*MixerTrack, First, 0) || !IsOnLayer(*MixerTrack, Second, 1))
	{
		AddError(TEXT("Sections added on rows 0 and 1 are not on layers 0 and 1."));
		return false;
	}

	First->SetRowIndex(1);
	TestTrue(TEXT("A section whose row is set joins that row's layer"), IsOnLayer(*MixerTrack, First, 1));
	TestFalse(TEXT("It leaves the layer it was on"), IsOnLayer(*MixerTrack, First, 0));

	const int32 NewLastRow = MixerTrack->GetLayers().Num();
	Second->SetRowIndex(NewLastRow);
	TestTrue(TEXT("A section set one row past the last layer gets a new layer"), IsOnLayer(*MixerTrack, Second, NewLastRow));

	AddExpectedMessage(TEXT("section \\S+ cannot move to row"), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, 2);
	First->SetRowIndex(MixerTrack->GetLayers().Num() + 5);
	TestEqual(TEXT("A row past the new-layer row is refused and the row put back"), First->GetRowIndex(), 1);
	TestTrue(TEXT("A refused section stays on its layer"), IsOnLayer(*MixerTrack, First, 1));

	const int32 ChildTrackRow = MixerTrack->GetLayers().Num();
	MixerTrack->InsertLayer(ChildTrackRow)->SetChildTrack(NewObject<UMovieSceneFloatTrack>(MixerTrack));
	First->SetRowIndex(ChildTrackRow);
	TestEqual(TEXT("A layer holding a child track is refused and the row put back"), First->GetRowIndex(), 1);
	TestTrue(TEXT("A section refused by a child-track layer stays on its layer"), IsOnLayer(*MixerTrack, First, 1));

	UMovieSceneAnimationMaskDecoration* Mask = MixerTrack->GetLayer(0)->GetOrCreateDecoration<UMovieSceneAnimationMaskDecoration>();
	UMovieSceneSection* MaskSection = Mask->CreateNewSection();
	MaskSection->SetRange(TRange<FFrameNumber>(0, 1000));
	MaskSection->SetRowIndex(0);
	Mask->AddSection(MaskSection);

	AddExpectedMessage(TEXT("follows its decoration and stays on layer"), ELogVerbosity::Warning);
	MaskSection->SetRowIndex(1);
	TestEqual(TEXT("A mask section stays on its layer's row"), MaskSection->GetRowIndex(), 0);
	return true;
}

/**
 * Every index of the layer list holds a layer: a section added on a row past the last layer, as a paste can do, gets
 * empty layers before it rather than empty entries.
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FAnimMixerTrack_SectionPastLastLayerGetsLayersBeforeIt,
	"MovieScene.AnimMixer.Track.SectionPastLastLayerGetsLayersBeforeIt",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FAnimMixerTrack_SectionPastLastLayerGetsLayersBeforeIt::RunTest(const FString&)
{
	using namespace UE::MovieScene::Tests::AnimMixerSectionRow;

	UMovieScene* MovieScene = NewObject<UMovieScene>(GetTransientPackage());
	UMovieSceneAnimationMixerTrack* MixerTrack = NewObject<UMovieSceneAnimationMixerTrack>(MovieScene);
	AddSectionOnRow(*MixerTrack, 0);
	UMovieSceneSection* Far = AddSectionOnRow(*MixerTrack, 3);

	TestEqual(TEXT("The layer list reaches the section's row"), MixerTrack->GetLayers().Num(), 4);
	TestFalse(TEXT("No entry of the layer list is empty"), MixerTrack->GetLayers().Contains(nullptr));
	TestTrue(TEXT("The section is on the layer at its row"), IsOnLayer(*MixerTrack, Far, 3));
	return true;
}

/** A section of the track that no layer lists joins the layer at its row when its row is set. */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FAnimMixerTrack_SectionInNoLayerJoinsLayerAtItsRow,
	"MovieScene.AnimMixer.Track.SectionInNoLayerJoinsLayerAtItsRow",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FAnimMixerTrack_SectionInNoLayerJoinsLayerAtItsRow::RunTest(const FString&)
{
	using namespace UE::MovieScene::Tests::AnimMixerSectionRow;

	UMovieScene* MovieScene = NewObject<UMovieScene>(GetTransientPackage());
	UMovieSceneAnimationMixerTrack* MixerTrack = NewObject<UMovieSceneAnimationMixerTrack>(MovieScene);
	UMovieSceneSection* Orphan = AddSectionOnRow(*MixerTrack, 0);
	AddSectionOnRow(*MixerTrack, 1);
	MixerTrack->GetLayer(0)->RemoveSection(Orphan);

	Orphan->SetRowIndex(1);
	TestTrue(TEXT("The section is on the layer at its new row"), IsOnLayer(*MixerTrack, Orphan, 1));
	return true;
}

/** A transition moved off the row of the sections it blends is put back, so a stray row change cannot delete it. */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FAnimMixerTrack_TransitionStaysWithItsSections,
	"MovieScene.AnimMixer.Track.TransitionStaysWithItsSections",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FAnimMixerTrack_TransitionStaysWithItsSections::RunTest(const FString&)
{
	using namespace UE::MovieScene::Tests::AnimMixerSectionRow;

	UMovieScene* MovieScene = NewObject<UMovieScene>(GetTransientPackage());
	UMovieSceneAnimationMixerTrack* MixerTrack = NewObject<UMovieSceneAnimationMixerTrack>(MovieScene);
	UMovieSceneSection* From = AddSectionOnRow(*MixerTrack, 0, 0.0);
	UMovieSceneSection* To = AddSectionOnRow(*MixerTrack, 0, 1.0);
	AddSectionOnRow(*MixerTrack, 1, 10.0);
	UMovieSceneAnimTransitionSectionBase* Transition = MixerTrack->FindTransitionForPair(From, To);
	if (!Transition)
	{
		AddError(TEXT("Overlapping sections on one layer did not get a transition."));
		return false;
	}

	AddExpectedMessage(TEXT("cannot move to row 1"), ELogVerbosity::Warning);
	Transition->SetRowIndex(1);
	TestEqual(TEXT("The transition's row is put back"), Transition->GetRowIndex(), 0);
	TestTrue(TEXT("The transition is still on its sections' layer"), IsOnLayer(*MixerTrack, Transition, 0));
	TestTrue(TEXT("The sections still blend through the same transition"), MixerTrack->FindTransitionForPair(From, To) == Transition);
	return true;
}

namespace UE::MovieScene::Tests::AnimMixerSectionRow
{
	/** Move Sections to RowIndex as one change, the way the track area drop moves a selection. */
	void MoveTogether(UMovieSceneAnimationMixerTrack& MixerTrack, TArrayView<UMovieSceneSection* const> Sections, int32 RowIndex)
	{
		MixerTrack.BeginSectionRowChanges();
		for (UMovieSceneSection* Section : Sections)
		{
			Section->SetRowIndex(RowIndex);
		}
		MixerTrack.EndSectionRowChanges();
	}
}

/**
 * Sections moved to another layer as one change keep the transitions between them: a pair keeps its transition, a
 * chain of three keeps both, a pair the move splits loses its transition, sections brought together from different
 * layers get a new one, and a transition that would blend more than two overlapping sections on the target is removed.
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FAnimMixerTrack_SectionsMovedTogetherKeepTheirTransitions,
	"MovieScene.AnimMixer.Track.SectionsMovedTogetherKeepTheirTransitions",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FAnimMixerTrack_SectionsMovedTogetherKeepTheirTransitions::RunTest(const FString&)
{
	using namespace UE::MovieScene::Tests::AnimMixerSectionRow;

	auto MakeTrack = []()
	{
		UMovieScene* MovieScene = NewObject<UMovieScene>(GetTransientPackage());
		return NewObject<UMovieSceneAnimationMixerTrack>(MovieScene);
	};

	{
		UMovieSceneAnimationMixerTrack* MixerTrack = MakeTrack();
		UMovieSceneSection* From = AddSectionOnRow(*MixerTrack, 0, 0.0);
		UMovieSceneSection* To = AddSectionOnRow(*MixerTrack, 0, 1.0);
		AddSectionOnRow(*MixerTrack, 1, 10.0);
		UMovieSceneAnimTransitionSectionBase* Transition = MixerTrack->FindTransitionForPair(From, To);
		MoveTogether(*MixerTrack, { From, To }, 1);
		TestTrue(TEXT("A pair moved together blends through the same transition"), Transition && MixerTrack->FindTransitionForPair(From, To) == Transition);
		TestTrue(TEXT("The pair's transition is on the target layer"), Transition && IsOnLayer(*MixerTrack, Transition, 1));
	}

	{
		UMovieSceneAnimationMixerTrack* MixerTrack = MakeTrack();
		UMovieSceneSection* First = AddSectionOnRow(*MixerTrack, 0, 0.0);
		UMovieSceneSection* Second = AddSectionOnRow(*MixerTrack, 0, 1.5);
		UMovieSceneSection* Third = AddSectionOnRow(*MixerTrack, 0, 3.0);
		AddSectionOnRow(*MixerTrack, 1, 10.0);
		UMovieSceneAnimTransitionSectionBase* FirstTransition = MixerTrack->FindTransitionForPair(First, Second);
		UMovieSceneAnimTransitionSectionBase* SecondTransition = MixerTrack->FindTransitionForPair(Second, Third);
		MoveTogether(*MixerTrack, { First, Second, Third }, 1);
		TestTrue(TEXT("A chain of three keeps its first transition"), FirstTransition && MixerTrack->FindTransitionForPair(First, Second) == FirstTransition);
		TestTrue(TEXT("A chain of three keeps its second transition"), SecondTransition && MixerTrack->FindTransitionForPair(Second, Third) == SecondTransition);
	}

	{
		UMovieSceneAnimationMixerTrack* MixerTrack = MakeTrack();
		UMovieSceneSection* Moved = AddSectionOnRow(*MixerTrack, 0, 0.0);
		UMovieSceneSection* Stayed = AddSectionOnRow(*MixerTrack, 0, 1.0);
		AddSectionOnRow(*MixerTrack, 1, 10.0);
		UMovieSceneAnimTransitionSectionBase* Transition = MixerTrack->FindTransitionForPair(Moved, Stayed);
		MoveTogether(*MixerTrack, { Moved }, 1);
		TestNull(TEXT("A pair the move splits no longer blends"), MixerTrack->FindTransitionForPair(Moved, Stayed));
		TestFalse(TEXT("The split pair's transition is removed"), Transition && MixerTrack->GetAllSections().Contains(Transition));
	}

	{
		UMovieSceneAnimationMixerTrack* MixerTrack = MakeTrack();
		UMovieSceneSection* FromFirstLayer = AddSectionOnRow(*MixerTrack, 0, 0.0);
		UMovieSceneSection* FromSecondLayer = AddSectionOnRow(*MixerTrack, 1, 1.0);
		AddSectionOnRow(*MixerTrack, 2, 10.0);
		MoveTogether(*MixerTrack, { FromFirstLayer, FromSecondLayer }, 2);
		TestNotNull(TEXT("Sections brought together from different layers get a transition"), MixerTrack->FindTransitionForPair(FromFirstLayer, FromSecondLayer));
	}

	{
		UMovieSceneAnimationMixerTrack* MixerTrack = MakeTrack();
		UMovieSceneSection* From = AddSectionOnRow(*MixerTrack, 0, 0.0);
		UMovieSceneSection* To = AddSectionOnRow(*MixerTrack, 0, 1.0);
		AddSectionOnRow(*MixerTrack, 1, 0.5);
		UMovieSceneAnimTransitionSectionBase* Transition = MixerTrack->FindTransitionForPair(From, To);
		MoveTogether(*MixerTrack, { From, To }, 1);
		TestFalse(TEXT("A transition over three overlapping sections on the target is removed"), Transition && MixerTrack->GetAllSections().Contains(Transition));
	}
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
