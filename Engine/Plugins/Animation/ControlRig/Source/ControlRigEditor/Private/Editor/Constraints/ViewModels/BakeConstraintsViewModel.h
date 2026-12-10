// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Array.h"
#include "Editor/Constraints/Data/ConstraintBakeSettings.h"
#include "Templates/SharedPointer.h"
#include "Templates/UnrealTemplate.h"
#include "UObject/StructOnScope.h"

class ISequencer;

namespace UE::ControlRigEditor
{
class FConstraintListItem;
/**
 * View model backing the bake UI (the constraint list's Bake button and its settings dropdown). It holds the constraints
 * to bake along with the bake settings, and performs the bake itself.
 *
 * Lives for as long as the constraints editor: whoever owns the selection pushes it in through SetItemsToBake, so the
 * Bake button and the Bake command act on the same items and the same settings.
 */
class FBakeConstraintsViewModel : public FNoncopyable
{
public:

	FBakeConstraintsViewModel();
	~FBakeConstraintsViewModel();

	/** Replaces the constraints to bake. The items themselves are shared with the caller, not copied. */
	void SetItemsToBake(TArray<TSharedPtr<FConstraintListItem>> InItemsToBake);

	/** The bake settings being edited, for binding to a structure details view. */
	TSharedPtr<TStructOnScope<FControlRig_ConstraintBakeSettings>> GetBakeSettings() const { return Settings; }

	/** The sequencer this bake operates against. Resolved on demand, since it changes as sequences are opened and closed. */
	TWeakPtr<ISequencer> GetSequencer() const;

	/** Whether Bake is valid to call (there is something to bake, usable settings, and a sequencer to bake into). */
	bool CanBake() const;

	/** Bakes every constraint in the list using the current settings, removing them afterwards if the settings say so. */
	void Bake();

	/** Writes the settings out to the edit mode settings, so the next bake - and the next session - starts from them. */
	void SaveSettingsToConfig() const;

	/** Points the settings' frame range at the focused sequence, so a custom range starts out on the sequence's own range. */
	void ResetRangeToSequencePlaybackRange();

private:

	/** Items to bake, shared with whoever pushed them in through SetItemsToBake. */
	TArray<TSharedPtr<FConstraintListItem>> ListItems;

	/** Editable bake settings, displayed by the Bake button's settings dropdown. Persisted to / restored from the edit mode settings. */
	TSharedPtr<TStructOnScope<FControlRig_ConstraintBakeSettings>> Settings;
};
}
