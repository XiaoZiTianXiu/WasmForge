// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"

// Core-reserved control and signature heads with their formatter layout metadata.
namespace UE::GraphDsl
{
	struct FDslReservedHead
	{
		const TCHAR* Word;

		// Leading items kept on a control form's signature line; zero means no statement body.
		int32 BlockSignatureSlots = 0;

		// Marks a declaration section whose defaults can be edited independently.
		bool bSignatureSection = false;
	};

	// Returns all reserved heads and their formatter metadata.
	inline TConstArrayView<FDslReservedHead> GetReservedHeadTable()
	{
		static const FDslReservedHead Table[] =
		{
			{ TEXT("bind"), 0 },
			{ TEXT("wire"), 0 },
			{ TEXT("if"), 2 },
			{ TEXT("elif"), 2 },
			{ TEXT("else"), 1 },
			{ TEXT("select"), 0 },
			{ TEXT("switch"), 3 },
			{ TEXT("for"), 3 },
			{ TEXT("while"), 2 },
			{ TEXT("break"), 0 },
			{ TEXT("return"), 0 },
			{ TEXT("goto"), 0 },
			{ TEXT("params"), 0, /*bSignatureSection*/ true },
			{ TEXT("inputs"), 0, /*bSignatureSection*/ true },
			{ TEXT("outputs"), 0, /*bSignatureSection*/ true },
			{ TEXT("returns"), 0, /*bSignatureSection*/ true },
			{ TEXT("locals"), 0, /*bSignatureSection*/ true },
		};
		return TConstArrayView<FDslReservedHead>(Table, UE_ARRAY_COUNT(Table));
	}

	// Returns the reserved words in table order.
	inline TConstArrayView<const TCHAR*> GetReservedHeads()
	{
		static const TArray<const TCHAR*> Words = []
		{
			TArray<const TCHAR*> Result;
			for (const FDslReservedHead& Head : GetReservedHeadTable())
			{
				Result.Add(Head.Word);
			}
			return Result;
		}();
		return Words;
	}

	// Matching is case-sensitive.
	inline const FDslReservedHead* FindReservedHead(const FString& Name)
	{
		for (const FDslReservedHead& Head : GetReservedHeadTable())
		{
			if (Name.Equals(Head.Word, ESearchCase::CaseSensitive))
			{
				return &Head;
			}
		}
		return nullptr;
	}
}
