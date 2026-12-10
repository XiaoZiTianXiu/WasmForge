// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "MovieSceneAnimationMixerTrack.h"
#include "MVVM/AnimationMixerLayerModel.h"
#include "MovieSceneTrack.h"
#include "UObject/Package.h"

/**
 * Per-row state (deactivation and row metadata such as conditions) belongs to a layer, so it moves with the layer when
 * a layer is inserted above it or removed above it, and goes away with the layer it belongs to. The layers here hold
 * no sections, so the rows are only known to the track through its layers.
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FAnimMixerTrack_LayerRowStateFollowsInsertAndRemove,
	"MovieScene.AnimMixer.Track.LayerRowStateFollowsInsertAndRemove",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FAnimMixerTrack_LayerRowStateFollowsInsertAndRemove::RunTest(const FString&)
{
	UMovieSceneAnimationMixerTrack* MixerTrack = NewObject<UMovieSceneAnimationMixerTrack>(GetTransientPackage());
	MixerTrack->InsertLayer(0);
	MixerTrack->InsertLayer(1);
	MixerTrack->InsertLayer(2);
	MixerTrack->SetRowEvalDisabled(true, 1);
	MixerTrack->FindOrAddTrackRowMetadata(2);

	MixerTrack->InsertLayer(0);
	TestFalse(TEXT("A layer inserted above leaves the new row active"), MixerTrack->IsRowEvalDisabled(0) || MixerTrack->IsRowEvalDisabled(1));
	TestTrue(TEXT("A deactivated layer stays deactivated when a layer is inserted above it"), MixerTrack->IsRowEvalDisabled(2));
	TestNull(TEXT("Row metadata leaves the row its layer moved off"), MixerTrack->FindTrackRowMetadata(2));
	TestNotNull(TEXT("Row metadata moves down with its layer"), MixerTrack->FindTrackRowMetadata(3));

	TestTrue(TEXT("Removing the top layer succeeds"), MixerTrack->RemoveLayer(0));
	TestTrue(TEXT("A deactivated layer stays deactivated when a layer above it is removed"), MixerTrack->IsRowEvalDisabled(1));
	TestFalse(TEXT("The row it moved off is active"), MixerTrack->IsRowEvalDisabled(2));
	TestNotNull(TEXT("Row metadata moves up with its layer"), MixerTrack->FindTrackRowMetadata(2));
	TestNull(TEXT("The vacated last row has no metadata"), MixerTrack->FindTrackRowMetadata(3));

	TestTrue(TEXT("Removing the deactivated layer succeeds"), MixerTrack->RemoveLayer(1));
	TestFalse(TEXT("The deactivation goes with its layer"), MixerTrack->IsRowEvalDisabled(0) || MixerTrack->IsRowEvalDisabled(1));
	TestNotNull(TEXT("The remaining layer keeps its row metadata"), MixerTrack->FindTrackRowMetadata(1));
	return true;
}

/**
 * Moving a layer and deleting a layer from its outliner row keep per-row state with the layers too: both go through the
 * track, the same as inserting and removing.
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FAnimMixerTrack_LayerRowStateFollowsMoveAndOutlinerDelete,
	"MovieScene.AnimMixer.Track.LayerRowStateFollowsMoveAndOutlinerDelete",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FAnimMixerTrack_LayerRowStateFollowsMoveAndOutlinerDelete::RunTest(const FString&)
{
	UMovieSceneAnimationMixerTrack* MixerTrack = NewObject<UMovieSceneAnimationMixerTrack>(GetTransientPackage());
	MixerTrack->InsertLayer(0);
	MixerTrack->InsertLayer(1);
	MixerTrack->InsertLayer(2);
	UMovieSceneAnimationMixerLayer* Deactivated = MixerTrack->GetLayer(1);
	MixerTrack->SetRowEvalDisabled(true, 1);

	TestTrue(TEXT("Moving the deactivated layer to the top succeeds"), MixerTrack->MoveLayer(1, 0));
	TestTrue(TEXT("The deactivation moves with its layer"), MixerTrack->GetLayer(0) == Deactivated && MixerTrack->IsRowEvalDisabled(0));
	TestFalse(TEXT("The row it moved off is active"), MixerTrack->IsRowEvalDisabled(1));

	TSharedPtr<UE::Sequencer::FAnimationMixerLayerModel> TopRow = MakeShared<UE::Sequencer::FAnimationMixerLayerModel>(MixerTrack, MixerTrack->GetLayer(1));
	TopRow->Delete();
	TestEqual(TEXT("Deleting a layer row removes the layer"), MixerTrack->GetLayers().Num(), 2);
	TestTrue(TEXT("A layer deleted below the deactivated one leaves it deactivated"), MixerTrack->GetLayer(0) == Deactivated && MixerTrack->IsRowEvalDisabled(0));

	TSharedPtr<UE::Sequencer::FAnimationMixerLayerModel> DeactivatedRow = MakeShared<UE::Sequencer::FAnimationMixerLayerModel>(MixerTrack, Deactivated);
	DeactivatedRow->Delete();
	TestFalse(TEXT("Deleting the deactivated layer's row takes its deactivation with it"), MixerTrack->IsRowEvalDisabled(0));
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
