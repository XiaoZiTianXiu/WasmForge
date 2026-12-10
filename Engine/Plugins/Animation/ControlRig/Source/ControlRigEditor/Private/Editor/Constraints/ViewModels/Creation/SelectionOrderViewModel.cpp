// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "SelectionOrderViewModel.h"

#include "EditMode/Models/RigSelectionViewModel.h"
#include "Editor/Constraints/ConstraintsUtils.h"
#include "GameFramework/Actor.h"
#include "LevelEditor.h"
#include "Misc/CoreDelegates.h"
#include "Modules/ModuleManager.h"

namespace UE::ControlRigEditor
{
namespace SelectionOrderDetail
{
/** Whether the actor can be used as a constraint target (mirrors the manual picker: needs a root component). */
static bool IsConstrainable(const AActor* InActor)
{
	return InActor && InActor->GetRootComponent();
}

/**
 * Updates the tracked selection order to match InCurrent: drops actors that are no longer selected (or stale) while
 * preserving the order of the rest, then appends newly-selected actors. Incremental selection (one actor per update)
 * therefore yields exact selection order; actors added within a single update keep InCurrent's order.
 */
static void UpdateSelectionOrder(TArray<TWeakObjectPtr<AActor>>& InOutOrder, const TArray<AActor*>& InCurrent)
{
	InOutOrder.RemoveAll([&InCurrent](const TWeakObjectPtr<AActor>& Tracked)
	{
		const AActor* Actor = Tracked.Get();
		return !Actor || !InCurrent.Contains(Actor);
	});

	for (AActor* Actor : InCurrent)
	{
		if (!InOutOrder.Contains(Actor))
		{
			InOutOrder.Add(Actor);
		}
	}
}
}

FSelectionOrderViewModel::FSelectionOrderViewModel(const TSharedRef<FRigSelectionViewModel>& InSelectionViewModel)
	: SelectionViewModel(InSelectionViewModel)
{
	SelectionViewModel->OnControlSelected().AddRaw(this, &FSelectionOrderViewModel::OnControlSelected);

	FLevelEditorModule& LevelEditor = FModuleManager::GetModuleChecked<FLevelEditorModule>("LevelEditor");
	ActorSelectionChangedHandle = LevelEditor.OnActorSelectionChanged().AddRaw(this, &FSelectionOrderViewModel::OnActorSelectionChanged);

	// Seed the order from any pre-existing selection so the picking shortcuts work without a fresh selection change.
	RequestUpdateAtBeginFrame();
}

FSelectionOrderViewModel::~FSelectionOrderViewModel()
{
	CancelPendingUpdate();

	SelectionViewModel->OnControlSelected().RemoveAll(this);

	if (ActorSelectionChangedHandle.IsValid())
	{
		if (FLevelEditorModule* LevelEditor = FModuleManager::GetModulePtr<FLevelEditorModule>("LevelEditor"))
		{
			LevelEditor->OnActorSelectionChanged().Remove(ActorSelectionChangedHandle);
		}
		ActorSelectionChangedHandle.Reset();
	}
}

TArray<AActor*> FSelectionOrderViewModel::ResolveSelectionOrder() const
{
	TArray<AActor*> Actors;
	Actors.Reserve(SelectionOrder.Num());
	for (const TWeakObjectPtr<AActor>& Tracked : SelectionOrder)
	{
		AActor* Actor = Tracked.Get();
		if (SelectionOrderDetail::IsConstrainable(Actor))
		{
			Actors.Add(Actor);
		}
	}
	return Actors;
}

AActor* FSelectionOrderViewModel::ResolveLastSelectedActor() const
{
	const TArray<AActor*> Order = ResolveSelectionOrder();
	return Order.IsEmpty() ? nullptr : Order.Last();
}

void FSelectionOrderViewModel::OnControlSelected(UControlRig* InControlRig, FRigControlElement* InControlElement, bool bInSelected)
{
	RequestUpdateAtBeginFrame();
}

void FSelectionOrderViewModel::OnActorSelectionChanged(const TArray<UObject*>& InNewSelection, bool bForceRefresh)
{
	RequestUpdateAtBeginFrame();
}

void FSelectionOrderViewModel::RequestUpdateAtBeginFrame()
{
	// A burst of OnControlSelected / OnActorSelectionChanged calls usually accompanies a related change, and the
	// selection is only fully committed at end of frame, so coalesce them into a single begin-frame re-sync.
	if (!bUpdateRequested)
	{
		bUpdateRequested = true;
		FCoreDelegates::OnBeginFrame.AddRaw(this, &FSelectionOrderViewModel::UpdateOnBeginFrame);
	}
}

void FSelectionOrderViewModel::UpdateOnBeginFrame()
{
	CancelPendingUpdate();

	const TArray<TWeakObjectPtr<AActor>> PreviousOrder = SelectionOrder;
	SelectionOrderDetail::UpdateSelectionOrder(SelectionOrder, ConstraintsUtils::GetCurrentSelection());

	if (SelectionOrder != PreviousOrder)
	{
		OnSelectionOrderChangedDelegate.Broadcast();
	}
}

void FSelectionOrderViewModel::CancelPendingUpdate()
{
	if (!bUpdateRequested)
	{
		return;
	}

	FCoreDelegates::OnBeginFrame.RemoveAll(this);
	bUpdateRequested = false;
}
}
