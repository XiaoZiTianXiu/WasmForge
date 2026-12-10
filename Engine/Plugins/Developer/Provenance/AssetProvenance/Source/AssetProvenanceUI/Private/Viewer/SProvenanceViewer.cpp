// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Viewer/SProvenanceViewer.h"

#include "Fonts/SlateFontInfo.h"
#include "Framework/Text/TextLayout.h"
#include "Internationalization/Internationalization.h"
#include "Layout/Margin.h"
#include "Math/Color.h"
#include "Styling/AppStyle.h"
#include "Styling/SlateColor.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Layout/SScrollBox.h"
#include "Widgets/Layout/SSeparator.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/Text/STextBlock.h"

#define LOCTEXT_NAMESPACE "ProvenanceViewer"

namespace UE::AssetProvenanceUI::ProvenanceViewerDetail
{
static TSharedRef<SWidget> MakeWrappedText(const FText& InText, const FSlateFontInfo& InFont)
{
	return SNew(STextBlock)
		.Text(InText)
		.Font(InFont)
		.AutoWrapText(true)
		.WrappingPolicy(ETextWrappingPolicy::AllowPerCharacterWrapping);
}

static TSharedRef<SWidget> MakeNote(const FText& InText)
{
	return SNew(STextBlock)
		.Text(InText)
		.ColorAndOpacity(FSlateColor::UseSubduedForeground())
		.AutoWrapText(true)
		.WrappingPolicy(ETextWrappingPolicy::AllowPerCharacterWrapping);
}
}

namespace UE::AssetProvenanceUI
{
void SProvenanceViewer::Construct(const FArguments& InArgs, FProvenanceView InView)
{
	using namespace ProvenanceViewerDetail;

	const TSharedRef<SVerticalBox> Header = SNew(SVerticalBox)
		+ SVerticalBox::Slot()
		.AutoHeight()
		[
			MakeWrappedText(InView.AssetName, FAppStyle::GetFontStyle("HeadingExtraSmall"))
		]
		+ SVerticalBox::Slot()
		.AutoHeight()
		[
			MakeNote(InView.AssetPath)
		]
		+ SVerticalBox::Slot()
		.AutoHeight()
		.Padding(0.0f, 4.0f, 0.0f, 0.0f)
		[
			MakeWrappedText(InView.Summary, FAppStyle::GetFontStyle("NormalFont"))
		];

	if (InView.bRecordsGenerativeAI)
	{
		Header->AddSlot()
			.AutoHeight()
			.HAlign(HAlign_Left)
			.Padding(0.0f, 4.0f, 0.0f, 0.0f)
			[
				SNew(SBorder)
				.BorderImage(FAppStyle::GetBrush("WhiteBrush"))
				.BorderBackgroundColor(FLinearColor(0.45f, 0.2f, 0.7f))
				.Padding(FMargin(6.0f, 2.0f))
				[
					SNew(STextBlock)
					.Text(LOCTEXT("GenerativeAIUsed", "Generative AI used"))
					.ColorAndOpacity(FLinearColor::White)
				]
			];
	}

	const TSharedRef<SVerticalBox> Timeline = SNew(SVerticalBox);

	if (!InView.bHasManifests)
	{
		Timeline->AddSlot().AutoHeight()[ MakeNote(LOCTEXT("NoManifests", "This asset's provenance data holds no manifests.")) ];
	}
	else if (!InView.bHasHistory)
	{
		Timeline->AddSlot().AutoHeight()[ MakeNote(LOCTEXT("NoHistory", "Its history could not be determined, so every manifest is listed below.")) ];
	}

	for (const FProvenanceManifestView& Manifest : InView.Versions)
	{
		AddManifest(*Timeline, Manifest);
	}

	if (!InView.FromIngredients.IsEmpty())
	{
		Timeline->AddSlot()
			.AutoHeight()
			.Padding(0.0f, 8.0f, 0.0f, 4.0f)
			[
				SNew(SSeparator)
			];
		Timeline->AddSlot()
			.AutoHeight()
			[
				MakeWrappedText(LOCTEXT("FromIngredientsTitle", "Provenance carried by ingredients"), FAppStyle::GetFontStyle("NormalFontBold"))
			];

		for (const FProvenanceManifestView& Manifest : InView.FromIngredients)
		{
			AddManifest(*Timeline, Manifest);
		}
	}

	ChildSlot
	[
		SNew(SBorder)
		.BorderImage(FAppStyle::GetBrush("ToolPanel.GroupBorder"))
		.Padding(8.0f)
		[
			SNew(SVerticalBox)
			+ SVerticalBox::Slot()
			.AutoHeight()
			[
				Header
			]
			+ SVerticalBox::Slot()
			.AutoHeight()
			.Padding(0.0f, 8.0f)
			[
				SNew(SSeparator)
			]
			+ SVerticalBox::Slot()
			.FillHeight(1.0f)
			[
				SNew(SScrollBox)
				+ SScrollBox::Slot()
				[
					Timeline
				]
			]
		]
	];
}

void SProvenanceViewer::AddManifest(SVerticalBox& InBox, const FProvenanceManifestView& InManifest)
{
	using namespace ProvenanceViewerDetail;

	InBox.AddSlot()
		.AutoHeight()
		.Padding(0.0f, 6.0f, 0.0f, 2.0f)
		[
			MakeWrappedText(InManifest.Heading, FAppStyle::GetFontStyle("NormalFontBold"))
		];

	if (!InManifest.bIsReadable)
	{
		return;
	}

	if (InManifest.Actions.IsEmpty())
	{
		InBox.AddSlot().AutoHeight().Padding(16.0f, 0.0f, 0.0f, 0.0f)[ MakeNote(LOCTEXT("NothingRecorded", "Nothing recorded.")) ];
	}

	for (const ProvenanceDescribeUtils::FActionText& Action : InManifest.Actions)
	{
		const FText KindText = ProvenanceViewModelUtils::GetActionKindText(Action.ActionType);
		const FText ActionText = Action.Summary.IsEmpty()
			? KindText
			: FText::Format(LOCTEXT("ActionLine", "{0} - {1}"), KindText, FText::FromString(Action.Summary));
		InBox.AddSlot()
			.AutoHeight()
			.Padding(16.0f, 1.0f, 0.0f, 1.0f)
			[
				MakeWrappedText(ActionText, FAppStyle::GetFontStyle("NormalFont"))
			];

		for (const FString& DetailLine : Action.Detail)
		{
			InBox.AddSlot()
				.AutoHeight()
				.Padding(32.0f, 0.0f, 0.0f, 0.0f)
				[
					MakeNote(FText::FromString(DetailLine))
				];
		}
	}

	for (const FString& Disclosure : InManifest.Disclosures)
	{
		InBox.AddSlot()
			.AutoHeight()
			.Padding(16.0f, 1.0f, 0.0f, 1.0f)
			[
				MakeNote(FText::FromString(Disclosure))
			];
	}
}
}

#undef LOCTEXT_NAMESPACE
