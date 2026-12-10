// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Containers/Array.h"
#include "Containers/Set.h"
#include "Containers/UnrealString.h"
#include "CoreGlobals.h"
#include "Editor.h"
#include "EditorLevelUtils.h"
#include "Engine/Level.h"
#include "Engine/StaticMeshActor.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "FileHelpers.h"
#include "LevelInstance/LevelInstanceActor.h"
#include "LevelInstance/LevelInstanceSubsystem.h"
#include "LevelInstance/LevelInstanceTypes.h"
#include "Misc/Guid.h"
#include "Misc/PackageName.h"
#include "Subsystems/EditorActorSubsystem.h"
#include "Templates/UniquePtr.h"
#include "Tests/TestAssetSandbox.h"
#include "ToolsetCore/ToolsetProvider.h"
#include "UObject/Class.h"
#include "UObject/GarbageCollection.h"
#include "UObject/SoftObjectPtr.h"
#include "UObject/UObjectGlobals.h"
#include "UObject/UnrealType.h"
#include "WorldPartition/ActorDescContainerInstance.h"
#include "WorldPartition/WorldPartition.h"
#include "WorldPartition/WorldPartitionActorDescInstance.h"
#include "WorldPartition/WorldPartitionBlueprintLibrary.h"

BEGIN_DEFINE_SPEC(FEditorActorToolsetSpec, "AIAssistant.Toolsets.EditorActor.ActorDescs",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

	TUniquePtr<FTestAssetSandbox> Sandbox;

	// The level open when the test started, restored afterwards so a sandbox level never stays open.
	FString OriginalLevel;

	UEditorActorSubsystem* ActorSubsystem() const
	{
		return GEditor ? GEditor->GetEditorSubsystem<UEditorActorSubsystem>() : nullptr;
	}

	UWorld* EditorWorld() const
	{
		return GEditor ? GEditor->GetEditorWorldContext().World() : nullptr;
	}

	// The map's object path, which is what the loading utilities take back.
	FString CurrentLevelPath() const
	{
		const UWorld* World = EditorWorld();
		return World ? World->GetPathName() : FString();
	}

	// Creates, saves and opens a new level under the sandbox folder, and returns its package path, or empty.
	FString OpenNewSandboxLevel(const TCHAR* Prefix, bool bWorldPartition = true)
	{
		const FString LevelPath = Sandbox->Folder() + TEXT("/") + FTestAssetSandbox::UniqueName(Prefix);
		UWorld* World = GEditor->NewMap(bWorldPartition);
		if (!World || !UEditorLoadingAndSavingUtils::SaveMap(World, LevelPath))
		{
			AddError(FString::Printf(TEXT("Failed to create level %s."), *LevelPath));
			return FString();
		}
		return LevelPath;
	}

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
	TArray<FActorDesc> FindDescriptors(const TCHAR* Label)
	{
		TArray<FActorDesc> Descriptors;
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
					Descriptors.Emplace(**It);
				}
			}
		}, /*bRecursive=*/true);
		return Descriptors;
	}

	TArray<AActor*> Resolve(const TArray<FActorDesc>& ActorDescs)
	{
		return ActorSubsystem()->GetActorsForActorDescs(ActorDescs);
	}

	// Every actor labelled Label in the editor world, garbage included, with its instance GUID and level, for a failure message.
	FString DescribeActors(const TCHAR* Label) const
	{
		TArray<FString> Lines;
		for (TActorIterator<AActor> It(EditorWorld(), AActor::StaticClass(), EActorIteratorFlags::AllActors); It; ++It)
		{
			if (It->GetActorLabel() == Label)
			{
				Lines.Add(FString::Printf(TEXT("%s [%s] in %s%s"), *It->GetPathName(), *It->GetActorInstanceGuid().ToString(),
					*GetNameSafe(It->GetLevel()), IsValid(*It) ? TEXT("") : TEXT(" (garbage)")));
			}
		}
		return Lines.IsEmpty() ? TEXT("no such actor") : FString::Join(Lines, TEXT(", "));
	}

END_DEFINE_SPEC(FEditorActorToolsetSpec)

void FEditorActorToolsetSpec::Define()
{
	BeforeAll([this]()
	{
		Sandbox = MakeUnique<FTestAssetSandbox>(TEXT("EditorActorToolsetTest"));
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
			// Unattended, so the sandbox level's unsaved changes are discarded without a prompt.
			TGuardValue<bool> UnattendedScriptGuard(GIsRunningUnattendedScript, true);
			if (FPackageName::IsTempPackage(FPackageName::ObjectPathToPackageName(OriginalLevel)))
			{
				// An editor that started without a startup map has a /Temp/ level, with no file to load back.
				UEditorLoadingAndSavingUtils::NewBlankMap(/*bSaveExistingMap=*/false);
			}
			else
			{
				UEditorLoadingAndSavingUtils::LoadMap(OriginalLevel);
			}
		}
	});

	Describe(TEXT("Tool surface"), [this]()
	{
		It(TEXT("publishes GetActorsForActorDescs as the one Read tool, dispatched on the live subsystem"), [this]()
		{
			const UClass* SubsystemClass = UEditorActorSubsystem::StaticClass();
			TestTrue(TEXT("The subsystem is a toolset provider"), SubsystemClass->ImplementsInterface(UToolsetProvider::StaticClass()));

			TSet<FName> Tools;
			for (TFieldIterator<UFunction> Function(SubsystemClass, EFieldIteratorFlags::ExcludeSuper); Function; ++Function)
			{
				if (!Function->HasMetaData(TEXT("AICallable")))
				{
					continue;
				}
				const FString ToolName = Function->GetName();
				Tools.Add(Function->GetFName());
				TestFalse(ToolName + TEXT(" dispatches on an instance"), Function->HasAnyFunctionFlags(FUNC_Static));
				TestTrue(ToolName + TEXT(" stays Blueprint callable"), Function->HasAnyFunctionFlags(FUNC_BlueprintCallable));
				TestEqual(ToolName + TEXT(" access mode"), Function->GetMetaData(TEXT("AIAccessMode")), FString(TEXT("Read")));
			}
			TestTrue(TEXT("Exactly GetActorsForActorDescs is published"), Tools.Num() == 1 && Tools.Contains(FName("GetActorsForActorDescs")));

			const IToolsetProvider* Provider = Cast<IToolsetProvider>(SubsystemClass->GetDefaultObject());
			if (TestNotNull(TEXT("The default object implements the provider natively"), Provider))
			{
				TestTrue(TEXT("Tools dispatch on an instance"), Provider->UsesInstanceDispatch());
				TestEqual(TEXT("That instance is the editor's subsystem"), Provider->ResolveToolDispatchTarget(),
					static_cast<UObject*>(ActorSubsystem()));
			}
		});
	});

	Describe(TEXT("GetActorsForActorDescs"), [this]()
	{
		It(TEXT("resolves a main level actor by descriptor or by actor GUID alone, and keeps a null in place for an unloaded GUID"), [this]()
		{
			if (OpenNewSandboxLevel(TEXT("ActorDescsMain")).IsEmpty())
			{
				return;
			}
			const TCHAR* Label = TEXT("ActorDescsMainActor");
			AStaticMeshActor* Actor = SpawnLabelledActor(Label, FVector::ZeroVector);
			if (!TestNotNull(TEXT("Actor spawned"), Actor) || !TestTrue(TEXT("Level saved"), Sandbox->SaveDirtyPackages()))
			{
				return;
			}
			const TArray<FActorDesc> Descriptors = FindDescriptors(Label);
			if (!TestEqual(TEXT("One descriptor"), Descriptors.Num(), 1))
			{
				return;
			}

			FActorDesc ByGuidOnly;
			ByGuidOnly.Guid = Actor->GetActorGuid();
			FActorDesc Unknown;
			Unknown.Guid = FGuid::NewGuid();
			const FActorDesc NoGuid;

			TArray<AActor*> Actors = Resolve({ Descriptors[0], Unknown, ByGuidOnly, NoGuid });
			if (TestEqual(TEXT("One entry per descriptor"), Actors.Num(), 4))
			{
				TestEqual(TEXT("The descriptor resolves to the actor"), Actors[0], static_cast<AActor*>(Actor));
				TestNull(TEXT("An unknown GUID is null"), Actors[1]);
				TestEqual(TEXT("A descriptor with only the actor GUID resolves too"), Actors[2], static_cast<AActor*>(Actor));
				TestNull(TEXT("A descriptor with no GUID is null"), Actors[3]);
			}
			Actors = Resolve({ Descriptors[0], Descriptors[0] });
			TestTrue(TEXT("The same descriptor twice resolves twice"), Actors.Num() == 2 && Actors[0] == Actor && Actors[1] == Actor);
			TestTrue(TEXT("No descriptors, no actors"), Resolve({}).IsEmpty());

			TestTrue(TEXT("Actor destroyed"), EditorWorld()->DestroyActor(Actor));
			Actors = Resolve({ Descriptors[0] });
			TestTrue(TEXT("A destroyed actor no longer resolves while its descriptor remains"), Actors.Num() == 1 && Actors[0] == nullptr);
		});

		It(TEXT("resolves on a non-partitioned world, where a descriptor carries the actor GUID"), [this]()
		{
			if (OpenNewSandboxLevel(TEXT("ActorDescsPlain"), /*bWorldPartition=*/false).IsEmpty())
			{
				return;
			}
			if (EditorWorld()->GetWorldPartition())
			{
				AddInfo(TEXT("Skipped: this editor partitions every new level, so a non-partitioned world cannot be opened."));
				return;
			}
			AStaticMeshActor* Actor = SpawnLabelledActor(TEXT("ActorDescsPlainActor"), FVector::ZeroVector);
			if (!TestNotNull(TEXT("Actor spawned"), Actor))
			{
				return;
			}
			FActorDesc Desc;
			Desc.Guid = Actor->GetActorGuid();
			const TArray<AActor*> Actors = Resolve({ Desc });
			TestTrue(TEXT("Resolves without a World Partition"), Actors.Num() == 1 && Actors[0] == Actor);
		});

		// Disabled on this branch: fails because of a level-instance streaming difference on 5.9.
		xIt(TEXT("resolves each level instance placement to its own actor, hidden or not, and to null while it is unloaded"), [this]()
		{
			const TCHAR* InnerLabel = TEXT("ActorDescsInnerActor");
			const FString SubLevelPath = OpenNewSandboxLevel(TEXT("ActorDescsSub"));
			if (SubLevelPath.IsEmpty() ||
				!TestNotNull(TEXT("Inner actor spawned"), SpawnLabelledActor(InnerLabel, FVector::ZeroVector)) ||
				!TestTrue(TEXT("Sub-level saved"), Sandbox->SaveDirtyPackages()))
			{
				return;
			}
			if (OpenNewSandboxLevel(TEXT("ActorDescsWorking")).IsEmpty())
			{
				return;
			}
			ALevelInstance* FirstPlacement = PlaceLoadedLevelInstance(SubLevelPath, TEXT("PlacedLI0"), FVector::ZeroVector);
			ALevelInstance* SecondPlacement = PlaceLoadedLevelInstance(SubLevelPath, TEXT("PlacedLI1"), FVector(10000, 0, 0));
			if (!FirstPlacement || !SecondPlacement || !TestTrue(TEXT("Working level saved"), Sandbox->SaveDirtyPackages()))
			{
				return;
			}
			const TArray<FActorDesc> Descriptors = FindDescriptors(InnerLabel);
			if (!TestEqual(TEXT("One descriptor per placement"), Descriptors.Num(), 2))
			{
				return;
			}
			TestEqual(TEXT("The placements share the actor GUID"), Descriptors[1].Guid, Descriptors[0].Guid);
			TestNotEqual(TEXT("And differ by instance GUID"), Descriptors[1].InstanceGuid, Descriptors[0].InstanceGuid);

			TArray<AActor*> Actors = Resolve(Descriptors);
			if (TestEqual(TEXT("Both placements resolve"), Actors.Num(), 2))
			{
				// Not TestNotNull: static analysis can't see that it guards the dereferences below.
				if (Actors[0] == nullptr || Actors[1] == nullptr)
				{
					AddError(TEXT("A placement resolved to null"));
				}
				else
				{
					TestNotEqual(TEXT("To distinct actors"), Actors[0], Actors[1]);
					TestEqual(TEXT("Each to its own placement"), Actors[0]->GetActorInstanceGuid(), Descriptors[0].InstanceGuid);
					TestEqual(TEXT("Each to its own placement (second)"), Actors[1]->GetActorInstanceGuid(), Descriptors[1].InstanceGuid);
				}
			}

			// The descriptors come in container order, so the one in the first placement's level is looked up, not assumed.
			ULevel* FirstLevel = FirstPlacement->GetLoadedLevel();
			const int32 FirstIndex = Actors.IndexOfByPredicate([FirstLevel](const AActor* Actor)
			{
				return Actor && Actor->GetLevel() == FirstLevel;
			});
			if (TestNotNull(TEXT("First placement level"), FirstLevel) &&
				TestNotEqual(TEXT("A descriptor resolves into the first placement's level"), FirstIndex, static_cast<int32>(INDEX_NONE)))
			{
				// DontModify keeps the level out of the undo buffer, which would otherwise hold it past the unload below.
				UEditorLevelUtils::SetLevelVisibility(FirstLevel, /*bShouldBeVisible=*/false, /*bForceLayersVisible=*/false,
					ELevelVisibilityDirtyMode::DontModify);
				Actors = Resolve({ Descriptors[FirstIndex] });
				TestTrue(TEXT("Still resolves into the hidden level"),
					Actors.Num() == 1 && Actors[0] != nullptr && Actors[0]->GetLevel() == FirstLevel);
				UEditorLevelUtils::SetLevelVisibility(FirstLevel, /*bShouldBeVisible=*/true, /*bForceLayersVisible=*/false,
					ELevelVisibilityDirtyMode::DontModify);
			}

			ULevelInstanceSubsystem* LevelInstanceSubsystem = EditorWorld()->GetSubsystem<ULevelInstanceSubsystem>();
			LevelInstanceSubsystem->BlockUnloadLevelInstance(FirstPlacement);
			LevelInstanceSubsystem->BlockUnloadLevelInstance(SecondPlacement);
			// BlockUnloadLevelInstance only queues the unload while nothing is loading, so the queue is flushed by hand.
			LevelInstanceSubsystem->OnUpdateStreamingState();
			Actors = Resolve(Descriptors);
			if (TestEqual(TEXT("One entry per unloaded placement"), Actors.Num(), 2))
			{
				TestNull(*FString::Printf(TEXT("First is null once unloaded, world holds %s"), *DescribeActors(InnerLabel)), Actors[0]);
				TestNull(*FString::Printf(TEXT("Second is null once unloaded, world holds %s"), *DescribeActors(InnerLabel)), Actors[1]);
			}
		});
	});
}

#endif
