// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "KnowledgeBaseMarkdownParser.h"

#include "Containers/Set.h"
#include "Dom/JsonObject.h"
#include "Internationalization/LocKeyFuncs.h"
#include "KnowledgeBaseLog.h"
#include "KnowledgeBaseMarkdownDocument.h"
#include "KnowledgeBaseText.h"
#include "Math/UnrealMathUtility.h"
#include "Misc/Char.h"
#include "Misc/StringBuilder.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "Serialization/JsonWriter.h"
#include "Templates/SharedPointer.h"
#include "Types/KnowledgeBaseEntry.h"

namespace UE::KnowledgeBase::Markdown::Private
{
	constexpr const TCHAR* FrontmatterFence = TEXT("---");
	constexpr const TCHAR* BlockMarker = TEXT("kb");

	void SplitLines(const FString& Text, TArray<FString>& OutLines)
	{
		Text.ParseIntoArray(OutLines, TEXT("\n"), false);
		for (FString& Line : OutLines)
		{
			Line.RemoveFromEnd(TEXT("\r"));
		}
	}

	FString UnquoteScalar(const FString& Value);

	void ParseTagList(const FString& Value, TArray<FString>& OutTags)
	{
		// Only a bracket pair is a list; a lone bracket belongs to the first or last tag.
		FString Trimmed = Value.TrimStartAndEnd();
		if (Trimmed.Len() >= 2 && Trimmed.StartsWith(TEXT("[")) && Trimmed.EndsWith(TEXT("]")))
		{
			Trimmed.MidInline(1, Trimmed.Len() - 2);
		}

		TArray<FString> Raw;
		Trimmed.ParseIntoArray(Raw, TEXT(","), true);
		for (const FString& Item : Raw)
		{
			// Only a matching pair of quotes is stripped: a tag that merely ends in an apostrophe keeps it.
			const FString Tag = UnquoteScalar(Item);
			if (!Tag.IsEmpty())
			{
				Markdown::AddTagUnique(OutTags, Tag);
			}
		}
	}

	FString UnquoteScalar(const FString& Value)
	{
		FString Result = Value.TrimStartAndEnd();
		if (Result.Len() >= 2)
		{
			const TCHAR First = Result[0];
			if ((First == TEXT('"') || First == TEXT('\'')) && Result[Result.Len() - 1] == First)
			{
				Result.MidInline(1, Result.Len() - 2);
			}
		}
		return Result;
	}

	void SkipJsonWhitespace(const FString& Text, int32& Cursor)
	{
		while (Cursor < Text.Len() && FChar::IsWhitespace(Text[Cursor]))
		{
			++Cursor;
		}
	}

	/** Moves Cursor from a string's opening quote to just past its closing one; false when the text ends first. */
	bool SkipJsonString(const FString& Text, int32& Cursor)
	{
		++Cursor;
		while (Cursor < Text.Len())
		{
			if (Text[Cursor] == TEXT('\\'))
			{
				Cursor += 2;
				continue;
			}
			if (Text[Cursor] == TEXT('"'))
			{
				++Cursor;
				return true;
			}
			++Cursor;
		}
		return false;
	}

	/** Moves Cursor past one JSON value of any kind, nesting included; false when the text ends first. */
	bool SkipJsonValue(const FString& Text, int32& Cursor)
	{
		SkipJsonWhitespace(Text, Cursor);
		if (Cursor >= Text.Len())
		{
			return false;
		}

		if (Text[Cursor] == TEXT('"'))
		{
			return SkipJsonString(Text, Cursor);
		}

		if (Text[Cursor] == TEXT('{') || Text[Cursor] == TEXT('['))
		{
			int32 Depth = 0;
			while (Cursor < Text.Len())
			{
				const TCHAR Char = Text[Cursor];
				if (Char == TEXT('"'))
				{
					if (!SkipJsonString(Text, Cursor))
					{
						return false;
					}
					continue;
				}
				if (Char == TEXT('{') || Char == TEXT('['))
				{
					++Depth;
				}
				else if (Char == TEXT('}') || Char == TEXT(']'))
				{
					if (--Depth == 0)
					{
						++Cursor;
						return true;
					}
				}
				++Cursor;
			}
			return false;
		}

		while (Cursor < Text.Len() && Text[Cursor] != TEXT(',') && Text[Cursor] != TEXT('}') && Text[Cursor] != TEXT(']') && !FChar::IsWhitespace(Text[Cursor]))
		{
			++Cursor;
		}
		return true;
	}

	/** Returns a scalar as a YAML line can carry it: quoted when a colon, hash, quote or padding would otherwise change its meaning. */
	FString RenderScalar(const FString& Value)
	{
		const bool bNeedsQuotes = Value.IsEmpty()
			|| Value.Contains(TEXT(": ")) || Value.EndsWith(TEXT(":")) || Value.Contains(TEXT(" #"))
			|| Value.StartsWith(TEXT("#")) || Value.StartsWith(TEXT("\"")) || Value.StartsWith(TEXT("'"))
			|| Value.StartsWith(TEXT("[")) || Value.StartsWith(TEXT("{")) || Value.StartsWith(TEXT("-"))
			|| Value != Value.TrimStartAndEnd();
		if (!bNeedsQuotes)
		{
			return Value;
		}

		// The parser strips one matching pair of quotes and nothing else, so pick the kind the value does not contain.
		const TCHAR Quote = Value.Contains(TEXT("\"")) ? TEXT('\'') : TEXT('"');
		return FString::Printf(TEXT("%c%s%c"), Quote, *Value, Quote);
	}

	/** Returns the text of a YAML block list item ("- value"), or false when the line is not one. */
	bool TryParseListItem(const FString& Line, FString& OutValue)
	{
		const FString Trimmed = Line.TrimStartAndEnd();
		if (!Trimmed.StartsWith(TEXT("-")))
		{
			return false;
		}

		OutValue = UnquoteScalar(Trimmed.Mid(1));
		return !OutValue.IsEmpty();
	}

	/** The marker run a fence line opens or closes with; Length 0 means the line is not a fence. */
	struct FFence
	{
		TCHAR Marker = 0;
		int32 Length = 0;
	};

	/**
	 * Returns the fence a line opens or closes, per CommonMark: three or more backticks or tildes indented by
	 * fewer than four columns. Four columns make an indented code block, whose lines are never fences, and a
	 * backtick fence's info string cannot contain a backtick, so "```foo``` is the syntax" is inline code in
	 * prose. Read as a fence, either would swallow every block up to the next bare fence.
	 */
	FFence GetFence(const FString& Line)
	{
		int32 Indent = 0;
		int32 Cursor = 0;
		while (Cursor < Line.Len() && (Line[Cursor] == TEXT(' ') || Line[Cursor] == TEXT('\t')))
		{
			Indent += Line[Cursor] == TEXT('\t') ? 4 - (Indent % 4) : 1;
			++Cursor;
		}

		FFence Fence;
		if (Indent >= 4 || Cursor >= Line.Len() || (Line[Cursor] != TEXT('`') && Line[Cursor] != TEXT('~')))
		{
			return Fence;
		}

		const TCHAR Marker = Line[Cursor];
		int32 Length = 0;
		while (Cursor + Length < Line.Len() && Line[Cursor + Length] == Marker)
		{
			++Length;
		}

		if (Length < 3)
		{
			return Fence;
		}

		int32 LaterBacktick = INDEX_NONE;
		if (Marker == TEXT('`') && Line.Mid(Cursor + Length).FindChar(TEXT('`'), LaterBacktick))
		{
			return Fence;
		}

		Fence.Marker = Marker;
		Fence.Length = Length;
		return Fence;
	}

	/** Returns true for a line indented four or more columns: an indented code block, never a heading or a summary. */
	bool IsIndentedCode(const FString& Line)
	{
		return Line.StartsWith(TEXT("    ")) || Line.StartsWith(TEXT("\t"));
	}

	/** Returns true for a thematic break ("---", "***", "___", spaces allowed), which is a rule, not a summary. */
	bool IsThematicBreak(const FString& Line)
	{
		TCHAR Marker = 0;
		int32 Count = 0;
		for (const TCHAR Char : Line)
		{
			if (Char == TEXT(' ') || Char == TEXT('\t'))
			{
				continue;
			}
			if (Char != TEXT('-') && Char != TEXT('*') && Char != TEXT('_'))
			{
				return false;
			}
			if (Marker == 0)
			{
				Marker = Char;
			}
			else if (Char != Marker)
			{
				return false;
			}
			++Count;
		}
		return Count >= 3;
	}

	FString GetFenceInfoString(const FString& Line)
	{
		const FString Trimmed = Line.TrimStart();
		return Trimmed.Mid(GetFence(Line).Length).TrimStartAndEnd();
	}

	/** Returns true when the line closes a fence opened with Open: the same marker, at least as long, and no info string. */
	bool IsClosingFence(const FString& Line, const FFence& Open)
	{
		const FFence Fence = GetFence(Line);
		return Fence.Marker == Open.Marker && Fence.Length >= Open.Length && GetFenceInfoString(Line).IsEmpty();
	}

	/**
	 * Attributes live on the info string because JSON has no comment syntax, so anything inside the
	 * block would make it unparseable by ordinary tooling.
	 */
	void ParseInfoAttributes(const FString& InfoString, FMarkdownBlock& OutBlock)
	{
		int32 Cursor = 0;
		while (Cursor < InfoString.Len())
		{
			while (Cursor < InfoString.Len() && FChar::IsWhitespace(InfoString[Cursor]))
			{
				++Cursor;
			}

			const int32 KeyStart = Cursor;
			while (Cursor < InfoString.Len() && InfoString[Cursor] != TEXT('=') && !FChar::IsWhitespace(InfoString[Cursor]))
			{
				++Cursor;
			}

			// A bare token carries no value: the first one is the language, "kb" is the marker, anything else is
			// an author's annotation to carry through.
			if (Cursor >= InfoString.Len() || InfoString[Cursor] != TEXT('='))
			{
				const FString Token = InfoString.Mid(KeyStart, Cursor - KeyStart);
				if (!Token.IsEmpty() && !Token.Equals(BlockMarker, ESearchCase::CaseSensitive))
				{
					if (OutBlock.Language.IsEmpty())
					{
						OutBlock.Language = Token;
					}
					else
					{
						OutBlock.ExtraAttributes += (OutBlock.ExtraAttributes.IsEmpty() ? TEXT("") : TEXT(" ")) + Token;
					}
				}
				++Cursor;
				continue;
			}

			const FString Key = InfoString.Mid(KeyStart, Cursor - KeyStart);
			++Cursor;

			FString Value;
			bool bWellFormed = true;
			if (Cursor < InfoString.Len() && (InfoString[Cursor] == TEXT('"') || InfoString[Cursor] == TEXT('\'')))
			{
				const TCHAR Quote = InfoString[Cursor++];
				const int32 ValueStart = Cursor;
				while (Cursor < InfoString.Len() && InfoString[Cursor] != Quote)
				{
					++Cursor;
				}
				bWellFormed = Cursor < InfoString.Len();
				Value = InfoString.Mid(ValueStart, Cursor - ValueStart);
				++Cursor;
			}
			else
			{
				const int32 ValueStart = Cursor;
				while (Cursor < InfoString.Len() && !FChar::IsWhitespace(InfoString[Cursor]))
				{
					++Cursor;
				}
				Value = InfoString.Mid(ValueStart, Cursor - ValueStart);
			}

			if (Key.Equals(TEXT("id"), ESearchCase::CaseSensitive))
			{
				OutBlock.Id = Value;
			}
			else if (Key.Equals(TEXT("summary"), ESearchCase::CaseSensitive))
			{
				OutBlock.Summary = Value;
			}
			else if (Key.Equals(TEXT("tags"), ESearchCase::CaseSensitive))
			{
				ParseTagList(Value, OutBlock.Tags);
			}
			else
			{
				// Verbatim, quoting included, so what the author wrote is what comes back out. An attribute whose
				// quote never closed is re-rendered closed instead: written back as it was, it would swallow
				// whatever followed it on the next read.
				const FString Raw = bWellFormed
					? InfoString.Mid(KeyStart, FMath::Min(Cursor, InfoString.Len()) - KeyStart)
					: FString::Printf(TEXT("%s=\"%s\""), *Key, *Value.Replace(TEXT("\""), TEXT("'")));
				OutBlock.ExtraAttributes += (OutBlock.ExtraAttributes.IsEmpty() ? TEXT("") : TEXT(" ")) + Raw;
			}
		}
	}

	/**
	 * Returns true for ` ```json kb ... ` and friends. A plain json block is documentation, not knowledge. Only a
	 * bare token counts: "kb" inside a quoted attribute value, as in title="my kb notes", does not, which is
	 * how ParseInfoAttributes reads the same line.
	 */
	bool IsKnowledgeBlock(const FString& InfoString)
	{
		int32 Cursor = 0;
		while (Cursor < InfoString.Len())
		{
			while (Cursor < InfoString.Len() && FChar::IsWhitespace(InfoString[Cursor]))
			{
				++Cursor;
			}

			const int32 TokenStart = Cursor;
			while (Cursor < InfoString.Len() && !FChar::IsWhitespace(InfoString[Cursor]) && InfoString[Cursor] != TEXT('='))
			{
				++Cursor;
			}

			if (Cursor < InfoString.Len() && InfoString[Cursor] == TEXT('='))
			{
				// Skip the value, quoted or bare, so a quoted "kb" is never seen as a token.
				++Cursor;
				if (Cursor < InfoString.Len() && (InfoString[Cursor] == TEXT('"') || InfoString[Cursor] == TEXT('\'')))
				{
					const TCHAR Quote = InfoString[Cursor++];
					while (Cursor < InfoString.Len() && InfoString[Cursor] != Quote)
					{
						++Cursor;
					}
					++Cursor;
				}
				else
				{
					while (Cursor < InfoString.Len() && !FChar::IsWhitespace(InfoString[Cursor]))
					{
						++Cursor;
					}
				}
				continue;
			}

			if (FStringView(InfoString).Mid(TokenStart, Cursor - TokenStart).Equals(BlockMarker, ESearchCase::CaseSensitive))
			{
				return true;
			}
		}
		return false;
	}


	/** The slug is a persisted id, so it must come out the same on every platform: no locale-dependent classification or folding. */
	FString SlugifySummary(const FString& Summary)
	{
		TStringBuilder<128> Builder;
		bool bPendingSeparator = false;
		for (const TCHAR Char : Summary)
		{
			if (UE::KnowledgeBase::Text::IsWordCharacter(Char))
			{
				if (bPendingSeparator && Builder.Len() > 0)
				{
					Builder.AppendChar(TEXT('-'));
				}
				Builder.AppendChar(UE::KnowledgeBase::Text::ToLowerAscii(Char));
				bPendingSeparator = false;
			}
			else
			{
				bPendingSeparator = true;
			}
		}

		FString Slug = Builder.ToString();
		constexpr int32 MaxSlugLength = 48;
		if (Slug.Len() > MaxSlugLength)
		{
			Slug.LeftInline(MaxSlugLength);
			Slug.RemoveFromEnd(TEXT("-"));
		}
		return Slug;
	}

	/** Returns a fence at least one backtick longer than the longest run in the content it must enclose. */
	FString MakeEnclosingFence(const FString& Content)
	{
		int32 LongestRun = 0;
		int32 CurrentRun = 0;
		for (const TCHAR Char : Content)
		{
			CurrentRun = Char == TEXT('`') ? CurrentRun + 1 : 0;
			LongestRun = FMath::Max(LongestRun, CurrentRun);
		}

		return FString::ChrN(FMath::Max(LongestRun + 1, 3), TEXT('`'));
	}

	/** Injects "_parent" before the closing brace of an already-valid JSON object, replacing one that is already there, without reserialising or reformatting the rest. */
	FString AddParentToJson(const FString& Json, const FString& Parent)
	{
		const FString Stripped = StripParentFromJson(Json);
		const FString Trimmed = Stripped.TrimStartAndEnd();
		if (!Trimmed.StartsWith(TEXT("{")) || !Trimmed.EndsWith(TEXT("}")))
		{
			return Json;
		}

		const bool bEmptyObject = Trimmed.Mid(1, Trimmed.Len() - 2).TrimStartAndEnd().IsEmpty();
		const FString ParentField = FString::Printf(TEXT("%s\"_parent\":%s}"), bEmptyObject ? TEXT("") : TEXT(","), *::EscapeJsonString(Parent));

		const int32 CloseIndex = Stripped.Find(TEXT("}"), ESearchCase::CaseSensitive, ESearchDir::FromEnd);
		return Stripped.Left(CloseIndex) + ParentField + Stripped.Mid(CloseIndex + 1);
	}

	/**
	 * Renders one info-string attribute, leading space included. Backticks and newlines cannot sit on a fence
	 * line and are replaced first; the quote kind is then chosen against the result, so the delimiter never
	 * appears inside the value and the parser reads the whole of it back. The parser accepts either kind, so
	 * a hand-authored id holding double quotes is wrapped in single ones and kept as written; only a value
	 * holding both kinds is normalised, since no quoting can carry it.
	 */
	FString RenderAttribute(const TCHAR* Key, const FString& Value)
	{
		const FString Carriable = Value.Replace(TEXT("`"), TEXT("'")).Replace(TEXT("\r\n"), TEXT(" ")).Replace(TEXT("\n"), TEXT(" "));
		const bool bHasDoubleQuote = Carriable.Contains(TEXT("\""));
		const bool bHasSingleQuote = Carriable.Contains(TEXT("'"));
		if (bHasDoubleQuote && !bHasSingleQuote)
		{
			return FString::Printf(TEXT(" %s='%s'"), Key, *Carriable);
		}

		return FString::Printf(TEXT(" %s=\"%s\""), Key, *Carriable.Replace(TEXT("\""), TEXT("'")));
	}

	/**
	 * Appends the tags line, or lines. The inline form splits on commas before it unquotes, so a tag carrying
	 * a comma, a bracket or a quote can only be written as a block list; everything else stays inline.
	 */
	void AppendTagsLines(const TArray<FString>& Tags, TArray<FString>& OutLines)
	{
		const bool bInlineSafe = !Tags.ContainsByPredicate([](const FString& Tag)
		{
			return Tag.Contains(TEXT(",")) || Tag.Contains(TEXT("[")) || Tag.Contains(TEXT("]"))
				|| Tag.Contains(TEXT("\"")) || Tag.Contains(TEXT("'")) || Tag != Tag.TrimStartAndEnd();
		});

		if (bInlineSafe)
		{
			OutLines.Add(FString::Printf(TEXT("tags: [%s]"), *FString::Join(Tags, TEXT(", "))));
			return;
		}

		OutLines.Add(TEXT("tags:"));
		for (const FString& Tag : Tags)
		{
			OutLines.Add(FString::Printf(TEXT("  - %s"), *RenderScalar(Tag)));
		}
	}
}

namespace UE::KnowledgeBase
{

FMarkdownDocument::FMarkdownDocument(const FString& Text, const FString& DefaultId, const FString& FilePath)
{
	using namespace Markdown::Private;

	TArray<FString> Lines;
	SplitLines(Text, Lines);

	int32 BodyStart = 0;
	if (Lines.Num() > 0 && Lines[0].TrimStartAndEnd() == FrontmatterFence)
	{
		int32 CloseIndex = INDEX_NONE;
		for (int32 Index = 1; Index < Lines.Num(); ++Index)
		{
			if (Lines[Index].TrimStartAndEnd() == FrontmatterFence)
			{
				CloseIndex = Index;
				break;
			}
		}

		if (CloseIndex == INDEX_NONE)
		{
			UE_LOGF(LogKnowledgeBase, Warning,
				"Unterminated frontmatter in '%ls'; treating the whole file as prose.", *FilePath);
		}
		else
		{
			ParseFrontmatter(Lines, CloseIndex);
			BodyStart = CloseIndex + 1;
		}
	}

	if (Id.IsEmpty())
	{
		Id = DefaultId;
	}

	// Derived before the block loop, because a block with no summary attribute falls back to it. Fenced
	// content is skipped whole: a file opening with a block would otherwise get "{" as its summary, and the
	// first write would then pin that into the frontmatter.
	if (Summary.IsEmpty())
	{
		FFence OpenFence;
		for (int32 Index = BodyStart; Index < Lines.Num(); ++Index)
		{
			const FFence Fence = GetFence(Lines[Index]);
			if (OpenFence.Length > 0)
			{
				if (IsClosingFence(Lines[Index], OpenFence))
				{
					OpenFence = FFence();
				}
				continue;
			}
			if (Fence.Length > 0)
			{
				OpenFence = Fence;
				continue;
			}

			if (IsIndentedCode(Lines[Index]))
			{
				continue;
			}

			FString Candidate = Lines[Index].TrimStartAndEnd();
			if (Candidate.IsEmpty() || IsThematicBreak(Candidate))
			{
				continue;
			}

			while (Candidate.StartsWith(TEXT("#")))
			{
				Candidate.RemoveFromStart(TEXT("#"));
			}

			Summary = Candidate.TrimStartAndEnd();
			break;
		}
	}

	if (Summary.IsEmpty())
	{
		Summary = Id;
	}

	ParseBody(Lines, BodyStart, FilePath);
}

void FMarkdownDocument::ParseFrontmatter(const TArray<FString>& Lines, int32 CloseIndex)
{
	using namespace Markdown::Private;

	bool bInTagsList = false;
	for (int32 Index = 1; Index < CloseIndex; ++Index)
	{
		const FString& Line = Lines[Index];

		// A block list under "tags:" is the only nested YAML the document models; its items are folded into
		// Tags and not kept as lines, because the writer re-renders tags inline.
		FString ListItem;
		if (bInTagsList && TryParseListItem(Line, ListItem))
		{
			Markdown::AddTagUnique(Tags, ListItem);
			FrontmatterLines.Last().ListItemLines.Add(Line);
			FrontmatterLines.Last().ParsedTags = Tags;
			continue;
		}
		bInTagsList = false;

		FFrontmatterLine& Stored = FrontmatterLines.AddDefaulted_GetRef();
		Stored.Text = Line;

		int32 ColonIndex = INDEX_NONE;
		if (Line.IsEmpty() || FChar::IsWhitespace(Line[0]) || !Line.FindChar(TEXT(':'), ColonIndex))
		{
			continue;
		}

		const FString Key = Line.Left(ColonIndex).TrimStartAndEnd();
		const FString Value = Line.Mid(ColonIndex + 1).TrimStartAndEnd();
		if (Key.IsEmpty())
		{
			continue;
		}

		if (Key.Equals(TEXT("id"), ESearchCase::CaseSensitive))
		{
			Stored.Key = EFrontmatterKey::Id;
			Stored.ParsedValue = UnquoteScalar(Value);
			Id = Stored.ParsedValue;
			bHasExplicitId = !Id.IsEmpty();
		}
		else if (Key.Equals(TEXT("summary"), ESearchCase::CaseSensitive))
		{
			Stored.Key = EFrontmatterKey::Summary;
			Stored.ParsedValue = UnquoteScalar(Value);
			Summary = Stored.ParsedValue;
		}
		else if (Key.Equals(TEXT("tags"), ESearchCase::CaseSensitive))
		{
			Stored.Key = EFrontmatterKey::Tags;
			Stored.bTagsFromList = Value.IsEmpty();
			ParseTagList(Value, Tags);
			Stored.ParsedTags = Tags;
			bInTagsList = Stored.bTagsFromList;
		}
		else
		{
			ExtraFrontmatter.Add({ Key, UnquoteScalar(Value) });
		}
	}
}

void FMarkdownDocument::ParseBody(const TArray<FString>& Lines, int32 FirstLine, const FString& FilePath)
{
	using namespace Markdown::Private;

	int32 Ordinal = 0;

	for (int32 Index = FirstLine; Index < Lines.Num(); ++Index)
	{
		const FString& Line = Lines[Index];
		const FFence Fence = GetFence(Line);
		if (Fence.Length == 0)
		{
			BodyLines.Add(Line);
			continue;
		}

		const FString InfoString = GetFenceInfoString(Line);

		// A block ends at the next fence of at least the opening run's length; getting this wrong
		// swallows the rest of the file.
		int32 CloseIndex = INDEX_NONE;
		for (int32 Scan = Index + 1; Scan < Lines.Num(); ++Scan)
		{
			if (IsClosingFence(Lines[Scan], Fence))
			{
				CloseIndex = Scan;
				break;
			}
		}

		// An unterminated fence runs to the end of the file rather than failing the parse. It is remembered,
		// because a block appended after it would be swallowed by it on the next read.
		bEndsInOpenFence = CloseIndex == INDEX_NONE;
		const int32 LastLine = CloseIndex == INDEX_NONE ? Lines.Num() - 1 : CloseIndex;
		const int32 ContentEnd = CloseIndex == INDEX_NONE ? Lines.Num() - 1 : CloseIndex - 1;

		TStringBuilder<1024> ContentBuilder;
		for (int32 ContentLine = Index + 1; ContentLine <= ContentEnd; ++ContentLine)
		{
			ContentBuilder.Append(Lines[ContentLine]);
			ContentBuilder.AppendChar(TEXT('\n'));
		}
		const FString Content = ContentBuilder.ToString();

		// Only a backtick fence carries knowledge; a tilde fence is tracked so that an example inside it stays prose.
		bool bKeepAsProse = true;
		if (Fence.Marker == TEXT('`') && IsKnowledgeBlock(InfoString))
		{
			if (Markdown::IsJsonObject(Content))
			{
				FMarkdownBlock Block;
				Block.Json = Content.TrimStartAndEnd();
				ParseInfoAttributes(InfoString, Block);

				if (Block.Summary.IsEmpty())
				{
					UE_LOGF(LogKnowledgeBase, Warning,
						"Knowledge block in '%ls' has no summary attribute; using the file summary.", *FilePath);
					Block.Summary = Summary;
				}

				// Ids are settled after the loop: an explicit id must win over a generated one that happens
				// to slug to the same text, whichever comes first in the file.
				GeneratedIdOrdinals.Add(Block.Id.IsEmpty() ? Ordinal : INDEX_NONE);
				Blocks.Add(MoveTemp(Block));
				BlockLineIndices.Add(BodyLines.Num());
				bKeepAsProse = false;
				++Ordinal;
			}
			else
			{
				UE_LOGF(LogKnowledgeBase, Warning,
					"Malformed JSON in a knowledge block in '%ls'; degrading it to prose.", *FilePath);
			}
		}

		if (bKeepAsProse)
		{
			for (int32 Copy = Index; Copy <= LastLine; ++Copy)
			{
				BodyLines.Add(Lines[Copy]);
			}
		}

		Index = LastLine;
	}

	AssignBlockIds();
}

void FMarkdownDocument::SetId(const FString& InId)
{
	Id = InId;
	AssignBlockIds();
}

void FMarkdownDocument::AssignBlockIds()
{
	// Explicit ids first, in file order, so an author's id is never taken by a generated one earlier in the
	// file. The ordinal only breaks ties among generated ids, so reordering blocks does not rename them.
	// Every explicit id is known before any duplicate is suffixed, so a duplicate's "-N" never takes an id a
	// later block in the file really declares.
	TSet<FString, FLocKeySetFuncs> ExplicitIds;
	for (int32 BlockIndex = 0; BlockIndex < Blocks.Num(); ++BlockIndex)
	{
		if (GeneratedIdOrdinals[BlockIndex] == INDEX_NONE)
		{
			ExplicitIds.Add(Blocks[BlockIndex].Id);
		}
	}

	TSet<FString, FLocKeySetFuncs> UsedBlockIds;
	for (int32 BlockIndex = 0; BlockIndex < Blocks.Num(); ++BlockIndex)
	{
		if (GeneratedIdOrdinals[BlockIndex] != INDEX_NONE)
		{
			continue;
		}

		FString& BlockId = Blocks[BlockIndex].Id;
		if (UsedBlockIds.Contains(BlockId))
		{
			const FString BaseId = BlockId;
			int32 Suffix = 2;
			while (UsedBlockIds.Contains(BlockId) || ExplicitIds.Contains(BlockId))
			{
				BlockId = FString::Printf(TEXT("%s-%d"), *BaseId, Suffix++);
			}
		}
		UsedBlockIds.Add(BlockId);
	}
	for (int32 BlockIndex = 0; BlockIndex < Blocks.Num(); ++BlockIndex)
	{
		if (GeneratedIdOrdinals[BlockIndex] != INDEX_NONE)
		{
			FMarkdownBlock& Block = Blocks[BlockIndex];
			Block.Id = Markdown::MakeUniqueId(Markdown::MakeBlockId(Id, Block.Summary, GeneratedIdOrdinals[BlockIndex]), UsedBlockIds);
		}
	}
}

FString FMarkdownDocument::GetProse() const
{
	return FString::Join(BodyLines, TEXT("\n")).TrimStartAndEnd();
}

bool FMarkdownDocument::AddOrReplaceBlock(const FMarkdownBlock& Block)
{
	// A block with no id is a new block: it gets a generated id now, the way the parser would make one, and is
	// tracked as generated so a later SetId keeps it in step with the document id. Matching an empty id against
	// existing blocks would replace the wrong one.
	if (Block.Id.IsEmpty())
	{
		TSet<FString, FLocKeySetFuncs> UsedIds;
		for (const FMarkdownBlock& Existing : Blocks)
		{
			UsedIds.Add(Existing.Id);
		}

		FMarkdownBlock Generated = Block;
		const int32 Ordinal = Blocks.Num();
		Generated.Id = Markdown::MakeUniqueId(Markdown::MakeBlockId(Id, Generated.Summary, Ordinal), UsedIds);
		AddOrReplaceBlock(Generated);
		GeneratedIdOrdinals.Last() = Ordinal;
		return false;
	}

	FMarkdownBlock* Existing = Blocks.FindByPredicate([&Block](const FMarkdownBlock& Candidate)
	{
		return Candidate.Id.Equals(Block.Id, ESearchCase::CaseSensitive);
	});

	if (Existing != nullptr)
	{
		// The replacement carries the id explicitly now, whatever the original had; and an author's language
		// token and annotations stay unless the replacement brings its own.
		const int32 Index = static_cast<int32>(Existing - Blocks.GetData());
		FMarkdownBlock Replacement = Block;
		if (Replacement.Language.IsEmpty())
		{
			Replacement.Language = Existing->Language;
		}
		if (Replacement.ExtraAttributes.IsEmpty())
		{
			Replacement.ExtraAttributes = Existing->ExtraAttributes;
		}
		*Existing = MoveTemp(Replacement);
		GeneratedIdOrdinals[Index] = INDEX_NONE;
		return true;
	}

	// After the last line, but ahead of a final empty line so the file keeps ending in a newline. A block
	// already sitting there means the file ends in that block, and the empty line is its separator, not the end.
	int32 InsertAt = BodyLines.Num();
	if (!BlockLineIndices.Contains(InsertAt) && InsertAt > 0 && BodyLines.Last().IsEmpty())
	{
		--InsertAt;
	}

	const bool bNeedsBlankLine = InsertAt == 0 || !BodyLines[InsertAt - 1].IsEmpty() || BlockLineIndices.Contains(InsertAt);
	if (bNeedsBlankLine)
	{
		BodyLines.Insert(FString(), InsertAt);
		for (int32& LineIndex : BlockLineIndices)
		{
			if (LineIndex > InsertAt)
			{
				++LineIndex;
			}
		}
		++InsertAt;
	}

	Blocks.Add(Block);
	BlockLineIndices.Add(InsertAt);
	GeneratedIdOrdinals.Add(INDEX_NONE);
	return false;
}

FString FMarkdownDocument::ToText() const
{
	using namespace Markdown::Private;

	TArray<FString> Lines;
	Lines.Reserve(FrontmatterLines.Num() + BodyLines.Num() + Blocks.Num() * 3 + 5);

	bool bHasId = false;
	bool bHasSummary = false;
	bool bHasTags = false;
	for (const FFrontmatterLine& Line : FrontmatterLines)
	{
		bHasId |= Line.Key == EFrontmatterKey::Id;
		bHasSummary |= Line.Key == EFrontmatterKey::Summary;
		bHasTags |= Line.Key == EFrontmatterKey::Tags;
	}

	Lines.Add(FrontmatterFence);
	if (!bHasId)
	{
		Lines.Add(FString::Printf(TEXT("id: %s"), *RenderScalar(Id)));
	}
	if (!bHasSummary)
	{
		Lines.Add(FString::Printf(TEXT("summary: %s"), *RenderScalar(Summary)));
	}
	if (!bHasTags && Tags.Num() > 0)
	{
		AppendTagsLines(Tags, Lines);
	}

	// A modelled line is kept as the author spelled it unless its value changed; a re-rendered scalar loses
	// its original quoting, so this is what keeps a write from touching lines it had no reason to.
	for (const FFrontmatterLine& Line : FrontmatterLines)
	{
		switch (Line.Key)
		{
		case EFrontmatterKey::Id:
			Lines.Add(Id.Equals(Line.ParsedValue, ESearchCase::CaseSensitive) ? Line.Text : FString::Printf(TEXT("id: %s"), *RenderScalar(Id)));
			break;
		case EFrontmatterKey::Summary:
			Lines.Add(Summary.Equals(Line.ParsedValue, ESearchCase::CaseSensitive) ? Line.Text : FString::Printf(TEXT("summary: %s"), *RenderScalar(Summary)));
			break;
		case EFrontmatterKey::Tags:
			if (Tags == Line.ParsedTags)
			{
				Lines.Add(Line.Text);
				Lines.Append(Line.ListItemLines);
			}
			else if (Tags.Num() > 0)
			{
				AppendTagsLines(Tags, Lines);
			}
			break;
		default:
			Lines.Add(Line.Text);
			break;
		}
	}
	Lines.Add(FrontmatterFence);

	for (int32 LineIndex = 0; LineIndex <= BodyLines.Num(); ++LineIndex)
	{
		for (int32 BlockIndex = 0; BlockIndex < Blocks.Num(); ++BlockIndex)
		{
			if (BlockLineIndices[BlockIndex] != LineIndex)
			{
				continue;
			}

			const FMarkdownBlock& Block = Blocks[BlockIndex];

			// Content carrying its own fence needs a longer one around it, per CommonMark.
			const FString Fence = MakeEnclosingFence(Block.Json);

			// An unescaped quote in a value would end the attribute early and swallow the rest of the info string.
			// The author's language token and annotations go back where they were; a backtick in either would
			// unmake the fence, so it is dropped as a quote would be.
			const FString Language = Block.Language.IsEmpty() ? FString(TEXT("json")) : Block.Language.Replace(TEXT("`"), TEXT("'"));
			FString Opening = FString::Printf(TEXT("%s%s %s"), *Fence, *Language, BlockMarker);
			Opening += RenderAttribute(TEXT("id"), Block.Id) + RenderAttribute(TEXT("summary"), Block.Summary);
			if (Block.Tags.Num() > 0)
			{
				Opening += RenderAttribute(TEXT("tags"), FString::Join(Block.Tags, TEXT(",")));
			}

			// Author annotations last, so nothing malformed in them can reach the modelled attributes on the next read.
			if (!Block.ExtraAttributes.IsEmpty())
			{
				Opening += TEXT(" ") + Block.ExtraAttributes.Replace(TEXT("`"), TEXT("'")).Replace(TEXT("\n"), TEXT(" "));
			}

			Lines.Add(MoveTemp(Opening));
			Lines.Add(Block.Json);
			Lines.Add(Fence);
		}

		if (LineIndex < BodyLines.Num())
		{
			Lines.Add(BodyLines[LineIndex]);
		}
	}

	FString Text = FString::Join(Lines, TEXT("\n"));
	if (!Text.EndsWith(TEXT("\n")))
	{
		Text.AppendChar(TEXT('\n'));
	}
	return Text;
}

}

namespace UE::KnowledgeBase::Markdown
{

void DocumentToEntries(const FMarkdownDocument& Document, const FString& Source, TArray<FKnowledgeBaseEntry>& OutEntries)
{
	using namespace Private;

	// Extra keys nest under their own member: a frontmatter key named "text" or "blocks" would otherwise
	// duplicate a fixed key, and a reader keeping the last one would lose the prose.
	TStringBuilder<4096> BodyBuilder;
	BodyBuilder.Appendf(TEXT("{\"text\":%s,\"frontmatter\":{"), *::EscapeJsonString(Document.GetProse()));

	const TArray<FMarkdownFrontmatterPair>& Extra = Document.GetExtraFrontmatter();
	for (int32 Index = 0; Index < Extra.Num(); ++Index)
	{
		if (Index > 0)
		{
			BodyBuilder.Append(TEXT(","));
		}
		BodyBuilder.Appendf(TEXT("%s:%s"), *::EscapeJsonString(Extra[Index].Key), *::EscapeJsonString(Extra[Index].Value));
	}

	BodyBuilder.Append(TEXT("},\"blocks\":["));
	const TArray<FMarkdownBlock>& Blocks = Document.GetBlocks();
	for (int32 Index = 0; Index < Blocks.Num(); ++Index)
	{
		if (Index > 0)
		{
			BodyBuilder.Append(TEXT(","));
		}
		BodyBuilder.Append(::EscapeJsonString(Blocks[Index].Id));
	}
	BodyBuilder.Append(TEXT("]}"));

	FKnowledgeBaseEntry& ProseEntry = OutEntries.AddDefaulted_GetRef();
	ProseEntry.Id = Document.GetId();
	ProseEntry.Summary = Document.GetSummary();
	ProseEntry.Body = BodyBuilder.ToString();
	ProseEntry.Source = Source;
	ProseEntry.Tags = Document.GetTags();

	for (const FMarkdownBlock& Block : Blocks)
	{
		FKnowledgeBaseEntry& BlockEntry = OutEntries.AddDefaulted_GetRef();
		BlockEntry.Id = Block.Id;
		BlockEntry.Summary = Block.Summary;
		BlockEntry.Body = AddParentToJson(Block.Json, Document.GetId());
		BlockEntry.Source = Source;
		BlockEntry.Parent = Document.GetId();
		BlockEntry.Tags = Document.GetTags();
		for (const FString& Tag : Block.Tags)
		{
			AddTagUnique(BlockEntry.Tags, Tag);
		}
	}
}

FString MakeBlockId(const FString& DocumentId, const FString& Summary, int32 Ordinal)
{
	const FString Slug = Private::SlugifySummary(Summary);
	return Slug.IsEmpty()
		? FString::Printf(TEXT("%s#%d"), *DocumentId, Ordinal)
		: FString::Printf(TEXT("%s#%s"), *DocumentId, *Slug);
}

FString NormalizeAttributeValue(const FString& Value)
{
	// Backticks too: the attribute sits on the fence's opening line, and a backtick there stops the line
	// being a fence at all on the next read.
	return Value.Replace(TEXT("\""), TEXT("'")).Replace(TEXT("`"), TEXT("'")).Replace(TEXT("\r\n"), TEXT(" ")).Replace(TEXT("\n"), TEXT(" "));
}

FString StripParentFromJson(const FString& Json)
{
	using namespace Private;

	const FString Trimmed = Json.TrimStartAndEnd();
	if (!Trimmed.StartsWith(TEXT("{")) || !Trimmed.EndsWith(TEXT("}")))
	{
		return Json;
	}

	int32 Cursor = 1;
	while (true)
	{
		SkipJsonWhitespace(Trimmed, Cursor);
		if (Cursor >= Trimmed.Len() || Trimmed[Cursor] != TEXT('"'))
		{
			return Json;
		}

		const int32 KeyStart = Cursor;
		if (!SkipJsonString(Trimmed, Cursor))
		{
			return Json;
		}
		const bool bIsParent = Trimmed.Mid(KeyStart, Cursor - KeyStart).Equals(TEXT("\"_parent\""), ESearchCase::CaseSensitive);

		SkipJsonWhitespace(Trimmed, Cursor);
		if (Cursor >= Trimmed.Len() || Trimmed[Cursor] != TEXT(':'))
		{
			return Json;
		}
		++Cursor;
		if (!SkipJsonValue(Trimmed, Cursor))
		{
			return Json;
		}
		const int32 ValueEnd = Cursor;

		SkipJsonWhitespace(Trimmed, Cursor);
		const bool bLast = Cursor < Trimmed.Len() && Trimmed[Cursor] == TEXT('}');
		if (!bLast && (Cursor >= Trimmed.Len() || Trimmed[Cursor] != TEXT(',')))
		{
			return Json;
		}

		if (bIsParent)
		{
			// One separating comma goes with the member, and the padding up to the next key: the following one when
			// a member follows, else the preceding one.
			int32 CutStart = KeyStart;
			int32 CutEnd = bLast ? ValueEnd : Cursor + 1;
			if (!bLast)
			{
				SkipJsonWhitespace(Trimmed, CutEnd);
			}
			else
			{
				while (CutStart > 1 && FChar::IsWhitespace(Trimmed[CutStart - 1]))
				{
					--CutStart;
				}
				if (CutStart > 1 && Trimmed[CutStart - 1] == TEXT(','))
				{
					--CutStart;
				}
			}
			return Trimmed.Left(CutStart) + Trimmed.Mid(CutEnd);
		}

		if (bLast)
		{
			return Json;
		}
		++Cursor;
	}
}

bool IsJsonObject(const FString& Json)
{
	TSharedPtr<FJsonObject> Object;
	TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(Json);
	return FJsonSerializer::Deserialize(Reader, Object) && Object.IsValid();
}

void AddTagUnique(TArray<FString>& InOutTags, const FString& Tag)
{
	const bool bPresent = InOutTags.ContainsByPredicate([&Tag](const FString& Existing)
	{
		return Existing.Equals(Tag, ESearchCase::CaseSensitive);
	});
	if (!bPresent)
	{
		InOutTags.Add(Tag);
	}
}

FString MakeUniqueId(const FString& DesiredId, TSet<FString, FLocKeySetFuncs>& InOutUsedIds)
{
	FString Unique = DesiredId;
	int32 Suffix = 2;
	while (InOutUsedIds.Contains(Unique))
	{
		Unique = FString::Printf(TEXT("%s-%d"), *DesiredId, Suffix++);
	}

	InOutUsedIds.Add(Unique);
	return Unique;
}

}
