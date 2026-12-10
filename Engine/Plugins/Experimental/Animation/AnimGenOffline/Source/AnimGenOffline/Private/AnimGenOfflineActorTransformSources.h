// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreTypes.h"

class ISequencer;
class UAnimGenOfflineGeneratorSection;
class UAnimGenOfflineGeneratorTrack;
class UMovieScene;
struct FAnimGenOfflineFrameData;
struct FGuid;
class UMovieScene3DTransformSection;
class UMovieScene3DTransformTrack;
enum class EShow3DTrajectory : uint8;

namespace UE::AnimGenOffline
{
	UAnimGenOfflineGeneratorTrack* FindActorTransformSources(UMovieScene* MovieScene, const FGuid& Binding);
	/** Applies muted-track visibility or restores the original choices when the association is released. */
	void UpdateActorTransformTrajectoryVisibility(UAnimGenOfflineGeneratorTrack& Sources, bool bRestore = false);
	/** Returns the section display choice without the muted-track override. */
	EShow3DTrajectory GetActorTransformTrajectoryVisibility(const UAnimGenOfflineGeneratorTrack& Sources,
		const UMovieScene3DTransformSection& Section);
	/** Records only resources added by the current call, including partial setup before failure. */
	struct FActorTransformSourceChanges
	{
		UMovieScene3DTransformTrack* CreatedAuthoringTrack = nullptr;
		UMovieScene3DTransformSection* CreatedAuthoringSection = nullptr;
		UMovieScene3DTransformTrack* CreatedGeneratedTrack = nullptr;
	};

	/** Releases generated movement when Sequencer supplies the trajectory and restores authored evaluation. */
	void UpdateActorTransformSourcesForMovementSource(UAnimGenOfflineGeneratorSection& Section, ISequencer& Sequencer);
	bool EnsureActorTransformSources(UAnimGenOfflineGeneratorSection& Section, ISequencer& Sequencer,
		FActorTransformSourceChanges* OutChanges = nullptr);
	bool RebuildGeneratedActorTransforms(UAnimGenOfflineGeneratorSection& Section,
		const FAnimGenOfflineFrameData* FrameDataOverride = nullptr, bool bRemoveSection = false, ISequencer* Sequencer = nullptr);
	/** Removes the generated transform track and an owned authoring track. An authoring track that was there before is kept and evaluates again. */
	void ReleaseActorTransformSources(UAnimGenOfflineGeneratorTrack& Sources, UMovieScene& MovieScene);
}
