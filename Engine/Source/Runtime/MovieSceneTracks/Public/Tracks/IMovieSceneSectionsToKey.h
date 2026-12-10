// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "UObject/ObjectMacros.h"
#include "UObject/NameTypes.h"
#include "UObject/Interface.h"
#include "IMovieSceneSectionsToKey.generated.h"

class UMovieSceneSection;

/**
 * Functionality for having multiple sections per key
 */

UINTERFACE(MinimalAPI)
class UMovieSceneSectionsToKey : public UInterface
{
public:
	GENERATED_BODY()
};

/**
 * Interface to be added to UMovieSceneTrack when they have multiple sections to key
 */
class IMovieSceneSectionsToKey
{
public:

	GENERATED_BODY()
	MOVIESCENETRACKS_API IMovieSceneSectionsToKey();

	/* Get multiple sections to key*/
	virtual TArray<TWeakObjectPtr<UMovieSceneSection>> GetSectionsToKey() const = 0;

};
