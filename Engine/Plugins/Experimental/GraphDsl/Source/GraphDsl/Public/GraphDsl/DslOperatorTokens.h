// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"

/** Operator shorthand shared by all dialects. Each dialect maps these tokens to its own graph
 * operations, or reuses the mapping of the dialect it derives from, while table order defines their
 * documentation order. */
namespace UE::GraphDsl
{
	/** Operand counts accepted by an operator. Binary permits two or more operands when supported;
	 * '-' is the only operator with both unary and binary forms. */
	enum class EDslOperatorShape : uint8
	{
		Binary,
		Unary,
		BinaryOrUnary,
	};

	struct FDslOperatorToken
	{
		const TCHAR* Token;
		EDslOperatorShape Shape = EDslOperatorShape::Binary;

		// The operation the token stands for, dialect-independent.
		const TCHAR* Meaning = TEXT("");

		bool IsBinary() const { return Shape != EDslOperatorShape::Unary; }
		bool IsUnary() const { return Shape != EDslOperatorShape::Binary; }
	};

	// Returns all operator tokens in documented order.
	inline TConstArrayView<FDslOperatorToken> GetOperatorTokenTable()
	{
		static const FDslOperatorToken Table[] =
		{
			{ TEXT("+"), EDslOperatorShape::Binary, TEXT("addition") },
			{ TEXT("-"), EDslOperatorShape::BinaryOrUnary, TEXT("subtraction; negation with one operand") },
			{ TEXT("*"), EDslOperatorShape::Binary, TEXT("multiplication") },
			{ TEXT("/"), EDslOperatorShape::Binary, TEXT("division") },
			{ TEXT("mod"), EDslOperatorShape::Binary, TEXT("modulo") },
			{ TEXT("xor"), EDslOperatorShape::Binary, TEXT("boolean exclusive or") },
			{ TEXT("=="), EDslOperatorShape::Binary, TEXT("equal") },
			{ TEXT("!="), EDslOperatorShape::Binary, TEXT("not equal") },
			{ TEXT("<"), EDslOperatorShape::Binary, TEXT("less than") },
			{ TEXT("<="), EDslOperatorShape::Binary, TEXT("less than or equal") },
			{ TEXT(">"), EDslOperatorShape::Binary, TEXT("greater than") },
			{ TEXT(">="), EDslOperatorShape::Binary, TEXT("greater than or equal") },
			{ TEXT("and"), EDslOperatorShape::Binary, TEXT("boolean and") },
			{ TEXT("or"), EDslOperatorShape::Binary, TEXT("boolean or") },
			{ TEXT("not"), EDslOperatorShape::Unary, TEXT("boolean not") },
		};
		return TConstArrayView<FDslOperatorToken>(Table, UE_ARRAY_COUNT(Table));
	}

	// Matching is case-sensitive.
	inline const FDslOperatorToken* FindOperatorToken(const FString& Token)
	{
		for (const FDslOperatorToken& Op : GetOperatorTokenTable())
		{
			if (Token.Equals(Op.Token, ESearchCase::CaseSensitive))
			{
				return &Op;
			}
		}
		return nullptr;
	}
}
