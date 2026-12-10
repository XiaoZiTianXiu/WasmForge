// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "SAnimGenOfflineKeyNavigationButtons.h"

#include "Layout/Margin.h"
#include "MVVM/Extensions/IHoveredExtension.h"
#include "MVVM/ViewModelPtr.h"
#include "MVVM/ViewModels/ViewModel.h"
#include "MVVM/Views/OutlinerColumns/SOutlinerColumnButton.h"
#include "Styling/AppStyle.h"
#include "Widgets/SBoxPanel.h"

namespace UE::AnimGenOffline
{
	void SAnimGenOfflineKeyNavigationButtons::Construct(const FArguments& InArgs,
		const TSharedPtr<UE::Sequencer::FViewModel>& InModel, TAttribute<bool> InCanAddKey)
	{
		using namespace UE::Sequencer;
		WeakModel = InModel;
		GetNavigatableTimesEvent = InArgs._GetNavigatableTimes;
		AddKeyEvent = InArgs._OnAddKey;
		SetTimeEvent = InArgs._OnSetTime;
		TimeAttribute = InArgs._Time;
		CanAddKeyAttribute = MoveTemp(InCanAddKey);

		TAttribute<bool> IsRowHovered;
		if (InModel)
		{
			if (const TSharedPtr<IHoveredExtension> Hoverable = InModel->CastThisShared<IHoveredExtension>())
			{
				IsRowHovered = MakeAttributeSP(Hoverable.ToSharedRef(), &IHoveredExtension::IsHovered);
			}
		}

		const TSharedRef<SHorizontalBox> BoxPanel = SNew(SHorizontalBox);
		constexpr float CommonPadding = 4.0f;
		if (EnumHasAnyFlags(InArgs._Buttons, EKeyNavigationButtons::PreviousKey))
		{
			BoxPanel->AddSlot()
			.VAlign(VAlign_Center)
			.Padding(CommonPadding, 0.0f)
			.AutoWidth()
			[
				SNew(SOutlinerColumnButton)
				.IsFocusable(false)
				.IsRowHovered(IsRowHovered)
				.ToolTipText(InArgs._PreviousKeyToolTip)
				.Image(FAppStyle::GetBrush("Sequencer.Outliner.PreviousKey"))
				.OnClicked(this, &SAnimGenOfflineKeyNavigationButtons::OnPreviousKeyClicked)
			];
		}
		if (EnumHasAnyFlags(InArgs._Buttons, EKeyNavigationButtons::AddKey))
		{
			BoxPanel->AddSlot()
			.VAlign(VAlign_Center)
			.Padding(CommonPadding, 0.0f)
			.AutoWidth()
			[
				SNew(SOutlinerColumnButton)
				.IsFocusable(false)
				.IsRowHovered(IsRowHovered)
				.ToolTipText(InArgs._AddKeyToolTip)
				.IsEnabled(this, &SAnimGenOfflineKeyNavigationButtons::IsAddKeyEnabled)
				.Image(FAppStyle::GetBrush("Sequencer.Outliner.AddKey"))
				.OnClicked(this, &SAnimGenOfflineKeyNavigationButtons::OnAddKeyClicked)
			];
		}
		if (EnumHasAnyFlags(InArgs._Buttons, EKeyNavigationButtons::NextKey))
		{
			BoxPanel->AddSlot()
			.VAlign(VAlign_Center)
			.Padding(CommonPadding, 0.0f)
			.AutoWidth()
			[
				SNew(SOutlinerColumnButton)
				.IsFocusable(false)
				.IsRowHovered(IsRowHovered)
				.ToolTipText(InArgs._NextKeyToolTip)
				.Image(FAppStyle::GetBrush("Sequencer.Outliner.NextKey"))
				.OnClicked(this, &SAnimGenOfflineKeyNavigationButtons::OnNextKeyClicked)
			];
		}
		if (BoxPanel->NumSlots() > 0)
		{
			FMargin LeadingPadding = BoxPanel->GetSlot(0).GetPadding();
			LeadingPadding.Left += CommonPadding;
			BoxPanel->GetSlot(0).SetPadding(LeadingPadding);
			FMargin TrailingPadding = BoxPanel->GetSlot(BoxPanel->NumSlots() - 1).GetPadding();
			TrailingPadding.Right += CommonPadding;
			BoxPanel->GetSlot(BoxPanel->NumSlots() - 1).SetPadding(TrailingPadding);
		}
		ChildSlot
		[
			BoxPanel
		];
	}

	bool SAnimGenOfflineKeyNavigationButtons::IsAddKeyEnabled() const
	{
		return IsEnabled() && CanAddKeyAttribute.Get(true);
	}

	FReply SAnimGenOfflineKeyNavigationButtons::OnAddKeyClicked()
	{
		if (!IsAddKeyEnabled())
		{
			return FReply::Handled();
		}
		return SKeyNavigationButtons::OnAddKeyClicked();
	}
}
