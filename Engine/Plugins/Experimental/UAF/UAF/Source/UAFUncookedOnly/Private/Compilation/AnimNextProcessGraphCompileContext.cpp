// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Compilation/AnimNextProcessGraphCompileContext.h"

FAnimNextProcessGraphCompileContext::FAnimNextProcessGraphCompileContext(FAnimNextRigVMAssetCompileContext& InCompilerContext)
	: CompilerContext(InCompilerContext)
{
}

const TArray<URigVMGraph*>& FAnimNextProcessGraphCompileContext::GetAllGraphs() const
{
	return CompilerContext.AllGraphs;
}

TArray<URigVMGraph*>& FAnimNextProcessGraphCompileContext::GetMutableAllGraphs() 
{
	return CompilerContext.AllGraphs;
}

const UUAFRigVMAssetEditorData* FAnimNextProcessGraphCompileContext::GetOwningAssetEditorData() const
{
	return CompilerContext.OwningAssetEditorData;
}
