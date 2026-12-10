// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Internationalization/Text.h"
#include "Templates/SharedPointer.h"

// Parsed, in-memory representation of a Polaris survey content tree (the `contentFields`
// payload returned by POST /target). These are plain transient structs - they are built by
// FSurveyResponseParser, walked by FSurveySequencer, and rendered by the survey widgets, then
// discarded. No UObject/USTRUCT coupling, so this model lifts cleanly into an engine plugin.
//
// The tree is self-referencing: a Question owns options, each option owns followUpQuestions,
// which are themselves Questions. Polymorphism is expressed through TSharedRef<FSurveyQuestion>
// (base pointer, shared lifetime so the host and sequencer can both reference nodes, non-null
// by construction); concrete type is discriminated by FSurveyQuestion::Type.

/** Concrete survey question types. Mirrors the `_type` discriminator in the Polaris JSON. */
enum class ESurveyQuestionType : uint8
{
	NPSScore,
	MultiSelect,
	SingleSelect,
	// Reserved future types (schemas defined in the spec, not built in MVP).
	OpenText,
	Ranking,
	Unknown
};

/** Optional NPS bucket - a presentation hint only (e.g. color promoters green). Not used for branching. */
enum class ENPSCategory : uint8
{
	Detractor,
	Passive,
	Promoter,
	Unspecified
};

/** Maps a `_type` string from the JSON to its enum. Returns Unknown for unrecognized/missing types. */
ESurveyQuestionType SurveyQuestionTypeFromString(const FString& TypeName);

/** Abstract base shared by every concrete question type (the spec's abstract `Question`). */
struct FSurveyQuestion
{
	explicit FSurveyQuestion(ESurveyQuestionType InType) : Type(InType) {}
	virtual ~FSurveyQuestion() = default;

	/** Stable identifier; echoed in client analytics. */
	FString Id;

	/** Pre-localized title (Polaris resolves translations via the `language` parameter). */
	FText Title;

	/** Optional pre-localized subtitle. */
	FText Subtitle;

	/** Whether the user must answer before advancing (false => skippable). */
	bool bRequired = false;

	/** Discriminator for safe downcasting to the concrete struct below. */
	ESurveyQuestionType Type = ESurveyQuestionType::Unknown;
};

/**
 * Fields shared by every option type. The recursion point of the tree: selecting this option
 * descends the survey into FollowUpQuestions (depth-first) before continuing the parent question list.
 */
struct FSurveyOptionBase
{
	virtual ~FSurveyOptionBase() = default;

	/** Questions to ask after this option is chosen. Empty/omitted => no follow-up for this option. */
	TArray<TSharedRef<FSurveyQuestion>> FollowUpQuestions;
};

/** One selectable score on an NPS question (the spec's `NPSScoreOption`). */
struct FNPSScoreOption : public FSurveyOptionBase
{
	/** Score value (e.g. 0, 1, ... 10). */
	int32 Value = 0;

	/** Per-value label shown to the user (operators usually label only the endpoints). */
	FText Label;

	/** Optional NPS bucket for styling. */
	ENPSCategory Category = ENPSCategory::Unspecified;
};

/** One selectable option on a multi/single-select question (the spec's `SelectOption`). */
struct FSelectOption : public FSurveyOptionBase
{
	/** Stable option identifier; echoed in client analytics. */
	FString Id;

	/** Pre-localized label displayed to the user. */
	FText Label;
};

/**
 * NPS score question: a numeric scale (0-10 standard; shorter scales by providing fewer options),
 * with an optional free-text comment and an optional contact opt-in checkbox.
 */
struct FNPSScoreQuestion : public FSurveyQuestion
{
	FNPSScoreQuestion() : FSurveyQuestion(ESurveyQuestionType::NPSScore) {}

	/** One option per score value, in ascending order. */
	TArray<FNPSScoreOption> Options;

	/** Show the free-text comment field. */
	bool bAllowComment = false;

	/** Prompt shown above the comment field. */
	FText CommentPrompt;

	/** Show the contact opt-in checkbox. */
	bool bAllowContactOptIn = false;

	/** Checkbox label text. */
	FText ContactOptInLabel;
};

/**
 * Generic multi-select question (the spec's `MultiSelectQuestion`). Also backs SingleSelectQuestion: when
 * bSingleSelect is set the same widget runs in a mutually-exclusive mode (exactly one option, identical
 * toggle pills) - only the selection semantics differ, so the model and widget are shared.
 */
struct FMultiSelectQuestion : public FSurveyQuestion
{
	FMultiSelectQuestion() : FSurveyQuestion(ESurveyQuestionType::MultiSelect) {}

	/** Selectable options. */
	TArray<FSelectOption> Options;

	/** Single-select mode (spec's `SingleSelectQuestion`): mutually exclusive, exactly one selection. */
	bool bSingleSelect = false;

	/** Minimum required selections (0 = unconstrained). */
	int32 MinSelections = 0;

	/** Maximum allowed selections (0 = unconstrained). */
	int32 MaxSelections = 0;

	/** Show a free-text field after the selections. */
	bool bAllowFreeText = false;

	/** Label above the free-text field. */
	FText FreeTextLabel;
};

/** Top-level survey (the spec's `Survey`) - the root of the content tree. */
struct FSurvey
{
	/** Stable identifier; join key in Databricks. */
	FString Id;

	/** Human-readable label. */
	FString Name;

	/** Pre-localized intro shown before the questions. */
	FText IntroTitle;
	FText IntroBody;

	/** Ordered root questions. The sequencer walks these top-down, descending follow-ups depth-first. */
	TArray<TSharedRef<FSurveyQuestion>> Questions;

	/** Pre-localized thank-you shown after submission. */
	FText ThankYouTitle;
	FText ThankYouBody;

	/**
	 * Per-placement ID from the targeting response (placements[0].trackingId). Used in every
	 * interaction event and echoed into client analytics so Databricks can join with Polaris events.
	 */
	FString TrackingId;

	/**
	 * Named UI surfaces from the placement (placements[0].locations, e.g. ["toast"]). Optional channel
	 * metadata describing WHERE the survey is eligible to render. Parsed but not yet honored for surface
	 * selection - see FSurveyManager::SurfaceFromSurveyLocation and the deferred location handling
	 * at the present call (FORT-1121772).
	 */
	TArray<FString> Locations;

	/** True once a valid survey has been parsed into this struct. */
	bool bIsValid = false;
};
