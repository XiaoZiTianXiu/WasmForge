// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Selection/DynamicMeshSelectionVisibilityBufferCache.h"

#include "Containers/ArrayView.h"
#include "CoreGlobals.h"
#include "GlobalShader.h"
#include "Math/IntRect.h"
#include "Math/UnrealMathUtility.h"
#include "MeshModelingToolsetShaders/Selection/DynamicMeshSelectableShaders.h"
#include "Misc/ScopeLock.h"
#include "RenderGraphBuilder.h"
#include "RenderGraphUtils.h"
#include "RenderingThread.h"
#include "RHIGPUReadback.h"
#include "Selection/DynamicMeshSelectableRegionTestPass.h"
#include "ToolContextInterfaces.h"

namespace UE::Geometry
{

namespace DynamicMeshSelectionVisibilityBufferCacheLocals
{

[[nodiscard]] static FIntRect MakeRegionBounds(const FBox2D& InViewportBounds, const FDynamicMeshSelectionPixelSpace& InPixelSpace)
{
	const FVector2D PixelMin = InPixelSpace.ViewportToViewPixelPosition(InViewportBounds.Min);
	const FVector2D PixelMax = InPixelSpace.ViewportToViewPixelPosition(InViewportBounds.Max);

	const FIntPoint ViewSize = InPixelSpace.ViewRect.Size();
	return FIntRect(
		FMath::Clamp(FMath::FloorToInt32(PixelMin.X), 0, ViewSize.X),
		FMath::Clamp(FMath::FloorToInt32(PixelMin.Y), 0, ViewSize.Y),
		FMath::Clamp(FMath::CeilToInt32(PixelMax.X), 0, ViewSize.X),
		FMath::Clamp(FMath::CeilToInt32(PixelMax.Y), 0, ViewSize.Y));
}

[[nodiscard]] static TArray<FVector2f> MakeViewPixelPolygon(
	TConstArrayView<FVector2D> InViewportPolygon, const FDynamicMeshSelectionPixelSpace& InPixelSpace)
{
	TArray<FVector2f> ViewPixelPolygon;
	ViewPixelPolygon.Reserve(InViewportPolygon.Num());
	for (const FVector2D& ViewportPosition : InViewportPolygon)
	{
		ViewPixelPolygon.Add(FVector2f(InPixelSpace.ViewportToViewPixelPosition(ViewportPosition)));
	}
	return ViewPixelPolygon;
}

[[nodiscard]] static bool IsMarqueeRegionValid(const FDynamicMeshSelectionVisibilityBufferCache::FMarqueeQuery& InMarqueeQuery)
{
	return InMarqueeQuery.ViewportBounds.bIsValid
		&& (InMarqueeQuery.ViewportPolygon.IsSet() == false || InMarqueeQuery.ViewportPolygon->Num() >= 3);
}

static void AddMarqueePasses(
	FRDGBuilder& InOutGraphBuilder,
	const FDynamicMeshSelectionVisibilityBufferCache& InVisibilityBufferCache,
	const FDynamicMeshSelectableModeData::FRenderData& InModeRenderData,
	const FDynamicMeshSelectionVisibilityBufferCache::FMarqueeQuery& InMarqueeQuery,
	FRDGBufferRef OutSelectableInRegionMask)
{
	check(IsInRenderingThread());

	if (!InModeRenderData.AddSelectableRegionTestPassesFunc)
	{
		return;
	}

	const FDynamicMeshSelectionVisibilityBuffer VisibilityBuffer =
		InVisibilityBufferCache.Register_RenderThread(InOutGraphBuilder, InMarqueeQuery.ViewKey, InModeRenderData);
	if (VisibilityBuffer.IsValid() == false)
	{
		return;
	}

	FDynamicMeshSelectableRegionTestInputs RegionTestInputs;
	RegionTestInputs.NumSelectables = InModeRenderData.NumSelectables;
	RegionTestInputs.RegionBounds = MakeRegionBounds(InMarqueeQuery.ViewportBounds, VisibilityBuffer.PixelSpace);
	RegionTestInputs.bIncludeOccluded = InMarqueeQuery.bIncludeOccluded;
	if (RegionTestInputs.RegionBounds.Width() <= 0 || RegionTestInputs.RegionBounds.Height() <= 0)
	{
		return;
	}

	if (InMarqueeQuery.ViewportPolygon.IsSet())
	{
		RegionTestInputs.RegionMask = AddDynamicMeshSelectionRegionMaskPass(
			InOutGraphBuilder, RegionTestInputs.RegionBounds, MakeViewPixelPolygon(InMarqueeQuery.ViewportPolygon.GetValue(), VisibilityBuffer.PixelSpace));
	}

	const FDynamicMeshSelectableRegionTestOperation CollectInRegion(
		TInPlaceType<FDynamicMeshSelectableCollectInRegionOperation>(), FDynamicMeshSelectableCollectInRegionOperation{ OutSelectableInRegionMask });
	InModeRenderData.AddSelectableRegionTestPassesFunc(InOutGraphBuilder, RegionTestInputs, CollectInRegion, VisibilityBuffer);
}

static constexpr uint32 NumNearestSelectableBytes = FDynamicMeshSelectableMarkHoveredSelectableCS::NumPickStageWords * sizeof(uint32);
static constexpr uint32 NumSurfaceHitBytes = FDynamicMeshSelectionWriteSurfaceHitCS::NumSurfaceHitWords * sizeof(uint32);
static constexpr int32 MaxPendingSurfaceHitReadbacks = 8;

[[nodiscard]] static TArray<uint64> GetPickedSelectionIDs(const FDynamicMeshSelectableModeData& InModeData, uint32 InNearestSelectableKey)
{
	TArray<uint64> PickedSelectionIDs;
	if (InNearestSelectableKey == FDynamicMeshSelectableMarkHoveredSelectableCS::PickStageClearValue)
	{
		return PickedSelectionIDs;
	}

	const uint32 PickedSelectableIndex = InNearestSelectableKey & FDynamicMeshSelectableMarkHoveredSelectableCS::PickStageSelectableIndexMask;
	check(PickedSelectableIndex < (uint32)InModeData.NumSelectables);
	InModeData.AppendSelectionIDs((int32)PickedSelectableIndex, PickedSelectionIDs);
	return PickedSelectionIDs;
}

static void ReadSurfaceHitWords(FRHIGPUBufferReadback& InOutReadback, TArrayView<uint32, int32> OutSurfaceHitWords)
{
	check(OutSurfaceHitWords.Num() * sizeof(uint32) == NumSurfaceHitBytes);

	FMemory::Memcpy(OutSurfaceHitWords.GetData(), InOutReadback.Lock(NumSurfaceHitBytes), NumSurfaceHitBytes);
	InOutReadback.Unlock();
}

[[nodiscard]] static FRDGBufferRef CreateSurfaceHitBuffer(FRDGBuilder& InOutGraphBuilder)
{
	FRDGBufferDesc SurfaceHitDesc = FRDGBufferDesc::CreateStructuredDesc(sizeof(uint32), FDynamicMeshSelectionWriteSurfaceHitCS::NumSurfaceHitWords);
	SurfaceHitDesc.Usage |= EBufferUsageFlags::SourceCopy;
	return InOutGraphBuilder.CreateBuffer(SurfaceHitDesc, TEXT("DynamicMeshSelection.SurfaceHit"));
}

static void AddMarkHoveredSelectablePass(
	FRDGBuilder& InOutGraphBuilder, FRDGBufferRef InNearestSelectable, int32 InNumSelectables, FRDGBufferRef OutHoverMask)
{
	check(IsInRenderingThread());

	FDynamicMeshSelectableMarkHoveredSelectableCS::FParameters* Parameters =
		InOutGraphBuilder.AllocParameters<FDynamicMeshSelectableMarkHoveredSelectableCS::FParameters>();
	Parameters->NumSelectables = (uint32)InNumSelectables;
	Parameters->NearestSelectable = InOutGraphBuilder.CreateSRV(InNearestSelectable);
	Parameters->OutHoverMask = InOutGraphBuilder.CreateUAV(OutHoverMask);

	TShaderMapRef<FDynamicMeshSelectableMarkHoveredSelectableCS> ComputeShader(GetGlobalShaderMap(GMaxRHIShaderPlatform));
	FComputeShaderUtils::AddPass(
		InOutGraphBuilder, RDG_EVENT_NAME("DynamicMeshSelection.MarkHoveredSelectable"), ComputeShader, Parameters, FIntVector(1, 1, 1));
}

struct FCursorToleranceRegion
{
	FVector2D CursorViewPixelPosition = FVector2D::ZeroVector;
	float ToleranceViewPixels = 0.0f;
	FIntRect ViewPixelBounds;
};

[[nodiscard]] static FCursorToleranceRegion MakeCursorToleranceRegion(
	const FVector2D& InViewportPosition, float InToleranceUnscaledPixels, const FDynamicMeshSelectionPixelSpace& InPixelSpace)
{
	FCursorToleranceRegion Region;
	Region.CursorViewPixelPosition = InPixelSpace.ViewportToViewPixelPosition(InViewportPosition);
	Region.ToleranceViewPixels = InPixelSpace.UnscaledToViewPixels(InToleranceUnscaledPixels);

	const FIntPoint ViewSize = InPixelSpace.ViewRect.Size();
	Region.ViewPixelBounds = FIntRect(
		FMath::Clamp(FMath::FloorToInt32(Region.CursorViewPixelPosition.X - Region.ToleranceViewPixels), 0, ViewSize.X),
		FMath::Clamp(FMath::FloorToInt32(Region.CursorViewPixelPosition.Y - Region.ToleranceViewPixels), 0, ViewSize.Y),
		FMath::Clamp(FMath::FloorToInt32(Region.CursorViewPixelPosition.X + Region.ToleranceViewPixels) + 1, 0, ViewSize.X),
		FMath::Clamp(FMath::FloorToInt32(Region.CursorViewPixelPosition.Y + Region.ToleranceViewPixels) + 1, 0, ViewSize.Y));
	return Region;
}

[[nodiscard]] static FRDGBufferRef AddPickStagePasses(
	FRDGBuilder& InOutGraphBuilder,
	const FDynamicMeshSelectionVisibilityBufferCache& InVisibilityBufferCache,
	const FDynamicMeshSelectableModeData::FRenderData& InModeRenderData,
	const FDynamicMeshSelectionVisibilityBufferCache::FPickQuery& InPickQuery)
{
	check(IsInRenderingThread());

	FRDGBufferDesc NearestSelectableDesc =
		FRDGBufferDesc::CreateStructuredDesc(sizeof(uint32), FDynamicMeshSelectableMarkHoveredSelectableCS::NumPickStageWords);
	NearestSelectableDesc.Usage |= EBufferUsageFlags::SourceCopy;
	FRDGBufferRef NearestSelectable = InOutGraphBuilder.CreateBuffer(NearestSelectableDesc, TEXT("DynamicMeshSelection.NearestSelectable"));
	AddClearUAVPass(
		InOutGraphBuilder, InOutGraphBuilder.CreateUAV(NearestSelectable), FDynamicMeshSelectableMarkHoveredSelectableCS::PickStageClearValue);

	if (!InModeRenderData.AddSelectableRegionTestPassesFunc)
	{
		return NearestSelectable;
	}

	const FDynamicMeshSelectionVisibilityBuffer VisibilityBuffer =
		InVisibilityBufferCache.Register_RenderThread(InOutGraphBuilder, InPickQuery.ViewKey, InModeRenderData);
	if (VisibilityBuffer.IsValid() == false)
	{
		return NearestSelectable;
	}

	const FCursorToleranceRegion ToleranceRegion =
		MakeCursorToleranceRegion(InPickQuery.ViewportPosition, InPickQuery.ToleranceUnscaledPixels, VisibilityBuffer.PixelSpace);

	FDynamicMeshSelectableRegionTestInputs RegionTestInputs;
	RegionTestInputs.NumSelectables = InModeRenderData.NumSelectables;
	RegionTestInputs.RegionBounds = ToleranceRegion.ViewPixelBounds;
	if (RegionTestInputs.RegionBounds.Width() <= 0 || RegionTestInputs.RegionBounds.Height() <= 0)
	{
		return NearestSelectable;
	}

	FDynamicMeshSelectablePickOperation Pick;
	Pick.CursorPosition = FVector2f(ToleranceRegion.CursorViewPixelPosition);
	Pick.TolerancePixels = ToleranceRegion.ToleranceViewPixels;
	Pick.CycleStartSelectableIndex = InPickQuery.CycleStartSelectableIndex;
	if (InPickQuery.PreferredSelectableMask.IsValid() && InPickQuery.PreferredSelectableMask->IsFor(InModeRenderData))
	{
		Pick.PreferredSelectableMask = InPickQuery.PreferredSelectableMask->Register_RenderThread(InOutGraphBuilder);
	}
	Pick.InOutNearestSelectable = NearestSelectable;

	for (const EDynamicMeshSelectablePickStage Stage : { EDynamicMeshSelectablePickStage::FindMinDistance, EDynamicMeshSelectablePickStage::FindNearestSelectable })
	{
		Pick.Stage = Stage;
		const FDynamicMeshSelectableRegionTestOperation PickStage(TInPlaceType<FDynamicMeshSelectablePickOperation>(), Pick);
		InModeRenderData.AddSelectableRegionTestPassesFunc(InOutGraphBuilder, RegionTestInputs, PickStage, VisibilityBuffer);
	}

	return NearestSelectable;
}

[[nodiscard]] static TRefCountPtr<FRDGPooledBuffer> ConvertToExternalBufferOrNull(FRDGBuilder& InOutGraphBuilder, FRDGBufferRef InBuffer)
{
	return InBuffer != nullptr ? InOutGraphBuilder.ConvertToExternalBuffer(InBuffer) : nullptr;
}

[[nodiscard]] static FRDGBufferRef RegisterExternalBufferOrNull(FRDGBuilder& InOutGraphBuilder, const TRefCountPtr<FRDGPooledBuffer>& InBuffer)
{
	return InBuffer.IsValid() ? InOutGraphBuilder.RegisterExternalBuffer(InBuffer) : nullptr;
}

static constexpr float PointPickToleranceUnscaledPixels = 75.0f;
static constexpr float EdgePickToleranceUnscaledPixels = 75.0f;
static constexpr float FacePickToleranceUnscaledPixels = 0.0f;

[[nodiscard]] static float GetPickToleranceUnscaledPixels(EGeometryElementType InElementType)
{
	switch (InElementType)
	{
	case EGeometryElementType::Vertex:
		return PointPickToleranceUnscaledPixels;
	case EGeometryElementType::Edge:
		return EdgePickToleranceUnscaledPixels;
	default:
		return FacePickToleranceUnscaledPixels;
	}
}

[[nodiscard]] static bool CanQueryVisibilityBuffer(
	const FInputDeviceRay& InDeviceRay,
	const FViewCameraState& InCameraState,
	const FDynamicMeshSelectables::FSelectionMode& InSelectionMode)
{
	return InDeviceRay.bHas2D && InCameraState.ViewKey.IsSet()
		&& FDynamicMeshSelectables::IsGPUSupported() && FDynamicMeshSelectables::IsModeSupported(InSelectionMode);
}

[[nodiscard]] static TOptional<TArray<FVector2D>> GetViewportPositions(TConstArrayView<FInputDeviceRay> InDeviceRays)
{
	TArray<FVector2D> ViewportPositions;
	ViewportPositions.Reserve(InDeviceRays.Num());
	for (const FInputDeviceRay& DeviceRay : InDeviceRays)
	{
		if (DeviceRay.bHas2D == false)
		{
			return {};
		}
		ViewportPositions.Add(DeviceRay.ScreenPosition);
	}
	return ViewportPositions;
}

[[nodiscard]] static FDynamicMeshSelectionVisibilityBufferCache::FMarqueeQuery MakeMarqueeQuery(
	const FViewCameraState& InCameraState,
	bool bInIncludeOccluded,
	const TArray<FVector2D>& InViewportPositions)
{
	FDynamicMeshSelectionVisibilityBufferCache::FMarqueeQuery MarqueeQuery;
	MarqueeQuery.ViewKey = InCameraState.ViewKey.Get(0);
	MarqueeQuery.ViewportBounds = FBox2D(InViewportPositions);
	MarqueeQuery.bIncludeOccluded = bInIncludeOccluded;
	return MarqueeQuery;
}

[[nodiscard]] static TOptional<uint32> FindOnlySelectedSelectableIndex(
	const FGeometrySelection& InCurrentSelection,
	const FDynamicMeshSelectables::FSelectionMode& InSelectionMode,
	FDynamicMeshSelectables& InOutSelectables)
{
	if (InCurrentSelection.IsEmpty() || FDynamicMeshSelectables::FSelectionMode(InCurrentSelection) != InSelectionMode)
	{
		return {};
	}

	TOptional<uint32> OnlySelectedSelectableIndex;
	for (const uint64 SelectedElement : InCurrentSelection.Selection)
	{
		const int32 SelectableIndex = InOutSelectables.FindSelectableIndex(InSelectionMode, FGeoSelectionID(SelectedElement));
		if (SelectableIndex < 0)
		{
			continue;
		}
		if (OnlySelectedSelectableIndex.IsSet() && (uint32)SelectableIndex != OnlySelectedSelectableIndex.GetValue())
		{
			return {};
		}
		OnlySelectedSelectableIndex = (uint32)SelectableIndex;
	}

	return OnlySelectedSelectableIndex;
}

} // namespace DynamicMeshSelectionVisibilityBufferCacheLocals

using namespace DynamicMeshSelectionVisibilityBufferCacheLocals;

TOptional<FDynamicMeshSelectionVisibilityBufferCache::FMarqueeQuery> FDynamicMeshSelectionVisibilityBufferCache::FMarqueeQuery::MakeRectangle(
	const FInputDeviceRay& InStartDeviceRay,
	const FInputDeviceRay& InEndDeviceRay,
	const FViewCameraState& InCameraState,
	bool bInIncludeOccluded)
{
	const FInputDeviceRay CornerDeviceRays[] = { InStartDeviceRay, InEndDeviceRay };
	const TOptional<TArray<FVector2D>> ViewportPositions = GetViewportPositions(CornerDeviceRays);
	if (ViewportPositions.IsSet() == false)
	{
		return {};
	}

	return MakeMarqueeQuery(InCameraState, bInIncludeOccluded, ViewportPositions.GetValue());
}

TOptional<FDynamicMeshSelectionVisibilityBufferCache::FMarqueeQuery> FDynamicMeshSelectionVisibilityBufferCache::FMarqueeQuery::MakePolyLasso(
	TConstArrayView<FInputDeviceRay> InDeviceRays,
	const FViewCameraState& InCameraState,
	bool bInIncludeOccluded)
{
	TOptional<TArray<FVector2D>> ViewportPositions = GetViewportPositions(InDeviceRays);
	if (ViewportPositions.IsSet() == false)
	{
		return {};
	}

	FMarqueeQuery MarqueeQuery = MakeMarqueeQuery(InCameraState, bInIncludeOccluded, ViewportPositions.GetValue());
	MarqueeQuery.ViewportPolygon = MoveTemp(ViewportPositions.GetValue());
	return MarqueeQuery;
}

TOptional<FDynamicMeshSelectionVisibilityBufferCache::FPickQuery> FDynamicMeshSelectionVisibilityBufferCache::FPickQuery::Make(
	const FInputDeviceRay& InDeviceRay,
	const FViewCameraState& InCameraState,
	const FGeometrySelection& InCurrentSelection,
	const FDynamicMeshSelectables::FSelectionMode& InSelectionMode,
	FDynamicMeshSelectables& InOutSelectables,
	EGeometrySelectionChangeType InChangeType)
{
	if (CanQueryVisibilityBuffer(InDeviceRay, InCameraState, InSelectionMode) == false)
	{
		return {};
	}

	FPickQuery PickQuery;
	PickQuery.ViewKey = InCameraState.ViewKey.GetValue();
	PickQuery.ViewportPosition = InDeviceRay.ScreenPosition;
	PickQuery.ToleranceUnscaledPixels = GetPickToleranceUnscaledPixels(InSelectionMode.ElementType);
	if (InChangeType == EGeometrySelectionChangeType::Remove)
	{
		PickQuery.PreferredSelectableMask = InOutSelectables.MakeMask(InCurrentSelection);
	}
	else
	{
		PickQuery.CycleStartSelectableIndex = FindOnlySelectedSelectableIndex(InCurrentSelection, InSelectionMode, InOutSelectables);
	}

	return PickQuery;
}

TOptional<FDynamicMeshSelectionVisibilityBufferCache::FSurfaceHitQuery> FDynamicMeshSelectionVisibilityBufferCache::FSurfaceHitQuery::Make(
	const FInputDeviceRay& InDeviceRay,
	const FViewCameraState& InCameraState,
	const FDynamicMeshSelectables::FSelectionMode& InSelectionMode)
{
	if (CanQueryVisibilityBuffer(InDeviceRay, InCameraState, InSelectionMode) == false)
	{
		return {};
	}

	FSurfaceHitQuery SurfaceHitQuery;
	SurfaceHitQuery.ViewKey = InCameraState.ViewKey.GetValue();
	SurfaceHitQuery.ViewportPosition = InDeviceRay.ScreenPosition;
	SurfaceHitQuery.WorldRay = InDeviceRay.WorldRay;
	SurfaceHitQuery.ToleranceUnscaledPixels = GetPickToleranceUnscaledPixels(InSelectionMode.ElementType);

	return SurfaceHitQuery;
}

void FDynamicMeshSelectionVisibilityBufferCache::Reset()
{
	check(IsInGameThread());

	ENQUEUE_RENDER_COMMAND(DynamicMeshSelectionResetVisibilityBufferCache)(
		[Cache = AsShared()](FRHICommandListImmediate&)
		{
			Cache->VisibilityBufferPerViewKey.Reset();
			Cache->SurfaceHitReadbacks_RenderThread.Reset();

			FScopeLock Lock(&Cache->LatestSurfaceHitLock);
			Cache->LatestSurfaceHitResultPerViewKey.Reset();
		});
}

void FDynamicMeshSelectionVisibilityBufferCache::Store_RenderThread(
	FRDGBuilder& InOutGraphBuilder,
	uint32 InViewKey,
	const FDynamicMeshSelectableModeData::FRenderData& InModeRenderData,
	const FDynamicMeshSelectionVisibilityBuffer& InVisibilityBuffer)
{
	check(IsInRenderingThread());

	if (InViewKey == 0 || InVisibilityBuffer.IsValid() == false)
	{
		return;
	}

	FCachedVisibilityBuffer& Cached = VisibilityBufferPerViewKey.FindOrAdd(InViewKey);
	Cached.ModeSerial = InModeRenderData.Serial;
	Cached.TriangleIndex = InOutGraphBuilder.ConvertToExternalTexture(InVisibilityBuffer.TriangleIndex);
	Cached.VertexPositionsPerTriangleCorner = InOutGraphBuilder.ConvertToExternalBuffer(InVisibilityBuffer.VertexPositionsPerTriangleCorner);
	Cached.VertexPositionPerPoint = ConvertToExternalBufferOrNull(InOutGraphBuilder, InVisibilityBuffer.VertexPositionPerPoint);
	Cached.VertexPositionPairPerLine = ConvertToExternalBufferOrNull(InOutGraphBuilder, InVisibilityBuffer.VertexPositionPairPerLine);
	Cached.FrontFacingPointMask = ConvertToExternalBufferOrNull(InOutGraphBuilder, InVisibilityBuffer.FrontFacingPointMask);
	Cached.FrontFacingLineMask = ConvertToExternalBufferOrNull(InOutGraphBuilder, InVisibilityBuffer.FrontFacingLineMask);
	Cached.FrontFacingFaceMask = ConvertToExternalBufferOrNull(InOutGraphBuilder, InVisibilityBuffer.FrontFacingFaceMask);
	Cached.LocalToWorld = InVisibilityBuffer.LocalToWorld;
	Cached.LocalToClip = InVisibilityBuffer.LocalToClip;
	Cached.LocalViewOrigin = InVisibilityBuffer.LocalViewOrigin;
	Cached.LocalViewDirection = InVisibilityBuffer.LocalViewDirection;
	Cached.bPerspective = InVisibilityBuffer.bPerspective;
	Cached.bShowBackFaces = InVisibilityBuffer.bShowBackFaces;
	Cached.PixelSpace = InVisibilityBuffer.PixelSpace;
}

FDynamicMeshSelectionVisibilityBuffer FDynamicMeshSelectionVisibilityBufferCache::Register_RenderThread(
	FRDGBuilder& InOutGraphBuilder, uint32 InViewKey, const FDynamicMeshSelectableModeData::FRenderData& InModeRenderData) const
{
	check(IsInRenderingThread());

	FDynamicMeshSelectionVisibilityBuffer Result;

	const FCachedVisibilityBuffer* Cached = VisibilityBufferPerViewKey.Find(InViewKey);
	if (Cached == nullptr || Cached->ModeSerial != InModeRenderData.Serial)
	{
		return Result;
	}

	Result.TriangleIndex = InOutGraphBuilder.RegisterExternalTexture(Cached->TriangleIndex);
	Result.VertexPositionsPerTriangleCorner = InOutGraphBuilder.RegisterExternalBuffer(Cached->VertexPositionsPerTriangleCorner);
	Result.VertexPositionPerPoint = RegisterExternalBufferOrNull(InOutGraphBuilder, Cached->VertexPositionPerPoint);
	Result.VertexPositionPairPerLine = RegisterExternalBufferOrNull(InOutGraphBuilder, Cached->VertexPositionPairPerLine);
	Result.FrontFacingPointMask = RegisterExternalBufferOrNull(InOutGraphBuilder, Cached->FrontFacingPointMask);
	Result.FrontFacingLineMask = RegisterExternalBufferOrNull(InOutGraphBuilder, Cached->FrontFacingLineMask);
	Result.FrontFacingFaceMask = RegisterExternalBufferOrNull(InOutGraphBuilder, Cached->FrontFacingFaceMask);
	Result.LocalToWorld = Cached->LocalToWorld;
	Result.LocalToClip = Cached->LocalToClip;
	Result.LocalViewOrigin = Cached->LocalViewOrigin;
	Result.LocalViewDirection = Cached->LocalViewDirection;
	Result.bPerspective = Cached->bPerspective;
	Result.bShowBackFaces = Cached->bShowBackFaces;
	Result.PixelSpace = Cached->PixelSpace;
	return Result;
}

TArray<uint64> FDynamicMeshSelectionVisibilityBufferCache::QueryMarquee(
	const FDynamicMeshSelectableModeData& InModeData,
	const FMarqueeQuery& InMarqueeQuery) const
{
	check(IsInGameThread());
	check(InModeData.SelectionIDPerSelectable.Num() == InModeData.NumSelectables);

	TArray<uint64> EncodedSelectionIDs;

	if (IsMarqueeRegionValid(InMarqueeQuery) == false)
	{
		return EncodedSelectionIDs;
	}

	const FDynamicMeshSelectableBitMaskGPURef SelectableInRegionMask = MakeMarqueeMask(InModeData, InMarqueeQuery);

	TArray<uint32> Words;
	Words.SetNumZeroed(SelectableInRegionMask->NumWords());

	ENQUEUE_RENDER_COMMAND(DynamicMeshSelectionQueryMarquee)(
		[SelectableInRegionMask, &Words](FRHICommandListImmediate& InOutRHICmdList)
		{
			const uint32 NumBytes = (uint32)Words.Num() * sizeof(uint32);
			FRHIGPUBufferReadback Readback(TEXT("DynamicMeshSelection.MarqueeReadback"));
			{
				FRDGBuilder GraphBuilder(InOutRHICmdList);
				AddEnqueueCopyPass(GraphBuilder, &Readback, SelectableInRegionMask->Register_RenderThread(GraphBuilder), NumBytes);
				GraphBuilder.Execute();
			}

			InOutRHICmdList.SubmitAndBlockUntilGPUIdle();

			const void* ReadbackData = Readback.Lock(NumBytes);
			FMemory::Memcpy(Words.GetData(), ReadbackData, NumBytes);
			Readback.Unlock();
		});

	FlushRenderingCommands();

	for (int32 WordIndex = 0; WordIndex < Words.Num(); ++WordIndex)
	{
		uint32 Word = Words[WordIndex];
		while (Word != 0u)
		{
			const int32 SelectableIndex = WordIndex * 32 + (int32)FMath::CountTrailingZeros(Word);
			Word &= Word - 1u;
			if (SelectableIndex < InModeData.NumSelectables)
			{
				InModeData.AppendSelectionIDs(SelectableIndex, EncodedSelectionIDs);
			}
		}
	}

	return EncodedSelectionIDs;
}

FDynamicMeshSelectableBitMaskGPURef FDynamicMeshSelectionVisibilityBufferCache::MakeMarqueeMask(
	const FDynamicMeshSelectableModeData& InModeData,
	const FMarqueeQuery& InMarqueeQuery) const
{
	check(IsInGameThread());

	FDynamicMeshSelectableBitMaskGPURef Mask = MakeShared<FDynamicMeshSelectableBitMaskGPU, ESPMode::ThreadSafe>(InModeData);

	ENQUEUE_RENDER_COMMAND(DynamicMeshSelectionMakeMarqueeMask)(
		[Cache = AsShared(), ModeRenderData = InModeData.RenderData, MarqueeQuery = InMarqueeQuery,
			bRegionValid = IsMarqueeRegionValid(InMarqueeQuery), Mask](FRHICommandListImmediate& InOutRHICmdList)
		{
			FRDGBuilder GraphBuilder(InOutRHICmdList);

			FRDGBufferRef SelectableInRegionMask = Mask->AllocateForFill_RenderThread(GraphBuilder);
			AddClearUAVPass(GraphBuilder, GraphBuilder.CreateUAV(SelectableInRegionMask), 0u);

			if (bRegionValid)
			{
				AddMarqueePasses(GraphBuilder, *Cache, *ModeRenderData, MarqueeQuery, SelectableInRegionMask);
			}

			GraphBuilder.Execute();
		});

	return Mask;
}

TArray<uint64> FDynamicMeshSelectionVisibilityBufferCache::QueryPick(
	const FDynamicMeshSelectableModeData& InModeData,
	const FPickQuery& InPickQuery) const
{
	check(IsInGameThread());
	check(InModeData.SelectionIDPerSelectable.Num() == InModeData.NumSelectables);

	uint32 NearestSelectableKey = FDynamicMeshSelectableMarkHoveredSelectableCS::PickStageClearValue;

	ENQUEUE_RENDER_COMMAND(DynamicMeshSelectionQueryPick)(
		[Cache = AsShared(), ModeRenderData = InModeData.RenderData, PickQuery = InPickQuery, &NearestSelectableKey](
			FRHICommandListImmediate& InOutRHICmdList)
		{
			FRHIGPUBufferReadback Readback(TEXT("DynamicMeshSelection.PickReadback"));
			{
				FRDGBuilder GraphBuilder(InOutRHICmdList);

				FRDGBufferRef NearestSelectable = AddPickStagePasses(GraphBuilder, *Cache, *ModeRenderData, PickQuery);
				AddEnqueueCopyPass(GraphBuilder, &Readback, NearestSelectable, NumNearestSelectableBytes);

				GraphBuilder.Execute();
			}

			InOutRHICmdList.SubmitAndBlockUntilGPUIdle();

			uint32 NearestSelectableWords[FDynamicMeshSelectableMarkHoveredSelectableCS::NumPickStageWords];
			FMemory::Memcpy(NearestSelectableWords, Readback.Lock(NumNearestSelectableBytes), NumNearestSelectableBytes);
			Readback.Unlock();
			NearestSelectableKey = NearestSelectableWords[FDynamicMeshSelectableMarkHoveredSelectableCS::NearestSelectableWord];
		});

	FlushRenderingCommands();

	return GetPickedSelectionIDs(InModeData, NearestSelectableKey);
}

FDynamicMeshSelectableBitMaskGPURef FDynamicMeshSelectionVisibilityBufferCache::MakeHoverMask(
	const FDynamicMeshSelectableModeData& InModeData,
	const FPickQuery& InPickQuery) const
{
	check(IsInGameThread());

	FDynamicMeshSelectableBitMaskGPURef HoverMask = MakeShared<FDynamicMeshSelectableBitMaskGPU, ESPMode::ThreadSafe>(InModeData);

	ENQUEUE_RENDER_COMMAND(DynamicMeshSelectionMakeHoverMask)(
		[Cache = AsShared(), ModeRenderData = InModeData.RenderData, PickQuery = InPickQuery, HoverMask](
			FRHICommandListImmediate& InOutRHICmdList)
		{
			FRDGBuilder GraphBuilder(InOutRHICmdList);

			FRDGBufferRef NearestSelectable = AddPickStagePasses(GraphBuilder, *Cache, *ModeRenderData, PickQuery);
			FRDGBufferRef HoverMaskBuffer = HoverMask->AllocateForFill_RenderThread(GraphBuilder);
			AddClearUAVPass(GraphBuilder, GraphBuilder.CreateUAV(HoverMaskBuffer), 0u);
			AddMarkHoveredSelectablePass(GraphBuilder, NearestSelectable, ModeRenderData->NumSelectables, HoverMaskBuffer);

			GraphBuilder.Execute();
		});

	return HoverMask;
}

TOptional<FDynamicMeshSelectionVisibilityBufferCache::FSurfaceHit> FDynamicMeshSelectionVisibilityBufferCache::DecodeSurfaceHit(
	const FDynamicMeshSelectableModeData& InModeData, const FSurfaceHitResult& InSurfaceHitResult)
{
	const uint32 TriangleIndex = InSurfaceHitResult.Words[FDynamicMeshSelectionWriteSurfaceHitCS::TriangleWord];
	if (InSurfaceHitResult.ModeSerial != InModeData.Serial || TriangleIndex == FDynamicMeshSelectionWriteSurfaceHitCS::NoSurfaceHit)
	{
		return {};
	}

	FVector3f LocalPosition;
	FMemory::Memcpy(&LocalPosition, &InSurfaceHitResult.Words[FDynamicMeshSelectionWriteSurfaceHitCS::LocalPositionWord], sizeof(FVector3f));

	const FSurfaceHitSnapshot& Snapshot = InSurfaceHitResult.Snapshot;
	const FVector WorldPosition(Snapshot.LocalToWorld.TransformPosition(FVector(LocalPosition)));

	FSurfaceHit SurfaceHit;
	SurfaceHit.TriangleIndex = TriangleIndex;
	SurfaceHit.HitDepth = Snapshot.WorldRay.GetParameter(WorldPosition);
	return SurfaceHit;
}

FDynamicMeshSelectionVisibilityBufferCache::FSurfaceHitSnapshot FDynamicMeshSelectionVisibilityBufferCache::AddSurfaceHitPasses_RenderThread(
	FRDGBuilder& InOutGraphBuilder,
	const FDynamicMeshSelectableModeData::FRenderData& InModeRenderData,
	const FSurfaceHitQuery& InSurfaceHitQuery,
	FRDGBufferRef OutSurfaceHit) const
{
	check(IsInRenderingThread());

	FSurfaceHitSnapshot Snapshot;
	Snapshot.WorldRay = InSurfaceHitQuery.WorldRay;

	AddClearUAVPass(InOutGraphBuilder, InOutGraphBuilder.CreateUAV(OutSurfaceHit), FDynamicMeshSelectionWriteSurfaceHitCS::NoSurfaceHit);

	const FDynamicMeshSelectionVisibilityBuffer VisibilityBuffer = Register_RenderThread(InOutGraphBuilder, InSurfaceHitQuery.ViewKey, InModeRenderData);
	if (VisibilityBuffer.IsValid() == false)
	{
		return Snapshot;
	}
	Snapshot.LocalToWorld = VisibilityBuffer.LocalToWorld;

	const FCursorToleranceRegion ToleranceRegion =
		MakeCursorToleranceRegion(InSurfaceHitQuery.ViewportPosition, InSurfaceHitQuery.ToleranceUnscaledPixels, VisibilityBuffer.PixelSpace);
	const FIntPoint ViewSize = VisibilityBuffer.PixelSpace.ViewRect.Size();
	const FIntRect SearchRect = ToleranceRegion.ViewPixelBounds;
	if (SearchRect.Width() <= 0 || SearchRect.Height() <= 0)
	{
		return Snapshot;
	}

	FRDGBufferRef NearestSurface = InOutGraphBuilder.CreateBuffer(
		FRDGBufferDesc::CreateStructuredDesc(sizeof(uint32), FDynamicMeshSelectionFindNearestSurfaceDistanceCS::NumNearestSurfaceWords),
		TEXT("DynamicMeshSelection.NearestSurface"));
	AddClearUAVPass(InOutGraphBuilder, InOutGraphBuilder.CreateUAV(NearestSurface), FDynamicMeshSelectionFindNearestSurfaceDistanceCS::NoNearestSurface);

	FDynamicMeshSelectionSurfaceSearchParameters SearchParameters;
	SearchParameters.SearchMin = SearchRect.Min;
	SearchParameters.SearchSize = SearchRect.Size();
	SearchParameters.CursorPosition = FVector2f(ToleranceRegion.CursorViewPixelPosition);
	SearchParameters.TolerancePixels = ToleranceRegion.ToleranceViewPixels;
	SearchParameters.VisibilityTriangleIndex = VisibilityBuffer.TriangleIndex;
	SearchParameters.InOutNearestSurface = InOutGraphBuilder.CreateUAV(NearestSurface);

	const FIntVector SearchGroupCount =
		FComputeShaderUtils::GetGroupCount(SearchRect.Size(), (int32)FDynamicMeshSelectionFindNearestSurfaceDistanceCS::ThreadGroupSize);

	FDynamicMeshSelectionSurfaceSearchParameters* DistanceParameters = InOutGraphBuilder.AllocParameters<FDynamicMeshSelectionSurfaceSearchParameters>();
	*DistanceParameters = SearchParameters;
	TShaderMapRef<FDynamicMeshSelectionFindNearestSurfaceDistanceCS> DistanceShader(GetGlobalShaderMap(GMaxRHIShaderPlatform));
	FComputeShaderUtils::AddPass(
		InOutGraphBuilder, RDG_EVENT_NAME("DynamicMeshSelection.FindNearestSurfaceDistance"), DistanceShader, DistanceParameters, SearchGroupCount);

	FDynamicMeshSelectionSurfaceSearchParameters* PixelParameters = InOutGraphBuilder.AllocParameters<FDynamicMeshSelectionSurfaceSearchParameters>();
	*PixelParameters = SearchParameters;
	TShaderMapRef<FDynamicMeshSelectionFindNearestSurfacePixelCS> PixelShader(GetGlobalShaderMap(GMaxRHIShaderPlatform));
	FComputeShaderUtils::AddPass(
		InOutGraphBuilder, RDG_EVENT_NAME("DynamicMeshSelection.FindNearestSurfacePixel"), PixelShader, PixelParameters, SearchGroupCount);

	FDynamicMeshSelectionWriteSurfaceHitCS::FParameters* WriteParameters =
		InOutGraphBuilder.AllocParameters<FDynamicMeshSelectionWriteSurfaceHitCS::FParameters>();
	WriteParameters->SearchMin = SearchRect.Min;
	WriteParameters->SearchSize = SearchRect.Size();
	WriteParameters->ClipToLocal = FMatrix44f(FMatrix(VisibilityBuffer.LocalToClip).Inverse());
	WriteParameters->ViewSize = FVector2f(ViewSize);
	WriteParameters->VisibilityTriangleIndex = VisibilityBuffer.TriangleIndex;
	WriteParameters->VertexPositionsPerTriangleCorner = InOutGraphBuilder.CreateSRV(VisibilityBuffer.VertexPositionsPerTriangleCorner, PF_R32_FLOAT);
	WriteParameters->NearestSurface = InOutGraphBuilder.CreateSRV(NearestSurface);
	WriteParameters->OutSurfaceHit = InOutGraphBuilder.CreateUAV(OutSurfaceHit);
	TShaderMapRef<FDynamicMeshSelectionWriteSurfaceHitCS> WriteShader(GetGlobalShaderMap(GMaxRHIShaderPlatform));
	FComputeShaderUtils::AddPass(
		InOutGraphBuilder, RDG_EVENT_NAME("DynamicMeshSelection.WriteSurfaceHit"), WriteShader, WriteParameters, FIntVector(1, 1, 1));

	return Snapshot;
}

TOptional<FDynamicMeshSelectionVisibilityBufferCache::FSurfaceHit> FDynamicMeshSelectionVisibilityBufferCache::QuerySurfaceHitAsync(
	const FDynamicMeshSelectableModeData& InModeData,
	const FSurfaceHitQuery& InSurfaceHitQuery)
{
	check(IsInGameThread());

	const uint32 ModeSerial = InModeData.Serial;
	const bool bAlreadyRequestedThisFrame = LastSurfaceHitRequestFrame == GFrameCounter
		&& LastSurfaceHitRequestModeSerial == ModeSerial && LastSurfaceHitRequestQuery == InSurfaceHitQuery;
	if (bAlreadyRequestedThisFrame == false)
	{
		LastSurfaceHitRequestFrame = GFrameCounter;
		LastSurfaceHitRequestModeSerial = ModeSerial;
		LastSurfaceHitRequestQuery = InSurfaceHitQuery;

		ENQUEUE_RENDER_COMMAND(DynamicMeshSelectionQuerySurfaceHitAsync)(
			[Cache = AsShared(), ModeRenderData = InModeData.RenderData, SurfaceHitQuery = InSurfaceHitQuery](
				FRHICommandListImmediate& InOutRHICmdList)
			{
				if (Cache->SurfaceHitReadbacks_RenderThread.Num() >= MaxPendingSurfaceHitReadbacks)
				{
					return;
				}

				FSurfaceHitReadback SurfaceHitReadback;
				SurfaceHitReadback.Readback = MakeUnique<FRHIGPUBufferReadback>(TEXT("DynamicMeshSelection.SurfaceHitReadback"));
				SurfaceHitReadback.ViewKey = SurfaceHitQuery.ViewKey;
				SurfaceHitReadback.Result.ModeSerial = ModeRenderData->Serial;
				{
					FRDGBuilder GraphBuilder(InOutRHICmdList);

					FRDGBufferRef SurfaceHit = CreateSurfaceHitBuffer(GraphBuilder);
					SurfaceHitReadback.Result.Snapshot = Cache->AddSurfaceHitPasses_RenderThread(GraphBuilder, *ModeRenderData, SurfaceHitQuery, SurfaceHit);
					AddEnqueueCopyPass(GraphBuilder, SurfaceHitReadback.Readback.Get(), SurfaceHit, NumSurfaceHitBytes);

					GraphBuilder.Execute();
				}
				Cache->SurfaceHitReadbacks_RenderThread.Add(MoveTemp(SurfaceHitReadback));
			});
	}

	FSurfaceHitResult LatestSurfaceHitResult;
	{
		FScopeLock Lock(&LatestSurfaceHitLock);
		const FSurfaceHitResult* Found = LatestSurfaceHitResultPerViewKey.Find(InSurfaceHitQuery.ViewKey);
		if (Found == nullptr)
		{
			return {};
		}
		LatestSurfaceHitResult = *Found;
	}

	return DecodeSurfaceHit(InModeData, LatestSurfaceHitResult);
}

void FDynamicMeshSelectionVisibilityBufferCache::PollSurfaceHitReadbacks_RenderThread()
{
	check(IsInRenderingThread());

	while (SurfaceHitReadbacks_RenderThread.Num() > 0 && SurfaceHitReadbacks_RenderThread[0].Readback->IsReady())
	{
		const FSurfaceHitReadback& OldestReadback = SurfaceHitReadbacks_RenderThread[0];

		FSurfaceHitResult SurfaceHitResult = OldestReadback.Result;
		ReadSurfaceHitWords(*OldestReadback.Readback, MakeArrayView(SurfaceHitResult.Words));
		{
			FScopeLock Lock(&LatestSurfaceHitLock);
			LatestSurfaceHitResultPerViewKey.Add(OldestReadback.ViewKey, SurfaceHitResult);
		}

		SurfaceHitReadbacks_RenderThread.RemoveAt(0);
	}
}

} // namespace UE::Geometry
