// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "CoreMinimal.h"
#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS && WITH_EDITOR

#include "DisplayClusterTestUtils.h"

#include "Blueprints/DisplayClusterBlueprint.h"
#include "Blueprints/DisplayClusterBlueprintGeneratedClass.h"
#include "Components/DisplayClusterCameraComponent.h"
#include "Components/DisplayClusterLabelComponent.h"
#include "Components/DisplayClusterLabelConfiguration.h"
#include "Components/DisplayClusterStageActorComponent.h"
#include "Components/DisplayClusterStageGeometryComponent.h"
#include "DisplayClusterChromakeyCardActor.h"
#include "DisplayClusterLightCardActor.h"
#include "DisplayClusterRootActor.h"

#include "Components/LineBatchComponent.h"
#include "Components/MeshComponent.h"
#include "Components/SceneComponent.h"
#include "Components/WidgetComponent.h"
#include "Editor.h"
#include "Engine/Level.h"
#include "Engine/World.h"
#include "Misc/ITransactionObjectAnnotation.h"
#include "Tests/AutomationEditorCommon.h"
#include "UObject/GCObject.h"
#include "UObject/GarbageCollection.h"
#include "UObject/ReferenceChainSearch.h"
#include "UObject/UnrealType.h"
#include "UObject/UObjectGlobals.h"
#include "UObject/UObjectHash.h"

/**
 * Regression tests for UE-387730.
 *
 * Multi-User (Concert) can bring back an nDisplay actor that was deleted locally: a remote editor creates an actor with
 * the same name, or edits the deleted actor. By then GC has cleared the actor's references to its components (the undo
 * buffer keeps the objects alive without protecting the references). Concert clears the garbage flag, reruns the
 * construction script before any property is restored, and never restores transient or non-transactional references.
 *
 * The tests below emulate that sequence (see FConcertClientTransactionBridge::ProcessTransactionEvent) on a light card,
 * a chromakey card and a root actor, and run real editor delete/undo transactions, which lose the root actor's
 * transient, non-transactional LineBatcherComponent in the same way.
 */
namespace UE::DisplayCluster::RevivalTest
{
	/** Direct subobject of Outer with the given name, dead or alive. */
	UObject* FindSubobject(UObject* Outer, const TCHAR* Name)
	{
		return Outer ? StaticFindObjectFast(UObject::StaticClass(), Outer, FName(Name)) : nullptr;
	}

	/** Value of a (possibly protected) object property, read through reflection. */
	UObject* GetObjectProperty(UObject* Object, const TCHAR* PropertyName)
	{
		if (Object)
		{
			if (const FObjectProperty* Property = FindFProperty<FObjectProperty>(Object->GetClass(), FName(PropertyName)))
			{
				return Property->GetObjectPropertyValue_InContainer(Object);
			}
		}

		return nullptr;
	}

	/** Direct default subobjects of Object, dead or alive. */
	TArray<UObject*> GetDirectDefaultSubobjects(UObject* Object)
	{
		TArray<UObject*> Children;
		GetObjectsWithOuter(Object, Children, EGetObjectsFlags::None);
		Children.RemoveAll([](const UObject* Child) { return !Child->HasAnyFlags(RF_DefaultSubObject); });
		return Children;
	}

	/**
	 * Mimics how the editor's undo buffer references the objects of a deleted actor (UTransBuffer::AddReferencedObjects):
	 * they stay alive, but GC still clears the references to garbage objects that the objects hold themselves.
	 */
	class FUndoBufferEmulator final : public FGCObject
	{
	public:
		void Hold(UObject* Root)
		{
			Held.AddUnique(Root);

			TArray<UObject*> Nested;
			GetObjectsWithOuter(Root, Nested, EGetObjectsFlags::IncludeNestedObjects);
			for (UObject* Object : Nested)
			{
				Held.AddUnique(Object);
			}
		}

		void Release()
		{
			Held.Reset();
		}

		virtual void AddReferencedObjects(FReferenceCollector& Collector) override
		{
			Collector.AllowEliminatingReferences(false);
			Collector.AddReferencedObjects(Held);
			Collector.AllowEliminatingReferences(true);
		}

		virtual FString GetReferencerName() const override
		{
			return TEXT("FDisplayClusterRevivalSpec::FUndoBufferEmulator");
		}

	private:
		TArray<TObjectPtr<UObject>> Held;
	};

	struct FReviveOptions
	{
		/** Concert exports the components of a created actor, so they come back with it. False emulates a remote edit of the deleted actor (T2). */
		bool bReviveComponents = true;

		/** False emulates a peer that does not export the label's widget component. */
		bool bReviveWidget = true;

		/** Multi-User snapshots (e.g. while dragging) call PostEditChange instead of PostEditUndo. */
		bool bSnapshot = false;

		/** Passed to PostEditUndo, as Concert does for actors with construction-script components. */
		TSharedPtr<ITransactionObjectAnnotation> Annotation;
	};

	/**
	 * Restores what Concert's property pass would deserialize from the remote data: non-transient, transactional
	 * references to default subobjects, resolved by path, dead or alive. Transient references stay null.
	 */
	void RestoreTransactedSubobjectReferences(UObject* Object, int32 Depth = 0)
	{
		const UObject* Archetype = Object->GetArchetype();
		if (!Archetype)
		{
			return;
		}

		for (TFieldIterator<FObjectProperty> PropertyIt(Object->GetClass()); PropertyIt; ++PropertyIt)
		{
			FObjectProperty* Property = *PropertyIt;
			if (Property->IsA<FClassProperty>() || Property->HasAnyPropertyFlags(CPF_Transient | CPF_NonTransactional))
			{
				continue;
			}

			const UObject* ArchetypeValue = Property->GetObjectPropertyValue_InContainer(Archetype);
			if (!ArchetypeValue || ArchetypeValue->GetOuter() != Archetype || !ArchetypeValue->HasAnyFlags(RF_DefaultSubObject))
			{
				continue;
			}

			if (Property->GetObjectPropertyValue_InContainer(Object) == nullptr)
			{
				if (UObject* Subobject = FindSubobject(Object, *ArchetypeValue->GetName()))
				{
					Property->SetObjectPropertyValue_InContainer(Object, Subobject);
				}
			}
		}

		if (Depth < 1)
		{
			for (UObject* Child : GetDirectDefaultSubobjects(Object))
			{
				if (IsValid(Child))
				{
					RestoreTransactedSubobjectReferences(Child, Depth + 1);
				}
			}
		}
	}

	/** Re-attaches the (unregistered) scene components the way their archetypes are attached; the remote data restores AttachParent. */
	void RestoreAttachments(AActor* Actor)
	{
		TArray<UObject*> Nested;
		GetObjectsWithOuter(Actor, Nested, EGetObjectsFlags::IncludeNestedObjects);

		for (UObject* Object : Nested)
		{
			USceneComponent* SceneComponent = Cast<USceneComponent>(Object);
			if (!IsValid(SceneComponent) || !SceneComponent->HasAnyFlags(RF_DefaultSubObject) || SceneComponent->GetAttachParent())
			{
				continue;
			}

			const USceneComponent* ArchetypeComponent = Cast<USceneComponent>(SceneComponent->GetArchetype());
			const USceneComponent* ArchetypeParent = ArchetypeComponent ? ArchetypeComponent->GetAttachParent() : nullptr;
			if (!ArchetypeParent)
			{
				continue;
			}

			// The parent has the same name on the instance: a direct subobject of the actor, or of this component's outer.
			UObject* Parent = FindSubobject(Actor, *ArchetypeParent->GetName());
			if (!Parent)
			{
				Parent = FindSubobject(SceneComponent->GetOuter(), *ArchetypeParent->GetName());
			}

			USceneComponent* ParentComponent = Cast<USceneComponent>(Parent);
			if (IsValid(ParentComponent) && ParentComponent != SceneComponent)
			{
				SceneComponent->SetupAttachment(ParentComponent);
			}
		}
	}

	/**
	 * Brings a deleted actor back the way Concert does when a remote transaction addresses it
	 * (FConcertClientTransactionBridge::ProcessTransactionEvent).
	 */
	void SimulateConcertRevive(AActor* Actor, const FReviveOptions& Options)
	{
		// Phase 1: the actor is found by path, its garbage flag is cleared and the construction script reruns
		// while every component is still garbage and every component reference is null.
		Actor->ClearGarbage();
		Actor->RerunConstructionScripts();

		// Phase 1 for the exported components: the garbage flag is cleared, nothing else.
		TArray<UObject*> RevivedObjects;
		if (Options.bReviveComponents)
		{
			for (UObject* Subobject : GetDirectDefaultSubobjects(Actor))
			{
				Subobject->ClearGarbage();
				RevivedObjects.Add(Subobject);

				if (Options.bReviveWidget)
				{
					for (UObject* Nested : GetDirectDefaultSubobjects(Subobject))
					{
						Nested->ClearGarbage();
						RevivedObjects.Add(Nested);
					}
				}
			}
		}

		// Phase 2: PreEditUndo, parents first.
		if (!Options.bSnapshot)
		{
			TGuardValue<bool> TransactingGuard(GIsTransacting, true);
			Actor->PreEditUndo();
			for (UObject* Object : RevivedObjects)
			{
				Object->PreEditUndo();
			}
		}

		// Phase 3: the remote data is applied, children first. Only non-transient, transactional properties are ever sent.
		for (int32 Index = RevivedObjects.Num() - 1; Index >= 0; --Index)
		{
			RevivedObjects[Index]->Modify();
		}
		Actor->Modify();
		if (Options.bReviveComponents)
		{
			RestoreTransactedSubobjectReferences(Actor);
			RestoreAttachments(Actor);
		}

		// Phase 4: PostEditUndo (PostEditChange for snapshots), children first.
		{
			TGuardValue<bool> TransactingGuard(GIsTransacting, true);
			for (int32 Index = RevivedObjects.Num() - 1; Index >= 0; --Index)
			{
				UObject* Object = RevivedObjects[Index];
				if (USceneComponent* SceneComponent = Cast<USceneComponent>(Object))
				{
					SceneComponent->UpdateComponentToWorld();
				}

				if (Options.bSnapshot)
				{
					Object->PostEditChange();
				}
				else
				{
					Object->PostEditUndo();
				}
			}

			if (Options.bSnapshot)
			{
				Actor->PostEditChange();
			}
			else if (Options.Annotation.IsValid())
			{
				Actor->PostEditUndo(Options.Annotation);
			}
			else
			{
				Actor->PostEditUndo();
			}
		}

		// After the apply, Concert adds the actor back to its level.
		if (ULevel* Level = Actor->GetLevel())
		{
			Level->TryAddActorToList(Actor, /*bAddUnique*/ true);
		}
	}

	/** Log patterns of the relink helper (see DisplayClusterDefaultSubobjectUtils.cpp) and of the light card's tick. */
	const TCHAR* const UnresolvedReferencePattern = TEXT("RelinkNullDefaultSubobjectReferences: .* unresolved default subobject reference");
	const TCHAR* const StaleReferencePattern = TEXT("RelinkNullDefaultSubobjectReferences: .* stale default subobject reference");
	const TCHAR* const MissingComponentsPattern = TEXT("Light Card Actor is missing components");
}

BEGIN_DEFINE_SPEC(FDisplayClusterRevivalSpec, "DisplayCluster.Revival", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

	UWorld* World = nullptr;
	UDisplayClusterBlueprint* ClusterAsset = nullptr;
	TUniquePtr<UE::DisplayCluster::RevivalTest::FUndoBufferEmulator> UndoBuffer;

	ADisplayClusterLightCardActor* LightCard = nullptr;
	ADisplayClusterRootActor* RootActor = nullptr;

	ADisplayClusterLightCardActor* SpawnLightCard(UClass* Class);
	ADisplayClusterRootActor* SpawnRootActor();

	/** Deletes the actor like the editor does while the (emulated) undo buffer keeps its objects alive, then runs GC. Returns false if the test cannot run. */
	bool DeleteAndCollect(AActor* Actor, const TCHAR* SampleSubobjectName);

	void CheckLightCardReferences(ADisplayClusterLightCardActor* Actor, bool bExpectRegistered, bool bExpectWidget);
	void CheckRootActorReferences(ADisplayClusterRootActor* Actor, bool bExpectRegistered);

	/** Runs the light card code paths that dereference its components. */
	void ExerciseLightCard(ADisplayClusterLightCardActor* Actor);

	/** Cleans up ClusterAsset and reports a generated class that survived, which would break the next test's asset creation. */
	void CleanUpClusterAsset();

END_DEFINE_SPEC(FDisplayClusterRevivalSpec)

void FDisplayClusterRevivalSpec::Define()
{
	using namespace UE::DisplayCluster::RevivalTest;

	BeforeEach([this]()
	{
		UndoBuffer = MakeUnique<FUndoBufferEmulator>();
	});

	AfterEach([this]()
	{
		UndoBuffer.Reset();
	});

	Describe("Light card brought back by Multi-User after a local delete", [this]()
	{
		BeforeEach([this]()
		{
			World = DisplayClusterTestUtils::CreateWorld();
			LightCard = SpawnLightCard(ADisplayClusterLightCardActor::StaticClass());
		});

		AfterEach([this]()
		{
			// Release the emulated undo buffer first, otherwise the dead objects survive the world teardown GC.
			UndoBuffer->Release();
			LightCard = nullptr;
			DisplayClusterTestUtils::CleanUpWorld(World);
			World = nullptr;
		});

		It("should survive the construction rerun and re-link every component reference, including the transient ones (T1)", [this]()
		{
			if (!DeleteAndCollect(LightCard, TEXT("LightCard")))
			{
				return;
			}

			SimulateConcertRevive(LightCard, FReviveOptions());

			CheckLightCardReferences(LightCard, /*bExpectRegistered*/ true, /*bExpectWidget*/ true);
			ExerciseLightCard(LightCard);

			// The re-linked references must survive the next GC.
			CollectGarbage(GARBAGE_COLLECTION_KEEPFLAGS);
			CheckLightCardReferences(LightCard, /*bExpectRegistered*/ true, /*bExpectWidget*/ true);
		});

		It("should re-link the component references from a Multi-User snapshot, which only calls PostEditChange", [this]()
		{
			if (!DeleteAndCollect(LightCard, TEXT("LightCard")))
			{
				return;
			}

			FReviveOptions Options;
			Options.bSnapshot = true;
			SimulateConcertRevive(LightCard, Options);

			// A snapshot does not rebuild the owned components, so registration is not expected until a finalized transaction arrives.
			CheckLightCardReferences(LightCard, /*bExpectRegistered*/ false, /*bExpectWidget*/ true);
			ExerciseLightCard(LightCard);
		});

		It("should tolerate a label widget component that was not brought back and is collected later", [this]()
		{
			if (!DeleteAndCollect(LightCard, TEXT("LightCard")))
			{
				return;
			}

			// The label still references the garbage widget when the actor is restored (stale), and the reference
			// cannot be re-linked once GC cleared it (unresolved). Both are reported once.
			AddExpectedMessage(StaleReferencePattern, ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, 1);
			AddExpectedMessage(UnresolvedReferencePattern, ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, 1);

			FReviveOptions Options;
			Options.bReviveWidget = false;
			SimulateConcertRevive(LightCard, Options);

			CollectGarbage(GARBAGE_COLLECTION_KEEPFLAGS);

			CheckLightCardReferences(LightCard, /*bExpectRegistered*/ true, /*bExpectWidget*/ false);
			ExerciseLightCard(LightCard);
			CheckLightCardReferences(LightCard, /*bExpectRegistered*/ true, /*bExpectWidget*/ false);
		});

		It("should stay a harmless zombie when only the actor is brought back (T2)", [this]()
		{
			if (!DeleteAndCollect(LightCard, TEXT("LightCard")))
			{
				return;
			}

			AddExpectedMessage(UnresolvedReferencePattern, ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, 1);
			AddExpectedError(MissingComponentsPattern, EAutomationExpectedErrorFlags::Contains, 1);

			FReviveOptions Options;
			Options.bReviveComponents = false;
			SimulateConcertRevive(LightCard, Options);

			TestTrue(TEXT("Zombie actor is valid"), IsValid(LightCard));
			TestNull(TEXT("Root component is still null"), LightCard->GetRootComponent());
			TestNull(TEXT("Label component is still null"), LightCard->GetLabelComponent());
			TestNull(TEXT("Stage actor component is still null"), LightCard->GetStageActorComponent());
			TestNull(TEXT("Static mesh accessor returns null"), LightCard->GetStaticMesh());

			TArray<UMeshComponent*> MeshComponents;
			LightCard->GetLightCardMeshComponents(MeshComponents);
			TestEqual(TEXT("No mesh components are listed"), MeshComponents.Num(), 0);
			TestFalse(TEXT("Bounds are invalid"), LightCard->GetBoxBounds().IsValid != 0);

			// Every public path must return without crashing; the tick error is logged exactly once.
			ExerciseLightCard(LightCard);
		});
	});

	Describe("Chromakey card brought back by Multi-User after a local delete", [this]()
	{
		BeforeEach([this]()
		{
			World = DisplayClusterTestUtils::CreateWorld();
			LightCard = SpawnLightCard(ADisplayClusterChromakeyCardActor::StaticClass());
		});

		AfterEach([this]()
		{
			UndoBuffer->Release();
			LightCard = nullptr;
			DisplayClusterTestUtils::CleanUpWorld(World);
			World = nullptr;
		});

		It("should re-link its own stage actor component and the inherited references (T1)", [this]()
		{
			if (!DeleteAndCollect(LightCard, TEXT("LightCard")))
			{
				return;
			}

			SimulateConcertRevive(LightCard, FReviveOptions());

			CheckLightCardReferences(LightCard, /*bExpectRegistered*/ true, /*bExpectWidget*/ true);
			TestTrue(TEXT("Chromakey stage actor component re-linked"),
				IsValid(LightCard->GetStageActorComponent()) && LightCard->GetStageActorComponent() == LightCard->GetDefaultSubobjectByName(TEXT("ChromakeyStageActorComponent")));
			ExerciseLightCard(LightCard);
		});
	});

	Describe("Root actor brought back by Multi-User after a local delete", [this]()
	{
		BeforeEach([this]()
		{
			ClusterAsset = DisplayClusterTestUtils::CreateDisplayClusterAsset();
			World = DisplayClusterTestUtils::CreateWorld();
			RootActor = SpawnRootActor();
		});

		AfterEach([this]()
		{
			UndoBuffer->Release();

			// Destroy the revived actor the way the editor does, so its viewport manager and delegates are released
			// before the world goes away.
			if (IsValid(RootActor) && World)
			{
				World->EditorDestroyActor(RootActor, /*bShouldModifyLevel*/ false);
			}
			RootActor = nullptr;

			DisplayClusterTestUtils::CleanUpWorld(World);
			World = nullptr;
			CleanUpClusterAsset();
		});

		It("should survive the construction rerun with missing components and re-link them, including the line batcher", [this]()
		{
			if (!RootActor)
			{
				return;
			}

			// Root actors are Blueprint classes with construction-script components, so Concert restores a transaction annotation.
			FReviveOptions Options;
			Options.Annotation = RootActor->FindOrCreateTransactionAnnotation();

			if (!DeleteAndCollect(RootActor, TEXT("DisplayClusterStageGeometry")))
			{
				return;
			}

			SimulateConcertRevive(RootActor, Options);
			CheckRootActorReferences(RootActor, /*bExpectRegistered*/ true);
		});

		It("should keep its public API null-safe while it is a zombie (T2)", [this]()
		{
			if (!RootActor)
			{
				return;
			}

			AddExpectedMessage(UnresolvedReferencePattern, ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, 1);

			if (!DeleteAndCollect(RootActor, TEXT("DisplayClusterStageGeometry")))
			{
				return;
			}

			FReviveOptions Options;
			Options.bReviveComponents = false;
			SimulateConcertRevive(RootActor, Options);

			TestTrue(TEXT("Zombie root actor is valid"), IsValid(RootActor));
			TestNull(TEXT("Stage geometry component is still null"), RootActor->GetStageGeometryComponent());
			TestNull(TEXT("Line batcher is still null"), RootActor->GetLineBatchComponent());

			FVector Position;
			FVector Normal;
			TestFalse(TEXT("GetFlushPositionAndNormal fails gracefully"), RootActor->GetFlushPositionAndNormal(FVector::ZeroVector, Position, Normal));

			float Distance = 0.f;
			TestFalse(TEXT("GetDistanceToStageGeometry fails gracefully"), RootActor->GetDistanceToStageGeometry(FVector::ZeroVector, FVector::ForwardVector, Distance));

			if (ADisplayClusterLightCardActor* Card = SpawnLightCard(ADisplayClusterLightCardActor::StaticClass()))
			{
				TestFalse(TEXT("MakeStageActorFlushToWall fails gracefully"), RootActor->MakeStageActorFlushToWall(TScriptInterface<IDisplayClusterStageActor>(Card)));
			}

			// Every public path must return without crashing.
			RootActor->PostEditChange();
		});
	});

	Describe("Local delete and undo in the editor", [this]()
	{
		BeforeEach([this]()
		{
			ClusterAsset = DisplayClusterTestUtils::CreateDisplayClusterAsset();

			// A real undo buffer needs an editor world. This replaces the level that is open in the editor.
			World = FAutomationEditorCommonUtils::CreateNewMap();
			TestNotNull(TEXT("Editor world"), World);
		});

		AfterEach([this]()
		{
			// Drop the undo records first: they hold the deleted objects with non-eliminating references.
			if (GEditor)
			{
				GEditor->ResetTransaction(FText::FromString(TEXT("DisplayCluster.Revival")));
			}

			// The editor owns the world, so the test actors are not torn down with it. Destroy them outside any
			// transaction; otherwise the root actor keeps the Blueprint class alive and the next test cannot
			// create the same asset again.
			if (World)
			{
				if (IsValid(RootActor))
				{
					World->EditorDestroyActor(RootActor, /*bShouldModifyLevel*/ false);
				}

				if (IsValid(LightCard))
				{
					World->EditorDestroyActor(LightCard, /*bShouldModifyLevel*/ false);
				}
			}

			World = nullptr;
			RootActor = nullptr;
			LightCard = nullptr;
			CleanUpClusterAsset();
		});

		It("should restore the root actor's line batcher after undoing a delete", [this]()
		{
			RootActor = SpawnRootActor();
			if (!RootActor || !World || !GEditor)
			{
				return;
			}

			const TWeakObjectPtr<ADisplayClusterRootActor> WeakRootActor(RootActor);

			for (int32 Pass = 0; Pass < 4; ++Pass)
			{
				if (Pass == 0)
				{
					GEditor->BeginTransaction(FText::FromString(TEXT("Delete root actor")));
					World->EditorDestroyActor(RootActor, /*bShouldModifyLevel*/ true);
					GEditor->EndTransaction();
				}
				else
				{
					TestTrue(TEXT("Redo"), GEditor->RedoTransaction());
				}

				CollectGarbage(GARBAGE_COLLECTION_KEEPFLAGS);

				TestFalse(TEXT("Deleted root actor is garbage"), IsValid(RootActor));
				TestTrue(TEXT("Root actor is held by the undo buffer"), GEditor->IsObjectInTransactionBuffer(RootActor));
				TestNull(TEXT("GC cleared the line batcher reference"), RootActor->GetLineBatchComponent());

				TestTrue(TEXT("Undo"), GEditor->UndoTransaction());

				TestTrue(TEXT("The same root actor is back"), IsValid(RootActor) && WeakRootActor.Get() == RootActor);
				CheckRootActorReferences(RootActor, /*bExpectRegistered*/ true);
			}
		});

		It("should keep every light card component reference after undoing a delete", [this]()
		{
			LightCard = SpawnLightCard(ADisplayClusterLightCardActor::StaticClass());
			if (!LightCard || !World || !GEditor)
			{
				return;
			}

			const TWeakObjectPtr<ADisplayClusterLightCardActor> WeakLightCard(LightCard);
			const UObject* OriginalLabel = LightCard->GetLabelComponent();
			const UObject* OriginalLightCardComponent = GetObjectProperty(LightCard, TEXT("LightCardComponent"));

			for (int32 Pass = 0; Pass < 4; ++Pass)
			{
				if (Pass == 0)
				{
					GEditor->BeginTransaction(FText::FromString(TEXT("Delete light card")));
					World->EditorDestroyActor(LightCard, /*bShouldModifyLevel*/ true);
					GEditor->EndTransaction();
				}
				else
				{
					TestTrue(TEXT("Redo"), GEditor->RedoTransaction());
				}

				CollectGarbage(GARBAGE_COLLECTION_KEEPFLAGS);

				TestFalse(TEXT("Deleted light card is garbage"), IsValid(LightCard));
				TestNull(TEXT("GC cleared the label component reference"), LightCard->GetLabelComponent());

				TestTrue(TEXT("Undo"), GEditor->UndoTransaction());

				TestTrue(TEXT("The same light card is back"), IsValid(LightCard) && WeakLightCard.Get() == LightCard);
				CheckLightCardReferences(LightCard, /*bExpectRegistered*/ true, /*bExpectWidget*/ true);
				TestTrue(TEXT("Label component is the original object"), LightCard->GetLabelComponent() == OriginalLabel);
				TestTrue(TEXT("Light card component is the original object"), GetObjectProperty(LightCard, TEXT("LightCardComponent")) == OriginalLightCardComponent);
				ExerciseLightCard(LightCard);
			}
		});
	});
}

ADisplayClusterLightCardActor* FDisplayClusterRevivalSpec::SpawnLightCard(UClass* Class)
{
	if (!TestNotNull(TEXT("World"), World))
	{
		return nullptr;
	}

	ADisplayClusterLightCardActor* Actor = World->SpawnActor<ADisplayClusterLightCardActor>(Class, FActorSpawnParameters());
	TestNotNull(TEXT("Light card spawned"), Actor);
	return Actor;
}

ADisplayClusterRootActor* FDisplayClusterRevivalSpec::SpawnRootActor()
{
	if (!TestNotNull(TEXT("Cluster asset"), ClusterAsset) || !TestNotNull(TEXT("World"), World))
	{
		return nullptr;
	}

	ADisplayClusterRootActor* Actor = World->SpawnActor<ADisplayClusterRootActor>(ClusterAsset->GetGeneratedClass(), FActorSpawnParameters());
	TestNotNull(TEXT("Root actor spawned"), Actor);
	return Actor;
}

bool FDisplayClusterRevivalSpec::DeleteAndCollect(AActor* Actor, const TCHAR* SampleSubobjectName)
{
	using namespace UE::DisplayCluster::RevivalTest;

	if (!Actor || !World)
	{
		return false;
	}

	if (!UObjectBaseUtility::IsGarbageEliminationEnabled())
	{
		AddInfo(TEXT("Garbage elimination is disabled (gc.GarbageEliminationEnabled), so GC does not clear references to deleted components. Nothing to test."));
		return false;
	}

	UndoBuffer->Hold(Actor);
	const bool bDeleted = TestTrue(TEXT("Actor deleted"), World->EditorDestroyActor(Actor, /*bShouldModifyLevel*/ true));
	CollectGarbage(GARBAGE_COLLECTION_KEEPFLAGS);

	// This is the state Concert finds: the actor and its components are garbage but alive, because the undo buffer
	// holds them, and GC cleared the actor's references to its components.
	const bool bActorIsGarbage = TestFalse(TEXT("Deleted actor is garbage"), IsValid(Actor));
	const bool bRootCleared = TestNull(TEXT("GC cleared the root component reference"), Actor->GetRootComponent());
	UObject* SampleSubobject = FindSubobject(Actor, SampleSubobjectName);
	const bool bSubobjectExists = TestNotNull(TEXT("Component still exists under the actor"), SampleSubobject);
	const bool bSubobjectIsGarbage = SampleSubobject ? TestFalse(TEXT("Component is garbage"), IsValid(SampleSubobject)) : false;

	return bDeleted && bActorIsGarbage && bRootCleared && bSubobjectExists && bSubobjectIsGarbage;
}

void FDisplayClusterRevivalSpec::CheckLightCardReferences(ADisplayClusterLightCardActor* Actor, bool bExpectRegistered, bool bExpectWidget)
{
	using namespace UE::DisplayCluster::RevivalTest;

	if (!TestTrue(TEXT("Light card is valid"), IsValid(Actor)))
	{
		return;
	}

	// Property -> default subobject name, see the ADisplayClusterLightCardActor constructor.
	struct FReference
	{
		const TCHAR* PropertyName;
		const TCHAR* SubobjectName;
	};

	const TCHAR* const StageActorComponentName = Actor->IsA<ADisplayClusterChromakeyCardActor>() ? TEXT("ChromakeyStageActorComponent") : TEXT("LightCardStageActorComponent");
	const FReference References[] =
	{
		{ TEXT("RootComponent"), TEXT("DefaultSceneRoot") },
		{ TEXT("DefaultSceneRootComponent"), TEXT("DefaultSceneRoot") },
		{ TEXT("MainSpringArmComponent"), TEXT("MainSpringArm") },
		{ TEXT("LightCardTransformerComponent"), TEXT("LightCardTransformer") },
		{ TEXT("LightCardComponent"), TEXT("LightCard") },
		{ TEXT("StageActorComponent"), StageActorComponentName },
		{ TEXT("LabelComponent"), TEXT("Label") },
#if WITH_EDITORONLY_DATA
		{ TEXT("UVIndicatorComponent"), TEXT("UVIndicator") },
#endif
	};

	for (const FReference& Reference : References)
	{
		UObject* Value = GetObjectProperty(Actor, Reference.PropertyName);
		TestTrue(FString::Printf(TEXT("%s references the valid default subobject '%s'"), Reference.PropertyName, Reference.SubobjectName),
			IsValid(Value) && Value == Actor->GetDefaultSubobjectByName(FName(Reference.SubobjectName)));

		if (bExpectRegistered)
		{
			if (const UActorComponent* Component = Cast<UActorComponent>(Value))
			{
				TestTrue(FString::Printf(TEXT("'%s' is registered"), Reference.SubobjectName), Component->IsRegistered());
			}
		}
	}

	TestTrue(TEXT("GetLabelComponent returns the default subobject"), Actor->GetLabelComponent() == Actor->GetDefaultSubobjectByName(TEXT("Label")));
	TestTrue(TEXT("GetStageActorComponent is valid"), IsValid(Actor->GetStageActorComponent()));
	TestNotNull(TEXT("Static mesh accessor"), Actor->GetStaticMesh());

	TArray<UMeshComponent*> MeshComponents;
	Actor->GetLightCardMeshComponents(MeshComponents);
	TestTrue(TEXT("Light card mesh component is listed"), MeshComponents.Num() >= 1);

	if (UDisplayClusterLabelComponent* Label = Actor->GetLabelComponent())
	{
		UWidgetComponent* Widget = Label->GetWidgetComponent();
		if (bExpectWidget)
		{
			TestTrue(TEXT("Label widget component is valid"), IsValid(Widget));
			if (bExpectRegistered && Widget)
			{
				TestTrue(TEXT("Label widget component is registered"), Widget->IsRegistered());
			}
		}
		else
		{
			TestNull(TEXT("Missing label widget component is reported as null"), Widget);
		}
	}
}

void FDisplayClusterRevivalSpec::CheckRootActorReferences(ADisplayClusterRootActor* Actor, bool bExpectRegistered)
{
	if (!TestTrue(TEXT("Root actor is valid"), IsValid(Actor)))
	{
		return;
	}

	struct FReference
	{
		const TCHAR* What;
		UActorComponent* Component;
		const TCHAR* SubobjectName;
	};

	const FReference References[] =
	{
		{ TEXT("Root component"), Actor->GetRootComponent(), TEXT("RootComponent") },
		{ TEXT("Stage geometry component"), Actor->GetStageGeometryComponent(), TEXT("DisplayClusterStageGeometry") },
		{ TEXT("Default view point"), Actor->GetDefaultCamera(), TEXT("DefaultViewPoint") },
		{ TEXT("Line batcher"), Actor->GetLineBatchComponent(), TEXT("LineBatcher") },
	};

	for (const FReference& Reference : References)
	{
		TestTrue(FString::Printf(TEXT("%s references the valid default subobject '%s'"), Reference.What, Reference.SubobjectName),
			IsValid(Reference.Component) && Reference.Component == Actor->GetDefaultSubobjectByName(FName(Reference.SubobjectName)));

		if (bExpectRegistered && Reference.Component)
		{
			TestTrue(FString::Printf(TEXT("%s is registered"), Reference.What), Reference.Component->IsRegistered());
		}
	}
}

void FDisplayClusterRevivalSpec::ExerciseLightCard(ADisplayClusterLightCardActor* Actor)
{
	// Paths that dereference the components, in the order the editor and Multi-User hit them.
	for (int32 Index = 0; Index < 3; ++Index)
	{
		Actor->Tick(0.016f);
	}

	FDisplayClusterLabelConfiguration LabelConfiguration;
	LabelConfiguration.bVisible = true;
	LabelConfiguration.Scale = 1.f;
	LabelConfiguration.LabelFlags = EDisplayClusterLabelFlags::DisplayInEditor;
	Actor->ShowLightCardLabel(LabelConfiguration);

	UDisplayClusterLabelComponent* Label = Actor->GetLabelComponent();
	if (Label && Label->IsRegistered())
	{
		Label->TickComponent(0.016f, LEVELTICK_All, nullptr);
	}

	Actor->GetStageActorTransform();
	Actor->GetBoxBounds();
	Actor->UpdateStageActorTransform();
	Actor->ReregisterAllComponents();
	Actor->RerunConstructionScripts();
	Actor->PostEditChange();
}

void FDisplayClusterRevivalSpec::CleanUpClusterAsset()
{
	if (!ClusterAsset)
	{
		return;
	}

	const FWeakObjectPtr GeneratedClass(ClusterAsset->GetGeneratedClass());

	DisplayClusterTestUtils::CleanUpAssetAndPackage(ClusterAsset);
	ClusterAsset = nullptr;

	// Every root actor test creates the same asset again. A generated class that survives the cleanup breaks that
	// compilation (reinstancing ensure in MoveCDOToNewClass), so report what still references it.
	if (UObject* SurvivingClass = GeneratedClass.GetEvenIfUnreachable())
	{
		AddInfo(FString::Printf(TEXT("Generated class %s survived the cleanup. Reference chain follows in the log."), *SurvivingClass->GetPathName()));
		FReferenceChainSearch ReferenceChainSearch(SurvivingClass, EReferenceChainSearchMode::Shortest | EReferenceChainSearchMode::PrintResults);
	}
}

#endif // WITH_DEV_AUTOMATION_TESTS && WITH_EDITOR
