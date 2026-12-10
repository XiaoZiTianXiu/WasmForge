// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "EntitySystem/IMovieSceneEntityProvider.h"
#include "IMovieSceneEntityDecorator.generated.h"


UINTERFACE(MinimalAPI)
class UMovieSceneEntityDecorator : public UInterface
{
public:
	GENERATED_BODY()
};


/** 
 * Optional interface that can be added to any UMovieSceneSection decoration in order to decorate the ECS entities it produces at runtime
 */
class IMovieSceneEntityDecorator
{
public:

	using FEntityImportParams        = UE::MovieScene::FEntityImportParams;
	using FImportedEntity            = UE::MovieScene::FImportedEntity;

	GENERATED_BODY()

	void ExtendEntity(UMovieSceneEntitySystemLinker* EntityLinker, const FEntityImportParams& Params, FImportedEntity* OutImportedEntity)
	{
		ExtendEntityImpl(EntityLinker, Params, OutImportedEntity);
	}

private:

	virtual void ExtendEntityImpl(UMovieSceneEntitySystemLinker* EntityLinker, const FEntityImportParams& Params, FImportedEntity* OutImportedEntity) = 0;
};
