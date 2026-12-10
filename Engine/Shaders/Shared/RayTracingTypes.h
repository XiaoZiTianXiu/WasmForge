// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

/*================================================================================================
	RayTracingTypes.h: used in ray tracing shaders and C++ code to define common types
	!!! Changing this file requires recompilation of the engine !!!
=================================================================================================*/

#include "HLSLStaticAssert.h"

#ifdef __cplusplus
#include "HLSLTypeAliases.h"

namespace UE::HLSL
{
#endif

struct FRayTracingInstanceDescriptor
{
	uint GPUSceneInstanceOrTransformIndex;
	uint OutputDescriptorIndex;
	uint AccelerationStructureIndex;
	uint InstanceId;
	uint InstanceMaskAndFlags;
	uint InstanceContributionToHitGroupIndex;
	uint SceneInstanceIndex;
};

struct FPathTracingLight
{
	float3  TranslatedWorldPosition;
	float3  Normal;
	float3  Tangent;
	float3  Color;
	float2  Dimensions; // Radius,Length or RectWidth,RectHeight or Sin(Angle/2),0 depending on light type
	float2  Shaping;    // Barndoor controls for RectLights, Cone angles for spot lights
	uint    DiffuseSpecularScale;
	float   IndirectLightingScale;
	float   Attenuation;
	float   FalloffExponent; // for non-inverse square decay lights only
	float   VolumetricScatteringIntensity;  // scale for volume contributions
	float   IESAtlasIndex;
	uint    Flags; // see defines PATHTRACER_FLAG_*
	uint    MissShaderIndex;  // used to implement light functions
	float2  RectLightAtlasUVScale;  // Rect. light atlas UV transformation
	float2  RectLightAtlasUVOffset; // Rect. light atlas UV transformation
	float3  CameraColorScale; // Tinting factor for camera rays only
	uint    Padding;
};
HLSL_STATIC_ASSERT(sizeof(FPathTracingLight) == 128, "Path tracing light structure should be kept as small as possible");

struct FPathTracingPackedPathState
{
	uint      RandSeqSampleIndex;
	uint      RandSeqSampleSeed;
	float3    RayOrigin;
	float3    RayDirection;
	float3    PathThroughput;
	uint2     PackedRoughnessSigma;
	uint2     PackedScatterPhase;
};
HLSL_STATIC_ASSERT(sizeof(FPathTracingPackedPathState) == 60, "Packed Path State size should be minimized");

struct FRayTracingDecal
{
	float3 		TranslatedBoundMin;
	uint   		Pad0; // keep structure aligned
	float3 		TranslatedBoundMax;
	uint   		CallableSlotIndex;
	float4x4	TranslatedWorldToDecal;
};
HLSL_STATIC_ASSERT(sizeof(FRayTracingDecal) == 96, "Ray tracing decal structure should be aligned to 32 bytes for optimal access on the GPU");

#ifdef __cplusplus
} // namespace UE::HLSL

using FRayTracingInstanceDescriptor = UE::HLSL::FRayTracingInstanceDescriptor;
using FPathTracingLight = UE::HLSL::FPathTracingLight;
using FPathTracingPackedPathState = UE::HLSL::FPathTracingPackedPathState;
using FRayTracingDecal = UE::HLSL::FRayTracingDecal;

#endif
