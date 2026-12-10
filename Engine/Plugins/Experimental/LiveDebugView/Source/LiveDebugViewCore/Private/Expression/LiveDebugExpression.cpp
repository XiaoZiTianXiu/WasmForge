// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "LiveDebugExpression.h"

#include "LiveDebugExpressionLexer.h"
#include "LiveDebugExpressionNodes.h"
#include "LiveDebugExpressionParser.h"

namespace UE::LiveDebugView
{

class FExpressionAccess
{
public:
	static TSharedPtr<const FExpressionNode> GetRoot(const FExpression& Expression)
	{
		return Expression.Root;
	}

	static void SetRoot(FExpression& Expression, TSharedPtr<const FExpressionNode> Root, const FString& Source)
	{
		Expression.Root = MoveTemp(Root);
		Expression.Source = Source;
	}
};

namespace Private
{

TSharedPtr<const FExpressionNode> GetExpressionRoot(const FExpression& Expression)
{
	return FExpressionAccess::GetRoot(Expression);
}

void SetExpressionRoot(FExpression& Expression, TSharedPtr<const FExpressionNode> Root, const FString& Source)
{
	FExpressionAccess::SetRoot(Expression, MoveTemp(Root), Source);
}

/** Longest text a template evaluates to; longer results are cut and end in "...". */
constexpr int32 MaxTemplateLength = 4096;

/** Placeholders a template may hold; each is evaluated per row, and ones that yield empty text never reach the length cap. */
constexpr int32 MaxTemplatePlaceholders = 64;

/** Index of the first Target at or after Start that isn't inside a quoted string, or INDEX_NONE. Mirrors the lexer's quoting. */
int32 FindUnquotedChar(const FString& Text, TCHAR Target, int32 Start)
{
	TCHAR Quote = TEXT('\0');
	for (int32 Index = Start; Index < Text.Len(); ++Index)
	{
		const TCHAR Char = Text[Index];
		if (Quote != TEXT('\0'))
		{
			if (Char == TEXT('\\'))
			{
				++Index;
			}
			else if (Char == Quote)
			{
				Quote = TEXT('\0');
			}
		}
		else if (Char == TEXT('"') || Char == TEXT('\''))
		{
			Quote = Char;
		}
		else if (Char == Target)
		{
			return Index;
		}
	}
	return INDEX_NONE;
}

int32 FindLastUnquotedChar(const FString& Text, TCHAR Target)
{
	int32 Last = INDEX_NONE;
	for (int32 Found = FindUnquotedChar(Text, Target, 0); Found != INDEX_NONE; Found = FindUnquotedChar(Text, Target, Found + 1))
	{
		Last = Found;
	}
	return Last;
}

bool IsNameInScope(const FString& Name, const FCompileScope& Scope)
{
	const FExpression* Named = Scope.Lets != nullptr ? Scope.Lets->Find(Name) : nullptr;
	return (Named != nullptr && Named->IsValid()) || Scope.Columns.Contains(Name);
}

/**
 * Text as a column or let name, optionally followed by "|%format". Matched literally, since names may contain quotes
 * or "|%" that the expression scan would read as syntax.
 */
bool TrySplitNamePlaceholder(const FString& Text, const FCompileScope& Scope, FString& OutName, FString& OutFormat)
{
	OutName = Text.TrimStartAndEnd();
	OutFormat.Reset();
	if (IsNameInScope(OutName, Scope))
	{
		return true;
	}
	int32 PipeIndex = INDEX_NONE;
	if (OutName.FindLastChar(TEXT('|'), PipeIndex) && OutName.Mid(PipeIndex + 1).TrimStart().StartsWith(TEXT("%")))
	{
		FString Name = OutName.Left(PipeIndex).TrimEnd();
		if (IsNameInScope(Name, Scope))
		{
			OutFormat = OutName.Mid(PipeIndex + 1).TrimStartAndEnd();
			OutName = MoveTemp(Name);
			return true;
		}
	}
	return false;
}

} // namespace Private

bool FExpression::Compile(const FString& InSource, const FCompileScope& Scope, FString& OutError)
{
	Source = InSource;
	Root.Reset();

	TArray<Private::FToken> Tokens;
	if (!Private::Tokenize(InSource, Tokens, OutError))
	{
		return false;
	}

	const TUniquePtr<Private::FSyntaxNode> Syntax = Private::ParseTokens(Tokens, OutError);
	if (!Syntax.IsValid())
	{
		return false;
	}

	Root = Private::BindSyntax(*Syntax, Scope, OutError);
	return Root.IsValid();
}

FValue FExpression::Evaluate(const FEvalContext& Context, FString& OutError) const
{
	if (!Root.IsValid())
	{
		return FValue::MakeNull();
	}
	if (Context.NamedValues != nullptr)
	{
		return Private::EvaluateNode(*Root, Context, OutError);
	}

	FNamedValueCache NamedValues;
	FEvalContext CachingContext = Context;
	CachingContext.NamedValues = &NamedValues;
	return Private::EvaluateNode(*Root, CachingContext, OutError);
}

bool FExpression::UsesViewer() const
{
	return Root.IsValid() && Root->bUsesViewer;
}

bool FTextTemplate::Compile(const FString& InSource, const FCompileScope& Scope, FString& OutError)
{
	Parts.Reset();

	FString Literal;
	int32 Index = 0;
	while (Index < InSource.Len())
	{
		const TCHAR Char = InSource[Index];
		const bool bDoubled = Index + 1 < InSource.Len() && InSource[Index + 1] == Char;
		if ((Char == TEXT('{') || Char == TEXT('}')) && bDoubled)
		{
			Literal.AppendChar(Char);
			Index += 2;
			continue;
		}
		if (Char != TEXT('{'))
		{
			Literal.AppendChar(Char);
			++Index;
			continue;
		}

		if (Parts.Num() >= Private::MaxTemplatePlaceholders)
		{
			OutError = FString::Printf(TEXT("More than %d placeholders"), Private::MaxTemplatePlaceholders);
			return false;
		}

		FString Placeholder;
		FString Format;
		int32 Close = InSource.Find(TEXT("}"), ESearchCase::CaseSensitive, ESearchDir::FromStart, Index + 1);
		if (Close == INDEX_NONE || !Private::TrySplitNamePlaceholder(InSource.Mid(Index + 1, Close - Index - 1), Scope, Placeholder, Format))
		{
			Close = Private::FindUnquotedChar(InSource, TEXT('}'), Index + 1);
			if (Close == INDEX_NONE)
			{
				OutError = FString::Printf(TEXT("Unclosed '{' at position %d"), Index);
				return false;
			}

			Placeholder = InSource.Mid(Index + 1, Close - Index - 1).TrimStartAndEnd();
			const int32 PipeIndex = Private::FindLastUnquotedChar(Placeholder, TEXT('|'));
			if (PipeIndex != INDEX_NONE && Placeholder.Mid(PipeIndex + 1).TrimStart().StartsWith(TEXT("%")))
			{
				Format = Placeholder.Mid(PipeIndex + 1).TrimStartAndEnd();
				Placeholder = Placeholder.Left(PipeIndex).TrimEnd();
			}
		}

		FPart& Part = Parts.AddDefaulted_GetRef();
		Part.Literal = MoveTemp(Literal);
		Part.Format = MoveTemp(Format);
		Literal.Reset();

		const FExpression* Named = Scope.Lets != nullptr ? Scope.Lets->Find(Placeholder) : nullptr;
		const int32 ColumnIndex = Scope.Columns.IndexOfByKey(Placeholder);
		if (Named != nullptr && Named->IsValid())
		{
			Private::SetExpressionRoot(Part.Expression, Private::MakeNamedRef(*Named, Placeholder), Placeholder);
		}
		else if (ColumnIndex != INDEX_NONE)
		{
			Private::SetExpressionRoot(Part.Expression, Private::MakeColumnRef(ColumnIndex, Placeholder), Placeholder);
		}
		else
		{
			FString ExpressionError;
			if (!Part.Expression.Compile(Placeholder, Scope, ExpressionError))
			{
				OutError = FString::Printf(TEXT("In {%s}: %s"), *Placeholder, *ExpressionError);
				return false;
			}
		}

		Index = Close + 1;
	}

	if (!Literal.IsEmpty())
	{
		Parts.AddDefaulted_GetRef().Literal = MoveTemp(Literal);
	}
	return true;
}

FString FTextTemplate::Evaluate(const FEvalContext& Context, FString& OutError) const
{
	FString Result;
	for (const FPart& Part : Parts)
	{
		Result += Part.Literal;
		if (Part.Expression.IsValid())
		{
			Result += Part.Expression.Evaluate(Context, OutError).ToDisplayString(Part.Format);
		}
		// Labels are stored per row, so a placeholder repeated many times must not build megabytes of text.
		if (Result.Len() > Private::MaxTemplateLength)
		{
			Result.LeftInline(Private::MaxTemplateLength);
			Result += TEXT("...");
			break;
		}
	}
	return Result;
}

bool FTextTemplate::UsesViewer() const
{
	return Parts.ContainsByPredicate([](const FPart& Part) { return Part.Expression.UsesViewer(); });
}

} // namespace UE::LiveDebugView
