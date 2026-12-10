// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"

#include <limits>

/**
 * Classifies literal atoms consistently across the tokenizer, formatter, and domains. Numeric
 * literals support signs, digit separators, decimals, exponents, infinity, and NaN. It also
 * answers whether arbitrary text can be written as a bare atom at all.
 */
namespace UE::GraphDsl::Atoms
{
	// Parses true or false without case; all other atoms fail.
	inline bool ClassifyBool(const FString& Atom, bool& bOutValue)
	{
		const FString Lower = Atom.ToLower();
		if (Lower == TEXT("true"))
		{
			bOutValue = true;
			return true;
		}
		if (Lower == TEXT("false"))
		{
			bOutValue = false;
			return true;
		}
		return false;
	}

	// Returns false rather than saturating when a valid decimal integer exceeds int64.
	inline bool ClassifyInt(const FString& Atom, int64& OutValue)
	{
		const int32 Length = Atom.Len();
		if (Length == 0)
		{
			return false;
		}
		int32 Index = 0;
		bool bNegative = false;
		if (Atom[0] == TEXT('+') || Atom[0] == TEXT('-'))
		{
			bNegative = Atom[0] == TEXT('-');
			++Index;
		}
		if (Index >= Length)
		{
			return false;
		}

		uint64 Magnitude = 0;
		bool bOverflow = false;
		bool bPrevDigit = false;
		bool bAnyDigit = false;
		for (; Index < Length; ++Index)
		{
			const TCHAR Char = Atom[Index];
			if (Char == TEXT('_'))
			{
				if (!bPrevDigit || Index + 1 >= Length || !FChar::IsDigit(Atom[Index + 1]))
				{
					return false;
				}
				bPrevDigit = false;
				continue;
			}
			if (!FChar::IsDigit(Char))
			{
				return false;
			}
			const uint64 Digit = static_cast<uint64>(Char - TEXT('0'));
			if (Magnitude > (std::numeric_limits<uint64>::max() - Digit) / 10)
			{
				bOverflow = true;
			}
			else
			{
				Magnitude = Magnitude * 10 + Digit;
			}
			bPrevDigit = true;
			bAnyDigit = true;
		}
		if (!bAnyDigit)
		{
			return false;
		}

		const uint64 PositiveLimit = static_cast<uint64>(std::numeric_limits<int64>::max());
		const uint64 NegativeLimit = static_cast<uint64>(std::numeric_limits<int64>::max()) + 1;
		if (bNegative)
		{
			if (bOverflow || Magnitude > NegativeLimit)
			{
				return false;
			}
			if (Magnitude == NegativeLimit)
			{
				OutValue = std::numeric_limits<int64>::min();
			}
			else
			{
				OutValue = -static_cast<int64>(Magnitude);
			}
			return true;
		}
		if (bOverflow || Magnitude > PositiveLimit)
		{
			return false;
		}
		OutValue = static_cast<int64>(Magnitude);
		return true;
	}

	// Requires exponent digits; accepts trailing-dot, leading-dot, infinity, and NaN forms.
	inline bool ClassifyFloat(const FString& Atom, double& OutValue)
	{
		if (Atom.Len() == 0)
		{
			return false;
		}

		FString Body = Atom;
		double Sign = 1.0;
		if (Body[0] == TEXT('+') || Body[0] == TEXT('-'))
		{
			if (Body[0] == TEXT('-'))
			{
				Sign = -1.0;
			}
			Body = Body.RightChop(1);
		}

		const FString Lower = Body.ToLower();
		if (Lower == TEXT("inf") || Lower == TEXT("infinity"))
		{
			OutValue = Sign > 0.0 ? std::numeric_limits<double>::infinity()
								  : -std::numeric_limits<double>::infinity();
			return true;
		}
		if (Lower == TEXT("nan"))
		{
			OutValue = std::numeric_limits<double>::quiet_NaN();
			return true;
		}

		FString Cleaned;
		Cleaned.Reserve(Body.Len());
		const int32 Length = Body.Len();
		int32 Index = 0;

		auto IsDigitAt = [&Body, Length](int32 At) -> bool
		{
			return At >= 0 && At < Length && FChar::IsDigit(Body[At]);
		};

		auto ConsumeDigits = [&]() -> int32
		{
			int32 Count = 0;
			while (Index < Length)
			{
				const TCHAR Char = Body[Index];
				if (FChar::IsDigit(Char))
				{
					Cleaned.AppendChar(Char);
					++Count;
					++Index;
				}
				else if (Char == TEXT('_'))
				{
					if (!IsDigitAt(Index - 1) || !IsDigitAt(Index + 1))
					{
						return -1;
					}
					++Index;
				}
				else
				{
					break;
				}
			}
			return Count;
		};

		int32 IntDigits = 0;
		int32 FracDigits = 0;

		if (Index < Length && Body[Index] == TEXT('.'))
		{
			Cleaned.AppendChar(TEXT('.'));
			++Index;
			FracDigits = ConsumeDigits();
			if (FracDigits < 0 || FracDigits == 0)
			{
				return false;
			}
		}
		else
		{
			IntDigits = ConsumeDigits();
			if (IntDigits < 0 || IntDigits == 0)
			{
				return false;
			}
			if (Index < Length && Body[Index] == TEXT('.'))
			{
				Cleaned.AppendChar(TEXT('.'));
				++Index;
				FracDigits = ConsumeDigits();
				if (FracDigits < 0)
				{
					return false;
				}
			}
		}

		if (Index < Length && (Body[Index] == TEXT('e') || Body[Index] == TEXT('E')))
		{
			Cleaned.AppendChar(TEXT('e'));
			++Index;
			if (Index < Length && (Body[Index] == TEXT('+') || Body[Index] == TEXT('-')))
			{
				Cleaned.AppendChar(Body[Index]);
				++Index;
			}
			const int32 ExpDigits = ConsumeDigits();
			if (ExpDigits <= 0)
			{
				return false;
			}
		}

		if (Index != Length)
		{
			return false;
		}

		OutValue = Sign * FCString::Atod(*Cleaned);
		return true;
	}

	/**
	 * True when Text can be written as a bare atom: it tokenizes as exactly one atom, and that atom
	 * is a Symbol rather than a bool, integer, or float. Callers holding arbitrary text write a
	 * string literal instead when this is false.
	 */
	inline bool IsSafeBareAtom(const FString& Text)
	{
		// A leading ':' would make the atom a keyword rather than a value.
		if (Text.IsEmpty() || Text[0] == TEXT(':'))
		{
			return false;
		}
		for (TCHAR Char : Text)
		{
			switch (Char)
			{
			case TEXT(' '):
			case TEXT('\t'):
			case TEXT('\n'):
			case TEXT('\r'):
			// Each of these opens or closes something: a comment, a string, a name, a list, an array.
			case TEXT(';'):
			case TEXT('"'):
			case TEXT('`'):
			case TEXT('('):
			case TEXT(')'):
			case TEXT('['):
			case TEXT(']'):
				return false;
			default:
				break;
			}
		}
		bool bBoolValue = false;
		int64 IntValue = 0;
		double FloatValue = 0.0;
		return !ClassifyBool(Text, bBoolValue)
			&& !ClassifyInt(Text, IntValue)
			&& !ClassifyFloat(Text, FloatValue);
	}
}
