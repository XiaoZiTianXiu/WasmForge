// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UnrealCanvasTextPreviewFactory.h"

#include "Styling/AppStyle.h"
#include "Widgets/Layout/SScrollBox.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/Text/STextBlock.h"

#define LOCTEXT_NAMESPACE "UnrealCanvasTextPreview"

namespace
{
	/**
	 * How much of a long answer a node tile lays out.
	 *
	 * Slate wraps the whole string whether or not it can be seen, so an LLM result of a few tens of
	 * kilobytes costs a full text layout every time its node comes into view -- dozens of times over
	 * on a canvas full of them. The tile only ever shows a few lines, so laying out more than this
	 * buys nothing at all.
	 */
	constexpr int32 TileCharacterBudget = 1200;
}

FName FUnrealCanvasTextPreviewFactory::StaticFactoryName()
{
	static const FName Name(TEXT("UnrealCanvasTextPreview"));
	return Name;
}

bool FUnrealCanvasTextPreviewFactory::CanPreview(const FUnrealCanvasPreviewContext& Context) const
{
	// Whitespace-only text is treated as no text: a node whose prompt is a stray newline should look
	// empty, not like a preview that failed to draw.
	return !Context.Text.TrimStartAndEnd().IsEmpty();
}

TSharedRef<SWidget> FUnrealCanvasTextPreviewFactory::MakePreview(const FUnrealCanvasPreviewContext& Context)
{
	const bool bIsTile = Context.DesiredMaxDim > 0;

	if (!bIsTile)
	{
		// Full view: all of it, scrollable. This is where a user actually reads an LLM answer.
		return SNew(SScrollBox)
			+ SScrollBox::Slot()
			.Padding(8.f)
			[
				SNew(STextBlock)
				.Text(FText::FromString(Context.Text))
				.AutoWrapText(true)
			];
	}

	FString Shown = Context.Text.TrimStartAndEnd();
	if (Shown.Len() > TileCharacterBudget)
	{
		// The ellipsis is the point: silently cutting a prompt off mid-sentence reads as a truncated
		// result rather than a truncated *view* of one, and those are very different bugs to chase.
		Shown = Shown.Left(TileCharacterBudget) + TEXT("…");
	}

	return SNew(SVerticalBox)
		+ SVerticalBox::Slot()
		.FillHeight(1.f)
		.Padding(6.f, 4.f)
		[
			SNew(STextBlock)
			.Text(FText::FromString(Shown))
			.TextStyle(FAppStyle::Get(), "SmallText")
			.AutoWrapText(true)
			// Clipped rather than scrolled: a scroll box in a node body swallows the wheel, and the
			// wheel is how the canvas zooms.
			.Clipping(EWidgetClipping::ClipToBounds)
		];
}

#undef LOCTEXT_NAMESPACE
