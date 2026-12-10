// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "SSurveyQueryDebugWindow.h"

#include "Dom/JsonObject.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "Styling/AppStyle.h"
#include "SurveyManager.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Input/SCheckBox.h"
#include "Widgets/Input/SEditableTextBox.h"
#include "Widgets/Input/SMultiLineEditableTextBox.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Layout/SGridPanel.h"
#include "Widgets/Layout/SScrollBox.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/Text/STextBlock.h"

#define LOCTEXT_NAMESPACE "SSurveyQueryDebugWindow"

namespace UE::Survey::SSurveyQueryDebugWindowHelpers::Private
{
	// Re-serialize a JSON string with indentation for readability. Returns the original on parse failure
	// so a malformed/non-JSON response body is still shown verbatim.
	FString PrettyPrintJson(const FString& Raw)
	{
		TSharedPtr<FJsonObject> Root;
		const TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(Raw);
		if (!FJsonSerializer::Deserialize(Reader, Root) || !Root.IsValid())
		{
			return Raw; // not a JSON object (or malformed) - show verbatim
		}

		FString Pretty;
		const TSharedRef<TJsonWriter<TCHAR, TPrettyJsonPrintPolicy<TCHAR>>> Writer =
			TJsonWriterFactory<TCHAR, TPrettyJsonPrintPolicy<TCHAR>>::Create(&Pretty);
		if (!FJsonSerializer::Serialize(Root.ToSharedRef(), Writer))
		{
			return Raw;
		}
		return Pretty;
	}

	TSharedRef<SWidget> MakeFieldLabel(const FText& Label)
	{
		return SNew(STextBlock).Text(Label).Font(FCoreStyle::GetDefaultFontStyle("Regular", 9));
	}
}

void SSurveyQueryDebugWindow::Construct(const FArguments& InArgs)
{
	using namespace UE::Survey::SSurveyQueryDebugWindowHelpers::Private;

	// Prefill from the manager's current context provider so the fields show what a real request sends.
	FSurveyTargetingParameters Params;
	FString ProductTag = TEXT("Product.UE5");
	if (const ISurveyContextProvider* Context = FSurveyManager::Get()->GetContextProvider())
	{
		Params = Context->GetTargetingParameters();
		ProductTag = Context->GetProductTag();
	}
	bIsInternalEpicUser = Params.bIsInternalEpicUser;

	const FText OmitHint = LOCTEXT("OmitHint", "(blank = omit)");
	auto NumOrBlank = [](int32 Value) { return Value == INDEX_NONE ? FText::GetEmpty() : FText::AsNumber(Value); };

	TSharedRef<SGridPanel> Grid = SNew(SGridPanel).FillColumn(1, 1.0f);
	int32 Row = 0;
	auto AddField = [&](const FText& Label, TSharedPtr<SEditableTextBox>& OutBox, const FText& InitialValue, const FText& Hint)
	{
		Grid->AddSlot(0, Row).Padding(4.0f).VAlign(VAlign_Center)[ MakeFieldLabel(Label) ];
		Grid->AddSlot(1, Row).Padding(4.0f)
		[
			SAssignNew(OutBox, SEditableTextBox).Text(InitialValue).HintText(Hint)
		];
		++Row;
	};

	AddField(LOCTEXT("Language", "language"), LanguageBox, FText::FromString(Params.Language), FText::GetEmpty());
	AddField(LOCTEXT("Country", "country"), CountryBox, FText::FromString(Params.Country), OmitHint);
	AddField(LOCTEXT("Platform", "platform"), PlatformBox, FText::FromString(Params.Platform), OmitHint);
	AddField(LOCTEXT("SessionCount", "sessionCount"), SessionCountBox, NumOrBlank(Params.SessionCount), OmitHint);
	AddField(LOCTEXT("DaysSinceFirstUse", "daysSinceFirstUse"), DaysSinceFirstUseBox, NumOrBlank(Params.DaysSinceFirstUse), OmitHint);
	AddField(LOCTEXT("AllowedContentTypes", "allowedContentTypes"), AllowedContentTypesBox,
		FText::FromString(FString::Join(Params.AllowedContentTypes, TEXT(","))), LOCTEXT("CsvHint", "comma-separated"));
	AddField(LOCTEXT("ProductTag", "tag (product)"), ProductTagBox, FText::FromString(ProductTag), FText::GetEmpty());

	// isInternalEpicUser checkbox row.
	Grid->AddSlot(0, Row).Padding(4.0f).VAlign(VAlign_Center)[ MakeFieldLabel(LOCTEXT("IsInternal", "isInternalEpicUser")) ];
	Grid->AddSlot(1, Row).Padding(4.0f)
	[
		SNew(SCheckBox)
		.IsChecked(bIsInternalEpicUser ? ECheckBoxState::Checked : ECheckBoxState::Unchecked)
		.OnCheckStateChanged_Lambda([this](ECheckBoxState State){ bIsInternalEpicUser = (State == ECheckBoxState::Checked); })
		[
			SNew(STextBlock).Text(LOCTEXT("IsInternalNote", "eligibility requires false"))
			.Font(FCoreStyle::GetDefaultFontStyle("Italic", 8))
		]
	];

	ChildSlot
	[
		SNew(SBox).MinDesiredWidth(560.0f).Padding(10.0f)
		[
			SNew(SVerticalBox)

			// Parameter grid.
			+ SVerticalBox::Slot().AutoHeight()[ Grid ]

			// Action buttons.
			+ SVerticalBox::Slot().AutoHeight().Padding(0.0f, 8.0f)
			[
				SNew(SHorizontalBox)
				+ SHorizontalBox::Slot().AutoWidth().Padding(0.0f, 0.0f, 6.0f, 0.0f)
				[
					SNew(SButton)
					.Text(LOCTEXT("RunQuery", "Run Query"))
					.OnClicked(this, &SSurveyQueryDebugWindow::OnRunQueryClicked)
				]
				+ SHorizontalBox::Slot().AutoWidth()
				[
					SNew(SButton)
					.Text(LOCTEXT("PipeThrough", "Pipe Through System"))
					.IsEnabled_Lambda([this]() { return HasResponseBody(); })
					.OnClicked(this, &SSurveyQueryDebugWindow::OnPipeThroughClicked)
				]
			]

			// Status line.
			+ SVerticalBox::Slot().AutoHeight().Padding(0.0f, 0.0f, 0.0f, 4.0f)
			[
				SAssignNew(StatusText, STextBlock)
				.Text(LOCTEXT("StatusReady", "Edit parameters and Run Query."))
				.AutoWrapText(true)
				.Font(FCoreStyle::GetDefaultFontStyle("Regular", 8))
			]

			// Scrollable raw response.
			+ SVerticalBox::Slot().FillHeight(1.0f).MinHeight(220.0f)
			[
				SAssignNew(ResponseBox, SMultiLineEditableTextBox)
				.IsReadOnly(true)
				.AllowMultiLine(true)
				.Text(FText::GetEmpty())
				.HintText(LOCTEXT("ResponseHint", "Run Query to see the outgoing request and the /target response here."))
			]
		]
	];
}

FSurveyTargetingParameters SSurveyQueryDebugWindow::GatherParameters() const
{
	FSurveyTargetingParameters Params;
	Params.Language = LanguageBox->GetText().ToString().TrimStartAndEnd();
	Params.Country = CountryBox->GetText().ToString().TrimStartAndEnd();
	Params.Platform = PlatformBox->GetText().ToString().TrimStartAndEnd();

	auto ParseIntOrOmit = [](const TSharedPtr<SEditableTextBox>& Box) -> int32
	{
		const FString Text = Box->GetText().ToString().TrimStartAndEnd();
		return Text.IsEmpty() ? INDEX_NONE : FCString::Atoi(*Text);
	};
	Params.SessionCount = ParseIntOrOmit(SessionCountBox);
	Params.DaysSinceFirstUse = ParseIntOrOmit(DaysSinceFirstUseBox);

	const FString Csv = AllowedContentTypesBox->GetText().ToString();
	Csv.ParseIntoArray(Params.AllowedContentTypes, TEXT(","), /*CullEmpty*/ true);
	for (FString& Entry : Params.AllowedContentTypes)
	{
		Entry.TrimStartAndEndInline();
	}

	Params.bIsInternalEpicUser = bIsInternalEpicUser;
	return Params;
}

FReply SSurveyQueryDebugWindow::OnRunQueryClicked()
{
	using namespace UE::Survey::SSurveyQueryDebugWindowHelpers::Private;

	StatusText->SetText(LOCTEXT("StatusQuerying", "Querying /target..."));
	bHasResponseBody = false;

	const FSurveyTargetingParameters Params = GatherParameters();
	const FString ProductTag = ProductTagBox->GetText().ToString().TrimStartAndEnd();

	// Build and show the exact outgoing request first (verb, URL, headers, body), so a malformed field
	// is visible immediately - even before (or independent of) the response. Set before the fetch so the
	// callback (which may fire synchronously, e.g. no token) sees the request.
	LastRequestBody = FSurveyManager::Get()->BuildInspectionRequestPreview(Params, ProductTag);
	ResponseBox->SetText(FText::FromString(ComposeDisplay(TEXT("(awaiting response...)"))));

	TWeakPtr<SSurveyQueryDebugWindow> WeakSelf = SharedThis(this);
	FSurveyManager::Get()->FetchSurveyForInspection(Params, ProductTag,
		FOnSurveyRawResponse::CreateLambda([WeakSelf](bool bSuccess, int32 HttpCode, const FString& Body)
		{
			TSharedPtr<SSurveyQueryDebugWindow> Self = WeakSelf.Pin();
			if (!Self.IsValid())
			{
				return;
			}

			if (!bSuccess)
			{
				Self->StatusText->SetText(FText::Format(LOCTEXT("StatusFailedFmt", "Query failed: {0}"), FText::FromString(Body)));
				Self->ResponseBox->SetText(FText::FromString(Self->ComposeDisplay(Body)));
				return;
			}

			if (HttpCode == 204 || Body.TrimStartAndEnd().IsEmpty())
			{
				Self->StatusText->SetText(LOCTEXT("StatusNoSurvey", "HTTP 204 / empty - no survey eligible for these parameters."));
				Self->ResponseBox->SetText(FText::FromString(Self->ComposeDisplay(TEXT("HTTP 204 / empty - no survey eligible."))));
				Self->bHasResponseBody = false;
				return;
			}

			Self->LastResponseBody = Body;
			Self->bHasResponseBody = true;
			Self->ResponseBox->SetText(FText::FromString(Self->ComposeDisplay(PrettyPrintJson(Body))));
			Self->StatusText->SetText(FText::Format(LOCTEXT("StatusOkFmt", "HTTP {0} - response received. Pipe Through to present it."), FText::AsNumber(HttpCode)));
		}));

	return FReply::Handled();
}

FString SSurveyQueryDebugWindow::ComposeDisplay(const FString& ResponseSection) const
{
	return FString::Printf(
		TEXT("===== REQUEST =====\n%s\n\n===== RESPONSE =====\n%s"),
		*LastRequestBody, *ResponseSection);
}

FReply SSurveyQueryDebugWindow::OnPipeThroughClicked()
{
	if (!bHasResponseBody)
	{
		return FReply::Handled();
	}

	const ESurveyPresentResult Result = FSurveyManager::Get()->PresentRawResponse(LastResponseBody);
	switch (Result)
	{
	case ESurveyPresentResult::Presented:
		StatusText->SetText(LOCTEXT("StatusPresented", "Presented through the real pipeline (view interaction dispatched, fire-and-forget)."));
		break;
	case ESurveyPresentResult::NoSurvey:
		StatusText->SetText(LOCTEXT("StatusEmpty", "Parsed OK but contentItems was empty - nothing to present."));
		break;
	case ESurveyPresentResult::ParseFailed:
		StatusText->SetText(LOCTEXT("StatusParseFail", "Could not parse the response body."));
		break;
	case ESurveyPresentResult::NotPresented:
		StatusText->SetText(LOCTEXT("StatusNotPresented", "Parsed OK but couldn't be presented - no live UI (headless / Slate not up), or surface creation failed (any prior survey was closed); no view event."));
		break;
	}
	return FReply::Handled();
}

#undef LOCTEXT_NAMESPACE
