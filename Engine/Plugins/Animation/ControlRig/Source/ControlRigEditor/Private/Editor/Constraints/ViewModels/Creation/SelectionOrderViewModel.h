// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Array.h"
#include "Delegates/Delegate.h"
#include "Delegates/IDelegateInstance.h"
#include "Templates/SharedPointer.h"
#include "Templates/UnrealTemplate.h"
#include "UObject/WeakObjectPtr.h"

class AActor;
class UControlRig;
struct FRigControlElement;

namespace UE::ControlRigEditor
{
class FRigSelectionViewModel;

/**
 * Tracks the order in which the user selected viewport targets (control rig controls and plain actors), which the
 * level-editor selection set does not preserve.
 */
class FSelectionOrderViewModel : public FNoncopyable
{
public:

	explicit FSelectionOrderViewModel(const TSharedRef<FRigSelectionViewModel>& InSelectionViewModel);
	~FSelectionOrderViewModel();

	/** @return The currently selected, still-live constrainable actors, in the order they were selected. */
	TArray<AActor*> ResolveSelectionOrder() const;

	/** @return The most recently selected live constrainable actor, or nullptr when there is none. */
	AActor* ResolveLastSelectedActor() const;

	/** Broadcast (at begin-frame) after the tracked selection order changes. */
	FSimpleMulticastDelegate& OnSelectionOrderChanged() { return OnSelectionOrderChangedDelegate; }

private:

	/** The control selection this listens to. Control rig controls are not in the level editor's actor selection. */
	const TSharedRef<FRigSelectionViewModel> SelectionViewModel;

	/** Subscription to the level editor's actor selection changes (non control rig actors). */
	FDelegateHandle ActorSelectionChangedHandle;

	/** True while an update has been deferred to the next begin-frame. */
	bool bUpdateRequested = false;

	/** Every selected actor in selection order (unfiltered; the Resolve* accessors apply the constrainable filter). */
	TArray<TWeakObjectPtr<AActor>> SelectionOrder;

	/** Broadcast after SelectionOrder changes. */
	FSimpleMulticastDelegate OnSelectionOrderChangedDelegate;

	/** Reacts to a control rig control being (de)selected. */
	void OnControlSelected(UControlRig* InControlRig, FRigControlElement* InControlElement, bool bInSelected);
	/** Reacts to the viewport actor selection changing (non control rig actors). */
	void OnActorSelectionChanged(const TArray<UObject*>& InNewSelection, bool bForceRefresh);

	/**
	 * Requests that the tracked order be re-synced at the start of the next frame. The selection broadcast (and control
	 * shape actor selection) is only fully committed by then, so reading it earlier would miss control selections.
	 */
	void RequestUpdateAtBeginFrame();
	/** Re-syncs the tracked order from the current selection. Bound to FCoreDelegates::OnBeginFrame. */
	void UpdateOnBeginFrame();
	/** Drops the pending begin-frame update subscription, if any. */
	void CancelPendingUpdate();
};
}
