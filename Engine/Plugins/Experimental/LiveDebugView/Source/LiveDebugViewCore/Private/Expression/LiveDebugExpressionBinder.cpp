// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "LiveDebugExpressionNodes.h"
#include "LiveDebugExpressionParser.h"

namespace UE::LiveDebugView::Private
{

/** Finds existing FNames only: specs come from the network and added names are never freed. Unknown names stay NAME_None and are looked up again at evaluation. */
FName FindMemberName(const FString& Name)
{
	return FName(*Name, FNAME_Find);
}

struct FOperatorInfo
{
	const TCHAR* Symbol;
	EOperator Operator;
};

constexpr FOperatorInfo BinaryOperators[] = {
	{ TEXT("||"), EOperator::Or },
	{ TEXT("&&"), EOperator::And },
	{ TEXT("=="), EOperator::Equal },
	{ TEXT("!="), EOperator::NotEqual },
	{ TEXT("<"), EOperator::Less },
	{ TEXT("<="), EOperator::LessEqual },
	{ TEXT(">"), EOperator::Greater },
	{ TEXT(">="), EOperator::GreaterEqual },
	{ TEXT("+"), EOperator::Add },
	{ TEXT("-"), EOperator::Subtract },
	{ TEXT("*"), EOperator::Multiply },
	{ TEXT("/"), EOperator::Divide }
};

constexpr FOperatorInfo UnaryOperators[] = {
	{ TEXT("!"), EOperator::Not },
	{ TEXT("-"), EOperator::Negate }
};

/** Turns a syntax tree into an executable tree, failing on the first name or argument count it can't resolve. */
class FBinder
{
public:
	explicit FBinder(const FCompileScope& InScope)
		: Scope(InScope)
	{
	}

	TSharedPtr<FExpressionNode> Bind(const FSyntaxNode& Syntax)
	{
		TArray<TSharedPtr<const FExpressionNode>> Children;
		for (const TUniquePtr<FSyntaxNode>& Child : Syntax.Children)
		{
			TSharedPtr<FExpressionNode> BoundChild = Bind(*Child);
			if (!BoundChild.IsValid())
			{
				return nullptr;
			}
			Children.Add(BoundChild);
		}

		TSharedPtr<FExpressionNode> Node = MakeShared<FExpressionNode>();
		Node->Name = Syntax.Name;
		Node->IndexNumber = Syntax.IndexNumber;
		Node->Children = MoveTemp(Children);

		switch (Syntax.Kind)
		{
		case ESyntaxKind::Literal:
			Node->Kind = ENodeKind::Literal;
			Node->Literal = Syntax.Literal;
			break;

		case ESyntaxKind::ImplicitSelf:
			Node->Kind = ENodeKind::Self;
			break;

		case ESyntaxKind::Variable:
			if (Syntax.Name.Equals(TEXT("Self"), ESearchCase::IgnoreCase))
			{
				Node->Kind = ENodeKind::Self;
			}
			else if (Syntax.Name.Equals(TEXT("Viewer"), ESearchCase::IgnoreCase))
			{
				Node->Kind = ENodeKind::Viewer;
			}
			else if (Syntax.Name.Equals(TEXT("Time"), ESearchCase::IgnoreCase))
			{
				Node->Kind = ENodeKind::Time;
			}
			else
			{
				// A bare builtin applies to the row: `$Location` is `$Self.$Location`.
				TSharedPtr<FExpressionNode> Self = MakeShared<FExpressionNode>();
				Self->Kind = ENodeKind::Self;
				Node->Children = { Self };
				if (!BindBuiltin(Syntax, *Node))
				{
					return nullptr;
				}
			}
			break;

		case ESyntaxKind::Identifier:
			if (Scope.Lets != nullptr)
			{
				if (const FExpression* Named = Scope.Lets->Find(Syntax.Name); Named != nullptr && Named->IsValid())
				{
					Node->Kind = ENodeKind::Named;
					Node->Children = { GetExpressionRoot(*Named) };
					break;
				}
			}
			if (const int32 ColumnIndex = Scope.Columns.IndexOfByKey(Syntax.Name); ColumnIndex != INDEX_NONE)
			{
				Node->Kind = ENodeKind::ColumnRef;
				Node->IndexNumber = ColumnIndex;
				break;
			}
			if (Scope.LaterNames.Contains(Syntax.Name))
			{
				Fail(FString::Printf(TEXT("'%s' is a let defined after this one; move '%s' before it"), *Syntax.Name, *Syntax.Name));
				return nullptr;
			}
			{
				TSharedPtr<FExpressionNode> Self = MakeShared<FExpressionNode>();
				Self->Kind = ENodeKind::Self;
				Node->Children = { Self };
			}
			Node->Kind = ENodeKind::Member;
			Node->MemberName = FindMemberName(Syntax.Name);
			Node->bImplicitSelf = true;
			break;

		case ESyntaxKind::Member:
			Node->Kind = ENodeKind::Member;
			Node->MemberName = FindMemberName(Syntax.Name);
			break;

		case ESyntaxKind::Call:
			Node->Kind = ENodeKind::Call;
			Node->MemberName = FindMemberName(Syntax.Name);
			break;

		case ESyntaxKind::Builtin:
			if (!BindBuiltin(Syntax, *Node))
			{
				return nullptr;
			}
			break;

		case ESyntaxKind::Index:
			Node->Kind = ENodeKind::Index;
			break;

		case ESyntaxKind::ComponentLookup:
			Node->Kind = ENodeKind::ComponentLookup;
			break;

		case ESyntaxKind::Function:
		{
			const FFunctionInfo* Info = FindFunctionInfo(Syntax.Name);
			if (Info == nullptr)
			{
				Fail(FString::Printf(TEXT("Unknown function $%s() at position %d. Available: %s"), *Syntax.Name, Syntax.Position, *ListFunctionNames()));
				return nullptr;
			}
			if (Node->Children.Num() != Info->ArgumentCount)
			{
				Fail(FString::Printf(TEXT("$%s() takes %d argument(s), got %d, at position %d. Usage: %s"), Info->Name, Info->ArgumentCount, Node->Children.Num(), Syntax.Position, Info->Usage));
				return nullptr;
			}
			Node->Kind = ENodeKind::Function;
			Node->Function = Info->Function;
			break;
		}

		case ESyntaxKind::Unary:
		case ESyntaxKind::Binary:
		{
			const bool bUnary = Syntax.Kind == ESyntaxKind::Unary;
			const TConstArrayView<FOperatorInfo> Operators = bUnary ? MakeArrayView(UnaryOperators) : MakeArrayView(BinaryOperators);
			const FOperatorInfo* Info = Operators.FindByPredicate([&Syntax](const FOperatorInfo& Candidate) { return Syntax.Name == Candidate.Symbol; });
			if (Info == nullptr)
			{
				Fail(FString::Printf(TEXT("Unknown operator '%s' at position %d"), *Syntax.Name, Syntax.Position));
				return nullptr;
			}
			Node->Kind = bUnary ? ENodeKind::Unary : ENodeKind::Binary;
			Node->Operator = Info->Operator;
			break;
		}

		case ESyntaxKind::Ternary:
			Node->Kind = ENodeKind::Ternary;
			break;
		}

		Node->bUsesViewer = Node->Kind == ENodeKind::Viewer;
		for (const TSharedPtr<const FExpressionNode>& Child : Node->Children)
		{
			Node->Depth = FMath::Max(Node->Depth, Child->Depth + 1);
			Node->bUsesViewer |= Child->bUsesViewer;
		}
		if (Node->Depth > MaxExpressionDepth)
		{
			Fail(FString::Printf(TEXT("Expression is nested %d levels deep (counting lets); the limit is %d"), Node->Depth, MaxExpressionDepth));
			return nullptr;
		}
		return Node;
	}

	FString Error;

private:
	bool BindBuiltin(const FSyntaxNode& Syntax, FExpressionNode& Node)
	{
		const FBuiltinInfo* Info = FindBuiltinInfo(Syntax.Name);
		if (Info == nullptr)
		{
			Fail(FString::Printf(TEXT("Unknown builtin $%s at position %d. Available: $Self $Viewer $Time %s"), *Syntax.Name, Syntax.Position, *ListBuiltinNames()));
			return false;
		}
		Node.Kind = ENodeKind::Builtin;
		Node.Builtin = Info->Builtin;
		return true;
	}

	void Fail(const FString& Message)
	{
		if (Error.IsEmpty())
		{
			Error = Message;
		}
	}

	const FCompileScope& Scope;
};

TSharedPtr<const FExpressionNode> BindSyntax(const FSyntaxNode& Syntax, const FCompileScope& Scope, FString& OutError)
{
	FBinder Binder(Scope);
	TSharedPtr<FExpressionNode> Root = Binder.Bind(Syntax);
	if (!Root.IsValid())
	{
		OutError = Binder.Error;
	}
	return Root;
}

TSharedPtr<const FExpressionNode> MakeNamedRef(const FExpression& Let, const FString& Name)
{
	TSharedPtr<FExpressionNode> Node = MakeShared<FExpressionNode>();
	Node->Kind = ENodeKind::Named;
	Node->Name = Name;
	Node->Children = { GetExpressionRoot(Let) };
	Node->Depth = Node->Children[0]->Depth + 1;
	Node->bUsesViewer = Node->Children[0]->bUsesViewer;
	return Node;
}

TSharedPtr<const FExpressionNode> MakeColumnRef(int32 ColumnIndex, const FString& Name)
{
	TSharedPtr<FExpressionNode> Node = MakeShared<FExpressionNode>();
	Node->Kind = ENodeKind::ColumnRef;
	Node->IndexNumber = ColumnIndex;
	Node->Name = Name;
	return Node;
}

} // namespace UE::LiveDebugView::Private
