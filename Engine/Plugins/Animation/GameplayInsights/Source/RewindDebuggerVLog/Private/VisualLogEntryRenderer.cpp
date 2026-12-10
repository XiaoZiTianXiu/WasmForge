// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "VisualLogEntryRenderer.h"
#include "DebugDraw.h"
#include "DebugDrawLabelPool.h"
#include "DebugRenderSceneProxy.h"
#include "Engine/Canvas.h"
#include "Engine/World.h"
#include "GeomTools.h"
#include "HAL/IConsoleManager.h"
#include "ProfilingDebugging/CpuProfilerTrace.h"
#include "SceneView.h"
#include "UObject/Package.h"
#include "VisualLogger/VisualLogger.h"
#include "VisualLoggerShaderPipeline.h"
#include "VLogShapeHelpers.h"

namespace
{
	constexpr int CircleSegments = 24;

	void EmitLabel(const UCanvas* Canvas,
		const FVisualLogShapeElement* ElementToDraw,
		const FVector& Position,
		const FColor& Color,
		const int Index,
		const int Count,
		const bool bShouldRender)
	{
		// bShouldRender is the per-category render-label gate; false suppresses the label, the shape still draws.
		if (!bShouldRender || ElementToDraw->Description.IsEmpty())
		{
			return;
		}

		// Primary debug-label switch (owned by the DebugDraw plugin; read by name until DebugDraw gets move to the engine).
		static IConsoleVariable* CVarVLogDrawLabels = IConsoleManager::Get().FindConsoleVariable(TEXT("UE.DebugDraw.Label.Enabled"));
		if (CVarVLogDrawLabels != nullptr && CVarVLogDrawLabels->GetInt() == 0)
		{
			return;
		}

		// Pre-cull against Canvas->SceneView->GetCullingFrustum() (the actual user-visible viewport) so off-screen labels don't reach the pool and don't compete for the top-N cap.
		// The UDebugDrawService delegate path always supplies a Canvas with a valid SceneView during interactive editor scrub, so the Apply fallback below is a defensive guard for
		// non-standard invocations (headless replay, future direct callers); the pool's own IsInFrustum still runs in that path (race-prone but better than nothing).
		UE::DebugDraw::EFrustumCullPolicy Policy = UE::DebugDraw::EFrustumCullPolicy::Apply;
		if (Canvas != nullptr && Canvas->SceneView != nullptr)
		{
			if (!Canvas->SceneView->GetCullingFrustum().IntersectPoint(Position))
			{
				return;
			}
			Policy = UE::DebugDraw::EFrustumCullPolicy::Skip;
		}

		if (Count == 1)
		{
			UE::DebugDraw::EnqueueLabel(Position, Color, ElementToDraw->Description, Policy);
		}
		else
		{
			TStringBuilder<128> LabelBuilder;
			LabelBuilder.Append(ElementToDraw->Description);
			LabelBuilder.Appendf(TEXT("_%d"), Index);
			UE::DebugDraw::EnqueueLabel(Position, Color, LabelBuilder.ToView(), Policy);
		}
	}

	// Utility wrapper for circles. Thin shim over UE::DebugDraw::Circle to centralize segment count.
	void RenderCircle(const FVector& Center, const FVector& UpAxis, float Radius, float Thickness, const FColor& Color, UE::DebugDraw::EDepthTest Depth)
	{
		UE::DebugDraw::Circle(Center, UpAxis, Radius, CircleSegments, Color, Thickness, Depth);
	}

	bool IsPolygonWindingCorrect(const TArray<FVector>& Verts)
	{
		// this will work only for convex polys, but we're assuming that all logged polygons are convex in the first place
		if (Verts.Num() >= 3)
		{
			const FVector SurfaceNormal = FVector::CrossProduct(Verts[1] - Verts[0], Verts[2] - Verts[0]);
			const double TestDot = FVector::DotProduct(SurfaceNormal, FVector::UpVector);
			return TestDot > 0.;
		}

		return false;
	}

	void GetPolygonMesh(const FVisualLogShapeElement* ElementToDraw, TArray<FVector>& OutVertices, TArray<int32>& OutIndices, const FVector& VertexOffset = FVector::ZeroVector)
	{
		FClipSMPolygon InPoly(ElementToDraw->Points.Num());
		InPoly.FaceNormal = FVector::UpVector;

		const bool bHasCorrectWinding = IsPolygonWindingCorrect(ElementToDraw->Points);
		if (bHasCorrectWinding)
		{
			for (int32 Index = 0; Index < ElementToDraw->Points.Num(); Index++)
			{
				FClipSMVertex v1;
				v1.Pos = static_cast<FVector3f>(ElementToDraw->Points[Index]);
				InPoly.Vertices.Add(v1);
			}
		}
		else
		{
			for (int32 Index = ElementToDraw->Points.Num() - 1; Index >= 0; Index--)
			{
				FClipSMVertex v1;
				v1.Pos = static_cast<FVector3f>(ElementToDraw->Points[Index]);
				InPoly.Vertices.Add(v1);
			}
		}

		TArray<FClipSMTriangle> OutTris;

		const bool bTriangulated = FGeomTools::TriangulatePoly(OutTris, InPoly, false);
		if (bTriangulated)
		{
			int32 LastIndex = 0;

			FGeomTools::RemoveRedundantTriangles(OutTris);
			for (const auto& CurrentTri : OutTris)
			{
				// todo: this float to double conversion is not great for doing world space debug rendering
				OutVertices.Add(FVector(CurrentTri.Vertices[0].Pos) + VertexOffset);
				OutVertices.Add(FVector(CurrentTri.Vertices[1].Pos) + VertexOffset);
				OutVertices.Add(FVector(CurrentTri.Vertices[2].Pos) + VertexOffset);
				OutIndices.Add(LastIndex++);
				OutIndices.Add(LastIndex++);
				OutIndices.Add(LastIndex++);
			}
		}
	}
}

void FVisualLogEntryRenderer::RenderLogEntry(UWorld* World,
	const FVisualLogEntry& Entry,
	TFunctionRef<bool (const FName&, ELogVerbosity::Type)> MatchCategoryFilters,
	TFunctionRef<bool (const FName&)> ShouldRenderLabel,
	const bool bRenderLogLines,
	UCanvas* Canvas,
	UFont* Font,
	UFont* MonospaceFont,
	int32& ScreenTextY)
{
	TRACE_CPUPROFILER_EVENT_SCOPE(DbgDraw_VLog_RewindDebugger_RenderLogEntry);

	if (Canvas == nullptr)
	{
		return;
	}

	if (UE::VisualLogger::ShaderPipeline::IsHitProxyRefreshPass(Canvas))
	{
		return;
	}

	const float InverseDPI = 1.f / Canvas->GetDPIScale();

	// The HUD log-line block is opt-in (URewindDebuggerVLogSettings::bDrawLogEntriesOnHUD).
	// Shape primitives and per-shape descriptions render regardless - this gate covers only the top-left text overlay.
	if (bRenderLogLines)
	{
		for (const FVisualLogLine& LogLine : Entry.LogLines)
		{
			if (MatchCategoryFilters(LogLine.Category, LogLine.Verbosity))
			{
				ScreenTextY += Canvas->Canvas->DrawShadowedString(20, ScreenTextY, LogLine.Line, (LogLine.bMonospace && MonospaceFont) ? MonospaceFont : Font, LogLine.Color) * InverseDPI;
			}
		}
	}

	const FVisualLogShapeElement* ElementToDraw = Entry.ElementsToDraw.GetData();
	const int32 ElementsCount = Entry.ElementsToDraw.Num();

	for (int32 ElementIndex = 0; ElementIndex < ElementsCount; ++ElementIndex, ++ElementToDraw)
	{
		if (!MatchCategoryFilters(ElementToDraw->Category, ElementToDraw->Verbosity))
		{
			continue;
		}

		// Per-category label gate, computed once per element.
		// Threaded into every EmitLabel call below so each shape branch passes the same authority for this entry.
		const bool bShouldRenderLabel = ShouldRenderLabel(ElementToDraw->Category);

		// VLog shapes should respect world depth
		using UE::DebugDraw::EDepthTest;
		constexpr EDepthTest Depth = EDepthTest::WorldDepth;

		const FVector NavOffset(0., 0., 15.);
		const FVector CorridorOffset = NavOffset * 1.25f;
		const FColor Color = ElementToDraw->GetFColor();
		const EVisualLoggerShapeElement ElementType = ElementToDraw->GetType();

		switch (ElementType)
		{
		case EVisualLoggerShapeElement::SinglePoint:
		case EVisualLoggerShapeElement::Sphere:
		case EVisualLoggerShapeElement::WireSphere:
		{
			const float Radius = ElementToDraw->Radius;
			const int32 NumPoints = ElementToDraw->Points.Num();

			for (int32 Index = 0; Index < NumPoints; ++Index)
			{
				const FVector& Point = ElementToDraw->Points[Index];

				if (ElementType == EVisualLoggerShapeElement::WireSphere)
				{
					// Three orthogonal great circles. Thickness 0 = hairline under the world-space Thickness semantics, matching ULineBatchComponent::DrawCircle defaults.
					RenderCircle(Point, FVector(1, 0, 0), Radius, 0.0f, Color, Depth);
					RenderCircle(Point, FVector(0, 1, 0), Radius, 0.0f, Color, Depth);
					RenderCircle(Point, FVector(0, 0, 1), Radius, 0.0f, Color, Depth);
				}
				else if (Radius < UE_SMALL_NUMBER || ElementType == EVisualLoggerShapeElement::SinglePoint)
				{
					UE::DebugDraw::Point(Point, 16.0f, Color, Depth);
				}
				else
				{
					UE::DebugDraw::SolidSphere(Point, Radius, CircleSegments, Color, Depth);
				}

				EmitLabel(Canvas, ElementToDraw, Point, Color, Index, NumPoints, bShouldRenderLabel);
			}
		}
			break;
		case EVisualLoggerShapeElement::Polygon:
			{
				TArray<FVector> Vertices;
				TArray<int32> Indices;
				GetPolygonMesh(ElementToDraw, Vertices, Indices, CorridorOffset);
				// User-supplied 2D polygon: render double-sided so it's visible from both above
				// and below regardless of vertex order. WD-Translucent back-face cull would
				// otherwise hide the polygon from one side.
				UE::DebugDraw::MeshDoubleSided(Vertices, Indices, Color, Depth);

				// Cyan outline at thickness 2 matching the legacy AVLogRenderingActor path.
				// The contrasting color makes the polygon edges readable against arbitrary fill colors.
				// Batched so the whole perimeter costs one pool reservation instead of N.
				const int32 NumPolyPoints = ElementToDraw->Points.Num();
				TArray<UE::DebugDraw::FLineSubmission, TInlineAllocator<16>> OutlineBatch;
				for (int32 VIdx = 0; VIdx < NumPolyPoints; ++VIdx)
				{
					const FVector A = ElementToDraw->Points[VIdx] + CorridorOffset;
					const FVector B = ElementToDraw->Points[(VIdx + 1) % NumPolyPoints] + CorridorOffset;
					OutlineBatch.Add({ A, B, FColor::Cyan, 2.0f, Depth });
				}
				UE::DebugDraw::Lines(OutlineBatch);
			}
			break;
		case EVisualLoggerShapeElement::Mesh:
			{
				struct FHeaderData
				{
					int32 VerticesNum, FacesNum;
					FHeaderData(const FVector& InVector) : VerticesNum(static_cast<int32>(InVector.X)), FacesNum(static_cast<int32>(InVector.Y)) {}
				};
				const FHeaderData HeaderData(ElementToDraw->Points[0]);

				TArray<FVector> Vertices;
				TArray<int32> Indices;
				int32 StartIndex = 1;
				int32 EndIndex = StartIndex + HeaderData.VerticesNum;
				for (int32 VIdx = StartIndex; VIdx < EndIndex; VIdx++)
				{
					Vertices.Add(ElementToDraw->Points[VIdx]);
				}

				StartIndex = EndIndex;
				EndIndex = StartIndex + HeaderData.FacesNum;
				for (int32 VIdx = StartIndex; VIdx < EndIndex; VIdx++)
				{
					const FVector& CurrentFace = ElementToDraw->Points[VIdx];
					Indices.Add(static_cast<int32>(CurrentFace.X));
					Indices.Add(static_cast<int32>(CurrentFace.Y));
					Indices.Add(static_cast<int32>(CurrentFace.Z));
				}
				// User-supplied mesh: winding is whatever the caller submitted. Render double-sided
				// so the WD-Translucent back-face cull does not hide triangles wound the wrong way.
				UE::DebugDraw::MeshDoubleSided(Vertices, Indices, Color, Depth);
			}
			break;
		case EVisualLoggerShapeElement::Segment:
			{
				const float Thickness = ElementToDraw->Thickness;
				const FVector* Location = ElementToDraw->Points.GetData();
				const int32 NumPoints = ElementToDraw->Points.Num();
				TArray<UE::DebugDraw::FLineSubmission, TInlineAllocator<8>> SegmentBatch;
				for (int32 Index = 0; Index + 1 < NumPoints; Index += 2, Location += 2)
				{
					SegmentBatch.Add({ Location[0], Location[1], Color, Thickness, Depth });
					EmitLabel(Canvas, ElementToDraw, (Location[0] + Location[1]) * 0.5, Color, Index / 2, NumPoints / 2, bShouldRenderLabel);
				}
				UE::DebugDraw::Lines(SegmentBatch);
			}
			break;
		case EVisualLoggerShapeElement::Path:
			{
				const float Thickness = ElementToDraw->Thickness;
				const int32 NumPathPoints = ElementToDraw->Points.Num();
				TArray<UE::DebugDraw::FLineSubmission, TInlineAllocator<16>> PathBatch;
				FVector Location = ElementToDraw->Points[0];
				for (int32 Index = 1; Index < NumPathPoints; ++Index)
				{
					const FVector CurrentLocation = ElementToDraw->Points[Index];
					PathBatch.Add({ Location, CurrentLocation, Color, Thickness, Depth });
					Location = CurrentLocation;
				}
				UE::DebugDraw::Lines(PathBatch);
			}
			break;
		case EVisualLoggerShapeElement::Box:
		case EVisualLoggerShapeElement::WireBox:
			{
				const float Thickness = ElementToDraw->Thickness;
				const bool bWire = (ElementType == EVisualLoggerShapeElement::WireBox);
				const FVector* BoxExtent = ElementToDraw->Points.GetData();
				const int32 NumPoints = ElementToDraw->Points.Num();

				FTransform Transform(ElementToDraw->TransformationMatrix);
				for (int32 Index = 0; Index + 1 < NumPoints; Index += 2, BoxExtent += 2)
				{
					const FBox LocalBox = FBox(*BoxExtent, *(BoxExtent + 1));
					const FVector WorldCenter = Transform.TransformPosition(LocalBox.GetCenter());
					const FVector Extent = LocalBox.GetExtent();
					const FQuat Rotation = Transform.GetRotation();
					if (bWire)
					{
						UE::DebugDraw::Box(WorldCenter, Extent, Rotation, Color, Thickness, Depth);
					}
					else
					{
						UE::DebugDraw::SolidBox(WorldCenter, Extent, Rotation, Color, Depth);
					}
					EmitLabel(Canvas, ElementToDraw, WorldCenter, Color, Index / 2, NumPoints / 2, bShouldRenderLabel);
				}
			}
			break;
		case EVisualLoggerShapeElement::Cone:
		case EVisualLoggerShapeElement::WireCone:
			{
				const float Thickness = ElementToDraw->Thickness;
				const bool bWire = (ElementType == EVisualLoggerShapeElement::WireCone);
				for (int32 Index = 0; Index + 2 < ElementToDraw->Points.Num(); Index += 3)
				{
					const FVector Origin = ElementToDraw->Points[Index];
					const FVector Direction = ElementToDraw->Points[Index + 1].GetSafeNormal();
					const FVector Angles = ElementToDraw->Points[Index + 2];
					const float Length = static_cast<float>(Angles.X);
					if (bWire)
					{
						UE::DebugDraw::Cone(Origin, Direction, Length, static_cast<float>(Angles.Y), static_cast<float>(Angles.Z), CircleSegments, Color, Thickness, Depth);
					}
					else
					{
						UE::DebugDraw::SolidCone(Origin, Direction, Length, static_cast<float>(Angles.Y), static_cast<float>(Angles.Z), CircleSegments, Color, Depth);
					}
					EmitLabel(Canvas, ElementToDraw, Origin, Color, Index / 3, ElementToDraw->Points.Num() / 3, bShouldRenderLabel);
				}
			}
			break;
		case EVisualLoggerShapeElement::Cylinder:
		case EVisualLoggerShapeElement::WireCylinder:
			{
				const float Thickness = ElementToDraw->Thickness;
				const bool bWire = (ElementType == EVisualLoggerShapeElement::WireCylinder);
				for (int32 Index = 0; Index + 2 < ElementToDraw->Points.Num(); Index += 3)
				{
					const FVector Start = ElementToDraw->Points[Index];
					const FVector End = ElementToDraw->Points[Index + 1];
					const FVector OtherData = ElementToDraw->Points[Index + 2];
					const FVector Center = 0.5 * (Start + End);
					if (bWire)
					{
						UE::DebugDraw::Cylinder(Start, End, static_cast<float>(OtherData.X), CircleSegments, Color, Thickness, Depth);
					}
					else
					{
						UE::DebugDraw::SolidCylinder(Start, End, static_cast<float>(OtherData.X), CircleSegments, Color, Depth);
					}
					EmitLabel(Canvas, ElementToDraw, Center, Color, Index / 3, ElementToDraw->Points.Num() / 3, bShouldRenderLabel);
				}
			}
			break;
		case EVisualLoggerShapeElement::Capsule:
		case EVisualLoggerShapeElement::WireCapsule:
			{
				const float Thickness = ElementToDraw->Thickness;
				const bool bWire = (ElementType == EVisualLoggerShapeElement::WireCapsule);
				for (int32 Index = 0; Index + 2 < ElementToDraw->Points.Num(); Index += 3)
				{
					const FVector Base = ElementToDraw->Points[Index + 0];
					const FVector FirstData = ElementToDraw->Points[Index + 1];
					const FVector SecondData = ElementToDraw->Points[Index + 2];
					const float HalfHeight = static_cast<float>(FirstData.X);
					const float Radius = static_cast<float>(FirstData.Y);
					const FQuat Rotation = FQuat(FirstData.Z, SecondData.X, SecondData.Y, SecondData.Z);

					const FVector Center = Base + Rotation.RotateVector(FVector(0, 0, HalfHeight));
					if (bWire)
					{
						UE::DebugDraw::Capsule(Center, HalfHeight, Radius, Rotation, Color, Thickness, Depth);
					}
					else
					{
						UE::DebugDraw::SolidCapsule(Center, HalfHeight, Radius, Rotation, Color, Depth);
					}
					EmitLabel(Canvas, ElementToDraw, Center, Color, Index / 3, ElementToDraw->Points.Num() / 3, bShouldRenderLabel);
				}
			}
			break;
		case EVisualLoggerShapeElement::NavAreaMesh:
			{
				// Points[0] is the (MinZ, MaxZ, 0) header; the remaining entries are the unique convex footprint.
				// FVisualLogEntry::AddArea always serializes at least the header + 3 vertices for a valid mesh.
				if (ElementToDraw->Points.Num() < 4)
				{
					continue;
				}
				const FVector& Header = ElementToDraw->Points[0];
				const double MinZ = Header.X;
				const double MaxZ = Header.Y;
				const TArrayView Footprint(ElementToDraw->Points.GetData() + 1, ElementToDraw->Points.Num() - 1);

				// Shared helper keeps this in lockstep with FImmediateRenderSink::DrawPulledConvex.
				UE::RewindDebugger::VLog::DrawNavAreaPrism(Footprint, MinZ, MaxZ, Color, Depth);
			}
			break;
		case EVisualLoggerShapeElement::Arrow:
			{
				const FVector* Location = ElementToDraw->Points.GetData();
				const int32 NumPoints = ElementToDraw->Points.Num();
				const float ArrowSize = (ElementToDraw->Mag > 0) ? static_cast<float>(ElementToDraw->Mag) : 40.0f;
				// Shaft is hairline (1-pixel screen-space).
				// FVisualLogShapeElement::Thickness aliases Mag in the same union slot,
				// so reading Thickness here would return the head-size value (e.g. UE_VLOG_ARROW_MAG with Mag=40 would draw the shaft 40 cm thick).
				// Match the legacy DrawDebugDirectionalArrow path's hairline-shaft behavior, and stay in lockstep with FImmediateRenderSink::DrawArrow.
				constexpr float ShaftThickness = 0.0f;
				for (int32 Index = 0; Index + 1 < NumPoints; Index += 2, Location += 2)
				{
					UE::DebugDraw::Arrow(Location[0], Location[1], ArrowSize, Color, ShaftThickness, Depth);
					EmitLabel(Canvas, ElementToDraw, (Location[0] + Location[1]) * 0.5, Color, Index / 2, NumPoints / 2, bShouldRenderLabel);
				}
			}
			break;
		case EVisualLoggerShapeElement::Circle:
		case EVisualLoggerShapeElement::WireCircle:
			{
				const bool bWire = (ElementType == EVisualLoggerShapeElement::WireCircle);
				const int32 NumPoints = ElementToDraw->Points.Num();
				for (int32 Index = 0; Index + 2 < NumPoints; Index += 3)
				{
					const FVector Center = ElementToDraw->Points[Index + 0];
					const FVector UpAxis = ElementToDraw->Points[Index + 1];
					const float Radius = static_cast<float>(ElementToDraw->Points[Index + 2].X);
					const float Thickness = ElementToDraw->Thickness;
					if (!bWire)
					{
						UE::DebugDraw::SolidCircle(Center, UpAxis, Radius, CircleSegments, Color, Depth);
					}
					// WireCircle always emits the outline; Solid Circle only when the caller asked for explicit thickness.
					// Thickness is passed through unchanged - 0 means hairline (legacy default for UE_VLOG_CIRCLE / UE_VLOG_WIRECIRCLE),
					// while UE_VLOG_CIRCLE_THICK / UE_VLOG_WIRECIRCLE_THICK propagate their requested width.
					if (bWire || Thickness > 0)
					{
						RenderCircle(Center, UpAxis, Radius, Thickness, Color, Depth);
					}
					EmitLabel(Canvas, ElementToDraw, Center, Color, Index / 3, NumPoints / 3, bShouldRenderLabel);
				}
			}
			break;
		case EVisualLoggerShapeElement::CoordinateSystem:
			{
				const float Thickness = ElementToDraw->Thickness;
				const int32 NumPoints = ElementToDraw->Points.Num();
				for (int32 Index = 0; Index + 2 < NumPoints; Index += 3)
				{
					const FVector AxisLoc = ElementToDraw->Points[Index];
					const FRotator AxisRot = ElementToDraw->Points[Index + 1].ToOrientationRotator();
					const float Scale = static_cast<float>(ElementToDraw->Points[Index + 2].X);
					UE::DebugDraw::CoordinateSystem(AxisLoc, AxisRot, Scale, Thickness, Depth);
					EmitLabel(Canvas, ElementToDraw, AxisLoc, Color, Index / 3, NumPoints / 3, bShouldRenderLabel);
				}
			}
			break;
		case EVisualLoggerShapeElement::WorldText:
			{
				// Label-only element: no carrier geometry to render, just the world-anchored description.
				if (ensureMsgf(ElementToDraw->Points.Num() == 1
					, TEXT("FVisualLogEntry::AddWorldText always pushes exactly one anchor; any other count means a corrupted log entry. Got %d.")
					, ElementToDraw->Points.Num()))
				{
					EmitLabel(Canvas, ElementToDraw, ElementToDraw->Points[0], Color, /*Index*/ 0, /*Count*/ 1, bShouldRenderLabel);
				}
			}
			break;
		case EVisualLoggerShapeElement::Invalid:
			UE_LOGF(LogVisual, Warning, "Invalid element type");
			break;
		default:
			UE_LOGF(LogVisual, Warning, "Unhandled element type: %d", int(ElementToDraw->GetType()));
		}
	}
}