// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "IMovieSceneLinkedAnimTrackProvider.h"

/**
 * Default implementation of IMovieSceneLinkedAnimTrackProvider.
 * Handles the standard case where the linked animation track is a standalone
 * UMovieSceneSkeletalAnimationTrack on the binding (not inside a mixer).
 */
class FDefaultLinkedAnimTrackProvider : public IMovieSceneLinkedAnimTrackProvider
{
public:

	//~ IMovieSceneLinkedAnimTrackProvider interface
	virtual int32 GetLinkedAnimTrackPriority() const override { return 100; }
	virtual bool CanHandleBinding(const TWeakPtr<ISequencer>& InSequencer, FGuid BindingID) const override;
	virtual UMovieSceneTrack* GetLinkedAnimTrack(const TWeakPtr<ISequencer>& InSequencer, FGuid BindingID) const override;
	virtual UMovieSceneTrack* GetOrCreateLinkedAnimTrack(const TWeakPtr<ISequencer>& InSequencer, FGuid BindingID, UE::Sequencer::FCommonAnimationTrackEditor& TrackEditor) override;
	virtual UMovieSceneTrack* GetOrCreateLinkedAnimTrackForAnimSequence(const TWeakPtr<ISequencer>& InSequencer, FGuid BindingID, UE::Sequencer::FCommonAnimationTrackEditor& TrackEditor, UAnimSequence* InExistingAnimSequence) override;
	virtual bool IsolateLinkedAnimTrack(const TWeakPtr<ISequencer>& InSequencer, FGuid BindingID, bool bIsolate) override;
	virtual void UpdateLinkedAnimSectionRange(const TWeakPtr<ISequencer>& InSequencer, FGuid BindingID) override;
	virtual bool DeleteLinkedAnimTrack(const TWeakPtr<ISequencer>& InSequencer, FGuid BindingID) override;
};
