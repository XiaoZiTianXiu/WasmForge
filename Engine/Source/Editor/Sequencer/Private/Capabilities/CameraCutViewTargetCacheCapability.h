// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Evaluation/IMovieScenePlaybackCapability.h"
#include "UObject/WeakObjectPtr.h"
#include "UObject/WeakObjectPtrTemplates.h"

class UCameraComponent;

namespace UE::MovieScene
{
	struct FCameraCutViewTargetCacheCapability
	{
		UE_DECLARE_MOVIESCENE_PLAYBACK_CAPABILITY(FCameraCutViewTargetCacheCapability)
		
		/** The last evaluated view target. */
		TWeakObjectPtr<UCameraComponent> LastViewTargetCamera;
	};
}


