// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MovieScenePoseSearchTracksModule.h"
#include "AnimMixerDescReconcile.h"
#include "Modules/ModuleInterface.h"
#include "Modules/ModuleManager.h"
#include "MovieSceneAnimMixerModule.h"
#include "MovieSceneAnimationMixerTrack.h"
#include "IMovieSceneModule.h"
#include "Sections/MovieSceneStitchAnimSection.h"
#include "PoseSearch/PoseHistoryProvider.h"
#include "PoseSearch/PoseSearchHistory.h"
#include "Animation/AnimNodeBase.h"
#include "EvaluationVM/EvaluationVM.h"

namespace UE::MovieScene
{

void FMovieScenePoseSearchTracksModule::StartupModule()
{
	IMovieSceneModule::Get().RegisterCompatibleDecoration(UMovieSceneStitchAnimSection::StaticClass(), UMovieSceneRootMotionSettingsDecoration::StaticClass());
}

void FMovieScenePoseSearchTracksModule::ShutdownModule()
{
	if (IMovieSceneModule::IsAvailable() && UObjectInitialized())
	{
		IMovieSceneModule::Get().UnregisterCompatibleDecoration(UMovieSceneStitchAnimSection::StaticClass(), UMovieSceneRootMotionSettingsDecoration::StaticClass());
	}

	// The mixer's reconcile registry holds function pointers into this module for the stitch
	// description, which was registered from a static initializer.
	if (FModuleManager::Get().IsModuleLoaded(TEXT("MovieSceneAnimMixer")))
	{
		DescReconcile::UnregisterDescType<FMovieSceneStitchAnimNodeDesc>();
	}
}

}

IMPLEMENT_MODULE(UE::MovieScene::FMovieScenePoseSearchTracksModule, MovieScenePoseSearchTracks)
