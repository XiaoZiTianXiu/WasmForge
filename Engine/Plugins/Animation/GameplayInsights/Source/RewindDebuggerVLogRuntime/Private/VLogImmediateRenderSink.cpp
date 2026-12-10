// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "VLogImmediateRenderSink.h"

#if UE_DEBUG_RENDERING_ENABLED

#include "DebugDraw.h"
#include "DebugDrawLabelPool.h"
#include "Math/Box.h"
#include "Math/Transform.h"
#include "Modules/ModuleManager.h"
#include "RewindDebuggerVLogRuntimeModule.h"
#include "VLogShapeHelpers.h"

namespace UE::RewindDebugger::VLog
{

namespace
{
	// Constants matching the FVisualLogEntryRenderer switch-path defaults so live (sink) and replay (renderer) paths produce visually identical output.
	using DebugDraw::EDepthTest;
	constexpr EDepthTest DefaultDepth = EDepthTest::WorldDepth;
	constexpr int32 CircleSegments = 24;
	constexpr float DefaultArrowSize = 40.0f;
	// Implicit wireframe edges (sphere great circles, arrow heads, etc.) are hairline.
	// Under the new world-space Thickness semantics 0 means 1-pixel screen-space; matches the legacy ULineBatchComponent::DrawWireBox / DrawWireSphere convention.
	// UE_VLOG_*_THICK callers opt in to non-zero world thickness explicitly.
	constexpr float DefaultEdgeThickness = 0.0f;
	// Convex polygon outline (UE_VLOG_CONVEXPOLY) explicitly uses 2 cm world thickness.
	// Matches both the legacy AVLogRenderingActor path and the trace-replay renderer (FVisualLogEntryRenderer Polygon case) so live and replay produce visually identical output.
	constexpr float ConvexPolyOutlineThickness = 2.0f;
	// Screen-space cross size used when a shape collapses to a single point (UE_VLOG_LOCATION, UE_VLOG_SPHERE with sub-epsilon radius).
	// Matches FVisualLogEntryRenderer's hardcoded value.
	constexpr float SinglePointSize = 16.0f;
	// Vertical lift the legacy renderer applies to NavArea polygon caps.
	// Decomposed from the historical NavOffset * NavCorridorMultiplier expression so the contributing factors are visible at the call site.
	constexpr double NavOffsetZ = 15.0;
	constexpr double NavCorridorMultiplier = 1.25;
	const FVector NavCorridorOffset = FVector(0.0, 0.0, NavOffsetZ * NavCorridorMultiplier);

	// Fan-triangulate a convex polygon.
	// Both DrawConvex (UE_VLOG_CONVEXPOLY) and DrawPulledConvex (UE_VLOG_PULLEDCONVEX caps) pass convex point sets, so a fan from Points[0] is correct without a full triangulation library.
	void EmitConvexFan(const TArrayView<const FVector> Points, const FColor& Color, const FVector& Offset)
	{
		const int32 NumPoints = Points.Num();
		for (int32 Idx = 1; Idx + 1 < NumPoints; ++Idx)
		{
			UE::DebugDraw::Triangle(Points[0] + Offset, Points[Idx] + Offset, Points[Idx + 1] + Offset, Color, DefaultDepth);
			// Reverse winding so the cap is visible from both sides under translucent back-face cull.
			UE::DebugDraw::Triangle(Points[0] + Offset, Points[Idx + 1] + Offset, Points[Idx] + Offset, Color, DefaultDepth);
		}
	}
}

void FImmediateRenderSink::DrawSegment(const UObject* /*Owner*/, const FName& /*Category*/, ELogVerbosity::Type /*Verbosity*/, const FVector& Start, const FVector& End, const FColor& Color, const float Thickness)
{
	UE::DebugDraw::Line(Start, End, Color, Thickness, DefaultDepth);
}

void FImmediateRenderSink::DrawLocation(const UObject* /*Owner*/, const FName& /*Category*/, ELogVerbosity::Type /*Verbosity*/, const FVector& Location, float /*Thickness*/, const FColor& Color)
{
	// FVisualLogEntry::AddLocation produces a SinglePoint; the renderer's switch case forces Point(16.0f) regardless of the Thickness/Radius union value.
	// Mirror that here.
	UE::DebugDraw::Point(Location, SinglePointSize, Color, DefaultDepth);
}

void FImmediateRenderSink::DrawSphere(const UObject* /*Owner*/, const FName& /*Category*/, ELogVerbosity::Type /*Verbosity*/, const FVector& Center, const float Radius, const FColor& Color, const bool bWireframe)
{
	if (bWireframe)
	{
		// 3 orthogonal great circles, matching the renderer's WireSphere case.
		UE::DebugDraw::Circle(Center, FVector::XAxisVector, Radius, CircleSegments, Color, DefaultEdgeThickness, DefaultDepth);
		UE::DebugDraw::Circle(Center, FVector::YAxisVector, Radius, CircleSegments, Color, DefaultEdgeThickness, DefaultDepth);
		UE::DebugDraw::Circle(Center, FVector::ZAxisVector, Radius, CircleSegments, Color, DefaultEdgeThickness, DefaultDepth);
	}
	else if (Radius < UE_SMALL_NUMBER)
	{
		UE::DebugDraw::Point(Center, SinglePointSize, Color, DefaultDepth);
	}
	else
	{
		UE::DebugDraw::SolidSphere(Center, Radius, CircleSegments, Color, DefaultDepth);
	}
}

void FImmediateRenderSink::DrawBox(const UObject* /*Owner*/, const FName& /*Category*/, ELogVerbosity::Type /*Verbosity*/, const FBox& Box, const FMatrix& Matrix, const FColor& Color, const bool bWireframe)
{
	const FTransform Transform(Matrix);
	const FVector WorldCenter = Transform.TransformPosition(Box.GetCenter());
	const FVector Extent = Box.GetExtent();
	const FQuat Rotation = Transform.GetRotation();
	if (bWireframe)
	{
		DebugDraw::Box(WorldCenter, Extent, Rotation, Color, /*Thickness*/ 0.0f, DefaultDepth);
	}
	else
	{
		UE::DebugDraw::SolidBox(WorldCenter, Extent, Rotation, Color, DefaultDepth);
	}
}

void FImmediateRenderSink::DrawCone(const UObject* /*Owner*/, const FName& /*Category*/, ELogVerbosity::Type /*Verbosity*/, const FVector& Origin, const FVector& Direction, const float Length, const float Angle, const FColor& Color, const bool bWireframe)
{
	const FVector NormalizedDir = Direction.GetSafeNormal();
	if (bWireframe)
	{
		UE::DebugDraw::Cone(Origin, NormalizedDir, Length, Angle, Angle, CircleSegments, Color, /*Thickness*/ 0.0f, DefaultDepth);
	}
	else
	{
		UE::DebugDraw::SolidCone(Origin, NormalizedDir, Length, Angle, Angle, CircleSegments, Color, DefaultDepth);
	}
}

void FImmediateRenderSink::DrawCylinder(const UObject* /*Owner*/, const FName& /*Category*/, ELogVerbosity::Type /*Verbosity*/, const FVector& Start, const FVector& End, const float Radius, const FColor& Color, const bool bWireframe)
{
	if (bWireframe)
	{
		UE::DebugDraw::Cylinder(Start, End, Radius, CircleSegments, Color, /*Thickness*/ 0.0f, DefaultDepth);
	}
	else
	{
		UE::DebugDraw::SolidCylinder(Start, End, Radius, CircleSegments, Color, DefaultDepth);
	}
}

void FImmediateRenderSink::DrawCapsule(const UObject* /*Owner*/, const FName& /*Category*/, ELogVerbosity::Type /*Verbosity*/, const FVector& Base, const float HalfHeight, const float Radius, const FQuat& Rotation, const FColor& Color, const bool bWireframe)
{
	const FVector Center = Base + Rotation.RotateVector(FVector(0, 0, HalfHeight));
	if (bWireframe)
	{
		UE::DebugDraw::Capsule(Center, HalfHeight, Radius, Rotation, Color, /*Thickness*/ 0.0f, DefaultDepth);
	}
	else
	{
		UE::DebugDraw::SolidCapsule(Center, HalfHeight, Radius, Rotation, Color, DefaultDepth);
	}
}

void FImmediateRenderSink::DrawPulledConvex(const UObject* /*Owner*/, const FName& /*Category*/, ELogVerbosity::Type /*Verbosity*/, const TArray<FVector>& ConvexPoints, const float MinZ, const float MaxZ, const FColor& Color)
{
	// NavAreaMesh: walls between MinZ and MaxZ + top + bottom caps + outlines.
	// Shared helper keeps this in lockstep with FVisualLogEntryRenderer's replay path.
	DrawNavAreaPrism(ConvexPoints, MinZ, MaxZ, Color, DefaultDepth);
}

void FImmediateRenderSink::DrawMesh(const UObject* /*Owner*/, const FName& /*Category*/, ELogVerbosity::Type /*Verbosity*/, const TArray<FVector>& Vertices, const TArray<int32>& Indices, const FColor& Color)
{
	// User-supplied mesh: winding is whatever the caller submitted.
	// Render double-sided so translucent back-face cull does not hide triangles wound the wrong way.
	UE::DebugDraw::MeshDoubleSided(Vertices, Indices, Color, DefaultDepth);
}

void FImmediateRenderSink::DrawConvex(const UObject* /*Owner*/, const FName& /*Category*/, ELogVerbosity::Type /*Verbosity*/, const TArray<FVector>& Points, const FColor& Color)
{
	const int32 NumPoints = Points.Num();
	if (NumPoints < 3)
	{
		return;
	}

	// Fill via fan triangulation (input polygon is convex by contract).
	// Lift by the same NavCorridorOffset the legacy renderer applies so live and replay match visually.
	EmitConvexFan(Points, Color, NavCorridorOffset);

	// Cyan outline at 2 cm world thickness, matching the legacy AVLogRenderingActor path and the trace-replay renderer.
	// Batched so the whole perimeter pays one pool reservation instead of N.
	TArray<UE::DebugDraw::FLineSubmission, TInlineAllocator<16>> OutlineBatch;
	for (int32 VIdx = 0; VIdx < NumPoints; ++VIdx)
	{
		const FVector A = Points[VIdx] + NavCorridorOffset;
		const FVector B = Points[(VIdx + 1) % NumPoints] + NavCorridorOffset;
		OutlineBatch.Add({ A, B, FColor::Cyan, ConvexPolyOutlineThickness, DefaultDepth });
	}
	UE::DebugDraw::Lines(OutlineBatch);
}

void FImmediateRenderSink::DrawArrow(const UObject* /*Owner*/, const FName& /*Category*/, ELogVerbosity::Type /*Verbosity*/, const FVector& Start, const FVector& End, const FColor& Color, const float Mag)
{
	const float ArrowSize = (Mag > 0.0f) ? Mag : DefaultArrowSize;
	UE::DebugDraw::Arrow(Start, End, ArrowSize, Color, DefaultEdgeThickness, DefaultDepth);
}

void FImmediateRenderSink::DrawDisc(const UObject* /*Owner*/, const FName& /*Category*/, ELogVerbosity::Type /*Verbosity*/, const FVector& Center, const FVector& UpAxis, const float Radius, const FColor& Color, const float Thickness, const bool bWireframe)
{
	if (!bWireframe)
	{
		UE::DebugDraw::SolidCircle(Center, UpAxis, Radius, CircleSegments, Color, DefaultDepth);
	}
	// Pass Thickness through unchanged so the live-sink and trace-replay paths produce visually identical output:
	// 0 stays 0 (hairline) for UE_VLOG_WIRECIRCLE / UE_VLOG_CIRCLE; UE_VLOG_*CIRCLE_THICK propagate their requested width.
	if (bWireframe || Thickness > 0.0f)
	{
		UE::DebugDraw::Circle(Center, UpAxis, Radius, CircleSegments, Color, Thickness, DefaultDepth);
	}
}

void FImmediateRenderSink::DrawCoordinateSystem(const UObject* /*Owner*/, const FName& /*Category*/, ELogVerbosity::Type /*Verbosity*/, const FVector& AxisLoc, const FRotator& AxisRot, const float Scale, const FColor& /*Color*/, const float Thickness)
{
	// UE::DebugDraw::CoordinateSystem renders fixed red/green/blue axes; the macro Color arg is unused on this path (matches the renderer switch behavior).
	UE::DebugDraw::CoordinateSystem(AxisLoc, AxisRot, Scale, Thickness, DefaultDepth);
}

void FImmediateRenderSink::DrawLabel(const UObject* /*Owner*/, const FName& /*Category*/, ELogVerbosity::Type /*Verbosity*/, const FVector& WorldLocation, const FStringView Description, const FColor& Color)
{
	// Mirrors FVisualLogEntryRenderer::EmitLabel; macro gate checks Fmt[0] but not the post-vprintf buffer.
	if (Description.IsEmpty())
	{
		return;
	}

	// Push to the DebugDraw plugin's label pool.
	// Cull/cap/drain run on the game thread inside FDebugDrawModule::OnEndFrame before the text-pool snapshot.
	UE::DebugDraw::EnqueueLabel(WorldLocation, Color, Description);
}

FImmediateRenderSink* GetImmediateRenderSink()
{
	if (FRewindDebuggerVLogRuntimeModule* Module = FModuleManager::GetModulePtr<FRewindDebuggerVLogRuntimeModule>(TEXT("RewindDebuggerVLogRuntime")))
	{
		return &Module->GetImmediateRenderSink();
	}
	return nullptr;
}

} // UE::RewindDebugger::VLog

#endif // UE_DEBUG_RENDERING_ENABLED
