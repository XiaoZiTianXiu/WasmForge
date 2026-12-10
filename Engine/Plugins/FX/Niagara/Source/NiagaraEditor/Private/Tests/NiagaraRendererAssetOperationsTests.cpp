// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "AssetOperations/NiagaraRendererAssetOperations.h"
#include "AssetOperations/NiagaraSystemAssetOperations.h"
#include "Editor.h"
#include "Editor/TransBuffer.h"
#include "HAL/FileManager.h"
#include "Misc/Optional.h"
#include "Misc/Paths.h"
#include "Misc/PackageName.h"
#include "Misc/ScopeExit.h"
#include "NiagaraEditorTestUtilities.h"
#include "NiagaraEmitter.h"
#include "NiagaraEmitterHandle.h"
#include "NiagaraSpriteRendererProperties.h"
#include "NiagaraSystem.h"
#include "ScopedTransaction.h"
#include "Stateless/NiagaraStatelessEmitter.h"
#include "UObject/Linker.h"
#include "UObject/Package.h"
#include "UObject/SavePackage.h"
#include "UObject/StrongObjectPtr.h"
#include "UObject/UObjectHash.h"
#include "ViewModels/NiagaraEmitterHandleViewModel.h"
#include "ViewModels/NiagaraSystemViewModel.h"
#include "ViewModels/Stack/NiagaraStackEntry.h"
#include "ViewModels/Stack/NiagaraStackRendererItem.h"
#include "ViewModels/Stack/NiagaraStackRenderItemGroup.h"
#include "ViewModels/Stack/NiagaraStackViewModel.h"

BEGIN_DEFINE_SPEC(FNiagaraRendererAssetOperationsSpec, "System.Plugins.Niagara.Editor.AssetOperations.RendererReorder",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
	TStrongObjectPtr<UNiagaraEmitter> Standard;
	TStrongObjectPtr<UNiagaraStatelessEmitter> Stateless;
	TStrongObjectPtr<UNiagaraSystem> System;
	TStrongObjectPtr<UTransactor> OriginalTransactor;
	TStrongObjectPtr<UTransBuffer> Transactions;
	TSharedPtr<FNiagaraSystemViewModel> Model;
	FVersionedNiagaraEmitter Versioned;
	TArray<UNiagaraRendererProperties*> OriginalOrder;
	FDelegateHandle StandardObserver;
	FDelegateHandle StatelessObserver;
	int32 Notifications = 0;
	bool bUseStateless = false;

	UObject* Owner() const
	{
		return bUseStateless ? static_cast<UObject*>(Stateless.Get()) : Standard.Get();
	}
	const TArray<UNiagaraRendererProperties*>& Renderers() const
	{
		return bUseStateless ? Stateless->GetRenderers() : Versioned.GetEmitterData()->GetRenderers();
	}
	bool Move(UNiagaraRendererProperties* Renderer, int32 Index, bool bShouldTransact = true)
	{
		return bUseStateless ? UE::Niagara::AssetOperations::MoveRenderer(Stateless.Get(), Renderer, Index, bShouldTransact)
			: UE::Niagara::AssetOperations::MoveRenderer(Versioned, Renderer, Index, bShouldTransact);
	}
	bool CanMove(UNiagaraRendererProperties* Renderer, int32 Index)
	{
		return bUseStateless ? UE::Niagara::AssetOperations::CanMoveRenderer(Stateless.Get(), Renderer, Index)
			: UE::Niagara::AssetOperations::CanMoveRenderer(Versioned, Renderer, Index);
	}
	void AddRenderer()
	{
		UNiagaraRendererProperties* Renderer = NewObject<UNiagaraSpriteRendererProperties>(Owner(), NAME_None, RF_Transactional);
		if (bUseStateless)
		{
			Stateless->AddRenderer(Renderer, FGuid());
		}
		else
		{
			Standard->AddRenderer(Renderer, Versioned.Version);
		}
	}
	void Observe()
	{
		Notifications = 0;
		if (bUseStateless)
		{
			StatelessObserver = Stateless->OnRenderersChanged().AddLambda([this]() { ++Notifications; });
		}
		else
		{
			StandardObserver = Standard->OnRenderersChanged().AddLambda([this]() { ++Notifications; });
		}
	}
	void CreateView(bool bProcessingOnly = false, bool bInherit = false);
	UNiagaraStackRenderItemGroup* RendererGroup();
	TArray<UNiagaraStackRendererItem*> RendererItems();
END_DEFINE_SPEC(FNiagaraRendererAssetOperationsSpec)

void FNiagaraRendererAssetOperationsSpec::CreateView(bool bProcessingOnly, bool bInherit)
{
	using namespace UE::Niagara::AssetOperations;
	Standard->OnRenderersChanged().Remove(StandardObserver);
	Stateless->OnRenderersChanged().Remove(StatelessObserver);
	Standard->bIsInheritable = bInherit;
	System.Reset(FNiagaraEditorTestUtilities::CreateTestSystemForEmitter(Standard.Get()));
	if (bUseStateless)
	{
		const FGuid Id = AddStatelessEmitter(*System, TEXT("ReorderTest"), false);
		FNiagaraEmitterHandle* Handle = System->GetEmitterHandles().FindByPredicate([Id](const FNiagaraEmitterHandle& Entry)
		{
			return Entry.GetId() == Id;
		});
		Stateless.Reset(Handle->GetStatelessEmitter());
		// The new stateless handle supplies one sprite renderer.
		AddRenderer();
		AddRenderer();
	}
	else
	{
		Standard.Reset(System->GetEmitterHandle(0).GetInstance().Emitter);
		Versioned = System->GetEmitterHandle(0).GetInstance();
	}
	FNiagaraSystemViewModelOptions Options;
	Options.bCanAutoCompile = false;
	Options.bCanSimulate = false;
	Options.bCompileForEdit = false;
	Options.bIsForDataProcessingOnly = bProcessingOnly;
	Model = MakeShared<FNiagaraSystemViewModel>();
	Model->Initialize(*System, Options);
	OriginalOrder = Renderers();
	Transactions->Reset(NSLOCTEXT("RendererReorderTests", "Ready", "Renderer fixture ready"));
	Observe();
}

UNiagaraStackRenderItemGroup* FNiagaraRendererAssetOperationsSpec::RendererGroup()
{
	const int32 HandleIndex = bUseStateless ? 1 : 0;
	UNiagaraStackEntry* Root = Model->GetEmitterHandleViewModels()[HandleIndex]->GetEmitterStackViewModel()->GetRootEntry();
	TArray<UNiagaraStackRenderItemGroup*> Groups;
	Root->GetUnfilteredChildrenOfType(Groups, true);
	return Groups.Num() == 1 ? Groups[0] : nullptr;
}

TArray<UNiagaraStackRendererItem*> FNiagaraRendererAssetOperationsSpec::RendererItems()
{
	TArray<UNiagaraStackRendererItem*> Items;
	if (UNiagaraStackRenderItemGroup* Group = RendererGroup())
	{
		Group->GetUnfilteredChildrenOfType(Items, false);
	}
	return Items;
}

void FNiagaraRendererAssetOperationsSpec::Define()
{
	using namespace UE::Niagara::AssetOperations;

	BeforeEach([this]()
	{
		OriginalTransactor.Reset(GEditor->Trans.Get());
		Transactions.Reset(CastChecked<UTransBuffer>(GEditor->CreateTrans()));
		GEditor->Trans = Transactions.Get();
		Standard.Reset(FNiagaraEditorTestUtilities::CreateEmptyTestEmitter());
		Versioned = FVersionedNiagaraEmitter(Standard.Get(), Standard->GetExposedVersion().VersionGuid);
		Stateless.Reset(NewObject<UNiagaraStatelessEmitter>(GetTransientPackage(), NAME_None, RF_Transient | RF_Transactional));
	});

	AfterEach([this]()
	{
		Standard->OnRenderersChanged().Remove(StandardObserver);
		Stateless->OnRenderersChanged().Remove(StatelessObserver);
		StandardObserver.Reset();
		StatelessObserver.Reset();
		if (Model)
		{
			Model->GetSystem().KillAllActiveCompilations();
			Model->Cleanup();
			Model.Reset();
		}
		if (System)
		{
			System->KillAllActiveCompilations();
		}
		System.Reset();
		Standard.Reset();
		Stateless.Reset();
		OriginalOrder.Empty();
		Versioned = FVersionedNiagaraEmitter();
		GEditor->Trans = OriginalTransactor.Get();
		Transactions.Reset();
		OriginalTransactor.Reset();
	});

	for (bool bStateless : {false, true})
	{
		Describe(bStateless ? TEXT("Stateless") : TEXT("Standard"), [this, bStateless]()
		{
			BeforeEach([this, bStateless]()
			{
				bUseStateless = bStateless;
				for (int32 Index = 0; Index < 3; ++Index)
				{
					AddRenderer();
				}
				OriginalOrder = Renderers();
				Observe();
			});

			It("Native final-index moves without views preserve identity and undo", [this]()
			{
				TestTrue(TEXT("Move middle to end"), Move(OriginalOrder[1], 2));
				TestEqual(TEXT("Final index is not an insertion offset"), Renderers(),
					TArray<UNiagaraRendererProperties*>({OriginalOrder[0], OriginalOrder[2], OriginalOrder[1]}));
				TestEqual(TEXT("One move event"), Notifications, 1);
				TestEqual(TEXT("One undo entry"), Transactions->GetQueueLength(), 1);
				TestTrue(TEXT("Undo succeeds"), GEditor->UndoTransaction());
				TestEqual(TEXT("Undo restores exact order"), Renderers(), OriginalOrder);
				TestTrue(TEXT("Redo succeeds"), GEditor->RedoTransaction());
				TestEqual(TEXT("Redo restores final position"), Renderers()[2], OriginalOrder[1]);
				TestTrue(TEXT("Move back to first"), Move(OriginalOrder[1], 0));
				TestEqual(TEXT("Backward move retains remaining order"), Renderers(),
					TArray<UNiagaraRendererProperties*>({OriginalOrder[1], OriginalOrder[0], OriginalOrder[2]}));
			});

			It("Queries and rejected moves have no edit effects", [this]()
			{
				UNiagaraRendererProperties* NonMember = NewObject<UNiagaraSpriteRendererProperties>(Owner());
				UNiagaraRendererProperties* WrongOwner = NewObject<UNiagaraSpriteRendererProperties>();
				const FGuid ChangeId = Standard->GetChangeId();
				const bool bDirty = Owner()->GetOutermost()->IsDirty();
				TestTrue(TEXT("Valid query"), CanMove(OriginalOrder[1], 0));
				if (bUseStateless)
				{
					TestFalse(TEXT("Missing owner query rejected"), CanMoveRenderer(nullptr, OriginalOrder[1], 0));
					TestFalse(TEXT("Missing owner move rejected"), MoveRenderer(nullptr, OriginalOrder[1], 0));
				}
				else
				{
					TestFalse(TEXT("Missing owner query rejected"), CanMoveRenderer(FVersionedNiagaraEmitter(), OriginalOrder[1], 0));
					TestFalse(TEXT("Missing owner move rejected"), MoveRenderer(FVersionedNiagaraEmitter(), OriginalOrder[1], 0));
				}
				for (int32 Index : TArray<int32>({INDEX_NONE, 3, 1}))
				{
					TestFalse(FString::Printf(TEXT("Index %d ineligible"), Index), CanMove(OriginalOrder[1], Index));
					TestFalse(FString::Printf(TEXT("Index %d unchanged"), Index), Move(OriginalOrder[1], Index));
				}
				for (UNiagaraRendererProperties* Invalid : TArray<UNiagaraRendererProperties*>({nullptr, NonMember, WrongOwner}))
				{
					TestFalse(TEXT("Nonmember query rejected"), CanMove(Invalid, 0));
					TestFalse(TEXT("Nonmember move rejected"), Move(Invalid, 0));
				}
				TestEqual(TEXT("Order unchanged"), Renderers(), OriginalOrder);
				TestEqual(TEXT("No notification"), Notifications, 0);
				TestEqual(TEXT("No undo entry"), Transactions->GetQueueLength(), 0);
				TestEqual(TEXT("Change ID unchanged"), Standard->GetChangeId(), ChangeId);
				TestEqual(TEXT("Dirty state unchanged"), Owner()->GetOutermost()->IsDirty(), bDirty);
			});

			It("Suppressed transactions retain effects and compose into one undo", [this]()
			{
				{
					FScopedTransaction Outer(NSLOCTEXT("RendererReorderTests", "Batch", "Reorder renderers together"));
					TestTrue(TEXT("First composed move"), Move(OriginalOrder[0], 2, false));
					TestTrue(TEXT("Second composed move"), Move(OriginalOrder[1], 1, false));
				}
				TestEqual(TEXT("Each move notifies"), Notifications, 2);
				TestEqual(TEXT("One composed undo"), Transactions->GetQueueLength(), 1);
				TestTrue(TEXT("Undo composed moves"), GEditor->UndoTransaction());
				TestEqual(TEXT("Modify retained for both moves"), Renderers(), OriginalOrder);
				Transactions->Reset(NSLOCTEXT("RendererReorderTests", "Reset", "Reset renderer undo"));
				Notifications = 0;
				TestTrue(TEXT("No outer transaction required"), Move(OriginalOrder[0], 2, false));
				TestEqual(TEXT("Suppression creates no undo entry"), Transactions->GetQueueLength(), 0);
				TestEqual(TEXT("Suppression still notifies"), Notifications, 1);
			});

			It("Stack commands and direct edits share view refresh and drag positioning", [this]()
			{
				CreateView();
				TArray<UNiagaraStackRendererItem*> Items = RendererItems();
				if (!TestEqual(TEXT("Three renderer entries"), Items.Num(), 3))
				{
					return;
				}
				TestFalse(TEXT("First cannot move up"), Items[0]->CanMoveRendererUp());
				TestFalse(TEXT("Last cannot move down"), Items[2]->CanMoveRendererDown());
				Items[1]->MoveRendererDown();
				TestEqual(TEXT("UI move has one native event"), Notifications, 1);
				TestEqual(TEXT("UI keeps its undo label"), Transactions->GetUndoContext().Title.ToString(), FString(TEXT("Move renderer down")));
				TestEqual(TEXT("Stack follows UI move"), RendererItems()[2]->GetRendererProperties(), OriginalOrder[1]);
				TestTrue(TEXT("Direct edit with a view"), Move(OriginalOrder[1], 0));
				Items = RendererItems();
				TestEqual(TEXT("Stack follows direct move"), Items[0]->GetRendererProperties(), OriginalOrder[1]);
				TestEqual(TEXT("Direct call has no duplicate event"), Notifications, 2);
				const TSharedRef<FNiagaraStackEntryDragDropOp> Drag = MakeShared<FNiagaraStackEntryDragDropOp>(
					TArray<UNiagaraStackEntry*>({Items[0]}));
				const UNiagaraStackEntry::FDropRequest Request(Drag, EItemDropZone::BelowItem,
					UNiagaraStackEntry::EDragOptions::None, UNiagaraStackEntry::EDropOptions::None);
				const TOptional<UNiagaraStackEntry::FDropRequestResponse> Result = Items[2]->Drop(Request);
				TestTrue(TEXT("Drag to end accepted"), Result.IsSet() && Result->DropZone.IsSet());
				TestEqual(TEXT("Drag converts insertion offset to final index"), Renderers()[2], OriginalOrder[1]);
				TestEqual(TEXT("Drag emits once"), Notifications, 3);
				Model->Cleanup();
				Model.Reset();
				TestTrue(TEXT("Native edit after view cleanup"), Move(OriginalOrder[1], 0));
				TestEqual(TEXT("Closed view does not interfere"), Renderers()[0], OriginalOrder[1]);
			});

			It("Unrelated views do not refresh and removed entries cannot move", [this]()
			{
				CreateView();
				TStrongObjectPtr<UNiagaraEmitter> OtherEmitter(FNiagaraEditorTestUtilities::CreateEmptyTestEmitter());
				TStrongObjectPtr<UNiagaraSystem> OtherSystem(FNiagaraEditorTestUtilities::CreateTestSystemForEmitter(OtherEmitter.Get()));
				FNiagaraSystemViewModelOptions Options;
				Options.bCanAutoCompile = false;
				Options.bCanSimulate = false;
				Options.bCompileForEdit = false;
				TSharedRef<FNiagaraSystemViewModel> OtherModel = MakeShared<FNiagaraSystemViewModel>();
				OtherModel->Initialize(*OtherSystem, Options);
				UNiagaraStackEntry* OtherRoot = OtherModel->GetEmitterHandleViewModels()[0]->GetEmitterStackViewModel()->GetRootEntry();
				int32 OtherRefreshes = 0;
				const FDelegateHandle Observer = OtherRoot->OnStructureChanged().AddLambda([&OtherRefreshes](ENiagaraStructureChangedFlags) { ++OtherRefreshes; });
				ON_SCOPE_EXIT
				{
					OtherRoot->OnStructureChanged().Remove(Observer);
					OtherSystem->KillAllActiveCompilations();
					OtherModel->Cleanup();
				};
				TestTrue(TEXT("Move observed asset"), Move(OriginalOrder[0], 2));
				TestEqual(TEXT("Unrelated stack has no structural notification"), OtherRefreshes, 0);
				TStrongObjectPtr<UNiagaraStackRendererItem> RemovedItem(RendererItems()[0]);
				UNiagaraRendererProperties* RemovedRenderer = RemovedItem->GetRendererProperties();
				if (bUseStateless)
				{
					Stateless->RemoveRenderer(RemovedRenderer, FGuid());
				}
				else
				{
					Standard->RemoveRenderer(RemovedRenderer, Versioned.Version);
				}
				TestFalse(TEXT("Removed entry cannot move up"), RemovedItem->CanMoveRendererUp());
				TestFalse(TEXT("Removed entry cannot move down"), RemovedItem->CanMoveRendererDown());
				const int32 EventsBefore = Notifications;
				const int32 UndoBefore = Transactions->GetQueueLength();
				RemovedItem->MoveRendererDown();
				TestEqual(TEXT("Stale command has no event"), Notifications, EventsBefore);
				TestEqual(TEXT("Stale command has no undo"), Transactions->GetQueueLength(), UndoBefore);
			});
		});
	}

	It("Standard version resolution rejects unknown versions and isolates selected data", [this]()
	{
		bUseStateless = false;
		AddRenderer();
		AddRenderer();
		TestTrue(TEXT("Unversioned emitter resolves its sole data for an explicit GUID"),
			MoveRenderer(FVersionedNiagaraEmitter(Standard.Get(), FGuid::NewGuid()), Versioned.GetEmitterData()->GetRenderers()[0], 1));
		Standard->EnableVersioning();
		const FGuid OriginalVersion = Standard->GetExposedVersion().VersionGuid;
		const TArray<UNiagaraRendererProperties*> First = Standard->GetEmitterData(OriginalVersion)->GetRenderers();
		const FGuid OtherVersion = Standard->AddNewVersion(1, 1);
		const TArray<UNiagaraRendererProperties*> Other = Standard->GetEmitterData(OtherVersion)->GetRenderers();
		Observe();
		TestFalse(TEXT("Missing owner rejected"), MoveRenderer(FVersionedNiagaraEmitter(), First[0], 1));
		TestFalse(TEXT("Unknown version rejected"), MoveRenderer(FVersionedNiagaraEmitter(Standard.Get(), FGuid::NewGuid()), First[0], 1));
		const FVersionedNiagaraEmitter UnknownVersion(Standard.Get(), FGuid::NewGuid());
		TestFalse(TEXT("Unknown version query rejected"), CanMoveRenderer(UnknownVersion, First[0], 1));
		TestEqual(TEXT("Rejected versions do not notify"), Notifications, 0);
		TestTrue(TEXT("Explicit version moved"), MoveRenderer(FVersionedNiagaraEmitter(Standard.Get(), OtherVersion), Other[0], 1));
		TestEqual(TEXT("Other version unchanged"), Standard->GetEmitterData(OriginalVersion)->GetRenderers(), First);
		TestTrue(TEXT("Empty GUID selects exposed version"), MoveRenderer(FVersionedNiagaraEmitter(Standard.Get(), FGuid()), First[0], 1));
		TestEqual(TEXT("Exposed version moved"), Standard->GetEmitterData(OriginalVersion)->GetRenderers()[1], First[0]);
	});

	It("Native renderer moves preserve inherited identity and undo", [this]()
	{
		bUseStateless = false;
		AddRenderer();
		AddRenderer();
		TStrongObjectPtr<UNiagaraEmitter> Child(DuplicateObject<UNiagaraEmitter>(Standard.Get(), GetTransientPackage()));
		Child->SetParent(Versioned);
		const FVersionedNiagaraEmitter ChildVersion(Child.Get(), Child->GetExposedVersion().VersionGuid);
		UNiagaraRendererProperties* Inherited = ChildVersion.GetEmitterData()->GetRenderers()[0];
		const TArray<UNiagaraRendererProperties*> InheritedOrder = ChildVersion.GetEmitterData()->GetRenderers();
		int32 ChildNotifications = 0;
		const FDelegateHandle ChildObserver = Child->OnRenderersChanged().AddLambda([&ChildNotifications]() { ++ChildNotifications; });
		ON_SCOPE_EXIT
		{
			Child->OnRenderersChanged().Remove(ChildObserver);
		};
		Transactions->Reset(NSLOCTEXT("RendererReorderTests", "InheritedReady", "Inherited fixture ready"));
		TestTrue(TEXT("Inherited merge identity recognized"), HasBaseRenderer(ChildVersion, Inherited));
		TestTrue(TEXT("Native query permits inherited moves"), CanMoveRenderer(ChildVersion, Inherited, 1));
		TestEqual(TEXT("Query has no notification"), ChildNotifications, 0);
		TestEqual(TEXT("Query has no undo entry"), Transactions->GetQueueLength(), 0);
		TestTrue(TEXT("Native move permits inherited moves"), MoveRenderer(ChildVersion, Inherited, 1));
		TestEqual(TEXT("Native move uses final index"), ChildVersion.GetEmitterData()->GetRenderers()[1], Inherited);
		TestTrue(TEXT("Moved renderer retains inherited identity"), HasBaseRenderer(ChildVersion, Inherited));
		TestEqual(TEXT("Native move notifies once"), ChildNotifications, 1);
		TestEqual(TEXT("Native move creates one undo entry"), Transactions->GetQueueLength(), 1);
		TestTrue(TEXT("Undo inherited native move"), GEditor->UndoTransaction());
		TestEqual(TEXT("Undo restores inherited order"), ChildVersion.GetEmitterData()->GetRenderers(), InheritedOrder);
		UNiagaraRendererProperties* Local = Inherited->StaticDuplicateWithNewMergeId(Child.Get());
		Child->AddRenderer(Local, ChildVersion.Version);
		TestFalse(TEXT("Copy has a local merge identity"), HasBaseRenderer(ChildVersion, Local));
		TestTrue(TEXT("Local renderer can cross an inherited position"), MoveRenderer(ChildVersion, Local, 0));
		TestEqual(TEXT("Local copy moved"), ChildVersion.GetEmitterData()->GetRenderers()[0], Local);
	});

	for (bool bProcessingOnly : {false, true})
	{
		It(bProcessingOnly ? TEXT("Processing stack preserves inherited reorder and copy") : TEXT("Normal stack rejects inherited reorder and permits copy"), [this, bProcessingOnly]()
		{
			bUseStateless = false;
			AddRenderer();
			AddRenderer();
			AddRenderer();
			CreateView(bProcessingOnly, true);
			TArray<UNiagaraStackRendererItem*> Items = RendererItems();
			if (!TestEqual(TEXT("Three inherited entries"), Items.Num(), 3))
			{
				return;
			}
			TestTrue(TEXT("Asset identity remains inherited"), HasBaseRenderer(Versioned, OriginalOrder[1]));
			TestEqual(TEXT("Up eligibility follows processing mode"), Items[1]->CanMoveRendererUp(), bProcessingOnly);
			TestEqual(TEXT("Down eligibility follows processing mode"), Items[1]->CanMoveRendererDown(), bProcessingOnly);
			Items[1]->MoveRendererUp();
			TestEqual(TEXT("Up applies only in processing mode"), Renderers()[bProcessingOnly ? 0 : 1], OriginalOrder[1]);
			Items = RendererItems();
			Items[bProcessingOnly ? 0 : 1]->MoveRendererDown();
			TestEqual(TEXT("Down restores order in processing mode"), Renderers(), OriginalOrder);
			TestEqual(TEXT("Commands have one event per actual move"), Notifications, bProcessingOnly ? 2 : 0);

			Items = RendererItems();
			const TSharedRef<FNiagaraStackEntryDragDropOp> Drag = MakeShared<FNiagaraStackEntryDragDropOp>(TArray<UNiagaraStackEntry*>({Items[2]}));
			const UNiagaraStackEntry::FDropRequest MoveRequest(Drag, EItemDropZone::AboveItem,
				UNiagaraStackEntry::EDragOptions::None, UNiagaraStackEntry::EDropOptions::None);
			const TOptional<UNiagaraStackEntry::FDropRequestResponse> MoveResult = Items[0]->Drop(MoveRequest);
			TestEqual(TEXT("Inherited drag follows processing mode"), MoveResult.IsSet() && MoveResult->DropZone.IsSet(), bProcessingOnly);
			TestEqual(TEXT("Backward drag uses final index"), Renderers()[bProcessingOnly ? 0 : 2], OriginalOrder[2]);

			Items = RendererItems();
			UNiagaraRendererProperties* CopySource = Items[2]->GetRendererProperties();
			const TSharedRef<FNiagaraStackEntryDragDropOp> CopyDrag = MakeShared<FNiagaraStackEntryDragDropOp>(TArray<UNiagaraStackEntry*>({Items[2]}));
			const UNiagaraStackEntry::FDropRequest CopyRequest(CopyDrag, EItemDropZone::AboveItem,
				UNiagaraStackEntry::EDragOptions::Copy, UNiagaraStackEntry::EDropOptions::None);
			const TOptional<UNiagaraStackEntry::FDropRequestResponse> CopyResult = Items[0]->Drop(CopyRequest);
			TestTrue(TEXT("Inherited copy accepted"), CopyResult.IsSet() && CopyResult->DropZone.IsSet());
			if (TestEqual(TEXT("Copy adds one renderer"), Renderers().Num(), 4))
			{
				TestTrue(TEXT("Copy is a distinct object at destination"), Renderers()[0] != CopySource);
				TestTrue(TEXT("Copy has a new merge identity"), Renderers()[0]->GetMergeId() != CopySource->GetMergeId());
				TestFalse(TEXT("Copy is locally owned"), HasBaseRenderer(Versioned, Renderers()[0]));
			}
		});
	}

	It("Renderer bindings finish rebuilding before a native move returns", [this]()
	{
		bUseStateless = false;
		AddRenderer();
		AddRenderer();
		FVersionedNiagaraEmitterData* Data = Versioned.GetEmitterData();
		// This uncompiled fixture has no static binding sources; a rebuild must discard stale bindings.
		const FNiagaraVariable StaleBinding(FNiagaraTypeDefinition::GetFloatDef(), TEXT("Emitter.StaleRendererBinding"));
		Data->RendererBindings.AddParameter(StaleBinding);
		TestTrue(TEXT("Stale binding installed"), Data->RendererBindings.IndexOf(StaleBinding) != INDEX_NONE);
		TestTrue(TEXT("Move renderer"), MoveRenderer(Versioned, Data->GetRenderers()[0], 1));
		TestEqual(TEXT("Binding rebuild completed on return"), Data->RendererBindings.IndexOf(StaleBinding), INDEX_NONE);
	});

	It("Standard and stateless renderer order survives saving and reloading a system", [this]()
	{
		bUseStateless = false;
		AddRenderer();
		AddRenderer();
		AddRenderer();
		bUseStateless = true;
		CreateView(true);
		const FVersionedNiagaraEmitter StandardInstance = System->GetEmitterHandle(0).GetInstance();
		TestTrue(TEXT("Reorder standard before save"),
			MoveRenderer(StandardInstance, StandardInstance.GetEmitterData()->GetRenderers()[0], 2));
		TestTrue(TEXT("Reorder stateless before save"), Move(OriginalOrder[2], 0));
		TArray<FGuid> StandardIds;
		TArray<FGuid> StatelessIds;
		for (UNiagaraRendererProperties* Renderer : StandardInstance.GetEmitterData()->GetRenderers())
		{
			StandardIds.Add(Renderer->GetMergeId());
		}
		for (UNiagaraRendererProperties* Renderer : Renderers())
		{
			StatelessIds.Add(Renderer->GetMergeId());
		}
		Model->Cleanup();
		Model.Reset();
		System->KillAllActiveCompilations();

		const FString Suffix = FGuid::NewGuid().ToString(EGuidFormats::Digits);
		const FString MountPoint = TEXT("/RendererReorderTest_") + Suffix + TEXT("/");
		const FString Directory = FPaths::ConvertRelativePathToFull(FPaths::AutomationTransientDir() / TEXT("RendererReorder") / Suffix) + TEXT("/");
		const FString Filename = Directory + TEXT("ReorderSystem.uasset");
		IFileManager::Get().MakeDirectory(*Directory, true);
		FPackageName::RegisterMountPoint(MountPoint, Directory);
		ON_SCOPE_EXIT
		{
			FPackageName::UnRegisterMountPoint(MountPoint, Directory);
			IFileManager::Get().Delete(*Filename);
			IFileManager::Get().DeleteDirectory(*Directory);
		};
		TStrongObjectPtr<UPackage> Package(CreatePackage(*(MountPoint + TEXT("ReorderSystem"))));
		TStrongObjectPtr<UNiagaraSystem> SavedSystem(DuplicateObject<UNiagaraSystem>(System.Get(), Package.Get(), TEXT("ReorderSystem")));
		TArray<UObject*> Objects;
		GetObjectsWithOuter(Package.Get(), Objects, EGetObjectsFlags::IncludeNestedObjects);
		for (UObject* Object : Objects)
		{
			Object->ClearFlags(RF_Transient);
		}
		SavedSystem->SetFlags(RF_Public);
		FSavePackageArgs SaveArgs;
		SaveArgs.TopLevelFlags = RF_Public;
		SaveArgs.SaveFlags = SAVE_NoError;
		SaveArgs.bSlowTask = false;
		if (!TestTrue(TEXT("Save disposable system"), UPackage::SavePackage(Package.Get(), SavedSystem.Get(), *Filename, SaveArgs)))
		{
			return;
		}
		// Vacate the package name so loading cannot return the existing in-memory system.
		Package->Rename(*(TEXT("/Temp/RendererReorderSaved_") + Suffix), nullptr, REN_DontCreateRedirectors | REN_NonTransactional);
		TStrongObjectPtr<UPackage> LoadedPackage(LoadPackage(nullptr, *Filename, LOAD_None));
		UNiagaraSystem* LoadedSystem = LoadedPackage ? FindObject<UNiagaraSystem>(LoadedPackage.Get(), TEXT("ReorderSystem")) : nullptr;
		ON_SCOPE_EXIT
		{
			if (LoadedSystem)
			{
				LoadedSystem->KillAllActiveCompilations();
			}
			if (LoadedPackage)
			{
				ResetLoaders(LoadedPackage.Get());
			}
		};
		if (!TestNotNull(TEXT("Reload system from disk"), LoadedSystem))
		{
			return;
		}
		TestTrue(TEXT("Reload creates a distinct object"), LoadedSystem != SavedSystem.Get());
		if (TestEqual(TEXT("Both emitter handles survive"), LoadedSystem->GetNumEmitters(), 2))
		{
			TArray<FGuid> LoadedStandardIds;
			TArray<FGuid> LoadedStatelessIds;
			for (UNiagaraRendererProperties* Renderer : LoadedSystem->GetEmitterHandle(0).GetInstance().GetEmitterData()->GetRenderers())
			{
				LoadedStandardIds.Add(Renderer->GetMergeId());
			}
			for (UNiagaraRendererProperties* Renderer : LoadedSystem->GetEmitterHandle(1).GetStatelessEmitter()->GetRenderers())
			{
				LoadedStatelessIds.Add(Renderer->GetMergeId());
			}
			TestEqual(TEXT("Standard identity and order persist"), LoadedStandardIds, StandardIds);
			TestEqual(TEXT("Stateless identity and order persist"), LoadedStatelessIds, StatelessIds);
		}
	});
}

#endif
