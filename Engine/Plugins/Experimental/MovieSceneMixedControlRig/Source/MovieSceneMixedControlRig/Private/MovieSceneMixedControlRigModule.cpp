// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MovieSceneMixedControlRigModule.h"
#include "AnimMixerDescReconcile.h"
#include "AnimMixerNodes/MovieSceneControlRigNode.h"
#include "Modules/ModuleInterface.h"
#include "Modules/ModuleManager.h"
#include "IMovieSceneModule.h"
#include "MovieSceneAnimationMixerTrack.h"
#include "MovieSceneMirroringDecoration.h"
#include "Sequencer/MovieSceneControlRigParameterTrack.h"

DEFINE_LOG_CATEGORY(LogMovieSceneMixedControlRig);

#define LOCTEXT_NAMESPACE "FMixedControlRigModule"

namespace UE::MovieScene
{

void FMovieSceneMixedControlRigModule::StartupModule()
{
	IMovieSceneModule::Get().RegisterCompatibleDecoration(
		UMovieSceneControlRigParameterTrack::StaticClass(),
		UMovieSceneMirroringDecoration::StaticClass());

	IMovieSceneModule::Get().RegisterCompatibleDecoration(
		UMovieSceneControlRigParameterTrack::StaticClass(),
		UMovieSceneRootMotionSettingsDecoration::StaticClass());

	DescReconcile::RegisterDescType<FMovieSceneControlRigNodeDesc>();
}

void FMovieSceneMixedControlRigModule::ShutdownModule()
{
	if (IMovieSceneModule::IsAvailable() && UObjectInitialized())
	{
		IMovieSceneModule::Get().UnregisterCompatibleDecoration(
			UMovieSceneControlRigParameterTrack::StaticClass(),
			UMovieSceneMirroringDecoration::StaticClass());

		IMovieSceneModule::Get().UnregisterCompatibleDecoration(
			UMovieSceneControlRigParameterTrack::StaticClass(),
			UMovieSceneRootMotionSettingsDecoration::StaticClass());
	}

	// The registry holds function pointers into this module.
	DescReconcile::UnregisterDescType<FMovieSceneControlRigNodeDesc>();
}

}

IMPLEMENT_MODULE(UE::MovieScene::FMovieSceneMixedControlRigModule, MovieSceneMixedControlRig)

#undef LOCTEXT_NAMESPACE