// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "LiveDebugExpressionLexer.h"

namespace UE::LiveDebugView::Private
{

/** Scans a number starting at Index: digits, at most one '.', and an optional exponent. A second '.' before a digit is an error. */
bool ScanNumber(const FString& Source, int32& Index, FString& OutError)
{
	const int32 Start = Index;
	bool bSeenDot = false;
	while (Index < Source.Len())
	{
		const TCHAR Char = Source[Index];
		if (FChar::IsDigit(Char))
		{
			++Index;
			continue;
		}
		// A '.' not followed by a digit ends the number, so `$vec(1,2,3).Z` style paths still work after one.
		const bool bDotBeforeDigit = Char == TEXT('.') && Index + 1 < Source.Len() && FChar::IsDigit(Source[Index + 1]);
		if (!bDotBeforeDigit)
		{
			break;
		}
		if (bSeenDot)
		{
			OutError = FString::Printf(TEXT("Malformed number '%s' at position %d: more than one decimal point"), *Source.Mid(Start, Index + 2 - Start), Start);
			return false;
		}
		bSeenDot = true;
		++Index;
	}

	if (Index < Source.Len() && (Source[Index] == TEXT('e') || Source[Index] == TEXT('E')))
	{
		int32 ExponentDigits = Index + 1;
		if (ExponentDigits < Source.Len() && (Source[ExponentDigits] == TEXT('+') || Source[ExponentDigits] == TEXT('-')))
		{
			++ExponentDigits;
		}
		if (ExponentDigits < Source.Len() && FChar::IsDigit(Source[ExponentDigits]))
		{
			Index = ExponentDigits;
			while (Index < Source.Len() && FChar::IsDigit(Source[Index]))
			{
				++Index;
			}
		}
	}

	if (Index < Source.Len() && (FChar::IsAlpha(Source[Index]) || Source[Index] == TEXT('_')))
	{
		OutError = FString::Printf(TEXT("Malformed number at position %d: '%c' straight after it"), Start, Source[Index]);
		return false;
	}
	return true;
}

bool Tokenize(const FString& Source, TArray<FToken>& OutTokens, FString& OutError)
{
	static const TCHAR* TwoCharSymbols[] = { TEXT("=="), TEXT("!="), TEXT("<="), TEXT(">="), TEXT("&&"), TEXT("||") };
	static const FString OneCharSymbols = TEXT(".,()[]?:+-*/!<>");

	int32 Index = 0;
	while (Index < Source.Len())
	{
		const TCHAR Char = Source[Index];
		if (FChar::IsWhitespace(Char))
		{
			++Index;
			continue;
		}

		FToken Token;
		Token.Position = Index;

		if (FChar::IsAlpha(Char) || Char == TEXT('_') || Char == TEXT('$'))
		{
			const int32 Start = Index;
			Token.Type = Char == TEXT('$') ? ETokenType::Variable : ETokenType::Identifier;
			++Index;
			while (Index < Source.Len() && (FChar::IsAlnum(Source[Index]) || Source[Index] == TEXT('_')))
			{
				++Index;
			}
			if (Index - Start > MaxIdentifierLength)
			{
				OutError = FString::Printf(TEXT("Name at position %d is %d characters; the limit is %d"), Start, Index - Start, MaxIdentifierLength);
				return false;
			}
			Token.Text = Source.Mid(Start, Index - Start);
			if (Token.Type == ETokenType::Variable)
			{
				Token.Text.RightChopInline(1);
				if (Token.Text.IsEmpty())
				{
					OutError = FString::Printf(TEXT("Expected a name after '$' at position %d"), Start);
					return false;
				}
			}
		}
		else if (FChar::IsDigit(Char) || (Char == TEXT('.') && Index + 1 < Source.Len() && FChar::IsDigit(Source[Index + 1])))
		{
			const int32 Start = Index;
			if (!ScanNumber(Source, Index, OutError))
			{
				return false;
			}
			Token.Type = ETokenType::Number;
			Token.Text = Source.Mid(Start, Index - Start);
			LexFromString(Token.Number, *Token.Text);
		}
		else if (Char == TEXT('"') || Char == TEXT('\''))
		{
			const TCHAR Quote = Char;
			++Index;
			while (Index < Source.Len() && Source[Index] != Quote)
			{
				if (Source[Index] == TEXT('\\') && Index + 1 < Source.Len())
				{
					++Index;
				}
				Token.Text.AppendChar(Source[Index]);
				++Index;
			}
			if (Index >= Source.Len())
			{
				OutError = FString::Printf(TEXT("Unterminated string starting at position %d"), Token.Position);
				return false;
			}
			++Index;
			Token.Type = ETokenType::String;
		}
		else
		{
			Token.Type = ETokenType::Symbol;
			for (const TCHAR* Symbol : TwoCharSymbols)
			{
				if (Source.Mid(Index, 2) == Symbol)
				{
					Token.Text = Symbol;
					break;
				}
			}
			if (Token.Text.IsEmpty())
			{
				int32 SymbolIndex = INDEX_NONE;
				if (!OneCharSymbols.FindChar(Char, SymbolIndex))
				{
					OutError = FString::Printf(TEXT("Unexpected character '%c' at position %d"), Char, Index);
					return false;
				}
				Token.Text = FString::Chr(Char);
			}
			Index += Token.Text.Len();
		}

		OutTokens.Add(MoveTemp(Token));
	}

	FToken EndToken;
	EndToken.Position = Source.Len();
	OutTokens.Add(EndToken);
	return true;
}

} // namespace UE::LiveDebugView::Private
