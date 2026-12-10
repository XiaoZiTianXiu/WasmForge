// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MovieSceneAnimMixerLayerExtensions.h"
#include "MovieSceneAnimMixerScriptingPermissions.h"
#include "MovieSceneAnimationMixerLayer.h"
#include "MovieSceneSection.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(MovieSceneAnimMixerLayerExtensions)

FText UMovieSceneAnimMixerLayerExtensions::GetDisplayName(UMovieSceneAnimationMixerLayer* Layer)
{
	if (!UE::MovieSceneAnimMixerScripting::Private::CheckLayerAccess(Layer, false) || !Layer)
	{
		return FText::GetEmpty();
	}

#if WITH_EDITORONLY_DATA
	return Layer->GetDisplayName();
#else
	return FText::GetEmpty();
#endif
}

void UMovieSceneAnimMixerLayerExtensions::SetDisplayName(UMovieSceneAnimationMixerLayer* Layer, const FText& InName)
{
	if (!UE::MovieSceneAnimMixerScripting::Private::CheckLayerAccess(Layer, true) || !Layer)
	{
		return;
	}

#if WITH_EDITORONLY_DATA
	if (!Layer->GetDisplayName().EqualTo(InName))
	{
		Layer->Modify();
		Layer->SetDisplayName(InName);
	}
#endif
}

int32 UMovieSceneAnimMixerLayerExtensions::GetLayerIndex(UMovieSceneAnimationMixerLayer* Layer)
{
	if (!UE::MovieSceneAnimMixerScripting::Private::CheckLayerAccess(Layer, false) || !Layer)
	{
		return INDEX_NONE;
	}

	return Layer->GetLayerIndex();
}

TArray<UMovieSceneSection*> UMovieSceneAnimMixerLayerExtensions::GetSections(UMovieSceneAnimationMixerLayer* Layer)
{
	if (!UE::MovieSceneAnimMixerScripting::Private::CheckLayerAccess(Layer, false) || !Layer)
	{
		return TArray<UMovieSceneSection*>();
	}

	TArray<UMovieSceneSection*> Result;
	for (const TObjectPtr<UMovieSceneSection>& Section : Layer->GetSections())
	{
		Result.Add(Section);
	}
	return Result;
}

bool UMovieSceneAnimMixerLayerExtensions::IsEmpty(UMovieSceneAnimationMixerLayer* Layer)
{
	if (!UE::MovieSceneAnimMixerScripting::Private::CheckLayerAccess(Layer, false) || !Layer)
	{
		return true;
	}

	return Layer->IsEmpty();
}
