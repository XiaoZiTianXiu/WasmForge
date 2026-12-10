// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "TmvStructuredBufferSwizzlingShader.h"
#include "GlobalShader.h"
#include "ShaderCore.h"
#include "ShaderParameterMacros.h"
#include "CoreMinimal.h"

IMPLEMENT_GLOBAL_SHADER(FTmvStructuredBufferSwizzlePS, "/Plugin/TmvMedia/Private/TmvStructuredBufferSwizzler.usf", "MainPS", SF_Pixel);
IMPLEMENT_GLOBAL_SHADER(FTmvSwizzleVS, "/Plugin/TmvMedia/Private/TmvStructuredBufferSwizzler.usf", "MainVS", SF_Vertex);
