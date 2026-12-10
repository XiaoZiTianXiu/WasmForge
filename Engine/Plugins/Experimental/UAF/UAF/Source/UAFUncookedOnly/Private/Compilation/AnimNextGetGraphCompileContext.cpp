// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Compilation/AnimNextGetGraphCompileContext.h"

FAnimNextGetGraphCompileContext::FAnimNextGetGraphCompileContext(FAnimNextRigVMAssetCompileContext& InCompilerContext)
	: CompilerContext(InCompilerContext)
{
}

TArray<FAnimNextProgrammaticFunctionHeader> FAnimNextGetGraphCompileContext::GetFunctionHeaders() const
{
	TArray<FAnimNextProgrammaticFunctionHeader> Array;
	CompilerContext.FunctionHeaders.GenerateValueArray(Array);
	return Array;
}

const TArray<URigVMGraph*>& FAnimNextGetGraphCompileContext::GetProgrammaticGraphs() const
{
	return CompilerContext.ProgrammaticGraphs;
}

TArray<URigVMGraph*>& FAnimNextGetGraphCompileContext::GetMutableProgrammaticGraphs() 
{
	return CompilerContext.ProgrammaticGraphs;
}

const UUAFRigVMAssetEditorData* FAnimNextGetGraphCompileContext::GetOwningAssetEditorData() const
{
	return CompilerContext.OwningAssetEditorData;
}
