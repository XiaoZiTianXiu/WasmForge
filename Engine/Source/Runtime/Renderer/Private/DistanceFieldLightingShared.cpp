// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "DistanceFieldLightingShared.h"
#include "RenderGraphUtils.h"

FDistanceFieldObjectBuffers::FDistanceFieldObjectBuffers() = default;
FDistanceFieldObjectBuffers::~FDistanceFieldObjectBuffers() = default;

void FDistanceFieldObjectBuffers::Initialize()
{
}

void FDistanceFieldObjectBuffers::Release()
{
	Bounds = nullptr;
	Data = nullptr;
}

size_t FDistanceFieldObjectBuffers::GetSizeBytes() const
{
	return TryGetSize(Bounds) + TryGetSize(Data);
}
