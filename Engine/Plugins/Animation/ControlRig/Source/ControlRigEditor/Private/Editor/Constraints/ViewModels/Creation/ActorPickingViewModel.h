// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Editor/Constraints/Views/Picking/PickConstraintTargetWorkflow.h"
#include "Templates/SharedPointer.h"
#include "Templates/UnrealTemplate.h"
#include "UObject/WeakObjectPtr.h"

class AActor;
class UControlRig_ConstraintCreationMainOptionsObject;
struct FConstrainable;

namespace UE::ControlRigEditor
{
class FSelectionOrderViewModel;

/** Request to refine an actor into a constraint target by picking a socket on it. */
struct FRequestPickSocketArgs
{
	/** The actor to pick a socket on. */
	TWeakObjectPtr<AActor> Actor;

	/** Invoked with the picked target (the actor, its chosen component and socket). */
	FOnConstrainableChanged OnPicked;
};

DECLARE_MULTICAST_DELEGATE_OneParam(FOnRequestPickSocket, const FRequestPickSocketArgs&);

/** Fills the constraint creation options' child / parent targets from the current viewport selection. */
class FActorPickingViewModel : public FNoncopyable
{
public:

	FActorPickingViewModel(
		UControlRig_ConstraintCreationMainOptionsObject* InOptions,
		const TSharedRef<FSelectionOrderViewModel>& InSelectionOrder
		);

	/** Sets the constraint's children to the current selection; a single selected actor may first be refined to a socket. */
	void PickChildrenFromSelection();
	/** Sets the constraint's parent to the last selected actor, which may first be refined to a socket. */
	void PickParentFromSelection();

	/** Broadcast to ask the UI to open a socket chooser for an actor (see FRequestPickSocketArgs). */
	FOnRequestPickSocket& OnRequestPickSocket() { return OnRequestPickSocketDelegate; }

private:

	/** The options object whose child / parent this fills. */
	TWeakObjectPtr<UControlRig_ConstraintCreationMainOptionsObject> Options;

	/** Source of the viewport selection order, used to resolve the children and the last-selected parent. */
	const TSharedRef<FSelectionOrderViewModel> SelectionOrder;

	/** Broadcast to request a socket-picking popup; fulfilled by FSocketPickingView. */
	FOnRequestPickSocket OnRequestPickSocketDelegate;

	/** Sets the parent to the picked target (called back after a socket-pick request resolves). */
	void SetParentFromPick(const FConstrainable& InPicked);
	/** Replaces the children with the single picked target (called back after a socket-pick request resolves). */
	void SetSingleChildFromPick(const FConstrainable& InPicked);
};
}
