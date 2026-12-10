// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"

struct FSurvey;
struct FSurveyQuestion;
class FJsonObject;
class FJsonValue;

/**
 * Parses a Polaris POST /target response body into the FSurvey content tree (SurveyModel.h).
 *
 * The response is a self-contained tree; each option declares its own followUpQuestions inline,
 * so a single parse yields the complete question graph with no further round-trips. Concrete
 * question types are discriminated by the JSON `_type` field. Parsing is tolerant of missing
 * optional fields and returns false when no survey is eligible (empty contentItems).
 */
class FSurveyResponseParser
{
public:
	/**
	 * Parse the full /target response body.
	 * @param ResponseBody  Raw JSON string from the HTTP response.
	 * @param OutSurvey     Populated on success (OutSurvey.bIsValid set true).
	 * @return true if a survey was parsed; false if the body was empty/invalid or contentItems was empty.
	 */
	POLARISSURVEYS_API static bool ParseTargetResponse(const FString& ResponseBody, FSurvey& OutSurvey);

	/** Parse just a Survey `contentFields` object (used by the test menu's embedded sample). */
	static bool ParseSurveyFields(const TSharedRef<FJsonObject>& ContentFields, FSurvey& OutSurvey);

private:
	/** Build a concrete question from a question JSON object, dispatching on `_type`. Returns null on unknown type. */
	static TSharedPtr<FSurveyQuestion> ParseQuestion(const TSharedRef<FJsonObject>& QuestionObj);

	/** Parse an array of question objects into the model's question list (skips any that fail). */
	static void ParseQuestionArray(const TArray<TSharedPtr<FJsonValue>>& JsonQuestions, TArray<TSharedRef<FSurveyQuestion>>& OutQuestions);

	/** Read an option object's `followUpQuestions` array into OutFollowUps. */
	static void ParseFollowUps(const TSharedRef<FJsonObject>& OptionObj, TArray<TSharedRef<FSurveyQuestion>>& OutFollowUps);

	/** Populate the fields shared by every question (id/title/subtitle/required). */
	static void ParseSharedQuestionFields(const TSharedRef<FJsonObject>& QuestionObj, FSurveyQuestion& OutQuestion);
};
