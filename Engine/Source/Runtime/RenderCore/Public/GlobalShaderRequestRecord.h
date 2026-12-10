// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

/*=============================================================================
	GlobalShaderRequestRecord.h: a record of the global shader permutations the renderer requests.

	A diagnostic. With -RecordGlobalShaderRequests on the command line, every
	FGlobalShaderMap::GetShader(FShaderType*, PermutationId) call records its (type, permutation) the first time it
	is seen: GetShader<T>(), both TShaderMapRef constructors and TOptionalShaderMapRef end there. Loops that enumerate
	the map (VerifyGlobalShaders, the global PSO precache collectors) are not requests and run inside
	UE_GLOBAL_SHADER_REQUEST_SUPPRESS_SCOPE().

	Output: a CSV (type, permutation, permutation count, found, first frame, first seconds, thread), rewritten every
	10 s, on r.GlobalShaderRequests.Dump and at engine pre-exit, at -GlobalShaderRequestsFile=<path> or else
	<ProjectLogDir>/GlobalShaderRequests-<pid>-<date>.csv. A request the map cannot satisfy logs
	"GlobalShaderRequest MISSING <type> <permutation>" (Error for a type with a permutation domain).

	Compiled only when !UE_BUILD_SHIPPING; without the switch the cost is one predicted branch per request.
=============================================================================*/

#pragma once

#include "CoreTypes.h"
#include "Misc/CoreMiscDefines.h"

class FShaderType;

#ifndef WITH_GLOBAL_SHADER_REQUEST_RECORD
#define WITH_GLOBAL_SHADER_REQUEST_RECORD (!UE_BUILD_SHIPPING)
#endif

#if WITH_GLOBAL_SHADER_REQUEST_RECORD

namespace UE::GlobalShaderRequestRecord
{
	/** True when this process records requests (-RecordGlobalShaderRequests). */
	RENDERCORE_API bool IsActive();

	/** Records one lookup of the global shader map (called by FGlobalShaderMap::GetShader). */
	RENDERCORE_API void RecordRequest(const FShaderType* ShaderType, int32 PermutationId, bool bFound);

	/** Writes the record now (the periodic and exit flushes call it too). */
	RENDERCORE_API void Flush();

	/** Lookups on this thread inside the scope are enumerations of the map, not renderer requests. */
	struct FScopedSuppress
	{
		RENDERCORE_API FScopedSuppress();
		RENDERCORE_API ~FScopedSuppress();
		FScopedSuppress(const FScopedSuppress&) = delete;
		FScopedSuppress& operator=(const FScopedSuppress&) = delete;
	};
}

#define UE_GLOBAL_SHADER_REQUEST_SUPPRESS_SCOPE() UE::GlobalShaderRequestRecord::FScopedSuppress ANONYMOUS_VARIABLE(GlobalShaderRequestSuppress)

#else

#define UE_GLOBAL_SHADER_REQUEST_SUPPRESS_SCOPE()

#endif // WITH_GLOBAL_SHADER_REQUEST_RECORD
