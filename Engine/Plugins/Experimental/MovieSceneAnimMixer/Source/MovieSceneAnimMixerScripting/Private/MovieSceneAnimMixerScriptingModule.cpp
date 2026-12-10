// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MovieSceneAnimMixerScriptingModule.h"

#include "Channels/MovieSceneChannelProxy.h"
#include "ExtensionLibraries/MovieSceneSectionExtensions.h"
#include "KeysAndChannels/MovieSceneScriptingByte.h"
#include "MovieSceneAnimMixerBakeExtensions.h"
#include "MovieSceneAnimMixerLayerExtensions.h"
#include "MovieSceneAnimMixerTargetExtensions.h"
#include "MovieSceneRootMotionDecorationExtensions.h"
#include "MovieSceneAnimMixerTrackExtensions.h"
#include "MovieSceneAnimMixerTransitionExtensions.h"
#include "MovieSceneDecorationContainerExtensions.h"
#include "MovieSceneAnimationMixerTrack.h"
#include "MovieSceneSection.h"
#include "MovieSceneSequence.h"
#include "Templates/SubclassOf.h"
#include "UObject/Package.h"
#include "UObject/UObjectGlobals.h"

IMPLEMENT_MODULE(FMovieSceneAnimMixerScriptingModule, MovieSceneAnimMixerScripting)

void FMovieSceneAnimMixerScriptingModule::StartupModule()
{
	RootMotionToolsetRegistration.Emplace(UMovieSceneRootMotionDecorationExtensions::StaticClass());
	TrackToolsetRegistration.Emplace(UMovieSceneAnimMixerTrackExtensions::StaticClass());
	LayerToolsetRegistration.Emplace(UMovieSceneAnimMixerLayerExtensions::StaticClass());
	TransitionToolsetRegistration.Emplace(UMovieSceneAnimMixerTransitionExtensions::StaticClass());
	DecorationToolsetRegistration.Emplace(UMovieSceneDecorationContainerExtensions::StaticClass());
	TargetToolsetRegistration.Emplace(UMovieSceneAnimMixerTargetExtensions::StaticClass());
	BakeToolsetRegistration.Emplace(UMovieSceneAnimMixerBakeExtensions::StaticClass());

	// FMovieSceneByteChannelDefaultOnly is defined by the MovieSceneAnimMixer module, so the
	// core SequencerScripting channel list cannot know about it. Register an additive callback
	// that contributes its scripting wrappers whenever channels are gathered for a section,
	// which keeps SequencerScripting free of any dependency on this plugin.
	CustomChannelsHandle = UMovieSceneSectionExtensions::SetGetCustomChannelsFunction(
		[](UMovieSceneSection* Section, TSubclassOf<UMovieSceneScriptingChannel> ChannelType, TArray<UMovieSceneScriptingChannel*>& OutChannels)
		{
			if (!Section)
			{
				return false;
			}

			// Only contribute when the caller wants every channel (GetAllChannels passes the base
			// class) or byte channels specifically (GetChannelsByType passes a concrete type).
			const UClass* const RequestedType = ChannelType.Get();
			const bool bWantsAll = (RequestedType == nullptr) || (RequestedType == UMovieSceneScriptingChannel::StaticClass());
			const bool bWantsByte = (RequestedType == UMovieSceneScriptingByteChannel::StaticClass());
			if (!bWantsAll && !bWantsByte)
			{
				return false;
			}

			GetScriptingChannelsForChannel<FMovieSceneByteChannelDefaultOnly, UMovieSceneScriptingByteChannel>(
				Section->GetChannelProxy(),
				Section->GetTypedOuter<UMovieSceneSequence>(),
				Section,
				OutChannels);

			// Additive only: never claim exclusivity, so the standard channel handling still runs.
			return false;
		});
}

void FMovieSceneAnimMixerScriptingModule::ShutdownModule()
{
	UMovieSceneSectionExtensions::RemoveGetCustomChannelsFunction(CustomChannelsHandle);
	BakeToolsetRegistration.Reset();
	TargetToolsetRegistration.Reset();
	RootMotionToolsetRegistration.Reset();
	DecorationToolsetRegistration.Reset();
	TransitionToolsetRegistration.Reset();
	LayerToolsetRegistration.Reset();
	TrackToolsetRegistration.Reset();
}
