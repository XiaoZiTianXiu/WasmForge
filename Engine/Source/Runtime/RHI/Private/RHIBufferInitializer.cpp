// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "RHIBufferInitializer.h"
#include "RHICommandList.h"

FRHIBufferInitializer::FRHIBufferInitializer(FRHICommandListBase& RHICmdList, FRHIBuffer* InBuffer, void* InWritableData, uint64 InWritableSize, FRHIBufferInitializer::FFinalizeCallback&& InFinalizeCallback)
	: FinalizeCallback(Forward<FFinalizeCallback>(InFinalizeCallback))
	, CommandList(&RHICmdList)
	, Buffer(InBuffer)
	, WritableData(InWritableData)
	, WritableSize(InWritableSize)
{
	check(InBuffer != nullptr);
	RHICmdList.AddPendingBufferUpload(InBuffer);
}

FBufferRHIRef FRHIBufferInitializer::Finalize()
{
	FBufferRHIRef Result;
	if (FinalizeCallback)
	{
		check(Buffer != nullptr);

		FRHICommandListScopedPipelineGuard ScopedPipeline(*CommandList);
		Result = FinalizeCallback(*CommandList);

		RemovePendingBufferUpload();

		Reset();
	}
	return Result;
}

void FRHIBufferInitializer::RemovePendingBufferUpload()
{
	CommandList->RemovePendingBufferUpload(Buffer);
}
