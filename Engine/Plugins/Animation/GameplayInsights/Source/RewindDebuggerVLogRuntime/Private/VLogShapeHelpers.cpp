// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "VLogShapeHelpers.h"

#if UE_DEBUG_RENDERING_ENABLED

namespace UE::RewindDebugger::VLog
{

namespace
{
	// Wireframe outline thickness for the prism's top + bottom rim.
	// 0 = 1-pixel hairline under the new world-space Thickness semantics; matches ULineBatchComponent::DrawLine(..., 0) for thin debug wireframes.
	constexpr float NavPrismEdgeThickness = 0.0f;

	// Fan-triangulate a convex polygon at a fixed Z, double-emitting each triangle so the cap is visible from above and below under WD-Translucent CM_CW culling.
	void EmitDoubleSidedFan(const TArrayView<const FVector> Points, const float CapZ, const FColor& Color, const UE::DebugDraw::EDepthTest Depth)
	{
		const int32 NumPoints = Points.Num();
		if (NumPoints < 3)
		{
			return;
		}
		const FVector Anchor(Points[0].X, Points[0].Y, CapZ);
		for (int32 Idx = 1; Idx + 1 < NumPoints; ++Idx)
		{
			const FVector A(Points[Idx].X, Points[Idx].Y, CapZ);
			const FVector B(Points[Idx + 1].X, Points[Idx + 1].Y, CapZ);
			UE::DebugDraw::Triangle(Anchor, A, B, Color, Depth);
			UE::DebugDraw::Triangle(Anchor, B, A, Color, Depth);
		}
	}
}

void DrawNavAreaPrism(const TArrayView<const FVector> Points, const double MinZ, const double MaxZ, const FColor& Color, const UE::DebugDraw::EDepthTest Depth)
{
	const int32 NumUnique = Points.Num();
	if (NumUnique < 3)
	{
		return;
	}

	// Walls: two triangles per adjacent pair, each emitted with both windings so the prism renders correctly from any camera position - including INSIDE the prism, where one-winding walls would all be screen-space back-faces under WD-Translucent CM_CW culling.
	auto EmitWallTri = [&](const FVector& V0, const FVector& V1, const FVector& V2)
	{
		UE::DebugDraw::Triangle(V0, V1, V2, Color, Depth);
		UE::DebugDraw::Triangle(V0, V2, V1, Color, Depth);
	};
	for (int32 Idx = 0; Idx < NumUnique; ++Idx)
	{
		const FVector& P = Points[Idx];
		const FVector& N = Points[(Idx + 1) % NumUnique];
		const FVector P1(P.X, P.Y, MinZ);
		const FVector P2(P.X, P.Y, MaxZ);
		const FVector P3(N.X, N.Y, MinZ);
		const FVector P4(N.X, N.Y, MaxZ);
		EmitWallTri(P1, P3, P2);
		EmitWallTri(P3, P4, P2);
	}

	// Caps.
	// Fan triangulation is correct for convex input (which is the contract for both UE_VLOG_PULLEDCONVEX call paths).
	EmitDoubleSidedFan(Points, static_cast<float>(MaxZ), Color, Depth);
	EmitDoubleSidedFan(Points, static_cast<float>(MinZ), Color, Depth);

	// Top + bottom edge outlines at explicit Z (replace, not add).
	// Batched: 2 * NumUnique segments share one color + depth, so one Lines() call pays one pool reservation total.
	TArray<UE::DebugDraw::FLineSubmission, TInlineAllocator<16>> EdgeBatch;
	for (int32 Idx = 0; Idx < NumUnique; ++Idx)
	{
		const FVector& Pa = Points[Idx];
		const FVector& Pb = Points[(Idx + 1) % NumUnique];
		EdgeBatch.Add({ FVector(Pa.X, Pa.Y, MaxZ), FVector(Pb.X, Pb.Y, MaxZ), Color, NavPrismEdgeThickness, Depth });
		EdgeBatch.Add({ FVector(Pa.X, Pa.Y, MinZ), FVector(Pb.X, Pb.Y, MinZ), Color, NavPrismEdgeThickness, Depth });
	}
	UE::DebugDraw::Lines(EdgeBatch);
}

} // UE::RewindDebugger::VLog

#endif // UE_DEBUG_RENDERING_ENABLED
