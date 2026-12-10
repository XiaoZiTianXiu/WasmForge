// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "ModelContextProtocolSelectionResourceProvider.h"
#include "ModelContextProtocolResources.h"
#include "Async/Async.h"
#include "Components/SceneComponent.h"
#include "Editor.h"
#include "Elements/Framework/TypedElementSelectionSet.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "Misc/AutomationTest.h"
#include "Misc/CoreDelegates.h"
#include "Misc/ScopeExit.h"
#include "Selection.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "UObject/UObjectGlobals.h"

#if WITH_DEV_AUTOMATION_TESTS

BEGIN_DEFINE_SPEC(FModelContextProtocolSelectionResourceProviderTests, "AIAssistant.ModelContextProtocol.SelectionResource", EAutomationTestFlags::ProductFilter | EAutomationTestFlags::EditorContext)
	TSharedPtr<FModelContextProtocolSelectionResourceProvider> Provider;
	FDelegateHandle VerifyWorkerRenameHandle;
	UWorld* WorkerRenameWorld = nullptr;
	TWeakObjectPtr<AActor> WorkerRenameActor;
	TSharedPtr<FJsonObject> Snapshot();
END_DEFINE_SPEC(FModelContextProtocolSelectionResourceProviderTests)

TSharedPtr<FJsonObject> FModelContextProtocolSelectionResourceProviderTests::Snapshot()
{
	auto Resource = Provider->ReadResource(TEXT("unreal://editor/selection/actors"));
	if (!Resource.HasValue())
	{
		AddError(Resource.GetError());
		return nullptr;
	}
	TSharedPtr<FJsonObject> Result;
	TestTrue(TEXT("The selection snapshot is JSON text"), FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Resource.GetValue().GetJsonObject()->GetStringField(TEXT("text"))), Result));
	return Result;
}

void FModelContextProtocolSelectionResourceProviderTests::Define()
{
	BeforeEach([this]() { Provider = MakeShared<FModelContextProtocolSelectionResourceProvider>(); });
	AfterEach([this]()
	{
		FCoreDelegates::OnBeginFrame.Remove(VerifyWorkerRenameHandle);
		VerifyWorkerRenameHandle.Reset();
		Provider.Reset();
		if (WorkerRenameWorld)
		{
			if (AActor* Actor = WorkerRenameActor.Get(); GEditor && Actor) { GEditor->SelectActor(Actor, false, true, true); }
			WorkerRenameWorld->DestroyWorld(false);
			WorkerRenameWorld = nullptr;
			WorkerRenameActor.Reset();
		}
	});

	It("lists and reads the actor selection without requiring a prior list", [this]()
	{
		FModelContextProtocolResourceDescriptorList Descriptors;
		Provider->ListResources(Descriptors);
		TestEqual(TEXT("The provider advertises one resource"), Descriptors.Num(), 1);
		TestTrue(TEXT("The selection URI is readable"), Provider->CanReadResource(TEXT("unreal://editor/selection/actors")));
		TestFalse(TEXT("A case-distinct URI is not readable"), Provider->CanReadResource(TEXT("unreal://editor/selection/Actors")));
		TestFalse(TEXT("An unknown URI is not readable"), Provider->CanReadResource(TEXT("unreal://editor/selection/unknown")));
		TestFalse(TEXT("Reading an unknown URI returns an error"), Provider->ReadResource(TEXT("unreal://editor/selection/unknown")).HasValue());
		auto Value = Snapshot();
		if (!Value.IsValid()) { return; }
		TestEqual(TEXT("The provider starts at revision zero"), Value->GetNumberField(TEXT("revision")), 0.0);
		TestTrue(TEXT("A snapshot includes actor object paths"), Value->HasTypedField<EJson::Array>(TEXT("actors")));
	});

	It("ignores unknown changes when the actor selection stays the same", [this]()
	{
		int32 Changes = 0;
		const FDelegateHandle Handle = Provider->OnResourceChanged().AddLambda([&Changes](const FString&) { ++Changes; });
		ON_SCOPE_EXIT { if (Provider.IsValid()) { Provider->OnResourceChanged().Remove(Handle); } };
		USelection::NoteUnknownSelectionChanged();
		TestEqual(TEXT("An unknown event does not change the actor resource"), Changes, 0);
		auto Initial = Snapshot();
		if (!Initial.IsValid()) { return; }
		TestEqual(TEXT("An unknown event preserves the revision"), Initial->GetNumberField(TEXT("revision")), 0.0);
		if (GEditor && GEditor->GetSelectedObjects())
		{
			GEditor->GetSelectedObjects()->NoteSelectionChanged();
			TestEqual(TEXT("A distinct object selection does not invalidate actor selection"), Changes, 0);
		}
		Provider.Reset();
		USelection::NoteUnknownSelectionChanged();
		TestEqual(TEXT("Provider destruction removes both event bindings"), Changes, 0);
	});

	It("reads unbatched selection, batch completion, and clear from the current selection", [this]()
	{
		if (!GEditor || !GEditor->GetSelectedActors() || !GEditor->GetEditorWorldContext().World())
		{
			AddError(TEXT("The selection test needs an editor world"));
			return;
		}
		USelection* Selection = GEditor->GetSelectedActors();
		TArray<TWeakObjectPtr<AActor>> PreviousSelection;
		for (FSelectionIterator Iterator(*Selection); Iterator; ++Iterator)
		{
			PreviousSelection.Add(Cast<AActor>(*Iterator));
		}
		UWorld* World = UWorld::CreateWorld(EWorldType::Editor, false);
		if (!TestNotNull(TEXT("The disposable selection world exists"), World)) { return; }
		ON_SCOPE_EXIT { World->DestroyWorld(false); };
		AActor* Actor = World->SpawnActor<AActor>();
		if (!Actor)
		{
			AddError(TEXT("Test actor creation failed"));
			return;
		}
		Selection->DeselectAll();
		int32 Changes = 0;
		const FDelegateHandle Handle = Provider->OnResourceChanged().AddLambda([&Changes](const FString& Uri) { ++Changes; });
		Selection->Select(Actor);
		TestTrue(TEXT("Unbatched actor selection invalidates the snapshot"), Changes > 0);
		auto Selected = Snapshot();
		if (Selected.IsValid())
		{
			const auto& Actors = Selected->GetArrayField(TEXT("actors"));
			TestEqual(TEXT("The selected snapshot has one actor"), Actors.Num(), 1);
			if (Actors.Num() == 1) { TestEqual(TEXT("The snapshot contains the actor object path"), Actors[0]->AsString(), Actor->GetPathName()); }
		}
		Selection->BeginBatchSelectOperation();
		Selection->DeselectAll();
		Selection->EndBatchSelectOperation();
		auto Cleared = Snapshot();
		if (Cleared.IsValid()) { TestTrue(TEXT("Clear produces an empty actor list"), Cleared->GetArrayField(TEXT("actors")).IsEmpty()); }
		Provider->OnResourceChanged().Remove(Handle);
		Selection->BeginBatchSelectOperation();
		for (const TWeakObjectPtr<AActor>& Previous : PreviousSelection)
		{
			if (Previous.IsValid()) { Selection->Select(Previous.Get()); }
		}
		Selection->EndBatchSelectOperation();
		Actor->Destroy();
	});
	It("observes typed actor changes with legacy notifications disabled and removes all bindings", [this]()
	{
		USelection* Selection = GEditor ? GEditor->GetSelectedActors() : nullptr;
		UTypedElementSelectionSet* SelectionSet = Selection ? Selection->GetElementSelectionSet() : nullptr;
		if (!TestNotNull(TEXT("The editor has a typed actor selection set"), SelectionSet)) { return; }
		UWorld* World = UWorld::CreateWorld(EWorldType::Editor, false);
		if (!TestNotNull(TEXT("The disposable selection world exists"), World)) { return; }
		ON_SCOPE_EXIT { World->DestroyWorld(false); };
		AActor* FirstActor = World->SpawnActor<AActor>();
		AActor* SecondActor = World->SpawnActor<AActor>();
		if (!TestNotNull(TEXT("The first selection actor exists"), FirstActor) || !TestNotNull(TEXT("The second selection actor exists"), SecondActor)) { return; }
		ON_SCOPE_EXIT
		{
			if (Selection->IsSelected(FirstActor)) { GEditor->SelectActor(FirstActor, false, true, true); }
			if (Selection->IsSelected(SecondActor)) { GEditor->SelectActor(SecondActor, false, true, true); }
		};
		const auto InitialState = Snapshot();
		if (!InitialState.IsValid()) { return; }
		const int32 InitialActorCount = InitialState->GetArrayField(TEXT("actors")).Num();

		int32 Changes = 0;
		int32 LegacyChanges = 0;
		const FDelegateHandle ResourceHandle = Provider->OnResourceChanged().AddLambda([&Changes](const FString&) { ++Changes; });
		const FDelegateHandle ObjectHandle = USelection::SelectObjectEvent.AddLambda([&LegacyChanges](UObject*) { ++LegacyChanges; });
		ON_SCOPE_EXIT
		{
			USelection::SelectObjectEvent.Remove(ObjectHandle);
			if (Provider.IsValid()) { Provider->OnResourceChanged().Remove(ResourceHandle); }
		};
		const auto ChangeTypedSelection = [Selection](AActor* Actor, bool bSelected, AActor* ReplacedActor = nullptr)
		{
			Selection->BeginBatchSelectOperation();
			ON_SCOPE_EXIT { Selection->EndBatchSelectOperation(false); };
			if (ReplacedActor) { Selection->Deselect(ReplacedActor); }
			GEditor->SelectActor(Actor, bSelected, true, true);
		};
		AActor* PreviousActor = nullptr;
		for (AActor* Actor : { FirstActor, SecondActor })
		{
			const int32 BeforeChange = Changes;
			ChangeTypedSelection(Actor, true, PreviousActor);
			if (!TestTrue(TEXT("The test actor is selected"), Selection->IsSelected(Actor))) { return; }
			TestEqual(TEXT("The typed change emits no legacy object notifications"), LegacyChanges, 0);
			TestEqual(TEXT("The typed change invalidates the resource"), Changes, BeforeChange + 1);
			if (const auto State = Snapshot())
			{
				const auto& ActorPaths = State->GetArrayField(TEXT("actors"));
				TestEqual(TEXT("The snapshot adds one actor to the prior selection"), ActorPaths.Num(), InitialActorCount + 1);
				const FString ActorPath = Actor->GetPathName();
				TestTrue(TEXT("The snapshot contains the new actor path"), ActorPaths.ContainsByPredicate([&ActorPath](const auto& Path) { return Path->AsString() == ActorPath; }));
			}
			PreviousActor = Actor;
		}

		const int32 BeforeLegacyChange = Changes;
		Selection->Select(FirstActor);
		TestTrue(TEXT("Legacy selection reports the intermediate actor selection"), Selection->IsSelected(FirstActor) && Changes > BeforeLegacyChange);
		const int32 AfterLegacyChange = Changes;
		SelectionSet->NotifyPendingChanges();
		TestEqual(TEXT("The typed flush does not publish the same actor selection twice"), Changes, AfterLegacyChange);
		const int32 BeforeTypedChange = Changes;
		ChangeTypedSelection(FirstActor, false);
		TestFalse(TEXT("The typed change removes the intermediate actor"), Selection->IsSelected(FirstActor));
		TestEqual(TEXT("The typed flush invalidates the intermediate selection"), Changes, BeforeTypedChange + 1);

		const FModelContextProtocolSelectionResourceProvider* ProviderAddress = Provider.Get();
		{
			UTypedElementSelectionSet* Replacement = NewObject<UTypedElementSelectionSet>();
			Selection->SetElementSelectionSet(Replacement);
			ON_SCOPE_EXIT { Selection->SetElementSelectionSet(SelectionSet); };
			TestFalse(TEXT("The previous set loses its change binding"), SelectionSet->OnChanged().IsBoundToObject(ProviderAddress));
			TestTrue(TEXT("The replacement set gains the change binding"), Replacement->OnChanged().IsBoundToObject(ProviderAddress));
			const int32 BeforeReplacementChange = Changes;
			ChangeTypedSelection(FirstActor, true);
			TestEqual(TEXT("A change in the replacement set invalidates the resource"), Changes, BeforeReplacementChange + 1);
			const int32 BeforeLegacyReplacementChange = Changes;
			Selection->Select(SecondActor);
			TestTrue(TEXT("The replacement set also reports legacy actor changes"), Changes > BeforeLegacyReplacementChange);
		}
		const auto TestBindings = [this, ProviderAddress, SelectionSet](bool bExpected)
		{
			TestEqual(TEXT("Legacy selection binding"), USelection::SelectionChangedEvent.IsBoundToObject(ProviderAddress), bExpected);
			TestEqual(TEXT("Selection set replacement binding"), USelection::SelectionElementSelectionPtrChanged.IsBoundToObject(ProviderAddress), bExpected);
			TestEqual(TEXT("Typed selection binding"), SelectionSet->OnChanged().IsBoundToObject(ProviderAddress), bExpected);
			TestEqual(TEXT("Object rename binding"), FCoreUObjectDelegates::OnObjectRenamed.IsBoundToObject(ProviderAddress), bExpected);
			TestEqual(TEXT("Deferred rename binding"), FCoreDelegates::OnEndFrame.IsBoundToObject(ProviderAddress), bExpected);
		};
		TestBindings(true);
		Provider.Reset();
		TestBindings(false);
	});

	LatentIt("publishes a worker rename after the frame and discards pending work on teardown", [this](const FDoneDelegate& Done)
	{
		USelection* Selection = GEditor ? GEditor->GetSelectedActors() : nullptr;
		if (!Selection) { AddError(TEXT("The editor has no actor selection")); Done.Execute(); return; }
		WorkerRenameWorld = UWorld::CreateWorld(EWorldType::Editor, false);
		if (!WorkerRenameWorld) { AddError(TEXT("The disposable rename world is missing")); Done.Execute(); return; }
		AActor* Actor = WorkerRenameWorld->SpawnActor<AActor>();
		if (!Actor) { AddError(TEXT("The worker rename actor is missing")); Done.Execute(); return; }
		AActor* UnselectedActor = WorkerRenameWorld->SpawnActor<AActor>();
		if (!UnselectedActor) { AddError(TEXT("The unselected worker rename actor is missing")); Done.Execute(); return; }
		WorkerRenameActor = Actor;
		GEditor->SelectActor(Actor, true, true, true);
		if (!TestTrue(TEXT("The worker rename actor is selected"), Selection->IsSelected(Actor))) { Done.Execute(); return; }
		const auto Before = Snapshot();
		if (!Before.IsValid()) { Done.Execute(); return; }
		const double Revision = Before->GetNumberField(TEXT("revision"));
		const auto ChangedUris = MakeShared<TArray<FString>>();
		Provider->OnResourceChanged().AddLambda([ChangedUris](const FString& Uri) { ChangedUris->Add(Uri); });
		const auto NotifyFromWorker = [this](UObject* Object)
		{
			Async(EAsyncExecution::ThreadPool, [&SelectionProvider = *Provider, Object]()
			{
				FSelectionResourceProviderTestAccessor::NotifyObjectRenamed(SelectionProvider, Object);
			}).Get();
		};
		NotifyFromWorker(UnselectedActor);
		VerifyWorkerRenameHandle = FCoreDelegates::OnBeginFrame.AddLambda([this, Actor, NotifyFromWorker, Revision, ChangedUris, Done, bFirstFrame = true]() mutable
		{
			if (bFirstFrame)
			{
				bFirstFrame = false;
				TestEqual(TEXT("An unrelated worker rename sends no notification"), ChangedUris->Num(), 0);
				NotifyFromWorker(Actor->GetOuter());
				NotifyFromWorker(Actor);
				if (const auto Pending = Snapshot()) { TestEqual(TEXT("The worker defers publication"), Pending->GetNumberField(TEXT("revision")), Revision); }
				TestEqual(TEXT("The worker sends no notification before the frame ends"), ChangedUris->Num(), 0);
				return;
			}
			if (const auto Published = Snapshot()) { TestEqual(TEXT("One deferred rename advances the revision"), Published->GetNumberField(TEXT("revision")), Revision + 1); }
			TestEqual(TEXT("One deferred rename sends one notification"), ChangedUris->Num(), 1);
			if (ChangedUris->Num() == 1)
			{
				TestEqual(TEXT("The notification names the actor selection resource"), (*ChangedUris)[0], FString(TEXT("unreal://editor/selection/actors")));
			}
			NotifyFromWorker(Actor);
			TestEqual(TEXT("The second worker rename still waits for the frame to end"), ChangedUris->Num(), 1);
			const FModelContextProtocolSelectionResourceProvider* ProviderAddress = Provider.Get();
			Provider.Reset();
			TestFalse(TEXT("Teardown removes the pending rename callback"), FCoreDelegates::OnEndFrame.IsBoundToObject(ProviderAddress));
			Done.Execute();
			FCoreDelegates::OnBeginFrame.Remove(VerifyWorkerRenameHandle);
		});
	});

	It("invalidates only renames that change selected actor paths", [this]()
	{
		USelection* Selection = GEditor ? GEditor->GetSelectedActors() : nullptr;
		UTypedElementSelectionSet* SelectionSet = Selection ? Selection->GetElementSelectionSet() : nullptr;
		if (!TestNotNull(TEXT("The editor has a typed actor selection set"), SelectionSet)) { return; }
		UWorld* World = UWorld::CreateWorld(EWorldType::Editor, false);
		if (!TestNotNull(TEXT("The disposable rename world exists"), World)) { return; }
		ON_SCOPE_EXIT { World->DestroyWorld(false); };
		AActor* SelectedActor = World->SpawnActor<AActor>();
		AActor* UnselectedActor = World->SpawnActor<AActor>();
		if (!TestNotNull(TEXT("The selected test actor exists"), SelectedActor) || !TestNotNull(TEXT("The unselected test actor exists"), UnselectedActor)) { return; }
		GEditor->SelectActor(SelectedActor, true, true, true);
		ON_SCOPE_EXIT { if (Selection->IsSelected(SelectedActor)) { GEditor->SelectActor(SelectedActor, false, true, true); } };
		if (!TestTrue(TEXT("The test actor is selected"), Selection->IsSelected(SelectedActor))) { return; }

		int32 Changes = 0;
		const FDelegateHandle Handle = Provider->OnResourceChanged().AddLambda([&Changes](const FString&) { ++Changes; });
		ON_SCOPE_EXIT { Provider->OnResourceChanged().Remove(Handle); };
		constexpr ERenameFlags RenameFlags = REN_DontCreateRedirectors | REN_DoNotDirty | REN_NonTransactional;
		const auto InitialState = Snapshot();
		if (!InitialState.IsValid()) { return; }
		const double InitialRevision = InitialState->GetNumberField(TEXT("revision"));
		if (!TestTrue(TEXT("An unselected actor renames"), UnselectedActor->Rename(nullptr, nullptr, RenameFlags))) { return; }
		TestEqual(TEXT("An unrelated rename emits no resource notification"), Changes, 0);
		if (const auto State = Snapshot()) { TestEqual(TEXT("An unrelated rename preserves revision"), State->GetNumberField(TEXT("revision")), InitialRevision); }

		for (UObject* Object : { static_cast<UObject*>(SelectedActor), SelectedActor->GetOuter() })
		{
			const int32 BeforeRename = Changes;
			const FString PreviousPath = SelectedActor->GetPathName();
			if (!TestTrue(TEXT("The selected actor or its outer renames"), Object->Rename(nullptr, nullptr, RenameFlags))) { return; }
			const FString CurrentPath = SelectedActor->GetPathName();
			TestTrue(TEXT("The rename changes the selected actor path"), CurrentPath != PreviousPath);
			TestEqual(TEXT("The rename emits one resource notification"), Changes, BeforeRename + 1);
			if (const auto State = Snapshot())
			{
				TestEqual(TEXT("The rename advances revision"), State->GetNumberField(TEXT("revision")), InitialRevision + Changes);
				const auto& ActorPaths = State->GetArrayField(TEXT("actors"));
				TestTrue(TEXT("The snapshot contains the new path"), ActorPaths.ContainsByPredicate([&CurrentPath](const auto& Path) { return Path->AsString() == CurrentPath; }));
				TestFalse(TEXT("The snapshot omits the old path"), ActorPaths.ContainsByPredicate([&PreviousPath](const auto& Path) { return Path->AsString() == PreviousPath; }));
			}
		}
	});

	It("handles direct deselection and shared component batches without changing actor snapshots", [this]()
	{
		if (!GEditor || !GEditor->GetSelectedActors() || !GEditor->GetSelectedComponents() || !GEditor->GetEditorWorldContext().World())
		{
			AddError(TEXT("The lifecycle test needs an editor world and selection sets"));
			return;
		}
		USelection* Actors = GEditor->GetSelectedActors();
		USelection* Components = GEditor->GetSelectedComponents();
		TArray<TWeakObjectPtr<UObject>> PreviousActors;
		TArray<TWeakObjectPtr<UObject>> PreviousComponents;
		for (FSelectionIterator Iterator(*Actors); Iterator; ++Iterator) { PreviousActors.Add(*Iterator); }
		for (FSelectionIterator Iterator(*Components); Iterator; ++Iterator) { PreviousComponents.Add(*Iterator); }
		UWorld* World = UWorld::CreateWorld(EWorldType::Editor, false);
		if (!TestNotNull(TEXT("The disposable lifecycle world exists"), World)) { return; }
		ON_SCOPE_EXIT { World->DestroyWorld(false); };
		AActor* Actor = World->SpawnActor<AActor>();
		if (!TestNotNull(TEXT("The lifecycle actor is created"), Actor)) { return; }
		USceneComponent* Component = NewObject<USceneComponent>(Actor);
		Actor->AddInstanceComponent(Component);
		Actor->SetRootComponent(Component);
		Component->RegisterComponent();
		ON_SCOPE_EXIT
		{
			Actors->BeginBatchSelectOperation();
			Actors->DeselectAll();
			Components->DeselectAll();
			for (const auto& Previous : PreviousActors) { if (Previous.IsValid()) { Actors->Select(Previous.Get()); } }
			for (const auto& Previous : PreviousComponents) { if (Previous.IsValid()) { Components->Select(Previous.Get()); } }
			Actors->EndBatchSelectOperation();
			Actor->Destroy();
		};
		Actors->DeselectAll();
		Components->DeselectAll();
		int32 Changes = 0;
		const FDelegateHandle Handle = Provider->OnResourceChanged().AddLambda([&Changes](const FString&) { ++Changes; });
		ON_SCOPE_EXIT { if (Provider.IsValid()) { Provider->OnResourceChanged().Remove(Handle); } };
		Actors->Select(Actor);
		const int32 BeforeDeselect = Changes;
		Actors->Deselect(Actor);
		TestTrue(TEXT("Direct Deselect invalidates actor selection"), Changes > BeforeDeselect);
		const auto Deselected = Snapshot();
		if (Deselected.IsValid()) { TestTrue(TEXT("Direct Deselect converges to an empty snapshot"), Deselected->GetArrayField(TEXT("actors")).IsEmpty()); }
		GEditor->SelectActor(Actor, true, true, true);
		const auto ActorSnapshot = Snapshot();
		const int32 BeforeComponent = Changes;
		GEditor->SelectComponent(Component, true, true, true);
		TestTrue(TEXT("The component selection is active"), Components->IsSelected(Component));
		TestEqual(TEXT("Unbatched component selection does not invalidate actors"), Changes, BeforeComponent);
		GEditor->SelectComponent(Component, false, true, true);
		TestEqual(TEXT("Unbatched component deselection does not invalidate actors"), Changes, BeforeComponent);
		Components->BeginBatchSelectOperation();
		Components->Select(Component);
		Components->EndBatchSelectOperation();
		TestEqual(TEXT("The shared component batch does not invalidate actors"), Changes, BeforeComponent);
		const auto ComponentSnapshot = Snapshot();
		if (ActorSnapshot.IsValid() && ComponentSnapshot.IsValid())
		{
			const auto& Before = ActorSnapshot->GetArrayField(TEXT("actors"));
			const auto& After = ComponentSnapshot->GetArrayField(TEXT("actors"));
			TestEqual(TEXT("A component batch keeps the actor count"), After.Num(), Before.Num());
			if (Before.Num() == 1 && After.Num() == 1) { TestEqual(TEXT("A component batch keeps the selected actor"), After[0]->AsString(), Before[0]->AsString()); }
			TestEqual(TEXT("A component batch keeps the actor revision"), ComponentSnapshot->GetNumberField(TEXT("revision")), ActorSnapshot->GetNumberField(TEXT("revision")));
		}
		const int32 BeforeOtherEvents = Changes;
		if (USelection* Objects = GEditor->GetSelectedObjects()) { Objects->NoteSelectionChanged(); }
		TestEqual(TEXT("A distinct object selection event does not invalidate actors"), Changes, BeforeOtherEvents);
		USelection::NoteUnknownSelectionChanged();
		TestEqual(TEXT("An unknown selection change preserves the unchanged actor resource"), Changes, BeforeOtherEvents);
		Provider.Reset();
		Actors->Deselect(Actor);
		USelection::NoteUnknownSelectionChanged();
		TestEqual(TEXT("Destruction removes both selection callbacks"), Changes, BeforeOtherEvents);
	});
}

#endif
