// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Compilation/AnimNextRigVMAssetCompileContext.h"

#define UE_API UAFUNCOOKEDONLY_API

class UUAFRigVMAssetEditorData;

/**
 * Struct holding temporary compilation info during function header population
 */
struct FAnimNextGetVariableCompileContext
{
	UE_API FAnimNextGetVariableCompileContext(FAnimNextRigVMAssetCompileContext& InCompilerContext);

public:

	UE_API TArray<FAnimNextProgrammaticFunctionHeader> GetFunctionHeaders() const;

	UE_API const TArray<FAnimNextProgrammaticVariable>& GetProgrammaticVariables() const;
	UE_API TArray<FAnimNextProgrammaticVariable>& GetMutableProgrammaticVariables();
	UE_API const UUAFRigVMAssetEditorData* GetOwningAssetEditorData() const;
	
	UE_API const FAnimNextRigVMAssetCompileContext& GetAssetCompileContext() const;

protected:

	FAnimNextRigVMAssetCompileContext& CompilerContext;
};

#undef UE_API
