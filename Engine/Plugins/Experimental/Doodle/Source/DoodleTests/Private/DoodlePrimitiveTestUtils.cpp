// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "DoodlePrimitiveTestUtils.h"
#include "CompGeom/ConvexHull2.h"
#include "Containers/UnrealString.h"
#include "Curve/PolygonIntersectionUtils.h"
#include "Geometry/DoodleGeo.h"
#include "Geometry/DoodleGeoFreeLine.h"
#include "Geometry/DoodleGeoLasso.h"
#include "Math/UnrealMathUtility.h"
#include "Primitives/DoodleArrow.h"
#include "Primitives/DoodleBrushStyle.h"
#include "Primitives/DoodleEllipse.h"
#include "Primitives/DoodleFreeLine.h"
#include "Primitives/DoodleLasso.h"
#include "Primitives/DoodleLine.h"
#include "Primitives/DoodleRectangle.h"
#include "Primitives/DoodleSceneTransform.h"
#include "Primitives/DoodleTriangle.h"
#include "Polygon2.h"
#include "TriangleTypes.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"
#endif // WITH_DEV_AUTOMATION_TESTS

namespace UE::Doodle
{
namespace Tests
{
namespace Private
{
namespace
{

/** Test Brush Sizes */
constexpr float ZeroBrushSize   = 0.f;
constexpr float NormalBrushSize = 8.f;
constexpr float LargeBrushSize  = 64.f;

FBrushStyle MakeBrushStyle(float InBrushSize)
{
	return
	{
		.Size = InBrushSize,
	};
}

/** Whether the stroke made for the key has stroke scales. Every other one does. */
bool HasStrokeScalesFromKey(int32 InKey)
{
	return InKey % 2 == 0;
}

/** Deterministic stroke scale for the point at the given index of the stroke made for a given key */
float StrokeScaleFromKey(int32 InKey, int32 InPointIndex)
{
	return 0.5f + 0.25f * static_cast<float>(InKey) + 0.125f * static_cast<float>(InPointIndex);
}

/** Builds the geometry of every given primitive and returns what got built */
template<typename InPrimitivesType>
FBuiltGeometry BuildPrimitivesGeometry(const InPrimitivesType& InPrimitives, const FGeometryOptions& InOptions)
{
	FBuiltGeometry Built;

	auto AddVertex = [&Built](FVector2f InPoint)->int32
		{
			return Built.Vertices.Add(InPoint);
		};
	auto SetVertexGroup = [](EVertexGroup)
		{
		};
	auto AddTriangle = [&Built](int32 InIndex0, int32 InIndex1, int32 InIndex2)
		{
			Built.Indices.Append({ InIndex0, InIndex1, InIndex2 });
		};

	const FGeometryBuilder GeometryBuilder{
		.AddVertex = AddVertex,
		.SetVertexGroup = SetVertexGroup,
		.AddTriangle = AddTriangle,
	};

	for (int32 Index = 0; Index < InPrimitives.Num(); ++Index)
	{
		BuildGeometry(GeometryBuilder, InPrimitives, Index, InOptions);
	}

	return Built;
}

} // Anonymous namespace
} // Private

int32 CountFromKey(int32 InKey)
{
	return 2 + (InKey & 0xF);
}

void FromKey(float& Out, int32 InKey)
{
	Out = static_cast<float>(InKey);
}

void FromKey(uint32& Out, int32 InKey)
{
	Out = static_cast<uint32>(InKey);
}

void FromKey(FLinearColor& Out, int32 InKey)
{
	const float Value = static_cast<float>(InKey);
	Out = FLinearColor(Value, Value, Value, Value);
}

void FromKey(FVector2f& Out, int32 InKey)
{
	Out = FVector2f(static_cast<float>(InKey), static_cast<float>(InKey));
}

int32 ToKey(const FVector2f& In)
{
	return FMath::RoundToInt(In.X);
}

void FromKey(FBrushStyle& Out, int32 InKey)
{
	FromKey(Out.Size, InKey);
	FromKey(Out.Color, InKey);
}

void FromKey(FPrimitiveDesc& Out, int32 InKey)
{
	FromKey(Out.DrawOrder, InKey);
}

void FromKey(FPrimitiveSceneTransform& Out, int32 InKey)
{
	FromKey(Out.Offset, InKey);
}

FLine MakeLine(int32 InKey)
{
	FLine Line;
	FromKey(Line.Start, InKey);
	FromKey(Line.End, InKey);
	FromKey(Line.BrushStyle, InKey);
	FromKey(Line.Desc, InKey);
	FromKey(Line.SceneTransform, InKey);
	return Line;
}

FFreeLine MakeFreeLine(int32 InKey)
{
	FFreeLine FreeLine;

	const int32 PointCount = CountFromKey(InKey);
	FreeLine.Stroke.Points.Reserve(PointCount);

	for (int32 PointIndex = 0; PointIndex < PointCount; ++PointIndex)
	{
		FVector2f Point;
		FromKey(Point, InKey);
		FreeLine.Stroke.Points.Add(Point);

		if (Private::HasStrokeScalesFromKey(InKey))
		{
			FreeLine.Stroke.Scales.Add(Private::StrokeScaleFromKey(InKey, PointIndex));
		}
	}

	FromKey(FreeLine.BrushStyle, InKey);
	FromKey(FreeLine.Desc, InKey);
	FromKey(FreeLine.SceneTransform, InKey);
	return FreeLine;
}

FLasso MakeLasso(int32 InKey)
{
	FLasso Lasso;

	const int32 PointCount = CountFromKey(InKey);
	Lasso.Stroke.Points.Reserve(PointCount);

	for (int32 PointIndex = 0; PointIndex < PointCount; ++PointIndex)
	{
		FVector2f Point;
		FromKey(Point, InKey);
		Lasso.Stroke.Points.Add(Point);

		if (Private::HasStrokeScalesFromKey(InKey))
		{
			Lasso.Stroke.Scales.Add(Private::StrokeScaleFromKey(InKey, PointIndex));
		}
	}

	FromKey(Lasso.FillOpacity, InKey);
	FromKey(Lasso.BrushStyle, InKey);
	FromKey(Lasso.Desc, InKey);
	FromKey(Lasso.SceneTransform, InKey);
	return Lasso;
}

FRectangle MakeRectangle(int32 InKey)
{
	FRectangle Rectangle;
	FromKey(Rectangle.Point, InKey);
	FromKey(Rectangle.Size, InKey);
	FromKey(Rectangle.FillOpacity, InKey);
	FromKey(Rectangle.BrushStyle, InKey);
	FromKey(Rectangle.Desc, InKey);
	FromKey(Rectangle.SceneTransform, InKey);
	return Rectangle;
}

FEllipse MakeEllipse(int32 InKey)
{
	FEllipse Ellipse;
	FromKey(Ellipse.Center, InKey);
	FromKey(Ellipse.Radius, InKey);
	FromKey(Ellipse.FillOpacity, InKey);
	FromKey(Ellipse.BrushStyle, InKey);
	FromKey(Ellipse.Desc, InKey);
	FromKey(Ellipse.SceneTransform, InKey);
	return Ellipse;
}

FTriangle MakeTriangle(int32 InKey)
{
	FTriangle Triangle;
	FromKey(Triangle.Points[0], InKey);
	FromKey(Triangle.Points[1], InKey);
	FromKey(Triangle.Points[2], InKey);
	FromKey(Triangle.FillOpacity, InKey);
	FromKey(Triangle.BrushStyle, InKey);
	FromKey(Triangle.Desc, InKey);
	FromKey(Triangle.SceneTransform, InKey);
	return Triangle;
}

FArrow MakeArrow(int32 InKey)
{
	FArrow Arrow;
	Arrow.Properties = (InKey & 1) ? EDoodleArrowProperties::Bidirectional : EDoodleArrowProperties::None;
	FromKey(Arrow.Start, InKey);
	FromKey(Arrow.End, InKey);
	FromKey(Arrow.BrushStyle, InKey);
	FromKey(Arrow.Desc, InKey);
	FromKey(Arrow.SceneTransform, InKey);
	return Arrow;
}

FDoodleLines MakeLines()
{
	FDoodleLines Lines;
	Lines.AddLines({
		// Normal brush line
		{
			.Start = FVector2f(0.f, 0.f),
			.End   = FVector2f(100.f, 100.f),
			.BrushStyle = Private::MakeBrushStyle(Private::NormalBrushSize),
		},
		// Large brush line
		{
			.Start = FVector2f(100.f, 100.f),
			.End   = FVector2f(200.f, 200.f),
			.BrushStyle = Private::MakeBrushStyle(Private::LargeBrushSize),
		},
		// Zero brush size. No geometry
		{
			.Start = FVector2f(0.f, 0.f),
			.End   = FVector2f(200.f, 200.f),
			.BrushStyle = Private::MakeBrushStyle(Private::ZeroBrushSize),
		},
		// Start == End. No geometry
		{
			.Start = FVector2f(100.f, 100.f),
			.End   = FVector2f(100.f, 100.f),
			.BrushStyle = Private::MakeBrushStyle(Private::NormalBrushSize),
		}
	});
	return Lines;
}

FDoodleFreeLines MakeFreeLines()
{
	FDoodleFreeLines FreeLines;
	FreeLines.AddFreeLines({
		// Normal brush free line
		{
			.Stroke = { .Points = { FVector2f(0.f, 0.f), FVector2f(50.f, 50.f), FVector2f(90.f, 90.f), FVector2f(150.f, 150.f) } },
			.BrushStyle = Private::MakeBrushStyle(Private::NormalBrushSize),
		},
		// Normal brush "lasso""
		{
			.Stroke = { .Points = { FVector2f(0.f, 0.f), FVector2f(50.f, 50.f), FVector2f(90.f, 90.f), FVector2f(0.f, 0.f) } },
			.BrushStyle = Private::MakeBrushStyle(Private::NormalBrushSize),
		},
		// Large brush free line
		{
			.Stroke = { .Points = { FVector2f(5.f, 5.f), FVector2f(55.f, 55.f), FVector2f(100.f, 100.f), FVector2f(200.f, 200.f) } },
			.BrushStyle = Private::MakeBrushStyle(Private::LargeBrushSize),
		},
		// Large brush "lasso"
		{
			.Stroke = { .Points = { FVector2f(5.f, 5.f), FVector2f(55.f, 55.f), FVector2f(100.f, 100.f), FVector2f(5.f, 5.f) } },
			.BrushStyle = Private::MakeBrushStyle(Private::LargeBrushSize),
		},
		// Zero brush size. No geometry
		{
			.Stroke = { .Points = { FVector2f(100.f, 0.f), FVector2f(100.f, 50.f), FVector2f(200.f, 100.f), FVector2f(300.f, 0.f) } },
			.BrushStyle = Private::MakeBrushStyle(Private::ZeroBrushSize),
		},
		// Only 1 point free line. Draws a dot (i.e. two round caps joined together)
		{
			.Stroke = { .Points = { FVector2f(25.f, 25.f) } },
			.BrushStyle = Private::MakeBrushStyle(Private::NormalBrushSize),
		},
		// Empty free line. Invalid, no geometry.
		{
			.Stroke = { .Points = {} },
			.BrushStyle = Private::MakeBrushStyle(Private::NormalBrushSize),
		},
		// Large brush free line zig zagging as it widens then narrows
		{
			.Stroke = { .Points = { FVector2f(0.f, 300.f), FVector2f(40.f, 320.f), FVector2f(80.f, 300.f), FVector2f(120.f, 320.f), FVector2f(160.f, 300.f) }, .Scales = { 0.0625f, 0.625f, 1.f, 0.625f, 0.0625f } },
			.BrushStyle = Private::MakeBrushStyle(Private::LargeBrushSize),
		},
		// Large brush free line doubling back on itself where it is widest
		{
			.Stroke = { .Points = { FVector2f(0.f, 400.f), FVector2f(100.f, 400.f), FVector2f(0.f, 410.f) }, .Scales = { 0.3125f, 1.f, 0.125f } },
			.BrushStyle = Private::MakeBrushStyle(Private::LargeBrushSize),
		},
		// Normal brush free line narrowing along it, with a repeated point
		{
			.Stroke = { .Points = { FVector2f(0.f, 500.f), FVector2f(60.f, 500.f), FVector2f(60.f, 500.f), FVector2f(120.f, 540.f) }, .Scales = { 1.f, 0.5f, 0.5f, 0.125f } },
			.BrushStyle = Private::MakeBrushStyle(Private::NormalBrushSize),
		},
		// Normal brush free line as wide throughout, narrower than its brush
		{
			.Stroke = { .Points = { FVector2f(0.f, 600.f), FVector2f(100.f, 650.f) }, .Scales = { 0.75f, 0.75f } },
			.BrushStyle = Private::MakeBrushStyle(Private::NormalBrushSize),
		},
		// Only 1 point free line narrower than its brush. Draws a dot as wide as the point
		{
			.Stroke = { .Points = { FVector2f(300.f, 300.f) }, .Scales = { 0.25f } },
			.BrushStyle = Private::MakeBrushStyle(Private::NormalBrushSize),
		},
	});
	return FreeLines;
}

FDoodleLassos MakeLassos()
{
	FDoodleLassos Lassos;
	Lassos.AddLassos({
		// Normal brush convex lasso, with fill
		{
			.Stroke      = { .Points = { FVector2f(0.f, 0.f), FVector2f(100.f, 0.f), FVector2f(100.f, 100.f), FVector2f(0.f, 100.f) } },
			.FillOpacity = 0.25f,
			.BrushStyle  = Private::MakeBrushStyle(Private::NormalBrushSize),
		},
		// Normal brush concave lasso wound the other way around, with fill
		{
			.Stroke      = { .Points = { FVector2f(0.f, 0.f), FVector2f(0.f, 100.f), FVector2f(50.f, 50.f), FVector2f(100.f, 100.f), FVector2f(100.f, 0.f) } },
			.FillOpacity = 0.5f,
			.BrushStyle  = Private::MakeBrushStyle(Private::NormalBrushSize),
		},
		// Large brush lasso crossing over itself, with fill
		{
			.Stroke      = { .Points = { FVector2f(0.f, 0.f), FVector2f(100.f, 100.f), FVector2f(100.f, 0.f), FVector2f(0.f, 100.f) } },
			.FillOpacity = 0.25f,
			.BrushStyle  = Private::MakeBrushStyle(Private::LargeBrushSize),
		},
		// Normal brush lasso closing back on itself in the opposite direction, no fill
		{
			.Stroke      = { .Points = { FVector2f(0.f, 0.f), FVector2f(100.f, 0.f), FVector2f(100.f, 4.f), FVector2f(0.f, 8.f) } },
			.FillOpacity = 0.f,
			.BrushStyle  = Private::MakeBrushStyle(Private::NormalBrushSize),
		},
		// Collinear points, with fill. Encloses no area, so no fill geometry
		{
			.Stroke      = { .Points = { FVector2f(0.f, 0.f), FVector2f(50.f, 50.f), FVector2f(100.f, 100.f) } },
			.FillOpacity = 0.25f,
			.BrushStyle  = Private::MakeBrushStyle(Private::NormalBrushSize),
		},
		// Zero brush size. No geometry
		{
			.Stroke      = { .Points = { FVector2f(0.f, 0.f), FVector2f(100.f, 0.f), FVector2f(100.f, 100.f) } },
			.FillOpacity = 0.25f,
			.BrushStyle  = Private::MakeBrushStyle(Private::ZeroBrushSize),
		},
		// Only 2 points. Not enough to close a loop, no geometry
		{
			.Stroke     = { .Points = { FVector2f(25.f, 25.f), FVector2f(125.f, 125.f) } },
			.BrushStyle = Private::MakeBrushStyle(Private::NormalBrushSize),
		},
		// All points at the same position, with fill. No geometry
		{
			.Stroke      = { .Points = { FVector2f(25.f, 25.f), FVector2f(25.f, 25.f), FVector2f(25.f, 25.f) } },
			.FillOpacity = 0.25f,
			.BrushStyle  = Private::MakeBrushStyle(Private::NormalBrushSize),
		},
		// Large brush lasso varying its width along it, with fill
		{
			.Stroke      = { .Points = { FVector2f(0.f, 300.f), FVector2f(100.f, 300.f), FVector2f(100.f, 400.f), FVector2f(0.f, 400.f) }, .Scales = { 0.0625f, 1.f, 0.375f, 0.75f } },
			.FillOpacity = 0.25f,
			.BrushStyle  = Private::MakeBrushStyle(Private::LargeBrushSize),
		},
		// Normal brush lasso crossing over itself as it tapers, no fill
		{
			.Stroke      = { .Points = { FVector2f(0.f, 500.f), FVector2f(100.f, 600.f), FVector2f(100.f, 500.f), FVector2f(0.f, 600.f) }, .Scales = { 1.f, 0.25f, 0.75f, 0.125f } },
			.FillOpacity = 0.f,
			.BrushStyle  = Private::MakeBrushStyle(Private::NormalBrushSize),
		},
	});
	return Lassos;
}

FDoodleRectangles MakeRectangles()
{
	FDoodleRectangles Rectangles;
	Rectangles.AddRectangles({
		// Normal brush rect, with fill
		{
			.Point       = FVector2f(0.f, 0.f),
			.Size        = FVector2f(100.f, 100.f),
			.FillOpacity = 0.25f,
			.BrushStyle  = Private::MakeBrushStyle(Private::NormalBrushSize),
		},
		// Large brush rect, no fill
		{
			.Point       = FVector2f(100.f, 100.f),
			.Size        = FVector2f(200.f, 200.f),
			.FillOpacity = 0.f,
			.BrushStyle  = Private::MakeBrushStyle(Private::LargeBrushSize),
		},
		// Zero brush size. No geometry
		{
			.Point      = FVector2f(0.f, 0.f),
			.Size       = FVector2f(200.f, 200.f),
			.BrushStyle = Private::MakeBrushStyle(Private::ZeroBrushSize),
		},
		// Zero size. No geometry
		{
			.Point      = FVector2f(100.f, 100.f),
			.Size       = FVector2f(0.f, 0.f),
			.BrushStyle = Private::MakeBrushStyle(Private::NormalBrushSize),
		}
	});
	return Rectangles;
}

FDoodleEllipses MakeEllipses()
{
	FDoodleEllipses Ellipses;
	Ellipses.AddEllipses({
		// Normal brush ellipse, with fill
		{
			.Center      = FVector2f(0.f, 0.f),
			.Radius      = FVector2f(100.f, 100.f),
			.FillOpacity = 0.25f,
			.BrushStyle  = Private::MakeBrushStyle(Private::NormalBrushSize),
		},
		// Large brush ellipse, no fill
		{
			.Center      = FVector2f(100.f, 100.f),
			.Radius      = FVector2f(200.f, 200.f),
			.FillOpacity = 0.f,
			.BrushStyle  = Private::MakeBrushStyle(Private::LargeBrushSize),
		},
		// Zero brush size. No geometry
		{
			.Center     = FVector2f(0.f, 0.f),
			.Radius     = FVector2f(200.f, 200.f),
			.BrushStyle = Private::MakeBrushStyle(Private::ZeroBrushSize),
		},
		// Zero radius. No geometry
		{
			.Center     = FVector2f(100.f, 100.f),
			.Radius     = FVector2f(0.f, 0.f),
			.BrushStyle = Private::MakeBrushStyle(Private::NormalBrushSize),
		}
	});
	return Ellipses;
}

FDoodleTriangles MakeTriangles()
{
	FDoodleTriangles Triangles;
	Triangles.AddTriangles({
		// Normal brush triangle, with fill
		{
			.Points = { FVector2f(0.f, 0.f), FVector2f(100.f, 100.f), FVector2f(200.f, 200.f) },
			.FillOpacity = 0.25f,
			.BrushStyle = Private::MakeBrushStyle(Private::NormalBrushSize),
		},
		// Large brush triangle, no fill
		{
			.Points = { FVector2f(25.f, 25.f), FVector2f(125.f, 125.f), FVector2f(225.f, 225.f) },
			.FillOpacity = 0.f,
			.BrushStyle = Private::MakeBrushStyle(Private::LargeBrushSize),
		},
		// Zero brush size. No geometry
		{
			.Points = { FVector2f(50.f, 50.f), FVector2f(150.f, 150.f), FVector2f(250.f, 250.f) },
			.BrushStyle = Private::MakeBrushStyle(Private::ZeroBrushSize),
		},
		// Zero size. No geometry
		{
			.Points = { FVector2f(100.f, 100.f), FVector2f(100.f, 100.f), FVector2f(100.f, 100.f) },
			.BrushStyle = Private::MakeBrushStyle(Private::NormalBrushSize),
		}
	});
	return Triangles;
}

FDoodleArrows MakeArrows()
{
	FDoodleArrows Arrows;
	Arrows.AddArrows({
		// Normal brush unidirectional arrow
		{
			.Start      = FVector2f(0.f, 0.f),
			.End        = FVector2f(100.f, 100.f),
			.Properties = EDoodleArrowProperties::None,
			.BrushStyle = Private::MakeBrushStyle(Private::NormalBrushSize),
		},
		// Normal brush bidirectional arrow
		{
			.Start      = FVector2f(0.f, 0.f),
			.End        = FVector2f(300.f, 300.f),
			.Properties = EDoodleArrowProperties::Bidirectional,
			.BrushStyle = Private::MakeBrushStyle(Private::NormalBrushSize),
		},
		// Large brush unidirectional arrow
		{
			.Start      = FVector2f(200.f, 200.f),
			.End        = FVector2f(400.f, 400.f),
			.Properties = EDoodleArrowProperties::None,
			.BrushStyle = Private::MakeBrushStyle(Private::LargeBrushSize),
		},
		// Large brush bidirectional arrow
		{
			.Start      = FVector2f(100.f, 100.f),
			.End        = FVector2f(200.f, 200.f),
			.Properties = EDoodleArrowProperties::Bidirectional,
			.BrushStyle = Private::MakeBrushStyle(Private::LargeBrushSize),
		},
		// Zero brush size. No geometry
		{
			.Start = FVector2f(0.f, 0.f),
			.End   = FVector2f(200.f, 200.f),
			.Properties = EDoodleArrowProperties::Bidirectional,
			.BrushStyle = Private::MakeBrushStyle(Private::ZeroBrushSize),
		},
		// Start == End. No geometry
		{
			.Start = FVector2f(100.f, 100.f),
			.End   = FVector2f(100.f, 100.f),
			.Properties = EDoodleArrowProperties::Bidirectional,
			.BrushStyle = Private::MakeBrushStyle(Private::NormalBrushSize),
		}
	});
	return Arrows;
}

FDoodleFreeLines MakeScaledFreeLine(TArray<FVector2f> InPoints, TArray<float> InStrokeScales, float InBrushSize)
{
	FDoodleFreeLines FreeLines;
	FreeLines.AddFreeLine({
		.Stroke =
			{
				.Points = MoveTemp(InPoints),
				.Scales = MoveTemp(InStrokeScales)
			},
		.BrushStyle =
			{
				.Size = InBrushSize
			},
	});
	return FreeLines;
}

FDoodleLassos MakeScaledLasso(TArray<FVector2f> InPoints, TArray<float> InStrokeScales, float InBrushSize)
{
	FDoodleLassos Lassos;
	Lassos.AddLasso({
		.Stroke =
			{
				.Points = MoveTemp(InPoints),
				.Scales = MoveTemp(InStrokeScales)
			},
		.BrushStyle =
			{
				.Size = InBrushSize
			},
	});
	return Lassos;
}

bool FBuiltGeometry::Covers(const FVector2f& InPoint) const
{
	for (int32 Index = 0; Index + 2 < Indices.Num(); Index += 3)
	{
		const UE::Geometry::FTriangle2f Triangle(Vertices[Indices[Index]], Vertices[Indices[Index + 1]], Vertices[Indices[Index + 2]]);
		if (!FMath::IsNearlyZero(Triangle.Area()) && Triangle.IsInsideOrOn(InPoint))
		{
			return true;
		}
	}
	return false;
}

TArray<Geometry::FGeneralPolygon2d> GetCoveredPolygons(const FBuiltGeometry& InBuilt)
{
	TArray<Geometry::FGeneralPolygon2d> Triangles;
	Triangles.Reserve(InBuilt.Indices.Num() / 3);
	for (int32 Index = 0; Index + 2 < InBuilt.Indices.Num(); Index += 3)
	{
		Geometry::FPolygon2d Triangle(TArray<FVector2d>{ FVector2d(InBuilt.Vertices[InBuilt.Indices[Index]]), FVector2d(InBuilt.Vertices[InBuilt.Indices[Index + 1]]), FVector2d(InBuilt.Vertices[InBuilt.Indices[Index + 2]]) });
		if (FMath::IsNearlyZero(Triangle.SignedArea()))
		{
			continue;
		}

		// The union adds windings as they are, so every triangle has to wind the same way
		if (Triangle.SignedArea() < 0.0)
		{
			Triangle.Reverse();
		}
		Triangles.Add(Geometry::FGeneralPolygon2d(MoveTemp(Triangle)));
	}

	TArray<Geometry::FGeneralPolygon2d> Covered;
	if (!Geometry::PolygonsUnion(Triangles, Covered, /*bCopyInputOnFailure*/false))
	{
		return {};
	}
	return Covered;
}

TArray<Geometry::FGeneralPolygon2d> MakeIdealStrokePolygons(TConstArrayView<FVector2f> InCenters, TConstArrayView<float> InRadii)
{
	if (InCenters.IsEmpty() || !ensure(InCenters.Num() == InRadii.Num()))
	{
		return {};
	}

	// Fine enough to be all but a true circle
	constexpr int32 CircleSampleCount = 256;

	auto AddCircleSamples = [](TArray<FVector2d>& OutSamples, const FVector2f& InCenter, float InRadius)
		{
			for (int32 SampleIndex = 0; SampleIndex < CircleSampleCount; ++SampleIndex)
			{
				const double Angle = UE_DOUBLE_TWO_PI * SampleIndex / CircleSampleCount;
				OutSamples.Add(FVector2d(InCenter) + FVector2d(FMath::Cos(Angle), FMath::Sin(Angle)) * InRadius);
			}
		};

	// A single point is its own disk
	const int32 SegmentCount = FMath::Max(InCenters.Num() - 1, 1);

	TArray<Geometry::FGeneralPolygon2d> Hulls;
	TArray<FVector2d> Samples;
	for (int32 SegmentIndex = 0; SegmentIndex < SegmentCount; ++SegmentIndex)
	{
		const int32 EndIndex = FMath::Min(SegmentIndex + 1, InCenters.Num() - 1);

		Samples.Reset();
		AddCircleSamples(Samples, InCenters[SegmentIndex], InRadii[SegmentIndex]);
		AddCircleSamples(Samples, InCenters[EndIndex], InRadii[EndIndex]);

		Geometry::FConvexHull2d Hull;
		if (!Hull.Solve(Samples))
		{
			continue;
		}

		TArray<FVector2d> HullPoints;
		for (const int32 SampleIndex : Hull.GetPolygonIndices())
		{
			HullPoints.Add(Samples[SampleIndex]);
		}

		Geometry::FPolygon2d Polygon(MoveTemp(HullPoints));
		if (Polygon.SignedArea() < 0.0)
		{
			Polygon.Reverse();
		}
		Hulls.Add(Geometry::FGeneralPolygon2d(MoveTemp(Polygon)));
	}

	TArray<Geometry::FGeneralPolygon2d> Ideal;
	if (!Geometry::PolygonsUnion(Hulls, Ideal, /*bCopyInputOnFailure*/false))
	{
		return {};
	}
	return Ideal;
}

double GetDifferenceThickness(TConstArrayView<Geometry::FGeneralPolygon2d> InPolygons, TConstArrayView<Geometry::FGeneralPolygon2d> InSubtracted)
{
	TArray<Geometry::FGeneralPolygon2d> Difference;
	if (!Geometry::PolygonsDifference(InPolygons, InSubtracted, Difference))
	{
		return TNumericLimits<double>::Max();
	}

	// About the width of a thin sliver
	double MaxThickness = 0.0;
	for (const Geometry::FGeneralPolygon2d& Part : Difference)
	{
		MaxThickness = FMath::Max(MaxThickness, 2.0 * FMath::Abs(Part.SignedArea()) / Part.Perimeter());
	}
	return MaxThickness;
}

double GetArcSliverTolerance(TConstArrayView<float> InRadii)
{
	double MaxSagitta = 0.0;
	for (const float Radius : InRadii)
	{
		MaxSagitta = FMath::Max(MaxSagitta, Radius * (1.0 - FMath::Cos(UE_DOUBLE_HALF_PI / GetSemiCircleSegmentCount(Radius))));
	}
	return MaxSagitta + 0.01;
}

FBuiltGeometry BuildGeometryData(const FDoodleFreeLines& InFreeLines, const FGeometryOptions& InOptions)
{
	return Private::BuildPrimitivesGeometry(InFreeLines, InOptions);
}

FBuiltGeometry BuildGeometryData(const FDoodleLassos& InLassos, const FGeometryOptions& InOptions)
{
	return Private::BuildPrimitivesGeometry(InLassos, InOptions);
}

#if WITH_DEV_AUTOMATION_TESTS

TConstArrayView<int32> GetIndicesToRemove()
{
	static int32 Indices[] { 0, 3, 5 };
	return MakeArrayView(Indices, UE_ARRAY_COUNT(Indices));
}

TConstArrayView<int32> GetRemoveSurvivingIndices()
{
	static int32 Indices[] { 1, 2, 4, 6 };
	return MakeArrayView(Indices, UE_ARRAY_COUNT(Indices));
}

namespace
{

bool TestArrayCounts(TNotNull<FAutomationTestBase*> InTest, const FDoodleBrushStyles& In, int32 InNum)
{
	bool bResult = true;
	bResult &= InTest->TestEqual(TEXT("BrushSizes match expected num"), In.GetBrushSizes().Num(), InNum);
	bResult &= InTest->TestEqual(TEXT("BrushColors match expected num"), In.GetBrushColors().Num(), InNum);
	return bResult;
}

bool TestArrayCounts(TNotNull<FAutomationTestBase*> InTest, const FDoodlePrimitiveDescs& In, int32 InNum)
{
	bool bResult = true;
	bResult &= InTest->TestEqual(TEXT("DrawOrders match expected num"), In.GetDrawOrders().Num(), InNum);
	bResult &= InTest->TestEqual(TEXT("PrimitiveIds match expected num"), In.GetPrimitiveIds().Num(), InNum);
	return bResult;
}

bool TestArrayCounts(TNotNull<FAutomationTestBase*> InTest, const FDoodleSceneTransforms& In, int32 InNum)
{
	return InTest->TestEqual(TEXT("Scene transform offsets match expected num"), In.GetOffsets().Num(), InNum);
}

} // Anonymous namespace

bool TestArrayCounts(TNotNull<FAutomationTestBase*> InTest, const FDoodleLines& In, int32 InExpectedNum)
{
	bool bResult = true;
	bResult &= InTest->TestEqual(TEXT("Line point groups of 2 match expected num"), In.GetAllPoints().Num(), InExpectedNum * 2);
	bResult &= TestArrayCounts(InTest, In.GetDescs(), InExpectedNum);
	bResult &= TestArrayCounts(InTest, In.GetBrushStyles(), InExpectedNum);
	bResult &= TestArrayCounts(InTest, In.GetSceneTransforms(), InExpectedNum);
	return bResult;
}

bool TestArrayCounts(TNotNull<FAutomationTestBase*> InTest, const FDoodleFreeLines& In, int32 InExpectedNum)
{
	bool bResult = true;
	bResult &= InTest->TestEqual(TEXT("Point ranges match expected num"), In.GetPointRanges().Num(), InExpectedNum);
	bResult &= InTest->TestEqual(TEXT("Stroke ranges match expected num"), In.GetStrokeRanges().Num(), InExpectedNum);

	bool bStrokeScalesMatchPoints = true;
	for (int32 Index = 0; Index < In.Num(); ++Index)
	{
		const int32 StrokeScaleCount = In.GetStrokeScales(Index).Num();
		bStrokeScalesMatchPoints &= StrokeScaleCount == 0 || StrokeScaleCount == In.GetPoints(Index).Num();
	}
	bResult &= InTest->TestTrue(TEXT("Stroke scales are either none or one per point"), bStrokeScalesMatchPoints);
	bResult &= TestArrayCounts(InTest, In.GetDescs(), InExpectedNum);
	bResult &= TestArrayCounts(InTest, In.GetBrushStyles(), InExpectedNum);
	bResult &= TestArrayCounts(InTest, In.GetSceneTransforms(), InExpectedNum);
	return bResult;
}

bool TestArrayCounts(TNotNull<FAutomationTestBase*> InTest, const FDoodleLassos& In, int32 InExpectedNum)
{
	bool bResult = true;
	bResult &= InTest->TestEqual(TEXT("Lasso point ranges match expected num"), In.GetPointRanges().Num(), InExpectedNum);
	bResult &= InTest->TestEqual(TEXT("Lasso stroke ranges match expected num"), In.GetStrokeRanges().Num(), InExpectedNum);
	bResult &= InTest->TestEqual(TEXT("Lasso fill opacities match expected num"), In.GetFillOpacities().Num(), InExpectedNum);

	bool bStrokeScalesMatchPoints = true;
	for (int32 Index = 0; Index < In.Num(); ++Index)
	{
		const int32 StrokeScaleCount = In.GetStrokeScales(Index).Num();
		bStrokeScalesMatchPoints &= StrokeScaleCount == 0 || StrokeScaleCount == In.GetPoints(Index).Num();
	}
	bResult &= InTest->TestTrue(TEXT("Lasso stroke scales are either none or one per point"), bStrokeScalesMatchPoints);
	bResult &= TestArrayCounts(InTest, In.GetDescs(), InExpectedNum);
	bResult &= TestArrayCounts(InTest, In.GetBrushStyles(), InExpectedNum);
	bResult &= TestArrayCounts(InTest, In.GetSceneTransforms(), InExpectedNum);
	return bResult;
}

bool TestArrayCounts(TNotNull<FAutomationTestBase*> InTest, const FDoodleEllipses& In, int32 InExpectedNum)
{
	bool bResult = true;
	bResult &= InTest->TestEqual(TEXT("Ellipse centers match expected num"), In.GetCenters().Num(), InExpectedNum);
	bResult &= InTest->TestEqual(TEXT("Ellipse radii match expected num"), In.GetRadii().Num(), InExpectedNum);
	bResult &= InTest->TestEqual(TEXT("Ellipse fill opacities match expected num"), In.GetFillOpacities().Num(), InExpectedNum);
	bResult &= TestArrayCounts(InTest, In.GetDescs(), InExpectedNum);
	bResult &= TestArrayCounts(InTest, In.GetBrushStyles(), InExpectedNum);
	bResult &= TestArrayCounts(InTest, In.GetSceneTransforms(), InExpectedNum);
	return bResult;
}

bool TestArrayCounts(TNotNull<FAutomationTestBase*> InTest, const FDoodleRectangles& In, int32 InExpectedNum)
{
	bool bResult = true;
	bResult &= InTest->TestEqual(TEXT("Rectangle points match expected num"), In.GetPoints().Num(), InExpectedNum);
	bResult &= InTest->TestEqual(TEXT("Rectangle sizes match expected num"), In.GetSizes().Num(), InExpectedNum);
	bResult &= InTest->TestEqual(TEXT("Rectangle fill opacities match expected num"), In.GetFillOpacities().Num(), InExpectedNum);
	bResult &= TestArrayCounts(InTest, In.GetDescs(), InExpectedNum);
	bResult &= TestArrayCounts(InTest, In.GetBrushStyles(), InExpectedNum);
	bResult &= TestArrayCounts(InTest, In.GetSceneTransforms(), InExpectedNum);
	return bResult;
}

bool TestArrayCounts(TNotNull<FAutomationTestBase*> InTest, const FDoodleTriangles& In, int32 InExpectedNum)
{
	bool bResult = true;
	bResult &= InTest->TestEqual(TEXT("Triangle point groups of 3 match expected num"), In.GetAllPoints().Num(), InExpectedNum * 3);
	bResult &= InTest->TestEqual(TEXT("Triangle fill opacities match expected num"), In.GetFillOpacities().Num(), InExpectedNum);
	bResult &= TestArrayCounts(InTest, In.GetDescs(), InExpectedNum);
	bResult &= TestArrayCounts(InTest, In.GetBrushStyles(), InExpectedNum);
	bResult &= TestArrayCounts(InTest, In.GetSceneTransforms(), InExpectedNum);
	return bResult;
}

bool TestArrayCounts(TNotNull<FAutomationTestBase*> InTest, const FDoodleArrows& In, int32 InExpectedNum)
{
	bool bResult = true;
	bResult &= InTest->TestEqual(TEXT("Arrow point groups of 2 match expected num"), In.GetAllPoints().Num(), InExpectedNum * 2);
	bResult &= InTest->TestEqual(TEXT("Arrow properties match expected num"), In.GetProperties().Num(), InExpectedNum);
	bResult &= TestArrayCounts(InTest, In.GetDescs(), InExpectedNum);
	bResult &= TestArrayCounts(InTest, In.GetBrushStyles(), InExpectedNum);
	bResult &= TestArrayCounts(InTest, In.GetSceneTransforms(), InExpectedNum);
	return bResult;
}

namespace
{

bool TestKeys(TNotNull<FAutomationTestBase*> InTest, const FDoodleBrushStyles& In, int32 InIndex, int32 InKey)
{
	bool bResult = true;
	const FBrushStyle BrushStyle = FromKey<FBrushStyle>(InKey);

	bResult &= InTest->TestEqual(*FString::Printf(TEXT("BrushSize at %d matches with key"), InIndex), In.GetBrushSizes()[InIndex], BrushStyle.Size);
	bResult &= InTest->TestTrue(*FString::Printf(TEXT("BrushColor at %d matches with key"), InIndex), In.GetBrushColors()[InIndex].Equals(BrushStyle.Color));

	return bResult;
}

bool TestKeys(TNotNull<FAutomationTestBase*> InTest, const FDoodlePrimitiveDescs& In, int32 InIndex, int32 InKey, TConstArrayView<FGuid> InOriginalIds)
{
	bool bResult = true;
	const FPrimitiveDesc Desc = FromKey<FPrimitiveDesc>(InKey);

	bResult &= InTest->TestEqual(*FString::Printf(TEXT("DrawOrder at %d matches with key"), InIndex), In.GetDrawOrders()[InIndex], Desc.DrawOrder);
	bResult &= InTest->TestEqual(*FString::Printf(TEXT("PrimitiveId at %d matches with key"), InIndex), In.GetPrimitiveIds()[InIndex], InOriginalIds[InKey]);

	return bResult;
}

bool TestKeys(TNotNull<FAutomationTestBase*> InTest, const FDoodleSceneTransforms& In, int32 InIndex, int32 InKey)
{
	const FPrimitiveSceneTransform SceneTransform = FromKey<FPrimitiveSceneTransform>(InKey);
	return InTest->TestEqual(*FString::Printf(TEXT("Scene transform offset at %d matches with key"), InIndex), In.GetOffsets()[InIndex], SceneTransform.Offset);
}

} // Anonymous namespace

bool TestCompareWithKey(TNotNull<FAutomationTestBase*> InTest, const FDoodleLines& In, TConstArrayView<FGuid> InOriginalIds, TFunctionRef<int32(int32)> InGetKey)
{
	bool bResult = true;
	const int32 Num = In.Num();

	for (int32 Index = 0; Index < Num; ++Index)
	{
		const int32 Key = InGetKey(Index);
		const FLine Line = MakeLine(Key);

		const TConstArrayView<FVector2f> Points = In.GetPoints(Index);
		bResult &= InTest->TestEqual(*FString::Printf(TEXT("Line point count at %d matches with key"), Index), Points.Num(), 2);

		if (Points.Num() == 2)
		{
			bResult &= InTest->TestEqual(*FString::Printf(TEXT("Line start at %d matches with key"), Index), Points[0], Line.Start);
			bResult &= InTest->TestEqual(*FString::Printf(TEXT("Line end at %d matches with key"), Index), Points[1], Line.End);
		}

		bResult &= TestKeys(InTest, In.GetDescs(), Index, Key, InOriginalIds);
		bResult &= TestKeys(InTest, In.GetBrushStyles(), Index, Key);
		bResult &= TestKeys(InTest, In.GetSceneTransforms(), Index, Key);
	}

	return bResult;
}

bool TestCompareWithKey(TNotNull<FAutomationTestBase*> InTest, const FDoodleFreeLines& In, TConstArrayView<FGuid> InOriginalIds, TFunctionRef<int32(int32)> InGetKey)
{
	bool bResult = true;
	const int32 Num = In.Num();

	for (int32 Index = 0; Index < Num; ++Index)
	{
		const int32 Key = InGetKey(Index);
		const FFreeLine FreeLine = MakeFreeLine(Key);

		const TConstArrayView<FVector2f> Points = In.GetPoints(Index);
		bResult &= InTest->TestEqual(*FString::Printf(TEXT("Free line point count at %d matches with key"), Index), Points.Num(), FreeLine.Stroke.Points.Num());

		const int32 PointNum = FMath::Min(Points.Num(), FreeLine.Stroke.Points.Num());
		for (int32 PointIndex = 0; PointIndex < PointNum; ++PointIndex)
		{
			bResult &= InTest->TestEqual(*FString::Printf(TEXT("Free line point %d at %d matches with key"), PointIndex, Index), Points[PointIndex], FreeLine.Stroke.Points[PointIndex]);
		}

		const TConstArrayView<float> StrokeScales = In.GetStrokeScales(Index);
		bResult &= InTest->TestEqual(*FString::Printf(TEXT("Free line stroke scale count at %d matches with key"), Index), StrokeScales.Num(), FreeLine.Stroke.Scales.Num());

		const int32 StrokeScaleNum = FMath::Min(StrokeScales.Num(), FreeLine.Stroke.Scales.Num());
		for (int32 StrokeScaleIndex = 0; StrokeScaleIndex < StrokeScaleNum; ++StrokeScaleIndex)
		{
			bResult &= InTest->TestEqual(*FString::Printf(TEXT("Free line stroke scale %d at %d matches with key"), StrokeScaleIndex, Index), StrokeScales[StrokeScaleIndex], FreeLine.Stroke.Scales[StrokeScaleIndex]);
		}

		bResult &= TestKeys(InTest, In.GetDescs(), Index, Key, InOriginalIds);
		bResult &= TestKeys(InTest, In.GetBrushStyles(), Index, Key);
		bResult &= TestKeys(InTest, In.GetSceneTransforms(), Index, Key);
	}

	return bResult;
}

bool TestCompareWithKey(TNotNull<FAutomationTestBase*> InTest, const FDoodleLassos& In, TConstArrayView<FGuid> InOriginalIds, TFunctionRef<int32(int32)> InGetKey)
{
	bool bResult = true;
	const int32 Num = In.Num();

	for (int32 Index = 0; Index < Num; ++Index)
	{
		const int32 Key = InGetKey(Index);
		const FLasso Lasso = MakeLasso(Key);

		const TConstArrayView<FVector2f> Points = In.GetPoints(Index);
		bResult &= InTest->TestEqual(*FString::Printf(TEXT("Lasso point count at %d matches with key"), Index), Points.Num(), Lasso.Stroke.Points.Num());

		const int32 PointNum = FMath::Min(Points.Num(), Lasso.Stroke.Points.Num());
		for (int32 PointIndex = 0; PointIndex < PointNum; ++PointIndex)
		{
			bResult &= InTest->TestEqual(*FString::Printf(TEXT("Lasso point %d at %d matches with key"), PointIndex, Index), Points[PointIndex], Lasso.Stroke.Points[PointIndex]);
		}

		const TConstArrayView<float> StrokeScales = In.GetStrokeScales(Index);
		bResult &= InTest->TestEqual(*FString::Printf(TEXT("Lasso stroke scale count at %d matches with key"), Index), StrokeScales.Num(), Lasso.Stroke.Scales.Num());

		const int32 StrokeScaleNum = FMath::Min(StrokeScales.Num(), Lasso.Stroke.Scales.Num());
		for (int32 StrokeScaleIndex = 0; StrokeScaleIndex < StrokeScaleNum; ++StrokeScaleIndex)
		{
			bResult &= InTest->TestEqual(*FString::Printf(TEXT("Lasso stroke scale %d at %d matches with key"), StrokeScaleIndex, Index), StrokeScales[StrokeScaleIndex], Lasso.Stroke.Scales[StrokeScaleIndex]);
		}

		bResult &= InTest->TestEqual(*FString::Printf(TEXT("Lasso fill opacity at %d matches with key"), Index), In.GetFillOpacities()[Index], Lasso.FillOpacity);
		bResult &= TestKeys(InTest, In.GetDescs(), Index, Key, InOriginalIds);
		bResult &= TestKeys(InTest, In.GetBrushStyles(), Index, Key);
		bResult &= TestKeys(InTest, In.GetSceneTransforms(), Index, Key);
	}

	return bResult;
}

bool TestCompareWithKey(TNotNull<FAutomationTestBase*> InTest, const FDoodleEllipses& In, TConstArrayView<FGuid> InOriginalIds, TFunctionRef<int32(int32)> InGetKey)
{
	bool bResult = true;
	const int32 Num = In.Num();

	for (int32 Index = 0; Index < Num; ++Index)
	{
		const int32 Key = InGetKey(Index);
		const FEllipse Ellipse = MakeEllipse(Key);

		bResult &= InTest->TestEqual(*FString::Printf(TEXT("Ellipse center at %d matches with key"), Index), In.GetCenters()[Index], Ellipse.Center);
		bResult &= InTest->TestEqual(*FString::Printf(TEXT("Ellipse radius at %d matches with key"), Index), In.GetRadii()[Index], Ellipse.Radius);
		bResult &= InTest->TestEqual(*FString::Printf(TEXT("Ellipse fill opacity at %d matches with key"), Index), In.GetFillOpacities()[Index], Ellipse.FillOpacity);

		bResult &= TestKeys(InTest, In.GetDescs(), Index, Key, InOriginalIds);
		bResult &= TestKeys(InTest, In.GetBrushStyles(), Index, Key);
		bResult &= TestKeys(InTest, In.GetSceneTransforms(), Index, Key);
	}

	return bResult;
}

bool TestCompareWithKey(TNotNull<FAutomationTestBase*> InTest, const FDoodleRectangles& In, TConstArrayView<FGuid> InOriginalIds, TFunctionRef<int32(int32)> InGetKey)
{
	bool bResult = true;
	const int32 Num = In.Num();

	for (int32 Index = 0; Index < Num; ++Index)
	{
		const int32 Key = InGetKey(Index);
		const FRectangle Rectangle = MakeRectangle(Key);

		bResult &= InTest->TestEqual(*FString::Printf(TEXT("Rectangle point at %d matches with key"), Index), In.GetPoints()[Index], Rectangle.Point);
		bResult &= InTest->TestEqual(*FString::Printf(TEXT("Rectangle size at %d matches with key"), Index), In.GetSizes()[Index], Rectangle.Size);
		bResult &= InTest->TestEqual(*FString::Printf(TEXT("Rectangle fill opacity at %d matches with key"), Index), In.GetFillOpacities()[Index], Rectangle.FillOpacity);

		bResult &= TestKeys(InTest, In.GetDescs(), Index, Key, InOriginalIds);
		bResult &= TestKeys(InTest, In.GetBrushStyles(), Index, Key);
		bResult &= TestKeys(InTest, In.GetSceneTransforms(), Index, Key);
	}

	return bResult;
}

bool TestCompareWithKey(TNotNull<FAutomationTestBase*> InTest, const FDoodleTriangles& In, TConstArrayView<FGuid> InOriginalIds, TFunctionRef<int32(int32)> InGetKey)
{
	bool bResult = true;
	const int32 Num = In.Num();

	for (int32 Index = 0; Index < Num; ++Index)
	{
		const int32 Key = InGetKey(Index);
		const FTriangle Triangle = MakeTriangle(Key);

		const TConstArrayView<FVector2f> Points = In.GetPoints(Index);
		bResult &= InTest->TestEqual(*FString::Printf(TEXT("Triangle point count at %d matches with key"), Index), Points.Num(), 3);

		const int32 PointNum = FMath::Min(Points.Num(), 3);
		for (int32 PointIndex = 0; PointIndex < PointNum; ++PointIndex)
		{
			bResult &= InTest->TestEqual(*FString::Printf(TEXT("Triangle point %d at %d matches with key"), PointIndex, Index), Points[PointIndex], Triangle.Points[PointIndex]);
		}
		bResult &= InTest->TestEqual(*FString::Printf(TEXT("Triangle fill opacity at %d matches with key"), Index), In.GetFillOpacities()[Index], Triangle.FillOpacity);

		bResult &= TestKeys(InTest, In.GetDescs(), Index, Key, InOriginalIds);
		bResult &= TestKeys(InTest, In.GetBrushStyles(), Index, Key);
		bResult &= TestKeys(InTest, In.GetSceneTransforms(), Index, Key);
	}

	return bResult;
}

bool TestCompareWithKey(TNotNull<FAutomationTestBase*> InTest, const FDoodleArrows& In, TConstArrayView<FGuid> InOriginalIds, TFunctionRef<int32(int32)> InGetKey)
{
	bool bResult = true;
	const int32 Num = In.Num();

	for (int32 Index = 0; Index < Num; ++Index)
	{
		const int32 Key = InGetKey(Index);
		const FArrow Arrow = MakeArrow(Key);

		const TConstArrayView<FVector2f> Points = In.GetPoints(Index);
		bResult &= InTest->TestEqual(*FString::Printf(TEXT("Arrow point count at %d matches with key"), Index), Points.Num(), 2);

		if (Points.Num() == 2)
		{
			bResult &= InTest->TestEqual(*FString::Printf(TEXT("Arrow start at %d matches with key"), Index), Points[0], Arrow.Start);
			bResult &= InTest->TestEqual(*FString::Printf(TEXT("Arrow end at %d matches with key"), Index), Points[1], Arrow.End);
		}
		bResult &= InTest->TestTrue(*FString::Printf(TEXT("Arrow properties at %d matches with key"), Index), In.GetProperties()[Index] == Arrow.Properties);

		bResult &= TestKeys(InTest, In.GetDescs(), Index, Key, InOriginalIds);
		bResult &= TestKeys(InTest, In.GetBrushStyles(), Index, Key);
		bResult &= TestKeys(InTest, In.GetSceneTransforms(), Index, Key);
	}

	return bResult;
}

#endif // WITH_DEV_AUTOMATION_TESTS

} // Tests
} // UE::Doodle
