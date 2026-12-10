// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Containers/StringView.h"

namespace UE::GraphDsl
{
	// Stored form type.
	enum class EDslFormKind : uint8
	{
		Symbol,
		String,
		Int,
		Float,
		Bool,
		List,
		Array,
	};

	// Parsed DSL value with attached comments and an optional non-textual graph object ID.
	struct FDslForm
	{
		EDslFormKind Kind = EDslFormKind::Symbol;

		// Decoded symbol name or unescaped string contents. Encoding belongs to parser/formatter.
		FString StringValue;
		int64 IntValue = 0;
		double FloatValue = 0.0;
		bool bBoolValue = false;

		/** True for graph-owned names such as node types, pin labels, events, and parameters.
		 * The formatter encloses these symbols in backticks; grammar words and local bind names remain bare. */
		bool bExternalName = false;

		// Child forms for lists and arrays; empty for atoms.
		TArray<FDslForm> Items;

		// 1-based source position; zero when unknown.
		int32 Line = 0;
		int32 Column = 0;

		// Own-line comments preceding this form, including any raw color tag.
		TArray<FString> LeadingCommentLines;

		// Comment text attached to the end of this form's line.
		FString TrailingComment;

		// Domain-stamped graph object identity. Never emitted as text.
		FString InternalNodeId;

		// Returns the first symbol in a non-empty list, or an empty string.
		GRAPHDSL_API FString Head() const;

		// True for symbols beginning with ':'.
		GRAPHDSL_API bool IsKeyword() const;

		// True for a ':!' metadata symbol.
		GRAPHDSL_API bool IsMetaKeyword() const;

		// Keyword payload after ':', retaining the '!' for metadata.
		GRAPHDSL_API FString KeywordBody() const;

		// Metadata name after ':!', or empty for other forms.
		GRAPHDSL_API FString MetaName() const;

		/** Returns the value after the first matching keyword. Matching is case-insensitive; callers
		 * must compare case-sensitive grammar words separately. */
		GRAPHDSL_API const FDslForm* FindKeywordValue(FStringView Key) const;

		/** Deep content equality excluding comments, source positions, and InternalNodeId.
		 * bIgnoreMetaKeywords skips ':!key value' pairs in lists. */
		GRAPHDSL_API bool Equals(const FDslForm& Other, bool bIgnoreMetaKeywords = false) const;

		// Form constructors. MakeExternalName builds a symbol with bExternalName set.
		GRAPHDSL_API static FDslForm MakeSymbol(const FString& Name);
		GRAPHDSL_API static FDslForm MakeExternalName(const FString& Name);
		GRAPHDSL_API static FDslForm MakeString(const FString& Value);
		GRAPHDSL_API static FDslForm MakeInt(int64 Value);
		GRAPHDSL_API static FDslForm MakeFloat(double Value);
		GRAPHDSL_API static FDslForm MakeBool(bool bValue);
		GRAPHDSL_API static FDslForm MakeList(TArray<FDslForm> InItems = {});
		GRAPHDSL_API static FDslForm MakeArray(TArray<FDslForm> InItems = {});
	};

	// Recursively removes metadata pairs from lists. Arrays are traversed but never altered.
	GRAPHDSL_API void RemoveMetaKeywordPairs(TArray<FDslForm>& Forms, FStringView MetaKey);

	// Form-kind helpers.
	inline bool IsListForm(const FDslForm& Form) { return Form.Kind == EDslFormKind::List; }
	inline bool IsArrayForm(const FDslForm& Form) { return Form.Kind == EDslFormKind::Array; }
	inline bool IsListLike(const FDslForm& Form) { return IsListForm(Form) || IsArrayForm(Form); }
	inline bool IsSymbolForm(const FDslForm& Form) { return Form.Kind == EDslFormKind::Symbol; }
	inline bool IsSymbolNamed(const FDslForm& Form, const TCHAR* Name)
	{
		return IsSymbolForm(Form) && Form.StringValue.Equals(Name, ESearchCase::CaseSensitive);
	}
	inline bool IsNumberForm(const FDslForm& Form)
	{
		return Form.Kind == EDslFormKind::Int || Form.Kind == EDslFormKind::Float;
	}
	// Returns the numeric value of an Int or Float form.
	inline double NumberValue(const FDslForm& Form)
	{
		return Form.Kind == EDslFormKind::Int ? static_cast<double>(Form.IntValue) : Form.FloatValue;
	}

	// Human-readable diagnostic rendering truncated to 80 characters. It need not be parseable.
	GRAPHDSL_API FString DescribeForm(const FDslForm& Form);
}
