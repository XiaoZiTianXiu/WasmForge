// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "LevelToolset.h"

#include "ActorToolset.h"
#include "AssetToolset.h"
#include "BlueprintEditorLibrary.h"
#include "Components/SceneComponent.h"
#include "Components/StaticMeshComponent.h"
#include "DiffTestHelpers.h"
#include "Editor.h"
#include "EditorAppToolset.h"
#include "EditorAppToolsetTestUtilities.h"
#include "EditorLevelUtils.h"
#include "Engine/DirectionalLight.h"
#include "Engine/Level.h"
#include "Engine/PointLight.h"
#include "Engine/StaticMesh.h"
#include "Engine/StaticMeshActor.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "Factories/WorldFactory.h"
#include "FileHelpers.h"
#include "GameFramework/Actor.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/WorldSettings.h"
#include "IAssetTools.h"
#include "LevelEditorSubsystem.h"
#include "LevelInstance/LevelInstanceActor.h"
#include "LevelInstance/LevelInstanceInterface.h"
#include "LevelInstance/LevelInstanceSubsystem.h"
#include "Misc/AutomationTest.h"
#include "Misc/NamePermissionList.h"
#include "Misc/PackageName.h"
#include "Misc/ScopeExit.h"
#include "StaticMeshCompiler.h"
#include "Subsystems/EditorActorSubsystem.h"
#include "Subsystems/EditorAssetSubsystem.h"
#include "Subsystems/UnrealEditorSubsystem.h"
#include "Tests/LevelToolsetTestFixtures.h"
#include "ToolsetRegistry/Tests/TestAssetSandbox.h"
#include "ToolsetCore/ToolsetProvider.h"
#include "ToolsetRegistry/AssetHelpers.h"
#include "ToolsetRegistry/ToolCallExceptionHandler.h"
#include "ToolsetRegistry/ToolsetLibrary.h"
#include "UObject/Package.h"
#include "UObject/StrongObjectPtr.h"
#include "WorldPartition/ActorDescContainerInstance.h"
#include "WorldPartition/DataLayer/DataLayerAsset.h"
#include "WorldPartition/DataLayer/DataLayerInstance.h"
#include "WorldPartition/WorldPartition.h"
#include "WorldPartition/WorldPartitionActorContainerID.h"
#include "WorldPartition/WorldPartitionActorDescInstance.h"
#include "WorldPartition/WorldPartitionBlueprintLibrary.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace
{
	// Scratch, writable content root for level/data-layer asset fixtures this Spec creates on
	// disk. Level assets are UWorld packages like any other, so the base sandbox's
	// ForceDeleteObjects cleanup handles them the same way it handles a texture or struct asset.
	class FLevelToolsetTestSandbox : public FTestAssetSandbox
	{
	public:
		FLevelToolsetTestSandbox() : FTestAssetSandbox(TEXT("LevelToolsetTest")) {}

		/** Creates a folder under the sandbox root that no other test's assets live under. */
		FString UniqueSubfolder(const TCHAR* Prefix)
		{
			const FString Folder = FString::Printf(TEXT("%s/%s"), *this->Folder(), *UniqueName(Prefix));
			UE::ToolsetRegistry::GetEditorAssetSubsystem()->MakeDirectory(Folder);
			return Folder;
		}
	};

	// Hides Folder from the creator until destruction. The folder is the part of visibility a fixture controls,
	// and the deny list applies to everything under it, so a hidden fixture needs a folder of its own.
	class FScopedHiddenFolder
	{
	public:
		explicit FScopedHiddenFolder(const FString& Folder)
			: Owner(*(TEXT("LevelToolsetSpecHiddenFolder:") + Folder))
		{
			IAssetTools::Get().GetFolderPermissionList()->AddDenyListItem(Owner, Folder);
		}

		~FScopedHiddenFolder()
		{
			IAssetTools::Get().GetFolderPermissionList()->UnregisterOwner(Owner);
		}

		FScopedHiddenFolder(const FScopedHiddenFolder&) = delete;
		FScopedHiddenFolder& operator=(const FScopedHiddenFolder&) = delete;

	private:
		FName Owner;
	};
}

namespace
{
	// One configuration of GetParentLevelInstance: whether the world the level instances are placed in and the
	// levels they reference are World Partition or regular, and whether a placed level holds another level instance.
	struct FParentCase
	{
		bool bMainWorldPartition = false;
		bool bAssetWorldPartition = false;
		bool bNested = false;
		// Whether the level instances stream their levels, not embed their actors in the world's partition.
		bool bLevelStreaming = false;

		FString Name() const
		{
			return FString::Printf(TEXT("GetParentLevelInstance resolves parents in a %s world with %s%s level instances%s"),
				bMainWorldPartition ? TEXT("World Partition") : TEXT("regular"),
				bNested ? TEXT("nested ") : TEXT(""),
				bAssetWorldPartition ? TEXT("World Partition") : TEXT("regular"),
				bLevelStreaming ? TEXT(" that use level streaming") : TEXT(""));
		}

		ELevelInstanceRuntimeBehavior Behavior() const
		{
			return bLevelStreaming ? ELevelInstanceRuntimeBehavior::LevelStreaming : ELevelInstanceRuntimeBehavior::Partitioned;
		}

		// Only a World Partition world with embedded level instances describes the contents of an unloaded one.
		bool bUnloadedContentsDescribed() const
		{
			return bMainWorldPartition && !bLevelStreaming;
		}
	};

	// The level instances that hold an actor, worked out while every level instance is loaded.
	struct FParentExpectation
	{
		FGuid Parent;
		// The level instance that holds Parent, when nested.
		FGuid Grandparent;
	};
}

BEGIN_DEFINE_SPEC(FLevelToolsetSpec, "AIAssistant.Toolsets.EditorToolset.LevelToolset",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter
	| EAutomationTestFlags::CriticalPriority)

	TUniquePtr<FLevelToolsetTestSandbox> Sandbox;

	// The level open when the Spec started. Every test restores it in AfterEach so a test that
	// creates/loads a level never leaks that change into a later, unrelated test.
	FString OriginalLevel;

	TArray<TStrongObjectPtr<AActor>> SpawnedActors;

	// /Game/ assets made by GameLayerPath callers. The sandbox's cleanup can't reach them, so AfterEach
	// deletes them, after it has unloaded the test's level: deleting a data layer asset while a level
	// that uses it is still loaded leaves that level failing map check.
	TArray<FString> GameAssetsToDelete;

	// Captures the error raised by a tool call, or empty if none was raised.
	FString CaptureError(TFunction<void()> Body)
	{
		UE::ToolsetRegistry::FToolCallExceptionHandler ExceptionHandler;
		ExceptionHandler.CaptureErrorsIn(MoveTemp(Body));
		return ExceptionHandler.GetException();
	}

	UWorld* EditorWorld()
	{
		return GEditor ? GEditor->GetEditorSubsystem<UUnrealEditorSubsystem>()->GetEditorWorld() : nullptr;
	}

	ULevelEditorSubsystem* Les()
	{
		return GEditor ? GEditor->GetEditorSubsystem<ULevelEditorSubsystem>() : nullptr;
	}

	UEditorActorSubsystem* Eas()
	{
		return GEditor ? GEditor->GetEditorSubsystem<UEditorActorSubsystem>() : nullptr;
	}

	// Spawns a plain actor with a real, registered root SceneComponent (mirroring what the
	// editor's "place actor" flow gives an empty actor), tracked for destruction in AfterEach.
	// A bare AActor has no root component at spawn time, so Location has nowhere to apply and is
	// otherwise silently dropped - set it explicitly once Root exists.
	AActor* SpawnTestActor(const FVector& Location = FVector::ZeroVector)
	{
		UWorld* World = EditorWorld();
		if (!World)
		{
			return nullptr;
		}
		AActor* Actor = World->SpawnActor<AActor>(Location, FRotator::ZeroRotator);
		if (!Actor)
		{
			return nullptr;
		}
		USceneComponent* Root = NewObject<USceneComponent>(Actor, TEXT("Root"));
		Actor->SetRootComponent(Root);
		Root->RegisterComponent();
		Root->SetRelativeLocation(Location);
		SpawnedActors.Add(TStrongObjectPtr<AActor>(Actor));
		return Actor;
	}

	AStaticMeshActor* SpawnStaticMeshActor(const FVector& Location = FVector::ZeroVector)
	{
		UWorld* World = EditorWorld();
		if (!World)
		{
			return nullptr;
		}
		AStaticMeshActor* Actor = World->SpawnActor<AStaticMeshActor>(Location, FRotator::ZeroRotator);
		if (Actor)
		{
			SpawnedActors.Add(TStrongObjectPtr<AActor>(Actor));
		}
		return Actor;
	}

	// Spawns a static mesh actor showing the engine's 100 unit cube, or reports an error and returns null.
	AStaticMeshActor* SpawnCubeActor(const FVector& Location)
	{
		UStaticMesh* Cube = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cube.Cube"));
		AStaticMeshActor* Actor = Cube != nullptr ? SpawnStaticMeshActor(Location) : nullptr;
		if (Actor == nullptr)
		{
			AddError(TEXT("Could not spawn a cube actor."));
			return nullptr;
		}
		Actor->GetStaticMeshComponent()->SetStaticMesh(Cube);
		return Actor;
	}

	// Creates a package containing a single standalone actor that resolves by path without ever being saved to disk,
	// since the asset registry lookup finds in-memory objects first.
	// For Diff/GetActorAssetPath-style tests that only need "a loadable single-actor package", not a real OFPA fixture.
	AActor* CreateStandaloneActorPackage(const FString& PackagePath, UClass* ActorClass = AStaticMeshActor::StaticClass())
	{
		UPackage* Package = CreatePackage(*PackagePath);
		const FString AssetName = FPackageName::GetLongPackageAssetName(PackagePath);
		AActor* Actor = NewObject<AActor>(Package, ActorClass, FName(*AssetName), RF_Public | RF_Standalone);
		return Actor;
	}

	// Creates and opens a fresh World Partition level under the sandbox folder.
	FString MakeWPLevel(const TCHAR* Name)
	{
		const FString Path = Sandbox->Folder() + TEXT("/") + Name;
		Les()->NewLevel(Path, true);
		return Path;
	}

	// A unique path under /Game/ (a real, domain-recognized content root), for data layer assets
	// that will actually be assigned to actors. AActor::CanAddDataLayer() runs an asset-reference-
	// domain check (FDomainAssetReferenceFilter) that an asset under the sandbox's own virtual
	// mount (/LevelToolsetTest/) fails - the assignment silently no-ops (with a logged ensure)
	// rather than raising, since the sandbox mount isn't registered with any recognized domain.
	// Plain asset creation/existence tests aren't affected, only actor<->layer assignment.
	// The path is outside the sandbox, so AfterEach deletes whatever is created there.
	FString GameLayerPath(const TCHAR* Prefix)
	{
		const FString Path = TEXT("/Game/") + FTestAssetSandbox::UniqueName(Prefix);
		GameAssetsToDelete.Add(Path);
		return Path;
	}

	// Builds a level instance, spawns an actor inside it while editing, then commits (saves and
	// exits edit mode) so the returned actor sits in a level instance that is NOT being edited.
	// Returns the loaded inner actor, or nullptr if setup failed (callers should TestNotNull and bail).
	//
	AActor* CreateNonEditingLevelInstanceInnerActor(const TCHAR* InnerActorName)
	{
		const FString SubLevelPath = Sandbox->Folder() + TEXT("/") + FTestAssetSandbox::UniqueName(TEXT("LockedSub"));
		const FString WorkingLevelPath = Sandbox->Folder() + TEXT("/") + FTestAssetSandbox::UniqueName(TEXT("LockedWorking"));
		Les()->NewLevel(SubLevelPath);
		Les()->NewLevel(WorkingLevelPath);

		ALevelInstance* LevelInstance = CreateLoadedLevelInstance(SubLevelPath, TEXT("LockedLI"), FTransform());
		if (!LevelInstance)
		{
			return nullptr;
		}
		SpawnedActors.Add(TStrongObjectPtr<AActor>(LevelInstance));
		Les()->SaveCurrentLevel();

		ULevelToolset::EditLevelInstance(LevelInstance);
		AActor* Inner = ULevelToolset::AddToSceneFromClass(AActor::StaticClass(), InnerActorName, FTransform());
		if (!Inner)
		{
			return nullptr;
		}
		// Saves and exits edit mode, so the inner actor is no longer in an editable level instance.
		ULevelToolset::CommitLevelInstance(LevelInstance);

		FActorSearchFilter Filter;
		Filter.Name = InnerActorName;
		const TArray<FActorDesc> Found = ULevelToolset::FindActors(Filter);
		if (Found.IsEmpty())
		{
			return nullptr;
		}
		const TArray<AActor*> Loaded = LoadActors(Found);
		return Loaded.IsEmpty() ? nullptr : Loaded[0];
	}

	// Creates and saves a World Partition level containing one actor named ActorName, in FolderPath if given,
	// at Location. Far from the origin, editor streaming lets the actor unload; at the origin it stays loaded.
	bool CreateSavedWPLevelWithActor(const FString& LevelPath, const TCHAR* ActorName, const TCHAR* FolderPath = nullptr,
		const FVector& Location = FVector::ZeroVector)
	{
		Les()->NewLevel(LevelPath, /*bWorldPartition=*/true);
		AActor* Actor = ULevelToolset::AddToSceneFromClass(AActor::StaticClass(), ActorName, FTransform(Location));
		if (!Actor)
		{
			return false;
		}
		if (FolderPath)
		{
			// A World Partition actor's folder is a separate package from the actor, so save more than the level.
			ULevelToolset::SetActorFolder(Actor, FolderPath);
			return Sandbox->SaveDirtyPackages();
		}
		return Les()->SaveCurrentLevel();
	}

	// Creates a level instance and loads its level before returning, without waiting on world ticks.
	// Returns nullptr on failure.
	ALevelInstance* CreateLoadedLevelInstance(const FString& LevelPath, const FString& Name, const FTransform& Xform,
		ELevelInstanceRuntimeBehavior Behavior = ELevelInstanceRuntimeBehavior::Partitioned)
	{
		const ULevelInstanceAsyncResult* Result = ULevelToolset::CreateLevelInstance(LevelPath, Name, Xform);
		if (!Result->Error.IsEmpty())
		{
			AddError(Result->Error);
			return nullptr;
		}
		UWorld* World = EditorWorld();
		for (TActorIterator<ALevelInstance> It(World); It; ++It)
		{
			if (It->GetActorLabel() == Name)
			{
				if (It->GetDesiredRuntimeBehavior() != Behavior)
				{
					It->SetDesiredRuntimeBehavior(Behavior);
				}
				World->GetSubsystem<ULevelInstanceSubsystem>()->BlockLoadLevelInstance(*It);
				if (!It->IsLoaded())
				{
					AddError(FString::Printf(TEXT("Level instance '%s' is not loaded after a blocking load."), *Name));
					return nullptr;
				}
				return *It;
			}
		}
		AddError(FString::Printf(TEXT("No level instance labelled '%s' was created."), *Name));
		return nullptr;
	}

	// Places Count loaded level instances of SourceLevelPath side by side in a fresh working level.
	bool PlaceLevelInstances(const FString& SourceLevelPath, const FString& WorkingLevelPath, int32 Count, bool bWorkingLevelWorldPartition = true,
		ELevelInstanceRuntimeBehavior Behavior = ELevelInstanceRuntimeBehavior::Partitioned)
	{
		Les()->NewLevel(WorkingLevelPath, bWorkingLevelWorldPartition);
		for (int32 Index = 0; Index < Count; ++Index)
		{
			const FString Label = FString::Printf(TEXT("PlacedLI%d"), Index);
			ALevelInstance* LevelInstance = CreateLoadedLevelInstance(
				SourceLevelPath, Label, FTransform(FVector(Index * 10000.0, 0.0, 0.0)), Behavior);
			if (!LevelInstance)
			{
				return false;
			}
			SpawnedActors.Add(TStrongObjectPtr<AActor>(LevelInstance));
		}
		Les()->SaveCurrentLevel();
		return true;
	}

	// Runs Then once every pending result has completed, reporting any errors first.
	void WaitForAllThen(TArray<TStrongObjectPtr<UAsyncFunctionResultVoid>> Pending, TFunction<void()> Then)
	{
		AddCommand(new FUntilCommand(
			[this, Pending, Then]() -> bool
			{
				for (const TStrongObjectPtr<UAsyncFunctionResultVoid>& Result : Pending)
				{
					if (!Result->bIsComplete)
					{
						return false;
					}
				}
				for (const TStrongObjectPtr<UAsyncFunctionResultVoid>& Result : Pending)
				{
					if (!Result->Error.IsEmpty())
					{
						AddError(Result->Error);
					}
				}
				Then();
				return true;
			},
			[this]() -> bool
			{
				AddError(TEXT("Timed out waiting for level instances to finish loading or unloading."));
				return true;
			},
			/*InTimeout=*/30.0f));
	}

	// Unloads every level instance placed in the persistent level, then runs Then. Nested level
	// instances are unloaded along with the one that contains them.
	void UnloadLevelInstancesThen(TFunction<void()> Then)
	{
		UWorld* World = EditorWorld();
		TArray<TStrongObjectPtr<UAsyncFunctionResultVoid>> Pending;
		for (TActorIterator<ALevelInstance> It(World); It; ++It)
		{
			if (It->GetLevel() == World->PersistentLevel)
			{
				Pending.Emplace(ULevelToolset::UnloadLevelInstance(*It));
			}
		}
		WaitForAllThen(MoveTemp(Pending), MoveTemp(Then));
	}

	// Finds the group GetFolders lists for the given level instance (the world's own when the guid is
	// invalid) if it holds a folder at Path.
	TOptional<FSceneFolderGroup> FindFolder(const FString& Path, const FGuid& OwnerInstanceGuid = FGuid())
	{
		for (const FSceneFolderGroup& Group : ULevelToolset::GetFolders())
		{
			const FGuid Owner = Group.LevelInstance.InstanceGuid.IsValid() ? Group.LevelInstance.InstanceGuid : Group.LevelInstance.Guid;
			if (Owner == OwnerInstanceGuid && Group.Paths.Contains(Path))
			{
				return Group;
			}
		}
		return {};
	}

	// Loads one level instance, then runs Then.
	void LoadLevelInstanceThen(AActor* LevelInstance, TFunction<void()> Then)
	{
		TArray<TStrongObjectPtr<UAsyncFunctionResultVoid>> Pending;
		Pending.Emplace(ULevelToolset::LoadLevelInstance(LevelInstance));
		WaitForAllThen(MoveTemp(Pending), MoveTemp(Then));
	}

	// Unloads one level instance, then runs Then.
	void UnloadLevelInstanceThen(AActor* LevelInstance, TFunction<void()> Then)
	{
		TArray<TStrongObjectPtr<UAsyncFunctionResultVoid>> Pending;
		Pending.Emplace(ULevelToolset::UnloadLevelInstance(LevelInstance));
		WaitForAllThen(MoveTemp(Pending), MoveTemp(Then));
	}

	// The level instance whose loaded level is Level, or null.
	ALevelInstance* FindLevelInstanceHolding(const ULevel* Level)
	{
		for (TActorIterator<ALevelInstance> It(EditorWorld()); Level && It; ++It)
		{
			if (It->GetLoadedLevel() == Level)
			{
				return *It;
			}
		}
		return nullptr;
	}

	AActor* FindActorByInstanceGuid(const FGuid& InstanceGuid)
	{
		FActorDesc Desc;
		Desc.InstanceGuid = InstanceGuid;
		const TArray<AActor*> Actors = GEditor->GetEditorSubsystem<UEditorActorSubsystem>()->GetActorsForActorDescs({ Desc });
		return Actors.IsEmpty() ? nullptr : Actors[0];
	}

	bool IsActorLoaded(const FGuid& InstanceGuid)
	{
		return FindActorByInstanceGuid(InstanceGuid) != nullptr;
	}

	// Pins the descriptors whose actors are not resident through the World Partition library, which raises when one
	// cannot be loaded, then returns every descriptor's actor in order. Empty when an actor is still missing afterwards.
	TArray<AActor*> LoadActors(const TArray<FActorDesc>& Descs)
	{
		UEditorActorSubsystem* ActorSubsystem = GEditor->GetEditorSubsystem<UEditorActorSubsystem>();
		TArray<AActor*> Actors = ActorSubsystem->GetActorsForActorDescs(Descs);
		TArray<FGuid> ToLoad;
		for (int32 Index = 0; Index < Descs.Num(); ++Index)
		{
			if (!Actors[Index])
			{
				ToLoad.Add(Descs[Index].Guid);
			}
		}
		if (!ToLoad.IsEmpty())
		{
			UWorldPartitionBlueprintLibrary::PinActors(ToLoad);
			Actors = ActorSubsystem->GetActorsForActorDescs(Descs);
		}
		return Actors.Contains(nullptr) ? TArray<AActor*>() : Actors;
	}

	void UnloadActors(const TArray<FActorDesc>& Descs)
	{
		TArray<FGuid> Guids;
		for (const FActorDesc& Desc : Descs)
		{
			Guids.Add(Desc.Guid);
		}
		UWorldPartitionBlueprintLibrary::UnpinActors(Guids);
	}

	// Works out which level instances hold each descriptor's actor, from the levels they have loaded. That doesn't
	// depend on any descriptor's parent guid, so it is the answer every later state is checked against.
	bool RecordParents(const FParentCase& Case, const TArray<FActorDesc>& Found, TMap<FGuid, FParentExpectation>& OutExpected)
	{
		const TArray<AActor*> Loaded = LoadActors(Found);
		if (!TestEqual(TEXT("Every copy is loaded"), Loaded.Num(), Found.Num()))
		{
			return false;
		}
		for (int32 Index = 0; Index < Found.Num(); ++Index)
		{
			const ALevelInstance* Parent = FindLevelInstanceHolding(Loaded[Index]->GetLevel());
			if (!Parent)
			{
				AddError(TEXT("No level instance holds the actor."));
				return false;
			}
			FParentExpectation& Expected = OutExpected.Add(Found[Index].InstanceGuid);
			Expected.Parent = Parent->GetActorInstanceGuid();
			if (Case.bNested)
			{
				const ALevelInstance* Grandparent = FindLevelInstanceHolding(Parent->GetLevel());
				if (!Grandparent)
				{
					AddError(TEXT("No level instance holds the nested level instance."));
					return false;
				}
				Expected.Grandparent = Grandparent->GetActorInstanceGuid();
			}
		}
		return true;
	}

	// Checks the parent a descriptor records and the chain GetParentLevelInstance climbs from it. When the parent
	// can't be described any more, such as a nested level instance that has unloaded, the lookup should raise.
	void CheckParents(const FParentCase& Case, const FActorDesc& Desc, const FParentExpectation& Expected, bool bResolvable, const TCHAR* Context)
	{
		TestEqual(*FString::Printf(TEXT("%s: recorded parent guid"), Context), Desc.ParentInstanceGuid.Get(FGuid()), Expected.Parent);

		FActorDesc Parent;
		const FString Error = CaptureError([&]() { Parent = ULevelToolset::GetParentLevelInstance(Desc); });
		if (!bResolvable)
		{
			TestTrue(*FString::Printf(TEXT("%s: raises when the parent can't be described (%s)"), Context, *Error),
				Error.Contains(TEXT("No actor descriptor found")));
			return;
		}
		if (!TestTrue(*FString::Printf(TEXT("%s: parent resolves (%s)"), Context, *Error), Error.IsEmpty()))
		{
			return;
		}
		TestEqual(*FString::Printf(TEXT("%s: parent is the level instance holding the actor"), Context), Parent.InstanceGuid, Expected.Parent);
		if (Case.bNested)
		{
			TestEqual(*FString::Printf(TEXT("%s: nested level instance's recorded parent guid"), Context),
				Parent.ParentInstanceGuid.Get(FGuid()), Expected.Grandparent);
			TestEqual(*FString::Printf(TEXT("%s: grandparent is the outer level instance"), Context),
				ULevelToolset::GetParentLevelInstance(Parent).InstanceGuid, Expected.Grandparent);
		}
	}

	// Every descriptor in a loaded level instance's own container should name that level instance as its parent
	// when the engine builds the FActorDesc, which is checked here against the level instance actor itself.
	void CheckConstructedParents()
	{
		int32 Checked = 0;
		for (TActorIterator<ALevelInstance> It(EditorWorld()); It; ++It)
		{
			ULevel* Level = It->GetLoadedLevel();
			UWorldPartition* WorldPartition = Level ? Level->GetWorldPartition() : nullptr;
			UActorDescContainerInstance* Container = WorldPartition ? WorldPartition->GetActorDescContainerInstance() : nullptr;
			if (!Container)
			{
				continue;
			}
			for (UActorDescContainerInstance::TConstIterator<> DescIt(Container); DescIt; ++DescIt)
			{
				const FActorDesc Desc(**DescIt);
				TestEqual(TEXT("Descriptor built by the engine names the level instance holding it"),
					Desc.ParentInstanceGuid.Get(FGuid()), It->GetActorInstanceGuid());
				++Checked;
			}
		}
		TestTrue(TEXT("Checked at least one descriptor built by the engine"), Checked > 0);
	}

	// Builds the levels for one configuration, places two copies, and checks every actor's parents while everything
	// is loaded, with one placement unloaded, and, in a World Partition world, after reopening it so that the level
	// instance actors themselves are unloaded.
	void RunParentCase(const FParentCase& Case)
	{
		const FString ActorName = FTestAssetSandbox::UniqueName(TEXT("MatrixActor"));
		const FString InnerPath = Sandbox->Folder() + TEXT("/") + FTestAssetSandbox::UniqueName(TEXT("MatrixInner"));
		const FString OuterPath = Sandbox->Folder() + TEXT("/") + FTestAssetSandbox::UniqueName(TEXT("MatrixOuter"));
		const FString WorkingPath = Sandbox->Folder() + TEXT("/") + FTestAssetSandbox::UniqueName(TEXT("MatrixWorking"));

		bool bInnerCreated = false;
		if (Case.bAssetWorldPartition)
		{
			bInnerCreated = CreateSavedWPLevelWithActor(InnerPath, *ActorName);
		}
		else
		{
			Les()->NewLevel(InnerPath);
			bInnerCreated = ULevelToolset::AddToSceneFromClass(AActor::StaticClass(), ActorName, FTransform()) != nullptr
				&& Les()->SaveCurrentLevel();
		}
		if (!TestTrue(TEXT("Inner level created"), bInnerCreated))
		{
			return;
		}
		FString PlacedPath = InnerPath;
		if (Case.bNested)
		{
			Les()->NewLevel(OuterPath, Case.bAssetWorldPartition);
			if (!TestNotNull(TEXT("Inner level instance placed in the outer level"),
				CreateLoadedLevelInstance(InnerPath, TEXT("MatrixInnerLI"), FTransform(), Case.Behavior())))
			{
				return;
			}
			Les()->SaveCurrentLevel();
			PlacedPath = OuterPath;
		}
		if (!TestTrue(TEXT("Two placements created"), PlaceLevelInstances(PlacedPath, WorkingPath, 2, Case.bMainWorldPartition, Case.Behavior())))
		{
			return;
		}

		// Everything loaded.
		FActorSearchFilter Filter;
		Filter.Name = ActorName;
		const TArray<FActorDesc> LoadedCopies = ULevelToolset::FindActors(Filter);
		TMap<FGuid, FParentExpectation> Expected;
		if (!TestEqual(TEXT("One copy per placement"), LoadedCopies.Num(), 2) || !RecordParents(Case, LoadedCopies, Expected))
		{
			return;
		}
		for (const FActorDesc& Desc : LoadedCopies)
		{
			CheckParents(Case, Desc, Expected[Desc.InstanceGuid], /*bResolvable=*/true, TEXT("Loaded"));
		}
		if (Case.bAssetWorldPartition)
		{
			CheckConstructedParents();
		}

		ALevelInstance* SecondPlacement = nullptr;
		for (TActorIterator<ALevelInstance> It(EditorWorld()); It; ++It)
		{
			if (It->GetActorLabel() == TEXT("PlacedLI1"))
			{
				SecondPlacement = *It;
			}
		}
		if (!SecondPlacement)
		{
			AddError(TEXT("Second placement not found."));
			return;
		}

		// One placement unloaded, in the same world as the loaded one.
		UnloadLevelInstanceThen(SecondPlacement, [this, Case, Filter, LoadedCopies, Expected, WorkingPath]()
		{
			// An unloaded copy is described only in a World Partition world with embedded level instances, whether
			// they reference World Partition levels or regular ones, which embed their actor descriptors.
			const bool bUnloadedCopyDescribed = Case.bUnloadedContentsDescribed();
			const TArray<FActorDesc> Fresh = ULevelToolset::FindActors(Filter);
			TestEqual(TEXT("Copies found with one placement unloaded"), Fresh.Num(), bUnloadedCopyDescribed ? 2 : 1);
			for (const FActorDesc& Desc : Fresh)
			{
				const FParentExpectation* Known = Expected.Find(Desc.InstanceGuid);
				if (!Known)
				{
					AddError(TEXT("A found copy is not one of the placed ones."));
					continue;
				}
				CheckParents(Case, Desc, *Known, /*bResolvable=*/true, TEXT("Fresh descriptor"));
			}

			// Descriptors captured while loaded, used after their level instance has unloaded. A nested parent unloads
			// with its outer level instance, so only a descriptor can still describe it.
			for (const FActorDesc& Desc : LoadedCopies)
			{
				const bool bLoaded = IsActorLoaded(Desc.InstanceGuid);
				const bool bResolvable = bLoaded || !Case.bNested || bUnloadedCopyDescribed;
				CheckParents(Case, Desc, Expected[Desc.InstanceGuid], bResolvable,
					bLoaded ? TEXT("Stale descriptor of a loaded copy") : TEXT("Stale descriptor of an unloaded copy"));
			}
			if (!Case.bMainWorldPartition)
			{
				return;
			}

			// Reopening a World Partition world unloads the level instance actors too, so only their own
			// descriptors can describe them.
			SpawnedActors.Reset();
			Les()->SaveCurrentLevel();
			if (!OriginalLevel.IsEmpty())
			{
				Les()->LoadLevel(OriginalLevel);
			}
			Les()->LoadLevel(WorkingPath);
			WaitForAllThen({}, [this, Case, LoadedCopies, Expected]()
			{
				int32 Unloaded = 0;
				for (const FActorDesc& Desc : LoadedCopies)
				{
					const bool bLoaded = IsActorLoaded(Desc.InstanceGuid);
					Unloaded += bLoaded ? 0 : 1;
					// The placed level instances have descriptors in the world, whether or not they stream their levels, so
					// their actors can always be described. A nested one has a descriptor only if its outer level
					// instance embeds its actors.
					const bool bResolvable = bLoaded || !Case.bNested || !Case.bLevelStreaming;
					CheckParents(Case, Desc, Expected[Desc.InstanceGuid], bResolvable,
						bLoaded ? TEXT("After reopening, copy still loaded") : TEXT("After reopening, level instance actor unloaded"));
				}
				TestTrue(TEXT("At least one copy is unloaded after reopening the world"), Unloaded > 0);
			});
		});
	}

END_DEFINE_SPEC(FLevelToolsetSpec)

void FLevelToolsetSpec::Define()
{
	using namespace UE::EditorToolset::Testing;

	BeforeEach([this]()
	{
		OriginalLevel = ULevelToolset::GetCurrentLevel();
	});

	AfterEach([this]()
	{
		for (const TStrongObjectPtr<AActor>& Actor : SpawnedActors)
		{
			if (Actor.IsValid())
			{
				Actor->Destroy();
			}
		}
		SpawnedActors.Reset();

		if (!OriginalLevel.IsEmpty() && ULevelToolset::GetCurrentLevel() != OriginalLevel)
		{
			if (FPackageName::IsTempPackage(OriginalLevel))
			{
				// An editor that started without a startup map (or any unsaved level) has a /Temp/
				// level, which has no file to load back. Open a new blank map instead, so the test's
				// level is still unloaded and the next test starts in a plain level.
				UEditorLoadingAndSavingUtils::NewBlankMap(/*bSaveExistingMap=*/false);
			}
			else
			{
				Les()->LoadLevel(OriginalLevel, ELevelEditorUnsavedChangesPolicy::Discard);
			}
		}

		UEditorAssetSubsystem* AssetSubsystem = UE::ToolsetRegistry::GetEditorAssetSubsystem();
		for (const FString& AssetPath : GameAssetsToDelete)
		{
			if (AssetSubsystem->DoesAssetExist(AssetPath))
			{
				AssetSubsystem->DeleteAsset(AssetPath);
			}
		}
		GameAssetsToDelete.Reset();
	});

	BeforeAll([this]()
	{
		Sandbox = MakeUnique<FLevelToolsetTestSandbox>();
	});

	AfterAll([this]()
	{
		Sandbox.Reset();
	});

	Describe(TEXT("GetActorAssetPath"), [this]()
	{
		It(TEXT("returns the containing level's package path for a plain (non-external) actor"), [this]()
		{
			AActor* Actor = SpawnTestActor();
			if (TestNotNull(TEXT("Actor spawned"), Actor))
			{
				const FString Path = ULevelToolset::GetActorAssetPath(Actor);
				TestEqual(TEXT("Matches the actor's own package"), Path, Actor->GetPackage()->GetPathName());
			}
		});
	});

	Describe(TEXT("GetLevelInstanceLevel"), [this]()
	{
		It(TEXT("returns the level a loaded level instance places"), [this]()
		{
			const FString SubLevelPath = Sandbox->Folder() + TEXT("/") + FTestAssetSandbox::UniqueName(TEXT("LevelSub"));
			const FString WorkingLevelPath = Sandbox->Folder() + TEXT("/") + FTestAssetSandbox::UniqueName(TEXT("LevelWorking"));
			Les()->NewLevel(SubLevelPath);
			Les()->NewLevel(WorkingLevelPath);
			ALevelInstance* LevelInstance = CreateLoadedLevelInstance(SubLevelPath, TEXT("LevelLI"), FTransform());
			if (!TestNotNull(TEXT("Level instance created"), LevelInstance))
			{
				return;
			}
			SpawnedActors.Add(TStrongObjectPtr<AActor>(LevelInstance));

			FActorSearchFilter Filter;
			Filter.Name = TEXT("LevelLI");
			const TArray<FActorDesc> Descs = ULevelToolset::FindActors(Filter);
			const FActorDesc* Desc = Descs.FindByPredicate([LevelInstance](const FActorDesc& Candidate)
			{
				return Candidate.InstanceGuid == LevelInstance->GetActorInstanceGuid();
			});
			if (TestNotNull(TEXT("Level instance found"), Desc))
			{
				TestEqual(TEXT("The level instance's level"), ULevelToolset::GetLevelInstanceLevel(*Desc), SubLevelPath);
			}
		});

		It(TEXT("returns the level a level instance saved in another level places"), [this]()
		{
			const FString SourcePath = Sandbox->Folder() + TEXT("/LevelOfSavedSource");
			const FString WorkingPath = Sandbox->Folder() + TEXT("/LevelOfSavedWorking");
			if (!TestTrue(TEXT("Source level saved"), CreateSavedWPLevelWithActor(SourcePath, TEXT("SavedInner")))
				|| !TestTrue(TEXT("Level instance placed"), PlaceLevelInstances(SourcePath, WorkingPath, 1)))
			{
				return;
			}
			// Another level is open, so the level instance is neither loaded nor in the editor world. The spec's
			// references to the level instance would keep the closed world alive.
			SpawnedActors.Reset();
			Les()->NewLevel(Sandbox->Folder() + TEXT("/") + FTestAssetSandbox::UniqueName(TEXT("LevelOfSavedOther")));

			FActorSearchFilter Filter;
			Filter.LevelPackage = WorkingPath;
			const TArray<FActorDesc> Descs = ULevelToolset::FindActors(Filter);
			const FActorDesc* Placed = Descs.FindByPredicate(
				[](const FActorDesc& Desc) { return Desc.Label == FName(TEXT("PlacedLI0")); });
			if (TestNotNull(TEXT("Level instance found"), Placed))
			{
				TestEqual(TEXT("Places the source level"), ULevelToolset::GetLevelInstanceLevel(*Placed), SourcePath);
			}
		});

		It(TEXT("returns the level an unloaded level instance in the open level places"), [this]()
		{
			// Loading or unloading actors through a loader adapter can log this environment-specific, non-fatal error
			AddExpectedErrorPlain(TEXT("Failed to open database"), EAutomationExpectedErrorFlags::Contains, -1);
			const FString SubLevelPath = Sandbox->Folder() + TEXT("/") + FTestAssetSandbox::UniqueName(TEXT("UnloadedLevelSub"));
			const FString WorkingLevelPath = Sandbox->Folder() + TEXT("/") + FTestAssetSandbox::UniqueName(TEXT("UnloadedLevelWorking"));
			const FString Label = FTestAssetSandbox::UniqueName(TEXT("UnloadedLevelLI"));
			if (!TestTrue(TEXT("Sub-level saved"), CreateSavedWPLevelWithActor(SubLevelPath, TEXT("UnloadedLevelInner"))))
			{
				return;
			}
			Les()->NewLevel(WorkingLevelPath, /*bWorldPartition=*/true);
			// Far from the origin, so editor streaming doesn't keep the level instance actor loaded
			ALevelInstance* LevelInstance = CreateLoadedLevelInstance(SubLevelPath, Label, FTransform(FVector(5000000, 5000000, 0)));
			if (!TestNotNull(TEXT("Level instance created"), LevelInstance))
			{
				return;
			}
			SpawnedActors.Add(TStrongObjectPtr<AActor>(LevelInstance));
			Les()->SaveCurrentLevel();

			// Reopening a World Partition world leaves an actor this far from the origin unloaded. The spec's reference
			// would keep the level instance actor alive.
			const FGuid InstanceGuid = LevelInstance->GetActorInstanceGuid();
			SpawnedActors.Reset();
			Les()->LoadLevel(SubLevelPath);
			Les()->LoadLevel(WorkingLevelPath);
			WaitForAllThen({}, [this, Label, SubLevelPath, InstanceGuid]()
			{
				if (IsActorLoaded(InstanceGuid))
				{
					AddWarning(TEXT("Skipped: WP editor streaming kept the level instance actor loaded; cannot exercise the unloaded path."));
					return;
				}
				FActorSearchFilter Filter;
				Filter.Name = Label;

				// Only the editor world's descriptor describes the level instance now, since its actor is unloaded
				const TArray<FActorDesc> Unloaded = ULevelToolset::FindActors(Filter);
				if (TestEqual(TEXT("Unloaded level instance found through its descriptor"), Unloaded.Num(), 1))
				{
					TestEqual(TEXT("Places the sub-level"), ULevelToolset::GetLevelInstanceLevel(Unloaded[0]), SubLevelPath);
				}
			});
		});

		It(TEXT("returns the level an unloaded level instance that streams its level places"), [this]()
		{
			// Loading or unloading actors through a loader adapter can log this environment-specific, non-fatal error
			AddExpectedErrorPlain(TEXT("Failed to open database"), EAutomationExpectedErrorFlags::Contains, -1);
			const FString SubLevelPath = Sandbox->Folder() + TEXT("/") + FTestAssetSandbox::UniqueName(TEXT("StreamedLevelSub"));
			const FString WorkingLevelPath = Sandbox->Folder() + TEXT("/") + FTestAssetSandbox::UniqueName(TEXT("StreamedLevelWorking"));
			const FString Label = FTestAssetSandbox::UniqueName(TEXT("StreamedLevelLI"));
			if (!TestTrue(TEXT("Sub-level saved"), CreateSavedWPLevelWithActor(SubLevelPath, TEXT("StreamedLevelInner"))))
			{
				return;
			}
			Les()->NewLevel(WorkingLevelPath, /*bWorldPartition=*/true);
			// Far from the origin, so editor streaming doesn't keep the level instance actor loaded. Streaming its level
			// leaves it without a child container, so only its own descriptor in the editor world names its level.
			ALevelInstance* LevelInstance = CreateLoadedLevelInstance(SubLevelPath, Label, FTransform(FVector(5000000, 5000000, 0)),
				ELevelInstanceRuntimeBehavior::LevelStreaming);
			if (!TestNotNull(TEXT("Level instance created"), LevelInstance))
			{
				return;
			}
			SpawnedActors.Add(TStrongObjectPtr<AActor>(LevelInstance));
			Les()->SaveCurrentLevel();

			// Reopening a World Partition world leaves an actor this far from the origin unloaded. The spec's reference
			// would keep the level instance actor alive.
			const FGuid InstanceGuid = LevelInstance->GetActorInstanceGuid();
			SpawnedActors.Reset();
			Les()->LoadLevel(SubLevelPath);
			Les()->LoadLevel(WorkingLevelPath);
			WaitForAllThen({}, [this, Label, SubLevelPath, InstanceGuid]()
			{
				if (IsActorLoaded(InstanceGuid))
				{
					AddWarning(TEXT("Skipped: WP editor streaming kept the level instance actor loaded; cannot exercise the unloaded path."));
					return;
				}
				FActorSearchFilter Filter;
				Filter.Name = Label;

				const TArray<FActorDesc> Unloaded = ULevelToolset::FindActors(Filter);
				if (!TestEqual(TEXT("Unloaded level instance found through its descriptor"), Unloaded.Num(), 1))
				{
					return;
				}
				TestEqual(TEXT("Places the sub-level"), ULevelToolset::GetLevelInstanceLevel(Unloaded[0]), SubLevelPath);
				// Without a package, the asset registry can't find the saved descriptor, so the editor world's must answer.
				FActorDesc WithoutPackage = Unloaded[0];
				WithoutPackage.ActorPackage = NAME_None;
				TestEqual(TEXT("Places the sub-level without a package"), ULevelToolset::GetLevelInstanceLevel(WithoutPackage), SubLevelPath);
			});
		});

		It(TEXT("raises for an actor that isn't a level instance"), [this]()
		{
			FActorDesc Plain;
			Plain.NativeClass = AActor::StaticClass();
			Plain.Label = FName(TEXT("Plain"));
			const FString Error = CaptureError([&Plain]() { ULevelToolset::GetLevelInstanceLevel(Plain); });
			TestTrue(TEXT("Raised"), Error.Contains(TEXT("not a level instance")));
		});
	});

	Describe(TEXT("FindActors in a saved level"), [this]()
	{
		It(TEXT("lists the level's own saved actors, not those of the levels it places"), [this]()
		{
			const FString SourcePath = Sandbox->Folder() + TEXT("/SavedActorsSource");
			const FString WorkingPath = Sandbox->Folder() + TEXT("/SavedActorsWorking");
			if (!TestTrue(TEXT("Source level saved"), CreateSavedWPLevelWithActor(SourcePath, TEXT("SavedInner")))
				|| !TestTrue(TEXT("Level instance placed"), PlaceLevelInstances(SourcePath, WorkingPath, 1)))
			{
				return;
			}

			FActorSearchFilter SourceFilter;
			SourceFilter.LevelPackage = SourcePath;
			const TArray<FActorDesc> SourceActors = ULevelToolset::FindActors(SourceFilter);
			const FActorDesc* Inner = SourceActors.FindByPredicate(
				[](const FActorDesc& Desc) { return Desc.Label == FName(TEXT("SavedInner")); });
			if (TestNotNull(TEXT("Source actor listed"), Inner))
			{
				TestTrue(TEXT("Has a guid"), Inner->Guid.IsValid());
				TestFalse(TEXT("Not editor-only"), Inner->bActorIsEditorOnly);
				TestTrue(TEXT("Saved in an actor package"), Inner->ActorPackage.ToString().Contains(TEXT("__ExternalActors__")));
				TestTrue(TEXT("Not inside a level instance"),
					Inner->ParentInstanceGuid.IsSet() && !Inner->ParentInstanceGuid.GetValue().IsValid());
			}

			FActorSearchFilter WorkingFilter;
			WorkingFilter.LevelPackage = WorkingPath;
			const TArray<FActorDesc> WorkingActors = ULevelToolset::FindActors(WorkingFilter);
			TestTrue(TEXT("Lists the level instance"), WorkingActors.ContainsByPredicate(
				[](const FActorDesc& Desc) { return Desc.Label == FName(TEXT("PlacedLI0")); }));
			TestFalse(TEXT("Leaves out the level instance's own actors"), WorkingActors.ContainsByPredicate(
				[](const FActorDesc& Desc) { return Desc.Label == FName(TEXT("SavedInner")); }));

			FActorSearchFilter NamedFilter = SourceFilter;
			NamedFilter.Name = TEXT("NoActorHasThisName");
			TestTrue(TEXT("Applies the other descriptor filters"), ULevelToolset::FindActors(NamedFilter).IsEmpty());
		});

		It(TEXT("lists the same actors for the level's object path as for its package path"), [this]()
		{
			const FString LevelPath = Sandbox->Folder() + TEXT("/SavedActorsObjectPath");
			if (!TestTrue(TEXT("Level saved"), CreateSavedWPLevelWithActor(LevelPath, TEXT("SavedByObjectPath"))))
			{
				return;
			}

			FActorSearchFilter PackageFilter;
			PackageFilter.LevelPackage = LevelPath;
			FActorSearchFilter ObjectFilter;
			ObjectFilter.LevelPackage = LevelPath + TEXT(".") + FPackageName::GetShortName(LevelPath);
			TSet<FGuid> PackageGuids;
			for (const FActorDesc& Desc : ULevelToolset::FindActors(PackageFilter))
			{
				PackageGuids.Add(Desc.Guid);
			}
			TSet<FGuid> ObjectGuids;
			for (const FActorDesc& Desc : ULevelToolset::FindActors(ObjectFilter))
			{
				ObjectGuids.Add(Desc.Guid);
			}
			TestFalse(TEXT("The package path lists actors"), PackageGuids.IsEmpty());
			TestTrue(TEXT("Same actors"),
				PackageGuids.Num() == ObjectGuids.Num() && PackageGuids.Includes(ObjectGuids));
		});

		It(TEXT("raises as not a saved level when the level sits in a hidden folder"), [this]()
		{
			const FString Folder = Sandbox->UniqueSubfolder(TEXT("HiddenSavedLevel"));
			const FString LevelPath = Folder / TEXT("HiddenSavedLevel");
			if (!TestTrue(TEXT("Level saved"), CreateSavedWPLevelWithActor(LevelPath, TEXT("SavedInHiddenFolder"))))
			{
				return;
			}
			FActorSearchFilter Filter;
			Filter.LevelPackage = LevelPath;
			TestFalse(TEXT("Visible before hiding"), ULevelToolset::FindActors(Filter).IsEmpty());
			FScopedHiddenFolder HiddenFolder(Folder);
			const FString Error = CaptureError([&Filter]() { ULevelToolset::FindActors(Filter); });
			TestTrue(TEXT("Raises as not a saved level"), Error.Contains(TEXT("isn't a saved level")));
		});

		It(TEXT("raises for a level that isn't saved"), [this]()
		{
			FActorSearchFilter Filter;
			Filter.LevelPackage = TEXT("/Game/LevelToolsetSpecNoSuchLevel");
			const FString Error = CaptureError([&Filter]() { ULevelToolset::FindActors(Filter); });
			TestTrue(TEXT("Raised"), Error.Contains(TEXT("isn't a saved level")));
		});

		It(TEXT("raises for a saved package that isn't a level using external actors"), [this]()
		{
			const FString CubePackage = TEXT("/Engine/BasicShapes/Cube");
			if (!FPackageName::DoesPackageExist(CubePackage))
			{
				AddInfo(TEXT("Skipped: /Engine/BasicShapes/Cube not found."));
				return;
			}
			FActorSearchFilter Filter;
			Filter.LevelPackage = CubePackage;
			const FString Error = CaptureError([&Filter]() { ULevelToolset::FindActors(Filter); });
			TestTrue(TEXT("Raised"), Error.Contains(TEXT("isn't a saved level that uses external actors")));
		});

		It(TEXT("raises when combined with a filter that needs loaded actors"), [this]()
		{
			FActorSearchFilter Filter;
			Filter.LevelPackage = TEXT("/Game/LevelToolsetSpecNoSuchLevel");
			Filter.Tag = TEXT("SomeTag");
			const FString Error = CaptureError([&Filter]() { ULevelToolset::FindActors(Filter); });
			TestTrue(TEXT("Raised"), Error.Contains(TEXT("can't be combined")));

			FActorSearchFilter LoadedOnlyFilter;
			LoadedOnlyFilter.LevelPackage = TEXT("/Game/LevelToolsetSpecNoSuchLevel");
			LoadedOnlyFilter.bLoadedOnly = true;
			const FString LoadedOnlyError = CaptureError([&LoadedOnlyFilter]() { ULevelToolset::FindActors(LoadedOnlyFilter); });
			TestTrue(TEXT("Raised with bLoadedOnly"), LoadedOnlyError.Contains(TEXT("can't be combined")));

			FActorSearchFilter CollisionFilter;
			CollisionFilter.LevelPackage = TEXT("/Game/LevelToolsetSpecNoSuchLevel");
			CollisionFilter.CollisionChannels = ULevelToolset::GetCollisionChannels();
			const FString CollisionError = CaptureError([&CollisionFilter]() { ULevelToolset::FindActors(CollisionFilter); });
			TestTrue(TEXT("Raised with CollisionChannels"), CollisionError.Contains(TEXT("can't be combined")));

			AActor* Root = SpawnTestActor();
			if (!TestNotNull(TEXT("Root spawned"), Root))
			{
				return;
			}
			FActorSearchFilter RootFilter;
			RootFilter.LevelPackage = TEXT("/Game/LevelToolsetSpecNoSuchLevel");
			RootFilter.Root = Root;
			const FString RootError = CaptureError([&RootFilter]() { ULevelToolset::FindActors(RootFilter); });
			TestTrue(TEXT("Raised with Root"), RootError.Contains(TEXT("can't be combined")));
		});

		It(TEXT("raises as not a saved level for a path of NAME_SIZE characters or more"), [this]()
		{
			FActorSearchFilter Filter;
			Filter.LevelPackage = TEXT("/Game/") + FString::ChrN(NAME_SIZE, TEXT('a'));
			const FString Error = CaptureError([&Filter]() { ULevelToolset::FindActors(Filter); });
			TestTrue(TEXT("Raised"), Error.Contains(TEXT("isn't a saved level")));
		});
	});

	Describe(TEXT("Diff"), [this]()
	{
		It(TEXT("diffing a scene against itself is empty"), [this]()
		{
			const FString Path = Sandbox->Folder() + TEXT("/DiffSelf");
			AActor* Actor = CreateStandaloneActorPackage(Path);
			if (TestNotNull(TEXT("Actor created"), Actor))
			{
				TestEqual(TEXT("Empty diff"), ULevelToolset::Diff(Path, Path), FString());
			}
		});

		It(TEXT("diff is exact text naming the changed property when a mesh differs"), [this]()
		{
			// Mirrors the deleted Python test_scene.py's
			// test_diff_loads_scenes_and_diffs_contained_actors: two single-actor scene paths
			// resolve to actors whose components differ. ULevelToolset::Diff loads each path via
			// LoadSceneActor and delegates straight to UE::EditorToolset::DiffActors - the same
			// underlying canonicalization ActorToolsetTest.cpp's own exact-text mesh-diff test
			// exercises directly - so PathA (old, no mesh) vs PathB (new, has a mesh) should
			// produce the identical diff shape for the same property.
			const FString PathA = Sandbox->Folder() + TEXT("/DiffA");
			const FString PathB = Sandbox->Folder() + TEXT("/DiffB");
			AActor* ActorA = CreateStandaloneActorPackage(PathA);
			AActor* ActorB = CreateStandaloneActorPackage(PathB);
			if (!TestNotNull(TEXT("ActorA created"), ActorA) || !TestNotNull(TEXT("ActorB created"), ActorB))
			{
				return;
			}
			UStaticMesh* Cube = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cube.Cube"));
			if (!Cube)
			{
				AddInfo(TEXT("Skipped: /Engine/BasicShapes/Cube not found."));
				return;
			}
			CastChecked<AStaticMeshActor>(ActorB)->GetStaticMeshComponent()->SetStaticMesh(Cube);
			const FString Diff = ULevelToolset::Diff(PathA, PathB);

			// Exact-text regression test for DiffString's real output shape (a "~ [ old | new ]"
			// header followed by a left/annotation/right triplet), the same shape
			// ActorToolsetTest.cpp's own mesh-diff test asserts. NormalizeDiffForComparison strips
			// the platform line-terminator's '\r' from both sides before comparing.
			// ExpectedLeft, ExpectedAnnotations, and ExpectedRight must all be the same length,
			// since DiffString pads all three rows of a triplet equally.
			const FString ExpectedLeft = FString::ChrN(26, TEXT(' '))
				+ TEXT("\"staticMesh\": \"{\\\"staticMesh\\\":   null   }\",")
				+ FString::ChrN(37, TEXT(' '));
			const FString ExpectedAnnotations = FString::ChrN(54, TEXT(' '))
				+ FString::ChrN(19, TEXT('~')) + FString::ChrN(34, TEXT('v'));
			const FString ExpectedRight = FString::ChrN(26, TEXT(' '))
				+ TEXT("\"staticMesh\": \"{\\\"staticMesh\\\":{\\\"refPath\\\":\\\"/Engine/BasicShapes/Cube.Cube\\\"}}\",");
			const FString Expected = TEXT("~ [ LINE | LINE ]\n")
				+ ExpectedLeft + TEXT("\n") + ExpectedAnnotations + TEXT("\n") + ExpectedRight + TEXT("\n");

			TestEqual(TEXT("Exact diff text (line numbers normalized, '\\r' stripped for cross-platform stability)"),
				NormalizeDiffForComparison(Diff), Expected);
		});

		It(TEXT("rejects a level (World) path - level diff is not yet supported"), [this]()
		{
			// A saved level of the test's own: the level the editor has open may be an unsaved /Temp/ one,
			// which is not an asset at all.
			const FString LevelPath = Sandbox->Folder() + TEXT("/DiffLevel");
			if (!TestTrue(TEXT("Level created"), Les()->NewLevel(LevelPath)))
			{
				return;
			}
			const FString Error = CaptureError([&]() { ULevelToolset::Diff(LevelPath, LevelPath); });
			TestTrue(TEXT("Raises"), Error.Contains(TEXT("level")) || Error.Contains(TEXT("World")));
		});

		It(TEXT("raises when a path does not resolve to any asset"), [this]()
		{
			const FString Error = CaptureError([&]() { ULevelToolset::Diff(TEXT("/Game/DoesNotExist_LevelToolsetTest"), TEXT("/Game/DoesNotExist_LevelToolsetTest")); });
			TestTrue(TEXT("Raises"), !Error.IsEmpty());
		});

		It(TEXT("raises as missing when a scene asset sits in a hidden folder"), [this]()
		{
			const FString Folder = Sandbox->UniqueSubfolder(TEXT("HiddenScene"));
			const FString Path = Folder / TEXT("HiddenScene");
			if (!TestNotNull(TEXT("Actor created"), CreateStandaloneActorPackage(Path)))
			{
				return;
			}
			TestEqual(TEXT("Visible before hiding"), ULevelToolset::Diff(Path, Path), FString());
			FScopedHiddenFolder HiddenFolder(Folder);
			const FString Error = CaptureError([&Path]() { ULevelToolset::Diff(Path, Path); });
			TestTrue(TEXT("Raises as missing"), Error.Contains(TEXT("Could not load scene asset")));
		});
	});

	Describe(TEXT("AddToSceneFromClass/AddToSceneFromAsset/RemoveFromScene"), [this]()
	{
		It(TEXT("sets the label and world-space location"), [this]()
		{
			const FTransform Transform(FVector(1, 2, 3));
			AActor* Actor = ULevelToolset::AddToSceneFromClass(AActor::StaticClass(), TEXT("CreateTest"), Transform);
			if (TestNotNull(TEXT("Actor created"), Actor))
			{
				SpawnedActors.Add(TStrongObjectPtr<AActor>(Actor));
				TestEqual(TEXT("Label matches"), Actor->GetActorLabel(), FString(TEXT("CreateTest")));
				TestEqual(TEXT("Location matches"), Actor->GetActorLocation(), Transform.GetTranslation());
			}
		});

		It(TEXT("child transform is applied relative to a parent's world transform (translation)"), [this]()
		{
			const FVector ParentPos(100, 200, 300);
			const FVector ChildOffset(10, 0, 0);
			AActor* Parent = ULevelToolset::AddToSceneFromClass(AActor::StaticClass(), TEXT("Parent"), FTransform(ParentPos));
			if (!TestNotNull(TEXT("Parent created"), Parent))
			{
				return;
			}
			SpawnedActors.Add(TStrongObjectPtr<AActor>(Parent));
			AActor* Child = ULevelToolset::AddToSceneFromClass(AActor::StaticClass(), TEXT("Child"), FTransform(ChildOffset), Parent);
			if (TestNotNull(TEXT("Child created"), Child))
			{
				SpawnedActors.Add(TStrongObjectPtr<AActor>(Child));
				const FVector Expected = ParentPos + ChildOffset;
				TestTrue(TEXT("Child world location matches"), Child->GetActorLocation().Equals(Expected, 0.1));
			}
		});

		It(TEXT("child transform accounts for the parent's rotation"), [this]()
		{
			const FVector ParentPos(100, 200, 300);
			const FRotator ParentRot(0, 90, 0);
			const FVector ChildOffset(10, 0, 0);
			AActor* Parent = ULevelToolset::AddToSceneFromClass(AActor::StaticClass(), TEXT("RotParent"), FTransform(ParentRot, ParentPos));
			if (!TestNotNull(TEXT("Parent created"), Parent))
			{
				return;
			}
			SpawnedActors.Add(TStrongObjectPtr<AActor>(Parent));
			AActor* Child = ULevelToolset::AddToSceneFromClass(AActor::StaticClass(), TEXT("RotChild"), FTransform(ChildOffset), Parent);
			if (TestNotNull(TEXT("Child created"), Child))
			{
				SpawnedActors.Add(TStrongObjectPtr<AActor>(Child));
				// Local +X rotated 90 deg yaw becomes world +Y.
				const FVector Expected = ParentPos + FVector(0, 10, 0);
				TestTrue(TEXT("Child world location matches"), Child->GetActorLocation().Equals(Expected, 0.1));
				TestTrue(TEXT("Child inherits parent's world rotation"),
					Child->GetActorRotation().Equals(ParentRot, 0.1));
			}
		});

		It(TEXT("AddToSceneFromAsset creates an actor from a loadable asset path"), [this]()
		{
			AActor* Actor = ULevelToolset::AddToSceneFromAsset(TEXT("/Engine/BasicShapes/Cube"), TEXT("AssetPathTest"), FTransform());
			if (TestNotNull(TEXT("Actor created"), Actor))
			{
				SpawnedActors.Add(TStrongObjectPtr<AActor>(Actor));
				TestEqual(TEXT("Label matches"), Actor->GetActorLabel(), FString(TEXT("AssetPathTest")));
			}
		});

		It(TEXT("AddToSceneFromAsset raises for a path that does not resolve"), [this]()
		{
			const FString Error = CaptureError([&]()
			{
				ULevelToolset::AddToSceneFromAsset(TEXT("/Game/DoesNotExist_LevelToolsetTest"), TEXT("x"), FTransform());
			});
			TestTrue(TEXT("Raises"), Error.Contains(TEXT("Could not load")));
		});

		It(TEXT("RemoveFromScene destroys the actor and returns true"), [this]()
		{
			AActor* Actor = SpawnTestActor();
			if (TestNotNull(TEXT("Actor spawned"), Actor))
			{
				TestTrue(TEXT("Removed"), ULevelToolset::RemoveFromScene(Actor));
				TestFalse(TEXT("No longer valid"), IsValid(Actor));
				SpawnedActors.Reset(); // Already destroyed; AfterEach must not double-destroy it.
			}
		});

		It(TEXT("singleton guard rejects a second DirectionalLight and clears once removed"), [this]()
		{
			// The ambient automation test map may already contain a DirectionalLight, so don't
			// assume a clean slate: reuse whatever already exists as the "one instance" precondition,
			// and only create (and later clean up) a new one if the map genuinely has none.
			FActorSearchFilter ExistingFilter;
			ExistingFilter.ActorType = ADirectionalLight::StaticClass();
			const TArray<FActorDesc> ExistingLights = ULevelToolset::FindActors(ExistingFilter);
			if (ExistingLights.IsEmpty())
			{
				AActor* First = ULevelToolset::AddToSceneFromClass(ADirectionalLight::StaticClass(), TEXT("FirstSun"), FTransform());
				if (!TestNotNull(TEXT("First sun created"), First))
				{
					return;
				}
				SpawnedActors.Add(TStrongObjectPtr<AActor>(First));
			}

			const FString Error = CaptureError([&]()
			{
				ULevelToolset::AddToSceneFromClass(ADirectionalLight::StaticClass(), TEXT("SecondSun"), FTransform());
			});
			TestTrue(TEXT("Raises for a duplicate singleton"), Error.Contains(TEXT("singleton")));

			AActor* Forced = ULevelToolset::AddToSceneFromClass(
				ADirectionalLight::StaticClass(), TEXT("ForcedSun"), FTransform(), nullptr, false, /*bAllowSingletonDuplicate=*/true);
			if (TestNotNull(TEXT("Forced duplicate created"), Forced))
			{
				SpawnedActors.Add(TStrongObjectPtr<AActor>(Forced));
			}
		});

		It(TEXT("singleton guard also applies to AddToSceneFromAsset, via a Blueprint that derives from a singleton class"), [this]()
		{
			// Reuse whatever DirectionalLight already exists as the "one instance" precondition,
			// same approach as the class-spawn singleton test above.
			FActorSearchFilter ExistingFilter;
			ExistingFilter.ActorType = ADirectionalLight::StaticClass();
			const TArray<FActorDesc> ExistingLights = ULevelToolset::FindActors(ExistingFilter);
			if (ExistingLights.IsEmpty())
			{
				AActor* First = ULevelToolset::AddToSceneFromClass(ADirectionalLight::StaticClass(), TEXT("AssetSingletonSun"), FTransform());
				if (!TestNotNull(TEXT("First sun created"), First))
				{
					return;
				}
				SpawnedActors.Add(TStrongObjectPtr<AActor>(First));
			}

			UBlueprint* Bp = UBlueprintEditorLibrary::CreateBlueprintAssetWithParent(Sandbox->Folder() / TEXT("SingletonSunBp"), ADirectionalLight::StaticClass());
			if (!TestNotNull(TEXT("Blueprint created"), Bp))
			{
				return;
			}
			const FString BpPath = Bp->GetPathName();
			const FString Error = CaptureError([&]()
			{
				ULevelToolset::AddToSceneFromAsset(BpPath, TEXT("DupBpSun"), FTransform());
			});
			TestTrue(TEXT("Raises for a duplicate singleton spawned from an asset"), Error.Contains(TEXT("singleton")));
		});

		It(TEXT("singleton guard also applies to AddToSceneFromAsset, via a native class path"), [this]()
		{
			FActorSearchFilter ExistingFilter;
			ExistingFilter.ActorType = ADirectionalLight::StaticClass();
			const TArray<FActorDesc> ExistingLights = ULevelToolset::FindActors(ExistingFilter);
			if (ExistingLights.IsEmpty())
			{
				AActor* First = ULevelToolset::AddToSceneFromClass(ADirectionalLight::StaticClass(), TEXT("ClassPathSingletonSun"), FTransform());
				if (!TestNotNull(TEXT("First sun created"), First))
				{
					return;
				}
				SpawnedActors.Add(TStrongObjectPtr<AActor>(First));
			}

			const FString Error = CaptureError([&]()
			{
				ULevelToolset::AddToSceneFromAsset(TEXT("/Script/Engine.DirectionalLight"), TEXT("DupClassPathSun"), FTransform());
			});
			TestTrue(TEXT("Raises for a duplicate singleton spawned from a native class path"), Error.Contains(TEXT("singleton")));
		});

		It(TEXT("allows unlimited duplicates of a non-singleton class"), [this]()
		{
			AActor* First = ULevelToolset::AddToSceneFromClass(AStaticMeshActor::StaticClass(), TEXT("Mesh1"), FTransform());
			AActor* Second = ULevelToolset::AddToSceneFromClass(AStaticMeshActor::StaticClass(), TEXT("Mesh2"), FTransform());
			if (TestNotNull(TEXT("First created"), First) && TestNotNull(TEXT("Second created"), Second))
			{
				SpawnedActors.Add(TStrongObjectPtr<AActor>(First));
				SpawnedActors.Add(TStrongObjectPtr<AActor>(Second));
				TestNotEqual(TEXT("Distinct actors"), First->GetPathName(), Second->GetPathName());
			}
		});

		It(TEXT("AddToSceneFromAsset accepts the package path, the object path and the virtual path of one asset"), [this]()
		{
			const FString PackagePath = TEXT("/Engine/BasicShapes/Cube");
			for (const FString& Path : { PackagePath, PackagePath + TEXT(".Cube"), UToolsetLibrary::ConvertToVirtualPath(PackagePath) })
			{
				AActor* Actor = ULevelToolset::AddToSceneFromAsset(Path, TEXT("CubeByPath"), FTransform());
				if (TestNotNull(*FString::Printf(TEXT("Placed from %s"), *Path), Actor))
				{
					SpawnedActors.Add(TStrongObjectPtr<AActor>(Actor));
					TestTrue(TEXT("Is a StaticMeshActor"), Actor->IsA<AStaticMeshActor>());
				}
			}
		});

		It(TEXT("AddToSceneFromAsset refuses an asset in a hidden folder the same way as a missing one"), [this]()
		{
			// A fixture in its own sandbox folder: IsAssetVisible accepts an asset whose folder is hidden when one of its
			// Content Browser aliases is not, and UEFN aliases /Engine/BasicShapes/Cube under /All/<Game>/Meshes/BasicShapes.
			const FString Folder = Sandbox->UniqueSubfolder(TEXT("HiddenAsset"));
			UBlueprint* Blueprint = UBlueprintEditorLibrary::CreateBlueprintAssetWithParent(Folder / TEXT("HiddenAsset"), AActor::StaticClass());
			if (!TestNotNull(TEXT("Blueprint created"), Blueprint))
			{
				return;
			}
			FActorSearchFilter BlueprintActors;
			BlueprintActors.ActorType = Blueprint->GeneratedClass.Get();
			const int32 ActorsBefore = ULevelToolset::FindActors(BlueprintActors).Num();

			FScopedHiddenFolder HiddenFolder(Folder);
			const FString AssetPath = Blueprint->GetPathName();
			const FString Error = CaptureError([&AssetPath]()
			{
				ULevelToolset::AddToSceneFromAsset(AssetPath, TEXT("HiddenAssetActor"), FTransform());
			});
			TestTrue(TEXT("Raises as missing"), Error.Contains(TEXT("Could not load asset at path")));
			TestEqual(TEXT("Nothing placed"), ULevelToolset::FindActors(BlueprintActors).Num(), ActorsBefore);
		});

		It(TEXT("AddToSceneFromAsset judges a Blueprint class path through its Blueprint's folder"), [this]()
		{
			const FString Folder = Sandbox->UniqueSubfolder(TEXT("HiddenBlueprint"));
			UBlueprint* Blueprint = UBlueprintEditorLibrary::CreateBlueprintAssetWithParent(Folder / TEXT("HiddenBlueprint"), AActor::StaticClass());
			if (!TestNotNull(TEXT("Blueprint created"), Blueprint) || !TestNotNull(TEXT("Class generated"), Blueprint->GeneratedClass.Get()))
			{
				return;
			}
			const FString ClassPath = Blueprint->GeneratedClass->GetPathName();
			TestTrue(TEXT("Path names the class"), ClassPath.EndsWith(TEXT("_C")));

			AActor* Actor = ULevelToolset::AddToSceneFromAsset(ClassPath, TEXT("VisibleBlueprintActor"), FTransform());
			if (TestNotNull(TEXT("Placed while visible"), Actor))
			{
				SpawnedActors.Add(TStrongObjectPtr<AActor>(Actor));
				TestEqual(TEXT("Spawned the Blueprint class"), Actor->GetClass(), Blueprint->GeneratedClass.Get());
			}

			FScopedHiddenFolder HiddenFolder(Folder);
			const FString Error = CaptureError([&ClassPath]()
			{
				ULevelToolset::AddToSceneFromAsset(ClassPath, TEXT("HiddenBlueprintActor"), FTransform());
			});
			TestTrue(TEXT("Raises as missing"), Error.Contains(TEXT("Could not load asset at path")));
		});
	});

	Describe(TEXT("SnapToGround"), [this]()
	{
		It(TEXT("a small actor dropped far above the ground still snaps onto it"), [this]()
		{
			UStaticMesh* Cube = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cube.Cube"));
			if (!Cube)
			{
				AddInfo(TEXT("Skipped: /Engine/BasicShapes/Cube not found."));
				return;
			}
			const double GroundZ = 100000.0;
			AStaticMeshActor* Ground = SpawnStaticMeshActor(FVector(0, 0, GroundZ));
			AStaticMeshActor* Small = SpawnStaticMeshActor(FVector(0, 0, GroundZ + 5000));
			if (!TestNotNull(TEXT("Ground spawned"), Ground) || !TestNotNull(TEXT("Small spawned"), Small))
			{
				return;
			}
			Ground->GetStaticMeshComponent()->SetStaticMesh(Cube);
			Small->GetStaticMeshComponent()->SetStaticMesh(Cube);
			Ground->SetActorScale3D(FVector(10, 10, 1));
			Small->SetActorScale3D(FVector(0.1, 0.1, 0.1));
			FVector GroundOrigin, GroundExtent;
			Ground->GetActorBounds(false, GroundOrigin, GroundExtent);
			const double GroundTop = GroundOrigin.Z + GroundExtent.Z;

			TestTrue(TEXT("Snap succeeds"), ULevelToolset::SnapToGround(Small));
			FVector SmallOrigin, SmallExtent;
			Small->GetActorBounds(false, SmallOrigin, SmallExtent);
			TestTrue(TEXT("Bottom of bounds is at the ground"),
				FMath::IsNearlyEqual(SmallOrigin.Z - SmallExtent.Z, GroundTop, 1.0));
		});

		It(TEXT("an actor with degenerate (near-zero-extent) bounds still snaps onto the ground"), [this]()
		{
			// Verifies the "floor" behavior of SnapMinStartOffset/SnapMinTraceLength: a zero-height
			// actor still produces a usable trace instead of a zero-length one.
			UStaticMesh* Cube = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cube.Cube"));
			if (!Cube)
			{
				AddInfo(TEXT("Skipped: /Engine/BasicShapes/Cube not found."));
				return;
			}
			const double GroundZ = 100000.0;
			AStaticMeshActor* Ground = SpawnStaticMeshActor(FVector(0, 0, GroundZ));
			if (!TestNotNull(TEXT("Ground spawned"), Ground))
			{
				return;
			}
			Ground->GetStaticMeshComponent()->SetStaticMesh(Cube);
			Ground->SetActorScale3D(FVector(10, 10, 1));
			FVector GroundOrigin, GroundExtent;
			Ground->GetActorBounds(false, GroundOrigin, GroundExtent);
			const double GroundTop = GroundOrigin.Z + GroundExtent.Z;

			// Spawn via the toolset itself (not the bare SpawnTestActor fixture, which - per its own
			// comment and the collision-channels FindActors test above - collapses to a degenerate
			// box at the *world origin*, not the actor's transform, making a ground trace from its
			// real location impossible). An empty actor placed via AddToSceneFromClass picks up an
			// editor-only billboard/visualization component whose bounds sit at the actor's own
			// location - degenerate (a point) under null RHI.
			AActor* Bare = ULevelToolset::AddToSceneFromClass(
				AActor::StaticClass(), TEXT("DegenerateBoundsActor"), FTransform(FVector(0, 0, GroundZ + 5000)));
			if (!TestNotNull(TEXT("Bare actor spawned"), Bare))
			{
				return;
			}
			SpawnedActors.Add(TStrongObjectPtr<AActor>(Bare));
			FVector Origin, Extent;
			Bare->GetActorBounds(false, Origin, Extent);
			if (Extent.Z > 1.0)
			{
				AddInfo(TEXT("Skipped: bare actor has non-degenerate bounds in this build."));
				return;
			}
			TestTrue(TEXT("Snap succeeds for a degenerate-bounds actor"), ULevelToolset::SnapToGround(Bare));
			Bare->GetActorBounds(false, Origin, Extent);
			TestTrue(TEXT("Lands on the ground within tolerance"),
				FMath::IsNearlyEqual(Origin.Z - Extent.Z, GroundTop, 1.0));
		});
	});

	Describe(TEXT("FindActors"), [this]()
	{
		It(TEXT("descriptors for a loaded actor carry its streaming, package and data layer properties"), [this]()
		{
			MakeWPLevel(TEXT("DescPropsLevel"));
			const FString AssetPath = GameLayerPath(TEXT("DescPropsLayer"));
			UDataLayerAsset* Layer = ULevelToolset::CreateDataLayerAsset(AssetPath);
			AActor* Actor = ULevelToolset::AddToSceneFromClass(AStaticMeshActor::StaticClass(), TEXT("DescPropsActor"), FTransform());
			if (!TestNotNull(TEXT("Actor created"), Actor) || !TestNotNull(TEXT("Data layer created"), Layer))
			{
				return;
			}
			SpawnedActors.Add(TStrongObjectPtr<AActor>(Actor));
			Actor->SetRuntimeGrid(TEXT("DescPropsGrid"));
			if (Actor->CanChangeIsSpatiallyLoadedFlag())
			{
				Actor->SetIsSpatiallyLoaded(!Actor->GetIsSpatiallyLoaded());
			}
			ULevelToolset::AddActorsToDataLayer({Actor}, AssetPath);

			FActorSearchFilter Filter;
			Filter.Name = TEXT("DescPropsActor");
			const TArray<FActorDesc> Found = ULevelToolset::FindActors(Filter);
			if (!TestEqual(TEXT("Found"), Found.Num(), 1))
			{
				return;
			}
			const FActorDesc& Desc = Found[0];
			TestEqual(TEXT("Runtime grid"), Desc.RuntimeGrid, FName(TEXT("DescPropsGrid")));
			TestEqual(TEXT("Spatially loaded"), Desc.bIsSpatiallyLoaded, Actor->GetIsSpatiallyLoaded());
			TestEqual(TEXT("Editor only"), Desc.bActorIsEditorOnly, Actor->IsEditorOnly());
			TestEqual(TEXT("Package"), Desc.ActorPackage, Actor->GetPackage()->GetFName());
			TestEqual(TEXT("Native class"), Desc.NativeClass.Get(), AStaticMeshActor::StaticClass());
			if (TestEqual(TEXT("One data layer"), Desc.DataLayerAssets.Num(), 1))
			{
				TestEqual(TEXT("Data layer asset"), Desc.DataLayerAssets[0].ToString(), Layer->GetPathName());
			}
		});

		It(TEXT("filters by name (case-insensitive substring)"), [this]()
		{
			AActor* Actor = SpawnTestActor();
			if (!TestNotNull(TEXT("Actor spawned"), Actor))
			{
				return;
			}
			Actor->SetActorLabel(TEXT("FindByNameTarget"));
			FActorSearchFilter Filter;
			Filter.Name = TEXT("byname");
			const TArray<FActorDesc> Found = ULevelToolset::FindActors(Filter);
			bool bFoundIt = false;
			for (const FActorDesc& Desc : Found)
			{
				bFoundIt |= (Desc.ActorPath.ToString() == Actor->GetPathName());
			}
			TestTrue(TEXT("Found by case-insensitive substring"), bFoundIt);
		});

		It(TEXT("filters by tag"), [this]()
		{
			AActor* Tagged = SpawnTestActor();
			AActor* Untagged = SpawnTestActor();
			if (!TestNotNull(TEXT("Tagged spawned"), Tagged) || !TestNotNull(TEXT("Untagged spawned"), Untagged))
			{
				return;
			}
			Tagged->Tags.Add(TEXT("find_actors_test_tag"));
			FActorSearchFilter Filter;
			Filter.Tag = TEXT("find_actors_test_tag");
			const TArray<FActorDesc> Found = ULevelToolset::FindActors(Filter);
			TSet<FString> Paths;
			for (const FActorDesc& Desc : Found) { Paths.Add(Desc.ActorPath.ToString()); }
			TestTrue(TEXT("Tagged actor found"), Paths.Contains(Tagged->GetPathName()));
			TestFalse(TEXT("Untagged actor excluded"), Paths.Contains(Untagged->GetPathName()));
		});

		It(TEXT("filters by class"), [this]()
		{
			AActor* Mesh = SpawnStaticMeshActor();
			AActor* Plain = SpawnTestActor();
			if (!TestNotNull(TEXT("Mesh spawned"), Mesh) || !TestNotNull(TEXT("Plain spawned"), Plain))
			{
				return;
			}
			FActorSearchFilter Filter;
			Filter.ActorType = AStaticMeshActor::StaticClass();
			TSet<FString> Paths;
			for (const FActorDesc& Desc : ULevelToolset::FindActors(Filter)) { Paths.Add(Desc.ActorPath.ToString()); }
			TestTrue(TEXT("StaticMeshActor found"), Paths.Contains(Mesh->GetPathName()));
			TestFalse(TEXT("Plain Actor excluded"), Paths.Contains(Plain->GetPathName()));
		});

		It(TEXT("filters by an interface class via implements-interface, not inheritance"), [this]()
		{
			// A LevelInstance implements LevelInstanceInterface natively but is not a C++ subclass
			// of it - this exercises the implements-interface query path specifically.
			AActor* LevelInstance = ULevelToolset::AddToSceneFromClass(ALevelInstance::StaticClass(), TEXT("LIInterfaceTest"), FTransform());
			AActor* Plain = SpawnTestActor();
			if (!TestNotNull(TEXT("LevelInstance created"), LevelInstance) || !TestNotNull(TEXT("Plain spawned"), Plain))
			{
				return;
			}
			SpawnedActors.Add(TStrongObjectPtr<AActor>(LevelInstance));
			FActorSearchFilter Filter;
			Filter.ActorType = ULevelInstanceInterface::StaticClass();
			TSet<FString> Paths;
			for (const FActorDesc& Desc : ULevelToolset::FindActors(Filter)) { Paths.Add(Desc.ActorPath.ToString()); }
			TestTrue(TEXT("LevelInstance found via interface"), Paths.Contains(LevelInstance->GetPathName()));
			TestFalse(TEXT("Plain actor excluded"), Paths.Contains(Plain->GetPathName()));
		});

		It(TEXT("root restricts the search to that actor and its direct children"), [this]()
		{
			AActor* Parent = SpawnTestActor();
			if (!TestNotNull(TEXT("Parent spawned"), Parent))
			{
				return;
			}
			AActor* Child = ULevelToolset::AddToSceneFromClass(AActor::StaticClass(), TEXT("RootChild"), FTransform(), Parent);
			if (!TestNotNull(TEXT("Child created"), Child))
			{
				return;
			}
			SpawnedActors.Add(TStrongObjectPtr<AActor>(Child));
			AActor* Unrelated = SpawnTestActor();
			if (!TestNotNull(TEXT("Unrelated spawned"), Unrelated))
			{
				return;
			}
			FActorSearchFilter Filter;
			Filter.Root = Parent;
			TSet<FString> Paths;
			for (const FActorDesc& Desc : ULevelToolset::FindActors(Filter)) { Paths.Add(Desc.ActorPath.ToString()); }
			TestTrue(TEXT("Parent included"), Paths.Contains(Parent->GetPathName()));
			TestTrue(TEXT("Child included"), Paths.Contains(Child->GetPathName()));
			TestFalse(TEXT("Unrelated excluded"), Paths.Contains(Unrelated->GetPathName()));
		});

		// An actor loaded without its level being opened has never registered its components, so the engine
		// reports its bounds as a point at the origin. A duplicate is in the same state.
		It(TEXT("describes the true bounds of an actor whose components are unregistered"), [this]()
		{
			const FVector Location(300.0, 0.0, 0.0);
			AStaticMeshActor* Source = SpawnStaticMeshActor(Location);
			UStaticMesh* Cube = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cube.Cube"));
			if (!TestNotNull(TEXT("Actor spawned"), Source) || !TestNotNull(TEXT("Cube loaded"), Cube))
			{
				return;
			}
			Source->GetStaticMeshComponent()->SetStaticMesh(Cube);
			AActor* Actor = CastChecked<AActor>(StaticDuplicateObject(Source, Source->GetOuter()));
			ON_SCOPE_EXIT
			{
				Actor->MarkAsGarbage();
			};
			if (!TestFalse(TEXT("Root is unregistered"), Actor->GetRootComponent()->IsRegistered()))
			{
				return;
			}
			FVector Origin;
			FVector Extent;
			Actor->GetActorBounds(false, Origin, Extent);
			TestEqual(TEXT("Control: the engine reports no bounds"), Extent, FVector::ZeroVector);

			const FBox Bounds = ULevelToolset::ActorToDesc(Actor).Bounds;
			TestTrue(TEXT("Bounds is valid"), Bounds.IsValid != 0);
			TestTrue(TEXT("Bounds min is the cube at the stored location"), Bounds.Min.Equals(Location - FVector(50.0), 1.e-3));
			TestTrue(TEXT("Bounds max is the cube at the stored location"), Bounds.Max.Equals(Location + FVector(50.0), 1.e-3));
		});

		It(TEXT("AddToSceneFromClass raises for a parent outside the open level, creating nothing"), [this]()
		{
			UWorld* OtherWorld = UWorld::CreateWorld(EWorldType::Inactive, /*bInformEngineOfWorld=*/ false);
			if (!TestNotNull(TEXT("Other world created"), OtherWorld))
			{
				return;
			}
			ON_SCOPE_EXIT
			{
				OtherWorld->DestroyWorld(/*bInformEngineOfWorld=*/ false);
			};
			AActor* Parent = OtherWorld->SpawnActor<AActor>();
			if (!TestNotNull(TEXT("Parent spawned"), Parent))
			{
				return;
			}
			AActor* Child = nullptr;
			const FString Error = CaptureError([&Child, Parent]()
			{
				Child = ULevelToolset::AddToSceneFromClass(AActor::StaticClass(), TEXT("OtherWorldParentChild"), FTransform(), Parent);
			});
			if (Child)
			{
				SpawnedActors.Add(TStrongObjectPtr<AActor>(Child));
			}
			TestTrue(TEXT("Raises"), Error.Contains(TEXT("which is not the open level")));
			TestNull(TEXT("No actor is created"), Child);
		});

		It(TEXT("root and class filter combine: only matching-class candidates under root are returned"), [this]()
		{
			AActor* Parent = SpawnTestActor();
			if (!TestNotNull(TEXT("Parent spawned"), Parent))
			{
				return;
			}
			AActor* Child = ULevelToolset::AddToSceneFromClass(AActor::StaticClass(), TEXT("RootClassChild"), FTransform(), Parent);
			if (!TestNotNull(TEXT("Child created"), Child))
			{
				return;
			}
			SpawnedActors.Add(TStrongObjectPtr<AActor>(Child));

			FActorSearchFilter BaseFilter;
			BaseFilter.Root = Parent;
			BaseFilter.ActorType = AActor::StaticClass();
			TSet<FString> BasePaths;
			for (const FActorDesc& Desc : ULevelToolset::FindActors(BaseFilter)) { BasePaths.Add(Desc.ActorPath.ToString()); }
			TestTrue(TEXT("Parent matches base Actor class"), BasePaths.Contains(Parent->GetPathName()));
			TestTrue(TEXT("Child matches base Actor class"), BasePaths.Contains(Child->GetPathName()));

			FActorSearchFilter MeshFilter;
			MeshFilter.Root = Parent;
			MeshFilter.ActorType = AStaticMeshActor::StaticClass();
			TSet<FString> MeshPaths;
			for (const FActorDesc& Desc : ULevelToolset::FindActors(MeshFilter)) { MeshPaths.Add(Desc.ActorPath.ToString()); }
			TestFalse(TEXT("Neither matches StaticMeshActor"), MeshPaths.Contains(Parent->GetPathName()) || MeshPaths.Contains(Child->GetPathName()));
		});

		It(TEXT("filters by bounds overlap"), [this]()
		{
			UStaticMesh* Cube = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cube.Cube"));
			if (!Cube)
			{
				AddInfo(TEXT("Skipped: /Engine/BasicShapes/Cube not found."));
				return;
			}
			AStaticMeshActor* Inside = SpawnStaticMeshActor(FVector(0, 0, 100000));
			AStaticMeshActor* Outside = SpawnStaticMeshActor(FVector(0, 0, 200000));
			if (!TestNotNull(TEXT("Inside spawned"), Inside) || !TestNotNull(TEXT("Outside spawned"), Outside))
			{
				return;
			}
			Inside->GetStaticMeshComponent()->SetStaticMesh(Cube);
			Outside->GetStaticMeshComponent()->SetStaticMesh(Cube);
			FActorSearchFilter Filter;
			Filter.Bounds = FBox(FVector(-1000, -1000, 99000), FVector(1000, 1000, 101000));
			TSet<FString> Paths;
			for (const FActorDesc& Desc : ULevelToolset::FindActors(Filter)) { Paths.Add(Desc.ActorPath.ToString()); }
			TestTrue(TEXT("Inside found"), Paths.Contains(Inside->GetPathName()));
			TestFalse(TEXT("Outside excluded"), Paths.Contains(Outside->GetPathName()));
		});

		It(TEXT("collision channels restrict a bounds query to a physics overlap"), [this]()
		{
			UStaticMesh* Cube = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cube.Cube"));
			if (!Cube)
			{
				AddInfo(TEXT("Skipped: /Engine/BasicShapes/Cube not found."));
				return;
			}
			const FVector Pos(0, 0, 100000);
			AStaticMeshActor* PhysicsActor = SpawnStaticMeshActor(Pos);
			// Spawn via the toolset itself (not the bare SpawnTestActor fixture): an empty actor
			// placed this way picks up an editor-only billboard/visualization component that
			// contributes real bounds at the actor's location, matching what a bare AActor with
			// only a non-primitive SceneComponent root does NOT get (its GetActorBounds falls back
			// to a degenerate box at the world origin, not the actor's transform).
			AActor* NoCollisionActor = ULevelToolset::AddToSceneFromClass(AActor::StaticClass(), TEXT("NoCollisionActor"), FTransform(Pos));
			if (!TestNotNull(TEXT("Physics actor spawned"), PhysicsActor) || !TestNotNull(TEXT("Plain actor spawned"), NoCollisionActor))
			{
				return;
			}
			SpawnedActors.Add(TStrongObjectPtr<AActor>(NoCollisionActor));
			PhysicsActor->GetStaticMeshComponent()->SetStaticMesh(Cube);
			const FBox Bounds(FVector(-1000, -1000, 99000), FVector(1000, 1000, 101000));

			FActorSearchFilter BoundsOnly;
			BoundsOnly.Bounds = Bounds;
			TSet<FString> DefaultPaths;
			for (const FActorDesc& Desc : ULevelToolset::FindActors(BoundsOnly)) { DefaultPaths.Add(Desc.ActorPath.ToString()); }
			TestTrue(TEXT("Default bounds check finds the physics actor"), DefaultPaths.Contains(PhysicsActor->GetPathName()));
			TestTrue(TEXT("Default bounds check finds the plain actor too"), DefaultPaths.Contains(NoCollisionActor->GetPathName()));

			FActorSearchFilter PhysicsFilter;
			PhysicsFilter.Bounds = Bounds;
			PhysicsFilter.CollisionChannels = ULevelToolset::GetCollisionChannels();
			TSet<FString> PhysicsPaths;
			for (const FActorDesc& Desc : ULevelToolset::FindActors(PhysicsFilter)) { PhysicsPaths.Add(Desc.ActorPath.ToString()); }
			TestTrue(TEXT("Physics query finds the mesh actor"), PhysicsPaths.Contains(PhysicsActor->GetPathName()));
			TestFalse(TEXT("Physics query excludes the collision-less actor"), PhysicsPaths.Contains(NoCollisionActor->GetPathName()));
		});

		It(TEXT("root, bounds, and class filter combine: candidates are restricted to root's family, bounds, and class together"), [this]()
		{
			const FVector Pos(0, 0, 100000);
			const FBox Bounds(FVector(-1000, -1000, 99000), FVector(1000, 1000, 101000));
			AActor* Parent = ULevelToolset::AddToSceneFromClass(AActor::StaticClass(), TEXT("RBCParent"), FTransform(Pos));
			if (!TestNotNull(TEXT("Parent created"), Parent))
			{
				return;
			}
			SpawnedActors.Add(TStrongObjectPtr<AActor>(Parent));
			AActor* Child = ULevelToolset::AddToSceneFromClass(AActor::StaticClass(), TEXT("RBCChild"), FTransform(), Parent);
			if (!TestNotNull(TEXT("Child created"), Child))
			{
				return;
			}
			SpawnedActors.Add(TStrongObjectPtr<AActor>(Child));

			FActorSearchFilter ActorFilter;
			ActorFilter.Root = Parent;
			ActorFilter.Bounds = Bounds;
			ActorFilter.ActorType = AActor::StaticClass();
			TSet<FString> ActorPaths;
			for (const FActorDesc& Desc : ULevelToolset::FindActors(ActorFilter)) { ActorPaths.Add(Desc.ActorPath.ToString()); }
			TestTrue(TEXT("Parent matches Actor class within bounds"), ActorPaths.Contains(Parent->GetPathName()));
			TestTrue(TEXT("Child matches Actor class within bounds"), ActorPaths.Contains(Child->GetPathName()));

			FActorSearchFilter MeshFilter;
			MeshFilter.Root = Parent;
			MeshFilter.Bounds = Bounds;
			MeshFilter.ActorType = AStaticMeshActor::StaticClass();
			TSet<FString> MeshPaths;
			for (const FActorDesc& Desc : ULevelToolset::FindActors(MeshFilter)) { MeshPaths.Add(Desc.ActorPath.ToString()); }
			TestFalse(TEXT("Neither plain Actor matches StaticMeshActor even within bounds"),
				MeshPaths.Contains(Parent->GetPathName()) || MeshPaths.Contains(Child->GetPathName()));
		});
	});

	Describe(TEXT("FindActors in PIE"), [this]()
	{
		It(TEXT("queries the running PIE game world, not the editor world"), [this]()
		{
			FPIESessionOptions Options;
			Options.WarmupSeconds = 0.1f;
			UE::EditorToolset::Testing::RunPlaySessionTest(*this,
				[Options]() { return UEditorAppToolset::StartPIE(Options); },
				[this]()
				{
					UWorld* GameWorld = ULevelToolset::Ues() ? ULevelToolset::Ues()->GetGameWorld() : nullptr;
					if (!TestNotNull(TEXT("PIE game world resolved"), GameWorld))
					{
						return;
					}
					// Spawned directly into the running game world (not via the toolset, which
					// raises while PIE is active) so it exists only there, not in the editor world -
					// proving find_actors resolved GetActiveWorld() to the game world specifically.
					AActor* GameOnlyActor = GameWorld->SpawnActor<AActor>();
					if (!TestNotNull(TEXT("Actor spawned directly into the game world"), GameOnlyActor))
					{
						return;
					}
					GameOnlyActor->SetActorLabel(TEXT("PieOnlyFindTarget"));
					FActorSearchFilter Filter;
					Filter.Name = TEXT("PieOnlyFindTarget");
					const TArray<FActorDesc> Found = ULevelToolset::FindActors(Filter);
					if (TestEqual(TEXT("Found exactly the game-world actor"), Found.Num(), 1))
					{
						TestEqual(TEXT("Path matches the game-world actor"),
							Found[0].ActorPath.ToString(), GameOnlyActor->GetPathName());
					}
				});
		});
	});

	Describe(TEXT("Folders and loading in PIE"), [this]()
	{
		It(TEXT("folder reads see the game world's actors, and folder writes raise"), [this]()
		{
			FPIESessionOptions Options;
			Options.WarmupSeconds = 0.1f;
			UE::EditorToolset::Testing::RunPlaySessionTest(*this,
				[Options]() { return UEditorAppToolset::StartPIE(Options); },
				[this]()
				{
					UWorld* GameWorld = ULevelToolset::Ues() ? ULevelToolset::Ues()->GetGameWorld() : nullptr;
					AActor* GameOnlyActor = GameWorld ? GameWorld->SpawnActor<AActor>() : nullptr;
					// Not TestNotNull: static analysis can't see that it guards the dereferences below.
					if (!GameOnlyActor)
					{
						AddError(TEXT("Failed to spawn an actor directly into the game world"));
						return;
					}
					GameOnlyActor->SetActorLabel(TEXT("PieFolderMember"));
					GameOnlyActor->SetFolderPath(TEXT("PieFolder/Child"));

					TestTrue(TEXT("The folder and its parent are listed"),
						FindFolder(TEXT("PieFolder/Child")).IsSet() && FindFolder(TEXT("PieFolder")).IsSet());
					const TArray<FActorDesc> Direct = ULevelToolset::GetActorsInFolder(TEXT("PieFolder/Child"));
					if (TestEqual(TEXT("The game-world actor is in its folder"), Direct.Num(), 1))
					{
						TestEqual(TEXT("Path matches the game-world actor"),
							Direct[0].ActorPath.ToString(), GameOnlyActor->GetPathName());
					}
					TestEqual(TEXT("Recursive listing reaches it from the parent"),
						ULevelToolset::GetActorsInFolder(TEXT("PieFolder"), true).Num(), 1);

					TestTrue(TEXT("RenameFolder raises during PIE"),
						CaptureError([]() { ULevelToolset::RenameFolder(TEXT("PieFolder"), TEXT("Other")); }).Contains(TEXT("PIE")));
					TestTrue(TEXT("DeleteFolder raises during PIE"),
						CaptureError([]() { ULevelToolset::DeleteFolder(TEXT("PieFolder")); }).Contains(TEXT("PIE")));
				});
		});

		It(TEXT("LoadLevelInstance and UnloadLevelInstance fail during PIE"), [this]()
		{
			FPIESessionOptions Options;
			Options.WarmupSeconds = 0.1f;
			UE::EditorToolset::Testing::RunPlaySessionTest(*this,
				[Options]() { return UEditorAppToolset::StartPIE(Options); },
				[this]()
				{
					const UAsyncFunctionResultVoid* LoadResult = ULevelToolset::LoadLevelInstance(nullptr);
					TestTrue(TEXT("Load fails during PIE"), LoadResult->bIsComplete && LoadResult->Error.Contains(TEXT("PIE")));
					const UAsyncFunctionResultVoid* UnloadResult = ULevelToolset::UnloadLevelInstance(nullptr);
					TestTrue(TEXT("Unload fails during PIE"), UnloadResult->bIsComplete && UnloadResult->Error.Contains(TEXT("PIE")));
				});
		});

		It(TEXT("GetParentLevelInstance raises for a descriptor that is not resident"), [this]()
		{
			FPIESessionOptions Options;
			Options.WarmupSeconds = 0.1f;
			UE::EditorToolset::Testing::RunPlaySessionTest(*this,
				[Options]() { return UEditorAppToolset::StartPIE(Options); },
				[this]()
				{
					FActorDesc Unloaded;
					Unloaded.Guid = FGuid::NewGuid();
					Unloaded.InstanceGuid = Unloaded.Guid;
					Unloaded.ParentInstanceGuid = FGuid::NewGuid();
					TestTrue(TEXT("GetParentLevelInstance names PIE for an actor that isn't loaded"),
						CaptureError([&Unloaded]() { ULevelToolset::GetParentLevelInstance(Unloaded); }).Contains(TEXT("PIE")));
				});
		});
	});

	Describe(TEXT("GetCollisionChannels"), [this]()
	{
		It(TEXT("returns a non-empty, de-duplicated list of channels, deterministic across calls"), [this]()
		{
			const TArray<TEnumAsByte<EObjectTypeQuery>> ChannelsA = ULevelToolset::GetCollisionChannels();
			const TArray<TEnumAsByte<EObjectTypeQuery>> ChannelsB = ULevelToolset::GetCollisionChannels();
			TestTrue(TEXT("Non-empty"), ChannelsA.Num() > 0);
			TestEqual(TEXT("Deterministic"), ChannelsA.Num(), ChannelsB.Num());
			TSet<TEnumAsByte<EObjectTypeQuery>> Unique(ChannelsA);
			TestEqual(TEXT("No duplicates"), Unique.Num(), ChannelsA.Num());
		});
	});

	Describe(TEXT("Levels"), [this]()
	{
		It(TEXT("CreateLevel creates and opens a non-partitioned level; CreateLevel(world_partition) opens a partitioned one"), [this]()
		{
			const FString RegularPath = Sandbox->Folder() + TEXT("/RegularLevel");
			ULevelToolset::CreateLevel(RegularPath);
			TestEqual(TEXT("Current level matches"), ULevelToolset::GetCurrentLevel(), RegularPath);
			TestNull(TEXT("Not partitioned"), EditorWorld() ? EditorWorld()->GetWorldPartition() : nullptr);

			const FString PartitionedPath = Sandbox->Folder() + TEXT("/PartitionedLevel");
			ULevelToolset::CreateLevel(PartitionedPath, /*bWorldPartition=*/true);
			TestEqual(TEXT("Current level matches"), ULevelToolset::GetCurrentLevel(), PartitionedPath);
			TestNotNull(TEXT("Is partitioned"), EditorWorld() ? EditorWorld()->GetWorldPartition() : nullptr);
		});

		It(TEXT("CreateLevel raises when an asset already exists at the path"), [this]()
		{
			const FString Path = Sandbox->Folder() + TEXT("/ExistingLevel");
			ULevelToolset::CreateLevel(Path);
			const FString Error = CaptureError([&]() { ULevelToolset::CreateLevel(Path); });
			TestTrue(TEXT("Raises"), Error.Contains(TEXT("already exists")));
		});

		It(TEXT("CreateLevel raises when the path is not writable, without ever replacing the currently-open level"), [this]()
		{
			const FString BaselinePath = Sandbox->Folder() + TEXT("/WritableGuardBaseline");
			ULevelToolset::CreateLevel(BaselinePath);
			TestEqual(TEXT("Baseline level is open"), ULevelToolset::GetCurrentLevel(), BaselinePath);

			const FString DeniedPath = Sandbox->Folder() + TEXT("/WritableGuardDenied");
			static const FName DenyOwner(TEXT("LevelToolsetTest_CreateLevelWritableGuard"));
			TSharedRef<FPathPermissionList>& WritableFolders = IAssetTools::Get().GetWritableFolderPermissionList();
			WritableFolders->AddDenyListItem(DenyOwner, DeniedPath);
			ON_SCOPE_EXIT { WritableFolders->UnregisterOwner(DenyOwner); };

			const FString Error = CaptureError([&]() { ULevelToolset::CreateLevel(DeniedPath); });
			TestTrue(TEXT("Raises"), Error.Contains(TEXT("not writable")));
			TestFalse(TEXT("No asset was created at the denied path"), UAssetToolset::Exists(DeniedPath));
			TestEqual(TEXT("Current level is still the baseline (NewMap was never called)"),
				ULevelToolset::GetCurrentLevel(), BaselinePath);
		});

		It(TEXT("LoadLevel switches the current level"), [this]()
		{
			const FString PathA = Sandbox->Folder() + TEXT("/LoadLevelA");
			const FString PathB = Sandbox->Folder() + TEXT("/LoadLevelB");
			ULevelToolset::CreateLevel(PathA);
			ULevelToolset::CreateLevel(PathB);
			TestEqual(TEXT("On B"), ULevelToolset::GetCurrentLevel(), PathB);
			ULevelToolset::LoadLevel(PathA);
			TestEqual(TEXT("Back on A"), ULevelToolset::GetCurrentLevel(), PathA);
		});

		// Not tracked in SpawnedActors: a strong reference to an actor of a world being closed would leak that world.
		auto SpawnUnsavedActor = [this]()
		{
			AActor* Actor = Eas()->SpawnActorFromClass(AActor::StaticClass(), FVector::ZeroVector);
			Actor->SetActorLabel(TEXT("LoadLevelUnsavedActor"));
		};
		auto HasUnsavedActor = [this]()
		{
			for (TActorIterator<AActor> It(EditorWorld()); It; ++It)
			{
				if (It->GetActorLabel() == TEXT("LoadLevelUnsavedActor"))
				{
					return true;
				}
			}
			return false;
		};

		It(TEXT("LoadLevel refuses unsaved level changes by default and names them"), [this, SpawnUnsavedActor, HasUnsavedActor]()
		{
			const FString Path = Sandbox->Folder() + TEXT("/LoadLevelRefuse");
			ULevelToolset::CreateLevel(Path);
			SpawnUnsavedActor();
			const FString Error = CaptureError([&]() { ULevelToolset::LoadLevel(Path); });
			TestTrue(TEXT("Raises naming the level"), Error.Contains(Path));
			TestTrue(TEXT("Unsaved actor is kept"), HasUnsavedActor());
		});

		It(TEXT("LoadLevel with Save saves unsaved level changes before loading"), [this, SpawnUnsavedActor, HasUnsavedActor]()
		{
			const FString Path = Sandbox->Folder() + TEXT("/LoadLevelSave");
			const FString OtherPath = Sandbox->Folder() + TEXT("/LoadLevelSaveOther");
			ULevelToolset::CreateLevel(OtherPath);
			ULevelToolset::CreateLevel(Path);
			SpawnUnsavedActor();
			TestTrue(TEXT("Save doesn't raise"), CaptureError([&]() { ULevelToolset::LoadLevel(Path, ELevelEditorUnsavedChangesPolicy::Save); }).IsEmpty());
			// Reopen from another level, so the actor can only come from what was saved
			ULevelToolset::LoadLevel(OtherPath);
			ULevelToolset::LoadLevel(Path);
			TestTrue(TEXT("Saved actor is reloaded"), HasUnsavedActor());
		});

		It(TEXT("LoadLevel refuses, and can't save, unsaved changes of a level whose folder is not writable"), [this, SpawnUnsavedActor, HasUnsavedActor]()
		{
			const FString Path = Sandbox->Folder() + TEXT("/LoadLevelNotWritable");
			ULevelToolset::CreateLevel(Path);
			SpawnUnsavedActor();

			static const FName DenyOwner(TEXT("LevelToolsetTest_LoadLevelNotWritable"));
			TSharedRef<FPathPermissionList>& WritableFolders = IAssetTools::Get().GetWritableFolderPermissionList();
			WritableFolders->AddDenyListItem(DenyOwner, Path);
			ON_SCOPE_EXIT { WritableFolders->UnregisterOwner(DenyOwner); };

			const FString FailError = CaptureError([&]() { ULevelToolset::LoadLevel(Path); });
			TestTrue(TEXT("Fail raises naming the level"), FailError.Contains(Path));
			const FString SaveError = CaptureError([&]() { ULevelToolset::LoadLevel(Path, ELevelEditorUnsavedChangesPolicy::Save); });
			TestTrue(TEXT("Save raises because the folder isn't writable"), SaveError.Contains(TEXT("isn't writable")));
			TestTrue(TEXT("Unsaved actor is kept"), HasUnsavedActor());
		});

		It(TEXT("LoadLevel with Discard loses unsaved level changes"), [this, SpawnUnsavedActor, HasUnsavedActor]()
		{
			const FString Path = Sandbox->Folder() + TEXT("/LoadLevelDiscard");
			ULevelToolset::CreateLevel(Path);
			SpawnUnsavedActor();
			TestTrue(TEXT("Discard doesn't raise"), CaptureError([&]() { ULevelToolset::LoadLevel(Path, ELevelEditorUnsavedChangesPolicy::Discard); }).IsEmpty());
			TestFalse(TEXT("Unsaved actor is gone"), HasUnsavedActor());
		});

		It(TEXT("LoadLevel raises for a nonexistent path"), [this]()
		{
			const FString Error = CaptureError([&]() { ULevelToolset::LoadLevel(TEXT("/Game/DoesNotExist_LevelToolsetTest")); });
			TestTrue(TEXT("Raises"), Error.Contains(TEXT("does not exist")));
		});

		It(TEXT("LoadLevel raises for a non-rooted nonsense path and for an empty path"), [this]()
		{
			// AssetExists's own DoesDirectoryExist/DoesAssetExist calls log real engine errors for
			// these malformed inputs (twice for a path that fails to map to any root at all, once
			// each for an empty path), which the automation framework would otherwise treat as an
			// unrelated test failure.
			AddExpectedErrorPlain(TEXT("does not map to a root"), EAutomationExpectedErrorFlags::Contains, 2);
			const FString NonsenseError = CaptureError([&]() { ULevelToolset::LoadLevel(TEXT("nonsense")); });
			TestTrue(TEXT("Raises for a non-rooted path"), !NonsenseError.IsEmpty());

			AddExpectedErrorPlain(TEXT("DoesDirectoryExist failed"));
			AddExpectedErrorPlain(TEXT("DoesAssetExist failed"));
			const FString EmptyError = CaptureError([&]() { ULevelToolset::LoadLevel(TEXT("")); });
			TestTrue(TEXT("Raises for an empty path"), !EmptyError.IsEmpty());
		});

		It(TEXT("LoadLevel raises for a level that has never been saved"), [this]()
		{
			const FString Path = Sandbox->Folder() + TEXT("/UnsavedLevel");
			UE::ToolsetRegistry::CreateAsset(
				Sandbox->Folder(), TEXT("UnsavedLevel"), UWorld::StaticClass(), NewObject<UWorldFactory>());
			TestTrue(TEXT("Reports as an asset (Exists)"), UAssetToolset::Exists(Path));
			TestTrue(TEXT("Dirty (never saved)"), UAssetToolset::IsDirty(Path));
			const FString Error = CaptureError([&]() { ULevelToolset::LoadLevel(Path); });
			TestTrue(TEXT("Raises"), Error.Contains(TEXT("unsaved")));
		});

		It(TEXT("GetCurrentLevel returns the loaded level's package name"), [this]()
		{
			const FString Path = Sandbox->Folder() + TEXT("/GetCurrentLevelTest");
			ULevelToolset::CreateLevel(Path);
			TestEqual(TEXT("Matches"), ULevelToolset::GetCurrentLevel(), Path);
		});
	});

	Describe(TEXT("ReplaceActorsWithClass/ReplaceActorsWithAsset"), [this]()
	{
		It(TEXT("swaps an actor for a new class instance, preserving location and path"), [this]()
		{
			const FVector Location(111, 222, 333);
			AActor* OldActor = ULevelToolset::AddToSceneFromClass(AActor::StaticClass(), TEXT("ReplaceClassTest"), FTransform(Location));
			if (!TestNotNull(TEXT("Old actor created"), OldActor))
			{
				return;
			}
			const FString OldPath = OldActor->GetPathName();
			TArray<AActor*> NewActors = ULevelToolset::ReplaceActorsWithClass({OldActor}, APointLight::StaticClass());
			if (!TestEqual(TEXT("One replacement"), NewActors.Num(), 1))
			{
				return;
			}
			AActor* NewActor = NewActors[0];
			SpawnedActors.Add(TStrongObjectPtr<AActor>(NewActor));
			TestTrue(TEXT("Is a PointLight"), NewActor->IsA<APointLight>());
			TestEqual(TEXT("Path unchanged (reuses guid/package)"), NewActor->GetPathName(), OldPath);
			TestTrue(TEXT("Location preserved"), NewActor->GetActorLocation().Equals(Location, 0.1));
		});

		It(TEXT("preserves relative order across a batch of replacements"), [this]()
		{
			TArray<AActor*> OldActors;
			TArray<FVector> Locations;
			for (int32 Index = 0; Index < 5; ++Index)
			{
				const FVector Location(100.0 * (Index + 1), 0, 0);
				Locations.Add(Location);
				AActor* Actor = ULevelToolset::AddToSceneFromClass(
					AActor::StaticClass(), FString::Printf(TEXT("ReplaceOrder_%d"), Index), FTransform(Location));
				OldActors.Add(Actor);
			}
			TArray<AActor*> NewActors = ULevelToolset::ReplaceActorsWithClass(OldActors, APointLight::StaticClass());
			if (!TestEqual(TEXT("Same count"), NewActors.Num(), OldActors.Num()))
			{
				return;
			}
			for (int32 Index = 0; Index < NewActors.Num(); ++Index)
			{
				SpawnedActors.Add(TStrongObjectPtr<AActor>(NewActors[Index]));
				TestTrue(FString::Printf(TEXT("Order preserved at index %d"), Index),
					NewActors[Index]->GetActorLocation().Equals(Locations[Index], 0.1));
			}
		});

		It(TEXT("rejects the level's WorldSettings actor"), [this]()
		{
			AWorldSettings* WorldSettings = EditorWorld() ? EditorWorld()->GetWorldSettings() : nullptr;
			if (!TestNotNull(TEXT("WorldSettings resolved"), WorldSettings))
			{
				return;
			}
			// The engine logs an Error-severity message when it refuses to replace WorldSettings;
			// the Automation framework auto-fails a test on any Error log unless it's declared
			// expected first.
			AddExpectedErrorPlain(TEXT("which cannot be replaced"));
			const FString Error = CaptureError([&]()
			{
				ULevelToolset::ReplaceActorsWithClass({WorldSettings}, APointLight::StaticClass());
			});
			TestTrue(TEXT("Raises"), Error.Contains(TEXT("Failed to replace")));
		});

		It(TEXT("raises RuntimeError instead of crashing when the actor list contains a null entry"), [this]()
		{
			AActor* Actor = SpawnTestActor();
			if (!TestNotNull(TEXT("Actor spawned"), Actor))
			{
				return;
			}
			AddExpectedErrorPlain(TEXT("contains a null actor"));
			const FString Error = CaptureError([&]()
			{
				ULevelToolset::ReplaceActorsWithClass({Actor, nullptr}, APointLight::StaticClass());
			});
			TestTrue(TEXT("Raises"), Error.Contains(TEXT("Failed to replace")));
		});

		It(TEXT("raises when the same actor is listed more than once"), [this]()
		{
			AActor* Actor = SpawnTestActor();
			if (!TestNotNull(TEXT("Actor spawned"), Actor))
			{
				return;
			}
			AddExpectedErrorPlain(TEXT("more than once"));
			const FString Error = CaptureError([&]()
			{
				ULevelToolset::ReplaceActorsWithClass({Actor, Actor}, APointLight::StaticClass());
			});
			TestTrue(TEXT("Raises"), Error.Contains(TEXT("Failed to replace")));
		});

		It(TEXT("ReplaceActorsWithAsset swaps an actor for one created from an asset"), [this]()
		{
			AActor* OldActor = ULevelToolset::AddToSceneFromClass(AActor::StaticClass(), TEXT("ReplaceAssetTest"), FTransform());
			if (!TestNotNull(TEXT("Old actor created"), OldActor))
			{
				return;
			}
			TArray<AActor*> NewActors = ULevelToolset::ReplaceActorsWithAsset({OldActor}, TEXT("/Engine/BasicShapes/Cube"));
			if (TestEqual(TEXT("One replacement"), NewActors.Num(), 1))
			{
				SpawnedActors.Add(TStrongObjectPtr<AActor>(NewActors[0]));
				TestTrue(TEXT("Is a StaticMeshActor"), NewActors[0]->IsA<AStaticMeshActor>());
			}
		});

		It(TEXT("ReplaceActorsWithAsset refuses an asset in a hidden folder and leaves the actor in place"), [this]()
		{
			AActor* OldActor = ULevelToolset::AddToSceneFromClass(AActor::StaticClass(), TEXT("ReplaceHiddenTest"), FTransform());
			if (!TestNotNull(TEXT("Old actor created"), OldActor))
			{
				return;
			}
			SpawnedActors.Add(TStrongObjectPtr<AActor>(OldActor));
			// An asset stays visible through any Content Browser alias whose folder is not hidden
			FScopedHiddenFolder HiddenFolder(TEXT("/Engine/BasicShapes"));
			FScopedHiddenFolder HiddenAliasFolder(TEXT("/Fortnite/Meshes/BasicShapes"));
			const FString Error = CaptureError([&OldActor]()
			{
				ULevelToolset::ReplaceActorsWithAsset({OldActor}, TEXT("/Engine/BasicShapes/Cube"));
			});
			TestTrue(TEXT("Raises as missing"), Error.Contains(TEXT("Could not load asset at path")));
			TestTrue(TEXT("Original actor still in the world"), IsValid(OldActor));
		});
	});

	Describe(TEXT("Folders"), [this]()
	{
		It(TEXT("folder verbs list and protect a loaded level instance's actors that are not being edited"), [this]()
		{
			const FString SubLevelPath = Sandbox->Folder() + TEXT("/") + FTestAssetSandbox::UniqueName(TEXT("FolderLoadedSub"));
			const FString WorkingLevelPath = Sandbox->Folder() + TEXT("/") + FTestAssetSandbox::UniqueName(TEXT("FolderLoadedWorking"));
			const FString Folder = TEXT("LevelInstanceFolder");
			Les()->NewLevel(SubLevelPath);
			AActor* SubLevelActor = ULevelToolset::AddToSceneFromClass(AActor::StaticClass(), TEXT("FolderLoadedActor"), FTransform());
			if (!TestNotNull(TEXT("Sub-level actor created"), SubLevelActor))
			{
				return;
			}
			ULevelToolset::SetActorFolder(SubLevelActor, Folder);
			Les()->SaveCurrentLevel();
			Les()->NewLevel(WorkingLevelPath);
			ALevelInstance* LevelInstance = CreateLoadedLevelInstance(SubLevelPath, TEXT("FolderLoadedLI"), FTransform());
			if (!TestNotNull(TEXT("Level instance created"), LevelInstance))
			{
				return;
			}
			SpawnedActors.Add(TStrongObjectPtr<AActor>(LevelInstance));

			TestFalse(TEXT("Not one of the world's own folders"), FindFolder(Folder).IsSet());
			const TOptional<FSceneFolderGroup> InInstance = FindFolder(Folder, LevelInstance->GetActorInstanceGuid());
			if (!TestTrue(TEXT("Listed under the level instance"), InInstance.IsSet()))
			{
				return;
			}
			TestEqual(TEXT("Names its level instance"), InInstance->LevelInstance.Label.ToString(), FString(TEXT("FolderLoadedLI")));
			const FString NotInWorld = CaptureError([&]() { ULevelToolset::GetActorsInFolder(Folder); });
			TestTrue(TEXT("Not found without naming the level instance"), NotInWorld.Contains(TEXT("does not exist")));

			const TArray<FActorDesc> InFolder = ULevelToolset::GetActorsInFolder(Folder, false, InInstance->LevelInstance);
			if (!TestEqual(TEXT("Actor is listed in its folder"), InFolder.Num(), 1))
			{
				return;
			}
			const TArray<AActor*> Loaded = LoadActors(InFolder);
			if (TestEqual(TEXT("Resolves to the loaded actor"), Loaded.Num(), 1))
			{
				const FString Error = CaptureError([&]() { ULevelToolset::SetActorFolder(Loaded[0], TEXT("Elsewhere")); });
				TestTrue(TEXT("SetActorFolder is refused outside edit mode"), Error.Contains(TEXT("not in edit mode")));
			}
		});

		It(TEXT("a saved level instance's folder lists the same whether the level instance is loaded, hidden or unloaded"), [this]()
		{
			const FString SubLevelPath = Sandbox->Folder() + TEXT("/") + FTestAssetSandbox::UniqueName(TEXT("FolderSavedSub"));
			const FString WorkingLevelPath = Sandbox->Folder() + TEXT("/") + FTestAssetSandbox::UniqueName(TEXT("FolderSavedWorking"));
			const FString Folder = TEXT("SavedLevelInstanceFolder");
			if (!TestTrue(TEXT("Sub-level created and saved"), CreateSavedWPLevelWithActor(SubLevelPath, TEXT("FolderSavedActor"), *Folder))
				|| !TestTrue(TEXT("One placement created"), PlaceLevelInstances(SubLevelPath, WorkingLevelPath, 1)))
			{
				return;
			}
			ALevelInstance* LevelInstance = nullptr;
			FGuid LevelInstanceGuid;
			for (TActorIterator<ALevelInstance> It(EditorWorld()); It; ++It)
			{
				LevelInstance = *It;
				LevelInstanceGuid = It->GetActorInstanceGuid();
			}

			auto ExpectListed = [this, Folder, LevelInstanceGuid](const TCHAR* State)
			{
				const TOptional<FSceneFolderGroup> Listed = FindFolder(Folder, LevelInstanceGuid);
				if (TestTrue(FString::Printf(TEXT("%s: folder is listed under the level instance"), State), Listed.IsSet()))
				{
					TestEqual(FString::Printf(TEXT("%s: actor is listed in it"), State),
						ULevelToolset::GetActorsInFolder(Folder, false, Listed->LevelInstance).Num(), 1);
				}
			};
			ExpectListed(TEXT("Loaded"));

			// A hidden level's actors are still loaded, so its folder lists the same.
			TestNotNull(TEXT("Level instance found"), LevelInstance);
			if (ULevel* InstanceLevel = LevelInstance ? LevelInstance->GetLoadedLevel() : nullptr)
			{
				EditorLevelUtils::SetLevelVisibility(InstanceLevel, /*bShouldBeVisible=*/false, /*bForceLayersVisible=*/false);
				ExpectListed(TEXT("Hidden"));
				EditorLevelUtils::SetLevelVisibility(InstanceLevel, true, false);
			}
			UnloadLevelInstancesThen([ExpectListed]() { ExpectListed(TEXT("Unloaded")); });
		});

		It(TEXT("descriptors for a loaded actor carry its folder path"), [this]()
		{
			AActor* Actor = SpawnTestActor();
			if (!TestNotNull(TEXT("Actor spawned"), Actor))
			{
				return;
			}
			const FString Folder = TEXT("DescriptorFolder");
			Actor->SetActorLabel(TEXT("DescriptorFolderActor"));
			ULevelToolset::SetActorFolder(Actor, Folder);

			FActorSearchFilter Filter;
			Filter.Name = TEXT("DescriptorFolderActor");
			const TArray<FActorDesc> Found = ULevelToolset::FindActors(Filter);
			if (TestEqual(TEXT("Found by FindActors"), Found.Num(), 1))
			{
				TestEqual(TEXT("FindActors descriptor folder"), Found[0].FolderPath.ToString(), Folder);
			}
			const TArray<FActorDesc> InFolder = ULevelToolset::GetActorsInFolder(Folder);
			if (TestEqual(TEXT("Found by GetActorsInFolder"), InFolder.Num(), 1))
			{
				TestEqual(TEXT("GetActorsInFolder descriptor folder"), InFolder[0].FolderPath.ToString(), Folder);
			}
		});

		It(TEXT("SetActorFolder/GetActorsInFolder round-trip; DeleteFolder clears it"), [this]()
		{
			AActor* Actor = SpawnTestActor();
			if (!TestNotNull(TEXT("Actor spawned"), Actor))
			{
				return;
			}
			ULevelToolset::SetActorFolder(Actor, TEXT("LevelToolsetTestFolder"));
			TSet<FString> Paths;
			for (const FActorDesc& Desc : ULevelToolset::GetActorsInFolder(TEXT("LevelToolsetTestFolder"))) { Paths.Add(Desc.ActorPath.ToString()); }
			TestTrue(TEXT("Actor found in its folder"), Paths.Contains(Actor->GetPathName()));
			ULevelToolset::DeleteFolder(TEXT("LevelToolsetTestFolder"));
		});

		It(TEXT("SetActorFolder with an empty string moves the actor to the root"), [this]()
		{
			AActor* Actor = SpawnTestActor();
			if (!TestNotNull(TEXT("Actor spawned"), Actor))
			{
				return;
			}
			ULevelToolset::SetActorFolder(Actor, TEXT("RootTestFolder"));
			ULevelToolset::DeleteFolder(TEXT("RootTestFolder"));
			TestEqual(TEXT("Folder path empty"), Actor->GetFolderPath(), NAME_None);
			TestFalse(TEXT("No longer listed"), FindFolder(TEXT("RootTestFolder")).IsSet());
		});

		It(TEXT("GetFolders includes every intermediate parent path and filters by name"), [this]()
		{
			AActor* Actor = SpawnTestActor();
			if (!TestNotNull(TEXT("Actor spawned"), Actor))
			{
				return;
			}
			// A root no other folder shares, so only these folders can match the name filter.
			const FString Root = FTestAssetSandbox::UniqueName(TEXT("NameFilterRoot"));
			const FString Child = Root + TEXT("/B");
			const FString Leaf = Child + TEXT("/C");
			ULevelToolset::SetActorFolder(Actor, Leaf);
			TestTrue(TEXT("Has the root"), FindFolder(Root).IsSet());
			TestTrue(TEXT("Has the child"), FindFolder(Child).IsSet());
			TestTrue(TEXT("Has the leaf"), FindFolder(Leaf).IsSet());

			// The name filter matches the full path, ignoring case, and a parent only if it matches
			// itself. The world's folders come as one group, with sorted paths.
			auto WorldPaths = [](const TArray<FSceneFolderGroup>& Groups)
			{
				for (const FSceneFolderGroup& Group : Groups)
				{
					if (!Group.LevelInstance.InstanceGuid.IsValid())
					{
						return Group.Paths;
					}
				}
				return TArray<FString>();
			};
			TestEqual(TEXT("Matching paths only, sorted"),
				WorldPaths(ULevelToolset::GetFolders(Child)), TArray<FString>({Child, Leaf}));
			TestEqual(TEXT("Case-insensitive"),
				WorldPaths(ULevelToolset::GetFolders(Leaf.ToLower())), TArray<FString>({Leaf}));
			TestEqual(TEXT("A name that matches nothing returns no groups"),
				ULevelToolset::GetFolders(TEXT("NoSuchFolderName_LevelToolsetTest")).Num(), 0);

			ULevelToolset::DeleteFolder(Leaf);
			ULevelToolset::DeleteFolder(Child);
			ULevelToolset::DeleteFolder(Root);
		});

		It(TEXT("GetActorsInFolder non-recursive returns only direct members"), [this]()
		{
			AActor* Direct = SpawnTestActor();
			AActor* Sub = SpawnTestActor();
			if (!TestNotNull(TEXT("Direct spawned"), Direct) || !TestNotNull(TEXT("Sub spawned"), Sub))
			{
				return;
			}
			ULevelToolset::SetActorFolder(Direct, TEXT("NRParent"));
			ULevelToolset::SetActorFolder(Sub, TEXT("NRParent/Sub"));
			TSet<FString> Paths;
			for (const FActorDesc& Desc : ULevelToolset::GetActorsInFolder(TEXT("NRParent"), false)) { Paths.Add(Desc.ActorPath.ToString()); }
			TestTrue(TEXT("Direct included"), Paths.Contains(Direct->GetPathName()));
			TestFalse(TEXT("Sub-folder member excluded"), Paths.Contains(Sub->GetPathName()));
			ULevelToolset::DeleteFolder(TEXT("NRParent/Sub"));
			ULevelToolset::DeleteFolder(TEXT("NRParent"));
		});

		It(TEXT("GetActorsInFolder recursive includes sub-folder members"), [this]()
		{
			AActor* Direct = SpawnTestActor();
			AActor* Sub = SpawnTestActor();
			if (!TestNotNull(TEXT("Direct spawned"), Direct) || !TestNotNull(TEXT("Sub spawned"), Sub))
			{
				return;
			}
			ULevelToolset::SetActorFolder(Direct, TEXT("RecParent"));
			ULevelToolset::SetActorFolder(Sub, TEXT("RecParent/Sub"));
			TSet<FString> Paths;
			for (const FActorDesc& Desc : ULevelToolset::GetActorsInFolder(TEXT("RecParent"), true)) { Paths.Add(Desc.ActorPath.ToString()); }
			TestTrue(TEXT("Direct included"), Paths.Contains(Direct->GetPathName()));
			TestTrue(TEXT("Sub included"), Paths.Contains(Sub->GetPathName()));
			ULevelToolset::DeleteFolder(TEXT("RecParent/Sub"));
			ULevelToolset::DeleteFolder(TEXT("RecParent"));
		});

		It(TEXT("RenameFolder updates the folder path for the folder and its sub-folders"), [this]()
		{
			AActor* Root = SpawnTestActor();
			AActor* Child = SpawnTestActor();
			if (!TestNotNull(TEXT("Root spawned"), Root) || !TestNotNull(TEXT("Child spawned"), Child))
			{
				return;
			}
			ULevelToolset::SetActorFolder(Root, TEXT("OldFolder"));
			ULevelToolset::SetActorFolder(Child, TEXT("OldFolder/Sub"));
			const int32 Count = ULevelToolset::RenameFolder(TEXT("OldFolder"), TEXT("NewFolder"));
			TestEqual(TEXT("Two actors updated"), Count, 2);
			TestEqual(TEXT("Root moved"), Root->GetFolderPath(), FName(TEXT("NewFolder")));
			TestEqual(TEXT("Child moved"), Child->GetFolderPath(), FName(TEXT("NewFolder/Sub")));
			ULevelToolset::DeleteFolder(TEXT("NewFolder/Sub"));
			ULevelToolset::DeleteFolder(TEXT("NewFolder"));
		});

		It(TEXT("RenameFolder does not affect a sibling folder"), [this]()
		{
			AActor* Target = SpawnTestActor();
			AActor* Sibling = SpawnTestActor();
			if (!TestNotNull(TEXT("Target spawned"), Target) || !TestNotNull(TEXT("Sibling spawned"), Sibling))
			{
				return;
			}
			ULevelToolset::SetActorFolder(Target, TEXT("Rename/Target"));
			ULevelToolset::SetActorFolder(Sibling, TEXT("Rename/Sibling"));
			ULevelToolset::RenameFolder(TEXT("Rename/Target"), TEXT("Rename/Renamed"));
			TestEqual(TEXT("Target moved"), Target->GetFolderPath(), FName(TEXT("Rename/Renamed")));
			TestEqual(TEXT("Sibling unaffected"), Sibling->GetFolderPath(), FName(TEXT("Rename/Sibling")));
			ULevelToolset::DeleteFolder(TEXT("Rename/Renamed"));
			ULevelToolset::DeleteFolder(TEXT("Rename/Sibling"));
			ULevelToolset::DeleteFolder(TEXT("Rename"));
		});

		It(TEXT("a saved actor's folder is no longer listed once RenameFolder moves the actor, before the level is saved"), [this]()
		{
			const FString LevelPath = Sandbox->Folder() + TEXT("/") + FTestAssetSandbox::UniqueName(TEXT("FolderRenamedUnsaved"));
			if (!TestTrue(TEXT("Level created and saved"), CreateSavedWPLevelWithActor(LevelPath, TEXT("RenamedUnsavedActor"), TEXT("SavedFolder"))))
			{
				return;
			}
			TestEqual(TEXT("One actor moved"), ULevelToolset::RenameFolder(TEXT("SavedFolder"), TEXT("UnsavedFolder")), 1);
			TestTrue(TEXT("New folder is listed"), FindFolder(TEXT("UnsavedFolder")).IsSet());
			TestFalse(TEXT("Saved folder is no longer listed"), FindFolder(TEXT("SavedFolder")).IsSet());
			TestTrue(TEXT("GetActorsInFolder raises for the saved folder"),
				CaptureError([]() { ULevelToolset::GetActorsInFolder(TEXT("SavedFolder")); }).Contains(TEXT("does not exist")));
		});

		It(TEXT("DeleteFolder moves direct members to the parent and preserves sub-folders"), [this]()
		{
			AActor* Direct = SpawnTestActor();
			AActor* Sub = SpawnTestActor();
			if (!TestNotNull(TEXT("Direct spawned"), Direct) || !TestNotNull(TEXT("Sub spawned"), Sub))
			{
				return;
			}
			ULevelToolset::SetActorFolder(Direct, TEXT("Parent/ToDelete"));
			ULevelToolset::SetActorFolder(Sub, TEXT("Parent/ToDelete/Sub"));
			const int32 Count = ULevelToolset::DeleteFolder(TEXT("Parent/ToDelete"));
			TestEqual(TEXT("Two actors moved"), Count, 2);
			TestEqual(TEXT("Direct now at Parent"), Direct->GetFolderPath(), FName(TEXT("Parent")));
			TestEqual(TEXT("Sub re-rooted under Parent"), Sub->GetFolderPath(), FName(TEXT("Parent/Sub")));
			ULevelToolset::DeleteFolder(TEXT("Parent/Sub"));
			ULevelToolset::DeleteFolder(TEXT("Parent"));
		});

		It(TEXT("Deleting a top-level folder moves its actor to the outliner root"), [this]()
		{
			AActor* Actor = SpawnTestActor();
			if (!TestNotNull(TEXT("Actor spawned"), Actor))
			{
				return;
			}
			ULevelToolset::SetActorFolder(Actor, TEXT("TopLevel"));
			const int32 Count = ULevelToolset::DeleteFolder(TEXT("TopLevel"));
			TestEqual(TEXT("One actor moved"), Count, 1);
			TestEqual(TEXT("At root"), Actor->GetFolderPath(), NAME_None);
		});

		It(TEXT("GetActorsInFolder/RenameFolder/DeleteFolder raise for a folder that does not exist"), [this]()
		{
			TestTrue(TEXT("GetActorsInFolder raises"),
				!CaptureError([&]() { ULevelToolset::GetActorsInFolder(TEXT("DoesNotExist")); }).IsEmpty());
			TestTrue(TEXT("RenameFolder raises"),
				!CaptureError([&]() { ULevelToolset::RenameFolder(TEXT("DoesNotExist"), TEXT("Whatever")); }).IsEmpty());
			TestTrue(TEXT("DeleteFolder raises"),
				!CaptureError([&]() { ULevelToolset::DeleteFolder(TEXT("DoesNotExist")); }).IsEmpty());
		});
	});

	Describe(TEXT("IsActorHidden/SetActorHidden"), [this]()
	{
		It(TEXT("a newly spawned actor is not hidden by default; SetActorHidden toggles it"), [this]()
		{
			AActor* Actor = SpawnTestActor();
			if (!TestNotNull(TEXT("Actor spawned"), Actor))
			{
				return;
			}
			TestFalse(TEXT("Not hidden by default"), ULevelToolset::IsActorHidden(Actor));
			ULevelToolset::SetActorHidden(Actor, true);
			TestTrue(TEXT("Now hidden"), ULevelToolset::IsActorHidden(Actor));
			ULevelToolset::SetActorHidden(Actor, false);
			TestFalse(TEXT("Unhidden"), ULevelToolset::IsActorHidden(Actor));
		});
	});

	Describe(TEXT("TraceWorld"), [this]()
	{
		It(TEXT("returns unset when nothing is hit"), [this]()
		{
			const TOptional<FTraceWorldHit> Hit = ULevelToolset::TraceWorld(FVector(0, 0, 100000), FVector(0, 0, 200000), {}, {});
			TestFalse(TEXT("Unset"), Hit.IsSet());
		});

		It(TEXT("returns the hit actor, component and distance, and passes through an ignored actor"), [this]()
		{
			UStaticMesh* Cube = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cube.Cube"));
			if (!Cube)
			{
				AddInfo(TEXT("Skipped: /Engine/BasicShapes/Cube not found."));
				return;
			}
			AStaticMeshActor* Actor = SpawnStaticMeshActor(FVector(0, 0, 100000));
			if (!TestNotNull(TEXT("Actor spawned"), Actor))
			{
				return;
			}
			Actor->GetStaticMeshComponent()->SetStaticMesh(Cube);
			const FVector Start(0, 0, 101000);
			const FVector End(0, 0, 99000);
			const TOptional<FTraceWorldHit> Hit = ULevelToolset::TraceWorld(Start, End, {}, {});
			if (TestTrue(TEXT("Hit"), Hit.IsSet()))
			{
				TestTrue(TEXT("Positive and reasonable"), Hit->Distance > 0 && Hit->Distance < 2000);
				TestEqual(TEXT("Distance matches the location"), Hit->Distance, static_cast<float>(FVector::Dist(Start, Hit->Location)), 0.1f);
				TestTrue(TEXT("Hit actor"), Hit->Actor == Actor);
				TestTrue(TEXT("Hit component"), Hit->Component == Actor->GetStaticMeshComponent());
				TestTrue(TEXT("Normal faces the trace start"), Hit->Normal.Equals(FVector::UpVector, 0.01));
			}
			const TOptional<FTraceWorldHit> IgnoredHit = ULevelToolset::TraceWorld(Start, End, TArray<AActor*>{Actor}, {});
			TestFalse(TEXT("Ignored actor is not hit"), IgnoredHit.IsSet());
		});

		It(TEXT("traces the Visibility channel by default and the channel of a collision profile when one is set"), [this]()
		{
			AStaticMeshActor* Actor = SpawnCubeActor(FVector(0, 0, 100000));
			if (Actor == nullptr)
			{
				return;
			}
			const FVector Start(0, 0, 101000);
			const FVector End(0, 0, 99000);
			const FString Pawn(TEXT("Pawn"));
			UStaticMeshComponent* Component = Actor->GetStaticMeshComponent();

			Component->SetCollisionResponseToChannel(ECC_Visibility, ECR_Ignore);
			TestFalse(TEXT("Default trace misses an actor that ignores Visibility"), ULevelToolset::TraceWorld(Start, End, {}, {}).IsSet());
			TestTrue(TEXT("Pawn trace hits an actor that ignores Visibility"), ULevelToolset::TraceWorld(Start, End, {}, Pawn).IsSet());

			Component->SetCollisionResponseToChannel(ECC_Visibility, ECR_Block);
			Component->SetCollisionResponseToChannel(ECC_Pawn, ECR_Ignore);
			TestTrue(TEXT("Default trace hits an actor that ignores Pawn"), ULevelToolset::TraceWorld(Start, End, {}, {}).IsSet());
			TestFalse(TEXT("Pawn trace misses an actor that ignores Pawn"), ULevelToolset::TraceWorld(Start, End, {}, Pawn).IsSet());
		});

		It(TEXT("raises for an unknown, empty or disabled collision profile"), [this]()
		{
			const auto TraceError = [this](const FString& CollisionProfile)
			{
				return CaptureError([&CollisionProfile]()
				{
					ULevelToolset::TraceWorld(FVector(0, 0, 101000), FVector(0, 0, 99000), {}, CollisionProfile);
				});
			};
			TestTrue(TEXT("Unknown profile"), TraceError(TEXT("NotACollisionProfile")).Contains(TEXT("is not a collision profile")));
			TestTrue(TEXT("Empty profile"), TraceError(FString()).Contains(TEXT("is not a collision profile")));
			TestTrue(TEXT("Profile with no queries"), TraceError(TEXT("NoCollision")).Contains(TEXT("has collision queries disabled")));
		});
	});

	Describe(TEXT("SweepWorld"), [this]()
	{
		It(TEXT("sweeps a capsule that hits where a line misses, and reports a sweep that starts inside an actor"), [this]()
		{
			AStaticMeshActor* Actor = SpawnCubeActor(FVector(0, 0, 100000));
			if (Actor == nullptr)
			{
				return;
			}
			// The cube is 100 units wide, so a line 80 units off its center passes beside it and a 40 unit radius does not.
			const FVector Start(80, 0, 101000);
			const FVector End(80, 0, 99000);
			TestFalse(TEXT("Line misses"), ULevelToolset::TraceWorld(Start, End, {}, {}).IsSet());

			const TOptional<FTraceWorldHit> SphereHit = ULevelToolset::SweepWorld(Start, End, 40.0f, {}, {}, {});
			const TOptional<FTraceWorldHit> CapsuleHit = ULevelToolset::SweepWorld(Start, End, 40.0f, 100.0f, {}, {});
			if (TestTrue(TEXT("Sphere hits"), SphereHit.IsSet()) && TestTrue(TEXT("Capsule hits"), CapsuleHit.IsSet()))
			{
				TestTrue(TEXT("Sphere hit actor"), SphereHit->Actor == Actor);
				TestFalse(TEXT("Sphere starts clear"), SphereHit->bStartPenetrating);
				TestTrue(TEXT("Contact is on the cube"), FMath::IsNearlyEqual(SphereHit->Location.X, 50.0, 1.0));
				// The sphere touches the cube's edge 30 units off its own axis, so its center stops sqrt(40^2 - 30^2) above the top.
				TestEqual(TEXT("Distance is the travel of the sphere's center"), SphereHit->Distance, 923.54f, 1.0f);
				TestEqual(TEXT("Capsule stops a cylinder half height earlier"), CapsuleHit->Distance, SphereHit->Distance - 60.0f, 1.0f);
			}
			TestFalse(TEXT("Ignored actor is not swept"), ULevelToolset::SweepWorld(Start, End, 40.0f, {}, TArray<AActor*>{Actor}, {}).IsSet());

			const TOptional<FTraceWorldHit> PawnHit = ULevelToolset::SweepWorld(Start, End, 40.0f, 100.0f, {}, FString(TEXT("Pawn")));
			TestTrue(TEXT("Pawn profile hits"), PawnHit.IsSet() && PawnHit->Actor == Actor);

			// Simple collision is solid, so a sphere wholly inside the cube overlaps it.
			const FVector Center(0, 0, 100000);
			const TOptional<FTraceWorldHit> InsideHit = ULevelToolset::SweepWorld(Center, End, 40.0f, {}, {}, FString(TEXT("Pawn")));
			TestTrue(TEXT("Starts inside"), InsideHit.IsSet() && InsideHit->bStartPenetrating && FMath::IsNearlyZero(InsideHit->Distance));

			const TOptional<FTraceWorldHit> NoFitHit = ULevelToolset::SweepWorld(Center, Center, 40.0f, {}, {}, FString(TEXT("Pawn")));
			TestTrue(TEXT("Does not fit inside the cube"), NoFitHit.IsSet() && NoFitHit->bStartPenetrating);
			TestFalse(TEXT("Fits above the cube"), ULevelToolset::SweepWorld(Start, Start, 40.0f, {}, {}, FString(TEXT("Pawn"))).IsSet());
			TestFalse(TEXT("Complex collision misses a sphere wholly inside"), ULevelToolset::SweepWorld(Center, Center, 40.0f, {}, {}, {}).IsSet());

			const TOptional<FTraceWorldHit> InsideLineHit = ULevelToolset::TraceWorld(Center, End, {}, FString(TEXT("Pawn")));
			TestTrue(TEXT("Line starts inside"), InsideLineHit.IsSet() && InsideLineHit->bStartPenetrating);
		});

		It(TEXT("stops an upright capsule under an obstacle that a sphere of the same radius clears"), [this]()
		{
			AStaticMeshActor* Actor = SpawnCubeActor(FVector(0, 0, 100000));
			if (Actor == nullptr)
			{
				return;
			}
			// The path runs 70 units under the cube's bottom face: a 40 unit sphere clears it, a capsule 200 units tall does not.
			const FVector Start(-500, 0, 99880);
			const FVector End(500, 0, 99880);
			TestFalse(TEXT("Sphere passes under"), ULevelToolset::SweepWorld(Start, End, 40.0f, {}, {}, {}).IsSet());
			const TOptional<FTraceWorldHit> CapsuleHit = ULevelToolset::SweepWorld(Start, End, 40.0f, 100.0f, {}, {});
			TestTrue(TEXT("Capsule is stopped"), CapsuleHit.IsSet() && CapsuleHit->Actor == Actor && !CapsuleHit->bStartPenetrating);
		});

		It(TEXT("returns the nearest of two actors on a line and on a sweep"), [this]()
		{
			AStaticMeshActor* FarActor = SpawnCubeActor(FVector(0, 0, 100000));
			AStaticMeshActor* NearActor = SpawnCubeActor(FVector(0, 0, 100500));
			if (FarActor == nullptr || NearActor == nullptr)
			{
				return;
			}
			const FVector Start(0, 0, 101000);
			const FVector End(0, 0, 99000);
			const TOptional<FTraceWorldHit> LineHit = ULevelToolset::TraceWorld(Start, End, {}, {});
			TestTrue(TEXT("Line hits the nearest"), LineHit.IsSet() && LineHit->Actor == NearActor);
			const TOptional<FTraceWorldHit> SphereHit = ULevelToolset::SweepWorld(Start, End, 40.0f, {}, {}, {});
			TestTrue(TEXT("Sphere hits the nearest"), SphereHit.IsSet() && SphereHit->Actor == NearActor);
		});

		It(TEXT("raises for an invalid capsule"), [this]()
		{
			const auto SweepError = [this](float Radius, TOptional<float> HalfHeight)
			{
				return CaptureError([Radius, &HalfHeight]()
				{
					ULevelToolset::SweepWorld(FVector(0, 0, 101000), FVector(0, 0, 99000), Radius, HalfHeight, {}, {});
				});
			};
			TestTrue(TEXT("Radius of 0"), SweepError(0.0f, {}).Contains(TEXT("Radius must be greater than 0")));
			TestTrue(TEXT("Half height under the radius"), SweepError(40.0f, 10.0f).Contains(TEXT("HalfHeight must be at least Radius")));
		});
	});

	Describe(TEXT("MergeActors"), [this]()
	{
		It(TEXT("merges static mesh actors into a single mesh asset and actor"), [this]()
		{
			UStaticMesh* Cube = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cube.Cube"));
			if (!Cube)
			{
				AddInfo(TEXT("Skipped: /Engine/BasicShapes/Cube not found."));
				return;
			}
			AStaticMeshActor* ActorA = SpawnStaticMeshActor(FVector(0, 0, 100000));
			AStaticMeshActor* ActorB = SpawnStaticMeshActor(FVector(100, 0, 100000));
			if (!TestNotNull(TEXT("ActorA spawned"), ActorA) || !TestNotNull(TEXT("ActorB spawned"), ActorB))
			{
				return;
			}
			ActorA->GetStaticMeshComponent()->SetStaticMesh(Cube);
			ActorB->GetStaticMeshComponent()->SetStaticMesh(Cube);
			AStaticMeshActor* Merged = ULevelToolset::MergeActors({ActorA, ActorB}, Sandbox->Folder() + TEXT("/MergedMesh"));
			if (TestNotNull(TEXT("Merged actor created"), Merged))
			{
				SpawnedActors.Add(TStrongObjectPtr<AActor>(Merged));
				// MergeStaticMeshActors builds the new merged UStaticMesh via UStaticMesh::Build(),
				// which - unlike the pre-built /Engine/BasicShapes/Cube every other bounds-dependent
				// test in this Spec loads from disk - can launch an async build via
				// FStaticMeshCompilingManager (UStaticMesh::BatchBuild's LaunchAsyncBuild) whenever
				// async static mesh compilation is enabled, independent of -nullrhi/FApp::CanEverRender.
				// Force it to finish before reading bounds computed from that render data; a no-op if
				// nothing was queued.
				if (UStaticMesh* MergedMesh = Merged->GetStaticMeshComponent()->GetStaticMesh())
				{
					FStaticMeshCompilingManager::Get().FinishCompilation({MergedMesh});
				}
				FVector Origin, Extent;
				Merged->GetActorBounds(false, Origin, Extent);
				TestTrue(TEXT("Origin X ~50"), FMath::IsNearlyEqual(Origin.X, 50.0, 1.0));
				TestTrue(TEXT("Origin Y ~0"), FMath::IsNearlyEqual(Origin.Y, 0.0, 1.0));
				TestTrue(TEXT("Origin Z ~100000"), FMath::IsNearlyEqual(Origin.Z, 100000.0, 1.0));
				TestTrue(TEXT("Extent X ~100"), FMath::IsNearlyEqual(Extent.X, 100.0, 1.0));
				TestTrue(TEXT("Extent Y ~50"), FMath::IsNearlyEqual(Extent.Y, 50.0, 1.0));
				TestTrue(TEXT("Extent Z ~50"), FMath::IsNearlyEqual(Extent.Z, 50.0, 1.0));
			}
		});

		It(TEXT("rejects actors with no static mesh instead of crashing"), [this]()
		{
			const FVector Far(0, 0, 100000);
			AActor* ActorA = ULevelToolset::AddToSceneFromClass(AStaticMeshActor::StaticClass(), TEXT("Meshless1"), FTransform(Far));
			AActor* ActorB = ULevelToolset::AddToSceneFromClass(AStaticMeshActor::StaticClass(), TEXT("Meshless2"), FTransform(Far));
			if (!TestNotNull(TEXT("ActorA created"), ActorA) || !TestNotNull(TEXT("ActorB created"), ActorB))
			{
				return;
			}
			SpawnedActors.Add(TStrongObjectPtr<AActor>(ActorA));
			SpawnedActors.Add(TStrongObjectPtr<AActor>(ActorB));
			const FString Error = CaptureError([&]()
			{
				ULevelToolset::MergeActors(
					{Cast<AStaticMeshActor>(ActorA), Cast<AStaticMeshActor>(ActorB)}, Sandbox->Folder() + TEXT("/ShouldNotBeCreated"));
			});
			TestTrue(TEXT("Raises naming the static mesh guard"), Error.Contains(TEXT("static mesh")));
		});
	});

	Describe(TEXT("LevelInstances"), [this]()
	{
		It(TEXT("CreateLevelInstance creates an actor referencing an existing level"), [this]()
		{
			const FString SubLevelPath = Sandbox->Folder() + TEXT("/LISubLevel");
			const FString WorkingLevelPath = Sandbox->Folder() + TEXT("/LIWorkingLevel");
			Les()->NewLevel(SubLevelPath);
			Les()->NewLevel(WorkingLevelPath);

			ALevelInstance* LevelInstance = CreateLoadedLevelInstance(SubLevelPath, TEXT("TestLI"), FTransform());
			if (TestNotNull(TEXT("Created"), LevelInstance))
			{
				SpawnedActors.Add(TStrongObjectPtr<AActor>(LevelInstance));
				TestEqual(TEXT("Label matches"), LevelInstance->GetActorLabel(), FString(TEXT("TestLI")));
			}
		});

		It(TEXT("CreateLevelInstance fails when the level path does not exist"), [this]()
		{
			const ULevelInstanceAsyncResult* Result = ULevelToolset::CreateLevelInstance(TEXT("/Game/DoesNotExist_LevelToolsetTest"), TEXT("x"), FTransform());
			TestTrue(TEXT("Fails"), Result->Error.Contains(TEXT("does not exist")));
		});

		It(TEXT("CreateLevelInstance reports a play session on the result, without raising"), [this]()
		{
			const FString SubLevelPath = Sandbox->Folder() + TEXT("/") + FTestAssetSandbox::UniqueName(TEXT("PieSub"));
			if (!TestTrue(TEXT("Level created"), CreateSavedWPLevelWithActor(SubLevelPath, TEXT("PieSubActor"))))
			{
				return;
			}
			FPIESessionOptions Options;
			Options.WarmupSeconds = 0.1f;
			UE::EditorToolset::Testing::RunPlaySessionTest(*this,
				[Options]() { return UEditorAppToolset::StartPIE(Options); },
				[this, SubLevelPath]()
				{
					const ULevelInstanceAsyncResult* Result = nullptr;
					const FString Raised = CaptureError([&]()
					{
						Result = ULevelToolset::CreateLevelInstance(SubLevelPath, TEXT("PieLI"), FTransform());
					});
					TestEqual(TEXT("Nothing is raised"), Raised, FString());
					if (TestNotNull(TEXT("Result returned"), Result))
					{
						TestTrue(TEXT("The result carries the reason"), Result->Error.Contains(TEXT("PIE")));
					}
				});
		});

		It(TEXT("CreateLevelInstance completes once the level instance has loaded"), [this]()
		{
			const FString SubLevelPath = Sandbox->Folder() + TEXT("/") + FTestAssetSandbox::UniqueName(TEXT("AsyncSub"));
			const FString WorkingLevelPath = Sandbox->Folder() + TEXT("/") + FTestAssetSandbox::UniqueName(TEXT("AsyncWorking"));
			Les()->NewLevel(SubLevelPath);
			Les()->NewLevel(WorkingLevelPath);

			TStrongObjectPtr<ULevelInstanceAsyncResult> Result(
				ULevelToolset::CreateLevelInstance(SubLevelPath, TEXT("AsyncLI"), FTransform()));
			AddCommand(new FUntilCommand(
				[this, Result]() -> bool
				{
					if (!Result->bIsComplete)
					{
						return false;
					}
					TestTrue(TEXT("Completed without error"), Result->Error.IsEmpty());
					if (TestNotNull(TEXT("Level instance"), Result->Value.Get()))
					{
						SpawnedActors.Add(TStrongObjectPtr<AActor>(Result->Value.Get()));
						TestTrue(TEXT("Loaded on completion"), Result->Value->IsLoaded());
					}
					return true;
				},
				[this]() -> bool
				{
					AddError(TEXT("Timed out waiting for the level instance to load."));
					return true;
				},
				/*InTimeout=*/30.0f));
		});

		It(TEXT("LoadLevelInstance completes once an unloaded level instance has loaded"), [this]()
		{
			const FString SubLevelPath = Sandbox->Folder() + TEXT("/") + FTestAssetSandbox::UniqueName(TEXT("LoadVerbSub"));
			const FString WorkingLevelPath = Sandbox->Folder() + TEXT("/") + FTestAssetSandbox::UniqueName(TEXT("LoadVerbWorking"));
			Les()->NewLevel(SubLevelPath);
			Les()->NewLevel(WorkingLevelPath);
			ALevelInstance* LevelInstance = CreateLoadedLevelInstance(SubLevelPath, TEXT("LoadVerbLI"), FTransform());
			if (!TestNotNull(TEXT("Level instance created"), LevelInstance))
			{
				return;
			}
			SpawnedActors.Add(TStrongObjectPtr<AActor>(LevelInstance));

			UnloadLevelInstancesThen([this, LevelInstance]()
			{
				TestFalse(TEXT("Unloaded before the load"), LevelInstance->IsLoaded());
				LoadLevelInstanceThen(LevelInstance, [this, LevelInstance]()
				{
					TestTrue(TEXT("Loaded on completion"), LevelInstance->IsLoaded());
				});
			});
		});

		It(TEXT("UnloadLevelInstance completes once a loaded level instance has unloaded"), [this]()
		{
			const FString SubLevelPath = Sandbox->Folder() + TEXT("/") + FTestAssetSandbox::UniqueName(TEXT("UnloadVerbSub"));
			const FString WorkingLevelPath = Sandbox->Folder() + TEXT("/") + FTestAssetSandbox::UniqueName(TEXT("UnloadVerbWorking"));
			Les()->NewLevel(SubLevelPath);
			Les()->NewLevel(WorkingLevelPath);
			ALevelInstance* LevelInstance = CreateLoadedLevelInstance(SubLevelPath, TEXT("UnloadVerbLI"), FTransform());
			if (!TestNotNull(TEXT("Level instance created"), LevelInstance))
			{
				return;
			}
			SpawnedActors.Add(TStrongObjectPtr<AActor>(LevelInstance));
			TestTrue(TEXT("Starts loaded"), LevelInstance->IsLoaded());

			TStrongObjectPtr<UAsyncFunctionResultVoid> Result(ULevelToolset::UnloadLevelInstance(LevelInstance));
			AddCommand(new FUntilCommand(
				[this, Result, LevelInstance]() -> bool
				{
					if (!Result->bIsComplete)
					{
						return false;
					}
					TestTrue(TEXT("Completed without error"), Result->Error.IsEmpty());
					TestFalse(TEXT("Unloaded on completion"), LevelInstance->IsLoaded());
					return true;
				},
				[this]() -> bool
				{
					AddError(TEXT("Timed out waiting for the level instance to unload."));
					return true;
				},
				/*InTimeout=*/30.0f));
		});

		It(TEXT("LoadLevelInstance and UnloadLevelInstance complete immediately when already in the requested state"), [this]()
		{
			const FString SubLevelPath = Sandbox->Folder() + TEXT("/") + FTestAssetSandbox::UniqueName(TEXT("NoopVerbSub"));
			const FString WorkingLevelPath = Sandbox->Folder() + TEXT("/") + FTestAssetSandbox::UniqueName(TEXT("NoopVerbWorking"));
			Les()->NewLevel(SubLevelPath);
			Les()->NewLevel(WorkingLevelPath);
			ALevelInstance* LevelInstance = CreateLoadedLevelInstance(SubLevelPath, TEXT("NoopLI"), FTransform());
			if (!TestNotNull(TEXT("Level instance created"), LevelInstance))
			{
				return;
			}
			SpawnedActors.Add(TStrongObjectPtr<AActor>(LevelInstance));

			const UAsyncFunctionResultVoid* LoadResult = ULevelToolset::LoadLevelInstance(LevelInstance);
			TestTrue(TEXT("Load of a loaded level instance completes immediately"), LoadResult->bIsComplete && LoadResult->Error.IsEmpty());

			UnloadLevelInstancesThen([this, LevelInstance]()
			{
				const UAsyncFunctionResultVoid* UnloadResult = ULevelToolset::UnloadLevelInstance(LevelInstance);
				TestTrue(TEXT("Unload of an unloaded level instance completes immediately"), UnloadResult->bIsComplete && UnloadResult->Error.IsEmpty());
			});
		});

		It(TEXT("a load or unload still pending is cancelled by the opposite verb instead of winning"), [this]()
		{
			const FString SubLevelPath = Sandbox->Folder() + TEXT("/") + FTestAssetSandbox::UniqueName(TEXT("PendingVerbSub"));
			const FString WorkingLevelPath = Sandbox->Folder() + TEXT("/") + FTestAssetSandbox::UniqueName(TEXT("PendingVerbWorking"));
			Les()->NewLevel(SubLevelPath);
			Les()->NewLevel(WorkingLevelPath);
			ALevelInstance* LevelInstance = CreateLoadedLevelInstance(SubLevelPath, TEXT("PendingLI"), FTransform());
			if (!TestNotNull(TEXT("Level instance created"), LevelInstance))
			{
				return;
			}
			SpawnedActors.Add(TStrongObjectPtr<AActor>(LevelInstance));

			// Lets the subsystem run the requests that are still queued.
			auto AfterStreamingUpdates = [this](TFunction<void()> Then)
			{
				TSharedRef<int32> Frames = MakeShared<int32>(0);
				AddCommand(new FUntilCommand(
					[Frames, Then]() -> bool
					{
						if (++*Frames < 10)
						{
							return false;
						}
						Then();
						return true;
					},
					[this]() -> bool { AddError(TEXT("Timed out waiting for streaming updates.")); return true; },
					/*InTimeout=*/30.0f));
			};

			// A pending unload, cancelled by a load.
			const UAsyncFunctionResultVoid* UnloadResult = ULevelToolset::UnloadLevelInstance(LevelInstance);
			TestFalse(TEXT("Unload of a loaded level instance waits for the subsystem"), UnloadResult->bIsComplete);
			const UAsyncFunctionResultVoid* LoadResult = ULevelToolset::LoadLevelInstance(LevelInstance);
			TestTrue(TEXT("Load completes immediately, since the level is still loaded"), LoadResult->bIsComplete && LoadResult->Error.IsEmpty());
			AfterStreamingUpdates([this, LevelInstance, AfterStreamingUpdates]()
			{
				TestTrue(TEXT("The cancelled unload did not run"), LevelInstance->IsLoaded());

				// A pending load, cancelled by an unload.
				UnloadLevelInstancesThen([this, LevelInstance, AfterStreamingUpdates]()
				{
					const UAsyncFunctionResultVoid* PendingLoad = ULevelToolset::LoadLevelInstance(LevelInstance);
					TestFalse(TEXT("Load of an unloaded level instance waits for the subsystem"), PendingLoad->bIsComplete);
					const UAsyncFunctionResultVoid* Unload = ULevelToolset::UnloadLevelInstance(LevelInstance);
					TestTrue(TEXT("Unload completes immediately, since the level is still unloaded"), Unload->bIsComplete && Unload->Error.IsEmpty());
					AfterStreamingUpdates([this, LevelInstance]()
					{
						TestFalse(TEXT("The cancelled load did not run"), LevelInstance->IsLoaded());
					});
				});
			});
		});

		It(TEXT("LoadLevelInstance and UnloadLevelInstance fail for an actor that is not a level instance"), [this]()
		{
			AActor* Plain = SpawnTestActor();
			if (!TestNotNull(TEXT("Actor spawned"), Plain))
			{
				return;
			}
			const UAsyncFunctionResultVoid* LoadResult = ULevelToolset::LoadLevelInstance(Plain);
			TestTrue(TEXT("Load fails"), LoadResult->Error.Contains(TEXT("LevelInstanceInterface")));
			const UAsyncFunctionResultVoid* UnloadResult = ULevelToolset::UnloadLevelInstance(Plain);
			TestTrue(TEXT("Unload fails"), UnloadResult->Error.Contains(TEXT("LevelInstanceInterface")));
			const UAsyncFunctionResultVoid* NullResult = ULevelToolset::UnloadLevelInstance(nullptr);
			TestTrue(TEXT("Unload fails for null"), NullResult->Error.Contains(TEXT("LevelInstanceInterface")));
		});

		It(TEXT("a level instance being edited counts as loaded, and cannot be unloaded"), [this]()
		{
			const FString SubLevelPath = Sandbox->Folder() + TEXT("/") + FTestAssetSandbox::UniqueName(TEXT("EditingVerbSub"));
			const FString WorkingLevelPath = Sandbox->Folder() + TEXT("/") + FTestAssetSandbox::UniqueName(TEXT("EditingVerbWorking"));
			Les()->NewLevel(SubLevelPath);
			Les()->NewLevel(WorkingLevelPath);
			ALevelInstance* LevelInstance = CreateLoadedLevelInstance(SubLevelPath, TEXT("EditingVerbLI"), FTransform());
			if (!TestNotNull(TEXT("Level instance created"), LevelInstance))
			{
				return;
			}
			SpawnedActors.Add(TStrongObjectPtr<AActor>(LevelInstance));
			ULevelToolset::EditLevelInstance(LevelInstance);
			ON_SCOPE_EXIT { ULevelToolset::CommitLevelInstance(LevelInstance, /*bDiscard=*/true); };

			const UAsyncFunctionResultVoid* LoadResult = ULevelToolset::LoadLevelInstance(LevelInstance);
			TestTrue(TEXT("Load completes immediately, as it is already loaded"), LoadResult->bIsComplete && LoadResult->Error.IsEmpty());
			const UAsyncFunctionResultVoid* UnloadResult = ULevelToolset::UnloadLevelInstance(LevelInstance);
			TestTrue(TEXT("Unload is refused immediately"), UnloadResult->bIsComplete && UnloadResult->Error.Contains(TEXT("being edited")));
		});

		It(TEXT("LoadLevelInstance fails immediately when loading is disabled for the level instance"), [this]()
		{
			const FString SubLevelPath = Sandbox->Folder() + TEXT("/") + FTestAssetSandbox::UniqueName(TEXT("DisabledLoadSub"));
			const FString WorkingLevelPath = Sandbox->Folder() + TEXT("/") + FTestAssetSandbox::UniqueName(TEXT("DisabledLoadWorking"));
			Les()->NewLevel(SubLevelPath);
			Les()->NewLevel(WorkingLevelPath);
			ALevelInstance* LevelInstance = CreateLoadedLevelInstance(SubLevelPath, TEXT("DisabledLoadLI"), FTransform());
			if (!TestNotNull(TEXT("Level instance created"), LevelInstance))
			{
				return;
			}
			SpawnedActors.Add(TStrongObjectPtr<AActor>(LevelInstance));

			UnloadLevelInstancesThen([this, LevelInstance]()
			{
				// Preview actors don't load their level.
				LevelInstance->bIsEditorPreviewActor = true;
				const UAsyncFunctionResultVoid* Result = ULevelToolset::LoadLevelInstance(LevelInstance);
				TestTrue(TEXT("Fails without waiting"), Result->bIsComplete && Result->Error.Contains(TEXT("disabled")));
				LevelInstance->bIsEditorPreviewActor = false;
			});
		});

		It(TEXT("IsLevelInstanceLoaded reports whether a level instance's level is loaded"), [this]()
		{
			const FString SubLevelPath = Sandbox->Folder() + TEXT("/") + FTestAssetSandbox::UniqueName(TEXT("IsLoadedSub"));
			const FString WorkingLevelPath = Sandbox->Folder() + TEXT("/") + FTestAssetSandbox::UniqueName(TEXT("IsLoadedWorking"));
			Les()->NewLevel(SubLevelPath);
			Les()->NewLevel(WorkingLevelPath);
			ALevelInstance* LevelInstance = CreateLoadedLevelInstance(SubLevelPath, TEXT("IsLoadedLI"), FTransform());
			if (!TestNotNull(TEXT("Level instance created"), LevelInstance))
			{
				return;
			}
			SpawnedActors.Add(TStrongObjectPtr<AActor>(LevelInstance));
			TestTrue(TEXT("Loaded after creation"), ULevelToolset::IsLevelInstanceLoaded(LevelInstance));

			// Its actors are in memory while it is being edited, even though the engine calls it unloaded.
			ULevelToolset::EditLevelInstance(LevelInstance);
			TestTrue(TEXT("Loaded while being edited"), ULevelToolset::IsLevelInstanceLoaded(LevelInstance));
			ULevelToolset::CommitLevelInstance(LevelInstance, /*bDiscard=*/true);

			UnloadLevelInstancesThen([this, LevelInstance]()
			{
				TestFalse(TEXT("Not loaded after unloading"), ULevelToolset::IsLevelInstanceLoaded(LevelInstance));
				LoadLevelInstanceThen(LevelInstance, [this, LevelInstance]()
				{
					TestTrue(TEXT("Loaded again after loading"), ULevelToolset::IsLevelInstanceLoaded(LevelInstance));
				});
			});
		});

		It(TEXT("IsLevelInstanceLoaded raises for an actor that is not a level instance"), [this]()
		{
			AActor* Plain = SpawnTestActor();
			if (!TestNotNull(TEXT("Actor spawned"), Plain))
			{
				return;
			}
			const FString Error = CaptureError([&]() { ULevelToolset::IsLevelInstanceLoaded(Plain); });
			TestTrue(TEXT("Raises"), Error.Contains(TEXT("LevelInstanceInterface")));
			const FString NullError = CaptureError([&]() { ULevelToolset::IsLevelInstanceLoaded(nullptr); });
			TestTrue(TEXT("Raises for null"), NullError.Contains(TEXT("LevelInstanceInterface")));
		});

		It(TEXT("EditLevelInstance/CommitLevelInstance round-trip: save persists, discard reverts"), [this]()
		{
			const FString SubLevelPath = Sandbox->Folder() + TEXT("/LIEditSubLevel");
			const FString WorkingLevelPath = Sandbox->Folder() + TEXT("/LIEditWorkingLevel");
			Les()->NewLevel(SubLevelPath);
			Les()->NewLevel(WorkingLevelPath);

			ALevelInstance* LevelInstance = CreateLoadedLevelInstance(SubLevelPath, TEXT("EditLI"), FTransform());
			if (!TestNotNull(TEXT("Created"), LevelInstance))
			{
				return;
			}
			SpawnedActors.Add(TStrongObjectPtr<AActor>(LevelInstance));
			Les()->SaveCurrentLevel();

			ULevelToolset::EditLevelInstance(LevelInstance);
			AActor* Inner = ULevelToolset::AddToSceneFromClass(AActor::StaticClass(), TEXT("InnerLIActor"), FTransform());
			if (!TestNotNull(TEXT("Inner actor created"), Inner))
			{
				return;
			}

			// Commit with discard: the inner actor must not persist.
			ULevelToolset::CommitLevelInstance(LevelInstance, /*bDiscard=*/true);
			FActorSearchFilter FindInner;
			FindInner.Name = TEXT("InnerLIActor");
			TestEqual(TEXT("Discarded: not found"), ULevelToolset::FindActors(FindInner).Num(), 0);

			// Re-edit, re-add, commit with save: it must persist and edit mode must exit.
			ULevelToolset::EditLevelInstance(LevelInstance);
			AActor* Inner2 = ULevelToolset::AddToSceneFromClass(AActor::StaticClass(), TEXT("InnerLIActor"), FTransform());
			if (!TestNotNull(TEXT("Second inner actor created"), Inner2))
			{
				return;
			}
			ULevelToolset::CommitLevelInstance(LevelInstance);
			TestEqual(TEXT("Saved: found once"), ULevelToolset::FindActors(FindInner).Num(), 1);
		});

		It(TEXT("EditLevelInstance/CommitLevelInstance accept a level instance subclass through its interface"), [this]()
		{
			const FString SubLevelPath = Sandbox->Folder() + TEXT("/LISubclassSubLevel");
			const FString WorkingLevelPath = Sandbox->Folder() + TEXT("/LISubclassWorkingLevel");
			Les()->NewLevel(SubLevelPath);
			Les()->NewLevel(WorkingLevelPath);

			AActor* Actor = ULevelToolset::AddToSceneFromClass(
				ALevelToolsetTestLevelInstance::StaticClass(), TEXT("SubclassLI"), FTransform());
			if (!TestNotNull(TEXT("Created"), Actor))
			{
				return;
			}
			SpawnedActors.Add(TStrongObjectPtr<AActor>(Actor));
			ALevelInstance* LevelInstance = CastChecked<ALevelInstance>(Actor);
			if (!TestTrue(TEXT("World asset assigned"), LevelInstance->SetWorldAsset(TSoftObjectPtr<UWorld>(FSoftObjectPath(SubLevelPath + TEXT(".") + FPackageName::GetShortName(SubLevelPath))))))
			{
				return;
			}
			Les()->SaveCurrentLevel();

			ULevelToolset::EditLevelInstance(Actor);
			TestNotNull(TEXT("Editing"), UWorld::GetSubsystem<ULevelInstanceSubsystem>(Actor->GetWorld())->GetEditingLevelInstance());
			ULevelToolset::CommitLevelInstance(Actor, /*bDiscard=*/true);
			TestNull(TEXT("No longer editing"), UWorld::GetSubsystem<ULevelInstanceSubsystem>(Actor->GetWorld())->GetEditingLevelInstance());
		});

		It(TEXT("EditLevelInstance/CommitLevelInstance raise for an actor that is not a level instance"), [this]()
		{
			AActor* Plain = ULevelToolset::AddToSceneFromClass(AActor::StaticClass(), TEXT("NotALI"), FTransform());
			if (!TestNotNull(TEXT("Created"), Plain))
			{
				return;
			}
			SpawnedActors.Add(TStrongObjectPtr<AActor>(Plain));

			const FString EditError = CaptureError([&]() { ULevelToolset::EditLevelInstance(Plain); });
			TestTrue(TEXT("Edit raises"), EditError.Contains(TEXT("LevelInstanceInterface")));
			const FString CommitError = CaptureError([&]() { ULevelToolset::CommitLevelInstance(Plain); });
			TestTrue(TEXT("Commit raises"), CommitError.Contains(TEXT("LevelInstanceInterface")));
			const FString NullError = CaptureError([&]() { ULevelToolset::EditLevelInstance(nullptr); });
			TestTrue(TEXT("Null raises"), NullError.Contains(TEXT("LevelInstanceInterface")));
		});

		It(TEXT("FindActors finds an actor inside a level instance that is not in edit mode"), [this]()
		{
			AActor* Inner = CreateNonEditingLevelInstanceInnerActor(TEXT("NonEditingLIActor"));
			if (TestNotNull(TEXT("Inner actor resolved via its descriptor"), Inner))
			{
				TestEqual(TEXT("Label matches"), Inner->GetActorLabel(), FString(TEXT("NonEditingLIActor")));
			}
		});

		It(TEXT("FindActors finds an actor nested inside a level instance's own child-container descriptor "
			"in a world-partition level"), [this]()
		{
			// The actor lives only in the sub-level's own saved content, added while that sub-level
			// (not a level instance edit) is the current editor world - it's never spawned live in
			// the working level, so it's reachable only via the level instance's own descriptor.
			const FString SubLevelPath = Sandbox->Folder() + TEXT("/") + FTestAssetSandbox::UniqueName(TEXT("ChildContainerSub"));
			const FString WorkingLevelPath = Sandbox->Folder() + TEXT("/") + FTestAssetSandbox::UniqueName(TEXT("ChildContainerWorking"));
			const TCHAR* Name = TEXT("ChildContainerInnerActor");

			// The sub-level must itself be world-partition enabled: IsChildContainerInstanceInternal
			// only treats a level instance as a "child container instance" when its referenced level
			// uses external actors/actor descriptors, regardless of the working level's own status.
			Les()->NewLevel(SubLevelPath, /*bWorldPartition=*/true);
			AActor* SubLevelActor = ULevelToolset::AddToSceneFromClass(AActor::StaticClass(), Name, FTransform());
			if (!TestNotNull(TEXT("Sub-level actor created"), SubLevelActor))
			{
				return;
			}
			const FString Path = SubLevelActor->GetPathName();
			Les()->SaveCurrentLevel();

			Les()->NewLevel(WorkingLevelPath, /*bWorldPartition=*/true);
			ALevelInstance* LevelInstance = CreateLoadedLevelInstance(SubLevelPath, TEXT("ChildContainerLI"), FTransform());
			if (!TestNotNull(TEXT("Level instance created"), LevelInstance))
			{
				return;
			}
			SpawnedActors.Add(TStrongObjectPtr<AActor>(LevelInstance));
			Les()->SaveCurrentLevel();

			UnloadLevelInstancesThen([this, Name, Path]()
			{
				FActorSearchFilter Filter;
				Filter.Name = Name;
				const TArray<FActorDesc> Found = ULevelToolset::FindActors(Filter);
				if (TestEqual(TEXT("Found via the level instance's own child-container descriptor"), Found.Num(), 1))
				{
					TestEqual(TEXT("Path matches"), Found[0].ActorPath.ToString(), Path);
				}
			});
		});

		It(TEXT("FindActors returns one descriptor per placement of a level that is instanced more than once"), [this]()
		{
			const FString SubLevelPath = Sandbox->Folder() + TEXT("/") + FTestAssetSandbox::UniqueName(TEXT("RepeatSub"));
			const FString WorkingLevelPath = Sandbox->Folder() + TEXT("/") + FTestAssetSandbox::UniqueName(TEXT("RepeatWorking"));
			const TCHAR* Name = TEXT("RepeatedInnerActor");
			const FString Folder = TEXT("RepeatedFolder");
			if (!TestTrue(TEXT("Sub-level created"), CreateSavedWPLevelWithActor(SubLevelPath, Name, *Folder))
				|| !TestTrue(TEXT("Two placements created"), PlaceLevelInstances(SubLevelPath, WorkingLevelPath, 2)))
			{
				return;
			}

			UnloadLevelInstancesThen([this, Name, Folder]()
			{
				FActorSearchFilter Filter;
				Filter.Name = Name;
				const TArray<FActorDesc> Found = ULevelToolset::FindActors(Filter);
				if (!TestEqual(TEXT("One descriptor per placement"), Found.Num(), 2))
				{
					return;
				}
				TestEqual(TEXT("Placements share the source actor guid"), Found[0].Guid, Found[1].Guid);
				TestEqual(TEXT("Placements share the saved actor path"), Found[0].ActorPath, Found[1].ActorPath);
				TestTrue(TEXT("First instance guid is valid"), Found[0].InstanceGuid.IsValid());
				TestTrue(TEXT("Second instance guid is valid"), Found[1].InstanceGuid.IsValid());
				TestNotEqual(TEXT("Placements have distinct instance guids"), Found[0].InstanceGuid, Found[1].InstanceGuid);

				// Each placement resolves to its own parent.
				const FActorDesc FirstParent = ULevelToolset::GetParentLevelInstance(Found[0]);
				const FActorDesc SecondParent = ULevelToolset::GetParentLevelInstance(Found[1]);
				TestNotEqual(TEXT("Placements have distinct parents"), FirstParent.InstanceGuid, SecondParent.InstanceGuid);
				TSet<FString> ParentLabels = {FirstParent.Label.ToString(), SecondParent.Label.ToString()};
				TestTrue(TEXT("Parents are the placed level instances"),
					ParentLabels.Contains(TEXT("PlacedLI0")) && ParentLabels.Contains(TEXT("PlacedLI1")));

				// Each descriptor belongs to the placement whose container id produced its instance guid. Neither
				// that nor the placement's own guid comes from the descriptor's parent guid, so a wrong one fails.
				for (int32 Index = 0; Index < Found.Num(); ++Index)
				{
					const ALevelInstance* Placement = nullptr;
					for (TActorIterator<ALevelInstance> It(EditorWorld()); It && !Placement; ++It)
					{
						if (FActorContainerID(FActorContainerID(), It->GetActorGuid()).GetActorGuid(Found[Index].Guid) == Found[Index].InstanceGuid)
						{
							Placement = *It;
						}
					}
					if (!Placement)
					{
						AddError(TEXT("Descriptor's placement not found."));
						continue;
					}
					TestEqual(TEXT("Descriptor's parent guid is the placement that holds it"),
						Found[Index].ParentInstanceGuid.Get(FGuid()), Placement->GetActorInstanceGuid());
					TestEqual(TEXT("GetParentLevelInstance returns the placement that holds it"),
						ULevelToolset::GetParentLevelInstance(Found[Index]).InstanceGuid, Placement->GetActorInstanceGuid());
				}

				// Each placement has its own copy of the folder, holding that placement's actor.
				TSet<FString> FolderOwners;
				for (const FSceneFolderGroup& Listed : ULevelToolset::GetFolders())
				{
					if (Listed.Paths.Contains(Folder))
					{
						FolderOwners.Add(Listed.LevelInstance.Label.ToString());
						TestEqual(TEXT("Each copy of the folder holds one actor"),
							ULevelToolset::GetActorsInFolder(Folder, false, Listed.LevelInstance).Num(), 1);
					}
				}
				TestTrue(TEXT("One copy of the folder per placement"),
					FolderOwners.Num() == 2 && FolderOwners.Contains(TEXT("PlacedLI0")) && FolderOwners.Contains(TEXT("PlacedLI1")));
			});
		});

		It(TEXT("FindActors, LoadActors and GetParentLevelInstance distinguish loaded placements of a level that is instanced more than once"), [this]()
		{
			// Without World Partition in the working level, level instance contents load with the instance.
			const FString SubLevelPath = Sandbox->Folder() + TEXT("/") + FTestAssetSandbox::UniqueName(TEXT("LoadedRepeatSub"));
			const FString WorkingLevelPath = Sandbox->Folder() + TEXT("/") + FTestAssetSandbox::UniqueName(TEXT("LoadedRepeatWorking"));
			const TCHAR* Name = TEXT("LoadedRepeatInnerActor");
			Les()->NewLevel(SubLevelPath);
			if (!TestNotNull(TEXT("Sub-level actor created"), ULevelToolset::AddToSceneFromClass(AActor::StaticClass(), Name, FTransform())))
			{
				return;
			}
			Les()->SaveCurrentLevel();
			if (!TestTrue(TEXT("Two placements created"), PlaceLevelInstances(SubLevelPath, WorkingLevelPath, 2, /*bWorkingLevelWorldPartition=*/false)))
			{
				return;
			}

			FActorSearchFilter Filter;
			Filter.Name = Name;
			const TArray<FActorDesc> Found = ULevelToolset::FindActors(Filter);
			if (!TestEqual(TEXT("One descriptor per placement"), Found.Num(), 2))
			{
				return;
			}
			TestNotEqual(TEXT("Placements have distinct instance guids"), Found[0].InstanceGuid, Found[1].InstanceGuid);

			const TArray<AActor*> Loaded = LoadActors(Found);
			if (TestEqual(TEXT("Both placements resolve to loaded actors"), Loaded.Num(), 2))
			{
				TestNotEqual(TEXT("Distinct actors"), Loaded[0], Loaded[1]);
				TestEqual(TEXT("First descriptor resolves to its own actor"), Loaded[0]->GetActorInstanceGuid(), Found[0].InstanceGuid);
				TestEqual(TEXT("Second descriptor resolves to its own actor"), Loaded[1]->GetActorInstanceGuid(), Found[1].InstanceGuid);
			}

			const FActorDesc FirstParent = ULevelToolset::GetParentLevelInstance(Found[0]);
			const FActorDesc SecondParent = ULevelToolset::GetParentLevelInstance(Found[1]);
			TestNotEqual(TEXT("Placements have distinct parents"), FirstParent.InstanceGuid, SecondParent.InstanceGuid);
			TSet<FString> ParentLabels = {FirstParent.Label.ToString(), SecondParent.Label.ToString()};
			TestTrue(TEXT("Parents are the placed level instances"),
				ParentLabels.Contains(TEXT("PlacedLI0")) && ParentLabels.Contains(TEXT("PlacedLI1")));

			// A loaded actor's parent is the level instance whose loaded level holds it, which doesn't depend on
			// the descriptor's parent guid or on how the descriptor was built.
			if (Loaded.Num() != Found.Num())
			{
				return;
			}
			TArray<FGuid> ExpectedParents;
			for (int32 Index = 0; Index < Found.Num(); ++Index)
			{
				const ALevelInstance* Placement = nullptr;
				for (TActorIterator<ALevelInstance> It(EditorWorld()); It && !Placement; ++It)
				{
					if (It->GetLoadedLevel() == Loaded[Index]->GetLevel())
					{
						Placement = *It;
					}
				}
				if (!Placement)
				{
					AddError(TEXT("Loaded actor's placement not found."));
					return;
				}
				ExpectedParents.Add(Placement->GetActorInstanceGuid());
				TestEqual(TEXT("Descriptor's parent guid is the placement that holds the actor"),
					Found[Index].ParentInstanceGuid.Get(FGuid()), ExpectedParents[Index]);
			}

			// The descriptors recorded their parent while the actors were loaded, so it still names the right
			// level instance once they unload.
			UnloadLevelInstancesThen([this, Found, ExpectedParents]()
			{
				for (int32 Index = 0; Index < Found.Num(); ++Index)
				{
					TestEqual(TEXT("Descriptor's parent is still its placement after the level instances unload"),
						ULevelToolset::GetParentLevelInstance(Found[Index]).InstanceGuid, ExpectedParents[Index]);
				}
			});
		});

		It(TEXT("a descriptor from a level instance placed in a world that is not World Partition records the level instance as its parent"), [this]()
		{
			const FString SubLevelPath = Sandbox->Folder() + TEXT("/") + FTestAssetSandbox::UniqueName(TEXT("NonWPParentSub"));
			const FString WorkingLevelPath = Sandbox->Folder() + TEXT("/") + FTestAssetSandbox::UniqueName(TEXT("NonWPParentWorking"));
			if (!TestTrue(TEXT("Sub-level created"), CreateSavedWPLevelWithActor(SubLevelPath, TEXT("NonWPParentInnerActor"))))
			{
				return;
			}
			Les()->NewLevel(WorkingLevelPath);
			ALevelInstance* LevelInstance = CreateLoadedLevelInstance(SubLevelPath, TEXT("NonWPParentLI"), FTransform());
			if (!TestNotNull(TEXT("Level instance created"), LevelInstance))
			{
				return;
			}
			SpawnedActors.Add(TStrongObjectPtr<AActor>(LevelInstance));

			ULevel* InstanceLevel = LevelInstance->GetLoadedLevel();
			UWorldPartition* InstanceWorldPartition = InstanceLevel ? InstanceLevel->GetWorldPartition() : nullptr;
			UActorDescContainerInstance* Container = InstanceWorldPartition ? InstanceWorldPartition->GetActorDescContainerInstance() : nullptr;
			if (!Container)
			{
				AddError(TEXT("The level instance's level has no actor descriptor container."));
				return;
			}
			// The case under test: the container belongs to a level instance but has no parent container.
			TestNull(TEXT("No parent container instance"), Container->GetParentContainerInstance());
			TestTrue(TEXT("Container has an owning actor"), Container->GetContainerActorGuid().IsValid());

			int32 Checked = 0;
			for (UActorDescContainerInstance::TConstIterator<> It(Container); It; ++It)
			{
				const FActorDesc Desc(**It);
				TestEqual(TEXT("Descriptor records the level instance as its parent"),
					Desc.ParentInstanceGuid.Get(FGuid()), LevelInstance->GetActorInstanceGuid());
				++Checked;
			}
			TestTrue(TEXT("Checked at least one descriptor"), Checked > 0);
		});

		Describe(TEXT("GetParentLevelInstance across world and level types"), [this]()
		{
			// World Partition and regular worlds, holding World Partition and regular level instances, flat and nested.
			for (const bool bMainWorldPartition : {true, false})
			{
				for (const bool bAssetWorldPartition : {true, false})
				{
					for (const bool bNested : {false, true})
					{
						for (const bool bLevelStreaming : {false, true})
						{
							FParentCase Case;
							Case.bMainWorldPartition = bMainWorldPartition;
							Case.bAssetWorldPartition = bAssetWorldPartition;
							Case.bNested = bNested;
							Case.bLevelStreaming = bLevelStreaming;
							It(*Case.Name(), [this, Case]() { RunParentCase(Case); });
						}
					}
				}
			}
		});

		It(TEXT("FindActors and the actor resolver treat an actor in a hidden level instance level as loaded"), [this]()
		{
			const FString SubLevelPath = Sandbox->Folder() + TEXT("/") + FTestAssetSandbox::UniqueName(TEXT("HiddenLevelSub"));
			const FString WorkingLevelPath = Sandbox->Folder() + TEXT("/") + FTestAssetSandbox::UniqueName(TEXT("HiddenLevelWorking"));
			const TCHAR* Name = TEXT("HiddenLevelInnerActor");
			Les()->NewLevel(SubLevelPath);
			if (!TestNotNull(TEXT("Sub-level actor created"), ULevelToolset::AddToSceneFromClass(AActor::StaticClass(), Name, FTransform())))
			{
				return;
			}
			Les()->SaveCurrentLevel();
			Les()->NewLevel(WorkingLevelPath);
			ALevelInstance* LevelInstance = CreateLoadedLevelInstance(SubLevelPath, TEXT("HiddenLevelLI"), FTransform());
			if (!TestNotNull(TEXT("Level instance created"), LevelInstance))
			{
				return;
			}
			SpawnedActors.Add(TStrongObjectPtr<AActor>(LevelInstance));

			FActorSearchFilter Filter;
			Filter.Name = Name;
			const TArray<FActorDesc> Found = ULevelToolset::FindActors(Filter);
			ULevel* InstanceLevel = LevelInstance->GetLoadedLevel();
			if (!TestEqual(TEXT("Actor found while its level is visible"), Found.Num(), 1)
				|| !TestNotNull(TEXT("Level instance level"), InstanceLevel))
			{
				return;
			}

			EditorLevelUtils::SetLevelVisibility(InstanceLevel, /*bShouldBeVisible=*/false, /*bForceLayersVisible=*/false);
			ON_SCOPE_EXIT { EditorLevelUtils::SetLevelVisibility(InstanceLevel, true, false); };
			const TArray<FActorDesc> FoundHidden = ULevelToolset::FindActors(Filter);
			if (TestEqual(TEXT("Still found, once, while its level is hidden"), FoundHidden.Num(), 1))
			{
				TestEqual(TEXT("Same placement"), FoundHidden[0].InstanceGuid, Found[0].InstanceGuid);
			}
			const TArray<AActor*> Loaded = LoadActors(Found);
			if (TestEqual(TEXT("Resolves to the loaded actor"), Loaded.Num(), 1))
			{
				TestEqual(TEXT("Same actor"), Loaded[0]->GetActorInstanceGuid(), Found[0].InstanceGuid);
			}
		});

		It(TEXT("FindActors keeps a nested level instance's placements distinct when its parent level is instanced twice"), [this]()
		{
			const FString InnerLevelPath = Sandbox->Folder() + TEXT("/") + FTestAssetSandbox::UniqueName(TEXT("NestedInner"));
			const FString OuterLevelPath = Sandbox->Folder() + TEXT("/") + FTestAssetSandbox::UniqueName(TEXT("NestedOuter"));
			const FString WorkingLevelPath = Sandbox->Folder() + TEXT("/") + FTestAssetSandbox::UniqueName(TEXT("NestedWorking"));
			const TCHAR* Name = TEXT("NestedRepeatedInnerActor");
			if (!TestTrue(TEXT("Inner level created"), CreateSavedWPLevelWithActor(InnerLevelPath, Name)))
			{
				return;
			}
			Les()->NewLevel(OuterLevelPath, /*bWorldPartition=*/true);
			if (!TestNotNull(TEXT("Inner level instance placed in the outer level"),
				CreateLoadedLevelInstance(InnerLevelPath, TEXT("NestedInnerLI"), FTransform())))
			{
				return;
			}
			Les()->SaveCurrentLevel();
			if (!TestTrue(TEXT("Two outer placements created"), PlaceLevelInstances(OuterLevelPath, WorkingLevelPath, 2)))
			{
				return;
			}

			UnloadLevelInstancesThen([this, Name]()
			{
				FActorSearchFilter Filter;
				Filter.Name = Name;
				const TArray<FActorDesc> Found = ULevelToolset::FindActors(Filter);
				if (!TestEqual(TEXT("One descriptor per outer placement"), Found.Num(), 2))
				{
					return;
				}
				TestEqual(TEXT("Placements share the source actor guid"), Found[0].Guid, Found[1].Guid);
				TestNotEqual(TEXT("Nested placements have distinct instance guids"), Found[0].InstanceGuid, Found[1].InstanceGuid);

				// Climb actor -> nested level instance -> outer placement; only instance guids differ between copies.
				TSet<FString> OuterLabels;
				TSet<FGuid> NestedParentGuids;
				for (const FActorDesc& Desc : Found)
				{
					const FActorDesc NestedParent = ULevelToolset::GetParentLevelInstance(Desc);
					TestEqual(TEXT("Parent is the nested level instance"), NestedParent.Label.ToString(), FString(TEXT("NestedInnerLI")));
					NestedParentGuids.Add(NestedParent.InstanceGuid);
					OuterLabels.Add(ULevelToolset::GetParentLevelInstance(NestedParent).Label.ToString());
				}
				TestEqual(TEXT("Each copy has its own nested level instance"), NestedParentGuids.Num(), 2);
				TestTrue(TEXT("Grandparents are the outer placements"),
					OuterLabels.Contains(TEXT("PlacedLI0")) && OuterLabels.Contains(TEXT("PlacedLI1")));

				// The labels above can't tell which placement holds which copy. Work that out from the container
				// ids that produced the instance guids, which doesn't involve any descriptor's parent guid.
				FActorSearchFilter NestedFilter;
				NestedFilter.Name = TEXT("NestedInnerLI");
				const TArray<FActorDesc> NestedLevelInstances = ULevelToolset::FindActors(NestedFilter);
				if (!TestEqual(TEXT("One nested level instance per outer placement"), NestedLevelInstances.Num(), 2))
				{
					return;
				}
				const FGuid NestedGuid = NestedLevelInstances[0].Guid;
				for (const FActorDesc& Desc : Found)
				{
					const ALevelInstance* Outer = nullptr;
					FGuid ExpectedNested;
					for (TActorIterator<ALevelInstance> It(EditorWorld()); It && !Outer; ++It)
					{
						const FActorContainerID OuterID(FActorContainerID(), It->GetActorGuid());
						if (FActorContainerID(OuterID, NestedGuid).GetActorGuid(Desc.Guid) == Desc.InstanceGuid)
						{
							Outer = *It;
							ExpectedNested = OuterID.GetActorGuid(NestedGuid);
						}
					}
					if (!Outer)
					{
						AddError(TEXT("Outer placement holding the copy not found."));
						continue;
					}
					TestEqual(TEXT("Descriptor's parent guid is the nested level instance of its own outer placement"),
						Desc.ParentInstanceGuid.Get(FGuid()), ExpectedNested);
					const FActorDesc NestedParent = ULevelToolset::GetParentLevelInstance(Desc);
					TestEqual(TEXT("Parent lookup returns that nested level instance"), NestedParent.InstanceGuid, ExpectedNested);
					TestEqual(TEXT("Nested level instance's parent guid is its outer placement"),
						NestedParent.ParentInstanceGuid.Get(FGuid()), Outer->GetActorInstanceGuid());
					TestEqual(TEXT("Its parent lookup returns the outer placement"),
						ULevelToolset::GetParentLevelInstance(NestedParent).InstanceGuid, Outer->GetActorInstanceGuid());
				}
			});
		});

		It(TEXT("GetParentLevelInstance raises for an actor that is not inside a level instance"), [this]()
		{
			AActor* Actor = SpawnTestActor();
			if (!TestNotNull(TEXT("Actor spawned"), Actor))
			{
				return;
			}
			const FString Label = FTestAssetSandbox::UniqueName(TEXT("NotInLevelInstance"));
			Actor->SetActorLabel(Label);
			FActorSearchFilter Filter;
			Filter.Name = Label;
			const TArray<FActorDesc> Found = ULevelToolset::FindActors(Filter);
			if (!TestEqual(TEXT("Actor found"), Found.Num(), 1))
			{
				return;
			}
			// A top-level descriptor records that its parent is the world, with an invalid guid.
			TestTrue(TEXT("Top-level descriptor records its parent"), Found[0].ParentInstanceGuid.IsSet());
			TestFalse(TEXT("Top-level descriptor's parent is the world"), Found[0].ParentInstanceGuid.Get(FGuid()).IsValid());
			const FString Error = CaptureError([&]() { ULevelToolset::GetParentLevelInstance(Found[0]); });
			TestTrue(TEXT("Raises"), Error.Contains(TEXT("not inside a level instance")));

			// A descriptor that doesn't record its parent is malformed, which is not the same as the world.
			FActorDesc Malformed = Found[0];
			Malformed.ParentInstanceGuid.Reset();
			const FString MalformedError = CaptureError([&]() { ULevelToolset::GetParentLevelInstance(Malformed); });
			TestTrue(TEXT("A descriptor without a parent raises"), MalformedError.Contains(TEXT("does not record its parent")));
			TestFalse(TEXT("It is not reported as the world"), MalformedError.Contains(TEXT("not inside a level instance")));
		});

		It(TEXT("RemoveFromScene's own RequireEditable guard raises for an actor in a locked (non-editing) level instance"), [this]()
		{
			AActor* Inner = CreateNonEditingLevelInstanceInnerActor(TEXT("LockedRemoveLIActor"));
			if (!TestNotNull(TEXT("Inner actor resolved via its descriptor"), Inner))
			{
				return;
			}
			const FString Error = CaptureError([&]() { ULevelToolset::RemoveFromScene(Inner); });
			TestTrue(TEXT("Raises"), Error.Contains(TEXT("not in edit mode")));
		});
	});

	Describe(TEXT("SaveActor"), [this]()
	{
		It(TEXT("raises when the actor is not an external (OFPA) actor asset"), [this]()
		{
			AActor* Actor = SpawnTestActor();
			if (!TestNotNull(TEXT("Actor spawned"), Actor))
			{
				return;
			}
			const FString Error = CaptureError([&]() { ULevelToolset::SaveActor(Actor); });
			TestTrue(TEXT("Raises"), Error.Contains(TEXT("external actor")));
		});

		It(TEXT("saves an actual external (OFPA) actor to disk"), [this]()
		{
			MakeWPLevel(TEXT("SaveActorLevel"));
			AActor* Actor = ULevelToolset::AddToSceneFromClass(AStaticMeshActor::StaticClass(), TEXT("SaveActorExternalTest"), FTransform());
			if (!TestNotNull(TEXT("Actor created"), Actor))
			{
				return;
			}
			SpawnedActors.Add(TStrongObjectPtr<AActor>(Actor));
			if (!TestTrue(TEXT("Actor is external (OFPA) in a World Partition level"), ULevelToolset::IsExternalActor(Actor)))
			{
				return;
			}
			TestTrue(TEXT("Package starts dirty (never saved)"), Actor->GetPackage()->IsDirty());
			const FString Error = CaptureError([&]() { ULevelToolset::SaveActor(Actor); });
			TestTrue(TEXT("Does not raise"), Error.IsEmpty());
			TestFalse(TEXT("Package no longer dirty after saving"), Actor->GetPackage()->IsDirty());
		});
	});

	Describe(TEXT("SaveCurrentLevel"), [this]()
	{
		It(TEXT("saves the unsaved external (OFPA) actors of the level"), [this]()
		{
			MakeWPLevel(TEXT("SaveCurrentLevelLevel"));
			AActor* Actor = ULevelToolset::AddToSceneFromClass(AStaticMeshActor::StaticClass(), TEXT("SaveCurrentLevelExternalTest"), FTransform());
			if (Actor == nullptr)
			{
				AddError(TEXT("Actor was not created"));
				return;
			}
			SpawnedActors.Add(TStrongObjectPtr<AActor>(Actor));
			if (!TestTrue(TEXT("Actor is external (OFPA) in a World Partition level"), ULevelToolset::IsExternalActor(Actor)))
			{
				return;
			}
			TestTrue(TEXT("Actor package starts dirty (never saved)"), Actor->GetPackage()->IsDirty());
			const FString Error = CaptureError([]() { ULevelToolset::SaveCurrentLevel(); });
			TestTrue(TEXT("Does not raise"), Error.IsEmpty());
			TestFalse(TEXT("Actor package no longer dirty after saving"), Actor->GetPackage()->IsDirty());
		});
	});

	Describe(TEXT("DataLayers"), [this]()
	{
		It(TEXT("CreateDataLayerAsset produces a DataLayerAsset of the requested type"), [this]()
		{
			MakeWPLevel(TEXT("DLCreateLevel"));
			const FString RuntimePath = Sandbox->Folder() + TEXT("/RuntimeLayer");
			UDataLayerAsset* Runtime = ULevelToolset::CreateDataLayerAsset(RuntimePath);
			if (TestNotNull(TEXT("Runtime created"), Runtime))
			{
				TestEqual(TEXT("Is runtime"), Runtime->GetType(), EDataLayerType::Runtime);
			}
			const FString EditorPath = Sandbox->Folder() + TEXT("/EditorOnlyLayer");
			UDataLayerAsset* EditorOnly = ULevelToolset::CreateDataLayerAsset(EditorPath, /*bIsRuntime=*/false);
			if (TestNotNull(TEXT("Editor-only created"), EditorOnly))
			{
				TestEqual(TEXT("Is editor-only"), EditorOnly->GetType(), EDataLayerType::Editor);
			}
		});

		It(TEXT("CreateDataLayerAsset raises when an asset already exists at the path"), [this]()
		{
			const FString Path = Sandbox->Folder() + TEXT("/DupeLayer");
			ULevelToolset::CreateDataLayerAsset(Path);
			const FString Error = CaptureError([&]() { ULevelToolset::CreateDataLayerAsset(Path); });
			TestTrue(TEXT("Raises"), Error.Contains(TEXT("already exists")));
		});

		It(TEXT("AddActorsToDataLayer refuses a data layer asset in a hidden folder the same way as a missing one"), [this]()
		{
			MakeWPLevel(TEXT("DLHiddenLevel"));
			const FString Folder = Sandbox->UniqueSubfolder(TEXT("HiddenLayer"));
			const FString AssetPath = Folder / TEXT("HiddenLayer");
			if (!TestNotNull(TEXT("Asset created"), ULevelToolset::CreateDataLayerAsset(AssetPath)))
			{
				return;
			}
			AActor* Actor = ULevelToolset::AddToSceneFromClass(AStaticMeshActor::StaticClass(), TEXT("DLHiddenMember"), FTransform());
			if (!TestNotNull(TEXT("Actor created"), Actor))
			{
				return;
			}
			SpawnedActors.Add(TStrongObjectPtr<AActor>(Actor));
			FScopedHiddenFolder HiddenFolder(Folder);
			const FString Error = CaptureError([&Actor, &AssetPath]() { ULevelToolset::AddActorsToDataLayer({Actor}, AssetPath); });
			TestTrue(TEXT("Raises as missing"), Error.Contains(TEXT("No data layer asset found")));
			TestEqual(TEXT("No instance created"), ULevelToolset::GetDataLayers().Num(), 0);
		});

		It(TEXT("AddActorsToDataLayer creates the instance on first add; re-adding is a no-op; FindActors filters by it"), [this]()
		{
			MakeWPLevel(TEXT("DLAddLevel"));
			const FString AssetPath = GameLayerPath(TEXT("AudioLayer"));
			UDataLayerAsset* Asset = ULevelToolset::CreateDataLayerAsset(AssetPath);
			TestEqual(TEXT("No instances yet"), ULevelToolset::GetDataLayers().Num(), 0);

			AActor* Actor = ULevelToolset::AddToSceneFromClass(AStaticMeshActor::StaticClass(), TEXT("DLMember"), FTransform());
			if (!TestNotNull(TEXT("Actor created"), Actor))
			{
				return;
			}
			SpawnedActors.Add(TStrongObjectPtr<AActor>(Actor));
			ULevelToolset::AddActorsToDataLayer({Actor}, AssetPath);
			const TArray<UDataLayerInstance*> Instances = ULevelToolset::GetDataLayers();
			if (TestEqual(TEXT("One instance now"), Instances.Num(), 1) && TestNotNull(TEXT("Asset resolved"), Asset))
			{
				TestEqual(TEXT("Instance's asset resolves to the created data layer asset"),
					Instances[0]->GetAsset()->GetPathName(), Asset->GetPathName());
			}

			FActorSearchFilter Filter;
			Filter.Name = TEXT("DLMember");
			Filter.DataLayer = AssetPath;
			TestEqual(TEXT("Found via data layer filter"), ULevelToolset::FindActors(Filter).Num(), 1);

			TSet<FString> InLayerPaths;
			for (const FActorDesc& Desc : ULevelToolset::GetActorsInDataLayer(AssetPath)) { InLayerPaths.Add(Desc.ActorPath.ToString()); }
			TestTrue(TEXT("GetActorsInDataLayer matches"), InLayerPaths.Contains(Actor->GetPathName()));

			// Re-adding is a silent no-op.
			ULevelToolset::AddActorsToDataLayer({Actor}, AssetPath);
			TestEqual(TEXT("Still exactly one member"), ULevelToolset::GetActorsInDataLayer(AssetPath).Num(), 1);
		});

		It(TEXT("RemoveActorsFromDataLayer unassigns; removing a non-member is a no-op"), [this]()
		{
			MakeWPLevel(TEXT("DLRemoveLevel"));
			const FString AssetPath = GameLayerPath(TEXT("RemoveLayer"));
			ULevelToolset::CreateDataLayerAsset(AssetPath);
			AActor* Actor = ULevelToolset::AddToSceneFromClass(AStaticMeshActor::StaticClass(), TEXT("DLRemoveMember"), FTransform());
			if (!TestNotNull(TEXT("Actor created"), Actor))
			{
				return;
			}
			SpawnedActors.Add(TStrongObjectPtr<AActor>(Actor));
			ULevelToolset::AddActorsToDataLayer({Actor}, AssetPath);

			ULevelToolset::RemoveActorsFromDataLayer({Actor}, AssetPath);
			TestEqual(TEXT("No longer in layer"), ULevelToolset::GetActorsInDataLayer(AssetPath).Num(), 0);
			// Removing again (not a member) is a no-op, not an error.
			ULevelToolset::RemoveActorsFromDataLayer({Actor}, AssetPath);
			TestEqual(TEXT("Still empty"), ULevelToolset::GetActorsInDataLayer(AssetPath).Num(), 0);
		});

		It(TEXT("data layer tools raise when the asset path resolves to nothing"), [this]()
		{
			MakeWPLevel(TEXT("DLMissingLevel"));
			const FString Missing = Sandbox->Folder() + TEXT("/DoesNotExistLayer");
			TestTrue(TEXT("GetActorsInDataLayer raises"), !CaptureError([&]() { ULevelToolset::GetActorsInDataLayer(Missing); }).IsEmpty());
			TestTrue(TEXT("RemoveActorsFromDataLayer raises"),
				!CaptureError([&]() { ULevelToolset::RemoveActorsFromDataLayer({}, Missing); }).IsEmpty());
		});

		It(TEXT("tools needing an instance raise when the asset exists but has none in the current world"), [this]()
		{
			MakeWPLevel(TEXT("DLUnassignedLevel"));
			const FString AssetPath = Sandbox->Folder() + TEXT("/UnassignedLayer");
			ULevelToolset::CreateDataLayerAsset(AssetPath);
			const FString Error = CaptureError([&]() { ULevelToolset::GetActorsInDataLayer(AssetPath); });
			TestTrue(TEXT("Raises"), Error.Contains(TEXT("no instance")));
		});

		It(TEXT("FindActors' data layer filter matches an actor through its unloaded World Partition descriptor"), [this]()
		{
			UStaticMesh* Cube = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cube.Cube"));
			if (!Cube)
			{
				AddInfo(TEXT("Skipped: /Engine/BasicShapes/Cube not found."));
				return;
			}
			// See the "World Partition unloaded actors" Describe for why this occasional,
			// environment-specific log is expected-and-optional here too.
			AddExpectedErrorPlain(TEXT("Failed to open database"), EAutomationExpectedErrorFlags::Contains, -1);

			MakeWPLevel(TEXT("DLUnloadedLevel"));
			const FString AssetPath = GameLayerPath(TEXT("UnloadedLayer"));
			ULevelToolset::CreateDataLayerAsset(AssetPath);

			const FVector Far(5000000, 5000000, 0);
			const FString Name = TEXT("DLUnloadedMember");
			AActor* Actor = ULevelToolset::AddToSceneFromClass(AStaticMeshActor::StaticClass(), Name, FTransform(Far));
			if (!TestNotNull(TEXT("Actor created"), Actor))
			{
				return;
			}
			CastChecked<AStaticMeshActor>(Actor)->GetStaticMeshComponent()->SetStaticMesh(Cube);
			ULevelToolset::AddActorsToDataLayer({Actor}, AssetPath);
			const FString Path = Actor->GetPathName();
			Les()->SaveCurrentLevel();

			FActorSearchFilter FindByName;
			FindByName.Name = Name;
			UnloadActors(ULevelToolset::FindActors(FindByName));
			if (FindObject<AActor>(nullptr, *Path) != nullptr)
			{
				AddInfo(TEXT("Skipped: WP editor streaming kept the actor loaded; cannot exercise the unloaded path."));
				return;
			}

			FActorSearchFilter ByLayer;
			ByLayer.Name = Name;
			ByLayer.DataLayer = AssetPath;
			const TArray<FActorDesc> Found = ULevelToolset::FindActors(ByLayer);
			if (TestEqual(TEXT("Found via unloaded descriptor + data layer filter"), Found.Num(), 1))
			{
				TestEqual(TEXT("Path matches"), Found[0].ActorPath.ToString(), Path);
			}

			const FString OtherLayerPath = GameLayerPath(TEXT("OtherUnloadedLayer"));
			ULevelToolset::CreateDataLayerAsset(OtherLayerPath);
			FActorSearchFilter ByOtherLayer;
			ByOtherLayer.Name = Name;
			ByOtherLayer.DataLayer = OtherLayerPath;
			TestEqual(TEXT("A layer it is not assigned to does not match"), ULevelToolset::FindActors(ByOtherLayer).Num(), 0);
		});
	});

	Describe(TEXT("World Partition unloaded actors"), [this]()
	{
		It(TEXT("find_actors, load_actors, and unload_actors round-trip an actor via its descriptor once unloaded"), [this]()
		{
			UStaticMesh* Cube = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cube.Cube"));
			if (!Cube)
			{
				AddInfo(TEXT("Skipped: /Engine/BasicShapes/Cube not found."));
				return;
			}
			// Unrelated to this test: loading/unloading actors via a loader adapter can trigger a
			// one-time "Search" content-index database open attempt that logs an Error in this
			// environment. Occurrences=-1 makes the match optional (0 or more), since this
			// environment-specific, non-fatal log noise doesn't reliably reproduce on every run.
			AddExpectedErrorPlain(TEXT("Failed to open database"), EAutomationExpectedErrorFlags::Contains, -1);
			const FString LevelPath = Sandbox->Folder() + TEXT("/WPUnloadLevel");
			Les()->NewLevel(LevelPath, true);

			const FVector Far(5000000, 5000000, 0);
			AActor* Actor = ULevelToolset::AddToSceneFromClass(AStaticMeshActor::StaticClass(), TEXT("UnloadedTestActor"), FTransform(Far));
			if (!TestNotNull(TEXT("Actor created"), Actor))
			{
				return;
			}
			CastChecked<AStaticMeshActor>(Actor)->GetStaticMeshComponent()->SetStaticMesh(Cube);
			ULevelToolset::SetActorFolder(Actor, TEXT("Unloaded/Folder"));
			const FString Path = Actor->GetPathName();
			Les()->SaveCurrentLevel();

			FActorSearchFilter FindByName;
			FindByName.Name = TEXT("UnloadedTestActor");
			UnloadActors(ULevelToolset::FindActors(FindByName));
			if (FindObject<AActor>(nullptr, *Path) != nullptr)
			{
				AddInfo(TEXT("Skipped: WP editor streaming kept the actor loaded; cannot exercise the unloaded path."));
				return;
			}

			const TArray<FActorDesc> Found = ULevelToolset::FindActors(FindByName);
			TestEqual(TEXT("Found via descriptor"), Found.Num(), 1);
			if (Found.Num() != 1)
			{
				return;
			}
			TestEqual(TEXT("Path matches"), Found[0].ActorPath.ToString(), Path);

			FActorSearchFilter ByBaseClass;
			ByBaseClass.Name = TEXT("UnloadedTestActor");
			ByBaseClass.ActorType = AActor::StaticClass();
			TestEqual(TEXT("Matches base Actor class"), ULevelToolset::FindActors(ByBaseClass).Num(), 1);
			ByBaseClass.ActorType = APawn::StaticClass();
			TestEqual(TEXT("Excludes an unrelated class"), ULevelToolset::FindActors(ByBaseClass).Num(), 0);

			// The exact-class match (SubclassPaths.Add(ClassPath) in QueryUnloadedActors), distinct
			// from the base-class-via-derived-set match just above.
			FActorSearchFilter ByExactClass;
			ByExactClass.Name = TEXT("UnloadedTestActor");
			ByExactClass.ActorType = AStaticMeshActor::StaticClass();
			TestEqual(TEXT("Matches its own exact class"), ULevelToolset::FindActors(ByExactClass).Num(), 1);

			// An interface the actor's native class does not implement excludes its unloaded
			// descriptor via the bIsInterface branch.
			FActorSearchFilter ByInterface;
			ByInterface.Name = TEXT("UnloadedTestActor");
			ByInterface.ActorType = ULevelInstanceInterface::StaticClass();
			TestEqual(TEXT("Excludes an interface it does not implement"), ULevelToolset::FindActors(ByInterface).Num(), 0);

			// The bounds filter uses the unloaded descriptor's own stored bounds.
			FActorSearchFilter NearBounds;
			NearBounds.Name = TEXT("UnloadedTestActor");
			NearBounds.Bounds = FBox(Far - FVector(1000, 1000, 1000), Far + FVector(1000, 1000, 1000));
			TestEqual(TEXT("Bounds around the actor match"), ULevelToolset::FindActors(NearBounds).Num(), 1);

			FActorSearchFilter AwayBounds;
			AwayBounds.Name = TEXT("UnloadedTestActor");
			AwayBounds.Bounds = FBox(FVector(-1000, -1000, -1000), FVector(1000, 1000, 1000));
			TestEqual(TEXT("Bounds elsewhere exclude it"), ULevelToolset::FindActors(AwayBounds).Num(), 0);

			// Tag and CollisionChannels restrict FindActors to loaded actors, so the unloaded actor
			// is excluded from both even though its name still matches.
			FActorSearchFilter TagFilter;
			TagFilter.Name = TEXT("UnloadedTestActor");
			TagFilter.Tag = TEXT("unused");
			TestEqual(TEXT("Tag filter restricts to loaded actors, excluding it"), ULevelToolset::FindActors(TagFilter).Num(), 0);

			FActorSearchFilter ChannelFilter;
			ChannelFilter.Name = TEXT("UnloadedTestActor");
			ChannelFilter.Bounds = NearBounds.Bounds;
			ChannelFilter.CollisionChannels = ULevelToolset::GetCollisionChannels();
			TestEqual(TEXT("CollisionChannels filter restricts to loaded actors, excluding it"),
				ULevelToolset::FindActors(ChannelFilter).Num(), 0);

			FActorSearchFilter LoadedOnlyFilter;
			LoadedOnlyFilter.Name = TEXT("UnloadedTestActor");
			LoadedOnlyFilter.bLoadedOnly = true;
			TestEqual(TEXT("bLoadedOnly excludes it"), ULevelToolset::FindActors(LoadedOnlyFilter).Num(), 0);

			TestTrue(TEXT("Its folder is discoverable"), FindFolder(TEXT("Unloaded/Folder")).IsSet());
			TSet<FString> FolderPaths;
			for (const FActorDesc& Desc : ULevelToolset::GetActorsInFolder(TEXT("Unloaded/Folder"))) { FolderPaths.Add(Desc.ActorPath.ToString()); }
			TestTrue(TEXT("Found in its folder while unloaded"), FolderPaths.Contains(Path));

			TArray<AActor*> Loaded = LoadActors(Found);
			if (TestEqual(TEXT("Loaded one actor"), Loaded.Num(), 1))
			{
				TestEqual(TEXT("Label matches"), Loaded[0]->GetActorLabel(), FString(TEXT("UnloadedTestActor")));
			}
			TestNotNull(TEXT("Resolvable after load"), FindObject<AActor>(nullptr, *Path));
			TestEqual(TEXT("bLoadedOnly finds it once loaded"), ULevelToolset::FindActors(LoadedOnlyFilter).Num(), 1);
			UnloadActors(Found);
			TestNull(TEXT("Gone again after unload"), FindObject<AActor>(nullptr, *Path));
		});

		It(TEXT("an actor destroyed earlier in the session is not reported as unloaded"), [this]()
		{
			AddExpectedErrorPlain(TEXT("Failed to open database"), EAutomationExpectedErrorFlags::Contains, -1);
			const FString LevelPath = Sandbox->Folder() + TEXT("/") + FTestAssetSandbox::UniqueName(TEXT("WPDestroyed"));
			if (!TestTrue(TEXT("Level created"),
				CreateSavedWPLevelWithActor(LevelPath, TEXT("DestroyedActor"), TEXT("Destroyed/Folder"), FVector(5000000, 5000000, 0))))
			{
				return;
			}

			FActorSearchFilter Filter;
			Filter.Name = TEXT("DestroyedActor");
			const TArray<FActorDesc> Found = ULevelToolset::FindActors(Filter);
			if (!TestEqual(TEXT("Found before removal"), Found.Num(), 1))
			{
				return;
			}
			const FString Path = Found[0].ActorPath.ToString();

			AActor* Actor = FindObject<AActor>(nullptr, *Path);
			if (!TestNotNull(TEXT("Resident before removal"), Actor))
			{
				return;
			}
			if (!TestTrue(TEXT("Removed"), ULevelToolset::RemoveFromScene(Actor)))
			{
				return;
			}

			// The branch under test recognises the actor by the object, so the object has to still be
			// there and invalid. Asserting it keeps this case from passing through the package branch.
			AActor* Stale = FindObject<AActor>(nullptr, *Path);
			TestNotNull(TEXT("Still resident after removal"), Stale);
			TestFalse(TEXT("Resident but invalid"), IsValid(Stale));

			// The saved descriptor outlives the actor until the emptied package is saved.
			TestEqual(TEXT("FindActors skips it"), ULevelToolset::FindActors(Filter).Num(), 0);

			TSet<FString> FolderPaths;
			for (const FActorDesc& Desc : ULevelToolset::GetActorsInFolder(TEXT("Destroyed/Folder"))) { FolderPaths.Add(Desc.ActorPath.ToString()); }
			TestFalse(TEXT("GetActorsInFolder skips it"), FolderPaths.Contains(Path));
		});
	});

	Describe(TEXT("PIE guard"), [this]()
	{
		It(TEXT("representative PIE-gated tools raise while a play session is active"), [this]()
		{
			FPIESessionOptions Options;
			Options.WarmupSeconds = 0.1f;
			UE::EditorToolset::Testing::RunPlaySessionTest(*this,
				[Options]() { return UEditorAppToolset::StartPIE(Options); },
				[this]()
				{
					const FString GetCurrentLevelError = CaptureError([]() { ULevelToolset::GetCurrentLevel(); });
					TestTrue(TEXT("GetCurrentLevel raises during PIE"), GetCurrentLevelError.Contains(TEXT("PIE")));

					const FString SaveCurrentLevelError = CaptureError([]() { ULevelToolset::SaveCurrentLevel(); });
					TestTrue(TEXT("SaveCurrentLevel raises during PIE"), SaveCurrentLevelError.Contains(TEXT("PIE")));

					const FString AddError = CaptureError([]()
					{
						ULevelToolset::AddToSceneFromClass(AActor::StaticClass(), TEXT("PieTest"), FTransform());
					});
					TestTrue(TEXT("AddToSceneFromClass raises during PIE"), AddError.Contains(TEXT("PIE")));

					const FString MergeError = CaptureError([]()
					{
						ULevelToolset::MergeActors({}, TEXT("/Game/ShouldNotBeCreated"));
					});
					TestTrue(TEXT("MergeActors raises during PIE"), MergeError.Contains(TEXT("PIE")));
				});
		});
	});

	Describe(TEXT("GetToolsToHide"), [this]()
	{
		It(TEXT("hides MergeActors and all seven level-instance methods from a restricted provider, and hides nothing when unrestricted"), [this]()
		{
			const ULevelToolset* Definition = GetDefault<ULevelToolset>();
			const TStrongObjectPtr<ULevelToolsetTestPermissionProvider> Provider(
				NewObject<ULevelToolsetTestPermissionProvider>());

			TestTrue(TEXT("Unrestricted provider hides nothing"),
				IToolsetProvider::Execute_GetToolsToHide(Definition, Provider.Get()).IsEmpty());

			Provider->bRestricted = true;
			const TArray<FName> Hidden = IToolsetProvider::Execute_GetToolsToHide(Definition, Provider.Get());
			const TArray<FName> Expected = {
				GET_FUNCTION_NAME_CHECKED(ULevelToolset, MergeActors),
				GET_FUNCTION_NAME_CHECKED(ULevelToolset, CreateLevelInstance),
				GET_FUNCTION_NAME_CHECKED(ULevelToolset, EditLevelInstance),
				GET_FUNCTION_NAME_CHECKED(ULevelToolset, CommitLevelInstance),
				GET_FUNCTION_NAME_CHECKED(ULevelToolset, LoadLevelInstance),
				GET_FUNCTION_NAME_CHECKED(ULevelToolset, UnloadLevelInstance),
				GET_FUNCTION_NAME_CHECKED(ULevelToolset, IsLevelInstanceLoaded),
				GET_FUNCTION_NAME_CHECKED(ULevelToolset, GetParentLevelInstance),
				GET_FUNCTION_NAME_CHECKED(ULevelToolset, GetLevelInstanceLevel),
			};
			TestEqual(TEXT("Restricted provider hides exactly the expected set"), Hidden.Num(), Expected.Num());
			for (const FName& Name : Expected)
			{
				TestTrue(FString::Printf(TEXT("Hides %s"), *Name.ToString()), Hidden.Contains(Name));
			}
		});
	});
}

#endif // WITH_DEV_AUTOMATION_TESTS
