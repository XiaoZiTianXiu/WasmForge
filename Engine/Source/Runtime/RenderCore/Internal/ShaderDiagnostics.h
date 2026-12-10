// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Array.h"
#include "RHIShaderPlatform.h"
#include "ShaderCompilerJobTypes.h"

struct FShaderDiagnosticInfo
{
	TArray<FShaderCompileJob*> ErrorJobs;
	TArray<FString> UniqueErrors;
	TArray<FString> UniqueWarnings;
	TArray<EShaderPlatform> ErrorPlatforms;
	FString TargetShaderPlatformString;

	RENDERCORE_API FShaderDiagnosticInfo(const TArray<FShaderCommonCompileJobPtr>& Jobs);

private:
	void AddAndProcessErrorsForJob(FShaderCommonCompileJob& Job);
	int32 AddAndProcessErrorsForFailedJobFiltered(FShaderCompileJob& Job, const TCHAR* FilterMessage);
	void AddWarningsForJob(const FShaderCommonCompileJob& Job);

	TArray<uint32> UniqueErrorHashes;
};

RENDERCORE_API FString GetSingleJobCompilationDump(const FShaderCompileJob* SingleJob);
RENDERCORE_API bool IsShaderDevelopmentModeEnabled();
RENDERCORE_API bool ShouldShowShaderWarnings();

