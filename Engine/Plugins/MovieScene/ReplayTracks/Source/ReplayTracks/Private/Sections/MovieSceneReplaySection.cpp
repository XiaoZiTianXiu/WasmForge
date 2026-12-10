// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Sections/MovieSceneReplaySection.h"
#include "EntitySystem/MovieSceneEntityBuilder.h"
#include "Systems/MovieSceneReplaySystem.h"

UMovieSceneReplaySection::UMovieSceneReplaySection(const FObjectInitializer& ObjInitializer)
	: Super(ObjInitializer)
{
}

void UMovieSceneReplaySection::ImportEntityImpl(UMovieSceneEntitySystemLinker* EntityLinker, const FEntityImportParams& Params, FImportedEntity* OutImportedEntity)
{
	using namespace UE::MovieScene;
	
	const FReplayComponentTypes* ReplayComponents = FReplayComponentTypes::Get();
	
	OutImportedEntity->AddBuilder(
		FEntityBuilder()
		.Add(ReplayComponents->Replay, this)
		);
}
