// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "ISequencerModule.h"
#include "Modules/ModuleManager.h"
#include "MovieSceneAnimationMixerLayer.h"
#include "MovieSceneAnimationMixerTrack.h"
#include "MVVM/AnimationMixerLayerModel.h"
#include "MVVM/Extensions/SuppressBoundObjectSelectionExtension.h"
#include "MVVM/ViewModels/TrackModel.h"
#include "Tracks/MovieSceneSkeletalAnimationTrack.h"
#include "UObject/Package.h"

/**
 * A layer that shows a child track takes on what the registered track model factories attach to that
 * track, the way a track shown on its own would.
 *
 * Control Rig registers a factory that stops its tracks from selecting the bound actor. A layer builds
 * its child's rows itself, so without this a Control Rig control picked on a layer selects the actor
 * too, and the viewport gizmo then rotates the whole character. The factory here stands in for Control
 * Rig's, which this module cannot depend on.
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FAnimMixerLayerModel_ChildTrackKeepsRegisteredSelectionSuppression,
	"MovieScene.AnimMixer.LayerModel.ChildTrackKeepsRegisteredSelectionSuppression",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FAnimMixerLayerModel_ChildTrackKeepsRegisteredSelectionSuppression::RunTest(const FString&)
{
	using namespace UE::Sequencer;

	UMovieSceneAnimationMixerTrack* MixerTrack = NewObject<UMovieSceneAnimationMixerTrack>(GetTransientPackage());
	UMovieSceneAnimationMixerLayer* Layer = NewObject<UMovieSceneAnimationMixerLayer>(MixerTrack);
	UMovieSceneSkeletalAnimationTrack* MarkedChild = NewObject<UMovieSceneSkeletalAnimationTrack>(MixerTrack);
	UMovieSceneSkeletalAnimationTrack* UnmarkedChild = NewObject<UMovieSceneSkeletalAnimationTrack>(MixerTrack);

	ISequencerModule& SequencerModule = FModuleManager::LoadModuleChecked<ISequencerModule>("Sequencer");

	// A factory registered before this one that already claims the track would decide for it, and the
	// test would then be about that factory rather than about the layer.
	for (const FOnCreateTrackModel& Delegate : SequencerModule.GetTrackModelDelegates())
	{
		if (Delegate.Execute(MarkedChild).IsValid())
		{
			AddError(TEXT("A registered track model factory already claims skeletal animation tracks, so the test's own factory would never be asked."));
			return false;
		}
	}

	const FDelegateHandle Handle = SequencerModule.RegisterTrackModel(FOnCreateTrackModel::CreateLambda(
		[MarkedChild](UMovieSceneTrack* InTrack) -> TSharedPtr<FTrackModel>
		{
			if (InTrack != MarkedChild)
			{
				return nullptr;
			}

			TSharedPtr<FTrackModel> TrackModel = MakeShared<FTrackModel>(InTrack);
			TrackModel->AddDynamicExtension<FSuppressBoundObjectSelectionExtension>();
			return TrackModel;
		}));

	{
		TSharedPtr<FAnimationMixerLayerModel> MarkedLayer = MakeShared<FAnimationMixerLayerModel>(MixerTrack, Layer, MarkedChild);
		TSharedPtr<FAnimationMixerLayerModel> UnmarkedLayer = MakeShared<FAnimationMixerLayerModel>(MixerTrack, Layer, UnmarkedChild);
		TSharedPtr<FAnimationMixerLayerModel> SectionLayer = MakeShared<FAnimationMixerLayerModel>(MixerTrack, Layer);

		// The track model constructs each layer once it is owned, the same way.
		MarkedLayer->OnConstruct();
		UnmarkedLayer->OnConstruct();
		SectionLayer->OnConstruct();

		TestNotNull(TEXT("A layer whose child track the factories mark does not select the bound actor"),
			MarkedLayer->CastDynamic<FSuppressBoundObjectSelectionExtension>());
		TestNull(TEXT("A layer whose child track the factories leave alone still selects the bound actor"),
			UnmarkedLayer->CastDynamic<FSuppressBoundObjectSelectionExtension>());
		TestNull(TEXT("A layer of sections still selects the bound actor"),
			SectionLayer->CastDynamic<FSuppressBoundObjectSelectionExtension>());
	}

	SequencerModule.UnregisterTrackModel(Handle);
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
