// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Array.h"
#include "Containers/ArrayView.h"
#include "Containers/UnrealString.h"
#include "LiveDebugExpression.h"
#include "LiveDebugValue.h"
#include "Templates/SharedPointer.h"
#include "UObject/NameTypes.h"

namespace UE::LiveDebugView
{

enum class ENodeKind : uint8
{
	Literal,
	Self,
	Viewer,
	Time,
	Member,
	Call,
	Builtin,
	Index,
	ComponentLookup,
	Function,
	Unary,
	Binary,
	Ternary,
	/** A reference to a named (let) expression; Children[0] is that expression's shared root. */
	Named,
	/** The row's value for dataset column IndexNumber, already evaluated. */
	ColumnRef
};

enum class EBuiltin : uint8
{
	Name,
	Class,
	Path,
	Location,
	Rotation,
	Forward,
	Velocity,
	Owner,
	Pawn,
	Controller,
	BoundsCenter,
	BoundsExtent
};

enum class EFunction : uint8
{
	Distance,
	Distance2D,
	Angle,
	Len,
	Vec,
	Min,
	Max,
	Clamp,
	Abs,
	Round,
	IsValid,
	Contains,
	Str,
	Format,
	LerpColor,
	Strip
};

enum class EOperator : uint8
{
	Or,
	And,
	Equal,
	NotEqual,
	Less,
	LessEqual,
	Greater,
	GreaterEqual,
	Add,
	Subtract,
	Multiply,
	Divide,
	Not,
	Negate
};

/** One node of a bound (executable) expression: every name is resolved and checked, so evaluation never compares strings to decide what to do. */
struct FExpressionNode
{
	ENodeKind Kind = ENodeKind::Literal;
	FValue Literal;

	/** Member, call or let name, component key, or index key, as written. */
	FString Name;

	/** Name as an FName, for property and function lookups; NAME_None when the name didn't exist yet at bind time. */
	FName MemberName;

	int32 IndexNumber = INDEX_NONE;
	EBuiltin Builtin = EBuiltin::Name;
	EFunction Function = EFunction::Distance;
	EOperator Operator = EOperator::Add;

	TArray<TSharedPtr<const FExpressionNode>> Children;

	/** Levels from here to the deepest leaf, counting through lets; evaluation recurses this deep. */
	int32 Depth = 1;

	/** $Viewer is reachable from here, including through lets. */
	bool bUsesViewer = false;

	/** A bare name (Health), not an explicit $Self.Health; only bare names may resolve to tracker variables. */
	bool bImplicitSelf = false;
};

namespace Private
{

struct FSyntaxNode;

struct FFunctionInfo
{
	const TCHAR* Name;
	EFunction Function;
	int32 ArgumentCount;
	const TCHAR* Usage;
};

struct FBuiltinInfo
{
	const TCHAR* Name;
	EBuiltin Builtin;
	const TCHAR* Usage;
};

/** The $functions expressions can call; drives compile checks, "Available:" errors and the help listing. */
TConstArrayView<FFunctionInfo> GetFunctionInfos();

/** The $builtins of an object; $Self, $Viewer and $Time are separate node kinds. */
TConstArrayView<FBuiltinInfo> GetBuiltinInfos();

const FFunctionInfo* FindFunctionInfo(const FString& Name);
const FBuiltinInfo* FindBuiltinInfo(const FString& Name);

/** Space-separated $function names. */
FString ListFunctionNames();
FString ListBuiltinNames();

/** Bind stage: resolves the names in a syntax tree against the registry and the let scope. */
TSharedPtr<const FExpressionNode> BindSyntax(const FSyntaxNode& Syntax, const FCompileScope& Scope, FString& OutError);

/** A bound tree that reads column ColumnIndex of the row. */
TSharedPtr<const FExpressionNode> MakeColumnRef(int32 ColumnIndex, const FString& Name);

/** A bound tree that refers to a let, so its value is shared through FEvalContext::NamedValues like any other use. */
TSharedPtr<const FExpressionNode> MakeNamedRef(const FExpression& Let, const FString& Name);

/** Root of a compiled expression, for binding lets into other expressions. */
TSharedPtr<const FExpressionNode> GetExpressionRoot(const FExpression& Expression);

/** Makes Expression run Root, without source text. */
void SetExpressionRoot(FExpression& Expression, TSharedPtr<const FExpressionNode> Root, const FString& Source);

void SetError(FString& OutError, const FString& Message);

FValue EvaluateNode(const FExpressionNode& Node, const FEvalContext& Context, FString& OutError);
FValue EvaluateFunction(EFunction Function, TConstArrayView<FValue> Arguments, FString& OutError);
FValue ResolveBuiltin(const FValue& Base, EBuiltin Builtin, FString& OutError);

bool NameMatchesClass(const FString& ClassName, const FString& Name);

} // namespace Private

} // namespace UE::LiveDebugView
