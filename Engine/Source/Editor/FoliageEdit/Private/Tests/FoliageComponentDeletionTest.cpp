// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#if WITH_DEV_AUTOMATION_TESTS

#include "Editor.h"
#include "Editor/UnrealEdEngine.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "FoliageInstancedStaticMeshComponent.h"
#include "FoliageType_InstancedStaticMesh.h"
#include "InstancedFoliage.h"
#include "InstancedFoliageActor.h"
#include "Misc/AutomationTest.h"
#include "ScopedTransaction.h"
#include "Selection.h"
#include "Tests/AutomationEditorCommon.h"
#include "UnrealEdGlobals.h"
#include "UObject/GarbageCollection.h"
#include "UObject/UObjectGlobals.h"

namespace UE::Foliage::Tests::Private
{
	enum class EDeletionMethod : uint8
	{
		ViewportDelete,
		ScriptInTransaction,
		ScriptWithoutTransaction,
	};

	constexpr int32 NumInstancesPerType = 4;

	UFoliageType* AddFoliage(AInstancedFoliageActor* IFA, UStaticMesh* Mesh, double OffsetY)
	{
		UFoliageType_InstancedStaticMesh* SourceType = NewObject<UFoliageType_InstancedStaticMesh>(GetTransientPackage());
		SourceType->SetStaticMesh(Mesh);
		FFoliageInfo* Info = nullptr;
		UFoliageType* FoliageType = IFA->AddFoliageType(SourceType, &Info);

		TArray<FFoliageInstance> NewInstances;
		NewInstances.SetNum(NumInstancesPerType);
		TArray<const FFoliageInstance*> NewInstancePtrs;
		for (int32 Index = 0; Index < NewInstances.Num(); ++Index)
		{
			NewInstances[Index].Location = FVector(Index * 200.0, OffsetY, 0.0);
			NewInstancePtrs.Add(&NewInstances[Index]);
		}
		Info->AddInstances(FoliageType, NewInstancePtrs);
		Info->Refresh(/*Async*/false, /*Force*/true);
		return FoliageType;
	}

	TArray<UFoliageInstancedStaticMeshComponent*> FindRegisteredComponents(AInstancedFoliageActor* IFA, const UStaticMesh* Mesh)
	{
		TArray<UFoliageInstancedStaticMeshComponent*> Components;
		IFA->GetComponents(Components);
		Components.RemoveAll([Mesh](const UFoliageInstancedStaticMeshComponent* Component)
		{
			return Component->GetStaticMesh() != Mesh || !Component->IsRegistered();
		});
		return Components;
	}
}

IMPLEMENT_COMPLEX_AUTOMATION_TEST(FFoliageComponentDeletionTest, "Editor.Foliage.ComponentDeletion", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

void FFoliageComponentDeletionTest::GetTests(TArray<FString>& OutBeautifiedNames, TArray<FString>& OutTestCommands) const
{
	OutBeautifiedNames.Add(TEXT("ViewportDelete"));
	OutTestCommands.Add(TEXT("ViewportDelete"));
	OutBeautifiedNames.Add(TEXT("ScriptInTransaction"));
	OutTestCommands.Add(TEXT("ScriptInTransaction"));
	OutBeautifiedNames.Add(TEXT("ScriptWithoutTransaction"));
	OutTestCommands.Add(TEXT("ScriptWithoutTransaction"));
}

/**
 * Destroying a foliage component outside of the foliage tools (Delete in the viewport or Details panel, or DestroyComponent from a script) has to remove
 * the instances of its foliage type, otherwise clicking any foliage instance with the select tool asserts on the missing component. The deletion has to stay undoable.
 */
bool FFoliageComponentDeletionTest::RunTest(const FString& Parameters)
{
	using namespace UE::Foliage::Tests::Private;

	EDeletionMethod DeletionMethod = EDeletionMethod::ViewportDelete;
	if (Parameters == TEXT("ScriptInTransaction"))
	{
		DeletionMethod = EDeletionMethod::ScriptInTransaction;
	}
	else if (Parameters == TEXT("ScriptWithoutTransaction"))
	{
		DeletionMethod = EDeletionMethod::ScriptWithoutTransaction;
	}

	UWorld* World = FAutomationEditorCommonUtils::CreateNewMap();
	UStaticMesh* CubeMesh = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cube.Cube"));
	UStaticMesh* SphereMesh = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Sphere.Sphere"));
	if (!TestNotNull(TEXT("World"), World) || !TestNotNull(TEXT("Cube mesh"), CubeMesh) || !TestNotNull(TEXT("Sphere mesh"), SphereMesh))
	{
		return false;
	}

	AInstancedFoliageActor* IFA = AInstancedFoliageActor::Get(World, /*bCreateIfNone*/true, World->PersistentLevel);
	if (!TestNotNull(TEXT("Foliage actor"), IFA))
	{
		return false;
	}

	UFoliageType* CubeFoliageType = AddFoliage(IFA, CubeMesh, 0.0);
	UFoliageType* SphereFoliageType = AddFoliage(IFA, SphereMesh, 1000.0);

	// Foliage destroying and recreating its own component has to keep the instances
	IFA->FindInfo(CubeFoliageType)->ReallocateClusters(CubeFoliageType);
	TArray<UFoliageInstancedStaticMeshComponent*> CubeComponents = FindRegisteredComponents(IFA, CubeMesh);
	TArray<UFoliageInstancedStaticMeshComponent*> SphereComponents = FindRegisteredComponents(IFA, SphereMesh);
	if (!TestEqual(TEXT("Cube components"), CubeComponents.Num(), 1) || !TestEqual(TEXT("Sphere components"), SphereComponents.Num(), 1))
	{
		return false;
	}
	UFoliageInstancedStaticMeshComponent* SphereComponent = SphereComponents[0];
	TestEqual(TEXT("Cube component instances after ReallocateClusters"), CubeComponents[0]->GetInstanceCount(), NumInstancesPerType);
	TestEqual(TEXT("Cube instances after ReallocateClusters"), IFA->FindInfo(CubeFoliageType)->Instances.Num(), NumInstancesPerType);

	// Same call FEdModeFoliage::HandleClick makes when the select tool clicks an instance without Ctrl, which clears the selection of every foliage type first
	auto ClickSphereInstance = [this, IFA, SphereComponent, CubeFoliageType, SphereFoliageType](const TCHAR* Stage)
	{
		IFA->SelectInstance(SphereComponent, 0, /*bToggle*/false);
		TestEqual(FString::Printf(TEXT("Selected cube instances %s"), Stage), IFA->FindInfo(CubeFoliageType)->SelectedIndices.Num(), 0);
		const TSet<int32>& SelectedSphereIndices = IFA->FindInfo(SphereFoliageType)->SelectedIndices;
		TestTrue(FString::Printf(TEXT("Only the clicked sphere instance is selected %s"), Stage), SelectedSphereIndices.Num() == 1 && SelectedSphereIndices.Contains(0));
	};

	auto TestCubeFoliage = [this, IFA, CubeMesh, CubeFoliageType](const TCHAR* Stage, int32 ExpectedNumInstances)
	{
		const FFoliageInfo* CubeInfo = IFA->FindInfo(CubeFoliageType);
		TestEqual(FString::Printf(TEXT("Cube instances %s"), Stage), CubeInfo->Instances.Num(), ExpectedNumInstances);
		TestEqual(FString::Printf(TEXT("Cube info initialized %s"), Stage), CubeInfo->IsInitialized(), ExpectedNumInstances > 0);

		const TArray<UFoliageInstancedStaticMeshComponent*> Components = FindRegisteredComponents(IFA, CubeMesh);
		TestEqual(FString::Printf(TEXT("Registered cube components %s"), Stage), Components.Num(), ExpectedNumInstances > 0 ? 1 : 0);
		for (UFoliageInstancedStaticMeshComponent* Component : Components)
		{
			TestEqual(FString::Printf(TEXT("Cube component instances %s"), Stage), Component->GetInstanceCount(), ExpectedNumInstances);
			TestTrue(FString::Printf(TEXT("Cube component is an instance component %s"), Stage), IFA->GetInstanceComponents().Contains(Component));
			TestTrue(FString::Printf(TEXT("Cube component attached to the foliage actor root %s"), Stage), Component->GetAttachParent() == IFA->GetRootComponent());
			TestFalse(FString::Printf(TEXT("Cube component transactional %s"), Stage), Component->HasAnyFlags(RF_Transactional));
		}
	};

	IFA->SelectInstance(CubeComponents[0], 0, /*bToggle*/false);
	TestTrue(TEXT("Cube instance selected before the delete"), IFA->FindInfo(CubeFoliageType)->SelectedIndices.Contains(0));

	switch (DeletionMethod)
	{
	case EDeletionMethod::ViewportDelete:
	{
		FScopedTransaction Transaction(INVTEXT("Delete Components"));
		TestTrue(TEXT("Viewport delete"), GUnrealEd->DeleteComponents({ CubeComponents[0] }, GEditor->GetSelectedComponents()->GetElementSelectionSet()));
		break;
	}
	case EDeletionMethod::ScriptInTransaction:
	{
		FScopedTransaction Transaction(INVTEXT("Destroy Component"));
		CubeComponents[0]->DestroyComponent();
		break;
	}
	case EDeletionMethod::ScriptWithoutTransaction:
		CubeComponents[0]->DestroyComponent();
		break;
	}
	CubeComponents.Empty();
	CollectGarbage(GARBAGE_COLLECTION_KEEPFLAGS);

	TestCubeFoliage(TEXT("after delete"), 0);
	ClickSphereInstance(TEXT("after delete"));

	if (DeletionMethod == EDeletionMethod::ScriptWithoutTransaction)
	{
		return true;
	}

	TestTrue(TEXT("Undo delete"), GEditor->UndoTransaction());
	CollectGarbage(GARBAGE_COLLECTION_KEEPFLAGS);
	TestCubeFoliage(TEXT("after undoing the delete"), NumInstancesPerType);
	ClickSphereInstance(TEXT("after undoing the delete"));

	TestTrue(TEXT("Redo delete"), GEditor->RedoTransaction());
	CollectGarbage(GARBAGE_COLLECTION_KEEPFLAGS);
	TestCubeFoliage(TEXT("after redoing the delete"), 0);

	// Painting the foliage type again has to create a new component holding only the new instances
	{
		FScopedTransaction Transaction(INVTEXT("Paint Foliage"));
		FFoliageInstance NewInstance;
		NewInstance.Location = FVector(0.0, 2000.0, 0.0);
		IFA->FindInfo(CubeFoliageType)->AddInstances(CubeFoliageType, { &NewInstance });
	}
	TestCubeFoliage(TEXT("after repainting"), 1);
	ClickSphereInstance(TEXT("after repainting"));

	TestTrue(TEXT("Undo paint"), GEditor->UndoTransaction());
	TestTrue(TEXT("Undo delete again"), GEditor->UndoTransaction());
	CollectGarbage(GARBAGE_COLLECTION_KEEPFLAGS);
	TestCubeFoliage(TEXT("after undoing the paint and the delete"), NumInstancesPerType);

	TestTrue(TEXT("Redo delete again"), GEditor->RedoTransaction());
	TestTrue(TEXT("Redo paint"), GEditor->RedoTransaction());
	CollectGarbage(GARBAGE_COLLECTION_KEEPFLAGS);
	TestCubeFoliage(TEXT("after redoing the delete and the paint"), 1);
	ClickSphereInstance(TEXT("after redoing the delete and the paint"));

	IFA->RemoveFoliageType(&SphereFoliageType, 1);
	TestNull(TEXT("Sphere info after RemoveFoliageType"), IFA->FindInfo(SphereFoliageType));
	TestEqual(TEXT("Cube instances after removing the sphere foliage type"), IFA->FindInfo(CubeFoliageType)->Instances.Num(), 1);

	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
