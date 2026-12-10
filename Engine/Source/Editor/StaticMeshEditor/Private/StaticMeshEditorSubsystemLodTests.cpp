// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#if WITH_DEV_AUTOMATION_TESTS

#include "Engine/StaticMesh.h"
#include "MaterialDomain.h"
#include "Materials/Material.h"
#include "MeshDescription.h"
#include "Misc/AutomationTest.h"
#include "StaticMeshAttributes.h"
#include "StaticMeshEditorSubsystem.h"
#include "Editor.h"

// Tests for UE-404223: SetLodFromStaticMesh must handle a destination LOD created by
// reduction (which has no mesh description) and a source section info naming a material
// slot the mesh no longer has, instead of dereferencing null / asserting out of bounds.

namespace UE::StaticMeshEditorTests::SetLodFromStaticMeshTestLocals
{

// Transient static mesh with a single-triangle LOD 0 mesh description, one material slot,
// and a section info for LOD 0 section 0 naming the given material slot
UStaticMesh* MakeTriangleMesh(int32 SectionMaterialIndex)
{
	UStaticMesh* const Mesh = NewObject<UStaticMesh>(GetTransientPackage(), NAME_None, RF_Transient);
	Mesh->AddSourceModel();

	FMeshDescription* const MeshDescription = Mesh->CreateMeshDescription(0);
	FStaticMeshAttributes Attributes(*MeshDescription);
	Attributes.Register();

	const FVertexID Vertex0 = MeshDescription->CreateVertex();
	const FVertexID Vertex1 = MeshDescription->CreateVertex();
	const FVertexID Vertex2 = MeshDescription->CreateVertex();
	TVertexAttributesRef<FVector3f> Positions = Attributes.GetVertexPositions();
	Positions[Vertex0] = FVector3f(0, 0, 0);
	Positions[Vertex1] = FVector3f(100, 0, 0);
	Positions[Vertex2] = FVector3f(0, 100, 0);

	const FPolygonGroupID PolygonGroup = MeshDescription->CreatePolygonGroup();
	const TArray<FVertexInstanceID> Instances = {
		MeshDescription->CreateVertexInstance(Vertex0),
		MeshDescription->CreateVertexInstance(Vertex1),
		MeshDescription->CreateVertexInstance(Vertex2) };
	MeshDescription->CreatePolygon(PolygonGroup, Instances);

	Mesh->CommitMeshDescription(0);

	Mesh->GetStaticMaterials().Add(FStaticMaterial(UMaterial::GetDefaultMaterial(MD_Surface)));
	Mesh->GetSectionInfoMap().Set(0, 0, FMeshSectionInfo(SectionMaterialIndex));

	return Mesh;
}

} // namespace UE::StaticMeshEditorTests::SetLodFromStaticMeshTestLocals


IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSetLodFromStaticMeshReductionLodTest,
	"StaticMeshEditor.Subsystem.SetLodFromStaticMesh.ReductionDestinationLod",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSetLodFromStaticMeshReductionLodTest::RunTest(const FString& Parameters)
{
	using namespace UE::StaticMeshEditorTests::SetLodFromStaticMeshTestLocals;

	UStaticMesh* const SourceMesh = MakeTriangleMesh(0);
	UStaticMesh* const DestinationMesh = MakeTriangleMesh(0);

	// A reduction-only LOD: a source model with reduction settings and no mesh description,
	// as set_lods / an LOD count / an LOD group produce
	DestinationMesh->AddSourceModel();
	DestinationMesh->GetSourceModel(1).ReductionSettings.PercentTriangles = 0.5f;

	UStaticMeshEditorSubsystem* const Subsystem = GEditor->GetEditorSubsystem<UStaticMeshEditorSubsystem>();
	const int32 Result = Subsystem->SetLodFromStaticMesh(DestinationMesh, 1, SourceMesh, 0, true);

	UTEST_EQUAL("The source LOD was copied into the reduction-made destination LOD", Result, 1);
	UTEST_TRUE("The destination LOD has a mesh description", DestinationMesh->IsMeshDescriptionValid(1));
	UTEST_EQUAL("The destination LOD carries the source geometry", DestinationMesh->GetMeshDescription(1)->Triangles().Num(), 1);

	return true;
}


IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSetLodFromStaticMeshStaleMaterialSlotTest,
	"StaticMeshEditor.Subsystem.SetLodFromStaticMesh.StaleMaterialSlot",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSetLodFromStaticMeshStaleMaterialSlotTest::RunTest(const FString& Parameters)
{
	using namespace UE::StaticMeshEditorTests::SetLodFromStaticMeshTestLocals;

	// The source's section info names material slot 7, which the mesh does not have
	UStaticMesh* const SourceMesh = MakeTriangleMesh(7);
	UStaticMesh* const DestinationMesh = MakeTriangleMesh(0);

	// A leftover mapping from an earlier call: the skipped section must not keep it
	DestinationMesh->GetSectionInfoMap().Set(1, 0, FMeshSectionInfo(0));

	AddExpectedMessage(TEXT("uses material slot 7, which the mesh does not have"), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, 1);

	UStaticMeshEditorSubsystem* const Subsystem = GEditor->GetEditorSubsystem<UStaticMeshEditorSubsystem>();
	const int32 Result = Subsystem->SetLodFromStaticMesh(DestinationMesh, 1, SourceMesh, 0, true);

	UTEST_EQUAL("The copy succeeds with the stale section skipped", Result, 1);
	UTEST_TRUE("The destination LOD has a mesh description", DestinationMesh->IsMeshDescriptionValid(1));
	UTEST_FALSE("The skipped section's old destination mapping was dropped", DestinationMesh->GetSectionInfoMap().IsValidSection(1, 0));

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSetLodFromStaticMeshStaleMaterialSlotLodZeroTest,
	"StaticMeshEditor.Subsystem.SetLodFromStaticMesh.StaleMaterialSlotLodZero",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSetLodFromStaticMeshStaleMaterialSlotLodZeroTest::RunTest(const FString& Parameters)
{
	using namespace UE::StaticMeshEditorTests::SetLodFromStaticMeshTestLocals;

	// The source's section info names material slot 7, which the mesh does not have
	UStaticMesh* const SourceMesh = MakeTriangleMesh(7);
	UStaticMesh* const DestinationMesh = MakeTriangleMesh(0);

	// The destination's own LOD 0 mapping to a non-default slot: the skipped section must
	// keep it, as it is the fallback every other LOD resolves to
	DestinationMesh->GetStaticMaterials().Add(FStaticMaterial(UMaterial::GetDefaultMaterial(MD_Surface)));
	DestinationMesh->GetSectionInfoMap().Set(0, 0, FMeshSectionInfo(1));

	AddExpectedMessage(TEXT("uses material slot 7, which the mesh does not have"), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, 1);

	UStaticMeshEditorSubsystem* const Subsystem = GEditor->GetEditorSubsystem<UStaticMeshEditorSubsystem>();
	const int32 Result = Subsystem->SetLodFromStaticMesh(DestinationMesh, 0, SourceMesh, 0, true);

	UTEST_EQUAL("The copy succeeds with the stale section skipped", Result, 0);
	UTEST_EQUAL("The destination's LOD 0 section mapping survives", DestinationMesh->GetSectionInfoMap().Get(0, 0).MaterialIndex, 1);

	return true;
}


IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSetLodFromStaticMeshSameMeshSameLodTest,
	"StaticMeshEditor.Subsystem.SetLodFromStaticMesh.SameMeshSameLod",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSetLodFromStaticMeshSameMeshSameLodTest::RunTest(const FString& Parameters)
{
	using namespace UE::StaticMeshEditorTests::SetLodFromStaticMeshTestLocals;

	// Copying a LOD onto itself: the source description aliases the destination's, so
	// resetting the destination before the copy would erase the LOD's geometry
	UStaticMesh* const Mesh = MakeTriangleMesh(0);

	UStaticMeshEditorSubsystem* const Subsystem = GEditor->GetEditorSubsystem<UStaticMeshEditorSubsystem>();
	const int32 Result = Subsystem->SetLodFromStaticMesh(Mesh, 0, Mesh, 0, true);

	UTEST_EQUAL("The self-copy succeeds", Result, 0);
	UTEST_TRUE("The LOD still has a mesh description", Mesh->IsMeshDescriptionValid(0));
	UTEST_EQUAL("The LOD keeps its geometry", Mesh->GetMeshDescription(0)->Triangles().Num(), 1);

	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
