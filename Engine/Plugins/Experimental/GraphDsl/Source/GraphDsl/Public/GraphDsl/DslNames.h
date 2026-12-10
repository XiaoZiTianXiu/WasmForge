// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"

namespace UE::GraphDsl
{
	// Case-sensitive string key for containers, where FString keys fold case.
	struct FDslName
	{
		FString Value;

		FDslName() = default;
		explicit FDslName(const FString& InValue) : Value(InValue) {}
		explicit FDslName(FString&& InValue) : Value(MoveTemp(InValue)) {}
		explicit FDslName(const TCHAR* InValue) : Value(InValue) {}

		bool operator==(const FDslName& Other) const
		{
			return Value.Equals(Other.Value, ESearchCase::CaseSensitive);
		}
		bool operator!=(const FDslName& Other) const { return !(*this == Other); }

		friend uint32 GetTypeHash(const FDslName& Name)
		{
			// Use a case-sensitive hash to match the equality above.
			return FCrc::StrCrc32<TCHAR>(*Name.Value);
		}
	};
}

namespace UE::GraphDsl::Names
{
	/** Backtick-quotes Name when it cannot be one bare atom. A slash stays bare here;
	 * EncodeScopeSegment quotes it because scopes use slash as a separator. */
	GRAPHDSL_API FString EncodeSegment(const FString& Name);

	/** Encodes a complete scope segment, quoting slashes and every character EncodeSegment would
	 * quote so surrounding separators remain unambiguous. */
	GRAPHDSL_API FString EncodeScopeSegment(const FString& Name);

	// Returns the canonical spelling of a scope by decoding and re-encoding each segment.
	GRAPHDSL_API FString CanonicalScope(const FString& Scope);

	/** Removes surrounding backticks and decodes their escapes. Bare or malformed segments are
	 * returned unchanged. */
	GRAPHDSL_API FString DecodeSegment(const FString& Segment);

	/**
	 * Returns Base or the first available name with an _2, _3, ... suffix. Clamping leaves
	 * room for the suffix within NAME_SIZE.
	 */
	GRAPHDSL_API FString UniquifyName(const FString& Base, TFunctionRef<bool(const FString&)> IsTaken, bool bClampToNameSize);

	/**
	 * Returns the FName that Name spells when one already exists, or NAME_None, without adding a name, so a name too long
	 * for an FName is safe to look up. FNAME_Find alone keeps a parsed _N suffix when the base was never a name, which makes
	 * None_N; that counts only when Name's own base is None.
	 */
	GRAPHDSL_API FName FindExistingName(const FString& Name);

	// Case-insensitive equality for FName-backed labels, entry names, and graph names.
	inline bool EqualsNoCase(const FString& A, const FString& B)
	{
		return A.Len() == B.Len() && A.ToLower().Equals(B.ToLower(), ESearchCase::CaseSensitive);
	}

	// Allocates unique, case-insensitive DSL names that fit in UObject names.
	class FNameArena
	{
	public:
		// Marks an existing name as unavailable.
		void Add(const FName& Name)
		{
			Taken.Add(Name);
		}

		// Marks a string name as unavailable; oversized strings cannot be object names and are ignored.
		void Add(const FString& Name)
		{
			if (Name.Len() < NAME_SIZE)
			{
				Taken.Add(FName(*Name));
			}
		}

		// True when Name fits within NAME_SIZE and is already held by the arena.
		bool Contains(const FString& Name) const
		{
			return Name.Len() < NAME_SIZE && Taken.Contains(FName(*Name));
		}

		// Claims and returns the first available case-insensitive variant of Base.
		FString Claim(const FString& Base)
		{
			FString Unique = UniquifyName(Base,
				[this](const FString& Candidate) { return Contains(Candidate); },
				/*bClampToNameSize*/ true);
			Add(Unique);
			return Unique;
		}

	private:
		TSet<FName> Taken;
	};

	/**
	 * Splits a scope on '/' and decodes each segment. A backtick-quoted run is skipped whole while
	 * scanning, so a '/' inside one stays part of that segment instead of ending it. Empty segments
	 * are preserved, while an empty scope produces no segments.
	 */
	GRAPHDSL_API TArray<FString> SplitScopeSegments(const FString& Scope);
}
