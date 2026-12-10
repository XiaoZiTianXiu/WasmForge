// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "HitProxies.h"
#include "UObject/WeakObjectPtr.h"
#include "Tracks/MovieScene3DTransformTrack.h"

class UMovieSceneTrack;

struct HMovieSceneKeyProxy : public HHitProxy
{
	DECLARE_HIT_PROXY( MOVIESCENETRACKS_API );

	/** The track that contains the section */
	TWeakObjectPtr<UMovieSceneTrack> MovieSceneTrack;

	/** The trajectory key data */
	FTrajectoryKey Key;

	MOVIESCENETRACKS_API HMovieSceneKeyProxy(class UMovieSceneTrack* InTrack, const FTrajectoryKey& InKey);

	virtual EMouseCursor::Type GetMouseCursor() override;
};

