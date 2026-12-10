// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Components/ActorComponent.h"
#include "Evaluation/IMovieSceneCustomClockSource.h"
#include "UObject/Object.h"

#include "MovieSceneSequenceTimingExtensionsTests.generated.h"

/** A clock source that a sequence's custom clock can point at. */
UCLASS(Hidden, Transient, HideDropdown, NotBlueprintType, NotBlueprintable)
class UMovieSceneTestCustomClockSource : public UObject, public IMovieSceneCustomClockSource
{
	GENERATED_BODY()
};

/** A clock source that can be saved in a package, so it counts as an asset for permission checks. */
UCLASS(Hidden, HideDropdown, NotBlueprintType, NotBlueprintable)
class UMovieSceneTestCustomClockSourceAsset : public UObject, public IMovieSceneCustomClockSource
{
	GENERATED_BODY()
};

/** A component that makes its owning actor usable as a custom clock source. */
UCLASS(Hidden, Transient, HideDropdown, NotBlueprintType, NotBlueprintable)
class UMovieSceneTestCustomClockSourceComponent : public UActorComponent, public IMovieSceneCustomClockSource
{
	GENERATED_BODY()
};
