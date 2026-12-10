// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Widgets/SCompoundWidget.h"
#include "Widgets/DeclarativeSyntaxSupport.h"

class SOverlay;
class IKeyArea;
class ISequencer;

namespace UE
{
namespace Sequencer
{

class FChannelGroupModel;
class FSequencerEditorViewModel;
class FViewModel;

class SKeyAreaEditorSwitcher : public SCompoundWidget
{
public:
	SLATE_BEGIN_ARGS(SKeyAreaEditorSwitcher){}
	SLATE_END_ARGS()

	/**
	 * Construct the widget.
	 *
	 * @param InModel           The channel group model whose key editor(s) this switcher hosts.
	 * @param InWeakOwnerModel  Optional stable owner that holds the top-level channel list. When set, the
	 *                          switcher re-resolves its top-level channel each tick and rebinds if it was
	 *                          replaced. Leave unset for channels with their own outliner node.
	 */
	void Construct(const FArguments& InArgs, TSharedPtr<FChannelGroupModel> InModel, TWeakPtr<FSequencerEditorViewModel> InWeakEditorViewModel, TWeakPtr<FViewModel> InWeakOwnerModel = nullptr);

	/** Rebuild this widget from its cached key area node */
	void Rebuild();

private:

	/** Tick this widget. Updates the currently visible key editor */
	virtual void Tick( const FGeometry& AllottedGeometry, const double InCurrentTime, const float InDeltaTime ) override;

	int32 GetWidgetIndex() const;

	EVisibility ComputeVisibility() const;

private:

	/** Our overlay widget */
	TSharedPtr<SOverlay> Overlay;
	/** Index of the currently visible key editor */
	int32 VisibleIndex;
	/** The key area to which we relate */
	TWeakPtr<FChannelGroupModel> WeakModel;
	/** Optional stable owner used to re-resolve the current top-level channel group model (see Construct) */
	TWeakPtr<FViewModel> WeakOwnerModel;
	/** Weak editor view model */
	TWeakPtr<FSequencerEditorViewModel> WeakEditorModel;
	/** Key areas cached from the node */
	TArray<TSharedRef<IKeyArea>> CachedKeyAreas;
	/** Serial cached from the node */
	uint32 CachedChannelsSerialNumber;
};


} // namespace Sequencer
} // namespace UE
