// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MovieScene/Parameters/MovieSceneNiagaraParameterTrack.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(MovieSceneNiagaraParameterTrack)

const FNiagaraVariable& UMovieSceneNiagaraParameterTrack::GetParameter() const
{
	return Parameter;
}

void UMovieSceneNiagaraParameterTrack::SetParameter(FNiagaraVariable InParameter)
{
	Parameter = InParameter;
}
