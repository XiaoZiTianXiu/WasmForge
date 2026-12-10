// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "ViewModels/NiagaraEmitterHandleViewModel.h"

#include "AssetOperations/NiagaraSystemAssetOperations.h"
#include "NiagaraTrace.h"
#include "ProfilingDebugging/CpuProfilerTrace.h"
#include "NiagaraSystem.h"
#include "NiagaraEmitterHandle.h"
#include "ViewModels/NiagaraSystemViewModel.h"
#include "ViewModels/NiagaraEmitterViewModel.h"
#include "ViewModels/Stack/NiagaraStackViewModel.h"
#include "NiagaraScriptGraphViewModel.h"
#include "NiagaraScriptSource.h"
#include "NiagaraNodeOutput.h"
#include "NiagaraScriptOutputCollectionViewModel.h"
#include "ViewModels/Stack/NiagaraStackRoot.h"
#include "ViewModels/Stack/NiagaraStackRenderItemGroup.h"
#include "ViewModels/Stack/NiagaraStackRendererItem.h"
#include "NiagaraMessages.h"
#include "ViewModels/NiagaraSystemSelectionViewModel.h"
#include "Widgets/SNiagaraDebugger.h"

#define LOCTEXT_NAMESPACE "EmitterHandleViewModel"

#if CPUPROFILERTRACE_ENABLED
UE_TRACE_EVENT_BEGIN(Cpu, NiagaraEmitterHandleViewModel_Initialize, NoSync)
	UE_TRACE_EVENT_FIELD(UE::Trace::WideString, EmitterGuid)
	UE_TRACE_EVENT_FIELD(int32, EmitterIndex)
UE_TRACE_EVENT_END()
#endif

FNiagaraEmitterHandleViewModel::FNiagaraEmitterHandleViewModel(bool bInIsForDataProcessingOnly)
	: EmitterHandleIndex(INDEX_NONE)
	, EmitterHandle(nullptr)
	, EmitterViewModel(MakeShared<FNiagaraEmitterViewModel>(bInIsForDataProcessingOnly))
	, EmitterStackViewModel(NewObject<UNiagaraStackViewModel>(GetTransientPackage()))
	, bIsRenamePending(false)
{
}

bool FNiagaraEmitterHandleViewModel::IsValid() const
{
	if(EmitterHandleIndex != INDEX_NONE && EmitterHandle != nullptr)
	{
		TSharedPtr<FNiagaraSystemViewModel> SystemViewModel = OwningSystemViewModelWeak.Pin();
		if (SystemViewModel.IsValid() && SystemViewModel->IsValid())
		{
			UNiagaraSystem& System = SystemViewModel->GetSystem();
			return EmitterHandleIndex < System.GetNumEmitters() && &System.GetEmitterHandle(EmitterHandleIndex) == EmitterHandle;
		}
	}
	return false;
}

void FNiagaraEmitterHandleViewModel::Cleanup()
{
	TRACE_CPUPROFILER_EVENT_SCOPE_ON_CHANNEL(FNiagaraEmitterHandleViewModel::Cleanup, NiagaraChannel);

	UE::Niagara::AssetOperations::OnEmitterRenamed().RemoveAll(this);
	UE::Niagara::AssetOperations::OnEmitterEnabledChanged().RemoveAll(this);
	EmitterViewModel->Cleanup();
	if (EmitterStackViewModel != nullptr)
	{
		EmitterStackViewModel->Finalize();
		EmitterStackViewModel = nullptr;
	}
}

void FNiagaraEmitterHandleViewModel::GetRendererEntries(TArray<UNiagaraStackEntry*>& InRenderingEntries)
{
	InRenderingEntries.Empty();
	UNiagaraStackRoot* StackRoot = Cast<UNiagaraStackRoot>(EmitterStackViewModel->GetRootEntry());
	if (StackRoot)
	{
		TArray<UNiagaraStackEntry*> Children;
		UNiagaraStackRenderItemGroup* RendererGroup = StackRoot->GetRenderGroup();
		if (RendererGroup != nullptr)
		{
			RendererGroup->GetUnfilteredChildren(Children);
			for (UNiagaraStackEntry* Child : Children)
			{
				if (UNiagaraStackRendererItem* RendererItem = Cast<UNiagaraStackRendererItem>(Child))
				{
					InRenderingEntries.Add(Child);
				}
			}
		}
	}
}

TSharedRef<FNiagaraSystemViewModel> FNiagaraEmitterHandleViewModel::GetOwningSystemViewModel() const
{
	TSharedPtr<FNiagaraSystemViewModel> OwningSystemViewModelPinned = OwningSystemViewModelWeak.Pin();
	checkf(OwningSystemViewModelPinned.IsValid(), TEXT("Owning system view model was destroyed before child handle view model."));
	return OwningSystemViewModelPinned.ToSharedRef();
}

FGuid FNiagaraEmitterHandleViewModel::AddMessage(UNiagaraMessageData* NewMessage, const FGuid& InNewGuid /*= FGuid()*/) const
{
	if (ensureMsgf(EmitterHandle != nullptr, TEXT("EmitterHandleViewModel had a null EmitterHandle!")))
	{
		const FGuid NewGuid = InNewGuid.IsValid() ? InNewGuid : FGuid::NewGuid();
		
		EmitterHandle->GetInstance().Emitter->GetMessageStore().AddMessage(NewGuid, NewMessage);
		return NewGuid;
	}
	return FGuid();
}

void FNiagaraEmitterHandleViewModel::RemoveMessage(const FGuid& MessageKey) const
{
	if (ensureMsgf(EmitterHandle != nullptr, TEXT("EmitterHandleViewModel had a null EmitterHandle!")))
	{
		EmitterHandle->GetInstance().Emitter->GetMessageStore().RemoveMessage(MessageKey);
	}
}

FNiagaraEmitterHandleViewModel::~FNiagaraEmitterHandleViewModel()
{
	TRACE_CPUPROFILER_EVENT_SCOPE_ON_CHANNEL(FNiagaraEmitterHandleViewModel::~FNiagaraEmitterHandleViewModel, NiagaraChannel);

	Cleanup();
}


void FNiagaraEmitterHandleViewModel::Initialize(TSharedRef<FNiagaraSystemViewModel> InOwningSystemViewModel, int32 InEmitterHandleIndex, TWeakPtr<FNiagaraEmitterInstance, ESPMode::ThreadSafe> InSimulation)
{
#if CPUPROFILERTRACE_ENABLED
	UE_TRACE_LOG_SCOPED_T(Cpu, NiagaraEmitterHandleViewModel_Initialize, CpuChannel | NiagaraChannel)
		<< NiagaraEmitterHandleViewModel_Initialize.EmitterGuid(*InOwningSystemViewModel->GetSystem().GetEmitterHandle(InEmitterHandleIndex).GetId().ToString())
		<< NiagaraEmitterHandleViewModel_Initialize.EmitterIndex(InEmitterHandleIndex);
#endif

	OwningSystemViewModelWeak = InOwningSystemViewModel;
	EmitterHandleIndex = InEmitterHandleIndex;
	EmitterHandle = &InOwningSystemViewModel->GetSystem().GetEmitterHandle(InEmitterHandleIndex);
	FVersionedNiagaraEmitter Emitter = EmitterHandle != nullptr ? EmitterHandle->GetInstance() : FVersionedNiagaraEmitter();
	EmitterViewModel->Initialize(Emitter, InSimulation);
	EmitterViewModel->OnEmitterSelectionRequested().BindSP(this, &FNiagaraEmitterHandleViewModel::RequestEmitterSelection);
	EmitterStackViewModel->InitializeWithViewModels(InOwningSystemViewModel, this->AsShared(), FNiagaraStackViewModelOptions(false, true));
	UE::Niagara::AssetOperations::OnEmitterRenamed().RemoveAll(this);
	UE::Niagara::AssetOperations::OnEmitterEnabledChanged().RemoveAll(this);
	UE::Niagara::AssetOperations::OnEmitterRenamed().AddSP(this, &FNiagaraEmitterHandleViewModel::OnSystemEmitterRenamed);
	UE::Niagara::AssetOperations::OnEmitterEnabledChanged().AddSP(this, &FNiagaraEmitterHandleViewModel::OnSystemEmitterEnabledChanged);
}

void FNiagaraEmitterHandleViewModel::Reset()
{
	TRACE_CPUPROFILER_EVENT_SCOPE_ON_CHANNEL(FNiagaraEmitterHandleViewModel::Reset, NiagaraChannel);

	UE::Niagara::AssetOperations::OnEmitterRenamed().RemoveAll(this);
	UE::Niagara::AssetOperations::OnEmitterEnabledChanged().RemoveAll(this);
	EmitterStackViewModel->Reset();
	OwningSystemViewModelWeak.Reset();
	EmitterHandleIndex = INDEX_NONE;
	EmitterHandle = nullptr;
	EmitterViewModel->OnEmitterSelectionRequested().Unbind();
	EmitterViewModel->Reset();
}

void FNiagaraEmitterHandleViewModel::AddReferencedObjects(FReferenceCollector& Collector)
{
	if (EmitterStackViewModel != nullptr)
	{
		Collector.AddReferencedObject(EmitterStackViewModel);
	}
}

void FNiagaraEmitterHandleViewModel::SetSimulation(TWeakPtr<FNiagaraEmitterInstance, ESPMode::ThreadSafe> InSimulation)
{
	EmitterViewModel->SetSimulation(InSimulation);
}

FGuid FNiagaraEmitterHandleViewModel::GetId() const
{
	if (EmitterHandle)
	{
		return EmitterHandle->GetId();
	}
	return FGuid();
}

FText FNiagaraEmitterHandleViewModel::GetErrorText() const
{
	switch (EmitterViewModel->GetLatestCompileStatus())
	{
	case ENiagaraScriptCompileStatus::NCS_Unknown:
	case ENiagaraScriptCompileStatus::NCS_BeingCreated:
		return LOCTEXT("NiagaraEmitterHandleCompileStatusUnknown", "Needs compilation & refresh.");
	case ENiagaraScriptCompileStatus::NCS_UpToDate:
		return LOCTEXT("NiagaraEmitterHandleCompileStatusUpToDate", "Compiled");
	default:
		return LOCTEXT("NiagaraEmitterHandleCompileStatusError", "Error! Needs compilation & refresh.");
	}
}

FSlateColor FNiagaraEmitterHandleViewModel::GetErrorTextColor() const
{
	switch (EmitterViewModel->GetLatestCompileStatus())
	{
	case ENiagaraScriptCompileStatus::NCS_Unknown:
	case ENiagaraScriptCompileStatus::NCS_BeingCreated:
		return FSlateColor(FLinearColor::Yellow);
	case ENiagaraScriptCompileStatus::NCS_UpToDate:
		return FSlateColor(FLinearColor::Green);
	default:
		return FSlateColor(FLinearColor::Red);
	}
}

EVisibility FNiagaraEmitterHandleViewModel::GetErrorTextVisibility() const
{
	return EmitterViewModel->GetLatestCompileStatus() != ENiagaraScriptCompileStatus::NCS_UpToDate ? EVisibility::Visible : EVisibility::Collapsed;
}

FName FNiagaraEmitterHandleViewModel::GetName() const
{
	if (EmitterHandle)
	{
		return EmitterHandle->GetName();
	}
	return FName();
}

void FNiagaraEmitterHandleViewModel::SetName(FName InName)
{
	if (EmitterHandle && EmitterHandle->GetName().IsEqual(InName, ENameCase::CaseSensitive, false))
	{
		return;
	}

	if (EmitterHandle)
	{
		UNiagaraSystem& System = GetOwningSystemViewModel()->GetSystem();
		UE::Niagara::AssetOperations::RenameEmitter(System, EmitterHandle->GetId(), InName);
	}
}

void FNiagaraEmitterHandleViewModel::OnSystemEmitterRenamed(UNiagaraSystem& System, FGuid EmitterHandleId)
{
	TSharedPtr<FNiagaraSystemViewModel> SystemViewModel = OwningSystemViewModelWeak.Pin();
	if (SystemViewModel.IsValid() && &SystemViewModel->GetSystem() == &System && IsValid() && GetId() == EmitterHandleId)
	{
		OnPropertyChangedDelegate.Broadcast();
		OnNameChangedDelegate.Broadcast();
	}
}

FText FNiagaraEmitterHandleViewModel::GetNameText() const
{
	if (EmitterHandle)
	{
		return FText::FromName(EmitterHandle->GetName());
	}
	return FText();
}

bool FNiagaraEmitterHandleViewModel::CanRenameEmitter() const
{
	return GetOwningSystemViewModel()->GetEditMode() == ENiagaraSystemViewModelEditMode::SystemAsset;
}

void FNiagaraEmitterHandleViewModel::OnNameTextComitted(const FText& InText, ETextCommit::Type CommitInfo)
{
	SetName(*InText.ToString());
}

bool FNiagaraEmitterHandleViewModel::VerifyNameTextChanged(const FText& NewText, FText& OutErrorMessage)
{
	// Committing an unchanged name is a no-op, even for a name that predates the reserved-name rule.
	const FString NewName = NewText.ToString();
	return NewName.Equals(GetName().ToString(), ESearchCase::CaseSensitive) || UE::Niagara::AssetOperations::ValidateEmitterNameString(NewName, OutErrorMessage);
}

bool FNiagaraEmitterHandleViewModel::GetIsEnabled() const
{
	if (EmitterHandle)
	{
		return EmitterHandle->GetIsEnabled();
	}
	return false;
}

bool FNiagaraEmitterHandleViewModel::SetIsEnabled(bool bInIsEnabled, bool bRequestRecompile)
{
	if (EmitterHandle)
	{
		UNiagaraSystem& System = GetOwningSystemViewModel()->GetSystem();
		return UE::Niagara::AssetOperations::SetEmitterEnabled(System, EmitterHandle->GetId(), bInIsEnabled, bRequestRecompile);
	}
	return false;
}

void FNiagaraEmitterHandleViewModel::OnSystemEmitterEnabledChanged(UNiagaraSystem& System, FGuid EmitterHandleId)
{
	TSharedPtr<FNiagaraSystemViewModel> SystemViewModel = OwningSystemViewModelWeak.Pin();
	if (SystemViewModel.IsValid() && &SystemViewModel->GetSystem() == &System && IsValid() && GetId() == EmitterHandleId)
	{
		OnPropertyChangedDelegate.Broadcast();
	}
}

bool FNiagaraEmitterHandleViewModel::GetIsIsolated() const
{
	return EmitterHandle != nullptr && EmitterHandle->IsIsolated();
}

void FNiagaraEmitterHandleViewModel::SetIsIsolated(bool bInIsIsolated)
{
	bool bWasIsolated = GetIsIsolated();
	bool bStateChanged = bWasIsolated != bInIsIsolated;

	TArray<FGuid> EmitterIds;

	if(bStateChanged)
	{		
		if(bInIsIsolated)
		{
			EmitterIds.Add(EmitterHandle->GetId());
		}

		GetOwningSystemViewModel()->IsolateEmitters(EmitterIds);
	}
}

void FNiagaraEmitterHandleViewModel::ToggleIsIsolated()
{
	GetOwningSystemViewModel()->ToggleEmitterIsolation(AsShared());
}

void FNiagaraEmitterHandleViewModel::RequestCaptureThumbnail()
{
	GetOwningSystemViewModel()->OnEmitterThumbnailRequested().ExecuteIfBound(GetEmitterHandle()->GetId());
}

ENiagaraSystemViewModelEditMode FNiagaraEmitterHandleViewModel::GetOwningSystemEditMode() const
{
	return GetOwningSystemViewModel()->GetEditMode();
}

ECheckBoxState FNiagaraEmitterHandleViewModel::GetIsEnabledCheckState() const
{
	if (EmitterHandle)
	{
		return EmitterHandle->GetIsEnabled() ? ECheckBoxState::Checked : ECheckBoxState::Unchecked;
	}
	return ECheckBoxState::Undetermined;
}

void FNiagaraEmitterHandleViewModel::OnIsEnabledCheckStateChanged(ECheckBoxState InCheckState)
{
	SetIsEnabled(InCheckState == ECheckBoxState::Checked);
}

FNiagaraEmitterHandle* FNiagaraEmitterHandleViewModel::GetEmitterHandle()
{
	return EmitterHandle;
}

TSharedRef<FNiagaraEmitterViewModel> FNiagaraEmitterHandleViewModel::GetEmitterViewModel()
{
	return EmitterViewModel;
}

UNiagaraStackViewModel* FNiagaraEmitterHandleViewModel::GetEmitterStackViewModel()
{
	return EmitterStackViewModel;
}

bool FNiagaraEmitterHandleViewModel::GetIsRenamePending() const
{
	return bIsRenamePending;
}

void FNiagaraEmitterHandleViewModel::SetIsRenamePending(bool bInIsRenamePending)
{
	bIsRenamePending = bInIsRenamePending;
}

void FNiagaraEmitterHandleViewModel::RequestEmitterSelection(bool bClearSelection)
{
	GetOwningSystemViewModel()->GetSelectionViewModel()->UpdateSelectedEntries({GetEmitterStackViewModel()->GetRootEntry()}, {}, bClearSelection);
}

void FNiagaraEmitterHandleViewModel::BeginDebugEmitter()
{

#if WITH_NIAGARA_DEBUGGER
	if (EmitterHandle)
		SNiagaraDebugger::InvokeDebugger(*EmitterHandle);
#endif
}

FNiagaraEmitterHandleViewModel::FOnPropertyChanged& FNiagaraEmitterHandleViewModel::OnPropertyChanged()
{
	return OnPropertyChangedDelegate;
}

FNiagaraEmitterHandleViewModel::FOnNameChanged& FNiagaraEmitterHandleViewModel::OnNameChanged()
{
	return OnNameChangedDelegate;
}

#undef LOCTEXT_NAMESPACE
