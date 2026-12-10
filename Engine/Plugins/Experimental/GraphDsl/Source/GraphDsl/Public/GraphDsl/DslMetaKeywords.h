// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "GraphDsl/DslForm.h"
#include "Math/IntPoint.h"

/**
 * Shared ':!' metadata lookup and value coercion. A lookup sees the core table and the calling
 * domain's own table, so domains cannot affect each other and two domains may own the same name.
 * Invalid advisory values and unsupported keywords produce warnings and are ignored; invalid
 * semantic values fail. The service consumes :!id and :!delete before Lower. Only :!pos can be
 * applied as an isolated metadata edit.
 */
namespace UE::GraphDsl::Meta
{
	inline constexpr const TCHAR* PosToken = TEXT(":!pos");
	inline constexpr const TCHAR* PinnedToken = TEXT(":!pinned");
	inline constexpr const TCHAR* IdToken = TEXT(":!id");
	inline constexpr const TCHAR* DeleteToken = TEXT(":!delete");

	// What a keyword's value must be; ExtractPair coerces by shape.
	enum class EDslMetaValueShape : uint8
	{
		// [x y] with two numbers.
		Pos,
		Bool,
		// A symbol, string, or backticked reference.
		Name,
	};

	struct FDslMetaKeywordDesc
	{
		const TCHAR* Name;
		const TCHAR* Token;
		EDslMetaValueShape Shape;
		// Advisory keywords warn and drop on malformed values; semantic keywords fail.
		bool bAdvisory;
		// Stripped by the service before domains see the forms, such as :!id.
		bool bServiceOwned;
		/** Makes an unsupported occurrence an error. Use for metadata that selects the form's
		 *  identity, where dropping it would build something else. */
		bool bRefuseWhereUnsupported;
		// What the value is, used in documentation and in the "expects" diagnostics.
		const TCHAR* ValueShapeDoc;
	};

	// Keywords every domain can use, such as :!pos. A domain's own table must not reuse these names.
	GRAPHDSL_API TConstArrayView<FDslMetaKeywordDesc> CoreMetaKeywords();

	// Case-insensitive lookup in the core table, then in DomainKeywords.
	GRAPHDSL_API const FDslMetaKeywordDesc* FindMetaKeyword(const FString& MetaName, TConstArrayView<FDslMetaKeywordDesc> DomainKeywords);

	// One coerced pair: the field the keyword's shape names is set.
	struct FDslMetaValue
	{
		const FDslMetaKeywordDesc* Keyword = nullptr;
		FIntPoint Pos = FIntPoint::ZeroValue;
		bool bFlag = false;
		FString Name;

		bool Is(const TCHAR* Token) const
		{
			return Keyword != nullptr && FCString::Strcmp(Keyword->Token, Token) == 0;
		}
	};

	enum class EDslMetaExtract : uint8
	{
		Applied,
		// Dropped with canonical warning text in OutIssue.
		Ignored,
		// Malformed semantic value with canonical error text in OutIssue.
		Error,
	};

	/** Coerces one pair against the supplied capability list. DomainKeywords is the calling
	 * domain's own table. Supported names every keyword accepted here, core or domain-owned.
	 * OutIssue contains the canonical diagnostic for Ignored and Error. */
	GRAPHDSL_API EDslMetaExtract ExtractPair(
		const FString& MetaName, const FDslForm& Value, TConstArrayView<FDslMetaKeywordDesc> DomainKeywords,
		const TArray<FString>& Supported, FDslMetaValue& OutValue, FString& OutIssue);

	// Appends the exact position retained by session baselines.
	GRAPHDSL_API void AppendPos(TArray<FDslForm>& Items, const FIntPoint& Pos);

	GRAPHDSL_API void AppendPinned(TArray<FDslForm>& Items);
}
