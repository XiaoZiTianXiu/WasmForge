// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "SequenceValidatorSubsystem.h"

#include "Editor.h"
#include "ISequenceValidatorModule.h"
#include "Logging/TokenizedMessage.h"
#include "Modules/ModuleManager.h"
#include "MovieScene.h"
#include "MovieSceneSequence.h"
#include "Sections/MovieSceneSubSection.h"
#include "SequencerScriptingAccess.h"
#include "Validation/SequenceValidationResult.h"
#include "Validation/SequenceValidationRule.h"
#include "Validation/SequenceValidator.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(SequenceValidatorSubsystem)

namespace UE::SequenceValidator::Private
{
	// Rule names are display text, so also accept the source string for scripts run in a localized editor.
	bool IsRuleNamed(const UE::Sequencer::FSequenceValidationRuleInfo& RuleInfo, const FString& Name)
	{
		return RuleInfo.RuleName.ToString().Equals(Name, ESearchCase::IgnoreCase)
			|| FTextInspector::GetSourceStringRef(RuleInfo.RuleName).Equals(Name, ESearchCase::IgnoreCase);
	}

	ESequenceValidationSeverity ToScriptSeverity(EMessageSeverity::Type Severity)
	{
		// Severities are ordered most severe first, so comparing also covers the deprecated CriticalError.
		if (Severity <= EMessageSeverity::Error)
		{
			return ESequenceValidationSeverity::Error;
		}
		if (Severity <= EMessageSeverity::Warning)
		{
			return ESequenceValidationSeverity::Warning;
		}
		return ESequenceValidationSeverity::Info;
	}

	bool IsAccessible(const UObject* Object)
	{
		FString AccessError;
		return !Object || UE::SequencerScripting::IsAssetAccessibleForScripting(Object, false, AccessError);
	}

	void GatherFindings(const UE::Sequencer::FSequenceValidationResult& Result, UMovieSceneSequence* ValidatedSequence, TArray<FSequenceValidationFinding>& OutFindings)
	{
		for (const TSharedPtr<UE::Sequencer::FSequenceValidationResult>& Child : Result.GetChildren())
		{
			if (!Child)
			{
				continue;
			}

			// The validator gives a sequence without findings a "No issues found." result that no rule reported.
			if (!Child->GetRuleInfo().RuleName.IsEmpty())
			{
				FSequenceValidationFinding Finding;
				Finding.RuleName = Child->GetRuleInfo().RuleName.ToString();
				Finding.Severity = ToScriptSeverity(Child->GetSeverity());
				Finding.Message = Child->GetUserMessage().ToString().TrimStartAndEnd();
				Finding.Target = Child->GetTarget();
				Finding.bHasLocalTime = Child->HasLocalTime();
				Finding.LocalTime = Child->GetLocalTime();

				TArray<UMovieSceneSubSection*> SubSectionTrail;
				if (Child->GetSubSectionTrail(SubSectionTrail))
				{
					Finding.SubSectionTrail.Append(SubSectionTrail);
					Finding.Sequence = SubSectionTrail.IsEmpty() ? ValidatedSequence : SubSectionTrail.Last()->GetSequence();
				}
				else if (Finding.Target)
				{
					Finding.Sequence = Finding.Target->GetTypedOuter<UMovieSceneSequence>();
				}

				// Rules follow sub sections into subsequences, any of which may be an asset this editor hides. A hidden
				// sequence part way down still owns the next sub section in the trail, so every level is checked.
				const UObject* FindingOwner = Finding.Sequence ? static_cast<const UObject*>(Finding.Sequence.Get()) : Finding.Target.Get();
				bool bIsAccessible = IsAccessible(FindingOwner);
				for (const UMovieSceneSubSection* TrailSubSection : SubSectionTrail)
				{
					bIsAccessible = bIsAccessible && IsAccessible(TrailSubSection->GetSequence());
				}
				if (bIsAccessible)
				{
					OutFindings.Add(MoveTemp(Finding));
				}
			}

			GatherFindings(*Child, ValidatedSequence, OutFindings);
		}
	}
}

TArray<FSequenceValidationRuleDescription> USequenceValidatorSubsystem::GetValidationRules() const
{
	using namespace UE::Sequencer;

	const ISequenceValidatorModule& ValidatorModule = FModuleManager::LoadModuleChecked<ISequenceValidatorModule>("SequenceValidator");

	TArray<FSequenceValidationRuleDescription> RuleDescriptions;
	for (const FSequenceValidationRuleInfo& RuleInfo : ValidatorModule.GetValidationRules())
	{
		FSequenceValidationRuleDescription& RuleDescription = RuleDescriptions.AddDefaulted_GetRef();
		RuleDescription.Name = RuleInfo.RuleName.ToString();
		RuleDescription.Description = RuleInfo.RuleDescription.ToString();
		RuleDescription.bEnabledByDefault = RuleInfo.bIsEnabled;
	}
	return RuleDescriptions;
}

TArray<FSequenceValidationFinding> USequenceValidatorSubsystem::ValidateSequence(UMovieSceneSequence* Sequence, const TArray<FString>& RuleNames)
{
	using namespace UE::Sequencer;
	using namespace UE::SequenceValidator::Private;

	if (!IsValid(Sequence) || !IsValid(Sequence->GetMovieScene()))
	{
		UE::SequencerScripting::RaiseScriptingChannelError(TEXT("A valid sequence is required"));
		return {};
	}
	if (!UE::SequencerScripting::CheckObjectAccessForScripting(Sequence, false, TEXT("A valid sequence is required")))
	{
		return {};
	}

	FSequenceValidator Validator;

	// The validator's rule infos are its own copies, so enabling and disabling them leaves other validators alone.
	const TArray<TSharedPtr<FSequenceValidationRuleInfo>> Rules = Validator.GetRules();
	if (!RuleNames.IsEmpty())
	{
		for (const TSharedPtr<FSequenceValidationRuleInfo>& Rule : Rules)
		{
			Rule->bIsEnabled = false;
		}
		for (const FString& RuleName : RuleNames)
		{
			bool bFoundRule = false;
			for (const TSharedPtr<FSequenceValidationRuleInfo>& Rule : Rules)
			{
				if (IsRuleNamed(*Rule, RuleName))
				{
					Rule->bIsEnabled = true;
					bFoundRule = true;
				}
			}
			if (!bFoundRule)
			{
				TArray<FString> ValidRuleNames;
				for (const TSharedPtr<FSequenceValidationRuleInfo>& Rule : Rules)
				{
					ValidRuleNames.Add(FString::Printf(TEXT("'%s'"), *Rule->RuleName.ToString()));
				}
				UE::SequencerScripting::RaiseScriptingChannelError(FString::Printf(TEXT("No validation rule is named '%s'; the rules are %s"), *RuleName, *FString::Join(ValidRuleNames, TEXT(", "))));
				return {};
			}
		}
	}

	Validator.Validate(Sequence);

	TArray<FSequenceValidationFinding> Findings;
	for (const TSharedPtr<FSequenceValidationResult>& SequenceResult : Validator.GetResults().GetResults())
	{
		if (SequenceResult)
		{
			GatherFindings(*SequenceResult, Sequence, Findings);
		}
	}
	return Findings;
}

UObject* USequenceValidatorSubsystem::ResolveToolDispatchTarget() const
{
	return GEditor ? GEditor->GetEditorSubsystem<USequenceValidatorSubsystem>() : nullptr;
}
