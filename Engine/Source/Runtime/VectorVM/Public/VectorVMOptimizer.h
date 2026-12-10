// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#pragma once

#include "VectorVM.h"

#if WITH_EDITORONLY_DATA

struct FVectorVMExtFunctionData;

namespace VectorVM::Optimizer
{
	struct FVectorVMOptimizerContext;

	VECTORVM_API FVectorVMOptimizerContext* AllocOptimizerContext();
	VECTORVM_API void FreeOptimizerContext(FVectorVMOptimizerContext* Context);

	VECTORVM_API uint32 OptimizeVectorVMScript(const uint8* Bytecode, int BytecodeLen, FVectorVMExtFunctionData* ExtFnIOData, int NumExtFns, FVectorVMOptimizerContext* OptContext, uint64 HashId, uint32 Flags); //OutContext must be zeroed except the Init struct
	VECTORVM_API void GenerateHumanReadableScript(const FVectorVMOptimizerContext& Context, FString& VMScript);

} // VectorVM

#endif
