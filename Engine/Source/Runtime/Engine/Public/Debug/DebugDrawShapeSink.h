// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Features/IModularFeature.h"
#include "HAL/Platform.h"
#include "Math/Color.h"
#include "Math/Vector.h"

namespace UE::DebugDraw
{
	/**
	 * Shared bounds for UE.DebugDraw.SphereMaxSides UI controls AND for callers that thread a per-frame segment count into the sink.
	 * Single source so UI sliders and call-site constants cannot drift.
	 * Reused by VLog dispatch (RingSegmentsRequested in VisualLoggerRenderingActorBase.cpp) and the RewindDebugger UI sliders.
	 * Floor matches MinCircleSides in DebugDrawModule.cpp (below this, the sphere wireframe collapses to a degenerate primitive).
	 * Ceiling is the highest segment count a caller benefits from in practice; above it cost grows quadratically with negligible visual change at typical viewing distances.
	 */
	inline constexpr int32 SphereMaxSidesUserFloor = 4;
	inline constexpr int32 SphereMaxSidesUserCeiling = 24;
}

/**
 * Sink that forwards legacy DrawDebug* calls to the UE::DebugDraw::* shader-pipeline path.
 *
 * Runtime/Engine cannot depend on the DebugDraw plugin per UBT rules, so DrawDebugHelpers.cpp talks to this interface
 * through IModularFeatures and the DebugDraw plugin registers the concrete implementation at engine init.
 *
 * Each DrawDebug<Shape> function that can be migrated gets a method here; phases extend the surface incrementally.
 * Default no-op bodies mean a plugin that ships an older sink does not break the build when new methods are added.
 *
 * Fast-path contract (enforced by DrawDebugHelpers.cpp before dispatch): the caller is not on a dedicated server,
 * bPersistentLines is false, LifeTime is <= 0, and DrawDebugHelpers.UseShaderPipeline is on. The sink can assume
 * a one-shot, single-frame submission and forward straight to UE::DebugDraw::*.
 *
 * DepthPriority is passed as uint8 (SDPG_World / SDPG_Foreground) so this header stays free of any DebugDraw plugin types.
 * The plugin-side implementation maps SDPG_Foreground to AlwaysOnTop and everything else to WorldDepth.
 */
class IDebugDrawShapeSink : public IModularFeature
{
public:
	/** Name used to register / query implementations through IModularFeatures. */
	static FName GetModularFeatureName()
	{
		static const FName FeatureName(TEXT("DebugDrawShapeSink"));
		return FeatureName;
	}

	virtual ~IDebugDrawShapeSink() = default;

	/** World-space line. Thickness 0 produces a hairline; > 0 is world units (cm). */
	virtual void DrawLine(const FVector& /*Start*/, const FVector& /*End*/, const FColor& /*Color*/, float /*Thickness*/, uint8 /*DepthPriority*/) {}

	/**
	 * One segment in a batched DrawLines() call.
	 * Per-segment Color/Thickness/DepthPriority so heterogeneous batches (mixed colors / mixed depth) work without splitting into per-shade sub-batches.
	 */
	struct FLineSegment
	{
		FVector Start;
		FVector End;
		FColor Color;
		float Thickness;
		uint8 DepthPriority;
	};

	/**
	 * Batched line submission. Used by callers that decompose into many small segments (DrawDebugAltCone -> 20 lines, DrawDebugCircleArc -> N lines).
	 * Default implementation falls back to N x DrawLine so older sinks that pre-date this method still render.
	 * Implementations should override to amortize per-segment overhead (virtual dispatch, slot reservation) in one batched call.
	 */
	virtual void DrawLines(TArrayView<const FLineSegment> Lines)
	{
		for (const FLineSegment& Line : Lines)
		{
			DrawLine(Line.Start, Line.End, Line.Color, Line.Thickness, Line.DepthPriority);
		}
	}

	/** Single-point cross (three orthogonal axes, total arm length Size in world units). */
	virtual void DrawPoint(const FVector& /*Position*/, const FColor& /*Color*/, float /*Size*/, uint8 /*DepthPriority*/) {}

	/** Wire sphere rendered as a UV grid (Segments parallels x Segments meridians). Segments >= 4 recommended; clamped internally by the sink. */
	virtual void DrawSphere(const FVector& /*Center*/, float /*Radius*/, int32 /*Segments*/, const FColor& /*Color*/, float /*Thickness*/, uint8 /*DepthPriority*/) {}

	/** Oriented wire box (Center + half-Extent + Rotation). AABB callers pass FQuat::Identity. */
	virtual void DrawBox(const FVector& /*Center*/, const FVector& /*Extent*/, const FQuat& /*Rotation*/, const FColor& /*Color*/, float /*Thickness*/, uint8 /*DepthPriority*/) {}

	/** Oriented wire capsule; Z is the axial direction in the Rotation frame. */
	virtual void DrawCapsule(const FVector& /*Center*/, float /*HalfHeight*/, float /*Radius*/, const FQuat& /*Rotation*/, const FColor& /*Color*/, float /*Thickness*/, uint8 /*DepthPriority*/) {}

	/** Wire cylinder spanning Start..End with circular cross-section. Segments >= 4 recommended. */
	virtual void DrawCylinder(const FVector& /*Start*/, const FVector& /*End*/, float /*Radius*/, int32 /*Segments*/, const FColor& /*Color*/, float /*Thickness*/, uint8 /*DepthPriority*/) {}

	/** Wire cone from Origin along Direction. AngleWidth / AngleHeight are full cone angles (radians); the implementation halves them internally for the rim parameterization. */
	virtual void DrawCone(const FVector& /*Origin*/, const FVector& /*Direction*/, float /*Length*/, float /*AngleWidth*/, float /*AngleHeight*/, int32 /*NumSides*/, const FColor& /*Color*/, float /*Thickness*/, uint8 /*DepthPriority*/) {}

	/** Wire circle around UpAxis. */
	virtual void DrawCircle(const FVector& /*Center*/, const FVector& /*UpAxis*/, float /*Radius*/, int32 /*NumSides*/, const FColor& /*Color*/, float /*Thickness*/, uint8 /*DepthPriority*/) {}

	/** Line arrow with arrowhead size Mag at the end; shaft is hairline. Used by both UE_VLOG_ARROW and DrawDebugDirectionalArrow. */
	virtual void DrawArrow(const FVector& /*Start*/, const FVector& /*End*/, float /*Mag*/, const FColor& /*Color*/, uint8 /*DepthPriority*/) {}

	/** Three orthogonal axis lines around Location, oriented by Rotation, scaled by Scale. Red/Green/Blue color convention. */
	virtual void DrawCoordinateSystem(const FVector& /*Location*/, const FRotator& /*Rotation*/, float /*Scale*/, float /*Thickness*/, uint8 /*DepthPriority*/) {}

	/** Filled sphere. */
	virtual void DrawSolidSphere(const FVector& /*Center*/, float /*Radius*/, int32 /*Segments*/, const FColor& /*Color*/, uint8 /*DepthPriority*/) {}

	/** Filled oriented box. */
	virtual void DrawSolidBox(const FVector& /*Center*/, const FVector& /*Extent*/, const FQuat& /*Rotation*/, const FColor& /*Color*/, uint8 /*DepthPriority*/) {}

	/** Filled cylinder spanning Start..End. */
	virtual void DrawSolidCylinder(const FVector& /*Start*/, const FVector& /*End*/, float /*Radius*/, int32 /*Segments*/, const FColor& /*Color*/, uint8 /*DepthPriority*/) {}

	/** Filled oriented capsule. */
	virtual void DrawSolidCapsule(const FVector& /*Center*/, float /*HalfHeight*/, float /*Radius*/, const FQuat& /*Rotation*/, const FColor& /*Color*/, uint8 /*DepthPriority*/) {}

	/** Filled disc around UpAxis. */
	virtual void DrawSolidCircle(const FVector& /*Center*/, const FVector& /*UpAxis*/, float /*Radius*/, int32 /*NumSides*/, const FColor& /*Color*/, uint8 /*DepthPriority*/) {}

	/** Filled cone from Origin along Direction. Same parameterization as DrawCone. */
	virtual void DrawSolidCone(const FVector& /*Origin*/, const FVector& /*Direction*/, float /*Length*/, float /*AngleWidth*/, float /*AngleHeight*/, int32 /*NumSides*/, const FColor& /*Color*/, uint8 /*DepthPriority*/) {}

	/**
	 * World-anchored label.
	 * Always rendered at AlwaysOnTop by every shipped sink - labels share the live-label AOT convention with DrawDebug helpers and FVisualLogger immediate-render.
	 * No DepthPriority parameter for now; add one back here only when EnqueueLabel / FLabelPool grow real depth-test support.
	 * bSkipFrustumCull=true is the caller's signal that it has already culled this entry against a known-correct frustum (e.g. an editor canvas's FSceneView).
	 * Lets the sink bypass any GT-side frustum check the underlying primitive would otherwise apply.
	 */
	virtual void DrawLabel(const FVector& /*WorldLocation*/, FStringView /*Description*/, const FColor& /*Color*/, bool /*bSkipFrustumCull*/) {}

	/**
	 * Indexed triangle mesh for arbitrary user-supplied geometry. Implementations should use a double-sided submission so the surface stays visible from both sides
	 * regardless of the producer's winding (matches the ULineBatchComponent::DrawMesh and UE_VLOG_MESH conventions). Used by DrawDebugMesh and as the renderer for DrawDebugSolidPlane's quad.
	 */
	virtual void DrawMesh(TArrayView<const FVector> /*Verts*/, TArrayView<const int32> /*Indices*/, const FColor& /*Color*/, uint8 /*DepthPriority*/) {}
};

namespace UE::Debug
{
	/**
	 * Returns the registered IDebugDrawShapeSink modular-feature implementation, or nullptr if no implementation is registered yet.
	 * Game-thread only.
	 */
	ENGINE_API IDebugDrawShapeSink* TryGetShapeSink();
}
