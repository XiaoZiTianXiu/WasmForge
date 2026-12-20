// Copyright Epic Games, Inc. All Rights Reserved.

/*=============================================================================
	SoftwareRTScene.h: Opt-in Compute BVH2 Software Ray Tracing scene (Layer 0).
	Zero CPU/GPU/memory cost when r.WebGPU.SoftwareRT == 0 and SoftwarePathTracing is off.
=============================================================================*/

#pragma once

#include "CoreMinimal.h"
#include "RenderGraphDefinitions.h"
#include "ShaderParameterMacros.h"
#include "ShaderParameterStruct.h"

class FRDGBuilder;
class FScene;
class FViewInfo;

namespace SoftwareRT
{
	// GPU struct layouts matching Engine/Shaders/Private/SoftwareRT/SoftwareRTCommon.ush
	struct alignas(16) FSWRTBLASNode
	{
		FVector3f BoundsMin;
		uint32 LeftOrFirstTri;
		FVector3f BoundsMax;
		uint32 TriCountOrRight;
	};
	static_assert(sizeof(FSWRTBLASNode) == 32, "FSWRTBLASNode must be 32 bytes");

	struct alignas(16) FSWRTTriangle
	{
		FVector3f P0;
		uint32 PackedNormal01;
		FVector3f E1;
		uint32 PackedNormal2Mat;
		FVector3f E2;
		uint32 PackedColorAndFlags;
	};
	static_assert(sizeof(FSWRTTriangle) == 48, "FSWRTTriangle must be 48 bytes");

	struct alignas(16) FSWRTTLASNode
	{
		FVector3f BoundsMin;
		uint32 LeftOrInstanceIndex;
		FVector3f BoundsMax;
		uint32 RightOrLeafFlag;
	};
	static_assert(sizeof(FSWRTTLASNode) == 32, "FSWRTTLASNode must be 32 bytes");

	struct alignas(16) FSWRTInstance
	{
		FVector4f WorldToLocalRow0;
		FVector4f WorldToLocalRow1;
		FVector4f WorldToLocalRow2;
		uint32 BLASNodeOffset;
		uint32 BLASTriOffset;
		uint32 LumenCardId;
		uint32 MaterialFlags;
	};
	static_assert(sizeof(FSWRTInstance) == 64, "FSWRTInstance must be 64 bytes");

	static constexpr uint32 LeafFlagBit = 0x80000000u;
	static constexpr uint32 InvalidIndex = 0xFFFFFFFFu;
	static constexpr uint32 InvalidLumenCardId = 0xFFFFFFFFu;
	static constexpr uint32 InstanceFlagCastShadow = 0x00000001u;
	static constexpr uint32 InstanceFlagTwoSided = 0x00000002u;

	/**
	 * Exactly 4 read-only storage buffers (<= 16 WebGPU storage buffer limit).
	 * Bind alongside SoftwareRTTraversal.ush.
	 */
	BEGIN_SHADER_PARAMETER_STRUCT(FSceneParameters, )
		SHADER_PARAMETER_RDG_BUFFER_SRV(ByteAddressBuffer, SWRT_BLASNodes)
		SHADER_PARAMETER_RDG_BUFFER_SRV(ByteAddressBuffer, SWRT_BLASTriangles)
		SHADER_PARAMETER_RDG_BUFFER_SRV(StructuredBuffer<FSWRTTLASNode>, SWRT_TLASNodes)
		SHADER_PARAMETER_RDG_BUFFER_SRV(StructuredBuffer<FSWRTInstance>, SWRT_TLASInstances)
		SHADER_PARAMETER(uint32, SWRT_TLASInstanceCount)
		SHADER_PARAMETER(uint32, SWRT_TLASNodeCount)
		SHADER_PARAMETER(uint32, SWRT_BLASNodeCount)
		SHADER_PARAMETER(uint32, SWRT_BLASTriangleCount)
	END_SHADER_PARAMETER_STRUCT()

	/** Returns true when r.WebGPU.SoftwareRT != 0. */
	bool IsEnabled();

	/** Returns true if Compute BVH shaders should be compiled for the given shader platform. */
	bool ShouldCompileShaders(EShaderPlatform Platform);

	/** Populates FSceneParameters with valid 1-element dummy buffers and zero counts (zero GPU work). */
	void FillEmptyParameters(FRDGBuilder& GraphBuilder, FSceneParameters& OutParameters);

	/**
	 * Lazily builds/updates the per-scene CPU BLAS pool and GPU compute TLAS for the given View,
	 * then populates OutParameters.
	 *
	 * Returns false (and fills empty parameters) when disabled and bForceEnable == false.
	 * Safe to call multiple times within the same FRDGBuilder: reuses cached frame TLAS.
	 */
	bool GetOrBuildSceneParameters(
		FRDGBuilder& GraphBuilder,
		const FScene& Scene,
		const FViewInfo& View,
		FSceneParameters& OutParameters,
		bool bForceEnable = false);
}
