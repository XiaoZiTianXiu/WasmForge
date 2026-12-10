// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "SDoodleEditorColorBar.h"
#include "DoodleEditorColor.h"
#include "DoodleEditorSettings.h"
#include "DoodleEditorStyle.h"
#include "Styling/AppStyle.h"
#include "Styling/SlateTypes.h"
#include "Widgets/Colors/SColorBlock.h"
#include "Widgets/Colors/SColorPicker.h"
#include "Widgets/Images/SImage.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/Views/SListView.h"

namespace UE::Doodle
{
namespace Private
{
namespace
{

constexpr float ColorBlockSize = 24.f;

} // Anonymous namespace
} // Private

void SEditorColorBar::Construct(const FArguments& InArgs)
{
	CustomColorItem.bAllowCustomizing = true;

	OnColorChanged = InArgs._OnColorChanged;

	if (InArgs._InitialColor.IsSet())
	{
		SetInitialColor(*InArgs._InitialColor);
	}

	if (UDoodleEditorSettings* const Settings = GetMutableDefault<UDoodleEditorSettings>())
	{
		Settings->OnSettingChanged().AddSPLambda(this,
			[this](UObject*, FPropertyChangedEvent&)
			{
				Refresh();
			});
	}

	ChildSlot
		.HAlign(HAlign_Fill)
		.VAlign(VAlign_Center)
		.Padding(6.f, 0.f, 0.f, 0.f)
		[
			SNew(SBox)
			.HAlign(HAlign_Center)
			.VAlign(VAlign_Center)
			[
				SAssignNew(ColorListView, SListView<TSharedRef<FEditorColorItem>>)
				.ListItemsSource(&ColorItems)
				.ListViewStyle(&FEditorStyle::Get().GetWidgetStyle<FTableViewStyle>("Toolbox.ColorBar.ListView"))
				.OnGenerateRow(this, &SEditorColorBar::OnGenerateRow)
				.OnSelectionChanged(this, &SEditorColorBar::OnSelectionChanged)
				.Orientation(EOrientation::Orient_Horizontal)
				.SelectionMode(ESelectionMode::Single)
				.ClearSelectionOnClick(false)
			]
		];

	Refresh();
}

void SEditorColorBar::Refresh()
{
	TConstArrayView<FDoodleEditorColor> SourceColors;

	if (const UDoodleEditorSettings* const Settings = GetDefault<UDoodleEditorSettings>())
	{
		SourceColors = Settings->GetColors();
		SourceColors = SourceColors.Left(UDoodleEditorSettings::MaxColorNum); // Only consider the colors up until the max limit
	}

	// An extra item is reserved for the custom color
	ColorItems.Reset(SourceColors.Num() + 1);

	for (const FDoodleEditorColor& SourceColor : SourceColors)
	{
		ColorItems.Add(MakeShared<FEditorColorItem>(FEditorColorItem
			{ 
				.Color = SourceColor
			}));
	}
	ColorItems.Add(MakeShared<FEditorColorItem>(CustomColorItem));

	TSharedPtr<FEditorColorItem> SelectedColor;
	for (const TSharedRef<FEditorColorItem>& ColorItem : ColorItems)
	{
		if (!ActiveColor.IsSet() || ColorItem->Color.GetId() == ActiveColor->GetId())
		{
			SelectedColor = ColorItem;
			break;
		}
	}

	if (ColorListView.IsValid())
	{
		if (SelectedColor.IsValid())
		{
			ColorListView->SetItemSelection(SelectedColor.ToSharedRef(), true);
		}
		ColorListView->RequestListRefresh();
	}
}

void SEditorColorBar::SetInitialColor(const FLinearColor& InColor)
{
	if (const UDoodleEditorSettings* const Settings = GetDefault<UDoodleEditorSettings>())
	{
		for (const FDoodleEditorColor& PresetColor : Settings->GetColors().Left(UDoodleEditorSettings::MaxColorNum))
		{
			if (PresetColor.GetColor().Equals(InColor))
			{
				ActiveColor = PresetColor;
				return;
			}
		}
	}

	CustomColorItem.Color = FDoodleEditorColor::CreateColor(InColor);
	ActiveColor = CustomColorItem.Color;
}

bool SEditorColorBar::IsColorActive(TSharedRef<FEditorColorItem> InItem) const
{
	return ActiveColor.IsSet()
		&& ActiveColor->GetId() == InItem->Color.GetId()
		&& ActiveColor->GetColor() == InItem->Color.GetColor();
}

void SEditorColorBar::OnSelectionChanged(TSharedPtr<FEditorColorItem> InItem, ESelectInfo::Type InSelectInfo)
{
	if (InItem.IsValid())
	{
		SetColorActive(InItem.ToSharedRef());
	}
}

void SEditorColorBar::SetColorActive(TSharedRef<FEditorColorItem> InItem)
{
	if (!IsColorActive(InItem))
	{
		ActiveColor = InItem->Color;
		OnColorChanged.ExecuteIfBound(*ActiveColor);
	}
}

TSharedRef<ITableRow> SEditorColorBar::OnGenerateRow(TSharedRef<FEditorColorItem> InItem, const TSharedRef<STableViewBase>& InOwner)
{
	TAttribute<FLinearColor> ColorAttribute;
	if (InItem->bAllowCustomizing)
	{
		ColorAttribute.Bind(InItem, &FEditorColorItem::GetColor);
	}
	else
	{
		ColorAttribute = InItem->Color.GetColor();
	}

	const TSharedRef<SHorizontalBox> HorizontalBox = SNew(SHorizontalBox)
		+ SHorizontalBox::Slot()
		.AutoWidth()
		[
			SNew(SBox)
			.WidthOverride(Private::ColorBlockSize)
			.HeightOverride(Private::ColorBlockSize)
			.Padding(FMargin(2.f, 2.f))
			[
				SNew(SColorBlock)
				.Color(ColorAttribute)
				.CornerRadius(FVector4(4.f, 4.f, 4.f, 4.f))
				.AlphaBackgroundBrush(FAppStyle::Get().GetBrush("ColorPicker.RoundedAlphaBackground"))
				.ShowBackgroundForAlpha(true)
			]
		];

	if (InItem->bAllowCustomizing)
	{
		HorizontalBox->AddSlot()
		.AutoWidth()
		[
			SNew(SButton)
			.ButtonStyle(FAppStyle::Get(), "SimpleButton")
			.OnClicked(this, &SEditorColorBar::OpenColorPicker, TWeakPtr<FEditorColorItem>(InItem))
			.ContentPadding(FMargin(0))
			.HAlign(HAlign_Center)
			.VAlign(VAlign_Center)
			[
				SNew(SImage)
				.ColorAndOpacity(FSlateColor::UseForeground())
				.DesiredSizeOverride(FVector2D(8.f, 8.f))
				.Image(FAppStyle::GetBrush("ComboButton.Arrow"))
			]
		];
	}

	return SNew(STableRow<TSharedRef<FEditorColorItem>>, InOwner)
		.Style(&FEditorStyle::Get().GetWidgetStyle<FTableRowStyle>("Toolbox.ColorBar.Row"))
		[
			HorizontalBox
		];
}

FReply SEditorColorBar::OpenColorPicker(TWeakPtr<FEditorColorItem> InItemWeak)
{
	const TSharedPtr<FEditorColorItem> ColorItem = InItemWeak.Pin();
	if (!ColorItem.IsValid() || !ensure(ColorItem->bAllowCustomizing)) // Picker should only be opened for entries that allow customizing
	{
		return FReply::Handled();
	}

	FColorPickerArgs PickerArgs;
	PickerArgs.bUseAlpha = false;
	PickerArgs.InitialColor = ColorItem->Color.GetColor();
	PickerArgs.OnColorCommitted = FOnLinearColorValueChanged::CreateSPLambda(this,
		[this, InItemWeak](FLinearColor InColor)
		{
			if (const TSharedPtr<FEditorColorItem> Item = InItemWeak.Pin())
			{
				const FLinearColor Color = Item->Color.GetColor();
				if (Color != InColor)
				{
					const FDoodleEditorColor NewColor = FDoodleEditorColor::CreateColor(InColor);
					if (Item->Color.GetId() == CustomColorItem.Color.GetId())
					{
						CustomColorItem.Color = NewColor;
					}
					Item->Color = NewColor;
					ColorListView->SetSelection(Item.ToSharedRef());
				}
			}
		});

	::OpenColorPicker(PickerArgs);
	return FReply::Handled();
}

} // UE::Doodle
