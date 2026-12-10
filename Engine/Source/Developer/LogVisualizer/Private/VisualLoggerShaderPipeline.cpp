// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "VisualLoggerShaderPipeline.h"

#if UE_DEBUG_VISUALIZER_TOOL_ENABLED

#include "Debug/DebugDrawService.h"
#include "Debug/DebugDrawShapeSink.h"
#include "DynamicMeshBuilder.h"
#include "Engine/Canvas.h"
#include "HAL/IConsoleManager.h"
#include "ConvexVolume.h"
#include "Misc/CoreDelegates.h"
#include "Misc/DelayedAutoRegister.h"
#include "ProfilingDebugging/CpuProfilerTrace.h"
#include "SceneView.h"
#include "VisualLoggerRenderingActorBase.h"
#include "VisualLoggerRenderingComponent.h"

namespace UE::VisualLogger::ShaderPipeline::Private
{
	// Module-level dispatch state: one UDebugDrawService "VisLog" registration drives every AVisualLoggerRenderingActorBase subclass that opted in.
	// Game-thread only - UDebugDrawService::Draw and AActor ctor/dtor both run on GT, so no locking around GTimelineSources.
	static TArray<AVisualLoggerRenderingActorBase*> GTimelineSources;
	static FDelegateHandle GTimelineDispatchHandle;

	// A/B gate for the SVisualLogger shader-pipeline migration; off until validated against the legacy scene-proxy path.
	// When 1, CreateDebugSceneProxy returns nullptr and the module-level "VisLog" UDebugDrawService callback emits shapes + labels via IDebugDrawShapeSink (-> UE::DebugDraw::* + FLabelPool).
	// Single toggle: shapes and labels migrate together since the routing change is identical.
	static TAutoConsoleVariable<int32> CVarUseShaderPipeline(
		TEXT("vislog.UseShaderPipeline"),
		0,
		TEXT("SVisualLogger replay routing.\n")
		TEXT("  0 = scene-proxy path (default; PDI->DrawLine + FMesh for shapes, FDebugDrawDelegateHelper::DrawDebugLabels via UCanvas for labels).\n")
		TEXT("  1 = shader pipeline (UE::DebugDraw::* via IDebugDrawShapeSink) per-frame submission; labels route through FLabelPool and respect vislog.MaxLabelsPerFrame.\n")
		TEXT("Live; the on-changed callback dirties every UVisualLoggerRenderingComponent so the proxy rebuilds with the new gate value.\n")
		TEXT("No manual MarkComponentsRenderStateDirty needed.\n")
		TEXT("Auto-falls back to the scene-proxy path (CVar effectively 0) when no IDebugDrawShapeSink implementation is registered - e.g. the DebugDraw plugin is disabled."),
		ECVF_Default);

	// SetOnChangedCallback dirties every registered timeline source on a CVar flip.
	// 0->1 releases the proxy (CreateDebugSceneProxy returns nullptr); 1->0 rebuilds it via the legacy aggregation path.
	// Without this, the gate stays stale until something else dirties the render state.
	[[maybe_unused]] static FDelayedAutoRegisterHelper GUseShaderPipelineOnChangedRegistrar(
		EDelayedRegisterRunPhase::EndOfEngineInit,
		[]()
		{
			if (IConsoleVariable* Variable = CVarUseShaderPipeline.AsVariable())
			{
				Variable->SetOnChangedCallback(FConsoleVariableDelegate::CreateLambda([](IConsoleVariable*)
				{
					for (AVisualLoggerRenderingActorBase* Source : GTimelineSources)
					{
						if (IsValid(Source))
						{
							Source->MarkComponentsRenderStateDirty();
						}
					}
				}));
			}
		});

	// Reconstruct the rotation FQuat from FCapsule's X/Y/Z basis (the struct stores axes, not the source FQuat).
	// GetDebugShapes builds X/Y/Z via FQuatRotationTranslationMatrix(Rot, 0).GetScaledAxis(...) so the basis is orthonormal; FMatrix(X, Y, Z, 0).ToQuat() recovers Rot.
	FQuat CapsuleAxesToQuat(const FDebugRenderSceneProxy::FCapsule& Capsule)
	{
		return FMatrix(Capsule.X, Capsule.Y, Capsule.Z, FVector::ZeroVector).ToQuat();
	}

	// Baseline ring/segment count threaded into every IDebugDrawShapeSink method that takes one.
	// Matches the RewindDebugger replay path (VisualLogEntryRenderer.cpp::CircleSegments); final density scales by r.UE.DebugDraw.SegmentMultiplier inside UE::DebugDraw::*.
	// Requested value only; EmitTimeline clamps against UE.DebugDraw.SphereMaxSides at the call site to avoid the sink silently halving it.
	constexpr int32 RingSegmentsRequested = UE::DebugDraw::SphereMaxSidesUserCeiling;

	// Replay shapes inherit the legacy SDPG_World tier; pass it through as the engine-side priority so the sink translates to WorldDepth on the shader pipeline.
	constexpr uint8 ShapeDepthPriority = SDPG_World;

	// Solid / wire decision rules per source variant:
	//   WireMesh           -> wire only
	//   SolidMesh          -> solid only
	//   SolidAndWireMeshes -> both
	//   Invalid            -> both (matches the legacy FVisualLoggerSceneProxy::SolidAndWireMeshes default for shapes without an explicit override).
	// Diverges from FVisualLogEntryRenderer (RewindDebugger replay keeps wire/solid mutually exclusive even on the default path) to preserve legacy SVisualLogger behavior.
	// Pays a wire+solid emit on the default path; explicit-override producers still avoid the doubling.
	bool ShouldEmitSolid(const FDebugRenderSceneProxy::EDrawType DrawTypeOverride)
	{
		return DrawTypeOverride == FDebugRenderSceneProxy::EDrawType::Invalid
			|| DrawTypeOverride == FDebugRenderSceneProxy::EDrawType::SolidMesh
			|| DrawTypeOverride == FDebugRenderSceneProxy::EDrawType::SolidAndWireMeshes;
	}

	bool ShouldEmitWire(const FDebugRenderSceneProxy::EDrawType DrawTypeOverride)
	{
		return DrawTypeOverride == FDebugRenderSceneProxy::EDrawType::Invalid
			|| DrawTypeOverride == FDebugRenderSceneProxy::EDrawType::WireMesh
			|| DrawTypeOverride == FDebugRenderSceneProxy::EDrawType::SolidAndWireMeshes;
	}

	// Internal emit path: dispatches one timeline's shapes through an already-resolved IDebugDrawShapeSink.
	// DispatchAllSources resolves the sink once per frame and calls this for each source; the public EmitTimeline does its own per-call cache lookup for the direct-call test path.
	void EmitTimelineToSink(IDebugDrawShapeSink& Sink, const AVisualLoggerRenderingActorBase::FTimelineDebugShapes& Shapes, UCanvas* Canvas)
	{
		TRACE_CPUPROFILER_EVENT_SCOPE(DbgDraw_VLog_EmitTimeline);

		// Honor UE.DebugDraw.SphereMaxSides at the call site so the values passed to the sink are not silently halved by the engine-wide cap.
		// bTrackFrequentCalls=false suppresses the IConsoleManager "many FindConsoleObject() calls" warning without caching a pointer that would dangle on module unload.
		int32 RingSegments = RingSegmentsRequested;
		if (IConsoleVariable* MaxSidesVar = IConsoleManager::Get().FindConsoleVariable(TEXT("UE.DebugDraw.SphereMaxSides"), /*bTrackFrequentCalls=*/false))
		{
			const int32 MaxSides = MaxSidesVar->GetInt();
			if (MaxSides > 0)
			{
				RingSegments = FMath::Min(RingSegmentsRequested, MaxSides);
			}
		}

		{
			// LogEntriesPath: connect consecutive locations with a 2 px polyline.
			// Rendered direct from Shapes.LogEntriesPath here; the legacy proxy path's LogEntriesPath -> Lines conversion inside GetDebugShapes is dead code (every selection-change caller resets ShapesCache first).
			// Drawing it here restores the connect-the-dots visualization for the per-item selection flow.
			if (Shapes.LogEntriesPath.Num() >= 2)
			{
				TRACE_CPUPROFILER_EVENT_SCOPE(DbgDraw_VLog_Emit_LogEntriesPath);
				constexpr float PathThickness = 2.0f;
				const FColor PathColor(160, 160, 240);
				TArray<IDebugDrawShapeSink::FLineSegment, TInlineAllocator<16>> PathBatch;
				FVector Prev = Shapes.LogEntriesPath[0];
				for (int32 Index = 1; Index < Shapes.LogEntriesPath.Num(); ++Index)
				{
					const FVector& Current = Shapes.LogEntriesPath[Index];
					PathBatch.Add({ Prev, Current, PathColor, PathThickness, ShapeDepthPriority });
					Prev = Current;
				}
				Sink.DrawLines(PathBatch);
			}

			if (Shapes.Lines.Num() > 0)
			{
				TRACE_CPUPROFILER_EVENT_SCOPE(DbgDraw_VLog_Emit_Lines);
				// Batch into one Sink.DrawLines call so the sink can amortize virtual dispatch + pool reservation across the whole timeline's lines.
				TArray<IDebugDrawShapeSink::FLineSegment, TInlineAllocator<32>> LineBatch;
				LineBatch.Reserve(Shapes.Lines.Num());
				for (const FDebugRenderSceneProxy::FDebugLine& Line : Shapes.Lines)
				{
					LineBatch.Add({ Line.Start, Line.End, Line.Color, Line.Thickness, ShapeDepthPriority });
				}
				Sink.DrawLines(LineBatch);
			}

			// Wire-AND/OR-solid per source variant (see ShouldEmitSolid / ShouldEmitWire above):
			// explicit Wire/Solid producers stay mutually exclusive;
			// the default-path (EDrawType::Invalid) emits both, matching the legacy FVisualLoggerSceneProxy::SolidAndWireMeshes default.
			if (Shapes.Points.Num() > 0)
			{
				TRACE_CPUPROFILER_EVENT_SCOPE(DbgDraw_VLog_Emit_Spheres);
				for (const FDebugRenderSceneProxy::FSphere& Sphere : Shapes.Points)
				{
					if (ShouldEmitSolid(Sphere.DrawTypeOverride))
					{
						Sink.DrawSolidSphere(Sphere.Location, Sphere.Radius, RingSegments, Sphere.Color, ShapeDepthPriority);
					}
					if (ShouldEmitWire(Sphere.DrawTypeOverride))
					{
						Sink.DrawSphere(Sphere.Location, Sphere.Radius, RingSegments, Sphere.Color, /*Thickness=*/0.0f, ShapeDepthPriority);
					}
				}
			}

			if (Shapes.Boxes.Num() > 0)
			{
				TRACE_CPUPROFILER_EVENT_SCOPE(DbgDraw_VLog_Emit_Boxes);
				for (const FDebugRenderSceneProxy::FDebugBox& Box : Shapes.Boxes)
				{
					// FDebugBox stores Box in local + optional Transform.
					// Pre-multiply center/rotation into world space and scale the extent by GetScale3D() so non-uniform OBBs render at the producer's intended size.
					// Matches legacy FDebugBox::Draw (applies the full FTransform via ToMatrixWithScale).
					const FVector LocalCenter = Box.Box.GetCenter();
					const FVector LocalExtent = Box.Box.GetExtent();
					const FVector WorldCenter = Box.Transform.TransformPosition(LocalCenter);
					const FVector WorldExtent = LocalExtent * Box.Transform.GetScale3D();
					const FQuat Rotation = Box.Transform.GetRotation();
					if (ShouldEmitSolid(Box.DrawTypeOverride))
					{
						Sink.DrawSolidBox(WorldCenter, WorldExtent, Rotation, Box.Color, ShapeDepthPriority);
					}
					if (ShouldEmitWire(Box.DrawTypeOverride))
					{
						Sink.DrawBox(WorldCenter, WorldExtent, Rotation, Box.Color, Box.Thickness, ShapeDepthPriority);
					}
				}
			}

			if (Shapes.Cylinders.Num() > 0)
			{
				TRACE_CPUPROFILER_EVENT_SCOPE(DbgDraw_VLog_Emit_Cylinders);
				for (const FDebugRenderSceneProxy::FWireCylinder& Cylinder : Shapes.Cylinders)
				{
					// FWireCylinder uses Base + Direction + HalfHeight; the sink takes Start/End endpoints.
					const FVector Start = Cylinder.Base - Cylinder.Direction * Cylinder.HalfHeight;
					const FVector End = Cylinder.Base + Cylinder.Direction * Cylinder.HalfHeight;
					if (ShouldEmitSolid(Cylinder.DrawTypeOverride))
					{
						Sink.DrawSolidCylinder(Start, End, Cylinder.Radius, RingSegments, Cylinder.Color, ShapeDepthPriority);
					}
					if (ShouldEmitWire(Cylinder.DrawTypeOverride))
					{
						Sink.DrawCylinder(Start, End, Cylinder.Radius, RingSegments, Cylinder.Color, Cylinder.Thickness, ShapeDepthPriority);
					}
				}
			}

			if (Shapes.Capsules.Num() > 0)
			{
				TRACE_CPUPROFILER_EVENT_SCOPE(DbgDraw_VLog_Emit_Capsules);
				for (const FDebugRenderSceneProxy::FCapsule& Capsule : Shapes.Capsules)
				{
					// FCapsule.Base is the center of the bottom hemisphere; the sink wants the geometric center on the axial axis (Z in the recovered rotation frame).
					const FQuat Rotation = CapsuleAxesToQuat(Capsule);
					const FVector Center = Capsule.Base + Capsule.HalfHeight * Capsule.Z;
					if (ShouldEmitSolid(Capsule.DrawTypeOverride))
					{
						Sink.DrawSolidCapsule(Center, Capsule.HalfHeight, Capsule.Radius, Rotation, Capsule.Color, ShapeDepthPriority);
					}
					if (ShouldEmitWire(Capsule.DrawTypeOverride))
					{
						Sink.DrawCapsule(Center, Capsule.HalfHeight, Capsule.Radius, Rotation, Capsule.Color, Capsule.Thickness, ShapeDepthPriority);
					}
				}
			}

			if (Shapes.Circles.Num() > 0)
			{
				TRACE_CPUPROFILER_EVENT_SCOPE(DbgDraw_VLog_Emit_Circles);
				for (const FDebugRenderSceneProxy::FCircle& Circle : Shapes.Circles)
				{
					if (ShouldEmitSolid(Circle.DrawTypeOverride))
					{
						Sink.DrawSolidCircle(Circle.Center, Circle.Axis, Circle.Radius, RingSegments, Circle.Color, ShapeDepthPriority);
					}
					if (ShouldEmitWire(Circle.DrawTypeOverride))
					{
						Sink.DrawCircle(Circle.Center, Circle.Axis, Circle.Radius, RingSegments, Circle.Color, Circle.Thickness, ShapeDepthPriority);
					}
				}
			}

			if (Shapes.Arrows.Num() > 0)
			{
				TRACE_CPUPROFILER_EVENT_SCOPE(DbgDraw_VLog_Emit_Arrows);
				for (const FDebugRenderSceneProxy::FArrowLine& Arrow : Shapes.Arrows)
				{
					// Shaft is hairline by design; FArrowLine::Mag is the arrowhead size, not shaft thickness.
					// (Reading it through the union as FVisualLogShapeElement::Thickness was an earlier bug.)
					Sink.DrawArrow(Arrow.Start, Arrow.End, Arrow.Mag, Arrow.Color, ShapeDepthPriority);
				}
			}

			if (Shapes.CoordinateSystems.Num() > 0)
			{
				TRACE_CPUPROFILER_EVENT_SCOPE(DbgDraw_VLog_Emit_CoordSystems);
				for (const FDebugRenderSceneProxy::FCoordinateSystem& Axes : Shapes.CoordinateSystems)
				{
					Sink.DrawCoordinateSystem(Axes.AxisLoc, Axes.AxisRot, Axes.Scale, Axes.Thickness, ShapeDepthPriority);
				}
			}

			if (Shapes.Cones.Num() > 0)
			{
				TRACE_CPUPROFILER_EVENT_SCOPE(DbgDraw_VLog_Emit_Cones);
				for (const FDebugRenderSceneProxy::FCone& Cone : Shapes.Cones)
				{
					// FCone stores a 4x4 transforming a unit cone (apex at origin, axis +X, unit length) into world space.
					// Decompose to Origin/Direction/Length: origin = translation; transformed X axis gives direction + length via Size().
					// Matches DrawWireCone's convention (PrimitiveDrawingUtils.cpp): ConeDirection = (1, 0, 0), ConeLength as scalar.
					const FVector Origin = Cone.ConeToWorld.GetOrigin();
					const FVector AxisX = Cone.ConeToWorld.TransformVector(FVector(1.0, 0.0, 0.0));
					const double Length = AxisX.Size();
					const FVector Direction = Length > UE_KINDA_SMALL_NUMBER ? (AxisX / Length) : FVector::ForwardVector;
					if (ShouldEmitSolid(Cone.DrawTypeOverride))
					{
						Sink.DrawSolidCone(Origin, Direction, static_cast<float>(Length), Cone.Angle1, Cone.Angle2, RingSegments, Cone.Color, ShapeDepthPriority);
					}
					if (ShouldEmitWire(Cone.DrawTypeOverride))
					{
						Sink.DrawCone(Origin, Direction, static_cast<float>(Length), Cone.Angle1, Cone.Angle2, RingSegments, Cone.Color, Cone.Thickness, ShapeDepthPriority);
					}
				}
			}

			if (Shapes.Meshes.Num() > 0)
			{
				TRACE_CPUPROFILER_EVENT_SCOPE(DbgDraw_VLog_Emit_Meshes);
				// Per-mesh temp buffers convert FVector3f -> FVector and uint32 -> int32 indices to match IDebugDrawShapeSink::DrawMesh.
				// TInlineAllocator keeps the typical small-triangle case at zero heap allocations; spills to heap over budget.
				TArray<FVector, TInlineAllocator<32>> MeshVerts;
				TArray<int32, TInlineAllocator<64>> MeshIndices;
				for (const FDebugRenderSceneProxy::FMesh& Mesh : Shapes.Meshes)
				{
					MeshVerts.Reset(Mesh.Vertices.Num());
					for (const FDynamicMeshVertex& Vert : Mesh.Vertices)
					{
						MeshVerts.Add(FVector(Vert.Position));
					}
					MeshIndices.Reset(Mesh.Indices.Num());
					for (uint32 Index : Mesh.Indices)
					{
						MeshIndices.Add(static_cast<int32>(Index));
					}
					Sink.DrawMesh(MeshVerts, MeshIndices, Mesh.Color, ShapeDepthPriority);
				}
			}
		}

		if (Shapes.Texts.Num() > 0)
		{
			TRACE_CPUPROFILER_EVENT_SCOPE(DbgDraw_VLog_Emit_Labels);
			// Pre-cull against the canvas frustum so off-screen labels never reach the sink's GT-side check; matches EmitLabel in VisualLogEntryRenderer.cpp.
			// Labels render AlwaysOnTop so they stay readable through world geometry, matching RewindDebugger replay and the immediate-render sink.
			const FConvexVolume* CullingFrustum = (Canvas != nullptr && Canvas->SceneView != nullptr) ? &Canvas->SceneView->GetCullingFrustum() : nullptr;

			for (const FDebugRenderSceneProxy::FText3d& Label : Shapes.Texts)
			{
				bool bSkipFrustumCull = false;
				if (CullingFrustum != nullptr)
				{
					if (!CullingFrustum->IntersectPoint(Label.Location))
					{
						continue;
					}
					bSkipFrustumCull = true;
				}
				Sink.DrawLabel(Label.Location, Label.Text, Label.Color, bSkipFrustumCull);
			}
		}
	}

	static void DispatchAllSources(UCanvas* Canvas, APlayerController*);
}

namespace UE::VisualLogger::ShaderPipeline
{

bool IsEnabled()
{
	using namespace Private;
	if (CVarUseShaderPipeline.GetValueOnGameThread() == 0)
	{
		return false;
	}

	// Require an IDebugDrawShapeSink implementation before honoring the CVar.
	// Without one, CreateDebugSceneProxy would return nullptr while the dispatch loop has no sink to forward to - silent-shape failure.
	// Treat the CVar as a request; fall back to the proxy path when the DebugDraw plugin is unloaded.
	return UE::Debug::TryGetShapeSink() != nullptr;
}

bool IsHitProxyRefreshPass(const UCanvas* Canvas)
{
	// Null any-step in the chain means we are NOT on the hit-proxy pass (treat as the regular visible draw cycle).
	return Canvas != nullptr
		&& Canvas->SceneView != nullptr
		&& Canvas->SceneView->Family != nullptr
		&& Canvas->SceneView->Family->EngineShowFlags.HitProxies;
}

void EmitTimeline(const AVisualLoggerRenderingActorBase::FTimelineDebugShapes& Shapes, UCanvas* Canvas)
{
	// Public test-callable wrapper: resolves the sink per call, then delegates to Private::EmitTimelineToSink.
	// DispatchAllSources resolves the sink once per frame and calls EmitTimelineToSink directly so it does not pay the lookup per source.
	if (IDebugDrawShapeSink* const Sink = UE::Debug::TryGetShapeSink())
	{
		Private::EmitTimelineToSink(*Sink, Shapes, Canvas);
	}
}

namespace Private
{
	void DispatchAllSources(UCanvas* Canvas, APlayerController*)
	{
		if (!IsEnabled())
		{
			return;
		}
		if (IsHitProxyRefreshPass(Canvas))
		{
			return;
		}

		// Resolve the sink once for the whole dispatch; IsEnabled above already confirmed it is non-null, but re-check defensively.
		IDebugDrawShapeSink* const Sink = UE::Debug::TryGetShapeSink();
		if (Sink == nullptr)
		{
			return;
		}

		TRACE_CPUPROFILER_EVENT_SCOPE(DbgDraw_VLog_DispatchAllSources);

		for (AVisualLoggerRenderingActorBase* Source : GTimelineSources)
		{
			// Belt-and-suspenders for the actor-destroyed-mid-frame edge case; Register/Unregister handle the normal lifecycle.
			if (!IsValid(Source))
			{
				continue;
			}
			Source->IterateDebugShapes([Sink, Canvas](const AVisualLoggerRenderingActorBase::FTimelineDebugShapes& Shapes)
				{
					EmitTimelineToSink(*Sink, Shapes, Canvas);
				});
		}
	}

	// Register the dispatch callback at EndOfEngineInit (when UDebugDrawService is up).
	// Unregister on OnEnginePreExit so the slot is released before module-static destruction races UDebugDrawService teardown.
	[[maybe_unused]] static FDelayedAutoRegisterHelper GTimelineDispatchRegistrar(
		EDelayedRegisterRunPhase::EndOfEngineInit,
		[]()
		{
			GTimelineDispatchHandle = UDebugDrawService::Register(TEXT("VisLog"),
				FDebugDrawDelegate::CreateStatic(&DispatchAllSources));
			ensureMsgf(GTimelineDispatchHandle.IsValid(), TEXT("UDebugDrawService::Register(\"VisLog\") returned an invalid handle - the show flag is likely missing or renamed; shader-pipeline replay will not render."));
			FCoreDelegates::OnEnginePreExit.AddLambda([]()
			{
				if (GTimelineDispatchHandle.IsValid())
				{
					UDebugDrawService::Unregister(GTimelineDispatchHandle);
					GTimelineDispatchHandle.Reset();
				}
			});
		});
}

void RegisterTimelineSource(AVisualLoggerRenderingActorBase& Source)
{
	Private::GTimelineSources.AddUnique(&Source);
}

void UnregisterTimelineSource(AVisualLoggerRenderingActorBase& Source)
{
	Private::GTimelineSources.RemoveSwap(&Source);
}

} // namespace UE::VisualLogger::ShaderPipeline

#endif // UE_DEBUG_VISUALIZER_TOOL_ENABLED
