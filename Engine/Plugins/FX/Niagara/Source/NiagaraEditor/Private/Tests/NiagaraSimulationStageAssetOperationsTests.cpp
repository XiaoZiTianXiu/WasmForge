// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "AssetOperations/NiagaraSimulationStageAssetOperations.h"
#include "Editor.h"
#include "Editor/TransBuffer.h"
#include "Framework/Application/SlateApplication.h"
#include "NiagaraEditorTestUtilities.h"
#include "NiagaraEmitter.h"
#include "NiagaraEmitterEditorData.h"
#include "NiagaraEmitterHandle.h"
#include "NiagaraGraph.h"
#include "NiagaraNodeOutput.h"
#include "NiagaraScript.h"
#include "NiagaraScriptMergeManager.h"
#include "NiagaraScriptSource.h"
#include "NiagaraSimulationStageBase.h"
#include "NiagaraSystem.h"
#include "ScopedTransaction.h"
#include "Subsystems/AssetEditorSubsystem.h"
#include "Toolkits/NiagaraSystemToolkit.h"
#include "UObject/StrongObjectPtr.h"
#include "ViewModels/NiagaraEmitterHandleViewModel.h"
#include "ViewModels/NiagaraEmitterViewModel.h"
#include "ViewModels/NiagaraSystemSelectionViewModel.h"
#include "ViewModels/NiagaraSystemViewModel.h"
#include "ViewModels/Stack/NiagaraStackSimulationStageGroup.h"
#include "ViewModels/Stack/NiagaraStackViewModel.h"

namespace NiagaraSimulationStageAssetOperationsTests
{

FNiagaraSystemViewModelOptions MakeOptions(bool bReadOnly = false, bool bProcessingOnly = false)
{
	FNiagaraSystemViewModelOptions Options;
	Options.bCanAutoCompile = false;
	Options.bCanSimulate = false;
	Options.bCompileForEdit = false;
	Options.bIsForDataProcessingOnly = bProcessingOnly;
	return Options;
}

int32 CountScriptParameterChanges(FNiagaraEmitterViewModel& EmitterViewModel, UNiagaraScript& Script)
{
	int32 Changes = 0;
	const FDelegateHandle Handle = EmitterViewModel.OnScriptParameterStoreChanged().AddLambda([&Changes, &Script](const FNiagaraParameterStore&, const UNiagaraScript& ChangedScript) { Changes += &ChangedScript == &Script; });
	Script.RapidIterationParameters.PostGenericEditChange();
	EmitterViewModel.OnScriptParameterStoreChanged().Remove(Handle);
	return Changes;
}

TSharedPtr<FNiagaraSystemViewModel> OpenSystemEditor(UNiagaraSystem& System)
{
	UAssetEditorSubsystem* Editors = GEditor->GetEditorSubsystem<UAssetEditorSubsystem>();
	if (!Editors->OpenEditorForAsset(&System, EToolkitMode::Standalone, nullptr, false))
	{
		return nullptr;
	}
	IAssetEditorInstance* Editor = Editors->FindEditorForAsset(&System, false);
	return Editor != nullptr ? static_cast<FNiagaraSystemToolkit*>(Editor)->GetSystemViewModel() : nullptr;
}

void TickSystemEditor(FNiagaraSystemViewModel& EditorModel)
{
	EditorModel.Tick(1.0f / 30.0f);
	if (FSlateApplication::IsInitialized())
	{
		FSlateApplication::Get().Tick();
	}
}

}

BEGIN_DEFINE_SPEC(FNiagaraSimulationStageAssetOperationsSpec, "Niagara.Editor.AssetOperations.SimulationStages",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
	TStrongObjectPtr<UNiagaraEmitter> BaseEmitter;
	TStrongObjectPtr<UNiagaraSystem> System;
	TStrongObjectPtr<UTransactor> OriginalTransactor;
	TStrongObjectPtr<UTransBuffer> Transactions;
	TSharedPtr<FNiagaraSystemViewModel> Model;
	FVersionedNiagaraEmitter Emitter;
	FGuid EmitterId;
	UNiagaraGraph* Graph = nullptr;
	UNiagaraSimulationStageBase* InheritedStage = nullptr;
	UNiagaraSimulationStageBase* FirstStage = nullptr;
	UNiagaraSimulationStageBase* SecondStage = nullptr;
	FDelegateHandle ListChangedHandle;
	int32 ListNotifications = 0;
	bool bNotificationInsideTransaction = false;
	bool bNotificationMatchesEmitter = true;

	void CreateModel(bool bReadOnly = false, bool bProcessingOnly = false);
	TArray<UNiagaraSimulationStageBase*> GetStages() const;
	bool HasStageGraph(const UNiagaraSimulationStageBase& Stage) const;
	TArray<UNiagaraSimulationStageBase*> GetStackStages(UNiagaraStackViewModel* Stack = nullptr);
	UNiagaraStackSimulationStageGroup* FindStageGroup(const UNiagaraSimulationStageBase* Stage, UNiagaraStackViewModel* Stack = nullptr);
	void TestEditorInSync(const FString& What, FNiagaraSystemViewModel& EditorModel);
END_DEFINE_SPEC(FNiagaraSimulationStageAssetOperationsSpec)

void FNiagaraSimulationStageAssetOperationsSpec::CreateModel(bool bReadOnly, bool bProcessingOnly)
{
	Model = MakeShared<FNiagaraSystemViewModel>();
	Model->Initialize(*System, NiagaraSimulationStageAssetOperationsTests::MakeOptions(bReadOnly, bProcessingOnly));
	Transactions->Reset(NSLOCTEXT("NiagaraSimulationStageAssetOperationsTests", "FixtureReady", "Simulation stage test fixture ready"));
}

TArray<UNiagaraSimulationStageBase*> FNiagaraSimulationStageAssetOperationsSpec::GetStages() const
{
	return TArray<UNiagaraSimulationStageBase*>(Emitter.GetEmitterData()->GetSimulationStages());
}

bool FNiagaraSimulationStageAssetOperationsSpec::HasStageGraph(const UNiagaraSimulationStageBase& Stage) const
{
	return Graph->FindOutputNode(ENiagaraScriptUsage::ParticleSimulationStageScript, Stage.Script->GetUsageId()) != nullptr;
}

TArray<UNiagaraSimulationStageBase*> FNiagaraSimulationStageAssetOperationsSpec::GetStackStages(UNiagaraStackViewModel* Stack)
{
	if (Stack == nullptr)
	{
		Stack = Model->GetEmitterHandleViewModelById(EmitterId)->GetEmitterStackViewModel();
	}
	TArray<UNiagaraStackSimulationStageGroup*> Groups;
	Stack->GetRootEntry()->GetUnfilteredChildrenOfType(Groups, true);
	TArray<UNiagaraSimulationStageBase*> Result;
	for (UNiagaraStackSimulationStageGroup* Group : Groups)
	{
		Result.Add(Group->GetSimulationStage());
	}
	return Result;
}

UNiagaraStackSimulationStageGroup* FNiagaraSimulationStageAssetOperationsSpec::FindStageGroup(const UNiagaraSimulationStageBase* Stage, UNiagaraStackViewModel* Stack)
{
	if (Stack == nullptr)
	{
		Stack = Model->GetEmitterHandleViewModelById(EmitterId)->GetEmitterStackViewModel();
	}
	TArray<UNiagaraStackSimulationStageGroup*> Groups;
	Stack->GetRootEntry()->GetUnfilteredChildrenOfType(Groups, true);
	for (UNiagaraStackSimulationStageGroup* Group : Groups)
	{
		if (Group->GetSimulationStage() == Stage)
		{
			return Group;
		}
	}
	AddError(TEXT("Expected simulation stage was not found in the stack"));
	return nullptr;
}

void FNiagaraSimulationStageAssetOperationsSpec::TestEditorInSync(const FString& What, FNiagaraSystemViewModel& EditorModel)
{
	NiagaraSimulationStageAssetOperationsTests::TickSystemEditor(EditorModel);
	const TArray<UNiagaraSimulationStageBase*> Stages = GetStages();
	TestTrue(FString::Printf(TEXT("%s: editor stack matches the emitter"), *What), GetStackStages(EditorModel.GetEmitterHandleViewModelById(EmitterId)->GetEmitterStackViewModel()) == Stages);
	for (UNiagaraSimulationStageBase* Shown : GetStackStages(EditorModel.GetSelectionViewModel()->GetSelectionStackViewModel()))
	{
		TestTrue(FString::Printf(TEXT("%s: selection stack shows only live stages"), *What), Stages.Contains(Shown));
	}
}

void FNiagaraSimulationStageAssetOperationsSpec::Define()
{
	using namespace UE::Niagara::AssetOperations;
	using namespace NiagaraSimulationStageAssetOperationsTests;

	BeforeEach([this]()
	{
		OriginalTransactor.Reset(GEditor->Trans.Get());
		Transactions.Reset(CastChecked<UTransBuffer>(GEditor->CreateTrans()));
		GEditor->Trans = Transactions.Get();
		BaseEmitter.Reset(FNiagaraEditorTestUtilities::CreateEmptyTestEmitter());
		AddSimulationStage(FVersionedNiagaraEmitter(BaseEmitter.Get(), BaseEmitter->GetExposedVersion().VersionGuid), UNiagaraSimulationStageGeneric::StaticClass(), INDEX_NONE, false);
		System.Reset(FNiagaraEditorTestUtilities::CreateTestSystemForEmitter(BaseEmitter.Get()));
		const FNiagaraEmitterHandle& EmitterHandle = System->GetEmitterHandles()[0];
		EmitterId = EmitterHandle.GetId();
		Emitter = EmitterHandle.GetInstance();
		Graph = CastChecked<UNiagaraScriptSource>(Emitter.GetEmitterData()->GraphSource)->NodeGraph;
		InheritedStage = GetStages()[0];
		FirstStage = AddSimulationStage(Emitter, UNiagaraSimulationStageGeneric::StaticClass(), INDEX_NONE, false);
		SecondStage = AddSimulationStage(Emitter, UNiagaraSimulationStageGeneric::StaticClass(), INDEX_NONE, false);
		Transactions->Reset(NSLOCTEXT("NiagaraSimulationStageAssetOperationsTests", "FixtureReady", "Simulation stage test fixture ready"));
		ListNotifications = 0;
		bNotificationInsideTransaction = false;
		bNotificationMatchesEmitter = true;
		ListChangedHandle = OnSimulationStageListChanged().AddLambda([this](const FVersionedNiagaraEmitter& ChangedEmitter)
		{
			++ListNotifications;
			bNotificationInsideTransaction = GEditor->IsTransactionActive();
			bNotificationMatchesEmitter &= ChangedEmitter == Emitter;
		});
	});

	AfterEach([this]()
	{
		OnSimulationStageListChanged().Remove(ListChangedHandle);
		if (Model)
		{
			Model->Cleanup();
			Model.Reset();
		}
		GEditor->GetEditorSubsystem<UAssetEditorSubsystem>()->CloseAllEditorsForAsset(System.Get());
		System->KillAllActiveCompilations();
		// The shared merge cache must not retain keys for transient fixture emitters after teardown.
		FNiagaraScriptMergeManager::Get()->ClearMergeAdapterCache();
		System.Reset();
		BaseEmitter.Reset();
		GEditor->Trans = OriginalTransactor.Get();
		Transactions.Reset();
		OriginalTransactor.Reset();
	});

	It("Fixture has an inherited stage followed by two local stages", [this]()
	{
		TestTrue(TEXT("Stage order"), GetStages() == TArray<UNiagaraSimulationStageBase*>{InheritedStage, FirstStage, SecondStage});
		TestTrue(TEXT("Base stage is inherited"), IsSimulationStageInherited(*InheritedStage));
		TestFalse(TEXT("Local stage is not inherited"), IsSimulationStageInherited(*FirstStage));
	});

	It("Native add inserts a stage with its script and output graph and remains undoable", [this]()
	{
		UNiagaraSimulationStageBase* Added = AddSimulationStage(Emitter, UNiagaraSimulationStageGeneric::StaticClass(), 1);
		if (!TestNotNull(TEXT("Native add succeeds"), Added))
		{
			return;
		}
		TestTrue(TEXT("Stage lands at the index"), GetStages() == TArray<UNiagaraSimulationStageBase*>{InheritedStage, Added, FirstStage, SecondStage});
		TestEqual(TEXT("Script usage"), Added->Script->GetUsage(), ENiagaraScriptUsage::ParticleSimulationStageScript);
		TestEqual(TEXT("Script usage id is the merge id"), Added->Script->GetUsageId(), Added->GetMergeId());
		TestTrue(TEXT("Output graph is created"), HasStageGraph(*Added));
		TestEqual(TEXT("Standalone add records one transaction"), Transactions->GetQueueLength(), 1);
		TestEqual(TEXT("Native add broadcasts once"), ListNotifications, 1);
		TestTrue(TEXT("Add broadcasts within its transaction"), bNotificationInsideTransaction);
		TestTrue(TEXT("Add identifies its emitter"), bNotificationMatchesEmitter);

		TestTrue(TEXT("Undo add succeeds"), GEditor->UndoTransaction());
		TestTrue(TEXT("Undo removes the stage"), GetStages() == TArray<UNiagaraSimulationStageBase*>{InheritedStage, FirstStage, SecondStage});
		TestTrue(TEXT("Redo add succeeds"), GEditor->RedoTransaction());
		TestTrue(TEXT("Redo restores the stage"), GetStages() == TArray<UNiagaraSimulationStageBase*>{InheritedStage, Added, FirstStage, SecondStage});
		TestNotNull(TEXT("Redo restores the script"), Added->Script.Get());
		TestTrue(TEXT("Redo restores the output graph"), HasStageGraph(*Added));
	});

	It("Native removal deletes the stage graph and restores both through undo redo", [this]()
	{
		const FGuid UsageId = FirstStage->Script->GetUsageId();
		TestTrue(TEXT("Native removal succeeds"), RemoveSimulationStage(*FirstStage));
		TestTrue(TEXT("Stage is removed"), GetStages() == TArray<UNiagaraSimulationStageBase*>{InheritedStage, SecondStage});
		TestNull(TEXT("Stage graph is removed"), Graph->FindOutputNode(ENiagaraScriptUsage::ParticleSimulationStageScript, UsageId));
		TestTrue(TEXT("Other stage graph is preserved"), HasStageGraph(*SecondStage));
		TestEqual(TEXT("Standalone removal records one transaction"), Transactions->GetQueueLength(), 1);
		TestEqual(TEXT("Native removal broadcasts once"), ListNotifications, 1);
		TestTrue(TEXT("Removal broadcasts within its transaction"), bNotificationInsideTransaction);
		TestTrue(TEXT("Removal identifies its emitter"), bNotificationMatchesEmitter);

		TestTrue(TEXT("Undo removal succeeds"), GEditor->UndoTransaction());
		TestTrue(TEXT("Undo restores the stage"), GetStages() == TArray<UNiagaraSimulationStageBase*>{InheritedStage, FirstStage, SecondStage});
		TestTrue(TEXT("Undo restores the stage graph"), HasStageGraph(*FirstStage));
		TestTrue(TEXT("Redo removal succeeds"), GEditor->RedoTransaction());
		TestTrue(TEXT("Redo removes the stage"), GetStages() == TArray<UNiagaraSimulationStageBase*>{InheritedStage, SecondStage});
	});

	It("Native move reorders stages and remains undoable", [this]()
	{
		TestTrue(TEXT("Native move succeeds"), MoveSimulationStage(*SecondStage, 1));
		TestTrue(TEXT("Stage is inserted before the target"), GetStages() == TArray<UNiagaraSimulationStageBase*>{InheritedStage, SecondStage, FirstStage});
		TestEqual(TEXT("Standalone move records one transaction"), Transactions->GetQueueLength(), 1);
		TestEqual(TEXT("Native move broadcasts once"), ListNotifications, 1);
		TestTrue(TEXT("Move broadcasts within its transaction"), bNotificationInsideTransaction);

		TestTrue(TEXT("Undo move succeeds"), GEditor->UndoTransaction());
		TestTrue(TEXT("Undo restores the order"), GetStages() == TArray<UNiagaraSimulationStageBase*>{InheritedStage, FirstStage, SecondStage});
		TestTrue(TEXT("Redo move succeeds"), GEditor->RedoTransaction());
		TestTrue(TEXT("Redo restores the move"), GetStages() == TArray<UNiagaraSimulationStageBase*>{InheritedStage, SecondStage, FirstStage});

		TestTrue(TEXT("Moving to the end succeeds"), MoveSimulationStage(*SecondStage, GetStages().Num()));
		TestTrue(TEXT("Stage count appends"), GetStages() == TArray<UNiagaraSimulationStageBase*>{InheritedStage, FirstStage, SecondStage});
	});

	for (bool bShouldTransact : {true, false})
	{
		It(bShouldTransact ? "Native operations join an outer transaction" : "Opted out native operations record in an outer transaction",
			[this, bShouldTransact]()
		{
			const TArray<UNiagaraSimulationStageBase*> InitialStages = GetStages();
			UNiagaraSimulationStageBase* Added = nullptr;
			{
				const FScopedTransaction Outer(NSLOCTEXT("NiagaraSimulationStageAssetOperationsTests", "GroupedEdits", "Edit simulation stages"));
				Added = AddSimulationStage(Emitter, UNiagaraSimulationStageGeneric::StaticClass(), INDEX_NONE, bShouldTransact);
				TestTrue(TEXT("Grouped move succeeds"), MoveSimulationStage(*SecondStage, 1, bShouldTransact));
				TestTrue(TEXT("Grouped removal succeeds"), RemoveSimulationStage(*FirstStage, bShouldTransact));
			}
			const TArray<UNiagaraSimulationStageBase*> EditedStages{InheritedStage, SecondStage, Added};
			TestTrue(TEXT("Grouped edits are applied"), GetStages() == EditedStages);
			TestEqual(TEXT("Every grouped edit broadcasts"), ListNotifications, 3);
			TestEqual(TEXT("All edits form one undo entry"), Transactions->GetQueueLength(), 1);
			TestTrue(TEXT("Undo grouped edits succeeds"), GEditor->UndoTransaction());
			TestTrue(TEXT("Undo restores the stages"), GetStages() == InitialStages);
			TestTrue(TEXT("Redo grouped edits succeeds"), GEditor->RedoTransaction());
			TestTrue(TEXT("Redo restores the edits"), GetStages() == EditedStages);
		});
	}

	It("Opted out direct mutations create no transaction", [this]()
	{
		UNiagaraSimulationStageBase* Added = AddSimulationStage(Emitter, UNiagaraSimulationStageGeneric::StaticClass(), INDEX_NONE, false);
		TestTrue(TEXT("Opted out move succeeds"), MoveSimulationStage(*SecondStage, 1, false));
		TestTrue(TEXT("Opted out removal succeeds"), RemoveSimulationStage(*FirstStage, false));
		TestTrue(TEXT("Mutations are applied"), GetStages() == TArray<UNiagaraSimulationStageBase*>{InheritedStage, SecondStage, Added});
		TestEqual(TEXT("No mutation creates a transaction"), Transactions->GetQueueLength(), 0);
		TestFalse(TEXT("Opted out notification stays outside a transaction"), bNotificationInsideTransaction);
	});

	It("Inherited stages and invalid requests are refused without a notification or transaction", [this]()
	{
		TestFalse(TEXT("Inherited removal is refused"), RemoveSimulationStage(*InheritedStage));
		TestFalse(TEXT("Inherited move is refused"), MoveSimulationStage(*InheritedStage, 2));
		TestFalse(TEXT("Negative move index is refused"), MoveSimulationStage(*FirstStage, -1));
		TestFalse(TEXT("Move past the end is refused"), MoveSimulationStage(*FirstStage, GetStages().Num() + 1));
		TestNull(TEXT("Abstract class is refused"), AddSimulationStage(Emitter, UNiagaraSimulationStageBase::StaticClass()));
		TestNull(TEXT("Missing class is refused"), AddSimulationStage(Emitter, nullptr));
		TestNull(TEXT("Negative add index is refused"), AddSimulationStage(Emitter, UNiagaraSimulationStageGeneric::StaticClass(), -2));
		TestNull(TEXT("Add past the end is refused"), AddSimulationStage(Emitter, UNiagaraSimulationStageGeneric::StaticClass(), GetStages().Num() + 1));
		TestTrue(TEXT("Removal of a stage succeeds once"), RemoveSimulationStage(*FirstStage, false));
		ListNotifications = 0;
		TestFalse(TEXT("Removal of a detached stage is refused"), RemoveSimulationStage(*FirstStage));
		TestFalse(TEXT("Move of a detached stage is refused"), MoveSimulationStage(*FirstStage, 0));
		TestTrue(TEXT("Stages are unchanged"), GetStages() == TArray<UNiagaraSimulationStageBase*>{InheritedStage, SecondStage});
		TestEqual(TEXT("Refusals do not broadcast"), ListNotifications, 0);
		TestEqual(TEXT("Refusals create no transaction"), Transactions->GetQueueLength(), 0);
	});

	// 5.9 has no view-model read-only policy (FNiagaraSystemViewModelOptions::bIsReadOnly and the
	// matching guards do not exist here), so only the writable case is exercised.
	for (bool bReadOnly : {false})
	{
		It(bReadOnly ? "Read only stack callers reject deletion" : "Stack deletion delegates to the operation and remains undoable",
			[this, bReadOnly]()
		{
			CreateModel(bReadOnly);
			UNiagaraStackSimulationStageGroup* Group = FindStageGroup(FirstStage);
			UNiagaraStackSimulationStageGroup* InheritedGroup = FindStageGroup(InheritedStage);
			if (!Group || !InheritedGroup)
			{
				return;
			}
			FText Message;
			TestFalse(TEXT("Inherited group cannot be deleted"), InheritedGroup->TestCanDeleteWithMessage(Message));
			Group->Delete();
			TestEqual(TEXT("Deletion respects read only policy"), GetStages().Contains(FirstStage), bReadOnly);
			TestEqual(TEXT("Deletion broadcasts once when allowed"), ListNotifications, bReadOnly ? 0 : 1);
			TestEqual(TEXT("Deletion transaction respects read only policy"), Transactions->GetQueueLength(), bReadOnly ? 0 : 1);
			if (!bReadOnly)
			{
				UNiagaraStackViewModel* Stack = Model->GetEmitterHandleViewModelById(EmitterId)->GetEmitterStackViewModel();
				Stack->Tick();
				TestTrue(TEXT("Deferred refresh finalizes the deleted group"), Group->IsFinalized());
				TestTrue(TEXT("Visible stack matches after deletion"), GetStackStages() == GetStages());
				TestTrue(TEXT("Undo caller deletion succeeds"), GEditor->UndoTransaction());
				Stack->Tick();
				TestTrue(TEXT("Undo restores the visible stage"), GetStackStages() == TArray<UNiagaraSimulationStageBase*>{InheritedStage, FirstStage, SecondStage});
			}
		});
	}

	It("Native edits update open views of the matching emitter and ignore unrelated systems", [this]()
	{
		CreateModel(true);
		TStrongObjectPtr<UNiagaraSystem> OtherSystem(FNiagaraEditorTestUtilities::CreateTestSystemForEmitter(BaseEmitter.Get()));
		TSharedRef<FNiagaraSystemViewModel> OtherModel = MakeShared<FNiagaraSystemViewModel>();
		OtherModel->Initialize(*OtherSystem, MakeOptions());
		TSharedPtr<FNiagaraEmitterHandleViewModel> HandleViewModel = Model->GetEmitterHandleViewModelById(EmitterId);
		UNiagaraStackViewModel* Stack = HandleViewModel->GetEmitterStackViewModel();
		UNiagaraStackViewModel* OtherStack = OtherModel->GetEmitterHandleViewModels()[0]->GetEmitterStackViewModel();
		FNiagaraEmitterViewModel& EmitterViewModel = HandleViewModel->GetEmitterViewModel().Get();
		int32 Refreshes = 0;
		int32 OtherRefreshes = 0;
		const FDelegateHandle Handle = Stack->GetRootEntry()->OnRequestFullRefreshDeferred().AddLambda([&Refreshes]() { ++Refreshes; });
		const FDelegateHandle OtherHandle = OtherStack->GetRootEntry()->OnRequestFullRefreshDeferred().AddLambda([&OtherRefreshes]() { ++OtherRefreshes; });

		UNiagaraSimulationStageBase* Added = AddSimulationStage(Emitter, UNiagaraSimulationStageGeneric::StaticClass());
		TestTrue(TEXT("Add requests a refresh of the matching view"), Refreshes > 0);
		TestEqual(TEXT("Emitter view forwards the added script's changes"), CountScriptParameterChanges(EmitterViewModel, *Added->Script), 1);
		Stack->Tick();
		TestTrue(TEXT("Visible stack shows the added stage"), GetStackStages() == GetStages());

		const int32 RefreshesBeforeMove = Refreshes;
		TestTrue(TEXT("Move with live views succeeds"), MoveSimulationStage(*Added, 0));
		TestTrue(TEXT("Move requests a refresh of the matching view"), Refreshes > RefreshesBeforeMove);
		Stack->Tick();
		TestTrue(TEXT("Visible stack shows the new order"), GetStackStages() == GetStages());

		const int32 RefreshesBeforeRemoval = Refreshes;
		TestTrue(TEXT("Removal with live views succeeds"), RemoveSimulationStage(*FirstStage));
		TestTrue(TEXT("Removal requests a refresh of the matching view"), Refreshes > RefreshesBeforeRemoval);
		TestEqual(TEXT("Emitter view stops forwarding the removed script's changes"), CountScriptParameterChanges(EmitterViewModel, *FirstStage->Script), 0);
		TestEqual(TEXT("Emitter view still forwards a remaining script's changes once"), CountScriptParameterChanges(EmitterViewModel, *SecondStage->Script), 1);
		Stack->Tick();
		TestTrue(TEXT("Visible stack drops the removed stage"), GetStackStages() == GetStages());
		TestEqual(TEXT("Unrelated system view requests no refresh"), OtherRefreshes, 0);
		TestEqual(TEXT("Each edit broadcasts once"), ListNotifications, 3);

		Stack->GetRootEntry()->OnRequestFullRefreshDeferred().Remove(Handle);
		OtherStack->GetRootEntry()->OnRequestFullRefreshDeferred().Remove(OtherHandle);
		TestTrue(TEXT("Undo removal with live views succeeds"), GEditor->UndoTransaction());
		Stack->Tick();
		TestTrue(TEXT("Undo restores the visible stage"), GetStackStages().Contains(FirstStage));
		TestEqual(TEXT("Emitter view forwards the restored script's changes once"), CountScriptParameterChanges(EmitterViewModel, *FirstStage->Script), 1);
		OtherModel->Cleanup();
		OtherSystem->KillAllActiveCompilations();
	});

	It("Cleaned views unbind and ignore later edits", [this]()
	{
		CreateModel();
		TSharedPtr<FNiagaraEmitterHandleViewModel> HandleViewModel = Model->GetEmitterHandleViewModelById(EmitterId);
		TSharedRef<FNiagaraEmitterViewModel> EmitterViewModel = HandleViewModel->GetEmitterViewModel();
		TStrongObjectPtr<UNiagaraStackEntry> Root(HandleViewModel->GetEmitterStackViewModel()->GetRootEntry());
		TestTrue(TEXT("Open root is bound"), OnSimulationStageListChanged().IsBoundToObject(Root.Get()));
		TestTrue(TEXT("Open emitter view is bound"), OnSimulationStageListChanged().IsBoundToObject(&EmitterViewModel.Get()));
		HandleViewModel.Reset();
		Model->Cleanup();
		Model.Reset();
		TestTrue(TEXT("Owner cleanup finalizes the root"), Root->IsFinalized());
		TestFalse(TEXT("Finalized root unbinds"), OnSimulationStageListChanged().IsBoundToObject(Root.Get()));
		TestFalse(TEXT("Cleaned emitter view unbinds"), OnSimulationStageListChanged().IsBoundToObject(&EmitterViewModel.Get()));
		int32 Refreshes = 0;
		const FDelegateHandle Handle = Root->OnRequestFullRefreshDeferred().AddLambda([&Refreshes]() { ++Refreshes; });
		TestNotNull(TEXT("Add succeeds after view cleanup"), AddSimulationStage(Emitter, UNiagaraSimulationStageGeneric::StaticClass()));
		TestEqual(TEXT("Finalized root receives no operation callback"), Refreshes, 0);
		Root->OnRequestFullRefreshDeferred().Remove(Handle);
	});

	for (bool bProcessingOnly : {false, true})
	{
		It(bProcessingOnly ? "Data processing views list stages of summary view emitters and refresh without a tick" : "Displayed views keep hiding stages of summary view emitters",
			[this, bProcessingOnly]()
		{
			UNiagaraEmitterEditorData* EditorData = CastChecked<UNiagaraEmitterEditorData>(Emitter.GetEmitterData()->GetEditorData());
			EditorData->SetShowSummaryView(true);
			CreateModel(false, bProcessingOnly);
			const TArray<UNiagaraSimulationStageBase*> Expected = bProcessingOnly ? GetStages() : TArray<UNiagaraSimulationStageBase*>();
			TestTrue(TEXT("Stack stage groups follow the view kind"), GetStackStages() == Expected);
			if (bProcessingOnly)
			{
				UNiagaraSimulationStageBase* Added = AddSimulationStage(Emitter, UNiagaraSimulationStageGeneric::StaticClass());
				TestTrue(TEXT("Data processing view shows an added stage without a tick"), GetStackStages().Contains(Added));
			}
		});
	}

	It("Native and stack edits with the system editor open keep its stacks in sync through undo redo", [this]()
	{
		TSharedPtr<FNiagaraSystemViewModel> EditorModel = OpenSystemEditor(*System);
		if (!TestTrue(TEXT("System editor opens"), EditorModel.IsValid()))
		{
			return;
		}
		UNiagaraStackViewModel* EditorStack = EditorModel->GetEmitterHandleViewModelById(EmitterId)->GetEmitterStackViewModel();
		UNiagaraStackSimulationStageGroup* SelectedGroup = FindStageGroup(FirstStage, EditorStack);
		if (!SelectedGroup)
		{
			return;
		}
		EditorModel->GetSelectionViewModel()->UpdateSelectedEntries({SelectedGroup}, {}, true);
		TestEditorInSync(TEXT("Opened"), *EditorModel);
		Transactions->Reset(NSLOCTEXT("NiagaraSimulationStageAssetOperationsTests", "EditorReady", "Simulation stage editor ready"));

		UNiagaraSimulationStageBase* Added = AddSimulationStage(Emitter, UNiagaraSimulationStageGeneric::StaticClass(), 1);
		TestEditorInSync(TEXT("Add"), *EditorModel);
		TestTrue(TEXT("Move with the editor open succeeds"), MoveSimulationStage(*Added, 0));
		TestEditorInSync(TEXT("Move"), *EditorModel);
		TestTrue(TEXT("Removing the selected stage succeeds"), RemoveSimulationStage(*FirstStage));
		TestEditorInSync(TEXT("Remove selected"), *EditorModel);
		TestFalse(TEXT("Removed stage leaves the selection stack"), GetStackStages(EditorModel->GetSelectionViewModel()->GetSelectionStackViewModel()).Contains(FirstStage));
		if (UNiagaraStackSimulationStageGroup* SecondGroup = FindStageGroup(SecondStage, EditorStack))
		{
			SecondGroup->Delete();
		}
		TestEditorInSync(TEXT("Stack delete"), *EditorModel);
		TestTrue(TEXT("Edits are applied"), GetStages() == TArray<UNiagaraSimulationStageBase*>{Added, InheritedStage});
		TestEqual(TEXT("Each edit records one transaction"), Transactions->GetQueueLength(), 4);

		for (int32 Step = 0; Step < 4; ++Step)
		{
			TestTrue(TEXT("Undo with the editor open succeeds"), GEditor->UndoTransaction());
			TestEditorInSync(FString::Printf(TEXT("Undo %d"), Step), *EditorModel);
		}
		TestTrue(TEXT("Undo restores the stages"), GetStages() == TArray<UNiagaraSimulationStageBase*>{InheritedStage, FirstStage, SecondStage});
		for (int32 Step = 0; Step < 4; ++Step)
		{
			TestTrue(TEXT("Redo with the editor open succeeds"), GEditor->RedoTransaction());
			TestEditorInSync(FString::Printf(TEXT("Redo %d"), Step), *EditorModel);
		}
		TestTrue(TEXT("Redo restores the edits"), GetStages() == TArray<UNiagaraSimulationStageBase*>{Added, InheritedStage});

		GEditor->GetEditorSubsystem<UAssetEditorSubsystem>()->CloseAllEditorsForAsset(System.Get());
		EditorModel.Reset();
		TestNotNull(TEXT("Add after the editor closes succeeds"), AddSimulationStage(Emitter, UNiagaraSimulationStageGeneric::StaticClass()));
	});

	It("Edits with only an unrelated system editor open leave it untouched", [this]()
	{
		TStrongObjectPtr<UNiagaraSystem> OtherSystem(FNiagaraEditorTestUtilities::CreateTestSystemForEmitter(BaseEmitter.Get()));
		ON_SCOPE_EXIT
		{
			GEditor->GetEditorSubsystem<UAssetEditorSubsystem>()->CloseAllEditorsForAsset(OtherSystem.Get());
			OtherSystem->KillAllActiveCompilations();
		};
		TSharedPtr<FNiagaraSystemViewModel> OtherModel = OpenSystemEditor(*OtherSystem);
		if (!TestTrue(TEXT("Unrelated system editor opens"), OtherModel.IsValid()))
		{
			return;
		}
		UNiagaraStackViewModel* OtherStack = OtherModel->GetEmitterHandleViewModels()[0]->GetEmitterStackViewModel();
		TickSystemEditor(*OtherModel);
		const TArray<UNiagaraSimulationStageBase*> OtherStages = GetStackStages(OtherStack);
		Transactions->Reset(NSLOCTEXT("NiagaraSimulationStageAssetOperationsTests", "EditorReady", "Simulation stage editor ready"));

		UNiagaraSimulationStageBase* Added = AddSimulationStage(Emitter, UNiagaraSimulationStageGeneric::StaticClass(), 1);
		TickSystemEditor(*OtherModel);
		TestTrue(TEXT("Move succeeds"), MoveSimulationStage(*Added, 0));
		TickSystemEditor(*OtherModel);
		TestTrue(TEXT("Removal succeeds"), RemoveSimulationStage(*FirstStage));
		TickSystemEditor(*OtherModel);
		TestTrue(TEXT("Unrelated editor stack is unchanged"), GetStackStages(OtherStack) == OtherStages);
		for (int32 Step = 0; Step < 3; ++Step)
		{
			TestTrue(TEXT("Undo succeeds"), GEditor->UndoTransaction());
			TickSystemEditor(*OtherModel);
		}
		TestTrue(TEXT("Undo restores the stages"), GetStages() == TArray<UNiagaraSimulationStageBase*>{InheritedStage, FirstStage, SecondStage});
		TestTrue(TEXT("Unrelated editor stack is still unchanged"), GetStackStages(OtherStack) == OtherStages);
	});
}

#endif
