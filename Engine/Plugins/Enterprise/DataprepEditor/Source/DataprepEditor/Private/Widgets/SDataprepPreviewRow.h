// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Widgets/SCompoundWidget.h"

struct FDataprepPreviewProcessingResult; 

/**
 * The widget to display the result of the filter preview
 */
class SDataprepPreviewRow : public SCompoundWidget
{
public:
	SLATE_BEGIN_ARGS(SDataprepPreviewRow) {}
		SLATE_ATTRIBUTE(FText, HighlightText)
	SLATE_END_ARGS();

	void Construct(const FArguments& InArgs, const TSharedPtr<FDataprepPreviewProcessingResult>& InPreviewData);

private:
	FText GetIcon() const;

	FText GetLabel() const;

	FSlateColor GetTextColor() const;

	TSharedPtr<FDataprepPreviewProcessingResult> PreviewData;
};
