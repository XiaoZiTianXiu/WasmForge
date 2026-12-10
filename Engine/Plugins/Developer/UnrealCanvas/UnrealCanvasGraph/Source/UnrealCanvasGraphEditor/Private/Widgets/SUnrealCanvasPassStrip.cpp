// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Widgets/SUnrealCanvasPassStrip.h"

#include "Styling/AppStyle.h"
#include "Types/ISlateMetaData.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/Text/STextBlock.h"

#define LOCTEXT_NAMESPACE "SUnrealCanvasPassStrip"

void SUnrealCanvasPassStrip::Construct(const FArguments& InArgs)
{
	PassIds = InArgs._PassIds;
	ActivePass = InArgs._ActivePass;
	OnPassPicked = InArgs._OnPassPicked;

	// Empty rather than first-by-default: `FUnrealCanvasNodeResult` already draws its primary file when no
	// pass is chosen, and that file IS the first pass, so highlighting it here needs no separate
	// notion of a default.
	const FString Current = ActivePass.IsEmpty() && PassIds.Num() > 0 ? PassIds[0] : ActivePass;

	const TSharedRef<SHorizontalBox> Row = SNew(SHorizontalBox);

	for (const FString& PassId : PassIds)
	{
		const bool bIsActive = PassId.Equals(Current, ESearchCase::IgnoreCase);

		const TSharedRef<STextBlock> Label =
			SNew(STextBlock)
			.Text(FText::FromString(PassId))
			.TextStyle(FAppStyle::Get(), "SmallText");

		// Which pass is ON is carried by the button STYLE, and a style is the one thing neither a widget
		// snapshot nor a screenshot assertion can read -- so the active button's label, and only it, gets
		// a tag whose TEXT is the answer. Without it, "click Depth" and "Depth is now showing" are the
		// same assertion, and a picker that highlights nothing passes.
		if (bIsActive)
		{
			Label->AddMetadata(MakeShared<FTagMetaData>(TEXT("UnrealCanvas.PassStrip.Active")));
		}

		Row->AddSlot()
		.AutoWidth()
		.Padding(2.f, 0.f)
		[
			SNew(SButton)
			.ButtonStyle(FAppStyle::Get(), bIsActive ? "PrimaryButton" : "SimpleButton")
			.ContentPadding(FMargin(8.f, 1.f))
			.ToolTipText(FText::Format(LOCTEXT("PassTip", "Show the {0} pass."), FText::FromString(PassId)))
			// The tag carries the pass id, so a harness can click "Depth" without reading labels off a
			// screenshot -- and so an assertion names the pass rather than a button index.
			.AddMetaData<FTagMetaData>(FTagMetaData(*FString::Printf(TEXT("UnrealCanvas.Pass.%s"), *PassId)))
			.OnClicked_Lambda([this, PassId, bIsActive]
			{
				// Swallowed rather than re-fired: every caller responds by rebuilding its body, and
				// rebuilding to show what is already shown drops a live video back to its first frame.
				if (!bIsActive)
				{
					OnPassPicked.ExecuteIfBound(PassId);
				}
				return FReply::Handled();
			})
			[
				Label
			]
		];
	}

	ChildSlot
	[
		SNew(SBorder)
		// A backing plate, because in the node body this floats over the picture itself and pass names
		// are short, light text that vanishes against a bright render.
		.BorderImage(FAppStyle::GetBrush("Brushes.Panel"))
		.BorderBackgroundColor(FLinearColor(1.f, 1.f, 1.f, 0.85f))
		.Padding(FMargin(2.f, 1.f))
		.AddMetaData<FTagMetaData>(FTagMetaData(TEXT("UnrealCanvas.PassStrip")))
		[
			Row
		]
	];
}

#undef LOCTEXT_NAMESPACE
