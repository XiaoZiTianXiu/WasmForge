// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "SurveyResponseParser.h"

#include "Algo/Unique.h"
#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "SurveyModel.h"

DEFINE_LOG_CATEGORY_STATIC(LogSurveyParser, Warning, All);

ESurveyQuestionType SurveyQuestionTypeFromString(const FString& TypeName)
{
	if (TypeName == TEXT("NPSScoreQuestion"))
	{
		return ESurveyQuestionType::NPSScore;
	}
	if (TypeName == TEXT("MultiSelectQuestion"))
	{
		return ESurveyQuestionType::MultiSelect;
	}
	if (TypeName == TEXT("SingleSelectQuestion"))
	{
		return ESurveyQuestionType::SingleSelect;
	}
	if (TypeName == TEXT("OpenTextQuestion"))
	{
		return ESurveyQuestionType::OpenText;
	}
	if (TypeName == TEXT("RankingQuestion"))
	{
		return ESurveyQuestionType::Ranking;
	}
	return ESurveyQuestionType::Unknown;
}

namespace UE::Survey::FSurveyResponseParserHelpers::Private
{
	/** Polaris pre-localizes text fields via the `language` parameter, so we wrap as a culture-invariant display string. */
	FText ReadText(const TSharedRef<FJsonObject>& Obj, const TCHAR* Field)
	{
		FString Value;
		if (Obj->TryGetStringField(Field, Value))
		{
			return FText::FromString(Value);
		}
		return FText::GetEmpty();
	}

	ENPSCategory NPSCategoryFromString(const FString& Category)
	{
		if (Category == TEXT("detractor"))
		{
			return ENPSCategory::Detractor;
		}
		if (Category == TEXT("passive"))
		{
			return ENPSCategory::Passive;
		}
		if (Category == TEXT("promoter"))
		{
			return ENPSCategory::Promoter;
		}
		return ENPSCategory::Unspecified;
	}

	// Two options carry "the same" follow-up if they reference the same follow-up question id list.
	bool FollowUpsMatch(const FSurveyOptionBase& A, const FSurveyOptionBase& B)
	{
		if (A.FollowUpQuestions.Num() != B.FollowUpQuestions.Num())
		{
			return false;
		}
		for (int32 Index = 0; Index < A.FollowUpQuestions.Num(); ++Index)
		{
			if (A.FollowUpQuestions[Index]->Id != B.FollowUpQuestions[Index]->Id)
			{
				return false;
			}
		}
		return true;
	}

	// NPS scores occupy a small fixed range. Authored option values are clamped to it at parse time so a
	// malformed or typo'd value (e.g. 1000000, or two values whose difference overflows int32) can't drive
	// NormalizeNPSScoreOptions to reserve/synthesize a huge option array. The short 1-5 scale stays valid
	// since it sits inside [0, 10].
	constexpr int32 NPSMinScoreValue = 0;
	constexpr int32 NPSMaxScoreValue = 10;

	// Operators may author an NPS scale as just the values that change (e.g. range endpoints), leaving
	// gaps. Fill every missing integer between the lowest and highest provided value by inheriting from
	// the two wrapping anchors: a property shared by both anchors is used as-is; on a mismatch we take
	// the higher value's (pending a firmer rule). This lets the sequencer match any clicked score and
	// lets the renderer draw a contiguous scale. Synthesized values get no label (no tooltip).
	void NormalizeNPSScoreOptions(FNPSScoreQuestion& Question)
	{
		if (Question.Options.Num() < 2)
		{
			return;
		}

		Question.Options.Sort([](const FNPSScoreOption& A, const FNPSScoreOption& B) { return A.Value < B.Value; });

		// Collapse duplicate score values (keep the first of each). Malformed input with repeated values
		// would otherwise stall the gap-fill cursor below and silently drop later, distinct options. The
		// options are already sorted, so equal values are adjacent: Algo::Unique shifts the duplicates to
		// the end and returns the kept count, which SetNum chops off.
		const int32 OriginalNum = Question.Options.Num();
		const int32 UniqueCount = Algo::Unique(Question.Options,
			[](const FNPSScoreOption& A, const FNPSScoreOption& B) { return A.Value == B.Value; });
		if (UniqueCount < OriginalNum)
		{
			UE_LOGF(LogSurveyParser, Warning,
				"Survey: NPS question '%ls' had %d duplicate score value(s). The first of each was kept.",
				*Question.Id, OriginalNum - UniqueCount);
			Question.Options.SetNum(UniqueCount);
		}

		const int32 MinValue = Question.Options[0].Value;
		const int32 MaxValue = Question.Options.Last().Value;
		if (MaxValue - MinValue + 1 == Question.Options.Num())
		{
			return; // already contiguous, no gaps
		}

		TArray<FNPSScoreOption> Filled;
		Filled.Reserve(MaxValue - MinValue + 1);

		int32 Cursor = 0;
		for (int32 Value = MinValue; Value <= MaxValue; ++Value)
		{
			if (Cursor < Question.Options.Num() && Question.Options[Cursor].Value == Value)
			{
				Filled.Add(Question.Options[Cursor]);
				++Cursor;
				continue;
			}

			const FNPSScoreOption& Lo = Question.Options[Cursor - 1]; // nearest provided below
			const FNPSScoreOption& Hi = Question.Options[Cursor];     // nearest provided above

			FNPSScoreOption Synth;
			Synth.Value = Value;
			Synth.Category = (Lo.Category == Hi.Category) ? Lo.Category : Hi.Category;
			Synth.FollowUpQuestions = FollowUpsMatch(Lo, Hi) ? Lo.FollowUpQuestions : Hi.FollowUpQuestions;
			Filled.Add(MoveTemp(Synth));
		}

		Question.Options = MoveTemp(Filled);
	}
}

bool FSurveyResponseParser::ParseTargetResponse(const FString& ResponseBody, FSurvey& OutSurvey)
{
	if (ResponseBody.IsEmpty())
	{
		return false;
	}

	const TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(ResponseBody);
	TSharedPtr<FJsonObject> Root;
	if (!FJsonSerializer::Deserialize(Reader, Root) || !Root.IsValid())
	{
		UE_LOGF(LogSurveyParser, Warning, "Survey: failed to deserialize /target response body.");
		return false;
	}

	const TArray<TSharedPtr<FJsonValue>>* ContentItems = nullptr;
	if (!Root->TryGetArrayField(TEXT("contentItems"), ContentItems) || ContentItems->Num() == 0)
	{
		// Empty contentItems => no survey is eligible for this user. Not an error.
		return false;
	}

	// maxItems is 1 per experience, so we take the first content item.
	const TSharedPtr<FJsonObject>* ItemObj = nullptr;
	if (!(*ContentItems)[0]->TryGetObject(ItemObj))
	{
		return false;
	}

	const TSharedPtr<FJsonObject>* ContentFields = nullptr;
	if (!(*ItemObj)->TryGetObjectField(TEXT("contentFields"), ContentFields))
	{
		return false;
	}

	if (!ParseSurveyFields(ContentFields->ToSharedRef(), OutSurvey))
	{
		return false;
	}

	// trackingId (+ optional locations) live on the placement, alongside the content. trackingId is
	// used in all interaction events; locations are the UI surfaces the survey is eligible to render in.
	const TArray<TSharedPtr<FJsonValue>>* Placements = nullptr;
	if ((*ItemObj)->TryGetArrayField(TEXT("placements"), Placements) && Placements->Num() > 0)
	{
		const TSharedPtr<FJsonObject>* PlacementObj = nullptr;
		if ((*Placements)[0]->TryGetObject(PlacementObj))
		{
			(*PlacementObj)->TryGetStringField(TEXT("trackingId"), OutSurvey.TrackingId);

			const TArray<TSharedPtr<FJsonValue>>* Locations = nullptr;
			if ((*PlacementObj)->TryGetArrayField(TEXT("locations"), Locations))
			{
				for (const TSharedPtr<FJsonValue>& LocationValue : *Locations)
				{
					FString Location;
					if (LocationValue.IsValid() && LocationValue->TryGetString(Location))
					{
						OutSurvey.Locations.Add(Location);
					}
				}
			}
		}
	}

	return true;
}

bool FSurveyResponseParser::ParseSurveyFields(const TSharedRef<FJsonObject>& ContentFields, FSurvey& OutSurvey)
{
	using namespace UE::Survey::FSurveyResponseParserHelpers::Private;

	ContentFields->TryGetStringField(TEXT("id"), OutSurvey.Id);
	ContentFields->TryGetStringField(TEXT("name"), OutSurvey.Name);
	OutSurvey.IntroTitle    = ReadText(ContentFields, TEXT("introTitle"));
	OutSurvey.IntroBody     = ReadText(ContentFields, TEXT("introBody"));
	OutSurvey.ThankYouTitle = ReadText(ContentFields, TEXT("thankYouTitle"));
	OutSurvey.ThankYouBody  = ReadText(ContentFields, TEXT("thankYouBody"));

	const TArray<TSharedPtr<FJsonValue>>* Questions = nullptr;
	if (ContentFields->TryGetArrayField(TEXT("questions"), Questions))
	{
		ParseQuestionArray(*Questions, OutSurvey.Questions);
	}

	OutSurvey.bIsValid = OutSurvey.Questions.Num() > 0;
	return OutSurvey.bIsValid;
}

void FSurveyResponseParser::ParseQuestionArray(const TArray<TSharedPtr<FJsonValue>>& JsonQuestions, TArray<TSharedRef<FSurveyQuestion>>& OutQuestions)
{
	for (const TSharedPtr<FJsonValue>& QuestionValue : JsonQuestions)
	{
		const TSharedPtr<FJsonObject>* QuestionObj = nullptr;
		if (QuestionValue.IsValid() && QuestionValue->TryGetObject(QuestionObj))
		{
			if (TSharedPtr<FSurveyQuestion> Parsed = ParseQuestion(QuestionObj->ToSharedRef()))
			{
				OutQuestions.Add(Parsed.ToSharedRef());
			}
		}
	}
}

void FSurveyResponseParser::ParseSharedQuestionFields(const TSharedRef<FJsonObject>& QuestionObj, FSurveyQuestion& OutQuestion)
{
	using namespace UE::Survey::FSurveyResponseParserHelpers::Private;

	QuestionObj->TryGetStringField(TEXT("id"), OutQuestion.Id);
	OutQuestion.Title    = ReadText(QuestionObj, TEXT("title"));
	OutQuestion.Subtitle = ReadText(QuestionObj, TEXT("subtitle"));
	QuestionObj->TryGetBoolField(TEXT("required"), OutQuestion.bRequired);
}

void FSurveyResponseParser::ParseFollowUps(const TSharedRef<FJsonObject>& OptionObj, TArray<TSharedRef<FSurveyQuestion>>& OutFollowUps)
{
	const TArray<TSharedPtr<FJsonValue>>* FollowUps = nullptr;
	if (OptionObj->TryGetArrayField(TEXT("followUpQuestions"), FollowUps))
	{
		ParseQuestionArray(*FollowUps, OutFollowUps);
	}
}

TSharedPtr<FSurveyQuestion> FSurveyResponseParser::ParseQuestion(const TSharedRef<FJsonObject>& QuestionObj)
{
	using namespace UE::Survey::FSurveyResponseParserHelpers::Private;

	FString TypeName;
	QuestionObj->TryGetStringField(TEXT("_type"), TypeName);
	const ESurveyQuestionType Type = SurveyQuestionTypeFromString(TypeName);

	switch (Type)
	{
	case ESurveyQuestionType::NPSScore:
	{
		TSharedRef<FNPSScoreQuestion> Question = MakeShared<FNPSScoreQuestion>();
		ParseSharedQuestionFields(QuestionObj, *Question);
		QuestionObj->TryGetBoolField(TEXT("allowComment"), Question->bAllowComment);
		Question->CommentPrompt = ReadText(QuestionObj, TEXT("commentPrompt"));
		QuestionObj->TryGetBoolField(TEXT("allowContactOptIn"), Question->bAllowContactOptIn);
		Question->ContactOptInLabel = ReadText(QuestionObj, TEXT("contactOptInLabel"));

		const TArray<TSharedPtr<FJsonValue>>* Options = nullptr;
		if (QuestionObj->TryGetArrayField(TEXT("options"), Options))
		{
			for (const TSharedPtr<FJsonValue>& OptionValue : *Options)
			{
				const TSharedPtr<FJsonObject>* OptionObjPtr = nullptr;
				if (!OptionValue.IsValid() || !OptionValue->TryGetObject(OptionObjPtr))
				{
					continue;
				}
				const TSharedRef<FJsonObject> OptionObj = OptionObjPtr->ToSharedRef();

				FNPSScoreOption Option;
				OptionObj->TryGetNumberField(TEXT("value"), Option.Value);
				if (Option.Value < NPSMinScoreValue || Option.Value > NPSMaxScoreValue)
				{
					UE_LOGF(LogSurveyParser, Warning,
						"Survey: NPS question '%ls' has an out-of-range score value %d; clamping to [%d, %d].",
						*Question->Id, Option.Value, NPSMinScoreValue, NPSMaxScoreValue);
					Option.Value = FMath::Clamp(Option.Value, NPSMinScoreValue, NPSMaxScoreValue);
				}
				Option.Label = ReadText(OptionObj, TEXT("label"));

				FString CategoryString;
				OptionObj->TryGetStringField(TEXT("category"), CategoryString);
				Option.Category = NPSCategoryFromString(CategoryString);

				ParseFollowUps(OptionObj, Option.FollowUpQuestions);
				Question->Options.Add(MoveTemp(Option));
			}
		}
		NormalizeNPSScoreOptions(*Question); // fill any gaps so the scale is contiguous
		return Question;
	}

	case ESurveyQuestionType::MultiSelect:
	case ESurveyQuestionType::SingleSelect:
	{
		// Single-select reuses the multi-select model + widget in a mutually-exclusive mode (exactly one
		// option, same toggle pills); only the selection semantics differ, so they share this branch.
		TSharedRef<FMultiSelectQuestion> Question = MakeShared<FMultiSelectQuestion>();
		ParseSharedQuestionFields(QuestionObj, *Question);

		if (Type == ESurveyQuestionType::SingleSelect)
		{
			// Single-select = exactly one choice, so Min=Max=1. Whether the user may bail is governed
			// separately by the `required` flag (an explicit can-skip), NOT by relaxing Min to 0.
			Question->Type = ESurveyQuestionType::SingleSelect; // route via the registry; widget reads bSingleSelect
			Question->bSingleSelect = true;
			Question->MinSelections = 1;
			Question->MaxSelections = 1;
		}
		else
		{
			QuestionObj->TryGetNumberField(TEXT("minSelections"), Question->MinSelections);
			QuestionObj->TryGetNumberField(TEXT("maxSelections"), Question->MaxSelections);
		}
		QuestionObj->TryGetBoolField(TEXT("allowFreeText"), Question->bAllowFreeText);
		Question->FreeTextLabel = ReadText(QuestionObj, TEXT("freeTextLabel"));

		const TArray<TSharedPtr<FJsonValue>>* Options = nullptr;
		if (QuestionObj->TryGetArrayField(TEXT("options"), Options))
		{
			for (const TSharedPtr<FJsonValue>& OptionValue : *Options)
			{
				const TSharedPtr<FJsonObject>* OptionObjPtr = nullptr;
				if (!OptionValue.IsValid() || !OptionValue->TryGetObject(OptionObjPtr))
				{
					continue;
				}
				const TSharedRef<FJsonObject> OptionObj = OptionObjPtr->ToSharedRef();

				FSelectOption Option;
				OptionObj->TryGetStringField(TEXT("id"), Option.Id);
				Option.Label = ReadText(OptionObj, TEXT("label"));
				ParseFollowUps(OptionObj, Option.FollowUpQuestions);
				Question->Options.Add(MoveTemp(Option));
			}
		}
		return Question;
	}

	default:
		// Reserved/unknown future types (OpenText, Ranking, ...) are not built in MVP.
		UE_LOGF(LogSurveyParser, Verbose, "Survey: skipping unsupported question type '%ls'.", *TypeName);
		return nullptr;
	}
}
