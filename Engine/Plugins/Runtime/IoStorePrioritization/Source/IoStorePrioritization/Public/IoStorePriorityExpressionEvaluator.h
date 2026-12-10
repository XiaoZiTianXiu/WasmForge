// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Misc/ExpressionParserTypes.h"
#include "Containers/Map.h"
#include "Misc/TVariant.h"
#include "UObject/NameTypes.h"

/**
 * Expression evaluator for IoStore priority rules.
 *
 * Supports expressions like:
 *   "Player.Distance < 5000 AND Asset.IsVisible == 1"
 *   "Chunk.Type == 2 AND Request.AgeSec > 30"
 *   "Memory.AvailableMB < 1024 OR Network.BandwidthMBps < 5"
 *
 * Based on Unreal's ExpressionParser infrastructure, adapted for priority metadata.
 */

namespace UE::IoStore
{

// Forward declarations
class FIoStorePriorityExpressionContext;
class FIoStorePriorityExpressionEvaluator;

/**
 * Value type for expressions - can be a number, unresolved identifier, or empty.
 * Uses TVariant for type-safe union storage.
 */
using FIoStorePriorityValue = TVariant<FEmptyVariantState, double, FName>;

// Helper functions for creating values
inline FIoStorePriorityValue MakePriorityValueNumber(double InNumber)
{
	return FIoStorePriorityValue(TInPlaceType<double>(), InNumber);
}

inline FIoStorePriorityValue MakePriorityValueFName(FName InIdentifier)
{
	return FIoStorePriorityValue(TInPlaceType<FName>(), InIdentifier);
}

inline FIoStorePriorityValue MakePriorityValueEmpty()
{
	return FIoStorePriorityValue(TInPlaceType<FEmptyVariantState>());
}

// Type checking helpers
inline bool IsNumber(const FIoStorePriorityValue& Value)
{
	return Value.IsType<double>();
}

inline bool IsIdentifier(const FIoStorePriorityValue& Value)
{
	return Value.IsType<FName>();
}

inline bool IsEmpty(const FIoStorePriorityValue& Value)
{
	return Value.IsType<FEmptyVariantState>();
}

// Accessors
inline double GetNumber(const FIoStorePriorityValue& Value)
{
	return Value.Get<double>();
}

inline FName GetIdentifier(const FIoStorePriorityValue& Value)
{
	return Value.Get<FName>();
}

/**
 * Context for expression evaluation - provides metadata values for identifiers.
 * Supports both numeric and string (FName) metadata.
 */
class FIoStorePriorityExpressionContext
{
public:
	explicit FIoStorePriorityExpressionContext(const TMap<FName, FIoStorePriorityValue>& InMetadata)
		: Metadata(InMetadata)
	{
	}

	/** Set or update a numeric metadata value */
	void SetValue(FName Key, double Value)
	{
		Metadata.Add(Key, MakePriorityValueNumber(Value));
	}

	/** Set or update a string metadata value */
	void SetValue(FName Key, FName Value)
	{
		Metadata.Add(Key, MakePriorityValueFName(Value));
	}

	/** Get a metadata value, returns nullptr if not found */
	const FIoStorePriorityValue* GetValue(FName Key) const
	{
		return Metadata.Find(Key);
	}

	/** Resolve identifiers to their actual values using metadata */
	bool ResolveValues(FIoStorePriorityValue& Lhs, FIoStorePriorityValue& Rhs) const
	{
		if (IsIdentifier(Lhs))
		{
			if (const FIoStorePriorityValue* Value = GetValue(GetIdentifier(Lhs)))
			{
				Lhs = *Value; // Replace identifier with actual value (number or FName)
			}
			// else: leave as-is (treat as literal FName for comparison)
		}

		if (IsIdentifier(Rhs))
		{
			if (const FIoStorePriorityValue* Value = GetValue(GetIdentifier(Rhs)))
			{
				Rhs = *Value; // Replace identifier with actual value (number or FName)
			}
			// else: leave as-is (treat as literal FName for comparison)
		}

		return true;
	}

	/** Compare two values for equality (resolving identifiers if needed) */
	bool Equals(FIoStorePriorityValue Lhs, FIoStorePriorityValue Rhs) const
	{
		ResolveValues(Lhs, Rhs);

		// Number == Number
		if (IsNumber(Lhs) && IsNumber(Rhs))
		{
			return GetNumber(Lhs) == GetNumber(Rhs);
		}

		// FName == FName (string comparison)
		if (IsIdentifier(Lhs) && IsIdentifier(Rhs))
		{
			return GetIdentifier(Lhs) == GetIdentifier(Rhs);
		}

		// Mixed types never equal - log warning to help catch mistakes
		if ((IsNumber(Lhs) && IsIdentifier(Rhs)) || (IsIdentifier(Lhs) && IsNumber(Rhs)))
		{
			UE_LOG(LogCore, Warning, TEXT("IoStore Priority Expression: Type mismatch in == comparison. Left=%s, Right=%s (will always be false)"),
				IsNumber(Lhs) ? TEXT("Number") : TEXT("String"),
				IsNumber(Rhs) ? TEXT("Number") : TEXT("String"));
		}

		return false;
	}

	/** Less-than comparison (numbers only) */
	bool Less(FIoStorePriorityValue Lhs, FIoStorePriorityValue Rhs) const
	{
		ResolveValues(Lhs, Rhs);

		// Type check: both must be numbers for less-than comparison
		if (!IsNumber(Lhs) || !IsNumber(Rhs))
		{
			// Log error for type mismatch
			UE_LOG(LogCore, Error, TEXT("IoStore Priority Expression: Type mismatch in < comparison. Left=%s, Right=%s"),
				IsNumber(Lhs) ? TEXT("Number") : (IsIdentifier(Lhs) ? TEXT("String") : TEXT("Empty")),
				IsNumber(Rhs) ? TEXT("Number") : (IsIdentifier(Rhs) ? TEXT("String") : TEXT("Empty")));
			return false;
		}

		return GetNumber(Lhs) < GetNumber(Rhs);
	}

	/** Get underlying metadata map */
	const TMap<FName, FIoStorePriorityValue>& GetMetadata() const { return Metadata; }

private:
	TMap<FName, FIoStorePriorityValue> Metadata;
};

/**
 * Compiled expression that can be evaluated multiple times.
 */
struct FIoStoreCompiledExpression
{
	FIoStoreCompiledExpression() = default;

	FIoStoreCompiledExpression(TArray<FCompiledToken>&& InTokens, FText&& InErrorText)
		: CompiledTokens(MoveTemp(InTokens))
		, ErrorText(MoveTemp(InErrorText))
	{
	}

	bool IsValid() const
	{
		return ErrorText.IsEmpty();
	}

	FText GetErrorText() const
	{
		return ErrorText;
	}

	TArray<FCompiledToken> CompiledTokens;
	FText ErrorText;
};

/**
 * Expression evaluator for IoStore priority rules.
 *
 * Compiles string expressions to token trees, then evaluates them against runtime metadata.
 * Compilation is one-time cost, evaluation is very fast (~0.0001ms).
 */
class FIoStorePriorityExpressionEvaluator
{
public:
	FIoStorePriorityExpressionEvaluator();

	/**
	 * Compile an expression to a reusable form.
	 *
	 * @param Expression The expression string (e.g., "Player.Distance < 5000")
	 * @return Compiled expression (check IsValid() before use)
	 */
	FIoStoreCompiledExpression Compile(const FString& Expression) const;

	/**
	 * Evaluate a compiled expression against a context.
	 *
	 * @param Compiled The compiled expression
	 * @param Context The metadata context to evaluate against
	 * @param OutError Optional error output
	 * @return True if expression evaluates to true, false otherwise
	 */
	bool Evaluate(const FIoStoreCompiledExpression& Compiled, const FIoStorePriorityExpressionContext& Context, FText* OutError = nullptr) const;

private:
	TOperatorJumpTable<FIoStorePriorityExpressionContext> JumpTable;
	FTokenDefinitions TokenDefinitions;
	FExpressionGrammar Grammar;
};

} // namespace UE::IoStore
