// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "CameraAnimationSequence.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(CameraAnimationSequence)

UCameraAnimationSequence::UCameraAnimationSequence(const FObjectInitializer& ObjectInitializer)
    : UTemplateSequence(ObjectInitializer)
{
	// TODO: warn about saving property values in the spawnable template
}

#if WITH_EDITOR
FText UCameraAnimationSequence::GetDisplayName() const
{
	return UMovieSceneSequence::GetDisplayName();
}
#endif

