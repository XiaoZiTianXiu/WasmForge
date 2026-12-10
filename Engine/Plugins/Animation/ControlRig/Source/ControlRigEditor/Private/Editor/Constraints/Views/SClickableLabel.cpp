// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "SClickableLabel.h"

#include "Styling/AppStyle.h"
#include "Styling/StyleDefaults.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Text/STextBlock.h"

namespace UE::ControlRigEditor
{
void SClickableLabel::Construct(const FArguments& InArgs)
{
	OnClicked = InArgs._OnClicked;

	ChildSlot
	[
		SNew(SBorder)
		.BorderImage(this, &SClickableLabel::GetBorderBrush)
		.Padding(FMargin(4.f, 1.f))
		.VAlign(VAlign_Center)
		.Cursor(EMouseCursor::Hand)
		.OnMouseButtonDown(this, &SClickableLabel::OnLabelMouseButtonDown)
		[
			SNew(STextBlock)
			.Font(InArgs._Font)
			.Text(InArgs._Text)
			.OverflowPolicy(InArgs._OverflowPolicy)
		]
	];
}

const FSlateBrush* SClickableLabel::GetBorderBrush() const
{
	return IsHovered() ? FAppStyle::Get().GetBrush("Brushes.Hover") : FStyleDefaults::GetNoBrush();
}

FReply SClickableLabel::OnLabelMouseButtonDown(const FGeometry& MyGeometry, const FPointerEvent& MouseEvent)
{
	if (MouseEvent.GetEffectingButton() != EKeys::LeftMouseButton)
	{
		return FReply::Unhandled();
	}

	OnClicked.ExecuteIfBound();
	return FReply::Handled();
}
}
