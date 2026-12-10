// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Elements/Spline/PCGTrapezoidalDecomposition.h"

#include "Data/PCGSplineData.h"
#include "Data/PCGBasePointData.h"
#include "Data/PCGPolygon2DData.h"

#include "PCGContext.h"
#include "PCGElement.h"
#include "Helpers/PCGHelpers.h"

#include "Curve/GeneralPolygon2.h"
#include "CompGeom/FitOrientedBox2.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(PCGTrapezoidalDecomposition)

#define LOCTEXT_NAMESPACE "PCGTrapezoidalDecompositionElement"

namespace PCGTrapezoidalDecompositionConstants
{
	const FName DecomposedPointsLabel = TEXT("DecomposedPoints");
}

namespace PCGTrapezoidalDecomposition
{
	enum class EShapeType : int32
	{
		None = 0,
		Triangle = 1,
		Rectangle = 2,
	};

	/** A single decomposed shape in local 2D (U,V) space: a right-angle Corner plus two perpendicular leg
	 *  vectors (LegA -> mesh local +X, LegB -> mesh local +Y). Axis-aligned wedges/rectangles use legs along
	 *  the U/V axes; "spike" fill triangles use arbitrarily-oriented legs. */
	struct FShape2D
	{
		FShape2D(EShapeType InType, FVector2D InCorner, FVector2D InLegA, FVector2D InLegB)
			: Type(static_cast<int32>(InType))
			, Corner(InCorner)
			, LegA(InLegA)
			, LegB(InLegB)
		{}

		int32 Type = static_cast<int32>(EShapeType::None);
		FVector2D Corner = FVector2D::ZeroVector;
		FVector2D LegA = FVector2D::ZeroVector;
		FVector2D LegB = FVector2D::ZeroVector;
	};

	struct FTrapezoid
	{
		double XL = 0.0;
		double XR = 0.0;
		double BL = 0.0; // bottom at left
		double TL = 0.0; // top at left
		double BR = 0.0; // bottom at right
		double TR = 0.0; // top at right
	};

	/** Run a callback on the outer contour, then on each hole contour. Iterating every contour is what lets
	 *  the even-odd sweep below carve holes out of a polygon-with-holes. */
	template <typename FuncType>
	static void ForEachContour(const UE::Geometry::FGeneralPolygon2d& Poly, FuncType&& Func)
	{
		Func(Poly.GetOuter());
		for (const UE::Geometry::FPolygon2d& Hole : Poly.GetHoles())
		{
			Func(Hole);
		}
	}

	/** Unique, ascending U coordinates of every contour's vertices (deduplicated within Eps). Hole vertices
	 *  must be included so a strip never spans a hole extremity (which would shift the crossing count mid-strip). */
	static TArray<double> UniqueSortedXs(const UE::Geometry::FGeneralPolygon2d& Poly, double Eps)
	{
		TArray<double> Xs;
		ForEachContour(Poly, [&Xs](const UE::Geometry::FPolygon2d& Contour)
		{
			for (const FVector2d& V : Contour.GetVertices())
			{
				Xs.Add(V.X);
			}
		});
		Xs.Sort();

		TArray<double> Unique;
		Unique.Reserve(Xs.Num());
		for (double X : Xs)
		{
			if (Unique.Num() == 0 || FMath::Abs(X - Unique.Last()) > Eps)
			{
				Unique.Add(X);
			}
		}
		return Unique;
	}

	/** Sorted ascending Y values where any contour's edges cross the vertical line at X + Bias (half-open
	 *  rule). Gathering crossings from the outer + every hole, then even-odd pairing them, is what excludes
	 *  hole interiors: a line through a hole adds two crossings whose between-span is an odd (outside) interval. */
	static TArray<double> YIntersectionsAtX(const UE::Geometry::FGeneralPolygon2d& Poly, double X, double Bias)
	{
		const double XX = X + Bias;
		TArray<double> Ys;
		ForEachContour(Poly, [&Ys, XX](const UE::Geometry::FPolygon2d& Contour)
		{
			const TArray<FVector2d>& V = Contour.GetVertices();
			const int32 N = V.Num();
			for (int32 i = 0; i < N; ++i)
			{
				const FVector2d& A = V[i];
				const FVector2d& B = V[(i + 1) % N];
				const double X1 = A.X;
				const double Y1 = A.Y;
				const double X2 = B.X;
				const double Y2 = B.Y;
				if ((X1 <= XX && XX < X2) || (X2 <= XX && XX < X1))
				{
					// The half-open guard above guarantees X1 != X2 here, so the division is safe. Vertical edges
					// sit on strip boundaries (a vertex X) and are covered by their neighbouring strips.
					const double T = (XX - X1) / (X2 - X1);
					Ys.Add(Y1 + T * (Y2 - Y1));
				}
			}
		});
		Ys.Sort();
		return Ys;
	}

	/** Build one trapezoid per vertical strip x [pair of stacked crossings]. */
	static TArray<FTrapezoid> BuildTrapezoids(const UE::Geometry::FGeneralPolygon2d& Poly, double Eps)
	{
		TArray<FTrapezoid> Traps;
		const TArray<double> Xs = UniqueSortedXs(Poly, Eps);
		for (int32 i = 0; i + 1 < Xs.Num(); ++i)
		{
			const double XL = Xs[i];
			const double XR = Xs[i + 1];
			if (XR - XL <= Eps)
			{
				continue;
			}

			// Sample each strip boundary just inside the strip, with mirrored biases (+Eps left, -Eps right).
			// Sampling the left edge exactly at the vertex X is fragile: when two near-coincident vertex Xs
			// (e.g. the ends of a near-vertical edge after reorientation) are deduplicated into one strip
			// boundary, the half-open test can miss the edge anchored at the other X and drop a crossing,
			// collapsing the strip to a triangle and under-covering the polygon.
			const TArray<double> YL = YIntersectionsAtX(Poly, XL, Eps);
			const TArray<double> YR = YIntersectionsAtX(Poly, XR, -Eps);
			if (YL.Num() == 0 || YR.Num() == 0)
			{
				continue;
			}

			int32 M = FMath::Min(YL.Num(), YR.Num());
			if (M % 2 == 1)
			{
				M -= 1;
			}

			for (int32 k = 0; k + 1 < M; k += 2)
			{
				FTrapezoid Tz;
				Tz.XL = XL;
				Tz.XR = XR;
				Tz.BL = YL[k];
				Tz.TL = YL[k + 1];
				Tz.BR = YR[k];
				Tz.TR = YR[k + 1];
				Traps.Add(Tz);
			}
		}
		return Traps;
	}

	/** Emit the inside right triangle between a strip edge ((XL,EdgeL)->(XR,EdgeR)) and the horizontal
	 *  cut line y=Yc. bTopEdge=true: interior is BELOW the edge and ABOVE Yc (top wedge); false: interior
	 *  is ABOVE the edge and BELOW Yc (bottom wedge). The triangle is clipped to stay strictly inside the
	 *  trapezoid (it becomes a partial-width crossing triangle when the edge passes Yc), so it never
	 *  overspills the polygon. Emits nothing when the interior region is degenerate (e.g. a thin tip). */
	static void EmitEdgeWedge(double XL, double XR, double EdgeL, double EdgeR, double Yc, bool bTopEdge, double Tol, TArray<FShape2D>& OutShapes)
	{
		// Signed height of each edge endpoint measured toward the trapezoid interior.
		const double HeightL = (EdgeL - Yc) * (bTopEdge ? 1 : -1);
		const double HeightR = (EdgeR - Yc) * (bTopEdge ? 1 : -1);

		// X where the edge crosses y=Yc (clamped to the strip); used when the far endpoint is past Yc.
		// Global capture because there are a lot of variables to capture.
		auto CrossingX = [&]() -> double
		{
			if (FMath::Abs(EdgeR - EdgeL) < Tol)
			{
				return XR;
			}
			const double Param = (Yc - EdgeL) / (EdgeR - EdgeL);
			return FMath::Clamp(XL + Param * (XR - XL), XL, XR);
		};

		if (HeightL > Tol)
		{
			// Left endpoint is the interior corner. Right angle at (XL, Yc); vertical leg to (XL, EdgeL),
			// horizontal leg toward the far endpoint (or the crossing point if the edge passes Yc).
			const double Xc = (FMath::Abs(HeightR) <= Tol) ? XR : CrossingX();
			OutShapes.Emplace(EShapeType::Triangle, FVector2D(XL, Yc), FVector2D(Xc - XL, 0.0), FVector2D(0.0, EdgeL - Yc));
		}
		else if (HeightR > Tol)
		{
			// Right endpoint is the interior corner. Right angle at (XR, Yc).
			const double Xc = (FMath::Abs(HeightL) <= Tol) ? XL : CrossingX();
			OutShapes.Emplace(EShapeType::Triangle, FVector2D(XR, Yc), FVector2D(Xc - XR, 0.0), FVector2D(0.0, EdgeR - Yc));
		}
		// else: the interior region is degenerate (a thin spike tip) -> emit nothing (no overspill).
	}

	/** Split an arbitrary triangle (P, Q, R in local U/V) into two right triangles by dropping the altitude
	 *  from the vertex opposite the longest edge (its foot always lies on that edge). Each right triangle is
	 *  stored as its right-angle corner (the foot) plus two perpendicular leg vectors. Used to fill "spike"
	 *  strips that cannot be tiled by axis-aligned right triangles. */
	static void SplitTriangleToRightTriangles(const FVector2D& P, const FVector2D& Q, const FVector2D& R, double Tol, TArray<FShape2D>& OutShapes)
	{
		const double LenPQ = (Q - P).SizeSquared();
		const double LenQR = (R - Q).SizeSquared();
		const double LenRP = (P - R).SizeSquared();

		// Apex = vertex opposite the longest edge; (E0, E1) = that edge's endpoints.
		FVector2D Apex, E0, E1;
		if (LenPQ >= LenQR && LenPQ >= LenRP)
		{
			Apex = R; E0 = P; E1 = Q;
		}
		else if (LenQR >= LenRP)             
		{
			Apex = P; E0 = Q; E1 = R;
		}
		else                                 
		{
			Apex = Q; E0 = R; E1 = P;
		}

		const FVector2D Edge = E1 - E0;
		const double EdgeLenSq = Edge.SizeSquared();
		if (EdgeLenSq < Tol * Tol)
		{
			return;
		}

		const double Param = FVector2D::DotProduct(Apex - E0, Edge) / EdgeLenSq;
		const FVector2D Foot = E0 + Param * Edge; // altitude foot on the longest edge
		const FVector2D LegToApex = Apex - Foot;  // altitude leg (perpendicular to the edge)

		const FVector2D Ends[2] = { E0, E1 };
		for (const FVector2D& End : Ends)
		{
			const FVector2D LegToEnd = End - Foot;
			if (LegToApex.SizeSquared() <= Tol * Tol || LegToEnd.SizeSquared() <= Tol * Tol)
			{
				continue;
			}

			// Corner = Foot, right angle at the altitude foot
			OutShapes.Emplace(EShapeType::Triangle, Foot, LegToApex, LegToEnd);
		}
	}

	/** Decompose one trapezoid into right triangles + an optional central rectangle. When the horizontal
	 *  band Y0 < Y1 exists the strip splits cleanly into an axis-aligned bottom wedge, central rectangle and
	 *  top wedge. When a vertex makes the strip a "spike" (Y0 >= Y1) there is no band, so the (convex)
	 *  trapezoid region is triangulated and each triangle is split into two right triangles -- filling the
	 *  whole region with no overspill and no gap. */
	static void DecomposeTrapezoid(const FTrapezoid& T, double Tol, TArray<FShape2D>& OutShapes)
	{
		const double XL = T.XL, XR = T.XR;
		const double BL = T.BL, BR = T.BR, TR = T.TR, TL = T.TL;
		const double Y0 = FMath::Max(BL, BR); // highest the bottom edge reaches across the strip
		const double Y1 = FMath::Min(TL, TR); // lowest the top edge reaches across the strip

		if (Y1 - Y0 > Tol)
		{
			// Normal "fat" strip: axis-aligned bottom wedge + central rectangle + top wedge.
			EmitEdgeWedge(XL, XR, BL, BR, Y0, /*bTopEdge=*/false, Tol, OutShapes);
			EmitEdgeWedge(XL, XR, TL, TR, Y1, /*bTopEdge=*/true, Tol, OutShapes);
			
			OutShapes.Emplace(EShapeType::Rectangle, FVector2D(XL, Y0), FVector2D(XR - XL, 0.0), FVector2D(0.0, Y1 - Y0));
		}
		else
		{
			// Degenerate "spike" strip (no horizontal band): triangulate the convex trapezoid region and split
			// each triangle into two right triangles (arbitrary orientation). Degenerate sub-triangles drop out.
			const FVector2D A(XL, BL), B(XR, BR), C(XR, TR), D(XL, TL);
			SplitTriangleToRightTriangles(A, B, C, Tol, OutShapes);
			SplitTriangleToRightTriangles(A, C, D, Tol, OutShapes);
		}
	}
}

#if WITH_EDITOR
FName UPCGTrapezoidalDecompositionSettings::GetDefaultNodeName() const
{
	return FName(TEXT("TrapezoidalDecomposition"));
}

FText UPCGTrapezoidalDecompositionSettings::GetDefaultNodeTitle() const
{
	return LOCTEXT("NodeTitle", "Trapezoidal Decomposition");
}

FText UPCGTrapezoidalDecompositionSettings::GetNodeTooltipText() const
{
	return LOCTEXT("NodeTooltip", "Decomposes a closed, planar spline or 2D polygon (holes supported) into unit right-angled triangles and rectangles via vertical-strip (trapezoidal) decomposition.\n"
		"Outputs the original data and a point per decomposed shape (transform scale carries the shape size; ShapeType attribute: 0 none, 1 triangle, 2 rectangle).\n"
		"Assumes a simple, non-self-intersecting boundary (and holes strictly inside it); self-intersecting input may leave gaps.");
}
#endif // WITH_EDITOR

FPCGElementPtr UPCGTrapezoidalDecompositionSettings::CreateElement() const
{
	return MakeShared<FPCGTrapezoidalDecompositionElement>();
}

FPCGDataTypeIdentifier UPCGTrapezoidalDecompositionSettings::GetCurrentPinTypesID(const UPCGPin* InPin) const
{
	check(InPin);

	if (InPin->IsOutputPin())
	{
		if (InPin->Properties.Label == PCGPinConstants::DefaultOutputLabel)
		{
			return GetTypeUnionIDOfIncidentEdges(PCGPinConstants::DefaultInputLabel);
		}
		else if (InPin->Properties.Label == PCGTrapezoidalDecompositionConstants::DecomposedPointsLabel)
		{
			return InPin->Properties.AllowedTypes;
		}
	}

	return Super::GetCurrentPinTypesID(InPin);
}

TArray<FPCGPinProperties> UPCGTrapezoidalDecompositionSettings::InputPinProperties() const
{
	TArray<FPCGPinProperties> Properties;
	Properties.Emplace_GetRef(PCGPinConstants::DefaultInputLabel, EPCGDataType::Spline | EPCGDataType::Polygon2D).SetRequiredPin();
	return Properties;
}

TArray<FPCGPinProperties> UPCGTrapezoidalDecompositionSettings::OutputPinProperties() const
{
	TArray<FPCGPinProperties> Properties;
	Properties.Emplace(PCGPinConstants::DefaultOutputLabel, EPCGDataType::Spline | EPCGDataType::Polygon2D);
	Properties.Emplace(PCGTrapezoidalDecompositionConstants::DecomposedPointsLabel, EPCGDataType::Point);
	return Properties;
}

bool FPCGTrapezoidalDecompositionElement::ExecuteInternal(FPCGContext* InContext) const
{
	TRACE_CPUPROFILER_EVENT_SCOPE(FPCGTrapezoidalDecompositionElement::Execute);

	using namespace PCGTrapezoidalDecomposition;

	check(InContext);

	const UPCGTrapezoidalDecompositionSettings* Settings = InContext->GetInputSettings<UPCGTrapezoidalDecompositionSettings>();
	check(Settings);

	const int32 Subdivisions = FMath::Max(0, Settings->SubdivisionsPerSegment);

	for (const FPCGTaggedData& Input : InContext->InputData.GetInputsByPin(PCGPinConstants::DefaultInputLabel))
	{
		const UPCGSplineData* SplineData = Cast<const UPCGSplineData>(Input.Data);
		const UPCGPolygon2DData* PolygonData = Cast<const UPCGPolygon2DData>(Input.Data);
		if (!SplineData && !PolygonData)
		{
			continue;
		}

		// 1) Always pass the original data through, unchanged (spline or polygon).
		FPCGTaggedData& PassthroughOut = InContext->OutputData.TaggedData.Emplace_GetRef(Input);
		PassthroughOut.Pin = PCGPinConstants::DefaultOutputLabel;

		// 2) Gather the world-space contours (outer first, then any holes).
		TArray<TArray<FVector>> WorldContours;

		if (SplineData)
		{
			if (!SplineData->IsClosed())
			{
				PCGE_LOG_C(Warning, GraphAndLog, InContext, LOCTEXT("NotClosed", "Input spline is not a closed loop; skipping decomposition for it."));
				continue;
			}

			if (SplineData->GetNumSegments() < 3)
			{
				PCGE_LOG_C(Warning, GraphAndLog, InContext, LOCTEXT("TooFewVerts", "Closed input has fewer than 3 segments; skipping decomposition."));
				continue;
			}

			const int32 NumSegments = SplineData->GetNumSegments();
			TArray<FVector>& Ring = WorldContours.Emplace_GetRef();
			Ring.Reserve(NumSegments * (Subdivisions + 1));
			for (int32 Seg = 0; Seg < NumSegments; ++Seg)
			{
				const double SegLength = SplineData->GetSegmentLength(Seg);
				const int32 Steps = Subdivisions + 1;
				for (int32 Step = 0; Step < Steps; ++Step)
				{
					const double Distance = SegLength * (static_cast<double>(Step) / static_cast<double>(Steps));
					Ring.Add(SplineData->GetLocationAtDistance(Seg, Distance, /*bWorldSpace=*/true));
				}
			}
		}
		else
		{
			const UE::Geometry::FGeneralPolygon2d& InputPolygon = PolygonData->GetPolygon();
			if (InputPolygon.GetOuter().VertexCount() < 3)
			{
				PCGE_LOG_C(Warning, GraphAndLog, InContext, LOCTEXT("TooFewVerts", "Closed input has fewer than 3 segments; skipping decomposition."));
				continue;
			}

			// The polygon is 2D in its own plane: map each contour to world via its transform.
			const FTransform PolyTransform = PolygonData->GetTransform();
			auto AppendContour = [&WorldContours, &PolyTransform](const UE::Geometry::FPolygon2d& Contour)
			{
				TArray<FVector>& Ring = WorldContours.Emplace_GetRef();
				Ring.Reserve(Contour.VertexCount());
				for (const FVector2d& V : Contour.GetVertices())
				{
					Ring.Add(PolyTransform.TransformPosition(FVector(V.X, V.Y, 0.0)));
				}
			};
			AppendContour(InputPolygon.GetOuter());
			for (const UE::Geometry::FPolygon2d& Hole : InputPolygon.GetHoles())
			{
				AppendContour(Hole);
			}
		}

		// 3) Centroid + bounds over all contour points; then build an orthonormal local 2D basis (AxisU, AxisV).
		FVector MinB(std::numeric_limits<double>::max());
		FVector MaxB(-std::numeric_limits<double>::max());
		FVector Centroid = FVector::ZeroVector;
		int32 NumPoints = 0;
		for (const TArray<FVector>& Ring : WorldContours)
		{
			for (const FVector& V : Ring)
			{
				MinB = MinB.ComponentMin(V);
				MaxB = MaxB.ComponentMax(V);
				Centroid += V;
				++NumPoints;
			}
		}
		Centroid /= static_cast<double>(NumPoints);

		FVector AxisU = FVector::ForwardVector;
		FVector AxisV = FVector::RightVector;

		if (PolygonData)
		{
			// The polygon defines its own plane; use it directly so an arbitrarily oriented polygon is exact.
			const FTransform PolyTransform = PolygonData->GetTransform();
			AxisU = PolyTransform.GetUnitAxis(EAxis::X);
			AxisV = PolyTransform.GetUnitAxis(EAxis::Y);
		}
		else
		{
			// Pick the flattest world axis, then a cyclic right-handed basis so AxisU x AxisV = +FlatAxis.
			const FVector Extents = MaxB - MinB;
			int32 FlatAxis = 2; // default Z
			switch (Settings->ProjectionAxis)
			{
			case EPCGTrapezoidProjectionAxis::X:
				FlatAxis = 0;
				break;
			case EPCGTrapezoidProjectionAxis::Y:
				FlatAxis = 1;
				break;
			case EPCGTrapezoidProjectionAxis::Z:
				FlatAxis = 2;
				break;
			case EPCGTrapezoidProjectionAxis::Auto: // fall-through
			default:
				if (Extents.X <= Extents.Y && Extents.X <= Extents.Z)
				{
					FlatAxis = 0;
				}
				else if (Extents.Y <= Extents.X && Extents.Y <= Extents.Z)
				{
					FlatAxis = 1;
				}
				else
				{
					FlatAxis = 2;
				}

				break;
			}

			switch (FlatAxis)
			{
			case 0:
				AxisU = FVector::RightVector;
				AxisV = FVector::UpVector;
				break; // flat X -> (Y, Z)
			case 1:
				AxisU = FVector::UpVector;
				AxisV = FVector::ForwardVector;
				break; // flat Y -> (Z, X)
			default:
				AxisU = FVector::ForwardVector;
				AxisV = FVector::RightVector;
				break; // flat Z -> (X, Y)
			}
		}

		// 4) Project every contour into (u, v) and assemble the working polygon (outer + holes).
		auto ProjectContour = [&Centroid, &AxisU, &AxisV](const TArray<FVector>& World) -> UE::Geometry::FPolygon2d
		{
			UE::Geometry::FPolygon2d Contour;
			for (const FVector& W : World)
			{
				const FVector Rel = W - Centroid;
				Contour.AppendVertex(FVector2d(FVector::DotProduct(Rel, AxisU), FVector::DotProduct(Rel, AxisV)));
			}
			return Contour;
		};

		UE::Geometry::FGeneralPolygon2d WorkPoly;
		WorkPoly.SetOuter(ProjectContour(WorldContours[0]));
		for (int32 HoleIndex = 1; HoleIndex < WorldContours.Num(); ++HoleIndex)
		{
			// Containment/orientation are trusted from a valid input polygon; the even-odd sweep is winding-agnostic.
			WorkPoly.AddHole(ProjectContour(WorldContours[HoleIndex]), /*bCheckContainment=*/false, /*bCheckOrientation=*/false);
		}

		// 5) Optionally rotate the basis to align local X with the minimum-area bounding box's longest edge.
		if (Settings->LocalOrientation == EPCGTrapezoidLocalOrientation::OrientedBounds)
		{
			const UE::Geometry::TOrientedBox2<double> Box = UE::Geometry::FitOrientedBox2SimplePolygon<double>(WorkPoly.GetOuter().GetVertices(), UE::Geometry::EBox2FitCriteria::Area);
			const FVector2d LongestAxis = (Box.Extents.X >= Box.Extents.Y) ? Box.UnitAxisX : FVector2d(-Box.UnitAxisX.Y, Box.UnitAxisX.X);
			const double Phi = FMath::Atan2(LongestAxis.Y, LongestAxis.X);
			const double C = FMath::Cos(Phi);
			const double S = FMath::Sin(Phi);

			const FVector NewU = C * AxisU + S * AxisV;
			const FVector NewV = -S * AxisU + C * AxisV;
			AxisU = NewU;
			AxisV = NewV;

			WorkPoly.Transform([C, S](const FVector2d& P)
			{
				return FVector2d(C * P.X + S * P.Y, -S * P.X + C * P.Y);
			});
		}

		// 6) Bounds-relative epsilon so the decomposition behaves at world scale.
		const UE::Geometry::TAxisAlignedBox2<double> LocalBounds = WorkPoly.Bounds();
		const double Span = FMath::Max(LocalBounds.Max.X - LocalBounds.Min.X, LocalBounds.Max.Y - LocalBounds.Min.Y);
		constexpr double EpsSpanRatio = 1e-6;
		const double Eps = FMath::Max(Span * EpsSpanRatio, UE_DOUBLE_SMALL_NUMBER);

		// 7) Decompose.
		TArray<FShape2D> Shapes;
		{
			const TArray<FTrapezoid> Traps = BuildTrapezoids(WorkPoly, Eps);
			for (const FTrapezoid& Tz : Traps)
			{
				DecomposeTrapezoid(Tz, Eps, Shapes);
			}
		}

		// Cull degenerate slivers: drop any shape with a leg shorter than MinLegLength. These only ever
		// appear at sharp polygon tips and are too thin to spawn a meaningful asset. The 1 uu cap is an
		// absolute "too small to bother" size, relaxed for sub-metre inputs so we don't over-cull them.
		const double MinLegLength = FMath::Min(1.0, Span * 1e-3); // world units (cm)
		Shapes.RemoveAll([MinLegLength](const FShape2D& Shape)
		{
			return Shape.LegA.Size() < MinLegLength || Shape.LegB.Size() < MinLegLength;
		});

		// 8) Emit one output point per decomposed shape.
		const int32 NumShapes = Shapes.Num();
		UPCGBasePointData* PointData = FPCGContext::NewPointData_AnyThread(InContext);

		PointData->SetNumPoints(NumShapes);
		PointData->AllocateProperties(EPCGPointNativeProperties::Transform | EPCGPointNativeProperties::Seed | EPCGPointNativeProperties::MetadataEntry | EPCGPointNativeProperties::BoundsMin | EPCGPointNativeProperties::BoundsMax);
		PointData->SetDensity(1.0f);
		PointData->SetSteepness(1.0f);

		// int32 ShapeType attribute on the per-point (Elements) metadata domain.
		FPCGMetadataDomain* ElementsMetadataDomain = PointData->MutableMetadata()->GetMetadataDomain(PCGMetadataDomainID::Elements);
		check(ElementsMetadataDomain);
		FPCGMetadataAttribute<int32>* ShapeTypeAttribute = ElementsMetadataDomain->FindOrCreateAttribute<int32>(Settings->ShapeTypeAttributeName, /*DefaultValue=*/static_cast<int32>(EShapeType::None), /*bAllowInterpolation=*/false, /*bOverrideParent=*/true);
		if (!ShapeTypeAttribute)
		{
			PCGLog::Metadata::LogFailToCreateAttributeError<int32>(Settings->ShapeTypeAttributeName, InContext);
		}

		// Local-to-world rotation: local +X -> AxisU, +Y -> AxisV, +Z -> AxisU x AxisV.
		TPCGValueRange<FTransform> Transforms = PointData->GetTransformValueRange();
		TPCGValueRange<int32> Seeds = PointData->GetSeedValueRange();
		TPCGValueRange<int64> MetadataEntries = PointData->GetMetadataEntryValueRange();
		TPCGValueRange<FVector> BoundsMin = PointData->GetBoundsMinValueRange();
		TPCGValueRange<FVector> BoundsMax = PointData->GetBoundsMaxValueRange();

		// Side length of the unscaled spawn assets along each leg (Engine/PCG primitives are 100 uu);
		// clamped by the clamp min value in the header to avoid divide-by-zero.
		const double UnitMeshSize = FMath::Max(Settings->UnitMeshSize, 0.0001);

		for (int32 i = 0; i < NumShapes; ++i)
		{
			const FShape2D& Shape = Shapes[i];

			// The mesh pivot is its right angle with legs along local +X/+Y, so map +X to leg A and +Y to leg
			// B. Keep a front-facing (right-handed) leg pair by swapping A/B when needed -- a proper rotation,
			// never a negative scale.
			FVector2D LegA = Shape.LegA;
			FVector2D LegB = Shape.LegB;
			if ((LegA ^ LegB) < 0.0)
			{
				Swap(LegA, LegB);
			}

			const FVector LegAWorld = LegA.X * AxisU + LegA.Y * AxisV;
			const FVector LegBWorld = LegB.X * AxisU + LegB.Y * AxisV;
			const double LenA = LegAWorld.Length();
			const double LenB = LegBWorld.Length();
			const FVector DirA = LegAWorld.GetSafeNormal(UE_DOUBLE_SMALL_NUMBER, AxisU);
			const FVector DirB = LegBWorld.GetSafeNormal(UE_DOUBLE_SMALL_NUMBER, AxisV);

			const FVector Location = Centroid + Shape.Corner.X * AxisU + Shape.Corner.Y * AxisV;
			const FQuat Rotation = FRotationMatrix::MakeFromXY(DirA, DirB).ToQuat();

			// Size via the transform scale (the unscaled asset is UnitMeshSize uu per leg); bounds carry the
			// asset's unscaled footprint. Scale stays positive -- orientation is entirely in the rotation.
			Transforms[i] = FTransform(Rotation, Location, FVector(LenA / UnitMeshSize, LenB / UnitMeshSize, 1.0));
			BoundsMin[i] = FVector::ZeroVector;
			BoundsMax[i] = FVector(UnitMeshSize, UnitMeshSize, 1.0);

			Seeds[i] = PCGHelpers::ComputeSeedFromPosition(Location);

			if (ShapeTypeAttribute)
			{
				ElementsMetadataDomain->InitializeOnSet(MetadataEntries[i]);
				ShapeTypeAttribute->SetValue(MetadataEntries[i], Shape.Type);
			}
		}

		FPCGTaggedData& PointsOut = InContext->OutputData.TaggedData.Emplace_GetRef(Input);
		PointsOut.Data = PointData;
		PointsOut.Pin = PCGTrapezoidalDecompositionConstants::DecomposedPointsLabel;

#if WITH_EDITOR
		// Area sanity check (tiles vs polygon net area, holes subtracted).
		if (Settings->bAreaSanityCheck)
		{
			double TileArea = 0.0;
			for (const FShape2D& Shape : Shapes)
			{
				const double LegCross = FMath::Abs(Shape.LegA.X * Shape.LegB.Y - Shape.LegA.Y * Shape.LegB.X);
				if (Shape.Type == static_cast<int32>(EShapeType::Triangle))
				{
					TileArea += 0.5 * LegCross;
				}
				else if (Shape.Type == static_cast<int32>(EShapeType::Rectangle))
				{
					TileArea += LegCross;
				}
			}

			double PolyArea = FMath::Abs(WorkPoly.GetOuter().SignedArea());
			for (const UE::Geometry::FPolygon2d& Hole : WorkPoly.GetHoles())
			{
				PolyArea -= FMath::Abs(Hole.SignedArea());
			}

			const double RelErr = PolyArea > 0.0 ? FMath::Abs(TileArea - PolyArea) / PolyArea : 0.0;
			UE_LOGF(LogPCG, Log, "[Trapezoidal Decomposition] shapes=%d tileArea=%.3f polyArea=%.3f relErr=%.4f%%", NumShapes, TileArea, PolyArea, RelErr * 100.0);
		}
#endif // WITH_EDITOR
	}

	return true;
}

#undef LOCTEXT_NAMESPACE
