// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "GraphDsl/DslFormatter.h"

#include "GraphDsl/DslNumberText.h"
#include "GraphDsl/DslReservedHeads.h"

namespace UE::GraphDsl
{
	namespace
	{
		const TCHAR* const IndentUnit = TEXT("  ");

		FString MakeIndent(int32 Depth)
		{
			FString Result;
			for (int32 Index = 0; Index < Depth; ++Index)
			{
				Result += IndentUnit;
			}
			return Result;
		}

		FString EscapeString(const FString& Value)
		{
			return Value.Replace(TEXT("\\"), TEXT("\\\\")).Replace(TEXT("\""), TEXT("\\\""));
		}

		// Inside backticks, a backtick is written '\`' and a backslash '\\'.
		FString EscapeQuotedName(const FString& Name)
		{
			return Name.Replace(TEXT("\\"), TEXT("\\\\")).Replace(TEXT("`"), TEXT("\\`"));
		}

		/** External names always use backticks so they remain distinct from local references and
		 * literals. Grammar words and local names remain bare; keyword prefixes stay outside. */
		FString FormatSymbol(const FDslForm& Form)
		{
			if (!Form.bExternalName)
			{
				return Form.StringValue;
			}
			// A ':' (keyword) or ':!' (meta keyword) prefix stays outside the delimiters.
			FString Prefix;
			FString Body = Form.StringValue;
			if (Body.StartsWith(TEXT(":!"), ESearchCase::CaseSensitive))
			{
				Prefix = TEXT(":!");
				Body = Body.RightChop(2);
			}
			else if (Body.StartsWith(TEXT(":"), ESearchCase::CaseSensitive))
			{
				Prefix = TEXT(":");
				Body = Body.RightChop(1);
			}
			return FString::Printf(TEXT("%s`%s`"), *Prefix, *EscapeQuotedName(Body));
		}

		bool HasComments(const FDslForm& Form)
		{
			return Form.LeadingCommentLines.Num() > 0 || !Form.TrailingComment.IsEmpty();
		}

		// Control-flow and execution-continuation bodies render one statement per line.
		bool IsStatementHead(const FDslForm& Head)
		{
			if (Head.Kind != EDslFormKind::Symbol)
			{
				return false;
			}
			if (Head.IsKeyword())
			{
				return true;
			}
			const FDslReservedHead* Reserved = FindReservedHead(Head.StringValue);
			return Reserved != nullptr && Reserved->BlockSignatureSlots > 0;
		}

		bool HasListItem(const FDslForm& Parent)
		{
			for (const FDslForm& Item : Parent.Items)
			{
				if (Item.Kind == EDslFormKind::List)
				{
					return true;
				}
			}
			return false;
		}

		/** A dialect statement form blocks only when it carries a list item; flat forms like
		 *  (stage ParticleUpdate) or PCG's (output A b) keep their inline rendering. */
		bool IsDialectBlockForm(const FDslForm& Form, const TSet<FDslName>* BlockHeads)
		{
			return BlockHeads != nullptr
				&& Form.Kind == EDslFormKind::List
				&& !Form.Items.IsEmpty()
				&& Form.Items[0].Kind == EDslFormKind::Symbol
				&& !Form.Items[0].IsKeyword()
				&& BlockHeads->Contains(FDslName(Form.Items[0].StringValue))
				&& HasListItem(Form);
		}

		// Only structural blocks and comments create line breaks.
		bool IsBlockList(const FDslForm& Form, const TSet<FDslName>* BlockHeads)
		{
			if (Form.Kind != EDslFormKind::List)
			{
				return false;
			}
			if (!Form.Items.IsEmpty() && IsStatementHead(Form.Items[0]))
			{
				return true;
			}
			if (IsDialectBlockForm(Form, BlockHeads))
			{
				return true;
			}
			for (const FDslForm& Item : Form.Items)
			{
				if (HasComments(Item) || IsBlockList(Item, BlockHeads))
				{
					return true;
				}
			}
			return false;
		}

		FString FormatInlineImpl(const FDslForm& Form)
		{
			switch (Form.Kind)
			{
			case EDslFormKind::Symbol:
				return FormatSymbol(Form);
			case EDslFormKind::String:
				return FString::Printf(TEXT("\"%s\""), *EscapeString(Form.StringValue));
			case EDslFormKind::Int:
				return FString::Printf(TEXT("%lld"), Form.IntValue);
			case EDslFormKind::Float:
				return CanonicalDoubleText(Form.FloatValue);
			case EDslFormKind::Bool:
				return Form.bBoolValue ? TEXT("true") : TEXT("false");
			case EDslFormKind::Array:
			{
				TArray<FString> Parts;
				Parts.Reserve(Form.Items.Num());
				for (const FDslForm& Item : Form.Items)
				{
					Parts.Add(FormatInlineImpl(Item));
				}
				return FString::Printf(TEXT("[%s]"), *FString::Join(Parts, TEXT(" ")));
			}
			case EDslFormKind::List:
			{
				TArray<FString> Parts;
				Parts.Reserve(Form.Items.Num());
				for (const FDslForm& Item : Form.Items)
				{
					Parts.Add(FormatInlineImpl(Item));
				}
				return FString::Printf(TEXT("(%s)"), *FString::Join(Parts, TEXT(" ")));
			}
			}
			return FString();
		}

		// Statement containers keep only their fixed signature on the head line.
		int32 HeadRunLimit(const FDslForm& Form)
		{
			if (Form.Items.IsEmpty() || !IsStatementHead(Form.Items[0]))
			{
				return MAX_int32;
			}
			const FDslForm& Head = Form.Items[0];
			if (Head.IsKeyword())
			{
				return 1;
			}
			return FindReservedHead(Head.StringValue)->BlockSignatureSlots;
		}

		void AppendComments(FString& Out, const TArray<FString>& Lines, int32 Depth)
		{
			const FString Indent = MakeIndent(Depth);
			for (const FString& Line : Lines)
			{
				Out += Indent;
				Out += TEXT(";");
				if (!Line.IsEmpty())
				{
					// Tags stay flush, and a ';'-prefixed payload encodes deeper nesting.
					if (Line[0] != TEXT('[') && Line[0] != TEXT(';'))
					{
						Out += TEXT(" ");
					}
					Out += Line;
				}
				Out += TEXT("\n");
			}
		}

		// The core cannot classify dialect-specific top-level signature lists.
		void FormatBlock(
			FString& Out, const FDslForm& Form, int32 Depth, const TSet<FDslName>* BlockHeads,
			bool bTopLevel = false)
		{
			AppendComments(Out, Form.LeadingCommentLines, Depth);
			const FString Indent = MakeIndent(Depth);
			Out += Indent;

			const bool bDialectBlock = IsDialectBlockForm(Form, BlockHeads);
			const bool bForceBlock = bDialectBlock
				|| (bTopLevel && Form.Kind == EDslFormKind::List && HasListItem(Form));

			if (!bForceBlock && !IsBlockList(Form, BlockHeads))
			{
				Out += FormatInlineImpl(Form);
			}
			else
			{
				// Inline the signature through HeadRunLimit, then place each body item on its own line.
				Out += TEXT("(");
				int32 Index = 0;
				const int32 Limit = bForceBlock ? MAX_int32 : HeadRunLimit(Form);
				TArray<FString> HeadParts;
				while (Index < Form.Items.Num()
					&& !IsBlockList(Form.Items[Index], BlockHeads)
					&& !HasComments(Form.Items[Index]))
				{
					if (Form.Items[Index].Kind == EDslFormKind::List && bForceBlock)
					{
						/** The head line holds the form's keyword pairs, list-valued or not.
						 *  The first list item that is not a keyword's value starts the body. */
						const bool bKeywordValue = HeadParts.Num() > 0
							&& Index > 0
							&& Form.Items[Index - 1].Kind == EDslFormKind::Symbol
							&& Form.Items[Index - 1].IsKeyword();
						if (!bKeywordValue)
						{
							break;
						}
					}
					if (Index >= Limit && !bForceBlock)
					{
						/** Metadata pairs directly after a statement signature stay on its line
						 *  (":!label x" on an (if ...)); anything else starts the body items. */
						const bool bMetaPair = Form.Items[Index].IsMetaKeyword()
							&& Index + 1 < Form.Items.Num()
							&& !IsBlockList(Form.Items[Index + 1], BlockHeads)
							&& !HasComments(Form.Items[Index + 1]);
						if (!bMetaPair)
						{
							break;
						}
						HeadParts.Add(FormatInlineImpl(Form.Items[Index]));
						HeadParts.Add(FormatInlineImpl(Form.Items[Index + 1]));
						Index += 2;
						continue;
					}
					HeadParts.Add(FormatInlineImpl(Form.Items[Index]));
					++Index;
				}
				Out += FString::Join(HeadParts, TEXT(" "));

				for (; Index < Form.Items.Num(); ++Index)
				{
					Out += TEXT("\n");
					FormatBlock(Out, Form.Items[Index], Depth + 1, BlockHeads);
				}
				// Keep ')' off a trailing-comment line or it becomes comment text on reparse.
				if (Form.Items.Num() > 0 && !Form.Items.Last().TrailingComment.IsEmpty())
				{
					Out += TEXT("\n");
					Out += Indent;
				}
				Out += TEXT(")");
			}

			if (!Form.TrailingComment.IsEmpty())
			{
				Out += TEXT(" ;");
				if (!Form.TrailingComment.IsEmpty())
				{
					Out += TEXT(" ");
					Out += Form.TrailingComment;
				}
			}
		}
	}

	FString FDslFormatter::FormatInline(const FDslForm& Form)
	{
		return FormatInlineImpl(Form);
	}

	FString FDslFormatter::FormatForm(const FDslForm& Form, const TSet<FDslName>* DisplayBlockHeads)
	{
		FString Out;
		FormatBlock(Out, Form, 0, DisplayBlockHeads, /*bTopLevel*/ true);
		return Out;
	}

	FString FDslFormatter::Format(const TArray<FDslForm>& Forms, const TSet<FDslName>* DisplayBlockHeads)
	{
		FString Out;
		for (int32 Index = 0; Index < Forms.Num(); ++Index)
		{
			if (Index > 0)
			{
				Out += TEXT("\n");
			}
			FormatBlock(Out, Forms[Index], 0, DisplayBlockHeads, /*bTopLevel*/ true);
			Out += TEXT("\n");
		}
		return Out;
	}
}
