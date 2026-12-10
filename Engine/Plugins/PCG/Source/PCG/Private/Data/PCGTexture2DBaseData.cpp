// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Data/PCGTexture2DBaseData.h"

#include "PCGContext.h"
#include "Data/PCGBasePointData.h"
#include "Data/PCGPointArrayData.h"
#include "Data/PCGPointData.h"

#include "TextureResource.h"
#include "Engine/Texture.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(PCGTexture2DBaseData)

PCG_DEFINE_TYPE_INFO(FPCGDataTypeInfoTexture2DBase, UPCGTexture2DBaseData)

void UPCGTexture2DBaseData::GetResourceSizeEx(FResourceSizeEx& CumulativeResourceSize)
{
	Super::GetResourceSizeEx(CumulativeResourceSize);

	if (TextureHandle.IsValid())
	{
		CumulativeResourceSize.AddDedicatedVideoMemoryBytes(TextureHandle->ComputeMemorySize());
	}

	CumulativeResourceSize.AddDedicatedSystemMemoryBytes(ColorData.GetAllocatedSize());
}

bool UPCGTexture2DBaseData::RequestCPUReadback() const
{
	// Workaround for data that should be mutable but cannot be mutable because they are UProperties.
	return const_cast<UPCGTexture2DBaseData*>(this)->RequestCPUReadback();
}

void UPCGTexture2DBaseData::CopyTexture2DBaseData(UPCGTexture2DBaseData* NewTextureData) const
{
	CopyBaseSurfaceData(NewTextureData);

	NewTextureData->Format = Format;
	NewTextureData->NumMips = NumMips;
	NewTextureData->Filter = Filter;
	NewTextureData->TextureHandle = TextureHandle;
	NewTextureData->Bounds = Bounds;
	NewTextureData->ColorData = ColorData;
	// Reset readback state so the copy can independently trigger readback if ColorData is empty.
	NewTextureData->bReadbackInitiated = false;
	// If ColorData was populated on the source (direct-init or already-read-back), the copy has it too.
	NewTextureData->bIsReadbackComplete = !ColorData.IsEmpty();
}

FTransform UPCGTexture2DBaseData::ComputeTransform(const IPCGGraphExecutionSource* InExecutionSource)
{
	FTransform Transform = FTransform::Identity;

	if (InExecutionSource)
	{
		const FBox Bounds = InExecutionSource->GetExecutionState().GetBounds();
		Transform = InExecutionSource->GetExecutionState().GetTransform();
		Transform.SetScale3D(Transform.GetScale3D() * Bounds.GetExtent());
	}

	return Transform;
}
