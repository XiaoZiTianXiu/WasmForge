// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#if WITH_DEV_AUTOMATION_TESTS

#include "DynamicMesh/DynamicMesh3.h"
#include "DynamicMesh/DynamicMeshAttributeSet.h"
#include "GeometryScript/GeometryScriptTypes.h"
#include "GeometryScript/MeshPrimitiveFunctions.h"
#include "GeometryScript/MeshUVFunctions.h"
#include "Misc/AutomationTest.h"
#include "UDynamicMesh.h"

namespace UE::GeometryScriptTests::XAtlasUVLocals
{

using namespace UE::Geometry;

// A table: a top and four legs
static UDynamicMesh* MakeTableMesh()
{
	UDynamicMesh* const Mesh = NewObject<UDynamicMesh>();
	const FGeometryScriptPrimitiveOptions PrimitiveOptions;
	UGeometryScriptLibrary_MeshPrimitiveFunctions::AppendBox(Mesh, PrimitiveOptions,
		FTransform(FVector(0, 0, 70)), 120, 80, 5);
	for (const FVector& LegPosition : { FVector(-55, -35, 0), FVector(55, -35, 0), FVector(-55, 35, 0), FVector(55, 35, 0) })
	{
		UGeometryScriptLibrary_MeshPrimitiveFunctions::AppendBox(Mesh, PrimitiveOptions,
			FTransform(LegPosition), 5, 5, 70);
	}
	return Mesh;
}

struct FWindingCounts
{
	int32 NumPositive = 0;
	int32 NumNegative = 0;
};

// Counts triangles by the sign of their UV area, with corners taken in mesh triangle order
static FWindingCounts CountUVWinding(const FDynamicMesh3& Mesh)
{
	const FDynamicMeshUVOverlay* const UVOverlay = Mesh.Attributes()->PrimaryUV();
	FWindingCounts Counts;
	for (const int32 TriangleID : Mesh.TriangleIndicesItr())
	{
		if (UVOverlay->IsSetTriangle(TriangleID))
		{
			FVector2f UV0, UV1, UV2;
			UVOverlay->GetTriElements(TriangleID, UV0, UV1, UV2);
			const double SignedArea = 0.5 * double((UV1 - UV0) ^ (UV2 - UV0));
			if (SignedArea > UE_DOUBLE_SMALL_NUMBER)
			{
				++Counts.NumPositive;
			}
			else if (SignedArea < -UE_DOUBLE_SMALL_NUMBER)
			{
				++Counts.NumNegative;
			}
		}
	}
	return Counts;
}

} // namespace UE::GeometryScriptTests::XAtlasUVLocals


IMPLEMENT_SIMPLE_AUTOMATION_TEST(FGeometryScriptXAtlasFixWindingTest,
	"GeometryScript.UVs.AutoGenerateXAtlasMeshUVs.FixWinding",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FGeometryScriptXAtlasFixWindingTest::RunTest(const FString& Parameters)
{
	using namespace UE::GeometryScriptTests::XAtlasUVLocals;

	for (const bool bFixWinding : { false, true })
	{
		UDynamicMesh* const Mesh = MakeTableMesh();
		UGeometryScriptDebug* const Debug = NewObject<UGeometryScriptDebug>();
		FGeometryScriptXAtlasOptions Options;
		Options.bFixWinding = bFixWinding;
		UGeometryScriptLibrary_MeshUVFunctions::AutoGenerateXAtlasMeshUVs(Mesh, 0, Options, Debug);
		UTEST_EQUAL(FString::Printf(TEXT("No messages (fix winding %d)"), bFixWinding), Debug->Messages.Num(), 0);

		const FWindingCounts Counts = CountUVWinding(Mesh->GetMeshRef());
		const FString Summary = FString::Printf(TEXT("%d positive, %d negative"), Counts.NumPositive, Counts.NumNegative);
		UTEST_TRUE(*FString::Printf(TEXT("Every triangle got UVs with area (fix winding %d)"), bFixWinding),
			Counts.NumPositive + Counts.NumNegative == Mesh->GetMeshRef().TriangleCount());
		if (bFixWinding)
		{
			UTEST_TRUE(*FString::Printf(TEXT("All islands have the same handedness (%s)"), *Summary),
				Counts.NumPositive == 0 || Counts.NumNegative == 0);
		}
		else
		{
			// Without the option this input gets mirrored islands, so the check above is meaningful
			UTEST_TRUE(*FString::Printf(TEXT("Some islands are mirrored without the option (%s)"), *Summary),
				Counts.NumPositive > 0 && Counts.NumNegative > 0);
		}
	}

	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
