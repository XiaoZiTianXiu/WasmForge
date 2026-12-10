// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "ActorPickingViewModel.h"

#include "SelectionOrderViewModel.h"
#include "Editor/Constraints/Data/Constrainable.h"
#include "Editor/Constraints/Data/ConstraintCreationMainOptionsObject.h"
#include "GameFramework/Actor.h"
#include "ScopedTransaction.h"

#define LOCTEXT_NAMESPACE "FActorPickingViewModel"

namespace UE::ControlRigEditor
{
namespace ActorPickingDetail
{
/** Builds a constrainable wrapping the whole actor (no socket), mirroring the manual picker path. */
static FControlRig_Constrainable MakeConstrainable(AActor* InActor)
{
	FControlRig_Constrainable Constrainable;
	Constrainable.SetActor(InActor);
	Constrainable.SetObject(InActor);
	Constrainable.Socket = NAME_None;
	return Constrainable;
}

/** Converts a picked (Slate-side) constrainable into the options' constrainable, preserving the component and socket. */
static FControlRig_Constrainable MakeConstrainable(const FConstrainable& InPicked)
{
	FControlRig_Constrainable Constrainable;
	Constrainable.SetActor(InPicked.Actor.Get());
	Constrainable.SetObject(InPicked.Object.Get());
	Constrainable.Socket = InPicked.Socket;
	return Constrainable;
}
}

FActorPickingViewModel::FActorPickingViewModel(
	UControlRig_ConstraintCreationMainOptionsObject* InOptions,
	const TSharedRef<FSelectionOrderViewModel>& InSelectionOrder
	)
	: Options(InOptions)
	, SelectionOrder(InSelectionOrder)
{}

void FActorPickingViewModel::PickChildrenFromSelection()
{
	UControlRig_ConstraintCreationMainOptionsObject* OptionsObject = Options.Get();
	if (!OptionsObject)
	{
		return;
	}

	const TArray<AActor*> Selection = SelectionOrder->ResolveSelectionOrder();

	// A single selected actor may first be refined to a socket; SetSingleChildFromPick applies the result.
	if (Selection.Num() == 1)
	{
		FRequestPickSocketArgs Args;
		Args.Actor = Selection[0];
		Args.OnPicked = FOnConstrainableChanged::CreateRaw(this, &FActorPickingViewModel::SetSingleChildFromPick);
		OnRequestPickSocketDelegate.Broadcast(Args);
		return;
	}

	const FScopedTransaction Transaction(LOCTEXT("PickChildrenFromSelection", "Pick constraint children from selection"));
	OptionsObject->Modify();

	TArray<FControlRig_Constrainable> Children;
	Children.Reserve(Selection.Num());
	for (AActor* Actor : Selection)
	{
		Children.Add(ActorPickingDetail::MakeConstrainable(Actor));
	}
	OptionsObject->SetChildren(MoveTemp(Children));
}

void FActorPickingViewModel::PickParentFromSelection()
{
	UControlRig_ConstraintCreationMainOptionsObject* OptionsObject = Options.Get();
	if (!OptionsObject)
	{
		return;
	}

	// The parent is the last thing selected; clear it when nothing constrainable is selected.
	AActor* LastSelected = SelectionOrder->ResolveLastSelectedActor();
	if (!LastSelected)
	{
		const FScopedTransaction Transaction(LOCTEXT("ClearParentFromSelection", "Clear constraint parent"));
		OptionsObject->Modify();
		OptionsObject->SetParent(FControlRig_Constrainable());
		return;
	}

	// Refine the actor with a socket (if it has any) before setting it as the parent; SetParentFromPick applies the result.
	FRequestPickSocketArgs Args;
	Args.Actor = LastSelected;
	Args.OnPicked = FOnConstrainableChanged::CreateRaw(this, &FActorPickingViewModel::SetParentFromPick);
	OnRequestPickSocketDelegate.Broadcast(Args);
}

void FActorPickingViewModel::SetParentFromPick(const FConstrainable& InPicked)
{
	UControlRig_ConstraintCreationMainOptionsObject* OptionsObject = Options.Get();
	if (!OptionsObject)
	{
		return;
	}

	const FScopedTransaction Transaction(LOCTEXT("PickParentFromSelection", "Pick constraint parent from selection"));
	OptionsObject->Modify();
	OptionsObject->SetParent(ActorPickingDetail::MakeConstrainable(InPicked));
}

void FActorPickingViewModel::SetSingleChildFromPick(const FConstrainable& InPicked)
{
	UControlRig_ConstraintCreationMainOptionsObject* OptionsObject = Options.Get();
	if (!OptionsObject)
	{
		return;
	}

	const FScopedTransaction Transaction(LOCTEXT("PickChildrenFromSelection", "Pick constraint children from selection"));
	OptionsObject->Modify();
	OptionsObject->SetChildren({ ActorPickingDetail::MakeConstrainable(InPicked) });
}
}

#undef LOCTEXT_NAMESPACE
