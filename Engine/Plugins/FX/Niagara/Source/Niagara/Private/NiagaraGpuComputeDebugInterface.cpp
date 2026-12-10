// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "NiagaraGpuComputeDebugInterface.h"
#include "NiagaraGpuComputeDebug.h"

#if NIAGARA_COMPUTEDEBUG_ENABLED

void FNiagaraGpuComputeDebugInterface::AddTexture(FRDGBuilder& GraphBuilder, FNiagaraSystemInstanceID SystemInstanceID, FName SourceName, FRDGTextureRef Texture, FVector2D PreviewDisplayRange)
{
	if (ComputeDebug != nullptr)
	{
		ComputeDebug->AddTexture(GraphBuilder, SystemInstanceID, SourceName, Texture, PreviewDisplayRange);
	}
}

void FNiagaraGpuComputeDebugInterface::AddAttributeTexture(FRDGBuilder& GraphBuilder, FNiagaraSystemInstanceID SystemInstanceID, FName SourceName, FRDGTextureRef Texture, FIntPoint NumTextureAttributes, FIntVector4 AttributeIndices, FVector2D PreviewDisplayRange)
{
	if (ComputeDebug != nullptr)
	{
		ComputeDebug->AddAttributeTexture(GraphBuilder, SystemInstanceID, SourceName, Texture, NumTextureAttributes, AttributeIndices, PreviewDisplayRange);
	}
}

void FNiagaraGpuComputeDebugInterface::AddAttributeTexture(FRDGBuilder& GraphBuilder, FNiagaraSystemInstanceID SystemInstanceID, FName SourceName, FRDGTextureRef Texture, FIntVector4 NumTextureAttributes, FIntVector4 AttributeIndices, FVector2D PreviewDisplayRange)
{
	if (ComputeDebug != nullptr )
	{
		ComputeDebug->AddAttributeTexture(GraphBuilder, SystemInstanceID, SourceName, Texture, NumTextureAttributes, AttributeIndices, PreviewDisplayRange);
	}
}

#endif //NIAGARA_COMPUTEDEBUG_ENABLED
