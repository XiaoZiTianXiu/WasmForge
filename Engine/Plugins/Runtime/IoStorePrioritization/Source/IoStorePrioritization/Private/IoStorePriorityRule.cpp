// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "IoStorePriorityRule.h"
#include "Misc/Parse.h"

namespace
{
	// Parse a quoted string value after an '=' sign. Advances Buffer past the closing quote.
	// Supports \" and \\ escape sequences inside the quoted value.
	// Returns false if the value isn't a quoted string.
	bool ParseQuotedString(const TCHAR*& Buffer, FString& OutValue)
	{
		while (FChar::IsWhitespace(*Buffer)) { ++Buffer; }
		if (*Buffer != TEXT('"'))
		{
			return false;
		}
		++Buffer; // consume opening quote
		OutValue.Reset();
		while (*Buffer && *Buffer != TEXT('"'))
		{
			// Handle backslash escape sequences
			if (*Buffer == TEXT('\\') && *(Buffer + 1) != TEXT('\0'))
			{
				const TCHAR Next = *(Buffer + 1);
				if (Next == TEXT('"') || Next == TEXT('\\'))
				{
					OutValue.AppendChar(Next);
					Buffer += 2;
					continue;
				}
				// Unknown escape — keep the backslash literal
			}
			OutValue.AppendChar(*Buffer);
			++Buffer;
		}
		if (*Buffer == TEXT('"'))
		{
			++Buffer; // consume closing quote
			return true;
		}
		// Unterminated string — discard partial output to avoid leaking truncated content.
		OutValue.Reset();
		return false;
	}

	// Parse an unquoted token value after an '=' sign (integer, bool, etc.).
	// Advances Buffer past the token. Token ends at ',' or ')' or whitespace.
	void ParseTokenValue(const TCHAR*& Buffer, FString& OutValue)
	{
		while (FChar::IsWhitespace(*Buffer)) { ++Buffer; }
		OutValue.Reset();
		while (*Buffer && *Buffer != TEXT(',') && *Buffer != TEXT(')') && !FChar::IsWhitespace(*Buffer))
		{
			OutValue.AppendChar(*Buffer);
			++Buffer;
		}
	}

	// Skip whitespace and separators (commas).
	void SkipSeparators(const TCHAR*& Buffer)
	{
		while (*Buffer && (FChar::IsWhitespace(*Buffer) || *Buffer == TEXT(',')))
		{
			++Buffer;
		}
	}

	// Parse an identifier (key name) up to '='. Advances Buffer past the '='.
	bool ParseKey(const TCHAR*& Buffer, FString& OutKey)
	{
		SkipSeparators(Buffer);
		OutKey.Reset();
		while (*Buffer && *Buffer != TEXT('=') && *Buffer != TEXT(')'))
		{
			if (!FChar::IsWhitespace(*Buffer))
			{
				OutKey.AppendChar(*Buffer);
			}
			++Buffer;
		}
		if (*Buffer == TEXT('='))
		{
			++Buffer;
			return !OutKey.IsEmpty();
		}
		return false;
	}
}

bool FIoStorePriorityRule::ImportTextItem(const TCHAR*& Buffer, int32 /*PortFlags*/, UObject* /*Parent*/, FOutputDevice* /*ErrorText*/)
{
	// Reset to defaults
	*this = FIoStorePriorityRule();

	// Skip leading whitespace
	while (FChar::IsWhitespace(*Buffer)) { ++Buffer; }

	// Expect opening parenthesis
	if (*Buffer != TEXT('('))
	{
		return false;
	}
	++Buffer;

	// Parse key=value pairs until closing ')'
	while (*Buffer && *Buffer != TEXT(')'))
	{
		SkipSeparators(Buffer);
		if (*Buffer == TEXT(')')) { break; }

		FString Key;
		if (!ParseKey(Buffer, Key))
		{
			return false;
		}

		// Map the key to the struct field. Accept "Name" as an alias for "RuleName"
		// for backwards compatibility with older config files.
		if (Key.Equals(TEXT("RuleName"), ESearchCase::IgnoreCase) || Key.Equals(TEXT("Name"), ESearchCase::IgnoreCase))
		{
			if (!ParseQuotedString(Buffer, RuleName)) { return false; }
		}
		else if (Key.Equals(TEXT("Expression"), ESearchCase::IgnoreCase))
		{
			if (!ParseQuotedString(Buffer, Expression)) { return false; }
		}
		else if (Key.Equals(TEXT("Description"), ESearchCase::IgnoreCase))
		{
			if (!ParseQuotedString(Buffer, Description)) { return false; }
		}
		else if (Key.Equals(TEXT("Category"), ESearchCase::IgnoreCase))
		{
			if (!ParseQuotedString(Buffer, Category)) { return false; }
		}
		else if (Key.Equals(TEXT("RequiredMetadata"), ESearchCase::IgnoreCase))
		{
			if (!ParseQuotedString(Buffer, RequiredMetadata)) { return false; }
		}
		else if (Key.Equals(TEXT("BasePriority"), ESearchCase::IgnoreCase))
		{
			FString Token;
			ParseTokenValue(Buffer, Token);
			BasePriority = FCString::Atoi(*Token);
		}
		else if (Key.Equals(TEXT("PriorityBoost"), ESearchCase::IgnoreCase))
		{
			FString Token;
			ParseTokenValue(Buffer, Token);
			PriorityBoost = FCString::Atoi(*Token);
		}
		else if (Key.Equals(TEXT("Order"), ESearchCase::IgnoreCase))
		{
			FString Token;
			ParseTokenValue(Buffer, Token);
			Order = FCString::Atoi(*Token);
		}
		else if (Key.Equals(TEXT("bEnabled"), ESearchCase::IgnoreCase))
		{
			FString Token;
			ParseTokenValue(Buffer, Token);
			bEnabled = Token.Equals(TEXT("true"), ESearchCase::IgnoreCase) || Token == TEXT("1");
		}
		else if (Key.Equals(TEXT("bContinueRules"), ESearchCase::IgnoreCase))
		{
			FString Token;
			ParseTokenValue(Buffer, Token);
			bContinueRules = Token.Equals(TEXT("true"), ESearchCase::IgnoreCase) || Token == TEXT("1");
		}
		else
		{
			// Unknown key — skip its value but still validate any quoted string.
			// An unterminated quoted value would otherwise consume the rest of input
			// silently and we'd return success on truncated config.
			FString Token;
			if (*Buffer == TEXT('"'))
			{
				if (!ParseQuotedString(Buffer, Token))
				{
					return false;
				}
			}
			else
			{
				ParseTokenValue(Buffer, Token);
			}
		}
	}

	// Require a closing ')'. If we exited the loop because we hit end-of-input
	// (truncated config) instead of seeing ')', that's a parse failure.
	if (*Buffer != TEXT(')'))
	{
		return false;
	}
	++Buffer;
	return true;
}

namespace
{
	// Escape backslashes and double quotes for round-trip parsing.
	FString EscapeQuotedValue(const FString& In)
	{
		FString Out;
		Out.Reserve(In.Len());
		for (TCHAR C : In)
		{
			if (C == TEXT('\\') || C == TEXT('"'))
			{
				Out.AppendChar(TEXT('\\'));
			}
			Out.AppendChar(C);
		}
		return Out;
	}
}

bool FIoStorePriorityRule::ExportTextItem(FString& ValueStr, FIoStorePriorityRule const& /*DefaultValue*/, UObject* /*Parent*/, int32 /*PortFlags*/, UObject* /*ExportRootScope*/) const
{
	ValueStr = FString::Printf(
		TEXT("(RuleName=\"%s\", Expression=\"%s\", BasePriority=%d, PriorityBoost=%d, bEnabled=%s, bContinueRules=%s, Order=%d, Category=\"%s\", Description=\"%s\", RequiredMetadata=\"%s\")"),
		*EscapeQuotedValue(RuleName), *EscapeQuotedValue(Expression), BasePriority, PriorityBoost,
		bEnabled ? TEXT("true") : TEXT("false"),
		bContinueRules ? TEXT("true") : TEXT("false"),
		Order, *EscapeQuotedValue(Category), *EscapeQuotedValue(Description), *EscapeQuotedValue(RequiredMetadata));
	return true;
}
