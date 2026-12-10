// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "EntitySystem/MovieSceneEntityInstantiatorSystem.h"
#include "MovieSceneInitialValueSystem.generated.h"

namespace UE::MovieScene
{
	struct FComponentTypeID;
	struct IInitialValueProcessor;
	struct FEntityComponentFilter;
	struct FInitialValueMutation;
}


/**
 * System responsible for initializing initial values for all property types
 * Will handle the presence of an FInitialValueCache extension on the linker
 */
UCLASS(MinimalAPI)
class UMovieSceneInitialValueSystem
	: public UMovieSceneEntityInstantiatorSystem
{
public:

	GENERATED_BODY()

	MOVIESCENE_API UMovieSceneInitialValueSystem(const FObjectInitializer& ObjInit);

	MOVIESCENE_API static void RegisterProcessor(
		UE::MovieScene::FComponentTypeID InitialValueComponent,
		TSharedPtr<UE::MovieScene::IInitialValueProcessor> Processor,
		UE::MovieScene::FEntityComponentFilter&& OptionalFilter = UE::MovieScene::FEntityComponentFilter());

private:

	virtual void OnRun(FSystemTaskPrerequisites& InPrerequisites, FSystemSubsequentTasks& Subsequents) override;
	virtual bool IsRelevantImpl(UMovieSceneEntitySystemLinker* InLinker) const override;
	virtual void OnLink() override;
	virtual void OnUnlink() override;

	void RecacheInitialValues(UE::MovieScene::FInitialValueMutation& Mutation);
};
