// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "SurveySequencer.h"

FSurveySequencer::FSurveySequencer(const FSurvey& InSurvey)
{
	Answers.SurveyId = InSurvey.Id;
	Answers.TrackingId = InSurvey.TrackingId;

	// Seed the walk with the root question list. Skip empty surveys (Normalize pops the empty frame).
	if (InSurvey.Questions.Num() > 0)
	{
		Frames.Push(FFrame{ InSurvey.Questions, 0, FSurveyBackContext() });
	}
	Normalize();

	// Start M at the guaranteed-minimum path length; the forward walk grows it as answers commit more.
	DisplayTotalSteps = ComputeKnownTotal();
}

const FSurveyQuestion* FSurveySequencer::GetCurrentQuestion() const
{
	if (Frames.Num() == 0)
	{
		return nullptr;
	}
	const FFrame& Top = Frames.Last();
	return Top.Questions.IsValidIndex(Top.Index) ? &Top.Questions[Top.Index].Get() : nullptr;
}

TSharedPtr<FSurveyQuestion> FSurveySequencer::GetCurrentQuestionShared() const
{
	if (Frames.Num() == 0)
	{
		return nullptr;
	}
	const FFrame& Top = Frames.Last();
	return Top.Questions.IsValidIndex(Top.Index) ? TSharedPtr<FSurveyQuestion>(Top.Questions[Top.Index]) : nullptr;
}

int32 FSurveySequencer::GetCurrentStepNumber() const
{
	// N = questions answered so far + 1. Each presented question (incl. every follow-up of a
	// multi-select) gets the next number in walk order; 0 once the walk is complete.
	return IsComplete() ? 0 : Answers.Answers.Num() + 1;
}

const FSurveyBackContext& FSurveySequencer::GetCurrentContext() const
{
	static const FSurveyBackContext Default;
	return Frames.Num() > 0 ? Frames.Last().Context : Default;
}

const FSurveyQuestionAnswer* FSurveySequencer::GetLastAnswerForCurrent() const
{
	const FSurveyQuestion* Current = GetCurrentQuestion();
	return Current ? LastAnswerByQuestion.Find(Current->Id) : nullptr;
}

int32 FSurveySequencer::ComputeMinLength(const FSurveyQuestion& Question, TMap<const FSurveyQuestion*, int32>& Memo)
{
	if (const int32* Cached = Memo.Find(&Question))
	{
		return *Cached;
	}

	// Each option's "chain" = the min-length sum of that option's follow-ups (0 if it has none).
	auto OptionChain = [&Memo](const TArray<TSharedRef<FSurveyQuestion>>& OptionFollowUps)
	{
		int32 Chain = 0;
		for (const TSharedRef<FSurveyQuestion>& FollowUp : OptionFollowUps)
		{
			Chain += ComputeMinLength(*FollowUp, Memo);
		}
		return Chain;
	};

	int32 ForcedContinuation = 0;
	switch (Question.Type)
	{
	case ESurveyQuestionType::NPSScore:
	{
		// Exactly one option is chosen, so the user can minimize by picking the smallest chain
		// (an option with no follow-up contributes 0 => the question forces nothing beyond itself).
		const FNPSScoreQuestion& Nps = static_cast<const FNPSScoreQuestion&>(Question);
		bool bHasOption = false;
		for (const FNPSScoreOption& Option : Nps.Options)
		{
			const int32 Chain = OptionChain(Option.FollowUpQuestions);
			ForcedContinuation = bHasOption ? FMath::Min(ForcedContinuation, Chain) : Chain;
			bHasOption = true;
		}
		break;
	}
	// SingleSelect is an FMultiSelectQuestion in single-select mode (min=max=1), so its one forced pick
	// can still carry a follow-up chain - it shares the multi-select minimum-length logic.
	case ESurveyQuestionType::SingleSelect:
	case ESurveyQuestionType::MultiSelect:
	{
		// The user must pick at least minSelections options, so the minimum forced continuation is the
		// sum of the minSelections SMALLEST option chains.
		const FMultiSelectQuestion& Multi = static_cast<const FMultiSelectQuestion&>(Question);
		const int32 MinSel = FMath::Clamp(Multi.MinSelections, 0, Multi.Options.Num());
		if (MinSel > 0)
		{
			TArray<int32> Chains;
			Chains.Reserve(Multi.Options.Num());
			for (const FSelectOption& Option : Multi.Options)
			{
				Chains.Add(OptionChain(Option.FollowUpQuestions));
			}
			Chains.Sort(); // ascending
			for (int32 Index = 0; Index < MinSel; ++Index)
			{
				ForcedContinuation += Chains[Index];
			}
		}
		break;
	}
	default:
		break;
	}

	const int32 Result = 1 + ForcedContinuation;
	Memo.Add(&Question, Result);
	return Result;
}

int32 FSurveySequencer::ComputeKnownTotal() const
{
	// Answered questions are realized (1 each); every not-yet-shown question still in the stack
	// contributes at least its guaranteed-minimum continuation.
	int32 Total = Answers.Answers.Num();
	for (const FFrame& Frame : Frames)
	{
		for (int32 Index = Frame.Index; Index < Frame.Questions.Num(); ++Index)
		{
			Total += ComputeMinLength(*Frame.Questions[Index], MinLengthMemo);
		}
	}
	return Total;
}

void FSurveySequencer::GatherFollowUps(const FSurveyQuestion& Question, const FSurveyQuestionAnswer& Answer, TArray<TSharedRef<FSurveyQuestion>>& OutFollowUps)
{
	switch (Question.Type)
	{
	case ESurveyQuestionType::NPSScore:
	{
		const FNPSScoreQuestion& Nps = static_cast<const FNPSScoreQuestion&>(Question);
		for (const FNPSScoreOption& Option : Nps.Options)
		{
			if (Option.Value == Answer.Score)
			{
				OutFollowUps.Append(Option.FollowUpQuestions);
				break; // exactly one score selected
			}
		}
		break;
	}
	// SingleSelect is an FMultiSelectQuestion in single-select mode; its chosen option can carry
	// follow-ups, so it descends the same option walk (the answer just has a single selected id).
	case ESurveyQuestionType::SingleSelect:
	case ESurveyQuestionType::MultiSelect:
	{
		const FMultiSelectQuestion& Multi = static_cast<const FMultiSelectQuestion&>(Question);
		// Walk options in declaration order so multi-branch follow-ups have a deterministic order.
		for (const FSelectOption& Option : Multi.Options)
		{
			if (Answer.SelectedOptionIds.Contains(Option.Id))
			{
				OutFollowUps.Append(Option.FollowUpQuestions);
			}
		}
		break;
	}
	default:
		break;
	}
}

void FSurveySequencer::SubmitAnswer(const FSurveyQuestionAnswer& Answer)
{
	const FSurveyQuestion* Current = GetCurrentQuestion();
	if (!Current)
	{
		return;
	}

	TArray<TSharedRef<FSurveyQuestion>> FollowUps;
	GatherFollowUps(*Current, Answer, FollowUps);

	// A follow-up frame coming from a score question carries the chosen score's chip context.
	FSurveyBackContext Context;
	if (Current->Type == ESurveyQuestionType::NPSScore && FollowUps.Num() > 0)
	{
		const FNPSScoreQuestion& Nps = static_cast<const FNPSScoreQuestion&>(*Current);
		Context.bFromScore = true;
		Context.ScoreValue = Answer.Score;
		Context.ScoreOptionCount = Nps.Options.Num();
		for (int32 OptIndex = 0; OptIndex < Nps.Options.Num(); ++OptIndex)
		{
			if (Nps.Options[OptIndex].Value == Answer.Score)
			{
				Context.ScoreOptionIndex = OptIndex;
				break;
			}
		}
	}

	RecordAndAdvance(Answer, FollowUps, Context);
}

void FSurveySequencer::Skip()
{
	const FSurveyQuestion* Current = GetCurrentQuestion();
	if (!Current)
	{
		return;
	}

	FSurveyQuestionAnswer Skipped;
	Skipped.QuestionId = Current->Id;
	Skipped.bSkipped = true;

	RecordAndAdvance(Skipped, TArray<TSharedRef<FSurveyQuestion>>(), FSurveyBackContext());
}

void FSurveySequencer::RecordAndAdvance(const FSurveyQuestionAnswer& Answer, const TArray<TSharedRef<FSurveyQuestion>>& FollowUps, const FSurveyBackContext& NewContext)
{
	if (Frames.Num() == 0)
	{
		return;
	}

	// Snapshot the pre-advance state so GoBack can restore this exact question as current.
	History.Push(Frames);
	Answers.Answers.Add(Answer);
	if (!Answer.bSkipped)
	{
		LastAnswerByQuestion.Add(Answer.QuestionId, Answer);
	}

	// Consume the current question before pushing follow-ups (depth-first; resume the parent after).
	Frames.Last().Index++;
	if (FollowUps.Num() > 0)
	{
		Frames.Push(FFrame{ FollowUps, 0, NewContext });
	}

	Normalize();

	// M grows as answers commit follow-ups beyond the minimum, but never shrinks on the forward walk.
	DisplayTotalSteps = FMath::Max(DisplayTotalSteps, ComputeKnownTotal());
}

void FSurveySequencer::GoBack()
{
	if (History.Num() == 0)
	{
		return;
	}

	// Restore the previous question as current and drop its (about-to-be-redone) path answer. The
	// persistent LastAnswerByQuestion entry remains so the widget can re-highlight the prior choice.
	Frames = History.Pop();
	if (Answers.Answers.Num() > 0)
	{
		Answers.Answers.Pop();
	}

	// Going back may legitimately lower M (a different forward choice could shorten the path), so
	// recompute for the restored state rather than keeping the prior (higher) forward value.
	DisplayTotalSteps = ComputeKnownTotal();
}

void FSurveySequencer::Normalize()
{
	while (Frames.Num() > 0)
	{
		const FFrame& Top = Frames.Last();
		if (Top.Questions.IsValidIndex(Top.Index))
		{
			break; // top frame has a valid current question
		}
		Frames.Pop();
	}
}
