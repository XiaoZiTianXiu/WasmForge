// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Query/WFQueryValidators.h"
#include "Containers/StringView.h"
#include "Internationalization/Internationalization.h"
#include "Query/WFQueryValue.h"
#include "String/Numeric.h"

#define LOCTEXT_NAMESPACE "WFQueryValidators"

namespace UE::WidgetFinder::Private::Validator
{
	namespace Tokens
	{
		/** Nothing but `*`: the match-anything-with-this-field token. */
		static bool IsMatchAnyToken(const FString& Str)
		{
			if (Str.IsEmpty())
			{
				return false;
			}
			for (const TCHAR Char : Str)
			{
				if (Char != TEXT('*'))
				{
					return false;
				}
			}
			return true;
		}

		/** Is this a valid integer literal: an optional sign then one or more digits? */
		static bool IsSignedInteger(const FString& Str)
		{
			FStringView Digits(Str);
			if (Digits.StartsWith(TEXT('+')) || Digits.StartsWith(TEXT('-')))
			{
				Digits.RightChopInline(1);
			}
			return UE::String::IsNumericOnlyDigits(Digits);
		}

		/** The error a validator returns when the parameter forbids the match-any token. */
		static FText WildcardNotAllowed(const FString& RawArg)
		{
			return FText::Format(
				LOCTEXT("WildcardNotAllowed", "'{0}': a value is required here ('*' is not allowed)."),
				FText::FromString(RawArg));
		}

		/**
		 * Split the raw literal on unescaped `*` into anchored glob segments, a backslash escaping the next
		 * character. No `*` yields one fully-anchored segment, so an exact match; a leading or trailing one
		 * frees that end; only-`*` sets bMatchAny.
		 */
		static void CompileGlob(const FString& RawArg, bool bCaseSensitive, FQueryStringValue& OutString)
		{
			OutString.bCaseSensitive = bCaseSensitive;
			OutString.GlobSegments.Reset();

			if (RawArg.IsEmpty())
			{
				// The empty value, not a wildcard: one anchored empty segment, so the matcher compares
				// against "" on its exact path.
				OutString.GlobSegments.Add(FString());
				return;
			}

			FString Current;
			bool bStartsWithStar = false;
			bool bEndsWithStar = false;

			const int32 Count = RawArg.Len();
			for (int32 Index = 0; Index < Count; ++Index)
			{
				const TCHAR Char = RawArg[Index];
				if (Char == TEXT('\\') && Index + 1 < Count)
				{
					// Escaped, so the next character is literal and `\*` is a real asterisk.
					Current.AppendChar(RawArg[Index + 1]);
					++Index;
					bEndsWithStar = false;
					continue;
				}
				if (Char == TEXT('*'))
				{
					if (Index == 0)
					{
						bStartsWithStar = true;
					}
					bEndsWithStar = true;
					if (!Current.IsEmpty())
					{
						OutString.GlobSegments.Add(Current);
						Current.Reset();
					}
					continue;
				}
				Current.AppendChar(Char);
				bEndsWithStar = false;
			}
			if (!Current.IsEmpty())
			{
				OutString.GlobSegments.Add(Current);
			}

			OutString.bAnchorStart = !bStartsWithStar;
			OutString.bAnchorEnd = !bEndsWithStar;
			OutString.bMatchAny = (OutString.GlobSegments.IsEmpty());
		}
	}

	TValueOrError<FQueryValue, FText> Default(const FQueryArgContext& Context)
	{
		FQueryValue Value;
		const bool bMatchAny = Tokens::IsMatchAnyToken(Context.RawArg);

		// The typed value, per the declared Type. An empty argument is concrete, asking for the empty value,
		// which only a text field holds: Bool and Int reject it below like any other unparseable token.
		switch (Context.Type)
		{
		case EWidgetFinderQueryParamType::Bool:
		{
			if (Context.bCaseSensitive)
			{
				return MakeError(LOCTEXT("BoolNoCaseBrackets", "Case-sensitive [...] is only valid for text values."));
			}
			Value.Value.Emplace<FQueryBoolValue>();
			FQueryBoolValue& Bool = Value.Value.Get<FQueryBoolValue>();
			if (bMatchAny)
			{
				if (!Context.bAllowMatchAny)
				{
					return MakeError(Tokens::WildcardNotAllowed(Context.RawArg));
				}
				Bool.Want = EQueryBoolWant::Any;
				return MakeValue(MoveTemp(Value));
			}
			if (Context.RawArg.Equals(TEXT("true"), ESearchCase::IgnoreCase))
			{
				Bool.Want = EQueryBoolWant::True;
			}
			else if (Context.RawArg.Equals(TEXT("false"), ESearchCase::IgnoreCase))
			{
				Bool.Want = EQueryBoolWant::False;
			}
			else
			{
				return MakeError(FText::Format(
					LOCTEXT("BoolNotTrueFalse", "'{0}' must be true or false."), FText::FromString(Context.RawArg)));
			}
			break;
		}
		case EWidgetFinderQueryParamType::Int:
		{
			if (Context.bCaseSensitive)
			{
				return MakeError(LOCTEXT("IntNoCaseBrackets", "Case-sensitive [...] is only valid for text values."));
			}
			Value.Value.Emplace<FQueryIntValue>();
			FQueryIntValue& Int = Value.Value.Get<FQueryIntValue>();
			if (bMatchAny)
			{
				if (!Context.bAllowMatchAny)
				{
					return MakeError(Tokens::WildcardNotAllowed(Context.RawArg));
				}
				Int.bMatchAny = true;
				return MakeValue(MoveTemp(Value));
			}
			if (!Tokens::IsSignedInteger(Context.RawArg))
			{
				return MakeError(FText::Format(
					LOCTEXT("IntNotNumeric", "'{0}' is not a whole number."), FText::FromString(Context.RawArg)));
			}
			// Through 64 bits, which saturate on overflow, so a value too wide for int32 lands outside the range
			// check below instead of silently wrapping as Atoi would.
			const int64 Wide = FCString::Strtoi64(*Context.RawArg, nullptr, 10);
			if (Wide < MIN_int32 || Wide > MAX_int32)
			{
				return MakeError(FText::Format(
					LOCTEXT("IntOutOfRange", "'{0}' is out of range for a whole number."), FText::FromString(Context.RawArg)));
			}
			Int.Value = static_cast<int32>(Wide);
			break;
		}
		case EWidgetFinderQueryParamType::String:
		{
			Value.Value.Emplace<FQueryStringValue>();
			FQueryStringValue& String = Value.Value.Get<FQueryStringValue>();
			Tokens::CompileGlob(Context.RawArg, Context.bCaseSensitive, String);
			if (String.bMatchAny)
			{
				if (!Context.bAllowMatchAny)
				{
					return MakeError(Tokens::WildcardNotAllowed(Context.RawArg));
				}
				// A bare match-any token deliberately matches everything, so no further checks apply.
				return MakeValue(MoveTemp(Value));
			}
			// An exact-only parameter rejects any partial glob: anything but a single fully-anchored segment
			// carried a `*`.
			if (!Context.bAllowPartialMatch && !(String.GlobSegments.Num() == 1 && String.bAnchorStart && String.bAnchorEnd))
			{
				return MakeError(FText::Format(
					LOCTEXT("GlobNotAllowed", "'{0}': wildcards are not allowed here."), FText::FromString(Context.RawArg)));
			}
			break;
		}
		default:
			// Query and Path are structural sub-nodes, so reaching here is a term-setup bug.
			return MakeError(LOCTEXT("ParamNoValue", "This term does not accept a value here."));
		}

		return MakeValue(MoveTemp(Value));
	}
}

#undef LOCTEXT_NAMESPACE
