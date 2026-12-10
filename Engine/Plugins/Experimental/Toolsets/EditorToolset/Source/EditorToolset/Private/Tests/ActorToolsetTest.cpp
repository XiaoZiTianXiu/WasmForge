// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "ActorToolset.h"

#include "ActorToolsetTestFixtures.h"
#include "Algo/Count.h"
#include "AssetToolsModule.h"
#include "Components/PointLightComponent.h"
#include "Components/SceneComponent.h"
#include "Components/SphereComponent.h"
#include "Components/StaticMeshComponent.h"
#include "DiffTestHelpers.h"
#include "Editor.h"
#include "Editor/Transactor.h"
#include "EditorToolsetHelpers.h"
#include "Engine/Blueprint.h"
#include "Engine/Level.h"
#include "Engine/StaticMesh.h"
#include "Engine/StaticMeshActor.h"
#include "Engine/World.h"
#include "Factories/BlueprintFactory.h"
#include "GameFramework/Actor.h"
#include "GameFramework/DefaultPawn.h"
#include "IAssetTools.h"
#include "Materials/MaterialInterface.h"
#include "Misc/App.h"
#include "Misc/AutomationTest.h"
#include "Misc/ScopeExit.h"
#include "SubobjectData.h"
#include "SubobjectDataHandle.h"
#include "SubobjectDataSubsystem.h"
#include "Subsystems/EditorActorSubsystem.h"
#include "ToolsetRegistry/Tests/TestAssetSandbox.h"
#include "ToolsetRegistry/ToolCallExceptionHandler.h"
#include "UObject/Package.h"
#include "UObject/StrongObjectPtr.h"

#if WITH_DEV_AUTOMATION_TESTS

BEGIN_DEFINE_SPEC(FActorToolsetSpec, "AIAssistant.Toolsets.EditorToolset.ActorToolset",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter
	| EAutomationTestFlags::CriticalPriority)

	// Captures the error raised by a tool call, or empty if none was raised.
	FString CaptureError(TFunction<void()> Body)
	{
		UE::ToolsetRegistry::FToolCallExceptionHandler ExceptionHandler;
		ExceptionHandler.CaptureErrorsIn(MoveTemp(Body));
		return ExceptionHandler.GetException();
	}

	// Where Blueprint fixtures are created
	TUniquePtr<FTestAssetSandbox> Sandbox;

	// Actors are spawned here rather than into the open level, so the user's level isn't dirtied
	UWorld* TestWorld = nullptr;

	// Set by the one test that places an actor in the user's open level, so AfterEach can undo the
	// dirtying that causes
	TWeakObjectPtr<UPackage> PlacedLevelPackage;
	bool bPlacedLevelPackageWasDirty = false;
	TWeakObjectPtr<UPackage> PlacedExternalActorPackage;

	TArray<TStrongObjectPtr<AActor>> SpawnedActors;

	// Spawns a plain actor with a real, registered root SceneComponent (mirroring what the
	// editor's "place actor" flow gives an empty actor), tracked for destruction in AfterEach.
	AActor* SpawnTestActor(const FVector& Location = FVector::ZeroVector)
	{
		UWorld* World = TestWorld;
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
		// A bare AActor has no root component at spawn time, so SpawnActor's Location/Rotation
		// have nothing to apply to and are otherwise lost - set it explicitly now that Root
		// exists. Root has no attach parent, so relative space is world space here.
		Root->SetRelativeLocation(Location);
		SpawnedActors.Add(TStrongObjectPtr<AActor>(Actor));
		return Actor;
	}

	// Spawns an AStaticMeshActor (already has a root StaticMeshComponent), for tests that need
	// non-zero, deterministic actor bounds or a real StaticMeshComponent property to diff.
	AStaticMeshActor* SpawnStaticMeshActor(const FVector& Location = FVector::ZeroVector)
	{
		UWorld* World = TestWorld;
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

	// Creates a Blueprint asset fixture in the sandbox: AssetTools.CreateAsset with a UBlueprintFactory.
	UBlueprint* CreateTestBlueprint(
		const FString& NamePrefix, UClass* ParentClass, EBlueprintType Type = BPTYPE_Normal)
	{
		IAssetTools& AssetTools = FModuleManager::LoadModuleChecked<FAssetToolsModule>(TEXT("AssetTools")).Get();
		const FString Name = FTestAssetSandbox::UniqueName(*FString::Printf(TEXT("BP_ActorToolsetTestFixture_%s"), *NamePrefix));
		UBlueprintFactory* Factory = NewObject<UBlueprintFactory>();
		Factory->ParentClass = ParentClass;
		Factory->BlueprintType = Type;
		return Cast<UBlueprint>(
			AssetTools.CreateAsset(Name, Sandbox->Folder(), UBlueprint::StaticClass(), Factory));
	}

	AActor* GetBlueprintCdo(UBlueprint* Blueprint)
	{
		return Blueprint && Blueprint->GeneratedClass
			? Cast<AActor>(Blueprint->GeneratedClass->GetDefaultObject())
			: nullptr;
	}

	// Finds a scene component by name on the Blueprint's current CDO. Blueprint edits recompile and can
	// replace the CDO, so it's looked up fresh each time.
	USceneComponent* FindBlueprintComponent(UBlueprint* Blueprint, const TCHAR* Name)
	{
		AActor* Cdo = GetBlueprintCdo(Blueprint);
		if (!Cdo)
		{
			return nullptr;
		}
		for (UActorComponent* Component : UActorToolset::GetComponents(Cdo, nullptr))
		{
			if (Component && Component->GetName().Contains(Name))
			{
				return Cast<USceneComponent>(Component);
			}
		}
		return nullptr;
	}

	// The newest transaction on the editor's undo stack, or null when the stack is empty.
	const FTransaction* NewestUndoTransaction() const
	{
		const UTransactor* Transactor = GEditor ? GEditor->Trans.Get() : nullptr;
		const int32 Index = Transactor ? Transactor->GetQueueLength() - Transactor->GetUndoCount() - 1 : INDEX_NONE;
		return Index >= 0 ? Transactor->GetTransaction(Index) : nullptr;
	}

	// Runs Edit and checks that it recorded an undo transaction titled ExpectedTitle, then undoes that
	// transaction and runs ExpectUndone. It only undoes a transaction that Edit recorded, never one
	// that was already on the user's undo stack, and it leaves nothing behind to redo. ExpectEdited, if
	// given, runs after Edit and before the undo, to check that the edit did what it should.
	void ExpectUndoable(
		const TCHAR* Tool, const TCHAR* ExpectedTitle, TFunctionRef<void()> Edit, TFunctionRef<void()> ExpectUndone,
		TFunctionRef<void()> ExpectEdited = []() {})
	{
		if (!TestNotNull(TEXT("Editor undo stack"), GEditor ? GEditor->Trans.Get() : nullptr))
		{
			return;
		}
		const FTransaction* Before = NewestUndoTransaction();
		const FGuid BeforeId = Before ? Before->GetId() : FGuid();
		Edit();
		ExpectEdited();
		const FTransaction* After = NewestUndoTransaction();
		const bool bRecorded = After && After->GetId() != BeforeId;
		if (!TestTrue(FString::Printf(TEXT("%s records an undo transaction"), Tool), bRecorded) || !After)
		{
			return;
		}
		TestEqual(FString::Printf(TEXT("%s transaction title"), Tool), After->GetTitle().ToString(),
			FString(ExpectedTitle));
		if (TestTrue(FString::Printf(TEXT("%s can be undone"), Tool),
			GEditor->UndoTransaction(/*bCanRedo=*/ false)))
		{
			ExpectUndone();
		}
	}

	// Runs Edit and checks that it left the undo stack as it was, as a call that changes nothing should.
	void ExpectNoUndoEntry(const TCHAR* Tool, TFunctionRef<void()> Edit)
	{
		if (!TestNotNull(TEXT("Editor undo stack"), GEditor ? GEditor->Trans.Get() : nullptr))
		{
			return;
		}
		const FTransaction* Before = NewestUndoTransaction();
		const FGuid BeforeId = Before ? Before->GetId() : FGuid();
		Edit();
		const FTransaction* After = NewestUndoTransaction();
		TestTrue(FString::Printf(TEXT("%s records no undo transaction"), Tool),
			(After ? After->GetId() : FGuid()) == BeforeId);
	}

END_DEFINE_SPEC(FActorToolsetSpec)

void FActorToolsetSpec::Define()
{
	using namespace UE::EditorToolset::Testing;

	BeforeAll([this]()
	{
		Sandbox = MakeUnique<FTestAssetSandbox>(TEXT("ActorToolsetSpecTemp"));
		TestWorld = UWorld::CreateWorld(EWorldType::Inactive, /*bInformEngineOfWorld=*/ false);
	});

	AfterAll([this]()
	{
		if (TestWorld)
		{
			TestWorld->DestroyWorld(/*bInformEngineOfWorld=*/ false);
			TestWorld = nullptr;
		}
		Sandbox.Reset();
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

		if (UPackage* ExternalPackage = PlacedExternalActorPackage.Get())
		{
			ExternalPackage->ClearDirtyFlag();
		}
		if (UPackage* LevelPackage = PlacedLevelPackage.Get())
		{
			if (!bPlacedLevelPackageWasDirty)
			{
				LevelPackage->ClearDirtyFlag();
			}
		}
		PlacedLevelPackage.Reset();
		PlacedExternalActorPackage.Reset();
	});

	Describe(TEXT("GetLabel/SetLabel"), [this]()
	{
		It(TEXT("round-trips a label"), [this]()
		{
			AActor* Actor = SpawnTestActor();
			if (TestNotNull(TEXT("Actor spawned"), Actor))
			{
				UActorToolset::SetLabel(Actor, TEXT("MyLabel"));
				TestEqual(TEXT("Label matches"), UActorToolset::GetLabel(Actor), FString(TEXT("MyLabel")));
			}
		});
	});

	Describe(TEXT("Tags"), [this]()
	{
		It(TEXT("adds, queries, and removes tags"), [this]()
		{
			AActor* Actor = SpawnTestActor();
			if (TestNotNull(TEXT("Actor spawned"), Actor))
			{
				TestEqual(TEXT("No tags initially"), UActorToolset::GetTags(Actor).Num(), 0);
				TestFalse(TEXT("HasTag false"), UActorToolset::HasTag(Actor, TEXT("mytag")));
				UActorToolset::AddTag(Actor, TEXT("mytag"));
				TestTrue(TEXT("HasTag true"), UActorToolset::HasTag(Actor, TEXT("mytag")));
				TestTrue(TEXT("GetTags contains it"), UActorToolset::GetTags(Actor).Contains(TEXT("mytag")));
				UActorToolset::RemoveTag(Actor, TEXT("mytag"));
				TestFalse(TEXT("HasTag false after remove"), UActorToolset::HasTag(Actor, TEXT("mytag")));
			}
		});

		It(TEXT("GetTags returns multiple tags in insertion order"), [this]()
		{
			AActor* Actor = SpawnTestActor();
			if (TestNotNull(TEXT("Actor spawned"), Actor))
			{
				UActorToolset::AddTag(Actor, TEXT("alpha"));
				UActorToolset::AddTag(Actor, TEXT("beta"));
				UActorToolset::AddTag(Actor, TEXT("gamma"));
				const TArray<FString> Expected = {TEXT("alpha"), TEXT("beta"), TEXT("gamma")};
				TestTrue(TEXT("Order matches"), UActorToolset::GetTags(Actor) == Expected);
			}
		});

		It(TEXT("AddTag raises on a duplicate tag"), [this]()
		{
			AActor* Actor = SpawnTestActor();
			if (TestNotNull(TEXT("Actor spawned"), Actor))
			{
				UActorToolset::AddTag(Actor, TEXT("mytag"));
				const FString Error = CaptureError([&]() { UActorToolset::AddTag(Actor, TEXT("mytag")); });
				TestTrue(TEXT("Raises"), Error.Contains(TEXT("already has tag")));
			}
		});

		It(TEXT("RemoveTag raises when the tag is missing"), [this]()
		{
			AActor* Actor = SpawnTestActor();
			if (TestNotNull(TEXT("Actor spawned"), Actor))
			{
				const FString Error = CaptureError([&]() { UActorToolset::RemoveTag(Actor, TEXT("missing")); });
				TestTrue(TEXT("Raises"), Error.Contains(TEXT("does not have tag")));
			}
		});
	});

	Describe(TEXT("GetActorTransform/SetActorTransform"), [this]()
	{
		It(TEXT("round-trips a scene actor's transform"), [this]()
		{
			AActor* Actor = SpawnTestActor();
			if (TestNotNull(TEXT("Actor spawned"), Actor))
			{
				const FTransform NewTransform(FVector(1, 2, 3));
				UActorToolset::SetActorTransform(Actor, NewTransform.GetTranslation(), {}, {});
				TestEqual(TEXT("Location matches"), Actor->GetActorLocation(), NewTransform.GetTranslation());
				TestEqual(TEXT("Get matches"),
					UActorToolset::GetActorTransform(Actor).GetTranslation(), NewTransform.GetTranslation());
			}
		});

		It(TEXT("round-trips a blueprint actor's default transform"), [this]()
		{
			UBlueprint* Blueprint = CreateTestBlueprint(TEXT("SetActorTransform"), AActor::StaticClass());
			AActor* Cdo = GetBlueprintCdo(Blueprint);
			if (TestNotNull(TEXT("Blueprint CDO"), Cdo))
			{
				const FTransform NewTransform(FVector(11, 22, 33));
				UActorToolset::SetActorTransform(Cdo, NewTransform.GetTranslation(), {}, {});
				// SetActorTransform recompiles the blueprint, regenerating the CDO.
				Cdo = GetBlueprintCdo(Blueprint);
				TestEqual(TEXT("Get matches"),
					UActorToolset::GetActorTransform(Cdo).GetTranslation(), NewTransform.GetTranslation());
			}
		});

		// An actor loaded without its level being opened has never registered its components, so the engine
		// reports its world transform and bounds as identity. A duplicate is in the same state: its components
		// are unregistered and their world transforms were never computed.
		It(TEXT("reads and writes the true world transform and bounds of an actor whose components are unregistered"), [this]()
		{
			const FVector Location(7800.0, 4800.0, 0.0);
			const FRotator Yaw90(0.0, 90.0, 0.0);
			AStaticMeshActor* Source = SpawnStaticMeshActor(Location);
			UStaticMesh* Cube = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cube.Cube"));
			if (!TestNotNull(TEXT("Actor spawned"), Source) || !TestNotNull(TEXT("Cube loaded"), Cube))
			{
				return;
			}
			Source->GetStaticMeshComponent()->SetStaticMesh(Cube);
			Source->SetActorRotation(Yaw90);
			USceneComponent* SourceChild = NewObject<USceneComponent>(Source, TEXT("Child"));
			SourceChild->SetupAttachment(Source->GetRootComponent());
			SourceChild->SetRelativeLocation(FVector(100.0, 0.0, 0.0));
			Source->AddInstanceComponent(SourceChild);
			SourceChild->RegisterComponent();

			AStaticMeshActor* Actor = CastChecked<AStaticMeshActor>(StaticDuplicateObject(Source, Source->GetOuter()));
			ON_SCOPE_EXIT
			{
				Actor->MarkAsGarbage();
			};
			USceneComponent* Root = Actor->GetRootComponent();
			USceneComponent* Child = FindObject<USceneComponent>(Actor, TEXT("Child"));
			if (!TestNotNull(TEXT("Root"), Root) || !TestNotNull(TEXT("Child"), Child)
				|| !TestFalse(TEXT("Root is unregistered"), Root->IsRegistered()))
			{
				return;
			}
			// The control: the engine's own read is wrong in this state, so the reads below test something.
			TestEqual(TEXT("Control: the engine reads identity"), Actor->GetActorLocation(), FVector::ZeroVector);

			TestEqual(TEXT("GetActorTransform reads the stored location"),
				UActorToolset::GetActorTransform(Actor).GetTranslation(), Location);
			TestTrue(TEXT("GetActorTransform reads the stored rotation"),
				UActorToolset::GetActorTransform(Actor).Rotator().Equals(Yaw90, 1.e-4));
			TestTrue(TEXT("GetComponentTransform composes the attach chain"),
				UActorToolset::GetComponentTransform(Child).GetTranslation().Equals(FVector(7800.0, 4900.0, 0.0), 1.e-3));
			const FBox Bounds = UActorToolset::GetActorBounds(Actor);
			TestTrue(TEXT("Bounds is valid"), Bounds.IsValid != 0);
			TestTrue(TEXT("Bounds min is the cube at the stored location"), Bounds.Min.Equals(Location - FVector(50.0), 1.e-3));
			TestTrue(TEXT("Bounds max is the cube at the stored location"), Bounds.Max.Equals(Location + FVector(50.0), 1.e-3));

			// A world-space no-op used to compute against identity and wipe the stored location.
			UActorToolset::SetActorTransform(Actor, Location, {}, {});
			TestEqual(TEXT("A world-space no-op keeps the stored location"), Root->GetRelativeLocation(), Location);
			UActorToolset::SetComponentTransform(Child, FVector(7800.0, 5000.0, 0.0), {}, {});
			TestTrue(TEXT("A world-space child write is stored relative to its true parent"),
				Child->GetRelativeLocation().Equals(FVector(200.0, 0.0, 0.0), 1.e-3));

			UActorToolset::SetActorTransform(Actor, FVector(1000.0, 0.0, 0.0), {}, {});
			TestEqual(TEXT("A world-space move is stored"), Root->GetRelativeLocation(), FVector(1000.0, 0.0, 0.0));
			TestTrue(TEXT("The child's world transform follows its moved parent"),
				UActorToolset::GetComponentTransform(Child).GetTranslation().Equals(FVector(1000.0, 200.0, 0.0), 1.e-3));
			TestFalse(TEXT("Nothing was registered"), Root->IsRegistered() || Child->IsRegistered());
		});

		It(TEXT("reads and writes the true world transform of an unregistered component of a registered actor"), [this]()
		{
			AActor* Actor = SpawnTestActor(FVector(500.0, 0.0, 0.0));
			if (!TestNotNull(TEXT("Actor spawned"), Actor))
			{
				return;
			}
			USceneComponent* Child = NewObject<USceneComponent>(Actor, TEXT("UnregisteredChild"));
			Child->SetupAttachment(Actor->GetRootComponent());
			Child->SetRelativeLocation_Direct(FVector(0.0, 50.0, 0.0));
			Actor->AddInstanceComponent(Child);
			if (!TestFalse(TEXT("Child is unregistered"), Child->IsRegistered()))
			{
				return;
			}
			TestEqual(TEXT("GetComponentTransform composes the attach chain"),
				UActorToolset::GetComponentTransform(Child).GetTranslation(), FVector(500.0, 50.0, 0.0));
			UActorToolset::SetComponentTransform(Child, FVector(600.0, 50.0, 0.0), {}, {});
			TestEqual(TEXT("A world-space write is stored relative to the parent"), Child->GetRelativeLocation(), FVector(100.0, 50.0, 0.0));
		});
	});

	Describe(TEXT("Partial transform updates"), [this]()
	{
		It(TEXT("SetActorTransform keeps the location and scale when only the rotation is set"), [this]()
		{
			AActor* Actor = SpawnTestActor();
			if (!TestNotNull(TEXT("Actor spawned"), Actor))
			{
				return;
			}
			UActorToolset::SetActorTransform(Actor, FVector(1, 2, 3), FRotator(0, 30, 0), FVector(1.5, 1.5, 1.5));
			UActorToolset::SetActorTransform(Actor, {}, FRotator(0, 60, 0), {});
			const FTransform Result = UActorToolset::GetActorTransform(Actor);
			TestEqual(TEXT("Location kept"), Result.GetTranslation(), FVector(1, 2, 3));
			TestEqual(TEXT("Scale kept"), Result.GetScale3D(), FVector(1.5, 1.5, 1.5));
			TestTrue(TEXT("Rotation set"), Result.Rotator().Equals(FRotator(0, 60, 0), UE_KINDA_SMALL_NUMBER));
		});

		It(TEXT("SetActorTransform keeps the location and rotation when only the scale is set"), [this]()
		{
			AActor* Actor = SpawnTestActor();
			if (!TestNotNull(TEXT("Actor spawned"), Actor))
			{
				return;
			}
			UActorToolset::SetActorTransform(Actor, FVector(1, 2, 3), FRotator(0, 30, 0), FVector(1.5, 1.5, 1.5));
			UActorToolset::SetActorTransform(Actor, {}, {}, FVector(3, 3, 3));
			const FTransform Result = UActorToolset::GetActorTransform(Actor);
			TestEqual(TEXT("Location kept"), Result.GetTranslation(), FVector(1, 2, 3));
			TestEqual(TEXT("Scale set"), Result.GetScale3D(), FVector(3, 3, 3));
			TestTrue(TEXT("Rotation kept"), Result.Rotator().Equals(FRotator(0, 30, 0), UE_KINDA_SMALL_NUMBER));
		});

		It(TEXT("SetComponentTransform keeps the rotation and scale when only the location is set"), [this]()
		{
			AActor* Actor = SpawnTestActor();
			if (!TestNotNull(TEXT("Actor spawned"), Actor))
			{
				return;
			}
			USceneComponent* Child = Cast<USceneComponent>(
				UActorToolset::AddComponent(Actor, USceneComponent::StaticClass(), TEXT("Child")));
			if (!TestNotNull(TEXT("Child added"), Child))
			{
				return;
			}
			UActorToolset::SetComponentTransform(Child, FVector(1, 2, 3), FRotator(0, 30, 0), FVector(2, 2, 2), false);
			UActorToolset::SetComponentTransform(Child, FVector(1, 2, 100), {}, {}, false);
			TestEqual(TEXT("Location set"), Child->GetRelativeLocation(), FVector(1, 2, 100));
			TestEqual(TEXT("Scale kept"), Child->GetRelativeScale3D(), FVector(2, 2, 2));
			TestTrue(TEXT("Rotation kept"), Child->GetRelativeRotation().Equals(FRotator(0, 30, 0), UE_KINDA_SMALL_NUMBER));
		});
	});

	Describe(TEXT("GetComponentTransform/SetComponentTransform"), [this]()
	{
		It(TEXT("round-trips world space for a non-root component with an offset, rotated parent"), [this]()
		{
			AActor* Actor = SpawnTestActor();
			if (!TestNotNull(TEXT("Actor spawned"), Actor))
			{
				return;
			}
			Actor->GetRootComponent()->SetRelativeTransform(
				FTransform(FRotator(0, 90, 0), FVector(100, 0, 0)));
			UActorComponent* ChildComponent = UActorToolset::AddComponent(
				Actor, USceneComponent::StaticClass(), TEXT("Child"));
			USceneComponent* Child = Cast<USceneComponent>(ChildComponent);
			if (!TestNotNull(TEXT("Child added"), Child))
			{
				return;
			}
			const FTransform NewWorld(FVector(100, 50, 0));
			UActorToolset::SetComponentTransform(Child, NewWorld.GetTranslation(), {}, {}, true);
			TestEqual(TEXT("Get matches"),
				UActorToolset::GetComponentTransform(Child).GetTranslation().X, NewWorld.GetTranslation().X);
			TestEqual(TEXT("World transform matches"),
				Child->GetComponentToWorld().GetTranslation().Y, NewWorld.GetTranslation().Y);
		});

		It(TEXT("relative space is parent-local, distinct from world-space Get"), [this]()
		{
			AActor* Actor = SpawnTestActor();
			if (!TestNotNull(TEXT("Actor spawned"), Actor))
			{
				return;
			}
			Actor->GetRootComponent()->SetRelativeTransform(
				FTransform(FRotator(0, 90, 0), FVector(100, 0, 0)));
			USceneComponent* Child = Cast<USceneComponent>(
				UActorToolset::AddComponent(Actor, USceneComponent::StaticClass(), TEXT("Child")));
			if (!TestNotNull(TEXT("Child added"), Child))
			{
				return;
			}
			const FTransform NewRelative(FVector(50, 0, 0));
			UActorToolset::SetComponentTransform(Child, NewRelative.GetTranslation(), {}, {}, false);
			TestEqual(TEXT("Relative matches"), Child->GetRelativeLocation(), NewRelative.GetTranslation());
			// World-space differs from the relative value because the parent is offset/rotated.
			const FVector WorldTranslation = UActorToolset::GetComponentTransform(Child).GetTranslation();
			TestTrue(TEXT("World-space Y is non-zero"), !FMath::IsNearlyZero(WorldTranslation.Y));
		});

		It(TEXT("composes a blueprint component's actor-relative transform through its attach chain"), [this]()
		{
			UBlueprint* Blueprint = CreateTestBlueprint(TEXT("SetComponentTransform"), AActor::StaticClass());
			AActor* Cdo = GetBlueprintCdo(Blueprint);
			if (!TestNotNull(TEXT("Blueprint CDO"), Cdo))
			{
				return;
			}
			UActorToolset::SetActorTransform(Cdo, FVector(100, 0, 0), FRotator(0, 90, 0), {});
			UActorToolset::AddComponent(Blueprint, USceneComponent::StaticClass(), TEXT("Child"));
			Cdo = GetBlueprintCdo(Blueprint);
			auto FindChild = [this, Cdo]() -> USceneComponent*
			{
				for (UActorComponent* Comp : UActorToolset::GetComponents(Cdo, nullptr))
				{
					if (Comp && Comp->GetName().Contains(TEXT("Child")))
					{
						return Cast<USceneComponent>(Comp);
					}
				}
				return nullptr;
			};
			USceneComponent* Child = FindChild();
			if (!TestNotNull(TEXT("Child found"), Child))
			{
				return;
			}
			const FTransform NewActorRelative(FVector(100, 50, 0));
			UActorToolset::SetComponentTransform(Child, NewActorRelative.GetTranslation(), {}, {}, true);
			// SetComponentTransform recompiles the blueprint, regenerating the CDO - re-fetch.
			Cdo = GetBlueprintCdo(Blueprint);
			Child = FindChild();
			if (TestNotNull(TEXT("Child still found"), Child))
			{
				TestEqual(TEXT("Actor-relative Get matches"),
					UActorToolset::GetComponentTransform(Child).GetTranslation(), NewActorRelative.GetTranslation());
			}
		});
	});

	Describe(TEXT("LookAt"), [this]()
	{
		It(TEXT("rotates a scene actor to face a target"), [this]()
		{
			AActor* Actor = SpawnTestActor(FVector(0, 0, 400));
			if (TestNotNull(TEXT("Actor spawned"), Actor))
			{
				UActorToolset::LookAt(Actor, FVector(100, 0, 100));
				const FRotator Rot = UActorToolset::GetActorTransform(Actor).Rotator();
				TestEqual(TEXT("Yaw"), Rot.Yaw, 0.0, 0.1);
				TestEqual(TEXT("Pitch"), Rot.Pitch, -71.57, 0.1);
			}
		});

		It(TEXT("rotates a blueprint actor's default"), [this]()
		{
			UBlueprint* Blueprint = CreateTestBlueprint(TEXT("LookAt"), AActor::StaticClass());
			AActor* Cdo = GetBlueprintCdo(Blueprint);
			if (!TestNotNull(TEXT("Blueprint CDO"), Cdo))
			{
				return;
			}
			UActorToolset::LookAt(Cdo, FVector(0, 100, -100));
			Cdo = GetBlueprintCdo(Blueprint);
			const FRotator Rot = UActorToolset::GetActorTransform(Cdo).Rotator();
			TestEqual(TEXT("Yaw"), Rot.Yaw, 90.0, 0.1);
			TestEqual(TEXT("Pitch"), Rot.Pitch, -45.0, 0.1);
		});
	});

	Describe(TEXT("Root and parent components"), [this]()
	{
		It(TEXT("GetRootComponent returns the actor's root"), [this]()
		{
			AActor* Actor = SpawnTestActor();
			if (TestNotNull(TEXT("Actor spawned"), Actor))
			{
				TestEqual(TEXT("Matches"), UActorToolset::GetRootComponent(Actor), Actor->GetRootComponent());
			}
		});

		It(TEXT("GetComponentActor resolves the owning actor"), [this]()
		{
			AActor* Actor = SpawnTestActor();
			if (!TestNotNull(TEXT("Actor spawned"), Actor))
			{
				return;
			}
			UActorComponent* Component = UActorToolset::AddComponent(
				Actor, UPointLightComponent::StaticClass(), TEXT("TestLight"));
			TestEqual(TEXT("Matches"), UActorToolset::GetComponentActor(Component), Actor);
		});

		It(TEXT("GetComponentActor resolves the owning CDO actor for a blueprint component"), [this]()
		{
			UBlueprint* Blueprint = CreateTestBlueprint(TEXT("GetComponentActorBlueprint"), AActor::StaticClass());
			if (!TestNotNull(TEXT("Blueprint created"), Blueprint))
			{
				return;
			}
			UActorComponent* Component = UActorToolset::AddComponent(
				Blueprint, UPointLightComponent::StaticClass(), TEXT("TestLight"));
			AActor* Cdo = GetBlueprintCdo(Blueprint);
			if (TestNotNull(TEXT("Component added"), Component) && TestNotNull(TEXT("CDO"), Cdo))
			{
				TestEqual(TEXT("Matches"), UActorToolset::GetComponentActor(Component), Cdo);
			}
		});

		It(TEXT("GetComponentActor raises for an un-owned component"), [this]()
		{
			TStrongObjectPtr<UPointLightComponent> Orphan(NewObject<UPointLightComponent>());
			const FString Error = CaptureError([&]() { UActorToolset::GetComponentActor(Orphan.Get()); });
			TestTrue(TEXT("Raises"), Error.Contains(TEXT("Could not determine owning actor")));
		});

		It(TEXT("GetParentComponent/SetParentComponent attach and detach in a scene"), [this]()
		{
			AActor* Actor = SpawnTestActor();
			AActor* ParentActor = SpawnTestActor();
			if (!TestNotNull(TEXT("Actor spawned"), Actor) || !TestNotNull(TEXT("Parent spawned"), ParentActor))
			{
				return;
			}
			TestNull(TEXT("No parent initially"), UActorToolset::GetParentComponent(Actor->GetRootComponent()));
			UActorToolset::SetParentComponent(Actor->GetRootComponent(), ParentActor->GetRootComponent());
			TestEqual(TEXT("Parent matches"),
				UActorToolset::GetParentComponent(Actor->GetRootComponent()), ParentActor->GetRootComponent());
			UActorToolset::SetParentComponent(Actor->GetRootComponent(), nullptr);
			TestNull(TEXT("No attach parent actor"), Actor->GetAttachParentActor());
		});

		It(TEXT("GetParentComponent returns null for a blueprint CDO's root component"), [this]()
		{
			UBlueprint* Blueprint = CreateTestBlueprint(TEXT("GetParentComponentBlueprintDefault"), AActor::StaticClass());
			AActor* Cdo = GetBlueprintCdo(Blueprint);
			if (!TestNotNull(TEXT("CDO"), Cdo))
			{
				return;
			}
			USceneComponent* Root = UActorToolset::GetRootComponent(Cdo);
			if (TestNotNull(TEXT("Root found"), Root))
			{
				TestNull(TEXT("No parent"), UActorToolset::GetParentComponent(Root));
			}
		});

		It(TEXT("SetParentComponent raises reparenting an instance root to a component of the same actor"), [this]()
		{
			AActor* Actor = SpawnTestActor();
			if (!TestNotNull(TEXT("Actor spawned"), Actor))
			{
				return;
			}
			UActorComponent* Child = UActorToolset::AddComponent(
				Actor, USceneComponent::StaticClass(), TEXT("Child"));
			const FString Error = CaptureError([&]()
			{
				UActorToolset::SetParentComponent(Actor->GetRootComponent(), Cast<USceneComponent>(Child));
			});
			TestTrue(TEXT("Raises"), Error.Contains(TEXT("Cannot reparent the root component")));
		});

		It(TEXT("blueprint: reparents the root to a promoted component, removing the DefaultSceneRoot"), [this]()
		{
			UBlueprint* Blueprint = CreateTestBlueprint(TEXT("SetParentComponentPromote"), AActor::StaticClass());
			if (!TestNotNull(TEXT("Blueprint created"), Blueprint))
			{
				return;
			}
			UActorComponent* NewRoot = UActorToolset::AddComponent(
				Blueprint, USceneComponent::StaticClass(), TEXT("NewRoot"));
			AActor* Cdo = GetBlueprintCdo(Blueprint);
			if (!TestNotNull(TEXT("New root added"), NewRoot) || !TestNotNull(TEXT("CDO"), Cdo))
			{
				return;
			}
			UActorToolset::SetParentComponent(
				UActorToolset::GetRootComponent(Cdo), Cast<USceneComponent>(NewRoot));
			Cdo = GetBlueprintCdo(Blueprint);
			TestEqual(TEXT("Only the promoted component remains"), UActorToolset::GetComponents(Cdo, nullptr).Num(), 1);
			TestTrue(TEXT("New root is now the root"),
				UActorToolset::GetRootComponent(Cdo)->GetName().Contains(TEXT("NewRoot")));
		});

		It(TEXT("blueprint: SetParentComponent raises when the parent belongs to a different blueprint"), [this]()
		{
			UBlueprint* BlueprintA = CreateTestBlueprint(TEXT("CrossActorA"), AActor::StaticClass());
			UBlueprint* BlueprintB = CreateTestBlueprint(TEXT("CrossActorB"), AActor::StaticClass());
			UActorComponent* OtherComponent = UActorToolset::AddComponent(
				BlueprintB, USceneComponent::StaticClass(), TEXT("OtherComp"));
			AActor* Cdo = GetBlueprintCdo(BlueprintA);
			if (!TestNotNull(TEXT("CDO"), Cdo) || !TestNotNull(TEXT("Other component"), OtherComponent))
			{
				return;
			}
			const FString Error = CaptureError([&]()
			{
				UActorToolset::SetParentComponent(
					UActorToolset::GetRootComponent(Cdo), Cast<USceneComponent>(OtherComponent));
			});
			TestTrue(TEXT("Raises"), Error.Contains(TEXT("not a component of the same blueprint")));
		});

		It(TEXT("blueprint: SetParentComponent raises promoting a non-reparentable native component to root"), [this]()
		{
			// Regression for UE-380915: DefaultPawn provides a native, non-root
			// StaticMeshComponent that cannot be reparented to root.
			UBlueprint* Blueprint = CreateTestBlueprint(TEXT("NonReparentable"), ADefaultPawn::StaticClass());
			AActor* Cdo = GetBlueprintCdo(Blueprint);
			if (!TestNotNull(TEXT("CDO"), Cdo))
			{
				return;
			}
			TArray<UActorComponent*> Roots = UActorToolset::GetComponents(Cdo, USphereComponent::StaticClass());
			TArray<UActorComponent*> Meshes = UActorToolset::GetComponents(Cdo, UStaticMeshComponent::StaticClass());
			if (!TestTrue(TEXT("Has native root"), Roots.Num() > 0)
				|| !TestTrue(TEXT("Has native mesh"), Meshes.Num() > 0))
			{
				return;
			}
			const FString Error = CaptureError([&]()
			{
				UActorToolset::SetParentComponent(
					Cast<USceneComponent>(Roots[0]), Cast<USceneComponent>(Meshes[0]));
			});
			TestTrue(TEXT("Raises"), Error.Contains(TEXT("cannot be promoted to the scene root")));
		});

		It(TEXT("blueprint: SetParentComponent raises parenting a component to itself"), [this]()
		{
			UBlueprint* Blueprint = CreateTestBlueprint(TEXT("SelfParent"), AActor::StaticClass());
			UActorComponent* Component = UActorToolset::AddComponent(
				Blueprint, USceneComponent::StaticClass(), TEXT("Comp"));
			if (!TestNotNull(TEXT("Component added"), Component))
			{
				return;
			}
			USceneComponent* AsScene = Cast<USceneComponent>(Component);
			const FString Error = CaptureError([&]()
			{
				UActorToolset::SetParentComponent(AsScene, AsScene);
			});
			TestTrue(TEXT("Raises"), Error.Contains(TEXT("Cannot parent")));
		});

		It(TEXT("blueprint: reparenting a non-root component under the current scene root does not self-parent"), [this]()
		{
			// Regression: previously routed through MakeNewSceneRoot, which self-parented the
			// existing root when promoting it to itself and tripped an ensure in GetActorRootHandle.
			UBlueprint* Blueprint = CreateTestBlueprint(TEXT("ReparentToExistingRoot"), AActor::StaticClass());
			if (!TestNotNull(TEXT("Blueprint created"), Blueprint))
			{
				return;
			}
			UActorComponent* NewRoot = UActorToolset::AddComponent(
				Blueprint, USceneComponent::StaticClass(), TEXT("NewRoot"));
			AActor* Cdo = GetBlueprintCdo(Blueprint);
			if (!TestNotNull(TEXT("New root added"), NewRoot) || !TestNotNull(TEXT("CDO"), Cdo))
			{
				return;
			}
			UActorToolset::SetParentComponent(UActorToolset::GetRootComponent(Cdo), Cast<USceneComponent>(NewRoot));
			UActorToolset::AddComponent(Blueprint, USceneComponent::StaticClass(), TEXT("Child"));
			Cdo = GetBlueprintCdo(Blueprint);

			auto FindByName = [this, &Cdo](const TCHAR* Name) -> USceneComponent*
			{
				for (UActorComponent* Comp : UActorToolset::GetComponents(Cdo, nullptr))
				{
					if (Comp && Comp->GetName().Contains(Name))
					{
						return Cast<USceneComponent>(Comp);
					}
				}
				return nullptr;
			};

			USceneComponent* Root = FindByName(TEXT("NewRoot"));
			USceneComponent* Child = FindByName(TEXT("Child"));
			if (!TestNotNull(TEXT("Root found"), Root) || !TestNotNull(TEXT("Child found"), Child))
			{
				return;
			}
			UActorToolset::SetParentComponent(Child, Root);
			Cdo = GetBlueprintCdo(Blueprint);
			Root = FindByName(TEXT("NewRoot"));
			Child = FindByName(TEXT("Child"));
			if (TestNotNull(TEXT("Root still found"), Root) && TestNotNull(TEXT("Child still found"), Child))
			{
				TestEqual(TEXT("Child's parent is the root"), UActorToolset::GetParentComponent(Child), Root);
				TestTrue(TEXT("Root is still the scene root"),
					UActorToolset::GetRootComponent(Cdo)->GetName().Contains(TEXT("NewRoot")));
			}
		});

		It(TEXT("blueprint: reparents a non-root component under another non-root sibling component"), [this]()
		{
			UBlueprint* Blueprint = CreateTestBlueprint(TEXT("ReparentBetweenComponents"), AActor::StaticClass());
			if (!TestNotNull(TEXT("Blueprint created"), Blueprint))
			{
				return;
			}
			UActorToolset::AddComponent(Blueprint, USceneComponent::StaticClass(), TEXT("SiblingA"));
			UActorToolset::AddComponent(Blueprint, USceneComponent::StaticClass(), TEXT("SiblingB"));
			AActor* Cdo = GetBlueprintCdo(Blueprint);
			if (!TestNotNull(TEXT("CDO"), Cdo))
			{
				return;
			}

			auto FindByName = [this, &Cdo](const TCHAR* Name) -> USceneComponent*
			{
				for (UActorComponent* Comp : UActorToolset::GetComponents(Cdo, nullptr))
				{
					if (Comp && Comp->GetName().Contains(Name))
					{
						return Cast<USceneComponent>(Comp);
					}
				}
				return nullptr;
			};

			USceneComponent* SiblingA = FindByName(TEXT("SiblingA"));
			USceneComponent* SiblingB = FindByName(TEXT("SiblingB"));
			if (!TestNotNull(TEXT("SiblingA found"), SiblingA) || !TestNotNull(TEXT("SiblingB found"), SiblingB))
			{
				return;
			}
			UActorToolset::SetParentComponent(SiblingB, SiblingA);
			Cdo = GetBlueprintCdo(Blueprint);
			SiblingA = FindByName(TEXT("SiblingA"));
			SiblingB = FindByName(TEXT("SiblingB"));
			if (TestNotNull(TEXT("SiblingA still found"), SiblingA) && TestNotNull(TEXT("SiblingB still found"), SiblingB))
			{
				TestEqual(TEXT("SiblingB's parent is SiblingA"), UActorToolset::GetParentComponent(SiblingB), SiblingA);
			}
		});
	});

	Describe(TEXT("GetActorBounds"), [this]()
	{
		It(TEXT("returns the exact mesh-based bounds for an actor with a static mesh"), [this]()
		{
			AStaticMeshActor* Actor = SpawnStaticMeshActor();
			UObject* Cube = StaticLoadObject(UObject::StaticClass(), nullptr, TEXT("/Engine/BasicShapes/Cube.Cube"));
			if (!TestNotNull(TEXT("Actor spawned"), Actor) || !TestNotNull(TEXT("Cube loaded"), Cube))
			{
				return;
			}
			Actor->GetStaticMeshComponent()->SetStaticMesh(Cast<UStaticMesh>(Cube));
			const FBox Bounds = UActorToolset::GetActorBounds(Actor);
			TestTrue(TEXT("Bounds is valid"), Bounds.IsValid != 0);
			TestEqual(TEXT("Min matches"), Bounds.Min, FVector(-50.0, -50.0, -50.0));
			TestEqual(TEXT("Max matches"), Bounds.Max, FVector(50.0, 50.0, 50.0));
		});

		It(TEXT("returns the exact editor-placement bounds for a plain empty actor"), [this]()
		{
			// Uses UEditorActorSubsystem::SpawnActorFromClass, which goes through the editor's
			// real actor-placement flow (FLevelEditorViewportClient::TryPlacingActorFromObject)
			// rather than a bare spawn. That flow attaches a default editor-visualization
			// billboard sprite to an otherwise componentless actor. That sprite's fixed-size
			// bounds - not a mesh - is what produces the exact box below;
			// SpawnTestActor's manually-created SceneComponent root does not get one.
			UEditorActorSubsystem* Eas = GEditor ? GEditor->GetEditorSubsystem<UEditorActorSubsystem>() : nullptr;
			if (!TestNotNull(TEXT("EditorActorSubsystem available"), Eas) || !Eas)
			{
				return;
			}
			// This places into the user's open level, so note its state to restore it afterward
			UWorld* EditorWorld = GEditor->GetEditorWorldContext().World();
			if (ULevel* CurrentLevel = EditorWorld ? EditorWorld->GetCurrentLevel() : nullptr)
			{
				PlacedLevelPackage = CurrentLevel->GetOutermost();
				bPlacedLevelPackageWasDirty = CurrentLevel->GetOutermost()->IsDirty();
			}
			AActor* Actor = Eas->SpawnActorFromClass(AActor::StaticClass(), FVector::ZeroVector, FRotator::ZeroRotator, true);
			if (!TestNotNull(TEXT("Actor spawned"), Actor))
			{
				return;
			}
			PlacedExternalActorPackage = Actor->GetExternalPackage();
			SpawnedActors.Add(TStrongObjectPtr<AActor>(Actor));
			const FBox Bounds = UActorToolset::GetActorBounds(Actor);
			TestTrue(TEXT("Bounds is valid"), Bounds.IsValid != 0);
			if (!FApp::CanEverRender())
			{
				// The billboard's bounds come from its sprite texture's size (see
				// UBillboardComponent::CalcBounds), which needs real platform data that never
				// builds under null RHI - the exact box below is only meaningful when rendering
				// is possible. Just confirm it collapsed to a point at the actor's location
				// instead of asserting the real editor's exact size.
				TestEqual(TEXT("Min collapses to the actor's location under null RHI"),
					Bounds.Min, Actor->GetActorLocation());
				TestEqual(TEXT("Max collapses to the actor's location under null RHI"),
					Bounds.Max, Actor->GetActorLocation());
				return;
			}
			TestEqual(TEXT("Min matches"), Bounds.Min, FVector(-128.0, -128.0, -128.0));
			TestEqual(TEXT("Max matches"), Bounds.Max, FVector(128.0, 128.0, 128.0));
		});
	});

	Describe(TEXT("GetComponents/AddComponent/RemoveComponent"), [this]()
	{
		It(TEXT("GetComponents matches the engine's own component list exactly"), [this]()
		{
			AActor* Actor = SpawnTestActor();
			if (!TestNotNull(TEXT("Actor spawned"), Actor))
			{
				return;
			}
			const TArray<UActorComponent*> Expected = Actor->K2_GetComponentsByClass(UActorComponent::StaticClass());
			const TArray<UActorComponent*> Actual = UActorToolset::GetComponents(Actor, nullptr);
			TestEqual(TEXT("Count matches"), Actual.Num(), Expected.Num());
			for (int32 Index = 0; Index < FMath::Min(Actual.Num(), Expected.Num()); ++Index)
			{
				TestEqual(TEXT("Component matches"), Actual[Index], Expected[Index]);
			}
		});

		It(TEXT("GetComponents leaves out editor-only and visualization components when asked"), [this]()
		{
			AActor* Actor = SpawnTestActor();
			if (!TestNotNull(TEXT("Actor spawned"), Actor))
			{
				return;
			}
			UActorComponent* EditorOnly =
				UE::EditorToolset::AddComponent(Actor, USceneComponent::StaticClass(), TEXT("EditorOnly"));
			UActorComponent* Visualization =
				UE::EditorToolset::AddComponent(Actor, USceneComponent::StaticClass(), TEXT("Visualization"));
			if (!TestNotNull(TEXT("Editor-only component added"), EditorOnly)
				|| !TestNotNull(TEXT("Visualization component added"), Visualization))
			{
				return;
			}
			EditorOnly->bIsEditorOnly = true;
			Visualization->SetIsVisualizationComponent(true);

			const TArray<UActorComponent*> All = UActorToolset::GetComponents(Actor, nullptr);
			TestTrue(TEXT("Includes editor-only by default"),
				All.Contains(EditorOnly) && All.Contains(Visualization));
			const TArray<UActorComponent*> GameOnly = UActorToolset::GetComponents(Actor, nullptr, false);
			TestFalse(TEXT("Leaves out the editor-only component"), GameOnly.Contains(EditorOnly));
			TestFalse(TEXT("Leaves out the visualization component"), GameOnly.Contains(Visualization));
			TestTrue(TEXT("Keeps the root"), GameOnly.Contains(Actor->GetRootComponent()));
		});

		It(TEXT("GetComponents keeps a visualization component whose editor-only flag was cleared, since it cooks"), [this]()
		{
			AActor* Actor = SpawnTestActor();
			if (!TestNotNull(TEXT("Actor spawned"), Actor))
			{
				return;
			}
			UActorComponent* Visualization =
				UE::EditorToolset::AddComponent(Actor, USceneComponent::StaticClass(), TEXT("CookedVisualization"));
			if (!TestNotNull(TEXT("Visualization component added"), Visualization))
			{
				return;
			}
			Visualization->SetIsVisualizationComponent(true);
			Visualization->bIsEditorOnly = false;

			TestTrue(TEXT("Keeps the visualization component"),
				UActorToolset::GetComponents(Actor, nullptr, false).Contains(Visualization));
		});

		It(TEXT("GetUsedMaterials matches the engine's own used materials, overrides included"), [this]()
		{
			AStaticMeshActor* Actor = SpawnStaticMeshActor();
			UStaticMesh* Cube = Cast<UStaticMesh>(
				StaticLoadObject(UObject::StaticClass(), nullptr, TEXT("/Engine/BasicShapes/Cube.Cube")));
			UMaterialInterface* Override = Cast<UMaterialInterface>(StaticLoadObject(UObject::StaticClass(), nullptr,
				TEXT("/Engine/BasicShapes/BasicShapeMaterial.BasicShapeMaterial")));
			if (!TestNotNull(TEXT("Actor spawned"), Actor) || !TestNotNull(TEXT("Cube loaded"), Cube)
				|| !TestNotNull(TEXT("Material loaded"), Override))
			{
				return;
			}
			UStaticMeshComponent* Component = Actor->GetStaticMeshComponent();
			Component->SetStaticMesh(Cube);
			Component->SetMaterial(0, Override);

			TArray<UMaterialInterface*> Expected;
			Component->GetUsedMaterials(Expected);
			const TArray<UMaterialInterface*> Result = UActorToolset::GetUsedMaterials(Component);
			TestTrue(TEXT("Includes the override"), Result.Contains(Override));
			for (UMaterialInterface* Material : Expected)
			{
				TestTrue(TEXT("Includes every used material"), !Material || Result.Contains(Material));
			}
			TestFalse(TEXT("No null entries"), Result.Contains(nullptr));

			// The engine appends the component's overlay material after the slot materials without removing duplicates,
			// so an overlay that matches the override is listed twice. Skip rather than fail if a later engine dedups it.
			Component->SetOverlayMaterial(Override);
			TArray<UMaterialInterface*> WithOverlay;
			Component->GetUsedMaterials(WithOverlay);
			if (Algo::Count(WithOverlay, Override) < 2)
			{
				AddInfo(TEXT("Skipped the duplicate check: the engine didn't list the overlay material twice."));
				return;
			}
			TestEqual(TEXT("Lists a material used twice once"),
				static_cast<int32>(Algo::Count(UActorToolset::GetUsedMaterials(Component), Override)), 1);
		});

		It(TEXT("GetUsedMaterials raises for a null component"), [this]()
		{
			const FString Error = CaptureError([]() { UActorToolset::GetUsedMaterials(nullptr); });
			TestFalse(TEXT("Raised"), Error.IsEmpty());
		});

		It(TEXT("GetUsedMaterials raises for a class default object"), [this]()
		{
			TArray<UMaterialInterface*> Result;
			const FString Error = CaptureError([&Result]()
			{
				Result = UActorToolset::GetUsedMaterials(GetMutableDefault<UStaticMeshComponent>());
			});
			TestTrue(TEXT("Raises"), Error.Contains(TEXT("class default object")));
			TestTrue(TEXT("Returns nothing"), Result.IsEmpty());
		});

		It(TEXT("GetComponents filtered by class matches the engine's own filtered list"), [this]()
		{
			AActor* Actor = SpawnTestActor();
			if (!TestNotNull(TEXT("Actor spawned"), Actor))
			{
				return;
			}
			UActorToolset::AddComponent(Actor, UPointLightComponent::StaticClass(), TEXT("TestLight"));
			UClass* FilterClass = UPointLightComponent::StaticClass();
			const TArray<UActorComponent*> Expected = Actor->K2_GetComponentsByClass(FilterClass);
			const TArray<UActorComponent*> Actual = UActorToolset::GetComponents(Actor, FilterClass);
			TestEqual(TEXT("Count matches"), Actual.Num(), Expected.Num());
			for (int32 Index = 0; Index < FMath::Min(Actual.Num(), Expected.Num()); ++Index)
			{
				TestEqual(TEXT("Component matches"), Actual[Index], Expected[Index]);
			}
		});

		It(TEXT("blueprint: GetComponents returns an added component"), [this]()
		{
			UBlueprint* Blueprint = CreateTestBlueprint(TEXT("GetComponentsBlueprint"), AActor::StaticClass());
			if (!TestNotNull(TEXT("Blueprint created"), Blueprint))
			{
				return;
			}
			UActorToolset::AddComponent(Blueprint, UPointLightComponent::StaticClass(), TEXT("TestLight"));
			AActor* Cdo = GetBlueprintCdo(Blueprint);
			if (!TestNotNull(TEXT("CDO"), Cdo))
			{
				return;
			}
			const TArray<UActorComponent*> Components = UActorToolset::GetComponents(Cdo, nullptr);
			const bool bHasLight = Components.ContainsByPredicate([](UActorComponent* Comp)
			{
				return Comp && Comp->IsA<UPointLightComponent>();
			});
			TestTrue(TEXT("Contains the added light"), bHasLight);
		});

		It(TEXT("blueprint: GetComponents filtered by class returns an exact count"), [this]()
		{
			UBlueprint* Blueprint = CreateTestBlueprint(TEXT("GetComponentsFilteredBlueprint"), AActor::StaticClass());
			if (!TestNotNull(TEXT("Blueprint created"), Blueprint))
			{
				return;
			}
			UActorToolset::AddComponent(Blueprint, UPointLightComponent::StaticClass(), TEXT("TestLight"));
			UActorToolset::AddComponent(Blueprint, UActorToolsetTestComponent::StaticClass(), TEXT("TestComponent"));
			AActor* Cdo = GetBlueprintCdo(Blueprint);
			if (!TestNotNull(TEXT("CDO"), Cdo))
			{
				return;
			}
			const TArray<UActorComponent*> Components =
				UActorToolset::GetComponents(Cdo, UPointLightComponent::StaticClass());
			TestEqual(TEXT("Exactly one match"), Components.Num(), 1);
			if (Components.Num() == 1)
			{
				TestTrue(TEXT("Is a PointLightComponent"), Components[0]->IsA<UPointLightComponent>());
			}
		});

		It(TEXT("blueprint: GetComponents leaves out every component of an editor-only actor when asked"), [this]()
		{
			UBlueprint* Blueprint = CreateTestBlueprint(TEXT("GetComponentsEditorOnlyBlueprint"), AActor::StaticClass());
			if (!TestNotNull(TEXT("Blueprint created"), Blueprint))
			{
				return;
			}
			UE::EditorToolset::AddComponent(Blueprint, UPointLightComponent::StaticClass(), TEXT("TestLight"));
			AActor* Cdo = GetBlueprintCdo(Blueprint);
			if (!TestNotNull(TEXT("CDO"), Cdo))
			{
				return;
			}
			Cdo->bIsEditorOnlyActor = true;

			TestTrue(TEXT("Includes the components by default"), UActorToolset::GetComponents(Cdo, nullptr).Num() > 0);
			TestEqual(TEXT("Leaves out every component"), UActorToolset::GetComponents(Cdo, nullptr, false).Num(), 0);
		});

		It(TEXT("GetComponents leaves out every component of an editor-only native class default object when asked"), [this]()
		{
			AStaticMeshActor* Cdo = GetMutableDefault<AStaticMeshActor>();
			const bool bWasEditorOnly = Cdo->bIsEditorOnlyActor;
			ON_SCOPE_EXIT
			{
				Cdo->bIsEditorOnlyActor = bWasEditorOnly;
			};
			Cdo->bIsEditorOnlyActor = true;

			// Only the filtered call is made, since gathering a native class default object's subobjects ensures
			TestTrue(TEXT("Has components"), Cdo->GetComponents().Num() > 0);
			TestEqual(TEXT("Leaves out every component"), UActorToolset::GetComponents(Cdo, nullptr, false).Num(), 0);
		});

		It(TEXT("adds a scene component to an actor instance, attached to the root"), [this]()
		{
			AActor* Actor = SpawnTestActor();
			if (!TestNotNull(TEXT("Actor spawned"), Actor))
			{
				return;
			}
			UActorComponent* NewComponent = UActorToolset::AddComponent(
				Actor, UPointLightComponent::StaticClass(), TEXT("TestLight"));
			USceneComponent* AsScene = Cast<USceneComponent>(NewComponent);
			if (TestNotNull(TEXT("Added"), AsScene))
			{
				TestEqual(TEXT("Name matches"), AsScene->GetName(), FString(TEXT("TestLight")));
				TestEqual(TEXT("Attached to root"), AsScene->GetAttachParent(), Actor->GetRootComponent());
			}
		});

		It(TEXT("adds a non-scene component to an actor instance"), [this]()
		{
			AActor* Actor = SpawnTestActor();
			if (!TestNotNull(TEXT("Actor spawned"), Actor))
			{
				return;
			}
			UActorComponent* NewComponent = UActorToolset::AddComponent(
				Actor, UActorToolsetTestComponent::StaticClass(), TEXT("TestComponent"));
			TestNotNull(TEXT("Added"), NewComponent);
		});

		It(TEXT("adds a component to a component instance"), [this]()
		{
			AActor* Actor = SpawnTestActor();
			if (!TestNotNull(TEXT("Actor spawned"), Actor))
			{
				return;
			}
			UActorComponent* Base = UActorToolset::AddComponent(
				Actor, USceneComponent::StaticClass(), TEXT("Root2"));
			UActorComponent* Child = UActorToolset::AddComponent(
				Base, UPointLightComponent::StaticClass(), TEXT("TestLight"));
			USceneComponent* ChildScene = Cast<USceneComponent>(Child);
			if (TestNotNull(TEXT("Added"), ChildScene))
			{
				TestEqual(TEXT("Attached to base"), ChildScene->GetAttachParent(), Cast<USceneComponent>(Base));
			}
		});

		It(TEXT("removes a component from an actor instance"), [this]()
		{
			AActor* Actor = SpawnTestActor();
			if (!TestNotNull(TEXT("Actor spawned"), Actor))
			{
				return;
			}
			UActorComponent* NewComponent = UActorToolset::AddComponent(
				Actor, UPointLightComponent::StaticClass(), TEXT("TestLight"));
			if (!TestNotNull(TEXT("Added"), NewComponent))
			{
				return;
			}
			UActorToolset::RemoveComponent(NewComponent);
			TestFalse(TEXT("No longer present"),
				UActorToolset::GetComponents(Actor, nullptr).Contains(NewComponent));
		});

		It(TEXT("blueprint: adds scene and non-scene components at every owner shape, and removes one"), [this]()
		{
			UBlueprint* Blueprint = CreateTestBlueprint(TEXT("AddRemoveComponent"), AActor::StaticClass());
			if (!TestNotNull(TEXT("Blueprint created"), Blueprint))
			{
				return;
			}

			// Owner == Blueprint, scene type.
			UActorComponent* Light = UActorToolset::AddComponent(
				Blueprint, UPointLightComponent::StaticClass(), TEXT("TestLight"));
			TestTrue(TEXT("Added to blueprint (scene)"),
				Light != nullptr && Light->GetName().Contains(TEXT("TestLight")));

			// Owner == Blueprint, non-scene type.
			UActorComponent* BlueprintNonScene = UActorToolset::AddComponent(
				Blueprint, UActorToolsetTestComponent::StaticClass(), TEXT("TestComponentOnBlueprint"));
			TestTrue(TEXT("Added to blueprint (non-scene)"),
				BlueprintNonScene != nullptr
					&& BlueprintNonScene->GetName().Contains(TEXT("TestComponentOnBlueprint")));

			// Owner == the blueprint's CDO actor, non-scene type.
			AActor* CdoForNonScene = GetBlueprintCdo(Blueprint);
			UActorComponent* NonScene = TestNotNull(TEXT("CDO"), CdoForNonScene)
				? UActorToolset::AddComponent(
					CdoForNonScene, UActorToolsetTestComponent::StaticClass(), TEXT("TestComponent"))
				: nullptr;
			TestTrue(TEXT("Added to CDO actor (non-scene)"),
				NonScene != nullptr && NonScene->GetName().Contains(TEXT("TestComponent")));

			// Owner == the blueprint's CDO actor, scene type. Re-fetch the CDO - the prior
			// AddComponent call recompiled the Blueprint, which can produce a fresh CDO instance.
			AActor* CdoForScene = GetBlueprintCdo(Blueprint);
			UActorComponent* CdoLight = TestNotNull(TEXT("CDO"), CdoForScene)
				? UActorToolset::AddComponent(CdoForScene, UPointLightComponent::StaticClass(), TEXT("TestLightOnCdo"))
				: nullptr;
			TestTrue(TEXT("Added to CDO actor (scene)"),
				CdoLight != nullptr && CdoLight->GetName().Contains(TEXT("TestLightOnCdo")));

			// Owner == an existing blueprint component (nested attachment), scene type.
			UActorComponent* NestedChild = Light
				? UActorToolset::AddComponent(Light, UPointLightComponent::StaticClass(), TEXT("NestedLight"))
				: nullptr;
			if (TestNotNull(TEXT("Nested component added"), NestedChild) && NestedChild)
			{
				TestTrue(TEXT("Nested name matches"), NestedChild->GetName().Contains(TEXT("NestedLight")));
			}

			// Remove the top-level light component from the blueprint, and confirm it's actually
			// gone from the blueprint's component list afterward (mirroring the instance-side check
			// above), not just that RemoveComponent reported success.
			if (Light)
			{
				UActorToolset::RemoveComponent(Light);
				AActor* CdoAfterRemove = GetBlueprintCdo(Blueprint);
				if (TestNotNull(TEXT("CDO after remove"), CdoAfterRemove))
				{
					TestFalse(TEXT("No longer present"),
						UActorToolset::GetComponents(CdoAfterRemove, nullptr).Contains(Light));
				}
			}
		});

		It(TEXT("surfaces a real SubobjectDataSubsystem failure as a raised error"), [this]()
		{
			// A Blueprint Function Library has no SimpleConstructionScript, so this constructs
			// the real failure condition USubobjectDataSubsystem::AddNewSubobject reports for
			// exactly this case.
			UBlueprint* FunctionLibraryBlueprint = CreateTestBlueprint(
				TEXT("NoScs"), UObject::StaticClass(), BPTYPE_FunctionLibrary);
			AActor* Actor = SpawnTestActor();
			if (!TestNotNull(TEXT("Function library blueprint created"), FunctionLibraryBlueprint)
				|| !TestNotNull(TEXT("Actor spawned"), Actor))
			{
				return;
			}
			TestNull(TEXT("Fixture has no SCS"), FunctionLibraryBlueprint->SimpleConstructionScript.Get());

			TArray<FSubobjectDataHandle> Handles;
			USubobjectDataSubsystem::Get()->GatherSubobjectData(Actor, Handles);
			FSubobjectDataHandle RootHandle;
			for (const FSubobjectDataHandle& Handle : Handles)
			{
				if (const FSubobjectData* Data = Handle.GetData(); Data && Data->IsRootComponent())
				{
					RootHandle = Handle;
					break;
				}
			}
			if (!TestTrue(TEXT("Found a real root handle"), RootHandle.IsValid()))
			{
				return;
			}

			const FString Error = CaptureError([&]()
			{
				UE::EditorToolset::AddComponentSubobject(
					RootHandle, USceneComponent::StaticClass(), TEXT("ShouldFail"), FunctionLibraryBlueprint);
			});
			TestTrue(TEXT("Raises with the engine's own SCS message"),
				Error.Contains(TEXT("construction script")));
		});
	});

	Describe(TEXT("Diff/GetCanonicalActorState"), [this]()
	{
		It(TEXT("diffing an actor against itself is empty"), [this]()
		{
			AActor* Actor = SpawnTestActor();
			if (TestNotNull(TEXT("Actor spawned"), Actor))
			{
				TestEqual(TEXT("Empty diff"), UActorToolset::Diff(Actor, Actor), FString());
			}
		});

		It(TEXT("diff is exact text naming the changed property when a mesh differs"), [this]()
		{
			AStaticMeshActor* ActorA = SpawnStaticMeshActor();
			AStaticMeshActor* ActorB = SpawnStaticMeshActor();
			UObject* Cube = StaticLoadObject(UObject::StaticClass(), nullptr, TEXT("/Engine/BasicShapes/Cube.Cube"));
			if (!TestNotNull(TEXT("Actor A"), ActorA) || !TestNotNull(TEXT("Actor B"), ActorB)
				|| !TestNotNull(TEXT("Cube"), Cube))
			{
				return;
			}
			ActorA->GetStaticMeshComponent()->SetStaticMesh(Cast<UStaticMesh>(Cube));
			const FString Diff = UActorToolset::Diff(ActorB, ActorA);

			// Exact-text regression test for DiffString's real output shape (a "~ [ old | new ]"
			// header followed by a left/annotation/right triplet). NormalizeDiffForComparison
			// strips the platform line-terminator's '\r' from both sides before comparing.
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

		It(TEXT("GetCanonicalActorState returns parseable JSON naming the actor's class"), [this]()
		{
			AActor* Actor = SpawnTestActor();
			if (TestNotNull(TEXT("Actor spawned"), Actor))
			{
				const FString State = UActorToolset::GetCanonicalActorState(Actor);
				TestTrue(TEXT("Names the class"), State.Contains(TEXT("Actor")));
				TestTrue(TEXT("Has a components section"), State.Contains(TEXT("\"components\"")));
			}
		});
	});

	// Each write tool must record one undo transaction, so Ctrl+Z reverts it instead of skipping to
	// an earlier edit (UE-411086). Components made with NewObject aren't transactional, so the tests
	// flag the ones they edit, as components made by the editor are.
	Describe(TEXT("Undo"), [this]()
	{
		It(TEXT("SetLabel is undoable"), [this]()
		{
			AActor* Actor = SpawnTestActor();
			if (!TestNotNull(TEXT("Actor spawned"), Actor))
			{
				return;
			}
			const FString Original = UActorToolset::GetLabel(Actor);
			ExpectUndoable(TEXT("SetLabel"), TEXT("Set Actor Label"),
				[Actor]()
				{
					UActorToolset::SetLabel(Actor, TEXT("Undoable"));
				},
				[this, Actor, Original]()
				{
					TestEqual(TEXT("Label restored"), UActorToolset::GetLabel(Actor), Original);
				});
		});

		It(TEXT("AddTag is undoable"), [this]()
		{
			AActor* Actor = SpawnTestActor();
			if (!TestNotNull(TEXT("Actor spawned"), Actor))
			{
				return;
			}
			ExpectUndoable(TEXT("AddTag"), TEXT("Add Actor Tag"),
				[Actor]()
				{
					UActorToolset::AddTag(Actor, TEXT("undoable"));
				},
				[this, Actor]()
				{
					TestFalse(TEXT("Tag removed"), UActorToolset::HasTag(Actor, TEXT("undoable")));
				});
		});

		It(TEXT("RemoveTag is undoable"), [this]()
		{
			AActor* Actor = SpawnTestActor();
			if (!TestNotNull(TEXT("Actor spawned"), Actor))
			{
				return;
			}
			// Added directly, so the setup doesn't leave a transaction on the user's undo stack.
			Actor->Tags.Add(TEXT("undoable"));
			ExpectUndoable(TEXT("RemoveTag"), TEXT("Remove Actor Tag"),
				[Actor]()
				{
					UActorToolset::RemoveTag(Actor, TEXT("undoable"));
				},
				[this, Actor]()
				{
					TestTrue(TEXT("Tag restored"), UActorToolset::HasTag(Actor, TEXT("undoable")));
				});
		});

		It(TEXT("SetActorTransform is undoable"), [this]()
		{
			AActor* Actor = SpawnTestActor(FVector(1, 2, 3));
			if (!TestNotNull(TEXT("Actor spawned"), Actor))
			{
				return;
			}
			Actor->GetRootComponent()->SetFlags(RF_Transactional);
			ExpectUndoable(TEXT("SetActorTransform"), TEXT("Set Actor Transform"),
				[Actor]()
				{
					UActorToolset::SetActorTransform(Actor, FVector(100, 200, 300), {}, {});
				},
				[this, Actor]()
				{
					TestEqual(TEXT("Location restored"), Actor->GetActorLocation(), FVector(1, 2, 3));
				});
		});

		It(TEXT("LookAt is undoable"), [this]()
		{
			AActor* Actor = SpawnTestActor();
			if (!TestNotNull(TEXT("Actor spawned"), Actor))
			{
				return;
			}
			Actor->GetRootComponent()->SetFlags(RF_Transactional);
			const FRotator Original = Actor->GetActorRotation();
			ExpectUndoable(TEXT("LookAt"), TEXT("Look At"),
				[Actor]()
				{
					UActorToolset::LookAt(Actor, FVector(0, 1000, 0));
				},
				[this, Actor, Original]()
				{
					TestTrue(TEXT("Rotation restored"), Actor->GetActorRotation().Equals(Original, 0.01));
				});
		});

		It(TEXT("SetComponentTransform is undoable"), [this]()
		{
			AActor* Actor = SpawnTestActor();
			if (!TestNotNull(TEXT("Actor spawned"), Actor))
			{
				return;
			}
			USceneComponent* Root = Actor->GetRootComponent();
			Root->SetFlags(RF_Transactional);
			ExpectUndoable(TEXT("SetComponentTransform"), TEXT("Set Component Transform"),
				[Root]()
				{
					UActorToolset::SetComponentTransform(Root, FVector(10, 20, 30), {}, {});
				},
				[this, Root]()
				{
					TestEqual(TEXT("Location restored"), Root->GetComponentLocation(), FVector::ZeroVector);
				});
		});

		It(TEXT("SetParentComponent is undoable"), [this]()
		{
			AActor* Actor = SpawnTestActor();
			AActor* ParentActor = SpawnTestActor();
			if (!TestNotNull(TEXT("Actor spawned"), Actor) || !TestNotNull(TEXT("Parent spawned"), ParentActor))
			{
				return;
			}
			USceneComponent* Root = Actor->GetRootComponent();
			USceneComponent* ParentRoot = ParentActor->GetRootComponent();
			Root->SetFlags(RF_Transactional);
			ParentRoot->SetFlags(RF_Transactional);
			ExpectUndoable(TEXT("SetParentComponent"), TEXT("Set Component Parent"),
				[Root, ParentRoot]()
				{
					UActorToolset::SetParentComponent(Root, ParentRoot);
				},
				[this, Root]()
				{
					TestNull(TEXT("Detached again"), Root->GetAttachParent());
				});
		});

		It(TEXT("AddComponent is undoable"), [this]()
		{
			AActor* Actor = SpawnTestActor();
			if (!TestNotNull(TEXT("Actor spawned"), Actor))
			{
				return;
			}
			// The new component is attached under the root, so the root has to be restored on undo too. Its
			// undo record only exists if the root is transactional, as it is on an editor-spawned actor.
			USceneComponent* Root = Actor->GetRootComponent();
			Root->SetFlags(RF_Transactional);
			const int32 ChildCountBefore = Root->GetAttachChildren().Num();
			TWeakObjectPtr<UActorComponent> Added;
			ExpectUndoable(TEXT("AddComponent"), TEXT("Add Component"),
				[Actor, &Added]()
				{
					Added = UActorToolset::AddComponent(
						Actor, UPointLightComponent::StaticClass(), TEXT("UndoLight"));
				},
				[this, Actor, Root, ChildCountBefore, &Added]()
				{
					TestFalse(TEXT("Component removed"),
						Added.IsValid() && UActorToolset::GetComponents(Actor, nullptr).Contains(Added.Get()));
					TestEqual(TEXT("Root's child list is restored"), Root->GetAttachChildren().Num(), ChildCountBefore);
				});
		});

		It(TEXT("AddComponent records no undo transaction when its arguments are rejected"), [this]()
		{
			AActor* Actor = SpawnTestActor();
			if (!TestNotNull(TEXT("Actor spawned"), Actor))
			{
				return;
			}
			FString Error;
			ExpectNoUndoEntry(TEXT("AddComponent with a non-component class"),
				[this, Actor, &Error]()
				{
					Error = CaptureError([Actor]()
					{
						UActorToolset::AddComponent(Actor, AActor::StaticClass(), TEXT("NotAComponent"));
					});
				});
			TestTrue(TEXT("Raises"), Error.Contains(TEXT("is not an ActorComponent")));
		});

		It(TEXT("AddComponent rejects a component class with Within markup without recording a transaction"), [this]()
		{
			AActor* Actor = SpawnTestActor();
			if (!TestNotNull(TEXT("Actor spawned"), Actor))
			{
				return;
			}
			FString Error;
			ExpectNoUndoEntry(TEXT("AddComponent with a Within class"),
				[this, Actor, &Error]()
				{
					Error = CaptureError([Actor]()
					{
						UActorToolset::AddComponent(
							Actor, UActorToolsetTestWithinComponent::StaticClass(), TEXT("WithinComponent"));
					});
				});
			TestTrue(TEXT("Raises"), Error.Contains(TEXT("Within")));
		});

		It(TEXT("SetParentComponent attaches a component that was only set up with SetupAttachment"), [this]()
		{
			AActor* Actor = SpawnTestActor();
			if (!TestNotNull(TEXT("Actor spawned"), Actor))
			{
				return;
			}
			USceneComponent* Parent = Actor->GetRootComponent();
			USceneComponent* Child = NewObject<USceneComponent>(Actor, TEXT("SetUpChild"));
			// SetupAttachment sets the parent without adding the child to the parent's children.
			Child->SetupAttachment(Parent);
			TestFalse(TEXT("Not yet listed as a child"), Parent->GetAttachChildren().Contains(Child));
			UActorToolset::SetParentComponent(Child, Parent);
			TestTrue(TEXT("Now listed as a child"), Parent->GetAttachChildren().Contains(Child));
		});

		It(TEXT("blueprint: SetParentComponent to the current parent records no undo transaction"), [this]()
		{
			UBlueprint* Blueprint = CreateTestBlueprint(TEXT("UndoSameParent"), AActor::StaticClass());
			UE::EditorToolset::AddComponent(Blueprint, USceneComponent::StaticClass(), TEXT("SameParentA"));
			UE::EditorToolset::AddComponent(Blueprint, USceneComponent::StaticClass(), TEXT("SameParentB"));
			USceneComponent* ParentComponent = FindBlueprintComponent(Blueprint, TEXT("SameParentA"));
			USceneComponent* Child = FindBlueprintComponent(Blueprint, TEXT("SameParentB"));
			if (!TestNotNull(TEXT("Parent added"), ParentComponent) || !TestNotNull(TEXT("Child added"), Child))
			{
				return;
			}
			UActorToolset::SetParentComponent(Child, ParentComponent);
			// Blueprint edits recompile and can replace the CDO's components, so look them up again.
			ParentComponent = FindBlueprintComponent(Blueprint, TEXT("SameParentA"));
			Child = FindBlueprintComponent(Blueprint, TEXT("SameParentB"));
			if (!TestNotNull(TEXT("Parent after reparent"), ParentComponent)
				|| !TestNotNull(TEXT("Child after reparent"), Child))
			{
				return;
			}
			ExpectNoUndoEntry(TEXT("SetParentComponent"),
				[Child, ParentComponent]()
				{
					UActorToolset::SetParentComponent(Child, ParentComponent);
				});
		});

		It(TEXT("SetLabel applies a change that is only in letter case"), [this]()
		{
			AActor* Actor = SpawnTestActor();
			if (!TestNotNull(TEXT("Actor spawned"), Actor))
			{
				return;
			}
			// Set directly, so the setup doesn't leave a transaction on the user's undo stack.
			Actor->SetActorLabel(TEXT("CaseLabel"));
			// FString's == ignores case, so the labels are compared case-sensitively.
			ExpectUndoable(TEXT("SetLabel"), TEXT("Set Actor Label"),
				[Actor]()
				{
					UActorToolset::SetLabel(Actor, TEXT("caselabel"));
				},
				[this, Actor]()
				{
					TestTrue(TEXT("Label restored"),
						UActorToolset::GetLabel(Actor).Equals(TEXT("CaseLabel"), ESearchCase::CaseSensitive));
				},
				[this, Actor]()
				{
					TestTrue(TEXT("Label changed case"),
						UActorToolset::GetLabel(Actor).Equals(TEXT("caselabel"), ESearchCase::CaseSensitive));
				});
		});

		It(TEXT("SetLabel raises for an invalid label and records no undo transaction"), [this]()
		{
			AActor* Actor = SpawnTestActor();
			if (!TestNotNull(TEXT("Actor spawned"), Actor))
			{
				return;
			}
			const FString Original = UActorToolset::GetLabel(Actor);
			FString Error;
			ExpectNoUndoEntry(TEXT("SetLabel with an empty label"),
				[this, Actor, &Error]()
				{
					Error = CaptureError([Actor]()
					{
						UActorToolset::SetLabel(Actor, TEXT("   "));
					});
				});
			TestTrue(TEXT("Raises"), Error.Contains(TEXT("Invalid actor label")));
			TestEqual(TEXT("Label unchanged"), UActorToolset::GetLabel(Actor), Original);
		});

		It(TEXT("SetLabel trims surrounding whitespace"), [this]()
		{
			AActor* Actor = SpawnTestActor();
			if (!TestNotNull(TEXT("Actor spawned"), Actor))
			{
				return;
			}
			const FString Original = UActorToolset::GetLabel(Actor);
			ExpectUndoable(TEXT("SetLabel"), TEXT("Set Actor Label"),
				[Actor]()
				{
					UActorToolset::SetLabel(Actor, TEXT("  PaddedLabel  "));
				},
				[this, Actor, Original]()
				{
					TestTrue(TEXT("Label restored"),
						UActorToolset::GetLabel(Actor).Equals(Original, ESearchCase::CaseSensitive));
				},
				[this, Actor]()
				{
					TestTrue(TEXT("Label is trimmed"),
						UActorToolset::GetLabel(Actor).Equals(TEXT("PaddedLabel"), ESearchCase::CaseSensitive));
				});
		});

		It(TEXT("SetLabel to the current label records no undo transaction"), [this]()
		{
			AActor* Actor = SpawnTestActor();
			if (!TestNotNull(TEXT("Actor spawned"), Actor))
			{
				return;
			}
			const FString Label = Actor->GetActorLabel();
			ExpectNoUndoEntry(TEXT("SetLabel"),
				[Actor, &Label]()
				{
					UActorToolset::SetLabel(Actor, Label);
				});
		});

		It(TEXT("SetParentComponent to the current parent records no undo transaction"), [this]()
		{
			AActor* Actor = SpawnTestActor();
			AActor* ParentActor = SpawnTestActor();
			if (!TestNotNull(TEXT("Actor spawned"), Actor) || !TestNotNull(TEXT("Parent spawned"), ParentActor))
			{
				return;
			}
			USceneComponent* Root = Actor->GetRootComponent();
			USceneComponent* ParentRoot = ParentActor->GetRootComponent();
			Root->AttachToComponent(ParentRoot, FAttachmentTransformRules::KeepWorldTransform);
			ExpectNoUndoEntry(TEXT("SetParentComponent"),
				[Root, ParentRoot]()
				{
					UActorToolset::SetParentComponent(Root, ParentRoot);
				});
		});

		It(TEXT("SetParentComponent records no undo transaction when the attachment would loop"), [this]()
		{
			AActor* Actor = SpawnTestActor();
			AActor* ParentActor = SpawnTestActor();
			if (!TestNotNull(TEXT("Actor spawned"), Actor) || !TestNotNull(TEXT("Parent spawned"), ParentActor))
			{
				return;
			}
			USceneComponent* Root = Actor->GetRootComponent();
			USceneComponent* ParentRoot = ParentActor->GetRootComponent();
			Root->AttachToComponent(ParentRoot, FAttachmentTransformRules::KeepWorldTransform);
			FString Error;
			ExpectNoUndoEntry(TEXT("SetParentComponent"),
				[this, Root, ParentRoot, &Error]()
				{
					// ParentRoot is Root's parent, so attaching it under Root would form a loop.
					Error = CaptureError([Root, ParentRoot]()
					{
						UActorToolset::SetParentComponent(ParentRoot, Root);
					});
				});
			TestTrue(TEXT("Looping attachment is rejected"), Error.Contains(TEXT("attachment loop")));
			TestEqual(TEXT("Hierarchy unchanged"), Root->GetAttachParent(), ParentRoot);
		});

		It(TEXT("RemoveComponent is undoable"), [this]()
		{
			AActor* Actor = SpawnTestActor();
			if (!TestNotNull(TEXT("Actor spawned"), Actor))
			{
				return;
			}
			// Made with the helper the tool wraps, which records no transaction of its own, so the
			// setup doesn't leave one on the user's undo stack.
			UActorComponent* Component = UE::EditorToolset::AddComponent(
				Actor, UPointLightComponent::StaticClass(), TEXT("UndoLight"));
			if (!TestNotNull(TEXT("Component added"), Component))
			{
				return;
			}
			ExpectUndoable(TEXT("RemoveComponent"), TEXT("Remove Component"),
				[Component]()
				{
					UActorToolset::RemoveComponent(Component);
				},
				[this, Actor, Component]()
				{
					TestTrue(TEXT("Component restored"),
						UActorToolset::GetComponents(Actor, nullptr).Contains(Component));
				});
		});

		// Blueprint actors take different paths: edits go through the SubobjectData subsystem or the
		// root component's template, then recompile the Blueprint. Setup uses the helpers the tools
		// wrap, so it leaves no transactions on the user's undo stack.
		It(TEXT("blueprint: SetActorTransform is undoable"), [this]()
		{
			UBlueprint* Blueprint = CreateTestBlueprint(TEXT("UndoSetActorTransform"), AActor::StaticClass());
			AActor* Cdo = GetBlueprintCdo(Blueprint);
			if (!TestNotNull(TEXT("Blueprint CDO"), Cdo))
			{
				return;
			}
			const FVector Original = UActorToolset::GetActorTransform(Cdo).GetTranslation();
			ExpectUndoable(TEXT("SetActorTransform"), TEXT("Set Actor Transform"),
				[Cdo]()
				{
					UActorToolset::SetActorTransform(Cdo, FVector(11, 22, 33), {}, {});
				},
				[this, Blueprint, Original]()
				{
					AActor* Restored = GetBlueprintCdo(Blueprint);
					if (TestNotNull(TEXT("CDO after undo"), Restored))
					{
						TestEqual(TEXT("Default location restored"),
							UActorToolset::GetActorTransform(Restored).GetTranslation(), Original);
					}
				});
		});

		It(TEXT("blueprint: SetLabel on the CDO is undoable"), [this]()
		{
			UBlueprint* Blueprint = CreateTestBlueprint(TEXT("UndoSetLabel"), AActor::StaticClass());
			AActor* Cdo = GetBlueprintCdo(Blueprint);
			if (!TestNotNull(TEXT("Blueprint CDO"), Cdo))
			{
				return;
			}
			const FString Original = UActorToolset::GetLabel(Cdo);
			ExpectUndoable(TEXT("SetLabel"), TEXT("Set Actor Label"),
				[Cdo]()
				{
					UActorToolset::SetLabel(Cdo, TEXT("UndoLabel"));
				},
				[this, Blueprint, Original]()
				{
					AActor* Restored = GetBlueprintCdo(Blueprint);
					if (TestNotNull(TEXT("CDO after undo"), Restored))
					{
						TestEqual(TEXT("Label restored"), UActorToolset::GetLabel(Restored), Original);
					}
				});
		});

		It(TEXT("blueprint: LookAt is undoable"), [this]()
		{
			UBlueprint* Blueprint = CreateTestBlueprint(TEXT("UndoLookAt"), AActor::StaticClass());
			AActor* Cdo = GetBlueprintCdo(Blueprint);
			if (!TestNotNull(TEXT("Blueprint CDO"), Cdo))
			{
				return;
			}
			const FRotator Original = UActorToolset::GetActorTransform(Cdo).Rotator();
			ExpectUndoable(TEXT("LookAt"), TEXT("Look At"),
				[Cdo]()
				{
					UActorToolset::LookAt(Cdo, FVector(0, 100, -100));
				},
				[this, Blueprint, Original]()
				{
					AActor* Restored = GetBlueprintCdo(Blueprint);
					if (TestNotNull(TEXT("CDO after undo"), Restored))
					{
						TestTrue(TEXT("Default rotation restored"),
							UActorToolset::GetActorTransform(Restored).Rotator().Equals(Original, 0.01));
					}
				});
		});

		It(TEXT("blueprint: SetComponentTransform is undoable"), [this]()
		{
			UBlueprint* Blueprint = CreateTestBlueprint(TEXT("UndoSetComponentTransform"), AActor::StaticClass());
			UE::EditorToolset::AddComponent(Blueprint, USceneComponent::StaticClass(), TEXT("UndoComponent"));
			USceneComponent* Component = FindBlueprintComponent(Blueprint, TEXT("UndoComponent"));
			if (!TestNotNull(TEXT("Component added"), Component))
			{
				return;
			}
			ExpectUndoable(TEXT("SetComponentTransform"), TEXT("Set Component Transform"),
				[Component]()
				{
					UActorToolset::SetComponentTransform(Component, FVector(10, 20, 30), {}, {});
				},
				[this, Blueprint]()
				{
					USceneComponent* Restored = FindBlueprintComponent(Blueprint, TEXT("UndoComponent"));
					if (TestNotNull(TEXT("Component after undo"), Restored))
					{
						TestEqual(TEXT("Relative location restored"),
							Restored->GetRelativeLocation(), FVector::ZeroVector);
					}
				});
		});

		It(TEXT("blueprint: SetParentComponent reparenting a non-root component is undoable"), [this]()
		{
			UBlueprint* Blueprint = CreateTestBlueprint(TEXT("UndoSetParentComponent"), AActor::StaticClass());
			UE::EditorToolset::AddComponent(Blueprint, USceneComponent::StaticClass(), TEXT("UndoSiblingA"));
			UE::EditorToolset::AddComponent(Blueprint, USceneComponent::StaticClass(), TEXT("UndoSiblingB"));
			USceneComponent* SiblingA = FindBlueprintComponent(Blueprint, TEXT("UndoSiblingA"));
			USceneComponent* SiblingB = FindBlueprintComponent(Blueprint, TEXT("UndoSiblingB"));
			if (!TestNotNull(TEXT("SiblingA added"), SiblingA) || !TestNotNull(TEXT("SiblingB added"), SiblingB))
			{
				return;
			}
			const USceneComponent* OriginalParent = UActorToolset::GetParentComponent(SiblingB);
			if (!TestNotNull(TEXT("SiblingB's original parent"), OriginalParent))
			{
				return;
			}
			// Undo can replace the CDO's components, so the original parent is compared by name.
			const FString OriginalParentName = OriginalParent->GetName();
			ExpectUndoable(TEXT("SetParentComponent"), TEXT("Set Component Parent"),
				[SiblingA, SiblingB]()
				{
					UActorToolset::SetParentComponent(SiblingB, SiblingA);
				},
				[this, Blueprint, OriginalParentName]()
				{
					USceneComponent* RestoredB = FindBlueprintComponent(Blueprint, TEXT("UndoSiblingB"));
					if (TestNotNull(TEXT("SiblingB after undo"), RestoredB))
					{
						const USceneComponent* RestoredParent = UActorToolset::GetParentComponent(RestoredB);
						if (TestNotNull(TEXT("SiblingB's parent after undo"), RestoredParent))
						{
							TestEqual(TEXT("SiblingB is back under its original parent"),
								RestoredParent->GetName(), OriginalParentName);
						}
					}
				});
		});

		It(TEXT("blueprint: SetParentComponent promoting a new root is undoable"), [this]()
		{
			UBlueprint* Blueprint = CreateTestBlueprint(TEXT("UndoPromoteRoot"), AActor::StaticClass());
			UE::EditorToolset::AddComponent(Blueprint, USceneComponent::StaticClass(), TEXT("UndoNewRoot"));
			AActor* Cdo = GetBlueprintCdo(Blueprint);
			USceneComponent* NewRoot = FindBlueprintComponent(Blueprint, TEXT("UndoNewRoot"));
			if (!TestNotNull(TEXT("CDO"), Cdo) || !TestNotNull(TEXT("New root added"), NewRoot))
			{
				return;
			}
			USceneComponent* OriginalRoot = UActorToolset::GetRootComponent(Cdo);
			if (!TestNotNull(TEXT("Original root"), OriginalRoot))
			{
				return;
			}
			ExpectUndoable(TEXT("SetParentComponent"), TEXT("Set Component Parent"),
				[OriginalRoot, NewRoot]()
				{
					UActorToolset::SetParentComponent(OriginalRoot, NewRoot);
				},
				[this, Blueprint]()
				{
					AActor* Restored = GetBlueprintCdo(Blueprint);
					if (TestNotNull(TEXT("CDO after undo"), Restored))
					{
						TestEqual(TEXT("Both components are back"),
							UActorToolset::GetComponents(Restored, nullptr).Num(), 2);
						const USceneComponent* RestoredRoot = UActorToolset::GetRootComponent(Restored);
						if (TestNotNull(TEXT("Root after undo"), RestoredRoot))
						{
							TestFalse(TEXT("The promoted component is no longer the root"),
								RestoredRoot->GetName().Contains(TEXT("UndoNewRoot")));
						}
					}
				});
		});

		It(TEXT("blueprint: AddComponent is undoable"), [this]()
		{
			UBlueprint* Blueprint = CreateTestBlueprint(TEXT("UndoAddComponent"), AActor::StaticClass());
			if (!TestNotNull(TEXT("Blueprint created"), Blueprint))
			{
				return;
			}
			ExpectUndoable(TEXT("AddComponent"), TEXT("Add Component"),
				[Blueprint]()
				{
					UActorToolset::AddComponent(Blueprint, UPointLightComponent::StaticClass(), TEXT("UndoLight"));
				},
				[this, Blueprint]()
				{
					TestNull(TEXT("Component removed"), FindBlueprintComponent(Blueprint, TEXT("UndoLight")));
				});
		});

		It(TEXT("blueprint: RemoveComponent is undoable"), [this]()
		{
			UBlueprint* Blueprint = CreateTestBlueprint(TEXT("UndoRemoveComponent"), AActor::StaticClass());
			UE::EditorToolset::AddComponent(Blueprint, UPointLightComponent::StaticClass(), TEXT("UndoLight"));
			USceneComponent* Component = FindBlueprintComponent(Blueprint, TEXT("UndoLight"));
			if (!TestNotNull(TEXT("Component added"), Component))
			{
				return;
			}
			ExpectUndoable(TEXT("RemoveComponent"), TEXT("Remove Component"),
				[Component]()
				{
					UActorToolset::RemoveComponent(Component);
				},
				[this, Blueprint]()
				{
					TestNotNull(TEXT("Component restored"), FindBlueprintComponent(Blueprint, TEXT("UndoLight")));
				});
		});

		// A CDO isn't transactional by default, so a tag edit on one has to be recorded some other way.
		It(TEXT("blueprint: AddTag on the CDO is undoable"), [this]()
		{
			UBlueprint* Blueprint = CreateTestBlueprint(TEXT("UndoAddTag"), AActor::StaticClass());
			AActor* Cdo = GetBlueprintCdo(Blueprint);
			if (!TestNotNull(TEXT("Blueprint CDO"), Cdo))
			{
				return;
			}
			ExpectUndoable(TEXT("AddTag"), TEXT("Add Actor Tag"),
				[Cdo]()
				{
					UActorToolset::AddTag(Cdo, TEXT("undoable"));
				},
				[this, Blueprint]()
				{
					AActor* Restored = GetBlueprintCdo(Blueprint);
					if (TestNotNull(TEXT("CDO after undo"), Restored))
					{
						TestFalse(TEXT("Tag removed"), UActorToolset::HasTag(Restored, TEXT("undoable")));
					}
				});
		});

		It(TEXT("blueprint: RemoveTag on the CDO is undoable"), [this]()
		{
			UBlueprint* Blueprint = CreateTestBlueprint(TEXT("UndoRemoveTag"), AActor::StaticClass());
			AActor* Cdo = GetBlueprintCdo(Blueprint);
			if (!TestNotNull(TEXT("Blueprint CDO"), Cdo))
			{
				return;
			}
			// Added directly, so the setup doesn't leave a transaction on the user's undo stack.
			Cdo->Tags.Add(TEXT("undoable"));
			ExpectUndoable(TEXT("RemoveTag"), TEXT("Remove Actor Tag"),
				[Cdo]()
				{
					UActorToolset::RemoveTag(Cdo, TEXT("undoable"));
				},
				[this, Blueprint]()
				{
					AActor* Restored = GetBlueprintCdo(Blueprint);
					if (TestNotNull(TEXT("CDO after undo"), Restored))
					{
						TestTrue(TEXT("Tag restored"), UActorToolset::HasTag(Restored, TEXT("undoable")));
					}
				});
		});

		// AttachToComponent changes the new parent's child list without recording the parent, so these check the
		// parents as well as the component that moved.
		It(TEXT("SetParentComponent leaves no stale child on the new parent after undo"), [this]()
		{
			AActor* Actor = SpawnTestActor();
			AActor* ParentActor = SpawnTestActor();
			if (!TestNotNull(TEXT("Actor spawned"), Actor) || !TestNotNull(TEXT("Parent spawned"), ParentActor))
			{
				return;
			}
			USceneComponent* Root = Actor->GetRootComponent();
			USceneComponent* ParentRoot = ParentActor->GetRootComponent();
			Root->SetFlags(RF_Transactional);
			ParentRoot->SetFlags(RF_Transactional);
			ExpectUndoable(TEXT("SetParentComponent"), TEXT("Set Component Parent"),
				[Root, ParentRoot]()
				{
					UActorToolset::SetParentComponent(Root, ParentRoot);
				},
				[this, ParentActor, ParentRoot]()
				{
					TestEqual(TEXT("New parent lists no children"), ParentRoot->GetAttachChildren().Num(), 0);
					TArray<AActor*> AttachedActors;
					ParentActor->GetAttachedActors(AttachedActors);
					TestEqual(TEXT("New parent reports no attached actors"), AttachedActors.Num(), 0);
				});
		});

		It(TEXT("SetParentComponent moving between parents restores both parents on undo"), [this]()
		{
			AActor* Actor = SpawnTestActor();
			AActor* OldParentActor = SpawnTestActor();
			AActor* NewParentActor = SpawnTestActor();
			if (!TestNotNull(TEXT("Actor spawned"), Actor) || !TestNotNull(TEXT("Old parent spawned"), OldParentActor)
				|| !TestNotNull(TEXT("New parent spawned"), NewParentActor))
			{
				return;
			}
			USceneComponent* Root = Actor->GetRootComponent();
			USceneComponent* OldParentRoot = OldParentActor->GetRootComponent();
			USceneComponent* NewParentRoot = NewParentActor->GetRootComponent();
			Root->SetFlags(RF_Transactional);
			OldParentRoot->SetFlags(RF_Transactional);
			NewParentRoot->SetFlags(RF_Transactional);
			// Attached directly, so the setup doesn't leave a transaction on the user's undo stack.
			Root->AttachToComponent(OldParentRoot, FAttachmentTransformRules::KeepWorldTransform);
			ExpectUndoable(TEXT("SetParentComponent"), TEXT("Set Component Parent"),
				[Root, NewParentRoot]()
				{
					UActorToolset::SetParentComponent(Root, NewParentRoot);
				},
				[this, Root, OldParentRoot, NewParentRoot]()
				{
					TestEqual(TEXT("Back under the old parent"), Root->GetAttachParent(), OldParentRoot);
					TestTrue(TEXT("Old parent lists the child again"), OldParentRoot->GetAttachChildren().Contains(Root));
					TestEqual(TEXT("New parent lists no children"), NewParentRoot->GetAttachChildren().Num(), 0);
				});
		});
	});
}

#endif  // WITH_DEV_AUTOMATION_TESTS
