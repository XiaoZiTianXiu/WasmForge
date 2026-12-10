// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Containers/Array.h"
#include "Containers/Set.h"
#include "Containers/UnrealString.h"
#include "DataLayer/DataLayerEditorSubsystem.h"
#include "Editor.h"
#include "Engine/Level.h"
#include "Engine/StaticMeshActor.h"
#include "Engine/World.h"
#include "FileHelpers.h"
#include "LevelEditorSubsystem.h"
#include "LevelInstance/LevelInstanceActor.h"
#include "LevelInstance/LevelInstanceSubsystem.h"
#include "LevelInstance/LevelInstanceTypes.h"
#include "Logging/LogVerbosity.h"
#include "Misc/CoreMisc.h"
#include "Misc/Guid.h"
#include "Misc/PackageName.h"
#include "Templates/Function.h"
#include "Templates/UniquePtr.h"
#include "Tests/TestAssetSandbox.h"
#include "TickableEditorObject.h"
#include "ToolsetCore/ToolsetProvider.h"
#include "UObject/Class.h"
#include "UObject/GarbageCollection.h"
#include "UObject/Package.h"
#include "UObject/SoftObjectPtr.h"
#include "UObject/UObjectGlobals.h"
#include "UObject/UnrealType.h"
#include "WorldPartition/ActorDescContainerInstance.h"
#include "WorldPartition/DataLayer/DataLayerInstance.h"
#include "WorldPartition/WorldPartition.h"
#include "WorldPartition/WorldPartitionActorDescInstance.h"
#include "WorldPartition/WorldPartitionBlueprintLibrary.h"
#include "WorldPartition/WorldPartitionEditorSettings.h"

BEGIN_DEFINE_SPEC(FWorldPartitionToolsetSpec, "AIAssistant.Toolsets.WorldPartition.Actors",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

	TUniquePtr<FTestAssetSandbox> Sandbox;

	// The level open when the test started, restored afterwards so a sandbox level never stays open.
	FString OriginalLevel;

	ULevelEditorSubsystem* LevelEditorSubsystem() const
	{
		return GEditor ? GEditor->GetEditorSubsystem<ULevelEditorSubsystem>() : nullptr;
	}

	UWorld* EditorWorld() const
	{
		return GEditor ? GEditor->GetEditorWorldContext().World() : nullptr;
	}

	// The map package, not the current level's, since the current level can be a sublevel of the map.
	FString CurrentLevelPath() const
	{
		const UWorld* World = EditorWorld();
		return World ? World->GetPackage()->GetName() : FString();
	}

	// Creates, saves and opens a new level under the sandbox folder, and returns its package path, or empty.
	FString OpenNewSandboxLevel(const TCHAR* Prefix, bool bWorldPartition)
	{
		const FString LevelPath = Sandbox->Folder() + TEXT("/") + FTestAssetSandbox::UniqueName(Prefix);
		if (!LevelEditorSubsystem()->NewLevel(LevelPath, bWorldPartition))
		{
			AddError(FString::Printf(TEXT("Failed to create level %s."), *LevelPath));
			return FString();
		}
		return LevelPath;
	}

	// Whether the actor at this path is in the editor world's level. An unloaded actor stays findable at its path until
	// the next garbage collection, so FindObject alone cannot tell.
	bool IsActorResident(const FString& Path) const
	{
		AActor* Actor = FindObject<AActor>(nullptr, *Path);
		return IsValid(Actor) && Actor->GetLevel() && Actor->GetLevel()->Actors.Contains(Actor);
	}

	// World Partition keeps a saved actor loaded until that tick, where it hands it to the pin list if it can be pinned.
	static void TickEditor()
	{
		FTickableEditorObject::TickObjects(-1.f);
	}

	struct FScopedLoadingInEditor
	{
		bool bPrevious = GetDefault<UWorldPartitionEditorSettings>()->GetEnableLoadingInEditor();
		FScopedLoadingInEditor() { GetMutableDefault<UWorldPartitionEditorSettings>()->SetEnableLoadingInEditorWithoutSaving(true); }
		~FScopedLoadingInEditor() { GetMutableDefault<UWorldPartitionEditorSettings>()->SetEnableLoadingInEditorWithoutSaving(bPrevious); }
	};

	// A static mesh actor has a root component and bounds, which a bare actor spawned without a factory does not.
	AStaticMeshActor* SpawnLabelledActor(const TCHAR* Label, const FVector& Location)
	{
		AStaticMeshActor* Actor = EditorWorld()->SpawnActor<AStaticMeshActor>(Location, FRotator::ZeroRotator);
		if (Actor)
		{
			Actor->SetActorLabel(Label);
		}
		return Actor;
	}

	// Places a loaded level instance of LevelPath in the open level, or null after reporting why.
	ALevelInstance* PlaceLoadedLevelInstance(const FString& LevelPath, const TCHAR* Label, const FVector& Location)
	{
		const FString AssetPath = LevelPath + TEXT(".") + FPackageName::GetLongPackageAssetName(LevelPath);
		UWorld* LevelAsset = LoadObject<UWorld>(nullptr, *AssetPath);
		if (!LevelAsset)
		{
			AddError(FString::Printf(TEXT("Failed to load level %s."), *AssetPath));
			return nullptr;
		}
		UWorld* World = EditorWorld();
		ALevelInstance* LevelInstance = World->SpawnActor<ALevelInstance>(Location, FRotator::ZeroRotator);
		if (!LevelInstance)
		{
			AddError(FString::Printf(TEXT("Failed to spawn level instance %s."), Label));
			return nullptr;
		}
		LevelInstance->SetActorLabel(Label);
		LevelInstance->SetDesiredRuntimeBehavior(ELevelInstanceRuntimeBehavior::Partitioned);
		if (!LevelInstance->SetWorldAsset(TSoftObjectPtr<UWorld>(LevelAsset)))
		{
			AddError(FString::Printf(TEXT("Level instance %s refused level %s."), Label, *LevelPath));
			return nullptr;
		}
		LevelInstance->LoadLevelInstance();
		World->GetSubsystem<ULevelInstanceSubsystem>()->BlockLoadLevelInstance(LevelInstance);
		if (!LevelInstance->IsLoaded())
		{
			AddError(FString::Printf(TEXT("Level instance %s is not loaded after a blocking load."), Label));
			return nullptr;
		}
		return LevelInstance;
	}

	// Every descriptor of the open world's World Partition labelled Label, level instance contents included.
	// The pointers are only good until the descriptors next change.
	TArray<const FWorldPartitionActorDescInstance*> FindDescriptors(const TCHAR* Label)
	{
		TArray<const FWorldPartitionActorDescInstance*> Descriptors;
		UWorldPartition* WorldPartition = EditorWorld() ? EditorWorld()->GetWorldPartition() : nullptr;
		if (!WorldPartition)
		{
			return Descriptors;
		}
		const FName LabelName(Label);
		WorldPartition->ForEachActorDescContainerInstance([&LabelName, &Descriptors](UActorDescContainerInstance* ContainerInstance)
		{
			for (UActorDescContainerInstance::TConstIterator<> It(ContainerInstance); It; ++It)
			{
				if (It->GetActorLabel() == LabelName)
				{
					Descriptors.AddUnique(*It);
				}
			}
		}, /*bRecursive=*/true);
		return Descriptors;
	}

	// Runs a tool and returns the script errors it reported, one per line, or empty. The handler stands in for the one
	// the registry and Python push around a call, so a reported error reaches here instead of the log.
	FString CaptureScriptErrors(TFunctionRef<void()> Tool)
	{
		FString Errors;
		FScopedScriptExceptionHandler Handler([&Errors](ELogVerbosity::Type Verbosity, const TCHAR* Message, const TCHAR* StackMessage)
		{
			if (Verbosity == ELogVerbosity::Error)
			{
				if (!Errors.IsEmpty())
				{
					Errors += TEXT("\n");
				}
				Errors += Message;
			}
		});
		Tool();
		return Errors;
	}

	FString PinActors(const TArray<FGuid>& Guids)
	{
		return CaptureScriptErrors([&Guids]()
		{
			UWorldPartitionBlueprintLibrary::PinActors(Guids);
		});
	}

	FString UnpinActors(const TArray<FGuid>& Guids)
	{
		return CaptureScriptErrors([&Guids]()
		{
			UWorldPartitionBlueprintLibrary::UnpinActors(Guids);
		});
	}

	bool IsActorPinned(const FGuid& Guid) const
	{
		const UWorldPartition* WorldPartition = EditorWorld() ? EditorWorld()->GetWorldPartition() : nullptr;
		return WorldPartition && WorldPartition->IsActorPinned(Guid);
	}

END_DEFINE_SPEC(FWorldPartitionToolsetSpec)

void FWorldPartitionToolsetSpec::Define()
{
	BeforeAll([this]()
	{
		Sandbox = MakeUnique<FTestAssetSandbox>(TEXT("WorldPartitionActorsToolsetTest"));
	});

	AfterAll([this]()
	{
		Sandbox.Reset();
	});

	BeforeEach([this]()
	{
		OriginalLevel = CurrentLevelPath();
	});

	AfterEach([this]()
	{
		if (!OriginalLevel.IsEmpty() && CurrentLevelPath() != OriginalLevel)
		{
			if (FPackageName::IsTempPackage(OriginalLevel))
			{
				// An editor that started without a startup map has a /Temp/ level, with no file to load back.
				UEditorLoadingAndSavingUtils::NewBlankMap(/*bSaveExistingMap=*/false);
			}
			else
			{
				// Discarded: an editor that migrates a new level dirties it again after the save.
				LevelEditorSubsystem()->LoadLevel(OriginalLevel, ELevelEditorUnsavedChangesPolicy::Discard);
			}
		}
	});

	Describe(TEXT("Tool surface"), [this]()
	{
		It(TEXT("publishes PinActors and UnpinActors as static Write tools, still Blueprint callable, and nothing else"), [this]()
		{
			const UClass* LibraryClass = UWorldPartitionBlueprintLibrary::StaticClass();
			TestTrue(TEXT("The library is a toolset provider"), LibraryClass->ImplementsInterface(UToolsetProvider::StaticClass()));

			const TSet<FName> ExpectedTools = { FName("PinActors"), FName("UnpinActors") };
			TSet<FName> Tools;
			for (TFieldIterator<UFunction> Function(LibraryClass, EFieldIteratorFlags::ExcludeSuper); Function; ++Function)
			{
				if (!Function->HasMetaData(TEXT("AICallable")))
				{
					continue;
				}
				const FString ToolName = Function->GetName();
				Tools.Add(Function->GetFName());
				TestTrue(ToolName + TEXT(" dispatches statically"), Function->HasAnyFunctionFlags(FUNC_Static));
				TestTrue(ToolName + TEXT(" stays Blueprint callable"), Function->HasAnyFunctionFlags(FUNC_BlueprintCallable));
				TestEqual(ToolName + TEXT(" access mode"), Function->GetMetaData(TEXT("AIAccessMode")), FString(TEXT("Write")));
			}
			TestTrue(TEXT("Exactly the two actor tools are published"), Tools.Num() == ExpectedTools.Num() && Tools.Includes(ExpectedTools));
		});
	});

	Describe(TEXT("PinActors"), [this]()
	{
		It(TEXT("raises for a GUID the world has no descriptor for, without blaming a level instance"), [this]()
		{
			if (OpenNewSandboxLevel(TEXT("ActorsToolsetGhost"), /*bWorldPartition=*/true).IsEmpty())
			{
				return;
			}
			const FString Error = PinActors({ FGuid::NewGuid() });
			TestTrue(TEXT("Raises a pin failure"), Error.Contains(TEXT("PinActors left 1 of 1 actors unloaded")));
			TestFalse(TEXT("Does not blame a level instance"), Error.Contains(TEXT("level instance")));
			TestTrue(TEXT("An invalid GUID raises the same"), PinActors({ FGuid() }).Contains(TEXT("PinActors left 1 of 1 actors unloaded")));
			TestTrue(TEXT("UnpinActors ignores a GUID it never pinned"), UnpinActors({ FGuid::NewGuid() }).IsEmpty());
		});

		It(TEXT("does nothing on a non-partitioned world, where every actor is loaded"), [this]()
		{
			if (OpenNewSandboxLevel(TEXT("ActorsToolsetPlain"), /*bWorldPartition=*/false).IsEmpty())
			{
				return;
			}
			if (EditorWorld()->GetWorldPartition())
			{
				AddInfo(TEXT("Skipped: this editor partitions every new level, so a non-partitioned world cannot be opened."));
				return;
			}
			AStaticMeshActor* Actor = SpawnLabelledActor(TEXT("ActorsToolsetPlainActor"), FVector::ZeroVector);
			if (!TestNotNull(TEXT("Actor spawned"), Actor))
			{
				return;
			}
			TestTrue(TEXT("PinActors raises nothing, for a loaded actor or an unknown GUID"),
				PinActors({ Actor->GetActorGuid(), FGuid::NewGuid() }).IsEmpty());
			TestTrue(TEXT("UnpinActors raises nothing"), UnpinActors({ Actor->GetActorGuid() }).IsEmpty());
		});

		It(TEXT("accepts an always loaded actor, which the pin list keeps without loading anything"), [this]()
		{
			if (OpenNewSandboxLevel(TEXT("ActorsToolsetAlwaysLoaded"), /*bWorldPartition=*/true).IsEmpty())
			{
				return;
			}
			AStaticMeshActor* Actor = SpawnLabelledActor(TEXT("ActorsToolsetAlwaysLoadedActor"), FVector::ZeroVector);
			if (!TestNotNull(TEXT("Actor spawned"), Actor))
			{
				return;
			}
			Actor->SetIsSpatiallyLoaded(false);
			const FGuid Guid = Actor->GetActorGuid();
			const FString Path = Actor->GetPathName();
			if (!TestTrue(TEXT("Level saved"), LevelEditorSubsystem()->SaveCurrentLevel()))
			{
				return;
			}
			TestTrue(TEXT("PinActors raises nothing"), PinActors({ Guid }).IsEmpty());
			TestTrue(TEXT("Listed as pinned: the pin list keeps every GUID it resolves"), IsActorPinned(Guid));
			TestTrue(TEXT("UnpinActors raises nothing"), UnpinActors({ Guid }).IsEmpty());
			TestFalse(TEXT("Unlisted"), IsActorPinned(Guid));
			TestTrue(TEXT("Still loaded, since nothing but itself keeps it loaded"), IsActorResident(Path));
		});

		It(TEXT("pins an actor editor streaming had unloaded, even beside GUIDs it refuses, and UnpinActors lets it unload again"), [this]()
		{
			// Loading through a loader adapter can trigger a one-time content-index database open that logs an error in
			// this environment.
			AddExpectedErrorPlain(TEXT("Failed to open database"), EAutomationExpectedErrorFlags::Contains, -1);
			if (OpenNewSandboxLevel(TEXT("ActorsToolsetUnloaded"), /*bWorldPartition=*/true).IsEmpty())
			{
				return;
			}
			// Far from the origin, editor streaming lets the actor unload.
			AStaticMeshActor* Actor = SpawnLabelledActor(TEXT("ActorsToolsetFarActor"), FVector(5000000, 5000000, 0));
			if (!TestNotNull(TEXT("Actor spawned"), Actor))
			{
				return;
			}
			const FGuid Guid = Actor->GetActorGuid();
			const FString Path = Actor->GetPathName();
			if (!TestTrue(TEXT("Level saved"), LevelEditorSubsystem()->SaveCurrentLevel()))
			{
				return;
			}
			const FScopedLoadingInEditor LoadingInEditor;
			TickEditor();

			TestTrue(TEXT("The editor pins an actor it has just saved"), IsActorPinned(Guid));
			TestTrue(TEXT("UnpinActors raises nothing"), UnpinActors({ Guid }).IsEmpty());
			if (!TestFalse(TEXT("Unpinned, editor streaming lets a far actor unload"), IsActorResident(Path)))
			{
				return;
			}

			const FGuid UnknownGuid = FGuid::NewGuid();
			const FString BatchError = PinActors({ Guid, UnknownGuid, FGuid() });
			TestTrue(TEXT("A batch with unknown GUIDs raises once, counting them"), BatchError.Contains(TEXT("PinActors left 2 of 3 actors unloaded")));
			TestTrue(TEXT("Both unknown GUIDs are named"), BatchError.Contains(UnknownGuid.ToString()) && BatchError.Contains(FGuid().ToString()));
			TestTrue(TEXT("The pinnable actor of that batch is loaded anyway"), IsActorResident(Path));
			TestTrue(TEXT("And pinned"), IsActorPinned(Guid));
			TestTrue(TEXT("UnpinActors raises nothing"), UnpinActors({ Guid }).IsEmpty());
			TestFalse(TEXT("Unloaded again"), IsActorResident(Path));

			TestTrue(TEXT("PinActors raises nothing"), PinActors({ Guid }).IsEmpty());
			TestTrue(TEXT("Loaded"), IsActorResident(Path));
			TestTrue(TEXT("Pinned, as the Outliner shows it"), IsActorPinned(Guid));
			TestTrue(TEXT("Pinning a pinned actor raises nothing"), PinActors({ Guid }).IsEmpty());
			TestTrue(TEXT("UnpinActors raises nothing"), UnpinActors({ Guid }).IsEmpty());
			TestFalse(TEXT("Unpinned"), IsActorPinned(Guid));
			TestFalse(TEXT("Unloaded again"), IsActorResident(Path));
		});

		It(TEXT("reports an actor an unloaded data layer keeps unloaded, and pins it all the same"), [this]()
		{
			if (OpenNewSandboxLevel(TEXT("ActorsToolsetDataLayer"), /*bWorldPartition=*/true).IsEmpty())
			{
				return;
			}
			AStaticMeshActor* Actor = SpawnLabelledActor(TEXT("ActorsToolsetDataLayerActor"), FVector::ZeroVector);
			UDataLayerEditorSubsystem* DataLayerEditorSubsystem = UDataLayerEditorSubsystem::Get();
			FDataLayerCreationParameters DataLayerParameters;
			DataLayerParameters.bIsPrivate = true;
			UDataLayerInstance* DataLayer = DataLayerEditorSubsystem ? DataLayerEditorSubsystem->CreateDataLayerInstance(DataLayerParameters) : nullptr;
			if (!TestNotNull(TEXT("Actor spawned"), Actor) || !TestNotNull(TEXT("Private data layer created"), DataLayer) ||
				!TestTrue(TEXT("Actor added to the data layer"), DataLayerEditorSubsystem->AddActorToDataLayer(Actor, DataLayer)))
			{
				return;
			}
			const FGuid Guid = Actor->GetActorGuid();
			const FString Path = Actor->GetPathName();
			if (!TestTrue(TEXT("Level saved"), LevelEditorSubsystem()->SaveCurrentLevel()))
			{
				return;
			}
			const FScopedLoadingInEditor LoadingInEditor;
			TickEditor();
			TestTrue(TEXT("The editor pins an actor it has just saved"), IsActorPinned(Guid));
			DataLayerEditorSubsystem->SetDataLayerIsLoadedInEditor(DataLayer, /*bIsLoadedInEditor=*/false, /*bIsFromUserChange=*/false);
			// The unload leaves the actor object alive until the collection World Partition requests for the next tick, and
			// its descriptor reports it loaded until then. Run it now, as the editor would before an agent's next call.
			CollectGarbage(GARBAGE_COLLECTION_KEEPFLAGS);
			if (!TestFalse(TEXT("Unloading the data layer in editor unloaded the actor"), IsActorResident(Path)))
			{
				return;
			}

			const FString Error = PinActors({ Guid });
			TestTrue(TEXT("Raises for the actor the data layer keeps unloaded"), Error.Contains(TEXT("PinActors left 1 of 1 actors unloaded")));
			TestTrue(TEXT("Names the data layer as the reason"), Error.Contains(TEXT("Datalayer")));
			TestFalse(TEXT("Still unloaded"), IsActorResident(Path));
			TestTrue(TEXT("Pinned all the same, as the Outliner would"), IsActorPinned(Guid));

			DataLayerEditorSubsystem->SetDataLayerIsLoadedInEditor(DataLayer, /*bIsLoadedInEditor=*/true, /*bIsFromUserChange=*/false);
			TestTrue(TEXT("The pin loads it once the data layer is loaded"), IsActorResident(Path));
			TestTrue(TEXT("UnpinActors raises nothing"), UnpinActors({ Guid }).IsEmpty());
			TestFalse(TEXT("Unpinned"), IsActorPinned(Guid));
		});

		It(TEXT("refuses an actor inside an unloaded level instance"), [this]()
		{
			const TCHAR* InnerLabel = TEXT("ActorsToolsetInnerActor");
			const FString SubLevelPath = OpenNewSandboxLevel(TEXT("ActorsToolsetSub"), /*bWorldPartition=*/true);
			if (SubLevelPath.IsEmpty() ||
				!TestNotNull(TEXT("Inner actor spawned"), SpawnLabelledActor(InnerLabel, FVector::ZeroVector)) ||
				!TestTrue(TEXT("Sub-level saved"), LevelEditorSubsystem()->SaveCurrentLevel()))
			{
				return;
			}
			if (OpenNewSandboxLevel(TEXT("ActorsToolsetWorking"), /*bWorldPartition=*/true).IsEmpty())
			{
				return;
			}
			ALevelInstance* FirstPlacement = PlaceLoadedLevelInstance(SubLevelPath, TEXT("PlacedLI0"), FVector::ZeroVector);
			ALevelInstance* SecondPlacement = PlaceLoadedLevelInstance(SubLevelPath, TEXT("PlacedLI1"), FVector(10000, 0, 0));
			if (!FirstPlacement || !SecondPlacement || !TestTrue(TEXT("Working level saved"), LevelEditorSubsystem()->SaveCurrentLevel()))
			{
				return;
			}
			ULevelInstanceSubsystem* LevelInstanceSubsystem = EditorWorld()->GetSubsystem<ULevelInstanceSubsystem>();
			LevelInstanceSubsystem->BlockUnloadLevelInstance(FirstPlacement);
			LevelInstanceSubsystem->BlockUnloadLevelInstance(SecondPlacement);
			// BlockUnloadLevelInstance only queues the unload while nothing is loading, so the queue is flushed by hand.
			LevelInstanceSubsystem->OnUpdateStreamingState();

			const TArray<const FWorldPartitionActorDescInstance*> Descriptors = FindDescriptors(InnerLabel);
			if (!TestEqual(TEXT("One descriptor per placement"), Descriptors.Num(), 2))
			{
				return;
			}
			const FGuid Guid = Descriptors[0]->GetGuid();
			TestEqual(TEXT("The placements share the actor GUID"), Descriptors[1]->GetGuid(), Guid);

			const FString Error = PinActors({ Guid });
			TestTrue(TEXT("Refused while its level instances are unloaded"), Error.Contains(TEXT("cannot be pinned individually")));
			TestTrue(TEXT("Says it follows its level instance"), Error.Contains(TEXT("with its level instance")));
			TestFalse(TEXT("Level instance contents are never pinned"), IsActorPinned(Guid));
			TestTrue(TEXT("UnpinActors leaves level instance contents alone"), UnpinActors({ Guid }).IsEmpty());
		});
	});
}

#endif
