// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreTypes.h"
#include "UObject/Interface.h"
#include "IMovieSceneTrackDecoration.generated.h"

class UMovieSceneTrack;

UINTERFACE(MinimalAPI)
class UMovieSceneTrackDecoration : public UInterface
{
public:
	GENERATED_BODY()
};


/** 
 * Optional interface that can be added to any UObject that is used as a decoration on UMovieSceneTrack objects
 *        to receive decoration events.

 * @see UMovieSceneTrack::GetOrCreateDecoration, UMovieSceneTrack::AddDecoration
 */
class IMovieSceneTrackDecoration
{
public:
	GENERATED_BODY()


	/**
	 * Called when this decoration is first added directly to a UMovieSceneTrack
	 */
	virtual void OnDecorationAdded(UMovieSceneTrack* Track)
	{
	}


	/**
	 * Called when this decoration is removed from a UMovieSceneTrack
	 */
	virtual void OnDecorationRemoved()
	{
	}
};

