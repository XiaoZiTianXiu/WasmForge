// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "GraphDsl/DslCommentHeader.h"

namespace UE::GraphDsl
{
	namespace
	{
		// Non-finite output is intentionally rejected by ParseStrictTagNumber on readback.
		FString TagFloatText(float Value)
		{
			return FString::Printf(TEXT("%.4g"), Value);
		}
	}

	bool ParseStrictTagNumber(const FString& Token, float& OutValue)
	{
		int32 I = 0;
		const int32 N = Token.Len();
		if (I < N && (Token[I] == TEXT('+') || Token[I] == TEXT('-')))
		{
			++I;
		}
		int32 MantissaDigits = 0;
		while (I < N && FChar::IsDigit(Token[I]))
		{
			++I;
			++MantissaDigits;
		}
		if (I < N && Token[I] == TEXT('.'))
		{
			++I;
			while (I < N && FChar::IsDigit(Token[I]))
			{
				++I;
				++MantissaDigits;
			}
		}
		if (MantissaDigits == 0)
		{
			return false;
		}
		if (I < N && (Token[I] == TEXT('e') || Token[I] == TEXT('E')))
		{
			++I;
			if (I < N && (Token[I] == TEXT('+') || Token[I] == TEXT('-')))
			{
				++I;
			}
			int32 ExponentDigits = 0;
			while (I < N && FChar::IsDigit(Token[I]))
			{
				++I;
				++ExponentDigits;
			}
			if (ExponentDigits == 0)
			{
				return false;
			}
		}
		if (I != N)
		{
			return false;
		}
		OutValue = FCString::Atof(*Token);
		return true;
	}

	bool SplitCommentColorTag(const FString& Line, FLinearColor& OutColor, int32& OutFontSize, FString& OutLabel)
	{
		OutLabel = Line;
		if (!Line.StartsWith(TEXT("[")))
		{
			return false;
		}
		int32 CloseIndex = INDEX_NONE;
		if (!Line.FindChar(TEXT(']'), CloseIndex))
		{
			return false;
		}
		TArray<FString> Parts;
		Line.Mid(1, CloseIndex - 1).ParseIntoArrayWS(Parts);
		if (Parts.Num() < 3 || Parts.Num() > 5)
		{
			return false;
		}
		float Values[5] = { 0.0f, 0.0f, 0.0f, 1.0f, static_cast<float>(DefaultCommentFontSize) };
		for (int32 I = 0; I < Parts.Num(); ++I)
		{
			// Reject numeric prefixes such as "1oops"; the entire tag slot must be numeric.
			if (!ParseStrictTagNumber(Parts[I], Values[I]))
			{
				return false;
			}
		}
		OutColor = FLinearColor(Values[0], Values[1], Values[2], Values[3]);
		OutFontSize = FMath::Max(1, FMath::RoundToInt(Values[4]));
		OutLabel = Line.Mid(CloseIndex + 1).TrimStartAndEnd();
		return true;
	}

	FDslCommentHeader MakeCommentHeader(const TArray<FString>& Lines, int32 Line)
	{
		FDslCommentHeader Header;
		Header.Line = Line;
		TArray<FString> LabelLines;
		for (int32 I = 0; I < Lines.Num(); ++I)
		{
			if (I == 0)
			{
				FString Label;
				Header.bHasTag = SplitCommentColorTag(Lines[I], Header.Color, Header.FontSize, Label);
				LabelLines.Add(MoveTemp(Label));
			}
			else
			{
				LabelLines.Add(Lines[I]);
			}
		}
		Header.Text = FString::Join(LabelLines, TEXT("\n"));
		return Header;
	}

	TArray<FDslCommentHeader> MakeCommentHeaders(const TArray<FString>& Lines, int32 Line)
	{
		// The tokenizer consumed the first semicolon; any remaining run encodes depth.
		auto SplitDepth = [](const FString& RawLine, FString& OutContent) -> int32
		{
			int32 Extra = 0;
			while (Extra < RawLine.Len() && RawLine[Extra] == TEXT(';'))
			{
				++Extra;
			}
			OutContent = RawLine.Mid(Extra).TrimStart();
			return 1 + Extra;
		};

		TArray<FDslCommentHeader> Headers;
		TArray<FString> SegmentLines;
		int32 SegmentDepth = 0;
		auto FlushSegment = [&Headers, &SegmentLines, &SegmentDepth, Line]()
		{
			if (!SegmentLines.IsEmpty())
			{
				FDslCommentHeader Header = MakeCommentHeader(SegmentLines, Line);
				Header.Depth = SegmentDepth;
				Headers.Add(MoveTemp(Header));
				SegmentLines.Reset();
			}
		};
		for (const FString& RawLine : Lines)
		{
			FString Content;
			const int32 Depth = SplitDepth(RawLine, Content);
			if (Depth != SegmentDepth)
			{
				FlushSegment();
				SegmentDepth = Depth;
			}
			SegmentLines.Add(MoveTemp(Content));
		}
		FlushSegment();
		return Headers;
	}

	TArray<FString> BuildCommentHeaderLines(const FString& CommentText, const FLinearColor& Color, int32 FontSize, const FLinearColor& DefaultColor, int32 Depth)
	{
		TArray<FString> Lines;
		CommentText.Replace(TEXT("\r"), TEXT("")).ParseIntoArray(Lines, TEXT("\n"), /*bCullEmpty=*/false);
		if (Lines.Num() == 0)
		{
			Lines.Add(FString());
		}
		for (FString& Line : Lines)
		{
			Line.TrimStartAndEndInline();
		}
		if (FontSize != DefaultCommentFontSize || Color != DefaultColor)
		{
			FString Tag;
			if (FontSize != DefaultCommentFontSize)
			{
				Tag = FString::Printf(TEXT("[%s %s %s %s %d]"),
					*TagFloatText(Color.R), *TagFloatText(Color.G),
					*TagFloatText(Color.B), *TagFloatText(Color.A),
					FontSize);
			}
			else if (Color.A != 1.0f)
			{
				Tag = FString::Printf(TEXT("[%s %s %s %s]"),
					*TagFloatText(Color.R), *TagFloatText(Color.G),
					*TagFloatText(Color.B), *TagFloatText(Color.A));
			}
			else
			{
				Tag = FString::Printf(TEXT("[%s %s %s]"),
					*TagFloatText(Color.R), *TagFloatText(Color.G),
					*TagFloatText(Color.B));
			}
			Lines[0] = Lines[0].IsEmpty() ? Tag : FString::Printf(TEXT("%s %s"), *Tag, *Lines[0]);
		}
		// A leading semicolon would read back as extra nesting. Tags make the boundary unambiguous.
		if (Depth == 1)
		{
			for (FString& Line : Lines)
			{
				if (!Line.IsEmpty() && Line[0] != TEXT('['))
				{
					int32 Semis = 0;
					while (Semis < Line.Len() && Line[Semis] == TEXT(';'))
					{
						++Semis;
					}
					if (Semis > 0)
					{
						Line = Line.Mid(Semis).TrimStart();
					}
				}
			}
		}
		// Preserve the payload space after the depth run; tag lines remain flush with it.
		if (Depth > 1)
		{
			const FString Prefix = FString::ChrN(Depth - 1, TEXT(';'));
			for (FString& Line : Lines)
			{
				Line = Prefix + ((Line.IsEmpty() || Line[0] == TEXT('[')) ? Line : TEXT(" ") + Line);
			}
		}
		return Lines;
	}
}
