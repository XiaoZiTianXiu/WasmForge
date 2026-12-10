// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "UbaStringBuffer.h"
#include "UbaVector.h"
#include "UbaProcessStartInfo.h"

namespace uba
{
	class Scheduler;
	class SessionServer;
	class ProcessImpl;

	// Run the distributor requested by the linker.
	bool RunLlvmDtLto(SessionServer& session, ProcessImpl& process, const tchar* arguments, const tchar* workingDir);

	struct LlvmDtLtoCommand { TString application; TString arguments; };
	struct LlvmDtLtoInputs { Vector<TString> common; Vector<Vector<TString>> jobs; };

	// Converts an argument to the command-line representation used by the backend process.
	bool AppendLlvmDtLtoArgument(TString& out, const tchar* arg, u64 argLen);

	// Supports command-string job files and upstream LLVM common.args + jobs[].args.
	bool ParseLlvmDtLtoJson(const char* data, u64 dataLen, Vector<LlvmDtLtoCommand>& outCommands, Vector<TString>& outCommonArgs, Vector<Vector<TString>>& outJobsArgs, LlvmDtLtoInputs* outInputs = nullptr);
	bool RunLlvmDtLtoJobs(Scheduler& scheduler, const tchar* jsonFilename, const tchar* workingDir, const tchar* description, RootsHandle rootsHandle, ProcessImpl* producer = nullptr);
}
