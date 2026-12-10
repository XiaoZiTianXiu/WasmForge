// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "ViewModels/Stack/NiagaraStackSelection.h"

#include "NiagaraTrace.h"
#include "ProfilingDebugging/CpuProfilerTrace.h"
#include "ViewModels/Stack/NiagaraStackEntry.h"
#include "ViewModels/NiagaraSystemViewModel.h"
#include "NiagaraSystemEditorData.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(NiagaraStackSelection)

void UNiagaraStackSelection::Initialize(FRequiredEntryData InRequiredEntryData)
{
	TRACE_CPUPROFILER_EVENT_SCOPE_ON_CHANNEL(UNiagaraStackSelection::Initialize, NiagaraChannel);

	Super::Initialize(InRequiredEntryData, TEXT("Selection"));
}

bool UNiagaraStackSelection::GetCanExpand() const
{
	return false;
}

bool UNiagaraStackSelection::GetShouldShowInStack() const
{
	return false;
}

void UNiagaraStackSelection::SetSelectedEntries(const TArray<UNiagaraStackEntry*>& InSelectedEntries)
{
	SelectedEntries.Empty();
	for (UNiagaraStackEntry* SelectedEntry : InSelectedEntries)
	{
		SelectedEntries.Add(SelectedEntry);
	}
	RefreshChildren();
}

void UNiagaraStackSelection::RefreshChildrenInternal(const TArray<UNiagaraStackEntry*>& CurrentChildren, TArray<UNiagaraStackEntry*>& NewChildren, TArray<FStackIssue>& NewIssues)
{
	TRACE_CPUPROFILER_EVENT_SCOPE_ON_CHANNEL(UNiagaraStackSelection::RefreshChildrenInternal, NiagaraChannel);

	for (TWeakObjectPtr<UNiagaraStackEntry> SelectedEntry : SelectedEntries)
	{
		if (SelectedEntry.IsValid() && SelectedEntry->IsFinalized() == false)
		{
			SelectedEntry->SetIsExpanded(true);
			NewChildren.Add(SelectedEntry.Get());
		}
	}
}
