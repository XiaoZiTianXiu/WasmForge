// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MoviePipelineConsoleVariableUtils.h"

#include "HAL/IConsoleManager.h"

namespace UE::MovieRenderPipeline
{
TOptional<EMoviePipelineConsoleVariableType> GetConsoleVariableType(
	const IConsoleVariable* InConsoleVariable, const FString& InName)
{
	if (InConsoleVariable)
	{
		if (InConsoleVariable->IsVariableFloat())
		{
			return EMoviePipelineConsoleVariableType::Float;
		}
		if (InConsoleVariable->IsVariableInt())
		{
			return EMoviePipelineConsoleVariableType::Int;
		}
		if (InConsoleVariable->IsVariableBool())
		{
			return EMoviePipelineConsoleVariableType::Bool;
		}
		if (InConsoleVariable->IsVariableString())
		{
			return EMoviePipelineConsoleVariableType::String;
		}
	}

	// Show flags are integer-like bit-reference CVars which do not necessarily report one of the normal CVar types.
	if (InName.Contains(TEXT("showflag"), ESearchCase::IgnoreCase))
	{
		return EMoviePipelineConsoleVariableType::Int;
	}

	return {};
}

TOptional<EMoviePipelineConsoleVariableType> FindConsoleVariableType(const FString& InName)
{
	constexpr bool bTrackFrequentCalls = false;
	return GetConsoleVariableType(IConsoleManager::Get().FindConsoleVariable(*InName, bTrackFrequentCalls), InName);
}
} // namespace UE::MovieRenderPipeline
