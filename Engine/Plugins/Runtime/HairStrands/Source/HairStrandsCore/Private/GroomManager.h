// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "RendererInterface.h"
#include "Containers/Array.h"
#include "Engine/EngineTypes.h"
#include "Shader.h"
#include "RenderResource.h"
#include "RenderGraphResources.h"
#include "HairStrandsInterface.h"
#include "HairStrandsMeshProjection.h"


////////////////////////////////////////////////////////////////////////////////////////////////////
// Misc/Helpers

struct FHairStrandClusterData;
class FRDGPooledBuffer;
struct IPooledRenderTarget;
struct FRWBuffer;
struct FHairGroupInstance;
class  FHairGroupPublicData;
class  FRDGShaderResourceView;
class  FResourceArrayInterface;
class  FSceneView;
class  UTexture2D;

////////////////////////////////////////////////////////////////////////////////////////////////////
// Mesh transfer and hair projection debug infos

enum class EHairStrandsProjectionMeshType
{
	RestMesh,
	DeformedMesh,
	SourceMesh,
	TargetMesh
};

enum EHairBufferSwapType
{
	BeginOfFrame,
	EndOfFrame,
	Tick,
	RenderFrame
};

EHairBufferSwapType GetHairSwapBufferType();

////////////////////////////////////////////////////////////////////////////////////////////////////
// Registrations & update

void RegisterHairStrands(struct FHairGroupInstance* Instance);
void UnregisterHairStrands(uint32 ComponentId);

////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////

