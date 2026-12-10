// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Array.h"
#include "Containers/ArrayView.h"
#include "CoreTypes.h"
#include "IMarkingMenuContextProvider.h"
#include "Internationalization/Text.h"
#include "Templates/SharedPointer.h"

class FWidgetPath;
class ISequencer;
struct FMarkingMenuInvocation;
struct FToolMenuContext;
struct FToolMenuSection;

/**
 * Matches a Sequencer panel under the cursor and gives menus a USequencerToolMenuContext for that sequencer plus its
 * command list. Sequencers are tracked weakly through TrackSequencer. The provider must be owned by a shared pointer,
 * because it listens for each tracked sequencer closing.
 */
class FSequencerMarkingMenuProvider : public IMarkingMenuContextProvider, public TSharedFromThis<FSequencerMarkingMenuProvider>
{
public:
	//~ Begin IMarkingMenuContextProvider
	virtual int32 Match(const FMarkingMenuInvocation& InInvocation) const override;
	virtual void PopulateContext(const FMarkingMenuInvocation& InInvocation, FToolMenuContext& OutContext) const override;
	virtual bool PopulatePreviewContext(FToolMenuContext& OutContext) const override;
	virtual FText GetDescription() const override;
	//~ End IMarkingMenuContextProvider

	/** Starts tracking InSequencer, which the provider holds weakly. Call it from ISequencerModule's sequencer-created delegate. */
	void TrackSequencer(TSharedRef<ISequencer> InSequencer);

	/**
	 * Appends the shared command bindings of each tracked level editor sequencer: the ones the level viewport's own
	 * shortcut keys reach, such as Step to Next Key. Bound to the level viewport menus' context hook.
	 */
	void AppendLevelEditorSequencerCommands(FToolMenuContext& OutContext) const;

	/**
	 * Adds the Camera Cuts toggle to InSection, the Cameras menu's SW slot, and returns true, when a tracked level editor
	 * sequencer's focused sequence has a camera cut track and Sequencer's lock camera command is registered and mapped.
	 * Otherwise adds nothing and returns false. Bound to the Cameras menu's sequence entry hook.
	 */
	bool AddCameraCutsEntry(FToolMenuSection& InSection) const;

	/**
	 * The deepest index in InPath whose widget is the GetSequencerWidget() of one of InSequencers, or INDEX_NONE.
	 * Sequencers must not have been closed: a closed sequencer has no widget.
	 */
	static int32 FindSequencerWidgetIndex(const FWidgetPath& InPath, TConstArrayView<TSharedRef<ISequencer>> InSequencers);

	/** The tracked sequencers that are still alive, after pruning the others. */
	TArray<TSharedRef<ISequencer>> GetLiveSequencers() const;

private:
	/** Drops a closed sequencer at once, because its widget is gone while the sequencer itself may live on. */
	void OnSequencerClosed(TSharedRef<ISequencer> InSequencer);

	/** Const so that matching can prune. */
	mutable TArray<TWeakPtr<ISequencer>> TrackedSequencers;
};
