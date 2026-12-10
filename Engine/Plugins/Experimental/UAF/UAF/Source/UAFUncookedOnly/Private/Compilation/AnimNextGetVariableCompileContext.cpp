// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Compilation/AnimNextGetVariableCompileContext.h"

FAnimNextGetVariableCompileContext::FAnimNextGetVariableCompileContext(FAnimNextRigVMAssetCompileContext& InCompilerContext)
	: CompilerContext(InCompilerContext)
{
}

TArray<FAnimNextProgrammaticFunctionHeader> FAnimNextGetVariableCompileContext::GetFunctionHeaders() const
{
	TArray<FAnimNextProgrammaticFunctionHeader> Array;
	CompilerContext.FunctionHeaders.GenerateValueArray(Array);
	return Array;
}

const TArray<FAnimNextProgrammaticVariable>& FAnimNextGetVariableCompileContext::GetProgrammaticVariables() const
{
	return CompilerContext.ProgrammaticVariables;
}

TArray<FAnimNextProgrammaticVariable>& FAnimNextGetVariableCompileContext::GetMutableProgrammaticVariables()
{
	return CompilerContext.ProgrammaticVariables;
}

const UUAFRigVMAssetEditorData* FAnimNextGetVariableCompileContext::GetOwningAssetEditorData() const
{
	return CompilerContext.OwningAssetEditorData;
}

const FAnimNextRigVMAssetCompileContext& FAnimNextGetVariableCompileContext::GetAssetCompileContext() const
{
	return CompilerContext;
}
