// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Array.h"
#include "Containers/ArrayView.h"
#include "Containers/Map.h"
#include "HAL/CriticalSection.h"
#include "InputState.h"
#include "Math/Box2D.h"
#include "Math/Matrix.h"
#include "Math/NumericLimits.h"
#include "Math/Ray.h"
#include "Math/Vector.h"
#include "Math/Vector2D.h"
#include "MeshModelingToolsetShaders/Selection/DynamicMeshSelectableShaders.h"
#include "Misc/Optional.h"
#include "RenderGraphFwd.h"
#include "RenderGraphResources.h"
#include "RendererInterface.h"
#include "RHIGPUReadback.h"
#include "Selection/DynamicMeshSelectables.h"
#include "Selection/DynamicMeshSelectionPixelSpace.h"
#include "Selection/DynamicMeshSelectionTriangleVisibilityPass.h"
#include "Selections/GeometrySelection.h"
#include "Templates/RefCounting.h"
#include "Templates/SharedPointer.h"
#include "Templates/UniquePtr.h"

struct FViewCameraState;

namespace UE::Geometry
{

class FDynamicMeshSelectionVisibilityBufferCache
	: public TSharedFromThis<FDynamicMeshSelectionVisibilityBufferCache, ESPMode::ThreadSafe>
{
public:
	struct FMarqueeQuery
	{
		[[nodiscard]] static TOptional<FMarqueeQuery> MakeRectangle(
			const FInputDeviceRay& InStartDeviceRay,
			const FInputDeviceRay& InEndDeviceRay,
			const FViewCameraState& InCameraState,
			bool bInIncludeOccluded);

		[[nodiscard]] static TOptional<FMarqueeQuery> MakePolyLasso(
			TConstArrayView<FInputDeviceRay> InDeviceRays,
			const FViewCameraState& InCameraState,
			bool bInIncludeOccluded);

		uint32 ViewKey = 0;

		FBox2D ViewportBounds = FBox2D(ForceInit);
		TOptional<TArray<FVector2D>> ViewportPolygon;

		bool bIncludeOccluded = false;
	};

	struct FPickQuery
	{
		[[nodiscard]] static TOptional<FPickQuery> Make(
			const FInputDeviceRay& InDeviceRay,
			const FViewCameraState& InCameraState,
			const FGeometrySelection& InCurrentSelection,
			const FDynamicMeshSelectables::FSelectionMode& InSelectionMode,
			FDynamicMeshSelectables& InOutSelectables,
			EGeometrySelectionChangeType InChangeType);

		uint32 ViewKey = 0;

		FVector2D ViewportPosition = FVector2D::ZeroVector;
		float ToleranceUnscaledPixels = 0.0f;

		TOptional<uint32> CycleStartSelectableIndex;
		FDynamicMeshSelectableBitMaskGPUPtr PreferredSelectableMask;
	};

	struct FSurfaceHitQuery
	{
		[[nodiscard]] static TOptional<FSurfaceHitQuery> Make(
			const FInputDeviceRay& InDeviceRay,
			const FViewCameraState& InCameraState,
			const FDynamicMeshSelectables::FSelectionMode& InSelectionMode);

		uint32 ViewKey = 0;

		FVector2D ViewportPosition = FVector2D::ZeroVector;
		FRay3d WorldRay;
		float ToleranceUnscaledPixels = 0.0f;

		bool operator==(const FSurfaceHitQuery&) const = default;
	};

	struct FSurfaceHit
	{
		uint32 TriangleIndex = 0;
		double HitDepth = 0.0;
	};

	void Reset();

	void Store_RenderThread(
		FRDGBuilder& InOutGraphBuilder,
		uint32 InViewKey,
		const FDynamicMeshSelectableModeData::FRenderData& InModeRenderData,
		const FDynamicMeshSelectionVisibilityBuffer& InVisibilityBuffer);

	FDynamicMeshSelectionVisibilityBuffer Register_RenderThread(
		FRDGBuilder& InOutGraphBuilder, uint32 InViewKey, const FDynamicMeshSelectableModeData::FRenderData& InModeRenderData) const;

	TArray<uint64> QueryMarquee(
		const FDynamicMeshSelectableModeData& InModeData,
		const FMarqueeQuery& InMarqueeQuery) const;

	FDynamicMeshSelectableBitMaskGPURef MakeMarqueeMask(
		const FDynamicMeshSelectableModeData& InModeData,
		const FMarqueeQuery& InMarqueeQuery) const;

	TArray<uint64> QueryPick(
		const FDynamicMeshSelectableModeData& InModeData,
		const FPickQuery& InPickQuery) const;

	FDynamicMeshSelectableBitMaskGPURef MakeHoverMask(
		const FDynamicMeshSelectableModeData& InModeData,
		const FPickQuery& InPickQuery) const;

	TOptional<FSurfaceHit> QuerySurfaceHitAsync(
		const FDynamicMeshSelectableModeData& InModeData,
		const FSurfaceHitQuery& InSurfaceHitQuery);

	void PollSurfaceHitReadbacks_RenderThread();

private:
	struct FSurfaceHitSnapshot
	{
		FRay3d WorldRay;
		FMatrix LocalToWorld = FMatrix::Identity;
	};

	struct FSurfaceHitResult
	{
		uint32 ModeSerial = 0;
		uint32 Words[FDynamicMeshSelectionWriteSurfaceHitCS::NumSurfaceHitWords] = {};
		FSurfaceHitSnapshot Snapshot;
	};

	static TOptional<FSurfaceHit> DecodeSurfaceHit(const FDynamicMeshSelectableModeData& InModeData, const FSurfaceHitResult& InSurfaceHitResult);

	FSurfaceHitSnapshot AddSurfaceHitPasses_RenderThread(
		FRDGBuilder& InOutGraphBuilder,
		const FDynamicMeshSelectableModeData::FRenderData& InModeRenderData,
		const FSurfaceHitQuery& InSurfaceHitQuery,
		FRDGBufferRef OutSurfaceHit) const;

	struct FSurfaceHitReadback
	{
		TUniquePtr<FRHIGPUBufferReadback> Readback;
		uint32 ViewKey = 0;
		FSurfaceHitResult Result;
	};

	struct FCachedVisibilityBuffer
	{
		uint32 ModeSerial = 0;

		TRefCountPtr<IPooledRenderTarget> TriangleIndex;
		TRefCountPtr<FRDGPooledBuffer> VertexPositionsPerTriangleCorner;
		TRefCountPtr<FRDGPooledBuffer> VertexPositionPerPoint;
		TRefCountPtr<FRDGPooledBuffer> VertexPositionPairPerLine;

		TRefCountPtr<FRDGPooledBuffer> FrontFacingPointMask;
		TRefCountPtr<FRDGPooledBuffer> FrontFacingLineMask;
		TRefCountPtr<FRDGPooledBuffer> FrontFacingFaceMask;

		FMatrix LocalToWorld = FMatrix::Identity;
		FMatrix44f LocalToClip = FMatrix44f::Identity;

		FVector3f LocalViewOrigin = FVector3f::ZeroVector;
		FVector3f LocalViewDirection = FVector3f::ForwardVector;
		bool bPerspective = true;
		bool bShowBackFaces = true;

		FDynamicMeshSelectionPixelSpace PixelSpace;
	};

	TMap<uint32, FCachedVisibilityBuffer> VisibilityBufferPerViewKey;

	uint64 LastSurfaceHitRequestFrame = TNumericLimits<uint64>::Max();
	uint32 LastSurfaceHitRequestModeSerial = 0;
	FSurfaceHitQuery LastSurfaceHitRequestQuery;

	FCriticalSection LatestSurfaceHitLock;
	TMap<uint32, FSurfaceHitResult> LatestSurfaceHitResultPerViewKey;

	TArray<FSurfaceHitReadback> SurfaceHitReadbacks_RenderThread;
};

using FDynamicMeshSelectionVisibilityBufferCacheRef = TSharedRef<FDynamicMeshSelectionVisibilityBufferCache, ESPMode::ThreadSafe>;
using FDynamicMeshSelectionVisibilityBufferCachePtr = TSharedPtr<FDynamicMeshSelectionVisibilityBufferCache, ESPMode::ThreadSafe>;

} // namespace UE::Geometry
