// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "MovieSceneAnimationMaskDecoration.h"
#include "MovieSceneAnimationMixerLayer.h"
#include "MovieSceneAnimationMixerTrack.h"
#include "MVVM/AnimationMixerLayerModel.h"
#include "MVVM/ViewModels/DecorationOutlinerModel.h"
#include "MVVM/ViewModels/SectionOutlinerModel.h"
#include "Sections/MovieSceneSkeletalAnimationSection.h"
#include "UObject/Package.h"

/**
 * Layer, section and decoration rows each take an outliner identifier of their own, unique among their siblings.
 * Sequencer saves expansion and selection by the path these identifiers build, so sibling rows that share one would
 * share that state.
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FAnimMixerLayerModel_RowsHaveTheirOwnIdentifiers,
	"MovieScene.AnimMixer.LayerModel.RowsHaveTheirOwnIdentifiers",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FAnimMixerLayerModel_RowsHaveTheirOwnIdentifiers::RunTest(const FString&)
{
	using namespace UE::Sequencer;

	UMovieSceneAnimationMixerTrack* MixerTrack = NewObject<UMovieSceneAnimationMixerTrack>(GetTransientPackage());
	UMovieSceneAnimationMixerLayer* FirstLayer = NewObject<UMovieSceneAnimationMixerLayer>(MixerTrack);
	UMovieSceneAnimationMixerLayer* SecondLayer = NewObject<UMovieSceneAnimationMixerLayer>(MixerTrack);
	UMovieSceneSkeletalAnimationSection* FirstSection = NewObject<UMovieSceneSkeletalAnimationSection>(MixerTrack);
	UMovieSceneSkeletalAnimationSection* SecondSection = NewObject<UMovieSceneSkeletalAnimationSection>(MixerTrack);
	UMovieSceneAnimationMaskDecoration* Mask = NewObject<UMovieSceneAnimationMaskDecoration>(FirstLayer);
	
	TSharedPtr<FAnimationMixerLayerModel> FirstLayerRow = MakeShared<FAnimationMixerLayerModel>(MixerTrack, FirstLayer);
	TSharedPtr<FAnimationMixerLayerModel> SecondLayerRow = MakeShared<FAnimationMixerLayerModel>(MixerTrack, SecondLayer);
	TSharedPtr<FSectionOutlinerModel> FirstSectionRow = MakeShared<FSectionOutlinerModel>(FirstSection, nullptr);
	TSharedPtr<FSectionOutlinerModel> SecondSectionRow = MakeShared<FSectionOutlinerModel>(SecondSection, nullptr);
	TSharedPtr<FDecorationOutlinerModel> MaskRow = MakeShared<FDecorationOutlinerModel>(MixerTrack, FirstLayer, Mask);

	TestEqual(TEXT("A layer row is identified by its layer"), FirstLayerRow->GetIdentifier(), FirstLayer->GetFName());
	TestNotEqual(TEXT("Two layer rows of one track differ"), FirstLayerRow->GetIdentifier(), SecondLayerRow->GetIdentifier());
	TestEqual(TEXT("A section row is identified by its section"), FirstSectionRow->GetIdentifier(), FirstSection->GetFName());
	TestNotEqual(TEXT("Two section rows of one track differ"), FirstSectionRow->GetIdentifier(), SecondSectionRow->GetIdentifier());
	TestEqual(TEXT("A decoration row is identified by its decoration"), MaskRow->GetIdentifier(), Mask->GetFName());
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
