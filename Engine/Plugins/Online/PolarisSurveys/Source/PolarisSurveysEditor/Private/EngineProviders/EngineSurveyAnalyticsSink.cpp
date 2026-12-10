// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "EngineSurveyAnalyticsSink.h"

#include "AnalyticsEventAttribute.h"
#include "EngineAnalytics.h"
#include "Interfaces/IAnalyticsProvider.h"
#include "Policies/CondensedJsonPrintPolicy.h"
#include "Serialization/JsonWriter.h"
#include "SurveyAnswers.h"

DEFINE_LOG_CATEGORY_STATIC(LogSurveyEngineAnalytics, Warning, All);

namespace UE::Survey::EngineSurveyAnalyticsSinkHelpers::Private
{
	const TCHAR* const SurveyResponseEventName = TEXT("Editor.PRM.SurveyResponse");

	/** Serialize the full survey response as one bulk-JSON document (same shape as the UEFN sink). */
	FString BuildSurveyResponseJson(const FSurveyAnswers& Answers)
	{
		FString Json;
		const TSharedRef<TJsonWriter<TCHAR, TCondensedJsonPrintPolicy<TCHAR>>> Writer =
			TJsonWriterFactory<TCHAR, TCondensedJsonPrintPolicy<TCHAR>>::Create(&Json);

		Writer->WriteObjectStart();
		Writer->WriteValue(TEXT("surveyId"), Answers.SurveyId);
		Writer->WriteValue(TEXT("trackingId"), Answers.TrackingId);
		Writer->WriteValue(TEXT("complete"), Answers.bComplete);
		Writer->WriteArrayStart(TEXT("answers"));
		for (const FSurveyQuestionAnswer& Answer : Answers.Answers)
		{
			Writer->WriteObjectStart();
			Writer->WriteValue(TEXT("questionId"), Answer.QuestionId);
			// The NPS score is not emitted as its own field - it rides in selectedOptionIds as a string
			// (reporting coerces numeric values).
			Writer->WriteArrayStart(TEXT("selectedOptionIds"));
			for (const FString& OptionId : Answer.SelectedOptionIds)
			{
				Writer->WriteValue(OptionId);
			}
			Writer->WriteArrayEnd();
			// Free text / comments are DELIBERATELY NOT emitted: Epic data rules disallow storing user free
			// text, and the comment field is slated to become a "Post on the UE Forums" CTA (no text capture).
			// Excluding it here is a HARD GUARD - even if a survey accidentally sets allowComment=true before
			// that lands, no comment text can reach analytics. (CommentText is still collected + sanitized
			// in-memory; it simply never leaves the client. Re-add a line here only once storing it is allowed.)
			if (Answer.bContactOptIn)
			{
				Writer->WriteValue(TEXT("contactOptIn"), true);
			}
			if (Answer.bSkipped)
			{
				Writer->WriteValue(TEXT("skipped"), true);
			}
			Writer->WriteObjectEnd();
		}
		Writer->WriteArrayEnd();
		Writer->WriteObjectEnd();
		Writer->Close();
		return Json;
	}
}

void FEngineSurveyAnalyticsSink::RecordSurveyAnswers(const FSurveyAnswers& Answers)
{
	using namespace UE::Survey::EngineSurveyAnalyticsSinkHelpers::Private;

	FString ResponseJson = BuildSurveyResponseJson(Answers);

	UE_LOGF(LogSurveyEngineAnalytics, Verbose, "Survey response surveyId='%ls' trackingId='%ls': %ls",
		*Answers.SurveyId, *Answers.TrackingId, *ResponseJson);

	if (!FEngineAnalytics::IsAvailable())
	{
		UE_LOGF(LogSurveyEngineAnalytics, Verbose, "Engine analytics unavailable; survey response not sent.");
		return;
	}

	TArray<FAnalyticsEventAttribute> Attributes;
	Attributes.Emplace(TEXT("SurveyId"), Answers.SurveyId);
	Attributes.Emplace(TEXT("TrackingId"), Answers.TrackingId);
	Attributes.Emplace(TEXT("Complete"), Answers.bComplete);
	Attributes.Emplace(TEXT("Response"), FJsonFragment(MoveTemp(ResponseJson)));

	FEngineAnalytics::GetProvider().RecordEvent(SurveyResponseEventName, Attributes);
}