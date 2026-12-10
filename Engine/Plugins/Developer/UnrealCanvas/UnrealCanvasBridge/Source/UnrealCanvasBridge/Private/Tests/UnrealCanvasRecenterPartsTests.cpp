// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Misc/AutomationTest.h"

#if WITH_AUTOMATION_TESTS

#include "Cache/UnrealCanvasAssetConversionCache.h"
#include "Engine/StaticMesh.h"
#include "GeometryScript/MeshAssetFunctions.h"
#include "GeometryScript/MeshPrimitiveFunctions.h"
#include "MeshDescription.h"
#include "StaticMeshAttributes.h"
#include "UDynamicMesh.h"
#include "UObject/Package.h"

namespace UE::UnrealCanvasBridge::RecenterPartsTests
{
	/** A transient static mesh holding one box of side Size around Center. */
	static UStaticMesh* MakeBox(const FVector& Center, float Size)
	{
		UDynamicMesh* Dynamic = NewObject<UDynamicMesh>();
		UGeometryScriptLibrary_MeshPrimitiveFunctions::AppendBox(Dynamic, FGeometryScriptPrimitiveOptions(), FTransform(Center),
			Size, Size, Size, 0, 0, 0, EGeometryScriptPrimitiveOriginMode::Center);
		UStaticMesh* Mesh = NewObject<UStaticMesh>(GetTransientPackage(), NAME_None, RF_Transient);
		Mesh->SetNumSourceModels(1);
		FGeometryScriptCopyMeshToAssetOptions Options;
		Options.bEmitTransaction = false;
		EGeometryScriptOutcomePins Outcome;
		UGeometryScriptLibrary_StaticMeshFunctions::CopyMeshToStaticMesh(Dynamic, Mesh, Options, FGeometryScriptMeshWriteLOD(), Outcome, /*bUseSectionMaterials*/ false);
		return Mesh;
	}

	static FBox SourceBounds(UStaticMesh* Mesh)
	{
		FBox Bounds(ForceInit);
		if (const FMeshDescription* Description = Mesh->GetMeshDescription(0))
		{
			FStaticMeshConstAttributes Attributes(*Description);
			TVertexAttributesConstRef<FVector3f> Positions = Attributes.GetVertexPositions();
			for (const FVertexID Vertex : Description->Vertices().GetElementIDs())
			{
				Bounds += FVector(Positions[Vertex]);
			}
		}
		return Bounds;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUnrealCanvasRecenterStaticMeshParts,
	"UnrealCanvas.AssetCache.RecenterStaticMeshParts",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FUnrealCanvasRecenterStaticMeshParts::RunTest(const FString& Parameters)
{
	using namespace UE::UnrealCanvasBridge::RecenterPartsTests;

	// Two parts of one import: a box floating above the origin and one standing on the floor beside it.
	UStaticMesh* Floating = MakeBox(FVector(0.0, 0.0, 100.0), 100.0f);
	UStaticMesh* Standing = MakeBox(FVector(300.0, 0.0, 50.0), 100.0f);
	UUnrealCanvasAssetConversionCache::RecenterStaticMeshesAtGround({ Floating, Standing });

	const FBox FloatingBounds = SourceBounds(Floating);
	const FBox StandingBounds = SourceBounds(Standing);
	const FBox Combined = FloatingBounds + StandingBounds;
	TestEqual(TEXT("The parts' combined bounds are centered in X"), Combined.GetCenter().X, 0.0, 0.01);
	TestEqual(TEXT("The parts' combined bounds are centered in Y"), Combined.GetCenter().Y, 0.0, 0.01);
	TestEqual(TEXT("The lowest part stands on the ground"), Combined.Min.Z, 0.0, 0.01);
	TestEqual(TEXT("The parts keep their spacing"), StandingBounds.Min.X - FloatingBounds.Min.X, 300.0, 0.01);
	TestEqual(TEXT("The floating part stays above the ground"), FloatingBounds.Min.Z, 50.0, 0.01);
	return true;
}

#endif // WITH_AUTOMATION_TESTS
