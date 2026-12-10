// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#if WITH_DEV_AUTOMATION_TESTS

#include "DynamicMesh/DynamicMesh3.h"
#include "GeometryScript/GeometryScriptTypes.h"
#include "GeometryScript/MeshPrimitiveFunctions.h"
#include "GeometryScript/MeshRepairFunctions.h"
#include "Misc/AutomationTest.h"
#include "UDynamicMesh.h"

namespace UE::GeometryScriptTests::MeshRepairLocals
{

using namespace UE::Geometry;

// Lat-long sphere (radius 50, centered at the origin) with the polar cap deleted, leaving a single open boundary loop
static UDynamicMesh* MakeSphereWithPolarHole()
{
	UDynamicMesh* const Mesh = NewObject<UDynamicMesh>();
	FGeometryScriptPrimitiveOptions PrimitiveOptions;
	UGeometryScriptLibrary_MeshPrimitiveFunctions::AppendSphereLatLong(
		Mesh, PrimitiveOptions, FTransform::Identity, 50.0f, 16, 16,
		EGeometryScriptPrimitiveOriginMode::Center);

	Mesh->EditMesh([](FDynamicMesh3& EditMesh)
	{
		TArray<int32> TrianglesToDelete;
		for (const int32 TriangleID : EditMesh.TriangleIndicesItr())
		{
			if (EditMesh.GetTriCentroid(TriangleID).Z > 35.0)
			{
				TrianglesToDelete.Add(TriangleID);
			}
		}
		for (const int32 TriangleID : TrianglesToDelete)
		{
			EditMesh.RemoveTriangle(TriangleID);
		}
	});

	return Mesh;
}

static int32 FillAllHoles(UDynamicMesh* Mesh, const FGeometryScriptFillHolesOptions& FillOptions,
	int32& OutNumFilled, int32& OutNumFailed, UGeometryScriptDebug* Debug)
{
	UGeometryScriptLibrary_MeshRepairFunctions::FillAllMeshHoles(Mesh, FillOptions, OutNumFilled, OutNumFailed, Debug);
	return Mesh->GetMeshRef().VertexCount();
}

} // namespace UE::GeometryScriptTests::MeshRepairLocals


IMPLEMENT_SIMPLE_AUTOMATION_TEST(FGeometryScriptFillAllMeshHolesSmoothFillTest,
	"GeometryScript.MeshRepair.FillAllMeshHoles.SmoothFill",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FGeometryScriptFillAllMeshHolesSmoothFillTest::RunTest(const FString& Parameters)
{
	using namespace UE::GeometryScriptTests::MeshRepairLocals;

	UGeometryScriptDebug* const Debug = NewObject<UGeometryScriptDebug>();

	// Baseline: MinimalFill closes the hole without adding interior vertices.
	UDynamicMesh* const MinimalMesh = MakeSphereWithPolarHole();
	UTEST_FALSE("Sphere is open after deleting the polar cap", MinimalMesh->GetMeshRef().IsClosed());

	FGeometryScriptFillHolesOptions MinimalOptions;
	MinimalOptions.FillMethod = EGeometryScriptFillHolesMethod::MinimalFill;
	int32 NumFilled = 0;
	int32 NumFailed = 0;
	const int32 MinimalVertexCount = FillAllHoles(MinimalMesh, MinimalOptions, NumFilled, NumFailed, Debug);
	UTEST_EQUAL("MinimalFill filled one hole", NumFilled, 1);
	UTEST_EQUAL("MinimalFill had no failed fills", NumFailed, 0);
	UTEST_TRUE("MinimalFill produced a closed mesh", MinimalMesh->GetMeshRef().IsClosed());

	// SmoothFill: closes the hole AND remeshes the patch, adding interior vertices.
	UDynamicMesh* const SmoothMesh = MakeSphereWithPolarHole();
	FGeometryScriptFillHolesOptions SmoothOptions;
	SmoothOptions.FillMethod = EGeometryScriptFillHolesMethod::SmoothFill;
	SmoothOptions.SmoothFillOptions.bConstrainToHoleInterior = true;
	SmoothOptions.SmoothFillOptions.FillDensityScalar = 1.0;
	const int32 SmoothVertexCount = FillAllHoles(SmoothMesh, SmoothOptions, NumFilled, NumFailed, Debug);
	UTEST_EQUAL("SmoothFill filled one hole", NumFilled, 1);
	UTEST_EQUAL("SmoothFill had no failed fills", NumFailed, 0);
	UTEST_TRUE("SmoothFill produced a closed mesh", SmoothMesh->GetMeshRef().IsClosed());
	UTEST_GREATER("SmoothFill remeshed the patch (more vertices than MinimalFill)", SmoothVertexCount, MinimalVertexCount);

	// Density control: a denser fill produces more vertices than the default.
	UDynamicMesh* const DenseMesh = MakeSphereWithPolarHole();
	SmoothOptions.SmoothFillOptions.FillDensityScalar = 2.0;
	const int32 DenseVertexCount = FillAllHoles(DenseMesh, SmoothOptions, NumFilled, NumFailed, Debug);
	UTEST_EQUAL("Dense SmoothFill filled one hole", NumFilled, 1);
	UTEST_GREATER("FillDensityScalar=2 added more vertices than the default fill", DenseVertexCount, SmoothVertexCount);

	// Out-of-range smooth-fill options are clamped rather than failing.
	UDynamicMesh* const ClampMesh = MakeSphereWithPolarHole();
	FGeometryScriptFillHolesOptions ClampOptions;
	ClampOptions.FillMethod = EGeometryScriptFillHolesMethod::SmoothFill;
	ClampOptions.SmoothFillOptions.InteriorSmoothness = -5.0;
	ClampOptions.SmoothFillOptions.FillDensityScalar = 1000.0;
	ClampOptions.SmoothFillOptions.RemeshingExteriorRegionWidth = -3;
	FillAllHoles(ClampMesh, ClampOptions, NumFilled, NumFailed, Debug);
	UTEST_EQUAL("Clamped SmoothFill filled one hole", NumFilled, 1);
	UTEST_TRUE("Clamped SmoothFill produced a closed mesh", ClampMesh->GetMeshRef().IsClosed());

	UTEST_EQUAL("No errors were reported on the success paths", Debug->Messages.Num(), 0);

	return true;
}


IMPLEMENT_SIMPLE_AUTOMATION_TEST(FGeometryScriptFillAllMeshHolesInvalidInputTest,
	"GeometryScript.MeshRepair.FillAllMeshHoles.InvalidInput",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FGeometryScriptFillAllMeshHolesInvalidInputTest::RunTest(const FString& Parameters)
{
	UGeometryScriptDebug* const Debug = NewObject<UGeometryScriptDebug>();

	AddExpectedError(TEXT("FillAllMeshHoles: TargetMesh is Null"), EAutomationExpectedErrorFlags::Contains, 1);

	FGeometryScriptFillHolesOptions FillOptions;
	FillOptions.FillMethod = EGeometryScriptFillHolesMethod::SmoothFill;
	int32 NumFilled = -1;
	int32 NumFailed = -1;
	UDynamicMesh* const Result = UGeometryScriptLibrary_MeshRepairFunctions::FillAllMeshHoles(nullptr, FillOptions, NumFilled, NumFailed, Debug);

	UTEST_NULL("A null TargetMesh is returned unchanged", Result);
	UTEST_EQUAL("One error message was appended to Debug", Debug->Messages.Num(), 1);
	UTEST_TRUE("The error is an InvalidInputs error", Debug->Messages[0].ErrorType == EGeometryScriptErrorType::InvalidInputs);
	UTEST_TRUE("The message is an error (not a warning)", Debug->Messages[0].MessageType == EGeometryScriptDebugMessageType::ErrorMessage);

	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
