// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UninitializedWorldProbeCommandlet.h"

#include "AssetCompilingManager.h"
#include "Components/SceneComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/Engine.h"
#include "Engine/Level.h"
#include "Engine/StaticMesh.h"
#include "Engine/StaticMeshActor.h"
#include "Engine/World.h"
#include "Engine/WorldInitializationValues.h"
#include "EngineUtils.h"
#include "GameFramework/Actor.h"
#include "Logging/LogMacros.h"
#include "Materials/MaterialInterface.h"
#include "Math/Transform.h"
#include "Math/Vector.h"
#include "Misc/OutputDeviceRedirector.h"
#include "Misc/Parse.h"
#include "Modules/ModuleManager.h"
#include "UObject/Package.h"
#include "UObject/SoftObjectPath.h"
#include "UObject/UObjectGlobals.h"

DEFINE_LOG_CATEGORY_STATIC(LogWorldProbe, Display, All);

namespace
{
	// Flushed on every line because several of the calls below can fault, and unflushed output would
	// take the preceding results down with it.
	void ProbeLog(const FString& Message)
	{
		UE_LOGF(LogWorldProbe, Display, "PROBE| %ls", *Message);
		GLog->Flush();
	}

	const TCHAR* BoolText(bool bValue)
	{
		return bValue ? TEXT("true") : TEXT("false");
	}

	FString DescribeObject(const UObject* Object)
	{
		return Object != nullptr
			? FString::Printf(TEXT("%s (%s)"), *Object->GetName(), *Object->GetClass()->GetName())
			: FString(TEXT("null"));
	}

	void LogWorldState(UWorld* World, const TCHAR* Phase)
	{
		ProbeLog(FString::Printf(TEXT("--- state (%s) ---"), Phase));
		ProbeLog(FString::Printf(TEXT("bIsWorldInitialized=%s"), BoolText(World->bIsWorldInitialized)));
		ProbeLog(FString::Printf(TEXT("WorldType=%d"), static_cast<int32>(World->WorldType)));
		ProbeLog(FString::Printf(TEXT("Levels.Num()=%d"), World->GetLevels().Num()));
		ProbeLog(FString::Printf(TEXT("PersistentLevel=%s"), *DescribeObject(World->PersistentLevel)));
		ProbeLog(FString::Printf(TEXT("CurrentLevel=%s"), *DescribeObject(World->GetCurrentLevel())));

		if (ULevel* Level = World->PersistentLevel)
		{
			ProbeLog(FString::Printf(TEXT("PersistentLevel->OwningWorld=%s"), *DescribeObject(Level->OwningWorld)));
			ProbeLog(FString::Printf(TEXT("PersistentLevel->Actors.Num()=%d"), Level->Actors.Num()));
		}

		// The vacuous-grader trap. FActorIteratorState's constructor already appends
		// PersistentLevel->Actors explicitly to cope with an uninitialized world, so an empty
		// UWorld::Levels is NOT sufficient to explain a zero count. The suspected cause is the default
		// EActorIteratorFlags::OnlyActiveLevels, whose CanIterateLevel requires Level->bIsVisible - which
		// world initialization is what sets. Counting both ways separates the two explanations.
		if (ULevel* Level = World->PersistentLevel)
		{
			ProbeLog(FString::Printf(TEXT("PersistentLevel->bIsVisible=%s bIsBeingRemoved=%s bIsAssociatingLevel=%s"),
				BoolText(Level->bIsVisible), BoolText(Level->bIsBeingRemoved), BoolText(Level->bIsAssociatingLevel)));
		}

		int32 DefaultFlagsCount = 0;
		for (TActorIterator<AActor> It(World); It; ++It)
		{
			++DefaultFlagsCount;
		}
		ProbeLog(FString::Printf(TEXT("TActorIterator count (default flags)=%d"), DefaultFlagsCount));

		int32 NoActiveLevelsCount = 0;
		for (TActorIterator<AActor> It(World, AActor::StaticClass(), EActorIteratorFlags::SkipPendingKill); It; ++It)
		{
			++NoActiveLevelsCount;
		}
		ProbeLog(FString::Printf(TEXT("TActorIterator count (without OnlyActiveLevels)=%d"), NoActiveLevelsCount));
	}

	void LogActorIdentity(AActor* Actor, ULevel* Level, const TCHAR* Label)
	{
		ProbeLog(FString::Printf(TEXT("%s.actor=%s"), Label, *DescribeObject(Actor)));
		if (Actor == nullptr)
		{
			return;
		}

		ProbeLog(FString::Printf(TEXT("%s.in_Actors_array=%s"), Label,
			BoolText(Level != nullptr && Level->Actors.Contains(Actor))));
#if WITH_EDITOR
		ProbeLog(FString::Printf(TEXT("%s.guid=%s valid=%s"), Label,
			*Actor->GetActorGuid().ToString(), BoolText(Actor->GetActorGuid().IsValid())));
#endif
		ProbeLog(FString::Printf(TEXT("%s.GetWorld=%s"), Label, *DescribeObject(Actor->GetWorld())));
		ProbeLog(FString::Printf(TEXT("%s.GetLevel=%s"), Label, *DescribeObject(Actor->GetLevel())));

		if (const USceneComponent* Root = Actor->GetRootComponent())
		{
			ProbeLog(FString::Printf(TEXT("%s.root=%s registered=%s"), Label,
				*Root->GetName(), BoolText(Root->IsRegistered())));
			// World and relative are reported separately because they diverge on a loaded actor whose
			// components nothing registered, and a grader reading the wrong one sees every actor at origin.
			ProbeLog(FString::Printf(TEXT("%s.world_location=%s"), Label, *Root->GetComponentLocation().ToString()));
			ProbeLog(FString::Printf(TEXT("%s.relative_location=%s"), Label, *Root->GetRelativeLocation().ToString()));
		}
		else
		{
			ProbeLog(FString::Printf(TEXT("%s.root=null"), Label));
		}
	}

	// Low-cost checks that need no initialized world, each reporting the state a call produced rather
	// than its return value. FinishSpawning and DestroyActor go last because both may fault, and a fault
	// would otherwise take the preceding results with it.
	void RunCheapSweep(UWorld* World)
	{
		ULevel* Level = World->PersistentLevel;
		if (Level == nullptr)
		{
			ProbeLog(TEXT("sweep skipped: world has no persistent level"));
			return;
		}

		// Class default objects: read a component default before any instance exists.
		{
			const AStaticMeshActor* CDO = GetDefault<AStaticMeshActor>();
			ProbeLog(FString::Printf(TEXT("sweep.cdo=%s"), *DescribeObject(CDO)));
			const UStaticMeshComponent* CDOMesh = CDO != nullptr ? CDO->GetStaticMeshComponent() : nullptr;
			ProbeLog(FString::Printf(TEXT("sweep.cdo_component_default=%s"), *DescribeObject(CDOMesh)));
			if (CDOMesh != nullptr)
			{
				ProbeLog(FString::Printf(TEXT("sweep.cdo_component_mobility=%d bVisible=%s"),
					static_cast<int32>(CDOMesh->Mobility), BoolText(CDOMesh->GetVisibleFlag())));
			}
		}

		// Modify plus package dirty flag.
		{
			AActor* Light = FindObject<AActor>(Level, TEXT("DirectionalLight_0"));
			if (Light != nullptr)
			{
				UPackage* Package = Light->GetPackage();
				Package->SetDirtyFlag(false);
				ProbeLog(FString::Printf(TEXT("sweep.dirty_before=%s"), BoolText(Package->IsDirty())));
				const bool bModified = Light->Modify();
				ProbeLog(FString::Printf(TEXT("sweep.Modify_returned=%s"), BoolText(bModified)));
				ProbeLog(FString::Printf(TEXT("sweep.dirty_after=%s"), BoolText(Package->IsDirty())));
				// Leave the in-memory package clean; nothing here is ever saved.
				Package->SetDirtyFlag(false);
			}
			else
			{
				ProbeLog(TEXT("sweep.Modify=<DirectionalLight_0 not found in this map>"));
			}
		}

		// Soft object path resolution.
		{
			const FSoftObjectPath SoftPath(TEXT("/Engine/BasicShapes/Sphere.Sphere"));
			UObject* Resolved = SoftPath.TryLoad();
			ProbeLog(FString::Printf(TEXT("sweep.softpath_resolved=%s"), *DescribeObject(Resolved)));
		}

		// Asset compilation barrier. The Cube arrives already built, so a DUPLICATE is the only way to
		// create work that must actually be done.
		{
			UStaticMesh* Cube = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cube.Cube"));
			ProbeLog(FString::Printf(TEXT("sweep.cube_is_compiling=%s"),
				Cube != nullptr ? BoolText(Cube->IsCompiling()) : TEXT("<no cube>")));

			if (Cube != nullptr)
			{
				UStaticMesh* Duplicate = DuplicateObject<UStaticMesh>(Cube, GetTransientPackage(), TEXT("ProbeCubeDuplicate"));
				ProbeLog(FString::Printf(TEXT("sweep.duplicate=%s"), *DescribeObject(Duplicate)));
				if (Duplicate != nullptr)
				{
					ProbeLog(FString::Printf(TEXT("sweep.duplicate_is_compiling_immediately=%s"),
						BoolText(Duplicate->IsCompiling())));
					FAssetCompilingManager::Get().FinishAllCompilation();
					ProbeLog(TEXT("sweep.FinishAllCompilation returned"));
					ProbeLog(FString::Printf(TEXT("sweep.duplicate_is_compiling_after_finish=%s"),
						BoolText(Duplicate->IsCompiling())));
					ProbeLog(FString::Printf(TEXT("sweep.duplicate_triangles=%d"),
						Duplicate->GetNumTriangles(0)));
				}
			}
		}

		// Static mesh binding, material assignment, and component attachment on a fresh actor.
		{
			AStaticMeshActor* MeshActor = NewObject<AStaticMeshActor>(Level, AStaticMeshActor::StaticClass(),
				TEXT("ProbeSweepMeshActor"), RF_Transactional);
			UStaticMeshComponent* MeshComponent = MeshActor != nullptr ? MeshActor->GetStaticMeshComponent() : nullptr;
			UStaticMesh* Cube = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cube.Cube"));

			if (MeshComponent != nullptr && Cube != nullptr)
			{
				// A NewObject StaticMeshActor's component is Static by default, which refuses SetStaticMesh
				// once registered; set it here while still unregistered.
				const bool bSetMesh = MeshComponent->SetStaticMesh(Cube);
				ProbeLog(FString::Printf(TEXT("sweep.SetStaticMesh_returned=%s"), BoolText(bSetMesh)));
				ProbeLog(FString::Printf(TEXT("sweep.mesh_after_set=%s"), *DescribeObject(MeshComponent->GetStaticMesh())));

				UMaterialInterface* Material = LoadObject<UMaterialInterface>(nullptr,
					TEXT("/Engine/BasicShapes/BasicShapeMaterial.BasicShapeMaterial"));
				ProbeLog(FString::Printf(TEXT("sweep.material_loaded=%s"), *DescribeObject(Material)));
				if (Material != nullptr)
				{
					MeshComponent->SetMaterial(0, Material);
					ProbeLog(FString::Printf(TEXT("sweep.material_after_set=%s"),
						*DescribeObject(MeshComponent->GetMaterial(0))));
				}

				// Component attachment between two components.
				USceneComponent* Extra = NewObject<USceneComponent>(MeshActor, USceneComponent::StaticClass(),
					TEXT("ProbeAttachChild"));
				if (Extra != nullptr)
				{
					Extra->SetupAttachment(MeshComponent);
					ProbeLog(FString::Printf(TEXT("sweep.attach_parent=%s"), *DescribeObject(Extra->GetAttachParent())));
				}
			}

			// The proper admission API, rather than appending to the array directly.
			if (MeshActor != nullptr)
			{
				const int32 CountBefore = Level->Actors.Num();
				const bool bAdded = Level->TryAddActorToList(MeshActor, /*bAddUnique*/ true);
				ProbeLog(FString::Printf(TEXT("sweep.TryAddActorToList=%s count %d -> %d"),
					BoolText(bAdded), CountBefore, Level->Actors.Num()));
				const bool bAddedTwice = Level->TryAddActorToList(MeshActor, /*bAddUnique*/ true);
				ProbeLog(FString::Printf(TEXT("sweep.TryAddActorToList_again=%s count=%d"),
					BoolText(bAddedTwice), Level->Actors.Num()));
			}

			// Image encoding is the only CPU-only cell in the render group. Loading by name avoids adding
			// an ImageWrapper build dependency; it proves the module comes up, not that an encode succeeds.
			{
				IModuleInterface* ImageWrapper = FModuleManager::Get().LoadModule(TEXT("ImageWrapper"));
				ProbeLog(FString::Printf(TEXT("sweep.ImageWrapper_module_loaded=%s"),
					BoolText(ImageWrapper != nullptr)));
			}

			// FinishSpawning by hand, then destroy. Both may fault, so they go last.
			if (MeshActor != nullptr)
			{
				ProbeLog(TEXT("about to call FinishSpawning by hand - may fault"));
				MeshActor->FinishSpawning(FTransform::Identity);
				ProbeLog(TEXT("RESULT|FinishSpawning returned without faulting"));
				LogActorIdentity(MeshActor, Level, TEXT("sweep.after_finish_spawning"));

				const int32 GCListBefore = Level->ActorsForGC.Num();
				const int32 SlotIndex = Level->Actors.Find(MeshActor);

				ProbeLog(TEXT("about to call DestroyActor on the NewObject actor - may fault"));
				const bool bDestroyed = World->DestroyActor(MeshActor);
				ProbeLog(FString::Printf(TEXT("RESULT|DestroyActor returned %s"), BoolText(bDestroyed)));

				// Num() cannot show a removal: UWorld::RemoveActor nulls the slot to preserve indices
				// rather than compacting the array. Report the observables that do change.
				ProbeLog(FString::Printf(TEXT("sweep.Actors.Num after destroy=%d (expected unchanged)"),
					Level->Actors.Num()));
				ProbeLog(FString::Printf(TEXT("sweep.destroyed_slot_is_null=%s"),
					SlotIndex != INDEX_NONE ? BoolText(Level->Actors[SlotIndex] == nullptr) : TEXT("<actor was not in the array>")));
				ProbeLog(FString::Printf(TEXT("sweep.still_findable_in_array=%s"),
					BoolText(Level->Actors.Contains(MeshActor))));
				ProbeLog(FString::Printf(TEXT("sweep.ActorsForGC %d -> %d"), GCListBefore, Level->ActorsForGC.Num()));

				int32 IteratorCountAfterDestroy = 0;
				bool bStillIterable = false;
				for (TActorIterator<AActor> It(World); It; ++It)
				{
					++IteratorCountAfterDestroy;
					if (*It == MeshActor)
					{
						bStillIterable = true;
					}
				}
				ProbeLog(FString::Printf(TEXT("sweep.post_destroy_iterator_count=%d stillIterable=%s"),
					IteratorCountAfterDestroy, BoolText(bStillIterable)));
			}
		}
	}
}

int32 UUninitializedWorldProbeCommandlet::Main(const FString& Params)
{
	FString MapName(TEXT("/Engine/Maps/Templates/Template_Default"));
	FParse::Value(*Params, TEXT("Map="), MapName);

	const bool bClearGIsEditor = FParse::Param(*Params, TEXT("ClearGIsEditor"));
	const bool bSkipSpawnActor = FParse::Param(*Params, TEXT("SkipSpawnActor"));
	const bool bTestInitWorld = FParse::Param(*Params, TEXT("TestInitWorld"));
	const bool bMinimalInit = FParse::Param(*Params, TEXT("MinimalInit"));
	const bool bSweep = FParse::Param(*Params, TEXT("Sweep"));

	ProbeLog(FString::Printf(TEXT("map=%s GEngine=%s GIsEditor=%s clearGIsEditor=%s"),
		*MapName, GEngine != nullptr ? TEXT("valid") : TEXT("null"), BoolText(GIsEditor), BoolText(bClearGIsEditor)));

	UPackage* MapPackage = LoadPackage(nullptr, *MapName, LOAD_None);
	if (MapPackage == nullptr)
	{
		ProbeLog(FString::Printf(TEXT("FAIL could not load %s"), *MapName));
		return 1;
	}

	UWorld* World = UWorld::FindWorldInPackage(MapPackage);
	if (World == nullptr || World->PersistentLevel == nullptr)
	{
		ProbeLog(FString::Printf(TEXT("FAIL no world or persistent level in %s"), *MapName));
		return 1;
	}

	LogWorldState(World, TEXT("after LoadPackage"));

	if (bTestInitWorld)
	{
		const bool bRestoreGIsEditor = GIsEditor;
		if (bClearGIsEditor)
		{
			GIsEditor = false;
			ProbeLog(TEXT("GIsEditor cleared for InitWorld"));
		}

		// The optional stages are turned off through the normal initialization values rather than by
		// suppressing anything: without them InitWorld reaches CreatePhysicsScene, which wants an
		// owning-world check that a host with no engine object cannot answer.
		FWorldInitializationValues InitValues;
		if (bMinimalInit)
		{
			InitValues
				.InitializeScenes(false)
				.AllowAudioPlayback(false)
				.RequiresHitProxies(false)
				.CreatePhysicsScene(false)
				.ShouldSimulatePhysics(false)
				.EnableTraceCollision(false)
				.CreateNavigation(false)
				.CreateAISystem(false)
				.CreateFXSystem(false)
				.CreateWorldPartition(false);
			ProbeLog(TEXT("using MinimalInit initialization values"));
		}

		ProbeLog(TEXT("about to call UWorld::InitWorld - may fault"));
		World->InitWorld(InitValues);
		ProbeLog(TEXT("RESULT|InitWorld RETURNED WITHOUT FAULTING"));

		GIsEditor = bRestoreGIsEditor;
		LogWorldState(World, TEXT("after InitWorld"));
	}

	ULevel* Level = World->PersistentLevel;

	if (bSkipSpawnActor)
	{
		ProbeLog(TEXT("spawn skipped"));

		if (bSweep)
		{
			RunCheapSweep(World);
		}

		ProbeLog(TEXT("PASS state recorded"));
		return 0;
	}

	FActorSpawnParameters SpawnParameters;
	SpawnParameters.OverrideLevel = Level;

	// Mutating a process global around one call, with no RAII and no exception safety. It exists so one
	// build can measure both paths; it is not a pattern to copy.
	const bool bRestoreGIsEditor = GIsEditor;
	if (bClearGIsEditor)
	{
		GIsEditor = false;
	}

	ProbeLog(TEXT("about to call UWorld::SpawnActor - may fault"));
	AStaticMeshActor* SpawnedActor = World->SpawnActor<AStaticMeshActor>(
		AStaticMeshActor::StaticClass(), FTransform(FVector(100.0, 200.0, 300.0)), SpawnParameters);
	ProbeLog(TEXT("RESULT|SpawnActor RETURNED WITHOUT FAULTING"));

	if (bClearGIsEditor)
	{
		GIsEditor = bRestoreGIsEditor;
	}

	if (SpawnedActor == nullptr)
	{
		ProbeLog(TEXT("FAIL SpawnActor returned null"));
		return 1;
	}

	LogActorIdentity(SpawnedActor, Level, TEXT("spawned"));
	ProbeLog(FString::Printf(TEXT("PersistentLevel->Actors.Num()=%d after spawn"), Level->Actors.Num()));

	// Iterate again AFTER spawning, and look for the spawned actor specifically. The state dump above
	// runs before the spawn, so it only ever shows loaded actors - and the eval cases are overwhelmingly
	// creates, which makes "a grader iterating after a spawn" the shape that actually matters.
	int32 PostSpawnCount = 0;
	bool bFoundSpawnedActor = false;
	for (TActorIterator<AActor> It(World); It; ++It)
	{
		++PostSpawnCount;
		if (*It == SpawnedActor)
		{
			bFoundSpawnedActor = true;
		}
	}
	ProbeLog(FString::Printf(TEXT("post-spawn TActorIterator count=%d foundSpawnedActor=%s"),
		PostSpawnCount, BoolText(bFoundSpawnedActor)));

	// Last, so that FinishSpawning and DestroyActor faulting cannot cost us the spawn results above, and
	// so the actors the sweep adds cannot perturb the counts they were measured against.
	if (bSweep)
	{
		RunCheapSweep(World);
	}

	ProbeLog(TEXT("PASS spawn completed"));
	return 0;
}
