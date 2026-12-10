// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Data/PCGSurfaceData.h"
#include "Data/PCGSpatialData.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(PCGSurfaceData)

PCG_DEFINE_TYPE_INFO(FPCGDataTypeInfoSurface, UPCGSurfaceData)

void UPCGSurfaceData::CopyBaseSurfaceData(UPCGSurfaceData* NewSurfaceData) const
{
	NewSurfaceData->Transform = Transform;
	NewSurfaceData->bKeepZeroDensityPoints = bKeepZeroDensityPoints;
}
