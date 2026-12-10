// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "SurveyAnswers.h"
#include "SurveyModel.h"

/**
 * Context for the host's back control on the current screen. A follow-up reached directly from a
 * score question shows that score's chip (the curve-colored emoji); anything else shows the default bubble.
 */
struct FSurveyBackContext
{
	bool bFromScore = false;
	int32 ScoreValue = INDEX_NONE;
	int32 ScoreOptionIndex = INDEX_NONE; // position of the chosen option in its (contiguous) scale
	int32 ScoreOptionCount = 0;          // number of options in that scale (for the emoji/color curve)
};

/**
 * Drives the client-side, single-question-at-a-time walk of a parsed FSurvey.
 *
 * Walks the self-contained tree DEPTH-FIRST: render a question, take the answer, descend into the
 * selected option(s)' follow-ups (fully), then pop back and continue the parent list; thank-you when
 * exhausted. Supports backward navigation (GoBack) that restores the prior selection for highlight.
 *
 * Step numbering ("N of M") is DYNAMIC, since branching (and multi-select, where several options'
 * follow-ups can all activate) makes the path length depend on the user's answers:
 *   - N = (questions answered so far) + 1, so every question presented gets the next number in order,
 *     including each follow-up of a multi-select that selected several options.
 *   - M starts at the guaranteed MINIMUM path length (each question's smallest forced continuation;
 *     a multi-select contributes its minSelections smallest follow-up chains) and only GROWS as the
 *     actual answers commit more follow-ups than the minimum. On the forward walk M never shrinks;
 *     GoBack recomputes it for the restored state (which may legitimately lower it).
 *
 * Plain (non-UObject, non-widget) class; the host widget owns one instance.
 */
class FSurveySequencer
{
public:
	explicit FSurveySequencer(const FSurvey& InSurvey);

	/** The question to render now, or null if the walk is complete. */
	const FSurveyQuestion* GetCurrentQuestion() const;

	/** The current question as a shared ref (for the widget registry), or null if the walk is complete. */
	TSharedPtr<FSurveyQuestion> GetCurrentQuestionShared() const;

	/** Record an answer for the current question, descend into the selected option(s)' follow-ups, advance. */
	void SubmitAnswer(const FSurveyQuestionAnswer& Answer);

	/** Advance past a non-required current question without answering or branching. */
	void Skip();

	/** Step back to the previously presented question (restoring its prior answer for highlight). */
	void GoBack();

	/** True if there is a previous question to return to. */
	bool CanGoBack() const { return History.Num() > 0; }

	/** True once every question on the followed path has been presented. */
	bool IsComplete() const { return Frames.Num() == 0; }

	/** Position ("N") of the current question = answered count + 1, or 0 if complete. */
	int32 GetCurrentStepNumber() const;

	/** Current best estimate of total questions ("M"): grows from the minimum as answers commit follow-ups. */
	int32 GetTotalSteps() const { return DisplayTotalSteps; }

	/** Back-control context for the current screen (score chip vs default bubble). */
	const FSurveyBackContext& GetCurrentContext() const;

	/** The last answer recorded for the current question (for highlight on return), or null. */
	const FSurveyQuestionAnswer* GetLastAnswerForCurrent() const;

	/** Answers accumulated so far on the current path (SurveyId/TrackingId set at construction). */
	const FSurveyAnswers& GetAnswers() const { return Answers; }

private:
	/** One level of the depth-first walk: a question list, the current index, and the back context. */
	struct FFrame
	{
		TArray<TSharedRef<FSurveyQuestion>> Questions;
		int32 Index = 0;
		FSurveyBackContext Context;
	};

	static void GatherFollowUps(const FSurveyQuestion& Question, const FSurveyQuestionAnswer& Answer, TArray<TSharedRef<FSurveyQuestion>>& OutFollowUps);

	/**
	 * Guaranteed-minimum number of questions this node contributes (itself + the smallest forced
	 * continuation): 1 + the least option chain for a single-choice (NPS) question, or 1 + the sum of
	 * the minSelections smallest option chains for a multi-select. Memoized.
	 */
	static int32 ComputeMinLength(const FSurveyQuestion& Question, TMap<const FSurveyQuestion*, int32>& Memo);

	/** Minimum total questions given the current committed state: answered + min-length of all not-yet-shown. */
	int32 ComputeKnownTotal() const;

	void RecordAndAdvance(const FSurveyQuestionAnswer& Answer, const TArray<TSharedRef<FSurveyQuestion>>& FollowUps, const FSurveyBackContext& NewContext);
	void Normalize();

	TArray<FFrame> Frames;
	TArray<TArray<FFrame>> History;       // snapshots of Frames, one per answered question, for GoBack
	FSurveyAnswers Answers;               // the current path's answers (truncated on GoBack)
	TMap<FString, FSurveyQuestionAnswer> LastAnswerByQuestion; // persistent, for re-show highlight

	mutable TMap<const FSurveyQuestion*, int32> MinLengthMemo; // memoized ComputeMinLength per node
	int32 DisplayTotalSteps = 0;                               // "M": min-baseline that only grows forward
};
