// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "AssetOperations/NiagaraSystemAssetOperations.h"
#include "EdGraph/EdGraph.h"
#include "Editor.h"
#include "Editor/TransBuffer.h"
#include "NiagaraEditorTestUtilities.h"
#include "NiagaraEditorUtilities.h"
#include "NiagaraEmitter.h"
#include "NiagaraEmitterHandle.h"
#include "NiagaraGraph.h"
#include "NiagaraNodeEmitter.h"
#include "NiagaraOverviewNode.h"
#include "NiagaraScript.h"
#include "NiagaraScriptSource.h"
#include "NiagaraSystem.h"
#include "NiagaraSystemEditorData.h"
#include "ScopedTransaction.h"
#include "UObject/StrongObjectPtr.h"
#include "ViewModels/NiagaraEmitterHandleViewModel.h"
#include "ViewModels/NiagaraSystemViewModel.h"

namespace NiagaraSystemEmitterOperationsTests
{
struct FNotifications
{
	int32 Properties = 0;
	int32 Names = 0;
	bool bObservedEnabled = true;
	bool bInsideTransaction = true;
};

TSharedRef<FNotifications> Observe(const TSharedRef<FNiagaraEmitterHandleViewModel>& Handle)
{
	TSharedRef<FNotifications> Notifications = MakeShared<FNotifications>();
	Handle->OnPropertyChanged().AddLambda([Notifications, WeakHandle = TWeakPtr<FNiagaraEmitterHandleViewModel>(Handle)]()
	{
		++Notifications->Properties;
		Notifications->bObservedEnabled = WeakHandle.Pin()->GetIsEnabled();
		Notifications->bInsideTransaction &= GEditor->IsTransactionActive();
	});
	Handle->OnNameChanged().AddLambda([Notifications]() { ++Notifications->Names; });
	return Notifications;
}
}

BEGIN_DEFINE_SPEC(FNiagaraSystemEmitterOperationsSpec, "System.Plugins.Niagara.Editor.AssetOperations.EmitterOperations",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
	TStrongObjectPtr<UNiagaraEmitter> Emitter;
	TStrongObjectPtr<UNiagaraSystem> System;
	TStrongObjectPtr<UTransactor> OriginalTransactor;
	TStrongObjectPtr<UTransBuffer> Transactions;
	TArray<TSharedRef<FNiagaraSystemViewModel>> Models;
	FGuid EmitterId;
	FDelegateHandle EnabledDelegateHandle;
	FDelegateHandle RenameDelegateHandle;

	TSharedRef<FNiagaraEmitterHandleViewModel> CreateView(UNiagaraSystem& InSystem)
	{
		FNiagaraSystemViewModelOptions Options;
		Options.bCanAutoCompile = false;
		Options.bCanSimulate = false;
		Options.bCompileForEdit = false;
		TSharedRef<FNiagaraSystemViewModel> Model = MakeShared<FNiagaraSystemViewModel>();
		Model->Initialize(InSystem, Options);
		Models.Add(Model);
		return Model->GetEmitterHandleViewModels()[0];
	}

	void CheckMembership(const TSet<FGuid>& ExpectedIds)
	{
		TSet<FGuid> HandleIds;
		for (const FNiagaraEmitterHandle& Handle : System->GetEmitterHandles())
		{
			HandleIds.Add(Handle.GetId());
		}
		TestTrue(TEXT("System retains the expected handle identities"), HandleIds.Includes(ExpectedIds) && HandleIds.Num() == ExpectedIds.Num());

		TArray<UNiagaraNodeEmitter*> EmitterNodes;
		CastChecked<UNiagaraScriptSource>(System->GetSystemSpawnScript()->GetLatestSource())->NodeGraph->GetNodesOfClass(EmitterNodes);
		TSet<FGuid> GraphIds;
		for (UNiagaraNodeEmitter* Node : EmitterNodes)
		{
			GraphIds.Add(Node->GetEmitterHandleId());
		}
		TestTrue(TEXT("System graph matches handle membership"), GraphIds.Includes(ExpectedIds) && GraphIds.Num() == ExpectedIds.Num());

		TSet<FGuid> OverviewIds;
		UEdGraph* Overview = CastChecked<UNiagaraSystemEditorData>(System->GetEditorData())->GetSystemOverviewGraph();
		for (UEdGraphNode* Node : Overview->Nodes)
		{
			if (UNiagaraOverviewNode* OverviewNode = Cast<UNiagaraOverviewNode>(Node))
			{
				if (OverviewNode->GetEmitterHandleGuid().IsValid())
				{
					OverviewIds.Add(OverviewNode->GetEmitterHandleGuid());
				}
			}
		}
		TestTrue(TEXT("Overview matches handle membership"), OverviewIds.Includes(ExpectedIds) && OverviewIds.Num() == ExpectedIds.Num());
	}
END_DEFINE_SPEC(FNiagaraSystemEmitterOperationsSpec)

void FNiagaraSystemEmitterOperationsSpec::Define()
{
	using namespace UE::Niagara::AssetOperations;
	using namespace NiagaraSystemEmitterOperationsTests;

	BeforeEach([this]()
	{
		OriginalTransactor.Reset(GEditor->Trans.Get());
		Transactions.Reset(CastChecked<UTransBuffer>(GEditor->CreateTrans()));
		GEditor->Trans = Transactions.Get();
		Emitter.Reset(FNiagaraEditorTestUtilities::CreateEmptyTestEmitter());
		System.Reset(FNiagaraEditorTestUtilities::CreateTestSystemForEmitter(Emitter.Get()));
		EmitterId = System->GetEmitterHandle(0).GetId();
	});

	AfterEach([this]()
	{
		OnEmitterEnabledChanged().Remove(EnabledDelegateHandle);
		EnabledDelegateHandle.Reset();
		OnEmitterRenamed().Remove(RenameDelegateHandle);
		RenameDelegateHandle.Reset();
		for (const TSharedRef<FNiagaraSystemViewModel>& Model : Models)
		{
			Model->GetSystem().KillAllActiveCompilations();
			Model->Cleanup();
		}
		Models.Empty();
		System->KillAllActiveCompilations();
		System.Reset();
		Emitter.Reset();
		GEditor->Trans = OriginalTransactor.Get();
		Transactions.Reset();
		OriginalTransactor.Reset();
	});

	It("Direct enabled-state edits without a view are undoable", [this]()
	{
		TestTrue(TEXT("Disable succeeds"), SetEmitterEnabled(*System, EmitterId, false, false));
		TestFalse(TEXT("Native handle is disabled"), System->GetEmitterHandle(0).GetIsEnabled());
		TestEqual(TEXT("One undo entry"), Transactions->GetQueueLength(), 1);
		TestTrue(TEXT("Undo succeeds"), GEditor->UndoTransaction());
		TestTrue(TEXT("Undo restores enabled state"), System->GetEmitterHandle(0).GetIsEnabled());
		TestTrue(TEXT("Redo succeeds"), GEditor->RedoTransaction());
		TestFalse(TEXT("Redo restores disabled state"), System->GetEmitterHandle(0).GetIsEnabled());
	});

	It("Only matching live views receive each enabled-state notification", [this]()
	{
		AddEmitter(*System, *Emitter, Emitter->GetExposedVersion().VersionGuid);
		TSharedRef<FNiagaraEmitterHandleViewModel> FirstHandle = CreateView(*System);
		TSharedRef<FNotifications> First = Observe(FirstHandle);
		TSharedRef<FNotifications> OtherHandle = Observe(Models[0]->GetEmitterHandleViewModels()[1]);
		TSharedRef<FNotifications> Second = Observe(CreateView(*System));
		TStrongObjectPtr<UNiagaraSystem> OtherSystem(DuplicateObject<UNiagaraSystem>(System.Get(), GetTransientPackage()));
		TestEqual(TEXT("Other system deliberately shares the handle ID"), OtherSystem->GetEmitterHandle(0).GetId(), EmitterId);
		TSharedRef<FNotifications> Other = Observe(CreateView(*OtherSystem));

		TestTrue(TEXT("Direct disable succeeds"), SetEmitterEnabled(*System, EmitterId, false, false));
		TestEqual(TEXT("First view notified once"), First->Properties, 1);
		TestEqual(TEXT("Second view notified once"), Second->Properties, 1);
		TestFalse(TEXT("Listener observes the changed state"), First->bObservedEnabled);
		TestTrue(TEXT("Notification is inside the transaction"), First->bInsideTransaction);
		TestTrue(TEXT("Editor enable succeeds"), FirstHandle->SetIsEnabled(true, false));
		TestEqual(TEXT("Editor caller does not duplicate the event"), First->Properties, 2);
		TestEqual(TEXT("Other matching view observes editor change"), Second->Properties, 2);

		FirstHandle->Reset();
		SetEmitterEnabled(*System, EmitterId, false, false);
		TestEqual(TEXT("Reset view is detached"), First->Properties, 2);
		FirstHandle->Initialize(Models[0], 0, {});
		FirstHandle->Initialize(Models[0], 0, {});
		SetEmitterEnabled(*System, EmitterId, true, false);
		TestEqual(TEXT("Repeated initialize installs one listener"), First->Properties, 3);
		Models[0]->Cleanup();
		Models.RemoveAt(0);
		SetEmitterEnabled(*System, EmitterId, false, false);
		TestEqual(TEXT("Cleaned up view receives no event"), First->Properties, 3);
		TestEqual(TEXT("Remaining live view receives all five changes"), Second->Properties, 5);
		TestEqual(TEXT("Other handle is excluded"), OtherHandle->Properties, 0);
		TestEqual(TEXT("Other system is excluded"), Other->Properties, 0);
		TestEqual(TEXT("Enabled changes do not notify a rename"), First->Names, 0);
	});

	It("Rejected enabled-state edits do not transact or notify", [this]()
	{
		TSharedRef<int32> Count = MakeShared<int32>(0);
		EnabledDelegateHandle = OnEmitterEnabledChanged().AddLambda([Count](UNiagaraSystem&, FGuid) { ++*Count; });
		const struct FRejectedEdit
		{
			const TCHAR* Description;
			FGuid Target;
		} Cases[] = {
			{ TEXT("Unchanged enabled state is rejected"), EmitterId },
			{ TEXT("Missing emitter is rejected"), FGuid::NewGuid() }
		};
		for (const FRejectedEdit& Case : Cases)
		{
			TestFalse(Case.Description, SetEmitterEnabled(*System, Case.Target, true, false));
		}
		TestEqual(TEXT("No undo entries"), Transactions->GetQueueLength(), 0);
		TestEqual(TEXT("No notifications"), *Count, 0);
		TestTrue(TEXT("Existing handle remains enabled"), System->GetEmitterHandle(0).GetIsEnabled());
	});

	It("Native add and remove each own a transaction by default", [this]()
	{
		const FGuid AddedId = AddEmitter(*System, *Emitter, Emitter->GetExposedVersion().VersionGuid);
		CheckMembership({EmitterId, AddedId});
		TestEqual(TEXT("Direct add creates one undo entry"), Transactions->GetQueueLength(), 1);
		DeleteEmitters(*System, {EmitterId});
		CheckMembership({AddedId});
		TestEqual(TEXT("Direct removal creates a second undo entry"), Transactions->GetQueueLength(), 2);

		TestTrue(TEXT("Undo removal succeeds"), GEditor->UndoTransaction());
		CheckMembership({EmitterId, AddedId});
		TestTrue(TEXT("Undo add succeeds"), GEditor->UndoTransaction());
		CheckMembership({EmitterId});
		TestTrue(TEXT("Redo add succeeds"), GEditor->RedoTransaction());
		CheckMembership({EmitterId, AddedId});
		TestTrue(TEXT("Redo removal succeeds"), GEditor->RedoTransaction());
		CheckMembership({AddedId});
	});

	for (bool bCreateCopy : {true, false})
	{
		It(bCreateCopy ? "Placeholder emitter copies are undoable" : "Placeholder direct emitter additions are undoable", [this, bCreateCopy]()
		{
			DeleteEmitters(*System, {EmitterId}, false);
			CastChecked<UNiagaraSystemEditorData>(System->GetEditorData())->SetOwningSystemIsPlaceholder(true, *System);

			const FGuid AddedId = AddEmitter(*System, *Emitter, Emitter->GetExposedVersion().VersionGuid, bCreateCopy);
			CheckMembership({AddedId});
			TestEqual(TEXT("Placeholder add creates one undo entry"), Transactions->GetQueueLength(), 1);
			TestTrue(TEXT("Undo placeholder add succeeds"), GEditor->UndoTransaction());
			CheckMembership({});
			TestTrue(TEXT("Redo placeholder add succeeds"), GEditor->RedoTransaction());
			CheckMembership({AddedId});
		});
	}

	It("Transaction opt out preserves edits and notifications without creating undo entries", [this]()
	{
		TSharedRef<FNotifications> Notifications = MakeShared<FNotifications>();
		Notifications->bInsideTransaction = false;
		RenameDelegateHandle = OnEmitterRenamed().AddLambda([Notifications](UNiagaraSystem&, FGuid)
		{
			++Notifications->Names;
			Notifications->bInsideTransaction |= GEditor->IsTransactionActive();
		});
		EnabledDelegateHandle = OnEmitterEnabledChanged().AddLambda([Notifications](UNiagaraSystem&, FGuid)
		{
			++Notifications->Properties;
			Notifications->bInsideTransaction |= GEditor->IsTransactionActive();
		});

		const FGuid Version = Emitter->GetExposedVersion().VersionGuid;
		const FGuid LegacyAddedId = FNiagaraEditorUtilities::AddEmitterToSystem(*System, *Emitter, Version);
		TestEqual(TEXT("Legacy utility leaves transaction creation to its caller"), Transactions->GetQueueLength(), 0);
		const FGuid AddedId = AddEmitter(*System, *Emitter, Version, true, false);
		CheckMembership({EmitterId, LegacyAddedId, AddedId});
		TestEqual(TEXT("Opted out add creates no undo entry"), Transactions->GetQueueLength(), 0);
		TestTrue(TEXT("Opted out rename succeeds"), RenameEmitter(*System, AddedId, TEXT("Unrecorded"), false));
		TestEqual(TEXT("Opted out rename changes the asset"), System->GetEmitterHandle(2).GetName(), FName(TEXT("Unrecorded")));
		TestEqual(TEXT("Opted out rename creates no undo entry"), Transactions->GetQueueLength(), 0);
		TestTrue(TEXT("Opted out disable succeeds"), SetEmitterEnabled(*System, AddedId, false, false, false));
		TestFalse(TEXT("Opted out disable changes the asset"), System->GetEmitterHandle(2).GetIsEnabled());
		TestEqual(TEXT("Opted out disable creates no undo entry"), Transactions->GetQueueLength(), 0);
		DeleteEmitters(*System, {LegacyAddedId, AddedId}, false);
		CheckMembership({EmitterId});
		TestEqual(TEXT("Opted out removal creates no undo entry"), Transactions->GetQueueLength(), 0);
		TestEqual(TEXT("Rename still notifies once"), Notifications->Names, 1);
		TestEqual(TEXT("Enabled state still notifies once"), Notifications->Properties, 1);
		TestFalse(TEXT("Notifications do not require an active transaction"), Notifications->bInsideTransaction);
	});

	for (bool bShouldTransact : {true, false})
	{
		It(bShouldTransact ? "Native edits join the caller transaction" : "Opted out native edits still record in the caller transaction", [this, bShouldTransact]()
		{
			const FGuid Version = Emitter->GetExposedVersion().VersionGuid;
			FGuid AddedId;
			{
				FScopedTransaction Outer(NSLOCTEXT("NiagaraSystemEmitterOperationsTests", "ReplaceEmitter", "Replace emitter"));
				AddedId = AddEmitter(*System, *Emitter, Version, true, bShouldTransact);
				CheckMembership({EmitterId, AddedId});
				TestEqual(TEXT("Requested emitter version is retained"), System->GetEmitterHandle(1).GetInstance().Version, Version);
				TestNotEqual(TEXT("Added handle receives a distinct identity"), AddedId, EmitterId);
				TestNotEqual(TEXT("Added emitter name is unique"), System->GetEmitterHandle(1).GetName(), System->GetEmitterHandle(0).GetName());
				TestTrue(TEXT("Added emitter can be renamed"), RenameEmitter(*System, AddedId, TEXT("Replacement"), bShouldTransact));
				TestTrue(TEXT("Added emitter can be disabled"), SetEmitterEnabled(*System, AddedId, false, false, bShouldTransact));
				DeleteEmitters(*System, {EmitterId}, bShouldTransact);
				CheckMembership({AddedId});
			}
			TestEqual(TEXT("Outer scope groups native operations"), Transactions->GetQueueLength(), 1);
			TestTrue(TEXT("Undo succeeds without a view"), GEditor->UndoTransaction());
			CheckMembership({EmitterId});
			TestTrue(TEXT("Original emitter remains enabled"), System->GetEmitterHandle(0).GetIsEnabled());
			TestTrue(TEXT("Redo succeeds without a view"), GEditor->RedoTransaction());
			CheckMembership({AddedId});
			TestEqual(TEXT("Redo retains the edited name"), System->GetEmitterHandle(0).GetName(), FName(TEXT("Replacement")));
			TestFalse(TEXT("Redo retains the edited enabled state"), System->GetEmitterHandle(0).GetIsEnabled());
			TestEqual(TEXT("Redo retains the selected version"), System->GetEmitterHandle(0).GetInstance().Version, Version);
		});
	}
}

#endif
