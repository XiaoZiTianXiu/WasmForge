// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "NaniteVisibility.h"
#include "NaniteMaterials.h"
#include "NaniteSceneProxy.h"
#include "ScenePrivate.h"
#include "InstanceDataSceneProxy.h"

static int32 GNaniteMaterialVisibility = PLATFORM_WASM ? 1 : 0;
static FAutoConsoleVariableRef CVarNaniteMaterialVisibility(
	TEXT("r.Nanite.MaterialVisibility"),
	GNaniteMaterialVisibility,
	TEXT("Whether to enable Nanite material visibility tests"),
	ECVF_ReadOnly
);

static int32 GNaniteMaterialVisibilityAsync = 1;
static FAutoConsoleVariableRef CVarNaniteMaterialVisibilityAsync(
	TEXT("r.Nanite.MaterialVisibility.Async"),
	GNaniteMaterialVisibilityAsync,
	TEXT("Whether to enable parallelization of Nanite material visibility tests"),
	ECVF_RenderThreadSafe
);

int32 GNaniteMaterialVisibilityPrimitives = 1;
static FAutoConsoleVariableRef CVarNaniteMaterialVisibilityPrimitives(
	TEXT("r.Nanite.MaterialVisibility.Primitives"),
	GNaniteMaterialVisibilityPrimitives,
	TEXT("")
);

int32 GNaniteMaterialVisibilityInstances = 0;
static FAutoConsoleVariableRef CVarNaniteMaterialVisibilityInstances(
	TEXT("r.Nanite.MaterialVisibility.Instances"),
	GNaniteMaterialVisibilityInstances,
	TEXT("")
);

int32 GNaniteMaterialVisibilityRasterBins = 1;
static FAutoConsoleVariableRef CVarNaniteMaterialVisibilityRasterBins(
	TEXT("r.Nanite.MaterialVisibility.RasterBins"),
	GNaniteMaterialVisibilityRasterBins,
	TEXT("")
);

int32 GNaniteMaterialVisibilityShadingBins = 1;
static FAutoConsoleVariableRef CVarNaniteMaterialVisibilityShadingBins(
	TEXT("r.Nanite.MaterialVisibility.ShadingBins"),
	GNaniteMaterialVisibilityShadingBins,
	TEXT("")
);

static int32 GNaniteMaterialVisibilityDistanceCulling = 1;
static FAutoConsoleVariableRef CVarNaniteMaterialVisibilityDistanceCulling(
	TEXT("r.Nanite.MaterialVisibility.DistanceCulling"),
	GNaniteMaterialVisibilityDistanceCulling,
	TEXT("When non-zero, Nanite material visibility also applies primitive MaxDrawDistance/MinDrawDistance, instance draw distance, foliage.CullAll, and screen-size culling so distance-culled Nanite bins are skipped."),
	ECVF_RenderThreadSafe
);

struct FNaniteVisibilityQuery
{
	void Init(
		const FNaniteRasterPipelines* RasterPipelines,
		const FNaniteShadingPipelines* ShadingPipelines)
	{
		RasterBinCount = RasterPipelines->GetBinCount();
		ShadingBinCount = ShadingPipelines->GetBinCount();
		BinIndexTranslator = RasterPipelines->GetBinIndexTranslator();

		RasterBinVisibility.SetNum(RasterBinCount);
		for (uint32 RasterBinIndex = 0; RasterBinIndex < RasterBinCount; ++RasterBinIndex)
		{
			RasterBinVisibility[int32(RasterBinIndex)] = false;
		}

		ShadingBinVisibility.SetNum(ShadingBinCount);
		for (uint32 ShadingBinIndex = 0; ShadingBinIndex < ShadingBinCount; ++ShadingBinIndex)
		{
			ShadingBinVisibility[int32(ShadingBinIndex)] = false;
		}
	}

	void Finish()
	{
		check(!bFinished);
		SCOPED_NAMED_EVENT_TEXT("EndPerformNaniteVisibility", FColor::Magenta);

		Results.SetRasterBinIndexTranslator(BinIndexTranslator);
		Results.bRasterTestValid = bCullRasterBins;
		Results.bShadingTestValid = bCullShadingBins;

		if (Results.bRasterTestValid)
		{
			Results.RasterBinVisibility.Init(false, RasterBinVisibility.Num());
			for (int32 RasterBinIndex = 0; RasterBinIndex < RasterBinVisibility.Num(); ++RasterBinIndex)
			{
				if (RasterBinVisibility[RasterBinIndex])
				{
					Results.RasterBinVisibility[RasterBinIndex] = true;
					++Results.VisibleRasterBins;
				}
			}
		}

		if (Results.bShadingTestValid)
		{
			Results.ShadingBinVisibility.Init(false, ShadingBinVisibility.Num());
			for (int32 ShadingBinIndex = 0; ShadingBinIndex < ShadingBinVisibility.Num(); ++ShadingBinIndex)
			{
				if (ShadingBinVisibility[ShadingBinIndex])
				{
					Results.ShadingBinVisibility[ShadingBinIndex] = true;
					++Results.VisibleShadingBins;
				}
			}

			Results.TotalShadingBins = ShadingBinCount;
		}

		Results.TotalRasterBins = RasterBinCount;
		Results.VisibleCustomDepthPrimitives = MoveTemp(VisibleCustomDepthPrimitives);
		bFinished = true;

		// The query is complete; release working memory.
		Views.Empty();
		ViewDistanceInfos.Empty();
		RasterBinVisibility.Empty();
		ShadingBinVisibility.Empty();
		VisibleCustomDepthPrimitives.Empty();
	}

	UE::Tasks::FTask		CompletedEvent;
	TArray<FConvexVolume, SceneRenderingAllocator> Views;
	TArray<FNaniteVisibilityViewDistanceInfo, SceneRenderingAllocator> ViewDistanceInfos;
	TArray<TAtomic<bool>, SceneRenderingAllocator> RasterBinVisibility;
	TArray<TAtomic<bool>, SceneRenderingAllocator> ShadingBinVisibility;
	TSet<uint32, DefaultKeyFuncs<uint32>, SceneRenderingSetAllocator> VisibleCustomDepthPrimitives;

	FNaniteVisibilityResults Results;

	FNaniteRasterBinIndexTranslator BinIndexTranslator;

	uint32 RasterBinCount;
	uint32 ShadingBinCount;

	uint8 bFinished				: 1;
	uint8 bCullRasterBins		: 1;
	uint8 bCullShadingBins		: 1;
};

namespace Nanite
{
	const FNaniteVisibilityResults* GetVisibilityResults(const FNaniteVisibilityQuery* Query)
	{
		if (Query)
		{
			Query->CompletedEvent.Wait();
			return &Query->Results;
		}
		return nullptr;
	}

	UE::Tasks::FTask GetVisibilityTask(const FNaniteVisibilityQuery* Query)
	{
		if (Query)
		{
			return Query->CompletedEvent;
		}
		return {};
	}
}

bool FNaniteVisibilityResults::IsRasterBinVisible(uint16 BinIndex) const
{
	return IsRasterTestValid() ? RasterBinVisibility[int32(BinIndexTranslator.Translate(BinIndex))] : true;
}

bool FNaniteVisibilityResults::IsShadingBinVisible(uint16 BinIndex) const
{
	return IsShadingTestValid() ? ShadingBinVisibility[int32(BinIndex)] : true;
}

static FORCEINLINE bool IsVisibilityTestNeeded(
	const FNaniteVisibilityQuery* Query,
	const FNaniteVisibility::FPrimitiveReferences& References,
	const FNaniteRasterBinIndexTranslator BinIndexTranslator,
	bool bAsync)
{
	bool bShouldTest = false;

	for (const FNaniteVisibility::FRasterBin& RasterBin : References.RasterBins)
	{
		const bool bPrimaryVisible = Query->RasterBinVisibility[int32(BinIndexTranslator.Translate(RasterBin.Primary))];
		const bool bFallbackVisible = RasterBin.Fallback != 0xFFFFu ? (bool)(Query->RasterBinVisibility[int32(BinIndexTranslator.Translate(RasterBin.Fallback))]) : true;

		if (!bPrimaryVisible || !bFallbackVisible) // Raster bin reference is not marked visible
		{
			bShouldTest = true;
			break;
		}
	}

	if (!bShouldTest)
	{
		for (const FNaniteVisibility::FShadingBin& ShadingBin : References.ShadingBins)
		{
			const bool bTriangleVisible = Query->ShadingBinVisibility[int32(ShadingBin.Triangle)];
			const bool bVoxelVisible = ShadingBin.Voxel != 0xFFFFu ? (bool)Query->ShadingBinVisibility[int32(ShadingBin.Voxel)] : true;
			const bool bCurveVisible = ShadingBin.Curve != 0xFFFFu ? (bool)Query->ShadingBinVisibility[int32(ShadingBin.Curve)] : true;
			if (!bTriangleVisible || !bVoxelVisible || !bCurveVisible) // Shading bin reference is not marked visible
			{
				bShouldTest = true;
				break;
			}
		}
	}

	return bShouldTest;
}

static FORCEINLINE bool IsNanitePrimitiveDistanceOrScreenCulled(
	const FNaniteVisibilityViewDistanceInfo& DistInfo,
	const FPrimitiveBounds& PrimBounds,
	const FPrimitiveSceneProxy* SceneProxy)
{
	const bool bIsDetailMesh = SceneProxy->IsDetailMesh();
	if (DistInfo.bCullAllFoliage && bIsDetailMesh)
	{
		return true;
	}

	const FBoxSphereBounds& Bounds = PrimBounds.BoxSphereBounds;
	const double Dist = (Bounds.Origin - DistInfo.CullingOrigin).Length();
	const double ClosestDist = FMath::Max(0.0, Dist - double(Bounds.SphereRadius));
	const double FurthestDist = Dist + double(Bounds.SphereRadius);

	// 1. Sub-pixel / screen-size culling (matches SceneVisibility.cpp IsScreenSizeCulled)
	if (DistInfo.MinScreenBoundsRadiusSq > 0.0f
		&& Bounds.SphereRadius >= DistInfo.MinScreenBoundsSphereRadiusCutoff
		&& (DistInfo.MinScreenBoundsIgnoreDistance <= 0.0f || ClosestDist >= double(DistInfo.MinScreenBoundsIgnoreDistance)))
	{
		const double DistSq = FMath::Max(1.0, Dist * Dist);
		const double ScreenRadiusSq = (double(Bounds.SphereRadius) * double(Bounds.SphereRadius) * double(DistInfo.MaxProjScaleSq)) / DistSq;
		if (ScreenRadiusSq < double(DistInfo.MinScreenBoundsRadiusSq))
		{
			return true;
		}
	}

	// 2. Primitive & instance draw distance culling (matches SceneVisibility.cpp + NaniteCullingCommon.ush)
	if (DistInfo.bAllowDistanceCulling || bIsDetailMesh)
	{
		const bool bHasMaxDrawDistance = PrimBounds.MaxCullDistance > 0.0f && PrimBounds.MaxCullDistance < FLT_MAX;
		const bool bHasMinDrawDistance = PrimBounds.MinDrawDistance > 0.0f;
		if (bHasMaxDrawDistance || bHasMinDrawDistance)
		{
			const double MaxDrawDist = double(PrimBounds.MaxCullDistance) * double(DistInfo.MaxDrawDistanceScale);
			const double MinDrawDist = double(PrimBounds.MinDrawDistance) * double(DistInfo.MaxDrawDistanceScale);
			const double FarTestDist = DistInfo.bDistanceCullToSphereEdge ? ClosestDist : Dist;
			const double NearTestDist = DistInfo.bDistanceCullToSphereEdge ? FurthestDist : Dist;
			if ((bHasMaxDrawDistance && FarTestDist > MaxDrawDist) || (bHasMinDrawDistance && NearTestDist < MinDrawDist))
			{
				return true;
			}
		}

		// Per-instance draw distance (Nanite ISM/Foliage with EndCullDistance > 0): matches PrimitiveUniformShaderParameters.cpp & NaniteCullingCommon.ush GPU test.
		FVector2f InstMinMax(0.0f, 0.0f);
		if (SceneProxy->GetInstanceDrawDistanceMinMax(InstMinMax))
		{
			const double InstScale = FMath::Max(0.0, double(DistInfo.ViewDistanceScale));
			const double InstMinDist = double(InstMinMax.X) * InstScale;
			const double InstMaxDist = double(InstMinMax.Y) * InstScale;
			if (InstMinMax.Y > 0.0f && ClosestDist > InstMaxDist)
			{
				return true;
			}
			if (InstMinMax.X > 0.0f && FurthestDist < InstMinDist)
			{
				return true;
			}
		}
	}

	return false;
}

static FORCEINLINE bool IsNanitePrimitiveVisible(const FNaniteVisibilityQuery* Query, const FPrimitiveSceneInfo* SceneInfo)
{
	FPrimitiveSceneProxy* SceneProxy = SceneInfo->Proxy;
	if (!SceneProxy || SceneInfo->Scene == nullptr || !SceneInfo->IsIndexValid())
	{
		return false;
	}

	bool bPrimitiveVisible = true;
	const bool bUseDistanceCulling = GNaniteMaterialVisibilityDistanceCulling != 0 && Query->ViewDistanceInfos.Num() == Query->Views.Num();
	
	if (GNaniteMaterialVisibilityPrimitives != 0)
	{
		bPrimitiveVisible = false;

		const FPrimitiveBounds& PrimBounds = SceneInfo->Scene->PrimitiveBounds[SceneInfo->GetIndex()];
		const FBoxSphereBounds& ProxyBounds = PrimBounds.BoxSphereBounds; // World space bounds

		for (int32 ViewIndex = 0; ViewIndex < Query->Views.Num(); ++ViewIndex)
		{
			const FConvexVolume& View = Query->Views[ViewIndex];
			if (View.IntersectBox(ProxyBounds.Origin, ProxyBounds.BoxExtent))
			{
				if (!bUseDistanceCulling || !IsNanitePrimitiveDistanceOrScreenCulled(Query->ViewDistanceInfos[ViewIndex], PrimBounds, SceneProxy))
				{
					bPrimitiveVisible = true;
					break;
				}
			}
		}
	}

	if (bPrimitiveVisible && GNaniteMaterialVisibilityInstances != 0)
	{
		const FInstanceSceneDataBuffers *InstanceData = SceneInfo->GetInstanceSceneDataBuffers();
		if (InstanceData && !InstanceData->IsInstanceDataGPUOnly())
		{
			bPrimitiveVisible = false;
			for (int32 InstanceIndex = 0; InstanceIndex < InstanceData->GetNumInstances(); ++InstanceIndex)
			{
				const FBoxSphereBounds InstanceWorldBounds = InstanceData->GetInstanceWorldBounds(InstanceIndex);

				for (const FConvexVolume& View : Query->Views)
				{
					bPrimitiveVisible = View.IntersectBox(InstanceWorldBounds.Origin, InstanceWorldBounds.BoxExtent);
					if (bPrimitiveVisible)
					{
						break;
					}
				}

				if (bPrimitiveVisible)
				{
					break;
				}
			}
		}
	}

	return bPrimitiveVisible;
}

static void PerformNaniteVisibility(const FNaniteVisibility::PrimitiveMapType& PrimitiveReferences, FNaniteVisibilityQuery* Query)
{
	SCOPED_NAMED_EVENT(PerformNaniteVisibility, FColor::Magenta);

	if (PrimitiveReferences.Num() == 0)
	{
		return;
	}

	for (const auto& KeyValue : PrimitiveReferences)
	{
		const FNaniteVisibility::FPrimitiveReferences& References = KeyValue.Value;

		bool bPrimitiveVisible = true;
		const bool bShouldTest = IsVisibilityTestNeeded(Query, References, Query->BinIndexTranslator, false /* Async */);
		if (bShouldTest)
		{
			bPrimitiveVisible = IsNanitePrimitiveVisible(Query, References.SceneInfo);
			if (bPrimitiveVisible)
			{
				if (Query->bCullRasterBins)
				{
					for (const FNaniteVisibility::FRasterBin& RasterBin : References.RasterBins)
					{
						Query->RasterBinVisibility[int32(Query->BinIndexTranslator.Translate(RasterBin.Primary))] = true;
						if (RasterBin.Fallback != 0xFFFFu)
						{
							Query->RasterBinVisibility[int32(Query->BinIndexTranslator.Translate(RasterBin.Fallback))] = true;
						}
					}
				}

				if (Query->bCullShadingBins)
				{
					for (const FNaniteVisibility::FShadingBin& ShadingBin : References.ShadingBins)
					{
						Query->ShadingBinVisibility[int32(ShadingBin.Triangle)] = true;
						if (ShadingBin.Voxel != 0xFFFFu)
						{
							Query->ShadingBinVisibility[int32(ShadingBin.Voxel)] = true;
						}
						if (ShadingBin.Curve != 0xFFFFu)
						{
							Query->ShadingBinVisibility[int32(ShadingBin.Curve)] = true;
						}
					}
				}
			}
		}

		// NOTE: This makes the assumption that the visibility test doesn't occlusion cull
		if (Nanite::GetSupportsCustomDepthRendering() && References.bWritesCustomDepthStencil && bPrimitiveVisible)
		{
			Query->VisibleCustomDepthPrimitives.Add(References.SceneInfo->GetIndex());
		}
	}
}

FNaniteVisibility::FNaniteVisibility()
: bCalledBegin(false)
{
}

void FNaniteVisibility::BeginVisibilityFrame()
{
	check(VisibilityQueries.Num() == 0);
	check(!bCalledBegin);
	bCalledBegin = true;
}

void FNaniteVisibility::FinishVisibilityFrame()
{
	check(bCalledBegin);

	if (!ActiveEvents.IsEmpty())
	{
		UE::Tasks::Wait(ActiveEvents);
		ActiveEvents.Empty();
	}

	VisibilityQueries.Empty();
	bCalledBegin = false;
}

FNaniteVisibilityQuery* FNaniteVisibility::BeginVisibilityQuery(
	FSceneRenderingBulkObjectAllocator& Allocator,
	FScene& Scene,
	const TConstArrayView<FConvexVolume>& ViewList,
	const class FNaniteRasterPipelines* RasterPipelines,
	const class FNaniteShadingPipelines* ShadingPipelines,
	const UE::Tasks::FTask& PrerequisiteTask,
	const TConstArrayView<FNaniteVisibilityViewDistanceInfo>& ViewDistanceInfos
)
{
	check(RasterPipelines);

	if (!bCalledBegin || ViewList.IsEmpty() || GNaniteMaterialVisibility == 0)
	{
		// Nothing to do
		return nullptr;
	}

	const bool bRunAsync = GNaniteMaterialVisibilityAsync != 0;

	FNaniteVisibilityQuery* VisibilityQuery = Allocator.Create<FNaniteVisibilityQuery>();
	VisibilityQuery->Views = ViewList;
	if (ViewDistanceInfos.Num() == ViewList.Num())
	{
		VisibilityQuery->ViewDistanceInfos = ViewDistanceInfos;
	}
	VisibilityQuery->bCullRasterBins		= GNaniteMaterialVisibilityRasterBins  != 0;
	VisibilityQuery->bCullShadingBins		= GNaniteMaterialVisibilityShadingBins != 0;

	VisibilityQuery->bFinished = false;

	const UE::Tasks::EExtendedTaskPriority ExtendedTaskPriority = bRunAsync ? UE::Tasks::EExtendedTaskPriority::None : UE::Tasks::EExtendedTaskPriority::Inline;

	VisibilityQuery->CompletedEvent = UE::Tasks::Launch(UE_SOURCE_LOCATION, [this, VisibilityQuery, RasterPipelines, ShadingPipelines]
	{
		VisibilityQuery->Init(RasterPipelines, ShadingPipelines);
		PerformNaniteVisibility(PrimitiveReferences, VisibilityQuery);
		VisibilityQuery->Finish();

	}, MakeArrayView({ Scene.GetCacheNaniteMaterialBinsTask(), PrerequisiteTask }), UE::Tasks::ETaskPriority::Normal, ExtendedTaskPriority);

	{
		UE::TUniqueLock Lock(Mutex);
		VisibilityQueries.Emplace(VisibilityQuery);
		if (VisibilityQuery->CompletedEvent.IsValid())
		{
			ActiveEvents.Emplace(VisibilityQuery->CompletedEvent);
		}
	}

	return VisibilityQuery;
}

FNaniteVisibility::FPrimitiveReferences* FNaniteVisibility::FindOrAddPrimitiveReferences(const FPrimitiveSceneInfo* SceneInfo)
{
	if (!GNaniteMaterialVisibility)
	{
		return nullptr;
	}

	FNaniteVisibility::FPrimitiveReferences* References = PrimitiveReferences.FindOrAdd(SceneInfo, FNaniteVisibility::FPrimitiveReferences{});

	// If we perform visibility query for either raster bins or shading, we can piggy back the testing to further cull Nanite
	// custom depth instances on the view
	if (SceneInfo->Proxy && SceneInfo->Proxy->ShouldRenderCustomDepth())
	{
		References->bWritesCustomDepthStencil = true;
	}

	return References;
}

FNaniteVisibility::PrimitiveRasterBinType* FNaniteVisibility::GetRasterBinReferences(const FPrimitiveSceneInfo* SceneInfo)
{
	if (!GNaniteMaterialVisibility)
	{
		return nullptr;
	}

	FNaniteVisibility::FPrimitiveReferences* References = FindOrAddPrimitiveReferences(SceneInfo);
	References->SceneInfo = SceneInfo;
	return &References->RasterBins;
}

FNaniteVisibility::PrimitiveShadingBinType* FNaniteVisibility::GetShadingBinReferences(const FPrimitiveSceneInfo* SceneInfo)
{
	if (!GNaniteMaterialVisibility)
	{
		return nullptr;
	}

	FNaniteVisibility::FPrimitiveReferences* References = FindOrAddPrimitiveReferences(SceneInfo);
	References->SceneInfo = SceneInfo;
	return &References->ShadingBins;
}

void FNaniteVisibility::RemoveReferences(const FPrimitiveSceneInfo* SceneInfo)
{
	// Always remove references even when Nanite visibility is disabled, as the CVar could change state while a primitive is attached to the scene.
	PrimitiveReferences.Remove(SceneInfo);
}