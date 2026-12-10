// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MeshOps/UnrealCanvasMeshDataPreview.h"

#include "BoxTypes.h"
#include "CompGeom/Delaunay2.h"
#include "Curve/GeneralPolygon2.h"
#include "DynamicMesh/DynamicMesh3.h"
#include "DynamicMesh/DynamicMeshAttributeSet.h"
#include "DynamicMesh/MeshNormals.h"
#include "VectorUtil.h"

namespace UE::UnrealCanvasBridge::MeshOps
{
// Named, not anonymous: in a unity build an anonymous namespace's helpers meet the other MeshOps files'.
namespace MeshDataPreviewLocals
{
	/** Most points drawn as markers, over every list. Past it a list draws every Nth point. */
	constexpr int64 MaxMarkers = 10000;
	/** Most points of paths and polygon outlines drawn as tubes, over every list. */
	constexpr int64 MaxTubePoints = 20000;
	/** Most transforms drawn. */
	constexpr int64 MaxAxes = 2000;
	/** Most points of one filled polygon, and of all filled polygons: the limits the
	 *  polygon list triangulation op has, which fills polygons the same way. */
	constexpr int64 MaxFillPolygonPoints = 10000;
	constexpr int64 MaxFillPoints = 100000;

	/** Sizes, as fractions of the diagonal of the bounds of what is drawn. */
	constexpr double MarkerScale = 0.01;
	constexpr double TubeScale = 0.005;
	constexpr double AxisScale = 0.06;
	/** Size the scales apply to when everything drawn is at one point. */
	constexpr double SinglePointSize = 10.0;
	/** A drawing whose thinnest side is at most this much of its largest is flat (see FaceFront). */
	constexpr double FlatRatio = 0.05;

	constexpr int32 TubeSides = 6;

	/** A color per list, in order. A polygon's outline is its fill's color, darker. */
	const FLinearColor Palette[] = {
		FLinearColor(1.0f, 0.42f, 0.08f),
		FLinearColor(0.1f, 0.62f, 1.0f),
		FLinearColor(0.92f, 0.2f, 0.66f),
		FLinearColor(1.0f, 0.82f, 0.1f),
		FLinearColor(0.3f, 0.82f, 0.3f),
		FLinearColor(0.56f, 0.4f, 1.0f),
	};
	const FLinearColor AxisColors[] = { FLinearColor(0.9f, 0.1f, 0.08f), FLinearColor(0.15f, 0.8f, 0.1f), FLinearColor(0.1f, 0.3f, 1.0f) };

	/** A coordinate the drawing takes: finite and at most MaxDataMagnitude in size, as list
	 *  inputs are (the triangulator and float positions break down past it). */
	bool IsDrawable(double V)
	{
		return FMath::IsFinite(V) && FMath::Abs(V) <= MaxDataMagnitude;
	}

	bool IsDrawablePoint(const FVector3d& P)
	{
		return IsDrawable(P.X) && IsDrawable(P.Y) && IsDrawable(P.Z);
	}

	bool IsDrawablePolygon(const UE::Geometry::FGeneralPolygon2d& Polygon)
	{
		auto Drawable = [](const UE::Geometry::FPolygon2d& Ring)
		{
			for (const FVector2d& P : Ring.GetVertices())
			{
				if (!IsDrawable(P.X) || !IsDrawable(P.Y))
				{
					return false;
				}
			}
			return true;
		};
		if (!Drawable(Polygon.GetOuter()))
		{
			return false;
		}
		for (const UE::Geometry::FPolygon2d& Hole : Polygon.GetHoles())
		{
			if (!Drawable(Hole))
			{
				return false;
			}
		}
		return true;
	}

	int64 PolygonPoints(const UE::Geometry::FGeneralPolygon2d& Polygon)
	{
		int64 Points = Polygon.GetOuter().VertexCount();
		for (const UE::Geometry::FPolygon2d& Hole : Polygon.GetHoles())
		{
			Points += Hole.VertexCount();
		}
		return Points;
	}

	/** How many points Sample keeps of a ring of Num points. */
	int64 SampledCount(int64 Num, int64 Stride, bool bKeepLast, int32 MinCount)
	{
		if (Stride <= 1 || Num <= MinCount)
		{
			return Num;
		}
		const int64 Step = FMath::Min<int64>(Stride, Num / MinCount);
		return FMath::DivideAndRoundUp(Num, Step) + (bKeepLast && (Num - 1) % Step != 0 ? 1 : 0);
	}

	/** Every Stride-th of Points (all for a stride of 1), and the last for an open
	 *  path; at least MinCount of them when Points has that many. */
	TArray<FVector3d> Sample(const TArray<FVector3d>& Points, int64 Stride, bool bKeepLast, int32 MinCount)
	{
		if (Stride <= 1 || Points.Num() <= MinCount)
		{
			return Points;
		}
		const int64 Step = FMath::Min<int64>(Stride, Points.Num() / MinCount);
		TArray<FVector3d> Out;
		Out.Reserve(int32(Points.Num() / Step) + 2);
		for (int64 I = 0; I < Points.Num(); I += Step)
		{
			Out.Add(Points[int32(I)]);
		}
		if (bKeepLast && (Points.Num() - 1) % Step != 0)
		{
			Out.Add(Points.Last());
		}
		return Out;
	}

	/** What one list draws, in its own colors. */
	struct FListShapes
	{
		TArray<FVector3d> Markers;
		/** Paths, and polygon outlines and holes. */
		TArray<TArray<FVector3d>> Rings;
		TArray<bool> RingClosed;
		TArray<const UE::Geometry::FGeneralPolygon2d*> Fills;
		TArray<FTransform> Axes;
		/** Its rings outline its fills, so they get its color darkened. */
		bool bOutlines = false;
	};

	class FPreviewBuilder
	{
	public:
		explicit FPreviewBuilder(UE::Geometry::FDynamicMesh3& InMesh)
			: Mesh(InMesh)
		{
			Mesh.EnableAttributes();
			Mesh.Attributes()->EnableMaterialID();
			MaterialIds = Mesh.Attributes()->GetMaterialID();
		}

		/** A triangle facing Outward, whichever order its corners come in. */
		void Triangle(int32 A, int32 B, int32 C, const FVector3d& Outward, int32 Material)
		{
			if (A == B || B == C || A == C)
			{
				return;
			}
			if (UE::Geometry::VectorUtil::Normal(Mesh.GetVertex(A), Mesh.GetVertex(B), Mesh.GetVertex(C)).Dot(Outward) < 0.0)
			{
				Swap(B, C);
			}
			const int32 Tid = Mesh.AppendTriangle(A, B, C);
			if (Tid >= 0)
			{
				MaterialIds->SetValue(Tid, Material);
			}
		}

		/** An octahedron of radius R at P. */
		void Marker(const FVector3d& P, double R, int32 Material)
		{
			const int32 V[6] = {
				Mesh.AppendVertex(P + FVector3d(R, 0, 0)), Mesh.AppendVertex(P - FVector3d(R, 0, 0)),
				Mesh.AppendVertex(P + FVector3d(0, R, 0)), Mesh.AppendVertex(P - FVector3d(0, R, 0)),
				Mesh.AppendVertex(P + FVector3d(0, 0, R)), Mesh.AppendVertex(P - FVector3d(0, 0, R)),
			};
			// A face per octant, of its X, Y and Z corners.
			for (int32 X = 0; X < 2; ++X)
			{
				for (int32 Y = 0; Y < 2; ++Y)
				{
					for (int32 Z = 0; Z < 2; ++Z)
					{
						Triangle(V[X], V[2 + Y], V[4 + Z], FVector3d(X ? -1.0 : 1.0, Y ? -1.0 : 1.0, Z ? -1.0 : 1.0), Material);
					}
				}
			}
		}

		/** A tube of radius R through Points, its ends capped unless it is closed. */
		void Tube(const TArray<FVector3d>& Input, bool bClosed, double R, int32 Material)
		{
			// Repeated points dropped: a step of no length has no direction.
			const double MinStep = R * 1e-3;
			TArray<FVector3d> Points;
			Points.Reserve(Input.Num());
			for (const FVector3d& P : Input)
			{
				if (Points.IsEmpty() || FVector3d::Distance(Points.Last(), P) > MinStep)
				{
					Points.Add(P);
				}
			}
			if (bClosed && Points.Num() > 1 && FVector3d::Distance(Points.Last(), Points[0]) <= MinStep)
			{
				Points.Pop();
			}
			const int32 N = Points.Num();
			if (N < 2)
			{
				if (N == 1)
				{
					Marker(Points[0], R * 2.0, Material);
				}
				return;
			}
			bClosed = bClosed && N >= 3;

			// The direction through each point: the mean of its steps in and out.
			TArray<FVector3d> Tangents;
			Tangents.SetNum(N);
			for (int32 I = 0; I < N; ++I)
			{
				const FVector3d In = bClosed || I > 0 ? UE::Geometry::Normalized(Points[I] - Points[(I + N - 1) % N]) : FVector3d::Zero();
				const FVector3d Out = bClosed || I < N - 1 ? UE::Geometry::Normalized(Points[(I + 1) % N] - Points[I]) : FVector3d::Zero();
				FVector3d Dir = In + Out;
				// A path that turns back on itself: either step.
				Tangents[I] = Dir.Normalize() ? Dir : (Out.IsZero() ? In : Out);
			}
			// Frames carried along the path (parallel transport), so the tube does not twist.
			auto Perpendicular = [](const FVector3d& Dir)
			{
				const FVector3d Axis = FMath::Abs(Dir.Z) < 0.9 ? FVector3d::UnitZ() : FVector3d::UnitX();
				return UE::Geometry::Normalized(Axis.Cross(Dir));
			};
			TArray<FVector3d> Normals;
			Normals.SetNum(N);
			Normals[0] = Perpendicular(Tangents[0]);
			for (int32 I = 1; I < N; ++I)
			{
				FVector3d Carried = Normals[I - 1] - Normals[I - 1].Dot(Tangents[I]) * Tangents[I];
				Normals[I] = Carried.Normalize() ? Carried : Perpendicular(Tangents[I]);
			}
			// A loop's last frame, carried on to its first point, can be turned from the
			// first frame: that turn is spread over the loop.
			if (bClosed)
			{
				FVector3d Carried = Normals[N - 1] - Normals[N - 1].Dot(Tangents[0]) * Tangents[0];
				if (Carried.Normalize())
				{
					const double Turn = FMath::Atan2(Tangents[0].Dot(Carried.Cross(Normals[0])), Carried.Dot(Normals[0]));
					for (int32 I = 1; I < N; ++I)
					{
						Normals[I] = FQuat4d(Tangents[I], Turn * I / N).RotateVector(Normals[I]);
					}
				}
			}

			TArray<int32> Rings;
			Rings.Reserve(N * TubeSides);
			for (int32 I = 0; I < N; ++I)
			{
				const FVector3d Binormal = Tangents[I].Cross(Normals[I]);
				for (int32 J = 0; J < TubeSides; ++J)
				{
					const double Angle = UE_DOUBLE_TWO_PI * J / TubeSides;
					Rings.Add(Mesh.AppendVertex(Points[I] + R * (FMath::Cos(Angle) * Normals[I] + FMath::Sin(Angle) * Binormal)));
				}
			}
			const int32 Segments = bClosed ? N : N - 1;
			for (int32 S = 0; S < Segments; ++S)
			{
				const int32 I0 = S;
				const int32 I1 = (S + 1) % N;
				const FVector3d Middle = (Points[I0] + Points[I1]) * 0.5;
				for (int32 J = 0; J < TubeSides; ++J)
				{
					const int32 A = Rings[I0 * TubeSides + J];
					const int32 B = Rings[I0 * TubeSides + (J + 1) % TubeSides];
					const int32 C = Rings[I1 * TubeSides + (J + 1) % TubeSides];
					const int32 D = Rings[I1 * TubeSides + J];
					const FVector3d Outward = (Mesh.GetVertex(A) + Mesh.GetVertex(C)) * 0.5 - Middle;
					Triangle(A, B, C, Outward, Material);
					Triangle(A, C, D, Outward, Material);
				}
			}
			if (!bClosed)
			{
				for (const int32 End : { 0, N - 1 })
				{
					const int32 Center = Mesh.AppendVertex(Points[End]);
					const FVector3d Outward = End == 0 ? -Tangents[0] : Tangents[N - 1];
					for (int32 J = 0; J < TubeSides; ++J)
					{
						Triangle(Center, Rings[End * TubeSides + J], Rings[End * TubeSides + (J + 1) % TubeSides], Outward, Material);
					}
				}
			}
		}

		/** Polygon filled in the XY plane, facing up and down. False when it could not be triangulated. */
		bool Fill(const UE::Geometry::FGeneralPolygon2d& Polygon, int32 Material)
		{
			UE::Geometry::FDelaunay2 Delaunay;
			Delaunay.bAutomaticallyFixEdgesToDuplicateVertices = true;
			TArray<UE::Geometry::FIndex3i> Triangles;
			TArray<FVector2d> Vertices;
			if (!Delaunay.Triangulate(Polygon, &Triangles, &Vertices) || Triangles.IsEmpty())
			{
				return false;
			}
			for (const double Side : { 1.0, -1.0 })
			{
				TArray<int32> Made;
				Made.Init(INDEX_NONE, Vertices.Num());
				auto VertexOf = [this, &Made, &Vertices](int32 I)
				{
					if (Made[I] == INDEX_NONE)
					{
						Made[I] = Mesh.AppendVertex(FVector3d(Vertices[I].X, Vertices[I].Y, 0.0));
					}
					return Made[I];
				};
				for (const UE::Geometry::FIndex3i& Tri : Triangles)
				{
					if (Vertices.IsValidIndex(Tri.A) && Vertices.IsValidIndex(Tri.B) && Vertices.IsValidIndex(Tri.C))
					{
						Triangle(VertexOf(Tri.A), VertexOf(Tri.B), VertexOf(Tri.C), FVector3d(0.0, 0.0, Side), Material);
					}
				}
			}
			return true;
		}

		/**
		 * Turns a flat drawing (2D points, polygons, a path in a plane) to face the
		 * front (+Y), which mesh viewers frame from, so it is not seen edge on. It
		 * reads as plotted: its first axis to the right, its second up. A drawing
		 * flat in XZ faces the front already, and one that is not flat stays as it is.
		 */
		bool FaceFront(const FVector3d& Extent)
		{
			const double Largest = Extent.GetMax();
			if (Largest <= 0.0 || Extent.GetMin() > FlatRatio * Largest || (Extent.Y <= Extent.X && Extent.Y <= Extent.Z))
			{
				return false;
			}
			// Rotations, not reflections: a quarter turn about X for a drawing flat in XY, about Z for one flat in YZ.
			const bool bFlatInXY = Extent.Z <= Extent.X;
			for (const int32 Vid : Mesh.VertexIndicesItr())
			{
				const FVector3d P = Mesh.GetVertex(Vid);
				Mesh.SetVertex(Vid, bFlatInXY ? FVector3d(P.X, -P.Z, P.Y) : FVector3d(P.Y, -P.X, P.Z));
			}
			return true;
		}

		/** Renumbers the material IDs to the colors a triangle uses, in order of first use, and returns those colors:
		 *  every color becomes a material slot of the .glb, and one no triangle uses would not come back from it. */
		TArray<FLinearColor> CompactColors(const TArray<FLinearColor>& Colors)
		{
			TArray<int32> Remap;
			Remap.Init(INDEX_NONE, Colors.Num());
			TArray<FLinearColor> Used;
			for (const int32 Tid : Mesh.TriangleIndicesItr())
			{
				const int32 Id = MaterialIds->GetValue(Tid);
				if (!Colors.IsValidIndex(Id))
				{
					continue;
				}
				if (Remap[Id] == INDEX_NONE)
				{
					Remap[Id] = Used.Add(Colors[Id]);
				}
				MaterialIds->SetValue(Tid, Remap[Id]);
			}
			return Used;
		}

		/** Smooth normals from the triangles, and a UV of zero per vertex: the mesh writer recomputes tangents from UV channel 0. */
		void Finish()
		{
			UE::Geometry::FMeshNormals::InitializeOverlayToPerVertexNormals(Mesh.Attributes()->PrimaryNormals(), /*bUseMeshVertexNormalsIfAvailable*/ false);
			UE::Geometry::FDynamicMeshUVOverlay* UVs = Mesh.Attributes()->PrimaryUV();
			TArray<int32> Elements;
			Elements.Init(INDEX_NONE, Mesh.MaxVertexID());
			for (const int32 Vid : Mesh.VertexIndicesItr())
			{
				Elements[Vid] = UVs->AppendElement(FVector2f::ZeroVector);
			}
			for (const int32 Tid : Mesh.TriangleIndicesItr())
			{
				const UE::Geometry::FIndex3i Tri = Mesh.GetTriangle(Tid);
				UVs->SetTriangle(Tid, UE::Geometry::FIndex3i(Elements[Tri.A], Elements[Tri.B], Elements[Tri.C]));
			}
		}

	private:
		UE::Geometry::FDynamicMesh3& Mesh;
		UE::Geometry::FDynamicMeshMaterialAttribute* MaterialIds = nullptr;
	};
}

bool IsDrawnData(const FMeshDataParam& Param)
{
	return Param.Kind == EUnrealCanvasMeshDataKind::Vector2 || Param.Kind == EUnrealCanvasMeshDataKind::Vector3
		|| Param.Kind == EUnrealCanvasMeshDataKind::Polygons || Param.Kind == EUnrealCanvasMeshDataKind::Transform;
}

bool BuildDataPreview(TConstArrayView<FPreviewList> Lists, FDataPreview& Out)
{
	using namespace MeshDataPreviewLocals;

	// What each list draws, and the bounds of it all.
	TArray<FListShapes> Shapes;
	// A simple polygon's outline as a polygon to fill. Reserved, so Fills' pointers into it hold.
	TArray<UE::Geometry::FGeneralPolygon2d> SimplePolygons;
	SimplePolygons.Reserve(Lists.Num());
	UE::Geometry::FAxisAlignedBox3d Bounds = UE::Geometry::FAxisAlignedBox3d::Empty();
	for (const FPreviewList& List : Lists)
	{
		if (!List.Value || !IsDrawnData(List.Param))
		{
			continue;
		}
		const FMeshDataValue& Value = *List.Value;
		FListShapes& S = Shapes.AddDefaulted_GetRef();
		auto AddDrawable = [&Bounds](TArray<FVector3d>& To, const FVector3d& P)
		{
			if (IsDrawablePoint(P))
			{
				To.Add(P);
				Bounds.Contain(P);
			}
		};
		auto AddRing = [&S, &AddDrawable](const TArray<FVector2d>& Points2, const TArray<FVector3d>* Points3, bool bClosed)
		{
			TArray<FVector3d> Ring;
			if (Points3)
			{
				for (const FVector3d& P : *Points3)
				{
					AddDrawable(Ring, P);
				}
			}
			for (const FVector2d& P : Points2)
			{
				AddDrawable(Ring, FVector3d(P.X, P.Y, 0.0));
			}
			if (!Ring.IsEmpty())
			{
				S.Rings.Add(MoveTemp(Ring));
				S.RingClosed.Add(bClosed);
			}
		};
		auto AddPolygon = [&S, &AddRing](const UE::Geometry::FGeneralPolygon2d& Polygon)
		{
			AddRing(Polygon.GetOuter().GetVertices(), nullptr, true);
			for (const UE::Geometry::FPolygon2d& Hole : Polygon.GetHoles())
			{
				AddRing(Hole.GetVertices(), nullptr, true);
			}
			if (IsDrawablePolygon(Polygon) && Polygon.GetOuter().VertexCount() >= 3)
			{
				S.Fills.Add(&Polygon);
			}
			S.bOutlines = true;
		};
		switch (List.Param.Kind)
		{
		case EUnrealCanvasMeshDataKind::Vector2:
			if (List.Param.Container == EMeshDataContainer::SimplePolygon)
			{
				AddPolygon(SimplePolygons.Emplace_GetRef(UE::Geometry::FPolygon2d(Value.Vector2s)));
			}
			else
			{
				for (const FVector2d& P : Value.Vector2s)
				{
					AddDrawable(S.Markers, FVector3d(P.X, P.Y, 0.0));
				}
			}
			break;
		case EUnrealCanvasMeshDataKind::Vector3:
			if (List.Param.Container == EMeshDataContainer::PolyPath)
			{
				AddRing({}, &Value.Vector3s, Value.bClosed);
			}
			else
			{
				for (const FVector3d& P : Value.Vector3s)
				{
					AddDrawable(S.Markers, P);
				}
			}
			break;
		case EUnrealCanvasMeshDataKind::Polygons:
			for (const UE::Geometry::FGeneralPolygon2d& Polygon : Value.Polygons)
			{
				AddPolygon(Polygon);
			}
			break;
		case EUnrealCanvasMeshDataKind::Transform:
			for (const FTransform& Transform : Value.Transforms)
			{
				if (IsDrawablePoint(Transform.GetTranslation()) && !Transform.GetRotation().ContainsNaN())
				{
					S.Axes.Add(Transform);
					Bounds.Contain(Transform.GetTranslation());
				}
			}
			break;
		default:
			break;
		}
	}
	if (Bounds.IsEmpty())
	{
		return false;
	}

	// Long lists draw one point in so many. Paths and outlines draw one point in
	// TubeStride, and when they are many short rings (a polygon list's outlines
	// and holes keep at least 3 points each) one ring in RingStride too.
	int64 Markers = 0;
	int64 TubePoints = 0;
	int64 Rings = 0;
	int64 Axes = 0;
	for (const FListShapes& S : Shapes)
	{
		Markers += S.Markers.Num();
		Axes += S.Axes.Num();
		Rings += S.Rings.Num();
		for (const TArray<FVector3d>& Ring : S.Rings)
		{
			TubePoints += Ring.Num();
		}
	}
	const int64 MarkerStride = FMath::DivideAndRoundUp(Markers, MaxMarkers);
	const int64 TubeStride = FMath::DivideAndRoundUp(TubePoints, MaxTubePoints);
	const int64 AxisStride = FMath::DivideAndRoundUp(Axes, MaxAxes);
	int64 SampledPoints = 0;
	for (const FListShapes& S : Shapes)
	{
		for (int32 R = 0; R < S.Rings.Num(); ++R)
		{
			SampledPoints += SampledCount(S.Rings[R].Num(), TubeStride, !S.RingClosed[R], S.RingClosed[R] ? 3 : 2);
		}
	}
	const int64 RingStride = FMath::Max<int64>(1, FMath::DivideAndRoundUp(SampledPoints, MaxTubePoints));
	if (MarkerStride > 1)
	{
		Out.Warnings.Add(FString::Printf(TEXT("The preview draws one point in %lld (there are %lld)."), MarkerStride, Markers));
	}
	if (TubeStride > 1)
	{
		Out.Warnings.Add(FString::Printf(TEXT("The preview draws paths and outlines through one point in %lld (there are %lld)."), TubeStride, TubePoints));
	}
	if (AxisStride > 1)
	{
		Out.Warnings.Add(FString::Printf(TEXT("The preview draws one transform in %lld (there are %lld)."), AxisStride, Axes));
	}

	const double Extent = Bounds.DiagonalLength();
	const double Size = Extent > UE_DOUBLE_KINDA_SMALL_NUMBER ? Extent : SinglePointSize;
	FPreviewBuilder Builder(Out.Mesh);
	TArray<FLinearColor> Colors;
	int32 AxisMaterial = INDEX_NONE;
	int64 RingIndex = 0;
	int64 DrawnRings = 0;
	int64 DrawnTubePoints = 0;
	int32 Polygons = 0;
	int32 TooLarge = 0;
	int32 Unfilled = 0;
	int64 FilledPoints = 0;
	for (int32 L = 0; L < Shapes.Num(); ++L)
	{
		const FListShapes& S = Shapes[L];
		const FLinearColor Color = Palette[L % UE_ARRAY_COUNT(Palette)];
		const int32 Material = Colors.Add(Color);
		const int32 RingMaterial = S.bOutlines ? Colors.Add(FLinearColor(Color.R * 0.45f, Color.G * 0.45f, Color.B * 0.45f)) : Material;
		for (int64 I = 0; I < S.Markers.Num(); I += MarkerStride)
		{
			Builder.Marker(S.Markers[int32(I)], Size * MarkerScale, Material);
		}
		for (int32 R = 0; R < S.Rings.Num(); ++R, ++RingIndex)
		{
			if (RingIndex % RingStride != 0 || DrawnTubePoints >= MaxTubePoints)
			{
				continue;
			}
			const TArray<FVector3d> Drawn = Sample(S.Rings[R], TubeStride, !S.RingClosed[R], S.RingClosed[R] ? 3 : 2);
			DrawnTubePoints += Drawn.Num();
			++DrawnRings;
			Builder.Tube(Drawn, S.RingClosed[R], Size * TubeScale, RingMaterial);
		}
		for (const UE::Geometry::FGeneralPolygon2d* Polygon : S.Fills)
		{
			++Polygons;
			const int64 Points = PolygonPoints(*Polygon);
			if (Points > MaxFillPolygonPoints || FilledPoints + Points > MaxFillPoints)
			{
				++TooLarge;
				continue;
			}
			FilledPoints += Points;
			if (!Builder.Fill(*Polygon, Material))
			{
				++Unfilled;
			}
		}
		if (!S.Axes.IsEmpty() && AxisMaterial == INDEX_NONE)
		{
			AxisMaterial = Colors.Num();
			Colors.Append(AxisColors, UE_ARRAY_COUNT(AxisColors));
		}
		for (int64 I = 0; I < S.Axes.Num(); I += AxisStride)
		{
			const FTransform& Transform = S.Axes[int32(I)];
			const FVector3d Origin = Transform.GetTranslation();
			const FQuat4d Rotation = Transform.GetRotation().GetNormalized();
			const FVector3d Directions[3] = { Rotation.GetAxisX(), Rotation.GetAxisY(), Rotation.GetAxisZ() };
			for (int32 Axis = 0; Axis < 3; ++Axis)
			{
				Builder.Tube({ Origin, Origin + Directions[Axis] * (Size * AxisScale) }, false, Size * TubeScale * 0.8, AxisMaterial + Axis);
			}
		}
	}
	if (DrawnRings < Rings)
	{
		Out.Warnings.Add(FString::Printf(TEXT("The preview draws %lld of %lld paths and outlines."), DrawnRings, Rings));
	}
	if (TooLarge > 0)
	{
		Out.Warnings.Add(FString::Printf(TEXT("The preview outlines %d of %d polygons without filling them: one of more than %lld points, or past %lld points in all."),
			TooLarge, Polygons, MaxFillPolygonPoints, MaxFillPoints));
	}
	if (Unfilled > 0)
	{
		Out.Warnings.Add(FString::Printf(TEXT("%d of %d polygons could not be filled (their outlines may cross), so the preview only outlines them."), Unfilled, Polygons));
	}
	Out.Colors = Builder.CompactColors(Colors);
	Out.bTurned = Builder.FaceFront(Bounds.Diagonal());
	Builder.Finish();
	return Out.Mesh.TriangleCount() > 0;
}
}
