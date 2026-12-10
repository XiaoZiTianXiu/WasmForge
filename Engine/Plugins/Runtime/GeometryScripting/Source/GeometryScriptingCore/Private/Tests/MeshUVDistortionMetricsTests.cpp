// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#if WITH_DEV_AUTOMATION_TESTS

#include "DynamicMesh/DynamicMesh3.h"
#include "GeometryScript/GeometryScriptTypes.h"
#include "GeometryScript/MeshPrimitiveFunctions.h"
#include "GeometryScript/MeshSelectionFunctions.h"
#include "GeometryScript/MeshUVFunctions.h"
#include "Misc/AutomationTest.h"
#include "Parameterization/UVMetrics.h"
#include "UDynamicMesh.h"

namespace UE::GeometryScriptTests::UVDistortionMetricsLocals
{

using namespace UE::Geometry;

// Unit box with planar-projected UVs in channel 0
static UDynamicMesh* MakeBoxMeshWithPlanarUVs()
{
	UDynamicMesh* const Mesh = NewObject<UDynamicMesh>();
	UGeometryScriptLibrary_MeshPrimitiveFunctions::AppendBox(
		Mesh, FGeometryScriptPrimitiveOptions(), FTransform::Identity, 100.0f, 100.0f, 100.0f, 1, 1, 1,
		EGeometryScriptPrimitiveOriginMode::Center);
	UGeometryScriptLibrary_MeshUVFunctions::SetNumUVSets(Mesh, 1);
	UGeometryScriptLibrary_MeshUVFunctions::SetMeshUVsFromPlanarProjection(
		Mesh, 0, FTransform(FQuat::Identity, FVector::ZeroVector, FVector(100.0)), FGeometryScriptMeshSelection());
	return Mesh;
}

static FGeometryScriptScalarList ComputeMetrics(UDynamicMesh* Mesh, EGeometryScriptUVDistortionMetric Metric,
	bool& bIsValidUVSet, bool& bFoundUnsetUVs, int32 MapSize = 1024,
	FGeometryScriptMeshSelection Selection = FGeometryScriptMeshSelection(), UGeometryScriptDebug* Debug = nullptr)
{
	FGeometryScriptScalarList Metrics;
	UGeometryScriptLibrary_MeshUVFunctions::GetMeshUVDistortionMetrics(
		Mesh, 0, Selection, Metrics, bIsValidUVSet, bFoundUnsetUVs, Metric, MapSize, Debug);
	return Metrics;
}

} // namespace UE::GeometryScriptTests::UVDistortionMetricsLocals


IMPLEMENT_SIMPLE_AUTOMATION_TEST(FGeometryScriptUVDistortionMetricsTest,
	"GeometryScript.UVs.GetMeshUVDistortionMetrics.Metrics",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FGeometryScriptUVDistortionMetricsTest::RunTest(const FString& Parameters)
{
	using namespace UE::Geometry;
	using namespace UE::GeometryScriptTests::UVDistortionMetricsLocals;

	UDynamicMesh* const Mesh = MakeBoxMeshWithPlanarUVs();
	const FDynamicMesh3& ReadMesh = Mesh->GetMeshRef();
	bool bIsValidUVSet = false;
	bool bFoundUnsetUVs = false;

	// Each metric matches the FUVMetrics implementation it wraps, for every triangle
	{
		const FGeometryScriptScalarList L2 = ComputeMetrics(Mesh, EGeometryScriptUVDistortionMetric::SanderL2Stretch, bIsValidUVSet, bFoundUnsetUVs);
		UTEST_TRUE("L2: UV set is valid", bIsValidUVSet);
		UTEST_FALSE("L2: no unset UVs", bFoundUnsetUVs);
		UTEST_EQUAL("L2: one entry per MaxTriangleID", L2.List->Num(), ReadMesh.MaxTriangleID());

		const FGeometryScriptScalarList LInf = ComputeMetrics(Mesh, EGeometryScriptUVDistortionMetric::SanderLInfStretch, bIsValidUVSet, bFoundUnsetUVs);
		const FGeometryScriptScalarList Eccentricity = ComputeMetrics(Mesh, EGeometryScriptUVDistortionMetric::EllipticalEccentricity, bIsValidUVSet, bFoundUnsetUVs);
		const FGeometryScriptScalarList Density = ComputeMetrics(Mesh, EGeometryScriptUVDistortionMetric::TexelDensity, bIsValidUVSet, bFoundUnsetUVs);

		// Compare against the FUVMetrics implementations each metric wraps. Triangles whose UVs collapse
		// under the planar projection (the box faces parallel to the projection direction) produce
		// non-finite values; NaN does not compare equal to itself, so compare finiteness first and the
		// values only when finite.
		auto TestMatchesReference = [this](const TCHAR* MetricName, const double Actual, const double Reference, const int32 TriangleID) -> bool
		{
			UTEST_EQUAL(FString::Printf(TEXT("%s finiteness matches reference for triangle %d"), MetricName, TriangleID),
				FMath::IsFinite(Actual), FMath::IsFinite(Reference));
			if (FMath::IsFinite(Actual))
			{
				UTEST_EQUAL(FString::Printf(TEXT("%s matches reference for triangle %d"), MetricName, TriangleID), Actual, Reference);
			}
			return true;
		};

		int32 NumFiniteTriangles = 0;
		for (const int32 TriangleID : ReadMesh.TriangleIndicesItr())
		{
			if (!TestMatchesReference(TEXT("L2"), (*L2.List)[TriangleID], FUVMetrics::Sander(ReadMesh, 0, TriangleID, /*bUseL2*/ true), TriangleID)
				|| !TestMatchesReference(TEXT("LInf"), (*LInf.List)[TriangleID], FUVMetrics::Sander(ReadMesh, 0, TriangleID, /*bUseL2*/ false), TriangleID)
				|| !TestMatchesReference(TEXT("Eccentricity"), (*Eccentricity.List)[TriangleID], FUVMetrics::ReedBeta(ReadMesh, 0, TriangleID), TriangleID)
				|| !TestMatchesReference(TEXT("Density"), (*Density.List)[TriangleID], FUVMetrics::TexelDensity(ReadMesh, 0, TriangleID, 1024), TriangleID))
			{
				return false;
			}

			// basic sanity relations between the metrics for non-degenerate triangles
			if (FMath::IsFinite((*L2.List)[TriangleID]))
			{
				++NumFiniteTriangles;
				UTEST_TRUE(FString::Printf(TEXT("Normalized L2 >= 1 for triangle %d"), TriangleID),
					(*L2.List)[TriangleID] >= 1.0 - UE_DOUBLE_KINDA_SMALL_NUMBER);
				UTEST_TRUE(FString::Printf(TEXT("LInf >= L2 for triangle %d"), TriangleID),
					(*LInf.List)[TriangleID] >= (*L2.List)[TriangleID] - UE_DOUBLE_KINDA_SMALL_NUMBER);
				UTEST_TRUE(FString::Printf(TEXT("Eccentricity in [0,1] for triangle %d"), TriangleID),
					(*Eccentricity.List)[TriangleID] >= 0.0 && (*Eccentricity.List)[TriangleID] <= 1.0);
			}
		}
		// only the two box faces facing the projection plane (4 of 12 triangles) get non-degenerate UVs
		// from the planar projection; the edge-on side faces produce zero-area UVs
		UTEST_TRUE("The faces facing the projection plane have finite metrics", NumFiniteTriangles >= 4);

		// TexelDensity scales linearly with MapSize
		const FGeometryScriptScalarList DensityDoubled = ComputeMetrics(Mesh, EGeometryScriptUVDistortionMetric::TexelDensity, bIsValidUVSet, bFoundUnsetUVs, /*MapSize*/ 2048);
		for (const int32 TriangleID : ReadMesh.TriangleIndicesItr())
		{
			if (FMath::IsFinite((*Density.List)[TriangleID]))
			{
				UTEST_EQUAL_TOLERANCE(FString::Printf(TEXT("Density scales linearly with MapSize for triangle %d"), TriangleID),
					(*DensityDoubled.List)[TriangleID], 2.0 * (*Density.List)[TriangleID], UE_DOUBLE_KINDA_SMALL_NUMBER);
			}
		}
	}

	// Pick a triangle with a finite metric for the selection and degenerate-UV tests below
	int32 FiniteTriangleID = INDEX_NONE;
	{
		const FGeometryScriptScalarList L2 = ComputeMetrics(Mesh, EGeometryScriptUVDistortionMetric::SanderL2Stretch, bIsValidUVSet, bFoundUnsetUVs);
		for (const int32 TriangleID : ReadMesh.TriangleIndicesItr())
		{
			if (FMath::IsFinite((*L2.List)[TriangleID]))
			{
				FiniteTriangleID = TriangleID;
				break;
			}
		}
		UTEST_TRUE("Found a triangle with a finite metric", FiniteTriangleID != INDEX_NONE);
	}

	// Triangles outside a Selection are assigned -1
	{
		FGeometryScriptMeshSelection Selection;
		UGeometryScriptLibrary_MeshSelectionFunctions::ConvertIndexArrayToMeshSelection(
			Mesh, { FiniteTriangleID }, EGeometryScriptMeshSelectionType::Triangles, Selection);
		const FGeometryScriptScalarList Metrics = ComputeMetrics(Mesh, EGeometryScriptUVDistortionMetric::SanderL2Stretch,
			bIsValidUVSet, bFoundUnsetUVs, 1024, Selection);
		UTEST_TRUE("Selection: UV set is valid", bIsValidUVSet);
		UTEST_TRUE("Selection: selected triangle has a valid metric",
			FMath::IsFinite((*Metrics.List)[FiniteTriangleID]) && (*Metrics.List)[FiniteTriangleID] >= 0.0);
		for (int32 TriangleID = 0; TriangleID < Metrics.List->Num(); ++TriangleID)
		{
			if (TriangleID != FiniteTriangleID)
			{
				UTEST_EQUAL(FString::Printf(TEXT("Unselected triangle %d is -1"), TriangleID), (*Metrics.List)[TriangleID], -1.0);
			}
		}
	}

	// Degenerate (zero-area) UVs flip a previously-finite triangle to a non-finite stretch value
	{
		FGeometryScriptUVTriangle DegenerateUVs;
		DegenerateUVs.UV0 = DegenerateUVs.UV1 = DegenerateUVs.UV2 = FVector2D(0.25, 0.25);
		bool bIsValidTriangle = false;
		UGeometryScriptLibrary_MeshUVFunctions::SetMeshTriangleUVs(Mesh, 0, FiniteTriangleID, DegenerateUVs, bIsValidTriangle);
		UTEST_TRUE("Degenerate: setting UVs succeeded", bIsValidTriangle);

		const FGeometryScriptScalarList Metrics = ComputeMetrics(Mesh, EGeometryScriptUVDistortionMetric::SanderL2Stretch, bIsValidUVSet, bFoundUnsetUVs);
		UTEST_FALSE("Degenerate: zero-area UV triangle yields a non-finite stretch", FMath::IsFinite((*Metrics.List)[FiniteTriangleID]));
	}

	return true;
}


IMPLEMENT_SIMPLE_AUTOMATION_TEST(FGeometryScriptUVDistortionMetricsInvalidInputsTest,
	"GeometryScript.UVs.GetMeshUVDistortionMetrics.InvalidInputs",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FGeometryScriptUVDistortionMetricsInvalidInputsTest::RunTest(const FString& Parameters)
{
	using namespace UE::GeometryScriptTests::UVDistortionMetricsLocals;

	bool bIsValidUVSet = false;
	bool bFoundUnsetUVs = false;

	// AppendError logs in addition to recording on the Debug object
	AddExpectedError(TEXT("GetMeshUVDistortionMetrics: TargetMesh is Null"), EAutomationExpectedErrorFlags::Contains, 1);
	AddExpectedError(TEXT("GetMeshUVDistortionMetrics: UV Set does not Exist"), EAutomationExpectedErrorFlags::Contains, 1);
	AddExpectedError(TEXT("GetMeshUVDistortionMetrics: MapSize must be positive"), EAutomationExpectedErrorFlags::Contains, 1);

	// Null TargetMesh reports an error and returns safely
	{
		UGeometryScriptDebug* const Debug = NewObject<UGeometryScriptDebug>();
		FGeometryScriptScalarList Metrics;
		UGeometryScriptLibrary_MeshUVFunctions::GetMeshUVDistortionMetrics(
			nullptr, 0, FGeometryScriptMeshSelection(), Metrics, bIsValidUVSet, bFoundUnsetUVs,
			EGeometryScriptUVDistortionMetric::SanderL2Stretch, 1024, Debug);
		UTEST_FALSE("Null mesh: UV set reported invalid", bIsValidUVSet);
		UTEST_EQUAL("Null mesh: metrics list is empty", Metrics.List->Num(), 0);
		UTEST_TRUE("Null mesh: an error was reported", Debug->Messages.Num() > 0);
	}

	// A UV channel that does not exist reports an error and an empty list
	{
		UDynamicMesh* const Mesh = MakeBoxMeshWithPlanarUVs();
		UGeometryScriptDebug* const Debug = NewObject<UGeometryScriptDebug>();
		FGeometryScriptScalarList Metrics;
		UGeometryScriptLibrary_MeshUVFunctions::GetMeshUVDistortionMetrics(
			Mesh, 7, FGeometryScriptMeshSelection(), Metrics, bIsValidUVSet, bFoundUnsetUVs,
			EGeometryScriptUVDistortionMetric::SanderL2Stretch, 1024, Debug);
		UTEST_FALSE("Invalid channel: UV set reported invalid", bIsValidUVSet);
		UTEST_EQUAL("Invalid channel: metrics list is empty", Metrics.List->Num(), 0);
		UTEST_TRUE("Invalid channel: an error was reported", Debug->Messages.Num() > 0);
	}

	// A non-positive MapSize is an error for the TexelDensity metric
	{
		UDynamicMesh* const Mesh = MakeBoxMeshWithPlanarUVs();
		UGeometryScriptDebug* const Debug = NewObject<UGeometryScriptDebug>();
		FGeometryScriptScalarList Metrics;
		UGeometryScriptLibrary_MeshUVFunctions::GetMeshUVDistortionMetrics(
			Mesh, 0, FGeometryScriptMeshSelection(), Metrics, bIsValidUVSet, bFoundUnsetUVs,
			EGeometryScriptUVDistortionMetric::TexelDensity, 0, Debug);
		UTEST_FALSE("Zero MapSize: UV set reported invalid", bIsValidUVSet);
		UTEST_EQUAL("Zero MapSize: metrics list is empty", Metrics.List->Num(), 0);
		UTEST_TRUE("Zero MapSize: an error was reported", Debug->Messages.Num() > 0);
	}

	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
