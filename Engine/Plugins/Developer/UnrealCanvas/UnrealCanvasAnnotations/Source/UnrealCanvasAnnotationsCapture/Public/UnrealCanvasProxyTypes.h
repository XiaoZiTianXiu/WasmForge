// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "RHIResources.h"

struct FUnrealCanvasProxyInstance
{
	FMatrix44f LocalToWorld = FMatrix44f::Identity;
	FVector4f  ColorAlpha   = FVector4f(0.2f, 0.5f, 0.9f, 0.6f);
	// Group palette bytes / 255. Alpha is a set/unset marker, not opacity: the matte discards at 0.
	FVector4f  MatteColor    = FVector4f(0.f, 0.f, 0.f, 0.f);
	FVector4f  Params        = FVector4f(0.f, 0.f, 0.f, 0.f);
	// Ref-held LOD0 GPU buffers, grabbed at collect. Co-owning the FBufferRHIRef keeps the buffers
	// alive so a GC'd / streamed / user-swapped source UStaticMesh can't free them out from under the
	// render-thread draw; re-grabbed every collect, so a mesh swap is picked up next frame.
	FBufferRHIRef PositionVertexBuffer;
	FBufferRHIRef IndexBuffer;
	uint32 NumVertices = 0;
	uint32 NumIndices  = 0;
};
