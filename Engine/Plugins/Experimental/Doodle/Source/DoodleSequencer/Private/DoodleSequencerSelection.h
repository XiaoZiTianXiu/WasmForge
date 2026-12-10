// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Array.h"
#include "Delegates/IDelegateInstance.h"
#include "Misc/Guid.h"
#include "Templates/SharedPointer.h"
#include "UObject/WeakObjectPtr.h"
#include "UObject/WeakObjectPtrTemplates.h"

class ISequencer;
struct FPropertyChangedEvent;

namespace UE::Doodle
{

class UMovieSceneDoodleBinding;

/**
 * Listens to sequencer selection changes.
 * If a doodle binding is selected, the binding's scene becomes 'active' while its global opacity is greater than 0.
 */
class FSequencerSelection
{
public:
	explicit FSequencerSelection(const TSharedRef<ISequencer>& InSequencer);
	~FSequencerSelection();

	/** Returns true if the sequencer this selection was made for is still valid */
	bool IsValid() const;

	/** Returns the sequencer this selection was made for, or null if destroyed. */
	TSharedPtr<ISequencer> GetSequencer() const;

private:
	/** Called when sequencer selection changes. Caches the selected doodle bindings and updates the active providers. */
	void OnSelectionChangedObjectGuids(TArray<FGuid> InSelectedGuids);

	/** Called after the sequencer evaluates. Global opacity may have changed, so updates the active providers. */
	void OnGlobalTimeChanged();

	/** Called when a property changes outside of sequencer evaluation. Updates the active providers if a global opacity changed. */
	void OnObjectPropertyChanged(UObject* InObject, FPropertyChangedEvent& InPropertyChangedEvent);

	/** Called when the sequencer closes. Clears active providers. */
	void OnSequencerClosed(TSharedRef<ISequencer> InSequencer);

	/** Activates the selected doodle bindings whose scene has a global opacity greater than 0 */
	void UpdateActiveProviders();

	/** Removes the active providers for this sequencer selection */
	void ClearActiveProviders();

	/** Scope the doodles of the focused sequence register themselves within */
	UObject* GetProviderScope() const;

	TWeakPtr<ISequencer> SequencerWeak;

	/** Doodle bindings currently selected in the sequencer */
	TArray<TWeakObjectPtr<const UMovieSceneDoodleBinding>> SelectedBindings;

	/** Scope the last selection was processed on */
	TWeakObjectPtr<UObject> LastScopeWeak;

	FDelegateHandle ObjectPropertyChangedHandle;
	FDelegateHandle SelectionChangedHandle;
	FDelegateHandle GlobalTimeChangedHandle;
	FDelegateHandle CloseHandle;
};

} // UE::Doodle
