// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Array.h"
#include "Containers/ArrayView.h"
#include "Containers/UnrealString.h"
#include "LiveDebugValue.h"
#include "Templates/UniquePtr.h"

namespace UE::LiveDebugView::Private
{

struct FToken;

/** Caps parser recursion and finished-tree depth; specs can arrive from clients, so deep input must not exhaust the server's stack. */
constexpr int32 MaxExpressionDepth = 64;

/** Caps the arguments parsed for one $function call; depth limits don't bound how many siblings a call has. */
constexpr int32 MaxFunctionArguments = 16;

/** What the parser saw, before names are looked up. The bind stage turns this into an executable FExpressionNode tree. */
enum class ESyntaxKind : uint8
{
	Literal,
	/** The row ($Self) as the implicit base of a bare path such as `Health` or `GetFocusActor()`. */
	ImplicitSelf,
	/** `$Name` on its own: $Self, $Viewer, $Time or a builtin of the row. */
	Variable,
	/** A bare name: a let, or a property of the row. */
	Identifier,
	/** `Base.Name` */
	Member,
	/** `Base.Name()` or `Name()` */
	Call,
	/** `Base.$Name` */
	Builtin,
	/** `Base[0]` or `Base[ClassOrName]` */
	Index,
	/** `Components[ClassOrName]`: an actor's component, or on other objects a Components property filtered like Index. */
	ComponentLookup,
	/** `$name(arguments...)` */
	Function,
	Unary,
	Binary,
	Ternary
};

struct FSyntaxNode
{
	ESyntaxKind Kind = ESyntaxKind::Literal;
	FValue Literal;

	/** Member, function or builtin name, operator symbol, or index key. */
	FString Name;

	int32 IndexNumber = INDEX_NONE;

	/** Where in the source the node starts, for bind errors. */
	int32 Position = 0;

	TArray<TUniquePtr<FSyntaxNode>> Children;

	/** Levels from here to the deepest leaf. */
	int32 Depth = 1;
};

/** Parses tokens from Tokenize into a syntax tree. */
TUniquePtr<FSyntaxNode> ParseTokens(TConstArrayView<FToken> Tokens, FString& OutError);

} // namespace UE::LiveDebugView::Private
