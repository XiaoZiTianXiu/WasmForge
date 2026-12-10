// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "VisualLoggerRenderingActorBase.h"

#if WITH_TESTS && UE_DEBUG_VISUALIZER_TOOL_ENABLED

#include "Debug/DebugDrawShapeSink.h"
#include "VisualLoggerShaderPipeline.h"
#include "DebugRenderSceneProxy.h"
#include "Features/IModularFeatures.h"
#include "HAL/IConsoleManager.h"
#include "Math/Box.h"
#include "Math/Color.h"
#include "Math/Quat.h"
#include "Math/Transform.h"
#include "Math/Vector.h"
#include "Tests/TestHarnessAdapter.h"

namespace VisualLoggerTest
{
	/**
	 * Recording IDebugDrawShapeSink that captures per-method call counts and the argument values needed by the assertions below.
	 * Only the shape methods that the tests exercise are overridden; everything else falls through to the base no-op.
	 */
	class FRecordingSink final : public IDebugDrawShapeSink
	{
	public:
		struct FSphereRecord
		{
			FVector Center;
			float Radius;
			int32 Segments;
			FColor Color;
		};

		struct FBoxRecord
		{
			FVector Center;
			FVector Extent;
			FQuat Rotation;
			FColor Color;
		};

		int32 WireSphereCalls = 0;
		int32 SolidSphereCalls = 0;
		int32 WireBoxCalls = 0;
		int32 SolidBoxCalls = 0;
		int32 LineCalls = 0;
		int32 LabelCalls = 0;
		int32 ConeCalls = 0;
		int32 SolidConeCalls = 0;
		int32 MeshCalls = 0;
		int32 CylinderCalls = 0;
		int32 SolidCylinderCalls = 0;
		int32 CapsuleCalls = 0;
		int32 SolidCapsuleCalls = 0;
		int32 CircleCalls = 0;
		int32 SolidCircleCalls = 0;
		int32 ArrowCalls = 0;
		int32 CoordinateSystemCalls = 0;
		TArray<FSphereRecord> Spheres;
		TArray<FBoxRecord> Boxes;

		virtual void DrawLine(const FVector& /*Start*/, const FVector& /*End*/, const FColor& /*Color*/, float /*Thickness*/, uint8 /*DepthPriority*/) override
		{
			++LineCalls;
		}
		virtual void DrawSphere(const FVector& Center, const float Radius, const int32 Segments, const FColor& Color, float /*Thickness*/, uint8 /*DepthPriority*/) override
		{
			++WireSphereCalls;
			Spheres.Add({ Center, Radius, Segments, Color });
		}
		virtual void DrawSolidSphere(const FVector& Center, const float Radius, const int32 Segments, const FColor& Color, uint8 /*DepthPriority*/) override
		{
			++SolidSphereCalls;
			Spheres.Add({ Center, Radius, Segments, Color });
		}
		virtual void DrawBox(const FVector& Center, const FVector& Extent, const FQuat& Rotation, const FColor& Color, float /*Thickness*/, uint8 /*DepthPriority*/) override
		{
			++WireBoxCalls;
			Boxes.Add({ Center, Extent, Rotation, Color });
		}
		virtual void DrawSolidBox(const FVector& Center, const FVector& Extent, const FQuat& Rotation, const FColor& Color, uint8 /*DepthPriority*/) override
		{
			++SolidBoxCalls;
			Boxes.Add({ Center, Extent, Rotation, Color });
		}
		virtual void DrawLabel(const FVector& /*WorldLocation*/, FStringView /*Description*/, const FColor& /*Color*/, bool /*bSkipFrustumCull*/) override
		{
			++LabelCalls;
		}
		virtual void DrawCone(const FVector& /*Origin*/, const FVector& /*Direction*/, float /*Length*/, float /*AngleWidth*/, float /*AngleHeight*/, int32 /*NumSides*/, const FColor& /*Color*/, float /*Thickness*/, uint8 /*DepthPriority*/) override
		{
			++ConeCalls;
		}
		virtual void DrawSolidCone(const FVector& /*Origin*/, const FVector& /*Direction*/, float /*Length*/, float /*AngleWidth*/, float /*AngleHeight*/, int32 /*NumSides*/, const FColor& /*Color*/, uint8 /*DepthPriority*/) override
		{
			++SolidConeCalls;
		}
		virtual void DrawMesh(TArrayView<const FVector> /*Verts*/, TArrayView<const int32> /*Indices*/, const FColor& /*Color*/, uint8 /*DepthPriority*/) override
		{
			++MeshCalls;
		}
		virtual void DrawCylinder(const FVector& /*Start*/, const FVector& /*End*/, float /*Radius*/, int32 /*Segments*/, const FColor& /*Color*/, float /*Thickness*/, uint8 /*DepthPriority*/) override
		{
			++CylinderCalls;
		}
		virtual void DrawSolidCylinder(const FVector& /*Start*/, const FVector& /*End*/, float /*Radius*/, int32 /*Segments*/, const FColor& /*Color*/, uint8 /*DepthPriority*/) override
		{
			++SolidCylinderCalls;
		}
		virtual void DrawCapsule(const FVector& /*Center*/, float /*HalfHeight*/, float /*Radius*/, const FQuat& /*Rotation*/, const FColor& /*Color*/, float /*Thickness*/, uint8 /*DepthPriority*/) override
		{
			++CapsuleCalls;
		}
		virtual void DrawSolidCapsule(const FVector& /*Center*/, float /*HalfHeight*/, float /*Radius*/, const FQuat& /*Rotation*/, const FColor& /*Color*/, uint8 /*DepthPriority*/) override
		{
			++SolidCapsuleCalls;
		}
		virtual void DrawCircle(const FVector& /*Center*/, const FVector& /*UpAxis*/, float /*Radius*/, int32 /*NumSides*/, const FColor& /*Color*/, float /*Thickness*/, uint8 /*DepthPriority*/) override
		{
			++CircleCalls;
		}
		virtual void DrawSolidCircle(const FVector& /*Center*/, const FVector& /*UpAxis*/, float /*Radius*/, int32 /*NumSides*/, const FColor& /*Color*/, uint8 /*DepthPriority*/) override
		{
			++SolidCircleCalls;
		}
		virtual void DrawArrow(const FVector& /*Start*/, const FVector& /*End*/, float /*Mag*/, const FColor& /*Color*/, uint8 /*DepthPriority*/) override
		{
			++ArrowCalls;
		}
		virtual void DrawCoordinateSystem(const FVector& /*Location*/, const FRotator& /*Rotation*/, float /*Scale*/, float /*Thickness*/, uint8 /*DepthPriority*/) override
		{
			++CoordinateSystemCalls;
		}
	};

	/**
	 * RAII swap of the registered IDebugDrawShapeSink with a caller-provided test sink.
	 * Captures every currently-registered sink, unregisters them (each unregister fires the cached-pointer clear if cached==target).
	 * Then registers the test sink so the cache holds it.
	 * On destruction the test sink is unregistered and the saved production sinks are re-registered in their original order, restoring the cache for subsequent tests.
	 */
	class FScopedTestSink
	{
	public:
		explicit FScopedTestSink(IDebugDrawShapeSink& InTestSink)
			: TestSink(InTestSink)
		{
			// Prime the cache via a single IsEnabled call so EnsureSinkCacheInit runs while the production sinks are still registered.
			// If we did not do this and the cache had not been touched yet, the lazy init would pick up the test sink at call time and skip the production save/restore round-trip.
			(void)UE::VisualLogger::ShaderPipeline::IsEnabled();

			IModularFeatures& Features = IModularFeatures::Get();
			const FName Name = IDebugDrawShapeSink::GetModularFeatureName();
			SavedSinks = Features.GetModularFeatureImplementations<IDebugDrawShapeSink>(Name);
			for (IDebugDrawShapeSink* Sink : SavedSinks)
			{
				if (Sink != nullptr)
				{
					Features.UnregisterModularFeature(Name, Sink);
				}
			}
			Features.RegisterModularFeature(Name, &TestSink);
		}

		~FScopedTestSink()
		{
			IModularFeatures& Features = IModularFeatures::Get();
			const FName Name = IDebugDrawShapeSink::GetModularFeatureName();
			Features.UnregisterModularFeature(Name, &TestSink);
			for (IDebugDrawShapeSink* Sink : SavedSinks)
			{
				if (Sink != nullptr)
				{
					Features.RegisterModularFeature(Name, Sink);
				}
			}
		}

	private:
		IDebugDrawShapeSink& TestSink;
		TArray<IDebugDrawShapeSink*> SavedSinks;
	};

	/** RAII force vislog.UseShaderPipeline=1 for the test, restored to the prior value on destruction. */
	class FScopedShaderPipelineEnabled
	{
	public:
		FScopedShaderPipelineEnabled()
		{
			CVar = IConsoleManager::Get().FindConsoleVariable(TEXT("vislog.UseShaderPipeline"));
			if (CVar != nullptr)
			{
				SavedValue = CVar->GetInt();
				CVar->Set(1, ECVF_SetByCode);
			}
		}

		~FScopedShaderPipelineEnabled()
		{
			if (CVar != nullptr)
			{
				CVar->Set(SavedValue, ECVF_SetByCode);
			}
		}

	private:
		IConsoleVariable* CVar = nullptr;
		int32 SavedValue = 0;
	};
}

/**
 * FDebugBox with non-identity Transform.Scale3D must produce Extent = LocalExtent * Scale3D on the shader path.
 * Without the scale multiplication the box renders at its local extent; any UE_VLOG_OBOX of a scaled actor's bounds then shrinks/grows on the wrong side of the legacy/shader gate.
 */
TEST_CASE_NAMED(
	FVLogShaderPipelineBoxScaleTest,
	"Developer::LogVisualizer::ShaderPipeline::BoxScaleAppliedToExtent",
	"[LogVisualizer][VisualLogger]")
{
	using namespace VisualLoggerTest;

	FRecordingSink Sink;
	FScopedShaderPipelineEnabled CVarScope;
	FScopedTestSink SinkScope(Sink);

	AVisualLoggerRenderingActorBase::FTimelineDebugShapes Shapes;
	const FBox LocalBox(FVector(-10.0, -10.0, -10.0), FVector(10.0, 10.0, 10.0));
	const FTransform Transform(FQuat::Identity, FVector::ZeroVector, FVector(2.0, 3.0, 0.5));
	Shapes.Boxes.Add(FDebugRenderSceneProxy::FDebugBox(LocalBox, FColor::Red, Transform, FDebugRenderSceneProxy::EDrawType::WireMesh));

	UE::VisualLogger::ShaderPipeline::EmitTimeline(Shapes, /*Canvas=*/nullptr);

	CHECK(Sink.WireBoxCalls == 1);
	CHECK(Sink.SolidBoxCalls == 0);
	REQUIRE(Sink.Boxes.Num() == 1);
	CHECK(Sink.Boxes[0].Extent.Equals(FVector(20.0, 30.0, 5.0)));
}

/**
 * A sphere with EDrawType::Invalid (the default for VLog producers that did not opt into a specific draw type) must emit BOTH solid and wire.
 * Matches the legacy FVisualLoggerSceneProxy::SolidAndWireMeshes default that fired for any shape without an explicit override.
 * Producers that explicitly chose WireMesh or SolidMesh stay mutually exclusive (covered by the sibling test below).
 */
TEST_CASE_NAMED(
	FVLogShaderPipelineInvalidDrawTypeEmitsBothTest,
	"Developer::LogVisualizer::ShaderPipeline::InvalidDrawTypeEmitsWireAndSolid",
	"[LogVisualizer][VisualLogger]")
{
	using namespace VisualLoggerTest;

	FRecordingSink Sink;
	FScopedShaderPipelineEnabled CVarScope;
	FScopedTestSink SinkScope(Sink);

	AVisualLoggerRenderingActorBase::FTimelineDebugShapes Shapes;
	Shapes.Points.Add(FDebugRenderSceneProxy::FSphere(100.0f, FVector::ZeroVector, FLinearColor::Green, FDebugRenderSceneProxy::EDrawType::Invalid));

	UE::VisualLogger::ShaderPipeline::EmitTimeline(Shapes, /*Canvas=*/nullptr);

	CHECK(Sink.SolidSphereCalls == 1);
	CHECK(Sink.WireSphereCalls == 1);
}

/**
 * Spheres with an explicit WireMesh or SolidMesh DrawTypeOverride must remain mutually exclusive - only the matching tier fires.
 * Corollary to the EDrawType::Invalid test above: opt-in producers do not pay the wire+solid double-emit.
 */
TEST_CASE_NAMED(
	FVLogShaderPipelineExplicitDrawTypeIsExclusiveTest,
	"Developer::LogVisualizer::ShaderPipeline::ExplicitDrawTypeStaysExclusive",
	"[LogVisualizer][VisualLogger]")
{
	using namespace VisualLoggerTest;

	FRecordingSink Sink;
	FScopedShaderPipelineEnabled CVarScope;
	FScopedTestSink SinkScope(Sink);

	AVisualLoggerRenderingActorBase::FTimelineDebugShapes Shapes;
	Shapes.Points.Add(FDebugRenderSceneProxy::FSphere(50.0f, FVector(100.0, 0.0, 0.0), FLinearColor::Red, FDebugRenderSceneProxy::EDrawType::WireMesh));
	Shapes.Points.Add(FDebugRenderSceneProxy::FSphere(50.0f, FVector(200.0, 0.0, 0.0), FLinearColor::Blue, FDebugRenderSceneProxy::EDrawType::SolidMesh));

	UE::VisualLogger::ShaderPipeline::EmitTimeline(Shapes, /*Canvas=*/nullptr);

	CHECK(Sink.WireSphereCalls == 1);
	CHECK(Sink.SolidSphereCalls == 1);
}

/**
 * An empty FTimelineDebugShapes must produce zero sink calls of any kind.
 * Guards against the per-shape `if (Shapes.X.Num() > 0)` gates regressing such that an empty array still walks into the TRACE scope or dispatches a stray sink call.
 */
TEST_CASE_NAMED(
	FVLogShaderPipelineEmptyShapesNoDispatchTest,
	"Developer::LogVisualizer::ShaderPipeline::EmptyShapesNoDispatch",
	"[LogVisualizer][VisualLogger]")
{
	using namespace VisualLoggerTest;

	FRecordingSink Sink;
	FScopedShaderPipelineEnabled CVarScope;
	FScopedTestSink SinkScope(Sink);

	AVisualLoggerRenderingActorBase::FTimelineDebugShapes EmptyShapes;
	UE::VisualLogger::ShaderPipeline::EmitTimeline(EmptyShapes, /*Canvas=*/nullptr);

	CHECK(Sink.LineCalls == 0);
	CHECK(Sink.WireSphereCalls == 0);
	CHECK(Sink.SolidSphereCalls == 0);
	CHECK(Sink.WireBoxCalls == 0);
	CHECK(Sink.SolidBoxCalls == 0);
	CHECK(Sink.LabelCalls == 0);
	CHECK(Sink.ConeCalls == 0);
	CHECK(Sink.SolidConeCalls == 0);
	CHECK(Sink.MeshCalls == 0);
	CHECK(Sink.CylinderCalls == 0);
	CHECK(Sink.SolidCylinderCalls == 0);
	CHECK(Sink.CapsuleCalls == 0);
	CHECK(Sink.SolidCapsuleCalls == 0);
	CHECK(Sink.CircleCalls == 0);
	CHECK(Sink.SolidCircleCalls == 0);
	CHECK(Sink.ArrowCalls == 0);
	CHECK(Sink.CoordinateSystemCalls == 0);
}

/**
 * Segments threaded into DrawSphere must respect the UE.DebugDraw.SphereMaxSides cap (default 12).
 * EmitTimeline passes RingSegmentsRequested (24) but clamps against the SphereMaxSides CVar before reaching the sink; the effective value at the sink must be FMath::Min(24, SphereMaxSides).
 * If the cap CVar is unavailable the test runs against the requested value as a fallback (matches the call-site behavior).
 */
TEST_CASE_NAMED(
	FVLogShaderPipelineSegmentsRespectSphereMaxSidesTest,
	"Developer::LogVisualizer::ShaderPipeline::SegmentsRespectSphereMaxSides",
	"[LogVisualizer][VisualLogger]")
{
	using namespace VisualLoggerTest;

	FRecordingSink Sink;
	FScopedShaderPipelineEnabled CVarScope;
	FScopedTestSink SinkScope(Sink);

	AVisualLoggerRenderingActorBase::FTimelineDebugShapes Shapes;
	Shapes.Points.Add(FDebugRenderSceneProxy::FSphere(75.0f, FVector::ZeroVector, FLinearColor::White, FDebugRenderSceneProxy::EDrawType::WireMesh));

	UE::VisualLogger::ShaderPipeline::EmitTimeline(Shapes, /*Canvas=*/nullptr);

	REQUIRE(Sink.Spheres.Num() == 1);
	int32 ExpectedSegments = 24;
	if (IConsoleVariable* MaxSidesVar = IConsoleManager::Get().FindConsoleVariable(TEXT("UE.DebugDraw.SphereMaxSides")))
	{
		const int32 MaxSides = MaxSidesVar->GetInt();
		if (MaxSides > 0)
		{
			ExpectedSegments = FMath::Min(ExpectedSegments, MaxSides);
		}
	}
	CHECK(Sink.Spheres[0].Segments == ExpectedSegments);
}

#endif // WITH_TESTS && UE_DEBUG_VISUALIZER_TOOL_ENABLED
