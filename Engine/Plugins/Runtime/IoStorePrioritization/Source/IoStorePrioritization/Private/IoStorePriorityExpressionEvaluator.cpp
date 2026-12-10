// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "IoStorePriorityExpressionEvaluator.h"
#include "Math/BasicMathExpressionEvaluator.h"
#include "Misc/ExpressionParser.h"

#define LOCTEXT_NAMESPACE "IoStorePriorityExpression"

namespace UE::IoStore
{

// Token tag for type identification
struct FPriorityTokenTag {};

// Forward declare operator types at namespace scope
struct FEqual;
struct FNotEqual;
struct FLess;
struct FLessOrEqual;
struct FGreater;
struct FGreaterOrEqual;
struct FOr;
struct FAnd;
struct FNot;

} // namespace UE::IoStore

// Define expression node types at global scope (required for template specialization)
DEFINE_EXPRESSION_NODE_TYPE(UE::IoStore::FIoStorePriorityValue, 0xA1B2C3D4, 0xE5F6A7B8, 0xC9D0E1F2, 0xA3B4C5D6)
DEFINE_EXPRESSION_NODE_TYPE(UE::IoStore::FEqual,          0x11111111, 0x22222222, 0x33333333, 0x44444444)
DEFINE_EXPRESSION_NODE_TYPE(UE::IoStore::FNotEqual,       0x55555555, 0x66666666, 0x77777777, 0x88888888)
DEFINE_EXPRESSION_NODE_TYPE(UE::IoStore::FLess,           0x99999999, 0xAAAAAAAA, 0xBBBBBBBB, 0xCCCCCCCC)
DEFINE_EXPRESSION_NODE_TYPE(UE::IoStore::FLessOrEqual,    0xDDDDDDDD, 0xEEEEEEEE, 0xFFFFFFFF, 0x00000000)
DEFINE_EXPRESSION_NODE_TYPE(UE::IoStore::FGreater,        0x12345678, 0x9ABCDEF0, 0x11111111, 0x22222222)
DEFINE_EXPRESSION_NODE_TYPE(UE::IoStore::FGreaterOrEqual, 0x33333333, 0x44444444, 0x55555555, 0x66666666)
DEFINE_EXPRESSION_NODE_TYPE(UE::IoStore::FOr,  0x77777777, 0x88888888, 0x99999999, 0xAAAAAAAA)
DEFINE_EXPRESSION_NODE_TYPE(UE::IoStore::FAnd, 0xBBBBBBBB, 0xCCCCCCCC, 0xDDDDDDDD, 0xEEEEEEEE)
DEFINE_EXPRESSION_NODE_TYPE(UE::IoStore::FNot, 0xFFFFFFFF, 0x00000000, 0x11111111, 0x22222222)

namespace UE::IoStore
{

// Define operator struct implementations
struct FEqual : FPriorityTokenTag { static const TCHAR* const Moniker; };
const TCHAR* const FEqual::Moniker = TEXT("==");

struct FNotEqual : FPriorityTokenTag { static const TCHAR* const Moniker; };
const TCHAR* const FNotEqual::Moniker = TEXT("!=");

struct FLess : FPriorityTokenTag { static const TCHAR* const Moniker; };
const TCHAR* const FLess::Moniker = TEXT("<");

struct FLessOrEqual : FPriorityTokenTag { static const TCHAR* const Moniker; };
const TCHAR* const FLessOrEqual::Moniker = TEXT("<=");

struct FGreater : FPriorityTokenTag { static const TCHAR* const Moniker; };
const TCHAR* const FGreater::Moniker = TEXT(">");

struct FGreaterOrEqual : FPriorityTokenTag { static const TCHAR* const Moniker; };
const TCHAR* const FGreaterOrEqual::Moniker = TEXT(">=");

struct FOr : FPriorityTokenTag { static const TCHAR* const Moniker; };
const TCHAR* const FOr::Moniker = TEXT("||");

struct FAnd : FPriorityTokenTag { static const TCHAR* const Moniker; };
const TCHAR* const FAnd::Moniker = TEXT("&&");

struct FNot : FPriorityTokenTag { static const TCHAR* const Moniker; };
const TCHAR* const FNot::Moniker = TEXT("!");

namespace
{
	/** Get string representation for logging */
	FString GetValueLogString(const FIoStorePriorityValue& Value)
	{
		if (IsNumber(Value))
		{
			return FString::Printf(TEXT("%.2f"), GetNumber(Value));
		}
		else if (IsIdentifier(Value))
		{
			return GetIdentifier(Value).ToString();
		}
		return TEXT("<null>");
	}

	/** Helper to make a number result */
	FExpressionResult MakeNumberResult(double Number)
	{
		return MakeValue(FExpressionNode(MakePriorityValueNumber(Number)));
	}

	/** Helper to make an error for non-number operands */
	FExpressionResult MakeNonNumberError(const FIoStorePriorityValue& Lhs, const FIoStorePriorityValue& Rhs)
	{
		return MakeError(FText::Format(
			LOCTEXT("FailedNotNumbers", "Priority expression: '{0}' and '{1}' are not both numbers"),
			FText::FromString(GetValueLogString(Lhs)),
			FText::FromString(GetValueLogString(Rhs))
		));
	}

	/** Consume an operator token from the stream */
	template <typename FToken>
	TOptional<FExpressionError> ConsumeOperator(FExpressionTokenConsumer& Consumer)
	{
		TOptional<FStringToken> Token = Consumer.GetStream().ParseTokenIgnoreCase(FToken::Moniker);
		if (Token.IsSet())
		{
			Consumer.Add(Token.GetValue(), FToken());
		}
		return TOptional<FExpressionError>();
	}

	/** Helper to define an operator in the token definitions */
	template <typename FToken>
	void DefineOperatorToken(FTokenDefinitions& TokenDefinitions)
	{
		TokenDefinitions.DefineToken(&ConsumeOperator<FToken>);
	}

	/**
	 * Consume an alphabetic-keyword alias (e.g. "AND", "OR", "NOT") for an
	 * existing operator token. Differs from ConsumeOperator by requiring a
	 * non-identifier character (or end of stream) to follow the keyword —
	 * otherwise "AND" would falsely match the prefix of "ANDREW.Score" and
	 * leave a broken identifier behind.
	 *
	 * Failed matches DO NOT advance the stream. This is safe because:
	 *   - FTokenStream::ParseTokenIgnoreCase is a const method (see
	 *     Engine/Source/Runtime/Core/Private/Misc/ExpressionParser.cpp:213).
	 *     It returns a TStringToken whose start/end pointers describe a span
	 *     within the source string but does not mutate the stream's ReadPos.
	 *   - The stream's ReadPos is only advanced by FTokenStream::SetReadPos
	 *     (ExpressionParser.cpp:273), which is called exclusively from
	 *     FExpressionTokenConsumer::Add (ExpressionParser.cpp:296).
	 * Returning without calling Consumer.Add therefore leaves the stream
	 * cursor exactly where it was — the next registered token consumer
	 * (here: ConsumeIdentifier) sees the full identifier intact.
	 */
	template <typename FToken>
	TOptional<FExpressionError> ConsumeKeywordOperator(FExpressionTokenConsumer& Consumer, const TCHAR* Keyword)
	{
		auto& Stream = Consumer.GetStream();
		TOptional<FStringToken> Token = Stream.ParseTokenIgnoreCase(Keyword);
		if (!Token.IsSet())
		{
			return TOptional<FExpressionError>();
		}

		const TCHAR* EndPos = Token.GetValue().GetTokenEndPos();
		if (Stream.IsReadPosValid(EndPos))
		{
			const TCHAR Next = *EndPos;
			if (FChar::IsIdentifier(Next) || Next == '.' || Next == ':')
			{
				// False positive — return without committing. Stream cursor
				// was never advanced (see contract above), so ConsumeIdentifier
				// will pick up the full identifier.
				return TOptional<FExpressionError>();
			}
		}

		Consumer.Add(Token.GetValue(), FToken());
		return TOptional<FExpressionError>();
	}

	/** Consume a number from the stream */
	TOptional<FExpressionError> ConsumeNumber(FExpressionTokenConsumer& Consumer)
	{
		double Number = 0.0;
		TOptional<FStringToken> Token = ExpressionParser::ParseNumber(Consumer.GetStream(), nullptr, &Number);

		if (Token.IsSet())
		{
			Consumer.Add(Token.GetValue(), FExpressionNode(MakePriorityValueNumber(Number)));
		}

		return TOptional<FExpressionError>();
	}

	/** Consume an identifier (alphanumeric + underscore + dot) */
	TOptional<FExpressionError> ConsumeIdentifier(FExpressionTokenConsumer& Consumer)
	{
		TOptional<FStringToken> Token = Consumer.GetStream().ParseToken([](TCHAR C)
		{
			if (FChar::IsIdentifier(C) || C == '.' || C == ':')
			{
				return EParseState::Continue;
			}
			return EParseState::StopBefore;
		});

		if (Token.IsSet())
		{
			Consumer.Add(Token.GetValue(), MakePriorityValueFName(FName(*Token->GetString())));
		}

		return TOptional<FExpressionError>();
	}

	/** Ensure both values are numbers, resolving identifiers if needed */
	bool EnsureNumbers(FIoStorePriorityValue& Lhs, FIoStorePriorityValue& Rhs, const FIoStorePriorityExpressionContext* Context)
	{
		if (!Context->ResolveValues(Lhs, Rhs))
		{
			return false;
		}
		return IsNumber(Lhs) && IsNumber(Rhs);
	}
}

FIoStorePriorityExpressionEvaluator::FIoStorePriorityExpressionEvaluator()
{
	///////////
	// TOKENS
	///////////
	TokenDefinitions.IgnoreWhitespace();
	DefineOperatorToken<ExpressionParser::FSubExpressionStart>(TokenDefinitions);
	DefineOperatorToken<ExpressionParser::FSubExpressionEnd>(TokenDefinitions);

	// Numbers must be defined before +/- so negative numbers work
	TokenDefinitions.DefineToken(&ConsumeNumber);

	// Arithmetic operators (from BasicMathExpressionEvaluator)
	FBasicMathExpressionEvaluator::DefineArithmeticTokens(TokenDefinitions);

	// Comparison operators (order matters for <= vs <)
	DefineOperatorToken<FLessOrEqual>(TokenDefinitions);
	DefineOperatorToken<FLess>(TokenDefinitions);
	DefineOperatorToken<FGreaterOrEqual>(TokenDefinitions);
	DefineOperatorToken<FGreater>(TokenDefinitions);
	DefineOperatorToken<FNotEqual>(TokenDefinitions);
	DefineOperatorToken<FEqual>(TokenDefinitions);

	// Logical operators — symbolic forms.
	DefineOperatorToken<FOr>(TokenDefinitions);
	DefineOperatorToken<FAnd>(TokenDefinitions);
	DefineOperatorToken<FNot>(TokenDefinitions);

	// Logical operators — alphabetic-keyword aliases. Documented in
	// IoStorePriorityRule.h as part of the public expression syntax. Reuse the
	// FOr/FAnd/FNot token tags so the grammar and jump-table entries below
	// apply uniformly to both forms. Registered before ConsumeIdentifier so
	// keywords win the lex; word-boundary check inside the consumer prevents
	// false matches against identifiers that start with the same letters.
	TokenDefinitions.DefineToken([](FExpressionTokenConsumer& Consumer)
	{
		return ConsumeKeywordOperator<FOr>(Consumer, TEXT("OR"));
	});
	TokenDefinitions.DefineToken([](FExpressionTokenConsumer& Consumer)
	{
		return ConsumeKeywordOperator<FAnd>(Consumer, TEXT("AND"));
	});
	TokenDefinitions.DefineToken([](FExpressionTokenConsumer& Consumer)
	{
		return ConsumeKeywordOperator<FNot>(Consumer, TEXT("NOT"));
	});

	// Identifiers last (after operators, so keywords don't get consumed as identifiers)
	TokenDefinitions.DefineToken(&ConsumeIdentifier);

	////////////
	// GRAMMAR
	////////////
	Grammar.DefineGrouping<ExpressionParser::FSubExpressionStart, ExpressionParser::FSubExpressionEnd>();

	// Arithmetic operators (precedence 3-5)
	FBasicMathExpressionEvaluator::DefineArithmeticOperators(Grammar);

	// Comparison operators (precedence 6)
	Grammar.DefineBinaryOperator<FLessOrEqual>(6);
	Grammar.DefineBinaryOperator<FLess>(6);
	Grammar.DefineBinaryOperator<FGreaterOrEqual>(6);
	Grammar.DefineBinaryOperator<FGreater>(6);
	Grammar.DefineBinaryOperator<FNotEqual>(6);
	Grammar.DefineBinaryOperator<FEqual>(6);

	// Logical operators (precedence 7)
	Grammar.DefineBinaryOperator<FOr>(7);
	Grammar.DefineBinaryOperator<FAnd>(7);
	Grammar.DefinePreUnaryOperator<FNot>();

	///////////////////////
	// RUNTIME JUMP TABLE
	///////////////////////

	// Unary arithmetic
	JumpTable.MapPreUnary<ExpressionParser::FPlus>([](const FIoStorePriorityValue& Value) {
		return Value;
	});

	JumpTable.MapPreUnary<ExpressionParser::FMinus>([](FIoStorePriorityValue Value) {
		if (!IsNumber(Value))
		{
			UE_LOG(LogCore, Error, TEXT("Priority expression: attempt to negate non-number '%s'"), *GetValueLogString(Value));
			return MakePriorityValueEmpty();
		}
		return MakePriorityValueNumber(-GetNumber(Value));
	});

	// Binary arithmetic operators
	#define ARITHMETIC_BINARY_OP(TAG, EXPR) \
		JumpTable.MapBinary<TAG>([](FIoStorePriorityValue Lhs, FIoStorePriorityValue Rhs, const FIoStorePriorityExpressionContext* Context) { \
			return EnsureNumbers(Lhs, Rhs, Context) ? MakeNumberResult(EXPR) : MakeNonNumberError(Lhs, Rhs); \
		});

	ARITHMETIC_BINARY_OP(ExpressionParser::FPlus, GetNumber(Lhs) + GetNumber(Rhs));
	ARITHMETIC_BINARY_OP(ExpressionParser::FMinus, GetNumber(Lhs) - GetNumber(Rhs));
	ARITHMETIC_BINARY_OP(ExpressionParser::FStar, GetNumber(Lhs) * GetNumber(Rhs));
	ARITHMETIC_BINARY_OP(ExpressionParser::FPower, FMath::Pow(GetNumber(Lhs), GetNumber(Rhs)));

	#undef ARITHMETIC_BINARY_OP

	// Division with zero check
	JumpTable.MapBinary<ExpressionParser::FForwardSlash>([](FIoStorePriorityValue Lhs, FIoStorePriorityValue Rhs, const FIoStorePriorityExpressionContext* Context) {
		if (EnsureNumbers(Lhs, Rhs, Context))
		{
			double RhsNum = GetNumber(Rhs);
			if (RhsNum != 0.0)
			{
				return MakePriorityValueNumber(GetNumber(Lhs) / RhsNum);
			}
			UE_LOG(LogCore, Error, TEXT("Priority expression: division by zero!"));
		}
		return MakePriorityValueEmpty();
	});

	// Comparison operators
	#define COMPARISON_OP(TAG, EXPR) \
		JumpTable.MapBinary<TAG>([](const FIoStorePriorityValue& Lhs, const FIoStorePriorityValue& Rhs, const FIoStorePriorityExpressionContext* Context) { \
			return EXPR; \
		});

	COMPARISON_OP(FLess, Context->Less(Lhs, Rhs));
	COMPARISON_OP(FLessOrEqual, !Context->Less(Rhs, Lhs));
	COMPARISON_OP(FGreaterOrEqual, !Context->Less(Lhs, Rhs));
	COMPARISON_OP(FGreater, Context->Less(Rhs, Lhs));
	COMPARISON_OP(FEqual, Context->Equals(Lhs, Rhs));
	COMPARISON_OP(FNotEqual, !Context->Equals(Lhs, Rhs));

	#undef COMPARISON_OP

	// Logical operators
	JumpTable.MapBinary<FOr>([](bool Lhs, bool Rhs, const FIoStorePriorityExpressionContext* Context) {
		return Lhs || Rhs;
	});

	JumpTable.MapBinary<FAnd>([](bool Lhs, bool Rhs, const FIoStorePriorityExpressionContext* Context) {
		return Lhs && Rhs;
	});

	JumpTable.MapPreUnary<FNot>([](bool B, const FIoStorePriorityExpressionContext* Context) {
		return !B;
	});
}

FIoStoreCompiledExpression FIoStorePriorityExpressionEvaluator::Compile(const FString& Expression) const
{
	// Lex the expression into tokens
	auto LexResult = ExpressionParser::Lex(*Expression, TokenDefinitions);
	if (!LexResult.IsValid())
	{
		FText ErrorText = LexResult.GetError().Text;
		UE_LOG(LogCore, Error, TEXT("Failed to lex priority expression '%s': %s"), *Expression, *ErrorText.ToString());
		return FIoStoreCompiledExpression(TArray<FCompiledToken>(), MoveTemp(ErrorText));
	}

	// Compile tokens into expression tree
	auto CompileResult = ExpressionParser::Compile(LexResult.StealValue(), Grammar);
	if (!CompileResult.IsValid())
	{
		FText ErrorText = CompileResult.GetError().Text;
		UE_LOG(LogCore, Error, TEXT("Failed to compile priority expression '%s': %s"), *Expression, *ErrorText.ToString());
		return FIoStoreCompiledExpression(TArray<FCompiledToken>(), MoveTemp(ErrorText));
	}

	// Success!
	return FIoStoreCompiledExpression(CompileResult.StealValue(), FText());
}

bool FIoStorePriorityExpressionEvaluator::Evaluate(const FIoStoreCompiledExpression& Compiled, const FIoStorePriorityExpressionContext& Context, FText* OutError) const
{
	if (!Compiled.IsValid())
	{
		if (OutError)
		{
			*OutError = Compiled.GetErrorText();
		}
		return false;
	}

	// Evaluate the compiled expression
	auto EvalResult = ExpressionParser::Evaluate(Compiled.CompiledTokens, JumpTable, &Context);

	if (!EvalResult.IsValid())
	{
		if (OutError)
		{
			*OutError = EvalResult.GetError().Text;
		}
		return false;
	}

	// Extract boolean result
	if (const bool* BoolResult = EvalResult.GetValue().Cast<bool>())
	{
		return *BoolResult;
	}

	// Type mismatch - expression didn't resolve to bool
	if (OutError)
	{
		*OutError = LOCTEXT("ExpectedBool", "Expression did not resolve to bool");
	}

	return false;
}

} // namespace UE::IoStore

#undef LOCTEXT_NAMESPACE
