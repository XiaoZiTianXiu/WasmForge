// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "AssetOperations/NiagaraSystemAssetOperations.h"
#include "Editor.h"
#include "Editor/TransBuffer.h"
#include "NiagaraEditorTestUtilities.h"
#include "NiagaraEditorUtilities.h"
#include "NiagaraEmitter.h"
#include "NiagaraEmitterHandle.h"
#include "NiagaraSystem.h"
#include "ScopedTransaction.h"
#include "UObject/StrongObjectPtr.h"
#include "ViewModels/NiagaraEmitterHandleViewModel.h"
#include "ViewModels/NiagaraSystemViewModel.h"

namespace NiagaraSystemAssetOperationsTests
{

struct FNotifications
{
	TArray<FName> Order;
	FName ObservedName;
	bool bInsideTransaction = true;
};

TSharedRef<FNotifications> Observe(const TSharedRef<FNiagaraEmitterHandleViewModel>& Handle)
{
	TSharedRef<FNotifications> Notifications = MakeShared<FNotifications>();
	Handle->OnPropertyChanged().AddLambda([Notifications]()
	{
		Notifications->Order.Add(TEXT("Property"));
		Notifications->bInsideTransaction &= GEditor->IsTransactionActive();
	});
	Handle->OnNameChanged().AddLambda([Notifications, WeakHandle = TWeakPtr<FNiagaraEmitterHandleViewModel>(Handle)]()
	{
		Notifications->Order.Add(TEXT("Name"));
		Notifications->ObservedName = WeakHandle.Pin()->GetName();
		Notifications->bInsideTransaction &= GEditor->IsTransactionActive();
	});
	return Notifications;
}

}

BEGIN_DEFINE_SPEC(FNiagaraSystemAssetOperationsSpec, "Niagara.Editor.AssetOperations.RenameEmitter",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
	TStrongObjectPtr<UNiagaraEmitter> Emitter;
	TStrongObjectPtr<UNiagaraSystem> System;
	TStrongObjectPtr<UTransactor> OriginalTransactor;
	TStrongObjectPtr<UTransBuffer> Transactions;
	TArray<TSharedRef<FNiagaraSystemViewModel>> Models;
	FGuid EmitterId;
	FName OriginalName;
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

	void CheckNotifications(const NiagaraSystemAssetOperationsTests::FNotifications& Notifications, FName ExpectedName)
	{
		TestEqual(TEXT("Property then name notification exactly once"), Notifications.Order, TArray<FName>({TEXT("Property"), TEXT("Name")}));
		TestEqual(TEXT("Listener sees renamed handle"), Notifications.ObservedName, ExpectedName);
		TestTrue(TEXT("Notifications run inside the transaction"), Notifications.bInsideTransaction);
	}
END_DEFINE_SPEC(FNiagaraSystemAssetOperationsSpec)

void FNiagaraSystemAssetOperationsSpec::Define()
{
	using namespace UE::Niagara::AssetOperations;
	using namespace NiagaraSystemAssetOperationsTests;

	BeforeEach([this]()
	{
		// Keep editor undo callbacks while isolating history from existing editor transactions.
		OriginalTransactor.Reset(GEditor->Trans.Get());
		Transactions.Reset(CastChecked<UTransBuffer>(GEditor->CreateTrans()));
		GEditor->Trans = Transactions.Get();
		Emitter.Reset(FNiagaraEditorTestUtilities::CreateEmptyTestEmitter());
		System.Reset(FNiagaraEditorTestUtilities::CreateTestSystemForEmitter(Emitter.Get()));
		EmitterId = System->GetEmitterHandle(0).GetId();
		OriginalName = System->GetEmitterHandle(0).GetName();
	});

	AfterEach([this]()
	{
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

	It("Direct rename without a view is undoable", [this]()
	{
		TestTrue(TEXT("Direct rename succeeds"), RenameEmitter(*System, EmitterId, TEXT("Renamed")));
		TestEqual(TEXT("One undo entry"), Transactions->GetQueueLength(), 1);
		TestEqual(TEXT("Asset has the requested name"), System->GetEmitterHandle(0).GetName(), FName(TEXT("Renamed")));
		TestTrue(TEXT("Direct rename can be undone"), GEditor->UndoTransaction());
		TestEqual(TEXT("Undo restores the name"), System->GetEmitterHandle(0).GetName(), OriginalName);
		TestTrue(TEXT("Direct rename can be redone"), GEditor->RedoTransaction());
		TestEqual(TEXT("Redo restores the renamed value"), System->GetEmitterHandle(0).GetName(), FName(TEXT("Renamed")));
	});

	It("Direct rename notifies every matching view", [this]()
	{
		FNiagaraEditorUtilities::AddEmitterToSystem(*System, *Emitter, Emitter->GetExposedVersion().VersionGuid);
		FName OtherName = System->GetEmitterHandle(1).GetName();
		TSharedRef<FNotifications> First = Observe(CreateView(*System));
		TSharedRef<FNotifications> OtherHandle = Observe(Models.Last()->GetEmitterHandleViewModels()[1]);
		TSharedRef<FNotifications> Second = Observe(CreateView(*System));
		TStrongObjectPtr<UNiagaraSystem> OtherSystem(DuplicateObject<UNiagaraSystem>(System.Get(), GetTransientPackage()));
		TestEqual(TEXT("Other system deliberately shares the handle ID"), OtherSystem->GetEmitterHandle(0).GetId(), EmitterId);
		TSharedRef<FNotifications> Other = Observe(CreateView(*OtherSystem));
		TestTrue(TEXT("Direct rename succeeds"), RenameEmitter(*System, EmitterId, TEXT("Renamed")));
		CheckNotifications(*First, TEXT("Renamed"));
		CheckNotifications(*Second, TEXT("Renamed"));
		TestTrue(TEXT("Other handle receives no notification"), OtherHandle->Order.IsEmpty());
		TestEqual(TEXT("Other handle retains its name"), System->GetEmitterHandle(1).GetName(), OtherName);
		TestTrue(TEXT("Other system receives no notification"), Other->Order.IsEmpty());
		TestEqual(TEXT("Other system retains its name"), OtherSystem->GetEmitterHandle(0).GetName(), OriginalName);
	});

	It("Editor rename notifies once and supports undo redo", [this]()
	{
		TSharedRef<FNiagaraEmitterHandleViewModel> Handle = CreateView(*System);
		TSharedRef<FNotifications> Notifications = Observe(Handle);
		Handle->SetName(TEXT("Renamed"));
		CheckNotifications(*Notifications, TEXT("Renamed"));
		TestEqual(TEXT("One undo entry from editor rename"), Transactions->GetQueueLength(), 1);
		TestTrue(TEXT("Editor rename can be undone"), GEditor->UndoTransaction());
		TestEqual(TEXT("View reflects undo"), Models[0]->GetEmitterHandleViewModelById(EmitterId)->GetName(), OriginalName);
		TestTrue(TEXT("Editor rename can be redone"), GEditor->RedoTransaction());
		TestEqual(TEXT("View reflects redo"), Models[0]->GetEmitterHandleViewModelById(EmitterId)->GetName(), FName(TEXT("Renamed")));
	});

	It("Outer transaction groups multiple renames", [this]()
	{
		TSharedRef<FNiagaraEmitterHandleViewModel> Handle = CreateView(*System);
		{
			FScopedTransaction Outer(NSLOCTEXT("NiagaraSystemAssetOperationsTests", "GroupedRename", "Configure effect"));
			TestTrue(TEXT("First rename succeeds"), RenameEmitter(*System, EmitterId, TEXT("FirstName")));
			TestTrue(TEXT("Second rename succeeds"), RenameEmitter(*System, EmitterId, TEXT("FinalName")));
		}
		TestEqual(TEXT("Outer scope produces one undo entry"), Transactions->GetQueueLength(), 1);
		TestTrue(TEXT("Grouped renames can be undone"), GEditor->UndoTransaction());
		TestEqual(TEXT("One undo restores the original name"), Models[0]->GetEmitterHandleViewModelById(EmitterId)->GetName(), OriginalName);
		TestTrue(TEXT("Grouped renames can be redone"), GEditor->RedoTransaction());
		TestEqual(TEXT("One redo restores the final name"), Models[0]->GetEmitterHandleViewModelById(EmitterId)->GetName(), FName(TEXT("FinalName")));
	});

	It("Missing handles and exact names do not transact or notify", [this]()
	{
		int32 NotificationCount = 0;
		RenameDelegateHandle = OnEmitterRenamed().AddLambda([&NotificationCount](UNiagaraSystem&, FGuid) { ++NotificationCount; });
		TestFalse(TEXT("Missing handle is rejected"), RenameEmitter(*System, FGuid::NewGuid(), TEXT("Renamed")));
		TestFalse(TEXT("Exact name is rejected"), RenameEmitter(*System, EmitterId, OriginalName));
		TestEqual(TEXT("No undo entry for rejected renames"), Transactions->GetQueueLength(), 0);
		TestEqual(TEXT("No event for rejected renames"), NotificationCount, 0);
		OnEmitterRenamed().Remove(RenameDelegateHandle);
	});

	It("Reserved namespaces and empty names are refused by every requested-name operation", [this]()
	{
		int32 NotificationCount = 0;
		RenameDelegateHandle = OnEmitterRenamed().AddLambda([&NotificationCount](UNiagaraSystem&, FGuid) { ++NotificationCount; });
		const int32 NumHandles = System->GetEmitterHandles().Num();
		for (const TCHAR* Refused : {TEXT("Particles"), TEXT("particles"), TEXT("System"), TEXT("Emitter"), TEXT("User"), TEXT("StackContext"), TEXT(""), TEXT("   ")})
		{
			FText Reason;
			TestFalse(FString::Printf(TEXT("'%s' fails validation"), Refused), ValidateEmitterName(FName(Refused), Reason));
			TestFalse(FString::Printf(TEXT("'%s' gives a reason"), Refused), Reason.IsEmpty());
			TestFalse(FString::Printf(TEXT("'%s' rename is refused"), Refused), RenameEmitter(*System, EmitterId, FName(Refused)));
		}
		TestFalse(TEXT("Lightweight add refuses a reserved name"), AddStatelessEmitter(*System, TEXT("Particles")).IsValid());
		TestFalse(TEXT("Copy refuses a reserved name"), CopyEmitterHandle(*System, EmitterId, *System, TEXT("System")).IsValid());
		TestEqual(TEXT("Refused renames keep the name"), System->GetEmitterHandle(0).GetName(), OriginalName);
		TestEqual(TEXT("Refused adds add nothing"), System->GetEmitterHandles().Num(), NumHandles);
		TestEqual(TEXT("No undo entry for refused names"), Transactions->GetQueueLength(), 0);
		TestEqual(TEXT("No event for refused names"), NotificationCount, 0);
		OnEmitterRenamed().Remove(RenameDelegateHandle);

		FText Reason;
		TestTrue(TEXT("A name containing a namespace word is allowed"), ValidateEmitterName(TEXT("ParticlesTrail"), Reason));
		TestTrue(TEXT("Lightweight add with no name still uses its default"), AddStatelessEmitter(*System, NAME_None).IsValid());
	});

	It("Names picked for the caller are never reserved", [this]()
	{
		FText Reason;
		TestEqual(TEXT("Allowed names are kept"), MakeAllowedEmitterName(TEXT("Dots")), FName(TEXT("Dots")));
		TestEqual(TEXT("Reserved names are suffixed"), MakeAllowedEmitterName(TEXT("System")), FName(TEXT("System_Emitter")));
		TestTrue(TEXT("An empty name gets an allowed default"), ValidateEmitterName(MakeAllowedEmitterName(NAME_None), Reason));
		TestTrue(TEXT("A maximum-length blank name gets an allowed default"), ValidateEmitterName(MakeAllowedEmitterName(FName(*FString::ChrN(NAME_SIZE - 1, TEXT(' ')))), Reason));

		System->GetEmitterHandles()[0].SetName(TEXT("System"), *System);
		const FGuid CopiedId = CopyEmitterHandle(*System, EmitterId, *System, NAME_None);
		const FNiagaraEmitterHandle* Copied = System->GetEmitterHandles().FindByPredicate([&CopiedId](const FNiagaraEmitterHandle& Handle) { return Handle.GetId() == CopiedId; });
		TestTrue(TEXT("Copying a legacy reserved name without a request picks an allowed name"), Copied != nullptr && ValidateEmitterName(Copied->GetName(), Reason));

		TStrongObjectPtr<UNiagaraEmitter> ReservedAsset(DuplicateObject<UNiagaraEmitter>(Emitter.Get(), GetTransientPackage(), TEXT("Particles")));
		const FGuid AddedId = AddEmitter(*System, *ReservedAsset, ReservedAsset->GetExposedVersion().VersionGuid);
		const FNiagaraEmitterHandle* Added = System->GetEmitterHandles().FindByPredicate([&AddedId](const FNiagaraEmitterHandle& Handle) { return Handle.GetId() == AddedId; });
		TestTrue(TEXT("Adding an emitter asset with a reserved name picks an allowed name"), Added != nullptr && ValidateEmitterName(Added->GetName(), Reason));

		const FGuid LightweightId = AddStatelessEmitter(*System, NAME_None);
		const FNiagaraEmitterHandle* Lightweight = System->GetEmitterHandles().FindByPredicate([&LightweightId](const FNiagaraEmitterHandle& Handle) { return Handle.GetId() == LightweightId; });
		TestTrue(TEXT("A default lightweight name is allowed"), Lightweight != nullptr && ValidateEmitterName(Lightweight->GetName(), Reason));
	});

	It("The editor's name check uses the shared rule", [this]()
	{
		TSharedRef<FNiagaraEmitterHandleViewModel> Handle = CreateView(*System);
		FText Message;
		TestFalse(TEXT("UI refuses System, which its old list allowed"), Handle->VerifyNameTextChanged(FText::FromString(TEXT("System")), Message));
		TestFalse(TEXT("UI refuses an empty name"), Handle->VerifyNameTextChanged(FText::GetEmpty(), Message));
		TestTrue(TEXT("UI accepts an ordinary name"), Handle->VerifyNameTextChanged(FText::FromString(TEXT("Dots")), Message));
		TestFalse(TEXT("UI refuses text too long for a name without making one"), Handle->VerifyNameTextChanged(FText::FromString(FString::ChrN(NAME_SIZE, TEXT('a'))), Message));
		TestFalse(TEXT("Over-long text gives a reason"), Message.IsEmpty());

		System->GetEmitterHandles()[0].SetName(TEXT("System"), *System);
		TestTrue(TEXT("UI accepts committing a legacy reserved name unchanged"), Handle->VerifyNameTextChanged(FText::FromString(TEXT("System")), Message));
		TestTrue(TEXT("UI still allows renaming away from it"), Handle->VerifyNameTextChanged(FText::FromString(TEXT("Dots")), Message));
	});

	It("Native sanitization still notifies when the setter is invoked", [this]()
	{
		TSharedRef<FNiagaraEmitterHandleViewModel> Handle = CreateView(*System);
		TestTrue(TEXT("Set a name with the native replacement character"), RenameEmitter(*System, EmitterId, TEXT("With_Space")));
		TSharedRef<FNotifications> Notifications = Observe(Handle);
		TestTrue(TEXT("Sanitized no-op still invokes the setter"), RenameEmitter(*System, EmitterId, TEXT("With Space")));
		CheckNotifications(*Notifications, TEXT("With_Space"));
	});

	It("Reset and reinitialize do not duplicate listeners", [this]()
	{
		TSharedRef<FNiagaraEmitterHandleViewModel> Handle = CreateView(*System);
		TSharedRef<FNotifications> Notifications = Observe(Handle);
		Handle->Reset();
		TestTrue(TEXT("Rename while view is reset"), RenameEmitter(*System, EmitterId, TEXT("WhileReset")));
		TestTrue(TEXT("Reset view receives no notification"), Notifications->Order.IsEmpty());
		Handle->Initialize(Models[0], 0, {});
		Handle->Initialize(Models[0], 0, {});
		TestTrue(TEXT("Rename after reinitialization"), RenameEmitter(*System, EmitterId, TEXT("AfterReset")));
		CheckNotifications(*Notifications, TEXT("AfterReset"));
	});

	It("Cleaned up views receive no later rename notifications", [this]()
	{
		TSharedRef<FNiagaraEmitterHandleViewModel> Handle = CreateView(*System);
		TSharedRef<FNotifications> Notifications = Observe(Handle);
		Models[0]->Cleanup();
		Models.Empty();
		TestTrue(TEXT("Rename after view cleanup"), RenameEmitter(*System, EmitterId, TEXT("AfterCleanup")));
		TestTrue(TEXT("Retained finalized handle receives no notification"), Notifications->Order.IsEmpty());
	});
}

#endif
