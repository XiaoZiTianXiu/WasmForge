// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Query/WFQueryParamRules.h"
#include "Internationalization/Internationalization.h"
#include "WFExtensions.h"
#include "WFLog.h"

#define LOCTEXT_NAMESPACE "WFQueryParamRules"

namespace UE::WidgetFinder::Private
{
	namespace ParamRules
	{
		/** One end of a range in signature form: the number, or a signed infinity when unbounded. */
		static FString BoundToken(const TOptional<int32>& Bound, const TCHAR* UnboundedToken)
		{
			return Bound.IsSet() ? FString::FromInt(Bound.GetValue()) : FString(UnboundedToken);
		}

		/** FString::FromInt, not FText::AsNumber: a bound is technical, so no locale digit grouping. */
		static FText BoundText(int32 Bound)
		{
			return FText::FromString(FString::FromInt(Bound));
		}

		static FText MakeRangeSignature(const TOptional<int32>& MinValue, const TOptional<int32>& MaxValue)
		{
			return FText::FromString(FString::Printf(TEXT("[%s, %s]"),
				*BoundToken(MinValue, TEXT("-inf")), *BoundToken(MaxValue, TEXT("inf"))));
		}

		static FText MakeRangeDoc(const TOptional<int32>& MinValue, const TOptional<int32>& MaxValue)
		{
			if (MinValue.IsSet() && MaxValue.IsSet())
			{
				return FText::Format(LOCTEXT("RuleRangeBetween", "value should be between {0} and {1}"),
					BoundText(MinValue.GetValue()), BoundText(MaxValue.GetValue()));
			}
			if (MinValue.IsSet())
			{
				return FText::Format(LOCTEXT("RuleRangeMin", "value should be {0} or more"), BoundText(MinValue.GetValue()));
			}
			if (MaxValue.IsSet())
			{
				return FText::Format(LOCTEXT("RuleRangeMax", "value should be {0} or less"), BoundText(MaxValue.GetValue()));
			}
			// Neither end constrains anything, so the rule should not have been created.
			return LOCTEXT("RuleRangeUnbounded", "value should be a whole number");
		}
	}

	FQueryParamAllowedValuesRule::FQueryParamAllowedValuesRule(TArray<FString> InAllowedValues)
		: FQueryParamRule(
			FText::FromString(FString::Join(InAllowedValues, TEXT("|"))),
			FText::Format(LOCTEXT("RuleAllowedValues", "value should be one of: {0}"),
				FText::FromString(FString::Join(InAllowedValues, TEXT(", ")))))
		, AllowedValues(MoveTemp(InAllowedValues))
	{
	}

	bool FQueryParamAllowedValuesRule::Check(const FQueryValueVariant& Value) const
	{
		const FQueryStringValue* String = Value.TryGet<FQueryStringValue>();
		const FString* Token = String ? String->GetExactToken() : nullptr;
		if (Token == nullptr)
		{
			// Only an exact string can be one of the allowed values: a bool, an int or a pattern with `*` never is.
			return false;
		}
		return AllowedValues.ContainsByPredicate([Token](const FString& Candidate)
		{
			return Candidate.Equals(*Token, ESearchCase::IgnoreCase);
		});
	}

	FQueryParamRangeRule::FQueryParamRangeRule(TOptional<int32> InMinValue, TOptional<int32> InMaxValue)
		: FQueryParamRule(
			ParamRules::MakeRangeSignature(InMinValue, InMaxValue),
			ParamRules::MakeRangeDoc(InMinValue, InMaxValue))
		, MinValue(InMinValue)
		, MaxValue(InMaxValue)
	{
	}

	bool FQueryParamRangeRule::Check(const FQueryValueVariant& Value) const
	{
		const FQueryIntValue* Int = Value.TryGet<FQueryIntValue>();
		if (Int == nullptr)
		{
			return false;
		}
		// A match-any argument never reaches a rule, so Int holds a concrete value.
		return (!MinValue.IsSet() || Int->Value >= MinValue.GetValue())
			&& (!MaxValue.IsSet() || Int->Value <= MaxValue.GetValue());
	}

	FQueryParamRuleRegistry& FQueryParamRuleRegistry::Get()
	{
		static FQueryParamRuleRegistry Instance;
		return Instance;
	}

	FQueryParamRuleRegistry::FQueryParamRuleRegistry()
	{
		RegisterBuiltins();
	}

	void FQueryParamRuleRegistry::Register(FName Name, TUniquePtr<const FQueryParamRule> Rule)
	{
		if (Name.IsNone() || !Rule.IsValid())
		{
			UE_LOGF(LogWidgetFinder, Warning, "RegisterQueryParamRule: ignoring an unnamed or null rule.");
			return;
		}
		if (Rules.Contains(Name))
		{
			// Terms registered already cached a signature built from the first rule, which replacing it would
			// leave describing a constraint no longer enforced.
			UE_LOGF(LogWidgetFinder, Warning,
				"RegisterQueryParamRule: '%ls' is already registered; ignoring the duplicate.", *Name.ToString());
			return;
		}
		Rules.Add(Name, MoveTemp(Rule));
	}

	const FQueryParamRule* FQueryParamRuleRegistry::FindRule(FName Name) const
	{
		if (Name.IsNone())
		{
			// Most parameters name no rule, so spare them the lookup.
			return nullptr;
		}
		const TUniquePtr<const FQueryParamRule>* Found = Rules.Find(Name);
		return Found ? Found->Get() : nullptr;
	}

	void FQueryParamRuleRegistry::RegisterBuiltins()
	{
		// An unset end is unbounded, so both of these are floors with no ceiling.
		const TOptional<int32> Unbounded;
		Register(QueryRule::GreaterThanZero, MakeUnique<FQueryParamRangeRule>(1, Unbounded));
		Register(QueryRule::GreaterThanOrEqualToZero, MakeUnique<FQueryParamRangeRule>(0, Unbounded));
		Register(QueryRule::CheckBoxState, MakeUnique<FQueryParamAllowedValuesRule>(
			TArray<FString>{ TEXT("checked"), TEXT("unchecked"), TEXT("undetermined") }));
	}
}

#undef LOCTEXT_NAMESPACE
