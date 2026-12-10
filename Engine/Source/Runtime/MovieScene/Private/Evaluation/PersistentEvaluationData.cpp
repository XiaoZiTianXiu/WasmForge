// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Evaluation/PersistentEvaluationData.h"
#include "IMovieScenePlayer.h"
#include "Evaluation/MovieSceneEvaluationTemplateInstance.h"
#include "Compilation/MovieSceneCompiledDataManager.h"

FPersistentEvaluationData::FPersistentEvaluationData(IMovieScenePlayer& InPlayer)
	: Player(InPlayer)
	, EntityData(nullptr)
	, SharedData(nullptr)
{

	FMovieSceneEvaluationState* EvaluationState = Player.GetEvaluationState();
	if (EvaluationState)
	{
		EntityData = &EvaluationState->PersistentEntityData;
		SharedData = &EvaluationState->PersistentSharedData;
	}
}

const FMovieSceneSequenceInstanceData* FPersistentEvaluationData::GetInstanceData() const
{
	FMovieSceneRootEvaluationTemplateInstance& Instance  = Player.GetEvaluationTemplate();
	const FMovieSceneSequenceHierarchy*        Hierarchy = Instance.GetCompiledDataManager()->FindHierarchy(Instance.GetCompiledDataID());
	if (!Hierarchy)
	{
		return nullptr;
	}

	const FMovieSceneSubSequenceData* SubData = Hierarchy->FindSubData(TrackKey.SequenceID);
	return SubData && SubData->InstanceData.IsValid() ? &SubData->InstanceData.GetValue() : nullptr;
}
