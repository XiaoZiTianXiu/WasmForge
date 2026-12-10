// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#if WITH_DEV_AUTOMATION_TESTS

#include "Components/StaticMeshComponent.h"
#include "Editor.h"
#include "EditorModeManager.h"
#include "EditorModes.h"
#include "EditorViewportClient.h"
#include "Engine/StaticMesh.h"
#include "Engine/StaticMeshActor.h"
#include "Engine/World.h"
#include "FoliageEdMode.h"
#include "FoliageType_InstancedStaticMesh.h"
#include "InstancedFoliage.h"
#include "InstancedFoliageActor.h"
#include "Misc/AutomationTest.h"
#include "Misc/ScopeExit.h"
#include "UnrealClient.h"
#include "UObject/GarbageCollection.h"
#include "UObject/StrongObjectPtr.h"
#include "UObject/UObjectGlobals.h"

namespace UE::Foliage::Tests::Private
{
	void SpawnGround(UWorld* World, UStaticMesh* Mesh)
	{
		AStaticMeshActor* Ground = World->SpawnActor<AStaticMeshActor>(FVector::ZeroVector, FRotator::ZeroRotator);
		Ground->GetStaticMeshComponent()->SetStaticMesh(Mesh);
		Ground->SetActorScale3D(FVector(50.0, 50.0, 1.0));
	}

	/** Same shape as what UProceduralFoliageComponent::ResimulateProceduralFoliage hands to FEdModeFoliage::AddInstances */
	void AddResimulatedInstances(UWorld* World, const UFoliageType* FoliageType)
	{
		TArray<FDesiredFoliageInstance> DesiredInstances;
		for (int32 Index = 0; Index < 16; ++Index)
		{
			const FVector Location((Index % 4) * 200.0 - 300.0, (Index / 4) * 200.0 - 300.0, 0.0);
			FDesiredFoliageInstance& DesiredInstance = DesiredInstances.Emplace_GetRef(Location + FVector(0.0, 0.0, 1000.0), Location - FVector(0.0, 0.0, 1000.0), FoliageType);
			// Procedural instances outside a procedural volume rely on ProceduralVolumeBodyInstance defaulting to null
			DesiredInstance.PlacementMode = EFoliagePlacementMode::Procedural;
		}

		FFoliagePaintingGeometryFilter GeometryFilter;
		GeometryFilter.bAllowStaticMesh = true;
		FEdModeFoliage::AddInstances(World, DesiredInstances, GeometryFilter);
	}
}

/**
 * Procedural foliage Resimulate goes through the static FEdModeFoliage::AddInstances, outside any brush stroke.
 * The IFAs it touches must not be left in the brush stroke set, where the next stroke in another world would read
 * them after they were garbage collected, and it must not drop the IFAs of a stroke in progress.
 * The stale read itself only faults reliably under -stompmalloc; the set count checks fail without it.
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFoliageStaleBrushAffectedIFATest, "Editor.Foliage.StaleBrushAffectedIFA", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FFoliageStaleBrushAffectedIFATest::RunTest(const FString& Parameters)
{
	using namespace UE::Foliage::Tests::Private;

	UStaticMesh* CubeMesh = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cube.Cube"));
	if (!TestNotNull(TEXT("Cube mesh"), CubeMesh))
	{
		return false;
	}

	TStrongObjectPtr<UFoliageType_InstancedStaticMesh> FoliageType(NewObject<UFoliageType_InstancedStaticMesh>(GetTransientPackage()));
	FoliageType->SetStaticMesh(CubeMesh);

	UWorld* ResimulatedWorld = GEditor->NewMap();
	ON_SCOPE_EXIT
	{
		GEditor->NewMap();
	};

	SpawnGround(ResimulatedWorld, CubeMesh);
	AddResimulatedInstances(ResimulatedWorld, FoliageType.Get());

	TWeakObjectPtr<AInstancedFoliageActor> ResimulatedIFA = AInstancedFoliageActor::Get(ResimulatedWorld, /*bCreateIfNone*/ false, ResimulatedWorld->PersistentLevel);
	if (!TestTrue(TEXT("Resimulate created an IFA"), ResimulatedIFA.IsValid()))
	{
		return false;
	}
	TestEqual(TEXT("Resimulate leaves no IFA in the brush stroke set"), FEdModeFoliage::GetNumBrushAffectedIFAsForTesting(), 0);

	UWorld* PaintedWorld = GEditor->NewMap();
	CollectGarbage(GARBAGE_COLLECTION_KEEPFLAGS);
	if (!TestFalse(TEXT("The resimulated world's IFA was garbage collected"), ResimulatedIFA.IsValid(/*bEvenIfGarbage*/ true)))
	{
		return false;
	}

	SpawnGround(PaintedWorld, CubeMesh);
	AInstancedFoliageActor::Get(PaintedWorld, /*bCreateIfNone*/ true, PaintedWorld->PersistentLevel)->AddFoliageType(FoliageType.Get());

	const bool bFoliageModeWasActive = GLevelEditorModeTools().IsModeActive(FBuiltinEditorModes::EM_Foliage);
	GLevelEditorModeTools().ActivateMode(FBuiltinEditorModes::EM_Foliage);
	FEdModeFoliage* FoliageMode = static_cast<FEdModeFoliage*>(GLevelEditorModeTools().GetActiveMode(FBuiltinEditorModes::EM_Foliage));
	if (!TestNotNull(TEXT("Foliage mode is active"), FoliageMode))
	{
		return false;
	}

	const FFoliageUISettings SavedUISettings = FoliageMode->UISettings;
	TArray<UFoliageType*> SelectedByTest;
	ON_SCOPE_EXIT
	{
		if (FoliageMode->DisallowMouseDeltaTracking())
		{
			FoliageMode->EndFoliageBrushTrace();
		}
		for (UFoliageType* Settings : SelectedByTest)
		{
			Settings->IsSelected = false;
		}
		FoliageMode->UISettings = SavedUISettings;
		if (!bFoliageModeWasActive)
		{
			GLevelEditorModeTools().DeactivateMode(FBuiltinEditorModes::EM_Foliage);
		}
	};

	FoliageMode->PopulateFoliageMeshList();
	for (const FFoliageMeshUIInfoPtr& MeshUIInfo : FoliageMode->GetFoliageMeshList())
	{
		if (!MeshUIInfo->Settings->IsSelected)
		{
			MeshUIInfo->Settings->IsSelected = true;
			SelectedByTest.Add(MeshUIInfo->Settings);
		}
	}
	if (!TestTrue(TEXT("The palette has a selected foliage type"), FoliageMode->GetFoliageMeshList().Num() > 0))
	{
		return false;
	}

	FoliageMode->OnSetPaint();
	FoliageMode->UISettings.SetEraseToolSelected(false);
	FoliageMode->UISettings.SetIsInSingleInstantiationMode(false);
	FoliageMode->UISettings.SetIsInQuickSingleInstantiationMode(false);
	FoliageMode->UISettings.SetFilterStaticMesh(true);

	FViewport* ActiveViewport = GEditor->GetActiveViewport();
	FEditorViewportClient* ViewportClient = ActiveViewport ? static_cast<FEditorViewportClient*>(ActiveViewport->GetClient()) : nullptr;
	if (!TestTrue(TEXT("The active viewport shows the painted world"), ViewportClient && ViewportClient->GetWorld() == PaintedWorld))
	{
		return false;
	}

	FoliageMode->FoliageBrushTrace(/*ViewportClient*/ nullptr, FVector(0.0, 0.0, 1000.0), FVector(0.0, 0.0, -1.0));
	FoliageMode->StartFoliageBrushTrace(ViewportClient);
	const int32 NumStrokeIFAs = FEdModeFoliage::GetNumBrushAffectedIFAsForTesting();
	if (!TestTrue(TEXT("The paint stroke touched an IFA"), NumStrokeIFAs > 0))
	{
		return false;
	}

	AddResimulatedInstances(PaintedWorld, FoliageType.Get());
	TestEqual(TEXT("Resimulate during a stroke keeps the stroke's IFAs"), FEdModeFoliage::GetNumBrushAffectedIFAsForTesting(), NumStrokeIFAs);

	// Mouse release: rebuilds every IFA in the set, which is where a garbage collected IFA used to be read
	FoliageMode->EndFoliageBrushTrace();
	TestEqual(TEXT("Ending the stroke empties the brush stroke set"), FEdModeFoliage::GetNumBrushAffectedIFAsForTesting(), 0);

	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
