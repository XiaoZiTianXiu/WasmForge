// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "SAnimLayerComboBox.h"
#include "ControlRigEditorStyle.h"
#include "ISequencer.h"
#include "MovieScene.h"
#include "MovieSceneTrack.h"
#include "MVVM/ViewModels/ChannelModel.h"
#include "SAnimLayerComboBoxItem.h"
#include "ScopedTransaction.h"
#include "Sequencer/MovieSceneControlRigParameterSection.h"
#include "Sequencer/MovieSceneControlRigParameterTrack.h"
#include "Sequencer/SequencerSimpleViewExtension.h"
#include "SimpleView/SequencerSimpleViewExtender.h"
#include "Styling/SlateStyleMacros.h"
#include "Styling/StyleColors.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Text/STextBlock.h"
#include "Widgets/Views/SListView.h"

#define LOCTEXT_NAMESPACE "SAnimLayerComboBox"

SAnimLayerComboBox::~SAnimLayerComboBox()
{
	RemoveAnimLayerBindings();
}

void SAnimLayerComboBox::Construct(const FArguments& InArgs, const TWeakPtr<ISequencer>& InWeakSequencer)
{
	WeakSequencer = InWeakSequencer;

	static constexpr float ComboHeight = 26.f;
	static const FVector2D IconSize(16.f, 16.f);

	ChildSlot
	.VAlign(VAlign_Center)
	.Padding(0.f)
	[
		SNew(SBox)
		.MinDesiredWidth(InArgs._MinDesiredWidth)
		.MaxDesiredWidth(FMath::Max(200.f, InArgs._MinDesiredWidth.Get(0.).Get()))
		.HeightOverride(ComboHeight)
		[
			SAssignNew(ComboButton, SComboButton)
			.ToolTipText(LOCTEXT("AnimationLayersTooltip", "Animation Layers"))
			.OnMenuOpenChanged(this, &SAnimLayerComboBox::HandleComboMenuOpenChanged)
			.ButtonContent()
			[
				SNew(SHorizontalBox)
				+ SHorizontalBox::Slot()
				.AutoWidth()
				.HAlign(HAlign_Left)
				.VAlign(VAlign_Center)
				.Padding(0.f, 0.f, 2.f, 0.f)
				[
					SNew(SImage)
					.DesiredSizeOverride(IconSize)
					.ColorAndOpacity(FStyleColors::Foreground)
					.Image(FControlRigEditorStyle::Get().GetBrush(TEXT("ControlRig.AnimLayers")))
				]
				+ SHorizontalBox::Slot()
				.HAlign(HAlign_Left)
				.VAlign(VAlign_Center)
				.Padding(0.f, 0.f, 0.f, 0.f)
				[
					SAssignNew(SelectedContent, SBox)
					.HAlign(HAlign_Fill)
					.VAlign(VAlign_Center)
				]
			]
			.MenuContent()
			[
				SNew(SBorder)
				.BorderImage(FAppStyle::GetBrush(TEXT("Menu.Background")))
				[
					SNew(SBox)
					.MinDesiredWidth(InArgs._MinDesiredWidth)
					.MaxDesiredHeight(300.f)
					[
						SAssignNew(ListView, SListView<FAnimLayerItemPtr>)
						.ListItemsSource(&AnimLayerItems)
						.SelectionMode(ESelectionMode::Multi)
						.ClearSelectionOnClick(false)
						.OnGenerateRow(this, &SAnimLayerComboBox::GenerateListRow)
						.OnSelectionChanged(this, &SAnimLayerComboBox::HandleSelectionChanged)
					]
				]
			]
		]
	];

	ReloadAnimLayerData();
}

void SAnimLayerComboBox::Tick(const FGeometry& InGeometry, const double InCurrentTime, const float InDeltaTime)
{
	// Sample every frame so a change handled by the reload below is not re-detected next frame
	const bool bSelectedContentInputsChanged = PollSelectedContentInputsChanged();

	// Check if the movie scene has changed and reload layer data if it has
	const UMovieScene* const MovieScene = GetFocusedMovieScene();
	if (!MovieScene)
	{
		if (LastMovieSceneSig.IsValid())
		{
			LastMovieSceneSig.Invalidate();

			RemoveAnimLayerBindings();
			ResetCache();

			if (ListView.IsValid())
			{
				ListView->RebuildList();
				ListView->ClearSelection();
			}

			UpdateSelectedContent(TSet<FAnimLayerItemPtr>());
		}
		return;
	}

	const FGuid CurrentMovieSceneSig = MovieScene->GetSignature();
	if (LastMovieSceneSig != CurrentMovieSceneSig)
	{
		LastMovieSceneSig = CurrentMovieSceneSig;

		// Consume the routing change even when the selection already forces the update, so it is not
		// re-detected next frame
		const bool bSectionToKeyStateChanged = PollSectionToKeyStateChanged();

		ReloadAnimLayerData(bSelectedContentInputsChanged || bSectionToKeyStateChanged);
		return;
	}

	// Recomputing the key target items resolves a section to key for every gathered channel, so only
	// recompute when the timeline recached the channels it gathered
	if (bSelectedContentInputsChanged)
	{
		UpdateSelectedContent(GetKeyTargetItemsForCurrentSelection());
	}
}

TSharedRef<ITableRow> SAnimLayerComboBox::GenerateListRow(const FAnimLayerItemPtr InItem, const TSharedRef<STableViewBase>& InOwnerTable)
{
	return SNew(STableRow<FAnimLayerItemPtr>, InOwnerTable)
		.Padding(FMargin(6.f, 6.f))
		[
			SNew(SAnimLayerComboBoxItem)
			.Item(InItem)
		];
}

void SAnimLayerComboBox::ReloadAnimLayerData(const bool bInForceUpdateSelectedContent)
{
	TSet<TWeakObjectPtr<UAnimLayer>> PreviousLayers;
	for (const FAnimLayerItemPtr& Item : AnimLayerItems)
	{
		if (Item.IsValid())
		{
			PreviousLayers.Add(Item->WeakAnimLayer);
		}
	}

	RemoveAnimLayerBindings();
	ResetCache();

	UAnimLayers* const AnimLayers = UAnimLayers::GetAnimLayers(WeakSequencer.Pin().Get());
	if (!AnimLayers)
	{
		if (ListView.IsValid())
		{
			ListView->RebuildList();
			ListView->ClearSelection();
		}

		UpdateSelectedContent(TSet<FAnimLayerItemPtr>());

		return;
	}

	RebuildSectionToLayerMap();

	TSet<TWeakObjectPtr<UAnimLayer>> CurrentLayers;
	for (const TObjectPtr<UAnimLayer>& Layer : AnimLayers->AnimLayers)
	{
		if (Layer)
		{
			AnimLayerItems.Add(MakeShared<FItem>(Layer));
			CurrentLayers.Add(Layer);
		}
	}

	if (ListView.IsValid())
	{
		ListView->RebuildList();
	}

	AnimLayerSelectionChangedDelegate = AnimLayers->GetOnSelectionChanged().AddSP(this, &SAnimLayerComboBox::HandleAnimLayerSelectionChanged);
	AnimLayersChangedDelegate = AnimLayers->AnimLayerListChanged().AddSP(this, &SAnimLayerComboBox::HandleAnimLayersChanged);

	WeakBoundAnimLayers = AnimLayers;

	if (AnimLayerItems.IsEmpty())
	{
		if (ListView.IsValid())
		{
			ListView->ClearSelection();
		}

		UpdateSelectedContent(TSet<FAnimLayerItemPtr>());

		return;
	}

	// Equal size plus one way containment is set equality
	const bool bLayerSetChanged = CurrentLayers.Num() != PreviousLayers.Num() || !PreviousLayers.Includes(CurrentLayers);

	// Resolving the key targets touches every gathered channel, so skip it when neither the caller nor a
	// layer set change asks for an update. The menu open timer re-syncs the list.
	if (!bInForceUpdateSelectedContent && !bLayerSetChanged)
	{
		return;
	}

	const TSet<FAnimLayerItemPtr> KeyTargetItems = GetKeyTargetItemsForCurrentSelection();

	// Mirror the model into the list only. The sync selects with ESelectInfo::Direct, which
	// HandleSelectionChanged ignores, so a reload never writes the section to key routing back.
	SyncListSelectionToKeyTarget(KeyTargetItems);
	UpdateSelectedContent(KeyTargetItems);
}

void SAnimLayerComboBox::RemoveAnimLayerBindings()
{
	// Unbind from the object the handles were bound to, not the focused sequence's, which is a different
	// UAnimLayers once focus has moved
	UAnimLayers* const AnimLayers = WeakBoundAnimLayers.Get();
	WeakBoundAnimLayers.Reset();

	if (!AnimLayers)
	{
		// The object is gone and took its delegates with it, so only the handles are left to drop
		AnimLayerSelectionChangedDelegate.Reset();
		AnimLayersChangedDelegate.Reset();

		return;
	}

	if (AnimLayerSelectionChangedDelegate.IsValid())
	{
		AnimLayers->GetOnSelectionChanged().Remove(AnimLayerSelectionChangedDelegate);
		AnimLayerSelectionChangedDelegate.Reset();
	}

	if (AnimLayersChangedDelegate.IsValid())
	{
		AnimLayers->AnimLayerListChanged().Remove(AnimLayersChangedDelegate);
		AnimLayersChangedDelegate.Reset();
	}
}

void SAnimLayerComboBox::ResetCache()
{
	AnimLayerItems.Reset();
	SectionToLayerMap.Reset();
}

void SAnimLayerComboBox::SyncListSelectionToKeyTarget(const TSet<FAnimLayerItemPtr>& InKeyTargetItems)
{
	if (!ListView.IsValid())
	{
		return;
	}

	ListView->ClearSelection();

	for (const FAnimLayerItemPtr& Item : InKeyTargetItems)
	{
		ListView->SetItemSelection(Item, true, ESelectInfo::Direct);
	}
}

void SAnimLayerComboBox::HandleComboMenuOpenChanged(const bool bInOpen)
{
	if (!bInOpen || !ListView.IsValid())
	{
		return;
	}

	RegisterActiveTimer(0.f
		, FWidgetActiveTimerDelegate::CreateSP(this, &SAnimLayerComboBox::HandleDeferredSyncSelection));
}

EActiveTimerReturnType SAnimLayerComboBox::HandleDeferredSyncSelection(const double InCurrentTime, const float InDeltaTime)
{
	SyncListSelectionToKeyTarget(GetKeyTargetItemsForCurrentSelection());
	return EActiveTimerReturnType::Stop;
}

void SAnimLayerComboBox::HandleAnimLayerSelectionChanged()
{
	const TSharedPtr<ISequencer> Sequencer = WeakSequencer.Pin();
	if (!Sequencer.IsValid())
	{
		return;
	}

	const UAnimLayers* const AnimLayers = UAnimLayers::GetAnimLayers(Sequencer.Get());
	if (!AnimLayers)
	{
		return;
	}

	const TSet<FAnimLayerItemPtr> KeyTargetItems = GetKeyTargetItemsForCurrentSelection();
	UpdateSelectedContent(KeyTargetItems);
	SyncListSelectionToKeyTarget(KeyTargetItems);

	// The Simple View channel filters read the section-to-key targets, so revalidate them. Scoped to this
	// Sequencer because the filters-changed broadcast reaches every open Simple View timeline.
	UE::Sequencer::SimpleView::FSequencerSimpleViewExtender::RequestRevalidateSimpleViewChannelFilters(*Sequencer);
}

void SAnimLayerComboBox::HandleAnimLayersChanged(UAnimLayers* const InAnimLayers)
{
	ReloadAnimLayerData();
}

void SAnimLayerComboBox::HandleSelectionChanged(const FAnimLayerItemPtr InItem, const ESelectInfo::Type InSelectInfo)
{
	if (InSelectInfo == ESelectInfo::Direct)
	{
		return;
	}

	const TSharedPtr<ISequencer> Sequencer = WeakSequencer.Pin();
	if (!Sequencer.IsValid())
	{
		return;
	}

	const UAnimLayers* const AnimLayers = UAnimLayers::GetAnimLayers(Sequencer.Get());
	if (!AnimLayers)
	{
		return;
	}

	if (InItem.IsValid() && InItem->WeakAnimLayer.IsValid())
	{
		UAnimLayer* const SelectedAnimLayer = InItem->WeakAnimLayer.Get();

		SetSelectedAnimLayers({ SelectedAnimLayer });
	}
	else
	{
		SetSelectedAnimLayers({});
	}

	if (ComboButton.IsValid())
	{
		ComboButton->SetIsOpen(false);
	}
}

bool SAnimLayerComboBox::PollSelectedContentInputsChanged()
{
	uint32 ChannelModelsSerialNumber = 0;

	const TSharedPtr<ISequencer> Sequencer = WeakSequencer.Pin();
	if (Sequencer.IsValid())
	{
		ChannelModelsSerialNumber = UE::Sequencer::SimpleView::FSequencerSimpleViewExtender::GetSimpleViewChannelModelsSerialNumber(*Sequencer);
	}

	if (ChannelModelsSerialNumber == LastChannelModelsSerialNumber)
	{
		return false;
	}

	LastChannelModelsSerialNumber = ChannelModelsSerialNumber;

	return true;
}

bool SAnimLayerComboBox::PollSectionToKeyStateChanged()
{
	uint32 SectionToKeyHash = 0;

	auto HashTrack = [&SectionToKeyHash](const UMovieSceneTrack* const InTrack)
		{
			if (!InTrack)
			{
				return;
			}

			SectionToKeyHash = HashCombineFast(SectionToKeyHash, PointerHash(InTrack));
			SectionToKeyHash = HashCombineFast(SectionToKeyHash, PointerHash(InTrack->GetSectionToKey()));

			const UMovieSceneControlRigParameterTrack* const ControlRigTrack = Cast<UMovieSceneControlRigParameterTrack>(InTrack);
			if (!ControlRigTrack)
			{
				return;
			}

			// Added rather than combined so a map rehash does not read as a routing change
			uint32 RoutingHash = 0;
			for (const TPair<FName, TWeakObjectPtr<UMovieSceneSection>>& Routing : ControlRigTrack->GetSectionToKeyPerControl())
			{
				RoutingHash += HashCombineFast(GetTypeHash(Routing.Key), PointerHash(Routing.Value.Get()));
			}

			SectionToKeyHash = HashCombineFast(SectionToKeyHash, RoutingHash);
		};

	if (const UMovieScene* const MovieScene = GetFocusedMovieScene())
	{
		for (const FMovieSceneBinding& Binding : MovieScene->GetBindings())
		{
			for (const UMovieSceneTrack* const Track : Binding.GetTracks())
			{
				HashTrack(Track);
			}
		}

		for (const UMovieSceneTrack* const Track : MovieScene->GetTracks())
		{
			HashTrack(Track);
		}
	}

	if (SectionToKeyHash == LastSectionToKeyHash)
	{
		return false;
	}

	LastSectionToKeyHash = SectionToKeyHash;

	return true;
}

void SAnimLayerComboBox::UpdateSelectedContent(const TSet<FAnimLayerItemPtr>& InKeyTargetItems)
{
	if (!SelectedContent.IsValid())
	{
		return;
	}

	const int32 SelectedItemCount = InKeyTargetItems.Num();

	FAnimLayerItemPtr NewItem = nullptr;

	if (SelectedItemCount == 1)
	{
		NewItem = *InKeyTargetItems.CreateConstIterator();
	}

	TWeakObjectPtr<UAnimLayer> NewLayer = nullptr;
	if (NewItem.IsValid())
	{
		NewLayer = NewItem->WeakAnimLayer;
	}

	// Early out if nothing actually changed. Every reload rebuilds the items, so compare the layer.
	if (CachedSelectedCount == SelectedItemCount)
	{
		if (SelectedItemCount != 1 || CachedSelectedLayer == NewLayer)
		{
			return;
		}
	}

	CachedSelectedCount = SelectedItemCount;
	CachedSelectedLayer = NewLayer;

	TSharedPtr<SWidget> NewContentWidget;

	if (SelectedItemCount == 1)
	{
		NewContentWidget = SNew(SAnimLayerComboBoxItem)
			.Item(NewItem);
	}
	else
	{
		const FText ComboBoxText = SelectedItemCount > 1
			? LOCTEXT("MultipleAnimLayers", "- Multiple -")
			: LOCTEXT("NoAnimLayer", "- None -");

		NewContentWidget = SNew(SBox)
			.Padding(6.f, 0.f, 0.f, 0.f)
			[
				SNew(STextBlock)
				.Font(DEFAULT_FONT("Italic", 10))
				.Text(ComboBoxText)
				.ColorAndOpacity(FStyleColors::Foreground)
			];
	}

	SelectedContent->SetContent(NewContentWidget.ToSharedRef());
}

SAnimLayerComboBox::FAnimLayerItemPtr SAnimLayerComboBox::FindItemByAnimLayer(UAnimLayer* const InAnimLayer) const
{
	const FAnimLayerItemPtr* const FoundItem = AnimLayerItems.FindByPredicate(
		[InAnimLayer](const FAnimLayerItemPtr& InItem)
		{
			return InItem.IsValid() && InItem->WeakAnimLayer == InAnimLayer;
		});
	return FoundItem ? *FoundItem : nullptr;
}

UMovieScene* SAnimLayerComboBox::GetFocusedMovieScene() const
{
	const TSharedPtr<ISequencer> Sequencer = WeakSequencer.Pin();
	if (!Sequencer.IsValid())
	{
		return nullptr;
	}

	const UMovieSceneSequence* const FocusedSequence = Sequencer->GetFocusedMovieSceneSequence();
	if (!FocusedSequence)
	{
		return nullptr;
	}

	return FocusedSequence->GetMovieScene();
}

UAnimLayer* SAnimLayerComboBox::FindLayerForSection(UMovieSceneSection* const InSection) const
{
	if (!InSection)
	{
		return nullptr;
	}

	const TWeakObjectPtr<UAnimLayer>* const FoundLayer = SectionToLayerMap.Find(InSection);
	return (FoundLayer && FoundLayer->IsValid()) ? FoundLayer->Get() : nullptr;
}

void SAnimLayerComboBox::RebuildSectionToLayerMap()
{
	SectionToLayerMap.Reset();

	const TSharedPtr<ISequencer> Sequencer = WeakSequencer.Pin();
	if (!Sequencer.IsValid())
	{
		return;
	}

	const UAnimLayers* const AnimLayers = UAnimLayers::GetAnimLayers(Sequencer.Get());
	if (!AnimLayers)
	{
		return;
	}

	for (UAnimLayer* const Layer : AnimLayers->AnimLayers)
	{
		if (!Layer)
		{
			continue;
		}

		TArray<UMovieSceneSection*> LayerSections;
		Layer->GetSections(LayerSections);

		for (UMovieSceneSection* const Section : LayerSections)
		{
			if (Section)
			{
				SectionToLayerMap.Add(Section, Layer);
			}
		}
	}
}

TSet<SAnimLayerComboBox::FAnimLayerItemPtr> SAnimLayerComboBox::GetKeyTargetItemsForCurrentSelection() const
{
	using namespace UE::Sequencer;

	TSet<FAnimLayerItemPtr> KeyTargetItems;

	const TSharedPtr<ISequencer> Sequencer = WeakSequencer.Pin();
	if (!Sequencer.IsValid())
	{
		return KeyTargetItems;
	}

	const UAnimLayers* const AnimLayers = UAnimLayers::GetAnimLayers(Sequencer.Get());
	if (!AnimLayers)
	{
		return KeyTargetItems;
	}

	auto AddSectionLayer = [this, &KeyTargetItems, AnimLayers](UMovieSceneSection& InSection)
	{
		if (UAnimLayer* const AnimLayer = FindLayerForSection(&InSection))
		{
			if (const FAnimLayerItemPtr Item = FindItemByAnimLayer(AnimLayer))
			{
				KeyTargetItems.Add(Item);
			}
			return;
		}

		const FOptionalMovieSceneBlendType BlendType = InSection.GetBlendType();

		// The Base layer only records objects an additive layer holds (see UAnimLayers::SetUpBaseLayerSections),
		// so an unmapped absolute Control Rig section is base data
		if (InSection.IsA<UMovieSceneControlRigParameterSection>()
			&& BlendType.IsValid() && BlendType == EMovieSceneBlendType::Absolute)
		{
			for (UAnimLayer* const AnimLayer : AnimLayers->AnimLayers)
			{
				if (AnimLayer && AnimLayer->GetType() == EAnimLayerType::Base)
				{
					if (const FAnimLayerItemPtr Item = FindItemByAnimLayer(AnimLayer))
					{
						KeyTargetItems.Add(Item);
					}
					break;
				}
			}
		}
	};

	// The timeline's gather before the filters ran, a superset of the rows it shows, so a row the filters
	// hid still resolves to the layer its keys land on
	const TSet<TWeakViewModelPtr<FChannelModel>>& WeakChannelModels =
		UE::Sequencer::SimpleView::FSequencerSimpleViewExtender::GetSimpleViewPreFilterChannelModels(*Sequencer);

	for (const TWeakViewModelPtr<FChannelModel>& WeakChannelModel : WeakChannelModels)
	{
		const TViewModelPtr<FChannelModel> ChannelModel = WeakChannelModel.Pin();
		if (!ChannelModel.IsValid())
		{
			continue;
		}

		UMovieSceneSection* const ChannelSection = ChannelModel->GetSection();
		if (!ChannelSection)
		{
			continue;
		}

		const FMovieSceneChannel* const Channel = ChannelModel->GetChannel();

		// A channel the section owns rather than a control or property, such as the Weight, keys onto its
		// own section whether or not that layer is the key target, so it says nothing about where keys land
		if (UE::ControlRig::SimpleView::IsSectionOwnedChannel(*ChannelSection, Channel))
		{
			continue;
		}

		AddSectionLayer(*UE::ControlRig::SimpleView::ResolveSectionToKey(*ChannelSection, Channel));
	}

	// Nothing in the gather resolves to a layer, so fall back to the list selection
	if (KeyTargetItems.IsEmpty())
	{
		return GetSelectedItems();
	}

	return KeyTargetItems;
}

void SAnimLayerComboBox::SetSelectedAnimLayers(const TSet<UAnimLayer*>& InSelectedLayers)
{
	const TSharedPtr<ISequencer> Sequencer = WeakSequencer.Pin();
	if (!Sequencer.IsValid())
	{
		return;
	}

	UAnimLayers* const AnimLayers = UAnimLayers::GetAnimLayers(Sequencer.Get());
	if (!AnimLayers)
	{
		return;
	}

	// One transaction for the whole change, since the one UAnimLayer::SetSelected opens closes before SetKeyed runs
	const FScopedTransaction Transaction(LOCTEXT("SetSelectedAnimLayers_Transaction", "Set Keyed Anim Layer"), !GIsTransacting);

	const FAnimLayersScopedSelection ScopedSelection(*AnimLayers);

	for (UAnimLayer* const AnimLayer : AnimLayers->AnimLayers)
	{
		if (AnimLayer)
		{
			const bool bShouldBeSelectedInList = InSelectedLayers.Contains(AnimLayer);
			AnimLayer->SetSelectedInList(ScopedSelection, bShouldBeSelectedInList);
		}
	}

	// IMPORTANT: do NOT call SetSelected(..., true) for every layer in the loop,
	// because later unselected layers will clear the earlier selected one.
	bool bClearedSelection = false;

	for (UAnimLayer* const AnimLayer : AnimLayers->AnimLayers)
	{
		if (!AnimLayer || !InSelectedLayers.Contains(AnimLayer))
		{
			continue;
		}

		AnimLayer->SetSelected(true, !bClearedSelection);
		bClearedSelection = true;

		AnimLayer->SetKeyed();
	}

	// If nothing should be selected, explicitly clear once
	if (!bClearedSelection)
	{
		for (UAnimLayer* const AnimLayer : AnimLayers->AnimLayers)
		{
			if (AnimLayer)
			{
				AnimLayer->SetSelected(false, true);
				break;
			}
		}
	}

	Sequencer->NotifyMovieSceneDataChanged(EMovieSceneDataChangeType::RefreshTree);

	// ScopedSelection broadcasts as it goes out of scope below, refreshing the list and the key target display
}

TSet<SAnimLayerComboBox::FAnimLayerItemPtr> SAnimLayerComboBox::GetSelectedItems() const
{
	TSet<FAnimLayerItemPtr> SelectedItems;

	const TSharedPtr<ISequencer> Sequencer = WeakSequencer.Pin();
	if (!Sequencer.IsValid())
	{
		return SelectedItems;
	}

	const UAnimLayers* const AnimLayers = UAnimLayers::GetAnimLayers(Sequencer.Get());
	if (!AnimLayers)
	{
		return SelectedItems;
	}

	for (const FAnimLayerItemPtr& Item : AnimLayerItems)
	{
		if (!Item.IsValid() || !Item->WeakAnimLayer.IsValid())
		{
			continue;
		}

		if (Item->WeakAnimLayer->GetSelectedInList())
		{
			SelectedItems.Add(Item);
		}
	}

	return SelectedItems;
}

#undef LOCTEXT_NAMESPACE
