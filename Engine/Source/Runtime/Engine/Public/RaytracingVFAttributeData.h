// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Array.h"
#include "RendererInterface.h"

struct FRaytracingVFUVData
{
	FRHIShaderResourceView* BufferSRV = nullptr;

	uint32 NumCoordinates = 0;
};

struct FRaytracingVFSectionData
{
	FRaytracingVFUVData UV;
};

struct FRaytracingVFAttributeData
{
	TArray<FRaytracingVFSectionData, TInlineAllocator<4>> Sections;
};
