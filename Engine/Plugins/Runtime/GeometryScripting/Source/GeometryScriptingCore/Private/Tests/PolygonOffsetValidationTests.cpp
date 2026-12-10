// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#if WITH_DEV_AUTOMATION_TESTS

#include "Curve/GeneralPolygon2.h"
#include "GeometryScript/GeometryScriptTypes.h"
#include "GeometryScript/PolygonFunctions.h"
#include "Misc/AutomationTest.h"

// Tests for UE-402041: polygon offsets must survive non-finite or overflowing offsets, unbounded miter limits and oversized inward offsets.

namespace UE::GeometryScriptTests::PolygonOffsetValidationLocals
{

using namespace UE::Geometry;

static FPolygon2d MakeSquare(const FVector2d Center, const double HalfSize, const bool bReversed = false)
{
	TArray<FVector2d> Vertices = {
		Center + FVector2d(-HalfSize, -HalfSize),
		Center + FVector2d(HalfSize, -HalfSize),
		Center + FVector2d(HalfSize, HalfSize),
		Center + FVector2d(-HalfSize, HalfSize) };
	if (bReversed)
	{
		Algo::Reverse(Vertices);
	}
	return FPolygon2d(Vertices);
}

static FGeometryScriptGeneralPolygonList MakePolygonList(const TArray<FGeneralPolygon2d>& Polygons)
{
	FGeometryScriptGeneralPolygonList List;
	List.Reset();
	*List.Polygons = Polygons;
	return List;
}

static int64 CountVertices(const FGeometryScriptGeneralPolygonList& List)
{
	int64 NumVertices = 0;
	for (const FGeneralPolygon2d& Polygon : *List.Polygons)
	{
		NumVertices += Polygon.GetOuter().VertexCount();
		for (const FPolygon2d& Hole : Polygon.GetHoles())
		{
			NumVertices += Hole.VertexCount();
		}
	}
	return NumVertices;
}

} // namespace UE::GeometryScriptTests::PolygonOffsetValidationLocals


IMPLEMENT_SIMPLE_AUTOMATION_TEST(FGeometryScriptPolygonOffsetValidationTest,
	"GeometryScript.Polygons.OffsetInputValidation",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FGeometryScriptPolygonOffsetValidationTest::RunTest(const FString& Parameters)
{
	using namespace UE::GeometryScriptTests::PolygonOffsetValidationLocals;
	using namespace UE::Geometry;

	// Non-finite offset fails cleanly and copies the input on request
	{
		const FGeometryScriptGeneralPolygonList List = MakePolygonList({ FGeneralPolygon2d(MakeSquare(FVector2d::Zero(), 10.0)) });
		FGeometryScriptPolygonOffsetOptions OffsetOptions;
		bool bOperationSuccess = true;
		const FGeometryScriptGeneralPolygonList Result = UGeometryScriptLibrary_PolygonListFunctions::PolygonsOffset(
			List, OffsetOptions, std::numeric_limits<double>::quiet_NaN(), bOperationSuccess, true);
		UTEST_FALSE("NaN offset failed", bOperationSuccess);
		UTEST_EQUAL("Input was copied on failure", Result.Polygons->Num(), 1);
		const FGeneralPolygon2d& Copied = (*Result.Polygons)[0];
		const FGeneralPolygon2d& Input = (*List.Polygons)[0];
		UTEST_EQUAL("Copied polygon has the input's vertex count", Copied.GetOuter().VertexCount(), Input.GetOuter().VertexCount());
		for (int32 VertexIndex = 0; VertexIndex < Input.GetOuter().VertexCount(); ++VertexIndex)
		{
			UTEST_TRUE(*FString::Printf(TEXT("Copied vertex %d matches the input"), VertexIndex), Copied.GetOuter()[VertexIndex] == Input.GetOuter()[VertexIndex]);
		}
		UTEST_EQUAL("Copied polygon has the input's holes", Copied.GetHoles().Num(), Input.GetHoles().Num());
	}

	// An unbounded miter limit is clamped instead of poisoning the coordinate conversion
	{
		const FGeometryScriptGeneralPolygonList List = MakePolygonList({ FGeneralPolygon2d(MakeSquare(FVector2d::Zero(), 10.0)) });
		FGeometryScriptPolygonOffsetOptions OffsetOptions;
		OffsetOptions.JoinType = EGeometryScriptPolyOffsetJoinType::Miter;
		OffsetOptions.MiterLimit = std::numeric_limits<double>::max();
		bool bOperationSuccess = false;
		const FGeometryScriptGeneralPolygonList Result = UGeometryScriptLibrary_PolygonListFunctions::PolygonsOffset(
			List, OffsetOptions, 5.0, bOperationSuccess, false);
		UTEST_TRUE("Huge miter limit offset succeeded", bOperationSuccess);
		UTEST_EQUAL("Offset produced one polygon", Result.Polygons->Num(), 1);
		// Right-angle corners always miter, so the offset is a 30x30 square
		UTEST_TRUE("Huge miter limit offset has the expected size", FMath::IsNearlyEqual((*Result.Polygons)[0].GetOuter().Area(), 900.0, 0.01));

		// A miter limit of 1 or less still disables miters. Clipper always miters turns of 90
		// degrees or less, so use a 70/110 degree rhombus whose acute corners turn 110 degrees.
		const double CosAcute = FMath::Cos(FMath::DegreesToRadians(70.0));
		const double SinAcute = FMath::Sin(FMath::DegreesToRadians(70.0));
		const FPolygon2d Rhombus(TArray<FVector2d>{ FVector2d(0, 0), FVector2d(20, 0),
			FVector2d(20 + 20 * CosAcute, 20 * SinAcute), FVector2d(20 * CosAcute, 20 * SinAcute) });
		const FGeometryScriptGeneralPolygonList RhombusList = MakePolygonList({ FGeneralPolygon2d(Rhombus) });
		OffsetOptions.MiterLimit = 1.0;
		const FGeometryScriptGeneralPolygonList SquaredResult = UGeometryScriptLibrary_PolygonListFunctions::PolygonsOffset(
			RhombusList, OffsetOptions, 5.0, bOperationSuccess, false);
		OffsetOptions.MiterLimit = 2.0;
		const FGeometryScriptGeneralPolygonList MiteredResult = UGeometryScriptLibrary_PolygonListFunctions::PolygonsOffset(
			RhombusList, OffsetOptions, 5.0, bOperationSuccess, false);
		UTEST_EQUAL("Miter limit 1 squares the acute corners", CountVertices(SquaredResult), 6);
		UTEST_EQUAL("Miter limit 2 miters the acute corners", CountVertices(MiteredResult), 4);
	}

	// An inward offset far larger than the input does not overflow the scaled offset
	{
		const FGeometryScriptGeneralPolygonList List = MakePolygonList({ FGeneralPolygon2d(MakeSquare(FVector2d::Zero(), 10.0)) });
		FGeometryScriptPolygonOffsetOptions OffsetOptions;
		OffsetOptions.JoinType = EGeometryScriptPolyOffsetJoinType::Miter;
		bool bOperationSuccess = false;
		const FGeometryScriptGeneralPolygonList Result = UGeometryScriptLibrary_PolygonListFunctions::PolygonsOffset(
			List, OffsetOptions, -1e7, bOperationSuccess, false);
		UTEST_TRUE("Huge inward offset succeeded", bOperationSuccess);
		UTEST_EQUAL("Huge inward offset erases the polygon", Result.Polygons->Num(), 0);
	}

	// A finite offset whose padded range overflows double fails cleanly
	{
		const FGeometryScriptGeneralPolygonList List = MakePolygonList({ FGeneralPolygon2d(MakeSquare(FVector2d::Zero(), 10.0)) });
		FGeometryScriptPolygonOffsetOptions OffsetOptions;
		bool bOperationSuccess = true;
		const FGeometryScriptGeneralPolygonList Result = UGeometryScriptLibrary_PolygonListFunctions::PolygonsOffset(
			List, OffsetOptions, 1e308, bOperationSuccess, true);
		UTEST_FALSE("Overflowing polygon offset failed", bOperationSuccess);
		UTEST_EQUAL("Input polygon was copied on failure", Result.Polygons->Num(), 1);
		UTEST_TRUE("Copied polygon matches the input", (*Result.Polygons)[0].GetOuter().GetVertices() == (*List.Polygons)[0].GetOuter().GetVertices());

		const TArray<FVector2D> Path = { FVector2D(0, 0), FVector2D(10, 0), FVector2D(10, 10) };
		FGeometryScriptOpenPathOffsetOptions PathOptions;
		bOperationSuccess = true;
		const FGeometryScriptGeneralPolygonList PathResult = UGeometryScriptLibrary_PolygonListFunctions::CreatePolygonsFromPathOffset(
			Path, PathOptions, 1e308, bOperationSuccess, true);
		UTEST_FALSE("Overflowing path offset failed", bOperationSuccess);
		UTEST_EQUAL("Input path was copied on failure", PathResult.Polygons->Num(), 1);
		UTEST_TRUE("Copied path matches the input", (*PathResult.Polygons)[0].GetOuter().GetVertices() == Path);
	}

	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
