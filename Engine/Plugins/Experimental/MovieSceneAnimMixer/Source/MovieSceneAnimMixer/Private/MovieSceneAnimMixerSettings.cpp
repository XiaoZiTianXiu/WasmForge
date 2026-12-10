// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MovieSceneAnimMixerSettings.h"

#if WITH_EDITOR
#include "MovieSceneAnimMixerModule.h"
#endif

FName UMovieSceneAnimMixerSettings::GetCategoryName() const
{
	return TEXT("Plugins");
}



#if WITH_EDITOR
void UMovieSceneAnimMixerSettings::PostEditChangeProperty(FPropertyChangedEvent& PropertyChangedEvent)
{
	Super::PostEditChangeProperty(PropertyChangedEvent);

	UE::MovieScene::CVarDefaultAnimNextInjectionSite->Set(*DefaultInjectionSite.ToString(), ECVF_SetByProjectSetting);
}

FText UMovieSceneAnimMixerSettings::GetSectionText() const
{
	return Super::GetSectionText();
}
#endif