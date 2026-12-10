// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Misc/Optional.h"
#include "MovieRenderPipelineDataTypes.h"

class IConsoleVariable;

namespace UE::MovieRenderPipeline
{
	/** Returns the value type represented by a resolved CVar, including special handling for show flags. */
	MOVIERENDERPIPELINECORE_API TOptional<EMoviePipelineConsoleVariableType> GetConsoleVariableType(
		const IConsoleVariable* InConsoleVariable, const FString& InName);

	/**
	 * Finds a CVar and returns its value type. Failed lookups are intentionally not tracked because this helper is
	 * used by interactive editor widgets where partial and unregistered names are expected.
	 */
	MOVIERENDERPIPELINECORE_API TOptional<EMoviePipelineConsoleVariableType> FindConsoleVariableType(const FString& InName);
}
