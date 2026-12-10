// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "ISurveyContextProvider.h" // FSurveyTargetingParameters
#include "Widgets/DeclarativeSyntaxSupport.h"
#include "Widgets/SCompoundWidget.h"

class SButton;
class SEditableTextBox;
class SMultiLineEditableTextBox;
class STextBlock;

/**
 * Dev-only tool to exercise the real POST /target query with hand-edited eligibility parameters and
 * inspect the raw JSON response before (optionally) piping it through the live survey pipeline.
 *
 * Fields are prefilled from the manager's context provider. "Run Query" performs the real request via
 * FSurveyManager::FetchSurveyForInspection and shows the raw (pretty-printed) body. "Pipe
 * Through System" then runs the full real path (parse + present + view interaction) on that body.
 * Not for shipping editors - registered alongside the rest of the survey dev test menu.
 */
class SSurveyQueryDebugWindow : public SCompoundWidget
{
public:
	SLATE_BEGIN_ARGS(SSurveyQueryDebugWindow) {}
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs);

private:
	FReply OnRunQueryClicked();
	FReply OnPipeThroughClicked();

	/** Gather the editable fields back into a parameters struct + product tag for the request. */
	FSurveyTargetingParameters GatherParameters() const;

	/** Enable "Pipe Through" only once we have a successful response body to feed it. */
	bool HasResponseBody() const { return bHasResponseBody; }

	/** Build the combined "REQUEST / RESPONSE" text shown in the display box. */
	FString ComposeDisplay(const FString& ResponseSection) const;

	// Editable parameter fields.
	TSharedPtr<SEditableTextBox> LanguageBox;
	TSharedPtr<SEditableTextBox> CountryBox;
	TSharedPtr<SEditableTextBox> PlatformBox;
	TSharedPtr<SEditableTextBox> SessionCountBox;
	TSharedPtr<SEditableTextBox> DaysSinceFirstUseBox;
	TSharedPtr<SEditableTextBox> AllowedContentTypesBox;
	TSharedPtr<SEditableTextBox> ProductTagBox;
	bool bIsInternalEpicUser = false;

	// Response display.
	TSharedPtr<SMultiLineEditableTextBox> ResponseBox;
	TSharedPtr<STextBlock> StatusText;

	/** The last request preview (verb + URL + headers + pretty body), shown above the response. */
	FString LastRequestBody;

	/** The last raw response body (unmodified) - what "Pipe Through" feeds to the manager. */
	FString LastResponseBody;
	bool bHasResponseBody = false;
};
