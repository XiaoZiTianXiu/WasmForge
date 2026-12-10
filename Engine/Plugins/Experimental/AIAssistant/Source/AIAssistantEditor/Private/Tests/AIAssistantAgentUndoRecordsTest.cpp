// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Components/SceneComponent.h"
#include "Containers/Array.h"
#include "Editor.h"
#include "Engine/Level.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "Misc/AutomationTest.h"
#include "Model.h"
#include "Templates/UniquePtr.h"
#include "UObject/Package.h"
#include "UObject/StrongObjectPtr.h"
#include "UObject/UObjectGlobals.h"

#include "AIAssistantAgentUndoRecords.h"
#include "Tests/AIAssistantAgentUndoTestObjects.h"
#include "Tests/AIAssistantTestFlags.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace UE::AIAssistant
{
	// Reference collector that records every object reported to it.
	class FAgentUndoTestReferenceCollector final : public FReferenceCollector
	{
	public:
		virtual bool IsIgnoringArchetypeRef() const override
		{
			return false;
		}

		virtual bool IsIgnoringTransient() const override
		{
			return false;
		}

		virtual void HandleObjectReference(
			UObject*& Object, const UObject* ReferencingObject,
			const FProperty* ReferencingProperty) override
		{
			if (Object)
			{
				CollectedObjects.Add(Object);
			}
		}

		TArray<UObject*> CollectedObjects;
	};

	BEGIN_DEFINE_SPEC(
		FAIAssistantAgentUndoRecordsSpec,
		"AIAssistant.Assistant.AgentUndoRecords",
		AIAssistantTest::Flags)
		TUniquePtr<FAgentUndoRecordStore> Store;
		TStrongObjectPtr<UAIAssistantAgentUndoTestObject> Object;
		TStrongObjectPtr<UAIAssistantAgentUndoTestObject> ReferencedObject;

		// Set the test object to a known pre-capture state.
		void SetInitialState()
		{
			Object->IntValue = 1;
			Object->StringValue = TEXT("original");
			Object->IntArray = {1, 2, 3};
			Object->ObjectRef = ReferencedObject.Get();
		}

		// Mutate every property away from the pre-capture state.
		void MutateState()
		{
			Object->IntValue = 42;
			Object->StringValue = TEXT("mutated");
			Object->IntArray = {9, 8};
			Object->ObjectRef = nullptr;
		}

		// Assert every property matches the pre-capture state.
		void ExpectInitialState()
		{
			(void)TestEqual(TEXT("IntValue"), Object->IntValue, 1);
			(void)TestEqual(TEXT("StringValue"), Object->StringValue, TEXT("original"));
			(void)TestEqual(TEXT("IntArrayNum"), Object->IntArray.Num(), 3);
			if (Object->IntArray.Num() == 3)
			{
				(void)TestEqual(TEXT("IntArray0"), Object->IntArray[0], 1);
				(void)TestEqual(TEXT("IntArray2"), Object->IntArray[2], 3);
			}
			(void)TestEqual(
				TEXT("ObjectRef"),
				Object->ObjectRef.Get(), static_cast<UObject*>(ReferencedObject.Get()));
		}

		// Assert every property matches the post-mutation state.
		void ExpectMutatedState()
		{
			(void)TestEqual(TEXT("IntValue"), Object->IntValue, 42);
			(void)TestEqual(TEXT("StringValue"), Object->StringValue, TEXT("mutated"));
			(void)TestEqual(TEXT("IntArrayNum"), Object->IntArray.Num(), 2);
			(void)TestTrue(TEXT("ObjectRefCleared"), Object->ObjectRef == nullptr);
		}
	END_DEFINE_SPEC(FAIAssistantAgentUndoRecordsSpec)

	void FAIAssistantAgentUndoRecordsSpec::Define()
	{
		BeforeEach([this]
		{
			Store = MakeUnique<FAgentUndoRecordStore>();
			Object.Reset(NewObject<UAIAssistantAgentUndoTestObject>(GetTransientPackage()));
			ReferencedObject.Reset(
				NewObject<UAIAssistantAgentUndoTestObject>(GetTransientPackage()));
			SetInitialState();
		});

		AfterEach([this]
		{
			Store.Reset();
			Object.Reset();
			ReferencedObject.Reset();
		});

		Describe(TEXT("CaptureObject"), [this]
		{
			It(TEXT("captures an object once; later captures do not overwrite the pre-state"),
				[this]
			{
				(void)TestTrue(TEXT("FirstCapture"), Store->CaptureObject(Object.Get()));
				MutateState();
				(void)TestFalse(TEXT("SecondCapture"), Store->CaptureObject(Object.Get()));
				Object->IntValue = 1000;

				TArray<FAgentRecordRestoreReport> Reports = Store->RestoreAll();

				if (TestEqual(TEXT("ReportCount"), Reports.Num(), 1))
				{
					(void)TestEqual(
						TEXT("Outcome"),
						Reports[0].Outcome, EAgentRecordRestoreOutcome::Restored);
				}
				ExpectInitialState();
			});

			It(TEXT("rejects null objects"), [this]
			{
				(void)TestFalse(TEXT("NullCapture"), Store->CaptureObject(nullptr));
				(void)TestTrue(TEXT("StoreEmpty"), Store->IsEmpty());
			});

			It(TEXT("counts each captured object once"), [this]
			{
				(void)Store->CaptureObject(Object.Get());
				(void)Store->CaptureObject(Object.Get());
				(void)Store->CaptureObject(ReferencedObject.Get());
				(void)TestEqual(TEXT("Num"), Store->Num(), 2);
			});
		});

		Describe(TEXT("RestoreAll"), [this]
		{
			It(TEXT("restores all properties to the pre-capture state"), [this]
			{
				(void)Store->CaptureObject(Object.Get());
				MutateState();
				ExpectMutatedState();

				TArray<FAgentRecordRestoreReport> Reports = Store->RestoreAll();

				if (TestEqual(TEXT("ReportCount"), Reports.Num(), 1))
				{
					(void)TestEqual(
						TEXT("Outcome"),
						Reports[0].Outcome, EAgentRecordRestoreOutcome::Restored);
				}
				ExpectInitialState();
			});

			It(TEXT("destroys objects marked as created during the window"), [this]
			{
				Store->MarkCreated(Object.Get(), AllocateAgentCaptureSequence());

				TArray<FAgentRecordRestoreReport> Reports = Store->RestoreAll();

				if (TestEqual(TEXT("ReportCount"), Reports.Num(), 1))
				{
					(void)TestEqual(
						TEXT("Outcome"),
						Reports[0].Outcome, EAgentRecordRestoreOutcome::DestroyedCreated);
				}
				(void)TestFalse(TEXT("ObjectDestroyed"), IsValid(Object.Get()));
			});

			It(TEXT("destroys created objects even when they were also captured"), [this]
			{
				(void)Store->CaptureObject(Object.Get());
				Store->MarkCreated(Object.Get(), AllocateAgentCaptureSequence());
				MutateState();

				TArray<FAgentRecordRestoreReport> Reports = Store->RestoreAll();

				if (TestEqual(TEXT("ReportCount"), Reports.Num(), 1))
				{
					(void)TestEqual(
						TEXT("Outcome"),
						Reports[0].Outcome, EAgentRecordRestoreOutcome::DestroyedCreated);
				}
				(void)TestFalse(TEXT("ObjectDestroyed"), IsValid(Object.Get()));
			});

			It(TEXT("resurrects objects marked garbage during the window"), [this]
			{
				(void)Store->CaptureObject(Object.Get());
				MutateState();
				Object->MarkAsGarbage();

				TArray<FAgentRecordRestoreReport> Reports = Store->RestoreAll();

				if (TestEqual(TEXT("ReportCount"), Reports.Num(), 1))
				{
					(void)TestEqual(
						TEXT("Outcome"),
						Reports[0].Outcome, EAgentRecordRestoreOutcome::Restored);
				}
				(void)TestTrue(TEXT("ObjectAlive"), IsValid(Object.Get()));
				ExpectInitialState();
			});

			It(TEXT("restores over an edit made after the capture"), [this]
			{
				// A rollback puts the object back the way the agent found it,
				// whoever moved it in between. The store records no author for a
				// change, so it has nothing to weigh even if it wanted to.
				TestTrue(TEXT("Captured"), Store->CaptureObject(Object.Get()));
				MutateState();
				Object->IntValue = 7777;

				TArray<FAgentRecordRestoreReport> Reports = Store->RestoreAll();

				if (TestEqual(TEXT("ReportCount"), Reports.Num(), 1))
				{
					TestEqual(
						TEXT("Outcome"),
						Reports[0].Outcome, EAgentRecordRestoreOutcome::Restored);
				}
				ExpectInitialState();
			});

			It(TEXT("reports excluded classes without restoring them"), [this]
			{
				Store = MakeUnique<FAgentUndoRecordStore>(
					TArray<const UClass*>{UAIAssistantAgentUndoTestObject::StaticClass()});
				(void)TestTrue(TEXT("Captured"), Store->CaptureObject(Object.Get()));
				MutateState();

				TArray<FAgentRecordRestoreReport> Reports = Store->RestoreAll();

				if (TestEqual(TEXT("ReportCount"), Reports.Num(), 1))
				{
					(void)TestEqual(
						TEXT("Outcome"),
						Reports[0].Outcome, EAgentRecordRestoreOutcome::SkippedExcluded);
				}
				ExpectMutatedState();
			});

			It(TEXT("reports a created object of an excluded class instead of destroying it"),
				[this]
			{
				Store = MakeUnique<FAgentUndoRecordStore>(
					TArray<const UClass*>{UAIAssistantAgentUndoTestObject::StaticClass()});
				Store->MarkCreated(Object.Get(), AllocateAgentCaptureSequence());

				TArray<FAgentRecordRestoreReport> Reports = Store->RestoreAll();

				if (TestEqual(TEXT("ReportCount"), Reports.Num(), 1))
				{
					(void)TestEqual(
						TEXT("Outcome"),
						Reports[0].Outcome, EAgentRecordRestoreOutcome::SkippedExcluded);
				}
				(void)TestTrue(TEXT("ObjectAlive"), IsValid(Object.Get()));
			});
		});

		Describe(TEXT("AppendHeldCaptures"), [this]
		{
			It(TEXT("adds every recorded object to the caller's map"), [this]
			{
				TestTrue(TEXT("Captured"), Store->CaptureObject(Object.Get()));
				Store->MarkCreated(ReferencedObject.Get(), AllocateAgentCaptureSequence());

				// Seeded, because the caller accumulates across every store that
				// outranks an entry: one that cleared the map would drop the
				// other stores' objects and stop blocking their restores.
				FAgentHeldCaptures HeldCaptures = {{GetTransientPackage(), 1}};
				Store->AppendHeldCaptures(HeldCaptures);

				TestEqual(TEXT("ObjectCount"), HeldCaptures.Num(), 3);
				TestTrue(TEXT("KeptSeededObject"), HeldCaptures.Contains(GetTransientPackage()));
				TestTrue(TEXT("HasCapturedObject"), HeldCaptures.Contains(Object.Get()));
				TestTrue(TEXT("HasCreatedObject"), HeldCaptures.Contains(ReferencedObject.Get()));
			});

			It(TEXT("reports the latest touch of an object captured again"), [this]
			{
				// A store holds an object as of its last edit, so a restore by
				// another store that captured in between would wipe that edit.
				TestTrue(TEXT("Captured"), Store->CaptureObject(Object.Get()));
				const uint64 InBetween = AllocateAgentCaptureSequence();
				TestFalse(TEXT("NoNewRecord"), Store->CaptureObject(Object.Get()));

				FAgentHeldCaptures HeldCaptures;
				Store->AppendHeldCaptures(HeldCaptures);

				TestTrue(
					TEXT("HeldAfterSecondTouch"),
					HeldCaptures.FindRef(Object.Get()) > InBetween);
			});

			It(TEXT("keeps the newest capture when two stores hold the same object"), [this]
			{
				FAgentUndoRecordStore EarlierStore;
				TestTrue(TEXT("CapturedEarlier"), EarlierStore.CaptureObject(Object.Get()));
				TestTrue(TEXT("CapturedLater"), Store->CaptureObject(Object.Get()));

				FAgentHeldCaptures LaterOnly;
				Store->AppendHeldCaptures(LaterOnly);
				FAgentHeldCaptures LaterThenEarlier;
				Store->AppendHeldCaptures(LaterThenEarlier);
				EarlierStore.AppendHeldCaptures(LaterThenEarlier);
				FAgentHeldCaptures EarlierThenLater;
				EarlierStore.AppendHeldCaptures(EarlierThenLater);
				Store->AppendHeldCaptures(EarlierThenLater);

				const uint64 LaterCapture = LaterOnly.FindRef(Object.Get());
				TestEqual(
					TEXT("LaterThenEarlier"), LaterThenEarlier.FindRef(Object.Get()), LaterCapture);
				TestEqual(
					TEXT("EarlierThenLater"), EarlierThenLater.FindRef(Object.Get()), LaterCapture);
			});

			It(TEXT("omits records for excluded classes"), [this]
			{
				// An excluded record is never restored, so it holds nothing a
				// caller's restore could overwrite. Reporting it would let a
				// recorded level stand in for every object inside it and spare
				// everything an earlier entry created there.
				Store = MakeUnique<FAgentUndoRecordStore>(
					TArray<const UClass*>{UAIAssistantAgentUndoTestObject::StaticClass()});
				TestTrue(TEXT("Captured"), Store->CaptureObject(Object.Get()));

				FAgentHeldCaptures HeldCaptures;
				Store->AppendHeldCaptures(HeldCaptures);

				TestEqual(TEXT("ObjectCount"), HeldCaptures.Num(), 0);
			});
		});

		Describe(TEXT("BlockSupersededRestores"), [this]
		{
			It(TEXT("reports a blocked record instead of restoring it"), [this]
			{
				TestTrue(TEXT("Captured"), Store->CaptureObject(Object.Get()));
				MutateState();

				Store->BlockSupersededRestores({{Object.Get(), AllocateAgentCaptureSequence()}});
				TArray<FAgentRecordRestoreReport> Reports = Store->RestoreAll();

				if (TestEqual(TEXT("ReportCount"), Reports.Num(), 1))
				{
					TestEqual(
						TEXT("Outcome"),
						Reports[0].Outcome, EAgentRecordRestoreOutcome::SkippedSuperseded);
				}
				ExpectMutatedState();
			});

			It(TEXT("spares a blocked object that was created during the window"), [this]
			{
				// Blocking outranks the created-object teardown: the entry still
				// holding this object captured it as it exists, so destroying it
				// here would leave that entry a record it can never apply.
				Store->MarkCreated(Object.Get(), AllocateAgentCaptureSequence());

				Store->BlockSupersededRestores({{Object.Get(), AllocateAgentCaptureSequence()}});
				TArray<FAgentRecordRestoreReport> Reports = Store->RestoreAll();

				if (TestEqual(TEXT("ReportCount"), Reports.Num(), 1))
				{
					TestEqual(
						TEXT("Outcome"),
						Reports[0].Outcome, EAgentRecordRestoreOutcome::SkippedSuperseded);
				}
				TestTrue(TEXT("ObjectAlive"), IsValid(Object.Get()));
			});

			It(TEXT("spares a created object when a later capture holds one of its inners"),
				[this]
			{
				// Destroying the outer takes the inner down with it, leaving the
				// capture that holds the inner a record it could never apply. A
				// created object the hold does not reach is still destroyed.
				Store->MarkCreated(Object.Get(), AllocateAgentCaptureSequence());
				Store->MarkCreated(ReferencedObject.Get(), AllocateAgentCaptureSequence());
				UAIAssistantAgentUndoTestObject* Inner =
					NewObject<UAIAssistantAgentUndoTestObject>(Object.Get());

				Store->BlockSupersededRestores({{Inner, AllocateAgentCaptureSequence()}});
				TArray<FAgentRecordRestoreReport> Reports = Store->RestoreAll();

				TestEqual(TEXT("ReportCount"), Reports.Num(), 2);
				TestTrue(TEXT("OuterAlive"), IsValid(Object.Get()));
				TestFalse(
					TEXT("UnreachedCreatedObjectDestroyed"), IsValid(ReferencedObject.Get()));
			});

			It(TEXT("spares a created object when an earlier capture holds one of its inners"),
				[this]
			{
				// An object captured before it was moved inside the created one is
				// destroyed along with it all the same, so any capture of an inner
				// spares the created object.
				const uint64 EarlierCapture = AllocateAgentCaptureSequence();
				Store->MarkCreated(Object.Get(), AllocateAgentCaptureSequence());
				UAIAssistantAgentUndoTestObject* Inner =
					NewObject<UAIAssistantAgentUndoTestObject>(Object.Get());

				Store->BlockSupersededRestores({{Inner, EarlierCapture}});
				TArray<FAgentRecordRestoreReport> Reports = Store->RestoreAll();

				if (TestEqual(TEXT("ReportCount"), Reports.Num(), 1))
				{
					TestEqual(
						TEXT("Outcome"),
						Reports[0].Outcome, EAgentRecordRestoreOutcome::SkippedSuperseded);
				}
				TestTrue(TEXT("OuterAlive"), IsValid(Object.Get()));
			});

			It(TEXT("destroys a created object a later capture only holds the outer of"), [this]
			{
				// Holding the outer is no reason to spare the inner: the outer
				// survives this teardown, so the record that holds it still
				// applies. Sparing on that basis stranded every object an agent
				// created inside any container a later call had touched.
				UAIAssistantAgentUndoTestObject* Inner =
					NewObject<UAIAssistantAgentUndoTestObject>(Object.Get());
				Store->MarkCreated(Inner, AllocateAgentCaptureSequence());

				Store->BlockSupersededRestores({{Object.Get(), AllocateAgentCaptureSequence()}});
				TArray<FAgentRecordRestoreReport> Reports = Store->RestoreAll();

				if (TestEqual(TEXT("ReportCount"), Reports.Num(), 1))
				{
					TestEqual(
						TEXT("Outcome"),
						Reports[0].Outcome, EAgentRecordRestoreOutcome::DestroyedCreated);
				}
				TestFalse(TEXT("InnerDestroyed"), IsValid(Inner));
				TestTrue(TEXT("OuterAlive"), IsValid(Object.Get()));
			});

			It(TEXT("restores a captured object when a later capture holds one of its inners"),
				[this]
			{
				// Only a created object's restore destroys anything, so an inner
				// is no reason to skip a plain property revert.
				TestTrue(TEXT("Captured"), Store->CaptureObject(Object.Get()));
				MutateState();
				UAIAssistantAgentUndoTestObject* Inner =
					NewObject<UAIAssistantAgentUndoTestObject>(Object.Get());

				Store->BlockSupersededRestores({{Inner, AllocateAgentCaptureSequence()}});
				TArray<FAgentRecordRestoreReport> Reports = Store->RestoreAll();

				if (TestEqual(TEXT("ReportCount"), Reports.Num(), 1))
				{
					TestEqual(
						TEXT("Outcome"),
						Reports[0].Outcome, EAgentRecordRestoreOutcome::Restored);
				}
				ExpectInitialState();
			});

			It(TEXT("ignores objects the store holds no record for"), [this]
			{
				TestTrue(TEXT("Captured"), Store->CaptureObject(Object.Get()));
				MutateState();

				Store->BlockSupersededRestores(
					{{ReferencedObject.Get(), AllocateAgentCaptureSequence()}});
				TArray<FAgentRecordRestoreReport> Reports = Store->RestoreAll();

				if (TestEqual(TEXT("ReportCount"), Reports.Num(), 1))
				{
					TestEqual(
						TEXT("Outcome"),
						Reports[0].Outcome, EAgentRecordRestoreOutcome::Restored);
				}
				ExpectInitialState();
			});

			It(TEXT("restores a record whose object another store captured before it"), [this]
			{
				// The other store's edit is already in this record's pre-state, so
				// restoring it overwrites nothing that store still has to undo.
				const uint64 EarlierCapture = AllocateAgentCaptureSequence();
				TestTrue(TEXT("Captured"), Store->CaptureObject(Object.Get()));
				MutateState();

				Store->BlockSupersededRestores({{Object.Get(), EarlierCapture}});
				TArray<FAgentRecordRestoreReport> Reports = Store->RestoreAll();

				if (TestEqual(TEXT("ReportCount"), Reports.Num(), 1))
				{
					TestEqual(
						TEXT("Outcome"),
						Reports[0].Outcome, EAgentRecordRestoreOutcome::Restored);
				}
				ExpectInitialState();
			});

			It(TEXT("blocks a record by its first capture even after a later touch"), [this]
			{
				// The pre-state is from the first capture, so a holder that
				// captured after it has edits this restore would wipe, however
				// recently this store touched the object again.
				TestTrue(TEXT("Captured"), Store->CaptureObject(Object.Get()));
				MutateState();
				const uint64 HolderCapture = AllocateAgentCaptureSequence();
				TestFalse(TEXT("NoNewRecord"), Store->CaptureObject(Object.Get()));

				Store->BlockSupersededRestores({{Object.Get(), HolderCapture}});
				TArray<FAgentRecordRestoreReport> Reports = Store->RestoreAll();

				if (TestEqual(TEXT("ReportCount"), Reports.Num(), 1))
				{
					TestEqual(
						TEXT("Outcome"),
						Reports[0].Outcome, EAgentRecordRestoreOutcome::SkippedSuperseded);
				}
				ExpectMutatedState();
			});

			It(TEXT("orders a created object by its creation sequence"),
				[this]
			{
				// A call's creations are marked when its tracker flushes, which can
				// be after another call captured the object on top of its creation.
				const uint64 CreatedAt = AllocateAgentCaptureSequence();
				const uint64 CapturedElsewhereAt = AllocateAgentCaptureSequence();
				Store->MarkCreated(Object.Get(), CreatedAt);

				Store->BlockSupersededRestores({{Object.Get(), CapturedElsewhereAt}});
				TArray<FAgentRecordRestoreReport> Reports = Store->RestoreAll();

				if (TestEqual(TEXT("ReportCount"), Reports.Num(), 1))
				{
					TestEqual(
						TEXT("Outcome"),
						Reports[0].Outcome, EAgentRecordRestoreOutcome::SkippedSuperseded);
				}
				TestTrue(TEXT("ObjectAlive"), IsValid(Object.Get()));
			});
		});

		Describe(TEXT("RestoreAllNewestFirst"), [this]
		{
			It(TEXT("restores records across stores newest capture first"), [this]
			{
				// The earlier store's pre-state is the oldest, so it has to be
				// applied last whichever order the stores are passed in.
				FAgentUndoRecordStore EarlierStore;
				TestTrue(TEXT("CapturedEarlier"), EarlierStore.CaptureObject(Object.Get()));
				Object->IntValue = 10;
				TestTrue(TEXT("CapturedLater"), Store->CaptureObject(Object.Get()));
				Object->IntValue = 20;

				TArray<FAgentRecordRestoreReport> Reports =
					FAgentUndoRecordStore::RestoreAllNewestFirst({&EarlierStore, Store.Get()});

				TestEqual(TEXT("ReportCount"), Reports.Num(), 2);
				ExpectInitialState();
			});
		});

		Describe(TEXT("pending-kill rollback"), [this]
		{
			It(TEXT("skips an object that was garbage at capture but is alive at restore"),
				[this]
			{
				// Reinstancing transiently marks replacement objects garbage
				// while they are captured, so a garbage-at-capture snapshot must
				// not be applied to (or destroy) the now-live object.
				Object->MarkAsGarbage();
				(void)Store->CaptureObject(Object.Get());
				Object->ClearGarbage();
				MutateState();

				TArray<FAgentRecordRestoreReport> Reports = Store->RestoreAll();

				if (TestEqual(TEXT("ReportCount"), Reports.Num(), 1))
				{
					(void)TestEqual(
						TEXT("Outcome"),
						Reports[0].Outcome, EAgentRecordRestoreOutcome::SkippedInvalid);
				}
				(void)TestTrue(TEXT("ObjectAlive"), IsValid(Object.Get()));
				ExpectMutatedState();
			});

			It(TEXT("leaves an object that stayed garbage since capture untouched"), [this]
			{
				Object->MarkAsGarbage();
				(void)Store->CaptureObject(Object.Get());
				MutateState();

				TArray<FAgentRecordRestoreReport> Reports = Store->RestoreAll();

				if (TestEqual(TEXT("ReportCount"), Reports.Num(), 1))
				{
					(void)TestEqual(
						TEXT("Outcome"),
						Reports[0].Outcome, EAgentRecordRestoreOutcome::Restored);
				}
				(void)TestFalse(TEXT("StillGarbage"), IsValid(Object.Get()));
				// No property data is deserialized into a non-live object.
				ExpectMutatedState();
			});
		});

		Describe(TEXT("world object rollback"), [this]
		{
			It(TEXT("destroys a created actor through the level, not just the garbage flag"),
				[this]
			{
				UWorld* World = GEditor ? GEditor->GetEditorWorldContext().World() : nullptr;
				if (!TestNotNull(TEXT("EditorWorld"), World) || !World)
				{
					return;
				}
				AActor* Actor = World->SpawnActor<AActor>();
				if (!TestNotNull(TEXT("Actor"), Actor) || !Actor)
				{
					return;
				}
				Store->MarkCreated(Actor, AllocateAgentCaptureSequence());

				TArray<FAgentRecordRestoreReport> Reports = Store->RestoreAll();

				if (TestEqual(TEXT("ReportCount"), Reports.Num(), 1))
				{
					(void)TestEqual(
						TEXT("Outcome"),
						Reports[0].Outcome, EAgentRecordRestoreOutcome::DestroyedCreated);
				}
				// The property that distinguishes this from a bare MarkAsGarbage:
				// the actor is pulled from the level now, not left registered with
				// the scene until an unrelated GC sweeps it.
				(void)TestFalse(
					TEXT("RemovedFromLevel"),
					World->GetCurrentLevel()->Actors.Contains(Actor));
			});

			It(TEXT("unregisters a created component instead of only flagging it garbage"),
				[this]
			{
				UWorld* World = GEditor ? GEditor->GetEditorWorldContext().World() : nullptr;
				if (!TestNotNull(TEXT("EditorWorld"), World) || !World)
				{
					return;
				}
				AActor* Owner = World->SpawnActor<AActor>();
				if (!TestNotNull(TEXT("Owner"), Owner) || !Owner)
				{
					return;
				}
				USceneComponent* Component =
					NewObject<USceneComponent>(Owner, TEXT("CreatedComponent"));
				Owner->AddInstanceComponent(Component);
				Component->RegisterComponent();
				if (!TestTrue(TEXT("Registered"), Component->IsRegistered()))
				{
					return;
				}
				Store->MarkCreated(Component, AllocateAgentCaptureSequence());

				TArray<FAgentRecordRestoreReport> Reports = Store->RestoreAll();

				if (TestEqual(TEXT("ReportCount"), Reports.Num(), 1))
				{
					(void)TestEqual(
						TEXT("Outcome"),
						Reports[0].Outcome, EAgentRecordRestoreOutcome::DestroyedCreated);
				}
				(void)TestFalse(TEXT("Unregistered"), Component->IsRegistered());
				World->EditorDestroyActor(Owner, /*bShouldModifyLevel=*/false);
			});

			It(TEXT("reports a deleted actor as an unsupported revive rather than reviving it"),
				[this]
			{
				UWorld* World = GEditor ? GEditor->GetEditorWorldContext().World() : nullptr;
				if (!TestNotNull(TEXT("EditorWorld"), World) || !World)
				{
					return;
				}
				AActor* Actor = World->SpawnActor<AActor>();
				if (!TestNotNull(TEXT("Actor"), Actor) || !Actor)
				{
					return;
				}
				Actor->SetFlags(RF_Transactional);
				(void)Store->CaptureObject(Actor);
				// Emulate a delete during the window; the store's hard reference
				// keeps the UObject resolvable at restore time.
				Actor->MarkAsGarbage();

				TArray<FAgentRecordRestoreReport> Reports = Store->RestoreAll();

				if (TestEqual(TEXT("ReportCount"), Reports.Num(), 1))
				{
					(void)TestEqual(
						TEXT("Outcome"),
						Reports[0].Outcome,
						EAgentRecordRestoreOutcome::SkippedDeletedWorldObject);
				}
				// Not revived into a live object that is absent from the world.
				(void)TestFalse(TEXT("NotRevived"), IsValid(Actor));

				// The garbage flag alone leaves a stale entry in the level's actor
				// list until an unrelated GC pass; tear the actor down properly so
				// no residue leaks into later tests.
				Actor->ClearGarbage();
				World->EditorDestroyActor(Actor, /*bShouldModifyLevel=*/false);
			});
		});

		Describe(TEXT("IsClassExcluded"), [this]
		{
			It(TEXT("excludes world-structure classes by default"), [this]
			{
				(void)TestTrue(
					TEXT("World"), Store->IsClassExcluded(UWorld::StaticClass()));
				(void)TestTrue(
					TEXT("Level"), Store->IsClassExcluded(ULevel::StaticClass()));
				(void)TestTrue(
					TEXT("Model"), Store->IsClassExcluded(UModel::StaticClass()));
				(void)TestFalse(
					TEXT("PlainObject"),
					Store->IsClassExcluded(UAIAssistantAgentUndoTestObject::StaticClass()));
			});

			It(TEXT("excludes subclasses of excluded classes"), [this]
			{
				Store = MakeUnique<FAgentUndoRecordStore>(
					TArray<const UClass*>{UObject::StaticClass()});
				(void)TestTrue(
					TEXT("Subclass"),
					Store->IsClassExcluded(UAIAssistantAgentUndoTestObject::StaticClass()));
			});
		});

		Describe(TEXT("AddReferencedObjects"), [this]
		{
			It(TEXT("keeps captured objects and their referenced objects reachable"), [this]
			{
				(void)Store->CaptureObject(Object.Get());

				FAgentUndoTestReferenceCollector Collector;
				Store->AddReferencedObjects(Collector);

				(void)TestTrue(
					TEXT("ObjectCollected"),
					Collector.CollectedObjects.Contains(Object.Get()));
				(void)TestTrue(
					TEXT("ReferencedObjectCollected"),
					Collector.CollectedObjects.Contains(ReferencedObject.Get()));
			});

			It(TEXT("keeps extra excluded classes reachable"), [this]
			{
				// An extra excluded class may be Blueprint-generated; without a
				// GC reference it could be collected and leave IsClassExcluded
				// comparing against a dangling pointer.
				Store = MakeUnique<FAgentUndoRecordStore>(
					TArray<const UClass*>{UAIAssistantAgentUndoTestObject::StaticClass()});

				FAgentUndoTestReferenceCollector Collector;
				Store->AddReferencedObjects(Collector);

				(void)TestTrue(
					TEXT("ExcludedClassCollected"),
					Collector.CollectedObjects.Contains(
						UAIAssistantAgentUndoTestObject::StaticClass()));
			});
		});

		Describe(TEXT("RemapReinstancedObjects"), [this]
		{
			It(TEXT("remaps a record so restore targets the replacement instance"), [this]
			{
				(void)Store->CaptureObject(Object.Get());
				MutateState();

				// Stand-in for the reinstanced object; the reinstancer carries the
				// current (mutated) state onto the replacement instance.
				TStrongObjectPtr<UAIAssistantAgentUndoTestObject> Replacement(
					NewObject<UAIAssistantAgentUndoTestObject>(GetTransientPackage()));
				Replacement->IntValue = Object->IntValue;
				Replacement->StringValue = Object->StringValue;
				Replacement->IntArray = Object->IntArray;
				Replacement->ObjectRef = Object->ObjectRef;

				TMap<UObject*, UObject*> OldToNew;
				OldToNew.Add(Object.Get(), Replacement.Get());
				const int32 NumRemapped = Store->RemapReinstancedObjects(OldToNew);

				(void)TestEqual(TEXT("NumRemapped"), NumRemapped, 1);

				TArray<FAgentRecordRestoreReport> Reports = Store->RestoreAll();

				if (TestEqual(TEXT("ReportCount"), Reports.Num(), 1))
				{
					(void)TestEqual(
						TEXT("Outcome"),
						Reports[0].Outcome, EAgentRecordRestoreOutcome::Restored);
				}
				// The pre-capture state was applied to the replacement, not the old object.
				(void)TestEqual(TEXT("ReplacementIntValue"), Replacement->IntValue, 1);
				(void)TestEqual(
					TEXT("ReplacementStringValue"),
					Replacement->StringValue, TEXT("original"));
				(void)TestEqual(TEXT("ReplacementArrayNum"), Replacement->IntArray.Num(), 3);
			});

			It(TEXT("restores by property name across a changed class layout"), [this]
			{
				(void)Store->CaptureObject(Object.Get());
				MutateState();

				// Replacement whose class renamed StringValue, retyped IntArray,
				// dropped ObjectRef, and added bBoolValue relative to the captured
				// layout; only IntValue still matches the pre-state by name and type.
				TStrongObjectPtr<UAIAssistantAgentUndoTestReinstancedObject> Replacement(
					NewObject<UAIAssistantAgentUndoTestReinstancedObject>(
						GetTransientPackage()));
				Replacement->IntValue = 42;
				Replacement->RenamedStringValue = TEXT("live");
				Replacement->IntArray = 99;
				Replacement->bBoolValue = true;

				TMap<UObject*, UObject*> OldToNew;
				OldToNew.Add(Object.Get(), Replacement.Get());
				(void)TestEqual(
					TEXT("NumRemapped"), Store->RemapReinstancedObjects(OldToNew), 1);

				TArray<FAgentRecordRestoreReport> Reports = Store->RestoreAll();

				if (TestEqual(TEXT("ReportCount"), Reports.Num(), 1))
				{
					(void)TestEqual(
						TEXT("Outcome"),
						Reports[0].Outcome, EAgentRecordRestoreOutcome::Restored);
				}
				// The matching property took the pre-capture value; every property
				// the layout change orphaned kept its live value instead of being
				// clobbered by the stale snapshot.
				(void)TestEqual(TEXT("MatchedRestored"), Replacement->IntValue, 1);
				(void)TestEqual(
					TEXT("RenamedKeptLive"),
					Replacement->RenamedStringValue, TEXT("live"));
				(void)TestEqual(TEXT("RetypedKeptLive"), Replacement->IntArray, 99);
				(void)TestTrue(TEXT("AddedKeptLive"), Replacement->bBoolValue);
			});

			It(TEXT("returns zero when no captured object matches the map"), [this]
			{
				(void)Store->CaptureObject(Object.Get());

				TStrongObjectPtr<UAIAssistantAgentUndoTestObject> Unrelated(
					NewObject<UAIAssistantAgentUndoTestObject>(GetTransientPackage()));
				TStrongObjectPtr<UAIAssistantAgentUndoTestObject> UnrelatedReplacement(
					NewObject<UAIAssistantAgentUndoTestObject>(GetTransientPackage()));
				TMap<UObject*, UObject*> OldToNew;
				OldToNew.Add(Unrelated.Get(), UnrelatedReplacement.Get());

				(void)TestEqual(
					TEXT("NumRemapped"), Store->RemapReinstancedObjects(OldToNew), 0);
			});
		});

		Describe(TEXT("GetTouchedPackageNames"), [this]
		{
			It(TEXT("excludes transient-package objects"), [this]
			{
				(void)Store->CaptureObject(Object.Get());
				// The fixture objects live in the transient package, which is excluded.
				(void)TestEqual(
					TEXT("NoPackages"), Store->GetTouchedPackageNames().Num(), 0);
			});

			It(TEXT("returns the package name of a captured asset object"), [this]
			{
				UPackage* Package = CreatePackage(TEXT("/Temp/AIAssistantAgentUndoRecordsTest"));
				if (!TestNotNull(TEXT("Package"), Package) || !Package)
				{
					return;
				}
				TStrongObjectPtr<UAIAssistantAgentUndoTestObject> Asset(
					NewObject<UAIAssistantAgentUndoTestObject>(Package));
				(void)Store->CaptureObject(Asset.Get());

				(void)TestTrue(
					TEXT("PackageReported"),
					Store->GetTouchedPackageNames().Contains(
						TEXT("/Temp/AIAssistantAgentUndoRecordsTest")));
			});
		});

		Describe(TEXT("GetApproximateSizeBytes"), [this]
		{
			It(TEXT("grows after an object is captured"), [this]
			{
				const SIZE_T Before = Store->GetApproximateSizeBytes();
				(void)Store->CaptureObject(Object.Get());
				(void)TestTrue(
					TEXT("SizeGrew"), Store->GetApproximateSizeBytes() > Before);
			});
		});

		Describe(TEXT("Reset"), [this]
		{
			It(TEXT("empties the store"), [this]
			{
				(void)Store->CaptureObject(Object.Get());
				Store->Reset();
				(void)TestTrue(TEXT("Empty"), Store->IsEmpty());
				(void)TestEqual(TEXT("NoReports"), Store->RestoreAll().Num(), 0);
			});
		});
	}
}

#endif
