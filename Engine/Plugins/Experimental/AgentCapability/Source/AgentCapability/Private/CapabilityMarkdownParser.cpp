// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "CapabilityMarkdownParser.h"

#include "Containers/Array.h"
#include "Math/UnrealMathUtility.h"
#include "Misc/Char.h"

namespace UE::AgentCapability::Private
{
	constexpr TCHAR FrontmatterDelimiter[] = TEXT("---");
	constexpr TCHAR FrontmatterTerminator[] = TEXT("...");

	/// Number of leading space or tab characters. A blank line reports the whole line length.
	int32 GetIndentation(const FString& Line)
	{
		int32 Indentation = 0;
		while (Indentation < Line.Len() && (Line[Indentation] == TEXT(' ') || Line[Indentation] == TEXT('\t')))
		{
			++Indentation;
		}
		return Indentation;
	}

	bool IsBlank(const FString& Line)
	{
		return Line.TrimStartAndEnd().IsEmpty();
	}

	/// Removes the smallest indentation shared by every non-blank line. Blank lines become empty.
	void Dedent(TArray<FString>& InOutLines)
	{
		int32 CommonIndentation = MAX_int32;
		for (const FString& Line : InOutLines)
		{
			if (!IsBlank(Line))
			{
				CommonIndentation = FMath::Min(CommonIndentation, GetIndentation(Line));
			}
		}
		if (CommonIndentation == MAX_int32)
		{
			CommonIndentation = 0;
		}
		for (FString& Line : InOutLines)
		{
			Line = IsBlank(Line) ? FString() : Line.RightChop(CommonIndentation);
		}
	}

	bool TryUnescapeDoubleQuoted(const FString& Value, FString& OutValue)
	{
		OutValue.Reset();
		OutValue.Reserve(Value.Len());
		for (int32 Index = 0; Index < Value.Len(); ++Index)
		{
			const TCHAR Character = Value[Index];
			if (Character == TEXT('\\'))
			{
				if (Index + 1 >= Value.Len())
				{
					return false;
				}
				const TCHAR Escaped = Value[Index + 1];
				if (Escaped == TEXT('n'))
				{
					OutValue.AppendChar(TEXT('\n'));
					++Index;
					continue;
				}
				if (Escaped == TEXT('t'))
				{
					OutValue.AppendChar(TEXT('\t'));
					++Index;
					continue;
				}
				if (Escaped == TEXT('"') || Escaped == TEXT('\\') || Escaped == TEXT('/'))
				{
					OutValue.AppendChar(Escaped);
					++Index;
					continue;
				}
				return false;
			}
			if (Character == TEXT('"'))
			{
				return false;
			}
			OutValue.AppendChar(Character);
		}
		return true;
	}

	bool TryUnquote(const FString& Value, FString& OutValue)
	{
		if (Value.StartsWith(TEXT("\""), ESearchCase::CaseSensitive))
		{
			return Value.Len() >= 2 && Value.EndsWith(TEXT("\""), ESearchCase::CaseSensitive) && TryUnescapeDoubleQuoted(Value.Mid(1, Value.Len() - 2), OutValue);
		}
		if (Value.StartsWith(TEXT("'"), ESearchCase::CaseSensitive))
		{
			if (Value.Len() < 2 || !Value.EndsWith(TEXT("'"), ESearchCase::CaseSensitive))
			{
				return false;
			}
			const FString UnquotedValue = Value.Mid(1, Value.Len() - 2);
			OutValue.Reset();
			OutValue.Reserve(UnquotedValue.Len());
			for (int32 Index = 0; Index < UnquotedValue.Len(); ++Index)
			{
				if (UnquotedValue[Index] != TEXT('\''))
				{
					OutValue.AppendChar(UnquotedValue[Index]);
					continue;
				}
				if (Index + 1 >= UnquotedValue.Len() || UnquotedValue[Index + 1] != TEXT('\''))
				{
					return false;
				}
				OutValue.AppendChar(TEXT('\''));
				++Index;
			}
			return true;
		}
		OutValue = Value;
		return true;
	}

	/// Joins lines the way YAML folds a '>' block while preserving breaks around more-indented lines.
	FString Fold(const TArray<FString>& Lines)
	{
		FString Result;
		for (int32 Index = 0; Index < Lines.Num(); ++Index)
		{
			const FString& Line = Lines[Index];
			if (Line.IsEmpty())
			{
				if (Index > 0 && !Lines[Index - 1].IsEmpty() && FChar::IsWhitespace(Lines[Index - 1][0]))
				{
					Result.Append(TEXT("\n"));
				}
				Result.Append(TEXT("\n"));
				continue;
			}
			if (Index > 0 && !Lines[Index - 1].IsEmpty())
			{
				const bool bCurrentLineIsMoreIndented = FChar::IsWhitespace(Line[0]);
				const bool bPreviousLineIsMoreIndented = FChar::IsWhitespace(Lines[Index - 1][0]);
				Result.AppendChar(bCurrentLineIsMoreIndented || bPreviousLineIsMoreIndented ? TEXT('\n') : TEXT(' '));
			}
			Result.Append(Line);
		}
		return Result;
	}

	enum class EBlockChomping
	{
		Clip,
		Strip,
		Keep,
	};

	int32 FindYamlComment(const FString& Value, int32 SearchStart = 0)
	{
		for (int32 Index = SearchStart; Index < Value.Len(); ++Index)
		{
			if (Value[Index] == TEXT('#') && (Index == 0 || FChar::IsWhitespace(Value[Index - 1])))
			{
				return Index;
			}
		}
		return INDEX_NONE;
	}

	EBlockChomping GetBlockChomping(const FString& BlockHeader)
	{
		FString Header = BlockHeader;
		const int32 CommentIndex = FindYamlComment(Header, 1);
		if (CommentIndex != INDEX_NONE)
		{
			Header.LeftInline(CommentIndex);
		}
		for (int32 Index = 1; Index < Header.Len() && !FChar::IsWhitespace(Header[Index]); ++Index)
		{
			if (Header[Index] == TEXT('-'))
			{
				return EBlockChomping::Strip;
			}
			if (Header[Index] == TEXT('+'))
			{
				return EBlockChomping::Keep;
			}
		}
		return EBlockChomping::Clip;
	}

	bool IsValidBlockHeader(const FString& BlockHeader)
	{
		FString Header = BlockHeader;
		const int32 CommentIndex = FindYamlComment(Header, 1);
		if (CommentIndex != INDEX_NONE)
		{
			Header.LeftInline(CommentIndex);
		}
		Header.TrimEndInline();
		if (Header.IsEmpty() || (Header[0] != TEXT('|') && Header[0] != TEXT('>')))
		{
			return true;
		}

		bool bHasChompingIndicator = false;
		for (int32 Index = 1; Index < Header.Len(); ++Index)
		{
			const TCHAR Character = Header[Index];
			if ((Character == TEXT('+') || Character == TEXT('-')) && !bHasChompingIndicator)
			{
				bHasChompingIndicator = true;
				continue;
			}
			return false;
		}
		return true;
	}

	FString StripPlainScalarComment(const FString& InlineValue)
	{
		int32 SearchStart = 0;
		if (InlineValue.StartsWith(TEXT("'"), ESearchCase::CaseSensitive) || InlineValue.StartsWith(TEXT("\""), ESearchCase::CaseSensitive))
		{
			const TCHAR Quote = InlineValue[0];
			bool bFoundClosingQuote = false;
			for (int32 Index = 1; Index < InlineValue.Len(); ++Index)
			{
				if (Quote == TEXT('"') && InlineValue[Index] == TEXT('\\') && Index + 1 < InlineValue.Len())
				{
					++Index;
					continue;
				}
				if (Quote == TEXT('\'') && InlineValue[Index] == TEXT('\'') && Index + 1 < InlineValue.Len() && InlineValue[Index + 1] == TEXT('\''))
				{
					++Index;
					continue;
				}
				if (InlineValue[Index] == Quote)
				{
					SearchStart = Index + 1;
					bFoundClosingQuote = true;
					break;
				}
			}
			if (!bFoundClosingQuote)
			{
				return InlineValue;
			}
		}
		const int32 CommentIndex = FindYamlComment(InlineValue, SearchStart);
		if (CommentIndex != INDEX_NONE)
		{
			return InlineValue.Left(CommentIndex).TrimEnd();
		}
		return InlineValue;
	}

	bool IsBlockSequenceEntry(const FString& Line)
	{
		return Line.StartsWith(TEXT("-"), ESearchCase::CaseSensitive) && (Line.Len() == 1 || FChar::IsWhitespace(Line[1]));
	}

	bool ContainsPlainMappingSeparator(const FString& Line)
	{
		// Plain-scalar colons require separation whitespace or a line end to introduce a mapping.
		for (int32 Index = 0; Index < Line.Len(); ++Index)
		{
			if (Line[Index] == TEXT(':') && (Index + 1 == Line.Len() || Line[Index + 1] == TEXT(' ') || Line[Index + 1] == TEXT('\t')))
			{
				return true;
			}
		}
		return false;
	}

	FString FoldFlowScalar(const TArray<FString>& Lines, bool bDoubleQuoted)
	{
		FString Result;
		int32 BlankLineCount = 0;
		bool bHasPreviousLine = false;
		bool bPreviousBreakEscaped = false;
		for (int32 Index = 0; Index < Lines.Num(); ++Index)
		{
			const FString& SourceLine = Lines[Index];
			FString Line = SourceLine.TrimEnd();
			if (Line.IsEmpty())
			{
				++BlankLineCount;
				continue;
			}
			if (bHasPreviousLine)
			{
				for (int32 BlankIndex = 0; BlankIndex < BlankLineCount; ++BlankIndex)
				{
					Result.AppendChar(TEXT('\n'));
				}
				if (BlankLineCount == 0 && !bPreviousBreakEscaped)
				{
					Result.AppendChar(TEXT(' '));
				}
			}
			BlankLineCount = 0;

			int32 TrailingBackslashCount = 0;
			if (bDoubleQuoted && Index + 1 < Lines.Num())
			{
				// Only a physical line-ending backslash escapes the break; trailing spaces are not part of that escape.
				for (int32 CharacterIndex = SourceLine.Len() - 1; CharacterIndex >= 0 && SourceLine[CharacterIndex] == TEXT('\\'); --CharacterIndex)
				{
					++TrailingBackslashCount;
				}
			}
			bPreviousBreakEscaped = TrailingBackslashCount % 2 != 0;
			if (bPreviousBreakEscaped)
			{
				Line.LeftChopInline(1);
			}
			Result.Append(Line);
			bHasPreviousLine = true;
		}
		return Result;
	}

	bool TryBuildFlowScalar(const FString& InlineValue, const TArray<FString>& ContinuationLines, FString& OutValue)
	{
		TArray<FString> SourceLines;
		SourceLines.Reserve(ContinuationLines.Num() + 1);
		SourceLines.Add(InlineValue);
		SourceLines.Append(ContinuationLines);
		TArray<FString> ScalarLines;
		ScalarLines.Reserve(SourceLines.Num());
		bool bQuotedScalar = false;
		bool bDoubleQuoted = false;
		for (int32 Index = 0; Index < SourceLines.Num(); ++Index)
		{
			FString Line = SourceLines[Index].TrimStart();
			if (ScalarLines.IsEmpty())
			{
				Line = StripPlainScalarComment(Line);
				if (Line.IsEmpty())
				{
					continue;
				}
				bDoubleQuoted = Line.StartsWith(TEXT("\""), ESearchCase::CaseSensitive);
				bQuotedScalar = bDoubleQuoted || Line.StartsWith(TEXT("'"), ESearchCase::CaseSensitive);
				if (!bQuotedScalar && (Line.StartsWith(TEXT("[")) || Line.StartsWith(TEXT("{")) || Line.StartsWith(TEXT("&")) || Line.StartsWith(TEXT("*")) || Line.StartsWith(TEXT("!")) || IsBlockSequenceEntry(Line) || Line == TEXT("?") || Line.StartsWith(TEXT("? ")) || ContainsPlainMappingSeparator(Line)))
				{
					return false;
				}
			}
			else if (!bQuotedScalar)
			{
				const bool bBlankLine = IsBlank(Line);
				Line = StripPlainScalarComment(Line);
				if (ContainsPlainMappingSeparator(Line))
				{
					return false;
				}
				if (Line.IsEmpty() && !bBlankLine)
				{
					continue;
				}
			}
			ScalarLines.Add(MoveTemp(Line));
		}
		// Flow scalars discard continuation indentation. Only block scalars preserve more-indented line breaks.
		const FString Folded = FoldFlowScalar(ScalarLines, bDoubleQuoted);
		return TryUnquote(StripPlainScalarComment(Folded).TrimStartAndEnd(), OutValue);
	}

	bool TryBuildScalar(const FString& InlineValue, TArray<FString>& InOutContinuationLines, FString& OutValue)
	{
		const bool bLiteralBlock = InlineValue.StartsWith(TEXT("|"), ESearchCase::CaseSensitive);
		const bool bFoldedBlock = InlineValue.StartsWith(TEXT(">"), ESearchCase::CaseSensitive);
		if (bLiteralBlock || bFoldedBlock)
		{
			const EBlockChomping Chomping = GetBlockChomping(InlineValue);
			int32 TrailingEmptyLineCount = 0;
			while (!InOutContinuationLines.IsEmpty() && InOutContinuationLines.Last().IsEmpty())
			{
				InOutContinuationLines.Pop();
				++TrailingEmptyLineCount;
			}
			Dedent(InOutContinuationLines);
			OutValue = bLiteralBlock ? FString::Join(InOutContinuationLines, TEXT("\n")) : Fold(InOutContinuationLines);
			if (Chomping != EBlockChomping::Strip && !OutValue.IsEmpty())
			{
				OutValue.Append(TEXT("\n"));
			}
			if (Chomping == EBlockChomping::Keep && !OutValue.IsEmpty())
			{
				for (int32 Index = 0; Index < TrailingEmptyLineCount; ++Index)
				{
					OutValue.Append(TEXT("\n"));
				}
			}
			return true;
		}

		return TryBuildFlowScalar(InlineValue, InOutContinuationLines, OutValue);
	}

	bool TryParseCapabilityMarkdown(const FString& FileContents, FCapabilityMarkdownFile& OutFile, bool bIncludeBody)
	{
		OutFile = {};
		TArray<FString> Lines;
		FileContents.ParseIntoArrayLines(Lines, /*bCullEmpty*/ false);
		// A YAML document delimiter must begin the line. Trimming the start would accept an indented one.
		if (Lines.IsEmpty() || Lines[0].TrimEnd() != FrontmatterDelimiter)
		{
			return false;
		}

		int32 ClosingIndex = INDEX_NONE;
		for (int32 Index = 1; Index < Lines.Num(); ++Index)
		{
			// Only the end is trimmed, so an indented `---` inside a block scalar stays content, not a delimiter.
			const FString Trimmed = Lines[Index].TrimEnd();
			if (Trimmed == FrontmatterDelimiter || Trimmed == FrontmatterTerminator)
			{
				ClosingIndex = Index;
				break;
			}
		}
		if (ClosingIndex == INDEX_NONE)
		{
			return false;
		}

		int32 FirstBodyLine = ClosingIndex + 1;
		while (FirstBodyLine < Lines.Num() && IsBlank(Lines[FirstBodyLine]))
		{
			++FirstBodyLine;
		}
		if (bIncludeBody)
		{
			const TArrayView<const FString> BodyLines(Lines.GetData() + FirstBodyLine, Lines.Num() - FirstBodyLine);
			OutFile.Body = FString::Join(BodyLines, TEXT("\n"));
		}

		int32 Index = 1;
		while (Index < ClosingIndex)
		{
			const FString Line = Lines[Index];
			++Index;
			if (IsBlank(Line) || Line.TrimStart().StartsWith(TEXT("#"), ESearchCase::CaseSensitive) || GetIndentation(Line) != 0)
			{
				continue;
			}

			int32 ColonIndex = INDEX_NONE;
			if (!Line.FindChar(TEXT(':'), ColonIndex))
			{
				return false;
			}
			const FString Key = Line.Left(ColonIndex).TrimStartAndEnd();
			const FString InlineValue = Line.RightChop(ColonIndex + 1).TrimStart();
			const bool bSupportedField = Key.Equals(TEXT("name"), ESearchCase::CaseSensitive) || Key.Equals(TEXT("description"), ESearchCase::CaseSensitive);
			if (!bSupportedField)
			{
				const bool bMayHaveIndentationlessSequence = StripPlainScalarComment(InlineValue).IsEmpty();
				while (Index < ClosingIndex)
				{
					const FString& NextLine = Lines[Index];
					if (!IsBlank(NextLine) && GetIndentation(NextLine) == 0 && !NextLine.StartsWith(TEXT("#")) && !(bMayHaveIndentationlessSequence && IsBlockSequenceEntry(NextLine)))
					{
						break;
					}
					++Index;
				}
				continue;
			}
			if (!IsValidBlockHeader(InlineValue))
			{
				return false;
			}

			TArray<FString> ContinuationLines;
			while (Index < ClosingIndex)
			{
				const FString& NextLine = Lines[Index];
				if (IsBlank(NextLine))
				{
					ContinuationLines.Add(FString());
					++Index;
					continue;
				}
				if (GetIndentation(NextLine) == 0)
				{
					break;
				}
				ContinuationLines.Add(NextLine);
				++Index;
			}
			if (!Key.IsEmpty())
			{
				if (OutFile.Fields.Contains(Key))
				{
					return false;
				}
				FString Value;
				if (!TryBuildScalar(InlineValue, ContinuationLines, Value))
				{
					return false;
				}
				OutFile.Fields.Add(Key, MoveTemp(Value));
			}
		}

		return true;
	}
}
