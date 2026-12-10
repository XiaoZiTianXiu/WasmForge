// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "SNavigationToolColor.h"
#include "Engine/Engine.h"
#include "Extensions/IColorExtension.h"
#include "NavigationToolView.h"
#include "Widgets/Colors/SColorBlock.h"
#include "Widgets/Colors/SColorPicker.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/SNavigationToolTreeRow.h"

#define LOCTEXT_NAMESPACE "SNavigationToolColor"

namespace UE::SequenceNavigator
{

using namespace Sequencer;

class FColorDragDropOp : public FDragDropOperation
{
public:
	DRAG_DROP_OPERATOR_TYPE(FColorDragDropOp, FDragDropOperation)

	FColor Color;

	virtual TSharedPtr<SWidget> GetDefaultDecorator() const override
	{
		return SNullWidget::NullWidget;
	}

	static TSharedRef<FColorDragDropOp> New(const FColor& Color)
	{
		const TSharedRef<FColorDragDropOp> Operation = MakeShared<FColorDragDropOp>();
		Operation->Color = Color;
		Operation->Construct();
		return Operation;
	}
};

void SNavigationToolColor::Construct(const FArguments& InArgs
	, const FNavigationToolViewModelPtr& InItem
	, const TSharedRef<INavigationToolView>& InView
	, const TSharedRef<SNavigationToolTreeRow>& InRowWidget)
{
	WeakItem = InItem;
	WeakView = InView;
	WeakRowWidget = InRowWidget;

	SetColorAndOpacity(TAttribute<FLinearColor>(this, &SNavigationToolColor::GetStateColorAndOpacity));

	ChildSlot
	[
		SNew(SBox)
		.Padding(FMargin(6.f, 0.f, 0.f, 0.f))
		[
			SNew(SBorder)
			.Padding(0.f, 1.f)
			.BorderBackgroundColor(this, &SNavigationToolColor::GetBorderColor)
			[
				SNew(SColorBlock)
				.Color(this, &SNavigationToolColor::GetColorBlockColor)
				.IsEnabled_Lambda([this]()
					{
						return GetEditableItem().IsValid();
					})
				.Size(FVector2D(14.f, 22.f))
				.OnMouseButtonDown(this, &SNavigationToolColor::OnColorMouseButtonDown)
			]
		]
	];
}

FLinearColor SNavigationToolColor::GetColorBlockColor() const
{
	ItemColor = FColor();

	if (const FNavigationToolViewModelPtr Item = WeakItem.Pin())
	{
		if (const TViewModelPtr<IColorExtension> ColorExtension = Item.ImplicitCast())
		{
			ItemColor = ColorExtension->GetColor().Get(FColor());
		}
	}

	return ItemColor;
}

FSlateColor SNavigationToolColor::GetBorderColor() const
{
	if (IsHovered())
	{
		return FSlateColor::UseForeground();
	}
	return FSlateColor::UseSubduedForeground();
}

FLinearColor SNavigationToolColor::GetStateColorAndOpacity() const
{
	const FNavigationToolViewModelPtr Item = WeakItem.Pin();
	if (!Item.IsValid())
	{
		return FLinearColor::Transparent;
	}

	const TSharedPtr<INavigationToolView> ToolView = WeakView.Pin();
	if (!ToolView.IsValid())
	{
		return FLinearColor::Transparent;
	}

	const bool bIsSelected = ToolView->IsItemSelected(Item);

	const TSharedPtr<SNavigationToolTreeRow> Row = WeakRowWidget.Pin();

	const bool IsRowNotHovered = Row.IsValid() && !Row->IsHovered();

	// make the foreground brush transparent if it is not selected and it doesn't have an Item Color
	if (ItemColor == FColor() && IsRowNotHovered && !bIsSelected)
	{
		return FLinearColor::Transparent;
	}

	return FLinearColor::White;
}

FNavigationToolViewModelPtr SNavigationToolColor::GetEditableItem() const
{
	const FNavigationToolViewModelPtr Item = WeakItem.Pin();
	return (Item.IsValid() && Item->CanEdit()) ? Item : FNavigationToolViewModelPtr();
}

bool SNavigationToolColor::TrySetItemColor(const FColor& InColor) const
{
	// Reject writes to non-editable items. The swatch's enabled state blocks the click paths, but
	// color drag-and-drop reaches this directly.
	const FNavigationToolViewModelPtr Item = GetEditableItem();
	if (!Item.IsValid())
	{
		return false;
	}

	// Route through the item's color virtual so items that store their color outside the tool's
	// item color map (marks and mark ranges) receive the write
	if (const TViewModelPtr<IColorExtension> ColorExtension = Item.ImplicitCast())
	{
		ColorExtension->SetColor(InColor);
		return true;
	}

	return false;
}

FReply SNavigationToolColor::OnDragDetected(const FGeometry& InGeometry, const FPointerEvent& InPointerEvent)
{
	if (InPointerEvent.IsMouseButtonDown(EKeys::LeftMouseButton))
	{
		return FReply::Handled().BeginDragDrop(FColorDragDropOp::New(ItemColor));
	}

	return SCompoundWidget::OnDragDetected(InGeometry, InPointerEvent);
}

void SNavigationToolColor::OnDragEnter(const FGeometry& InGeometry, const FDragDropEvent& InDragDropEvent)
{
	if (const TSharedPtr<FColorDragDropOp> ColorOp = InDragDropEvent.GetOperationAs<FColorDragDropOp>())
	{
		TrySetItemColor(ColorOp->Color);
	}

	SCompoundWidget::OnDragEnter(InGeometry, InDragDropEvent);
}

FReply SNavigationToolColor::OnColorMouseButtonDown(const FGeometry& InGeometry, const FPointerEvent& InEvent)
{
	OpenColorPickerDialog();

	return FReply::Handled();
}

void SNavigationToolColor::OpenColorPickerDialog()
{
	const FLinearColor PreviousColor = ItemColor;

	FColorPickerArgs PickerArgs;
	PickerArgs.bUseAlpha = false;
	// Commit on each gesture's mouse-up rather than continuously, so transactional item colors
	// (e.g. mark colors) produce one undo entry per gesture instead of one per drag tick
	PickerArgs.bOnlyRefreshOnMouseUp = true;
	PickerArgs.DisplayGamma = TAttribute<float>::Create(TAttribute<float>::FGetter::CreateUObject(GEngine, &UEngine::GetDisplayGamma));
	PickerArgs.InitialColor = ItemColor;
	PickerArgs.ParentWidget = GetParentWidget();
	// Bind via CreateSP, not a raw this capture. The modeless picker outlives the click that opened it,
	// and can fire after the tree row hosting this widget is destroyed.
	PickerArgs.OnColorCommitted = FOnLinearColorValueChanged::CreateSP(this, &SNavigationToolColor::OnColorPickerCommitted);
	PickerArgs.OnColorPickerCancelled = FOnColorPickerCancelled::CreateSP(this, &SNavigationToolColor::OnColorPickerCancelled, PreviousColor);

	OpenColorPicker(PickerArgs);
}

void SNavigationToolColor::OnColorPickerCommitted(const FLinearColor InNewColor)
{
	TrySetItemColor(InNewColor.ToFColor(true));
}

void SNavigationToolColor::OnColorPickerCancelled(const FLinearColor InNewColor, const FLinearColor InPreviousColor)
{
	TrySetItemColor(InPreviousColor.ToFColor(true));
}

} // namespace UE::SequenceNavigator

#undef LOCTEXT_NAMESPACE
