// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Array.h"
#include "Containers/ArrayView.h"
#include "Delegates/Delegate.h"
#include "Templates/UnrealTemplate.h"
#include "UObject/NameTypes.h"
#include "UObject/SoftObjectPath.h"
#include "UObject/WeakObjectPtr.h"

class AControlRigShapeActor;
class FControlRigEditMode;
class UControlRig;

namespace UE::ControlRigEditor
{
/** Maps a control rig shape actor that was destroyed during recreation to the actor that replaced it. */
struct FControlRigShapeActorReplaceData
{
	/** The path the shape actor had before recreation (now stale). */
	FSoftObjectPath OldShapeActorPath;

	/** The recreated shape actor for the same control, or null when the control no longer has one. */
	AControlRigShapeActor* NewShapeActor = nullptr;
};

DECLARE_MULTICAST_DELEGATE_OneParam(FOnShapeActorsReplaced, TConstArrayView<FControlRigShapeActorReplaceData>);

/**
 * Tracks a set of control rig shape actors and, when the control rig edit mode recreates them (e.g. on undo / redo,
 * which gives the actors new object paths), reports each tracked actor's replacement so observers can rebind their own
 * references to it.
 *
 * Reusable: it knows only about control rig shape actors and the edit mode, not about whoever holds references to them.
 */
class FControlRigShapeActorReplacementTracker : public FNoncopyable
{
public:

	FControlRigShapeActorReplacementTracker();
	~FControlRigShapeActorReplacementTracker();

	/** Starts tracking the given shape actors (in addition to those already tracked). */
	void AppendTrackedActors(TConstArrayView<AControlRigShapeActor*> InShapeActors);

	/** Stops tracking every actor. */
	void ClearTrackedActors();

	/** Broadcast after the edit mode recreates shape actors, once per tracked actor, with its replacement. */
	FOnShapeActorsReplaced& OnShapeActorsReplaced() { return OnShapeActorsReplacedDelegate; }

private:

	/** The context needed to re-resolve a single tracked shape actor after recreation. */
	struct FTrackedActor
	{
		FSoftObjectPath ShapeActorPath;
		TWeakObjectPtr<UControlRig> ControlRig;
		FName ControlName = NAME_None;
	};

	TArray<FTrackedActor> TrackedActors;

	FOnShapeActorsReplaced OnShapeActorsReplacedDelegate;

	/**
	 * The edit mode we are currently subscribed to for shape actor recreation, or null when not subscribed. The edit
	 * mode stops being the active mode before its exit event fires, so we cannot re-resolve it then; caching the
	 * pointer lets us unsubscribe from the exact object we subscribed to.
	 */
	FControlRigEditMode* SubscribedEditMode = nullptr;

	/** Tracks edit mode activation so we subscribe only while the control rig edit mode is active. */
	void HandleEditorModeChanged(const FName& ModeID, bool bIsEnteringMode);

	/** Subscribes to the active control rig edit mode's shape actor recreation, if not already subscribed. */
	void SubscribeToShapeActorRecreation();

	/** Unsubscribes from the edit mode we subscribed to, if any. */
	void UnsubscribeFromShapeActorRecreation();

	/** Resolves every tracked actor's replacement, broadcasts them, and re-keys tracking to the new actors. */
	void HandleShapeActorsRecreated();
};
}
