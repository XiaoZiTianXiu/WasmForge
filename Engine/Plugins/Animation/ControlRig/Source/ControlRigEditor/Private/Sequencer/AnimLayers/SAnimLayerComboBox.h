// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "AnimLayers.h"
#include "Widgets/SCompoundWidget.h"

class ISequencer;
class ITableRow;
class SBox;
class SComboButton;
class STableViewBase;
class UAnimLayer;
class UMovieScene;
class UMovieSceneSection;
template <typename ItemType> class SListView;

class SAnimLayerComboBox : public SCompoundWidget
{
public:
	struct FItem
	{
		FItem(const TWeakObjectPtr<UAnimLayer>& InAnimLayer)
			: WeakAnimLayer(InAnimLayer)
		{}

		TWeakObjectPtr<UAnimLayer> WeakAnimLayer;
	};
	using FAnimLayerItemPtr = TSharedPtr<FItem>;

	SLATE_BEGIN_ARGS(SAnimLayerComboBox)
		: _MinDesiredWidth(120.f)
	{}
		SLATE_ATTRIBUTE(FOptionalSize, MinDesiredWidth)

	SLATE_END_ARGS()

	virtual ~SAnimLayerComboBox() override;

	void Construct(const FArguments& InArgs, const TWeakPtr<ISequencer>& InWeakSequencer);

	//~ Begin SWidget
	virtual void Tick(const FGeometry& InGeometry, const double InCurrentTime, const float InDeltaTime) override;
	//~ End Widget

	void SetSelectedAnimLayers(const TSet<UAnimLayer*>& InSelectedLayers);

protected:
	TSharedRef<ITableRow> GenerateListRow(const FAnimLayerItemPtr InItem, const TSharedRef<STableViewBase>& InOwnerTable);

	void ReloadAnimLayerData(const bool bInForceUpdateSelectedContent = true);

	void RemoveAnimLayerBindings();

	void ResetCache();

	void SyncListSelectionToKeyTarget(const TSet<FAnimLayerItemPtr>& InKeyTargetItems);

	void HandleComboMenuOpenChanged(const bool bInOpen);

	EActiveTimerReturnType HandleDeferredSyncSelection(const double InCurrentTime, const float InDeltaTime);

	void HandleAnimLayerSelectionChanged();
	void HandleAnimLayersChanged(UAnimLayers* const InAnimLayers);

	void HandleSelectionChanged(const FAnimLayerItemPtr InItem, const ESelectInfo::Type InSelectInfo);

	void UpdateSelectedContent(const TSet<FAnimLayerItemPtr>& InKeyTargetItems);

	/** Stateful, so each call consumes the change */
	bool PollSelectedContentInputsChanged();

	/** Stateful, so each call consumes the change */
	bool PollSectionToKeyStateChanged();

	FAnimLayerItemPtr FindItemByAnimLayer(UAnimLayer* const InAnimLayer) const;

	UMovieScene* GetFocusedMovieScene() const;

	UAnimLayer* FindLayerForSection(UMovieSceneSection* const InSection) const;

	void RebuildSectionToLayerMap();

	TSet<FAnimLayerItemPtr> GetKeyTargetItemsForCurrentSelection() const;

	TSet<FAnimLayerItemPtr> GetSelectedItems() const;

	TWeakPtr<ISequencer> WeakSequencer;

	TSharedPtr<SComboButton> ComboButton;
	TSharedPtr<SListView<FAnimLayerItemPtr>> ListView;
	TSharedPtr<SBox> SelectedContent;

	FGuid LastMovieSceneSig;

	TArray<FAnimLayerItemPtr> AnimLayerItems;

	FDelegateHandle AnimLayersChangedDelegate;
	FDelegateHandle AnimLayerSelectionChangedDelegate;

	/** The UAnimLayers the two handles above are bound to */
	TWeakObjectPtr<UAnimLayers> WeakBoundAnimLayers;

	TMap<TWeakObjectPtr<UMovieSceneSection>, TWeakObjectPtr<UAnimLayer>> SectionToLayerMap;

	TWeakObjectPtr<UAnimLayer> CachedSelectedLayer;
	int32 CachedSelectedCount = INDEX_NONE;

	uint32 LastChannelModelsSerialNumber = 0;
	uint32 LastSectionToKeyHash = 0;
};
