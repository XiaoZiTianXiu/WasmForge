// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "LightmapGBuffer.h"

IMPLEMENT_STATIC_UNIFORM_BUFFER_STRUCT(FLightmapGBufferParams, "LightmapGBufferParams", SceneTextures);

IMPLEMENT_MATERIAL_SHADER_TYPE(, FLightmapGBufferVS, TEXT("/Plugin/GPULightmass/Private/LightmapGBuffer.usf"), TEXT("LightmapGBufferVS"), SF_Vertex);
IMPLEMENT_MATERIAL_SHADER_TYPE(, FLightmapGBufferPS, TEXT("/Plugin/GPULightmass/Private/LightmapGBuffer.usf"), TEXT("LightmapGBufferPS"), SF_Pixel);
