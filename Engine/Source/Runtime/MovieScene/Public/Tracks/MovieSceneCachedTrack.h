// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "UObject/Interface.h"
#include "MovieSceneCachedTrack.generated.h"

UINTERFACE(MinimalAPI)
class UMovieSceneCachedTrack : public UInterface
{
	GENERATED_BODY()
};

/**
 * Can be implemented by tracks that hold cached data. Used by the take recorder plugin to regenerate the cache when recording. 
 */
class IMovieSceneCachedTrack
{
	GENERATED_BODY()

public:
	
	/**
	 * Deletes any existing cache data
	 */
	virtual void ResetCache() {};

	/**
	 * Used to enable or disable recording for this track
	 */
	virtual void SetCacheRecordingAllowed(bool bShouldRecord) {};

	virtual bool IsCacheRecordingAllowed() const { return true; };

	virtual int32 GetMinimumEngineScalabilitySetting() const { return -1; };
};
