// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#if WITH_DEV_AUTOMATION_TESTS

#include "DynamicMesh/DynamicMesh3.h"
#include "DynamicMesh/DynamicMeshAttributeSet.h"
#include "Generators/BoxSphereGenerator.h"
#include "GeometryScript/GeometryScriptTypes.h"
#include "GeometryScript/MeshUVFunctions.h"
#include "Misc/AutomationTest.h"
#include "UDynamicMesh.h"

namespace UE::GeometryScriptTests::UVRecomputeTestLocals
{
using namespace UE::Geometry;

const EGeometryScriptUVFlattenMethod ConformalMethods[2] = {
	EGeometryScriptUVFlattenMethod::Conformal, EGeometryScriptUVFlattenMethod::SpectralConformal };

// One UV element per vertex at its XY position, so each connected part of the mesh is one UV island
void SetPerVertexUVs(FDynamicMesh3& Mesh)
{
	FDynamicMeshUVOverlay* const UVOverlay = Mesh.Attributes()->PrimaryUV();
	UVOverlay->ClearElements();
	TArray<int32> VertexElements;
	VertexElements.Init(IndexConstants::InvalidID, Mesh.MaxVertexID());
	for (const int32 VertexID : Mesh.VertexIndicesItr())
	{
		const FVector3d Position = Mesh.GetVertex(VertexID);
		VertexElements[VertexID] = UVOverlay->AppendElement(FVector2f(float(Position.X), float(Position.Y)));
	}
	for (const int32 TriangleID : Mesh.TriangleIndicesItr())
	{
		const FIndex3i Triangle = Mesh.GetTriangle(TriangleID);
		UVOverlay->SetTriangle(TriangleID, FIndex3i(VertexElements[Triangle.A], VertexElements[Triangle.B], VertexElements[Triangle.C]));
	}
}

// Closed sphere with one UV island per cube face and one polygroup
UDynamicMesh* MakeSingleGroupSphere()
{
	UDynamicMesh* const Mesh = NewObject<UDynamicMesh>();
	Mesh->EditMesh([](FDynamicMesh3& EditMesh)
	{
		FBoxSphereGenerator Generator;
		Generator.Radius = 50.0f;
		Generator.Box = FOrientedBox3d(FVector3d::Zero(), FVector3d(50.0));
		Generator.EdgeVertices = FIndex3i(6, 6, 6);
		EditMesh.Copy(&Generator.Generate());
		for (const int32 TriangleID : EditMesh.TriangleIndicesItr())
		{
			EditMesh.SetTriangleGroup(TriangleID, 0);
		}
	});
	return Mesh;
}

// UVs of each triangle corner; unset triangles get no entry
TMap<int32, TStaticArray<FVector2f, 3>> GetCornerUVs(const FDynamicMesh3& Mesh)
{
	const FDynamicMeshUVOverlay* const UVOverlay = Mesh.Attributes()->PrimaryUV();
	TMap<int32, TStaticArray<FVector2f, 3>> CornerUVs;
	for (const int32 TriangleID : Mesh.TriangleIndicesItr())
	{
		if (UVOverlay->IsSetTriangle(TriangleID))
		{
			TStaticArray<FVector2f, 3>& UVs = CornerUVs.Add(TriangleID);
			UVOverlay->GetTriElements(TriangleID, UVs[0], UVs[1], UVs[2]);
		}
	}
	return CornerUVs;
}

bool HasSameCornerUVs(const TMap<int32, TStaticArray<FVector2f, 3>>& Before, const TMap<int32, TStaticArray<FVector2f, 3>>& After, const TArray<int32>& Triangles)
{
	for (const int32 TriangleID : Triangles)
	{
		const TStaticArray<FVector2f, 3>* const BeforeUVs = Before.Find(TriangleID);
		const TStaticArray<FVector2f, 3>* const AfterUVs = After.Find(TriangleID);
		if ((BeforeUVs == nullptr) != (AfterUVs == nullptr))
		{
			return false;
		}
		if (BeforeUVs != nullptr && *BeforeUVs != *AfterUVs)
		{
			return false;
		}
	}
	return true;
}

// UV element of each triangle corner; unset triangles get no entry
TMap<int32, FIndex3i> GetCornerElements(const FDynamicMesh3& Mesh)
{
	const FDynamicMeshUVOverlay* const UVOverlay = Mesh.Attributes()->PrimaryUV();
	TMap<int32, FIndex3i> CornerElements;
	for (const int32 TriangleID : Mesh.TriangleIndicesItr())
	{
		if (UVOverlay->IsSetTriangle(TriangleID))
		{
			CornerElements.Add(TriangleID, UVOverlay->GetTriangle(TriangleID));
		}
	}
	return CornerElements;
}

// True if corners that shared a UV element before share one after, and no others do: element IDs may change,
// but the seams stay the same
bool HasSameElementSharing(const TMap<int32, FIndex3i>& Before, const TMap<int32, FIndex3i>& After)
{
	if (Before.Num() != After.Num())
	{
		return false;
	}
	TMap<int32, int32> BeforeToAfter;
	TMap<int32, int32> AfterToBefore;
	for (const TPair<int32, FIndex3i>& BeforeTriangle : Before)
	{
		const FIndex3i* const AfterElements = After.Find(BeforeTriangle.Key);
		if (AfterElements == nullptr)
		{
			return false;
		}
		for (int32 CornerIndex = 0; CornerIndex < 3; ++CornerIndex)
		{
			const int32 BeforeElement = BeforeTriangle.Value[CornerIndex];
			const int32 AfterElement = (*AfterElements)[CornerIndex];
			if (BeforeToAfter.FindOrAdd(BeforeElement, AfterElement) != AfterElement
				|| AfterToBefore.FindOrAdd(AfterElement, BeforeElement) != BeforeElement)
			{
				return false;
			}
		}
	}
	return true;
}

TArray<int32> AllTriangles(const FDynamicMesh3& Mesh)
{
	TArray<int32> Triangles;
	for (const int32 TriangleID : Mesh.TriangleIndicesItr())
	{
		Triangles.Add(TriangleID);
	}
	return Triangles;
}

} // namespace UE::GeometryScriptTests::UVRecomputeTestLocals


IMPLEMENT_SIMPLE_AUTOMATION_TEST(FGeometryScriptRecomputeUVsClosedIslandTest,
	"GeometryScript.UVs.RecomputeMeshUVs.ClosedIslandKeepsItsUVsAndWarns",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FGeometryScriptRecomputeUVsClosedIslandTest::RunTest(const FString& Parameters)
{
	using namespace UE::GeometryScriptTests::UVRecomputeTestLocals;
	using namespace UE::Geometry;

	AddExpectedMessagePlain(TEXT("RecomputeMeshUVs: 1 of 1 islands could not be flattened"), ELogVerbosity::Warning,
		EAutomationExpectedMessageFlags::Contains, 4);

	for (const EGeometryScriptUVIslandSource IslandSource : { EGeometryScriptUVIslandSource::UVIslands, EGeometryScriptUVIslandSource::PolyGroups })
	{
		for (const EGeometryScriptUVFlattenMethod Method : ConformalMethods)
		{
			const FString Case = FString::Printf(TEXT("island source %d, method %d"), int32(IslandSource), int32(Method));

			UDynamicMesh* const Mesh = MakeSingleGroupSphere();
			if (IslandSource == EGeometryScriptUVIslandSource::UVIslands)
			{
				Mesh->EditMesh([](FDynamicMesh3& EditMesh) { SetPerVertexUVs(EditMesh); });
			}
			const TMap<int32, TStaticArray<FVector2f, 3>> UVsBefore = GetCornerUVs(Mesh->GetMeshRef());
			const TMap<int32, FIndex3i> ElementsBefore = GetCornerElements(Mesh->GetMeshRef());

			UGeometryScriptDebug* const Debug = NewObject<UGeometryScriptDebug>();
			FGeometryScriptRecomputeUVsOptions Options;
			Options.Method = Method;
			Options.IslandSource = IslandSource;
			UGeometryScriptLibrary_MeshUVFunctions::RecomputeMeshUVs(Mesh, 0, Options, FGeometryScriptMeshSelection(), Debug);

			UTEST_EQUAL(*FString::Printf(TEXT("One message (%s)"), *Case), Debug->Messages.Num(), 1);
			UTEST_EQUAL(*FString::Printf(TEXT("Message is a warning (%s)"), *Case),
				Debug->Messages[0].MessageType, EGeometryScriptDebugMessageType::WarningMessage);
			UTEST_EQUAL(*FString::Printf(TEXT("Warning is OperationFailed (%s)"), *Case),
				Debug->Messages[0].ErrorType, EGeometryScriptErrorType::OperationFailed);

			const FDynamicMesh3& ResultMesh = Mesh->GetMeshRef();
			UTEST_TRUE(*FString::Printf(TEXT("Island keeps its UVs (%s)"), *Case),
				HasSameCornerUVs(UVsBefore, GetCornerUVs(ResultMesh), AllTriangles(ResultMesh)));
			UTEST_TRUE(*FString::Printf(TEXT("Island keeps its UV seams (%s)"), *Case),
				HasSameElementSharing(ElementsBefore, GetCornerElements(ResultMesh)));
		}
	}
	return true;
}


#endif // WITH_DEV_AUTOMATION_TESTS
