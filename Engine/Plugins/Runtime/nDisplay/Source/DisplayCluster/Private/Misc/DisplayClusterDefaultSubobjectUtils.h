// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "UObject/ObjectKey.h"

class UObject;

/**
 * Helpers for objects whose references to their native default subobjects were cleared.
 *
 * When an actor is deleted in the editor, its components are marked as garbage while the undo buffer keeps every
 * object alive. The next GC clears the actor's UPROPERTY references to those components. Local undo restores the
 * transactional references from the transaction record; Multi-User restores only the properties it exported.
 * Transient or non-transactional references, and every reference of an actor that Multi-User brought back after
 * a local delete (a remote create with the same name, or a remote edit of the deleted actor), stay null unless
 * they are re-linked here.
 */
namespace UE::DisplayCluster::DefaultSubobjectUtils
{
	/**
	 * Once-per-object reporting for conditions that would otherwise be logged every frame or on every PostEditChange,
	 * because a half-restored object stays in that state until Multi-User or undo repairs it.
	 *
	 * Reports are tracked per object and reason, so different conditions on the same object each log once. The set
	 * stays bounded: once it grows, keys of objects that no longer exist are dropped, and above a hard cap it starts
	 * over, so objects may report once more.
	 *
	 * @return true the first time Object is reported for Reason.
	 */
	bool ReportOnce(const UObject* Object, FName Reason = NAME_None);

	/** Forgets every report of Object, so its next report is logged again (e.g. after the object was destroyed). */
	void ForgetReport(const UObject* Object);

#if WITH_EDITOR
	/**
	 * Re-links null object references of Object that, on its archetype, point at a native default subobject
	 * (CreateDefaultSubobject) to the surviving subobject with the same name.
	 *
	 * The function never creates, renames or brings back a garbage object, and never overwrites a non-null reference.
	 * It recurses into valid default subobjects of Object up to MaxDepth levels (1 covers a component owned by a component).
	 * Containers and attachment are left alone; the transaction system restores those.
	 *
	 * A warning is logged once per object for references that could not be resolved (the subobject is missing or
	 * garbage) and once for references that still point at a garbage object. Details are logged at Verbose.
	 *
	 * @return the number of references that were re-linked, including nested objects.
	 */
	int32 RelinkNullDefaultSubobjectReferences(UObject* Object, int32 MaxDepth = 1);
#endif // WITH_EDITOR
}
