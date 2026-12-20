// Copyright Epic Games, Inc. All Rights Reserved.

/*=============================================================================
	SoftwareRTScene.cpp: Opt-in Compute BVH2 Software Ray Tracing scene (Layer 0).
	- CPU binned-SAH BVH2 BLAS builder from FStaticMeshLODResources with pooled
	  sub-allocation capped by r.WebGPU.SoftwareRT.BLASPoolSizeMB (default 64 MB).
	- GPU Compute Karras 2012 LBVH TLAS builder (SoftwareRTBuildTLAS.usf) with
	  <= 5 storage buffers, 0 storage textures, and strictly uniform barriers.
	- Zero CPU/GPU/memory cost when r.WebGPU.SoftwareRT == 0 (default).
=============================================================================*/

#include "SoftwareRT/SoftwareRTScene.h"

#include "DataDrivenShaderPlatformInfo.h"
#include "Engine/StaticMesh.h"
#include "GlobalShader.h"
#include "HAL/IConsoleManager.h"
#include "InstanceDataSceneProxy.h"
#include "Lumen/LumenSceneData.h"
#include "NaniteSceneProxy.h"
#include "PrimitiveSceneInfo.h"
#include "PrimitiveSceneProxy.h"
#include "RenderGraphBuilder.h"
#include "RenderGraphUtils.h"
#include "RenderResource.h"
#include "RHICommandList.h"
#include "ScenePrivate.h"
#include "SceneRendering.h"
#include "SceneView.h"
#include "ShaderParameterStruct.h"
#include "StaticMeshResources.h"
#include "StaticMeshSceneProxy.h"
#include "SystemTextures.h"

static TAutoConsoleVariable<int32> CVarWebGPUSoftwareRT(
	TEXT("r.WebGPU.SoftwareRT"),
	0,
	TEXT("Opt-in Compute BVH2 Software Ray Tracing scene (Layer 0).\n")
	TEXT("0 - Disabled (default; zero CPU/GPU/memory overhead)\n")
	TEXT("1 - Enabled"),
	ECVF_RenderThreadSafe);

static TAutoConsoleVariable<int32> CVarWebGPUSoftwareRTBLASPoolSizeMB(
	TEXT("r.WebGPU.SoftwareRT.BLASPoolSizeMB"),
	64,
	TEXT("Maximum GPU memory budget (in MB) for the pooled BLASNodes + BLASTriangles buffers (default 64 MB)."),
	ECVF_RenderThreadSafe);

static TAutoConsoleVariable<int32> CVarWebGPUSoftwareRTMaxInstances(
	TEXT("r.WebGPU.SoftwareRT.MaxInstances"),
	4096,
	TEXT("Maximum number of TLAS instances collected per frame for SoftwareRT."),
	ECVF_RenderThreadSafe);

static TAutoConsoleVariable<int32> CVarWebGPUSoftwareRTMaxTrianglesPerMesh(
	TEXT("r.WebGPU.SoftwareRT.MaxTrianglesPerMesh"),
	65536,
	TEXT("Preferred triangle cap per StaticMesh BLAS; selects a coarser LOD when exceeded."),
	ECVF_RenderThreadSafe);

static TAutoConsoleVariable<int32> CVarWebGPUSoftwareRTMaxBLASBuildsPerFrame(
	TEXT("r.WebGPU.SoftwareRT.MaxBLASBuildsPerFrame"),
	256,
	TEXT("Maximum number of new static mesh BLAS builds processed per frame."),
	ECVF_RenderThreadSafe);

static TAutoConsoleVariable<int32> CVarWebGPUSoftwareRTForceCPUTLAS(
	TEXT("r.WebGPU.SoftwareRT.ForceCPUTLAS"),
	0,
	TEXT("Debug toggle: 0 = GPU compute LBVH TLAS (default), 1 = CPU SAH TLAS fallback."),
	ECVF_RenderThreadSafe);

static TAutoConsoleVariable<int32> CVarWebGPUSoftwareRTReset(
	TEXT("r.WebGPU.SoftwareRT.Reset"),
	0,
	TEXT("Set to 1 to flush and rebuild the SoftwareRT BLAS pool on the next frame."),
	ECVF_RenderThreadSafe);

// ============================================================================
// Compute Shaders for GPU TLAS Construction (SoftwareRTBuildTLAS.usf)
// ============================================================================

class FSWRTComputeMortonCodesCS : public FGlobalShader
{
	DECLARE_GLOBAL_SHADER(FSWRTComputeMortonCodesCS)
	SHADER_USE_PARAMETER_STRUCT(FSWRTComputeMortonCodesCS, FGlobalShader)

	BEGIN_SHADER_PARAMETER_STRUCT(FParameters, )
		SHADER_PARAMETER_RDG_BUFFER_SRV(StructuredBuffer<FVector4f>, InstanceBoundsBuffer)
		SHADER_PARAMETER_RDG_BUFFER_UAV(RWStructuredBuffer<FUintVector2>, RWMortonCodes)
		SHADER_PARAMETER(FVector3f, SceneBoundsMin)
		SHADER_PARAMETER(FVector3f, SceneBoundsInvExtent)
		SHADER_PARAMETER(uint32, InstanceCount)
		SHADER_PARAMETER(uint32, PaddedInstanceCount)
	END_SHADER_PARAMETER_STRUCT()

	static bool ShouldCompilePermutation(const FGlobalShaderPermutationParameters& Parameters)
	{
		return SoftwareRT::ShouldCompileShaders(Parameters.Platform);
	}
};

IMPLEMENT_GLOBAL_SHADER(FSWRTComputeMortonCodesCS, "/Engine/Private/SoftwareRT/SoftwareRTBuildTLAS.usf", "ComputeMortonCodesCS", SF_Compute);

class FSWRTBitonicSortLocalCS : public FGlobalShader
{
	DECLARE_GLOBAL_SHADER(FSWRTBitonicSortLocalCS)
	SHADER_USE_PARAMETER_STRUCT(FSWRTBitonicSortLocalCS, FGlobalShader)

	BEGIN_SHADER_PARAMETER_STRUCT(FParameters, )
		SHADER_PARAMETER_RDG_BUFFER_UAV(RWStructuredBuffer<FUintVector2>, RWMortonCodes)
		SHADER_PARAMETER(uint32, PaddedInstanceCount)
	END_SHADER_PARAMETER_STRUCT()

	static bool ShouldCompilePermutation(const FGlobalShaderPermutationParameters& Parameters)
	{
		return SoftwareRT::ShouldCompileShaders(Parameters.Platform);
	}
};

IMPLEMENT_GLOBAL_SHADER(FSWRTBitonicSortLocalCS, "/Engine/Private/SoftwareRT/SoftwareRTBuildTLAS.usf", "BitonicSortLocalCS", SF_Compute);

class FSWRTBitonicSortGlobalStepCS : public FGlobalShader
{
	DECLARE_GLOBAL_SHADER(FSWRTBitonicSortGlobalStepCS)
	SHADER_USE_PARAMETER_STRUCT(FSWRTBitonicSortGlobalStepCS, FGlobalShader)

	BEGIN_SHADER_PARAMETER_STRUCT(FParameters, )
		SHADER_PARAMETER_RDG_BUFFER_UAV(RWStructuredBuffer<FUintVector2>, RWMortonCodes)
		SHADER_PARAMETER(uint32, PaddedInstanceCount)
		SHADER_PARAMETER(uint32, SortStageK)
		SHADER_PARAMETER(uint32, SortSubStageJ)
	END_SHADER_PARAMETER_STRUCT()

	static bool ShouldCompilePermutation(const FGlobalShaderPermutationParameters& Parameters)
	{
		return SoftwareRT::ShouldCompileShaders(Parameters.Platform);
	}
};

IMPLEMENT_GLOBAL_SHADER(FSWRTBitonicSortGlobalStepCS, "/Engine/Private/SoftwareRT/SoftwareRTBuildTLAS.usf", "BitonicSortGlobalStepCS", SF_Compute);

class FSWRTBitonicSortLocalMergeCS : public FGlobalShader
{
	DECLARE_GLOBAL_SHADER(FSWRTBitonicSortLocalMergeCS)
	SHADER_USE_PARAMETER_STRUCT(FSWRTBitonicSortLocalMergeCS, FGlobalShader)

	BEGIN_SHADER_PARAMETER_STRUCT(FParameters, )
		SHADER_PARAMETER_RDG_BUFFER_UAV(RWStructuredBuffer<FUintVector2>, RWMortonCodes)
		SHADER_PARAMETER(uint32, PaddedInstanceCount)
		SHADER_PARAMETER(uint32, SortStageK)
	END_SHADER_PARAMETER_STRUCT()

	static bool ShouldCompilePermutation(const FGlobalShaderPermutationParameters& Parameters)
	{
		return SoftwareRT::ShouldCompileShaders(Parameters.Platform);
	}
};

IMPLEMENT_GLOBAL_SHADER(FSWRTBitonicSortLocalMergeCS, "/Engine/Private/SoftwareRT/SoftwareRTBuildTLAS.usf", "BitonicSortLocalMergeCS", SF_Compute);

class FSWRTBuildTLASHierarchyCS : public FGlobalShader
{
	DECLARE_GLOBAL_SHADER(FSWRTBuildTLASHierarchyCS)
	SHADER_USE_PARAMETER_STRUCT(FSWRTBuildTLASHierarchyCS, FGlobalShader)

	BEGIN_SHADER_PARAMETER_STRUCT(FParameters, )
		SHADER_PARAMETER_RDG_BUFFER_SRV(StructuredBuffer<FUintVector2>, SortedMortonCodes)
		SHADER_PARAMETER_RDG_BUFFER_SRV(StructuredBuffer<FVector4f>, InstanceBoundsBuffer)
		SHADER_PARAMETER_RDG_BUFFER_UAV(RWStructuredBuffer<FSWRTTLASNode>, RWTLASNodes)
		SHADER_PARAMETER_RDG_BUFFER_UAV(RWStructuredBuffer<uint32>, RWNodeParents)
		SHADER_PARAMETER_RDG_BUFFER_UAV(RWStructuredBuffer<uint32>, RWAtomicBounds)
		SHADER_PARAMETER(uint32, InstanceCount)
	END_SHADER_PARAMETER_STRUCT()

	static bool ShouldCompilePermutation(const FGlobalShaderPermutationParameters& Parameters)
	{
		return SoftwareRT::ShouldCompileShaders(Parameters.Platform);
	}
};

IMPLEMENT_GLOBAL_SHADER(FSWRTBuildTLASHierarchyCS, "/Engine/Private/SoftwareRT/SoftwareRTBuildTLAS.usf", "BuildTLASHierarchyCS", SF_Compute);

class FSWRTRefitTLASBoundsCS : public FGlobalShader
{
	DECLARE_GLOBAL_SHADER(FSWRTRefitTLASBoundsCS)
	SHADER_USE_PARAMETER_STRUCT(FSWRTRefitTLASBoundsCS, FGlobalShader)

	BEGIN_SHADER_PARAMETER_STRUCT(FParameters, )
		SHADER_PARAMETER_RDG_BUFFER_SRV(StructuredBuffer<FUintVector2>, SortedMortonCodes)
		SHADER_PARAMETER_RDG_BUFFER_SRV(StructuredBuffer<FVector4f>, InstanceBoundsBuffer)
		SHADER_PARAMETER_RDG_BUFFER_SRV(StructuredBuffer<uint32>, NodeParents)
		SHADER_PARAMETER_RDG_BUFFER_UAV(RWStructuredBuffer<uint32>, RWAtomicBounds)
		SHADER_PARAMETER(uint32, InstanceCount)
	END_SHADER_PARAMETER_STRUCT()

	static bool ShouldCompilePermutation(const FGlobalShaderPermutationParameters& Parameters)
	{
		return SoftwareRT::ShouldCompileShaders(Parameters.Platform);
	}
};

IMPLEMENT_GLOBAL_SHADER(FSWRTRefitTLASBoundsCS, "/Engine/Private/SoftwareRT/SoftwareRTBuildTLAS.usf", "RefitTLASBoundsCS", SF_Compute);

class FSWRTFinalizeTLASBoundsCS : public FGlobalShader
{
	DECLARE_GLOBAL_SHADER(FSWRTFinalizeTLASBoundsCS)
	SHADER_USE_PARAMETER_STRUCT(FSWRTFinalizeTLASBoundsCS, FGlobalShader)

	BEGIN_SHADER_PARAMETER_STRUCT(FParameters, )
		SHADER_PARAMETER_RDG_BUFFER_SRV(StructuredBuffer<uint32>, AtomicBounds)
		SHADER_PARAMETER_RDG_BUFFER_UAV(RWStructuredBuffer<FSWRTTLASNode>, RWTLASNodes)
		SHADER_PARAMETER(uint32, InternalNodeCount)
	END_SHADER_PARAMETER_STRUCT()

	static bool ShouldCompilePermutation(const FGlobalShaderPermutationParameters& Parameters)
	{
		return SoftwareRT::ShouldCompileShaders(Parameters.Platform);
	}
};

IMPLEMENT_GLOBAL_SHADER(FSWRTFinalizeTLASBoundsCS, "/Engine/Private/SoftwareRT/SoftwareRTBuildTLAS.usf", "FinalizeTLASBoundsCS", SF_Compute);

// ============================================================================
// Internal CPU SAH BVH2 Builder & Per-Scene Pool Manager
// ============================================================================

namespace SoftwareRTInternal
{
	using namespace SoftwareRT;

	// Non-invasive accessors for protected members on Engine scene proxies (avoids editing Engine headers)
	struct FPrimitiveSceneProxyAccessor : public FPrimitiveSceneProxy
	{
		static bool IsStaticMeshProxy(const FPrimitiveSceneProxy* Proxy)
		{
			return Proxy != nullptr && static_cast<const FPrimitiveSceneProxyAccessor*>(Proxy)->bIsStaticMesh != 0;
		}
	};

	struct FStaticMeshSceneProxyAccessor : public FStaticMeshSceneProxy
	{
		static const FStaticMeshRenderData* GetRenderData(const FStaticMeshSceneProxy* Proxy)
		{
			return Proxy != nullptr ? static_cast<const FStaticMeshSceneProxyAccessor*>(Proxy)->RenderData : nullptr;
		}

		static int32 GetClampedMinLOD(const FStaticMeshSceneProxy* Proxy)
		{
			return Proxy != nullptr ? static_cast<const FStaticMeshSceneProxyAccessor*>(Proxy)->ClampedMinLOD : 0;
		}
	};

	struct FNaniteSceneProxyAccessor : public Nanite::FSceneProxy
	{
		static const FStaticMeshRenderData* GetRenderData(const Nanite::FSceneProxy* Proxy)
		{
			return Proxy != nullptr ? static_cast<const FNaniteSceneProxyAccessor*>(Proxy)->RenderData : nullptr;
		}
	};

	static const FStaticMeshRenderData* ExtractStaticMeshRenderData(const FPrimitiveSceneProxy* Proxy, int32& OutMinLOD)
	{
		OutMinLOD = 0;
		if (Proxy == nullptr)
		{
			return nullptr;
		}

		if (Proxy->IsNaniteMesh())
		{
			const Nanite::FSceneProxyBase* NaniteBase = static_cast<const Nanite::FSceneProxyBase*>(Proxy);
			const Nanite::EFilterFlags Flags = NaniteBase->GetFilterFlags();
			if (EnumHasAnyFlags(Flags, Nanite::EFilterFlags::StaticMesh | Nanite::EFilterFlags::InstancedStaticMesh)
				&& !EnumHasAnyFlags(Flags, Nanite::EFilterFlags::SkeletalMesh | Nanite::EFilterFlags::Landscape))
			{
				const Nanite::FSceneProxy* NaniteSM = static_cast<const Nanite::FSceneProxy*>(NaniteBase);
				const FStaticMeshRenderData* RenderData = FNaniteSceneProxyAccessor::GetRenderData(NaniteSM);
				if (RenderData == nullptr && NaniteSM->GetStaticMesh() != nullptr)
				{
					RenderData = NaniteSM->GetStaticMesh()->GetRenderData();
				}
				return RenderData;
			}
			return nullptr;
		}

		if (FPrimitiveSceneProxyAccessor::IsStaticMeshProxy(Proxy))
		{
			const FStaticMeshSceneProxy* SMProxy = static_cast<const FStaticMeshSceneProxy*>(Proxy);
			OutMinLOD = FStaticMeshSceneProxyAccessor::GetClampedMinLOD(SMProxy);
			return FStaticMeshSceneProxyAccessor::GetRenderData(SMProxy);
		}

		return nullptr;
	}

	static uint16 PackOctNormal16(const FVector3f& InNormal)
	{
		FVector3f N = InNormal;
		const float LenSq = N.SizeSquared();
		if (LenSq > 1e-10f)
		{
			N *= FMath::InvSqrt(LenSq);
		}
		else
		{
			N = FVector3f(0.0f, 0.0f, 1.0f);
		}

		const float SumAbs = FMath::Abs(N.X) + FMath::Abs(N.Y) + FMath::Abs(N.Z);
		const float InvSum = (SumAbs > 1e-8f) ? (1.0f / SumAbs) : 1.0f;
		float OctX = N.X * InvSum;
		float OctY = N.Y * InvSum;
		if (N.Z < 0.0f)
		{
			const float NewX = (1.0f - FMath::Abs(OctY)) * (OctX >= 0.0f ? 1.0f : -1.0f);
			const float NewY = (1.0f - FMath::Abs(OctX)) * (OctY >= 0.0f ? 1.0f : -1.0f);
			OctX = NewX;
			OctY = NewY;
		}

		const uint32 QuantX = static_cast<uint32>(FMath::Clamp(FMath::RoundToInt((OctX * 0.5f + 0.5f) * 255.0f), 0, 255));
		const uint32 QuantY = static_cast<uint32>(FMath::Clamp(FMath::RoundToInt((OctY * 0.5f + 0.5f) * 255.0f), 0, 255));
		return static_cast<uint16>((QuantY << 8u) | QuantX);
	}

	static uint32 PackInstanceMaterialFlags(const FPrimitiveSceneProxy* Proxy, uint32 MeshSeed)
	{
		uint32 Flags = 0u;
		if (Proxy->CastsDynamicShadow() || Proxy->CastsStaticShadow())
		{
			Flags |= InstanceFlagCastShadow;
		}
		if (Proxy->CastsShadowAsTwoSided())
		{
			Flags |= InstanceFlagTwoSided;
		}

		// Subtle neutral fallback albedo (around 0.55..0.68 sRGB) when Lumen Surface Cache is unavailable
		const uint32 Hash = HashCombine(MeshSeed, static_cast<uint32>(Proxy->GetTypeHash()));
		const uint32 R = 148u + ((Hash >> 0u) & 0x1Fu);
		const uint32 G = 148u + ((Hash >> 5u) & 0x1Fu);
		const uint32 B = 148u + ((Hash >> 10u) & 0x1Fu);
		return Flags | (R << 8u) | (G << 16u) | (B << 24u);
	}

	struct FAABB3f
	{
		FVector3f Min;
		FVector3f Max;

		FAABB3f()
			: Min(FLT_MAX, FLT_MAX, FLT_MAX)
			, Max(-FLT_MAX, -FLT_MAX, -FLT_MAX)
		{
		}

		void Grow(const FVector3f& Point)
		{
			Min = FVector3f::Min(Min, Point);
			Max = FVector3f::Max(Max, Point);
		}

		void Grow(const FAABB3f& Other)
		{
			Min = FVector3f::Min(Min, Other.Min);
			Max = FVector3f::Max(Max, Other.Max);
		}

		float SurfaceArea() const
		{
			const FVector3f Extent = Max - Min;
			if (Extent.X < 0.0f || Extent.Y < 0.0f || Extent.Z < 0.0f)
			{
				return 0.0f;
			}
			return 2.0f * (Extent.X * Extent.Y + Extent.Y * Extent.Z + Extent.Z * Extent.X);
		}
	};

	struct FBuildTriInfo
	{
		FAABB3f Bounds;
		FVector3f Centroid;
		uint32 SourceTriIndex;
	};

	static constexpr int32 SAHBinCount = 12;
	static constexpr int32 MaxLeafTriangles = 4;

	struct FSAHBin
	{
		FAABB3f Bounds;
		int32 Count = 0;
	};

	static void BuildSAHBVH2Recursive(
		TArray<FBuildTriInfo>& TriInfos,
		int32 FirstIdx,
		int32 Count,
		uint32 NodeIndex,
		int32 Depth,
		TArray<FSWRTBLASNode>& OutNodes,
		TArray<uint32>& OutOrderedTriIndices)
	{
		FAABB3f NodeBounds;
		FAABB3f CentroidBounds;
		for (int32 It = FirstIdx; It < FirstIdx + Count; ++It)
		{
			NodeBounds.Grow(TriInfos[It].Bounds);
			CentroidBounds.Grow(TriInfos[It].Centroid);
		}

		OutNodes[NodeIndex].BoundsMin = NodeBounds.Min;
		OutNodes[NodeIndex].BoundsMax = NodeBounds.Max;

		// Leaf termination condition (also cap depth to <= 22 so 24-entry GPU stack never overflows)
		if (Count <= MaxLeafTriangles || Depth >= 22)
		{
			const uint32 FirstOutTri = static_cast<uint32>(OutOrderedTriIndices.Num());
			for (int32 It = FirstIdx; It < FirstIdx + Count; ++It)
			{
				OutOrderedTriIndices.Add(TriInfos[It].SourceTriIndex);
			}
			OutNodes[NodeIndex].LeftOrFirstTri = FirstOutTri;
			OutNodes[NodeIndex].TriCountOrRight = LeafFlagBit | static_cast<uint32>(Count);
			return;
		}

		const FVector3f CentroidExtent = CentroidBounds.Max - CentroidBounds.Min;
		const float ParentArea = FMath::Max(NodeBounds.SurfaceArea(), 1e-10f);
		const float LeafCost = static_cast<float>(Count);

		float BestCost = FLT_MAX;
		int32 BestAxis = -1;
		int32 BestSplitBin = -1;

		for (int32 Axis = 0; Axis < 3; ++Axis)
		{
			const float AxisExtent = CentroidExtent[Axis];
			if (AxisExtent <= 1e-6f)
			{
				continue;
			}

			FSAHBin Bins[SAHBinCount];
			const float BinScale = static_cast<float>(SAHBinCount) / AxisExtent;
			const float AxisMin = CentroidBounds.Min[Axis];

			for (int32 It = FirstIdx; It < FirstIdx + Count; ++It)
			{
				int32 BinIdx = FMath::Clamp(static_cast<int32>((TriInfos[It].Centroid[Axis] - AxisMin) * BinScale), 0, SAHBinCount - 1);
				Bins[BinIdx].Bounds.Grow(TriInfos[It].Bounds);
				Bins[BinIdx].Count++;
			}

			float LeftArea[SAHBinCount - 1];
			int32 LeftCount[SAHBinCount - 1];
			FAABB3f RunningLeftBounds;
			int32 RunningLeftCount = 0;
			for (int32 Bin = 0; Bin < SAHBinCount - 1; ++Bin)
			{
				if (Bins[Bin].Count > 0)
				{
					RunningLeftBounds.Grow(Bins[Bin].Bounds);
					RunningLeftCount += Bins[Bin].Count;
				}
				LeftArea[Bin] = RunningLeftBounds.SurfaceArea();
				LeftCount[Bin] = RunningLeftCount;
			}

			FAABB3f RunningRightBounds;
			int32 RunningRightCount = 0;
			for (int32 Bin = SAHBinCount - 2; Bin >= 0; --Bin)
			{
				if (Bins[Bin + 1].Count > 0)
				{
					RunningRightBounds.Grow(Bins[Bin + 1].Bounds);
					RunningRightCount += Bins[Bin + 1].Count;
				}
				if (LeftCount[Bin] > 0 && RunningRightCount > 0)
				{
					const float RightArea = RunningRightBounds.SurfaceArea();
					const float SplitCost = 1.0f + (LeftArea[Bin] * static_cast<float>(LeftCount[Bin]) + RightArea * static_cast<float>(RunningRightCount)) / ParentArea;
					if (SplitCost < BestCost)
					{
						BestCost = SplitCost;
						BestAxis = Axis;
						BestSplitBin = Bin + 1;
					}
				}
			}
		}

		int32 MidIdx = FirstIdx + Count / 2;
		if (BestAxis >= 0 && (BestCost < LeafCost || Count > MaxLeafTriangles * 2))
		{
			const float AxisMin = CentroidBounds.Min[BestAxis];
			const float BinScale = static_cast<float>(SAHBinCount) / CentroidExtent[BestAxis];
			int32 LeftIt = FirstIdx;
			int32 RightIt = FirstIdx + Count - 1;
			while (LeftIt <= RightIt)
			{
				const int32 BinIdx = FMath::Clamp(static_cast<int32>((TriInfos[LeftIt].Centroid[BestAxis] - AxisMin) * BinScale), 0, SAHBinCount - 1);
				if (BinIdx < BestSplitBin)
				{
					++LeftIt;
				}
				else
				{
					Swap(TriInfos[LeftIt], TriInfos[RightIt]);
					--RightIt;
				}
			}
			MidIdx = LeftIt;
		}
		else if (BestAxis < 0 && Count <= MaxLeafTriangles * 2)
		{
			const uint32 FirstOutTri = static_cast<uint32>(OutOrderedTriIndices.Num());
			for (int32 It = FirstIdx; It < FirstIdx + Count; ++It)
			{
				OutOrderedTriIndices.Add(TriInfos[It].SourceTriIndex);
			}
			OutNodes[NodeIndex].LeftOrFirstTri = FirstOutTri;
			OutNodes[NodeIndex].TriCountOrRight = LeafFlagBit | static_cast<uint32>(Count);
			return;
		}

		// Guard against degenerate partitions
		if (MidIdx <= FirstIdx || MidIdx >= FirstIdx + Count)
		{
			MidIdx = FirstIdx + Count / 2;
		}

		const uint32 LeftNodeIdx = static_cast<uint32>(OutNodes.AddDefaulted());
		const uint32 RightNodeIdx = static_cast<uint32>(OutNodes.AddDefaulted());

		OutNodes[NodeIndex].LeftOrFirstTri = LeftNodeIdx;
		OutNodes[NodeIndex].TriCountOrRight = RightNodeIdx;

		BuildSAHBVH2Recursive(TriInfos, FirstIdx, MidIdx - FirstIdx, LeftNodeIdx, Depth + 1, OutNodes, OutOrderedTriIndices);
		BuildSAHBVH2Recursive(TriInfos, MidIdx, FirstIdx + Count - MidIdx, RightNodeIdx, Depth + 1, OutNodes, OutOrderedTriIndices);
	}

	static void BuildBoxProxyBLAS(
		const FBox3f& LocalBox,
		TArray<FSWRTBLASNode>& OutNodes,
		TArray<FSWRTTriangle>& OutTriangles)
	{
		OutNodes.Reset();
		OutTriangles.Reset();

		const FVector3f Min = LocalBox.Min;
		const FVector3f Max = LocalBox.Max;

		const FVector3f Corners[8] = {
			FVector3f(Min.X, Min.Y, Min.Z),
			FVector3f(Max.X, Min.Y, Min.Z),
			FVector3f(Max.X, Max.Y, Min.Z),
			FVector3f(Min.X, Max.Y, Min.Z),
			FVector3f(Min.X, Min.Y, Max.Z),
			FVector3f(Max.X, Min.Y, Max.Z),
			FVector3f(Max.X, Max.Y, Max.Z),
			FVector3f(Min.X, Max.Y, Max.Z)
		};

		static const uint32 BoxIndices[36] = {
			0, 2, 1,  0, 3, 2, // -Z
			4, 5, 6,  4, 6, 7, // +Z
			0, 1, 5,  0, 5, 4, // -Y
			2, 3, 7,  2, 7, 6, // +Y
			0, 4, 7,  0, 7, 3, // -X
			1, 2, 6,  1, 6, 5  // +X
		};

		OutTriangles.Reserve(12);
		for (int32 TriIdx = 0; TriIdx < 12; ++TriIdx)
		{
			const FVector3f P0 = Corners[BoxIndices[TriIdx * 3 + 0]];
			const FVector3f P1 = Corners[BoxIndices[TriIdx * 3 + 1]];
			const FVector3f P2 = Corners[BoxIndices[TriIdx * 3 + 2]];
			const FVector3f E1 = P1 - P0;
			const FVector3f E2 = P2 - P0;
			const FVector3f FaceN = FVector3f::CrossProduct(E1, E2).GetSafeNormal();
			const uint16 OctN = PackOctNormal16(FaceN);

			FSWRTTriangle Tri;
			Tri.P0 = P0;
			Tri.PackedNormal01 = static_cast<uint32>(OctN) | (static_cast<uint32>(OctN) << 16u);
			Tri.E1 = E1;
			Tri.PackedNormal2Mat = static_cast<uint32>(OctN);
			Tri.E2 = E2;
			Tri.PackedColorAndFlags = 0x00CCCCCCu;
			OutTriangles.Add(Tri);
		}

		FSWRTBLASNode Root;
		Root.BoundsMin = Min;
		Root.LeftOrFirstTri = 0u;
		Root.BoundsMax = Max;
		Root.TriCountOrRight = LeafFlagBit | 12u;
		OutNodes.Add(Root);
	}

	static bool BuildBLASFromLODResources(
		const FStaticMeshLODResources& LODResources,
		TArray<FSWRTBLASNode>& OutNodes,
		TArray<FSWRTTriangle>& OutTriangles)
	{
		const FPositionVertexBuffer& PosVB = LODResources.VertexBuffers.PositionVertexBuffer;
		const FStaticMeshVertexBuffer& SMVB = LODResources.VertexBuffers.StaticMeshVertexBuffer;
		const FRawStaticIndexBuffer& IndexBuf = LODResources.IndexBuffer;

		const uint32 NumVerts = PosVB.GetNumVertices();
		const int32 NumIndices = IndexBuf.GetNumIndices();
		if (NumVerts == 0u || PosVB.GetVertexData() == nullptr || NumIndices < 3 || IndexBuf.GetIndexDataSize() <= 0)
		{
			return false;
		}

		const FIndexArrayView IndexView = IndexBuf.GetArrayView();
		if (IndexView.Num() < 3)
		{
			return false;
		}

		const bool bHasTangents = (SMVB.GetNumVertices() >= NumVerts) && (SMVB.GetTangentData() != nullptr);
		const uint32 RawTriCount = static_cast<uint32>(IndexView.Num() / 3);

		TArray<FSWRTTriangle> RawTriangles;
		TArray<FBuildTriInfo> TriInfos;
		RawTriangles.Reserve(RawTriCount);
		TriInfos.Reserve(RawTriCount);

		// Build material slot lookup from sections if available
		const int32 NumSections = LODResources.Sections.Num();
		if (NumSections > 0)
		{
			for (int32 SecIdx = 0; SecIdx < NumSections; ++SecIdx)
			{
				const FStaticMeshSection& Section = LODResources.Sections[SecIdx];
				const uint32 MatSlot = static_cast<uint32>(Section.MaterialIndex) & 0xFFFFu;
				const uint32 SecFirstIdx = Section.FirstIndex;
				const uint32 SecTriCount = Section.NumTriangles;

				for (uint32 LocalTri = 0u; LocalTri < SecTriCount; ++LocalTri)
				{
					const uint32 BaseIdx = SecFirstIdx + LocalTri * 3u;
					if (BaseIdx + 2u >= static_cast<uint32>(IndexView.Num()))
					{
						break;
					}

					const uint32 I0 = IndexView[BaseIdx + 0u];
					const uint32 I1 = IndexView[BaseIdx + 1u];
					const uint32 I2 = IndexView[BaseIdx + 2u];
					if (I0 >= NumVerts || I1 >= NumVerts || I2 >= NumVerts)
					{
						continue;
					}

					const FVector3f P0 = PosVB.VertexPosition(I0);
					const FVector3f P1 = PosVB.VertexPosition(I1);
					const FVector3f P2 = PosVB.VertexPosition(I2);
					const FVector3f E1 = P1 - P0;
					const FVector3f E2 = P2 - P0;
					const FVector3f CrossN = FVector3f::CrossProduct(E1, E2);
					if (CrossN.SizeSquared() <= 1e-12f)
					{
						continue;
					}

					const FVector3f FaceN = CrossN.GetSafeNormal();
					const FVector4f T0 = bHasTangents ? SMVB.VertexTangentZ(I0) : FVector4f(FaceN.X, FaceN.Y, FaceN.Z, 1.0f);
					const FVector4f T1 = bHasTangents ? SMVB.VertexTangentZ(I1) : FVector4f(FaceN.X, FaceN.Y, FaceN.Z, 1.0f);
					const FVector4f T2 = bHasTangents ? SMVB.VertexTangentZ(I2) : FVector4f(FaceN.X, FaceN.Y, FaceN.Z, 1.0f);
					const FVector3f N0(T0.X, T0.Y, T0.Z);
					const FVector3f N1(T1.X, T1.Y, T1.Z);
					const FVector3f N2(T2.X, T2.Y, T2.Z);

					const uint16 OctN0 = PackOctNormal16(N0);
					const uint16 OctN1 = PackOctNormal16(N1);
					const uint16 OctN2 = PackOctNormal16(N2);

					FSWRTTriangle Tri;
					Tri.P0 = P0;
					Tri.PackedNormal01 = static_cast<uint32>(OctN0) | (static_cast<uint32>(OctN1) << 16u);
					Tri.E1 = E1;
					Tri.PackedNormal2Mat = static_cast<uint32>(OctN2) | (MatSlot << 16u);
					Tri.E2 = E2;
					Tri.PackedColorAndFlags = 0x00CCCCCCu;

					FBuildTriInfo Info;
					Info.Bounds.Grow(P0);
					Info.Bounds.Grow(P1);
					Info.Bounds.Grow(P2);
					Info.Centroid = (P0 + P1 + P2) * (1.0f / 3.0f);
					Info.SourceTriIndex = static_cast<uint32>(RawTriangles.Num());

					RawTriangles.Add(Tri);
					TriInfos.Add(Info);
				}
			}
		}
		else
		{
			for (uint32 TriIdx = 0u; TriIdx < RawTriCount; ++TriIdx)
			{
				const uint32 I0 = IndexView[TriIdx * 3u + 0u];
				const uint32 I1 = IndexView[TriIdx * 3u + 1u];
				const uint32 I2 = IndexView[TriIdx * 3u + 2u];
				if (I0 >= NumVerts || I1 >= NumVerts || I2 >= NumVerts)
				{
					continue;
				}

				const FVector3f P0 = PosVB.VertexPosition(I0);
				const FVector3f P1 = PosVB.VertexPosition(I1);
				const FVector3f P2 = PosVB.VertexPosition(I2);
				const FVector3f E1 = P1 - P0;
				const FVector3f E2 = P2 - P0;
				const FVector3f CrossN = FVector3f::CrossProduct(E1, E2);
				if (CrossN.SizeSquared() <= 1e-12f)
				{
					continue;
				}

				const FVector3f FaceN = CrossN.GetSafeNormal();
				const FVector4f T0 = bHasTangents ? SMVB.VertexTangentZ(I0) : FVector4f(FaceN.X, FaceN.Y, FaceN.Z, 1.0f);
				const FVector4f T1 = bHasTangents ? SMVB.VertexTangentZ(I1) : FVector4f(FaceN.X, FaceN.Y, FaceN.Z, 1.0f);
				const FVector4f T2 = bHasTangents ? SMVB.VertexTangentZ(I2) : FVector4f(FaceN.X, FaceN.Y, FaceN.Z, 1.0f);
				const FVector3f N0(T0.X, T0.Y, T0.Z);
				const FVector3f N1(T1.X, T1.Y, T1.Z);
				const FVector3f N2(T2.X, T2.Y, T2.Z);

				const uint16 OctN0 = PackOctNormal16(N0);
				const uint16 OctN1 = PackOctNormal16(N1);
				const uint16 OctN2 = PackOctNormal16(N2);

				FSWRTTriangle Tri;
				Tri.P0 = P0;
				Tri.PackedNormal01 = static_cast<uint32>(OctN0) | (static_cast<uint32>(OctN1) << 16u);
				Tri.E1 = E1;
				Tri.PackedNormal2Mat = static_cast<uint32>(OctN2);
				Tri.E2 = E2;
				Tri.PackedColorAndFlags = 0x00CCCCCCu;

				FBuildTriInfo Info;
				Info.Bounds.Grow(P0);
				Info.Bounds.Grow(P1);
				Info.Bounds.Grow(P2);
				Info.Centroid = (P0 + P1 + P2) * (1.0f / 3.0f);
				Info.SourceTriIndex = static_cast<uint32>(RawTriangles.Num());

				RawTriangles.Add(Tri);
				TriInfos.Add(Info);
			}
		}

		if (RawTriangles.IsEmpty())
		{
			return false;
		}

		OutNodes.Reset();
		OutNodes.Reserve(RawTriangles.Num() * 2);
		OutNodes.AddDefaulted(); // Root node at index 0

		TArray<uint32> OrderedTriIndices;
		OrderedTriIndices.Reserve(RawTriangles.Num());

		BuildSAHBVH2Recursive(TriInfos, 0, TriInfos.Num(), 0u, 0, OutNodes, OrderedTriIndices);

		OutTriangles.Reset();
		OutTriangles.SetNumUninitialized(OrderedTriIndices.Num());
		for (int32 OutIdx = 0; OutIdx < OrderedTriIndices.Num(); ++OutIdx)
		{
			OutTriangles[OutIdx] = RawTriangles[OrderedTriIndices[OutIdx]];
		}

		return true;
	}

	static void BuildCPUSAH_TLASRecursive(
		TArray<FBuildTriInfo>& InstInfos,
		int32 FirstIdx,
		int32 Count,
		uint32 NodeIndex,
		int32 Depth,
		TArray<FSWRTTLASNode>& OutNodes)
	{
		FAABB3f NodeBounds;
		FAABB3f CentroidBounds;
		for (int32 It = FirstIdx; It < FirstIdx + Count; ++It)
		{
			NodeBounds.Grow(InstInfos[It].Bounds);
			CentroidBounds.Grow(InstInfos[It].Centroid);
		}

		OutNodes[NodeIndex].BoundsMin = NodeBounds.Min;
		OutNodes[NodeIndex].BoundsMax = NodeBounds.Max;

		if (Count <= 1 || Depth >= 22)
		{
			OutNodes[NodeIndex].LeftOrInstanceIndex = InstInfos[FirstIdx].SourceTriIndex;
			OutNodes[NodeIndex].RightOrLeafFlag = LeafFlagBit | 1u;
			return;
		}

		const FVector3f Extent = CentroidBounds.Max - CentroidBounds.Min;
		int32 SplitAxis = 0;
		if (Extent.Y > Extent.X && Extent.Y >= Extent.Z)
		{
			SplitAxis = 1;
		}
		else if (Extent.Z > Extent.X && Extent.Z > Extent.Y)
		{
			SplitAxis = 2;
		}

		const float SplitPos = 0.5f * (CentroidBounds.Min[SplitAxis] + CentroidBounds.Max[SplitAxis]);
		int32 LeftIt = FirstIdx;
		int32 RightIt = FirstIdx + Count - 1;
		while (LeftIt <= RightIt)
		{
			if (InstInfos[LeftIt].Centroid[SplitAxis] < SplitPos)
			{
				++LeftIt;
			}
			else
			{
				Swap(InstInfos[LeftIt], InstInfos[RightIt]);
				--RightIt;
			}
		}

		int32 MidIdx = LeftIt;
		if (MidIdx <= FirstIdx || MidIdx >= FirstIdx + Count)
		{
			MidIdx = FirstIdx + Count / 2;
		}

		const uint32 LeftNodeIdx = static_cast<uint32>(OutNodes.AddDefaulted());
		const uint32 RightNodeIdx = static_cast<uint32>(OutNodes.AddDefaulted());
		OutNodes[NodeIndex].LeftOrInstanceIndex = LeftNodeIdx;
		OutNodes[NodeIndex].RightOrLeafFlag = RightNodeIdx;

		BuildCPUSAH_TLASRecursive(InstInfos, FirstIdx, MidIdx - FirstIdx, LeftNodeIdx, Depth + 1, OutNodes);
		BuildCPUSAH_TLASRecursive(InstInfos, MidIdx, FirstIdx + Count - MidIdx, RightNodeIdx, Depth + 1, OutNodes);
	}

	struct FBLASAllocation
	{
		uint32 NodeOffset = 0u;
		uint32 NodeCount = 0u;
		uint32 TriOffset = 0u;
		uint32 TriCount = 0u;
		FBox3f LocalBounds = FBox3f(ForceInit);
		bool bValid = false;
	};

	struct FCachedFrameBuild
	{
		const FRDGBuilder* GraphBuilderPtr = nullptr;
		FVector PreViewTranslation = FVector::ZeroVector;
		FRDGBufferRef BLASNodes = nullptr;
		FRDGBufferRef BLASTriangles = nullptr;
		FRDGBufferRef TLASNodes = nullptr;
		FRDGBufferRef TLASInstances = nullptr;
		uint32 TLASInstanceCount = 0u;
		uint32 TLASNodeCount = 0u;
		uint32 BLASNodeCount = 0u;
		uint32 BLASTriangleCount = 0u;
	};

	class FSoftwareRTSceneState
	{
	public:
		TMap<uint64, FBLASAllocation> BLASCache;
		TArray<FSWRTBLASNode> PendingNodesToUpload;
		TArray<FSWRTTriangle> PendingTrisToUpload;

		TRefCountPtr<FRDGPooledBuffer> BLASNodesPool;
		TRefCountPtr<FRDGPooledBuffer> BLASTrianglesPool;

		uint32 PoolNodeCapacity = 0u;
		uint32 PoolTriCapacity = 0u;
		uint32 AllocatedNodeCount = 0u;
		uint32 AllocatedTriCount = 0u;
		uint32 UploadedNodeCount = 0u;
		uint32 UploadedTriCount = 0u;
		int32 ConfiguredPoolSizeMB = 0;
		int32 LastResetCounter = 0;

		FCachedFrameBuild LastFrameBuild;

		void ResetPool()
		{
			BLASCache.Reset();
			PendingNodesToUpload.Reset();
			PendingTrisToUpload.Reset();
			BLASNodesPool.SafeRelease();
			BLASTrianglesPool.SafeRelease();
			PoolNodeCapacity = 0u;
			PoolTriCapacity = 0u;
			AllocatedNodeCount = 0u;
			AllocatedTriCount = 0u;
			UploadedNodeCount = 0u;
			UploadedTriCount = 0u;
			ConfiguredPoolSizeMB = 0;
			LastFrameBuild = FCachedFrameBuild();
		}

		void EnsurePoolCapacity(FRDGBuilder& GraphBuilder, FRDGBufferRef& OutBLASNodesRDG, FRDGBufferRef& OutBLASTrisRDG)
		{
			const int32 DesiredMB = FMath::Clamp(CVarWebGPUSoftwareRTBLASPoolSizeMB.GetValueOnRenderThread(), 8, 1024);
			const int32 ResetCounter = CVarWebGPUSoftwareRTReset.GetValueOnRenderThread();
			if (ResetCounter != LastResetCounter)
			{
				LastResetCounter = ResetCounter;
				ResetPool();
			}

			if (!BLASNodesPool.IsValid() || !BLASTrianglesPool.IsValid() || ConfiguredPoolSizeMB != DesiredMB)
			{
				ResetPool();
				ConfiguredPoolSizeMB = DesiredMB;

				const uint64 TotalBytes = static_cast<uint64>(DesiredMB) * 1024ull * 1024ull;
				// 40% nodes (32 B/node), 60% triangles (48 B/tri) -> equal count of nodes and triangles!
				const uint64 NodeBytes = (TotalBytes * 40ull) / 100ull;
				const uint64 TriBytes = TotalBytes - NodeBytes;

				PoolNodeCapacity = static_cast<uint32>(FMath::Max<uint64>(1024ull, NodeBytes / sizeof(FSWRTBLASNode)));
				PoolTriCapacity = static_cast<uint32>(FMath::Max<uint64>(1024ull, TriBytes / sizeof(FSWRTTriangle)));

				OutBLASNodesRDG = GraphBuilder.CreateBuffer(
					FRDGBufferDesc::CreateByteAddressDesc(static_cast<uint32>(static_cast<uint64>(PoolNodeCapacity) * sizeof(FSWRTBLASNode))),
					TEXT("SoftwareRT.BLASNodesPool"));
				OutBLASTrisRDG = GraphBuilder.CreateBuffer(
					FRDGBufferDesc::CreateByteAddressDesc(static_cast<uint32>(static_cast<uint64>(PoolTriCapacity) * sizeof(FSWRTTriangle))),
					TEXT("SoftwareRT.BLASTrianglesPool"));

				// Clear first element so validation sees initialized buffers before first upload
				AddClearUAVPass(GraphBuilder, GraphBuilder.CreateUAV(OutBLASNodesRDG), 0u);
				AddClearUAVPass(GraphBuilder, GraphBuilder.CreateUAV(OutBLASTrisRDG), 0u);

				GraphBuilder.QueueBufferExtraction(OutBLASNodesRDG, &BLASNodesPool);
				GraphBuilder.QueueBufferExtraction(OutBLASTrisRDG, &BLASTrianglesPool);
			}
			else
			{
				OutBLASNodesRDG = GraphBuilder.RegisterExternalBuffer(BLASNodesPool, TEXT("SoftwareRT.BLASNodesPool"));
				OutBLASTrisRDG = GraphBuilder.RegisterExternalBuffer(BLASTrianglesPool, TEXT("SoftwareRT.BLASTrianglesPool"));
			}
		}

		const FBLASAllocation* FindOrBuildBLAS(
			const FStaticMeshRenderData* RenderData,
			int32 MinLOD,
			const FBox3f& FallbackLocalBounds,
			int32& InOutBuildsRemaining)
		{
			const uint64 Key = reinterpret_cast<uint64>(RenderData);
			if (const FBLASAllocation* Existing = BLASCache.Find(Key))
			{
				return Existing->bValid ? Existing : nullptr;
			}

			if (InOutBuildsRemaining <= 0)
			{
				return nullptr;
			}

			--InOutBuildsRemaining;

			const int32 MaxTrisPerMesh = FMath::Max(CVarWebGPUSoftwareRTMaxTrianglesPerMesh.GetValueOnRenderThread(), 64);

			TArray<FSWRTBLASNode> LocalNodes;
			TArray<FSWRTTriangle> LocalTris;
			FBox3f LocalBounds = FallbackLocalBounds;
			bool bBuiltFromGeometry = false;

			if (RenderData != nullptr && RenderData->LODResources.Num() > 0)
			{
				LocalBounds = FBox3f(RenderData->Bounds.GetBox());
				const int32 NumLODs = RenderData->LODResources.Num();
				const int32 StartLOD = FMath::Clamp(MinLOD, 0, NumLODs - 1);

				// Choose the finest resident LOD within triangle budget, or the coarsest resident LOD available
				int32 SelectedLOD = INDEX_NONE;
				for (int32 LODIdx = StartLOD; LODIdx < NumLODs; ++LODIdx)
				{
					const FStaticMeshLODResources& LODRes = RenderData->LODResources[LODIdx];
					if (LODRes.VertexBuffers.PositionVertexBuffer.GetNumVertices() > 0u
						&& LODRes.VertexBuffers.PositionVertexBuffer.GetVertexData() != nullptr
						&& LODRes.IndexBuffer.GetIndexDataSize() > 0
						&& LODRes.IndexBuffer.GetNumIndices() >= 3)
					{
						SelectedLOD = LODIdx;
						const int32 TriCount = LODRes.IndexBuffer.GetNumIndices() / 3;
						if (TriCount <= MaxTrisPerMesh)
						{
							break;
						}
					}
				}

				if (SelectedLOD != INDEX_NONE)
				{
					bBuiltFromGeometry = BuildBLASFromLODResources(RenderData->LODResources[SelectedLOD], LocalNodes, LocalTris);
				}
			}

			if (!bBuiltFromGeometry)
			{
				// Safe fallback when CPU vertex/index buffers were stripped in cooked builds
				if (!LocalBounds.IsValid || LocalBounds.GetSize().IsNearlyZero())
				{
					FBLASAllocation InvalidAlloc;
					InvalidAlloc.bValid = false;
					BLASCache.Add(Key, InvalidAlloc);
					return nullptr;
				}
				BuildBoxProxyBLAS(LocalBounds, LocalNodes, LocalTris);
			}

			const uint32 NeededNodes = static_cast<uint32>(LocalNodes.Num());
			const uint32 NeededTris = static_cast<uint32>(LocalTris.Num());

			if (NeededNodes == 0u || NeededTris == 0u
				|| (AllocatedNodeCount + NeededNodes) > PoolNodeCapacity
				|| (AllocatedTriCount + NeededTris) > PoolTriCapacity)
			{
				FBLASAllocation InvalidAlloc;
				InvalidAlloc.bValid = false;
				BLASCache.Add(Key, InvalidAlloc);
				return nullptr;
			}

			FBLASAllocation Alloc;
			Alloc.NodeOffset = AllocatedNodeCount;
			Alloc.NodeCount = NeededNodes;
			Alloc.TriOffset = AllocatedTriCount;
			Alloc.TriCount = NeededTris;
			Alloc.LocalBounds = LocalBounds;
			Alloc.bValid = true;

			AllocatedNodeCount += NeededNodes;
			AllocatedTriCount += NeededTris;

			PendingNodesToUpload.Append(LocalNodes);
			PendingTrisToUpload.Append(LocalTris);

			FBLASAllocation& Added = BLASCache.Add(Key, Alloc);
			return &Added;
		}
	};

	class FSoftwareRTSceneManager : public FRenderResource
	{
	public:
		TMap<const FScene*, TUniquePtr<FSoftwareRTSceneState>> Scenes;

		virtual void ReleaseRHI() override
		{
			Scenes.Reset();
		}

		FSoftwareRTSceneState& GetOrAddScene(const FScene* Scene)
		{
			if (!IsInitialized())
			{
				InitResource(FRHICommandListImmediate::Get());
			}
			TUniquePtr<FSoftwareRTSceneState>& Entry = Scenes.FindOrAdd(Scene);
			if (!Entry.IsValid())
			{
				Entry = MakeUnique<FSoftwareRTSceneState>();
			}
			return *Entry;
		}
	};

	static TGlobalResource<FSoftwareRTSceneManager> GSoftwareRTSceneManager;

	static uint32 ResolveLumenMeshCardsId(const FLumenSceneData* LumenSceneData, const FPrimitiveSceneInfo* PrimInfo)
	{
		if (LumenSceneData == nullptr || PrimInfo == nullptr || PrimInfo->LumenPrimitiveGroupIndices.IsEmpty())
		{
			return InvalidLumenCardId;
		}

		const int32 GroupIdx = PrimInfo->LumenPrimitiveGroupIndices[0];
		if (GroupIdx < 0 || !LumenSceneData->PrimitiveGroups.IsAllocated(GroupIdx))
		{
			return InvalidLumenCardId;
		}

		const FLumenPrimitiveGroup& Group = LumenSceneData->PrimitiveGroups[GroupIdx];
		if (Group.HasValidMeshCards() && Group.MeshCardsIndex >= 0)
		{
			return static_cast<uint32>(Group.MeshCardsIndex);
		}
		return InvalidLumenCardId;
	}

	static void AppendInstance(
		const FMatrix& LocalToWorld,
		const FVector& PreViewTranslation,
		const FBLASAllocation& BLASAlloc,
		uint32 LumenCardId,
		uint32 MaterialFlags,
		TArray<FSWRTInstance>& OutInstances,
		TArray<FVector4f>& OutBoundsMinMax,
		FAABB3f& InOutSceneBounds)
	{
		// Compute TranslatedWorld transform in double precision to preserve LWC accuracy
		FMatrix LocalToTranslatedWorld = LocalToWorld;
		LocalToTranslatedWorld.SetOrigin(LocalToWorld.GetOrigin() + PreViewTranslation);

		const double Det = LocalToTranslatedWorld.Determinant();
		if (FMath::Abs(Det) < 1e-12)
		{
			return;
		}

		const FMatrix TranslatedWorldToLocal = LocalToTranslatedWorld.Inverse();
		// UE FMatrix is row-vector (p * M), so column c gives row c of column-vector M^T:
		// local.x = dot(col0.xyz, world) + M[3][0]
		FSWRTInstance Inst;
		Inst.WorldToLocalRow0 = FVector4f(
			static_cast<float>(TranslatedWorldToLocal.M[0][0]),
			static_cast<float>(TranslatedWorldToLocal.M[1][0]),
			static_cast<float>(TranslatedWorldToLocal.M[2][0]),
			static_cast<float>(TranslatedWorldToLocal.M[3][0]));
		Inst.WorldToLocalRow1 = FVector4f(
			static_cast<float>(TranslatedWorldToLocal.M[0][1]),
			static_cast<float>(TranslatedWorldToLocal.M[1][1]),
			static_cast<float>(TranslatedWorldToLocal.M[2][1]),
			static_cast<float>(TranslatedWorldToLocal.M[3][1]));
		Inst.WorldToLocalRow2 = FVector4f(
			static_cast<float>(TranslatedWorldToLocal.M[0][2]),
			static_cast<float>(TranslatedWorldToLocal.M[1][2]),
			static_cast<float>(TranslatedWorldToLocal.M[2][2]),
			static_cast<float>(TranslatedWorldToLocal.M[3][2]));
		Inst.BLASNodeOffset = BLASAlloc.NodeOffset;
		Inst.BLASTriOffset = BLASAlloc.TriOffset;
		Inst.LumenCardId = LumenCardId;
		Inst.MaterialFlags = MaterialFlags;

		// Transform local AABB corners into Translated World Space for tight TLAS leaf bounds
		const FBox LocalBoxDouble(FVector(BLASAlloc.LocalBounds.Min), FVector(BLASAlloc.LocalBounds.Max));
		const FBox WorldBoxDouble = LocalBoxDouble.TransformBy(LocalToTranslatedWorld);
		const FVector3f WMin(WorldBoxDouble.Min);
		const FVector3f WMax(WorldBoxDouble.Max);

		OutInstances.Add(Inst);
		OutBoundsMinMax.Add(FVector4f(WMin.X, WMin.Y, WMin.Z, 0.0f));
		OutBoundsMinMax.Add(FVector4f(WMax.X, WMax.Y, WMax.Z, 0.0f));

		InOutSceneBounds.Grow(WMin);
		InOutSceneBounds.Grow(WMax);
	}
}

namespace SoftwareRT
{
	bool IsEnabled()
	{
		return CVarWebGPUSoftwareRT.GetValueOnRenderThread() != 0;
	}

	bool ShouldCompileShaders(EShaderPlatform Platform)
	{
		return IsFeatureLevelSupported(Platform, ERHIFeatureLevel::SM5);
	}

	void FillEmptyParameters(FRDGBuilder& GraphBuilder, FSceneParameters& OutParameters)
	{
		FRDGBufferRef DummyBLASNodes = GSystemTextures.GetDefaultByteAddressBuffer(GraphBuilder, sizeof(FSWRTBLASNode));
		FRDGBufferRef DummyBLASTris = GSystemTextures.GetDefaultByteAddressBuffer(GraphBuilder, sizeof(FSWRTTriangle));
		FRDGBufferRef DummyTLASNodes = GSystemTextures.GetDefaultStructuredBuffer(GraphBuilder, sizeof(FSWRTTLASNode));
		FRDGBufferRef DummyTLASInsts = GSystemTextures.GetDefaultStructuredBuffer(GraphBuilder, sizeof(FSWRTInstance));

		OutParameters.SWRT_BLASNodes = GraphBuilder.CreateSRV(DummyBLASNodes);
		OutParameters.SWRT_BLASTriangles = GraphBuilder.CreateSRV(DummyBLASTris);
		OutParameters.SWRT_TLASNodes = GraphBuilder.CreateSRV(DummyTLASNodes);
		OutParameters.SWRT_TLASInstances = GraphBuilder.CreateSRV(DummyTLASInsts);
		OutParameters.SWRT_TLASInstanceCount = 0u;
		OutParameters.SWRT_TLASNodeCount = 0u;
		OutParameters.SWRT_BLASNodeCount = 0u;
		OutParameters.SWRT_BLASTriangleCount = 0u;
	}

	bool GetOrBuildSceneParameters(
		FRDGBuilder& GraphBuilder,
		const FScene& Scene,
		const FViewInfo& View,
		FSceneParameters& OutParameters,
		bool bForceEnable)
	{
		if (!IsEnabled() && !bForceEnable)
		{
			FillEmptyParameters(GraphBuilder, OutParameters);
			return false;
		}

		if (!ShouldCompileShaders(View.GetShaderPlatform()))
		{
			FillEmptyParameters(GraphBuilder, OutParameters);
			return false;
		}

		using namespace SoftwareRTInternal;

		FSoftwareRTSceneState& State = GSoftwareRTSceneManager.GetOrAddScene(&Scene);
		const FVector PreViewTranslation = View.ViewMatrices.GetPreViewTranslation();

		// Reuse cached TLAS if already built inside this same RDG graph for the same PreViewTranslation
		if (State.LastFrameBuild.GraphBuilderPtr == &GraphBuilder
			&& State.LastFrameBuild.TLASNodes != nullptr
			&& State.LastFrameBuild.PreViewTranslation.Equals(PreViewTranslation, 1e-3))
		{
			OutParameters.SWRT_BLASNodes = GraphBuilder.CreateSRV(State.LastFrameBuild.BLASNodes);
			OutParameters.SWRT_BLASTriangles = GraphBuilder.CreateSRV(State.LastFrameBuild.BLASTriangles);
			OutParameters.SWRT_TLASNodes = GraphBuilder.CreateSRV(State.LastFrameBuild.TLASNodes);
			OutParameters.SWRT_TLASInstances = GraphBuilder.CreateSRV(State.LastFrameBuild.TLASInstances);
			OutParameters.SWRT_TLASInstanceCount = State.LastFrameBuild.TLASInstanceCount;
			OutParameters.SWRT_TLASNodeCount = State.LastFrameBuild.TLASNodeCount;
			OutParameters.SWRT_BLASNodeCount = State.LastFrameBuild.BLASNodeCount;
			OutParameters.SWRT_BLASTriangleCount = State.LastFrameBuild.BLASTriangleCount;
			return State.LastFrameBuild.TLASInstanceCount > 0u;
		}

		RDG_EVENT_SCOPE(GraphBuilder, "SoftwareRT.BuildScene");

		FRDGBufferRef BLASNodesRDG = nullptr;
		FRDGBufferRef BLASTrisRDG = nullptr;
		State.EnsurePoolCapacity(GraphBuilder, BLASNodesRDG, BLASTrisRDG);

		const int32 MaxInstances = FMath::Clamp(CVarWebGPUSoftwareRTMaxInstances.GetValueOnRenderThread(), 64, 65536);
		int32 BuildsRemaining = FMath::Max(CVarWebGPUSoftwareRTMaxBLASBuildsPerFrame.GetValueOnRenderThread(), 1);

		const FLumenSceneData* LumenSceneData = Scene.GetLumenSceneData(View);

		TArray<FSWRTInstance> Instances;
		TArray<FVector4f> InstanceBoundsMinMax;
		Instances.Reserve(FMath::Min(Scene.Primitives.Num(), MaxInstances));
		InstanceBoundsMinMax.Reserve(FMath::Min(Scene.Primitives.Num(), MaxInstances) * 2);

		FAABB3f SceneBounds;

		for (int32 PrimIdx = 0; PrimIdx < Scene.Primitives.Num() && Instances.Num() < MaxInstances; ++PrimIdx)
		{
			const FPrimitiveSceneInfo* PrimInfo = Scene.Primitives[PrimIdx];
			if (PrimInfo == nullptr || PrimInfo->Proxy == nullptr)
			{
				continue;
			}

			const FPrimitiveSceneProxy* Proxy = PrimInfo->Proxy;
			if (!Proxy->IsShown(&View) || Proxy->IsHiddenInSceneCapture())
			{
				continue;
			}

			int32 MinLOD = 0;
			const FStaticMeshRenderData* RenderData = ExtractStaticMeshRenderData(Proxy, MinLOD);
			if (RenderData == nullptr)
			{
				continue;
			}

			const FBox3f FallbackLocalBounds(Proxy->GetLocalBounds().GetBox());
			const FBLASAllocation* BLASAlloc = State.FindOrBuildBLAS(RenderData, MinLOD, FallbackLocalBounds, BuildsRemaining);
			if (BLASAlloc == nullptr || !BLASAlloc->bValid)
			{
				continue;
			}

			const uint32 LumenCardId = ResolveLumenMeshCardsId(LumenSceneData, PrimInfo);
			const uint32 MeshSeed = static_cast<uint32>(reinterpret_cast<uintptr_t>(RenderData) >> 4u);
			const uint32 MaterialFlags = PackInstanceMaterialFlags(Proxy, MeshSeed);

			const FInstanceSceneDataBuffers* InstanceBuffers = Proxy->GetInstanceSceneDataBuffers();
			if (InstanceBuffers != nullptr && !InstanceBuffers->IsInstanceDataGPUOnly() && InstanceBuffers->GetNumInstances() > 0)
			{
				const int32 NumSubInstances = InstanceBuffers->GetNumInstances();
				for (int32 SubIdx = 0; SubIdx < NumSubInstances && Instances.Num() < MaxInstances; ++SubIdx)
				{
					if (!InstanceBuffers->GetInstanceVisible(SubIdx))
					{
						continue;
					}
					const FMatrix InstToWorld = InstanceBuffers->GetInstanceToWorld(SubIdx);
					AppendInstance(InstToWorld, PreViewTranslation, *BLASAlloc, LumenCardId, MaterialFlags, Instances, InstanceBoundsMinMax, SceneBounds);
				}
			}
			else
			{
				AppendInstance(Proxy->GetLocalToWorld(), PreViewTranslation, *BLASAlloc, LumenCardId, MaterialFlags, Instances, InstanceBoundsMinMax, SceneBounds);
			}
		}

		// Upload only newly built BLAS chunks into the pooled buffers (0 copy passes on steady-state frames)
		if (State.PendingNodesToUpload.Num() > 0)
		{
			const uint64 DstOffsetBytes = static_cast<uint64>(State.UploadedNodeCount) * sizeof(FSWRTBLASNode);
			const uint64 UploadBytes = static_cast<uint64>(State.PendingNodesToUpload.Num()) * sizeof(FSWRTBLASNode);
			FRDGBufferRef StagingNodes = CreateByteAddressBuffer(
				GraphBuilder,
				TEXT("SoftwareRT.BLASNodesUpload"),
				static_cast<uint32>(UploadBytes),
				State.PendingNodesToUpload.GetData(),
				UploadBytes,
				ERDGInitialDataFlags::None);
			AddCopyBufferPass(GraphBuilder, BLASNodesRDG, DstOffsetBytes, StagingNodes, 0u, UploadBytes);

			State.UploadedNodeCount += static_cast<uint32>(State.PendingNodesToUpload.Num());
			State.PendingNodesToUpload.Reset();
		}

		if (State.PendingTrisToUpload.Num() > 0)
		{
			const uint64 DstOffsetBytes = static_cast<uint64>(State.UploadedTriCount) * sizeof(FSWRTTriangle);
			const uint64 UploadBytes = static_cast<uint64>(State.PendingTrisToUpload.Num()) * sizeof(FSWRTTriangle);
			FRDGBufferRef StagingTris = CreateByteAddressBuffer(
				GraphBuilder,
				TEXT("SoftwareRT.BLASTrisUpload"),
				static_cast<uint32>(UploadBytes),
				State.PendingTrisToUpload.GetData(),
				UploadBytes,
				ERDGInitialDataFlags::None);
			AddCopyBufferPass(GraphBuilder, BLASTrisRDG, DstOffsetBytes, StagingTris, 0u, UploadBytes);

			State.UploadedTriCount += static_cast<uint32>(State.PendingTrisToUpload.Num());
			State.PendingTrisToUpload.Reset();
		}

		const uint32 InstanceCount = static_cast<uint32>(Instances.Num());
		if (InstanceCount == 0u)
		{
			FillEmptyParameters(GraphBuilder, OutParameters);
			return false;
		}

		const uint32 TLASNodeCount = FMath::Max(1u, InstanceCount * 2u - 1u);

		FRDGBufferRef TLASInstancesRDG = CreateStructuredBuffer(
			GraphBuilder,
			TEXT("SoftwareRT.TLASInstances"),
			sizeof(FSWRTInstance),
			InstanceCount,
			Instances.GetData(),
			static_cast<uint64>(InstanceCount) * sizeof(FSWRTInstance),
			ERDGInitialDataFlags::None);

		FRDGBufferRef TLASNodesRDG = nullptr;

		if (CVarWebGPUSoftwareRTForceCPUTLAS.GetValueOnRenderThread() != 0)
		{
			// Optional CPU SAH TLAS debug fallback
			TArray<FBuildTriInfo> InstInfos;
			InstInfos.SetNum(InstanceCount);
			for (uint32 InstIdx = 0u; InstIdx < InstanceCount; ++InstIdx)
			{
				const FVector3f BMin(InstanceBoundsMinMax[InstIdx * 2u + 0u]);
				const FVector3f BMax(InstanceBoundsMinMax[InstIdx * 2u + 1u]);
				InstInfos[InstIdx].Bounds.Min = BMin;
				InstInfos[InstIdx].Bounds.Max = BMax;
				InstInfos[InstIdx].Centroid = 0.5f * (BMin + BMax);
				InstInfos[InstIdx].SourceTriIndex = InstIdx;
			}

			TArray<FSWRTTLASNode> CPUTLASNodes;
			CPUTLASNodes.Reserve(TLASNodeCount);
			CPUTLASNodes.AddDefaulted();
			BuildCPUSAH_TLASRecursive(InstInfos, 0, static_cast<int32>(InstanceCount), 0u, 0, CPUTLASNodes);

			TLASNodesRDG = CreateStructuredBuffer(
				GraphBuilder,
				TEXT("SoftwareRT.TLASNodesCPU"),
				sizeof(FSWRTTLASNode),
				static_cast<uint32>(CPUTLASNodes.Num()),
				CPUTLASNodes.GetData(),
				static_cast<uint64>(CPUTLASNodes.Num()) * sizeof(FSWRTTLASNode),
				ERDGInitialDataFlags::None);
		}
		else
		{
			// Default GPU Compute Karras 2012 LBVH TLAS Build (SoftwareRTBuildTLAS.usf)
			const uint32 PaddedInstanceCount = FMath::Max(256u, FMath::RoundUpToPowerOfTwo(InstanceCount));

			FRDGBufferRef InstanceBoundsRDG = CreateStructuredBuffer(
				GraphBuilder,
				TEXT("SoftwareRT.InstanceBounds"),
				sizeof(FVector4f),
				InstanceCount * 2u,
				InstanceBoundsMinMax.GetData(),
				static_cast<uint64>(InstanceCount) * 2ull * sizeof(FVector4f),
				ERDGInitialDataFlags::None);

			FRDGBufferRef MortonCodesRDG = GraphBuilder.CreateBuffer(
				FRDGBufferDesc::CreateStructuredDesc(sizeof(FUintVector2), PaddedInstanceCount),
				TEXT("SoftwareRT.MortonCodes"));

			TLASNodesRDG = GraphBuilder.CreateBuffer(
				FRDGBufferDesc::CreateStructuredDesc(sizeof(FSWRTTLASNode), TLASNodeCount),
				TEXT("SoftwareRT.TLASNodes"));

			FRDGBufferRef NodeParentsRDG = GraphBuilder.CreateBuffer(
				FRDGBufferDesc::CreateStructuredDesc(sizeof(uint32), TLASNodeCount),
				TEXT("SoftwareRT.TLASNodeParents"));

			FRDGBufferRef AtomicBoundsRDG = GraphBuilder.CreateBuffer(
				FRDGBufferDesc::CreateStructuredDesc(sizeof(uint32), TLASNodeCount * 6u),
				TEXT("SoftwareRT.TLASAtomicBounds"));

			const FVector3f SceneExtent = FVector3f::Max(SceneBounds.Max - SceneBounds.Min, FVector3f(1e-3f));
			const FVector3f SceneInvExtent(1.0f / SceneExtent.X, 1.0f / SceneExtent.Y, 1.0f / SceneExtent.Z);

			// Pass 1: Morton Codes
			{
				auto* PassParams = GraphBuilder.AllocParameters<FSWRTComputeMortonCodesCS::FParameters>();
				PassParams->InstanceBoundsBuffer = GraphBuilder.CreateSRV(InstanceBoundsRDG);
				PassParams->RWMortonCodes = GraphBuilder.CreateUAV(MortonCodesRDG);
				PassParams->SceneBoundsMin = SceneBounds.Min;
				PassParams->SceneBoundsInvExtent = SceneInvExtent;
				PassParams->InstanceCount = InstanceCount;
				PassParams->PaddedInstanceCount = PaddedInstanceCount;

				TShaderMapRef<FSWRTComputeMortonCodesCS> ComputeShader(View.ShaderMap);
				FComputeShaderUtils::AddPass(
					GraphBuilder,
					RDG_EVENT_NAME("SoftwareRT.ComputeMortonCodes"),
					ComputeShader,
					PassParams,
					FComputeShaderUtils::GetGroupCount(static_cast<int32>(PaddedInstanceCount), 64));
			}

			// Pass 2: Local 256-element Bitonic Sort
			{
				auto* PassParams = GraphBuilder.AllocParameters<FSWRTBitonicSortLocalCS::FParameters>();
				PassParams->RWMortonCodes = GraphBuilder.CreateUAV(MortonCodesRDG);
				PassParams->PaddedInstanceCount = PaddedInstanceCount;

				TShaderMapRef<FSWRTBitonicSortLocalCS> ComputeShader(View.ShaderMap);
				FComputeShaderUtils::AddPass(
					GraphBuilder,
					RDG_EVENT_NAME("SoftwareRT.BitonicSortLocal"),
					ComputeShader,
					PassParams,
					FIntVector(static_cast<int32>(PaddedInstanceCount / 256u), 1, 1));
			}

			// Pass 3 & 4: Global Bitonic Steps + Local Merge for StageK >= 512
			TShaderMapRef<FSWRTBitonicSortGlobalStepCS> GlobalSortCS(View.ShaderMap);
			TShaderMapRef<FSWRTBitonicSortLocalMergeCS> LocalMergeCS(View.ShaderMap);
			for (uint32 StageK = 512u; StageK <= PaddedInstanceCount; StageK <<= 1u)
			{
				for (uint32 SubJ = StageK >> 1u; SubJ >= 256u; SubJ >>= 1u)
				{
					auto* StepParams = GraphBuilder.AllocParameters<FSWRTBitonicSortGlobalStepCS::FParameters>();
					StepParams->RWMortonCodes = GraphBuilder.CreateUAV(MortonCodesRDG);
					StepParams->PaddedInstanceCount = PaddedInstanceCount;
					StepParams->SortStageK = StageK;
					StepParams->SortSubStageJ = SubJ;

					FComputeShaderUtils::AddPass(
						GraphBuilder,
						RDG_EVENT_NAME("SoftwareRT.BitonicSortGlobal(K=%u,J=%u)", StageK, SubJ),
						GlobalSortCS,
						StepParams,
						FComputeShaderUtils::GetGroupCount(static_cast<int32>(PaddedInstanceCount / 2u), 128));
				}

				auto* MergeParams = GraphBuilder.AllocParameters<FSWRTBitonicSortLocalMergeCS::FParameters>();
				MergeParams->RWMortonCodes = GraphBuilder.CreateUAV(MortonCodesRDG);
				MergeParams->PaddedInstanceCount = PaddedInstanceCount;
				MergeParams->SortStageK = StageK;

				FComputeShaderUtils::AddPass(
					GraphBuilder,
					RDG_EVENT_NAME("SoftwareRT.BitonicSortLocalMerge(K=%u)", StageK),
					LocalMergeCS,
					MergeParams,
					FIntVector(static_cast<int32>(PaddedInstanceCount / 256u), 1, 1));
			}

			// Pass 5: Build Karras LBVH Hierarchy & Initialize Leaves
			{
				auto* PassParams = GraphBuilder.AllocParameters<FSWRTBuildTLASHierarchyCS::FParameters>();
				PassParams->SortedMortonCodes = GraphBuilder.CreateSRV(MortonCodesRDG);
				PassParams->InstanceBoundsBuffer = GraphBuilder.CreateSRV(InstanceBoundsRDG);
				PassParams->RWTLASNodes = GraphBuilder.CreateUAV(TLASNodesRDG);
				PassParams->RWNodeParents = GraphBuilder.CreateUAV(NodeParentsRDG);
				PassParams->RWAtomicBounds = GraphBuilder.CreateUAV(AtomicBoundsRDG);
				PassParams->InstanceCount = InstanceCount;

				TShaderMapRef<FSWRTBuildTLASHierarchyCS> ComputeShader(View.ShaderMap);
				FComputeShaderUtils::AddPass(
					GraphBuilder,
					RDG_EVENT_NAME("SoftwareRT.BuildTLASHierarchy"),
					ComputeShader,
					PassParams,
					FComputeShaderUtils::GetGroupCount(static_cast<int32>(InstanceCount), 64));
			}

			if (InstanceCount > 1u)
			{
				// Pass 6: Race-Free Bottom-Up Atomic AABB Refit
				{
					auto* PassParams = GraphBuilder.AllocParameters<FSWRTRefitTLASBoundsCS::FParameters>();
					PassParams->SortedMortonCodes = GraphBuilder.CreateSRV(MortonCodesRDG);
					PassParams->InstanceBoundsBuffer = GraphBuilder.CreateSRV(InstanceBoundsRDG);
					PassParams->NodeParents = GraphBuilder.CreateSRV(NodeParentsRDG);
					PassParams->RWAtomicBounds = GraphBuilder.CreateUAV(AtomicBoundsRDG);
					PassParams->InstanceCount = InstanceCount;

					TShaderMapRef<FSWRTRefitTLASBoundsCS> ComputeShader(View.ShaderMap);
					FComputeShaderUtils::AddPass(
						GraphBuilder,
						RDG_EVENT_NAME("SoftwareRT.RefitTLASBounds"),
						ComputeShader,
						PassParams,
						FComputeShaderUtils::GetGroupCount(static_cast<int32>(InstanceCount), 64));
				}

				// Pass 7: Finalize Internal Float AABBs
				{
					const uint32 InternalNodeCount = InstanceCount - 1u;
					auto* PassParams = GraphBuilder.AllocParameters<FSWRTFinalizeTLASBoundsCS::FParameters>();
					PassParams->AtomicBounds = GraphBuilder.CreateSRV(AtomicBoundsRDG);
					PassParams->RWTLASNodes = GraphBuilder.CreateUAV(TLASNodesRDG);
					PassParams->InternalNodeCount = InternalNodeCount;

					TShaderMapRef<FSWRTFinalizeTLASBoundsCS> ComputeShader(View.ShaderMap);
					FComputeShaderUtils::AddPass(
						GraphBuilder,
						RDG_EVENT_NAME("SoftwareRT.FinalizeTLASBounds"),
						ComputeShader,
						PassParams,
						FComputeShaderUtils::GetGroupCount(static_cast<int32>(InternalNodeCount), 64));
				}
			}
		}

		State.LastFrameBuild.GraphBuilderPtr = &GraphBuilder;
		State.LastFrameBuild.PreViewTranslation = PreViewTranslation;
		State.LastFrameBuild.BLASNodes = BLASNodesRDG;
		State.LastFrameBuild.BLASTriangles = BLASTrisRDG;
		State.LastFrameBuild.TLASNodes = TLASNodesRDG;
		State.LastFrameBuild.TLASInstances = TLASInstancesRDG;
		State.LastFrameBuild.TLASInstanceCount = InstanceCount;
		State.LastFrameBuild.TLASNodeCount = TLASNodeCount;
		State.LastFrameBuild.BLASNodeCount = State.UploadedNodeCount;
		State.LastFrameBuild.BLASTriangleCount = State.UploadedTriCount;

		OutParameters.SWRT_BLASNodes = GraphBuilder.CreateSRV(BLASNodesRDG);
		OutParameters.SWRT_BLASTriangles = GraphBuilder.CreateSRV(BLASTrisRDG);
		OutParameters.SWRT_TLASNodes = GraphBuilder.CreateSRV(TLASNodesRDG);
		OutParameters.SWRT_TLASInstances = GraphBuilder.CreateSRV(TLASInstancesRDG);
		OutParameters.SWRT_TLASInstanceCount = InstanceCount;
		OutParameters.SWRT_TLASNodeCount = TLASNodeCount;
		OutParameters.SWRT_BLASNodeCount = State.UploadedNodeCount;
		OutParameters.SWRT_BLASTriangleCount = State.UploadedTriCount;

		return true;
	}
}
