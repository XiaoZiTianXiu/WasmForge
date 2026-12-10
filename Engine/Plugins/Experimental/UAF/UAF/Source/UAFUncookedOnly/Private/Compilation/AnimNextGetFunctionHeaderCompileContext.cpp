// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Compilation/AnimNextGetFunctionHeaderCompileContext.h"

FAnimNextGetFunctionHeaderCompileContext::FAnimNextGetFunctionHeaderCompileContext(FAnimNextRigVMAssetCompileContext& InCompilerContext)
	: CompilerContext(InCompilerContext)
{
}

TArray<FAnimNextProgrammaticFunctionHeader> FAnimNextGetFunctionHeaderCompileContext::GetFunctionHeaders() const
{
	TArray<FAnimNextProgrammaticFunctionHeader> Headers;
	CompilerContext.FunctionHeaders.GenerateValueArray(Headers);
	
	return Headers;
}

void FAnimNextGetFunctionHeaderCompileContext::AddUniqueFunctionHeader(const FAnimNextProgrammaticFunctionHeader& InFunctionHeader)
{
	const FGuid HeaderGuid = InFunctionHeader.FunctionHeader.LibraryPointer.GetGuid();
	if (!CompilerContext.FunctionHeaders.Contains(HeaderGuid))
	{
		CompilerContext.FunctionHeaders.Add(HeaderGuid, InFunctionHeader);
	}
}

const UUAFRigVMAssetEditorData* FAnimNextGetFunctionHeaderCompileContext::GetOwningAssetEditorData() const
{
	return CompilerContext.OwningAssetEditorData;
}

const TArray<FAnimNextFunctionReference>& FAnimNextGetFunctionHeaderCompileContext::GetBoundFunctions() const
{
	return CompilerContext.BoundFunctions;
}
