// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MovieSceneSpawnableAnnotation.h"
#include "UObject/UObjectAnnotation.h"

static FUObjectAnnotationSparse<FMovieSceneSpawnableAnnotation,true> SpawnedObjectAnnotation;

void FMovieSceneSpawnableAnnotation::Add(UObject* SpawnedObject, const FGuid& ObjectBindingID, FMovieSceneSequenceID SequenceID, UMovieSceneSequence* InOriginatingSequence)
{
	if (SpawnedObject)
	{
		FMovieSceneSpawnableAnnotation Annotation;
		Annotation.ObjectBindingID = ObjectBindingID;
		Annotation.SequenceID = SequenceID;
		Annotation.OriginatingSequence = InOriginatingSequence;

		SpawnedObjectAnnotation.AddAnnotation(SpawnedObject, MoveTemp(Annotation));
	}
}

TOptional<FMovieSceneSpawnableAnnotation> FMovieSceneSpawnableAnnotation::Find(UObject* SpawnedObject)
{
	const FMovieSceneSpawnableAnnotation& Annotation = SpawnedObjectAnnotation.GetAnnotation(SpawnedObject);

	TOptional<FMovieSceneSpawnableAnnotation> ReturnValue;
	if (!Annotation.IsDefault())
	{
		ReturnValue = Annotation;
	}

	return ReturnValue;
}