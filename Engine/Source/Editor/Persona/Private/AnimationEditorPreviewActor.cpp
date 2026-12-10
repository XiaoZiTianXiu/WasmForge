// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AnimationEditorPreviewActor.h"
#include "AnimationRuntime.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(AnimationEditorPreviewActor)

void AAnimationEditorPreviewActor::K2_DestroyActor()
{
	// Override this to do nothing and warn the user
	UE_LOGF(LogAnimation, Warning, "Attempting to destroy an animation preview actor, skipping.");
}
