// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

/*=============================================================================
	MeshPassProcessor.h
=============================================================================*/

#pragma once

#include "RayTracingGeometryInstance.h"
#include "MeshPassProcessor.h"
#include "SpanAllocator.h"

class FRayTracingGeometry;
struct FRayTracingSBTAllocation;
class FViewUniformShaderParameters;

struct FRayTracingCachedMeshCommandFlags
{
	FRayTracingCachedMeshCommandFlags()
	{
		Data = 0;

		bAllSegmentsOpaque = true;
		bAnySegmentsOpaque = false;
		bAnySegmentsAlphaMasked = false;
		bAnySegmentsDitherMasked = false;
		bAllSegmentsTranslucent = true;
		bAnySegmentsTranslucent = false;
		bAllSegmentsCastShadow = true;
		bAnySegmentsCastShadow = false;
		bAnySegmentsOpaqueCastShadow = false;
		bAnySegmentsAlphaMaskedCastShadow = false;
		bAnySegmentsDitherMaskedCastShadow = false;
		bAnySegmentsTranslucentCastShadow = false;
		bAnySegmentsDecal = false;
		bAllSegmentsDecal = true;
		bTwoSided = false;
		bIsSky = false;
	}

	bool operator==(const FRayTracingCachedMeshCommandFlags& Other) const
	{
		return CachedMeshCommandHash == Other.CachedMeshCommandHash && Data == Other.Data;
	}

	bool operator!=(const FRayTracingCachedMeshCommandFlags& Other) const
	{
		return !(*this == Other);
	}

	friend uint32 GetTypeHash(const FRayTracingCachedMeshCommandFlags& Key)
	{
		return HashCombine(GetTypeHash(Key.CachedMeshCommandHash), Key.Data);
	}

	uint64 CachedMeshCommandHash = 0;
	union
	{
		struct
		{
			bool bAllSegmentsOpaque : 1;
			bool bAnySegmentsOpaque : 1;
			bool bAnySegmentsAlphaMasked : 1; // doesn't include dither masked since path tracing and lightmap tracing handle those differently
			bool bAnySegmentsDitherMasked : 1;
			bool bAllSegmentsTranslucent : 1;
			bool bAnySegmentsTranslucent : 1;
			bool bAllSegmentsCastShadow : 1;
			bool bAnySegmentsCastShadow : 1;
			bool bAnySegmentsOpaqueCastShadow : 1;
			bool bAnySegmentsAlphaMaskedCastShadow : 1; // doesn't include dither masked since path tracing and lightmap tracing handle those differently
			bool bAnySegmentsDitherMaskedCastShadow : 1;
			bool bAnySegmentsTranslucentCastShadow : 1;
			bool bAnySegmentsDecal : 1;
			bool bAllSegmentsDecal : 1;
			bool bTwoSided : 1;
			bool bIsSky : 1;
			UE_DEPRECATED(6.0, "Per-command reverse culling flag is no longer supported in ray tracing.")
			bool bAllSegmentsReverseCulling : 1;
		};
		uint32 Data;
	};
};
static_assert(sizeof(FRayTracingCachedMeshCommandFlags) <= 16, "Increasing the size of FRayTracingCachedMeshCommandFlags will negatively affect performance of ray tracing instance gathering.");

struct FRayTracingInstanceMaskAndFlags
{
	uint8 Mask = 0;
	ERayTracingInstanceFlags Flags = ERayTracingInstanceFlags::None;
};

class FRayTracingMeshCommand
{
public:
	FMeshDrawShaderBindings ShaderBindings;
	FRHIRayTracingShader* MaterialShader = nullptr;

	uint32 MaterialShaderIndex = UINT_MAX;
	uint32 GeometrySegmentIndex = UINT_MAX;

	bool bCastRayTracedShadows : 1 = true;
	bool bOpaque : 1 = true;
	bool bAlphaMasked : 1 = false;
	bool bDitherMasked : 1 = false;
	bool bIsTranslucent : 1 = false;
	bool bDecal : 1 = false;
	bool bIsSky : 1 = false;
	bool bTwoSided : 1 = false;
	UE_DEPRECATED(6.0, "Per-command reverse culling flag is no longer supported in ray tracing.")
	bool bReverseCulling : 1 = false;
	bool bNaniteRayTracing : 1 = false;
	bool bProceduralPrimitive : 1 = false;
	bool bCanBeCached : 1 = false;

	RENDERER_API void SetRayTracingShaderBindingsForHitGroup(
		FRayTracingLocalShaderBindingWriter* BindingWriter,
		const TUniformBufferRef<FViewUniformShaderParameters>& ViewUniformBuffer,
		FRHIUniformBuffer* SceneUniformBuffer,
		FRHIUniformBuffer* NaniteUniformBuffer,
		uint32 RecordIndex,
		const FRHIRayTracingGeometry* RayTracingGeometry,
		uint32 SegmentIndex,
		uint32 HitGroupIndexInPipeline,
		ERayTracingLocalShaderBindingType BindingType) const;

	/** Sets ray hit group shaders on the mesh command and allocates room for the shader bindings. */
	RENDERER_API void SetShader(const TShaderRef<FShader>& Shader);

	RENDERER_API bool IsUsingNaniteRayTracing() const;

	RENDERER_API void UpdateFlags(FRayTracingCachedMeshCommandFlags& Flags) const;

	bool HasGlobalUniformBufferBindings() const
	{
		return ViewUniformBufferParameter.IsBound() ||
			SceneUniformBufferParameter.IsBound() ||
			NaniteUniformBufferParameter.IsBound();
	}
	
	PRAGMA_DISABLE_DEPRECATION_WARNINGS
	FRayTracingMeshCommand() = default;
	FRayTracingMeshCommand(const FRayTracingMeshCommand&) = default;
	FRayTracingMeshCommand& operator=(const FRayTracingMeshCommand&) = default;
	FRayTracingMeshCommand(FRayTracingMeshCommand&&) = default;
	FRayTracingMeshCommand& operator=(FRayTracingMeshCommand&&) = default;
	PRAGMA_ENABLE_DEPRECATION_WARNINGS

private:
	FShaderUniformBufferParameter ViewUniformBufferParameter;
	FShaderUniformBufferParameter SceneUniformBufferParameter;
	FShaderUniformBufferParameter NaniteUniformBufferParameter;
};

class FRayTracingMeshCommandStorage
{
public:
	int32 Allocate(int32 Num)
	{
		const int32 StartOffset = Allocator.Allocate(Num);

		{
			const int32 MaxSize = Allocator.GetMaxSize();

			if (MaxSize > Array.Num())
			{
				Array.SetNum(MaxSize);
			}
		}

		return StartOffset;
	}

	void Free(int32 StartOffset, int32 Num)
	{
		Allocator.Free(StartOffset, Num);
	}

	FRayTracingMeshCommand& operator[](int32 Index)
	{
		return Array[Index];
	}

	const FRayTracingMeshCommand& operator[](int32 Index) const
	{
		return Array[Index];
	}

	bool IsEmpty() const
	{
		return Allocator.GetSparselyAllocatedSize() == 0;
	}

private:
	TArray<FRayTracingMeshCommand> Array;
	FSpanAllocator Allocator;
};

class FRayTracingShaderBindingData
{
public:

	// TODO: Deprecate and only support RayTracingMeshCommandIndex
	FRayTracingShaderBindingData(
		const FRayTracingMeshCommand* InRayTracingMeshCommand, 
		const FRHIRayTracingGeometry* InRayTracingGeometry,
		bool bInDynamicRayTracingGeometry,
		uint32 InSBTRecordIndex, 
		ERayTracingLocalShaderBindingType InBindingType, 
		bool bInHidden)
		: RayTracingMeshCommand(InRayTracingMeshCommand)
		, RayTracingGeometry(InRayTracingGeometry)
		, RayTracingMeshCommandIndex(INDEX_NONE)
		, SBTRecordIndex(InSBTRecordIndex)
		, BindingType(InBindingType)
		, bHidden(bInHidden)
		, bDynamicRayTracingGeometry(bInDynamicRayTracingGeometry)
	{
	}

	FRayTracingShaderBindingData(
		uint32 InRayTracingMeshCommandIndex,
		const FRHIRayTracingGeometry* InRayTracingGeometry,
		bool bInDynamicRayTracingGeometry,
		uint32 InSBTRecordIndex,
		ERayTracingLocalShaderBindingType InBindingType,
		bool bInHidden)
		: RayTracingMeshCommand(nullptr)
		, RayTracingGeometry(InRayTracingGeometry)
		, RayTracingMeshCommandIndex(InRayTracingMeshCommandIndex)
		, SBTRecordIndex(InSBTRecordIndex)
		, BindingType(InBindingType)
		, bHidden(bInHidden)
		, bDynamicRayTracingGeometry(bInDynamicRayTracingGeometry)
	{
	}

	const FRayTracingMeshCommand& GetRayTracingMeshCommand(const FRayTracingMeshCommandStorage& Storage) const
	{
		return RayTracingMeshCommand ? *RayTracingMeshCommand : Storage[RayTracingMeshCommandIndex];
	}

	const FRayTracingMeshCommand* RayTracingMeshCommand; // TODO: Deprecate and only support RayTracingMeshCommandIndex
	const FRHIRayTracingGeometry* RayTracingGeometry;
	uint32 RayTracingMeshCommandIndex;
	uint32 SBTRecordIndex;
	ERayTracingLocalShaderBindingType BindingType;
	bool bHidden : 1;
	bool bDynamicRayTracingGeometry : 1;
	
	PRAGMA_DISABLE_DEPRECATION_WARNINGS
	FRayTracingShaderBindingData(const FRayTracingShaderBindingData&) = default;
	FRayTracingShaderBindingData& operator=(const FRayTracingShaderBindingData&) = default;
	FRayTracingShaderBindingData(FRayTracingShaderBindingData&&) = default;
	FRayTracingShaderBindingData& operator=(FRayTracingShaderBindingData&&) = default;
	PRAGMA_ENABLE_DEPRECATION_WARNINGS
};

template <>
struct TUseBitwiseSwap<FRayTracingShaderBindingData>
{
	// Prevent Memcpy call overhead during FRayTracingShaderBindingData sorting
	enum { Value = false };
};

typedef TArray<FRayTracingShaderBindingData, SceneRenderingAllocator> FRayTracingShaderBindingDataOneFrameArray;

class FRayTracingMeshCommandContext
{
public:

	virtual ~FRayTracingMeshCommandContext() = default;

	virtual FRayTracingMeshCommand& AddCommand(const FRayTracingMeshCommand& Initializer) = 0;

	virtual void FinalizeCommand(FRayTracingMeshCommand& RayTracingMeshCommand) = 0;
};

using FTempRayTracingMeshCommandStorage = TArray<FRayTracingMeshCommand>;

using FDynamicRayTracingMeshCommandStorage = TChunkedArray<FRayTracingMeshCommand>;

template<class T>
class FCachedRayTracingMeshCommandContext : public FRayTracingMeshCommandContext
{
public:
	FCachedRayTracingMeshCommandContext(T& InDrawListStorage) : DrawListStorage(InDrawListStorage) {}

	virtual FRayTracingMeshCommand& AddCommand(const FRayTracingMeshCommand& Initializer) override final
	{
		CommandIndex = DrawListStorage.Add(Initializer);
		return DrawListStorage[CommandIndex];
	}

	virtual void FinalizeCommand(FRayTracingMeshCommand& RayTracingMeshCommand) override final {}

	int32 CommandIndex = -1;

private:
	T& DrawListStorage;
};

/**
 * Collects dynamic ray tracing mesh commands into task-local storage. 
 * Commands belonging to a single instance are appended contiguously, so the caller records the resulting [Base, Base + Num) range and emits the shader bindings afterwards.
 */
class FDynamicRayTracingMeshCommandContext : public FRayTracingMeshCommandContext
{
public:
	FDynamicRayTracingMeshCommandContext
	(
		FDynamicRayTracingMeshCommandStorage& InDynamicCommandStorage,
		uint32 InGeometrySegmentIndex
	)
		: DynamicCommandStorage(InDynamicCommandStorage)
		, GeometrySegmentIndex(InGeometrySegmentIndex)
	{}

	virtual FRayTracingMeshCommand& AddCommand(const FRayTracingMeshCommand& Initializer) override final
	{
		const int32 Index = DynamicCommandStorage.AddElement(Initializer);
		FRayTracingMeshCommand& NewCommand = DynamicCommandStorage[Index];
		NewCommand.GeometrySegmentIndex = GeometrySegmentIndex;
		return NewCommand;
	}

	virtual void FinalizeCommand(FRayTracingMeshCommand& RayTracingMeshCommand) override final
	{
		check(GeometrySegmentIndex == RayTracingMeshCommand.GeometrySegmentIndex);
	}

private:
	FDynamicRayTracingMeshCommandStorage& DynamicCommandStorage;
	uint32 GeometrySegmentIndex;
};

/**
 * Emits the ray tracing shader bindings for a contiguous range of dynamic ray tracing mesh commands.
 * Mirrors FPrimitiveSceneInfo::CacheRayTracingShaderBindingData, which does the same job for cached static instances.
 */
RENDERER_API void EmitDynamicRayTracingShaderBindings(
	const FDynamicRayTracingMeshCommandStorage& CommandStorage,
	int32 BaseCommandIndex,
	int32 NumCommands,
	const FRHIRayTracingGeometry* RayTracingGeometry,
	bool bDynamicRayTracingGeometry,
	const FRayTracingSBTAllocation& SBTAllocation,
	FRayTracingShaderBindingDataOneFrameArray& OutShaderBindings);

class FRayTracingShaderCommand
{
public:
	FMeshDrawShaderBindings ShaderBindings;
	FRHIRayTracingShader* Shader = nullptr;

	uint32 ShaderIndex = UINT_MAX;
	uint32 SlotInScene = UINT_MAX;

	RENDERER_API void SetRayTracingShaderBindings(
		FRayTracingLocalShaderBindingWriter* BindingWriter,
		const TUniformBufferRef<FViewUniformShaderParameters>& ViewUniformBuffer,
		FRHIUniformBuffer* SceneUniformBuffer,
		FRHIUniformBuffer* NaniteUniformBuffer,
		uint32 ShaderIndexInPipeline,
		uint32 ShaderSlot) const;

	/** Sets ray tracing shader on the command and allocates room for the shader bindings. */
	RENDERER_API void SetShader(const TShaderRef<FShader>& Shader);

private:
	FShaderUniformBufferParameter ViewUniformBufferParameter;
	FShaderUniformBufferParameter SceneUniformBufferParameter;
	FShaderUniformBufferParameter NaniteUniformBufferParameter;
};
