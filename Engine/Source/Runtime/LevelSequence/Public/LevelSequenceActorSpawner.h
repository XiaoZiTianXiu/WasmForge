// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "IMovieSceneObjectSpawner.h"

class FLevelSequenceActorSpawner : public IMovieSceneObjectSpawner
{
public:

	static LEVELSEQUENCE_API TSharedRef<IMovieSceneObjectSpawner> CreateObjectSpawner();

	// IMovieSceneObjectSpawner interface
	LEVELSEQUENCE_API virtual UClass* GetSupportedTemplateType() const override;
	LEVELSEQUENCE_API virtual UObject* SpawnObject(FMovieSceneSpawnable& Spawnable, FMovieSceneSequenceIDRef TemplateID, TSharedRef<const UE::MovieScene::FSharedPlaybackState> SharedPlaybackState) override;
	LEVELSEQUENCE_API virtual void DestroySpawnedObject(UObject& Object) override;
};
