// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#if WITH_DEV_AUTOMATION_TESTS

#include "Curve/GeneralPolygon2.h"
#include "GeometryScript/GeometryScriptTypes.h"
#include "GeometryScript/PolygonFunctions.h"
#include "Misc/AutomationTest.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FGeometryScriptPolygonOffsetUnknownEnumTest,
	"GeometryScript.Polygons.OffsetUnknownJoinAndEndTypes",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FGeometryScriptPolygonOffsetUnknownEnumTest::RunTest(const FString& Parameters)
{
	using namespace UE::Geometry;

	// Out-of-range enum bytes must not be fatal. The fallback ensures fire at most once per process
	// and each logs several error lines (condition, message, stack, blank separators), so they are
	// ignored rather than counted. The condition line is matched to this file's ensures only.
	AddExpectedErrorPlain(TEXT("ConvertJoinTypeEnum: unknown join type"), EAutomationExpectedErrorFlags::Contains, -1);
	AddExpectedErrorPlain(TEXT("ConvertEndTypeEnum: unknown end type"), EAutomationExpectedErrorFlags::Contains, -1);
	AddExpectedError(TEXT("Ensure condition failed: false .*PolygonFunctions\\.cpp"), EAutomationExpectedErrorFlags::Contains, -1);
	AddExpectedErrorPlain(TEXT("Handled ensure"), EAutomationExpectedErrorFlags::Contains, -1);
	AddExpectedErrorPlain(TEXT("Stack:"), EAutomationExpectedErrorFlags::Contains, -1);
	AddExpectedErrorPlain(TEXT("stack for UAT"), EAutomationExpectedErrorFlags::Contains, -1);
	AddExpectedError(TEXT("\\[Callstack\\]"), EAutomationExpectedErrorFlags::Contains, -1);
	AddExpectedError(TEXT("^\\s*$"), EAutomationExpectedErrorFlags::Contains, -1);

	// Corners turn more than 90 degrees and the miter limit is high, so Square, Miter and Round joins
	// give different areas
	const auto Area = [](const FGeometryScriptGeneralPolygonList& List)
	{
		return List.Polygons->Num() == 1 ? (*List.Polygons)[0].SignedArea() : 0.0;
	};

	// Closed polygon offset
	{
		FGeometryScriptGeneralPolygonList List;
		List.Reset();
		List.Polygons->Add(FGeneralPolygon2d(FPolygon2d(TArray<FVector2d>{ FVector2d(0, 0), FVector2d(20, 0), FVector2d(10, 17) })));
		FGeometryScriptPolygonOffsetOptions OffsetOptions;
		OffsetOptions.MiterLimit = 10.0;
		bool bOperationSuccess = false;
		const auto OffsetWithJoin = [&](const EGeometryScriptPolyOffsetJoinType JoinType)
		{
			OffsetOptions.JoinType = JoinType;
			bOperationSuccess = false;
			return UGeometryScriptLibrary_PolygonListFunctions::PolygonsOffset(List, OffsetOptions, 5.0, bOperationSuccess, false);
		};

		const FGeometryScriptGeneralPolygonList Result = OffsetWithJoin(static_cast<EGeometryScriptPolyOffsetJoinType>(99));
		UTEST_TRUE("Closed offset with an out-of-range join value succeeded", bOperationSuccess);
		UTEST_EQUAL("Closed offset with an out-of-range join value produced a polygon", Result.Polygons->Num(), 1);

		const double SquareArea = Area(OffsetWithJoin(EGeometryScriptPolyOffsetJoinType::Square));
		const double MiterArea = Area(OffsetWithJoin(EGeometryScriptPolyOffsetJoinType::Miter));
		const double RoundArea = Area(OffsetWithJoin(EGeometryScriptPolyOffsetJoinType::Round));
		UTEST_FALSE("Square and Miter joins differ for this input", FMath::IsNearlyEqual(SquareArea, MiterArea, 1e-3));
		UTEST_FALSE("Square and Round joins differ for this input", FMath::IsNearlyEqual(SquareArea, RoundArea, 1e-3));
		UTEST_TRUE("Closed offset with an out-of-range join value falls back to Square", FMath::IsNearlyEqual(Area(Result), SquareArea, 1e-6));
	}

	// Open path offset
	{
		const TArray<FVector2D> Path = { FVector2D(0, 0), FVector2D(20, 0), FVector2D(0, 8) };
		FGeometryScriptOpenPathOffsetOptions OffsetOptions;
		OffsetOptions.MiterLimit = 10.0;
		bool bOperationSuccess = false;
		const auto OffsetWithTypes = [&](const EGeometryScriptPolyOffsetJoinType JoinType, const EGeometryScriptPathOffsetEndType EndType)
		{
			OffsetOptions.JoinType = JoinType;
			OffsetOptions.EndType = EndType;
			bOperationSuccess = false;
			return UGeometryScriptLibrary_PolygonListFunctions::CreatePolygonsFromPathOffset(Path, OffsetOptions, 2.0, bOperationSuccess, false);
		};

		const FGeometryScriptGeneralPolygonList Result = OffsetWithTypes(
			static_cast<EGeometryScriptPolyOffsetJoinType>(98), static_cast<EGeometryScriptPathOffsetEndType>(97));
		UTEST_TRUE("Path offset with out-of-range join and end values succeeded", bOperationSuccess);
		UTEST_EQUAL("Path offset with out-of-range join and end values produced a polygon", Result.Polygons->Num(), 1);

		using EJoin = EGeometryScriptPolyOffsetJoinType;
		using EEnd = EGeometryScriptPathOffsetEndType;
		const double SquareArea = Area(OffsetWithTypes(EJoin::Square, EEnd::Square));
		UTEST_FALSE("Square and Miter joins differ for this path", FMath::IsNearlyEqual(SquareArea, Area(OffsetWithTypes(EJoin::Miter, EEnd::Square)), 1e-3));
		UTEST_FALSE("Square and Round joins differ for this path", FMath::IsNearlyEqual(SquareArea, Area(OffsetWithTypes(EJoin::Round, EEnd::Square)), 1e-3));
		UTEST_FALSE("Square and Butt ends differ for this path", FMath::IsNearlyEqual(SquareArea, Area(OffsetWithTypes(EJoin::Square, EEnd::Butt)), 1e-3));
		UTEST_FALSE("Square and Round ends differ for this path", FMath::IsNearlyEqual(SquareArea, Area(OffsetWithTypes(EJoin::Square, EEnd::Round)), 1e-3));
		UTEST_TRUE("Path offset with out-of-range join and end values falls back to Square", FMath::IsNearlyEqual(Area(Result), SquareArea, 1e-6));
	}

	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
