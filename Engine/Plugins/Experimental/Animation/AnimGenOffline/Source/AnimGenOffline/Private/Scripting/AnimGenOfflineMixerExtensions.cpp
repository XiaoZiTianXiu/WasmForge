// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Scripting/AnimGenOfflineMixerExtensions.h"

#include "AnimGenOfflineEditorHelpers.h"
#include "AnimGenOfflineGeneratorSection.h"
#include "AnimGenOfflinePoseGenerator.h"
#include "MovieSceneAnimMixerScriptingAsync.h"
#include "MovieSceneAnimMixerTrackExtensions.h"
#include "MovieSceneAnimationMixerTrack.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(AnimGenOfflineMixerExtensions)

UMovieSceneAnimMixerSectionAsyncResult* UAnimGenOfflineMixerExtensions::AddGeneratedAnimationSectionAsync(
	UMovieSceneAnimationMixerTrack* Track,
	int32 LayerIndex,
	int32 StartFrame,
	TSubclassOf<UAnimGenOfflinePoseGenerator> PoseGeneratorClass)
{
	using namespace UE::MovieSceneAnimMixerScripting;
	FFrameNumber StartTick;
	return AddToLayerAsync<UMovieSceneAnimMixerSectionAsyncResult, UMovieSceneSection>(TEXT("AddGeneratedAnimationSection"), Track, LayerIndex,
		EMixerLayerItem::Section, NSLOCTEXT("AnimGenOfflineMixerExtensions", "AddGeneratedAnimationSection", "Add Generated Animation Section"),
		[Track, StartFrame, PoseGeneratorClass, &StartTick](FString& OutError)
		{
			const UClass* GeneratorClass = PoseGeneratorClass.Get();
			if (GeneratorClass && GeneratorClass->HasAnyClassFlags(CLASS_Abstract | CLASS_Deprecated | CLASS_NewerVersionExists))
			{
				OutError = FString::Printf(TEXT("the pose generator class %s cannot be instanced"), *GeneratorClass->GetName());
				return false;
			}
			return FindOwningBinding(Track, OutError).IsValid()
				&& DisplayFrameToTick(Track, StartFrame, UE::AnimGenOffline::DefaultGeneratorSectionDurationSeconds, StartTick, OutError);
		},
		[Track, LayerIndex, PoseGeneratorClass, &StartTick](FString& OutError) -> UMovieSceneSection*
		{
			UAnimGenOfflineGeneratorSection* Section = UE::AnimGenOffline::FAnimGenOfflineEditorHelpers::AddMixerGeneratorSection(
				*Track, LayerIndex, StartTick, PoseGeneratorClass);
			if (!Section)
			{
				OutError = TEXT("unable to add a Generated Animation section to the mixer track");
			}
			return Section;
		});
}
