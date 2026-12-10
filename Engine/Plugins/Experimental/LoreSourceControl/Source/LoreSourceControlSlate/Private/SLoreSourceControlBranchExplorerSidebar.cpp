// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "SLoreSourceControlBranchExplorerSidebar.h"
#include "Framework/Text/PlainTextLayoutMarshaller.h"
#include "RevisionControlStyle/RevisionControlStyle.h"
#include "Styling/AppStyle.h"
#include "Styling/CoreStyle.h"
#include "Styling/SlateColor.h"
#include "Styling/SlateTypes.h"
#include "Widgets/Images/SImage.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/SLeafWidget.h"
#include "Widgets/Text/SlateTextBlockLayout.h"

/** Single line of text turned clockwise, laid out at its rotated size */
class SLoreBranchExplorerVerticalTextBlock : public SLeafWidget
{
public:
	SLATE_BEGIN_ARGS(SLoreBranchExplorerVerticalTextBlock)
		: _TextStyle(&FCoreStyle::Get().GetWidgetStyle<FTextBlockStyle>("NormalText"))
		{}
		SLATE_ATTRIBUTE(FText, Text)
		SLATE_STYLE_ARGUMENT(FTextBlockStyle, TextStyle)
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs)
	{
		Text = InArgs._Text;
		TextStyle = *InArgs._TextStyle;
		TextLayoutCache = MakeUnique<FSlateTextBlockLayout>(
			this, FTextBlockStyle::GetDefault(), TOptional<ETextShapingMethod>(), TOptional<ETextFlowDirection>(),
			FCreateSlateTextLayout(), FPlainTextLayoutMarshaller::Create(), nullptr);
		TextLayoutCache->SetTextOverflowPolicy(ETextOverflowPolicy::Ellipsis);
	}

	virtual int32 OnPaint(const FPaintArgs& Args, const FGeometry& AllottedGeometry, const FSlateRect& MyCullingRect, FSlateWindowElementList& OutDrawElements, int32 LayerId, const FWidgetStyle& InWidgetStyle, bool bParentEnabled) const override
	{
		// The text is laid out horizontally, then turned around the center of the vertical box it occupies
		const FVector2D LocalSize = AllottedGeometry.GetLocalSize();
		const FVector2D DesiredHorizontalTextSize = TextLayoutCache->GetDesiredSize();
		const FVector2D HorizontalTextSize(FMath::Min(DesiredHorizontalTextSize.X, LocalSize.Y), FMath::Min(DesiredHorizontalTextSize.Y, LocalSize.X));
		const FVector2D VerticalTextCenter = FVector2D(HorizontalTextSize.Y, HorizontalTextSize.X) / 2.0f;
		const FVector2D HorizontalTextPosition = VerticalTextCenter - HorizontalTextSize / 2.0f;

		const FSlateRenderTransform RotationTransform(FQuat2D(FMath::DegreesToRadians(90.f)));
		const FGeometry TextGeometry = AllottedGeometry.MakeChild(HorizontalTextSize, FSlateLayoutTransform(HorizontalTextPosition), RotationTransform, FVector2D(0.5f, 0.5f));

		return TextLayoutCache->OnPaint(Args, TextGeometry, MyCullingRect, OutDrawElements, LayerId, InWidgetStyle, ShouldBeEnabled(bParentEnabled));
	}

	virtual FVector2D ComputeDesiredSize(float LayoutScaleMultiplier) const override
	{
		const FVector2D DesiredHorizontalTextSize = TextLayoutCache->ComputeDesiredSize(
			FSlateTextBlockLayout::FWidgetDesiredSizeArgs(
				Text.Get(),
				FText(),
				0.0f,
				false,
				ETextWrappingPolicy::DefaultWrapping,
				ETextTransformPolicy::None,
				FMargin(),
				1.0f,
				true,
				ETextJustify::Left),
			LayoutScaleMultiplier, TextStyle);
		return FVector2D(DesiredHorizontalTextSize.Y, DesiredHorizontalTextSize.X);
	}

private:
	TAttribute<FText> Text;
	FTextBlockStyle TextStyle;
	TUniquePtr<FSlateTextBlockLayout> TextLayoutCache;
};

void SLoreSourceControlBranchExplorerSidebar::Construct(const FArguments& InArgs)
{
	IsPanelExpanded = InArgs._IsPanelExpanded;
	Edge = InArgs._Edge;

	ChildSlot
	[
		SNew(SBox)
		.WidthOverride(25.f)
		[
			SNew(SBorder)
			.BorderImage(FAppStyle::GetBrush("Brushes.Panel"))
			.Padding(0.f)
			[
				SNew(SButton)
				.ButtonStyle(FAppStyle::Get(), "SimpleButton")
				.HAlign(HAlign_Center)
				.VAlign(VAlign_Top)
				.ContentPadding(FMargin(0.f, 8.f))
				.OnClicked(InArgs._OnClicked)
				[
					SNew(SVerticalBox)
					+ SVerticalBox::Slot()
					.AutoHeight()
					.HAlign(HAlign_Center)
					[
						SNew(SLoreBranchExplorerVerticalTextBlock)
						.Text(InArgs._Label)
					]
					+ SVerticalBox::Slot()
					.AutoHeight()
					.HAlign(HAlign_Center)
					.Padding(0.f, 8.f, 0.f, 0.f)
					[
						SNew(SImage)
						.ColorAndOpacity(FSlateColor::UseForeground())
						.Image_Lambda([this]()
						{
							const bool bIsRightEdge = Edge == HAlign_Right;
							if (IsPanelExpanded.Get())
							{
								return FRevisionControlStyleManager::Get().GetBrush(bIsRightEdge ? "RevisionControl.BranchExplorer.SidePanelRightClose" : "RevisionControl.BranchExplorer.SidePanelLeftClose");
							}
							return FRevisionControlStyleManager::Get().GetBrush(bIsRightEdge ? "RevisionControl.BranchExplorer.SidePanelRightOpen" : "RevisionControl.BranchExplorer.SidePanelLeftOpen");
						})
					]
				]
			]
		]
	];
}
