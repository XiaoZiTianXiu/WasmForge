// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "LiveDebugExpressionParser.h"

#include "LiveDebugExpressionLexer.h"
#include "Misc/ScopeExit.h"

namespace UE::LiveDebugView::Private
{

/** Recursive descent, one function per precedence level from ParseTernary (lowest) down to ParsePrimary. */
class FParser
{
public:
	explicit FParser(TConstArrayView<FToken> InTokens)
		: Tokens(InTokens)
	{
	}

	TUniquePtr<FSyntaxNode> ParseAll()
	{
		TUniquePtr<FSyntaxNode> Node = ParseTernary();
		if (Node.IsValid() && Peek().Type != ETokenType::End)
		{
			Fail(TEXT("Unexpected token"));
			return nullptr;
		}
		return Node;
	}

	FString Error;

private:
	using FParseFunction = TUniquePtr<FSyntaxNode> (FParser::*)();

	const FToken& Peek() const
	{
		return Tokens[Cursor];
	}

	const FToken& Advance()
	{
		const FToken& Token = Tokens[Cursor];
		if (Token.Type != ETokenType::End)
		{
			++Cursor;
		}
		return Token;
	}

	/** The token after Peek(); the End token when there is none. */
	const FToken& PeekNext() const
	{
		return Tokens[FMath::Min(Cursor + 1, Tokens.Num() - 1)];
	}

	bool IsSymbol(const TCHAR* Symbol) const
	{
		return Peek().Type == ETokenType::Symbol && Peek().Text == Symbol;
	}

	/**
	 * `Components[Key]` with a name or string key is a component lookup. With a numeric key it's an ordinary
	 * index into a property named Components.
	 */
	bool IsComponentLookupAhead(const FString& Name) const
	{
		return Name == TEXT("Components") && IsSymbol(TEXT("[")) && PeekNext().Type != ETokenType::Number;
	}

	bool MatchSymbol(const TCHAR* Symbol)
	{
		if (IsSymbol(Symbol))
		{
			Advance();
			return true;
		}
		return false;
	}

	bool ExpectSymbol(const TCHAR* Symbol)
	{
		if (MatchSymbol(Symbol))
		{
			return true;
		}
		Fail(FString::Printf(TEXT("Expected '%s'"), Symbol));
		return false;
	}

	void Fail(const FString& Message)
	{
		if (Error.IsEmpty())
		{
			const FToken& Token = Peek();
			const FString Found = Token.Type == ETokenType::End ? TEXT("end of expression") : FString::Printf(TEXT("'%s'"), *Token.Text);
			Error = FString::Printf(TEXT("%s at position %d (found %s)"), *Message, Token.Position, *Found);
		}
	}

	/** Builds a node and fails the parse instead of returning one deeper than MaxExpressionDepth, so over-deep trees are never built. */
	TUniquePtr<FSyntaxNode> MakeNode(ESyntaxKind Kind, int32 Position, FString Name, TArray<TUniquePtr<FSyntaxNode>> Children = {})
	{
		TUniquePtr<FSyntaxNode> Node = MakeUnique<FSyntaxNode>();
		Node->Kind = Kind;
		Node->Position = Position;
		Node->Name = MoveTemp(Name);
		Node->Children = MoveTemp(Children);
		for (const TUniquePtr<FSyntaxNode>& Child : Node->Children)
		{
			Node->Depth = FMath::Max(Node->Depth, Child->Depth + 1);
		}
		if (Node->Depth > MaxExpressionDepth)
		{
			Fail(FString::Printf(TEXT("Expression is nested more than %d levels deep"), MaxExpressionDepth));
			return nullptr;
		}
		return Node;
	}

	TUniquePtr<FSyntaxNode> MakeLiteral(FValue Value, int32 Position)
	{
		TUniquePtr<FSyntaxNode> Node = MakeUnique<FSyntaxNode>();
		Node->Kind = ESyntaxKind::Literal;
		Node->Literal = MoveTemp(Value);
		Node->Position = Position;
		return Node;
	}

	template <typename... ChildTypes>
	static TArray<TUniquePtr<FSyntaxNode>> Nodes(ChildTypes&&... Children)
	{
		TArray<TUniquePtr<FSyntaxNode>> Result;
		(Result.Add(MoveTemp(Children)), ...);
		return Result;
	}

	/** Returns false (and fails the parse) once recursion passes MaxExpressionDepth. Pair with LeaveNesting. */
	bool EnterNesting()
	{
		if (++NestingDepth > MaxExpressionDepth)
		{
			Fail(FString::Printf(TEXT("Expression nests deeper than %d levels"), MaxExpressionDepth));
			return false;
		}
		return true;
	}

	void LeaveNesting()
	{
		--NestingDepth;
	}

	TUniquePtr<FSyntaxNode> ParseTernary()
	{
		const bool bCanNest = EnterNesting();
		ON_SCOPE_EXIT
		{
			LeaveNesting();
		};
		if (!bCanNest)
		{
			return nullptr;
		}

		const int32 Position = Peek().Position;
		TUniquePtr<FSyntaxNode> Condition = ParseOr();
		if (!Condition.IsValid() || !MatchSymbol(TEXT("?")))
		{
			return Condition;
		}
		TUniquePtr<FSyntaxNode> WhenTrue = ParseTernary();
		if (!WhenTrue.IsValid() || !ExpectSymbol(TEXT(":")))
		{
			return nullptr;
		}
		TUniquePtr<FSyntaxNode> WhenFalse = ParseTernary();
		if (!WhenFalse.IsValid())
		{
			return nullptr;
		}
		return MakeNode(ESyntaxKind::Ternary, Position, FString(), Nodes(MoveTemp(Condition), MoveTemp(WhenTrue), MoveTemp(WhenFalse)));
	}

	/** Operand (Operator Operand)*, folded left: `a - b - c` is `(a - b) - c`. */
	TUniquePtr<FSyntaxNode> ParseLeftAssociative(TConstArrayView<const TCHAR*> Operators, FParseFunction ParseOperand)
	{
		TUniquePtr<FSyntaxNode> Left = (this->*ParseOperand)();
		while (Left.IsValid())
		{
			const TCHAR* const* Matched = Operators.FindByPredicate([this](const TCHAR* Operator) { return IsSymbol(Operator); });
			if (Matched == nullptr)
			{
				break;
			}
			const int32 Position = Advance().Position;
			TUniquePtr<FSyntaxNode> Right = (this->*ParseOperand)();
			if (!Right.IsValid())
			{
				return nullptr;
			}
			Left = MakeNode(ESyntaxKind::Binary, Position, *Matched, Nodes(MoveTemp(Left), MoveTemp(Right)));
		}
		return Left;
	}

	TUniquePtr<FSyntaxNode> ParseOr()
	{
		static const TCHAR* const Operators[] = { TEXT("||") };
		return ParseLeftAssociative(Operators, &FParser::ParseAnd);
	}

	TUniquePtr<FSyntaxNode> ParseAnd()
	{
		static const TCHAR* const Operators[] = { TEXT("&&") };
		return ParseLeftAssociative(Operators, &FParser::ParseEquality);
	}

	TUniquePtr<FSyntaxNode> ParseEquality()
	{
		static const TCHAR* const Operators[] = { TEXT("=="), TEXT("!=") };
		return ParseLeftAssociative(Operators, &FParser::ParseComparison);
	}

	TUniquePtr<FSyntaxNode> ParseComparison()
	{
		static const TCHAR* const Operators[] = { TEXT("<"), TEXT("<="), TEXT(">"), TEXT(">=") };
		return ParseLeftAssociative(Operators, &FParser::ParseAdditive);
	}

	TUniquePtr<FSyntaxNode> ParseAdditive()
	{
		static const TCHAR* const Operators[] = { TEXT("+"), TEXT("-") };
		return ParseLeftAssociative(Operators, &FParser::ParseMultiplicative);
	}

	TUniquePtr<FSyntaxNode> ParseMultiplicative()
	{
		static const TCHAR* const Operators[] = { TEXT("*"), TEXT("/") };
		return ParseLeftAssociative(Operators, &FParser::ParseUnary);
	}

	TUniquePtr<FSyntaxNode> ParseUnary()
	{
		const bool bCanNest = EnterNesting();
		ON_SCOPE_EXIT
		{
			LeaveNesting();
		};
		if (!bCanNest)
		{
			return nullptr;
		}

		if (IsSymbol(TEXT("!")) || IsSymbol(TEXT("-")))
		{
			const FToken& Operator = Advance();
			const int32 Position = Operator.Position;
			const FString Symbol = Operator.Text;
			TUniquePtr<FSyntaxNode> Operand = ParseUnary();
			return Operand.IsValid() ? MakeNode(ESyntaxKind::Unary, Position, Symbol, Nodes(MoveTemp(Operand))) : nullptr;
		}
		return ParsePostfix(ParsePrimary());
	}

	TUniquePtr<FSyntaxNode> ParsePrimary()
	{
		const FToken& Token = Peek();
		const int32 Position = Token.Position;
		switch (Token.Type)
		{
		case ETokenType::Number:
			Advance();
			return MakeLiteral(FValue::MakeNumber(Token.Number), Position);

		case ETokenType::String:
			Advance();
			return MakeLiteral(FValue::MakeString(Token.Text), Position);

		case ETokenType::Symbol:
			if (MatchSymbol(TEXT("(")))
			{
				TUniquePtr<FSyntaxNode> Inner = ParseTernary();
				return Inner.IsValid() && ExpectSymbol(TEXT(")")) ? MoveTemp(Inner) : nullptr;
			}
			break;

		case ETokenType::Variable:
		{
			const FString Name = Advance().Text;
			if (IsSymbol(TEXT("(")))
			{
				return ParseFunctionCall(Name, Position);
			}
			return MakeNode(ESyntaxKind::Variable, Position, Name);
		}

		case ETokenType::Identifier:
		{
			const FString Name = Advance().Text;
			if (Name == TEXT("true") || Name == TEXT("false"))
			{
				return MakeLiteral(FValue::MakeBool(Name == TEXT("true")), Position);
			}
			if (Name == TEXT("null"))
			{
				return MakeLiteral(FValue::MakeNull(), Position);
			}
			if (IsSymbol(TEXT("(")) || IsComponentLookupAhead(Name))
			{
				return ParseMember(MakeNode(ESyntaxKind::ImplicitSelf, Position, FString()), Name, Position);
			}
			return MakeNode(ESyntaxKind::Identifier, Position, Name);
		}

		default:
			break;
		}

		Fail(TEXT("Expected a value, path or function"));
		return nullptr;
	}

	TUniquePtr<FSyntaxNode> ParseFunctionCall(const FString& Name, int32 Position)
	{
		ExpectSymbol(TEXT("("));
		TArray<TUniquePtr<FSyntaxNode>> Arguments;
		if (!MatchSymbol(TEXT(")")))
		{
			do
			{
				if (Arguments.Num() == MaxFunctionArguments)
				{
					Fail(FString::Printf(TEXT("$%s() has more than %d arguments"), *Name, MaxFunctionArguments));
					return nullptr;
				}
				TUniquePtr<FSyntaxNode> Argument = ParseTernary();
				if (!Argument.IsValid())
				{
					return nullptr;
				}
				Arguments.Add(MoveTemp(Argument));
			}
			while (MatchSymbol(TEXT(",")));

			if (!ExpectSymbol(TEXT(")")))
			{
				return nullptr;
			}
		}
		return MakeNode(ESyntaxKind::Function, Position, Name, MoveTemp(Arguments));
	}

	TUniquePtr<FSyntaxNode> ParseMember(TUniquePtr<FSyntaxNode> Base, const FString& Name, int32 Position)
	{
		if (!Base.IsValid())
		{
			return nullptr;
		}
		if (MatchSymbol(TEXT("(")))
		{
			return ExpectSymbol(TEXT(")")) ? MakeNode(ESyntaxKind::Call, Position, Name, Nodes(MoveTemp(Base))) : nullptr;
		}
		if (IsComponentLookupAhead(Name))
		{
			Advance();
			if (Peek().Type != ETokenType::Identifier && Peek().Type != ETokenType::String)
			{
				Fail(TEXT("Expected a component class or name"));
				return nullptr;
			}
			const FString KeyText = Advance().Text;
			return ExpectSymbol(TEXT("]")) ? MakeNode(ESyntaxKind::ComponentLookup, Position, KeyText, Nodes(MoveTemp(Base))) : nullptr;
		}
		return MakeNode(ESyntaxKind::Member, Position, Name, Nodes(MoveTemp(Base)));
	}

	TUniquePtr<FSyntaxNode> ParsePostfix(TUniquePtr<FSyntaxNode> Base)
	{
		while (Base.IsValid())
		{
			if (MatchSymbol(TEXT(".")))
			{
				const FToken& Token = Advance();
				if (Token.Type == ETokenType::Variable)
				{
					Base = MakeNode(ESyntaxKind::Builtin, Token.Position, Token.Text, Nodes(MoveTemp(Base)));
				}
				else if (Token.Type == ETokenType::Identifier)
				{
					Base = ParseMember(MoveTemp(Base), Token.Text, Token.Position);
				}
				else
				{
					Fail(TEXT("Expected a property name after '.'"));
					return nullptr;
				}
			}
			else if (IsSymbol(TEXT("[")))
			{
				const int32 Position = Advance().Position;
				const FToken& Key = Peek();
				FString KeyName;
				int32 KeyNumber = INDEX_NONE;
				if (Key.Type == ETokenType::Number)
				{
					if (Key.Number < 0.0 || Key.Number > static_cast<double>(MAX_int32) || Key.Number != FMath::FloorToDouble(Key.Number))
					{
						Fail(FString::Printf(TEXT("Index must be a whole number from 0 to %d"), MAX_int32));
						return nullptr;
					}
					KeyNumber = static_cast<int32>(Key.Number);
				}
				else if (Key.Type == ETokenType::Identifier || Key.Type == ETokenType::String)
				{
					KeyName = Key.Text;
				}
				else
				{
					Fail(TEXT("Expected an index, class name or element name"));
					return nullptr;
				}
				Advance();
				if (!ExpectSymbol(TEXT("]")))
				{
					return nullptr;
				}
				Base = MakeNode(ESyntaxKind::Index, Position, KeyName, Nodes(MoveTemp(Base)));
				if (Base.IsValid())
				{
					Base->IndexNumber = KeyNumber;
				}
			}
			else
			{
				break;
			}
		}
		return Base;
	}

	TConstArrayView<FToken> Tokens;
	int32 Cursor = 0;
	int32 NestingDepth = 0;
};

TUniquePtr<FSyntaxNode> ParseTokens(TConstArrayView<FToken> Tokens, FString& OutError)
{
	FParser Parser(Tokens);
	TUniquePtr<FSyntaxNode> Root = Parser.ParseAll();
	if (!Root.IsValid())
	{
		OutError = Parser.Error;
	}
	return Root;
}

} // namespace UE::LiveDebugView::Private
