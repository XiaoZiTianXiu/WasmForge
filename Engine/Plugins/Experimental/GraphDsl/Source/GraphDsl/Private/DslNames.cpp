// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "GraphDsl/DslNames.h"

#include "Containers/StringView.h"
#include "UObject/NameTypes.h"

namespace UE::GraphDsl::Names
{
	namespace
	{
		bool IsSegmentUnsafe(TCHAR Char)
		{
			switch (Char)
			{
			case TEXT(' '):
			case TEXT('\t'):
			case TEXT('\n'):
			case TEXT('\r'):
			case TEXT(';'):
			case TEXT('"'):
			case TEXT('('):
			case TEXT(')'):
			// Brackets delimit arrays. '|' remains safe because Blueprint node type IDs use it.
			case TEXT('['):
			case TEXT(']'):
			// The delimiter and its escape character, same as a backtick-quoted DSL name.
			case TEXT('`'):
			case TEXT('\\'):
				return true;
			default:
				return false;
			}
		}

		/** Backtick-quotes Name when IsUnsafe rejects a character; otherwise returns Name unchanged.
		 * Escaping matches the DSL formatter. */
		FString EncodeSegmentImpl(const FString& Name, TFunctionRef<bool(TCHAR)> IsUnsafe)
		{
			bool bNeedsQuoting = false;
			for (TCHAR Char : Name)
			{
				if (IsUnsafe(Char))
				{
					bNeedsQuoting = true;
					break;
				}
			}
			if (!bNeedsQuoting)
			{
				return Name;
			}
			FString Result;
			Result.Reserve(Name.Len() + 2);
			Result.AppendChar(TEXT('`'));
			for (TCHAR Char : Name)
			{
				if (Char == TEXT('`') || Char == TEXT('\\'))
				{
					Result.AppendChar(TEXT('\\'));
				}
				Result.AppendChar(Char);
			}
			Result.AppendChar(TEXT('`'));
			return Result;
		}

		/** Reads a backtick-delimited run beginning at OpenIndex. Escaping matches DslParser's
		 * quoted-name reader. Returns false if the run is unterminated; on success, OutEnd points
		 * immediately after the closing delimiter. */
		bool ReadQuotedSegment(const FString& Source, int32 OpenIndex, FString& OutText, int32& OutEnd)
		{
			const int32 Length = Source.Len();
			int32 Cursor = OpenIndex + 1;
			while (Cursor < Length && Source[Cursor] != TEXT('`'))
			{
				if (Source[Cursor] == TEXT('\\'))
				{
					++Cursor;
				}
				++Cursor;
			}
			if (Cursor >= Length)
			{
				return false;
			}
			OutText = Source.Mid(OpenIndex + 1, Cursor - (OpenIndex + 1))
						  .Replace(TEXT("\\`"), TEXT("`"))
						  .Replace(TEXT("\\\\"), TEXT("\\"));
			OutEnd = Cursor + 1;
			return true;
		}
	}

	FString EncodeSegment(const FString& Name)
	{
		return EncodeSegmentImpl(Name, [](TCHAR Char) { return IsSegmentUnsafe(Char); });
	}

	FString EncodeScopeSegment(const FString& Name)
	{
		return EncodeSegmentImpl(Name, [](TCHAR Char) { return IsSegmentUnsafe(Char) || Char == TEXT('/'); });
	}

	FName FindExistingName(const FString& Name)
	{
		const FName Found(*Name, FNAME_Find);
		if (Found.IsNone() || !Found.GetComparisonIndex().IsNone())
		{
			return Found;
		}
		int32 Underscore = INDEX_NONE;
		const bool bBaseIsNone = Name.FindLastChar(TEXT('_'), Underscore)
			&& FStringView(Name).Left(Underscore).Equals(TEXT("None"), ESearchCase::IgnoreCase);
		return bBaseIsNone ? Found : FName();
	}

	FString CanonicalScope(const FString& Scope)
	{
		TArray<FString> Encoded;
		for (const FString& Segment : SplitScopeSegments(Scope))
		{
			Encoded.Add(EncodeScopeSegment(Segment));
		}
		return FString::Join(Encoded, TEXT("/"));
	}

	FString DecodeSegment(const FString& Segment)
	{
		if (!Segment.IsEmpty() && Segment[0] == TEXT('`'))
		{
			FString Decoded;
			int32 End = 0;
			if (ReadQuotedSegment(Segment, 0, Decoded, End) && End == Segment.Len())
			{
				return Decoded;
			}
		}
		return Segment;
	}

	TArray<FString> SplitScopeSegments(const FString& Scope)
	{
		TArray<FString> Segments;
		if (Scope.IsEmpty())
		{
			return Segments;
		}
		const int32 Length = Scope.Len();
		int32 Start = 0;
		for (int32 Index = 0; Index <= Length; ++Index)
		{
			if (Index < Length && Scope[Index] == TEXT('`'))
			{
				/** Skip a quoted run so an internal slash is not a separator. An unterminated run
				 * consumes the remaining text, which DecodeSegment then preserves as malformed input. */
				FString Unused;
				int32 End = 0;
				Index = ReadQuotedSegment(Scope, Index, Unused, End) ? End - 1 : Length - 1;
				continue;
			}
			if (Index == Length || Scope[Index] == TEXT('/'))
			{
				Segments.Add(DecodeSegment(Scope.Mid(Start, Index - Start)));
				Start = Index + 1;
			}
		}
		return Segments;
	}

	FString UniquifyName(const FString& Base, TFunctionRef<bool(const FString&)> IsTaken, bool bClampToNameSize)
	{
		FString Candidate = (bClampToNameSize && Base.Len() >= NAME_SIZE) ? Base.Left(NAME_SIZE - 1) : Base;
		if (!IsTaken(Candidate))
		{
			return Candidate;
		}
		for (int32 Suffix = 2; ; ++Suffix)
		{
			const FString SuffixText = FString::Printf(TEXT("_%d"), Suffix);
			if (bClampToNameSize)
			{
				const int32 MaxBaseLen = NAME_SIZE - 1 - SuffixText.Len();
				Candidate = (Base.Len() > MaxBaseLen ? Base.Left(MaxBaseLen) : Base) + SuffixText;
			}
			else
			{
				Candidate = Base + SuffixText;
			}
			if (!IsTaken(Candidate))
			{
				return Candidate;
			}
		}
	}
}
