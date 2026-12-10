// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Array.h"
#include "Evaluation/MovieScenePlaybackCapabilities.h"

class UObject;

namespace UE::MovieScene
{

/** Playback capability for controlling how events are triggered */
struct IEventContextsPlaybackCapability
{
	UE_DECLARE_MOVIESCENE_PLAYBACK_CAPABILITY_API(MOVIESCENE_API, IEventContextsPlaybackCapability)

	/** Virtual destructor */
	virtual ~IEventContextsPlaybackCapability() = default;

	/** Get the contexts used for triggering events */
	virtual TArray<UObject*> GetEventContexts() const = 0;
};

}  // namespace UE::MovieScene

