// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreTypes.h"
#include "UObject/Interface.h"
#include "IMovieSceneSectionDecoration.generated.h"

class UMovieSceneSection;

UINTERFACE(MinimalAPI)
class UMovieSceneSectionDecoration : public UInterface
{
public:
	GENERATED_BODY()
};


/** 
 * Optional interface that can be added to any UObject that is used as a decoration on UMovieSceneSection objects
 *        to receive decoration events.

 * @see UMovieSceneTrack::GetOrCreateDecoration, UMovieSceneTrack::AddDecoration
 */
class IMovieSceneSectionDecoration
{
public:
	GENERATED_BODY()


	/**
	 * Called when this decoration is first added directly to a UMovieSceneSection
	 */
	virtual void OnDecorationAdded(UMovieSceneSection* Section)
	{
	}


	/**
	 * Called when this decoration is removed from a UMovieSceneSection
	 */
	virtual void OnDecorationRemoved()
	{
	}
};

