// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "SKeyAreaEditorSwitcher.h"
#include "Widgets/Layout/SWidgetSwitcher.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/SBoxPanel.h"
#include "Sequencer.h"
#include "SequencerCommonHelpers.h"
#include "IKeyArea.h"
#include "MVVM/ViewModels/ChannelModel.h"
#include "MVVM/ViewModels/SequencerEditorViewModel.h"
#include "MVVM/ViewModels/TrackModel.h"
#include "MVVM/ViewModels/ViewModel.h"
#include "MVVM/ViewModels/ViewModelIterators.h"
#include "MVVM/Extensions/IObjectBindingExtension.h"
#include "MVVM/Views/SKeyNavigationButtons.h"

namespace UE::Sequencer
{

void SKeyAreaEditorSwitcher::Construct(const FArguments& InArgs, TSharedPtr<FChannelGroupModel> InModel, TWeakPtr<FSequencerEditorViewModel> InWeakEditorModel, TWeakPtr<FViewModel> InWeakOwnerModel)
{
	WeakModel = InModel;
	WeakOwnerModel = InWeakOwnerModel;
	WeakEditorModel = InWeakEditorModel;
	CachedChannelsSerialNumber = 0;

	SetVisibility(MakeAttributeSP(this, &SKeyAreaEditorSwitcher::ComputeVisibility));
}

int32 SKeyAreaEditorSwitcher::GetWidgetIndex() const
{
	return VisibleIndex;
}

EVisibility SKeyAreaEditorSwitcher::ComputeVisibility() const
{
	return VisibleIndex != INDEX_NONE
		? EVisibility::Visible
		: EVisibility::Collapsed;
}

void SKeyAreaEditorSwitcher::Rebuild()
{
	TSharedPtr<FChannelGroupModel>        Model = WeakModel.Pin();
	TSharedPtr<FSequencerEditorViewModel> Editor = WeakEditorModel.Pin();
	if (!Model || !Editor)
	{
		// Empty our cache so we don't persistently rebuild
		CachedKeyAreas.Empty();

		// Node is no longer valid so just make this a null widget
		ChildSlot
		[
			SNullWidget::NullWidget
		];
		return;
	}

	SetEnabled(MakeAttributeSP(Editor.ToSharedRef(), &FEditorViewModel::IsEditable));
	VisibleIndex = INDEX_NONE;

	TSharedRef<SWidgetSwitcher> Switcher = SNew(SWidgetSwitcher)
		.WidgetIndex(this, &SKeyAreaEditorSwitcher::GetWidgetIndex);

	TSharedPtr<IObjectBindingExtension> ParentObjectBinding = Model->FindAncestorOfType<IObjectBindingExtension>();
	FGuid ObjectBindingID = ParentObjectBinding.IsValid() ? ParentObjectBinding->GetObjectGuid() : FGuid();

	for (TSharedRef<IKeyArea> KeyArea : CachedKeyAreas)
	{
		Switcher->AddSlot()
		.HAlign(HAlign_Left)
		[
			KeyArea->CreateKeyEditor(Editor->GetSequencer(), ObjectBindingID)
		];
	}

	ChildSlot
	[
		Switcher
	];
}

void SKeyAreaEditorSwitcher::Tick( const FGeometry& AllottedGeometry, const double InCurrentTime, const float InDeltaTime )
{
	// For a top-level (collapsed-to-track) channel the switcher lives on a persistent section/track row,
	// but the underlying channel group model is replaced when the channel structure changes (e.g. a
	// time-warp curve type switch produces a differently-named channel/group model). Re-resolve the
	// current top-level channel from the stable owner so we rebind to the new group model rather than
	// staying bound to the stale one.
	if (TSharedPtr<FViewModel> Owner = WeakOwnerModel.Pin())
	{
		TSharedPtr<FChannelGroupModel> CurrentTopLevel;
		if (TOptional<FViewModelChildren> TopLevelChannels = Owner->FindChildList(FTrackModel::GetTopLevelChannelGroupType()))
		{
			CurrentTopLevel = TopLevelChannels->FindFirstChildOfType<FChannelGroupModel>();
		}

		if (CurrentTopLevel != WeakModel.Pin())
		{
			WeakModel = CurrentTopLevel;
			// Force the serial check below to rebuild the key editor against the freshly-resolved model.
			CachedChannelsSerialNumber = 0;
		}
	}

	TSharedPtr<FChannelGroupModel>        Model  = WeakModel.Pin();
	TSharedPtr<FSequencerEditorViewModel> Editor = WeakEditorModel.Pin();
	if (!Model || !Editor)
	{
		if (CachedKeyAreas.Num() != 0)
		{
			CachedKeyAreas.Empty();

			// Node is not valid but we have a valid cache - we need to rebuild the switcher now
			Rebuild();
		}
		return;
	}
	else
	{
		const uint32 NewChannelsSerialNumber = Model->GetChannelsSerialNumber();
		const bool bRebuild = (NewChannelsSerialNumber != CachedChannelsSerialNumber);
		if (bRebuild)
		{
			CachedChannelsSerialNumber = NewChannelsSerialNumber;
			CachedKeyAreas = Model->GetAllKeyAreas();
			for (int32 Index = CachedKeyAreas.Num()-1; Index >= 0; --Index)
			{
				if (!CachedKeyAreas[Index]->CanCreateKeyEditor())
				{
					CachedKeyAreas.RemoveAtSwap(Index);
				}
			}
			Rebuild();
		}

		// Figure out which widget is active based on which section the current time is at.
		TArray<UMovieSceneSection*> AllSections;
		for (const TSharedRef<IKeyArea>& KeyArea : CachedKeyAreas)
		{
			AllSections.Add(KeyArea->GetOwningSection());
		}

		VisibleIndex = SequencerHelpers::GetSectionFromTime(AllSections, Editor->GetSequencer()->GetLocalTime().Time.FrameNumber);
	}
}

} // namespace UE::Sequencer
